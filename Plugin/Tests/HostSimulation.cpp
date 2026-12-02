// Drives the real plugin processor like a host would, without a DAW:
// capture a WAV while "playing", analyse, play the same range again, and check
//   1. unity gains  -> output == input
//   2. voice solo   -> output == the captured voice stem (written to disk)
//
//   SwellSplit_HostSimulation <input.wav> <output_dir>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include "Parameters/Parameters.h"
#include "PluginProcessor.h"

namespace {

struct FakePlayHead final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(playing);
        info.setTimeInSamples(position);
        return info;
    }
    bool playing = false;
    juce::int64 position = 0;
};

void setParam(SwellSplitProcessor& p, const char* id, float value) {
    auto* param = p.apvts.getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

double levelDb(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    double diff = 0.0, ref = 0.0;
    for (int c = 0; c < a.getNumChannels(); ++c)
        for (int i = 0; i < a.getNumSamples(); ++i) {
            const double d = a.getSample(c, i) - b.getSample(c, i);
            diff += d * d;
            ref += static_cast<double>(b.getSample(c, i)) * b.getSample(c, i);
        }
    return 10.0 * std::log10(diff / (ref + 1e-30) + 1e-30);
}

}  // namespace

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI init;
    if (argc < 3) { std::puts("usage: SwellSplit_HostSimulation <input.wav> <output_dir>"); return 2; }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const juce::File inputFile = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
    const juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(inputFile));
    if (reader == nullptr) { std::puts("cannot read the input file"); return 1; }
    const int total = static_cast<int>(reader->lengthInSamples), channels = juce::jmin(2, static_cast<int>(reader->numChannels));
    juce::AudioBuffer<float> source(channels, total);
    reader->read(&source, 0, total, 0, true, true);

    SwellSplitProcessor processor;
    FakePlayHead playHead;
    const int block = 512;
    const juce::int64 timelineStart = 480000;   // the take does not start at zero on the timeline
    const auto layout = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    processor.setPlayHead(&playHead);
    juce::AudioProcessor::BusesLayout buses;
    buses.inputBuses.add(layout);
    buses.outputBuses.add(layout);
    if (!processor.setBusesLayout(buses)) { std::puts("bus layout refused"); return 1; }
    processor.setRateAndBufferSizeDetails(reader->sampleRate, block);
    processor.prepareToPlay(reader->sampleRate, block);

    auto playThrough = [&](juce::AudioBuffer<float>& rendered) {
        rendered.setSize(channels, total);
        juce::MidiBuffer midi;
        playHead.playing = true;
        for (int at = 0; at < total; at += block) {
            const int n = juce::jmin(block, total - at);
            juce::AudioBuffer<float> io(channels, n);
            for (int c = 0; c < channels; ++c) io.copyFrom(c, 0, source, c, at, n);
            playHead.position = timelineStart + at;
            processor.processBlock(io, midi);
            for (int c = 0; c < channels; ++c) rendered.copyFrom(c, at, io, c, 0, n);
        }
        playHead.playing = false;
    };

    juce::AudioBuffer<float> rendered;
    processor.startCapture();
    playThrough(rendered);
    std::printf("capture pass: output vs input %.1f dB, captured %.2f s\n", levelDb(rendered, source), processor.getCapturedSeconds());
    processor.stopCaptureAndAnalyse();

    const double t0 = juce::Time::getMillisecondCounterHiRes();
    while (processor.getState() == SwellSplitProcessor::State::analysing) juce::Thread::sleep(200);
    const double seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    if (processor.getState() != SwellSplitProcessor::State::ready) {
        std::printf("analysis did not finish: %s\n", processor.getStatusMessage().toRawUTF8());
        return 1;
    }
    std::printf("analysis: %.1f s for %.1f s x %d ch\n", seconds, total / reader->sampleRate, channels);

    playThrough(rendered);
    std::printf("unity gains: output vs input %.1f dB, stems used: %s\n", levelDb(rendered, source), processor.isPlayingStems() ? "yes" : "no");

    // Renders the same passage through the plugin with several settings, as a user would hear them.
    namespace id = swell::params;
    outDir.createDirectory();
    juce::WavAudioFormat wav;
    auto reset = [&] {
        for (auto* name : {id::voiceGain, id::reverbGain, id::noiseGain, id::voiceSolo, id::reverbSolo, id::noiseSolo,
                           id::voiceMute, id::reverbMute, id::noiseMute, id::bypass})
            setParam(processor, name, 0.0f);
    };
    auto render = [&](const juce::String& fileName) {
        playThrough(rendered);   // first pass lets the 20 ms gain ramps settle
        playThrough(rendered);
        const juce::File file = outDir.getChildFile(fileName);
        file.deleteFile();
        if (auto stream = file.createOutputStream()) {
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), reader->sampleRate, static_cast<unsigned>(channels), 24, {}, 0));
            if (writer != nullptr) writer->writeFromAudioSampleBuffer(rendered, 0, total);
        }
        std::printf("wrote %s\n", fileName.toRawUTF8());
    };

    reset(); setParam(processor, id::bypass, 1.0f);
    render("1_bypass_original.wav");
    std::printf("bypass: output vs input %.1f dB\n", levelDb(rendered, source));
    reset(); setParam(processor, id::voiceSolo, 1.0f);
    render("2_solo_voice.wav");
    reset(); setParam(processor, id::reverbSolo, 1.0f);
    render("3_solo_reverb.wav");
    reset(); setParam(processor, id::noiseSolo, 1.0f);
    render("4_solo_noise.wav");
    reset(); setParam(processor, id::reverbGain, -24.0f); setParam(processor, id::noiseGain, -30.0f);
    render("6_reglage_fort_reverb-24_bruit-30.wav");
    reset(); setParam(processor, id::reverbGain, -9.0f); setParam(processor, id::noiseGain, -15.0f);
    render("5_reglage_doux_reverb-9_bruit-15.wav");

    // Export / drag-out files, internal preview, and the dropped-file path.
    auto readBack = [&](const juce::File& file, juce::AudioBuffer<float>& into) {
        std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(file));
        if (r == nullptr) return false;
        into.setSize(static_cast<int>(r->numChannels), static_cast<int>(r->lengthInSamples));
        return r->read(&into, 0, static_cast<int>(r->lengthInSamples), 0, true, true);
    };
    using Stem = SwellSplitProcessor::Stem;
    juce::AudioBuffer<float> fileMix, fileVoice, fileReverb, fileNoise, sum;
    const juce::File exportDir = outDir.getChildFile("export");
    const juce::File mixFile = processor.renderStem(Stem::mix, exportDir);
    const bool exported = readBack(mixFile, fileMix) && readBack(processor.renderStem(Stem::voice, exportDir), fileVoice)
                          && readBack(processor.renderStem(Stem::reverb, exportDir), fileReverb)
                          && readBack(processor.renderStem(Stem::noise, exportDir), fileNoise);
    if (!exported) { std::puts("export failed"); return 1; }
    std::printf("exported mix file vs plugin output (same settings): %.1f dB\n", levelDb(fileMix, rendered));
    sum.makeCopyOf(fileVoice);
    for (int c = 0; c < channels; ++c) { sum.addFrom(c, 0, fileReverb, c, 0, total); sum.addFrom(c, 0, fileNoise, c, 0, total); }
    std::printf("exported voice + reverb + noise vs input: %.1f dB\n", levelDb(sum, source));

    {   // preview: the host is stopped, the plugin plays the passage itself
        juce::AudioBuffer<float> previewed(channels, total);
        juce::MidiBuffer midi;
        processor.startPreview();
        for (int at = 0; at < total; at += block) {
            const int n = juce::jmin(block, total - at);
            juce::AudioBuffer<float> io(channels, n);
            io.clear();
            processor.processBlock(io, midi);
            for (int c = 0; c < channels; ++c) previewed.copyFrom(c, at, io, c, 0, n);
        }
        std::printf("preview vs exported mix: %.1f dB, stopped at the end: %s\n", levelDb(previewed, fileMix), processor.isPreviewing() ? "no" : "yes");
    }

    processor.analyseFile(inputFile);   // same audio, dropped as a file
    while (processor.getState() == SwellSplitProcessor::State::analysing) juce::Thread::sleep(200);
    juce::AudioBuffer<float> droppedVoice;
    if (processor.getState() != SwellSplitProcessor::State::ready || !readBack(processor.renderStem(Stem::voice, exportDir.getChildFile("dropped")), droppedVoice)) {
        std::printf("dropped file analysis failed: %s\n", processor.getStatusMessage().toRawUTF8());
        return 1;
    }
    std::printf("dropped file voice vs captured voice: %.1f dB\n", levelDb(droppedVoice, fileVoice));
    {   // preview up to the middle, so the picture shows the meters and the play position
        juce::MidiBuffer midi;
        processor.startPreview();
        for (int at = 0; at < total / 2; at += block) {
            juce::AudioBuffer<float> io(channels, block);
            io.clear();
            processor.processBlock(io, midi);
        }
    }

    // Picture of the real editor, in the state left by the last render.
    if (std::unique_ptr<juce::AudioProcessorEditor> editor{processor.createEditor()}) {
        const juce::Image image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 2.0f);
        const juce::File png = outDir.getChildFile("interface.png");
        png.deleteFile();
        if (auto stream = png.createOutputStream()) juce::PNGImageFormat().writeImageToStream(image, *stream);
        std::printf("wrote interface.png\n");
    }
    // Same editor with another accent colour and a larger window (settings are kept in the plugin state).
    processor.apvts.state.setProperty("accent", 1, nullptr);
    processor.apvts.state.setProperty("uiWidth", 990, nullptr);
    if (std::unique_ptr<juce::AudioProcessorEditor> editor{processor.createEditor()}) {
        std::printf("large editor: %d x %d\n", editor->getWidth(), editor->getHeight());
        const juce::Image image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        const juce::File png = outDir.getChildFile("interface_accent_150.png");
        png.deleteFile();
        if (auto stream = png.createOutputStream()) juce::PNGImageFormat().writeImageToStream(image, *stream);
    }
    return 0;
}
