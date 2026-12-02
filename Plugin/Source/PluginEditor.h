// Swell Split - editor. Black and white plus one accent colour, icons instead of words.
// Capture (or drop a file), listen, then drag the result back to the host.
//
// SwellSplitView is laid out once at a fixed design size; SwellSplitEditor scales
// it to whatever size the window has, so everything grows and shrinks together.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "UI/WaveformView.h"
#include "UI/Widgets.h"

class SwellSplitView final : public juce::Component,
                             public juce::FileDragAndDropTarget,
                             private juce::Timer {
public:
    static constexpr int designWidth = 660, designHeight = 570;

    explicit SwellSplitView(SwellSplitProcessor&);
    ~SwellSplitView() override;

    std::function<void(int percent)> onSizeChosen;   ///< set by the editor: resize the window

    void paint(juce::Graphics&) override;
    void resized() override;

    // Audio files dropped onto the plugin are analysed like a capture.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { waveform.setHighlight(true); }
    void fileDragExit(const juce::StringArray&) override { waveform.setHighlight(false); }
    void filesDropped(const juce::StringArray& files, int, int) override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    using Stem = SwellSplitProcessor::Stem;

    struct StemStrip {
        StemStrip(const juce::String& name, swell::ui::Icon icon)
            : handle(std::move(icon)), mute(name + " mute", swell::ui::icons::mute()), solo(name + " solo", swell::ui::icons::solo()) {}
        swell::ui::StemHandle handle;
        juce::Slider fader{juce::Slider::LinearVertical, juce::Slider::TextBoxBelow};
        swell::ui::IconButton mute, solo;
        std::unique_ptr<APVTS::SliderAttachment> faderAttachment;
        std::unique_ptr<APVTS::ButtonAttachment> muteAttachment, soloAttachment;
        float meter = 0.0f;
        juce::Rectangle<int> meterArea;
    };

    struct Knob {
        juce::Label title;
        juce::Slider slider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow};
        std::unique_ptr<APVTS::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void setupStrip(StemStrip&, Stem, const juce::String& name, const char* gainId, const char* muteId, const char* soloId);
    void setupKnob(Knob&, const juce::String& name, const juce::String& tooltip, const char* id);
    void dragOut(Stem, juce::Component* source);
    void exportAll();
    void showNotice(const juce::String&);
    void showSettings();
    void applyAccent(int index);
    static juce::File dragFolder();

    SwellSplitProcessor& processor;
    swell::ui::SwellLookAndFeel look;
    juce::TooltipWindow tooltips{this, 600};
    juce::Image logo;

    swell::ui::WaveformView waveform;
    StemStrip strips[3];
    Knob input, output, mix;
    swell::ui::IconButton captureButton, playButton, clearButton, exportButton, bypassButton, settingsButton;
    std::unique_ptr<APVTS::ButtonAttachment> bypassAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Label status;

    SwellSplitProcessor::State shownState = SwellSplitProcessor::State::idle;
    int accentIndex = 0;
    bool shownTake = false, shownPreview = false, firstTick = true, draggingOut = false;
    int overviewTicks = 0, noticeTicks = 0;
    juce::String notice;
    float progress = 0.0f;
    juce::Rectangle<int> headerArea, progressArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SwellSplitView)
};

class SwellSplitEditor final : public juce::AudioProcessorEditor {
public:
    explicit SwellSplitEditor(SwellSplitProcessor&);
    void resized() override;
    void paint(juce::Graphics& g) override { g.fillAll(swell::ui::palette::background); }

private:
    SwellSplitProcessor& owner;
    SwellSplitView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SwellSplitEditor)
};
