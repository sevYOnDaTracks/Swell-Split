#include "ResidualSplit.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "Fft.h"

namespace swell {

void splitResidual(const float* input, const float* voice, std::size_t numSamples, double sampleRate,
                   std::vector<float>& reverb, std::vector<float>& noise, const ResidualSplitSettings& s) {
    using cd = std::complex<double>;
    const std::ptrdiff_t n = static_cast<std::ptrdiff_t>(numSamples);
    const int nfft = s.fftSize, hop = s.hop, pad = nfft / 2, bins = nfft / 2 + 1;

    std::vector<double> residual(numSamples);
    for (std::ptrdiff_t i = 0; i < n; ++i)
        residual[static_cast<std::size_t>(i)] = static_cast<double>(input[i]) - static_cast<double>(voice[i]);

    // Framing: zeros of half a window on both sides, end padded to a whole frame.
    std::ptrdiff_t padded = n + 2 * pad;
    if (padded < nfft) padded = nfft;
    if ((padded - nfft) % hop != 0) padded += hop - (padded - nfft) % hop;
    const std::ptrdiff_t frames = (padded - nfft) / hop + 1;

    const Fft<double> fft(static_cast<std::size_t>(nfft));
    const std::vector<double> window = hannPeriodic<double>(static_cast<std::size_t>(nfft));

    auto spectrum = [&](std::ptrdiff_t frame, std::vector<cd>& out) {
        const std::ptrdiff_t start = frame * hop - pad;  // position in `residual`
        for (int i = 0; i < nfft; ++i) {
            const std::ptrdiff_t at = start + i;
            out[static_cast<std::size_t>(i)] = (at >= 0 && at < n) ? residual[static_cast<std::size_t>(at)] * window[static_cast<std::size_t>(i)] : 0.0;
        }
        fft.forward(out.data());
    };
    auto power = [&](std::ptrdiff_t frame, std::vector<cd>& scratch, std::vector<double>& out) {
        spectrum(std::clamp<std::ptrdiff_t>(frame, 0, frames - 1), scratch);
        for (int b = 0; b < bins; ++b) out[static_cast<std::size_t>(b)] = std::norm(scratch[static_cast<std::size_t>(b)]);
    };

    // Running percentile over `win` frames centred on the current one (edges replicated).
    const int win = std::max(3, static_cast<int>(std::lround(s.windowSeconds * sampleRate / hop)) | 1);
    const int half = win / 2;
    const int rank = static_cast<int>(static_cast<double>(win) * s.percentile / 100.0);
    const double rescale = 1.0 / -std::log(1.0 - s.percentile / 100.0);

    std::vector<double> sorted(static_cast<std::size_t>(bins) * win);
    std::vector<cd> scratch(static_cast<std::size_t>(nfft)), frame(static_cast<std::size_t>(nfft));
    std::vector<double> p(static_cast<std::size_t>(bins)), pOld(static_cast<std::size_t>(bins));
    for (int j = -half; j <= half; ++j) {
        power(j, scratch, p);
        for (int b = 0; b < bins; ++b) sorted[static_cast<std::size_t>(b) * win + (j + half)] = p[static_cast<std::size_t>(b)];
    }
    for (int b = 0; b < bins; ++b)
        std::sort(sorted.begin() + static_cast<std::ptrdiff_t>(b) * win, sorted.begin() + static_cast<std::ptrdiff_t>(b + 1) * win);

    std::vector<double> ola(static_cast<std::size_t>(padded), 0.0), envelope(static_cast<std::size_t>(padded), 0.0);
    std::vector<double> floorRaw(static_cast<std::size_t>(bins)), floorSmooth(static_cast<std::size_t>(bins));

    for (std::ptrdiff_t t = 0; t < frames; ++t) {
        if (t > 0) {  // slide: drop frame t-1-half, add frame t+half
            power(t - 1 - half, scratch, pOld);
            power(t + half, scratch, p);
#pragma omp parallel for schedule(static)
            for (int b = 0; b < bins; ++b) {
                double* w = sorted.data() + static_cast<std::size_t>(b) * win;
                const double out = pOld[static_cast<std::size_t>(b)], in = p[static_cast<std::size_t>(b)];
                std::ptrdiff_t at = std::lower_bound(w, w + win, out) - w;
                if (at >= win) at = win - 1;
                // move the hole to where the new value belongs
                while (at + 1 < win && w[at + 1] < in) { w[at] = w[at + 1]; ++at; }
                while (at > 0 && w[at - 1] > in) { w[at] = w[at - 1]; --at; }
                w[at] = in;
            }
        }
        for (int b = 0; b < bins; ++b)
            floorRaw[static_cast<std::size_t>(b)] = sorted[static_cast<std::size_t>(b) * win + rank] * rescale;
        if (s.freqSmoothBins > 1) {
            const int reach = s.freqSmoothBins / 2;
            for (int b = 0; b < bins; ++b) {
                double acc = 0.0;
                for (int k = -reach; k <= reach; ++k)
                    acc += floorRaw[static_cast<std::size_t>(std::clamp(b + k, 0, bins - 1))];
                floorSmooth[static_cast<std::size_t>(b)] = acc / s.freqSmoothBins;
            }
        } else {
            floorSmooth = floorRaw;
        }

        spectrum(t, frame);
        for (int b = 0; b < bins; ++b) {
            const double pw = std::norm(frame[static_cast<std::size_t>(b)]);
            const double mask = std::min(1.0, floorSmooth[static_cast<std::size_t>(b)] * s.overSubtraction / std::max(pw, 1e-20));
            frame[static_cast<std::size_t>(b)] *= mask;
        }
        for (int b = 1; b < nfft / 2; ++b)  // Hermitian half
            frame[static_cast<std::size_t>(nfft - b)] = std::conj(frame[static_cast<std::size_t>(b)]);
        fft.inverse(frame.data());
        const std::ptrdiff_t start = t * hop;  // position in the padded signal
        for (int i = 0; i < nfft; ++i) {
            const double w = window[static_cast<std::size_t>(i)];
            ola[static_cast<std::size_t>(start + i)] += frame[static_cast<std::size_t>(i)].real() * w;
            envelope[static_cast<std::size_t>(start + i)] += w * w;
        }
    }

    noise.assign(numSamples, 0.0f);
    reverb.assign(numSamples, 0.0f);
    for (std::ptrdiff_t i = 0; i < n; ++i) {
        const double env = envelope[static_cast<std::size_t>(i + pad)];
        const float nz = env > 1e-10 ? static_cast<float>(ola[static_cast<std::size_t>(i + pad)] / env) : 0.0f;
        noise[static_cast<std::size_t>(i)] = nz;
        reverb[static_cast<std::size_t>(i)] = (input[i] - voice[i]) - nz;  // exact complement, as in the prototype
    }
}

}  // namespace swell
