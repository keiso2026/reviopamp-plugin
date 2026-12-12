#include "PluginProcessor.h"
#include "PluginEditor.h"

// =====================================================================
// Processor skeleton (shared template code, based on ReviComp 2A
// v1.0.1). Sections you normally edit are marked PLUGIN-SPECIFIC:
//   1. createParameterLayout() - this plugin's parameters and the
//      factory preset NAME list (10 or more, standing rule)
//   2. applyFactoryPreset()    - the factory preset VALUES
//   3. processBlock()          - pushing smoothed values into the DSP
// Everything else (snapshots, A/B, state, bypass crossfade) is
// common code: keep it as-is unless a plugin truly needs otherwise.
// =====================================================================

ReviOpAmpAudioProcessor::ReviOpAmpAudioProcessor()
 : AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)),
   apvts(*this,nullptr,"Parameters",createParameterLayout())
{
 bypassParameter=apvts.getRawParameterValue(bypassParameterID); mixParameter=apvts.getRawParameterValue(mixParameterID);
 outputParameter=apvts.getRawParameterValue(outputParameterID); presetParameter=apvts.getRawParameterValue(presetParameterID);
 typeParameter=apvts.getRawParameterValue(typeParameterID); supplyParameter=apvts.getRawParameterValue(supplyParameterID);
 driveParameter=apvts.getRawParameterValue(driveParameterID); biasParameter=apvts.getRawParameterValue(biasParameterID);
 characterParameter=apvts.getRawParameterValue(characterParameterID); noiseParameter=apvts.getRawParameterValue(noiseParameterID);
 compParameter=apvts.getRawParameterValue(compParameterID);
}
ReviOpAmpAudioProcessor::~ReviOpAmpAudioProcessor()=default;

juce::AudioProcessorValueTreeState::ParameterLayout ReviOpAmpAudioProcessor::createParameterLayout()
{
 juce::AudioProcessorValueTreeState::ParameterLayout layout;
 auto pct=juce::AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v,int){return juce::String((int)std::lround(v))+" %";});
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{bypassParameterID,1},"Bypass",false));
 // Mix default: 100 % for effects used on a send (standing rule for
 // reverbs); set a different default only if the SPEC says so.
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{mixParameterID,1},"Mix",juce::NormalisableRange<float>(0.0f,100.0f,0.5f),100.0f,pct));
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{outputParameterID,1},"Output",juce::NormalisableRange<float>(-24.0f,12.0f,0.1f),0.0f,juce::AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v,int){return juce::String(v,1)+" dB";})));
 // === PLUGIN-SPECIFIC parameters (SPEC section 4) ===
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{typeParameterID,1},"Type",juce::StringArray{"5532","4558","TL072","741","308"},0));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{supplyParameterID,1},"Supply",juce::StringArray{"9 V","+/-12 V","+/-15 V","+/-18 V"},2));
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{driveParameterID,1},"Drive",juce::NormalisableRange<float>(0.0f,36.0f,0.1f),6.0f,juce::AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v,int){return "+"+juce::String(v,1)+" dB";})));
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{biasParameterID,1},"Bias",juce::NormalisableRange<float>(-50.0f,50.0f,0.5f),0.0f,pct));
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{characterParameterID,1},"Character",juce::NormalisableRange<float>(0.0f,200.0f,1.0f),100.0f,pct));
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{noiseParameterID,1},"Noise",false));
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{compParameterID,1},"Comp",true));

 // Factory preset selector. The editor reads these names back from
 // this parameter, so this list is the single source of truth.
 // Standing rule: 10 or more factory presets from v1.0.
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{presetParameterID,1},"Preset",juce::StringArray{
   "Init","Clean Console","Mix Bus Glue","Vocal Edge","Pedal Push",
   "Soft Top","JFET Clean","Dark Vintage","Slow Slew","Bass Thick",
   "Drum Smash","Parallel Crush","Master Polish"
 },0));
 return layout;
}

void ReviOpAmpAudioProcessor::setParameterValue(const char* id,float v){ if(auto* p=apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(v)); }

// Snapshots cover EVERY parameter except the preset selector, so new
// plugin parameters are included automatically - no list to maintain.
keisoplug::ParameterSnapshot ReviOpAmpAudioProcessor::captureParameterSnapshot()
{
 keisoplug::ParameterSnapshot s; s.initialised=true;
 for(auto* p:getParameters()) if(auto* rp=dynamic_cast<juce::RangedAudioParameter*>(p))
 { if(rp->paramID==presetParameterID) continue; s.values[rp->paramID]=rp->convertFrom0to1(rp->getValue()); }
 return s;
}
void ReviOpAmpAudioProcessor::applyParameterSnapshot(const keisoplug::ParameterSnapshot& s)
{
 if(!s.initialised) return;
 for(auto* p:getParameters()) if(auto* rp=dynamic_cast<juce::RangedAudioParameter*>(p))
 { auto it=s.values.find(rp->paramID); if(it!=s.values.end()) rp->setValueNotifyingHost(rp->convertTo0to1(it->second)); }
}
void ReviOpAmpAudioProcessor::setActiveABSlot(int slot){ slot=juce::jlimit(0,1,slot); if(slot==activeABSlot) return; auto cur=captureParameterSnapshot(); (activeABSlot==0?abSlotA:abSlotB)=cur; activeABSlot=slot; auto& inc=(slot==0?abSlotA:abSlotB); if(!inc.initialised) inc=cur; else applyParameterSnapshot(inc); }
void ReviOpAmpAudioProcessor::copyABSlotAToB(){ if(activeABSlot==0||!abSlotA.initialised) abSlotA=captureParameterSnapshot(); abSlotB=abSlotA; }
bool ReviOpAmpAudioProcessor::saveUserPreset(const juce::String& n){ return keisoplug::saveUserPreset(n,captureParameterSnapshot()); }
bool ReviOpAmpAudioProcessor::loadUserPreset(const juce::String& n){ keisoplug::ParameterSnapshot s; if(!keisoplug::loadUserPreset(n,s)) return false; applyParameterSnapshot(s); return true; }

void ReviOpAmpAudioProcessor::applyPresetIfChanged()
{
 const int p=(int)presetParameter->load(); if(lastPreset<0){lastPreset=p;pendingPresetReapply.exchange(-1);return;}
 // An explicit re-apply request for the current preset (the
 // editor's menu re-selection) applies it even though the
 // preset parameter value itself did not change. A request for
 // any other index is stale (the parameter moved on) and is
 // dropped; the normal change path below handles that case,
 // so a preset is still applied exactly once per change.
 const bool reapply = pendingPresetReapply.exchange(-1)==p;
 if(p==lastPreset && !reapply) return; lastPreset=p;
 applyFactoryPreset(p);
}
void ReviOpAmpAudioProcessor::applyFactoryPreset(int index)
{
 // Factory preset VALUES (SPEC section 5, same order as the name
 // list). A preset sets Type / Supply / Drive / Bias / Character /
 // Noise; Mix / Output / Comp are not touched, except Parallel
 // Crush which also sets Mix 40 % (the stated SPEC exception).
 // type: 0=5532 1=4558 2=TL072 3=741 4=308
 // supply: 0=9V 1=+/-12 2=+/-15 3=+/-18 ; mix<0 = leave Mix alone
 struct P{int type; int supply; float drive; float bias; float character; float noise; float mix;};
 static const P presets[]={
  {0,2, 6, 0,100,0,-1},   // Init
  {0,3, 3, 0,100,0,-1},   // Clean Console
  {0,2,10,10,100,0,-1},   // Mix Bus Glue
  {1,0,12,15,100,0,-1},   // Vocal Edge
  {1,0,24, 0,120,0,-1},   // Pedal Push
  {1,1,18, 0,150,0,-1},   // Soft Top
  {2,2, 8, 0,100,0,-1},   // JFET Clean
  {3,1,16,20,100,0,-1},   // Dark Vintage
  {4,0,20, 0,130,0,-1},   // Slow Slew
  {1,2,12,35,100,0,-1},   // Bass Thick
  {3,0,30, 0,150,0,-1},   // Drum Smash
  {4,0,32, 0,160,0,40},   // Parallel Crush
  {0,3, 4, 0, 70,0,-1}};  // Master Polish
 const auto& pr=presets[juce::jlimit(0,(int)std::size(presets)-1,index)];
 setParameterValue(typeParameterID,(float)pr.type);
 setParameterValue(supplyParameterID,(float)pr.supply);
 setParameterValue(driveParameterID,pr.drive);
 setParameterValue(biasParameterID,pr.bias);
 setParameterValue(characterParameterID,pr.character);
 setParameterValue(noiseParameterID,pr.noise);
 if(pr.mix>=0.0f) setParameterValue(mixParameterID,pr.mix);
}

void ReviOpAmpAudioProcessor::pushParametersToDSP()
{
 // Targets only; the DSP smooths/crossfades internally.
 dsp.setType((int)typeParameter->load());
 dsp.setSupply((int)supplyParameter->load());
 dsp.setDriveDb(driveParameter->load());
 dsp.setBias(biasParameter->load());
 dsp.setCharacter(characterParameter->load());
 dsp.setNoiseOn(noiseParameter->load()>0.5f);
 dsp.setCompOn(compParameter->load()>0.5f);
}

void ReviOpAmpAudioProcessor::prepareToPlay(double sr,int samplesPerBlock)
{
 currentSampleRate=sr;
 dsp.prepare(sr,samplesPerBlock);
 wetBuffer.setSize(2, juce::jmax(1,samplesPerBlock));
 smoothedMix.reset(sr,0.005); smoothedOutput.reset(sr,0.005); smoothedBypassGain.reset(sr,0.04);
 smoothedMix.setCurrentAndTargetValue(mixParameter->load()/100.0f);
 smoothedOutput.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(outputParameter->load()));
 smoothedBypassGain.setCurrentAndTargetValue(bypassParameter->load()>0.5f?0.0f:1.0f);
 pushParametersToDSP(); dsp.snapToTargets();
 lastPreset=-1;
 setLatencySamples(dsp.getLatencySamples());
}
void ReviOpAmpAudioProcessor::releaseResources(){}
bool ReviOpAmpAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{ const auto& in=layouts.getMainInputChannelSet(); const auto& out=layouts.getMainOutputChannelSet(); return (in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo()) && out==juce::AudioChannelSet::stereo(); }

void ReviOpAmpAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
 juce::ScopedNoDenormals noDenormals;
 for(auto i=getTotalNumInputChannels(); i<getTotalNumOutputChannels(); ++i) buffer.clear(i,0,buffer.getNumSamples());
 applyPresetIfChanged();
 const int numIn=getTotalNumInputChannels(); const int numSamples=buffer.getNumSamples(); if(numIn<1||getTotalNumOutputChannels()<2) return;
 if(wetBuffer.getNumSamples()<numSamples) wetBuffer.setSize(2,numSamples);
 smoothedMix.setTargetValue(mixParameter->load()/100.0f);
 smoothedOutput.setTargetValue(juce::Decibels::decibelsToGain(outputParameter->load()));
 smoothedBypassGain.setTargetValue(bypassParameter->load()>0.5f?0.0f:1.0f);
 const float* inL=buffer.getReadPointer(0); const float* inR=numIn>1?buffer.getReadPointer(1):inL;
 // Copy input into the wet buffer (mono input mirrored to stereo).
 for(int n=0;n<numSamples;++n){ wetBuffer.setSample(0,n,inL[n]); wetBuffer.setSample(1,n,inR[n]); }
 // Push parameter targets into the DSP (it smooths internally),
 // then run it. The DSP runs even while bypassed so its state
 // stays warm and the bypass crossfade has no click on return.
 pushParametersToDSP();
 dsp.process(wetBuffer,numSamples);
 float* outL=buffer.getWritePointer(0); float* outR=buffer.getWritePointer(1);
 for(int n=0;n<numSamples;++n){
   const float mix=smoothedMix.getNextValue(); const float outGain=smoothedOutput.getNextValue(); const float wetAmt=smoothedBypassGain.getNextValue();
   const float dryL=inL[n], dryR=inR[n];
   const float procL=(dryL*(1.0f-mix)+wetBuffer.getSample(0,n)*mix)*outGain;
   const float procR=(dryR*(1.0f-mix)+wetBuffer.getSample(1,n)*mix)*outGain;
   outL[n]=dryL*(1.0f-wetAmt)+procL*wetAmt;
   outR[n]=dryR*(1.0f-wetAmt)+procR*wetAmt;
 }
}
juce::AudioProcessorEditor* ReviOpAmpAudioProcessor::createEditor(){ return new ReviOpAmpAudioProcessorEditor(*this); }
void ReviOpAmpAudioProcessor::getStateInformation(juce::MemoryBlock& dest){ if(auto state=apvts.copyState(); state.isValid()){ juce::ValueTree ab("ABState"); ab.setProperty("activeSlot",activeABSlot,nullptr); ab.setProperty("slotA",keisoplug::snapshotToJSONString(abSlotA),nullptr); ab.setProperty("slotB",keisoplug::snapshotToJSONString(abSlotB),nullptr); state.addChild(ab,-1,nullptr); std::unique_ptr<juce::XmlElement> xml(state.createXml()); copyXmlToBinary(*xml,dest);} }
void ReviOpAmpAudioProcessor::setStateInformation(const void* data,int size){ std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data,size)); if(xml!=nullptr&&xml->hasTagName(apvts.state.getType())){ auto tree=juce::ValueTree::fromXml(*xml); auto ab=tree.getChildWithName("ABState"); abSlotA={}; abSlotB={}; activeABSlot=0; if(ab.isValid()){ abSlotA=keisoplug::snapshotFromJSONString(ab.getProperty("slotA","").toString()); abSlotB=keisoplug::snapshotFromJSONString(ab.getProperty("slotB","").toString()); activeABSlot=juce::jlimit(0,1,(int)ab.getProperty("activeSlot",0)); } apvts.replaceState(tree); lastPreset=-1; } }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){ return new ReviOpAmpAudioProcessor(); }
