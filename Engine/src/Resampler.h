// Swell Split - offline sample-rate conversion (Kaiser-windowed sinc).
// Zero delay: output sample i sits at time i / outRate, exactly. Used around
// the network, which only works at 48 kHz. Not for the audio callback.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace swell {

namespace detail {
inline double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 64; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < 1e-12 * sum) break;
    }
    return sum;
}
}  // namespace detail

/// Converts `input` from inRate to outRate. Output length = round(n * outRate / inRate)
/// unless `outLength` is given.
inline std::vector<float> resample(const float* input, std::size_t n, double inRate, double outRate,
                                   std::size_t outLength = 0) {
    const std::size_t outN = outLength ? outLength : static_cast<std::size_t>(std::llround(static_cast<double>(n) * outRate / inRate));
    std::vector<float> out(outN, 0.0f);
    if (n == 0 || outN == 0) return out;
    if (inRate == outRate) {
        std::copy(input, input + std::min(n, outN), out.begin());
        return out;
    }
    const double pi = 3.14159265358979323846;
    const double ratio = outRate / inRate;
    const double cutoff = 0.5 * std::min(1.0, ratio) * 0.96;   // cycles per input sample, small guard band
    const int zeros = 32;                                      // zero crossings each side
    const double halfWidth = zeros / (2.0 * cutoff);           // in input samples
    const double beta = 10.0;                                  // about -100 dB stop band
    const double i0Beta = detail::besselI0(beta);

    // Kernel h(x) = 2 fc sinc(2 fc x) * kaiser(x / halfWidth), tabulated and read with linear interpolation.
    const int perSample = 512;
    const int tableSize = static_cast<int>(std::ceil(halfWidth)) * perSample + 2;
    std::vector<float> table(static_cast<std::size_t>(tableSize));
    for (int i = 0; i < tableSize; ++i) {
        const double x = static_cast<double>(i) / perSample;
        const double r = x / halfWidth;
        const double w = r < 1.0 ? detail::besselI0(beta * std::sqrt(1.0 - r * r)) / i0Beta : 0.0;
        const double arg = 2.0 * pi * cutoff * x;
        table[static_cast<std::size_t>(i)] = static_cast<float>(2.0 * cutoff * (x == 0.0 ? 1.0 : std::sin(arg) / arg) * w);
    }

    const std::ptrdiff_t count = static_cast<std::ptrdiff_t>(outN), last = static_cast<std::ptrdiff_t>(n) - 1;
#pragma omp parallel for schedule(static)
    for (std::ptrdiff_t i = 0; i < count; ++i) {
        const double centre = static_cast<double>(i) / ratio;
        const std::ptrdiff_t lo = std::max<std::ptrdiff_t>(0, static_cast<std::ptrdiff_t>(std::ceil(centre - halfWidth)));
        const std::ptrdiff_t hi = std::min<std::ptrdiff_t>(last, static_cast<std::ptrdiff_t>(std::floor(centre + halfWidth)));
        double acc = 0.0;
        for (std::ptrdiff_t k = lo; k <= hi; ++k) {
            const double pos = std::abs(centre - static_cast<double>(k)) * perSample;
            const int at = static_cast<int>(pos);
            const double frac = pos - at;
            acc += static_cast<double>(input[k]) * (table[static_cast<std::size_t>(at)] * (1.0 - frac) + table[static_cast<std::size_t>(at + 1)] * frac);
        }
        out[static_cast<std::size_t>(i)] = static_cast<float>(acc);
    }
    return out;
}

}  // namespace swell
