// Swell Split - functional editor (working controls, not the final Swell Audio design).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"

class SwellSplitEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit SwellSplitEditor(SwellSplitProcessor&);
    ~SwellSplitEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    struct StemStrip {
        juce::Label title;
        juce::Slider fader{juce::Slider::LinearVertical, juce::Slider::TextBoxBelow};
        juce::TextButton mute{"M"}, solo{"S"};
        std::unique_ptr<APVTS::SliderAttachment> faderAttachment;
        std::unique_ptr<APVTS::ButtonAttachment> muteAttachment, soloAttachment;
        juce::Colour colour;
        float meter = 0.0f;
        juce::Rectangle<int> meterArea;
    };

    struct Knob {
        juce::Label title;
        juce::Slider slider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow};
        std::unique_ptr<APVTS::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void setupStrip(StemStrip&, const juce::String& name, juce::Colour, const char* gainId, const char* muteId, const char* soloId);
    void setupKnob(Knob&, const juce::String& name, const char* id);

    SwellSplitProcessor& processor;
    StemStrip strips[3];
    Knob input, output, dryWet;
    juce::TextButton captureButton{"Capture"}, clearButton{"Clear"}, bypassButton{"Bypass"};
    juce::ComboBox qualityBox;
    std::unique_ptr<APVTS::ButtonAttachment> bypassAttachment;
    std::unique_ptr<APVTS::ComboBoxAttachment> qualityAttachment;
    juce::Label status;
    double progress = 0.0;
    juce::ProgressBar progressBar{progress};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SwellSplitEditor)
};
