#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>
namespace {
using namespace virion;
void check(bool value,const char* message) {
    if(!value){std::cerr<<message<<'\n';std::exit(1);}
}
Patch endpoint(Waveform wave,double shape) {
    Patch p;p.oscillator1=wave;p.oscillator2=Waveform::sine;p.oscillatorMix=0;
    p.classicShapes[0]=shape;p.ti2PitchControls=true;p.ti2OscInitPhase=1;
    p.ti2FineRaw=0;p.detuneCents=0;p.ti2ClassicSourceGain=true;p.ti2ClassicPulseWidth=true;
    p.pulseWidth=.75;p.amplitude={0,0,1,0};p.filter1Mode=p.filter2Mode=FilterMode::bypass;
    return p;
}
std::vector<float> render(const ti2::OscillatorTables& tables,const Patch& patch,
                          int shapes,unsigned block,int note=69) {
    auto engine=std::make_unique<Engine>();
    check(engine->setTI2OscillatorTables(tables)&&engine->setTI2ClassicKeyfollow(true)&&
          engine->setTI2ClassicPitch(true)&&engine->setTI2ClassicCyclePitch(true),"shape prerequisites");
    if(shapes>=0)check(engine->setTI2ClassicCycleShapes(shapes!=0),"shape profile setup");
    check(engine->setPatch(patch),"shape patch setup");engine->prepare(48000);engine->noteOn(note,100);
    std::vector<float> left(8192),right(left.size());
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(std::size_t at=0;at<left.size();) {
        const auto count=std::min<std::size_t>(block,left.size()-at);
        engine->render(left.data()+at,right.data()+at,count);at+=count;
    }
    allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations,"shape profile render has no allocations");
    return left;
}
void actual(const char* path) {
    auto tables=std::make_unique<ti2::OscillatorTables>();std::ifstream file(path);
    check(ti2::loadOscillatorTables(file,*tables)&&tables->hasClassicPitch,"actual shape resource");
    for(unsigned variant=0;variant<4;++variant) {
        const auto shape=variant%2?1.:64./127;
        const auto wave=variant>=2?Waveform::classic:(variant%2?Waveform::pulse:Waveform::saw);
        const auto patch=endpoint(wave,shape);
        for(int note:{57,69,81}) {
            const auto off=render(*tables,patch,0,256,note),on=render(*tables,patch,1,256,note);
            check(off==render(*tables,patch,-1,256,note),"shape extension defaults OFF");
            check(on!=off,"shape period correction reaches audio");
            check(on==render(*tables,patch,1,37,note)&&on==render(*tables,patch,1,1,note),
                  "shape period audio partitions exactly");
        }
    }
    auto spectral=endpoint(Waveform::sine,0);
    check(render(*tables,spectral,0,256)==render(*tables,spectral,1,256),
          "old spectral profile is unchanged by shape extension");
    for(const auto wave:{Waveform::saw,Waveform::classic})for(const int note:{57,69,81}) {
        auto p=endpoint(wave,64./127);
        const auto saw=render(*tables,p,1,256,note);
        const auto legacy=render(*tables,p,0,256,note);
        for(unsigned id=0;id<64;++id) {
            p.classicWaveIds[0]=id;
            check(render(*tables,p,1,256,note)==saw,
                  "hidden spectral WaveID cannot change exact Saw64 cycle timing");
            check(render(*tables,p,0,256,note)==legacy,
                  "disabled cycle shape profile preserves old Saw64 output");
        }
    }
    auto spectralWave=endpoint(Waveform::classic,0);
    const auto spectralZero=render(*tables,spectralWave,1,256);
    spectralWave.classicWaveIds[0]=1;
    check(render(*tables,spectralWave,1,256)!=spectralZero,
          "spectral WaveID remains audible away from the Saw64 endpoint");
    for(unsigned variant=0;variant<18;++variant) {
        auto p=endpoint(Waveform::saw,64./127);
        if(variant==0)p.oscillatorMix=1;
        if(variant==1){p.oscillator1=Waveform::classic;p.classicShapes[0]=.5;}
        if(variant==2){p.fmMode=FmMode::linear;p.fmAmount=1;}
        if(variant==3)p.oscillatorSync=true;
        if(variant==4)p.oscillator1Semitones=.25;
        if(variant==5)p.unison=UnisonCount::four;
        if(variant==6)p.noiseLevel=.1;
        if(variant==7)p.subLevel=.1;
        if(variant==8)p.oscillator3Level=.1;
        if(variant==9)p.ringModLevel=.1;
        if(variant==10)p.oscillator2=Waveform::saw;
        if(variant==11){p.ti2FineRaw=32;p.detuneCents=100.*32/127;}
        if(variant==12)p.classicKeyFollowOverride[0]=true;
        if(variant==13)p.classicKeyFollowOverride[1]=true;
        if(variant==14)p.classicWaveBlends[0]=.5;
        if(variant==15){p.oscillator1=Waveform::pulse;p.classicShapes[0]=1;p.classicWaveIds[0]=1;}
        if(variant==16)p.ti2ClassicSourceGain=false;
        if(variant==17)p.ti2ClassicPulseWidth=false;
        check(render(*tables,p,0,256)==render(*tables,p,1,256),"unsupported shape scope is an exact null");
    }
    auto engine=std::make_unique<Engine>();
    check(engine->setTI2OscillatorTables(*tables)&&engine->setTI2ClassicKeyfollow(true)&&
          engine->setTI2ClassicPitch(true),"shape lifecycle resources");
    check(!engine->setTI2ClassicCycleShapes(true),"shape extension requires old cycle profile");
    check(engine->setTI2ClassicCyclePitch(true)&&engine->setTI2ClassicCycleShapes(true),"ordered enable");
    check(!engine->setTI2ClassicCyclePitch(false),"enabled child retains parent profile");
    auto missing=*tables;missing.hasClassic=false;
    check(!engine->setTI2OscillatorTables(missing),"enabled child retains consumed classic resource");
    check(engine->setPatch(endpoint(Waveform::pulse,1)),"lifecycle pulse patch");engine->noteOn(69,100);
    check(!engine->setTI2ClassicCycleShapes(false)&&engine->setTI2ClassicCycleShapes(true),
          "active changes reject and same setting is idempotent");
    engine->panic();
    check(engine->setTI2ClassicCycleShapes(false)&&engine->setTI2ClassicCyclePitch(false)&&
          engine->setTI2ClassicPitch(false)&&engine->setTI2ClassicKeyfollow(false),"stopped ordered disable");
}
}
int main(int argc,char** argv) {
    check(argc<=2,"optional raw oscillator resource");
    auto engine=std::make_unique<Engine>();
    check(engine->setTI2ClassicCycleShapes(false)&&!engine->setTI2ClassicCycleShapes(true),"missing prerequisites");
    if(argc==2)actual(argv[1]);
    std::cout<<"PASS: default-OFF classic cycle shape extension\n";
}
