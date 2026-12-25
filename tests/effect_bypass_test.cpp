#define VIRION_EFFECTS_TEST_COUNTERS 1
#include "virion/effects.hpp"
#include "virion/preset_io.hpp"
#include "virion/patch_equal.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {
using namespace virion;
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
EffectsSettings dry(bool expanded){
    EffectsSettings s;s.expanded=expanded;
    s.chorusMix=s.delayMix=s.reverbMix=s.distortionMix=s.phaserMix=0;
    s.characterAmount=0;s.filterBankType=0;s.atomizerMode=0;
    return s;
}
struct Case {EffectModule module;bool EffectsSettings::*enabled;double EffectsSettings::*amount;};
constexpr Case cases[]{
    {EffectModule::character,&EffectsSettings::characterEnabled,&EffectsSettings::characterAmount},
    {EffectModule::equalizer,&EffectsSettings::eqEnabled,&EffectsSettings::eqMidGainDb},
    {EffectModule::distortion,&EffectsSettings::distortionEnabled,&EffectsSettings::distortionMix},
    {EffectModule::filterBank,&EffectsSettings::filterBankEnabled,&EffectsSettings::filterBankMix},
    {EffectModule::chorus,&EffectsSettings::chorusEnabled,&EffectsSettings::chorusMix},
    {EffectModule::phaser,&EffectsSettings::phaserEnabled,&EffectsSettings::phaserMix},
    {EffectModule::delay,&EffectsSettings::delayEnabled,&EffectsSettings::delayMix},
    {EffectModule::reverb,&EffectsSettings::reverbEnabled,&EffectsSettings::reverbMix},
    {EffectModule::atomizer,&EffectsSettings::atomizerEnabled,&EffectsSettings::atomizerMix}
};
EffectsSettings enabled(const Case& c,bool expanded){
    auto s=dry(expanded);s.*c.amount=.7;
    if(c.module==EffectModule::equalizer)s.eqMidGainDb=9;
    if(c.module==EffectModule::filterBank)s.filterBankType=4;
    if(c.module==EffectModule::atomizer){s.atomizerMode=1;s.atomizerBeats=.03125;}
    s.delaySeconds=.005;s.delayFeedback=.8;s.chorusFeedback=.7;s.reverbSize=.8;
    return s;
}
void process(Effects& fx,unsigned frames,Stereo input){for(unsigned i=0;i<frames;++i)fx.process(input);}
void sleepContracts(){
    for(bool expanded:{false,true})for(const auto& c:cases){
        Effects fx;fx.prepare(48000);fx.setTILegacyModules(~0u);
        if(!expanded && (c.module==EffectModule::character || c.module==EffectModule::atomizer))fx.setTI2ResearchModels(true);
        auto s=enabled(c,expanded);fx.setSettings(s,120,true);
        process(fx,4096,{.125,-.0625});
        const auto before=fx.wetWorkCounts();
        check(before[unsigned(c.module)]>0,"positive control enters the selected wet processor");
        s.*c.enabled=false;fx.setSettings(s,120,true);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<8192;++i){const auto y=fx.process({.125,-.0625});check(y.left==.125&&y.right==-.0625,"bypass is exactly dry with retained nonzero wet settings");}
        allocation_probe::trackAllocations=false;
        check(allocation_probe::allocations==0,"bypass transition and sleeping effects allocate nothing");
        check(fx.wetWorkCounts()==before,"bypass performs no wet work, including other sleeping effects");
        s.*c.enabled=true;fx.setSettings(s,120,true);
        for(unsigned i=0;i<8192;++i){const auto y=fx.process({0,0});check(y.left==0&&y.right==0,"re-enable never resurrects a bypassed wet tail");}
        check(fx.wetWorkCounts()[unsigned(c.module)]>before[unsigned(c.module)],"re-enable resumes wet processing");
        process(fx,4096,{.125,-.0625});s.*c.amount=0;fx.setSettings(s,120,true);
        const auto zero=fx.wetWorkCounts();
        for(unsigned i=0;i<8192;++i){const auto y=fx.process({.125,-.0625});check(y.left==.125&&y.right==-.0625,"zero mix or neutral EQ is exactly dry");}
        check(fx.wetWorkCounts()==zero,"zero wet input stops all wet work before history/filter/phase updates");
    }
}
void typeContracts(){
    for(bool expanded:{false,true}){
        auto s=dry(expanded);s.distortionMix=s.chorusMix=s.delayMix=s.reverbMix=1;
        s.distortionType=s.chorusType=s.delayMode=s.reverbMode=0;
        Effects fx;fx.prepare(48000);fx.setTILegacyModules(~0u);fx.setSettings(s,120,true,true);
        const auto before=fx.wetWorkCounts();
        for(unsigned i=0;i<8192;++i){const auto y=fx.process({.125,-.0625});check(y.left==.125&&y.right==-.0625,"each actual Off selector gates retained wet mix");}
        check(fx.wetWorkCounts()==before,"Off selectors skip wet work");
    }
    // Zero names have different meanings: Classic delay, Ambience reverb and
    // Analog Boost are active algorithms when their own enable/mix permits.
    for(bool expanded:{false,true})for(unsigned kind=0;kind<3;++kind){
        auto s=dry(expanded);
        if(kind==0){s.delayType=0;s.delayMode=1;s.delayMix=1;}
        if(kind==1){s.reverbType=0;s.reverbMode=1;s.reverbMix=1;}
        if(kind==2){s.characterType=0;s.characterAmount=1;}
        Effects fx;fx.prepare(48000);if(!expanded && kind==2)fx.setTI2ResearchModels(true);fx.setSettings(s,120,true);process(fx,4096,{.125,-.0625});
        const auto work=fx.wetWorkCounts();
        check(work[unsigned(kind==0?EffectModule::delay:kind==1?EffectModule::reverb:EffectModule::character)]>0,"algorithm zero is not a universal Off value");
    }
}
void smoothContracts(){
    Effects fx;fx.prepare(48000);auto s=dry(false);s.chorusMix=.7;fx.setSettings(s,120,true);
    process(fx,1000,{.125,-.0625});const auto before=fx.wetWorkCounts();
    s.chorusMix=0;fx.setSettings(s,120,false);fx.process({.125,-.0625});
    check(fx.wetWorkCounts()[unsigned(EffectModule::chorus)]>before[unsigned(EffectModule::chorus)],"live mix fade advances until its smoother settles");
    process(fx,100000,{.125,-.0625});const auto asleep=fx.wetWorkCounts();
    process(fx,8192,{.125,-.0625});check(fx.wetWorkCounts()==asleep,"settled zero smoother sleeps without wet work");
    // Both selective consumers must use the effective outer smoother value,
    // including the first sample after setting the target to zero.
    for(const auto module:{EffectModule::chorus,EffectModule::delay}) {
        Effects selective;selective.prepare(48000);selective.setTILegacyModules(~0u);
        auto selected=dry(false);
        if(module==EffectModule::chorus)selected.chorusMix=.7;
        else {selected.delayMix=.7;selected.delaySeconds=.005;}
        selective.setSettings(selected,120,true);process(selective,2048,{.125,-.0625});
        selected.chorusMix=selected.delayMix=0;selective.setSettings(selected,120,false);
        const auto initial=selective.wetWorkCounts();
        const auto fading=selective.process({.25,-.125});
        check(selective.wetWorkCounts()[unsigned(module)]>initial[unsigned(module)],"selective wet path follows the nonzero effective mix instead of its zero target");
        check(fading.left!=.25 || fading.right!=-.125,"selective mix fade retains its audible contribution");
        process(selective,100000,{.125,-.0625});const auto settled=selective.wetWorkCounts();
        process(selective,8192,{.125,-.0625});
        check(selective.wetWorkCounts()==settled,"selective effect sleeps after its existing mix smoother settles");
    }
}
void topologyContracts(){
    for(bool expanded:{false,true})for(const auto& c:cases){
        Effects fx;fx.prepare(48000);auto s=enabled(c,expanded);fx.setSettings(s,120,true);
        process(fx,4096,{.125,-.0625});
        s.expanded=!expanded;s.*c.enabled=false;fx.setSettings(s,120,true);
        const auto before=fx.wetWorkCounts();process(fx,64,{.125,-.0625});
        check(fx.wetWorkCounts()==before,"alternate topology also sleeps an explicitly bypassed effect");
        s.expanded=expanded;s.*c.enabled=true;fx.setSettings(s,120,true);
        for(unsigned i=0;i<8192;++i){const auto y=fx.process({0,0});check(y.left==0&&y.right==0,"topology switch cannot resurrect stale wet history");}
    }
}
void persistenceContracts(){
    Patch p; p.effects.reverbEnabled=false;p.effects.chorusEnabled=false;
    for(bool sparse:{false,true}){
        std::ostringstream text;check(sparse?saveSparsePreset(text,p):savePreset(text,p),"effect bypass save");
        Patch restored;std::istringstream input(text.str());check(loadPreset(input,restored),"effect bypass restore");
        check(samePatch(p,restored),"all native fields and effect choices survive bypass save/restore");
    }
    std::ostringstream saved;check(savePreset(saved,p),"legacy fixture save");
    std::string old,line;std::istringstream rows(saved.str());
    while(std::getline(rows,line))if(line.find("Enabled ")==std::string::npos)old+=line+'\n';
    Patch restored;std::istringstream input(old);check(loadPreset(input,restored),"pre-bypass extended preset still loads");
#define CHECK_OLD(type,name,value,low,high) check(restored.effects.name,"older preset defaults each effect to enabled");
    VIRION_EFFECT_BYPASS_FIELDS(CHECK_OLD)
#undef CHECK_OLD
    std::istringstream partial(old+"effects.reverbEnabled 0\n");
    check(!loadPreset(partial,restored),"partial bypass group fails atomically");
}
void characterControlContracts(){
    for(bool expanded:{false,true})for(unsigned type=1;type<=6;++type){
        Effects left,right;left.prepare(48000);right.prepare(48000);
        if(!expanded){left.setTI2ResearchModels(true);right.setTI2ResearchModels(true);}
        auto a=dry(expanded);a.characterType=std::uint8_t(type);a.characterAmount=0;a.characterTuneHz=20;
        auto b=a;b.characterAmount=1;b.characterTuneHz=1000;
        left.setSettings(a,120,true);right.setSettings(b,120,true);
        for(unsigned i=0;i<8192;++i){const double v=.125*std::sin(2*pi*347*i/48000);
            const auto x=left.process({v,-.5*v}),y=right.process({v,-.5*v});
            check(x.left==y.left&&x.right==y.right,"fixed Character profiles ignore Amount and Tune exactly");}
        check(left.wetWorkCounts()[unsigned(EffectModule::character)]>0,"fixed Character profile remains active at zero Amount");
    }
}
void selectiveResetContracts(){
    ExtendedEffects fx;fx.prepare(48000);auto s=dry(false);
    s.reverbMode=1;s.reverbMix=1;s.reverbPredelayMs=1;
    fx.setSettings(s,120);fx.processTIReverbIngress({.75,-.5});fx.reset();
    for(unsigned i=0;i<128;++i){const auto out=fx.processTIReverbIngress({0,0});
        check(out.left==0&&out.right==0,"selective reverb ingress marks its ring dirty for complete reset");}
    s.reverbMode=0;fx.setSettings(s,120);const auto before=fx.wetWork;
    for(unsigned i=0;i<128;++i){const auto out=fx.processTIReverbIngress({.125,-.0625});
        check(out.left==.125&&out.right==-.0625,"selective reverb ingress gates Off before processing");}
    check(fx.wetWork==before,"selective reverb ingress performs no wet work while Off");
    s.reverbMode=1;s.reverbMix=0;fx.setSettings(s,120);
    const auto zeroTarget=fx.wetWork;
    fx.processTIReverbIngress({.125,-.0625},.5);
    check(fx.wetWork[unsigned(EffectModule::reverb)]>zeroTarget[unsigned(EffectModule::reverb)],"legacy reverb ingress admits the effective nonzero mix during a target-zero fade");
    const auto zeroEffective=fx.wetWork;
    const auto dryInput=fx.processTIReverbIngress({.125,-.0625},0);
    check(fx.wetWork==zeroEffective && dryInput.left==.125 && dryInput.right==-.0625,"effective zero reverb ingress sleeps exactly");
}
void algorithmRoutingContracts(){
    // A zero-depth modulation route must not choose a different native
    // algorithm. Compare settled controls, then common live controls with the
    // same existing smoothing policy in both consumers.
    for(unsigned family=0;family<2;++family)for(unsigned type=0;type<(family?4u:7u);++type){
        const unsigned modeCount=family&&type==0?23u:1u;
        for(unsigned mode=0;mode<modeCount;++mode){
            Effects a,b;a.prepare(48000);b.prepare(48000);
            a.setTI2ResearchModels(true);b.setTI2ResearchModels(true);
            b.setTILegacyModules(Effects::tiLegacyModuleForMatrixDestination(family?70:65));
            auto s=dry(false);
            if(family){s.delayMix=.6;s.delayType=std::uint8_t(type);s.delayMode=std::uint8_t(mode);s.delaySeconds=.005;s.delayFeedback=.4;s.tapeLeftClock=0;s.tapeRightClock=1;}
            else{s.chorusMix=.6;s.chorusType=std::uint8_t(type);s.chorusDelayMs=7;s.chorusFeedback=.3;}
            a.setSettings(s,120,true);b.setSettings(s,120,true);
            for(unsigned i=0;i<18000;++i){const double input=i<9000?.125*std::sin(2*pi*347*i/48000):0;
                const auto x=a.process({input,-.7*input}),y=b.process({input,-.7*input});
                check(x.left==y.left&&x.right==y.right,"selected chorus/delay algorithms are independent of neutral route admission");}
        }
    }
    for(const unsigned destination:{63u,64u,68u,69u}) {
        Effects modulated,explicitControl;modulated.prepare(48000);explicitControl.prepare(48000);
        modulated.setTI2ResearchModels(true);explicitControl.setTI2ResearchModels(true);
        auto s=dry(false);s.chorusMix=.4;s.delayMix=.5;s.delaySeconds=.006;s.delayFeedback=.3;
        modulated.setSettings(s,120,true);explicitControl.setSettings(s,120,true);
        std::array<double,128> offsets{};offsets[destination]=.2;
        modulated.setTIMatrixModulation(offsets);
        if(destination==63)s.chorusRateHz=std::clamp(s.chorusRateHz*std::pow(1000.,.2),.01,10.);
        if(destination==64)s.chorusDepthMs=std::clamp(s.chorusDepthMs+8*.2,0.,8.);
        if(destination==68)s.delaySeconds=std::clamp(s.delaySeconds+.6936*.2,.001,2.);
        if(destination==69)s.delayFeedback=std::clamp(s.delayFeedback+.95*.2,0.,.95);
        explicitControl.setSettings(s,120,false);
        for(unsigned i=0;i<24000;++i){const double input=.1*std::sin(2*pi*173*i/48000);
            const auto x=modulated.process({input,-.5*input}),y=explicitControl.process({input,-.5*input});
            check(x.left==y.left&&x.right==y.right,"common modulation reaches selective effective controls exactly once without extra route bits");}
    }
}
void defaultAdmissionContracts(){
    Effects fx,equalizerOnly;fx.prepare(48000);equalizerOnly.prepare(48000);
    check(!fx.ti2ResearchModels(),"broader sonic research models are disabled by default");
    auto s=dry(false);s.characterType=1;s.characterAmount=1;s.eqLowGainDb=12;
    s.filterBankType=4;s.filterBankMix=.8;s.phaserMix=.7;s.atomizerMode=1;s.atomizerMix=1;
    fx.setSettings(s,120,true);
    auto eq=dry(false);eq.eqLowGainDb=12;equalizerOnly.setSettings(eq,120,true);
    for(unsigned i=0;i<4096;++i){const auto out=fx.process({.125,-.0625});
        const auto expected=equalizerOnly.process({.125,-.0625});
        check(out.left==expected.left&&out.right==expected.right,"static EQ runs without enabling other latent legacy processors");}
    const auto counts=fx.wetWorkCounts();
    for(unsigned i=0;i<counts.size();++i)
        check(i==unsigned(EffectModule::equalizer)?counts[i]>0:counts[i]==0,
              "default static EQ admission leaves other unselected processors asleep");
    fx.setTI2ResearchModels(true);process(fx,128,{.125,-.0625});
    check(fx.wetWorkCounts()[unsigned(EffectModule::character)]>0,"explicit research selection remains available separately");
}
}
int main(){sleepContracts();typeContracts();smoothContracts();topologyContracts();persistenceContracts();characterControlContracts();selectiveResetContracts();algorithmRoutingContracts();defaultAdmissionContracts();std::cout<<"PASS: validated default admission, nine FX bypass/zero-wet counters, cold wake, Off, smoothing, research routing and persistence\n";}
