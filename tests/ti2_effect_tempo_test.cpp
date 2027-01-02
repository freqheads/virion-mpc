#include "virion/ti2_effect_tempo.hpp"
#include "virion/ti2_room_reverb.hpp"
#include "ti2_classic_delay_static_fixture.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <limits>
#include <memory>

namespace tempo=virion::ti2::effect_tempo;
namespace delay=virion::ti2::classic_delay;
int main() {
    auto presets=classic_delay_static_fixture::presets();
    const auto filters=classic_delay_static_fixture::filters();
    const auto send=classic_delay_static_fixture::curve();
    for(unsigned room=0;room<4;++room)presets.reverb[room].geometry[42]=1000+room*5000;
    struct Witness {unsigned control;int word;};
    // Independently executed original P53F50 -> Y53EC4 at48kHz.
    constexpr Witness witnesses[]{{1,487620},{65535,480002},{32768,483783},
        {0x7effff,161684},{0x398000,254938}};
    assert(tempo::controlQ16(63.)==0u&&tempo::controlQ16(190.)==0x7f0000u);
    assert(!tempo::controlQ16(63.-1./65536.)&&!tempo::controlQ16(190.+1./65536.));
    assert(!tempo::controlQ16(std::numeric_limits<double>::quiet_NaN()));
    assert(!tempo::controlQ16(std::numeric_limits<double>::infinity()));
    assert(!tempo::word48k(presets.roomTempo48k,0x7f0001));
    for(unsigned i=0;i<128;++i)assert(tempo::word48k(presets.roomTempo48k,i*65536)==presets.roomTempo48k[i]);
    for(const auto& witness:witnesses) {
        const double bpm=63.+witness.control/65536.;
        assert(tempo::controlQ16(bpm)==witness.control);
        assert(tempo::controlQ16(bpm+.25/65536.)==witness.control);
        assert(tempo::word48k(presets.roomTempo48k,witness.control)==witness.word);
        auto room=std::make_unique<virion::ti2::room::Runtime>();room->setPresets(presets);
        for(unsigned profile=0;profile<4;++profile)for(double beats:{.125,.5,1.,4.}) {
            delay::State expected;expected.maximumY65=presets.reverb[profile].geometry[42]*512;
            expected.syncX6A=int(std::llround(beats*48.));expected.stampY6F=1;
            delay::Context context;context.tempo1F75=witness.word;
            assert(delay::updateTime(expected,context));
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            const auto actual=room->target(profile,0,true,beats,bpm);
            const auto repeated=room->target(profile,0,true,beats,bpm+.25/65536.);
            allocation_probe::trackAllocations=false;
            assert(!allocation_probe::allocations&&actual&&actual==repeated&&*actual==expected.targetX66);
        }
        for(unsigned mode:{6u,14u,22u})for(const bool expanded:{false,true}) {
            auto fx=std::make_unique<virion::Effects>();fx->prepare(48000.);
            fx->setPresets(presets);assert(fx->setTI2WaveShaperTables(filters));fx->setTI2SendCurve(&send);
            auto settings=classic_delay_static_fixture::settings(mode,expanded);fx->setSettings(settings,bpm,true,true);
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            const auto audio=fx->process({.1,-.05});
            allocation_probe::trackAllocations=false;
            assert(!allocation_probe::allocations&&std::isfinite(audio.left)&&std::isfinite(audio.right));
            const auto& runtime=fx->ti2StaticClassicDelayRuntime();assert(runtime.started()&&runtime.stream());
            const auto& state=runtime.stream()->state();auto expected=state;expected.currentY66=0;expected.stampY6F=1;
            delay::Context context;context.tempo1F75=witness.word;assert(delay::updateTime(expected,context));
            assert(state.targetX66==expected.targetX66&&state.currentY66==expected.currentY66);
            // A sub-Q16 host change is a null, including after playback starts.
            fx->setSettings(settings,bpm+.25/65536.,true,true);fx->process({});
            assert(fx->ti2StaticClassicDelayRuntime().stream()->index()==2);
        }
    }
    // Original settled clock witnesses: distinct Q16 controls can quantize to
    // the same word. The63->126BPM pair has different clock words but the
    // original maximum-time halving makes this declared delay target equal.
    presets.roomTempo48k[0]=487620;presets.roomTempo48k[63]=243810;
    constexpr std::array<std::array<unsigned,2>,3> nullPairs{{{{1,2}},{{0x398000,0x398001}},{{0,63*65536}}}};
    for(const auto& pair:nullPairs)for(unsigned mode:{6u,14u,22u})for(bool expanded:{false,true}) {
        const double before=63.+pair[0]/65536.,after=63.+pair[1]/65536.;
        auto nullPresets=presets;
        // Explicit48-beat-coordinate record: the earlier24 fixture never
        // reached the maximum and correctly rejected the octave tempo edit.
        if(pair[0]==0)for(unsigned i=9;i<26;++i)nullPresets.sharedDelayRecords[i][0]=48;
        auto fx=std::make_unique<virion::Effects>();fx->prepare(48000.);
        fx->setPresets(nullPresets);assert(fx->setTI2WaveShaperTables(filters));fx->setTI2SendCurve(&send);
        auto settings=classic_delay_static_fixture::settings(mode,expanded);
        fx->setSettings(settings,before,true,true);
        auto baseline=std::make_unique<virion::Effects>(*fx);
        bool tail=false;
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<41216;++i) {
            if(i==73||i==95||i==127||i==2000||i==40000) {
                if(i==2000)settings.delayMix=0.;
                if(i==40000)settings.delayMix=95./127.;
                fx->setSettings(settings,i==95?before:after,true,true);
                baseline->setSettings(settings,before,true,true);
            }
            const virion::Stereo input{i<1024?.08*std::sin(.071*i):0.,i<1024?.05*std::cos(.039*i):0.};
            const auto actual=fx->process(input),expected=baseline->process(input);
            if(actual.left!=expected.left||actual.right!=expected.right) {
                const auto* a=fx->ti2StaticClassicDelayRuntime().stream();
                const auto* b=baseline->ti2StaticClassicDelayRuntime().stream();
                std::cerr<<"warm null pair="<<pair[0]<<','<<pair[1]<<" mode="<<mode<<" expanded="<<expanded
                    <<" frame="<<i<<" native_index="<<(a?int(a->index()):-1)<<','<<(b?int(b->index()):-1)
                    <<" targets="<<(a?a->state().targetX66:-1)<<','<<(b?b->state().targetX66:-1)
                    <<" outputs="<<actual.left<<','<<expected.left<<'\n';
            }
            assert(actual.left==expected.left&&actual.right==expected.right);
            if(i>=2000&&i<40000)tail|=actual.left!=0.||actual.right!=0.;
            if(i%64==63) {
                const auto* a=fx->ti2StaticClassicDelayRuntime().stream();
                const auto* b=baseline->ti2StaticClassicDelayRuntime().stream();
                assert(a&&b&&a->index()==b->index()&&a->ring().cursor==b->ring().cursor);
                assert(a->ring().words==b->ring().words);
                assert(a->state().targetX66==b->state().targetX66&&a->state().currentY66==b->state().currentY66);
                for(unsigned ch=0;ch<2;++ch){const auto& x=a->state().history[ch];const auto& y=b->state().history[ch];assert(x.delayHigh==y.delayHigh&&x.delayLow==y.delayLow&&x.input==y.input&&x.output==y.output);}
            }
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&tail);
    }
    // Resource replacement invalidates an integer-word cache even at the same BPM.
    auto room=std::make_unique<virion::ti2::room::Runtime>();room->setPresets(presets);
    const auto first=room->target(3,0,true,.125,120.);assert(first&&*first==786432);
    presets.roomTempo48k.fill(0x20000);room->setPresets(presets);
    assert(room->target(3,0,true,.125,120.)==393216);
    assert(!room->target(3,0,true,.125,62.5));
    std::cout<<"PASS effect tempo Q16 endpoints/nulls, original fractional witnesses, Room targets/cache replacement, ordinary/Expanded fixed Classic activation, warm clock/target-null tempo edits with full ring/history equality and nonzero Send-zero tails, no allocations\n";
}
