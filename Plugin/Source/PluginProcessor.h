// Swell Split - audio processor.
//
// The separation network is far heavier than real time on most CPUs, so the
// plugin works in two steps:
//   1. CAPTURE  - while the host plays, the incoming audio is recorded with its
//                 timeline position (preallocated buffer, audio thread).
//   2. ANALYSE  - a background thread separates the recording into stems.
// Afterwards, whenever the host plays inside the analysed range, the plugin
// plays the stems (voice / reverb / noise) with the user's gains. Mixing the
// stems is trivial, so playback costs almost no CPU and adds no latency.
// Outside the analysed range the input passes through unchanged.
#pragma once

#include <atomic>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/AnalysedTake.h"
#include "swell/SeparationEngine.h"

class SwellSplitProcessor final : public juce::AudioProcessor, private juce::Thread {
public:
    enum class State { idle, capturing, analysing, ready, failed };
    static constexpr double maxCaptureSeconds = 180.0;

    SwellSplitProcessor();
    ~SwellSplitProcessor() override;

    // juce::AudioProcessor
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Swell Split"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // Called from the message thread (editor)
    void startCapture();
    void stopCaptureAndAnalyse();
    void cancelAnalysis();
    void clearTake();

    State getState() const { return state.load(); }
    float getProgress() const { return progress.load(); }
    double getCapturedSeconds() const;
    double getTakeSeconds() const;
    bool isPlayingStems() const { return playingStems.load(); }
    float getMeter(int stem) const { return meters[static_cast<size_t>(stem)].load(); }   ///< 0 voice, 1 reverb, 2 noise (linear peak)
    juce::String getStatusMessage() const;

    juce::AudioProcessorValueTreeState apvts;

private:
    void run() override;   // analysis thread
    juce::File findModel(bool best) const;
    void setMessage(const juce::String&);

    std::atomic<float>* voiceGain; std::atomic<float>* reverbGain; std::atomic<float>* noiseGain;
    std::atomic<float>* voiceMute; std::atomic<float>* reverbMute; std::atomic<float>* noiseMute;
    std::atomic<float>* voiceSolo; std::atomic<float>* reverbSolo; std::atomic<float>* noiseSolo;
    std::atomic<float>* inputGain; std::atomic<float>* outputGain; std::atomic<float>* dryWet; std::atomic<float>* quality;
    juce::AudioProcessorParameter* bypassParam = nullptr;
    std::atomic<float>* bypassValue;

    juce::SmoothedValue<float> stemSmooth[3], inSmooth, outSmooth, wetSmooth;
    std::array<std::atomic<float>, 3> meters{};

    // Capture (written by the audio thread while state == capturing)
    juce::AudioBuffer<float> recordBuffer;
    std::atomic<int> recorded{0};
    std::atomic<std::int64_t> recordStart{0};
    std::atomic<bool> recordHasStart{false};
    double hostSampleRate = 48000.0;

    // Analysis result
    std::atomic<swell::AnalysedTake*> activeTake{nullptr};
    std::vector<std::unique_ptr<swell::AnalysedTake>> ownedTakes;   // message / analysis thread only, under takeLock
    juce::CriticalSection takeLock;
    std::unique_ptr<swell::SeparationEngine> engine;                 // analysis thread only
    int engineQuality = -1;

    std::atomic<State> state{State::idle};
    std::atomic<float> progress{0.0f};
    std::atomic<bool> playingStems{false};
    juce::CriticalSection messageLock;
    juce::String message;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SwellSplitProcessor)
};
