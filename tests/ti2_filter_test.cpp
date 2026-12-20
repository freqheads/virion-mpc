#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <vector>
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
virion::ti2::FilterTables fixture(){
 virion::ti2::FilterTables t;for(auto& gain:t.gain)gain.fill(0x7fffff);
 t.hasAnalog=true;
 for(unsigned i=0;i<65;++i)t.exponential[i]=int32_t(std::min(8388607.0,std::round(std::exp2(double(i)/64-1)*8388608.0)));
 return t;
}
}
int main(){
 using namespace virion;const auto tables=fixture();
 const auto c=ti2::filterSection(tables,0,0,0x7fffff,ti2::FilterShape::lowpass);
 check(c==std::array<int32_t,5>{1048575,2097151,1048575,0,0},"synthetic table generates expected moving average");
 Filter filter;filter.configureTI2(ti2::filterCoefficients(tables,0,0,ti2::FilterShape::lowpass,false));
 const double first=filter.process(1),second=filter.process(0),third=filter.process(0);
 check(std::abs(first-.25)<2e-6 && std::abs(second-.5)<2e-6 && std::abs(third-.25)<2e-6,"audible adapter impulse response");
 check(filter.process(0)==0 && filter.process(.25,FilterMode::bypass)==.25,"finite impulse and exact bypass");
 std::ostringstream text;text<<"VirionFilterTables 1\nfeedback\n";
 for(auto v:tables.feedback)text<<v<<' ';
 text<<"\nfrequency\n";for(auto v:tables.frequency)text<<v<<' ';
 for(unsigned i=0;i<4;++i){text<<"\ngain"<<i<<'\n';for(auto v:tables.gain[i])text<<v<<' ';}
 std::istringstream resource(text.str());ti2::FilterTables loaded;std::string error;
 check(ti2::loadFilterTables(resource,loaded,&error)&&error.empty(),"resource loads");const auto saved=loaded;
 for(const auto& bad:{std::string("VirionFilterTables 2\n"),text.str()+"junk",text.str().substr(0,40)}){
  std::istringstream input(bad);check(!ti2::loadFilterTables(input,loaded,&error)&&!error.empty(),"malformed resource rejected");
  check(loaded.feedback==saved.feedback && loaded.gain==saved.gain,"failed load atomic");
 }
 Patch patch;patch.oscillator1=patch.oscillator2=Waveform::sine;patch.filter2Mode=FilterMode::bypass;patch.ti2Serial6=true;
 std::ostringstream preset;check(savePreset(preset,patch),"filter metadata saves");
 Patch copy;std::istringstream presetInput(preset.str());check(loadPreset(presetInput,copy)&&copy.ti2Serial6,"Serial 6 metadata round trips");
 Engine a,b;auto mutableTables=tables;
 check(a.setTI2FilterTables(mutableTables),"filter resource installs");mutableTables.feedback.fill(1);
 check(b.setTI2FilterTables(tables),"independent original resource installs");
 check(a.setPatch(patch)&&b.setPatch(patch),"filter patches configure");a.noteOn(69,100);b.noteOn(69,100);
 check(!a.setTI2FilterTables(tables),"resource replacement refused during notes");
 std::vector<float> al(8192),ar(8192),bl(8192),br(8192);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 a.render(al.data(),ar.data(),al.size());
 for(unsigned p=0;p<bl.size();){const auto n=std::min<std::size_t>(37,bl.size()-p);b.render(bl.data()+p,br.data()+p,n);p+=unsigned(n);}
 allocation_probe::trackAllocations=false;
 check(allocation_probe::allocations==0,"filter rendering allocates nothing");
 check(al==bl && ar==br,"resource ownership and host block independence");
 double energy=0;for(float v:al){check(std::isfinite(v),"finite filter audio");energy+=v*v;}check(energy>1,"filter drives audible engine");
 a.panic();a.prepare(44100);bool failed=false;try{a.prepare(96000);}catch(const std::invalid_argument&){failed=true;}
 check(failed&&a.sampleRate()==44100,"unsupported rate fails atomically");
 auto bad=tables;bad.frequency[0]=8388608;check(!a.setTI2FilterTables(bad),"API rejects invalid words");
 // Original clean JIT controls: at44.1k raw126=>7883, raw127=>7935.
 // Preserve the raw127 carrier before downward modulation, not just at lookup.
 Patch endpoint;endpoint.ti2ClassicFilters=true;endpoint.cutoffHz=endpoint.cutoff2Hz=20480;
 check(sanitized(endpoint,44100).cutoffHz==20480 && sanitized(endpoint,44100).cutoff2Hz==20480,"recovered cutoff endpoint survives sanitation");
 auto generic=endpoint;generic.ti2ClassicFilters=false;
 check(sanitized(generic,44100).cutoffHz==19845,"approximate filter retains its Nyquist guard");
 Engine early(44100),late(44100);auto varying=tables;
 for(unsigned i=0;i<varying.frequency.size();++i)varying.frequency[i]=int32_t(i*10000);
 endpoint.filter2Mode=FilterMode::bypass;endpoint.oscillatorMix=0;endpoint.filterEnvelope={0,0,1,.1};endpoint.filter1EnvelopeOctaves=1;endpoint.filter1EnvelopePositive=false;
 check(early.setTI2FilterTables(varying)&&early.setPatch(endpoint),"resource-first endpoint configures");
 check(late.setPatch(endpoint)&&late.patch().cutoffHz==20480&&late.setTI2FilterTables(varying),"patch-first install preserves and refreshes recovered cutoff");
 early.render(al.data(),ar.data(),al.size());late.render(bl.data(),br.data(),bl.size());
 early.noteOn(69,100);late.noteOn(69,100);early.render(al.data(),ar.data(),al.size());late.render(bl.data(),br.data(),bl.size());
 check(al==bl && ar==br,"endpoint and downward modulation do not depend on resource-install order");
 Engine fallback(44100),legacy(44100);generic=endpoint;generic.ti2ClassicFilters=false;generic.cutoffHz=generic.cutoff2Hz=19845;
 check(fallback.setPatch(endpoint)&&legacy.setPatch(generic),"missing resource keeps generic fallback");
 fallback.noteOn(69,100);legacy.noteOn(69,100);fallback.render(al.data(),ar.data(),al.size());legacy.render(bl.data(),br.data(),bl.size());
 check(al==bl && ar==br,"resource-free fallback retains legacy clamp before modulation");
 // Every analog tap is a distinct native response, not a lowpass alias.
 const auto analog=ti2::analogCoefficients(tables,6000,0,64);
 std::array<double,4> attack{};
 for(unsigned pole=0;pole<4;++pole){
  Filter f;f.configureAnalog(analog);const auto mode=FilterMode(unsigned(FilterMode::analog1)+pole);
  attack[pole]=f.process(.125,mode);
  for(unsigned i=0;i<512;++i)check(std::isfinite(f.process(0,mode)),"analog tail remains finite");
 }
 check(attack[0]>attack[1] && attack[1]>attack[2] && attack[2]>attack[3],"one/two/three/four pole taps produce distinct impulse attacks");
 Engine missing;Patch analogPatch;analogPatch.filter1Mode=FilterMode::analog1;
 check(!missing.setPatch(analogPatch),"analog mode rejects missing coefficient resource without a lowpass substitution");
 Engine all;check(all.setTI2FilterTables(tables),"analog resource installs");
 for(unsigned mode=0;mode<8;++mode){
  Patch v;v.oscillator1=v.oscillator2=Waveform::sine;
  constexpr FilterMode modes[]{FilterMode::lowpass12,FilterMode::highpass12,FilterMode::bandpass,FilterMode::notch,
   FilterMode::analog1,FilterMode::analog2,FilterMode::analog3,FilterMode::analog4};
  v.filter1Mode=modes[mode];v.filter2Mode=FilterMode::bypass;
  std::ostringstream doc;check(savePreset(doc,v),"all filter modes serialize");std::istringstream input(doc.str());Patch restored;
  check(loadPreset(input,restored)&&restored.filter1Mode==modes[mode],"all eight modes survive preset round trip");
  all.panic();check(all.setPatch(restored),"all eight modes configure");all.noteOn(69,100);
  allocation_probe::allocations=0;allocation_probe::trackAllocations=true;all.render(al.data(),ar.data(),al.size());allocation_probe::trackAllocations=false;
  check(allocation_probe::allocations==0,"all filter modes render without allocations");
  for(float sample:al)check(std::isfinite(sample),"all eight filter modes render finite audio");
 }
 std::cout<<"PASS: recovered filter impulse, engine audio, resources, metadata, blocks, allocation and rates\n";
}
