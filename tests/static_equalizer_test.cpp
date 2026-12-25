#define VIRION_EFFECTS_TEST_COUNTERS 1
#include "virion/effects.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {
using namespace virion;
void check(bool value,const char* message) {
    if(!value){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
EffectsSettings dry() {
    EffectsSettings s;
    s.chorusMix=s.delayMix=s.reverbMix=s.distortionMix=0;
    return s;
}
Stereo input(unsigned i,double rate) {
    const auto x=.03*std::sin(2*pi*83*i/rate)+.02*std::sin(2*pi*1731*i/rate);
    return {x,.7*x};
}
void staticResponse() {
    for(const auto rate:{44100.,48000.,96000.})for(const bool imported:{false,true}) {
        Effects subject,expanded,unchanged;
        subject.prepare(rate);expanded.prepare(rate);unchanged.prepare(rate);
        for(const unsigned band:{0u,1u,2u,3u})for(const auto gain:{-12.,12.}) {
            auto s=dry();
            if(band==0||band==3)s.eqLowGainDb=gain;
            if(band==1||band==3)s.eqMidGainDb=-gain;
            if(band==2||band==3)s.eqHighGainDb=gain;
            subject.setTILegacyModules(0);
            subject.setSettings(s,120,true,imported);
            auto reference=s;reference.expanded=true;
            expanded.setSettings(reference,120,true,imported);
            unchanged.setSettings(dry(),120,true,imported);
            subject.reset();expanded.reset();unchanged.reset();
            double audible=0;
            for(unsigned i=0;i<4096;++i) {
                const auto in=input(i,rate);
                const auto a=subject.process(in),b=expanded.process(in),c=unchanged.process(in);
                check(a.left==b.left&&a.right==b.right,"unassigned static EQ matches the existing expanded EQ");
                audible+=std::abs(a.left-c.left)+std::abs(a.right-c.right);
            }
            check(audible>.01,"every non-flat static EQ band is audible without assignments");
            check(subject.wetWorkCounts()[unsigned(EffectModule::equalizer)]>0,"static EQ actually runs wet work");
            s.eqEnabled=false;subject.setSettings(s,120,true,imported);
            const auto before=subject.wetWorkCounts();
            for(unsigned i=0;i<128;++i) {
                const auto in=input(i,rate),a=subject.process(in);
                check(a.left==in.left&&a.right==in.right,"explicit EQ bypass remains exactly dry");
            }
            check(subject.wetWorkCounts()==before,"bypassed static EQ performs no wet work");
            s.eqEnabled=true;subject.setSettings(s,120,true,imported);
            for(unsigned i=0;i<128;++i) {
                const auto a=subject.process({0,0});
                check(a.left==0&&a.right==0,"static EQ re-enable never revives a bypassed history");
            }
        }
        subject.setSettings(dry(),120,true,imported);
        const auto before=subject.wetWorkCounts();
        for(unsigned i=0;i<128;++i) {
            const auto in=input(i,rate),a=subject.process(in);
            check(a.left==in.left&&a.right==in.right,"flat EQ preserves raw audio exactly");
        }
        check(subject.wetWorkCounts()==before,"flat EQ sleeps");
    }
}
void lifecycle() {
    Effects subject,reference;subject.prepare(48000);reference.prepare(48000);
    auto s=dry();s.eqLowGainDb=16;s.eqMidGainDb=-16;s.eqHighGainDb=16;
    subject.setSettings(s,120,true,true);reference.setSettings(s,120,true,true);
    for(unsigned i=0;i<6000;++i) {
        if(i==1000||i==3000) {
            subject.setTILegacyModules(i==1000?Effects::tiLegacyModuleForSoftDestination(112):0);
            subject.setSettings(s,120,false,true);
        }
        const auto a=subject.process(input(i,48000)),b=reference.process(input(i,48000));
        check(a.left==b.left&&a.right==b.right,"adding or removing EQ assignments preserves its running history");
    }
    Patch saved;saved.effects=s;
    std::ostringstream output;check(savePreset(output,saved),"static EQ preset saves");
    Patch restored;std::istringstream stream(output.str());check(loadPreset(stream,restored),"static EQ preset restores");
    subject.setSettings(restored.effects,120,true,true);reference.setSettings(s,120,true,true);
    subject.reset();reference.reset();
    for(unsigned i=0;i<256;++i) {
        const auto a=subject.process(input(i,48000)),b=reference.process(input(i,48000));
        check(a.left==b.left&&a.right==b.right,"restoring a static EQ preset restores its audio without assignments");
    }
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned i=0;i<256;++i) {
        s.eqLowGainDb=(i%3)?12:0;s.eqMidGainDb=s.eqHighGainDb=0;s.eqEnabled=(i%5)!=0;
        subject.setSettings(s,120,false,true);subject.process(input(i,48000));
    }
    allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"live static EQ gain and bypass changes allocate nothing");
}
void reducerOrder() {
    Effects subject;subject.prepare(48000);subject.setTI2ResearchModels(true);
    auto s=dry();s.distortionType=9;s.distortionMix=.5;s.eqLowGainDb=12;
    subject.setSettings(s,120,true,true);
    Stereo observed{};
    subject.process({.25,-.125},[&](Stereo x){observed=x;return x;});
    check(observed.left==.25&&observed.right==-.125,"active static EQ keeps Old Rate Reducer after the bus and EQ");
}
}
int main() {
    staticResponse();lifecycle();reducerOrder();
    std::cout<<"PASS: unassigned static EQ, native/imported presets, bypass, rates, assignment lifecycle, state, order and allocation\n";
}
