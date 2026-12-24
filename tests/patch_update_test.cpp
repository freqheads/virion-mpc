#include "virion/engine.hpp"
#include "virion/patch_equal.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <type_traits>
#include <vector>
#include <memory>
namespace {
void check(bool ok,const char* message) { if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);} }
std::vector<float> render(int note,unsigned frame,int edit) {
    virion::Patch p;p.oscillator1=p.oscillator2=virion::Waveform::sine;
    p.amplitude={0,0,1,0};p.gain=.02;
    p.filter1Mode=p.filter2Mode=virion::FilterMode::bypass;
    p.lfos[0].rateHz=7;p.modulation[0]={virion::ModSource::lfo1,virion::ModDestination::pitch,3};
    virion::Engine e;check(e.setPatch(p),"initial patch accepted");e.prepare(48000);e.noteOn(note,100);
    std::vector<float> left(12288),right(12288);e.render(left.data(),right.data(),frame);
    if(edit>=0){if(edit==1)p.oscillator2Semitones=12;
        if(edit==2){p.effects.expanded=true;p.effects.eqMidGainDb=12;}
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        const bool accepted=e.setPatch(p);allocation_probe::trackAllocations=false;
        check(accepted,"live patch update accepted");if(!edit)check(!allocation_probe::allocations,"unchanged patch comparison allocates nothing");
        if(edit==2)check(!allocation_probe::allocations,"extended FX update allocates nothing");}
    e.render(left.data()+frame,right.data()+frame,left.size()-frame);
    left.insert(left.end(),right.begin(),right.end());return left;
}
void dryEffectsPreserveAmplitude(){
    using namespace virion;
    ti2::EnvelopeTables tables;tables.hasSustainSlope=true;
    tables.attack.fill(16384);tables.decay.fill(8192);
    for(unsigned i=0;i<33;++i)tables.sustain[i]=int(i*200000);
    for(const auto unison:{UnisonCount::one,UnisonCount::four})for(unsigned phase=0;phase<16;++phase){
        Patch patch;patch.oscillator1=patch.oscillator2=Waveform::sine;
        patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;patch.gain=.05;
        patch.unison=unison;patch.amplitudeVelocityAmount=0;
        patch.ti2Amplitude=true;patch.ti2AmplitudeControls={1,0,64,64,0};
        patch.tiModulation.enabled=true;patch.tiModulation.slots[0]={2,{{40,0,0}},{{32,0,0}}};
        patch.effects.chorusMix=patch.effects.delayMix=patch.effects.reverbMix=patch.effects.distortionMix=0;
        auto subject=std::make_unique<Engine>(),reference=std::make_unique<Engine>();
        std::vector<float> left(32768+phase),right(left.size());
        for(auto* engine:{subject.get(),reference.get()}){
            engine->prepare(48000);check(engine->setTI2EnvelopeTables(tables)&&engine->setPatch(patch),"FX/AMP fixture installs");
            engine->aftertouch(1);engine->noteOn(69,100);engine->render(left.data(),right.data(),left.size());
        }
        patch.effects.reverbEnabled=false;
        std::array<float,256> al{},ar{},bl{},br{};
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        const bool accepted=subject->setPatch(patch);
        subject->render(al.data(),ar.data(),256);reference->render(bl.data(),br.data(),256);
        allocation_probe::trackAllocations=false;
        check(accepted&&!allocation_probe::allocations,"FX-only update and render allocate nothing");
        check(subject->activeVoices()==1,"FX-only edit preserves the held voice");
        check(al==bl&&ar==br,"dry FX edit preserves routed AMP targets and every 16-sample phase across Unison");
    }
}
}
int main(){
    {
        auto engine=std::make_unique<virion::Engine>();
        check(!engine->ti2EffectResearchModels(),"unqualified sonic models are not enabled by a new Engine");
        check(engine->setTI2EffectResearchModels(true),"research selection is explicit setup");
        engine->prepare(48000);
        check(engine->ti2EffectResearchModels(),"prepare retains the explicit research selection");
        engine->noteOn(69,100);
        check(!engine->setTI2EffectResearchModels(false),"research topology cannot reallocate histories for an active voice");
        engine->panic();
        check(engine->setTI2EffectResearchModels(false)&&!engine->ti2EffectResearchModels(),"stopped setup can restore validated defaults");
    }
    using namespace virion;Patch a,b;
    check(samePatch(a,b),"default patches compare by value");unsigned fields=0;
    detail::visitPatch(b,[&](const auto&,auto& value){
        using T=std::decay_t<decltype(value)>;const auto saved=value;
        if constexpr(std::is_same_v<T,bool>)value=!value;
        else if constexpr(std::is_enum_v<T>)value=static_cast<T>(static_cast<int>(value)^1);
        else value=T(value+1);
        check(!samePatch(a,b),"comparison covers each serialized scalar independently");
        value=saved;check(samePatch(a,b),"restoring one field restores equality");++fields;
    });
    b.ti2FilterEnvelopeControls[3]^=1;
    check(!samePatch(a,b),"comparison also covers nonserialized raw array slot");
    for(const auto pair:{std::pair<int,unsigned>{69,8193},{76,8291}}){
        const auto baseline=render(pair.first,pair.second,-1);
        check(render(pair.first,pair.second,0)==baseline,"same patch preserves LFO control phase and PCM at off-grid offsets");
        check(render(pair.first,pair.second,1)!=baseline,"real oscillator pitch edit remains audible");
        check(render(pair.first,pair.second,2)!=baseline,"extended FX-only edit reaches the audible engine");
    }
    dryEffectsPreserveAmplitude();
    std::cout<<"PASS: "<<fields<<" serialized field comparisons, allocation-free no-op updates and live edit controls\n";
}
