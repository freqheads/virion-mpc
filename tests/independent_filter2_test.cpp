#include "virion/engine.hpp"
#include "virion/virus_import.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstring>
#include <iostream>
#include <memory>
#include <sstream>
#include <vector>
using namespace virion;
namespace {
unsigned errors=0,checks=0;
void check(bool yes,const char* name){++checks;if(!yes){++errors;std::cerr<<"FAIL "<<name<<'\n';}}
ti2::OscillatorTables oscillators(){ti2::OscillatorTables t;t.hasMix=true;t.mixProfile={0x600000,0x600000,-0x200000,0x600000,-0x600000,0x200000};for(unsigned i=0;i<65;++i)t.exponential[i]=0x400000+int32_t((int64_t(0x3fffff)*i)/64);t.density.back()=t.spread.back()=0x7fffff;return t;}
ti2::FilterTables filters(){ti2::FilterTables t;for(auto& a:t.gain)a.fill(0x7fffff);t.hasParallelMix=true;for(unsigned i=0;i<9;++i)t.balanceCurve[i]=int32_t(-8388608+2097152*int(i));t.balanceCurve.back()=8388607;t.parallelProfile={1048576,2097152,0,2097152,-1048576,0};return t;}
Patch base(){Patch p;p.oscillator1=p.oscillator2=Waveform::sine;p.oscillatorMix=0;p.amplitude={0,0,1,0};p.amplitudeVelocityAmount=0;p.gain=.01;p.filterRouting=FilterRouting::parallel;p.filterBalance=1;p.filterSaturation=5;p.ti2OscillatorMix=true;p.tiModulation.enabled=true;p.ti2ClassicFilters=false;p.ti2ParallelMix=true;p.filter1Mode=p.filter2Mode=FilterMode::lowpass12;p.cutoffHz=500;p.cutoff2Hz=2000;p.effects.chorusMix=p.effects.delayMix=p.effects.reverbMix=p.effects.distortionMix=0;return p;}
std::unique_ptr<Engine> engine(Patch p,double rate,bool resource){auto e=std::make_unique<Engine>(48000);if(resource){if(rate==48000)check(e->setTI2OscillatorTables(oscillators()),"osc fixture");check(e->setTI2FilterTables(filters()),"filter fixture");}check(e->setPatch(p),"patch accepted");e->prepare(rate);return e;}
// Events are anchored to sample positions, independently of callback partition.
std::vector<float> render(Patch p,double rate,bool resource,unsigned block,unsigned schedule=0,bool reset=false){std::array<Patch,2> importedMetadata{};if(schedule==1){for(unsigned i=0;i<2;++i){VirusSingle raw;raw.parameterCount=512;raw.parameters[53]=2;raw.parameters[49]=i?0:5;importedMetadata[i]=importVirusSingle(raw).patch;}}auto e=engine(p,rate,resource);if(reset){e->noteOn(47,91);float l[73],r[73];e->render(l,r,73);e->prepare(rate);}e->noteOn(60,100);constexpr unsigned frames=4096;std::vector<float> out(2*frames);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;for(unsigned at=0;at<frames;){if(at && at%512==0){unsigned step=at/512;auto q=p;if(schedule==1){const auto& imported=importedMetadata[step%2];q.filterSaturation=imported.filterSaturation;q.ti2ClassicFilters=imported.ti2ClassicFilters;q.ti2ParallelMix=imported.ti2ParallelMix;}if(schedule==4)q.filterSaturation=step%2?0:5;if(schedule==2){q.filterRouting=step%3==0?FilterRouting::serial:step%3==1?FilterRouting::split:FilterRouting::parallel;q.filter2Mode=step%2?FilterMode::highpass12:FilterMode::lowpass12;}if(schedule==3)q.tiModulation.lfos[0].destination=step%2?91:0;check(e->setPatch(q),"live patch accepted");}unsigned n=std::min({block,frames-at,512-at%512});e->render(out.data()+at,out.data()+frames+at,n);at+=n;}allocation_probe::trackAllocations=false;check(allocation_probe::allocations==0,"live edits/render do not allocate");double energy=0;for(float x:out){check(std::isfinite(x),"finite sample");energy+=double(x)*x;}check(energy>1e-12,"null control remains audible");return out;}
void f2(){for(double rate:{44100.,48000.})for(bool resource:{false,true}){auto p=base();auto a=render(p,rate,resource,256);check(a==render(p,rate,resource,37),"F2 partition37 exact");check(a==render(p,rate,resource,1),"F2 partition1 exact");check(a==render(p,rate,resource,256,0,true),"prepare reset equals fresh");if(resource){check(a==render(p,rate,resource,37,1),"held reimported F1 selector exact null");check(a==render(p,rate,resource,37,4),"held field-only F1 selector exact null");}auto live=render(p,rate,resource,256,2);check(live==render(p,rate,resource,37,2),"routing/mode live partition37 exact");check(live==render(p,rate,resource,1,2),"routing/mode live partition1 exact");p.cutoffHz=p.cutoff2Hz=20480;auto e=engine(p,rate,resource);Filter one,two;std::array<int32_t,10> c{};e->configureStaticFilter(one,e->patch(),0,rate);e->configureStaticFilter(two,e->patch(),1,rate);check(!one.recoveredCoefficients(c),"mixed static F1 fallback");check(two.recoveredCoefficients(c)==resource,"mixed static F2 independent");if(resource&&rate==44100)check(e->patch().cutoff2Hz==20480,"recovered F2 44.1 endpoint retained");p.tiModulation.enabled=false;p.ti2OscillatorMix=false;e=engine(p,rate,resource);Filter nativeTwo;check(!e->configureStaticFilter(nativeTwo,e->patch(),1,rate)&&!nativeTwo.recoveredCoefficients(c),"native static F2 remains generic");}
// Ordinary native, zero-saturation, serial/split and missing resources remain
// exercised in cross-variant fingerprints by the runner, not self-oracles.
for(unsigned k=0;k<5;++k){auto p=base();if(k==0){p.tiModulation.enabled=false;p.ti2OscillatorMix=false;p.ti2ParallelMix=false;}if(k==1){p.filterSaturation=0;p.ti2ClassicFilters=true;p.ti2ParallelMix=true;}if(k==2)p.filterRouting=FilterRouting::serial;if(k==3)p.filterRouting=FilterRouting::split;auto a=render(p,48000,k!=4,256);uint64_t h=1469598103934665603ULL;for(float v:a){uint32_t bits;std::memcpy(&bits,&v,4);h=(h^bits)*1099511628211ULL;}std::cout<<"control "<<k<<' '<<h<<'\n';}}

// Force both histories to reset through ordinary public mode transitions.
// There is deliberately no render between the two oracle setters.
void globalResetOracle(Engine& e,const Patch& target) {
    auto intermediate=target;
    intermediate.filter2Mode=target.filter2Mode==FilterMode::highpass12?
        FilterMode::lowpass12:FilterMode::highpass12;
    check(e.setPatch(intermediate),"oracle intermediate accepted");
    check(e.setPatch(target),"oracle target accepted");
}
std::vector<float> modeHistory(bool parallel,bool combined,bool oracle,unsigned block) {
    auto p=base();
    p.cutoffHz=1300;p.cutoff2Hz=270;p.resonanceQ=1;p.resonance2Q=3;
    if(!combined){p.tiModulation.enabled=false;p.ti2OscillatorMix=false;
        p.ti2ClassicFilters=false;p.ti2ParallelMix=false;}
    p.filterRouting=parallel?FilterRouting::parallel:FilterRouting::serial;
    p.filterBalance=parallel?1:.5;
    auto e=engine(p,48000,combined);e->noteOn(60,100);
    constexpr unsigned frames=8192,edit=4096;
    std::vector<float> out(2*frames);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned at=0;at<frames;) {
        if(at==edit){auto q=p;q.filter1Mode=FilterMode::highpass12;
            if(combined){q.filterSaturation=0;q.ti2ClassicFilters=true;}
            if(oracle)globalResetOracle(*e,q);else check(e->setPatch(q),"held mode edit accepted");}
        const auto n=std::min({block,frames-at,edit-at%edit});
        e->render(out.data()+at,out.data()+frames+at,n);at+=n;
    }
    allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations,"mode oracle/edits allocation free");
    double energy=0;for(float x:out){check(std::isfinite(x),"mode history finite");energy+=double(x)*x;}
    check(energy>1e-12,"history comparison audible");return out;
}
void markerAndResetEdges() {
    for(unsigned sat:{0u,5u}){
        VirusSingle raw;raw.parameterCount=512;raw.parameters[53]=2;
        raw.parameters[49]=sat;
        const auto imported=importVirusSingle(raw).patch;
        check(imported.ti2ParallelMix,"import stores ordinary parallel marker at both Sat values");
        auto p=base();p.filterSaturation=sat;
        p.ti2ClassicFilters=imported.ti2ClassicFilters;
        p.ti2ParallelMix=imported.ti2ParallelMix;
        std::ostringstream saved;check(savePreset(saved,p),"parallel marker save");
        std::istringstream input(saved.str());Patch recalled;
        check(loadPreset(input,recalled),"parallel marker recall");
        check(recalled.ti2ParallelMix,"parallel marker persists");
        check(render(p,48000,true,256)==render(recalled,48000,true,37),"parallel marker recall exact audio");
        auto legacy=base();legacy.filterSaturation=sat;
        legacy.ti2ClassicFilters=false;legacy.ti2ParallelMix=false;
        auto e=engine(legacy,48000,true);Filter f;std::array<int32_t,10> c{};
        check(!e->configureStaticFilter(f,e->patch(),1,48000)&&!f.recoveredCoefficients(c),
              "explicit false/false legacy remains generic until reimport");
    }
    for(bool parallel:{false,true}){
        auto expected=modeHistory(parallel,false,true,256);
        check(expected==modeHistory(parallel,false,false,256),"native F1 mode edit equals global reset oracle");
        check(expected==modeHistory(parallel,false,false,37),"native mode reset partition37 exact");
        check(expected==modeHistory(parallel,false,false,1),"native mode reset partition1 exact");
    }
    const auto expected=modeHistory(true,true,true,256);
    check(expected==modeHistory(true,true,false,256),"combined Sat+mode edit equals global reset oracle");
    check(expected==modeHistory(true,true,false,37),"combined reset partition37 exact");
    check(expected==modeHistory(true,true,false,1),"combined reset partition1 exact");
}

void noise(){for(double rate:{44100.,48000.})for(bool resource:{false,true}){auto p=base();p.oscillator12Level=0;p.noiseLevel=.3;p.filter1Mode=p.filter2Mode=FilterMode::bypass;p.tiModulation.noiseColor=0;auto a=render(p,rate,resource,256);check(a==render(p,rate,resource,37,3),"held zero-depth color route null");check(a==render(p,rate,resource,1),"noise block1 exact");check(a==render(p,rate,resource,256,0,true),"noise reset exact");p.tiModulation.noiseColor=127;check(a!=render(p,rate,resource,256),"static noise color positive");for(unsigned color:{0u,64u,127u}){p.tiModulation.noiseColor=color;auto n=render(p,rate,resource,256);p.tiModulation.lfos[0].destination=91;check(n==render(p,rate,resource,37),"zero-depth color destination null");p.tiModulation.lfos[0].destination=0;}p.noiseLevel=0;p.oscillator12Level=1;p.tiModulation.noiseColor=0;auto muted=render(p,rate,resource,256);p.tiModulation.noiseColor=127;check(muted==render(p,rate,resource,256),"muted noise color null with audible oscillator");}}
std::vector<Stereo> fx(EffectsSettings p){ExtendedEffects f;f.prepare(48000);f.setSettings(p,120);f.reset();std::vector<Stereo>a(1024);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;for(unsigned i=0;i<a.size();++i)a[i]=f.processTIFilterBank({.1*std::sin(2*pi*997*i/48000),.08*std::sin(2*pi*613*i/48000)});allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"filterbank realtime no allocations");return a;}
bool same(const std::vector<Stereo>&a,const std::vector<Stereo>&b){for(unsigned i=0;i<a.size();++i)if(a[i].left!=b[i].left||a[i].right!=b[i].right)return false;return true;}
void alias(){for(unsigned type=5;type<=8;++type){VirusSingle raw;raw.parameterCount=512;raw.parameters[275]=type;raw.parameters[276]=127;raw.parameters[277]=64;raw.parameters[279]=65;raw.parameters[281]=40;auto p=importVirusSingle(raw).patch;auto a=fx(p.effects);raw.parameters[280]=127;auto q=importVirusSingle(raw).patch;check(same(a,fx(q.effects)),"imported raw280 XFade null");check(raw.parameters[280]==127,"raw bytes retained");std::ostringstream s;check(savePreset(s,q),"imported preset save");std::istringstream in(s.str());Patch recalled;check(loadPreset(in,recalled),"imported preset recall");check(same(fx(q.effects),fx(recalled.effects)),"XFade recall audio exact");raw.parameters[279]=0;auto positive=fx(importVirusSingle(raw).patch.effects);bool l=false,r=false;for(unsigned i=0;i<a.size();++i){l|=a[i].left!=positive[i].left;r|=a[i].right!=positive[i].right;}check(l&&r,"shared raw279 audible both channels");auto off=q.effects;off.filterBankType=0;auto zero=q.effects;zero.filterBankMix=0;check(same(fx(off),fx(zero)),"native zero mix equals off");}EffectsSettings n;n.filterBankType=5;n.filterBankMix=1;n.filterBankShapeR=-1;auto a=fx(n);n.filterBankShapeR=1;check(!same(a,fx(n)),"authored native right shape remains audible");}
}
int main(){
{auto e=engine(base(),48000,true);bool rejected=false;try{e->prepare(44100);}catch(const std::invalid_argument&){rejected=true;}check(rejected,"loaded TI oscillator rejects 44.1 rate");}
for(double rate:{44100.,48000.}){auto e=engine(base(),rate,true);float l[37]{},r[37]{};allocation_probe::allocations=0;allocation_probe::trackAllocations=true;e->render(l,r,37);allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"silent callback no allocations");for(unsigned i=0;i<37;++i)check(l[i]==0&&r[i]==0,"fresh silent output exact zero");}
f2();markerAndResetEdges();noise();alias();std::cout<<"checks "<<checks<<" errors "<<errors<<'\n';return errors?1:0;}
