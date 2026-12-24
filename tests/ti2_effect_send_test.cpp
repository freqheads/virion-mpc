#include "virion/engine.hpp"
#include <cassert>
#include <iostream>

int main(){
    using namespace virion;
    ti2::EnvelopeTables t;t.hasSustainSlope=true;
    t.attack.fill(4096);t.decay.fill(4096);
    for(unsigned i=0;i<33;++i)t.sustain[i]=std::int32_t(std::int64_t(i)*0x7fffff/32);
    for(bool delay:{false,true}){
        std::int32_t previous=-1;
        for(unsigned raw=0;raw<128;++raw){
            const auto w=ti2::effectSendWords(t.sustain,raw,delay);
            assert(w.wet>=previous&&w.wet<=0x7fffff);previous=w.wet;
            assert(w.dry>=-0x3fffc&&w.dry<=0x7fffff);
            const auto continuous=ti2::effectSendWeights(t.sustain,raw/127.,delay);
            assert(std::abs(continuous[0]-w.dry/8388608.)<1e-14);
            assert(std::abs(continuous[1]-w.wet/8388608.)<1e-14);
        }
    }
    assert(ti2::effectSendWords(t.sustain,96,true).dry==0x7c0000);
    assert(ti2::effectSendWords(t.sustain,127,true).dry==-0x3fffc);
    assert(ti2::effectSendWords(t.sustain,127,false).dry==0);
    // The ordinary Classic Delay profile changes only the return gains. Pure
    // wet playback without the option witnesses the same taps and feedback.
    for(unsigned raw:{0u,80u,96u,127u}){
        Effects candidate,pureWet;
        candidate.prepare(48000);pureWet.prepare(48000);
        candidate.setTI2SendCurve(&t.sustain);
        EffectsSettings s;s.expanded=false;s.chorusMix=s.distortionMix=s.reverbMix=0;
        s.delayMode=1;s.delaySeconds=.001;s.delayFeedback=.45;
        s.delayMix=raw/127.;candidate.setSettings(s,120,true);
        s.delayMix=1;pureWet.setSettings(s,120,true);
        auto other=t.sustain;
        for (unsigned i=1;i+1<other.size();++i) other[i]/=2;
        auto w=ti2::effectSendWeights(t.sustain,raw/127.,true);
        for(unsigned i=0;i<320;++i){
            if (i==96) {
                candidate.setTI2SendCurve(&other);
                w=ti2::effectSendWeights(other,raw/127.,true);
            }
            const Stereo dry{i==0?.25:0.,i==19?-.125:0.};
            const auto got=candidate.process(dry);
            const auto wet=pureWet.process(dry);
            const auto expected=raw?Stereo{dry.left*w[0]+wet.left*w[1],dry.right*w[0]+wet.right*w[1]}:dry;
            assert(std::abs(got.left-expected.left)<1e-15);
            assert(std::abs(got.right-expected.right)<1e-15);
        }
    }
    for(const auto family:{0,1,2}){
        Effects a,b;a.prepare(48000);b.prepare(48000);b.setTI2SendCurve(&t.sustain);
        EffectsSettings s;s.expanded=false;s.delayType=family==1?3:0;
        s.delayMode=family==0?2:1;s.delayMix=.7;s.delaySeconds=.001;
        if (family==2) {
            const auto delayModule=Effects::tiLegacyModuleForMatrixDestination(70);
            a.setTILegacyModules(delayModule);b.setTILegacyModules(delayModule);
        }
        a.setSettings(s);b.setSettings(s);
        for(unsigned i=0;i<4096;++i){
            const Stereo input{i==10?.25:0.,i==24?-.125:0.};
            const auto x=a.process(input),y=b.process(input);
            assert(x.left==y.left&&x.right==y.right);
        }
    }
    // Unqualified Tape and feedback-Reverb modes retain the original native
    // processing, including histories, through reset and moving settings.
    for(unsigned family=0;family<3;++family){
        Effects a,b;a.prepare(48000);b.prepare(48000);b.setTI2SendCurve(&t.sustain);
        EffectsSettings s;s.expanded=true;s.chorusMix=0;s.distortionMix=0;
        if(family==0){s.delayType=3;s.delayMix=.7;s.reverbMode=0;}
        else {s.delayMode=0;s.delayType=0;s.reverbMode=std::uint8_t(family+1);s.reverbMix=.6;}
        a.setSettings(s);b.setSettings(s);
        for(unsigned i=0;i<8192;++i){
            if(i==3001){s.drive=3.3;s.delaySeconds=.03;a.setSettings(s);b.setSettings(s);}
            const Stereo input{.04*std::sin(i*.17),.03*std::cos(i*.09)};
            const auto x=a.process(input),y=b.process(input);
            assert(x.left==y.left&&x.right==y.right);
        }
    }
    const auto playback=[&](bool imported, bool expanded, int overrideMode, bool bindAfterPatch=false) {
        Engine engine;
        Patch patch;
        patch.tiModulation.enabled=imported;
        patch.effects.expanded=expanded;
        patch.effects.delayMode=1;
        patch.effects.delayMix=80./127;
        patch.effects.delaySeconds=.002;
        if (!bindAfterPatch) assert(engine.setTI2EnvelopeTables(t));
        assert(engine.setPatch(patch));
        if (bindAfterPatch) assert(engine.setTI2EnvelopeTables(t));
        if (overrideMode>=0) assert(engine.setTI2EffectSends(overrideMode!=0));
        engine.prepare(48000);
        engine.noteOn(60,100);
        std::array<float,2048> left{},right{};
        engine.render(left.data(),right.data(),left.size());
        return std::array{left,right};
    };
    const auto importedDefault=playback(true,false,-1);
    assert(importedDefault==playback(true,false,1));
    assert(importedDefault==playback(true,false,-1,true));
    assert(importedDefault!=playback(true,false,0));
    assert(playback(false,false,-1)==playback(false,false,0));
    assert(playback(true,true,-1)==playback(true,true,0));
    Engine e;assert(!e.setTI2EffectSends(true));assert(e.setTI2EnvelopeTables(t));
    assert(e.setTI2EffectSends(true));e.prepare(48000);e.noteOn(60,100);
    assert(!e.setTI2EffectSends(false));assert(e.activeVoices()==1);
    e.panic();assert(e.setTI2EffectSends(false));
    std::cout<<"PASS: Send signed endpoints, continuous controls, excluded modes and setup guards\n";
}
