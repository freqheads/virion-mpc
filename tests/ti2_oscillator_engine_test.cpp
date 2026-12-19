#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "virion/virus_import.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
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
 virion::ti2::OscillatorTables t;t.rateOffset=0x18b4ec;t.hasSubMix=t.hasClassic=true;
 for(unsigned j=0;j<33;++j)t.subMix[j]=t.pairedGain[j]=int32_t(std::min(8388607u,j*262144u));
 t.classicSamples={-4194304,0,4194304,0,-4194304,0};for(auto& w:t.classic){w.center=32;w.scale=32;}
 for(unsigned i=0;i<65;++i)t.exponential[i]=int32_t(std::min(8388607.0,std::round(std::exp2(double(i)/64-1)*8388608.0)));
 t.distribution.fill(0x400000);for(unsigned i=19;i<28;++i)t.distribution[i]=0x7fffff;
 for(unsigned i=0;i<5;++i)t.density[i]=int32_t(std::min(8388607u,i*2097152u));
 for(unsigned i=0;i<33;++i)t.spread[i]=int32_t(std::min(8388607u,i*262144u));
 for(unsigned i=0;i<128;++i)t.impulse[i]=0x7fffff;
 return t;
}
}
int main(int argc,char** argv){
 using namespace virion;auto library=waves();check(library.valid(),"synthetic two-frame original wave is valid");
 Engine a,b;check(a.setTI2Waves(library)&&b.setTI2Waves(library),"original waves install without sampled-wave fallback");
 library.waves[1].samples.assign(10,0);
 Patch p;p.oscillator1=p.oscillator2=Waveform::wavetable;p.wavetableIds={1,1,0};p.wavetablePositions={.25,.25,0};p.amplitude={0,0,1,.02};p.gain=.2;
 check(a.setPatch(p)&&b.setPatch(p),"native wave patches bind decoded resource");a.prepare(48000);b.prepare(48000);a.noteOn(69,100);b.noteOn(69,100);
 check(!a.setTI2Waves(library),"wave resources reject replacement during active voices");
 std::vector<float> al(8192),ar(8192),bl(8192),br(8192);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 a.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){auto n=std::min<std::size_t>(37,bl.size()-j);b.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"decoded wave rendering allocates nothing");
 check(al==bl&&ar==br,"wave ownership and callback block independence");double energy=0;for(auto v:al){check(std::isfinite(v),"finite table audio");energy+=v*v;}check(energy>.01,"decoded waves drive audible native engine");
 p.wavetableIds[0]=2;a.panic();check(!a.setPatch(p),"missing original wave identity is rejected");
 auto resource=oscillators();check(resource.valid(),"synthetic oscillator resource valid");
 Engine h1,h2,plain;check(h1.setTI2OscillatorTables(resource)&&h2.setTI2OscillatorTables(resource),"HyperSaw tables copied on setup");resource.impulse.fill(0);
 Patch h;h.ti2HyperSaw={true,true,false};h.hyperDensity={127,127,0};h.hyperSpread={64,64,0};h.amplitude={0,0,1,.02};h.gain=.1;
 check(h1.setPatch(h)&&h2.setPatch(h)&&plain.setPatch(h),"HyperSaw flags configure");h1.prepare(48000);h2.prepare(48000);plain.prepare(48000);h1.noteOn(69,100);h2.noteOn(69,100);plain.noteOn(69,100);
 check(!h1.setTI2OscillatorTables(resource),"oscillator resources cannot change while voices sound");
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 h1.render(al.data(),ar.data(),al.size());for(unsigned j=0;j<bl.size();){auto n=std::min<std::size_t>(37,bl.size()-j);h2.render(bl.data()+j,br.data()+j,n);j+=unsigned(n);}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"native HyperSaw audio allocates nothing");check(al==bl&&ar==br,"HyperSaw resource ownership and block independence");
 plain.render(bl.data(),br.data(),bl.size());check(al!=bl,"native HyperSaw reaches audio instead of the earlier saw fallback");
 energy=0;for(auto v:al){check(std::isfinite(v),"finite HyperSaw audio");energy+=v*v;}check(energy>.01,"native impulses/integrator drive audible engine");
 h1.panic();bool threw=false;try{h1.prepare(44100);}catch(const std::invalid_argument&){threw=true;}check(threw&&h1.sampleRate()==48000,"unverified oscillator rates fail atomically");
 h.wavetableSharpness={0,43,127};std::ostringstream saved;check(savePreset(saved,h),"new oscillator metadata serializes");Patch loaded;std::istringstream text(saved.str());check(loadPreset(text,loaded)&&loaded.hyperDensity==h.hyperDensity&&loaded.hyperSpread==h.hyperSpread&&loaded.ti2HyperSaw==h.ti2HyperSaw&&loaded.wavetableSharpness==h.wavetableSharpness,"raw oscillator controls survive round trip");
 std::istringstream rows(saved.str());std::ostringstream old;std::string line;while(std::getline(rows,line))if(line.rfind("hyper",0)!=0&&line.find(".sharpness ")==std::string::npos)old<<line<<'\n';
 std::istringstream legacy(old.str());check(loadPreset(legacy,loaded)&&!loaded.ti2HyperSaw[0],"older presets retain their original oscillator behavior");
 Engine classic;const auto original=oscillators();check(classic.setTI2OscillatorTables(original),"original classic resource installs");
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
  Engine sweep;check(sweep.setTI2Waves(original)&&sweep.setTI2OscillatorTables(originalOscillators),"original resources install");
  for(unsigned id=0;id<100;++id)for(int note:{0,69,127})for(unsigned position:{0u,64u,127u}) {
   if(!original.has(id))continue;
   Patch probe;probe.oscillator1=probe.oscillator2=Waveform::wavetable;probe.wavetableIds={uint8_t(id),uint8_t(id),0};
   probe.wavetablePositions={position/127.0,position/127.0,0};probe.wavetableSharpness={uint8_t(position),uint8_t(position),0};
   sweep.panic();check(sweep.setPatch(probe),"original wave identity binds");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),512);
   for(unsigned j=0;j<512;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"original wave sweep remains finite");
  }
  if(originalOscillators.hasClassic)for(unsigned id=0;id<64;++id)for(int note:{0,69,127}) {
   Patch probe;probe.oscillator1=probe.oscillator2=Waveform::classic;probe.classicWaveIds={uint8_t(id),uint8_t(id),0};probe.classicShapes={0,0,0};
   sweep.panic();check(sweep.setPatch(probe),"original classic identities bind without sampled waves");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),1024);
   for(unsigned j=0;j<1024;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"original classic sweep remains finite");
  }
  for(unsigned density:{0u,32u,64u,96u,127u})for(unsigned spread:{0u,64u,127u})for(int note:{0,69,127}) {
   Patch probe;probe.ti2HyperSaw={true,true,false};probe.hyperDensity={uint8_t(density),uint8_t(density),0};probe.hyperSpread={uint8_t(spread),uint8_t(spread),0};
   sweep.panic();check(sweep.setPatch(probe),"original HyperSaw controls bind");sweep.prepare(48000);sweep.noteOn(note,100);sweep.render(al.data(),ar.data(),1024);
   for(unsigned j=0;j<1024;++j)check(std::isfinite(al[j])&&std::isfinite(ar[j]),"original HyperSaw sweep remains finite");
  }
 }
 std::cout<<"PASS: native decoded-wave/HyperSaw audio, ownership, blocks, allocations, import, presets and rate guards\n";
}
