#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "virion/virus_import.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <vector>
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
virion::ti2::WaveLibrary waves(){
 virion::ti2::WaveLibrary t;t.indexSharpness.fill(32768);
 auto& w=t.waves[1];w.frames=2;w.stride=5;w.bands.push_back({0x7fffff,2,2,false});
 w.samples={-4194304,0,4194304,0,-4194304,4194304,0,-4194304,0,4194304};return t;
}
virion::ti2::OscillatorTables oscillators(){
 virion::ti2::OscillatorTables t;t.rateOffset=0x18b4ec;t.hasSubMix=t.hasClassic=t.hasPitchWarp=t.hasGrain=t.hasMix=true;
 t.mixProfile={0x600000,0x600000,-0x200000,0x600000,-0x600000,0x200000};
 t.grainProfile={-0x220000,-0x40000,0x80000,0x300000};for(unsigned j=0;j<129;++j)t.grainWindow[j]=int32_t(std::min(8388607u,(j<=64?j:128-j)*131072u));
 for(unsigned j=0;j<13;++j)t.pitchWarp[j]=int32_t(j*65536u);
 for(unsigned j=0;j<33;++j)t.subMix[j]=t.pairedGain[j]=int32_t(std::min(8388607u,j*262144u));
 t.classicSamples={-4194304,0,4194304,0,-4194304,0};for(auto& w:t.classic){w.center=32;w.scale=32;}
 for(unsigned i=0;i<65;++i)t.exponential[i]=int32_t(std::min(8388607.0,std::round(std::exp2(double(i)/64-1)*8388608.0)));
 t.distribution.fill(0x400000);for(unsigned i=19;i<28;++i)t.distribution[i]=0x7fffff;
 for(unsigned i=0;i<5;++i)t.density[i]=int32_t(std::min(8388607u,i*2097152u));
 for(unsigned i=0;i<33;++i)t.spread[i]=int32_t(std::min(8388607u,i*262144u));
 for(unsigned i=0;i<128;++i)t.impulse[i]=0x7fffff;
 return t;
}
void oscillatorOutputAdmission(const virion::ti2::OscillatorTables& tables) {
 using namespace virion;
 auto engine=std::make_unique<Engine>();
 Patch portable;
 portable.oscillator1=Waveform::saw;
 portable.oscillator2=Waveform::pulse;
 portable.oscillator3Routing=Oscillator3Routing::off;
 portable.ti2OscillatorMix=portable.ti2OutputHighpass=true;
 check(engine->setPatch(portable),"native optional oscillator profiles remain portable without a table file");
 const auto before=engine->patch();
 auto imported=portable;
 imported.ti2OriginalParameters.present=true;
 imported.ti2OriginalParameters.values[0]=12;
 check(!engine->loadSingleProgram(imported) && samePatch(engine->patch(),before),
       "TI2 Single cannot substitute analytic oscillator mixing when its tables are absent");
 auto mixerOnly=tables;
 mixerOnly.hasOutputHighpass=false;
 check(engine->setTI2OscillatorTables(mixerOnly) && engine->setPatch(portable),
       "old mixer-only tables retain native optional high-pass behavior");
 check(!engine->setPatch(imported) && samePatch(engine->patch(),before),
       "TI2 Single cannot bypass its requested output high-pass with older tables");
 auto highpassOnly=tables;
 highpassOnly.hasMix=false;
 auto importedHighpass=imported;
 importedHighpass.ti2OscillatorMix=false;
 check(!Engine::supportsTI2OscillatorOutputResources(imported,&highpassOnly) &&
       Engine::supportsTI2OscillatorOutputResources(importedHighpass,&highpassOnly) &&
       !Engine::supportsTI2OscillatorOutputResources(importedHighpass,nullptr),
       "mixer and output high-pass are independently required when selected");
 check(engine->setTI2OscillatorTables(tables) && engine->loadSingleProgram(imported),
       "complete oscillator resources admit a retained TI2 Single");
 check(!engine->setTI2OscillatorTables(mixerOnly) && !engine->setTI2OscillatorTables(highpassOnly),
       "a current TI2 Single prevents either required resource from being removed");
 auto bank=engine->prepareVoiceBank(48000,false,false,false);
 check(bank && bank->setPatch(imported),"prepared voice banks inherit both required resource sections");
}
void wavetableAdmission() {
 using namespace virion;
 using ti2::WaveResourceStatus;
 WavetableLibrary sampled;
 std::vector<std::vector<float>> frames(1,std::vector<float>(64));
 for(size_t i=0;i<64;++i)frames[0][i]=std::sin(2*pi*i/64);
 check(sampled.tables[1].prepare(frames)&&sampled.tables[2].prepare(frames),"portable wavetable fixtures bind");
 auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();
 check(a->setWavetables(&sampled)&&b->setWavetables(&sampled),"portable resource setup");
 Patch portable;
 portable.oscillator2=Waveform::wavetable;portable.oscillatorMix=1;
 portable.wavetableIds[1]=1;portable.gain=.01;
 portable.amplitude={0,0,1,0};portable.filter1Mode=portable.filter2Mode=FilterMode::bypass;
 check(a->setPatch(portable)&&b->setPatch(portable),"ordinary sampled patch remains playable");
 const auto render=[](Engine& engine) {
  engine.prepare(48000);engine.noteOn(69,100);
  std::array<std::array<float,256>,2> audio{};
  engine.render(audio[0].data(),audio[1].data(),audio[0].size());
  engine.panic();return audio;
 };
 const auto portableAudio=render(*b);
 check(std::any_of(portableAudio[0].begin(),portableAudio[0].end(),[](float x){return x!=0;}),
       "portable control emits nonzero audio");
 for(unsigned mode=2;mode<=7;++mode) {
  auto native=portable;
  native.ti2WavePhase=mode==2;
  native.ti2WavePWM[1]=mode==3;
  if(mode>=4)native.ti2GrainMode[1]=uint8_t(mode);
  check(a->ti2WaveResourceStatus(native)==WaveResourceStatus::oscillatorTables &&
        !a->setPatch(native)&&samePatch(a->patch(),portable),
        "TI phase, PWM and Grain/Formant reject a sampled substitute and preserve the old patch");
 }
 auto fm=portable;fm.ti2WaveFmAmount=64;
 check(!a->setPatch(fm)&&!a->setSourcePhaseRoutingMask(2)&&!a->loadSingleProgram(portable,2)&&
       a->sourcePhaseRoutingMask()==0&&render(*a)==portableAudio,
       "TI FM and masked native selection reject sampled substitutes without changing ordinary audio");
 auto routedFm=portable;routedFm.matrixMode=MatrixMode::ti;
 routedFm.tiModulation.slots[0].source=3;
 routedFm.tiModulation.slots[0].destinations[0]=16;
 check(!a->setPatch(routedFm),
       "a TI FM receiver can become active with zero saved amount and requires the native path");
 routedFm.fmMode=FmMode::linear;
 check(a->setPatch(routedFm)&&a->setPatch(portable),
       "explicit portable FM and its matrix control remain available");

 auto library=waves();const auto kernels=oscillators();
 auto commonSync=fm;
 commonSync.oscillator1=Waveform::saw;
 commonSync.ti2HyperSaw[0]=true;
 commonSync.oscillatorSync=true;
 check(b->setTI2OscillatorTables(kernels)&&b->setPatch(commonSync),
       "common HyperSaw Cross-Sync can use the shared amount beside a portable OSC2");
 check(!b->setPatch(commonSync,2)&&samePatch(b->patch(),commonSync)&&b->setPatch(portable),
       "an explicit OSC2 native selection still requires the decoded identity");
 check(a->setTI2Waves(library),"decoded wavetable library may install before oscillator kernels");
 check(render(*a)==portableAudio,"incomplete TI2 resource pair preserves a legacy sampled-table selection");
 check(a->ti2WaveResourceStatus(fm)==WaveResourceStatus::oscillatorTables && !a->setPatch(fm),
       "decoded samples alone do not authorize the native pitch and phase path");
 check(a->setTI2OscillatorTables(kernels)&&b->setTI2Waves(library)&&b->setTI2OscillatorTables(kernels),
       "both native resources bind in ordinary setup order");
 const auto bothLibraries=render(*a);
 check(b->setWavetables(nullptr)&&render(*b)==bothLibraries&&bothLibraries!=portableAudio,
       "ordinary legacy identity retains decoded-table precedence when both libraries supply it");
 auto missingPattern=portable;missingPattern.arpeggiator.mode=ArpMode::up;missingPattern.arpeggiator.pattern=1;
 check(!a->loadSingleProgram(missingPattern,2)&&a->sourcePhaseRoutingMask()==0&&render(*a)==bothLibraries,
       "failure after native resource admission rolls back the joint patch and routing mask");
 auto wrongIdentity=fm;wrongIdentity.wavetableIds[1]=2;
 check(a->ti2WaveResourceStatus(wrongIdentity)==WaveResourceStatus::waveIdentity && !a->setPatch(wrongIdentity,2),
       "a sampled identity cannot replace the selected decoded identity");
 check(a->sourcePhaseRoutingMask()==0&&a->setPatch(fm,2)&&b->setPatch(fm),
       "host mask and retained FM metadata reach the same native route");
 check(render(*a)==render(*b),"legacy raw FM matches explicit native routing");
 auto replacement=library;replacement.waves[2]=replacement.waves[1];replacement.waves[1]={};
 check(!a->setTI2Waves(replacement)&&a->ti2WaveLibrary()->has(1)&&!a->ti2WaveLibrary()->has(2),
       "an in-use native identity cannot be replaced with a missing identity");
 check(a->setWavetables(nullptr),"native playback does not depend on the sampled library");

 auto legacy=portable;
 legacy.ti2OriginalParameters.present=true;
 check(a->setPatch(legacy,0),"older imported state without a phase flag binds decoded playback");
 legacy.ti2WavePhase=true;
 check(b->setPatch(legacy,0)&&render(*a)==render(*b),"retained original metadata selects the native phase path");
 auto grain=portable;grain.ti2GrainMode[1]=7;
 grain.ti2GrainShift[1]=64;grain.ti2GrainSpread[1]=64;
 auto noGrain=kernels;noGrain.hasGrain=false;
 check(b->setTI2OscillatorTables(noGrain)&&b->ti2WaveResourceStatus(grain)==WaveResourceStatus::grainKernel&&
       !b->setPatch(grain),"active Grain/Formant requires the recovered window");
 check(a->setPatch(grain,0)&&!a->setTI2OscillatorTables(noGrain),"active Grain/Formant prevents a resource downgrade");
 auto stale=grain;stale.oscillator2=Waveform::saw;stale.oscillator3=Waveform::wavetable;stale.wavetableIds[2]=2;
 stale.ti2GrainMode[2]=4;
 for(const auto route:{Oscillator3Routing::off,Oscillator3Routing::slave,Oscillator3Routing::classic}) {
  stale.oscillator3Routing=route;
  check(b->ti2WaveResourceStatus(stale,4)==WaveResourceStatus::ready&&b->setPatch(stale,4),
        "inactive or Classic-only OSC3 ignores retained wavetable metadata");
 }
 stale.oscillator3Routing=Oscillator3Routing::legacy;stale.oscillator3Level=1;
 check(b->ti2WaveResourceStatus(stale,4)==WaveResourceStatus::waveIdentity&&!b->setPatch(stale,4),
       "independent wavetable OSC3 requires its selected decoded identity");
 stale.wavetableIds[2]=1;
 check(b->ti2WaveResourceStatus(stale,4)==WaveResourceStatus::grainKernel && !b->setPatch(stale,4),
       "the Grain/Formant resource requirement covers independent OSC3");
 check(a->setPatch(stale,4),"independent OSC3 binds when both native resources are ready");
}
void slaveMuteHistory(const virion::ti2::OscillatorTables& tables) {
 using namespace virion;
 constexpr unsigned mutedFrames=479,openFrames=701;
 using Capture=std::array<Stereo,openFrames>;
 VirusSingle original;
 original.parameterCount=512;
 original.parameters[0]=12;
 original.parameters[163]=64;
 original.parameters[169]=1;
 const auto retained=importVirusSingle(original).patch.ti2OriginalParameters;
 check(retained.present,"Slave fixture retains TI2 Single provenance");

 const auto capture=[&](bool imported,bool bindResource,Oscillator3Routing mutedRoute,
                        bool bank,unsigned block) {
  auto e=std::make_unique<Engine>(48000);
  if(bindResource)check(e->setTI2OscillatorTables(tables),"Slave mix resource installs");
  Patch patch;
  if(imported)patch.ti2OriginalParameters=retained;
  patch.oscillator1=Waveform::sine;
  patch.oscillator2=Waveform::classic;
  patch.oscillator3Routing=mutedRoute;
  patch.oscillatorMix=0.;
  patch.ti2OscillatorMix=true;
  patch.ti2PitchControls=true;
  patch.ti2OscInitPhase=64;
  patch.gain=.025;
  patch.detuneCents=0.;
  patch.amplitude={0.,0.,1.,.02};
  patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
  check(e->setPatch(patch),"muted Slave patch installs");
  e->prepare(48000);

  const auto render=[&](Stereo* output,unsigned count) {
   std::array<float,256> left{},right{};
   for(unsigned offset=0;offset<count;offset+=block){
    const unsigned n=std::min(block,count-offset);
    if(bank)e->renderVoiceBank(output+offset,n);
    else{
     e->render(left.data(),right.data(),n);
     for(unsigned i=0;i<n;++i)output[offset+i]={left[i],right[i]};
    }
   }
  };
  std::array<Stereo,mutedFrames> muted{};
  Capture reopened{};
  allocation_probe::allocations=0;
  allocation_probe::trackAllocations=true;
  e->noteOn(60,100);
  render(muted.data(),muted.size());
  allocation_probe::trackAllocations=false;
  check(!allocation_probe::allocations,"muted Slave phase processing allocates nothing");
  patch.oscillator3Routing=Oscillator3Routing::slave;
  patch.oscillatorMix=1.;
  check(e->setPatch(patch)&&e->activeVoices()==1,"reopening Slave preserves the held voice");
  allocation_probe::allocations=0;
  allocation_probe::trackAllocations=true;
  render(reopened.data(),reopened.size());
  allocation_probe::trackAllocations=false;
  check(!allocation_probe::allocations,"reopened Slave processing allocates nothing");
  return reopened;
 };
 const auto equal=[](const Capture& a,const Capture& b) {
  return std::equal(a.begin(),a.end(),b.begin(),[](Stereo x,Stereo y){
   return x.left==y.left&&x.right==y.right;
  });
 };
 for(const bool bank:{false,true}){
  const auto stopped=capture(true,true,Oscillator3Routing::off,bank,37);
  check(std::any_of(stopped.begin(),stopped.end(),[](Stereo x){return std::abs(x.left)>1e-5;}),
        "reopening the oscillator emits audible samples");
  const auto inaudible=capture(true,true,Oscillator3Routing::slave,bank,37);
  check(equal(inaudible,stopped)&&equal(inaudible,capture(true,true,Oscillator3Routing::slave,bank,251)),
        "imported Slave reopens with the same saved phase as the disabled source");
  for(const bool bindResource:{false,true})
   check(!equal(capture(false,bindResource,Oscillator3Routing::slave,bank,37),
                capture(false,bindResource,Oscillator3Routing::off,bank,37)),
         "native authored Slave keeps its existing muted phase clock");
 }
}
void hyperSyncControls(const virion::ti2::OscillatorTables& tables) {
 using namespace virion::ti2;
 constexpr int32_t rawUnit=65536, full=0x7fffff;
 check(hyperSyncWithFilterEnvelope(0,63,full)==0x7ffffa &&
       hyperSyncWithFilterEnvelope(0,62,full)==0x77fffe,
       "HyperSaw envelope depth retains the measured upper endpoint fractions");
 check(hyperSyncWithFilterEnvelope(32,16,full)==40*rawUnit-1 &&
       hyperSyncWithFilterEnvelope(32,32,full)==64*rawUnit-1,
       "HyperSaw envelope uses the signed FM taper and Q23 truncation");
 check(hyperSyncWithFilterEnvelope(32,32,4227584)==48*rawUnit+8320 &&
       hyperSyncWithFilterEnvelope(32,32,256)==32*rawUnit+64,
       "HyperSaw cross-sync retains fractional controls at partial envelope levels");
 check(hyperSyncWithFilterEnvelope(8,-16,full)==7*rawUnit &&
       hyperSyncWithFilterEnvelope(24,-16,full)==21*rawUnit &&
       hyperSyncWithFilterEnvelope(32,-64,full)==28*rawUnit &&
       hyperSyncWithFilterEnvelope(72,-64,full)==52*rawUnit &&
       hyperSyncWithFilterEnvelope(127,-64,full)==64*rawUnit,
       "HyperSaw downward limit follows the base Cross-Sync curve");
 check(hyperSyncWithFilterEnvelope(32,0,0,32,100)==32*rawUnit+1651300 &&
       hyperSyncWithFilterEnvelope(96,0,0,-32,127)==64*rawUnit+1,
       "HyperSaw velocity modulation retains the firmware's full-range note velocity word");
 check(hyperSyncWithFilterEnvelope(64,16,full,-16,1)==64*rawUnit+520159 &&
       hyperSyncWithFilterEnvelope(64,16,full,16,1)==64*rawUnit+528416 &&
       hyperSyncWithFilterEnvelope(112,32,full,-32,127)==112*rawUnit,
       "HyperSaw adds full-precision modulation before narrowing and clamping");
 // These words come from the original Cross-Sync input observer. Matrix
 // controls enter as Q16 words and the envelope holds its DSP control word.
 constexpr int32_t halfEnvelope=4227584;
 check(hyperSyncWithFilterEnvelope(64,0,full,0,127,131071)==4325375 &&
       hyperSyncWithFilterEnvelope(64,0,full,0,127,-131072)==4063232,
       "HyperSaw matrix destination 16 offsets the raw A27 control");
 check(hyperSyncWithFilterEnvelope(64,0,full,0,127,0,131071)==4259838 &&
       hyperSyncWithFilterEnvelope(64,0,full,0,127,0,-131072)==4128768 &&
       hyperSyncWithFilterEnvelope(64,0,halfEnvelope,0,127,0,580608)==4340607,
       "HyperSaw destination 18 reaches the signed A30 taper before the envelope");
 check(hyperSyncWithFilterEnvelope(64,-32,full,0,127,1048575)==3670016 &&
       hyperSyncWithFilterEnvelope(32,-32,full,0,127,-1048576)==917504 &&
       hyperSyncWithFilterEnvelope(2,16,full,0,127,-4194304)==524287,
       "HyperSaw derives its negative limit from the matrix-adjusted A27");
 check(hyperSyncWithFilterEnvelope(127,0,full,0,127,-131072)==8192000 &&
       hyperSyncWithFilterEnvelope(126,0,full,0,127,32768)==8323072,
       "HyperSaw matrix adjustments precede both A27 endpoint expansion and clamping");
 check(hyperSyncWithFilterEnvelope(112,32,full,0,127,-2097152)==7340031 &&
       hyperSyncWithFilterEnvelope(64,0,full,0,127,-2097152,2097151)==4194301 &&
       hyperSyncWithFilterEnvelope(64,16,halfEnvelope,16,127,-258048,580608)==5163678,
       "HyperSaw sums the routed and stored controls at the original receiver boundaries");
 for(unsigned raw=0;raw<128;++raw) {
  const auto expected=raw==127?full:int32_t(raw)*rawUnit;
  check(hyperSyncWithFilterEnvelope(raw,0,full)==expected &&
        hyperSyncWithFilterEnvelope(raw,32,0)==expected,
        "Neutral envelope and neutral amount both preserve the legacy sync word");
  HyperSawVoice standard,precise;
  OscillatorRandom standardSeed,preciseSeed;
  HyperSawVoice::Coefficients cache;
  for(unsigned i=0;i<128;++i)
   check(standard.process(tables,440./48000.,64,32,0,raw,standardSeed)==
         precise.processWithSyncControl(tables,440./48000.,64,32,0,expected,preciseSeed,
                                        unpreparedOscillatorPitch,&cache),
         "Full-word HyperSaw reproduces the legacy integer control with and without cache");
 }
 HyperSawVoice voice;
 OscillatorRandom seed;
 HyperSawVoice::Coefficients cache;
 for(const int32_t word : {32*rawUnit,32*rawUnit+63}) {
  for(unsigned i=0;i<64;++i)
   voice.processWithSyncControl(tables,440./48000.,64,32,0,word,seed,unpreparedOscillatorPitch,&cache);
  check(cache.syncWord==word,"HyperSaw coefficient cache distinguishes fractional cross-sync");
 }
}

void hyperSyncEnvelopeRouting(const virion::ti2::OscillatorTables& tables) {
 using namespace virion;
 Patch patch;
 patch.oscillator1=Waveform::sine;
 patch.oscillator2=Waveform::saw;
 patch.ti2HyperSaw[1]=true;
 patch.hyperDensity[1]=58;
 patch.hyperSpread[1]=24;
 patch.ti2OscillatorMix=true;
 patch.tiModulation.enabled=true;
 patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
 patch.amplitude={0,0,1,.02};
 patch.filterEnvelope={.012,.02,.8,.03};
 patch.gain=.1;
 const auto render=[&](double mix,int8_t depth,unsigned block,bool liveEdit,
                       int8_t velocityDepth=0,uint8_t matrixDestination=0,
                       const ti2::OscillatorTables* selectedTables=nullptr) {
  auto engine=std::make_unique<Engine>();
  check(engine->setTI2OscillatorTables(selectedTables?*selectedTables:tables),"HyperSaw filter-envelope resource binds");
  auto selected=patch;
  selected.oscillatorMix=mix;
  // The analytic endpoint isolates OSC 1 independently of TI mixer quantization.
  if(mix==0.) selected.ti2OscillatorMix=false;
  const auto enableModulation=[&] {
   selected.tiModulation.filterFmDepth=depth;
   if(matrixDestination)selected.tiModulation.slots[0]={24,{{matrixDestination,0,0}},{{16,0,0}}};
  };
  if(!liveEdit)enableModulation();
  selected.tiModulation.velocityFmDepth=velocityDepth;
  check(engine->setPatch(selected),"HyperSaw filter-envelope patch binds");
  engine->prepare(48000);
  engine->noteOn(69,100);
  std::array<std::array<float,4096>,2> output{};
  allocation_probe::allocations=0;
  allocation_probe::trackAllocations=true;
  for(unsigned offset=0;offset<output[0].size();) {
   if(offset==1024 && liveEdit) {
    enableModulation();
    check(engine->setPatch(selected) && engine->activeVoices()==1,
          "A held HyperSaw note stays active while enabling cross-sync modulation");
   }
   const auto boundary=offset<1024?1024u:unsigned(output[0].size());
   const auto frames=std::min(block,boundary-offset);
   engine->render(output[0].data()+offset,output[1].data()+offset,frames);
   offset+=frames;
  }
  allocation_probe::trackAllocations=false;
  check(allocation_probe::allocations==0,"HyperSaw cross-sync rendering and live A30 edit allocate nothing");
  return output;
 };
 const auto dry=render(1.,0,128,false);
 const auto wet=render(1.,40,128,false);
 check(dry!=wet && wet==render(1.,40,37,false),
       "Filter envelope changes OSC 2 HyperSaw audio independently of callback sizes");
 const auto velocity=render(1.,0,128,false,40);
 check(velocity!=dry && velocity!=wet && velocity==render(1.,0,37,false,40),
       "Velocity independently changes HyperSaw cross-sync without callback dependence");
 check(render(0.,0,128,false)==render(0.,40,128,false),
       "The OSC 2 cross-sync control leaves a soloed OSC 1 unchanged");
 const auto edited=render(1.,40,128,true);
 check(std::equal(dry[0].begin(),dry[0].begin()+1024,edited[0].begin()) &&
       !std::equal(dry[0].begin()+1024,dry[0].end(),edited[0].begin()+1024),
       "The cross-sync edit reaches the already-sounding note");
 for(const uint8_t destination:{16,18,53}) {
  const auto routed=render(1.,0,128,true,0,destination);
  check(routed==render(1.,0,37,true,0,destination) &&
        std::equal(dry[0].begin(),dry[0].begin()+1024,routed[0].begin()) &&
        !std::equal(dry[0].begin()+1024,dry[0].end(),routed[0].begin()+1024),
        "A live HyperSaw matrix route changes cross-sync independently of callback sizes");
 }
 auto older=tables;
 older.hasGrain=older.hasPitchWarp=false;
 check(dry==render(1.,0,37,false,0,0,&older),
       "Zero Cross-Sync renders identically without a pitch-warp curve");
 auto engine=std::make_unique<Engine>();
 check(engine->setTI2OscillatorTables(older) && engine->setPatch(patch),
       "Older resources still render a HyperSaw with zero Cross-Sync and depth");
 patch.tiModulation.filterFmDepth=32;
 check(!engine->setPatch(patch),"A30 with base Cross-Sync zero still needs the recovered pitch curve");
 patch.tiModulation.filterFmDepth=0;
 patch.tiModulation.velocityFmDepth=32;
 check(!engine->setPatch(patch),"A178 with base Cross-Sync zero still needs the recovered pitch curve");
 patch.tiModulation.velocityFmDepth=0;
 patch.tiModulation.slots[0]={24,{{53,0,0}},{{16,0,0}}};
 check(!engine->setPatch(patch),"A matrix route to fixed LFO2 FM depth needs the pitch curve");
 patch.tiModulation.slots={};
 patch.tiModulation.lfos[0].destination=53;
 patch.tiModulation.lfos[0].amount=16;
 check(!engine->setPatch(patch),"An assignable LFO route to fixed LFO2 FM depth needs the pitch curve");
}


void hyperSaw1CommonSync(const virion::ti2::OscillatorTables& tables) {
 using namespace virion;
 auto endpointTables=tables;
 endpointTables.mixProfile={0x400000,0x400000,-0x400000,0x400000,-0x400000,0x400000};
 const auto render=[&](const Patch& patch,unsigned block=128) {
  auto engine=std::make_unique<Engine>(48000.);
  check(engine->setTI2OscillatorTables(endpointTables)&&engine->setPatch(patch),
        "Oscillator 1 Cross-Sync endpoint resources and patch bind");
  engine->prepare(48000.);
  engine->noteOn(69,100);
  std::array<std::array<float,4096>,2> output{};
  allocation_probe::allocations=0;
  allocation_probe::trackAllocations=true;
  for(unsigned offset=0;offset<output[0].size();offset+=block)
   engine->render(output[0].data()+offset,output[1].data()+offset,
                  std::min<unsigned>(block,unsigned(output[0].size())-offset));
  allocation_probe::trackAllocations=false;
  check(allocation_probe::allocations==0,"Oscillator 1 Cross-Sync renders without allocations");
  check(std::any_of(output[0].begin(),output[0].end(),[](float value){return value!=0.f;}),
        "The selected Cross-Sync endpoint renders audible audio");
  return output;
 };
 Patch patch;
 patch.oscillator1=Waveform::saw;
 patch.oscillator2=Waveform::sine;
 patch.ti2HyperSaw[0]=true;
 patch.hyperDensity[0]=58;
 patch.hyperSpread[0]=24;
 patch.ti2OscillatorMix=true;
 patch.tiModulation.enabled=true;
 patch.tiModulation.classicFmSource=2;
 patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
 patch.amplitude={0,0,1,.02};
 patch.filterEnvelope={.012,.02,.8,.03};
 patch.gain=.1;
 const auto activeControls=[](Patch selected) {
  selected.tiModulation.classicFmAmount=48;
  selected.tiModulation.filterFmDepth=24;
  selected.tiModulation.velocityFmDepth=16;
  return selected;
 };
 patch.oscillatorMix=0.;
 check(render(patch)==render(activeControls(patch)),
       "The common FM controls leave a soloed Oscillator 1 HyperSaw unchanged with Sync off");
 patch.oscillatorSync=true;
 const auto sync1=activeControls(patch);
 check(render(patch)!=render(sync1) && render(sync1)==render(sync1,37),
       "The common FM controls reach Oscillator 1 HyperSaw with Sync on, across callback partitions");
 patch.oscillatorMix=1.;
 patch.oscillatorSync=false;
 check(render(patch)!=render(activeControls(patch)),
       "A soloed Classic Oscillator 2 responds to its FM controls with Sync off");
 patch.oscillatorSync=true;
 check(render(patch)==render(activeControls(patch)),
       "Oscillator 1 HyperSaw with Sync on diverts the common FM controls away from Classic Oscillator 2");
}

void hyperSawResourceAdmission(const virion::ti2::OscillatorTables& tables) {
 using namespace virion;
 auto engine=std::make_unique<Engine>();
 const auto initial=engine->patch();
 auto legacy=tables;
 legacy.hasSubMix=legacy.hasClassic=legacy.hasPitchWarp=legacy.hasGrain=legacy.hasMix=false;
 legacy.subMix={};legacy.pairedGain={};
 auto hyper=initial;
 hyper.oscillator2=Waveform::saw;
 hyper.ti2HyperSaw[1]=true;
 check(!engine->setPatch(hyper) && samePatch(engine->patch(),initial),
       "HyperSaw without original tables is rejected before changing the current patch");
 check(engine->setTI2OscillatorTables(legacy) && !engine->setPatch(hyper) && samePatch(engine->patch(),initial),
       "A legacy resource without paired gain and Sub Mix cannot select HyperSaw");
 auto inactive=hyper;
 inactive.oscillator2=Waveform::sine;
 inactive.oscillator3=Waveform::saw;
 inactive.ti2HyperSaw[2]=true;
 inactive.oscillator3Routing=Oscillator3Routing::off;
 check(engine->setPatch(inactive),"Inactive HyperSaw flags do not require its resource");
 inactive.oscillator3Routing=Oscillator3Routing::legacy;
 check(!engine->setPatch(inactive) && engine->patch().oscillator3Routing==Oscillator3Routing::off,
       "Activating an independent third HyperSaw requires paired gain and Sub Mix");
 check(engine->setTI2OscillatorTables(tables) && engine->setPatch(hyper),
       "Complete original resources admit HyperSaw");
 check(!engine->setTI2OscillatorTables(legacy) && samePatch(engine->patch(),hyper),
       "An idle engine preserves the admitted HyperSaw on resource replacement failure");
 hyper.hyperSync[1]=64;
 check(engine->setPatch(hyper),"The original pitch-warp curve remains available after rejection");
}

void classicAtlasAdmission(const virion::ti2::OscillatorTables& tables) {
 using namespace virion;
 auto engine=std::make_unique<Engine>();
 Patch portable;
 portable.oscillator1=Waveform::sine;
 portable.oscillator2=Waveform::classic;
 portable.oscillator3Routing=Oscillator3Routing::off;
 check(engine->setPatch(portable),"Portable sine and Classic work without the TI atlas");

 auto imported=portable;
 imported.ti2OriginalParameters.present=true;
 imported.ti2ClassicSourceGain=true;
 check(!engine->setPatch(imported) && samePatch(engine->patch(),portable),
       "An imported spectral source requires its original atlas before changing the current patch");
 imported.oscillator1=Waveform::saw;imported.oscillator2=Waveform::pulse;
 check(engine->setPatch(imported),"Imported Saw and Pulse endpoints do not require a spectral atlas");
 imported.oscillator3=Waveform::sine;
 check(engine->setPatch(imported),"An inactive third oscillator does not require a spectral atlas");
 imported.oscillator3Routing=Oscillator3Routing::classic;
 check(!engine->setPatch(imported) && engine->patch().oscillator3Routing==Oscillator3Routing::off,
       "Activating the imported spectral third oscillator requires its atlas");

 auto noAtlas=tables;
 noAtlas.hasClassic=false;
 check(engine->setTI2OscillatorTables(noAtlas) && !engine->setPatch(imported),
       "A valid older oscillator resource cannot substitute for the missing spectral atlas");
 check(engine->setTI2OscillatorTables(tables) && engine->setPatch(imported),
       "The original spectral atlas admits the imported third oscillator");
 check(!engine->setTI2OscillatorTables(noAtlas) && samePatch(engine->patch(),imported),
       "An idle engine preserves the admitted Classic patch if the atlas replacement fails");

 imported.oscillator3Routing=Oscillator3Routing::off;
 imported.oscillator2=Waveform::classic;imported.classicWaveIds[1]=2;
 check(engine->setPatch(imported),"The original atlas admits a distinct Classic wave identity");
 auto noOriginal=std::make_unique<Engine>();
 ClassicWaveLibrary portableAtlas;
 check(portableAtlas.tables[2].prepare({std::vector<float>(64,.5f)}) && noOriginal->setClassicWaveforms(&portableAtlas) &&
       !noOriginal->setPatch(imported),"Sampled Classic data cannot stand in for an imported TI spectral atlas");

 auto slave=portable;
 slave.oscillator1=Waveform::saw;
 slave.oscillator2=Waveform::saw;
 slave.oscillator3Routing=Oscillator3Routing::slave;
 slave.classicShapes[1]=0.25;
 slave.classicWaveIds[1]=2;
 check(noOriginal->setPatch(slave),"Native-authored Slave retains its portable Classic source");
 auto importedSlave=slave;
 importedSlave.ti2OriginalParameters.present=true;
 importedSlave.ti2ClassicSourceGain=true;
 check(!noOriginal->setPatch(importedSlave) && samePatch(noOriginal->patch(),slave),
       "Imported OSC3 Slave requires the TI atlas even when OSC1 and OSC2 are Saw");
 check(noOriginal->setTI2OscillatorTables(noAtlas) && !noOriginal->setPatch(importedSlave),
       "An older TI resource and a sampled Classic atlas cannot substitute for the imported Slave source");
 check(noOriginal->setTI2OscillatorTables(tables) && noOriginal->setPatch(importedSlave),
       "The original TI atlas admits the imported Slave source");
 check(!noOriginal->setTI2OscillatorTables(noAtlas) && samePatch(noOriginal->patch(),importedSlave),
       "An admitted imported Slave retains its atlas when a resource downgrade is rejected");
 importedSlave.oscillator3Routing=Oscillator3Routing::off;
 check(noOriginal->setPatch(importedSlave) && noOriginal->setTI2OscillatorTables(noAtlas),
       "Disabling the imported Slave permits the atlas downgrade for standalone Saw endpoints");
}

void ti2SubRouting(const virion::ti2::OscillatorTables& tables) {
 using namespace virion;
 enum class Source { classic, hyperSaw, wavetable };
 constexpr auto classic=Source::classic, hyperSaw=Source::hyperSaw, wavetable=Source::wavetable;
 const auto render=[&](Source source1,Source source2,double mix,double sub,SubWaveform shape,
                       unsigned block=128,
                       FilterRouting route=FilterRouting::serial,double filterBalance=0.,int8_t depth=0) {
  auto engine=std::make_unique<Engine>();
  check(engine->setTI2OscillatorTables(tables),"Sub routing oscillator resource binds");
  Patch patch;
  const auto wave=[&](Source source) {
   if(source==hyperSaw)return Waveform::saw;
   return source==wavetable?Waveform::wavetable:Waveform::sine;
  };
  patch.oscillator1=wave(source1);
  patch.oscillator2=wave(source2);
  patch.ti2HyperSaw={source1==hyperSaw,source2==hyperSaw,false};
  if(source1==wavetable || source2==wavetable) {
   check(engine->setTI2Waves(waves()),"Sub routing wavetable fixture binds");
   patch.wavetableIds={1,1,0};
   patch.ti2WavePhase=true;
   patch.ti2OscInitPhase=1;
  }
  patch.hyperDensity={58,58,0};
  patch.hyperSpread={24,24,0};
  patch.ti2OscillatorMix=true;
  patch.tiModulation.enabled=true;
  patch.oscillatorMix=mix;
  patch.subLevel=sub;
  if(depth!=0) patch.tiModulation.slots[0]={28,{{21,0,0}},{{depth,0,0}}};
  patch.subWaveform=shape;
  patch.filterRouting=route;
  patch.filterBalance=filterBalance;
  patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
  patch.amplitude={0,0,1,.02};
  patch.gain=.1;
  check(engine->setPatch(patch),"Sub routing patch binds");
  engine->prepare(48000);
  engine->noteOn(69,100);
  std::array<std::array<float,4096>,2> output{};
  allocation_probe::allocations=0;
  allocation_probe::trackAllocations=true;
  for(unsigned offset=0;offset<output[0].size();offset+=block) {
   const auto frames=std::min<unsigned>(block,unsigned(output[0].size())-offset);
   engine->render(output[0].data()+offset,output[1].data()+offset,frames);
  }
  allocation_probe::trackAllocations=false;
  check(allocation_probe::allocations==0,"Sub routing allocates nothing while rendering");
  return output;
 };
 constexpr auto square=SubWaveform::square;
 constexpr auto triangle=SubWaveform::triangle;
 constexpr double level=64./127.,middle=64./127.;
 const auto leftSquare=render(classic,hyperSaw,0.,level,square);
 const auto leftTriangle=render(classic,hyperSaw,0.,level,triangle);
 check(leftSquare!=leftTriangle && leftSquare!=render(classic,hyperSaw,0.,0.,square),
       "The Classic sub is active and shape-sensitive when OSC 1 is soloed");
 const auto rightSquare=render(classic,hyperSaw,1.,level,square);
 check(rightSquare!=render(classic,hyperSaw,1.,0.,square) &&
       rightSquare==render(classic,hyperSaw,1.,level,triangle),
       "The soloed OSC 2 HyperSaw embeds the sub with its own waveform");
 check(render(hyperSaw,classic,1.,level,square)==render(hyperSaw,classic,1.,0.,square),
       "A muted OSC 1 HyperSaw takes its sub with it");
 for(double mix:{0.,middle,1.}) {
  const auto pair=render(hyperSaw,hyperSaw,mix,level,square);
  check(pair!=render(hyperSaw,hyperSaw,mix,0.,square) && pair==render(hyperSaw,hyperSaw,mix,level,triangle),
        "Both HyperSaw carriers take Sub Volume independently of the Classic sub shape");
  check(pair==render(hyperSaw,hyperSaw,mix,level,square,37),
        "Both embedded sub streams survive irregular callback partitions exactly");
 }
 const auto middleSquare=render(classic,hyperSaw,middle,level,square);
 const auto middleTriangle=render(classic,hyperSaw,middle,level,triangle);
 const auto spread=[](const auto& first,const auto& second) {
  double sum=0;
  for(unsigned i=0;i<first[0].size();++i) {
   const double difference=double(first[0][i])-second[0][i];
   sum+=difference*difference;
  }
  return std::sqrt(sum);
 };
 const double weight=ti2::oscillatorMixWeights(tables,64<<16)[0];
 check(std::abs(spread(middleTriangle,middleSquare)/spread(leftTriangle,leftSquare)-weight)<1e-5,
       "The mixed Classic sub follows OSC 1 balance alongside OSC 2 HyperSaw");
 check(render(classic,classic,1.,level,square)!=render(classic,classic,1.,level,triangle),
       "The ordinary Classic sub remains available at both Classic balances");
 for(double mix:{0.,1.}) {
  check(render(wavetable,classic,mix,level,square)==render(wavetable,classic,mix,0.,square),
        "OSC 1 wavetable has no separate Sub signal at either balance endpoint");
 }
 check(render(classic,wavetable,0.,level,square)!=render(classic,wavetable,0.,level,triangle) &&
       render(classic,wavetable,1.,level,square)==render(classic,wavetable,1.,0.,square),
       "OSC 2 wavetable leaves the Classic sub on the OSC 1 side and has no embedded sub");
 const auto tableLeft=render(classic,wavetable,0.,level,square);
 const auto tableLeftTriangle=render(classic,wavetable,0.,level,triangle);
 const auto tableCenter=render(classic,wavetable,middle,level,square);
 const auto tableCenterTriangle=render(classic,wavetable,middle,level,triangle);
 check(std::abs(spread(tableCenterTriangle,tableCenter)/spread(tableLeftTriangle,tableLeft)-weight)<1e-5,
       "The Classic sub follows OSC 1 balance alongside OSC 2 wavetable");
 constexpr auto split=FilterRouting::split;
 check(render(classic,hyperSaw,1.,level,square,128,split,0.)==
       render(classic,hyperSaw,1.,0.,square,128,split,0.) &&
       render(classic,hyperSaw,1.,level,square,128,split,1.)!=
       render(classic,hyperSaw,1.,0.,square,128,split,1.),
       "Split sends OSC 2's embedded sub to Filter 2");
 constexpr auto serial=FilterRouting::serial;
 for(const int8_t depth:{-12,12}) {
  const auto modulated=render(classic,hyperSaw,1.,level,square,37,serial,0.,depth);
  const auto manual=render(classic,hyperSaw,1.,double(64-depth)/127.,square);
  check(modulated==manual,"Sub matrix amount uses original raw level steps on OSC 2 HyperSaw");
 }
}

void classicAuxiliaryMixer(const virion::ti2::OscillatorTables& sources) {
 using namespace virion;
 ti2::EnvelopeTables envelope;
 envelope.hasSustainSlope = true;
 envelope.attack.fill(16384);
 envelope.decay.fill(8192);
 for (unsigned i = 0; i < envelope.sustain.size(); ++i)
  envelope.sustain[i] = std::int32_t(std::int64_t(i) * i * 0x7fffff / 1024);
 ti2::FilterTables filters;
 for (auto& gain : filters.gain) gain.fill(0x7fffff);

 const auto render = [&](bool recovered, bool sub, bool ring,
                         UnisonCount unison, unsigned block) {
  auto engine = std::make_unique<Engine>();
  check(engine->setTI2EnvelopeTables(envelope) && engine->setTI2OscillatorTables(sources) &&
        engine->setTI2FilterTables(filters), "Classic auxiliary mixer resources bind");
  auto patch = Patch{};
  patch.oscillator1 = patch.oscillator2 = Waveform::sine;
  patch.oscillator2Semitones = 7;
  patch.oscillatorMix = 0.;
  patch.ti2OscillatorMix = patch.ti2ClassicFilters = true;
  patch.filter2Mode = FilterMode::lowpass12;
  patch.ti2ClassicSourceGain = recovered;
  patch.subWaveform = SubWaveform::triangle;
  patch.subLevel = sub ? 110. / 127. : 0.;
  patch.ringModLevel = ring ? 1. : 0.;
  patch.unison = unison;
  patch.unisonDetuneCents = patch.unisonStereoSpread = 0.;
  patch.amplitude = {0., 0., 1., 0.};
  patch.gain = .005;
  if (Engine::supportsNeonVoiceBatching())
   check(engine->setNeonVoiceBatching(true), "Classic mixer can render through paired filters");
  check(engine->setPatch(patch), "Classic auxiliary mixer patch binds");
  engine->noteOn(60, 100);
  std::vector<float> left(2048), right(left.size());
  allocation_probe::allocations = 0;
  allocation_probe::trackAllocations = true;
  for (unsigned offset = 0; offset < left.size(); offset += block) {
   const auto count = std::min<std::size_t>(block, left.size() - offset);
   engine->render(left.data() + offset, right.data() + offset, count);
  }
  allocation_probe::trackAllocations = false;
  check(allocation_probe::allocations == 0, "Classic auxiliary mixer allocates nothing");
  return left;
 };
 for (const auto count : {UnisonCount::one, UnisonCount::four}) {
  for (const bool recovered : {false, true}) {
   const auto main = render(recovered, false, false, count, 128);
   const auto sub = render(recovered, true, false, count, 128);
   const auto ring = render(recovered, false, true, count, 128);
   const auto both = render(recovered, true, true, count, 128);
   check(both == render(recovered, true, true, count, 37),
         "sub/ring mix is independent of rendering partition");
   double maxCross = 0.;
   for (unsigned i = 0; i < both.size(); ++i)
    maxCross = std::max(maxCross, std::abs(double(both[i]) - sub[i] - ring[i] + main[i]));
   check(recovered ? maxCross > 1e-4 : maxCross < 1e-6,
         "sub appears in the ring product only in the recovered Classic topology");
  }
 }
}
void residentBootstrap(const virion::ti2::WaveLibrary& library,const virion::ti2::OscillatorTables& tables,unsigned streamed){
 using namespace virion;
 for(unsigned identity:{0u,streamed})for(unsigned partition:{1u,37u,256u}) {
  auto enabled=std::make_unique<Engine>(),disabled=std::make_unique<Engine>(),split=std::make_unique<Engine>();
  auto defaultProfile=std::make_unique<Engine>(),off=std::make_unique<Engine>();
  Patch patch;patch.oscillator1=patch.oscillator2=Waveform::wavetable;patch.wavetableIds={uint8_t(identity),uint8_t(identity),0};
  patch.ti2WavePhase=true;patch.ti2OscInitPhase=1;patch.amplitude={0,0,1,0};patch.gain=.01;
  patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
  for(auto* engine:{enabled.get(),disabled.get(),split.get()}) {
   check(engine->setTI2Waves(library)&&engine->setTI2OscillatorTables(tables),"resident/streamed bootstrap resources bind");
   check(engine->setTI2ResidentWave(true),"resident-wave profile explicitly enables");
   patch.ti2WaveBootstrap=engine!=disabled.get();check(engine->setPatch(patch),"resident/streamed bootstrap patch binds");
   engine->prepare(48000);engine->noteOn(57,100);
  }
  patch.ti2WaveBootstrap=true;
  for(auto* engine:{defaultProfile.get(),off.get()}) {
   check(engine->setTI2Waves(library)&&engine->setTI2OscillatorTables(tables)&&engine->setPatch(patch),"default resident-wave profile binds");
   if(engine==off.get())check(engine->setTI2ResidentWave(true)&&engine->setTI2ResidentWave(false),"resident-wave profile disables before voices start");
   engine->prepare(48000);engine->noteOn(57,100);
  }
  std::vector<float> left(16384),right(left.size()),dryLeft(left.size()),dryRight(left.size()),splitLeft(left.size()),splitRight(left.size());
  std::vector<float> defaultLeft(left.size()),defaultRight(left.size()),offLeft(left.size()),offRight(left.size());
  allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  enabled->render(left.data(),right.data(),left.size());disabled->render(dryLeft.data(),dryRight.data(),left.size());
  defaultProfile->render(defaultLeft.data(),defaultRight.data(),left.size());off->render(offLeft.data(),offRight.data(),left.size());
  for(std::size_t offset=0;offset<left.size();) {const auto count=std::min<std::size_t>(partition,left.size()-offset);split->render(splitLeft.data()+offset,splitRight.data()+offset,count);offset+=count;}
  allocation_probe::trackAllocations=false;
  check(!allocation_probe::allocations&&left==splitLeft&&right==splitRight,"resident/streamed bootstrap is allocation-free and callback independent");
  check(defaultLeft==offLeft&&defaultRight==offRight,"default and explicit OFF resident-wave profiles are byte-identical");
  bool coldAudible=false;
  for(std::size_t i=0;i<left.size();++i) {
   if(i<64) {coldAudible|=dryLeft[i]!=0||dryRight[i]!=0;check(defaultLeft[i]==0&&defaultRight[i]==0,"default profile preserves legacy cold vector");if(identity)check(left[i]==0&&right[i]==0,"streamed wave retains its cold vector");}
   if(identity==0||i>=64)check(left[i]==dryLeft[i]&&right[i]==dryRight[i],"resident wave is immediately ready; bootstrap never shifts source phase");
   if(i>=64||identity)check(left[i]==defaultLeft[i]&&right[i]==defaultRight[i],"resident opt-in changes only the resident cold vector");
  }
  check(coldAudible,"bootstrap null/negative control has audible cold source");
 }
}
void residentBankProfile(const virion::ti2::WaveLibrary& library,const virion::ti2::OscillatorTables& tables,unsigned streamed) {
 using namespace virion;
 enum class Edit {none,pwm,grain,fromSine};
 const auto capture=[&](unsigned identity,std::optional<bool> immediate,bool imported,
                         bool workerBank,unsigned phase,Edit edit=Edit::none,unsigned fm=0,
                         unsigned source=1,bool routedFm=false) {
  auto primary=std::make_unique<Engine>();
  check(primary->setTI2OscillatorTables(tables)&&primary->setTI2Waves(library),"worker resident-wave resources install");
  if(immediate)check(primary->setTI2ResidentWave(*immediate),"resident-wave override configures before creation");
  auto worker=workerBank?primary->prepareVoiceBank(48000,false,false,false):nullptr;
  check(!workerBank||bool(worker),"resident-wave worker prepares");
  auto& engine=workerBank?*worker:*primary;
  Patch patch;
  patch.oscillator1=patch.oscillator2=Waveform::wavetable;
  auto& audibleWave=source==0?patch.oscillator1:patch.oscillator2;
  if(edit==Edit::fromSine)audibleWave=Waveform::sine;
  patch.wavetableIds={uint8_t(streamed),uint8_t(streamed),0};
  patch.wavetableIds[source]=uint8_t(identity);
  patch.ti2WavePhase=patch.ti2WaveBootstrap=true;
  patch.ti2OscInitPhase=uint8_t(phase);
  patch.oscillator2Semitones=0.;patch.oscillatorMix=double(source);
  patch.ti2PitchControls=imported;
  patch.ti2OriginalParameters.present=imported;
  patch.ti2OriginalParameters.values[0]=12;
  patch.ti2FineRaw=0;patch.detuneCents=0.;
  patch.ti2WaveFmAmount=uint8_t(fm);
  if(source==0&&(fm!=0||routedFm))patch.oscillatorMix=.5;
  patch.tiModulation.enabled=routedFm;
  patch.tiModulation.filterFmDepth=routedFm?24:0;
  patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
  patch.amplitude={0.,0.,1.,0.};patch.gain=.01;
  check(engine.loadSingleProgram(patch),"renderer recalls resident-wave comparison patch");
  engine.prepare(48000);
  engine.noteOn(57,100);
  std::array<Stereo,128> result{};
  const auto render=[&](unsigned offset,unsigned count) {
   if(workerBank)engine.renderVoiceBank(result.data()+offset,count);
   else {
    std::array<float,128> left{},right{};
    engine.render(left.data(),right.data(),count);
    for(unsigned i=0;i<count;++i)result[offset+i]={left[i],right[i]};
   }
  };
  render(0,37);
  if(edit!=Edit::none) {
   if(edit==Edit::fromSine) {
    audibleWave=Waveform::wavetable;
    patch.ti2OscInitPhase=43;
   }
   patch.ti2WavePWM[source]=edit==Edit::pwm;
   patch.ti2GrainMode[source]=edit==Edit::grain?5:0;
   check(engine.setPatch(patch),"resident source can change model during its first vector");
  }
  render(37,result.size()-37);
  return result;
 };
 const auto audible=[](Stereo x){return x.left!=0.||x.right!=0.;};
 const auto audibleFirstVector=[&](unsigned identity,std::optional<bool> immediate,bool imported=false,
                                   bool workerBank=true,unsigned phase=43,unsigned fm=0,unsigned source=1) {
  const auto result=capture(identity,immediate,imported,workerBank,phase,Edit::none,fm,source);
  check(std::any_of(result.begin()+64,result.end(),audible),"worker source is audible after its first vector");
  return std::any_of(result.begin(),result.begin()+64,audible);
 };
 check(audibleFirstVector(0,true) && !audibleFirstVector(0,false),"worker inherits the explicit resident-wave comparison profile");
 check(!audibleFirstVector(streamed,true) && !audibleFirstVector(streamed,false),"streamed waves keep the same first-vector behavior on a worker");
 if(tables.hasRawPitch)for(bool worker:{false,true}) {
  check(audibleFirstVector(0,std::nullopt,true,worker,43,0,0),"fixed-phase TI2 OSC1 reads resident ROM during its first vector");
  check(!audibleFirstVector(0,false,true,worker,43,0,0),"OSC1 explicit OFF preserves the modeled cold control");
  check(!audibleFirstVector(0,std::nullopt,true,worker,0,0,0) &&
        !audibleFirstVector(streamed,std::nullopt,true,worker,43,0,0),"OSC1 free phase and streamed identities remain cold controls");
  check(audibleFirstVector(0,std::nullopt,true,worker),"fixed-phase TI2 OSC2 reads resident ROM during its first vector");
  check(!audibleFirstVector(0,false,true,worker),"explicit OFF still gives a cold-vector control");
  check(!audibleFirstVector(0,std::nullopt,true,worker,0) &&
        !audibleFirstVector(streamed,std::nullopt,true,worker),"free-phase and streamed programs retain their existing startup");
  check(!audibleFirstVector(0,std::nullopt,true,worker,43,12),"an active FM vector does not qualify for the automatic ROM start");
  for(unsigned source:{0u,1u})for(auto edit:{Edit::pwm,Edit::grain}) {
   const auto automatic=capture(0,std::nullopt,true,worker,43,edit,0,source);
   const auto explicitRom=capture(0,true,true,worker,43,edit,0,source);
   check(std::equal(automatic.begin(),automatic.end(),explicitRom.begin(),[](Stereo a,Stereo b){
     return a.left==b.left&&a.right==b.right;
   }),"both wave taps keep the latched ROM reads across a held model edit");
  }
  const auto sameStereo=[](Stereo a,Stereo b){return a.left==b.left&&a.right==b.right;};
  for(unsigned source:{0u,1u}) {
   const auto heldFree=capture(0,std::nullopt,true,worker,0,Edit::fromSine,0,source);
   const auto heldFreeControl=capture(0,false,true,worker,0,Edit::fromSine,0,source);
   const auto forcedRom=capture(0,true,true,worker,0,Edit::fromSine,0,source);
   check(std::equal(heldFree.begin(),heldFree.end(),heldFreeControl.begin(),sameStereo),
         "editing a held free-phase sine into a fixed ROM wave does not enable automatic ROM startup");
   check(!std::equal(heldFree.begin()+37,heldFree.end(),forcedRom.begin()+37,sameStereo),
         "forcing ROM playback changes the held model edit control");
  }
  for(bool routedFm:{false,true}) {
   const unsigned fm=routedFm?0:12;
   const auto automatic=capture(0,std::nullopt,true,worker,43,Edit::none,fm,0,routedFm);
   const auto off=capture(0,false,true,worker,43,Edit::none,fm,0,routedFm);
   const auto forced=capture(0,true,true,worker,43,Edit::none,fm,0,routedFm);
   check(std::equal(automatic.begin(),automatic.end(),off.begin(),sameStereo),
         "OSC1 feeding active or envelope-routed Wave FM keeps the explicit OFF playback");
   check(!std::equal(forced.begin(),forced.end(),off.begin(),sameStereo),
         "forcing OSC1 ROM reads changes the corresponding Wave FM negative control");
  }
 }
}
}
int main(int argc,char** argv){
 using namespace virion;
 // Keep the many complete synth instances off the platform's main stack.
 // Allocation probes below still cover only the realtime processing regions.
 ti2::WavetablePhase shortPhase;ti2::OscillatorRandom shortNoise;std::array<int32_t,16> phaseInput{},phaseOutput{};
 shortPhase.process(phaseOutput,phaseInput,0x258c0,0,1,1,shortNoise);
 check(shortPhase.cursor==16&&shortPhase.phase==phaseOutput.back(),"phase vectors default to their actual capacity");
 const auto savedPhase=shortPhase.phase;bool badFrames=false;
 try{shortPhase.process(phaseOutput,phaseInput,0x258c0,0,1,1,shortNoise,64);}catch(const std::invalid_argument&){badFrames=true;}
 check(badFrames&&shortPhase.phase==savedPhase,"oversized phase vectors fail before modifying state");
 auto library=waves();check(library.valid(),"synthetic two-frame original wave is valid");
 wavetableAdmission();
 auto outputResources=oscillators();
 outputResources.hasOutputHighpass=true;
 outputResources.outputHighpassProfile={0x3ff000,0x1000};
 oscillatorOutputAdmission(outputResources);
 slaveMuteHistory(oscillators());
 hyperSawResourceAdmission(oscillators());
 classicAtlasAdmission(oscillators());
 classicAuxiliaryMixer(oscillators());
 ti2SubRouting(oscillators());
 hyperSyncControls(oscillators());
 hyperSyncEnvelopeRouting(oscillators());
 hyperSaw1CommonSync(oscillators());
 auto aOwner=std::make_unique<Engine>();auto& a=*aOwner;auto bOwner=std::make_unique<Engine>();auto& b=*bOwner;check(a.setTI2Waves(library)&&b.setTI2Waves(library),"original waves install without sampled-wave fallback");
 library.waves[1].samples.assign(10,0);
 Patch p;p.oscillator1=p.oscillator2=Waveform::wavetable;p.wavetableIds={1,1,0};p.wavetablePositions={.25,.25,0};p.amplitude={0,0,1,.02};p.gain=.2;
 check(a.setPatch(p)&&b.setPatch(p),"native wave patches bind decoded resource");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);
 check(!a.setTI2Waves(library),"wave resources reject replacement during active voices");
 std::vector<float> al(8192),ar(8192),bl(8192),br(8192);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 a.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"decoded wave rendering allocates nothing");
 check(al==bl&&ar==br,"wave ownership and callback block independence");double energy=0;for(auto v:al){check(std::isfinite(v),"finite table audio");energy+=v*v;}check(energy>.01,"decoded waves drive audible native engine");
 a.panic();b.panic();p.modulationMatrix[0]={ModSource::lfo1, {{{ModDestination::wavetablePosition1,.4}}}};p.lfos[0].rateHz=3;
 p.ti2WavePhase=true;p.ti2WaveFmAmount=64;p.ti2WaveFmMode=1;p.ti2OscInitPhase=1;
 const auto phaseTables=oscillators();check(a.setTI2OscillatorTables(phaseTables)&&b.setTI2OscillatorTables(phaseTables),"phase resources install");
 check(a.setPatch(p)&&b.setPatch(p),"native phase/FM parameters bind");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 a.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;
 check(!allocation_probe::allocations&&al==bl&&ar==br,"streaming phase/FM output is allocation-free and callback independent");
 p.ti2OscInitPhase=64;b.panic();check(b.setPatch(p),"advanced fixed phase alternative binds");b.prepare(48000);b.noteOn(69,100);b.render(bl.data(),br.data(),bl.size());
 check(al!=bl||ar!=br,"oscillator2 preserves the encoded nonzero phase control instead of using oscillator1 half-cycle");
 p.ti2OscInitPhase=1;
 p.ti2WaveFmMode=0;b.panic();check(b.setPatch(p),"frequency FM mode binds");b.prepare(48000);b.noteOn(69,100);b.render(bl.data(),br.data(),bl.size());
 check(al!=bl,"frequency and phase modulation reach distinct audible paths");
 p.ti2WavePWM={true,true,false};p.ti2WavePWMWidth={32,96,0};p.ti2WavePWMDetune={0,100,0};
 a.panic();b.panic();check(a.setPatch(p)&&b.setPatch(p),"Wave PWM controls bind decoded tables");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 a.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations&&al==bl&&ar==br,"Wave PWM is allocation-free and callback independent");
 p.ti2WavePWMWidth[0]=100;b.panic();check(b.setPatch(p),"Wave PWM width change binds");b.prepare(48000);b.noteOn(69,100);b.render(bl.data(),br.data(),bl.size());check(al!=bl,"Wave PWM width changes native audio");
 const auto widthAudio=bl;p.ti2WavePWMDetune[0]=127;b.panic();check(b.setPatch(p),"Wave PWM detune change binds");b.prepare(48000);b.noteOn(69,100);b.render(bl.data(),br.data(),bl.size());check(bl!=widthAudio,"Wave PWM internal detune changes native audio");
 p.ti2WavePWM={false,false,false};
 for(unsigned mode=4;mode<=7;++mode) {
  p.ti2GrainMode={uint8_t(mode),uint8_t(mode),0};p.ti2GrainSpread={64,64,0};p.ti2GrainShift={64,64,0};p.ti2GrainDetune={32,64,0};
  a.panic();b.panic();check(a.setPatch(p)&&b.setPatch(p),"all four native grain/formant modes bind");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);
  allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  a.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
  allocation_probe::trackAllocations=false;check(!allocation_probe::allocations&&al==bl&&ar==br,"grain/formant streaming allocates nothing and ignores host callback size");
  p.ti2GrainShift[0]=127;b.panic();check(b.setPatch(p),"grain center change binds");b.prepare(48000);b.noteOn(69,100);b.render(bl.data(),br.data(),bl.size());check(al!=bl,"grain/formant center reaches native audio");
 }
 a.panic();auto missingGrain=phaseTables;missingGrain.hasGrain=false;
 check(!a.setTI2OscillatorTables(missingGrain),"required grain window removal is rejected atomically");p.ti2GrainMode={0,0,0};
 // Level calibration belongs to audible ingress, after raw FM-source evaluation.
 p.ti2WaveFmMode=1;p.ti2WaveFmAmount=64;p.ti2LevelCalibration=false;p.filter1Mode=p.filter2Mode=FilterMode::bypass;p.amplitude={0,0,1,0};p.gain=.01;
 a.panic();b.panic();check(a.setPatch(p),"uncalibrated native level binds");p.ti2LevelCalibration=true;check(b.setPatch(p),"shared level calibration binds");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);a.render(al.data(),ar.data(),al.size());b.render(bl.data(),br.data(),bl.size());
 for(unsigned j=0;j<al.size();++j)check(std::abs(double(bl[j])+double(al[j])*std::sqrt(8.0))<1e-7,"shared audible calibration preserves raw frequency/phase modulation");
 p.ti2OscillatorMix=true;b.panic();check(b.setPatch(p),"recovered balance profile binds");auto noMix=phaseTables;noMix.hasMix=false;
 check(!b.setTI2OscillatorTables(noMix),"removing a required source-mixer profile fails atomically");
 p.modulationMatrix[1]={ModSource::lfo1, {{{ModDestination::oscillatorMix,.4}}}};a.panic();b.panic();check(a.setPatch(p)&&b.setPatch(p),"dynamic original oscillator balance binds");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;a.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations&&al==bl&&ar==br,"recovered oscillator mix rendering allocates nothing and is callback independent");p.modulationMatrix[1]={};
 p.ti2OscillatorMix=false;p.oscillator1=p.oscillator2=Waveform::sine;p.ti2LevelCalibration=false;a.panic();b.panic();check(a.setPatch(p),"classic comparison binds");p.ti2LevelCalibration=true;check(b.setPatch(p),"classic calibration flag binds");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);a.render(al.data(),ar.data(),al.size());b.render(bl.data(),br.data(),bl.size());check(al==bl&&ar==br,"shared advanced calibration leaves classic audible sources unchanged");
 for(auto wave:{Waveform::saw,Waveform::pulse}) {
  p.oscillator1=p.oscillator2=wave;p.ti2ClassicSourceGain=false;p.ti2LevelCalibration=false;p.oscillatorMix=0;
  a.panic();b.panic();check(a.setPatch(p),"legacy classic endpoint binds");p.ti2ClassicSourceGain=true;check(b.setPatch(p),"recovered classic endpoint binds");
  a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);a.render(al.data(),ar.data(),al.size());
  allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  for(unsigned j=0;j<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
  allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"classic gain adapter allocates nothing");
  const auto factor=wave==Waveform::saw?-ti2::classicAudibleWeights(0x400000)[1]:ti2::classicAudibleWeights(0x7fffff)[0];
  for(unsigned j=0;j<al.size();++j)check(std::abs(bl[j]-factor*al[j])<1e-7,"classic endpoint gain and polarity reach audible ingress across callbacks");
 }
 p.oscillator1=Waveform::classic;p.oscillator2=Waveform::wavetable;p.classicShapes[0]=32.0/127;p.wavetableIds[1]=1;
 p.ti2ClassicSourceGain=false;p.ti2WavePhase=true;p.ti2WaveFmAmount=64;p.oscillatorMix=1;
 a.panic();b.panic();check(a.setPatch(p),"classic raw FM comparison binds");p.ti2ClassicSourceGain=true;check(b.setPatch(p),"classic audible gain with raw FM binds");
 a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);a.render(al.data(),ar.data(),al.size());b.render(bl.data(),br.data(),bl.size());
 check(al==bl&&ar==br,"audible classic gain adapter preserves raw classic FM source");

 p.oscillator1=p.oscillator2=Waveform::wavetable;
 p.ti2WavePhase=false;
 p.wavetableIds[0]=2;a.panic();check(!a.setPatch(p),"missing original wave identity is rejected");
 auto resource=oscillators();check(resource.valid(),"synthetic oscillator resource valid");

 // A constant private spectral fixture exposes DC rejection and global streaming
 // state without depending on oscillator phase or an FFT tolerance.
 auto dcResource=oscillators();dcResource.hasOutputHighpass=true;dcResource.outputHighpassProfile={0x3ff000,0x1000};dcResource.classicSamples.assign(6,4194304);
 auto dcaOwner=std::make_unique<Engine>();auto& dca=*dcaOwner;auto dcbOwner=std::make_unique<Engine>();auto& dcb=*dcbOwner;auto dryOwner=std::make_unique<Engine>();auto& dry=*dryOwner;check(dca.setTI2OscillatorTables(dcResource)&&dcb.setTI2OscillatorTables(dcResource)&&dry.setTI2OscillatorTables(dcResource),"global HP resource binds");
 Patch dp;dp.oscillator1=dp.oscillator2=Waveform::sine;dp.amplitude={0,0,1,0};dp.filter1Mode=dp.filter2Mode=FilterMode::bypass;dp.gain=.01;
 check(dry.setPatch(dp),"dry DC fixture binds");dp.ti2OutputHighpass=true;check(dca.setPatch(dp)&&dcb.setPatch(dp),"recovered global HP binds");
 dca.prepare(48000);dcb.prepare(48000);dry.prepare(48000);dca.noteOn(69,100);dcb.noteOn(69,100);dry.noteOn(69,100);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;dca.render(al.data(),ar.data(),al.size());
 for(unsigned j=0;j<bl.size();){auto n=std::min<std::size_t>(37,bl.size()-j);dcb.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations&&al==bl&&ar==br,"global highpass is allocation-free and callback-independent");
 auto dryLeft=bl,dryRight=br;dry.render(dryLeft.data(),dryRight.data(),dryLeft.size());double wetDC=0,dryDC=0;
 for(unsigned j=unsigned(al.size())-512;j<al.size();++j){wetDC+=al[j];dryDC+=dryLeft[j];}
 check(std::abs(wetDC)<std::abs(dryDC)*.02,"recovered global highpass removes the oscillator DC component");
 dca.panic();dca.noteOn(69,100);dca.render(bl.data(),br.data(),bl.size());check(al==bl&&ar==br,"explicit panic resets the native global HP history");
 auto badHP=dcResource;badHP.outputHighpassProfile[1]=-1;dca.panic();check(!dca.setTI2OscillatorTables(badHP),"unstable output HP profile rejected");

 // Readiness is shared by identity, not by voice or number of table reads.
 auto bootLibrary=waves();bootLibrary.waves[2]=bootLibrary.waves[1];auto bootOwner=std::make_unique<Engine>();auto& boot=*bootOwner;auto immediateOwner=std::make_unique<Engine>();auto& immediate=*immediateOwner;
 bootLibrary.waves[0]=bootLibrary.waves[1];residentBootstrap(bootLibrary,oscillators(),2);
 residentBankProfile(bootLibrary,oscillators(),2);
 {
  auto lifecycle=std::make_unique<Engine>();
  check(lifecycle->setTI2ResidentWave(false)&&!lifecycle->setTI2ResidentWave(true),"resident profile rejects missing resources atomically");
  auto noResident=bootLibrary;noResident.waves[0]={};
  check(lifecycle->setTI2Waves(noResident)&&!lifecycle->setTI2ResidentWave(true),"resident profile requires identity zero");
  check(lifecycle->setTI2Waves(bootLibrary)&&lifecycle->setTI2ResidentWave(true),"resident profile enables with valid resident resource");
  check(!lifecycle->setTI2Waves(noResident)&&lifecycle->setTI2ResidentWave(true),"resident profile rejects removal of required identity");
  lifecycle->noteOn(57,100);
  check(lifecycle->setTI2ResidentWave(true)&&!lifecycle->setTI2ResidentWave(false),"resident profile allows active idempotence but rejects active changes");
  lifecycle->panic();check(lifecycle->setTI2ResidentWave(false)&&lifecycle->setTI2Waves(noResident),"resident resource requirement ends when profile disables");
  lifecycle->noteOn(57,100);check(lifecycle->setTI2ResidentWave(false)&&!lifecycle->setTI2ResidentWave(true),"disabled active profile remains unchanged after rejected enable");
 }
 check(boot.setTI2Waves(bootLibrary)&&immediate.setTI2Waves(bootLibrary)&&boot.setTI2OscillatorTables(oscillators())&&immediate.setTI2OscillatorTables(oscillators()),"bootstrap fixtures bind");
 Patch bp;bp.oscillator1=bp.oscillator2=Waveform::wavetable;bp.wavetableIds={1,1,0};bp.ti2WavePhase=true;bp.ti2OscInitPhase=1;
 bp.amplitude={0,0,1,0};bp.gain=.01;bp.filter1Mode=bp.filter2Mode=FilterMode::bypass;
 check(immediate.setPatch(bp),"old preset lookup policy binds");bp.ti2WaveBootstrap=true;check(boot.setPatch(bp),"shared wave bootstrap binds");
 boot.prepare(48000);immediate.prepare(48000);boot.noteOn(69,100);immediate.noteOn(69,100);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 boot.render(al.data(),ar.data(),128);immediate.render(bl.data(),br.data(),128);
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"wave bootstrap allocates nothing");
 bool bootAudible=false,immediateAudible=false;for(unsigned j=0;j<128;++j){
  if(j<64){check(al[j]==0&&ar[j]==0,"cold shared identity uses exactly one dimension-zero vector");immediateAudible|=bl[j]!=0||br[j]!=0;}
  else {check(al[j]==bl[j]&&ar[j]==br[j],"phase advances normally through the cold lookup vector");bootAudible|=al[j]!=0||ar[j]!=0;}
 }
 check(bootAudible&&immediateAudible,"warm and legacy-policy reads are audible");
 boot.panic();boot.noteOn(72,100);boot.render(al.data(),ar.data(),64);double warmEnergy=0;for(unsigned j=0;j<64;++j)warmEnergy+=al[j]*al[j];check(warmEnergy>0,"explicit native panic resets voices while retaining resource cache");
 bp.wavetableIds={2,2,0};check(boot.setPatch(bp),"held unseen wave identity binds");boot.render(al.data(),ar.data(),64);
 for(unsigned j=0;j<64;++j)check(al[j]==0&&ar[j]==0,"unseen held identity gets its own cold vector");
 boot.render(al.data(),ar.data(),64);warmEnergy=0;for(unsigned j=0;j<64;++j)warmEnergy+=al[j]*al[j];check(warmEnergy>0,"new held identity becomes ready");
 bp.wavetableIds={1,1,0};check(boot.setPatch(bp),"previous held identity returns");boot.render(al.data(),ar.data(),64);warmEnergy=0;for(unsigned j=0;j<64;++j)warmEnergy+=al[j]*al[j];check(warmEnergy>0,"returning warm identity is immediate");
 auto h1Owner=std::make_unique<Engine>();auto& h1=*h1Owner;auto h2Owner=std::make_unique<Engine>();auto& h2=*h2Owner;auto plainOwner=std::make_unique<Engine>();auto& plain=*plainOwner;check(h1.setTI2OscillatorTables(resource)&&h2.setTI2OscillatorTables(resource),"HyperSaw tables copied on setup");resource.impulse.fill(0);
 Patch h;h.ti2HyperSaw={true,true,false};h.hyperDensity={127,127,0};h.hyperSpread={64,64,0};h.amplitude={0,0,1,.02};h.gain=.1;
 auto saw=h;saw.ti2HyperSaw={};
 check(h1.setPatch(h)&&h2.setPatch(h)&&plain.setPatch(saw),"HyperSaw and plain Saw fixtures configure");h1.prepare(48000);h2.prepare(48000);plain.prepare(48000);h1.noteOn(69,100);h2.noteOn(69,100);plain.noteOn(69,100);
 check(!h1.setTI2OscillatorTables(resource),"oscillator resources cannot change while voices sound");
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 h1.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){auto n=std::min<std::size_t>(37,bl.size()-j);h2.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"native HyperSaw audio allocates nothing");check(al==bl&&ar==br,"HyperSaw resource ownership and block independence");
 plain.render(bl.data(),br.data(),bl.size());check(al!=bl,"Original HyperSaw and plain Saw produce different audio");
 energy=0;for(auto v:al){check(std::isfinite(v),"finite HyperSaw audio");energy+=v*v;}check(energy>.01,"native impulses/integrator drive audible engine");
 h.hyperSync={0,64,0};h2.panic();check(h2.setPatch(h),"native CrossSync control binds");h2.prepare(48000);h2.noteOn(69,100);h2.render(bl.data(),br.data(),bl.size());
 check(al!=bl,"cross-sync changes audible native HyperSaw output");
 h2.panic();auto oldSyncResource=oscillators();oldSyncResource.hasPitchWarp=oldSyncResource.hasGrain=false;
 check(!h2.setTI2OscillatorTables(oldSyncResource),"removing required CrossSync pitch data is rejected atomically");
 h1.panic();bool threw=false;try{h1.prepare(44100);}catch(const std::invalid_argument&){threw=true;}check(threw&&h1.sampleRate()==48000,"unverified oscillator rates fail atomically");
 h.ti2ClassicPulseWidth=h.ti2WaveBootstrap=h.ti2OutputHighpass=h.ti2ClassicSourceGain=true;h.ti2LevelCalibration=h.ti2OscillatorMix=true;h.ti2GrainMode={4,5,7};h.ti2GrainSpread={0,64,127};h.ti2GrainShift={32,64,96};h.ti2GrainDetune={0,17,127};h.ti2WavePWM={true,false,true};h.ti2WavePWMWidth={32,64,127};h.ti2WavePWMDetune={0,64,127};h.wavetableSharpness={0,43,127};h.ti2WavePhase=true;h.ti2WaveFmAmount=97;h.ti2WaveFmMode=1;h.ti2OscInitPhase=64;std::ostringstream saved;check(savePreset(saved,h),"new oscillator metadata serializes");Patch loaded;std::istringstream text(saved.str());check(loadPreset(text,loaded)&&loaded.hyperDensity==h.hyperDensity&&loaded.hyperSpread==h.hyperSpread&&loaded.hyperSync==h.hyperSync&&loaded.ti2HyperSaw==h.ti2HyperSaw&&loaded.wavetableSharpness==h.wavetableSharpness&&loaded.ti2WavePhase&&loaded.ti2WaveFmAmount==97&&loaded.ti2WaveFmMode==1&&loaded.ti2OscInitPhase==64&&loaded.ti2LevelCalibration&&loaded.ti2OscillatorMix&&loaded.ti2ClassicSourceGain&&loaded.ti2ClassicPulseWidth&&loaded.ti2WaveBootstrap&&loaded.ti2OutputHighpass&&loaded.ti2GrainMode==h.ti2GrainMode&&loaded.ti2GrainSpread==h.ti2GrainSpread&&loaded.ti2GrainShift==h.ti2GrainShift&&loaded.ti2GrainDetune==h.ti2GrainDetune&&loaded.ti2WavePWM==h.ti2WavePWM&&loaded.ti2WavePWMWidth==h.ti2WavePWMWidth&&loaded.ti2WavePWMDetune==h.ti2WavePWMDetune,"raw oscillator controls survive round trip");
 std::istringstream rows(saved.str());std::ostringstream old;std::string line;while(std::getline(rows,line))if(line.rfind("ti2ClassicPulseWidth",0)!=0&&line.rfind("ti2OutputHighpass",0)!=0&&line.rfind("ti2ClassicSourceGain",0)!=0&&line.rfind("ti2LevelCalibration",0)!=0&&line.rfind("ti2OscillatorMix",0)!=0&&line.rfind("grain",0)!=0&&line.rfind("wavePWM",0)!=0&&line.rfind("hyper",0)!=0&&line.rfind("ti2Wave",0)!=0&&line.rfind("ti2OscInitPhase",0)!=0&&line.find(".sharpness ")==std::string::npos)old<<line<<'\n';
 std::istringstream legacy(old.str());check(loadPreset(legacy,loaded)&&!loaded.ti2HyperSaw[0]&&!loaded.ti2ClassicSourceGain&&!loaded.ti2ClassicPulseWidth&&!loaded.ti2WaveBootstrap&&!loaded.ti2OutputHighpass,"older presets retain their original oscillator behavior");
 auto classicOwner=std::make_unique<Engine>();auto& classic=*classicOwner;const auto original=oscillators();check(classic.setTI2OscillatorTables(original),"original classic resource installs");
 Patch cp;cp.oscillator1=cp.oscillator2=Waveform::classic;cp.classicWaveIds={63,63,0};cp.classicShapes={0,0,0};
 check(classic.setPatch(cp),"classic identity 63 binds without a sampled-wave library");classic.prepare(48000);classic.noteOn(69,100);classic.render(al.data(),ar.data(),al.size());
 energy=0;for(auto v:al){check(std::isfinite(v),"finite original classic audio");energy+=v*v;}check(energy>.01,"original classic spectral data drives audio");
 classic.panic();auto withoutClassic=original;withoutClassic.hasClassic=false;
 check(!classic.setTI2OscillatorTables(withoutClassic),"removing a resource required by the current classic patch is rejected atomically");
 VirusSingle raw;raw.parameters[286]=1;raw.parameters[17]=96;raw.parameters[18]=37;const auto imported=importVirusSingle(raw);check(imported.patch.ti2HyperSaw[0]&&imported.patch.hyperDensity[0]==96&&imported.patch.hyperSpread[0]==37,"Virus HyperSaw mode and independent controls retained");
 ti2::WaveLibrary unchanged=waves();std::istringstream malformed("VirionTI2Waves 2 100\nindexSharpness\n");check(!ti2::loadWaveLibrary(malformed,unchanged)&&unchanged.has(1),"truncated resources fail atomically");
 if(argc==3) {
  ti2::WaveLibrary original;ti2::OscillatorTables originalOscillators;
  std::ifstream waveInput(argv[1]),oscInput(argv[2]);
  check(ti2::loadWaveLibrary(waveInput,original)&&ti2::loadOscillatorTables(oscInput,originalOscillators),"optional private original resources load");
  if(originalOscillators.hasMix&&originalOscillators.hasClassic)slaveMuteHistory(originalOscillators);
  if(originalOscillators.hasMix&&originalOscillators.hasOutputHighpass)oscillatorOutputAdmission(originalOscillators);
  check(original.has(0)&&original.has(52),"real resident and streamed bootstrap controls are present");
  residentBootstrap(original,originalOscillators,52);
  residentBankProfile(original,originalOscillators,52);
  if(originalOscillators.hasClassicPitch) {
   auto kernelA=std::make_unique<Engine>(),kernelB=std::make_unique<Engine>();
   for(auto* engine:{kernelA.get(),kernelB.get()})check(engine->setTI2Waves(original)&&engine->setTI2OscillatorTables(originalOscillators),"coupled native resources install");
   Patch probe;probe.oscillator1=Waveform::sine;probe.oscillator2=Waveform::wavetable;probe.wavetableIds[1]=1;
   probe.ti2ClassicCoupled=probe.ti2ClassicPulseWidth=probe.ti2ClassicSourceGain=probe.ti2WavePhase=true;
   probe.ti2OscInitPhase=1;probe.ti2WaveFmAmount=32;probe.ti2WaveFmMode=1;probe.detuneCents=0;
   probe.pulseWidth=probe.pulseWidth2=ti2::classicPulseDuty(32);probe.oscillatorMix=1;probe.amplitude={0,0,1,.02};
   check(kernelA->setPatch(probe)&&kernelB->setPatch(probe),"verified coupled profile reaches native FM engine");
   auto unsupported=probe;unsupported.ti2OscInitPhase=0;
   check(!kernelA->setPatch(unsupported)&&kernelA->patch().ti2OscInitPhase==1,"unsupported free-phase profile fails atomically");
   unsupported=probe;unsupported.ti2OscInitPhase=64;
   check(!kernelA->setPatch(unsupported),"legacy pitch profile cannot silently admit high-phase coupled audio");
   if(originalOscillators.hasRawPitch) {
    unsupported.ti2PitchControls=true;
    check(!kernelA->setPatch(unsupported),"high-phase coupled audio rejects incomplete fine-pitch path");
    unsupported.ti2FineRaw=0;
    check(kernelA->setPatch(unsupported),"complete raw pitch profile admits verified high-phase coupled audio");
    check(kernelA->setPatch(probe),"phase1 profile restores before callback test");
   }
   for(auto* engine:{kernelA.get(),kernelB.get()}){engine->prepare(48000);engine->noteOn(69,100);}
   allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
   kernelA->render(al.data(),ar.data(),al.size());
   for(unsigned j=0;j<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-j);kernelB->render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
   allocation_probe::trackAllocations=false;
   check(!allocation_probe::allocations&&al==bl&&ar==br,"audible coupled source and FM allocate nothing and ignore callback partitions");
   kernelB->panic();probe.ti2ClassicCoupled=false;check(kernelB->setPatch(probe),"portable classic source remains available");
   kernelB->prepare(48000);kernelB->noteOn(69,100);kernelB->render(bl.data(),br.data(),bl.size());
   check(al!=bl,"recovered classic source changes the audible FM carrier");
   if(originalOscillators.hasRawPitch) {
    auto mixed=probe;mixed.ti2PitchControls=true;mixed.ti2FineRaw=0;mixed.ti2UnisonMix=true;
    mixed.ti2PanRaw=64;mixed.ti2UnisonSpreadRaw=0;mixed.unisonStereoSpread=0;mixed.unisonDetuneCents=0;mixed.ti2WaveFmAmount=0;
    kernelB->panic();check(kernelB->setPatch(mixed),"experimental unison adapter binds complete raw profile");
    kernelB->prepare(48000);kernelB->noteOn(69,100);kernelB->render(al.data(),ar.data(),al.size());
    mixed.unison=UnisonCount::two;
    kernelB->panic();check(kernelB->setPatch(mixed),"two voice original unison ordering binds");
    kernelB->prepare(48000);kernelB->noteOn(69,100);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    kernelB->render(bl.data(),br.data(),bl.size());
    allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations,"experimental unison mixing allocates nothing while rendering");
    for(unsigned j=0;j<al.size();++j)check(std::abs(bl[j]-1.5*al[j])<1e-6&&std::abs(br[j]-1.5*ar[j])<1e-6,
        "coherent two-voice unison has measured original 1.5 response instead of unity normalization");
    std::ostringstream savedMix;check(savePreset(savedMix,mixed),"experimental unison profile saves");
    Patch readMix;std::istringstream mixInput(savedMix.str());
    check(loadPreset(mixInput,readMix)&&readMix.ti2UnisonMix&&readMix.ti2PanRaw==64&&readMix.ti2UnisonSpreadRaw==0,
        "experimental unison metadata survives roundtrip");
   }
   for(unsigned shape:{64u,127u}) {
    auto endpointA=std::make_unique<Engine>(),endpointB=std::make_unique<Engine>();
    for(auto* engine:{endpointA.get(),endpointB.get()})check(engine->setTI2Waves(original)&&engine->setTI2OscillatorTables(originalOscillators),"endpoint source resources install");
    auto endpoint=probe;endpoint.ti2ClassicCoupled=true;endpoint.oscillator1=shape==64?Waveform::saw:Waveform::pulse;
    endpoint.classicShapes[0]=shape/127.0;endpoint.wavetableIds[1]=13;endpoint.ti2GrainMode[1]=7;
    endpoint.ti2PitchControls=originalOscillators.hasRawPitch;endpoint.ti2FineRaw=0;
    endpoint.pulseWidth=ti2::classicPulseDuty(shape==64?32:64);
    for(auto* engine:{endpointA.get(),endpointB.get()}){check(engine->setPatch(endpoint),"bounded saw/pulse FM source binds");engine->prepare(48000);engine->noteOn(69,100);}
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    endpointA->render(al.data(),ar.data(),al.size());
    for(unsigned j=0;j<bl.size();){const auto count=std::min<std::size_t>(17,bl.size()-j);endpointB->render(bl.data()+j,br.data()+j,count);j+=unsigned(count);}
    allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations&&al==bl&&ar==br,"bounded saw/pulse FM ignores callback partitions without allocations");
    endpointB->panic();endpoint.ti2ClassicCoupled=false;check(endpointB->setPatch(endpoint),"portable endpoint comparison binds");
    endpointB->prepare(48000);endpointB->noteOn(69,100);endpointB->render(bl.data(),br.data(),bl.size());
    check(al!=bl,"recovered endpoint source changes audible FM carrier");
   }
   std::ostringstream savedProfile;check(savePreset(savedProfile,kernelA->patch()),"coupled profile saves");
   Patch restoredProfile;std::istringstream profileInput(savedProfile.str());
   check(loadPreset(profileInput,restoredProfile)&&restoredProfile.ti2ClassicCoupled,"coupled profile opt-in survives serialization");
  }

  auto sweepOwner=std::make_unique<Engine>();auto& sweep=*sweepOwner;check(sweep.setTI2Waves(original)&&sweep.setTI2OscillatorTables(originalOscillators),"original resources install");
  for(unsigned id=0;id<100;++id)for(int note:{0,69,127})for(unsigned position:{0u,64u,127u}) {
   if(!original.has(id))continue;
   Patch probe;probe.ti2WaveBootstrap=probe.ti2ClassicPulseWidth=probe.ti2ClassicSourceGain=true;probe.ti2OutputHighpass=originalOscillators.hasOutputHighpass;probe.ti2WavePhase=true;probe.oscillator1=probe.oscillator2=Waveform::wavetable;probe.wavetableIds={uint8_t(id),uint8_t(id),0};
   probe.wavetablePositions={position/127.0,position/127.0,0};probe.wavetableSharpness={uint8_t(position),uint8_t(position),0};
   sweep.panic();check(sweep.setPatch(probe),"original wave identity binds");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),512);
   for(unsigned j=0;j<512;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"original wave sweep remains finite");
  }
  {
   Patch changing;changing.ti2WaveBootstrap=true;changing.ti2OutputHighpass=originalOscillators.hasOutputHighpass;changing.oscillator1=changing.oscillator2=Waveform::wavetable;changing.wavetableIds={99,99,0};changing.wavetablePositions={1,1,0};changing.ti2WavePhase=true;
   sweep.panic();check(sweep.setPatch(changing),"large table binds for live switching");sweep.prepare(48000);sweep.noteOn(69,100);sweep.render(al.data(),ar.data(),37);
   changing.wavetableIds={0,0,0};check(sweep.setPatch(changing),"held-note table switch binds the smaller table");sweep.render(al.data(),ar.data(),1024);
   for(unsigned j=0;j<1024;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"held-note table switch invalidates cached sample addressing");
  }
  for(unsigned raw:{0u,64u,127u})for(unsigned mode:{0u,1u})for(unsigned phase:{0u,1u,64u,127u})for(int note:{0,69,127}) {
   Patch probe;probe.ti2WaveBootstrap=probe.ti2ClassicPulseWidth=probe.ti2ClassicSourceGain=true;probe.ti2OutputHighpass=originalOscillators.hasOutputHighpass;probe.oscillator1=Waveform::sine;probe.oscillator2=Waveform::wavetable;probe.wavetableIds[1]=1;probe.oscillatorMix=1;
   probe.ti2WavePhase=true;probe.ti2WaveFmAmount=uint8_t(raw);probe.ti2WaveFmMode=uint8_t(mode);probe.ti2OscInitPhase=uint8_t(phase);
   sweep.panic();check(sweep.setPatch(probe),"native FM/phase controls bind");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),2048);
   for(unsigned j=0;j<2048;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"native FM/phase sweep remains finite");
  }
  for(unsigned raw:{0u,32u,64u,96u,127u})for(unsigned detune:{0u,64u,127u})for(int note:{0,69,127}) {
   Patch probe;probe.ti2WaveBootstrap=probe.ti2ClassicPulseWidth=probe.ti2ClassicSourceGain=true;probe.ti2OutputHighpass=originalOscillators.hasOutputHighpass;probe.oscillator1=probe.oscillator2=Waveform::wavetable;probe.wavetableIds={1,1,0};probe.ti2WavePhase=true;probe.ti2WavePWM={true,true,false};
   probe.ti2WavePWMWidth={uint8_t(raw),uint8_t(raw),0};probe.ti2WavePWMDetune={uint8_t(detune),uint8_t(detune),0};
   sweep.panic();check(sweep.setPatch(probe),"original Wave PWM controls bind");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),2048);
   for(unsigned j=0;j<2048;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"original Wave PWM sweep remains finite");
  }
  if(originalOscillators.hasGrain)for(unsigned mode=4;mode<=7;++mode)for(unsigned id=0;id<100;++id)for(int note:{0,69,127})for(unsigned control:{0u,64u,127u}) {
   if(!original.has(id))continue;
   Patch probe;probe.ti2WaveBootstrap=probe.ti2ClassicPulseWidth=probe.ti2ClassicSourceGain=true;probe.ti2OutputHighpass=originalOscillators.hasOutputHighpass;probe.oscillator1=probe.oscillator2=Waveform::wavetable;probe.wavetableIds={uint8_t(id),uint8_t(id),0};probe.ti2WavePhase=true;
   probe.ti2GrainMode={uint8_t(mode),uint8_t(mode),0};probe.ti2GrainSpread={uint8_t(control),uint8_t(127-control),0};probe.ti2GrainShift={uint8_t(control),uint8_t(127-control),0};probe.ti2GrainDetune={uint8_t(control),uint8_t(control),0};
   sweep.panic();check(sweep.setPatch(probe),"all original grain/formant identities bind");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),512);
   for(unsigned j=0;j<512;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"grain/formant identity and control sweep remains finite");
  }
  if(originalOscillators.hasClassic)for(unsigned id=0;id<64;++id)for(int note:{0,69,127}) {
   Patch probe;probe.ti2WaveBootstrap=probe.ti2ClassicPulseWidth=probe.ti2ClassicSourceGain=true;probe.ti2OutputHighpass=originalOscillators.hasOutputHighpass;probe.oscillator1=probe.oscillator2=Waveform::classic;probe.classicWaveIds={uint8_t(id),uint8_t(id),0};probe.classicShapes={0,0,0};
   sweep.panic();check(sweep.setPatch(probe),"original classic identities bind without sampled waves");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),1024);
   for(unsigned j=0;j<1024;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"original classic sweep remains finite");
  }
  for(unsigned density:{0u,32u,64u,96u,127u})for(unsigned spread:{0u,64u,127u})for(int note:{0,69,127})for(unsigned sync:{0u,64u,127u}) {
   Patch probe;probe.ti2WaveBootstrap=probe.ti2ClassicPulseWidth=probe.ti2ClassicSourceGain=true;probe.ti2OutputHighpass=originalOscillators.hasOutputHighpass;probe.ti2HyperSaw={true,true,false};probe.hyperDensity={uint8_t(density),uint8_t(density),0};probe.hyperSpread={uint8_t(spread),uint8_t(spread),0};if(originalOscillators.hasPitchWarp)probe.hyperSync={0,uint8_t(sync),0};
   sweep.panic();check(sweep.setPatch(probe),"original HyperSaw controls bind");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),1024);
   for(unsigned j=0;j<1024;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"original HyperSaw sweep remains finite");
  }
 }
 std::cout<<"PASS: native decoded-wave/HyperSaw audio, ownership, blocks, allocations, import, presets and rate guards\n";
}
