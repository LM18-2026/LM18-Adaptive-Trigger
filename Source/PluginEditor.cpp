#include "PluginEditor.h"

AdaptiveTriggerAudioProcessorEditor::AdaptiveTriggerAudioProcessorEditor(AdaptiveTriggerAudioProcessor& p)
: juce::AudioProcessorEditor(&p), processor(p)
{
    setSize(780,570);
    addAndMakeVisible(lamp);
    for(auto* b:{&learnButton,&resetButton,&folderButton}) addAndMakeVisible(*b);
    for(auto* b:{&midiOn,&sampleOn,&polarity}) addAndMakeVisible(*b);
    for(auto* l:{&learnStatus,&diagnosticStatus,&folderStatus}) {
        addAndMakeVisible(*l);
        l->setColour(juce::Label::textColourId,juce::Colours::lightgrey);
    }
    addAndMakeVisible(sampleList);
    const char* labels[]={"THRESHOLD","MATCH","RETRIGGER","VOLUME","PITCH","CHANNEL","NOTE"};
    const char* ids[]={"threshold","match","retrigger","volume","pitch","channel","note"};
    for(int i=0;i<7;++i) {
        auto& k=knobs[(size_t)i];
        addAndMakeVisible(k);
        k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle(juce::Slider::TextBoxBelow,false,78,22);
        k.setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(0xff8baacb));
        knobAttachments[(size_t)i]=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.parameters,ids[i],k);
        auto& label=knobLabels[(size_t)i];
        label.setText(labels[i],juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centred);
        label.setColour(juce::Label::textColourId,juce::Colours::lightgrey);
        addAndMakeVisible(label);
    }
    midiAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"midiOn",midiOn);
    sampleAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"sampleOn",sampleOn);
    polarityAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"polarity",polarity);
    learnButton.onClick=[this] { processor.beginLearning(); };
    resetButton.onClick=[this] { processor.resetLearning(); };
    currentFolder=p.getSampleFolder();
    folderButton.onClick=[this] {
        auto initial=currentFolder.isDirectory()?currentFolder:
                     juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        chooser=std::make_unique<juce::FileChooser>("Choose fixed sample folder",initial,juce::String{});
        auto safe=juce::Component::SafePointer<AdaptiveTriggerAudioProcessorEditor>(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,
          [safe](const juce::FileChooser& f) {
            if(safe==nullptr) return;
            auto dir=f.getResult();
            if(dir.isDirectory()) {
                safe->currentFolder=dir;
                safe->processor.setSampleFolder(dir);
                safe->refreshSamples();
            }
          });
    };
    sampleList.onChange=[this] {
        const int index=sampleList.getSelectedId()-1;
        if(juce::isPositiveAndBelow(index,displayedFiles.size()))
            processor.loadSample(displayedFiles.getReference(index));
    };
    refreshSamples();
    seenTriggers=p.getTriggerCount();
    startTimerHz(30);
}

AdaptiveTriggerAudioProcessorEditor::~AdaptiveTriggerAudioProcessorEditor() { stopTimer(); }

void AdaptiveTriggerAudioProcessorEditor::refreshSamples()
{
    sampleList.clear(juce::dontSendNotification);
    displayedFiles.clear();
    if(currentFolder.isDirectory())
        displayedFiles=currentFolder.findChildFiles(juce::File::findFiles,false,"*.wav");
    displayedFiles.sort();
    const auto selected=processor.getSampleFile();
    int selectedId=0;
    for(int i=0;i<displayedFiles.size();++i) {
        sampleList.addItem(displayedFiles.getReference(i).getFileName(),i+1);
        if(displayedFiles.getReference(i)==selected) selectedId=i+1;
    }
    sampleList.setSelectedId(selectedId,juce::dontSendNotification);
    folderStatus.setText(currentFolder.isDirectory()?currentFolder.getFullPathName():"No sample folder selected",juce::dontSendNotification);
}

void AdaptiveTriggerAudioProcessorEditor::timerCallback()
{
    const int count=processor.getTriggerCount();
    if(count!=seenTriggers) {
        seenTriggers=count;
        flashUntil=juce::Time::getMillisecondCounterHiRes()+150.0;
    }
    lamp.setActive(juce::Time::getMillisecondCounterHiRes()<flashUntil);
    learnStatus.setText(processor.isLearning()?"LEARNING "+juce::String(processor.getLearnedCount())+"/8":
                       "LEARNED "+juce::String(processor.getLearnedCount())+"/8",juce::dontSendNotification);
    diagnosticStatus.setText("Candidates: "+juce::String(processor.getCandidateCount())
        +"     Triggers: "+juce::String(count)
        +"     Rejected: "+juce::String(processor.getRejectedCount())
        +"     Match: "+juce::String(processor.getLastMatch(),1)+" %",juce::dontSendNotification);
}

void AdaptiveTriggerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff202327));
    g.setColour(juce::Colours::white);
    g.setFont(22.f);
    g.drawText("LM18 - ADAPTIVE TRIGGER",22,12,580,40,juce::Justification::centredLeft);
    g.setFont(13.f);
    g.drawText("V0.1",700,18,65,30,juce::Justification::centredRight);
    g.setColour(juce::Colour(0xff52565a));
    g.drawRoundedRectangle(16.f,65.f,748.f,250.f,6.f,1.f);
    g.drawRoundedRectangle(16.f,326.f,748.f,91.f,6.f,1.f);
    g.drawRoundedRectangle(16.f,428.f,748.f,126.f,6.f,1.f);
    g.setColour(juce::Colour(0xffaeb9c4));
    g.setFont(13.f);
    g.drawText("DETECTION",28,68,200,20,juce::Justification::centredLeft);
    g.drawText("MIDI OUTPUT",28,330,200,20,juce::Justification::centredLeft);
    g.drawText("SAMPLE PLAYER",28,432,200,20,juce::Justification::centredLeft);
}

void AdaptiveTriggerAudioProcessorEditor::resized()
{
    lamp.setBounds(31,107,130,130);
    learnButton.setBounds(181,108,95,32);
    resetButton.setBounds(287,108,95,32);
    learnStatus.setBounds(395,109,270,30);
    diagnosticStatus.setBounds(178,157,552,32);

    for(int i=0;i<3;++i) {
        const int x=194+i*185;
        knobLabels[(size_t)i].setBounds(x,213,147,20);
        knobs[(size_t)i].setBounds(x+19,233,110,78);
    }
    midiOn.setBounds(30,359,110,30);
    for(int i=5;i<7;++i) {
        const int x=176+(i-5)*159;
        knobLabels[(size_t)i].setBounds(x,344,120,21);
        knobs[(size_t)i].setBounds(x+10,364,100,51);
    }
    sampleOn.setBounds(29,459,105,24);
    polarity.setBounds(140,459,120,24);
    folderButton.setBounds(273,455,110,28);
    folderStatus.setBounds(390,455,358,28);
    sampleList.setBounds(31,497,258,26);
    for(int i=3;i<5;++i) {
        const int x=330+(i-3)*195;
        knobLabels[(size_t)i].setBounds(x,470,140,21);
        knobs[(size_t)i].setBounds(x+20,489,110,64);
    }
}
