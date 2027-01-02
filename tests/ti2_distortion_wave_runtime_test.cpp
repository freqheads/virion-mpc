#include "virion/engine.hpp"
#include "../desktop/DesktopContent.hpp"
#include "ti2_distortion_wave_fixture.hpp"
#include "ti2_distortion_native_fixture.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
namespace r=virion::ti2::distortion_classic_word;
namespace c=virion::ti2::distortion_classic_word;
static virion::EffectsSettings settings(unsigned selector) {
    virion::EffectsSettings settings;settings.distortionType=std::uint8_t(selector);
    settings.drive=14.;settings.distortionMix=.6;settings.ti2DistortionQualityValid=true;
    settings.ti2DistortionQualityRaw=64;settings.characterEnabled=false;return settings;
}
static void controls(const r::WaveShaperTables& tables) {
    r::WaveShaperRuntime runtime;runtime.prepare(48000);assert(runtime.setTables(&tables));
    for(unsigned raw=0;raw<128;++raw) {
        auto fx=settings(6);fx.drive=1.+19.*raw/127.;fx.distortionMix=raw/127.;
        fx.ti2DistortionQualityRaw=std::uint8_t(raw);fx.distortionTreble=raw/127.;
        fx.distortionHighCutHz=20.*std::pow(1000.,raw/127.);runtime.setBase(fx,false);
        const auto visit=runtime.visit();const auto expanded=raw==127?0x7fffff:int(raw*65536);
        assert(visit.commonDrive==int(raw*65536)&&visit.mix==expanded&&visit.legacy.y34==0x400000+int(raw*32768)&&visit.legacy.x34==0x200000&&visit.treble==int(raw*65536)&&visit.highcut==int(raw*65536));
        for(double offset:{-1.,-.125,0.,.375,1.}) {
            std::array<double,128> matrix{};matrix[95]=matrix[127]=offset;runtime.setMatrix(matrix);
            const auto coordinate=std::clamp(std::llround(raw*65536.+8388608.*offset),0LL,0x7fffffLL);
            const auto changed=runtime.visit();assert(changed.commonDrive==coordinate&&changed.legacy.y34==0x400000+coordinate/2);
            assert(changed.mix==std::min(0x7fffffLL,coordinate<0x7e0000?coordinate:2*coordinate-0x7e0000));
        }
        runtime.setMatrix({});
    }

}
static void processors(const r::WaveShaperTables& tables) {
    std::mt19937 random(881111);
    for(unsigned selector:{6u}) {
        r::WaveShaperRuntime runtime;runtime.prepare(48000);assert(runtime.setTables(&tables));
        r::Graph reference;assert(reference.construct(selector));auto fx=settings(selector);runtime.setBase(fx,false);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned vector=0;vector<256;++vector) {
            std::array<std::array<int,64>,2> input{};
            for(auto& row:input)for(auto& sample:row)sample=int(random()&0xffffff)-8388608;
            auto expected=input;assert(reference.processOriginal(tables.primary,tables.controls,runtime.visit(),expected,&tables.transfer));
            for(unsigned i=0;i<64;++i) {
                if(i==17) {
                    const auto raw=unsigned(random()%128);fx.drive=1.+19.*raw/127.;
                    fx.distortionMix=(vector%7?raw:0)/127.;fx.ti2DistortionQualityRaw=std::uint8_t(random()%128);
                    fx.distortionTreble=raw/127.;fx.distortionHighCutHz=20.*std::pow(1000.,raw/127.);
                    runtime.setBase(fx,false);std::array<double,128> matrix{};
                    matrix[95]=vector%5?.125:-.25;matrix[127]=vector%3?-.125:.25;runtime.setMatrix(matrix);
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
        auto invalid=tables;invalid.unity=0;assert(!runtime.setTables(&invalid));
        const auto a=runtime.process({.125,-.25}),b=copy.process({.125,-.25});
        assert(a&&b&&a->left==b->left&&a->right==b->right);
    }
}
static void effects(const r::WaveShaperTables& tables,const r::PrimaryTables& primary,const virion::ti2::FilterTables& atlas) {
    for(bool imported:{false,true})for(bool expanded:{false,true})for(bool firstAtlas:{false,true}) {
        auto actual=std::make_unique<virion::Effects>();actual->prepare(48000);
        if(firstAtlas)assert(actual->setTI2WaveShaperTables(atlas));
        assert(actual->setTI2PrimaryDistortionTables(&primary));
        if(!firstAtlas)assert(actual->setTI2WaveShaperTables(atlas));
        r::WaveShaperRuntime reference;reference.prepare(48000);assert(reference.setTables(&tables));
        auto fx=settings(6);fx.expanded=expanded;actual->setSettings(fx,120,false,imported);reference.setBase(fx,false);
        assert(actual->supportsTI2WaveShaperDistortion(fx)&&actual->distortionBeforePatchVolume(false,false));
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
    for(double mix:{0.,.6,1.}) {
        auto fx=settings(6);fx.distortionMix=mix;portable.setSettings(fx,120);assert(!portable.processDistortion({.125,-.25}));
        const auto owned=portable.processDistortion({.125,-.25},false);assert(owned&&owned->left==.125&&owned->right==-.25);
        legacy.configure(6,20.,true,0,0,127);assert(!legacy.enabled());
    }
}
static void engine(const r::PrimaryTables& primary,const virion::ti2::FilterTables& atlas) {
    auto engine=std::make_unique<virion::Engine>(48000);virion::Patch patch;patch.effects=settings(6);
    const auto stable=engine->patch();assert(!engine->setPatch(patch)&&virion::samePatch(stable,engine->patch()));
    assert(engine->setTI2PrimaryDistortionTables(&primary)&&!engine->supportsTI2WaveShaperDistortion(patch)&&!engine->setPatch(patch));
    assert(engine->setTI2FilterTables(atlas)&&engine->supportsTI2WaveShaperDistortion(patch)&&engine->setPatch(patch));
    assert(!engine->setTI2PrimaryDistortionTables(nullptr));
    auto absent=atlas;absent.hasParallelShaper=false;assert(!engine->setTI2FilterTables(absent));
    auto damaged=atlas;damaged.shaperCurve[0]=0x800000;assert(!engine->setTI2FilterTables(damaged)&&engine->supportsTI2WaveShaperDistortion(patch));
    assert(!engine->setTI2EffectResearchModels(true)&&!engine->ti2EffectResearchModels());
    bool rejected=false;try{engine->prepare(44100);}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected&&engine->sampleRate()==48000.&&virion::samePatch(engine->patch(),patch));
    auto bank=engine->prepareVoiceBank(48000,true,false,false);assert(bank&&bank->setPatch(patch));
    std::array<float,257> left{},right{};engine->noteOn(60,100);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;engine->render(left.data(),right.data(),left.size());
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
    assert(!engine->setTI2PrimaryDistortionTables(&primary));engine->panic();
}
static void desktop(const char* folder) {
    virion::desktop::Content content(folder);assert(content.needs48k());
    auto engine=std::make_unique<virion::Engine>(48000);content.prepare(*engine,48000);
    virion::Patch patch;patch.effects=settings(6);assert(engine->supportsTI2WaveShaperDistortion(patch)&&engine->setPatch(patch));
}
int main(int argc,char** argv) {
    assert(argc==1||argc==3||argc==4);auto primary=distortion_native_fixture::primaryTables();auto atlas=distortion_native_fixture::waveEngineAtlas();
    if(argc>=3) {
        std::ifstream input(argv[1],std::ios::binary);const auto p=r::loadPrimaryTables(input);assert(p);primary=*p;
        std::ifstream file(argv[2]);assert(virion::ti2::loadFilterTables(file,atlas));
    }
    const auto bound=r::WaveShaperTables::bind(primary,atlas);assert(bound);const auto tables=*bound;
    distortion_native_fixture::nativeBypass<r::WaveShaperRuntime>(tables);
    controls(tables);processors(tables);effects(tables,primary,atlas);engine(primary,atlas);
    r::WaveShaperRuntime runtime;runtime.prepare(48000);assert(runtime.setTables(&tables));auto fx=settings(6);runtime.setBase(fx,false);
    assert(runtime.supports(fx,false)&&!runtime.supports(fx,true));runtime.prepare(44100);assert(!runtime.supports(fx,false));
    if(argc==4)desktop(argv[3]);
    std::cout<<"PASS Wave Shaper runtime6: all128 controls/matrix endpoints,256 retained vectors, mid-vector edits, Effects/Engine/Desktop,copy/admission and zero processing allocations; "
             <<(argc==1?"synthetic contract resources":"existing decoded original resource owners")<<'\n';
}
