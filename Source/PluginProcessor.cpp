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
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"match",1}, "Match", Range(0.f,100.f,0.1f), 85.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"retrigger",1}, "Retrigger ms", Range(1.f,300.f,0.1f), 15.f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"matchOn",1}, "Spectral Match", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"flamMode",1}, "Flam Mode", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"levelOn",1}, "Learned Level Reject", true));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"levelTolerance",1}, "Level Tolerance dB", Range(0.f,36.f,0.1f), 9.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"volume",1}, "Sample Volume dB", Range(-60.f,18.f,0.1f), 0.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"pitch",1}, "Sample Pitch", Range(-12.f,12.f,0.1f), 0.f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"polarity",1}, "Invert sample polarity", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"sampleOn",1}, "Sample On", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"midiOn",1}, "MIDI On", true));
    p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"channel",1}, "MIDI Channel", 1,16,1));
    p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"note",1}, "MIDI Note", 0,127,38));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"blend",1}, "Sample Blend %", Range(0.f,100.f,0.1f), 50.f));
    return { p.begin(),p.end() };
}

AdaptiveTriggerAudioProcessor::AdaptiveTriggerAudioProcessor()
: AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                                  .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
  parameters(*this,nullptr,"PARAMETERS",makeLayout())
{
    for (auto& b : templateBands) b.store(0.f);
    for(auto& hit:individualTemplates) for(auto& b:hit) b.store(0.f);
    for(auto& level:learnedLevels) level.store(lm18::noLevel);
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
    // All candidate timestamps map to a fixed delay, independent of host block size.
    detector.prepare(sr);
    delayLength=juce::jmax(1,(int)std::lround(0.012*sr));
    featureLength=juce::jmin(fftSize,delayLength);
    dryDelay.setSize(2,delayLength);
    dryDelay.clear();
    pendingOnsets.assign((size_t)delayLength,0);
    for(int j=0;j<featureLength;++j)
        featureWindow[(size_t)j]=0.5f*(1.f+std::cos(juce::MathConstants<float>::pi
                                       *j/juce::jmax(1,featureLength-1)));
    delayPosition=0;
    processedSamples=0;
    lastAcceptedSample=-1;
    traceFloor.store(traceLatest.load());
    noteOffCountdown=-1;
    for (auto& v:voices) v={};
    sampleBlend.reset(sr,0.010);
    const auto sample=std::atomic_load_explicit(&sampleAudio,std::memory_order_acquire);
    sampleBlend.setCurrentAndTargetValue(sample && param(parameters,"sampleOn")>0.5f ? param(parameters,"blend")*0.01f : 0.f);
    setLatencySamples(delayLength);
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

void AdaptiveTriggerAudioProcessor::analyse(int offset,int channels,juce::MidiBuffer& midi,
    const std::shared_ptr<const SampleData>& sample)
{
    candidates.fetch_add(1);
    const auto gapSamples=lastAcceptedSample<0?-1:processedSamples-lastAcceptedSample;
    const float gapMs=gapSamples<0?-1.f:(float)(gapSamples*1000.0/hostSampleRate);
    const auto minimumGap=(std::int64_t)std::lround(hostSampleRate*getEffectiveRetriggerMs()*0.001);
    if(gapSamples>=0 && gapSamples<minimumGap) {
        rejected.fetch_add(1);
        holdRejected.fetch_add(1);
        recordTrace(TraceResult::hold,-1.f,0.f,gapMs);
        return;
    }

    // The delay ring still contains the original onset and its subsequent audio.
    // Analyse only this onset-aligned window; the FFT never creates new candidates.
    // Sum channel powers rather than averaging waveforms (avoids phase cancellation).
    std::array<float,bandCount> bands {};
    float summedTimePower=0.f;
    for(int ch=0;ch<channels;++ch) {
        fftWork.fill(0.f);
        for(int j=0;j<featureLength;++j) {
            const float s=dryDelay.getSample(ch,(delayPosition+j)%delayLength);
            summedTimePower+=s*s;
            fftWork[(size_t)j]=s*featureWindow[(size_t)j];
        }
        fft.performRealOnlyForwardTransform(fftWork.data(),true);
        for(int k=1;k<fftSize/2;++k) {
            const double frequency=k*hostSampleRate/fftSize;
            if(frequency<35. || frequency>juce::jmin(16000.,hostSampleRate*0.49)) continue;
            const float re=fftWork[(size_t)2*k], im=fftWork[(size_t)2*k+1];
            const float power=re*re+im*im;
            const double t=std::log(frequency/35.)/std::log(16000./35.);
            const int band=juce::jlimit(0,bandCount-1,(int)(t*bandCount));
            bands[(size_t)band]+=power;
        }
    }
    const float rms=std::sqrt(summedTimePower/juce::jmax(1,channels*featureLength));
    float norm=0.f;
    for(auto& b:bands) { b=std::sqrt(b); norm+=b*b; }
    norm=std::sqrt(norm);
    if(norm<=minimumSignal) {
        rejected.fetch_add(1);
        recordTrace(TraceResult::silent,-1.f,rms,gapMs);
        return;
    }
    for(auto& b:bands) b/=norm;

    const float rmsDb=juce::Decibels::gainToDecibels(juce::jmax(rms,minimumSignal),-160.f);
    const bool learningNow=learning.load();
    const int count=learnedCount.load();
    // Guard the training set itself. Previously bleed could enter the learned
    // profiles and lower the median before the gate ever became active.
    const int levels=levelCount.load();
    const int minimumExamples=learningNow?1:lm18::minLevelExamples;
    const bool useLevel=param(parameters,"levelOn")>0.5f && levels>=minimumExamples;
    const float referenceDb=getLearnedLevelDb();
    const float toleranceDb=param(parameters,"levelTolerance");
    const float floorDb=useLevel?referenceDb-toleranceDb:lm18::noLevel;

    auto cosine=[&bands](const auto& reference) {
        float dot=0.f,magnitude=0.f;
        for(int b=0;b<bandCount;++b) {
            const float ref=reference[(size_t)b].load();
            dot+=ref*bands[(size_t)b];
            magnitude+=ref*ref;
        }
        return juce::jlimit(0.f,1.f,magnitude>minimumSignal?dot/std::sqrt(magnitude):0.f);
    };
    float similarity=1.f;
    if(count>0) {
        similarity=cosine(templateBands);
        const int entries=juce::jlimit(0,8,individualCount.load());
        for(int k=0;k<entries;++k)
            similarity=juce::jmax(similarity,cosine(individualTemplates[(size_t)k]));
    }
    const float score=similarity*100.f;
    lastMatch.store(score);
    if(!lm18::passesLevel(rmsDb,referenceDb,toleranceDb,useLevel,levels,minimumExamples)) {
        rejected.fetch_add(1);
        levelRejected.fetch_add(1);
        recordTrace(TraceResult::level,score,rms,gapMs,floorDb);
        return;
    }
    if(learningNow && count<8) {
        for(int b=0;b<bandCount;++b) {
            const float old=templateBands[(size_t)b].load();
            templateBands[(size_t)b].store((old*count+bands[(size_t)b])/(count+1));
            individualTemplates[(size_t)count][(size_t)b].store(bands[(size_t)b]);
        }
        learnedLevels[(size_t)count].store(rmsDb);
        levelCount.store(count+1);
        individualCount.store(count+1);
        learnedCount.store(count+1);
        if(count+1>=8) learning.store(false);
    }

    if(learningNow || param(parameters,"matchOn")<0.5f || score>=param(parameters,"match")) {
        trigger(offset,rms,midi,sample);
        recordTrace(TraceResult::accepted,score,rms,gapMs,floorDb);
        lastAcceptedSample=processedSamples;
    } else {
        rejected.fetch_add(1);
        matchRejected.fetch_add(1);
        recordTrace(TraceResult::match,score,rms,gapMs,floorDb);
    }
}

float AdaptiveTriggerAudioProcessor::getEffectiveRetriggerMs()
{
    const float requested=param(parameters,"retrigger");
    // Flam mode limits the hard hold but retains attack and spectral checks.
    return param(parameters,"flamMode")>0.5f?juce::jmin(requested,25.f):requested;
}

float AdaptiveTriggerAudioProcessor::getLearnedLevelDb() const
{
    std::array<float,8> values {};
    const int count=juce::jlimit(0,8,levelCount.load());
    for(int k=0;k<count;++k) values[(size_t)k]=learnedLevels[(size_t)k].load();
    return lm18::medianLevel(values,count);
}

bool AdaptiveTriggerAudioProcessor::isLevelGateActive()
{
    return levelCount.load()>=(learning.load()?1:lm18::minLevelExamples)
           && param(parameters,"levelOn")>0.5f;
}

float AdaptiveTriggerAudioProcessor::getLevelFloorDb()
{
    return isLevelGateActive()?getLearnedLevelDb()-param(parameters,"levelTolerance"):lm18::noLevel;
}

void AdaptiveTriggerAudioProcessor::recordTrace(TraceResult result,float score,float level,float gap,float floorDb)
{
    const int serial=traceLatest.load(std::memory_order_relaxed)+1;
    auto& slot=trace[(size_t)((serial-1)%traceCapacity)];
    slot.serial.store(-serial);
    slot.timeMs.store((float)((processedSamples-delayLength)*1000.0/hostSampleRate));
    slot.gapMs.store(gap);
    slot.match.store(score);
    slot.levelDb.store(juce::Decibels::gainToDecibels(juce::jmax(level,minimumSignal),-160.f));
    slot.floorDb.store(floorDb);
    slot.result.store((int)result);
    slot.serial.store(serial);
    traceLatest.store(serial);
}

juce::String AdaptiveTriggerAudioProcessor::getTraceText() const
{
    const int newest=traceLatest.load();
    const int oldest=juce::jmax(traceFloor.load()+1,newest-traceCapacity+1);
    juce::String result="ONSET ms     GAP ms      MATCH %     RMS dB      FLOOR dB    RESULT\n";
    for(int serial=newest;serial>=oldest && serial>0;--serial) {
        const auto& slot=trace[(size_t)((serial-1)%traceCapacity)];
        if(slot.serial.load()!=serial) continue;
        const float time=slot.timeMs.load(),gap=slot.gapMs.load(),match=slot.match.load(),level=slot.levelDb.load();
        const float floor=slot.floorDb.load();
        const auto decision=(TraceResult)slot.result.load();
        if(slot.serial.load()!=serial) continue;
        const auto number=[](float v,int width) { return juce::String(v,1).paddedLeft(' ',width); };
        const auto missing=[](int width) { return juce::String("--").paddedLeft(' ',width); };
        const char* status=decision==TraceResult::accepted?"TRIGGER":
                           decision==TraceResult::hold?"HOLD":
                           decision==TraceResult::match?"MATCH REJECT":
                           decision==TraceResult::level?"LEVEL REJECT":"NO SPECTRUM";
        result+=number(time,10)+" "+(gap>=0.f?number(gap,11):missing(11))+" "
             +(match>=0.f?number(match,12):missing(12))+" "
             +(decision==TraceResult::hold?missing(11):number(level,11))+" "
             +(floor>lm18::noLevel?number(floor,11):missing(11))+"  "+status+"\n";
    }
    return result;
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

void AdaptiveTriggerAudioProcessor::renderVoices(juce::AudioBuffer<float>& buffer,int index,float wetGain)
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
            buffer.addSample(ch,index,(a+(b-a)*fraction)*v.gain*wetGain);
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
        individualCount.store(0);
        levelCount.store(0);
        for(auto& level:learnedLevels) level.store(lm18::noLevel);
        lastMatch.store(0.f);
        for(auto& b:templateBands) b.store(0.f);
        for(auto& hit:individualTemplates) for(auto& b:hit) b.store(0.f);
        detector.reset();
        std::fill(pendingOnsets.begin(),pendingOnsets.end(),0);
        lastAcceptedSample=-1;
    }

    const int n=buffer.getNumSamples(),channels=juce::jmin(2,buffer.getNumChannels());
    if(delayLength<1 || channels<1) return;
    const auto sample=std::atomic_load_explicit(&sampleAudio,std::memory_order_acquire);
    sampleBlend.setTargetValue(sample && param(parameters,"sampleOn")>0.5f ? param(parameters,"blend")*0.01f : 0.f);
    const float thresholdGain=juce::Decibels::decibelsToGain(param(parameters,"threshold"));
    const float thresholdPower=thresholdGain*thresholdGain;
    for(int i=0;i<n;++i) {
        const float left=buffer.getSample(0,i);
        const float right=channels==2?buffer.getSample(1,i):left;
        if(noteOffCountdown>=0 && --noteOffCountdown<=0) {
            midi.addEvent(juce::MidiMessage::noteOff(activeChannel,activeNote),i);
            noteOffCountdown=-1;
        }

        // At this ring position, a candidate from exactly delayLength samples
        // earlier becomes due. Analyse before overwriting its first source sample.
        if(pendingOnsets[(size_t)delayPosition]) {
            analyse(i,channels,midi,sample);
            pendingOnsets[(size_t)delayPosition]=0;
        }
        if(detector.process(left,right,thresholdPower))
            pendingOnsets[(size_t)delayPosition]=1;

        // Delay the dry signal by the reported latency; wet starts and MIDI use
        // the same output position. Cubase can compensate the audio latency.
        const float wetGain=sampleBlend.getNextValue();
        for(int ch=0;ch<channels;++ch) {
            const float dry=dryDelay.getSample(ch,delayPosition);
            dryDelay.setSample(ch,delayPosition,ch==0?left:right);
            buffer.setSample(ch,i,dry*(1.f-wetGain));
        }
        if(++delayPosition>=delayLength) delayPosition=0;
        renderVoices(buffer,i,wetGain);
        ++processedSamples;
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
    // Old saved LearnProfile children must not accumulate across project saves.
    for(auto old=state.getChildWithName("LearnProfile");old.isValid();old=state.getChildWithName("LearnProfile"))
        state.removeChild(old,nullptr);
    juce::ValueTree profile("LearnProfile");
    profile.setProperty("version",5,nullptr);
    profile.setProperty("count",learnedCount.load(),nullptr);
    for(int i=0;i<bandCount;++i)
        profile.setProperty("b"+juce::String(i),templateBands[(size_t)i].load(),nullptr);
    const int entries=individualCount.load();
    profile.setProperty("individualCount",entries,nullptr);
    for(int k=0;k<entries;++k)
        for(int b=0;b<bandCount;++b)
            profile.setProperty("h"+juce::String(k)+"b"+juce::String(b),
                individualTemplates[(size_t)k][(size_t)b].load(),nullptr);
    const int levels=juce::jlimit(0,8,levelCount.load());
    profile.setProperty("levelCount",levels,nullptr);
    for(int k=0;k<levels;++k)
        profile.setProperty("level"+juce::String(k),learnedLevels[(size_t)k].load(),nullptr);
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
    learning.store(false);
    const int version=profile.isValid()?(int)profile.getProperty("version",0):0;
    const bool compatible=version==3 || version==4 || version==5;
    learnedCount.store(compatible?juce::jlimit(0,8,(int)profile.getProperty("count",0)):0);
    for(int i=0;i<bandCount;++i)
        templateBands[(size_t)i].store(compatible?(float)profile.getProperty("b"+juce::String(i),0.f):0.f);
    const int entries=(version==4 || version==5)?juce::jlimit(0,8,(int)profile.getProperty("individualCount",0)):0;
    for(int k=0;k<8;++k)
        for(int b=0;b<bandCount;++b)
            individualTemplates[(size_t)k][(size_t)b].store(k<entries?
                (float)profile.getProperty("h"+juce::String(k)+"b"+juce::String(b),0.f):0.f);
    individualCount.store(entries);
    const int levels=version==5?juce::jlimit(0,8,(int)profile.getProperty("levelCount",0)):0;
    for(int k=0;k<8;++k)
        learnedLevels[(size_t)k].store(k<levels?(float)profile.getProperty("level"+juce::String(k),lm18::noLevel):lm18::noLevel);
    levelCount.store(levels);
    for(auto old=tree.getChildWithName("LearnProfile");old.isValid();old=tree.getChildWithName("LearnProfile"))
        tree.removeChild(old,nullptr);
    for(const auto* id:{"matchOn","flamMode","levelOn","levelTolerance","blend"}) {
        bool found=false;
        for(const auto child:tree)
            if(child.getProperty("id").toString()==id) { found=true; break; }
        if(!found) {
            juce::ValueTree item("PARAM");
            item.setProperty("id",id,nullptr);
            item.setProperty("value",juce::String(id)=="blend"?50.f:juce::String(id)=="levelTolerance"?9.f:1.f,nullptr);
            tree.addChild(item,-1,nullptr);
        }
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
