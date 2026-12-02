// Swell Split - separation engine built on the Inworld Voice Isolator network
// (Apache-2.0) run by ONNX Runtime (MIT):
//   voice  = network output, re-timed onto the recording (PhaseMatch)
//   noise  = stationary floor of (input - voice)        (ResidualSplit)
//   reverb = the rest of (input - voice)
#pragma once

#include <filesystem>
#include <memory>

#include "swell/SeparationEngine.h"

namespace swell {

struct IsolatorEngineConfig {
    std::filesystem::path modelPath;   ///< voice_isolator_offline.onnx (or the int8 variant)
    int threads = 0;                   ///< 0 = let ONNX Runtime decide
    double chunkSeconds = 8.0;         ///< window the network was trained on
    double overlapSeconds = 2.0;       ///< linear crossfade between windows
};

class IsolatorEngine final : public SeparationEngine {
public:
    /// Loads the model. Throws std::runtime_error with the reason if it cannot.
    explicit IsolatorEngine(const IsolatorEngineConfig& config);
    ~IsolatorEngine() override;

    std::string name() const override;
    bool separate(const float* input, std::size_t numSamples, double sampleRate, Stems& stems,
                  const ProgressCallback& progress = {}) override;

    /// The raw network output only (no re-timing), same length as the input. 48 kHz only.
    bool isolateVoice(const float* input, std::size_t numSamples, std::vector<float>& voice,
                      const ProgressCallback& progress = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace swell
