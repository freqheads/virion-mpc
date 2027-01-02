#include "virion/effects.hpp"
#include "virion/ti2_envelope_tables.hpp"
#include "ti2_classic_delay_static_fixture.hpp"
#include "ti2_distortion_legacy_rate_fixture.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <fstream>
#include <memory>

namespace c=virion::ti2::classic_delay;
namespace fixture=classic_delay_static_fixture;
int main(int argc,char** argv){
    assert(argc==1||argc==4);
    auto presets=fixture::presets();auto filters=fixture::filters();auto send=fixture::curve();
    const auto rate=distortion_native_fixture::legacyRateTables();
    constexpr int ratios[]{0x7fffff,0x400000,-0x400000,0x2aaaab,-0x555555,0x200000};
    if(argc==4) {
        std::ifstream effectFile(argv[1]),filterFile(argv[2]),envelopeFile(argv[3]);
        virion::ti2::EnvelopeTables envelopes;
        assert(virion::ti2::loadEffectPresets(effectFile,presets)&&presets.hasRoomClock);
        assert(virion::ti2::loadFilterTables(filterFile,filters)&&filters.hasFullVoiceSaturation);
        assert(virion::ti2::loadEnvelopeTables(envelopeFile,envelopes));send=envelopes.sustain;
    } else {
        for(unsigned i=0;i<128;++i)presets.roomTempo48k[i]=*virion::ti2::tape_delay::settledTempoWord(63.+i,48000.);
        for(unsigned i=9;i<26;++i)presets.sharedDelayRecords[i]={12+int(4*(i-9)),ratios[(i-9)%6]};
    }
    c::Resources resources;resources.mix=send;resources.modes=presets.sharedDelayRecords;
    std::copy_n(presets.roomColorCurve.begin(),64,resources.filter.begin());
    std::uint64_t frames=0,visits=0,moving=0;
    for(unsigned initial:{6u,14u,22u})for(bool expanded:{false,true}) {
        auto fx=std::make_unique<virion::Effects>();fx->prepare(48000.);
        fx->setPresets(presets);assert(fx->setTI2WaveShaperTables(filters));fx->setTI2SendCurve(&send);
        assert(fx->setTI2LegacyReducerTables(&rate));
        auto settings=fixture::settings(initial,expanded);
        double tempo=142.;unsigned mode=initial,mix=95,feedback=64,color=64,edits=0;
        fx->setSettings(settings,tempo,true,true);
        c::State state;int release=0;
        assert(c::mode(state,resources,int(mode*65536),release)==c::Status::applied);
        assert(c::mix(state,resources,int(mix*65536))&&c::feedback(state,int(feedback*65536))&&
               c::color(state,resources,int(color*65536),filters.voiceSaturationRateCompensation[1]));
        c::Context context;context.enabled46D91=1;context.rate484B5=rate.rateScale;
        context.rampYB48=1024;context.tempo1F75=*virion::ti2::effect_tempo::word48k(presets.roomTempo48k,*virion::ti2::effect_tempo::controlQ16(tempo));
        state.stampY6F=1;assert(c::updateTime(state,context));
        auto ring=std::make_unique<c::Ring>();c::Stereo expected{};bool tail=false;
        const auto input=[](unsigned frame){return virion::Stereo{frame<2048?.06*std::sin(.071*frame):0.,frame<2048?.04*std::cos(.039*frame):0.};};
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<98304;++i) {
            if(i==73||i==95||i==127||(i&&i%1537==0)||i==4096||i==80000) {
                ++edits;mode=6+(initial+edits)%17;
                constexpr double tempos[]{63.,126.,142.5,75.25,190.,95.5,120.00001525878906};
                tempo=tempos[edits%7];feedback=32+(edits*7)%80;color=(edits*19)%128;
                if(i==4096)mix=0;if(i==80000)mix=95;
                settings.delayMode=std::uint8_t(mode);settings.delayMix=mix/127.;
                settings.delayFeedback=.95*feedback/127.;settings.delayColor=(int(color)-64)/64.;
                fx->setSettings(settings,tempo,true,true);
            }
            if(i%64==0) {
                assert(c::mode(state,resources,int(mode*65536),release)==c::Status::applied);
                assert(c::mix(state,resources,int(mix*65536))&&c::feedback(state,int(feedback*65536))&&
                    c::color(state,resources,int(color*65536),filters.voiceSaturationRateCompensation[1]));
                context.tempo1F75=*virion::ti2::effect_tempo::word48k(presets.roomTempo48k,*virion::ti2::effect_tempo::controlQ16(tempo));
                for(unsigned j=0;j<64;++j){const auto a=input(i+j);expected[0][j]=int(std::llround(a.left*8388608.));expected[1][j]=int(std::llround(a.right*8388608.));}
                const auto before=state.currentY66;
                std::array<int,64> mono{};assert(c::preamble(state,context,expected,mono));
                moving+=before!=state.currentY66;
                c::I right=2*c::I(state.currentY66)*state.rightY6B;if(right<0)right=c::I(state.currentY66)*c::unit;
                c::I left=2*c::I(state.currentY66)*state.rightY6B;if(left>0)left=c::I(state.currentY66)*c::unit;if(left<0)left=-left;
                assert(c::channel(*ring,state.history[0],right,0,0,1024,state.feedbackY6A,state.filter,state.stampY6F!=0,mono,expected[1]));
                assert(c::channel(*ring,state.history[1],left,0,0,1024,state.feedbackY6A,state.filter,state.stampY6F!=0,mono,expected[0]));
                ring->cursor=ring->index(c::I(ring->cursor)-64);state.stampY6F=0;
            }
            const auto actual=fx->process(input(i));
            if(actual.left!=expected[0][i%64]/8388608.||actual.right!=expected[1][i%64]/8388608.)
                std::cerr<<"retune initial="<<initial<<" expanded="<<expanded<<" frame="<<i<<" mode="<<mode<<" tempo="<<tempo<<'\n';
            assert(actual.left==expected[0][i%64]/8388608.&&actual.right==expected[1][i%64]/8388608.);
            if(i>=4096&&i<80000)tail|=actual.left!=0.||actual.right!=0.;
            if(i%64==63) {
                const auto* stream=fx->ti2StaticClassicDelayRuntime().stream();assert(stream);
                assert(stream->ring().words==ring->words&&stream->ring().cursor==ring->cursor);
                assert(stream->state().modeX64==state.modeX64&&stream->state().targetX66==state.targetX66&&stream->state().currentY66==state.currentY66);
                for(unsigned ch=0;ch<2;++ch){const auto& a=stream->state().history[ch];const auto& b=state.history[ch];assert(a.delayHigh==b.delayHigh&&a.delayLow==b.delayLow&&a.input==b.input&&a.output==b.output);}
                ++visits;
            }
            ++frames;
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&tail&&edits>60);
        // Snapshot a genuinely pending mode/tempo change between boundaries.
        settings.delayMode=6;fx->setSettings(settings,90.25,true,true);fx->process({.03,-.02});
        settings.delayMode=22;fx->setSettings(settings,160.5,true,true);fx->process({.01,.02});
        auto copy=std::make_unique<virion::Effects>(*fx);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<191;++i){const auto a=fx->process({.03,-.02}),b=copy->process({.03,-.02});assert(a.left==b.left&&a.right==b.right);}
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
        auto rejected=fx->ti2StaticClassicDelayRuntime();
        assert(!rejected.setRetuneRate(8388608));
        assert(rejected.setRetuneRate(std::nullopt));
        assert(!rejected.process({})&&!rejected.configure(22,95,64,64,160.5));
        assert(rejected.setRetuneRate(rate.rateScale));
        assert(!rejected.configure(22,95,64,64,160.5));
        rejected.reset();assert(rejected.configure(22,95,64,64,160.5)&&rejected.process({}));
    }
    c::StaticRuntime pending;pending.setPresets(presets);pending.setFilterTables(filters);pending.setSendCurve(&send);
    assert(pending.setRetuneRate(rate.rateScale)&&pending.configure(6,95,64,64,142.)&&pending.process({}));
    assert(pending.configure(22,95,64,64,160.5)&&pending.setRetuneRate(std::nullopt));
    assert(!pending.configure(6,95,64,64,142.)&&!pending.process({}));
    assert(frames==589824&&visits==9216&&moving>8000);
    std::cout<<"PASS moving Classic ordinary/Expanded runtime frames="<<frames<<" vectors="<<visits<<" smoothed_time_visits="<<moving
             <<", all17 modes, odd queued edits/copies, shared explicit rate, full ring/history equality, Send-zero tails, clock removal/no reentry and zero allocations"
             <<(argc==4?"; actual effect/filter/envelope resources, explicit qualified rate scalar, unused synthetic Legacy transfer resource\n":"; synthetic control-resource contract\n");
}
