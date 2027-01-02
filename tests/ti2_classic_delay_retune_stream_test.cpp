#include "virion/ti2_classic_delay_static.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>

namespace c=virion::ti2::classic_delay;
namespace {
unsigned seed=0x50da5681;
int sample(){seed=1664525u*seed+1013904223u;return int(seed&0x3ffffu)-0x20000;}
}
int main(){
    std::uint64_t words=0,visits=0,moving=0;
    for(unsigned test=0;test<12;++test) {
        auto ring=std::make_unique<c::Ring>();ring->cursor=test%2;
        for(auto& word:ring->words)word=sample();
        c::State state;state.modeX64=0x10000;state.stampY6F=1;
        state.timeX65=state.targetX66=state.currentY66=0x300000;
        state.maximumY65=0x7f0000;
        constexpr int ratios[]{0x7fffff,0x400000,-0x400000,0x2aaaab,-0x555555,0x200000};
        state.rightY6B=ratios[test%6];state.wetX63=0x300000;
        state.dryY63=0x600000;state.feedbackY6A=0x400000;
        state.filter={0x180000,0x100000,0x100000};
        auto stream=std::make_unique<c::StaticStream>();
        auto copy=std::make_unique<c::StaticStream>();
        assert(!stream->setTimeControls(state,{}));
        assert(stream->restore(*ring,state));
        c::Context context;context.enabled46D91=1;
        for(unsigned vector=0;vector<256;++vector) {
            state.timeX65=0x180000+int((vector+test)%32)*0x18000;
            state.rightY6B=ratios[(test+vector/32)%6];
            state.modeX64=int(1+vector%3)*0x10000;
            state.wetX63=vector%7?0x300000:0;state.dryY63=vector%3?0x600000:0x7fffff;
            state.feedbackY6A=int(vector%128)*32768;
            constexpr int rates[]{0x3e8000,0x400000,0x4406f7};
            constexpr int clocks[]{0,512,1024};
            context.rate484B5=rates[(test+vector/16)%3];context.rampYB48=clocks[(test+vector/8)%3];
            context.initial46D93=vector%64==0?1:0;context.event46D94=vector%17==0?1:0;
            const c::StaticStream::TimeClock clock{0,context.rate484B5,context.initial46D93,
                                                  context.event46D94,context.rampYB48};
            auto controls=state;
            // These are retained histories/current state, not receiver inputs.
            controls.history[0].input=123;controls.history[1].delayHigh=777;
            controls.currentY66=17;controls.targetX66=19;
            c::Stereo audio{};for(auto& lane:audio)for(auto& word:lane)word=sample();
            const auto input=audio;
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            const auto previous=stream->state();
            assert(stream->setTimeControls(controls,clock));
            assert(stream->setTimeControls(controls,clock));
            assert(stream->state().currentY66==previous.currentY66&&
                   stream->state().history[0].input==previous.history[0].input&&
                   stream->state().history[1].delayHigh==previous.history[1].delayHigh);
            // A complete upcoming footprint is checked before publication.
            auto unsafe=controls;unsafe.timeX65=0;
            auto initializing=clock;initializing.initial46D93=1;
            assert(!stream->setTimeControls(unsafe,initializing));
            auto invalid=clock;invalid.rate484B5=8388608;
            assert(!stream->setTimeControls(controls,invalid));
            std::array<int,64> mono{};assert(c::preamble(state,context,audio,mono));
            c::I right=2*c::I(state.currentY66)*state.rightY6B;
            if(right<0)right=c::I(state.currentY66)*c::unit;
            c::I left=2*c::I(state.currentY66)*state.rightY6B;
            if(left>0)left=c::I(state.currentY66)*c::unit;if(left<0)left=-left;
            moving+=c::ramp(state.history[0],right,0,0,context.rampYB48,state.stampY6F!=0).step!=0;
            assert(c::channel(*ring,state.history[0],right,0,0,context.rampYB48,state.feedbackY6A,
                              state.filter,state.stampY6F!=0,mono,audio[1]));
            assert(c::channel(*ring,state.history[1],left,0,0,context.rampYB48,state.feedbackY6A,
                              state.filter,state.stampY6F!=0,mono,audio[0]));
            ring->cursor=ring->index(c::I(ring->cursor)-64);state.stampY6F=0;
            for(unsigned frame=0;frame<64;++frame) {
                if(frame==37)*copy=*stream;
                const auto result=stream->step({{input[0][frame],input[1][frame]}});
                assert(result&&(*result)[0]==audio[0][frame]&&(*result)[1]==audio[1][frame]);
                if(frame>=37)assert(copy->step({{input[0][frame],input[1][frame]}})==result);
                if(frame==1)assert(!stream->setTimeControls(controls,clock));
                words+=2;
            }
            assert(stream->state().currentY66==state.currentY66&&stream->state().targetX66==state.targetX66);
            assert(stream->ring().words==ring->words&&stream->ring().cursor==ring->cursor);
            for(unsigned ch=0;ch<2;++ch) {
                const auto& a=stream->state().history[ch];const auto& b=state.history[ch];
                assert(a.delayHigh==b.delayHigh&&a.delayLow==b.delayLow&&a.input==b.input&&a.output==b.output);
            }
            allocation_probe::trackAllocations=false;
            assert(!allocation_probe::allocations);++visits;
        }
    }
    assert(visits==3072&&words==393216&&moving>2000);
    std::cout<<"PASS explicit-clock moving Classic sample projection visits="<<visits<<" audio_words="<<words
             <<" moving_right_ramps="<<moving<<", complete ring/history equality, repeated-boundary and odd-copy semantics, unsafe/midframe rejection, zero allocations\n";
}
