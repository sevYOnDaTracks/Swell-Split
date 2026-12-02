#include "PluginEditor.h"

#include "BinaryData.h"
#include "Parameters/Parameters.h"

namespace pal = swell::ui::palette;
namespace icons = swell::ui::icons;

namespace {
void quietTextBox(juce::Slider& slider) {
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxTextColourId, pal::dim);
}
}  // namespace

SwellSplitEditor::SwellSplitEditor(SwellSplitProcessor& p)
    : AudioProcessorEditor(p), processor(p),
      strips{StemStrip{"Voice", icons::voice()}, StemStrip{"Reverb", icons::reverb()}, StemStrip{"Noise", icons::noise()}},
      captureButton("Capture", icons::record()), clearButton("Clear", icons::trash()),
      bypassButton("Bypass", icons::power()), qualityButton("Quality", icons::bolt()) {
    namespace id = swell::params;
    setLookAndFeel(&look);
    logo = juce::ImageCache::getFromMemory(BinaryData::swellmark_png, BinaryData::swellmark_pngSize);

    setupStrip(strips[0], "Voice", id::voiceGain, id::voiceMute, id::voiceSolo);
    setupStrip(strips[1], "Reverb", id::reverbGain, id::reverbMute, id::reverbSolo);
    setupStrip(strips[2], "Noise", id::noiseGain, id::noiseMute, id::noiseSolo);
    setupKnob(input, "IN", "Input gain", id::inputGain);
    setupKnob(output, "OUT", "Output gain", id::outputGain);
    setupKnob(mix, "MIX", "Dry / wet", id::dryWet);

    captureButton.setFilledWhenOn(false);
    captureButton.onClick = [this] {
        switch (processor.getState()) {
            case SwellSplitProcessor::State::capturing: processor.stopCaptureAndAnalyse(); break;
            case SwellSplitProcessor::State::analysing: processor.cancelAnalysis(); break;
            default: processor.startCapture(); break;
        }
    };
    clearButton.setTooltip("Forget the analysed passage");
    clearButton.onClick = [this] { processor.clearTake(); };

    bypassButton.setClickingTogglesState(true);
    bypassButton.setTooltip("Bypass");
    bypassAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, id::bypass, bypassButton);

    qualityButton.setFilledWhenOn(false);
    qualityButton.onClick = [this] {
        auto* param = processor.apvts.getParameter(swell::params::quality);
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->getValue() > 0.5f ? 0.0f : 1.0f);
        param->endChangeGesture();
    };

    status.setJustificationType(juce::Justification::centredLeft);
    status.setColour(juce::Label::textColourId, pal::white);
    status.setFont(juce::FontOptions(14.0f));

    for (auto* c : std::initializer_list<juce::Component*>{&captureButton, &clearButton, &bypassButton, &qualityButton, &status})
        addAndMakeVisible(c);

    setResizable(true, true);
    setResizeLimits(520, 400, 1300, 1000);
    setSize(660, 480);
    startTimerHz(20);
    timerCallback();
}

SwellSplitEditor::~SwellSplitEditor() { setLookAndFeel(nullptr); }

void SwellSplitEditor::setupStrip(StemStrip& s, const juce::String& tooltip, const char* gainId, const char* muteId, const char* soloId) {
    quietTextBox(s.fader);
    s.fader.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
    s.fader.setTooltip(tooltip);
    s.mute.setClickingTogglesState(true);
    s.solo.setClickingTogglesState(true);
    s.mute.setTooltip("Mute " + tooltip.toLowerCase());
    s.solo.setTooltip("Solo " + tooltip.toLowerCase());
    s.mute.setAccent(pal::dim);
    s.solo.setAccent(pal::dim);
    s.faderAttachment = std::make_unique<APVTS::SliderAttachment>(processor.apvts, gainId, s.fader);
    s.muteAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, muteId, s.mute);
    s.soloAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, soloId, s.solo);
    for (auto* c : std::initializer_list<juce::Component*>{&s.fader, &s.mute, &s.solo}) addAndMakeVisible(c);
}

void SwellSplitEditor::setupKnob(Knob& k, const juce::String& name, const juce::String& tooltip, const char* id) {
    k.title.setText(name, juce::dontSendNotification);
    k.title.setJustificationType(juce::Justification::centred);
    quietTextBox(k.slider);
    k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 16);
    k.slider.setTooltip(tooltip);
    k.attachment = std::make_unique<APVTS::SliderAttachment>(processor.apvts, id, k.slider);
    addAndMakeVisible(k.title);
    addAndMakeVisible(k.slider);
}

void SwellSplitEditor::timerCallback() {
    using State = SwellSplitProcessor::State;
    const State state = processor.getState();
    juce::String line;
    switch (state) {
        case State::idle:      break;
        case State::capturing: line = juce::String(processor.getCapturedSeconds(), 1) + " s"; break;
        case State::analysing: line = juce::String(juce::roundToInt(100.0f * processor.getProgress())) + " %"; break;
        case State::ready:     line = juce::String(processor.getTakeSeconds(), 1) + " s"; break;
        case State::failed:    break;
    }
    const juce::String message = processor.getStatusMessage();
    if (message.isNotEmpty()) line = message;
    if (status.getText() != line) status.setText(line, juce::dontSendNotification);

    if (state != shownState || shownQuality < 0) {
        shownState = state;
        captureButton.setIcon(state == State::capturing ? icons::stop() : state == State::analysing ? icons::cancel() : icons::record());
        captureButton.setAccent(state == State::analysing ? pal::white : pal::alert);
        captureButton.setTooltip(state == State::capturing ? "Stop and analyse" : state == State::analysing ? "Cancel the analysis"
                                                           : "Capture: press, then play the passage in your host");
        clearButton.setEnabled(state == State::ready);
        qualityButton.setEnabled(state != State::analysing);
    }
    const int qualityNow = processor.apvts.getRawParameterValue(swell::params::quality)->load() > 0.5f ? 1 : 0;
    if (qualityNow != shownQuality) {
        shownQuality = qualityNow;
        qualityButton.setIcon(qualityNow == 1 ? icons::star() : icons::bolt());
        qualityButton.setTooltip(qualityNow == 1 ? "Quality: best (slower analysis)" : "Quality: fast");
    }

    const float newProgress = state == State::analysing ? processor.getProgress() : 0.0f;
    if (newProgress != progress) { progress = newProgress; repaint(progressArea); }
    status.setColour(juce::Label::textColourId, processor.isPlayingStems() || state != State::ready ? pal::white : pal::dim);

    for (int i = 0; i < 3; ++i) {
        const float level = processor.isPlayingStems() ? processor.getMeter(i) : 0.0f;
        const float next = juce::jmax(level, strips[i].meter * 0.85f);
        if (next != strips[i].meter) { strips[i].meter = next; repaint(strips[i].meterArea); }
    }
}

void SwellSplitEditor::paint(juce::Graphics& g) {
    g.fillAll(pal::background);

    // Header: Swell Audio mark and wordmark, then the product name
    auto header = headerArea;
    const int markHeight = 34;
    const int markWidth = logo.isValid() ? markHeight * logo.getWidth() / logo.getHeight() : 0;
    auto markArea = header.removeFromLeft(markWidth).withSizeKeepingCentre(markWidth, markHeight);
    if (logo.isValid()) g.drawImage(logo, markArea.toFloat(), juce::RectanglePlacement::centred);
    header.removeFromLeft(10);
    auto wordmark = header.removeFromLeft(74);
    g.setColour(pal::white);
    g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
    g.drawText("swell", wordmark.withTrimmedBottom(12), juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(9.5f).withKerningFactor(0.32f));
    g.drawText("AUDIO", wordmark.withTrimmedTop(30), juce::Justification::centredLeft);
    g.setColour(pal::line);
    g.fillRect(header.removeFromLeft(1).reduced(0, 8));
    header.removeFromLeft(16);
    g.setColour(pal::white);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold).withKerningFactor(0.28f));
    g.drawText("SPLIT", header.removeFromLeft(90), juce::Justification::centredLeft);
    g.setColour(pal::line);
    g.fillRect(0, headerArea.getBottom() + 12, getWidth(), 1);

    // Stem icons and meters
    for (auto& s : strips) {
        const bool silent = s.mute.getToggleState();
        s.icon.draw(g, s.iconArea.toFloat(), silent ? pal::dim : pal::white, 1.6f);
        const auto area = s.meterArea.toFloat();
        g.setColour(pal::line);
        g.fillRoundedRectangle(area, 1.5f);
        const float db = juce::Decibels::gainToDecibels(s.meter, -60.0f);
        const float fraction = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 66.0f);
        g.setColour(s.meter > 1.0f ? pal::alert : pal::white);
        g.fillRoundedRectangle(juce::Rectangle<float>(area).removeFromBottom(area.getHeight() * fraction), 1.5f);
    }

    // Analysis progress: a thin line
    if (progress > 0.0f) {
        const auto area = progressArea.toFloat();
        g.setColour(pal::line);
        g.fillRoundedRectangle(area, 1.5f);
        g.setColour(pal::white);
        g.fillRoundedRectangle(area.withWidth(area.getWidth() * progress), 1.5f);
    }
}

void SwellSplitEditor::resized() {
    auto area = getLocalBounds().reduced(20, 16);

    headerArea = area.removeFromTop(48);
    auto headerButtons = headerArea;
    bypassButton.setBounds(headerButtons.removeFromRight(36).withSizeKeepingCentre(36, 36));
    headerButtons.removeFromRight(10);
    qualityButton.setBounds(headerButtons.removeFromRight(36).withSizeKeepingCentre(36, 36));
    area.removeFromTop(28);

    auto footer = area.removeFromBottom(44);
    captureButton.setBounds(footer.removeFromLeft(44));
    footer.removeFromLeft(10);
    clearButton.setBounds(footer.removeFromLeft(36).withSizeKeepingCentre(36, 36));
    footer.removeFromLeft(14);
    progressArea = footer.removeFromRight(juce::jmin(180, footer.getWidth() / 2)).withSizeKeepingCentre(juce::jmin(180, footer.getWidth() / 2), 3);
    footer.removeFromRight(12);
    status.setBounds(footer);
    area.removeFromBottom(14);

    auto knobs = area.removeFromRight(juce::jmax(96, area.getWidth() / 6));
    const int knobHeight = knobs.getHeight() / 3;
    for (auto* k : {&input, &output, &mix}) {
        auto cell = knobs.removeFromTop(knobHeight);
        k->title.setBounds(cell.removeFromTop(16));
        k->slider.setBounds(cell.reduced(6, 2));
    }
    area.removeFromRight(10);

    const int width = area.getWidth() / 3;
    for (auto& s : strips) {
        auto cell = area.removeFromLeft(width).reduced(8, 0);
        s.iconArea = cell.removeFromTop(34).withSizeKeepingCentre(34, 34);
        cell.removeFromTop(10);
        auto buttons = cell.removeFromBottom(34).withSizeKeepingCentre(78, 34);
        s.mute.setBounds(buttons.removeFromLeft(34));
        s.solo.setBounds(buttons.removeFromRight(34));
        cell.removeFromBottom(8);
        const int centre = cell.getCentreX();
        s.fader.setBounds(cell.withSizeKeepingCentre(70, cell.getHeight()));
        s.meterArea = juce::Rectangle<int>(centre + 30, cell.getY() + 4, 3, cell.getHeight() - 30);
    }
}
