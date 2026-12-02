// Swell Split - editor. Black and white, icons instead of words.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "UI/Widgets.h"

class SwellSplitEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit SwellSplitEditor(SwellSplitProcessor&);
    ~SwellSplitEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    struct StemStrip {
        StemStrip(const juce::String& name, swell::ui::Icon iconToUse)
            : icon(std::move(iconToUse)), mute(name + " mute", swell::ui::icons::mute()), solo(name + " solo", swell::ui::icons::solo()) {}
        swell::ui::Icon icon;
        juce::Slider fader{juce::Slider::LinearVertical, juce::Slider::TextBoxBelow};
        swell::ui::IconButton mute, solo;
        std::unique_ptr<APVTS::SliderAttachment> faderAttachment;
        std::unique_ptr<APVTS::ButtonAttachment> muteAttachment, soloAttachment;
        float meter = 0.0f;
        juce::Rectangle<int> iconArea, meterArea;
    };

    struct Knob {
        juce::Label title;
        juce::Slider slider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow};
        std::unique_ptr<APVTS::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void setupStrip(StemStrip&, const juce::String& tooltip, const char* gainId, const char* muteId, const char* soloId);
    void setupKnob(Knob&, const juce::String& name, const juce::String& tooltip, const char* id);

    SwellSplitProcessor& processor;
    swell::ui::SwellLookAndFeel look;
    juce::TooltipWindow tooltips{this, 600};
    juce::Image logo;

    StemStrip strips[3];
    Knob input, output, mix;
    swell::ui::IconButton captureButton, clearButton, bypassButton, qualityButton;
    std::unique_ptr<APVTS::ButtonAttachment> bypassAttachment;
    juce::Label status;
    SwellSplitProcessor::State shownState = SwellSplitProcessor::State::idle;
    int shownQuality = -1;
    float progress = 0.0f;
    juce::Rectangle<int> headerArea, progressArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SwellSplitEditor)
};
