#include "PluginEditor.h"

AdaptiveTriggerAudioProcessorEditor::AdaptiveTriggerAudioProcessorEditor(AdaptiveTriggerAudioProcessor& p)
: juce::AudioProcessorEditor(&p), processor(p)
{
    setSize(780,895);
    addAndMakeVisible(lamp);
    for(auto* b:{&learnButton,&resetButton,&folderButton,&fileButton,&clearTraceButton}) addAndMakeVisible(*b);
    for(auto* b:{&midiOn,&sampleOn,&polarity,&matchOn,&flamMode,&levelOn}) addAndMakeVisible(*b);
    for(auto* l:{&learnStatus,&diagnosticStatus,&folderStatus,&sampleStatus,&effectiveHold,&toleranceLabel,&levelStatus,&levelRejectStatus}) {
        addAndMakeVisible(*l);
        l->setColour(juce::Label::textColourId,juce::Colours::lightgrey);
    }
    addAndMakeVisible(sampleList);
    addAndMakeVisible(levelTolerance);
    toleranceLabel.setText("LEVEL TOLERANCE (dB)",juce::dontSendNotification);
    levelTolerance.setSliderStyle(juce::Slider::LinearHorizontal);
    levelTolerance.setTextBoxStyle(juce::Slider::TextBoxRight,false,75,22);
    levelTolerance.setTextValueSuffix(" dB");
    levelToleranceAttachment=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.parameters,"levelTolerance",levelTolerance);
    levelAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"levelOn",levelOn);
    addAndMakeVisible(traceView);
    traceView.setMultiLine(true);
    traceView.setReadOnly(true);
    traceView.setScrollbarsShown(true);
    traceView.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(),13.f,juce::Font::plain));
    traceView.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff17191c));
    clearTraceButton.onClick=[this] { processor.clearTrace(); timerCallback(); };
    const char* labels[]={"THRESHOLD","MATCH","RETRIGGER","VOLUME","PITCH","CHANNEL","NOTE","BLEND"};
    const char* ids[]={"threshold","match","retrigger","volume","pitch","channel","note","blend"};
    for(int i=0;i<8;++i) {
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
    knobs[7].setTextValueSuffix(" %");
    knobs[7].setTooltip("0% original, 100% sample only");
    midiAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"midiOn",midiOn);
    sampleAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"sampleOn",sampleOn);
    polarityAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"polarity",polarity);
    matchAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"matchOn",matchOn);
    flamAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.parameters,"flamMode",flamMode);
    learnButton.onClick=[this] {
        if(processor.isLearning()) processor.finishLearning();
        else processor.beginLearning();
        timerCallback();
    };
    resetButton.onClick=[this] { processor.resetLearning(); };
    currentFolder=p.getSampleFolder();
    folderButton.onClick=[this] { chooseFolder(); };
    fileButton.onClick=[this] { chooseFile(); };
    sampleList.setTextWhenNothingSelected("Choose a WAV sample");
    sampleList.setTextWhenNoChoicesAvailable("No WAV files in fixed folder");
    sampleList.onChange=[this] {
        const int index=sampleList.getSelectedId()-1;
        if(juce::isPositiveAndBelow(index,displayedFiles.size()))
            importSample(displayedFiles.getReference(index));
    };
    refreshSamples();
    seenTriggers=p.getTriggerCount();
    startTimerHz(30);
}

AdaptiveTriggerAudioProcessorEditor::~AdaptiveTriggerAudioProcessorEditor() { stopTimer(); }

void AdaptiveTriggerAudioProcessorEditor::setChooserActive(bool active)
{
    folderButton.setEnabled(!active);
    fileButton.setEnabled(!active);
    sampleList.setEnabled(!active);
}

void AdaptiveTriggerAudioProcessorEditor::chooseFolder()
{
    const auto initial=currentFolder.isDirectory()?currentFolder:
                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    // Use JUCE's non-native browser to avoid a native dialog hidden behind the host.
    chooser=std::make_unique<juce::FileChooser>("Choose fixed sample folder",initial,"*",false,false,this);
    setChooserActive(true);
    auto safe=juce::Component::SafePointer<AdaptiveTriggerAudioProcessorEditor>(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,
        [safe](const juce::FileChooser& f) {
            if(safe==nullptr) return;
            const auto dir=f.getResult();
            safe->setChooserActive(false);
            if(dir.isDirectory()) {
                safe->currentFolder=dir;
                safe->processor.setSampleFolder(dir);
                safe->refreshSamples();
            }
        });
}

void AdaptiveTriggerAudioProcessorEditor::chooseFile()
{
    auto initial=processor.getSampleFile().getParentDirectory();
    if(!initial.isDirectory()) initial=currentFolder.isDirectory()?currentFolder:
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    chooser=std::make_unique<juce::FileChooser>("Load WAV sample",initial,"*.wav;*.WAV",false,false,this);
    setChooserActive(true);
    auto safe=juce::Component::SafePointer<AdaptiveTriggerAudioProcessorEditor>(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& f) {
            if(safe==nullptr) return;
            const auto file=f.getResult();
            safe->setChooserActive(false);
            if(file!=juce::File{}) safe->importSample(file);
        });
}

void AdaptiveTriggerAudioProcessorEditor::importSample(const juce::File& file)
{
    // Copy the path; refreshSamples may invalidate the original array element.
    const auto selected=file;
    const bool loaded=processor.loadSample(selected);
    refreshSamples();
    sampleStatus.setText(loaded?"Loaded: "+selected.getFileName():
                                "Load failed: "+selected.getFileName(),juce::dontSendNotification);
    sampleStatus.setColour(juce::Label::textColourId,
                           loaded?juce::Colours::lightgreen:juce::Colours::salmon);
}

void AdaptiveTriggerAudioProcessorEditor::refreshSamples()
{
    sampleList.clear(juce::dontSendNotification);
    displayedFiles.clear();
    if(currentFolder.isDirectory())
        displayedFiles=currentFolder.findChildFiles(juce::File::findFiles,false,"*.wav;*.WAV");
    const auto selected=processor.getSampleFile();
    // Directly imported files appear in the selector even outside the fixed folder.
    if(selected.existsAsFile() && !displayedFiles.contains(selected))
        displayedFiles.add(selected);
    int selectedId=0;
    for(int i=0;i<displayedFiles.size();++i) {
        sampleList.addItem(displayedFiles.getReference(i).getFileName(),i+1);
        if(displayedFiles.getReference(i)==selected) selectedId=i+1;
    }
    sampleList.setSelectedId(selectedId,juce::dontSendNotification);
    folderStatus.setText(currentFolder.isDirectory()?currentFolder.getFullPathName():"No fixed folder",juce::dontSendNotification);
    folderStatus.setTooltip(currentFolder.getFullPathName());
    sampleStatus.setText(selected==juce::File{}?"No sample selected":
        selected.existsAsFile()?"Selected: "+selected.getFileName():"Missing: "+selected.getFileName(),
        juce::dontSendNotification);
    sampleStatus.setColour(juce::Label::textColourId,juce::Colours::lightgrey);
    sampleStatus.setTooltip(selected.getFullPathName());
}

void AdaptiveTriggerAudioProcessorEditor::timerCallback()
{
    const int count=processor.getTriggerCount();
    if(count!=seenTriggers) {
        seenTriggers=count;
        flashUntil=juce::Time::getMillisecondCounterHiRes()+150.0;
    }
    lamp.setActive(juce::Time::getMillisecondCounterHiRes()<flashUntil);
    learnButton.setButtonText(processor.isLearning()?"FINISH":"LEARN");
    learnButton.setEnabled(!processor.isLearning() || processor.getLearnedCount()>=lm18::minLevelExamples);
    learnStatus.setText(processor.isLearning()?"LEARNING "+juce::String(processor.getLearnedCount())+"/8":
                       "LEARNED "+juce::String(processor.getLearnedCount())+"/8",juce::dontSendNotification);
    diagnosticStatus.setText("Candidates: "+juce::String(processor.getCandidateCount())
        +"   Triggers: "+juce::String(count)
        +"   Hold rejects: "+juce::String(processor.getHoldRejectedCount())
        +"   Match rejects: "+juce::String(processor.getMatchRejectedCount()),juce::dontSendNotification);
    effectiveHold.setText("Match: "+juce::String(processor.getLastMatch(),1)+" %"
        +"     Effective retrigger: "+juce::String(processor.getEffectiveRetriggerMs(),1)+" ms"
        +"     Templates: "+juce::String(processor.getIndividualTemplateCount()),juce::dontSendNotification);
    const int levelCount=processor.getLevelLearnedCount();
    juce::String levelText;
    if(!levelOn.getToggleState()) levelText="Level gate OFF";
    else if(!processor.isLevelGateActive()) levelText=processor.isLearning()?"Waiting for first hit":"LEARN required (no level profile)";
    else levelText="Ref: "+juce::String(processor.getLearnedLevelDb(),1)+" dBFS   Floor: "
                     +juce::String(processor.getLevelFloorDb(),1)+" dBFS";
    levelStatus.setText(levelText,juce::dontSendNotification);
    levelRejectStatus.setText("Level rejects: "+juce::String(processor.getLevelRejectedCount()),juce::dontSendNotification);
    const auto newTrace=processor.getTraceText();
    if(newTrace!=lastTrace) {
        traceView.setText(newTrace,false);
        lastTrace=newTrace;
    }
}

void AdaptiveTriggerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff202327));
    g.setColour(juce::Colours::white);
    g.setFont(22.f);
    g.drawText("LM18 - ADAPTIVE TRIGGER",22,12,580,40,juce::Justification::centredLeft);
    g.setFont(13.f);
    g.drawText("V0.6",700,18,65,30,juce::Justification::centredRight);
    g.setColour(juce::Colour(0xff52565a));
    g.drawRoundedRectangle(16.f,65.f,748.f,305.f,6.f,1.f);
    g.drawRoundedRectangle(16.f,381.f,748.f,91.f,6.f,1.f);
    g.drawRoundedRectangle(16.f,483.f,748.f,176.f,6.f,1.f);
    g.drawRoundedRectangle(16.f,670.f,748.f,209.f,6.f,1.f);
    g.setColour(juce::Colour(0xffaeb9c4));
    g.setFont(13.f);
    g.drawText("DETECTION",28,68,200,20,juce::Justification::centredLeft);
    g.drawText("MIDI OUTPUT",28,385,200,20,juce::Justification::centredLeft);
    g.drawText("SAMPLE PLAYER",28,487,200,20,juce::Justification::centredLeft);
    g.drawText("EVENT LOG  (newest first; time since processing start)",28,675,510,24,juce::Justification::centredLeft);
}

void AdaptiveTriggerAudioProcessorEditor::resized()
{
    lamp.setBounds(31,107,130,130);
    learnButton.setBounds(181,108,95,32);
    resetButton.setBounds(287,108,95,32);
    learnStatus.setBounds(395,109,270,30);
    diagnosticStatus.setBounds(178,144,570,24);
    effectiveHold.setBounds(178,166,570,24);
    matchOn.setBounds(382,191,155,20);
    flamMode.setBounds(566,191,135,20);
    clearTraceButton.setBounds(638,675,110,26);
    traceView.setBounds(28,706,724,163);
    levelOn.setBounds(30,326,150,28);
    toleranceLabel.setBounds(190,313,240,20);
    levelTolerance.setBounds(190,335,240,27);
    levelStatus.setBounds(445,316,305,23);
    levelRejectStatus.setBounds(445,339,305,23);

    for(int i=0;i<3;++i) {
        const int x=194+i*185;
        knobLabels[(size_t)i].setBounds(x,213,147,20);
        knobs[(size_t)i].setBounds(x+19,233,110,78);
    }
    midiOn.setBounds(30,414,110,30);
    for(int i=5;i<7;++i) {
        const int x=176+(i-5)*159;
        knobLabels[(size_t)i].setBounds(x,399,120,21);
        knobs[(size_t)i].setBounds(x+10,419,100,51);
    }
    sampleOn.setBounds(29,514,105,24);
    polarity.setBounds(140,514,120,24);
    folderButton.setBounds(273,510,100,28);
    fileButton.setBounds(381,510,105,28);
    folderStatus.setBounds(494,510,254,28);
    sampleList.setBounds(31,565,265,28);
    sampleStatus.setBounds(31,601,265,28);
    const int sampleKnobs[]={3,4,7};
    for(int j=0;j<3;++j) {
        const int i=sampleKnobs[j],x=308+j*145;
        knobLabels[(size_t)i].setBounds(x,554,132,21);
        knobs[(size_t)i].setBounds(x+16,575,100,74);
    }
}
