#include "virion/engine.hpp"
#include "../desktop/DesktopContent.hpp"
#include "ti2_distortion_common_fixture.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
namespace c=virion::ti2::distortion_classic_word;
static virion::EffectsSettings settings(unsigned selector) {
    virion::EffectsSettings fx;fx.distortionType=std::uint8_t(selector);fx.drive=14.;fx.distortionMix=.6;
    fx.characterEnabled=false;return fx;
}
static void controls(const c::CommonTables& tables) {
    c::CommonRuntime runtime;runtime.prepare(48000);assert(runtime.setTables(&tables));
    for(unsigned raw=0;raw<128;++raw) {
        auto fx=settings(15);fx.drive=1.+19.*raw/127.;fx.distortionMix=raw/127.;
        fx.distortionTreble=raw/127.;fx.distortionHighCutHz=20.*std::pow(1000.,raw/127.);
        runtime.setBase(fx,false);const auto v=runtime.visit();
        assert(v.commonDrive==int(raw*65536)&&v.treble==int(raw*65536)&&v.highcut==int(raw*65536));
        assert(v.mix==(raw==127?0x7fffff:int(raw*65536)));
        for(double offset:std::array<double,5>{{-1.,-.125,0.,.375,1.}}) {
            std::array<double,128> matrix{};matrix[95]=matrix[127]=offset;runtime.setMatrix(matrix);
            const auto q=std::clamp(std::llround(raw*65536.+8388608.*offset),0LL,0x7fffffLL);
            const auto modulated=runtime.visit();assert(modulated.commonDrive==q);
            assert(modulated.mix==std::min(0x7fffffLL,q<0x7e0000?q:2*q-0x7e0000));
        }
        runtime.setMatrix({});
    }
}
static void processors(const c::CommonTables& tables) {
    std::mt19937 random(121748);c::Resources unused;
    for(unsigned selector=12;selector<=17;++selector) {
        c::CommonRuntime runtime;runtime.prepare(48000);assert(runtime.setTables(&tables));
        c::Graph reference;assert(reference.construct(selector));
        auto fx=settings(selector);runtime.setBase(fx,false);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned vector=0;vector<256;++vector) {
            std::array<std::array<int,64>,2> input{};
            for(auto& row:input)for(auto& word:row)word=int(random()&0xffffff)-8388608;
            auto expected=input;assert(reference.processOriginal(unused,tables.controls,runtime.visit(),expected,&tables.transfer));
            for(unsigned i=0;i<64;++i) {
                if(i==17) {
                    const auto raw=unsigned(random()%128);fx.drive=1.+19.*raw/127.;fx.distortionMix=(vector%7?raw:0)/127.;
                    fx.distortionTreble=(vector%11?raw:0)/127.;fx.distortionHighCutHz=20.*std::pow(1000.,(vector%13?raw:0)/127.);
                    runtime.setBase(fx,false);
                    std::array<double,128> offsets{};offsets[95]=vector%5?.125:-.25;offsets[127]=vector%3?-.125:.25;runtime.setMatrix(offsets);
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
        auto bad=tables;bad.transfer.foldingKnown[0]=0;bad.transfer.folding[0]=0;
        assert(!runtime.setTables(&bad));
        const auto a=runtime.process({.125,-.25}),b=copy.process({.125,-.25});
        assert(a&&b&&a->left==b->left&&a->right==b->right);
    }
}
static void effects(const c::CommonTables& tables) {
    for(bool imported:{false,true})for(bool expanded:{false,true})for(unsigned selector=12;selector<=17;++selector) {
        auto actual=std::make_unique<virion::Effects>();actual->prepare(48000);assert(actual->setTI2CommonDistortionTables(&tables));
        c::CommonRuntime reference;reference.prepare(48000);assert(reference.setTables(&tables));
        auto fx=settings(selector);fx.expanded=expanded;fx.distortionTreble=.25;fx.distortionHighCutHz=4000.;
        actual->setSettings(fx,120,false,imported);reference.setBase(fx,false);
        assert(actual->supportsTI2CommonDistortion(fx)&&actual->distortionBeforePatchVolume(false,false));
        unsigned highpasses=0;
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<1024;++i) {
            const virion::Stereo input{(int(i%137)-68)/128.,(int(i%79)-39)/64.};
            const auto expected=reference.process(input);assert(expected);
            const auto output=actual->process(input,[&](virion::Stereo signal){++highpasses;return virion::Stereo{signal.left*.5,signal.right*.25};});
            assert(output.left==expected->left*.5&&output.right==expected->right*.25);
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&highpasses==1024);
    }
}
static void portableAdmission() {
    virion::ExtendedEffects portable;portable.prepare(48000);
    const virion::Stereo input{.125,-.25};
    for(unsigned selector=12;selector<=17;++selector)for(double mix:{0.,.6,1.}) {
        auto fx=settings(selector);fx.distortionMix=mix;portable.setSettings(fx,120);
        assert(!portable.processDistortion(input));
        const auto nativeOwned=portable.processDistortion(input,false);
        assert(nativeOwned&&nativeOwned->left==input.left&&nativeOwned->right==input.right);
        fx.distortionEnabled=false;portable.setSettings(fx,120);
        const auto bypass=portable.processDistortion(input);
        assert(bypass&&bypass->left==input.left&&bypass->right==input.right);
    }
    auto fx=settings(1);portable.setSettings(fx,120);
    assert(!portable.processDistortion(input));
    fx=settings(4);portable.setSettings(fx,120);
    const auto supported=portable.processDistortion(input);
    assert(supported&&supported->left!=input.left&&supported->right!=input.right);
}
static void engine(const c::CommonTables& tables) {
    auto engine=std::make_unique<virion::Engine>(48000);virion::Patch patch;
    patch.tiModulation.enabled=true;patch.effects=settings(14);
    const auto stable=engine->patch();assert(!engine->setPatch(patch)&&virion::samePatch(stable,engine->patch()));
    assert(engine->setTI2CommonDistortionTables(&tables)&&engine->supportsTI2CommonDistortion(patch)&&engine->setPatch(patch));
    assert(!engine->setTI2CommonDistortionTables(nullptr));
    assert(!engine->setTI2EffectResearchModels(true)&&!engine->ti2EffectResearchModels());
    bool rejectedRate=false;try{engine->prepare(44100);}catch(const std::invalid_argument&){rejectedRate=true;}
    assert(rejectedRate&&engine->sampleRate()==48000.&&virion::samePatch(engine->patch(),patch));
    auto bank=engine->prepareVoiceBank(48000,true,false,false);assert(bank&&bank->setPatch(patch));
    std::array<float,257> l{},r{};engine->noteOn(60,100);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    engine->render(l.data(),r.data(),l.size());
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
    assert(!engine->setTI2CommonDistortionTables(&tables));engine->panic();
    auto unavailable=std::make_unique<virion::Engine>(44100);assert(unavailable->setTI2CommonDistortionTables(&tables));
    assert(!unavailable->supportsTI2CommonDistortion(patch)&&!unavailable->setPatch(patch));
}
static void desktop(const char* folder) {
    virion::desktop::Content content(folder);assert(content.needs48k());
    auto engine=std::make_unique<virion::Engine>(48000);content.prepare(*engine,48000);
    for(unsigned selector=12;selector<=17;++selector) {
        virion::Patch patch;patch.tiModulation.enabled=true;patch.effects=settings(selector);
        assert(engine->supportsTI2CommonDistortion(patch)&&engine->setPatch(patch));
    }
    bool rejected=false;try{content.prepare(*engine,44100);}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected);
}
int main(int argc,char** argv) {
    assert(argc>=1&&argc<=3);auto tables=distortion_native_fixture::commonTables();
    if(argc>=2) {
        std::ifstream file(argv[1],std::ios::binary);const auto parsed=c::loadCommonTables(file);assert(parsed);tables=*parsed;
        std::ifstream again(argv[1],std::ios::binary);const std::string bytes{std::istreambuf_iterator<char>(again),{}};
        assert(c::CommonTables::parse(reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()));
        assert(!c::CommonTables::parse(reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()-1));
        std::istringstream trailing(bytes+"x");assert(!c::loadCommonTables(trailing));
        auto damaged=bytes;damaged[4]=2;
        assert(!c::CommonTables::parse(reinterpret_cast<const std::uint8_t*>(damaged.data()),damaged.size()));
    }
    assert(tables.valid());distortion_native_fixture::nativeBypass<c::CommonRuntime>(tables);
    controls(tables);processors(tables);effects(tables);portableAdmission();engine(tables);
    if(argc==3)desktop(argv[2]);
    std::cout<<"PASS common distortion native playback: exact control carriers, matrix endpoints, 1536 retained vectors, ordinary/expanded before-HP composition, Engine guards/bank resources and no processing allocations; "
             <<(argc==1?"synthetic contract resources":"explicit original resources")<<'\n';
}
