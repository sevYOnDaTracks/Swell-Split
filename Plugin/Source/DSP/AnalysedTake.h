// Swell Split - one analysed stretch of the host timeline.
// Built by the analysis thread, then read-only: the audio thread only ever
// reads a published take, so no lock is needed.
#pragma once

#include <cstdint>
#include <vector>

namespace swell {

struct AnalysedTake {
    double sampleRate = 0.0;
    std::int64_t startSample = 0;                 ///< host timeline position of the first sample
    int numSamples = 0;
    std::vector<std::vector<float>> input;        ///< [channel][sample], as recorded (after input gain)
    std::vector<std::vector<float>> voice;
    std::vector<std::vector<float>> noise;        ///< reverb = input - voice - noise, computed on the fly

    int numChannels() const { return static_cast<int>(input.size()); }
    bool contains(std::int64_t position, int length) const {
        return position >= startSample && position + length <= startSample + numSamples;
    }
};

}  // namespace swell
