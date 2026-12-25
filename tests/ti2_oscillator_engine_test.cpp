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
 a.panic();b.panic();p.modulation[0]={ModSource::lfo1,ModDestination::wavetablePosition1,.4};p.lfos[0].rateHz=3;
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
 p.modulation[1]={ModSource::lfo1,ModDestination::oscillatorMix,.4};a.panic();b.panic();check(a.setPatch(p)&&b.setPatch(p),"dynamic original oscillator balance binds");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;a.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations&&al==bl&&ar==br,"recovered oscillator mix rendering allocates nothing and is callback independent");p.modulation[1]={};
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
 check(h1.setPatch(h)&&h2.setPatch(h)&&plain.setPatch(h),"HyperSaw flags configure");h1.prepare(48000);h2.prepare(48000);plain.prepare(48000);h1.noteOn(69,100);h2.noteOn(69,100);plain.noteOn(69,100);
 check(!h1.setTI2OscillatorTables(resource),"oscillator resources cannot change while voices sound");
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 h1.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){auto n=std::min<std::size_t>(37,bl.size()-j);h2.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"native HyperSaw audio allocates nothing");check(al==bl&&ar==br,"HyperSaw resource ownership and block independence");
 plain.render(bl.data(),br.data(),bl.size());check(al!=bl,"native HyperSaw reaches audio instead of the earlier saw fallback");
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
  check(original.has(0)&&original.has(52),"real resident and streamed bootstrap controls are present");
  residentBootstrap(original,originalOscillators,52);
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
