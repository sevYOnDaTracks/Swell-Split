// Swell Split - shares the residual (input - voice) between Reverb and Noise.
// Noise is the stationary floor of the residual (running low percentile per
// frequency), Reverb is the rest. Same computation as
// Prototype/residual_split.py (split_residual); memory use does not grow with
// the length of the audio beyond the output buffers.
#pragma once

#include <cstddef>
#include <vector>

namespace swell {

struct ResidualSplitSettings {
    int fftSize = 2048;
    int hop = 512;
    double windowSeconds = 3.0;
    double percentile = 25.0;
    double overSubtraction = 1.5;
    int freqSmoothBins = 5;
};

/// reverb + noise == input - voice, sample for sample.
void splitResidual(const float* input, const float* voice, std::size_t numSamples, double sampleRate,
                   std::vector<float>& reverb, std::vector<float>& noise,
                   const ResidualSplitSettings& settings = {});

}  // namespace swell
