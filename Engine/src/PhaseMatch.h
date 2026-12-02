// Swell Split - re-times the isolated voice onto the recording with a short
// least-squares FIR filter (lags -pre..post-1). See Prototype/residual_split.py
// (phase_match_voice) for the reasoning; this is the same computation.
#pragma once

#include <cstddef>
#include <vector>

namespace swell {

struct PhaseMatchSettings {
    int pre = 64;
    int post = 192;
    double regularisation = 1e-3;
};

/// matched[n] = sum_j h[j] * voice[n + pre - j], h minimising ||input - matched||^2.
/// `matched` is resized to numSamples. Returns the filter taps.
std::vector<double> phaseMatchVoice(const float* input, const float* voice, std::size_t numSamples,
                                    std::vector<float>& matched, const PhaseMatchSettings& settings = {});

}  // namespace swell
