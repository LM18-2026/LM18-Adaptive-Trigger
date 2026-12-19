#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <memory>

class AdaptiveTriggerAudioProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    AdaptiveTriggerAudioProcessor();
    ~AdaptiveTriggerAudioProcessor() override = default;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "LM18 - Adaptive Trigger"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    void beginLearning();
    void resetLearning();
    bool isLearning() const { return learning.load(); }
    int getLearnedCount() const { return learnedCount.load(); }
    int getTriggerCount() const { return triggers.load(); }
    int getCandidateCount() const { return candidates.load(); }
    int getRejectedCount() const { return rejected.load(); }
    float getLastMatch() const { return lastMatch.load(); }

    void setSampleFolder(const juce::File&);
    juce::File getSampleFolder() const;
    bool loadSample(const juce::File&);
    juce::File getSampleFile() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    static constexpr int fftSize = 1024, hopSize = 256, bandCount = 16, voiceCount = 8;
    juce::dsp::FFT fft { 10 };
    juce::dsp::WindowingFunction<float> fftWindow { fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, fftSize> circular {};
    std::array<float, fftSize * 2> fftWork {};
    std::array<float, bandCount> previousBands {};
    std::array<std::atomic<float>, bandCount> templateBands {};
    std::atomic<bool> learning { false }, resetRequested { false };
    std::atomic<int> learnedCount { 0 }, triggers { 0 }, candidates { 0 }, rejected { 0 };
    std::atomic<float> lastMatch { 0.0f };
    int circularPosition = 0, hopPosition = 0, retriggerSamples = 0;
    float previousRms = 0.0f;
    double hostSampleRate = 48000.0;
    float peakScale = 1.0f;
    int noteOffCountdown = -1;
    int activeNote = 38, activeChannel = 1;

    struct SampleData
    {
        juce::AudioBuffer<float> audio;
        double sourceRate = 48000.0;
    };
    struct Voice
    {
        std::shared_ptr<const SampleData> data;
        double position = 0.0, increment = 1.0;
        float gain = 1.0f;
    };
    std::array<Voice, voiceCount> voices;
    size_t nextVoice = 0;
    std::shared_ptr<const SampleData> sampleAudio;
    juce::AudioFormatManager audioFormats;
    juce::String folderPath, filePath;
    juce::CriticalSection filePathLock;

    void analyse(int sampleOffset, juce::MidiBuffer&, const std::shared_ptr<const SampleData>&);
    void trigger(int sampleOffset, float level, juce::MidiBuffer&, const std::shared_ptr<const SampleData>&);
    void renderVoices(juce::AudioBuffer<float>&, int sampleOffset);
    void handleAsyncUpdate() override;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AdaptiveTriggerAudioProcessor)
};
