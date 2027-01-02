#define VIRION_PRESET_FEATURE_AUDIT
#define VIRION_EFFECTS_TEST_COUNTERS
#include "virion/engine.hpp"
#include "../mpc/Virion/src/VoiceWorkers.hpp"
#include "ti2_classic_delay_static_fixture.hpp"
#include <cassert>
#include <iostream>
#include <memory>

int main() {
    using namespace virion;using namespace classic_delay_static_fixture;
    for(const bool expanded:{false,true}) {
        Patch patch;patch.oscillator1=patch.oscillator2=Waveform::sine;
        patch.detuneCents=0.;patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
        patch.amplitude={0,0,1,.02};patch.gain=.2;
        patch.effects=settings(15,expanded);patch.tiModulation.enabled=true;
        const auto filter=filters();ti2::EnvelopeTables envelope;
        envelope.attack.fill(1);envelope.decay.fill(1);envelope.sustain=curve();envelope.hasSustainSlope=true;
        auto direct=std::make_unique<Engine>(),primary=std::make_unique<Engine>();
        for(auto* engine:{direct.get(),primary.get()}) {
            assert(engine->setTI2FilterTables(filter));assert(engine->setTI2EnvelopeTables(envelope));
            engine->setTI2EffectPresets(presets());assert(engine->setPatch(patch));
            engine->prepare(48000.);engine->setTempo(142.);
        }
        VirionVoiceWorkers workers(*primary);
        for(unsigned i=1;i<workers.maxBanks;++i) {
            auto helper=primary->prepareVoiceBank(48000.,false,false,false);
            assert(helper && helper->syncIdleVoiceBankFrom(*primary));workers.addBank(std::move(helper));
        }
        workers.setCount(workers.maxBanks);direct->noteOn(60,100);workers.bank(1).noteOnInVoiceBank(60,100,1);
        std::array<float,512> left{},right{},otherLeft{},otherRight{};bool tail=false;
        for(unsigned span=0;span<220;++span) {
            if(span==20) {direct->noteOff(60);workers.bank(1).noteOffInVoiceBank(60,0);}
            const unsigned count=span%3==0?32:span%3==1?128:512;
            direct->render(left.data(),right.data(),count);workers.render(otherLeft.data(),otherRight.data(),count);
            for(unsigned frame=0;frame<count;++frame) {
                if(left[frame]!=otherLeft[frame] || right[frame]!=otherRight[frame])
                    std::cerr<<"Difference expanded="<<expanded<<" span="<<span<<" frame="<<frame
                        <<" direct="<<std::hexfloat<<left[frame]<<","<<right[frame]
                        <<" workers="<<otherLeft[frame]<<","<<otherRight[frame]
                        <<" active="<<direct->ti2StaticClassicDelayStarted()<<","<<primary->ti2StaticClassicDelayStarted()<<'\n';
                assert(left[frame]==otherLeft[frame] && right[frame]==otherRight[frame]);
                if(span>100)tail|=left[frame]!=0 || right[frame]!=0;
            }
        }
        assert(tail && direct->ti2StaticClassicDelayStarted() && primary->ti2StaticClassicDelayStarted());
    }
    std::cout<<"PASS four VoiceWorkers vs direct PCM with active shared Classic delay, mixed32/128/512 callbacks and tails, ordinary/Expanded\n";
}
