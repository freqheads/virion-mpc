// Portable public-API regression proposal. Optional argv[1] supplies private
// EffectPresets; --diagnostic retains failing baseline observations without
// returning failure, for the shared two-implementation diagnostic harness.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include "virion/effects.hpp"
namespace {
using namespace virion;
unsigned failures=0,cases=0;
bool fixture(double rate,bool resources,unsigned initialMode,bool edits,const ti2::EffectPresets& presets){
    auto effect=std::make_unique<ExtendedEffects>();effect->prepare(rate);if(resources)effect->setPresets(presets);
    EffectsSettings s;s.expanded=true;s.delayType=0;s.delayMode=std::uint8_t(initialMode);s.delayFeedback=.95;s.delayMix=1;s.delaySeconds=.05;s.delayColor=0;s.delayModDepthMs=0;
    s.chorusType=0;s.chorusMix=0;s.phaserMix=0;s.reverbMode=0;s.reverbMix=0;s.atomizerMode=0;s.filterBankType=0;s.characterAmount=0;s.distortionType=0;
    effect->setSettings(s,120);
    const auto frames=std::uint64_t(rate*(edits?13.3:12.05));double peak=0,earlyTail=0,lastTail=0;bool finite=true,resetNull=true;
    for(std::uint64_t n=0;n<frames;++n){
        if(edits){bool changed=true;
            if(n==std::uint64_t(rate*.17))s.delayMode=7;
            else if(n==std::uint64_t(rate*.23))s.delayFeedback=.35;
            else if(n==std::uint64_t(rate*.37))s.delayMode=22;
            else if(n==std::uint64_t(rate*.39))s.delayFeedback=.95;
            else if(n==std::uint64_t(rate*.47))s.delayMode=0;
            else if(n==std::uint64_t(rate*.53))s.delayMode=22;
            else if(n==std::uint64_t(rate*.61))effect->reset();
            else changed=false;
            if(changed)effect->setSettings(s,120);
        }
        const bool driving=n<std::uint64_t(rate*.05)||(edits&&n>=std::uint64_t(rate*.62)&&n<std::uint64_t(rate*.67));
        const double input=driving?.0001:0;const auto y=effect->process({input,input});
        finite=finite&&std::isfinite(y.left)&&std::isfinite(y.right);const double a=std::max(std::abs(y.left),std::abs(y.right));peak=std::max(peak,a);
        if(n>std::uint64_t(rate*(edits?.67:.05))&&n<std::uint64_t(rate*(edits?1.67:1.05)))earlyTail=std::max(earlyTail,a);
        if(n>=frames-std::uint64_t(rate))lastTail=std::max(lastTail,a);
        if(edits&&n==std::uint64_t(rate*.61))resetNull=y.left==0&&y.right==0;
    }
    // A tiny, finite pulse must not latch the processor at its output clamp.
    // Require genuine decay over fixed, authored windows; do not fit windows.
    const bool ok=finite&&peak<.01&&earlyTail>0&&lastTail<1e-6&&lastTail<earlyTail*.001&&resetNull;
    ++cases;if(!ok)++failures;
    std::ostringstream row;row<<std::setprecision(17)<<"{\"rate\":"<<rate<<",\"resources\":"<<(resources?"true":"false")<<",\"mode\":"<<initialMode<<",\"edits\":"<<(edits?"true":"false")<<",\"peak\":"<<peak<<",\"early_tail\":"<<earlyTail<<",\"last_tail\":"<<lastTail<<",\"reset_null\":"<<(resetNull?"true":"false")<<",\"pass\":"<<(ok?"true":"false")<<"}\n";std::cout<<row.str();
    return ok;
}
// Main also exposes this delay through the legacy module bridge. Its external
// history must receive the same stable feedback, rather than the unused rings
// owned by ExtendedEffects' complete chain.
void legacyFixture(double rate,bool resources,const ti2::EffectPresets& presets){
    auto effect=std::make_unique<Effects>();effect->prepare(rate);
    if(resources)effect->setPresets(presets);
    effect->setTILegacyModules(Effects::tiLegacyModuleForMatrixDestination(70));
    EffectsSettings s;s.expanded=false;s.chorusMix=s.reverbMix=s.distortionMix=0;
    s.delayType=0;s.delayMode=22;s.delayFeedback=.95;s.delayMix=1;
    s.delaySeconds=.05;s.delayColor=0;s.delayModDepthMs=0;
    effect->setSettings(s,120,true);
    const auto frames=std::uint64_t(rate*12.05);double peak=0,earlyTail=0,lastTail=0;
    bool finite=true;
    for(std::uint64_t n=0;n<frames;++n){
        const double input=n<std::uint64_t(rate*.05)?.0001:0;
        const auto y=effect->process({input,input});
        finite=finite&&std::isfinite(y.left)&&std::isfinite(y.right);
        const double a=std::max(std::abs(y.left),std::abs(y.right));peak=std::max(peak,a);
        if(n>std::uint64_t(rate*.05)&&n<std::uint64_t(rate*1.05))earlyTail=std::max(earlyTail,a);
        if(n>=frames-std::uint64_t(rate))lastTail=std::max(lastTail,a);
    }
    effect->reset();const auto reset=effect->process({0,0});
    const bool ok=finite&&peak<.01&&earlyTail>0&&lastTail<1e-6&&lastTail<earlyTail*.001&&reset.left==0&&reset.right==0;
    ++cases;if(!ok)++failures;
    std::cout<<std::setprecision(17)<<"{\"legacy_bridge\":true,\"rate\":"<<rate<<",\"resources\":"<<(resources?"true":"false")<<",\"peak\":"<<peak<<",\"early_tail\":"<<earlyTail<<",\"last_tail\":"<<lastTail<<",\"pass\":"<<(ok?"true":"false")<<"}\n";
}
}
int main(int argc,char** argv){
    bool diagnostic=false,haveResource=false;ti2::EffectPresets presets;
    for(int i=1;i<argc;++i){if(std::string(argv[i])=="--diagnostic"){diagnostic=true;continue;}std::ifstream input(argv[i]);std::string error;if(!ti2::loadEffectPresets(input,presets,&error)){std::cerr<<error<<'\n';return 2;}haveResource=true;}
    for(double rate:{44100.,48000.})for(bool resource:{false,true}){if(resource&&!haveResource)continue;
        for(unsigned mode:{7u,10u,14u,22u})fixture(rate,resource,mode,false,presets);
        fixture(rate,resource,22,true,presets);
        legacyFixture(rate,resource,presets);
    }
    std::cerr<<"cases="<<cases<<" failures="<<failures<<'\n';return diagnostic?0:(failures?1:0);
}
