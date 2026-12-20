#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <vector>
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
virion::ti2::EnvelopeTables resource(){
    virion::ti2::EnvelopeTables t;t.hasSustainSlope=true;
    t.attack.fill(16384);t.decay.fill(8192);
    for(unsigned i=0;i<33;++i)t.sustain[i]=int32_t(int64_t(i)*i*0x7fffff/1024);
    return t;
}
std::vector<float> render(int profile,unsigned source,unsigned block=256){
    using namespace virion;Engine e;const auto t=resource();check(e.setTI2EnvelopeTables(t),"synthetic resource accepted");
    Patch p;p.oscillator1=p.oscillator2=Waveform::sine;p.amplitude={0,0,1,0};p.gain=.01;
    p.filter1Mode=p.filter2Mode=FilterMode::bypass;p.oscillatorSectionGain=.5;
    if(source){p.oscillator12Level=0;if(source==1)p.noiseLevel=.5;
        if(source==2) { p.oscillator3Level=.5; }
        if(source==3) { p.ringModLevel=.5; }
        if(source==4) { p.subLevel=.25; }
    }
    check(e.setPatch(p),"source patch accepted");
    if(profile)check(e.setTI2SectionGain(profile>0),"experimental profile accepts explicit selection");
    e.prepare(48000);e.noteOn(69,100);
    std::vector<float> left(4096),right(4096);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned at=0;at<left.size();at+=block){const auto count=std::min<std::size_t>(block,left.size()-at);e.render(left.data()+at,right.data()+at,count);}
    allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"experimental render allocates nothing");
    left.insert(left.end(),right.begin(),right.end());return left;
}
double energy(const std::vector<float>& data){double sum=0;for(auto v:data)sum+=v*v;return sum;}
}
int main(){
    using namespace virion;const auto t=resource();Engine e;
    check(!e.setTI2SectionGain(true)&&e.setTI2SectionGain(false),"missing resource rejects enable while disable remains valid");
    check(e.setTI2EnvelopeTables(t)&&e.setTI2SectionGain(true),"profile enables after resource installation");
    int32_t last=-1;
    for(unsigned raw=0;raw<128;++raw){const auto c=ti2::oscillatorSectionCoefficient(t,raw);check(c>=last,"source coefficient monotonic");last=c;
        if(raw>=64)check(ti2::oscillatorSectionGain(t,raw)==1,"source coefficient saturates at the neutral setting");}
    check(ti2::oscillatorSectionCoefficient(t,0)==0,"zero setting mutes oscillator coefficient");
    const auto legacy=render(0,0);check(legacy==render(-1,0),"profile defaults off");
    check(energy(render(1,0))<energy(legacy)*.9,"recovered curve reaches audible oscillator source");
    check(energy(render(1,4))<energy(render(0,4))*.9,"recovered curve reaches sub source");
    for(unsigned source=1;source<4;++source)check(render(0,source)==render(1,source),"independent noise and existing OSC3/ring scales are preserved");
    check(render(1,0,1)==render(1,0,256),"experimental profile preserves callback partition invariance");
    Patch p;p.oscillatorSectionGain=.5;check(e.setPatch(p),"hot enable test patch accepted");e.noteOn(69,100);
    check(e.setTI2SectionGain(false),"live profile disables");
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    const bool enabled=e.setTI2SectionGain(true);allocation_probe::trackAllocations=false;
    check(enabled&&!allocation_probe::allocations,"live profile selection allocates nothing");
    std::cout<<"PASS: optional recovered section gain, source routing, callback invariance and allocation guards\n";
}
