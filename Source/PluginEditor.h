#pragma once
#include "PluginProcessor.h"
#include <array>

class AdaptiveTriggerAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AdaptiveTriggerAudioProcessorEditor(AdaptiveTriggerAudioProcessor&);
    ~AdaptiveTriggerAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    class TriggerLamp final : public juce::Component {
        bool active = false;
    public:
        void setActive(bool on) { if(active!=on){ active=on; repaint(); } }
        void paint(juce::Graphics& g) override {
            auto b=getLocalBounds().toFloat().reduced(6.f);
            g.setColour(juce::Colours::black.withAlpha(.6f));
            g.fillEllipse(b.expanded(4.f));
            g.setColour(active?juce::Colour(0xffff3737):juce::Colour(0xff441719));
            g.fillEllipse(b);
            g.setColour(active?juce::Colours::white.withAlpha(.9f):juce::Colours::grey.withAlpha(.4f));
            g.drawEllipse(b,3.f);
        }
    };
    AdaptiveTriggerAudioProcessor& processor;
    TriggerLamp lamp;
    juce::TextButton learnButton{"LEARN"}, resetButton{"RESET"}, folderButton{"FOLDER..."}, fileButton{"LOAD WAV..."}, clearTraceButton{"CLEAR LOG"};
    juce::ToggleButton midiOn{"MIDI OUT"}, sampleOn{"SAMPLE"}, polarity{"POLARITY Ø"}, matchOn{"SPECTRAL MATCH"}, flamMode{"FLAM MODE"}, levelOn{"LEVEL REJECT"};
    juce::ComboBox sampleList;
    juce::Label learnStatus, diagnosticStatus, folderStatus, sampleStatus, effectiveHold;
    juce::Label toleranceLabel,levelStatus,levelRejectStatus;
    juce::Slider levelTolerance;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelToleranceAttachment;
    juce::TextEditor traceView;
    juce::String lastTrace;
    std::array<juce::Slider,8> knobs;
    std::array<juce::Label,8> knobLabels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>,8> knobAttachments;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> midiAttachment, sampleAttachment, polarityAttachment, matchAttachment, flamAttachment, levelAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Array<juce::File> displayedFiles;
    juce::File currentFolder;
    int seenTriggers=0;
    double flashUntil=0.0;
    void timerCallback() override;
    void refreshSamples();
    void chooseFolder();
    void chooseFile();
    void importSample(const juce::File&);
    void setChooserActive(bool);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AdaptiveTriggerAudioProcessorEditor)
};
