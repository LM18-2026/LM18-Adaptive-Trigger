#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <memory>
#include <cstdint>
#include "TransientDetector.h"
#include "LearnedLevelGate.h"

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
    void finishLearning() { learning.store(false); }
    void resetLearning();
    bool isLearning() const { return learning.load(); }
    int getLearnedCount() const { return learnedCount.load(); }
    int getTriggerCount() const { return triggers.load(); }
    int getCandidateCount() const { return candidates.load(); }
    int getRejectedCount() const { return rejected.load(); }
    float getLastMatch() const { return lastMatch.load(); }
    int getMatchRejectedCount() const { return matchRejected.load(); }
    int getHoldRejectedCount() const { return holdRejected.load(); }
    int getIndividualTemplateCount() const { return individualCount.load(); }
    int getLevelLearnedCount() const { return levelCount.load(); }
    int getLevelRejectedCount() const { return levelRejected.load(); }
    float getLearnedLevelDb() const;
    float getLevelFloorDb();
    bool isLevelGateActive();
    float getEffectiveRetriggerMs();
    juce::String getTraceText() const;
    void clearTrace() { traceFloor.store(traceLatest.load()); }

    void setSampleFolder(const juce::File&);
    juce::File getSampleFolder() const;
    bool loadSample(const juce::File&);
    juce::File getSampleFile() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    static constexpr int fftSize = 1024, bandCount = 16, voiceCount = 8;
    juce::dsp::FFT fft { 10 };
    TransientDetector detector;
    juce::AudioBuffer<float> dryDelay;
    juce::SmoothedValue<float> sampleBlend;
    std::vector<char> pendingOnsets;
    std::array<float, fftSize> featureWindow {};
    std::array<float, fftSize * 2> fftWork {};
    int delayLength=0, delayPosition=0, featureLength=0;
    std::array<std::atomic<float>, bandCount> templateBands {};
    std::array<std::array<std::atomic<float>, bandCount>,8> individualTemplates {};
    std::atomic<int> individualCount { 0 };
    std::array<std::atomic<float>,8> learnedLevels {};
    std::atomic<int> levelCount { 0 },levelRejected { 0 };
    std::atomic<bool> learning { false }, resetRequested { false };
    std::atomic<int> learnedCount { 0 }, triggers { 0 }, candidates { 0 }, rejected { 0 };
    std::atomic<float> lastMatch { 0.0f };
    std::atomic<int> matchRejected { 0 }, holdRejected { 0 };
    std::int64_t processedSamples=0,lastAcceptedSample=-1;
    enum class TraceResult { accepted=1, hold=2, match=3, silent=4, level=5 };
    static constexpr int traceCapacity=24;
    struct TraceSlot {
        std::atomic<int> serial { 0 }, result { 0 };
        std::atomic<float> timeMs { 0.f }, gapMs { -1.f }, match { -1.f }, levelDb { -160.f }, floorDb { lm18::noLevel };
    };
    std::array<TraceSlot,traceCapacity> trace {};
    std::atomic<int> traceLatest { 0 },traceFloor { 0 };
    void recordTrace(TraceResult,float score,float level,float gap,float floorDb=lm18::noLevel);
    double hostSampleRate = 48000.0;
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

    void analyse(int sampleOffset, int channels, juce::MidiBuffer&, const std::shared_ptr<const SampleData>&);
    void trigger(int sampleOffset, float level, juce::MidiBuffer&, const std::shared_ptr<const SampleData>&);
    void renderVoices(juce::AudioBuffer<float>&, int sampleOffset,float wetGain);
    void handleAsyncUpdate() override;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AdaptiveTriggerAudioProcessor)
};
