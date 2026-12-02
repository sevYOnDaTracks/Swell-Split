// Swell Split - parameter identifiers and layout.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace swell::params {

inline constexpr const char* voiceGain = "voiceGain";
inline constexpr const char* reverbGain = "reverbGain";
inline constexpr const char* noiseGain = "noiseGain";
inline constexpr const char* voiceMute = "voiceMute";
inline constexpr const char* reverbMute = "reverbMute";
inline constexpr const char* noiseMute = "noiseMute";
inline constexpr const char* voiceSolo = "voiceSolo";
inline constexpr const char* reverbSolo = "reverbSolo";
inline constexpr const char* noiseSolo = "noiseSolo";
inline constexpr const char* inputGain = "inputGain";
inline constexpr const char* outputGain = "outputGain";
inline constexpr const char* dryWet = "dryWet";
inline constexpr const char* bypass = "bypass";
inline constexpr const char* quality = "quality";

inline constexpr float stemGainMinDb = -60.0f;   // shown as -inf: the stem is silent at the minimum
inline constexpr float stemGainMaxDb = 12.0f;

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto db = [](const char* id, const String& name, float lo, float hi, float def) {
        return std::make_unique<AudioParameterFloat>(ParameterID{id, 1}, name, NormalisableRange<float>(lo, hi, 0.1f), def,
                                                     AudioParameterFloatAttributes().withLabel("dB"));
    };
    auto toggle = [](const char* id, const String& name) {
        return std::make_unique<AudioParameterBool>(ParameterID{id, 1}, name, false);
    };
    layout.add(db(voiceGain, "Voice", stemGainMinDb, stemGainMaxDb, 0.0f));
    layout.add(db(reverbGain, "Reverb", stemGainMinDb, stemGainMaxDb, 0.0f));
    layout.add(db(noiseGain, "Noise", stemGainMinDb, stemGainMaxDb, 0.0f));
    layout.add(toggle(voiceMute, "Voice Mute"));
    layout.add(toggle(reverbMute, "Reverb Mute"));
    layout.add(toggle(noiseMute, "Noise Mute"));
    layout.add(toggle(voiceSolo, "Voice Solo"));
    layout.add(toggle(reverbSolo, "Reverb Solo"));
    layout.add(toggle(noiseSolo, "Noise Solo"));
    layout.add(db(inputGain, "Input", -24.0f, 24.0f, 0.0f));
    layout.add(db(outputGain, "Output", -24.0f, 24.0f, 0.0f));
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID{dryWet, 1}, "Dry/Wet", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
                                                     AudioParameterFloatAttributes().withLabel("%")));
    layout.add(toggle(bypass, "Bypass"));
    layout.add(std::make_unique<AudioParameterChoice>(ParameterID{quality, 1}, "Quality", StringArray{"Fast", "Best"}, 0));
    return layout;
}

}  // namespace swell::params
