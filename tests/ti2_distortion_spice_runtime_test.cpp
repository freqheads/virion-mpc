#include "virion/engine.hpp"
#include "../desktop/DesktopContent.hpp"
#include "ti2_distortion_spice_fixture.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
namespace s=virion::ti2::distortion_spice_word;
static virion::EffectsSettings settings(unsigned selector) {
    virion::EffectsSettings fx;fx.distortionType=std::uint8_t(selector);fx.drive=14.;fx.distortionMix=.6;
    fx.distortionTone=0.;fx.distortionHighCutHz=4000.;fx.characterEnabled=false;return fx;
}
static void controls(const s::Tables& tables) {
    s::Runtime runtime;runtime.prepare(48000);assert(runtime.setTables(&tables));
    for(unsigned raw=0;raw<128;++raw) {
        auto fx=settings(20);fx.drive=1.+19.*raw/127.;fx.distortionMix=raw/127.;
        fx.distortionTone=(double(raw)-64.)/64.;fx.distortionHighCutHz=20.*std::pow(1000.,raw/127.);
        runtime.setBase(fx,false);const auto visit=runtime.visit();
        assert(visit.source.drive==int(raw*65536)&&visit.source.tone==int(raw*65536)&&visit.highcut==int(raw*65536));
        assert(visit.mix==(raw==127?0x7fffff:int(raw*65536)));
        for(double offset:{-1.,-.125,0.,.375,1.}) {
            std::array<double,128> matrix{};matrix[95]=matrix[127]=offset;runtime.setMatrix(matrix);
            const auto coordinate=std::clamp(std::llround(raw*65536.+8388608.*offset),0LL,0x7fffffLL);
            const auto changed=runtime.visit();assert(changed.source.drive==coordinate&&changed.source.tone==int(raw*65536));
            assert(changed.mix==std::min(0x7fffffLL,coordinate<0x7e0000?coordinate:2*coordinate-0x7e0000));
        }
        runtime.setMatrix({});
    }
}
static void processors(const s::Tables& tables) {
    std::mt19937 random(202526);
    for(unsigned selector=20;selector<=25;++selector) {
        s::Runtime runtime;runtime.prepare(48000);assert(runtime.setTables(&tables));
        s::Graph reference;assert(reference.construct(selector));auto fx=settings(selector);runtime.setBase(fx,false);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned vector=0;vector<256;++vector) {
            s::Audio input{};for(auto& row:input)for(auto& word:row)word=int(random()&0xffffff)-8388608;
            auto expected=input;assert(reference.processOriginal(tables.transfer,tables.controls,runtime.visit(),expected));
            for(unsigned i=0;i<64;++i) {
                if(i==17) {
                    const auto raw=unsigned(random()%128);fx.drive=1.+19.*raw/127.;fx.distortionMix=(vector%7?raw:0)/127.;
                    fx.distortionTone=(double(random()%128)-64.)/64.;fx.distortionHighCutHz=20.*std::pow(1000.,(vector%11?raw:0)/127.);
                    runtime.setBase(fx,false);std::array<double,128> matrix{};matrix[95]=vector%5?.125:-.25;matrix[127]=vector%3?-.125:.25;runtime.setMatrix(matrix);
                }
                const auto actual=runtime.process({input[0][i]/8388608.,input[1][i]/8388608.});
                assert(actual&&actual->left==expected[0][i]/8388608.&&actual->right==expected[1][i]/8388608.);
            }
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
        auto copy=runtime;
        for(unsigned i=0;i<193;++i) {
            const auto a=runtime.process({.125,-.25}),b=copy.process({.125,-.25});
            assert(a&&b&&a->left==b->left&&a->right==b->right);
        }
        auto invalid=tables;invalid.transfer.known[0]=0;invalid.transfer.words[0]=0;
        assert(!runtime.setTables(&invalid));
        const auto a=runtime.process({.125,-.25}),b=copy.process({.125,-.25});
        assert(a&&b&&a->left==b->left&&a->right==b->right);
    }
}
static void lifecycle(const s::Tables& tables) {
    s::Runtime actual,old,next;for(auto* runtime:{&actual,&old,&next}) {
        runtime->prepare(48000);assert(runtime->setTables(&tables));
    }
    auto fx=settings(20);actual.setBase(fx,false);old.setBase(fx,false);
    fx.distortionType=25;next.setBase(fx,false);
    for(unsigned i=0;i<193;++i) {
        if(i==17)actual.setBase(fx,false);
        const virion::Stereo input{(int(i%31)-15)/32.,(int(i%23)-11)/16.};
        const auto a=actual.process(input),b=i<64?old.process(input):next.process(input);
        assert(a&&b&&a->left==b->left&&a->right==b->right);
    }
    actual.reset();next.reset();const auto a=actual.process({.125,-.25}),b=next.process({.125,-.25});
    assert(a&&b&&a->left==b->left&&a->right==b->right);
    fx.distortionEnabled=false;actual.setBase(fx,false);assert(!actual.started()&&!actual.selected());
    fx.distortionEnabled=true;actual.setBase(fx,false);actual.prepare(44100);
    assert(!actual.supports(fx,false)&&!actual.process({.125,-.25}));
    actual.prepare(48000);actual.setBase(fx,true);assert(!actual.supports(fx,true)&&!actual.process({.125,-.25}));
    actual.setBase(fx,false);assert(actual.setTables(nullptr)&&!actual.supports(fx,false)&&!actual.process({.125,-.25}));
}
static void effects(const s::Tables& tables) {
    for(bool imported:{false,true})for(bool expanded:{false,true})for(unsigned selector=20;selector<=25;++selector) {
        auto actual=std::make_unique<virion::Effects>();actual->prepare(48000);assert(actual->setTI2SpiceDistortionTables(&tables));
        s::Runtime reference;reference.prepare(48000);assert(reference.setTables(&tables));
        auto fx=settings(selector);fx.expanded=expanded;actual->setSettings(fx,120,false,imported);reference.setBase(fx,false);
        assert(actual->supportsTI2SpiceDistortion(fx)&&actual->distortionBeforePatchVolume(false,false));
        unsigned highpasses=0;allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<1024;++i) {
            const virion::Stereo input{(int(i%137)-68)/128.,(int(i%79)-39)/64.};
            const auto expected=reference.process(input);assert(expected);
            const auto output=actual->process(input,[&](virion::Stereo signal){++highpasses;return virion::Stereo{signal.left*.5,signal.right*.25};});
            assert(output.left==expected->left*.5&&output.right==expected->right*.25);
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&highpasses==1024);
    }
    virion::ExtendedEffects portable;portable.prepare(48000);virion::ti2::LegacyDistortion legacy;legacy.prepare(48000);
    for(unsigned selector=20;selector<=25;++selector)for(double mix:{0.,.6,1.}) {
        auto fx=settings(selector);fx.distortionMix=mix;portable.setSettings(fx,120);
        assert(!portable.processDistortion({.125,-.25}));
        const auto owned=portable.processDistortion({.125,-.25},false);
        assert(owned&&owned->left==.125&&owned->right==-.25);
        fx.distortionEnabled=false;portable.setSettings(fx,120);assert(portable.processDistortion({.125,-.25}));
        legacy.configure(selector,20.,true,0,0,127);assert(!legacy.enabled());
    }
}
static void engine(const s::Tables& tables) {
    auto engine=std::make_unique<virion::Engine>(48000);virion::Patch patch;patch.effects=settings(20);
    const auto stable=engine->patch();assert(!engine->setPatch(patch)&&virion::samePatch(stable,engine->patch()));
    assert(engine->setTI2SpiceDistortionTables(&tables)&&engine->supportsTI2SpiceDistortion(patch)&&engine->setPatch(patch));
    assert(!engine->setTI2SpiceDistortionTables(nullptr));
    assert(!engine->setTI2EffectResearchModels(true)&&!engine->ti2EffectResearchModels());
    bool rejected=false;try{engine->prepare(44100);}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected&&engine->sampleRate()==48000.&&virion::samePatch(engine->patch(),patch));
    auto bank=engine->prepareVoiceBank(48000,true,false,false);assert(bank&&bank->setPatch(patch));
    std::array<float,257> left{},right{};engine->noteOn(60,100);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;engine->render(left.data(),right.data(),left.size());
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
    assert(!engine->setTI2SpiceDistortionTables(&tables));engine->panic();
    auto unavailable=std::make_unique<virion::Engine>(44100);assert(unavailable->setTI2SpiceDistortionTables(&tables));
    assert(!unavailable->supportsTI2SpiceDistortion(patch)&&!unavailable->setPatch(patch));
}
static void desktop(const char* folder) {
    virion::desktop::Content content(folder);assert(content.needs48k());
    auto engine=std::make_unique<virion::Engine>(48000);content.prepare(*engine,48000);
    for(unsigned selector=20;selector<=25;++selector) {
        virion::Patch patch;patch.effects=settings(selector);
        assert(engine->supportsTI2SpiceDistortion(patch)&&engine->setPatch(patch));
    }
}
int main(int argc,char** argv) {
    assert(argc>=1&&argc<=3);auto tables=distortion_native_fixture::spiceTables();
    if(argc>=2) {
        std::ifstream input(argv[1],std::ios::binary);const auto parsed=s::loadTables(input);assert(parsed);tables=*parsed;
        std::ifstream again(argv[1],std::ios::binary);const std::string bytes{std::istreambuf_iterator<char>(again),{}};
        assert(!s::Tables::parse(reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()-1));
        std::istringstream trailing(bytes+"x");assert(!s::loadTables(trailing));
        auto damaged=bytes;damaged[4]=2;
        assert(!s::Tables::parse(reinterpret_cast<const std::uint8_t*>(damaged.data()),damaged.size()));
    }
    assert(tables.valid());distortion_native_fixture::nativeBypass<s::Runtime>(tables);
    controls(tables);processors(tables);lifecycle(tables);effects(tables);engine(tables);
    if(argc==3)desktop(argv[2]);
    std::cout<<"PASS spice runtime20..25: exact Drive/Mix/Tone/HighCut carriers, matrix endpoints,1536 retained vectors, mid-vector controls/selector, Effects ordering, Engine guards/bank, reset/copy/admission and zero allocations; "
             <<(argc==1?"synthetic contract resources":"explicit original resources")<<'\n';
}
