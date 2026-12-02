#include "PluginEditor.h"

#include "Parameters/Parameters.h"

namespace {
const juce::Colour background{0xff101216};
const juce::Colour panel{0xff181b21};
const juce::Colour text{0xffd9dde3};
const juce::Colour voiceColour{0xff2fd6c3};    // turquoise
const juce::Colour reverbColour{0xff9a7bff};   // violet
const juce::Colour noiseColour{0xffffb347};    // amber
}  // namespace

SwellSplitEditor::SwellSplitEditor(SwellSplitProcessor& p) : AudioProcessorEditor(p), processor(p) {
    namespace id = swell::params;
    setupStrip(strips[0], "VOICE", voiceColour, id::voiceGain, id::voiceMute, id::voiceSolo);
    setupStrip(strips[1], "REVERB", reverbColour, id::reverbGain, id::reverbMute, id::reverbSolo);
    setupStrip(strips[2], "NOISE", noiseColour, id::noiseGain, id::noiseMute, id::noiseSolo);
    setupKnob(input, "INPUT", id::inputGain);
    setupKnob(output, "OUTPUT", id::outputGain);
    setupKnob(dryWet, "DRY / WET", id::dryWet);

    captureButton.onClick = [this] {
        switch (processor.getState()) {
            case SwellSplitProcessor::State::capturing: processor.stopCaptureAndAnalyse(); break;
            case SwellSplitProcessor::State::analysing: processor.cancelAnalysis(); break;
            default: processor.startCapture(); break;
        }
    };
    clearButton.onClick = [this] { processor.clearTake(); };
    bypassButton.setClickingTogglesState(true);
    bypassAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, id::bypass, bypassButton);
    qualityBox.addItemList({"Fast", "Best"}, 1);
    qualityAttachment = std::make_unique<APVTS::ComboBoxAttachment>(processor.apvts, id::quality, qualityBox);
    status.setColour(juce::Label::textColourId, text);
    status.setJustificationType(juce::Justification::centredLeft);
    progressBar.setColour(juce::ProgressBar::foregroundColourId, voiceColour);

    for (auto* c : std::initializer_list<juce::Component*>{&captureButton, &clearButton, &bypassButton, &qualityBox, &status, &progressBar})
        addAndMakeVisible(c);

    setResizable(true, true);
    setResizeLimits(520, 380, 1300, 950);
    setSize(680, 480);
    startTimerHz(20);
    timerCallback();
}

void SwellSplitEditor::setupStrip(StemStrip& s, const juce::String& name, juce::Colour colour, const char* gainId,
                                  const char* muteId, const char* soloId) {
    s.colour = colour;
    s.title.setText(name, juce::dontSendNotification);
    s.title.setJustificationType(juce::Justification::centred);
    s.title.setColour(juce::Label::textColourId, colour);
    s.fader.setColour(juce::Slider::thumbColourId, colour);
    s.fader.setColour(juce::Slider::trackColourId, colour.withAlpha(0.55f));
    s.fader.setColour(juce::Slider::textBoxTextColourId, text);
    s.fader.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    s.fader.setTextValueSuffix(" dB");
    s.fader.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 20);
    for (auto* b : {&s.mute, &s.solo}) {
        b->setClickingTogglesState(true);
        b->setColour(juce::TextButton::buttonOnColourId, colour);
        b->setColour(juce::TextButton::textColourOnId, background);
    }
    s.faderAttachment = std::make_unique<APVTS::SliderAttachment>(processor.apvts, gainId, s.fader);
    s.muteAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, muteId, s.mute);
    s.soloAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, soloId, s.solo);
    for (auto* c : std::initializer_list<juce::Component*>{&s.title, &s.fader, &s.mute, &s.solo}) addAndMakeVisible(c);
}

void SwellSplitEditor::setupKnob(Knob& k, const juce::String& name, const char* id) {
    k.title.setText(name, juce::dontSendNotification);
    k.title.setJustificationType(juce::Justification::centred);
    k.title.setColour(juce::Label::textColourId, text.withAlpha(0.7f));
    k.slider.setColour(juce::Slider::rotarySliderFillColourId, text);
    k.slider.setColour(juce::Slider::textBoxTextColourId, text);
    k.slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
    k.attachment = std::make_unique<APVTS::SliderAttachment>(processor.apvts, id, k.slider);
    addAndMakeVisible(k.title);
    addAndMakeVisible(k.slider);
}

void SwellSplitEditor::timerCallback() {
    using State = SwellSplitProcessor::State;
    const State state = processor.getState();
    juce::String line;
    switch (state) {
        case State::idle:      line = "Press Capture, then play the part to treat in your host."; break;
        case State::capturing: line = "Capturing: " + juce::String(processor.getCapturedSeconds(), 1) + " s (max "
                                      + juce::String(static_cast<int>(SwellSplitProcessor::maxCaptureSeconds)) + " s)"; break;
        case State::analysing: line = "Analysing: " + juce::String(juce::roundToInt(100.0f * processor.getProgress())) + " %"; break;
        case State::ready:     line = juce::String(processor.getTakeSeconds(), 1) + " s analysed"
                                      + (processor.isPlayingStems() ? " - playing stems" : " - outside this range the input passes through"); break;
        case State::failed:    break;
    }
    const juce::String message = processor.getStatusMessage();
    if (message.isNotEmpty()) line = message;
    status.setText(line, juce::dontSendNotification);
    captureButton.setButtonText(state == State::capturing ? "Stop & Analyse" : state == State::analysing ? "Cancel" : "Capture");
    clearButton.setEnabled(state == State::ready);
    qualityBox.setEnabled(state != State::analysing);
    progress = state == State::analysing ? static_cast<double>(processor.getProgress()) : 0.0;
    progressBar.setVisible(state == State::analysing);

    for (int i = 0; i < 3; ++i) {
        const float level = processor.isPlayingStems() ? processor.getMeter(i) : 0.0f;
        strips[i].meter = juce::jmax(level, strips[i].meter * 0.85f);
        repaint(strips[i].meterArea);
    }
}

void SwellSplitEditor::paint(juce::Graphics& g) {
    g.fillAll(background);
    g.setColour(text);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("SWELL SPLIT", 16, 10, 200, 24, juce::Justification::centredLeft);
    for (auto& s : strips) {
        g.setColour(panel);
        g.fillRoundedRectangle(s.meterArea.toFloat(), 3.0f);
        const float db = juce::Decibels::gainToDecibels(s.meter, -60.0f);
        const float fraction = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 66.0f);
        g.setColour(s.meter > 1.0f ? juce::Colours::red : s.colour);
        g.fillRoundedRectangle(s.meterArea.toFloat().removeFromBottom(s.meterArea.getHeight() * fraction), 3.0f);
    }
}

void SwellSplitEditor::resized() {
    auto area = getLocalBounds().reduced(14);
    auto top = area.removeFromTop(30);
    top.removeFromLeft(190);
    bypassButton.setBounds(top.removeFromRight(80));
    top.removeFromRight(8);
    qualityBox.setBounds(top.removeFromRight(90));
    area.removeFromTop(8);

    auto bottom = area.removeFromBottom(34);
    captureButton.setBounds(bottom.removeFromLeft(130));
    bottom.removeFromLeft(8);
    clearButton.setBounds(bottom.removeFromLeft(70));
    bottom.removeFromLeft(10);
    progressBar.setBounds(bottom.removeFromRight(140).reduced(0, 6));
    status.setBounds(bottom);
    area.removeFromBottom(8);

    auto knobs = area.removeFromRight(juce::jmax(110, area.getWidth() / 5));
    const int knobHeight = knobs.getHeight() / 3;
    for (auto* k : {&input, &output, &dryWet}) {
        auto cell = knobs.removeFromTop(knobHeight);
        k->title.setBounds(cell.removeFromTop(18));
        k->slider.setBounds(cell.reduced(4));
    }

    const int width = area.getWidth() / 3;
    for (auto& s : strips) {
        auto cell = area.removeFromLeft(width).reduced(6, 0);
        s.title.setBounds(cell.removeFromTop(22));
        auto buttons = cell.removeFromBottom(26);
        s.mute.setBounds(buttons.removeFromLeft(buttons.getWidth() / 2).reduced(3, 0));
        s.solo.setBounds(buttons.reduced(3, 0));
        cell.removeFromBottom(6);
        s.meterArea = cell.removeFromRight(10).withTrimmedBottom(24);
        s.fader.setBounds(cell);
    }
}
