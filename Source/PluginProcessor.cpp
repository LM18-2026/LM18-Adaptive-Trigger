#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace {
constexpr float minimumSignal = 1.0e-9f;
float param(juce::AudioProcessorValueTreeState& s, const char* id) {
    return s.getRawParameterValue(id)->load(std::memory_order_relaxed);
}
}

juce::AudioProcessorValueTreeState::ParameterLayout AdaptiveTriggerAudioProcessor::makeLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"threshold",1}, "Threshold", Range(-60.f,0.f,0.1f), -40.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"match",1}, "Match", Range(0.f,100.f,0.1f), 80.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"retrigger",1}, "Retrigger ms", Range(1.f,300.f,0.1f), 50.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume",1}, "Sample Volume dB", Range(-60.f,18.f,0.1f), 0.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"pitch",1}, "Sample Pitch", Range(-12.f,12.f,0.1f), 0.f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"polarity",1}, "Invert sample polarity", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"sampleOn",1}, "Sample On", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"midiOn",1}, "MIDI On", true));
    p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"channel",1}, "MIDI Channel", 1,16,1));
    p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"note",1}, "MIDI Note", 0,127,38));
    return { p.begin(),p.end() };
}

AdaptiveTriggerAudioProcessor::AdaptiveTriggerAudioProcessor()
: AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                                  .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
  parameters(*this,nullptr,"PARAMETERS",makeLayout())
{
    for (auto& b : templateBands) b.store(0.f);
    audioFormats.registerBasicFormats();
}

bool AdaptiveTriggerAudioProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{
    const auto out=l.getMainOutputChannelSet();
    return (out==juce::AudioChannelSet::mono() || out==juce::AudioChannelSet::stereo())
           && l.getMainInputChannelSet()==out;
}

void AdaptiveTriggerAudioProcessor::prepareToPlay(double sr, int)
{
    hostSampleRate=sr;
    circular.fill(0.f);
    previousBands.fill(0.f);
    circularPosition=hopPosition=retriggerSamples=0;
    previousRms=0.f;
    noteOffCountdown=-1;
    for (auto& v:voices) v={};
    setLatencySamples(0); // Analysis uses 256-sample hops; no look-ahead yet.
}

void AdaptiveTriggerAudioProcessor::beginLearning()
{
    resetRequested.store(true);
    learning.store(true);
}

void AdaptiveTriggerAudioProcessor::resetLearning()
{
    learning.store(false);
    resetRequested.store(true);
}

void AdaptiveTriggerAudioProcessor::analyse(int offset, juce::MidiBuffer& midi,
    const std::shared_ptr<const SampleData>& sample)
{
    // Reconstruct contiguous recent audio from circular buffer.
    for (int i=0;i<fftSize;++i)
        fftWork[(size_t)i]=circular[(size_t)((circularPosition+i)%fftSize)];
    for (int i=fftSize;i<fftSize*2;++i) fftWork[(size_t)i]=0.f;
    fftWindow.multiplyWithWindowingTable(fftWork.data(),fftSize);
    fft.performRealOnlyForwardTransform(fftWork.data(),true);

    std::array<float,bandCount> bands {};
    float summedPower=0.f;
    for (int k=1;k<fftSize/2;++k) {
        const float re=fftWork[(size_t)2*k], im=fftWork[(size_t)2*k+1];
        const float power=re*re+im*im;
        const double frequency=k*hostSampleRate/fftSize;
        if (frequency<35. || frequency>juce::jmin(16000.,hostSampleRate*0.49)) continue;
        const double t=std::log(frequency/35.)/std::log(16000./35.);
        const int band=juce::jlimit(0,bandCount-1,(int)(t*bandCount));
        bands[(size_t)band]+=power;
        summedPower+=power;
    }
    const float rms=std::sqrt(summedPower)/(fftSize*0.35f);
    float norm=0.f;
    for (auto& b:bands) { b=std::sqrt(b); norm+=b*b; }
    norm=std::sqrt(norm);
    if (norm>minimumSignal) for (auto& b:bands) b/=norm;
    float flux=0.f;
    for (int b=0;b<bandCount;++b)
        flux+=juce::jmax(0.f,bands[(size_t)b]-previousBands[(size_t)b]);
    const bool onset=(rms>previousRms*1.35f && rms>0.0001f) || flux>0.32f;
    const float db=juce::Decibels::gainToDecibels(juce::jmax(rms,minimumSignal),-160.f);
    previousRms=0.65f*previousRms+0.35f*rms;
    previousBands=bands;
    if (!onset || db<param(parameters,"threshold") || retriggerSamples>0) return;

    candidates.fetch_add(1);
    const int count=learnedCount.load();
    if (learning.load()) {
        for(int b=0;b<bandCount;++b) {
            const float old=templateBands[(size_t)b].load();
            templateBands[(size_t)b].store((old*count+bands[(size_t)b])/(count+1));
        }
        learnedCount.store(count+1);
        if (count+1>=8) learning.store(false);
    }

    float similarity=1.f;
    const int currentCount=learnedCount.load();
    if (currentCount>0) {
        float dot=0.f, magnitude=0.f;
        for(int b=0;b<bandCount;++b) {
            const float ref=templateBands[(size_t)b].load();
            dot+=ref*bands[(size_t)b];
            magnitude+=ref*ref;
        }
        similarity=magnitude>minimumSignal ? dot/std::sqrt(magnitude) : 0.f;
        similarity=juce::jlimit(0.f,1.f,similarity);
    }
    lastMatch.store(similarity*100.f);
    if (similarity*100.f>=param(parameters,"match") || learning.load()) {
        trigger(offset,rms,midi,sample);
    } else {
        rejected.fetch_add(1);
    }
    // Suppress repeated events from the same decay whether accepted or rejected.
    retriggerSamples=(int)(hostSampleRate*param(parameters,"retrigger")*0.001f);
}

void AdaptiveTriggerAudioProcessor::trigger(int offset,float level,juce::MidiBuffer& midi,
    const std::shared_ptr<const SampleData>& sample)
{
    triggers.fetch_add(1);
    if (param(parameters,"midiOn")>0.5f) {
        if(noteOffCountdown>=0)
            midi.addEvent(juce::MidiMessage::noteOff(activeChannel,activeNote),offset);
        activeChannel=juce::jlimit(1,16,(int)param(parameters,"channel"));
        activeNote=juce::jlimit(0,127,(int)param(parameters,"note"));
        const float db=juce::Decibels::gainToDecibels(juce::jmax(level,minimumSignal),-80.f);
        const auto vel=(juce::uint8)juce::jlimit(1,127,(int)std::round(1.f+(db+55.f)*126.f/55.f));
        midi.addEvent(juce::MidiMessage::noteOn(activeChannel,activeNote,vel),offset);
        noteOffCountdown=1; // End this note at the next audio sample.
    }
    if (sample && sample->audio.getNumSamples()>1 && param(parameters,"sampleOn")>0.5f) {
        auto& v=voices[nextVoice++%voiceCount];
        v.data=sample;
        v.position=0.;
        v.increment=sample->sourceRate/hostSampleRate*std::pow(2.,param(parameters,"pitch")/12.);
        v.gain=juce::Decibels::decibelsToGain(param(parameters,"volume"))
               *(param(parameters,"polarity")>0.5f?-1.f:1.f);
    }
}

void AdaptiveTriggerAudioProcessor::renderVoices(juce::AudioBuffer<float>& buffer,int index)
{
    for(auto& v:voices) {
        if(!v.data) continue;
        const int count=v.data->audio.getNumSamples();
        if(v.position+1>=count) { v.data.reset(); continue; }
        const int pos=(int)v.position;
        const float fraction=(float)(v.position-pos);
        for(int ch=0;ch<buffer.getNumChannels();++ch) {
            const int sourceChannel=juce::jmin(ch,v.data->audio.getNumChannels()-1);
            const float a=v.data->audio.getSample(sourceChannel,pos);
            const float b=v.data->audio.getSample(sourceChannel,pos+1);
            buffer.addSample(ch,index,(a+(b-a)*fraction)*v.gain);
        }
        v.position+=v.increment;
    }
}

void AdaptiveTriggerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    if(resetRequested.exchange(false)) {
        learnedCount.store(0);
        lastMatch.store(0.f);
        for(auto& b:templateBands) b.store(0.f);
        previousBands.fill(0.f);
        previousRms=0.f;
        retriggerSamples=0;
    }
    const auto sample=std::atomic_load_explicit(&sampleAudio,std::memory_order_acquire);
    const int n=buffer.getNumSamples(), channels=buffer.getNumChannels();
    for(int i=0;i<n;++i) {
        const float mono=channels==1?buffer.getSample(0,i)
                    :0.5f*(buffer.getSample(0,i)+buffer.getSample(1,i));
        circular[(size_t)circularPosition]=mono;
        circularPosition=(circularPosition+1)%fftSize;
        if(retriggerSamples>0) --retriggerSamples;
        // Flush the pending Note Off before analysis can emit a new Note On.
        // This also handles a Note On at the final sample of the previous block.
        if(noteOffCountdown>=0 && --noteOffCountdown<=0) {
            midi.addEvent(juce::MidiMessage::noteOff(activeChannel,activeNote),i);
            noteOffCountdown=-1;
        }
        if(++hopPosition>=hopSize) {
            hopPosition=0;
            analyse(i,midi,sample);
        }
        renderVoices(buffer,i);
    }
}

void AdaptiveTriggerAudioProcessor::setSampleFolder(const juce::File& dir)
{
    const juce::ScopedLock lock(filePathLock);
    folderPath=dir.getFullPathName();
}

juce::File AdaptiveTriggerAudioProcessor::getSampleFolder() const
{
    const juce::ScopedLock lock(const_cast<juce::CriticalSection&>(filePathLock));
    return juce::File(folderPath);
}

juce::File AdaptiveTriggerAudioProcessor::getSampleFile() const
{
    const juce::ScopedLock lock(const_cast<juce::CriticalSection&>(filePathLock));
    return juce::File(filePath);
}

bool AdaptiveTriggerAudioProcessor::loadSample(const juce::File& f)
{
    if(!f.existsAsFile()) return false;
    std::unique_ptr<juce::AudioFormatReader> reader(audioFormats.createReaderFor(f));
    if(!reader || reader->numChannels==0 || !std::isfinite(reader->sampleRate)
       || reader->sampleRate<=0 || reader->lengthInSamples<2 || reader->lengthInSamples>20000000) return false;
    const auto frames=(int)reader->lengthInSamples;
    auto data=std::make_shared<SampleData>();
    data->audio.setSize((int)juce::jmin(reader->numChannels,2u),frames);
    data->sourceRate=reader->sampleRate;
    if(!reader->read(&data->audio,0,frames,0,true,true)) return false;
    // Publish the samples and their source rate as one immutable object.
    std::shared_ptr<const SampleData> ready=data;
    std::atomic_store_explicit(&sampleAudio,ready,std::memory_order_release);
    const juce::ScopedLock lock(filePathLock);
    filePath=f.getFullPathName();
    return true;
}

void AdaptiveTriggerAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto state=parameters.copyState();
    {
        const juce::ScopedLock lock(filePathLock);
        state.setProperty("sampleFolder",folderPath,nullptr);
        state.setProperty("sampleFile",filePath,nullptr);
    }
    juce::ValueTree profile("LearnProfile");
    profile.setProperty("count",learnedCount.load(),nullptr);
    for(int i=0;i<bandCount;++i)
        profile.setProperty("b"+juce::String(i),templateBands[(size_t)i].load(),nullptr);
    state.addChild(profile,-1,nullptr);
    if(auto xml=state.createXml()) copyXmlToBinary(*xml,dest);
}

void AdaptiveTriggerAudioProcessor::setStateInformation(const void* ptr,int bytes)
{
    auto xml=getXmlFromBinary(ptr,bytes);
    if(!xml) return;
    auto tree=juce::ValueTree::fromXml(*xml);
    if(!tree.isValid()) return;
    const auto profile=tree.getChildWithName("LearnProfile");
    if(profile.isValid()) {
        learnedCount.store(juce::jlimit(0,8,(int)profile.getProperty("count",0)));
        for(int i=0;i<bandCount;++i)
            templateBands[(size_t)i].store((float)profile.getProperty("b"+juce::String(i),0.f));
    }
    {
        const juce::ScopedLock lock(filePathLock);
        folderPath=tree.getProperty("sampleFolder").toString();
        filePath=tree.getProperty("sampleFile").toString();
    }
    parameters.replaceState(tree);
    triggerAsyncUpdate();
}

void AdaptiveTriggerAudioProcessor::handleAsyncUpdate()
{
    const auto f=getSampleFile();
    if(f.existsAsFile()) loadSample(f);
}

juce::AudioProcessorEditor* AdaptiveTriggerAudioProcessor::createEditor()
{
    return new AdaptiveTriggerAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AdaptiveTriggerAudioProcessor();
}
