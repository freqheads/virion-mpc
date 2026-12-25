#include "virion/engine.hpp"
#include "virion/virus_import.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <sstream>

namespace {
using namespace virion;
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
ti2::OscillatorTables mixTables() {
    ti2::OscillatorTables t;t.hasMix=true;
    t.mixProfile={0x600000,0x600000,-0x200000,0x600000,-0x600000,0x200000};
    for(unsigned i=0;i<65;++i)t.exponential[i]=0x400000+int32_t((int64_t(0x3fffff)*i)/64);
    t.density.back()=t.spread.back()=0x7fffff;
    check(t.valid(),"synthetic mix-only resource is valid without pitch tables");return t;
}
std::vector<float> render(Patch patch,bool resource,unsigned block=128,bool envelopes=false,unsigned loadOrder=3) {
    auto engine=std::make_unique<Engine>();
    ti2::EnvelopeTables tables;tables.hasSustainSlope=true;
    tables.attack.fill(16384);tables.decay.fill(8192);
    for(unsigned i=0;i<33;++i)tables.sustain[i]=int32_t(int64_t(i)*i*0x7fffff/1024);
    engine->prepare(48000);
    if(envelopes&&loadOrder!=2)check(engine->setTI2EnvelopeTables(tables),"section tables bind");
    if(resource&&loadOrder!=1)check(engine->setTI2OscillatorTables(mixTables()),"mix-only tables bind");
    check(engine->setPatch(patch),"mix patch binds independently of optional pitch tables");
    check(engine->patch().oscillatorSectionGain==patch.oscillatorSectionGain &&
          engine->patch().analogDriveRaw==patch.analogDriveRaw,
          "recovered processing preserves the serialized section carrier and separate drive");
    if(resource&&loadOrder==1)check(engine->setTI2OscillatorTables(mixTables()),"late mix tables bind");
    if(envelopes&&loadOrder==2)check(engine->setTI2EnvelopeTables(tables),"late section tables bind");
    if(loadOrder==3)engine->prepare(48000);
    engine->noteOn(69,100);
    std::vector<float> left(4096),right(4096);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned i=0;i<left.size();) {
        const auto count=std::min<unsigned>(block,unsigned(left.size())-i);
        engine->render(left.data()+i,right.data()+i,count);i+=count;
    }
    allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"additive source/unison rendering allocates nothing");
    return left;
}
Patch neutral();
void sectionVolume() {
    for(unsigned source=0;source<4;++source) {
        auto p=neutral();p.ti2OscillatorMix=true;
        if(source){p.oscillator12Level=0;
            if(source==1)p.subLevel=.5;
            if(source==2)p.oscillator3Level=.5;
            if(source==3)p.noiseLevel=.5;
        }
        const auto neutralLevel=render(p,true,128,true);
        p.oscillatorSectionGain=127./64;p.analogDriveRaw=127;
        check(render(p,true,128,true)==neutralLevel,
              "imported source amplitude plateaus above64 while raw drive survives separately");
        p.oscillatorSectionGain=.5;p.analogDriveRaw=32;
        const auto low=render(p,true,128,true);
        check(low==render(p,true,37,true),"recovered section volume is callback independent");
        const auto moving=render(p,true,128,true,0);
        check(moving==render(p,true,128,true,1)&&moving==render(p,true,128,true,2),
              "resource arrival updates live section targets regardless of load order");
        if(source==3)check(low==neutralLevel,"independent noise bypasses section volume");
        else check(low!=neutralLevel,"section volume controls main, sub and OSC3");
        p.ti2OscillatorMix=false;
        const auto nativeLow=render(p,true,128,true);p.oscillatorSectionGain=1;
        if(source!=3)check(nativeLow!=render(p,true,128,true),"native-authored section volume retains its own law");
    }
}
Patch neutral() {
    Patch p;p.oscillator1=p.oscillator2=p.oscillator3=Waveform::sine;
    p.oscillatorMix=0;p.detuneCents=0;p.oscillator3Semitones=12;
    p.amplitude={0,0,1,0};p.amplitudeVelocityAmount=0;
    p.filter1Mode=p.filter2Mode=FilterMode::bypass;p.gain=.01;
    p.effects.chorusMix=p.effects.delayMix=p.effects.reverbMix=p.effects.distortionMix=0;
    return p;
}
void additiveSources() {
    for(const bool original:{false,true}) {
        auto p=neutral();p.ti2OscillatorMix=original;
        const auto main=render(p,true);
        p.oscillator12Level=0;p.oscillator3Level=.8;
        const auto third=render(p,true);
        p.oscillator12Level=1;
        const auto both=render(p,true),split=render(p,true,37);
        check(both==split,"source sums are independent of host callback partition");
        const double divisor=original?1.:1.8;
        for(unsigned i=0;i<both.size();++i)
            check(std::abs(both[i]-(main[i]+third[i])/divisor)<3e-8,
                "TI source ingress adds signals; native-authored normalization remains unchanged");
    }
}
void fixedPhaseAndPortableUnison() {
    VirusSingle raw;raw.parameters[0]=12;raw.parameters[163]=127;
    const auto fixed=importVirusSingle(raw);
    check(fixed.patch.unisonPhaseSpread==0&&fixed.patch.ti2UnisonMix,
          "fixed TI phase does not inherit native lane decorrelation or averaging");
    check(fixed.source.parameters==raw.parameters,"fixed-phase import preserves the complete source payload");
    raw.parameters[163]=0;const auto free=importVirusSingle(raw);
    check(!free.patch.ti2UnisonMix&&free.patch.unisonPhaseSpread==Patch{}.unisonPhaseSpread,
          "unvalidated free-phase allocation retains its separate policy");
    auto p=neutral();p.ti2PitchControls=true;p.ti2UnisonMix=true;
    p.ti2PanRaw=64;p.ti2UnisonSpreadRaw=0;p.unisonPhaseSpread=0;
    p.unisonStereoSpread=p.unisonDetuneCents=0;
    const auto one=render(p,false);
    p.unison=UnisonCount::two;const auto two=render(p,false);
    for(unsigned i=0;i<one.size();++i)
        check(std::abs(two[i]-1.5*one[i])<1e-8,"coherent two-lane TI sum follows the original taper without pitch resources");
    std::stringstream saved;check(savePreset(saved,p),"TI mix metadata saves");Patch loaded;
    check(loadPreset(saved,loaded)&&loaded.ti2UnisonMix&&loaded.unisonPhaseSpread==0,
          "TI fixed-phase mix survives state recall");
    auto invalid=neutral();invalid.ti2UnisonMix=true;
    auto engine=std::make_unique<Engine>();check(!engine->setPatch(invalid),"TI pan law still requires retained raw-control metadata");
}
}
int main(){additiveSources();fixedPhaseAndPortableUnison();sectionVolume();std::cout<<"PASS: TI additive ingress, source section law, fixed-phase import, portable unison sum/taper, state, partitions and realtime allocations\n";}
