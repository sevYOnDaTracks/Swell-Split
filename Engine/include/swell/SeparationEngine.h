// Swell Split - abstract separation engine.
// The plugin only talks to this interface, so the engine behind it (ONNX
// isolator today, something else tomorrow) can be replaced without touching
// the plugin or the UI.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace swell {

/// Three stems of one channel. voice + reverb + noise == input, sample for sample.
struct Stems {
    std::vector<float> voice;
    std::vector<float> reverb;
    std::vector<float> noise;
};

/// Called from the analysis thread with a value in [0, 1]. Return false to cancel.
using ProgressCallback = std::function<bool(float)>;

class SeparationEngine {
public:
    virtual ~SeparationEngine() = default;

    /// Human-readable engine / model name.
    virtual std::string name() const = 0;

    /// Separates one channel of audio recorded at `sampleRate` (any rate; the
    /// engine converts internally if its model needs another one). The stems
    /// come back at `sampleRate`, aligned with the input.
    /// Blocking and heavy: call it from an analysis thread, never from the
    /// audio callback. Returns false if cancelled through the progress callback.
    virtual bool separate(const float* input, std::size_t numSamples, double sampleRate, Stems& stems,
                          const ProgressCallback& progress = {}) = 0;
};

}  // namespace swell
