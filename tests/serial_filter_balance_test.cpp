#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>
namespace {
void check(bool okay,const char* message){if(!okay){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
using Audio=std::array<std::vector<float>,2>;
Audio render(virion::Patch patch){
    virion::Engine engine;engine.prepare(48000);check(engine.setPatch(patch),"patch accepted");engine.prepare(48000);
    Audio result{{std::vector<float>(12000),std::vector<float>(12000)}};
    engine.render(result[0].data(),result[1].data(),2048);engine.noteOn(60,100);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    engine.render(result[0].data()+2048,result[1].data()+2048,9952);
    allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"serial endpoint render allocation-free");return result;
}
double error(const Audio& a,const Audio& b){double total=0;for(unsigned c=0;c<2;++c)for(unsigned i=0;i<a[c].size();++i)total+=std::abs(a[c][i]-b[c][i]);return total;}
}
int main(){
    using namespace virion;
    for(auto routing:{FilterRouting::serial,FilterRouting::serial6}){
        Patch base;base.oscillator1=Waveform::saw;base.oscillatorMix=0;base.detuneCents=0;base.filterRouting=routing;
        base.filterBalance=0;base.cutoffHz=1200;base.cutoff2Hz=320;base.filter1Mode=FilterMode::lowpass12;base.filter2Mode=FilterMode::lowpass12;
        base.resonanceQ=.707;base.resonance2Q=.707;base.gain=.12;base.amplitude={0,0,1,0};
        const auto reference=render(base);double energy=0;for(float x:reference[0])energy+=x*x;check(energy>.01,"endpoint test audible");
        auto changed=base;changed.filter2Mode=FilterMode::highpass24;changed.cutoff2Hz=8000;changed.resonance2Q=8;
        check(error(reference,render(changed))==0,"serial balance zero independent of filter2 controls");
        changed=base;changed.filter1Mode=FilterMode::highpass12;check(error(reference,render(changed))>1,"first filter remains audible at zero balance");
        base.filterBalance=.5;changed=base;changed.filter2Mode=FilterMode::highpass24;
        check(error(render(base),render(changed))>1,"nonzero serial balance retains filter2 path");
    }
    // Moving a live control to the newly implemented endpoint must not pop.
    {
        Engine engine;Patch p;p.oscillator1=Waveform::sine;p.oscillatorMix=0;p.oscillator1Semitones=-48;
        p.filter1Mode=FilterMode::bypass;p.filter2Mode=FilterMode::highpass24;p.cutoff2Hz=1000;
        p.filterBalance=.5;p.gain=.2;p.amplitude={0,0,1,0};engine.prepare(48000);check(engine.setPatch(p),"transition patch accepted");engine.prepare(48000);engine.noteOn(69,100);
        std::vector<float> left(20000),right(20000);engine.render(left.data(),right.data(),12000);const float previous=left[11999];
        p.filterBalance=0;allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        const bool applied=engine.setPatch(p);engine.render(left.data(),right.data(),left.size());allocation_probe::trackAllocations=false;
        check(applied&&!allocation_probe::allocations,"endpoint update and transition allocation-free");
        double largest=std::abs(left[0]-previous),power=0;
        for(unsigned i=1;i<left.size();++i){largest=std::max(largest,std::abs(double(left[i])-left[i-1]));if(i>10000)power+=left[i]*left[i];}
        check(power>1,"endpoint transition reaches audible F1 signal");check(largest<.005,"endpoint output selection is smoothed");
    }
    std::cout<<"PASS: serial balance0 F2-invariance, audible F1, center positive control, allocation-free rendering\n";
}
