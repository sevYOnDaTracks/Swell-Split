#include "PluginProcessor.h"

#include "Parameters/Parameters.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include "swell/IsolatorEngine.h"
#include "swell/Resampler.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace {

juce::File moduleDirectory() {
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
}

/// ONNX Runtime is delay-loaded: load OUR copy by full path first, so Windows
/// never picks another onnxruntime.dll (the system ships an older one).
bool loadInferenceRuntime(juce::String& error) {
   #if JUCE_WINDOWS
    static HMODULE handle = nullptr;
    if (handle != nullptr) return true;
    const juce::File dll = moduleDirectory().getChildFile("onnxruntime.dll");
    if (!dll.existsAsFile()) {
        error = "onnxruntime.dll is missing next to the plugin (" + dll.getFullPathName() + ")";
        return false;
    }
    handle = LoadLibraryExW(dll.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (handle == nullptr) {
        error = "onnxruntime.dll could not be loaded (Windows error " + juce::String(static_cast<int>(GetLastError())) + ")";
        return false;
    }
   #else
    juce::ignoreUnused(error);
   #endif
    return true;
}

}  // namespace

SwellSplitProcessor::SwellSplitProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread("Swell Split analysis"),
      apvts(*this, nullptr, "SwellSplit", swell::params::createLayout()) {
    namespace p = swell::params;
    voiceGain = apvts.getRawParameterValue(p::voiceGain);
    reverbGain = apvts.getRawParameterValue(p::reverbGain);
    noiseGain = apvts.getRawParameterValue(p::noiseGain);
    voiceMute = apvts.getRawParameterValue(p::voiceMute);
    reverbMute = apvts.getRawParameterValue(p::reverbMute);
    noiseMute = apvts.getRawParameterValue(p::noiseMute);
    voiceSolo = apvts.getRawParameterValue(p::voiceSolo);
    reverbSolo = apvts.getRawParameterValue(p::reverbSolo);
    noiseSolo = apvts.getRawParameterValue(p::noiseSolo);
    inputGain = apvts.getRawParameterValue(p::inputGain);
    outputGain = apvts.getRawParameterValue(p::outputGain);
    dryWet = apvts.getRawParameterValue(p::dryWet);
    quality = apvts.getRawParameterValue(p::quality);
    bypassValue = apvts.getRawParameterValue(p::bypass);
    bypassParam = apvts.getParameter(p::bypass);
}

SwellSplitProcessor::~SwellSplitProcessor() {
    stopThread(15000);
    activeTake.store(nullptr);
}

bool SwellSplitProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void SwellSplitProcessor::prepareToPlay(double sampleRate, int) {
    const int channels = juce::jlimit(1, 2, getTotalNumInputChannels());
    const int capacity = static_cast<int>(maxCaptureSeconds * sampleRate);
    {
        const juce::ScopedLock lock(takeLock);   // the analysis thread copies the recording under this lock
        if (sampleRate != hostSampleRate || recordBuffer.getNumChannels() != channels || recordBuffer.getNumSamples() != capacity) {
            if (state.load() == State::capturing) state.store(State::idle);
            recorded.store(0);
            recordHasStart.store(false);
            recordBuffer.setSize(channels, capacity, false, true, false);
        }
        hostSampleRate = sampleRate;
    }
    const double ramp = 0.02;
    for (auto& s : stemSmooth) s.reset(sampleRate, ramp);
    inSmooth.reset(sampleRate, ramp);
    outSmooth.reset(sampleRate, ramp);
    wetSmooth.reset(sampleRate, ramp);
    auto gain = [](std::atomic<float>* db) { return juce::Decibels::decibelsToGain(db->load()); };
    stemSmooth[0].setCurrentAndTargetValue(gain(voiceGain));
    stemSmooth[1].setCurrentAndTargetValue(gain(reverbGain));
    stemSmooth[2].setCurrentAndTargetValue(gain(noiseGain));
    inSmooth.setCurrentAndTargetValue(gain(inputGain));
    outSmooth.setCurrentAndTargetValue(gain(outputGain));
    wetSmooth.setCurrentAndTargetValue(dryWet->load() / 100.0f);
}

void SwellSplitProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    const juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int channels = juce::jmin(getTotalNumInputChannels(), buffer.getNumChannels(), 2);
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear(c, 0, numSamples);

    // Host position
    bool playing = false, hasPosition = false;
    std::int64_t position = 0;
    if (auto* playHead = getPlayHead())
        if (const auto info = playHead->getPosition()) {
            playing = info->getIsPlaying();
            if (const auto samples = info->getTimeInSamples()) { position = *samples; hasPosition = true; }
        }

    // 1. Capture: contiguous blocks only, into the preallocated buffer (no allocation, no lock).
    if (state.load(std::memory_order_relaxed) == State::capturing && playing && hasPosition) {
        const int done = recorded.load(std::memory_order_relaxed);
        if (!recordHasStart.load(std::memory_order_relaxed)) {
            recordStart.store(position);
            recordHasStart.store(true);
        }
        if (position == recordStart.load(std::memory_order_relaxed) + done) {
            const int room = juce::jmin(numSamples, recordBuffer.getNumSamples() - done);
            if (room > 0) {
                for (int c = 0; c < juce::jmin(channels, recordBuffer.getNumChannels()); ++c)
                    recordBuffer.copyFrom(c, done, buffer, c, 0, room);
                recorded.store(done + room);
            }
        }
    }

    if (bypassValue->load() > 0.5f) {
        playingStems.store(false, std::memory_order_relaxed);
        return;
    }

    // 2. Targets
    const bool anySolo = voiceSolo->load() > 0.5f || reverbSolo->load() > 0.5f || noiseSolo->load() > 0.5f;
    auto target = [anySolo](std::atomic<float>* db, std::atomic<float>* mute, std::atomic<float>* solo) {
        if (mute->load() > 0.5f || (anySolo && solo->load() < 0.5f)) return 0.0f;
        const float value = db->load();
        return value <= swell::params::stemGainMinDb + 0.05f ? 0.0f : juce::Decibels::decibelsToGain(value);
    };
    stemSmooth[0].setTargetValue(target(voiceGain, voiceMute, voiceSolo));
    stemSmooth[1].setTargetValue(target(reverbGain, reverbMute, reverbSolo));
    stemSmooth[2].setTargetValue(target(noiseGain, noiseMute, noiseSolo));
    inSmooth.setTargetValue(juce::Decibels::decibelsToGain(inputGain->load()));
    outSmooth.setTargetValue(juce::Decibels::decibelsToGain(outputGain->load()));
    wetSmooth.setTargetValue(dryWet->load() / 100.0f);

    // 3. Playback: stems where the timeline is analysed, the live input elsewhere.
    const swell::AnalysedTake* take = activeTake.load(std::memory_order_acquire);
    const bool preview = previewing.load(std::memory_order_relaxed) && take != nullptr;
    const bool usable = take != nullptr && take->sampleRate == hostSampleRate
                        && (preview || (take->timelineBound && playing && hasPosition));
    const std::int64_t offset = !usable ? 0 : preview ? previewPosition.load(std::memory_order_relaxed) : position - take->startSample;
    const int takeChannels = usable ? take->numChannels() : 0;
    float peak[3] = {0.0f, 0.0f, 0.0f};
    bool usedStems = false;

    for (int i = 0; i < numSamples; ++i) {
        const float gv = stemSmooth[0].getNextValue(), gr = stemSmooth[1].getNextValue(), gn = stemSmooth[2].getNextValue();
        const float gin = inSmooth.getNextValue(), gout = outSmooth.getNextValue(), wet = wetSmooth.getNextValue();
        const std::int64_t at = offset + i;
        if (usable && at >= 0 && at < take->numSamples) {
            usedStems = true;
            const auto index = static_cast<size_t>(at);
            for (int c = 0; c < channels; ++c) {
                const auto tc = static_cast<size_t>(juce::jmin(c, takeChannels - 1));
                const float in = take->input[tc][index];
                const float v = take->voice[tc][index], nz = take->noise[tc][index];
                const float rv = in - v - nz;
                const float sv = gv * v, sr = gr * rv, sn = gn * nz;
                peak[0] = juce::jmax(peak[0], std::abs(sv));
                peak[1] = juce::jmax(peak[1], std::abs(sr));
                peak[2] = juce::jmax(peak[2], std::abs(sn));
                buffer.setSample(c, i, gout * gin * (wet * (sv + sr + sn) + (1.0f - wet) * in));
            }
        } else {
            for (int c = 0; c < channels; ++c) buffer.setSample(c, i, gout * gin * buffer.getSample(c, i));
        }
    }
    for (size_t s = 0; s < 3; ++s) meters[s].store(peak[s], std::memory_order_relaxed);
    playingStems.store(usedStems, std::memory_order_relaxed);
    playPosition.store(usedStems ? static_cast<float>(static_cast<double>(offset + numSamples) / take->numSamples) : -1.0f,
                       std::memory_order_relaxed);
    if (preview) {
        const std::int64_t next = offset + numSamples;
        previewPosition.store(next, std::memory_order_relaxed);
        if (!usable || next >= take->numSamples) previewing.store(false, std::memory_order_relaxed);
    }
}

// ---------------------------------------------------------------- capture / analysis control (message thread)

void SwellSplitProcessor::startCapture() {
    if (state.load() == State::analysing) return;
    recorded.store(0);
    recordHasStart.store(false);
    setMessage({});
    state.store(State::capturing);
}

void SwellSplitProcessor::stopCaptureAndAnalyse() {
    if (state.load() != State::capturing) return;
    if (recorded.load() < static_cast<int>(0.5 * hostSampleRate)) {
        state.store(State::idle);
        setMessage("Nothing captured: start playback in the host while capturing.");
        return;
    }
    progress.store(0.0f);
    state.store(State::analysing);
    startThread();
}

void SwellSplitProcessor::cancelAnalysis() {
    if (state.load() == State::analysing) signalThreadShouldExit();
}

void SwellSplitProcessor::analyseFile(const juce::File& file) {
    const State now = state.load();
    if (now == State::analysing || now == State::capturing || isThreadRunning()) return;
    pendingFile = file;
    previewing.store(false);
    progress.store(0.0f);
    setMessage({});
    state.store(State::analysing);
    startThread();
}

void SwellSplitProcessor::startPreview() {
    if (activeTake.load() == nullptr) return;
    previewPosition.store(0);
    previewing.store(true);
}

void SwellSplitProcessor::stopPreview() { previewing.store(false); }

bool SwellSplitProcessor::getOverview(std::vector<float>& original, std::vector<float>& voice) const {
    if (const auto* take = activeTake.load()) {
        original = take->peakInput;
        voice = take->peakVoice;
        return true;
    }
    // While capturing: what has been recorded so far (display only, read without a lock).
    voice.clear();
    const int count = recorded.load();
    if (state.load() != State::capturing || count <= 0) { original.clear(); return false; }
    original.assign(static_cast<size_t>(overviewColumns), 0.0f);
    const int step = juce::jmax(1, count / (overviewColumns * 64));
    for (int c = 0; c < recordBuffer.getNumChannels(); ++c) {
        const float* data = recordBuffer.getReadPointer(c);
        for (int i = 0; i < count; i += step) {
            const auto column = static_cast<size_t>(static_cast<juce::int64>(i) * overviewColumns / count);
            original[column] = juce::jmax(original[column], std::abs(data[i]));
        }
    }
    return true;
}

juce::File SwellSplitProcessor::renderStem(Stem stem, const juce::File& directory) const {
    const juce::ScopedLock lock(takeLock);   // keeps the take alive while it is written
    const auto* take = activeTake.load();
    if (take == nullptr || !directory.createDirectory()) return {};
    const int channels = take->numChannels(), count = take->numSamples;
    juce::AudioBuffer<float> out(channels, count);

    const bool anySolo = voiceSolo->load() > 0.5f || reverbSolo->load() > 0.5f || noiseSolo->load() > 0.5f;
    auto gain = [anySolo](std::atomic<float>* db, std::atomic<float>* mute, std::atomic<float>* solo) {
        if (mute->load() > 0.5f || (anySolo && solo->load() < 0.5f)) return 0.0f;
        const float value = db->load();
        return value <= swell::params::stemGainMinDb + 0.05f ? 0.0f : juce::Decibels::decibelsToGain(value);
    };
    float gv = 0.0f, gr = 0.0f, gn = 0.0f, wet = 1.0f, level = 1.0f;
    const char* suffix = "mix";
    switch (stem) {
        case Stem::mix:
            gv = gain(voiceGain, voiceMute, voiceSolo);
            gr = gain(reverbGain, reverbMute, reverbSolo);
            gn = gain(noiseGain, noiseMute, noiseSolo);
            wet = dryWet->load() / 100.0f;
            level = juce::Decibels::decibelsToGain(inputGain->load() + outputGain->load());
            break;
        case Stem::voice:  gv = 1.0f; suffix = "voice"; break;
        case Stem::reverb: gr = 1.0f; suffix = "reverb"; break;
        case Stem::noise:  gn = 1.0f; suffix = "noise"; break;
    }
    for (int c = 0; c < channels; ++c) {
        const auto ch = static_cast<size_t>(c);
        float* dest = out.getWritePointer(c);
        for (int i = 0; i < count; ++i) {
            const auto at = static_cast<size_t>(i);
            const float in = take->input[ch][at], v = take->voice[ch][at], nz = take->noise[ch][at];
            dest[i] = level * (wet * (gv * v + gr * (in - v - nz) + gn * nz) + (1.0f - wet) * in);
        }
    }

    const juce::File file = directory.getChildFile(juce::File::createLegalFileName(juce::String(take->name) + " - " + suffix + ".wav"));
    file.deleteFile();
    juce::WavAudioFormat wav;
    if (auto stream = file.createOutputStream()) {
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), take->sampleRate, static_cast<unsigned>(channels), 32, {}, 0));
        if (writer != nullptr) {
            stream.release();   // the writer owns the stream now
            if (writer->writeFromAudioSampleBuffer(out, 0, count)) return file;
        }
    }
    return {};
}

void SwellSplitProcessor::clearTake() {
    previewing.store(false);
    activeTake.store(nullptr);   // the take itself is freed later, never while the audio thread may read it
    if (state.load() == State::ready) state.store(State::idle);
}

double SwellSplitProcessor::getCapturedSeconds() const { return recorded.load() / hostSampleRate; }

double SwellSplitProcessor::getTakeSeconds() const {
    const auto* take = activeTake.load();
    return take != nullptr ? take->numSamples / take->sampleRate : 0.0;
}

juce::String SwellSplitProcessor::getStatusMessage() const {
    const juce::ScopedLock lock(messageLock);
    return message;
}

void SwellSplitProcessor::setMessage(const juce::String& text) {
    const juce::ScopedLock lock(messageLock);
    message = text;
}

juce::File SwellSplitProcessor::findModel(bool best) const {
    const juce::String name = best ? "voice_isolator_offline.onnx" : "voice_isolator_offline_int8.onnx";
    const juce::File dir = moduleDirectory();
    juce::Array<juce::File> candidates{dir.getSiblingFile("Resources").getChildFile(name), dir.getChildFile(name),
                                       dir.getChildFile("models").getChildFile(name)};
    const juce::String env = juce::SystemStats::getEnvironmentVariable("SWELL_SPLIT_MODELS", {});
    if (env.isNotEmpty()) candidates.add(juce::File(env).getChildFile(name));
    for (const auto& f : candidates)
        if (f.existsAsFile()) return f;
    return {};
}

// ---------------------------------------------------------------- analysis thread

void SwellSplitProcessor::run() {
    auto take = std::make_unique<swell::AnalysedTake>();
    const juce::File file = std::exchange(pendingFile, juce::File());
    if (file != juce::File()) {
        // A dropped file: read it and bring it to the host rate, so it can be previewed and exported as is.
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader == nullptr || reader->lengthInSamples <= 0) {
            setMessage("Cannot read " + file.getFileName());
            state.store(activeTake.load() != nullptr ? State::ready : State::failed);
            return;
        }
        const int length = static_cast<int>(juce::jmin<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(maxFileSeconds * reader->sampleRate)));
        const int channels = juce::jmin(2, static_cast<int>(reader->numChannels));
        juce::AudioBuffer<float> audio(channels, length);
        reader->read(&audio, 0, length, 0, true, true);
        take->sampleRate = hostSampleRate;
        take->timelineBound = false;
        take->name = file.getFileNameWithoutExtension().toStdString();
        for (int c = 0; c < channels; ++c)
            take->input.push_back(swell::resample(audio.getReadPointer(c), static_cast<size_t>(length), reader->sampleRate, take->sampleRate));
        take->numSamples = static_cast<int>(take->input.front().size());
    } else {
        wait(60);   // let the audio thread finish the block it was recording
        const juce::ScopedLock lock(takeLock);
        take->sampleRate = hostSampleRate;
        take->startSample = recordStart.load();
        take->numSamples = recorded.load();
        for (int c = 0; c < recordBuffer.getNumChannels(); ++c)
            take->input.emplace_back(recordBuffer.getReadPointer(c), recordBuffer.getReadPointer(c) + take->numSamples);
    }

    try {
        const int wanted = static_cast<int>(quality->load() + 0.5f);
        if (engine == nullptr || engineQuality != wanted) {
            juce::String error;
            if (!loadInferenceRuntime(error)) throw std::runtime_error(error.toStdString());
            const juce::File model = findModel(wanted == 1);
            if (!model.existsAsFile()) throw std::runtime_error("model file not found next to the plugin (Resources folder)");
            swell::IsolatorEngineConfig config;
           #if JUCE_WINDOWS
            config.modelPath = std::filesystem::path(model.getFullPathName().toWideCharPointer());
           #else
            config.modelPath = std::filesystem::path(model.getFullPathName().toStdString());
           #endif
            engine = std::make_unique<swell::IsolatorEngine>(config);
            engineQuality = wanted;
        }
        const int channels = take->numChannels();
        for (int c = 0; c < channels; ++c) {
            swell::Stems stems;
            const bool finished = engine->separate(take->input[static_cast<size_t>(c)].data(), static_cast<size_t>(take->numSamples),
                                                   take->sampleRate, stems, [&](float p) {
                                                       progress.store((static_cast<float>(c) + p) / static_cast<float>(channels));
                                                       return !threadShouldExit();
                                                   });
            if (!finished || threadShouldExit()) {
                state.store(activeTake.load() != nullptr ? State::ready : State::idle);
                setMessage("Analysis cancelled.");
                return;
            }
            take->voice.push_back(std::move(stems.voice));
            take->noise.push_back(std::move(stems.noise));
        }
    } catch (const std::exception& e) {
        setMessage(juce::String("Analysis failed: ") + e.what());
        state.store(State::failed);
        return;
    }

    take->peakInput = swell::AnalysedTake::overview(take->input, take->numSamples, overviewColumns);
    take->peakVoice = swell::AnalysedTake::overview(take->voice, take->numSamples, overviewColumns);
    previewing.store(false);
    {
        const juce::ScopedLock lock(takeLock);
        activeTake.store(take.get(), std::memory_order_release);
        ownedTakes.push_back(std::move(take));
        // Keep the previous take alive too: the audio thread may still be inside a block that reads it.
        while (ownedTakes.size() > 2) ownedTakes.erase(ownedTakes.begin());
    }
    progress.store(1.0f);
    setMessage({});
    state.store(State::ready);
}

// ---------------------------------------------------------------- state

void SwellSplitProcessor::getStateInformation(juce::MemoryBlock& destination) {
    if (const auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, destination);
}

void SwellSplitProcessor::setStateInformation(const void* data, int size) {
    if (const auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(apvts.state.getType())) apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* SwellSplitProcessor::createEditor() { return new SwellSplitEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SwellSplitProcessor(); }
