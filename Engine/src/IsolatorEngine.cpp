#include "swell/IsolatorEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <stdexcept>

// No ONNX Runtime call during static initialisation: inside a plugin the DLL
// must be located and loaded by the plugin first (see Plugin/Source).
#define ORT_API_MANUAL_INIT
#include "../native/swell_ort_ops.h"
#undef ORT_API_MANUAL_INIT
#include "Fft.h"
#include "PhaseMatch.h"
#include "swell/Resampler.h"
#include "ResidualSplit.h"

namespace swell {

namespace {
constexpr int kSampleRate = 48000;
constexpr int kFft = 2048;
constexpr int kHop = 480;
constexpr int kBins = kFft / 2 + 1;
constexpr int kPad = kFft / 2;
}  // namespace

struct IsolatorEngine::Impl {
    struct ApiInit { ApiInit() { Ort::InitApi(); } } apiInit;  // must stay the first member
    IsolatorEngineConfig config;
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "SwellSplit"};
    SelectiveScanOp scanOp;
    Ort::CustomOpDomain domain{kDomain};
    Ort::SessionOptions options;
    std::unique_ptr<Ort::Session> session;
    Fft<float> fft{kFft};
    std::vector<float> window = hannPeriodic<float>(kFft);

    explicit Impl(const IsolatorEngineConfig& c) : config(c) {
        try {
            domain.Add(&scanOp);
            options.Add(domain);
            if (config.threads > 0) options.SetIntraOpNumThreads(config.threads);
            options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
            session = std::make_unique<Ort::Session>(env, config.modelPath.c_str(), options);
        } catch (const Ort::Exception& e) {
            throw std::runtime_error(std::string("Swell Split: cannot load the model: ") + e.what());
        }
    }

    /// One window: voice = audio + ISTFT(network(STFT(audio))). Framing identical to torch.stft
    /// (centred, reflect padding, periodic Hann, no scaling).
    void pass(const float* audio, std::ptrdiff_t m, float* out) {
        const std::ptrdiff_t frames = m / kHop + 1;
        const bool reflect = m > kPad;
        auto sample = [&](std::ptrdiff_t i) -> float {  // i in the padded signal
            std::ptrdiff_t at = i - kPad;
            if (at < 0) { if (!reflect) return 0.0f; at = -at; }
            else if (at >= m) { if (!reflect) return 0.0f; at = 2 * (m - 1) - at; }
            return (at >= 0 && at < m) ? audio[at] : 0.0f;
        };

        std::vector<float> spectrum(static_cast<std::size_t>(kBins) * frames * 2);
        std::vector<std::complex<float>> frame(kFft);
        for (std::ptrdiff_t t = 0; t < frames; ++t) {
            for (int i = 0; i < kFft; ++i) frame[static_cast<std::size_t>(i)] = sample(t * kHop + i) * window[static_cast<std::size_t>(i)];
            fft.forward(frame.data());
            for (int b = 0; b < kBins; ++b) {
                const std::size_t at = (static_cast<std::size_t>(b) * frames + t) * 2;
                spectrum[at] = frame[static_cast<std::size_t>(b)].real();
                spectrum[at + 1] = frame[static_cast<std::size_t>(b)].imag();
            }
        }

        const std::array<int64_t, 4> shape{1, kBins, frames, 2};
        const Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        Ort::Value input = Ort::Value::CreateTensor<float>(memory, spectrum.data(), spectrum.size(), shape.data(), shape.size());
        const char* inputNames[] = {"spectrum"};
        const char* outputNames[] = {"correction"};
        std::vector<Ort::Value> result = session->Run(Ort::RunOptions{nullptr}, inputNames, &input, 1, outputNames, 1);
        const float* correction = result.front().GetTensorData<float>();

        const std::size_t olaSize = static_cast<std::size_t>(kFft + kHop * (frames - 1));
        std::vector<float> ola(olaSize, 0.0f), envelope(olaSize, 0.0f);
        for (std::ptrdiff_t t = 0; t < frames; ++t) {
            for (int b = 0; b < kBins; ++b) {
                const std::size_t at = (static_cast<std::size_t>(b) * frames + t) * 2;
                frame[static_cast<std::size_t>(b)] = {correction[at], correction[at + 1]};
            }
            // irfft semantics: the imaginary parts of DC and Nyquist are ignored
            frame[0] = {frame[0].real(), 0.0f};
            frame[kFft / 2] = {frame[kFft / 2].real(), 0.0f};
            for (int b = 1; b < kFft / 2; ++b) frame[static_cast<std::size_t>(kFft - b)] = std::conj(frame[static_cast<std::size_t>(b)]);
            fft.inverse(frame.data());
            const std::size_t start = static_cast<std::size_t>(t * kHop);
            for (int i = 0; i < kFft; ++i) {
                const float w = window[static_cast<std::size_t>(i)];
                ola[start + i] += frame[static_cast<std::size_t>(i)].real() * w;
                envelope[start + i] += w * w;
            }
        }
        for (std::ptrdiff_t i = 0; i < m; ++i) {
            const float gain = envelope[static_cast<std::size_t>(i + kPad)];
            out[i] = audio[i] + (gain > 1e-11f ? ola[static_cast<std::size_t>(i + kPad)] / gain : 0.0f);
        }
    }
};

IsolatorEngine::IsolatorEngine(const IsolatorEngineConfig& config) : impl_(std::make_unique<Impl>(config)) {}
IsolatorEngine::~IsolatorEngine() = default;

std::string IsolatorEngine::name() const {
    return "Voice Isolator (" + impl_->config.modelPath.stem().string() + ")";
}

bool IsolatorEngine::isolateVoice(const float* input, std::size_t numSamples, std::vector<float>& voice,
                                  const ProgressCallback& progress) {
    const std::ptrdiff_t n = static_cast<std::ptrdiff_t>(numSamples);
    const std::ptrdiff_t chunk = static_cast<std::ptrdiff_t>(impl_->config.chunkSeconds * kSampleRate);
    const std::ptrdiff_t overlap = std::min(static_cast<std::ptrdiff_t>(impl_->config.overlapSeconds * kSampleRate), chunk / 2);
    voice.assign(numSamples, 0.0f);
    if (n == 0) return true;
    try {
        if (n <= chunk) {
            impl_->pass(input, n, voice.data());
            return !progress || progress(1.0f);
        }
        // Full windows with a linear crossfade; the last one ends at the end of the audio.
        std::vector<std::ptrdiff_t> starts;
        for (std::ptrdiff_t s = 0; s < n - chunk; s += chunk - overlap) starts.push_back(s);
        starts.push_back(n - chunk);
        std::vector<double> sum(numSamples, 0.0), weight(numSamples, 0.0);
        std::vector<float> piece(static_cast<std::size_t>(chunk));
        std::vector<double> w(static_cast<std::size_t>(chunk));
        for (std::size_t index = 0; index < starts.size(); ++index) {
            const std::ptrdiff_t start = starts[index], end = start + chunk;
            impl_->pass(input + start, chunk, piece.data());
            std::fill(w.begin(), w.end(), 1.0);
            if (index > 0) {
                const std::ptrdiff_t fadeIn = starts[index - 1] + chunk - overlap - start;
                for (std::ptrdiff_t i = 0; i < fadeIn; ++i) w[static_cast<std::size_t>(i)] = 0.0;
                for (std::ptrdiff_t i = 0; i < overlap; ++i)
                    w[static_cast<std::size_t>(fadeIn + i)] = overlap > 1 ? static_cast<double>(i) / static_cast<double>(overlap - 1) : 1.0;
            }
            if (end < n)
                for (std::ptrdiff_t i = 0; i < overlap; ++i)
                    w[static_cast<std::size_t>(chunk - overlap + i)] = overlap > 1 ? 1.0 - static_cast<double>(i) / static_cast<double>(overlap - 1) : 0.0;
            for (std::ptrdiff_t i = 0; i < chunk; ++i) {
                sum[static_cast<std::size_t>(start + i)] += static_cast<double>(piece[static_cast<std::size_t>(i)]) * w[static_cast<std::size_t>(i)];
                weight[static_cast<std::size_t>(start + i)] += w[static_cast<std::size_t>(i)];
            }
            if (progress && !progress(static_cast<float>(index + 1) / static_cast<float>(starts.size()))) return false;
        }
        for (std::ptrdiff_t i = 0; i < n; ++i)
            voice[static_cast<std::size_t>(i)] = static_cast<float>(sum[static_cast<std::size_t>(i)] / std::max(weight[static_cast<std::size_t>(i)], 1e-6));
    } catch (const Ort::Exception& e) {
        throw std::runtime_error(std::string("Swell Split: inference failed: ") + e.what());
    }
    return true;
}

bool IsolatorEngine::separate(const float* input, std::size_t numSamples, double sampleRate, Stems& stems,
                              const ProgressCallback& progress) {
    const ProgressCallback scaled = progress ? ProgressCallback([&](float p) { return progress(0.9f * p); }) : ProgressCallback{};
    std::vector<float> raw;
    if (sampleRate == kSampleRate) {
        if (!isolateVoice(input, numSamples, raw, scaled)) return false;
    } else {
        // The network only knows 48 kHz: convert around it. The re-timing and the
        // residual split below run at the recording's own rate, on the original samples.
        const std::vector<float> at48 = resample(input, numSamples, sampleRate, kSampleRate);
        std::vector<float> voice48;
        if (!isolateVoice(at48.data(), at48.size(), voice48, scaled)) return false;
        raw = resample(voice48.data(), voice48.size(), kSampleRate, sampleRate, numSamples);
    }
    phaseMatchVoice(input, raw.data(), numSamples, stems.voice);
    splitResidual(input, stems.voice.data(), numSamples, sampleRate, stems.reverb, stems.noise);
    return !progress || progress(1.0f);
}

}  // namespace swell
