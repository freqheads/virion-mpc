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
    Engine e;assert(!e.setTI2EffectSends(true));assert(e.setTI2EnvelopeTables(t));
    assert(e.setTI2EffectSends(true));e.prepare(48000);e.noteOn(60,100);
    assert(!e.setTI2EffectSends(false));assert(e.activeVoices()==1);
    e.panic();assert(e.setTI2EffectSends(false));
    std::cout<<"PASS: Send signed endpoints, continuous controls, excluded modes and setup guards\n";
}
