#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>

namespace {
void check(bool value,const char* message) {
    if(!value){std::cerr<<message<<'\n';std::exit(1);}
}
virion::Patch endpoint() {
    using namespace virion;
    Patch p;p.oscillator1=p.oscillator2=Waveform::sine;p.oscillatorMix=0;
    p.ti2PitchControls=true;p.ti2FineRaw=0;p.detuneCents=0;p.ti2OscInitPhase=1;
    p.ti2ClassicSourceGain=true;p.amplitude={0,0,1,0};
    p.filter1Mode=p.filter2Mode=FilterMode::bypass;
    return p;
}
std::vector<float> render(const virion::ti2::OscillatorTables& tables,virion::Patch p,
                          int profile,unsigned block,int note=69,
                          const virion::ti2::WaveLibrary* waves=nullptr) {
    using namespace virion;
    auto e=std::make_unique<Engine>();
    if(waves)check(e->setTI2Waves(*waves),"actual wave resource binds");
    check(e->setTI2OscillatorTables(tables)&&e->setTI2ClassicKeyfollow(true)&&e->setTI2ClassicPitch(true),
          "cycle profile resources and prerequisites");
    if(profile>=0)check(e->setTI2ClassicCyclePitch(profile!=0),"explicit cycle profile");
    check(e->setPatch(p),"cycle endpoint patch binds");e->prepare(48000);e->noteOn(note,100);
    std::vector<float> left(8192),right(left.size());
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(std::size_t at=0;at<left.size();) {
        const auto count=std::min<std::size_t>(block,left.size()-at);
        e->render(left.data()+at,right.data()+at,count);at+=count;
    }
    allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"cycle profile renders without allocation");
    return left;
}
void actualResources(const char* path,const char* wavePath) {
    using namespace virion;
    auto t=std::make_unique<ti2::OscillatorTables>();std::ifstream stream(path);
    check(ti2::loadOscillatorTables(stream,*t)&&t->hasRawPitch&&t->hasClassicPitch,"actual raw oscillator resource loads");
    const auto p=endpoint();
    for(int note:{57,69,81}) {
        const auto off=render(*t,p,0,256,note),on=render(*t,p,1,256,note);
        check(off==render(*t,p,-1,256,note),"cycle profile defaults OFF");
        check(on!=off,"recovered cycle mean reaches actual SOURCE1 audio");
        check(on==render(*t,p,1,37,note)&&on==render(*t,p,1,1,note),"cycle output partitions exactly");
    }
    for(unsigned variant=0;variant<13;++variant) {
        auto q=p;
        if(variant==0)q.oscillatorMix=1;
        if(variant==1){q.oscillator1=Waveform::saw;q.classicShapes[0]=64./127;}
        if(variant==2){q.oscillator1=Waveform::pulse;q.classicShapes[0]=1;}
        if(variant==3){q.fmMode=FmMode::linear;q.fmAmount=1;}
        if(variant==4)q.oscillatorSync=true;
        if(variant==5)q.oscillator1Semitones=.25;
        if(variant==6)q.unison=UnisonCount::four;
        if(variant==7)q.noiseLevel=.1;
        if(variant==8)q.oscillator2=Waveform::saw;
        if(variant==9)q.ti2FineRaw=32;
        if(variant==10)q.classicKeyFollowOverride[0]=true;
        if(variant==11)q.classicKeyFollowOverride[1]=true;
        if(variant==12)q.classicWaveBlends[0]=.5;
        check(render(*t,q,0,256)==render(*t,q,1,256),"unsupported source/mode/control is an exact audio null");
    }
    if(wavePath) {
        auto waves=std::make_unique<ti2::WaveLibrary>();std::ifstream input(wavePath);
        check(ti2::loadWaveLibrary(input,*waves)&&waves->has(1),"actual decoded waves load");
        for(unsigned mode:{0u,5u,7u}) {
            auto q=p;q.oscillator1=Waveform::wavetable;q.ti2WavePhase=true;
            q.wavetableIds[0]=1;q.ti2GrainMode[0]=uint8_t(mode);
            check(render(*t,q,0,256,69,waves.get())==render(*t,q,1,256,69,waves.get()),
                  "wavetable/grain/formant fallthrough preserves exact audio");
        }
    }
    auto e=std::make_unique<Engine>();
    check(e->setTI2OscillatorTables(*t)&&e->setTI2ClassicKeyfollow(true),"cycle lifecycle resources");
    check(!e->setTI2ClassicCyclePitch(true),"cycle enable requires base profile");
    check(e->setTI2ClassicPitch(true)&&e->setTI2ClassicCyclePitch(true),"ordered cycle enable");
    check(!e->setTI2ClassicPitch(false)&&!e->setTI2ClassicKeyfollow(false),"cycle profile retains prerequisites");
    auto bad=*t;bad.hasRawPitch=false;check(!e->setTI2OscillatorTables(bad),"enabled profile rejects raw resource removal");
    check(e->setPatch(p),"lifecycle endpoint binds");e->noteOn(69,100);
    check(!e->setTI2ClassicCyclePitch(false)&&e->setTI2ClassicCyclePitch(true),"active change rejected; idempotent setting accepted");
    e->panic();check(e->setTI2ClassicCyclePitch(false)&&e->setTI2ClassicPitch(false)&&e->setTI2ClassicKeyfollow(false),
                     "stopped profile clears in dependency order");
}
}
int main(int argc,char** argv) {
    check(argc>=1&&argc<=3,"optional actual oscillator tables and decoded waves");
    auto e=std::make_unique<virion::Engine>();
    check(e->setTI2ClassicCyclePitch(false)&&!e->setTI2ClassicCyclePitch(true),"cycle API requires explicit resources/profiles");
    if(argc>=2)actualResources(argv[1],argc==3?argv[2]:nullptr);
    std::cout<<"PASS: default-OFF SOURCE1 cycle profile"<<(argc>=2?" audio/scope/partition/allocation/lifecycle":" prerequisites")<<'\n';
}
