// Swell Split - one analysed stretch of the host timeline.
// Built by the analysis thread, then read-only: the audio thread only ever
// reads a published take, so no lock is needed.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace swell {

struct AnalysedTake {
    double sampleRate = 0.0;
    std::int64_t startSample = 0;                 ///< host timeline position of the first sample
    int numSamples = 0;
    std::vector<std::vector<float>> input;        ///< [channel][sample], as recorded (after input gain)
    std::vector<std::vector<float>> voice;
    std::vector<std::vector<float>> noise;        ///< reverb = input - voice - noise, computed on the fly

    bool timelineBound = true;                    ///< captured from the host timeline (false: a dropped file)
    std::string name = "capture";                 ///< used for exported file names
    std::vector<float> peakInput, peakVoice;      ///< overview for the display, one value per column

    int numChannels() const { return static_cast<int>(input.size()); }

    /// Largest absolute value per column, over all channels.
    static std::vector<float> overview(const std::vector<std::vector<float>>& audio, int numSamples, int columns) {
        std::vector<float> peaks(static_cast<std::size_t>(columns), 0.0f);
        if (numSamples <= 0) return peaks;
        for (const auto& channel : audio)
            for (int i = 0; i < numSamples; ++i) {
                const auto column = static_cast<std::size_t>(static_cast<std::int64_t>(i) * columns / numSamples);
                peaks[column] = std::max(peaks[column], std::abs(channel[static_cast<std::size_t>(i)]));
            }
        return peaks;
    }
    bool contains(std::int64_t position, int length) const {
        return position >= startSample && position + length <= startSample + numSamples;
    }
};

}  // namespace swell
