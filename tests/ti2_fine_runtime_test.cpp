#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>
namespace {
unsigned checks=0;
void check(bool ok,const char* message){++checks;if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
bool same(const virion::ti2::ClassicFineState&a,const virion::ti2::ClassicFineState&b){return a.position==b.position&&a.derivative==b.derivative;}
void components(){
 using namespace virion::ti2;
 FineRelative64Clock clock;
 for(unsigned i=0;i<4096;++i)check(clock.sourceFrame()==(i%64==0),"64-source-frame relative cadence");
 check(clock.beginEpoch(63)&&!clock.beginEpoch(64),"explicit bounded epoch");
 for(unsigned i=0;i<128;++i)check(clock.sourceFrame()==(i==63||i==127),"delayed clock phase");
 FineSignalSupplier supplier;supplier.beginDeviceLifetime();
 check(supplier.words()==SignalWords{0,-513,0,0}&&supplier.latestOutput()==-513&&supplier.fineSupplierWord()==0,"constructor service keeps currentword0 distinct from return");
 RetainedClassicFineContext c;FineAdmission a;
 check(!c.sourceAdmission(0,0,a),"uninitialized pair rejects");c.beginPhysicalContextLifetime();
 check(c.sourceAdmission(0,0,a)&&a.advanced&&a.refreshed&&a.quarter==0x1fffff&&a.state.derivative==-32768,"fine0 advances and refreshes endpoint from currentword0");
 auto state=c.state();
 check(c.sourceAdmission(0x300001,0,a)&&!a.advanced&&a.quarter==0&&same(state,c.state()),"high coefficient freezes pair and suppliesD0");
 check(c.sourceAdmission(0x300000,0,a)&&a.advanced&&a.quarter!=0,"threshold remains stateful");
 ExperimentalFineRuntime r;FineRuntimeFrame f;
 check(!r.running()&&!r.sourceFrame(0,f),"defaultOFF inert");
 check(r.beginExperimentalLifetime(FineRuntimeScope{})&&r.activateSource(),"explicit lifetime");
 for(unsigned i=0;i<8192;++i)check(r.sourceFrame(1,f),"valid frame");
 check(r.admissions()==128&&r.advances()==128&&r.periodicServices()==128,"independent64 relative clocks");
 state=r.context().state();r.deactivateSource();
 for(unsigned i=0;i<4096;++i)check(r.sourceFrame(1,f),"idle service");
 check(same(state,r.context().state())&&r.periodicServices()==192&&r.admissions()==128,"idle service retains dormant physical pair");
 check(r.activateSource()&&same(state,r.context().state()),"reactivation retains pair");
 check(r.sourceFrame(1,f)&&f.sourceAdmission&&!same(state,r.context().state()),"reactivation continues old state");
 r.stopForUnsupportedScope();check(!r.running()&&!r.activateSource(),"unsupported scope latches invalidation");
 for(unsigned variant=0;variant<8;++variant){FineRuntimeScope s;if(variant==0)s.sourceRate=44100;if(variant==1)s.lanes=2;if(variant==2)s.liveContexts=2;if(variant==3)s.noiseOff=false;if(variant==4)s.classicSource2=false;if(variant==5)s.fmOff=false;if(variant==6)s.syncOff=false;if(variant==7)s.constantRawFine=false;check(!r.beginExperimentalLifetime(s),"unsupported scope rejects");}
}
virion::Patch patch(unsigned fine){
 using namespace virion;Patch p;p.oscillator1=Waveform::saw;p.oscillator2=Waveform::pulse;
 p.ti2PitchControls=true;p.oscillatorMix=1;p.ti2FineRaw=uint8_t(fine);p.detuneCents=100.*fine/127;
 p.ti2OscInitPhase=1;p.amplitude={0,0,1,0};p.filter1Mode=p.filter2Mode=FilterMode::bypass;return p;
}
std::unique_ptr<virion::Engine> setup(const virion::ti2::OscillatorTables&t,const virion::Patch&p,bool enable){
 auto e=std::make_unique<virion::Engine>();check(e->setTI2OscillatorTables(t)&&e->setTI2ClassicKeyfollow(true)&&e->setTI2ClassicPitch(true)&&e->setTI2FineBase(true),"dependencies");
 check(e->setPatch(p),"patch");e->prepare(48000);check(e->setTI2FineDrift(enable),"explicit drift selection");return e;
}
std::vector<float> render(const virion::ti2::OscillatorTables&t,unsigned fine,bool enable,unsigned block){
 auto e=setup(t,patch(fine),enable);e->noteOn(69,100);std::vector<float> l(65537),r(l.size());
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 for(size_t pos=0;pos<l.size();){auto n=std::min(size_t(block),l.size()-pos);e->render(l.data()+pos,r.data()+pos,n);pos+=n;}
 allocation_probe::trackAllocations=false;check(allocation_probe::allocations==0,"audio allocates nothing");
 check(!enable||e->ti2FineDriftRuntime().running(),"supported renderer staysvalid");
 for(auto x:l)check(std::isfinite(x),"finite audio");
 return l;
}
void actual(const char* path){
 using namespace virion;auto t=std::make_unique<ti2::OscillatorTables>();std::ifstream in(path);check(ti2::loadOscillatorTables(in,*t),"private raw resource");
 const auto base=render(*t,47,false,256),on=render(*t,47,true,256);
 check(base!=on,"evolvingD reaches audible OSC2");check(on==render(*t,47,true,37)&&on==render(*t,47,true,1),"audio partition exact");
 check(render(*t,0,false,256)==render(*t,0,true,37),"fine0 evolves without audible detune");
 {
  auto p=patch(47);p.effects.chorusMix=p.effects.delayMix=p.effects.reverbMix=p.effects.distortionMix=0;
  auto edited=setup(*t,p,true),untouched=setup(*t,p,true);edited->noteOn(69,100);untouched->noteOn(69,100);
  std::array<float,4096> a{},b{},ar{},br{};
  edited->render(a.data(),ar.data(),a.size());untouched->render(b.data(),br.data(),b.size());
  check(a==b&&ar==br,"FX lifetime control starts with exact source audio");
  const auto state=edited->ti2FineDriftRuntime().context().state();
  const auto services=edited->ti2FineDriftRuntime().periodicServices();
  p.effects.reverbEnabled=false;p.effects.reverbType=2;
  check(edited->setPatch(p)&&edited->ti2FineDriftRuntime().running(),"dry FX-only edit preserves the explicit fine runtime lifetime");
  check(same(state,edited->ti2FineDriftRuntime().context().state())&&services==edited->ti2FineDriftRuntime().periodicServices(),"FX-only edit does not advance or reinitialize retained fine state");
  edited->render(a.data(),ar.data(),a.size());untouched->render(b.data(),br.data(),b.size());
  check(a==b&&ar==br,"dry FX-only edit retains exact evolving fine audio and event cadence");
 }
 unsigned high=0;int64_t coefficient=0;for(;high<128;++high)if(ti2::fineDetuneCoefficient(*t,high,coefficient)&&coefficient>0x300000)break;
 check(high<128,"resource has high regime");check(render(*t,high,false,256)==render(*t,high,true,37),"high regime matches staticD0 audio");
 auto e=setup(*t,patch(47),true);std::vector<float> l(8192),r(l.size());
 e->noteOn(69,100);e->render(l.data(),r.data(),4096);e->noteOff(69);
 for(unsigned i=0;e->activeVoices()&&i<32;++i)e->render(l.data(),r.data(),256);
 check(e->activeVoices()==0,"native release retires source");e->render(l.data(),r.data(),1);auto before=e->ti2FineDriftRuntime().context().state();const auto services=e->ti2FineDriftRuntime().periodicServices();
 e->render(l.data(),r.data(),128);check(same(before,e->ti2FineDriftRuntime().context().state())&&e->ti2FineDriftRuntime().periodicServices()==services+2,"idle pair frozen while shared servicecontinues");
 e->noteOn(76,100);check(same(before,e->ti2FineDriftRuntime().context().state()),"noteon leaves retained pair intact");e->render(l.data(),r.data(),1);check(!same(before,e->ti2FineDriftRuntime().context().state()),"reattack advances old pair");
 check(e->setPatch(e->patch())&&e->ti2FineDriftRuntime().running(),"samePatch no-op preserves experiment");
 e->noteOn(81,100);check(!e->ti2FineDriftRuntime().running(),"overlap invalidates rather than inventing allocator");e->panic();check(e->ti2FineDriftRuntime().running()&&e->ti2FineDriftRuntime().admissions()==0,"panic explicitly starts freshnative lifetime");
 e->pitchBend(1);check(!e->ti2FineDriftRuntime().running(),"unsupported bend latchesstop");e->panic();
 auto q=e->patch();q.noiseLevel=.01;check(e->setPatch(q)&&!e->ti2FineDriftRuntime().running(),"unknown sharedwriters invalidate");
 check(e->setTI2FineDrift(false)&&!e->setTI2FineDrift(true),"unsupported patch cannot restart");
 e=setup(*t,patch(47),false);e->pitchBend(1);check(!e->setTI2FineDrift(true),"unsupported pre-enable bend rejects before audio");e->pitchBend(0);e->prepare(48000);check(e->setTI2FineDrift(true),"explicit prepare restores neutral controls");
 e->noteOn(69,100);e->render(l.data(),r.data(),1024);q=e->patch();q.ti2FineRaw=48;q.detuneCents=100.*48/127;check(e->setPatch(q),"held fine edit");e->panic();check(!e->ti2FineDriftRuntime().running(),"panic cannot revive unsettled control state");e->prepare(48000);check(e->ti2FineDriftRuntime().running(),"prepare settles controls before starting fresh lifetime");e->noteOn(69,100);e->render(l.data(),r.data(),1);check(e->ti2FineDriftRuntime().running(),"fresh lifetime remains valid at first source admission");
 for(unsigned variant=0;variant<3;++variant){auto p=patch(47);p.oscillator2=Waveform::classic;p.classicWaveIds[1]=10;p.classicShapes[1]=1;p.pulseWidth2=.2;auto v=setup(*t,p,false);if(variant==0)p.classicWaveIds[1]=1;if(variant==1)p.classicShapes[1]=0;if(variant==2)p.pulseWidth2=.8;check(v->setPatch(p)&&!v->setTI2FineDrift(true),"unsettled Classic source controls reject enable");v->prepare(48000);check(v->setTI2FineDrift(true),"settled Classic source controls permit enable");}
 e=setup(*t,patch(47),true);check(!e->setTI2FineBase(false)&&!e->setTI2OscillatorTables(*t),"dependencies cannot mutate whileexperimentenabled");
 for(unsigned variant=0;variant<8;++variant){q=patch(47);if(variant==0)q.oscillatorMix=0;if(variant==1)q.unison=UnisonCount::two;if(variant==2)q.noiseLevel=.01;if(variant==3)q.classicWaveBlends[1]=.5;if(variant==4)q.classicKeyFollowOverride[1]=true;if(variant==5)q.detuneCents+=.01;if(variant==6){q.fmMode=FmMode::linear;q.fmAmount=1;}if(variant==7)q.oscillatorSync=true;auto v=setup(*t,q,false);check(!v->setTI2FineDrift(true),"unsupported instance rejects enable");}
}
}
int main(int argc,char**argv){check(argc<=2,"optional private oscillatortables");components();if(argc==2)actual(argv[1]);std::cout<<"PASS "<<checks<<" retained fine runtime checks"<<(argc==2?" including actual-resource audio/lifecycle/noalloc":"")<<'\n';}
