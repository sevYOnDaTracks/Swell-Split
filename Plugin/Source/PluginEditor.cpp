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

SwellSplitView::SwellSplitView(SwellSplitProcessor& p)
    : processor(p),
      strips{StemStrip{"Voice", icons::voice()}, StemStrip{"Reverb", icons::reverb()}, StemStrip{"Noise", icons::noise()}},
      captureButton("Capture", icons::record()), playButton("Play", icons::play()), clearButton("Clear", icons::trash()),
      exportButton("Export", icons::exportFiles()), bypassButton("Bypass", icons::power()), settingsButton("Settings", icons::gear()) {
    namespace id = swell::params;
    setLookAndFeel(&look);
    logo = juce::ImageCache::getFromMemory(BinaryData::swellmark_png, BinaryData::swellmark_pngSize);

    waveform.setTooltip("Drop an audio file here. Once analysed, drag from here to your host to get the result.");
    waveform.onDragOut = [this] { dragOut(Stem::mix, &waveform); };
    addAndMakeVisible(waveform);

    setupStrip(strips[0], Stem::voice, "Voice", id::voiceGain, id::voiceMute, id::voiceSolo);
    setupStrip(strips[1], Stem::reverb, "Reverb", id::reverbGain, id::reverbMute, id::reverbSolo);
    setupStrip(strips[2], Stem::noise, "Noise", id::noiseGain, id::noiseMute, id::noiseSolo);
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
    playButton.setFilledWhenOn(false);
    playButton.onClick = [this] { processor.isPreviewing() ? processor.stopPreview() : processor.startPreview(); };
    clearButton.setTooltip("Forget the analysed passage");
    clearButton.onClick = [this] { processor.clearTake(); };
    exportButton.setTooltip("Export the result and the three stems to a folder");
    exportButton.onClick = [this] { exportAll(); };

    bypassButton.setClickingTogglesState(true);
    bypassButton.setTooltip("Bypass");
    bypassAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, id::bypass, bypassButton);

    settingsButton.setFilledWhenOn(false);
    settingsButton.setTooltip("Settings: colour, size, quality");
    settingsButton.onClick = [this] { showSettings(); };

    status.setJustificationType(juce::Justification::centredLeft);
    status.setColour(juce::Label::textColourId, pal::white);
    status.setFont(juce::FontOptions(14.0f));

    for (auto* c : std::initializer_list<juce::Component*>{&captureButton, &playButton, &clearButton, &exportButton, &bypassButton, &settingsButton, &status})
        addAndMakeVisible(c);

    applyAccent(static_cast<int>(processor.apvts.state.getProperty("accent", 0)));
    setSize(designWidth, designHeight);
    startTimerHz(20);
    timerCallback();
}

SwellSplitView::~SwellSplitView() { setLookAndFeel(nullptr); }

void SwellSplitView::setupStrip(StemStrip& s, Stem stem, const juce::String& name, const char* gainId, const char* muteId, const char* soloId) {
    quietTextBox(s.fader);
    s.fader.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
    s.fader.setTooltip(name);
    s.handle.setTooltip(name + ": drag to your host to get this stem alone");
    s.handle.onDragOut = [this, stem, &s] { dragOut(stem, &s.handle); };
    s.mute.setClickingTogglesState(true);
    s.solo.setClickingTogglesState(true);
    s.mute.setTooltip("Mute " + name.toLowerCase());
    s.solo.setTooltip("Solo " + name.toLowerCase());
    s.mute.setIconColour(pal::dim);
    s.solo.setIconColour(pal::dim);
    s.faderAttachment = std::make_unique<APVTS::SliderAttachment>(processor.apvts, gainId, s.fader);
    s.muteAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, muteId, s.mute);
    s.soloAttachment = std::make_unique<APVTS::ButtonAttachment>(processor.apvts, soloId, s.solo);
    for (auto* c : std::initializer_list<juce::Component*>{&s.handle, &s.fader, &s.mute, &s.solo}) addAndMakeVisible(c);
}

void SwellSplitView::setupKnob(Knob& k, const juce::String& name, const juce::String& tooltip, const char* id) {
    k.title.setText(name, juce::dontSendNotification);
    k.title.setJustificationType(juce::Justification::centred);
    quietTextBox(k.slider);
    k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 16);
    k.slider.setTooltip(tooltip);
    k.attachment = std::make_unique<APVTS::SliderAttachment>(processor.apvts, id, k.slider);
    addAndMakeVisible(k.title);
    addAndMakeVisible(k.slider);
}

// ---------------------------------------------------------------- files in and out

juce::File SwellSplitView::dragFolder() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Swell Split");
}

void SwellSplitView::dragOut(Stem stem, juce::Component* source) {
    const juce::File file = processor.renderStem(stem, dragFolder());
    if (!file.existsAsFile()) { showNotice("Nothing to drag yet"); return; }
    draggingOut = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false, source, [this] { draggingOut = false; });
}

void SwellSplitView::exportAll() {
    if (!processor.hasTake()) return;
    chooser = std::make_unique<juce::FileChooser>("Export to folder", juce::File::getSpecialLocation(juce::File::userMusicDirectory));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& fc) {
        const juce::File folder = fc.getResult();
        if (folder == juce::File()) return;
        int written = 0;
        for (Stem stem : {Stem::mix, Stem::voice, Stem::reverb, Stem::noise})
            if (processor.renderStem(stem, folder).existsAsFile()) ++written;
        showNotice(written == 4 ? "4 files exported" : "Export failed");
    });
}

bool SwellSplitView::isInterestedInFileDrag(const juce::StringArray& files) {
    if (draggingOut || files.isEmpty()) return false;   // not our own outgoing drag
    return juce::File(files[0]).hasFileExtension("wav;aif;aiff;flac;mp3;ogg");
}

void SwellSplitView::filesDropped(const juce::StringArray& files, int, int) {
    waveform.setHighlight(false);
    if (!files.isEmpty()) processor.analyseFile(juce::File(files[0]));
}

void SwellSplitView::showNotice(const juce::String& text) {
    notice = text;
    noticeTicks = 60;   // about 3 seconds
}

// ---------------------------------------------------------------- settings

void SwellSplitView::applyAccent(int index) {
    accentIndex = juce::jlimit(0, swell::ui::numAccentChoices - 1, index);
    look.setColour(swell::ui::accentColourId, juce::Colour(swell::ui::accentChoices[accentIndex].argb));
    processor.apvts.state.setProperty("accent", accentIndex, nullptr);
    repaint();
}

void SwellSplitView::showSettings() {
    enum { colourBase = 100, sizeBase = 200, qualityBase = 300 };
    auto* quality = processor.apvts.getParameter(swell::params::quality);
    const bool best = quality->getValue() > 0.5f;
    const bool analysing = processor.getState() == SwellSplitProcessor::State::analysing;

    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addSectionHeader("Colour");
    for (int i = 0; i < swell::ui::numAccentChoices; ++i)
        menu.addColouredItem(colourBase + i, swell::ui::accentChoices[i].name, juce::Colour(swell::ui::accentChoices[i].argb), true, i == accentIndex);
    menu.addSectionHeader("Size");
    for (int percent : {75, 100, 125, 150, 200})
        menu.addItem(sizeBase + percent, juce::String(percent) + " %");
    menu.addSectionHeader("Quality");
    menu.addItem(qualityBase, "Fast", !analysing, !best);
    menu.addItem(qualityBase + 1, "Best (slower)", !analysing, best);

    juce::Component::SafePointer<SwellSplitView> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&settingsButton).withParentComponent(this), [safe, quality](int result) {
        if (safe == nullptr || result == 0) return;
        if (result >= qualityBase) {
            quality->beginChangeGesture();
            quality->setValueNotifyingHost(result == qualityBase + 1 ? 1.0f : 0.0f);
            quality->endChangeGesture();
        } else if (result >= sizeBase) {
            if (safe->onSizeChosen) safe->onSizeChosen(result - sizeBase);
        } else {
            safe->applyAccent(result - colourBase);
        }
    });
}

// ---------------------------------------------------------------- refresh

void SwellSplitView::timerCallback() {
    using State = SwellSplitProcessor::State;
    const State state = processor.getState();
    const bool take = processor.hasTake(), previewing = processor.isPreviewing();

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
    if (noticeTicks > 0) { --noticeTicks; line = notice; }
    if (status.getText() != line) status.setText(line, juce::dontSendNotification);

    if (firstTick || state != shownState || take != shownTake || previewing != shownPreview) {
        captureButton.setIcon(state == State::capturing ? icons::stop() : state == State::analysing ? icons::cancel() : icons::record());
        captureButton.setIconColour(state == State::analysing ? pal::white : pal::alert);
        captureButton.setTooltip(state == State::capturing ? "Stop and analyse" : state == State::analysing ? "Cancel the analysis"
                                                           : "Capture: press, then play the passage in your host");
        playButton.setIcon(previewing ? icons::stop() : icons::play());
        playButton.setTooltip(previewing ? "Stop" : "Listen to the analysed passage");
        playButton.setEnabled(take);
        clearButton.setEnabled(take && state != State::analysing);
        exportButton.setEnabled(take);
        waveform.setCanDrag(take);
        for (auto& s : strips) s.handle.setCanDrag(take);

        // Overview: final once analysed, empty when nothing is held.
        if (take != shownTake || firstTick || (state != shownState && state != State::capturing)) {
            std::vector<float> original, voice;
            if (processor.getOverview(original, voice)) waveform.setData(std::move(original), std::move(voice));
            else waveform.clear();
        }
        shownState = state; shownTake = take; shownPreview = previewing; firstTick = false;
    }
    if (state == State::capturing && ++overviewTicks >= 5) {   // live picture of what is being recorded
        overviewTicks = 0;
        std::vector<float> original, voice;
        if (processor.getOverview(original, voice)) waveform.setData(std::move(original), std::move(voice));
    }
    waveform.setPlayPosition(processor.isPlayingStems() ? processor.getPlayPosition() : -1.0f);

    const float newProgress = state == State::analysing ? processor.getProgress() : 0.0f;
    if (newProgress != progress) { progress = newProgress; repaint(progressArea); }

    for (auto& s : strips) {
        s.handle.setDimmed(s.mute.getToggleState());
        const auto index = static_cast<int>(&s - strips);
        const float level = processor.isPlayingStems() ? processor.getMeter(index) : 0.0f;
        const float next = juce::jmax(level, s.meter * 0.85f);
        if (next != s.meter) { s.meter = next; repaint(s.meterArea); }
    }
}

void SwellSplitView::paint(juce::Graphics& g) {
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

    for (auto& s : strips) {
        const auto area = s.meterArea.toFloat();
        g.setColour(pal::line);
        g.fillRoundedRectangle(area, 1.5f);
        const float db = juce::Decibels::gainToDecibels(s.meter, -60.0f);
        const float fraction = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 66.0f);
        g.setColour(s.meter > 1.0f ? pal::alert : findColour(swell::ui::accentColourId));
        g.fillRoundedRectangle(juce::Rectangle<float>(area).removeFromBottom(area.getHeight() * fraction), 1.5f);
    }

    if (progress > 0.0f) {   // analysis progress: a thin line
        const auto area = progressArea.toFloat();
        g.setColour(pal::line);
        g.fillRoundedRectangle(area, 1.5f);
        g.setColour(findColour(swell::ui::accentColourId));
        g.fillRoundedRectangle(area.withWidth(area.getWidth() * progress), 1.5f);
    }
}

void SwellSplitView::resized() {
    auto area = getLocalBounds().reduced(20, 16);

    headerArea = area.removeFromTop(48);
    auto headerButtons = headerArea;
    bypassButton.setBounds(headerButtons.removeFromRight(36).withSizeKeepingCentre(36, 36));
    headerButtons.removeFromRight(10);
    settingsButton.setBounds(headerButtons.removeFromRight(36).withSizeKeepingCentre(36, 36));
    area.removeFromTop(14);

    waveform.setBounds(area.removeFromTop(juce::jmax(76, area.getHeight() / 6)));
    area.removeFromTop(18);

    auto footer = area.removeFromBottom(44);
    captureButton.setBounds(footer.removeFromLeft(44));
    for (auto* b : {&playButton, &clearButton, &exportButton}) {
        footer.removeFromLeft(10);
        b->setBounds(footer.removeFromLeft(36).withSizeKeepingCentre(36, 36));
    }
    footer.removeFromLeft(14);
    const int barWidth = juce::jmin(160, footer.getWidth() / 2);
    progressArea = footer.removeFromRight(barWidth).withSizeKeepingCentre(barWidth, 3);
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
        s.handle.setBounds(cell.removeFromTop(36).withSizeKeepingCentre(130, 36));
        cell.removeFromTop(8);
        auto buttons = cell.removeFromBottom(34).withSizeKeepingCentre(78, 34);
        s.mute.setBounds(buttons.removeFromLeft(34));
        s.solo.setBounds(buttons.removeFromRight(34));
        cell.removeFromBottom(8);
        const int centre = cell.getCentreX();
        s.fader.setBounds(cell.withSizeKeepingCentre(70, cell.getHeight()));
        s.meterArea = juce::Rectangle<int>(centre + 30, cell.getY() + 4, 3, cell.getHeight() - 30);
    }
}

// ---------------------------------------------------------------- the window: scales the view

SwellSplitEditor::SwellSplitEditor(SwellSplitProcessor& p) : AudioProcessorEditor(p), owner(p), view(p) {
    const int w = SwellSplitView::designWidth, h = SwellSplitView::designHeight;
    // Read the saved size first: making the window resizable already calls resized().
    const int saved = juce::jlimit(w * 7 / 10, w * 2, static_cast<int>(owner.apvts.state.getProperty("uiWidth", w)));
    addAndMakeVisible(view);
    view.onSizeChosen = [this, w, h](int percent) { setSize(w * percent / 100, h * percent / 100); };
    setResizable(true, true);
    setResizeLimits(w * 7 / 10, h * 7 / 10, w * 2, h * 2);
    if (auto* constrainer = getConstrainer()) constrainer->setFixedAspectRatio(static_cast<double>(w) / h);
    setSize(saved, saved * h / w);
}

void SwellSplitEditor::resized() {
    if (getWidth() <= 0) return;
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(SwellSplitView::designWidth);
    view.setTransform(juce::AffineTransform::scale(scale));
    view.setBounds(0, 0, SwellSplitView::designWidth, SwellSplitView::designHeight);
    owner.apvts.state.setProperty("uiWidth", getWidth(), nullptr);
}
