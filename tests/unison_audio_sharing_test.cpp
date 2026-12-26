// Exact-output probe for shared per-note Classic coordinates. The DSP Lab
// compare_git_revision harness owns baseline export, compilation and cleanup.
#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace virion;
void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(2);}}
ClassicWaveLibrary library() {
    ClassicWaveLibrary result;
    for(unsigned wave=2;wave<64;++wave) {
        std::vector<float> samples(128);
        for(unsigned n=0;n<samples.size();++n) {
            const double phase=2*pi*n/samples.size();
            samples[n]=float(.7*std::sin(phase)+.2*std::sin((wave+1)*phase));
        }
        check(result.tables[wave].prepare({samples}),"synthetic Classic resource failed");
    }
    return result;
}
Patch fixture(unsigned scenario,unsigned count) {
    Patch p;
    p.oscillator1=p.oscillator2=p.oscillator3=Waveform::classic;
    p.oscillator3Level=scenario%3==2?.2:0;
    p.classicShapes={{0,32./127,1}};
    if(scenario==0)p.classicShapes={{0,0,0}};
    if(scenario==1)p.classicShapes={{64./127,64./127,64./127}};
    if(scenario==2)p.classicShapes={{1,1,1}};
    if(scenario==3)p.classicShapes={{32./127,95.5/127,.7632}};
    if(scenario==4)p.classicShapes={{(64-1e-6)/127,(64+1e-6)/127,.395}};
    if(scenario>=5)p.classicShapes={{.123456789,.87654321,.4455}};
    p.classicWaveIds={{0,1,uint8_t(scenario%2?63:2)}};
    if(scenario>=6){p.classicWaveIds={{2,31,62}};p.classicWaveBlends={{.1234,.5,.8123}};}
    p.unison=UnisonCount(count);p.unisonDetuneCents=17.5;p.unisonStereoSpread=.713;
    p.unisonPhaseSpread=.432;p.gain=.005;p.amplitude={.001,.003,.87,.01};
    p.filter1Mode=scenario%3==0?FilterMode::bypass:FilterMode::lowpass24;
    p.filter2Mode=scenario%3==1?FilterMode::lowpass24:FilterMode::highpass12;
    p.cutoffHz=5300;p.cutoff2Hz=1800;p.filterBalance=.32;
    p.filterRouting=scenario%2?FilterRouting::parallel:FilterRouting::serial;
    p.oscillatorSync=scenario==7;p.fmMode=scenario==8?FmMode::linear:scenario==9?FmMode::exponential:FmMode::off;
    p.fmAmount=scenario>=8?1.25:0;p.ti2ClassicPulseWidth=scenario%2!=0;
    if(scenario>=10) {
        p.modulation[0]={ModSource::lfo1,ModDestination::classicShape1,.351};
        p.modulation[1]={ModSource::velocity,ModDestination::classicShape2,.213};
        p.modulation[2]={ModSource::key,ModDestination::classicShape3,.157};
        p.modulation[3]={ModSource::lfo2,ModDestination::pulseWidth,.223};
    }
    return p;
}
struct Rendered {std::vector<float> data;std::vector<uint64_t> occupancy;};
Rendered render(const Patch& initial,const ClassicWaveLibrary& waves,double rate,unsigned block,
                const ti2::OscillatorTables* original=nullptr,const ti2::FilterTables* filters=nullptr) {
    auto engine=std::make_unique<Engine>(rate);
    check(engine->setClassicWaveforms(&waves),"Classic library rejected");
    if(original)check(engine->setTI2OscillatorTables(*original),"actual oscillator tables rejected");
    if(filters)check(engine->setTI2FilterTables(*filters),"actual filter tables rejected");
    check(engine->setPairedFilterProcessing(true),"paired filter policy rejected");
    check(engine->setSharedUnisonFilter(initial.filterRouting==FilterRouting::parallel)&&engine->setAdaptivePolyphony(false),"voice policy rejected");
    check(engine->setPatch(initial),"Classic fixture rejected");engine->prepare(rate);
    for(int note:{48,55,60,67})engine->noteOn(note,100+(note%7));
    Patch patch=initial;
    Rendered result;result.data.reserve(8192*2);result.occupancy.reserve(12);
    std::array<float,257> left{},right{};
    for(unsigned stage=0;stage<6;++stage) {
        if(stage==1){patch.classicShapes={{.314159,.72718,.9137}};patch.classicWaveBlends={{.5,.25,.75}};}
        if(stage==2){patch.pulseWidth=0;patch.pulseWidth2=1;patch.classicShapes={{1,1,1}};}
        if(stage==3){patch.classicShapes={{0,64./127,.471}};patch.pulseWidth=.17;patch.pulseWidth2=.61;patch.oscillator3Level=.25;}
        if(stage<4)check(engine->setPatch(patch),"held patch rejected");
        if(stage==4){engine->noteOff(55);engine->noteOff(60);}
        if(stage==5){engine->allNotesOff();}
        for(unsigned start=0;start<1024;) {
            const unsigned frames=std::min(block,1024-start);
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            engine->render(left.data(),right.data(),frames);
            allocation_probe::trackAllocations=false;
            check(allocation_probe::allocations==0,"audio render allocated");
            for(unsigned n=0;n<frames;++n){check(std::isfinite(left[n])&&std::isfinite(right[n]),"nonfinite audio");result.data.push_back(left[n]);result.data.push_back(right[n]);}
            start+=frames;
        }
        result.occupancy.push_back(engine->activePolyphonicNotes());
        result.occupancy.push_back(engine->activeSynthesisVoices());
    }
    return result;
}
}
int main(int argc,char** argv) {
    const bool pcm=argc>=2 && std::string(argv[1])=="--pcm";
    std::unique_ptr<ti2::OscillatorTables> original;
    std::unique_ptr<ti2::FilterTables> filters;
    if(argc>=3) {
        original=std::make_unique<ti2::OscillatorTables>();std::ifstream input(argv[2]);
        check(ti2::loadOscillatorTables(input,*original),"actual oscillator resource failed to load");
    }
    if(argc==4) {
        filters=std::make_unique<ti2::FilterTables>();std::ifstream input(argv[3]);
        check(ti2::loadFilterTables(input,*filters),"actual filter resource failed to load");
    }
    const auto waves=library();unsigned cases=0;
    for(const double rate:original?std::vector<double>{48000.}:std::vector<double>{44100.,48000.})for(const unsigned count:{1u,2u,4u,8u})for(unsigned scenario=0;scenario<12;++scenario) {
        auto patch=fixture(scenario,count);
        if(original){patch.ti2ClassicSourceGain=true;patch.ti2ClassicPulseWidth=true;patch.ti2PitchControls=true;patch.ti2OscInitPhase=64;}
        const auto main=render(patch,waves,rate,128,original.get(),filters.get());++cases;
        if(pcm) {
            check(std::fwrite(main.data.data(),sizeof(float),main.data.size(),stdout)==main.data.size(),"PCM write failed");
            check(std::fwrite(main.occupancy.data(),sizeof(uint64_t),main.occupancy.size(),stdout)==main.occupancy.size(),"state write failed");
        } else {
            const auto split=render(patch,waves,rate,37,original.get(),filters.get());
            check(main.data==split.data&&main.occupancy==split.occupancy,"callback partition changed Classic output or note occupancy");
        }
    }
    if(!pcm)std::cout<<"PASS: "<<cases<<" Unison Classic audio, held edits, modulation, sync/FM, partitions, retirement and no-allocation cases\n";
}
