#include "virion/ti2_classic_delay_static.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>

namespace c=virion::ti2::classic_delay;
static std::uint32_t seed=0x6d26b801;
static int sample() {
    seed=1664525u*seed+1013904223u;
    return int(seed&0xffffffu)-0x800000;
}
int main() {
    std::uint64_t words=0;
    for(unsigned test=0;test<12;++test) {
        auto original=std::make_unique<c::Ring>();original->cursor=test%2;
        for(auto& value:original->words)value=sample();
        c::State state;state.modeX64=0x10000;state.stampY6F=1;
        state.timeX65=state.targetX66=state.currentY66=0x100000+int(test)*0x70000;
        state.maximumY65=0x7f0000;
        constexpr int ratios[]{0x7fffff,0x400000,-0x400000,0x2aaaab,-0x555555,0};
        state.rightY6B=ratios[test%6];state.wetX63=0x300000;
        state.dryY63=test%2?0x600000:0x7fffff;
        state.feedbackY6A=int(test)*0x90000;
        state.filter={0x180000,0x100000,0x100000};
        auto stream=std::make_unique<c::StaticStream>();
        if(!state.rightY6B) {assert(!stream->restore(*original,state));continue;}
        assert(stream->restore(*original,state));
        c::Context context{1,0x400000,0,0,0,1024,0,4,{}};
        auto copied=std::make_unique<c::StaticStream>(*stream);
        for(unsigned vector=0;vector<512;++vector) {
            c::Stereo audio{};for(auto& lane:audio)for(auto& value:lane)value=sample();
            const auto input=audio;
            std::array<int,64> mono{};
            assert(c::preamble(state,context,audio,mono));
            c::I right=2*c::I(state.currentY66)*state.rightY6B;
            if(right<0)right=c::I(state.currentY66)*c::unit;
            c::I left=2*c::I(state.currentY66)*state.rightY6B;
            if(left>0)left=c::I(state.currentY66)*c::unit;
            if(left<0)left=-left;
            assert(c::channel(*original,state.history[0],right,0,0,1024,state.feedbackY6A,
                              state.filter,state.stampY6F!=0,mono,audio[1]));
            assert(c::channel(*original,state.history[1],left,0,0,1024,state.feedbackY6A,
                              state.filter,state.stampY6F!=0,mono,audio[0]));
            original->cursor=original->index(c::I(original->cursor)-64);state.stampY6F=0;
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            for(unsigned frame=0;frame<64;++frame) {
                const std::array<int,2> in{{input[0][frame],input[1][frame]}};
                const auto result=stream->step(in),copy=copied->step(in);
                assert(result && copy && *result==*copy);
                assert((*result)[0]==audio[0][frame] && (*result)[1]==audio[1][frame]);
                words+=2;
            }
            allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
            assert(stream->index()==0 && stream->ring().words==original->words && stream->ring().cursor==original->cursor);
            for(unsigned i=0;i<2;++i) {
                const auto& a=stream->state().history[i];const auto& b=state.history[i];
                assert(a.delayHigh==b.delayHigh && a.delayLow==b.delayLow && a.input==b.input && a.output==b.output);
            }
        }
        auto invalid=state;invalid.depthX69=1;assert(!stream->restore(*original,invalid));
        invalid=state;invalid.currentY66--;assert(!stream->restore(*original,invalid));
        invalid=state;invalid.modeX64=-1;assert(!stream->restore(*original,invalid));
        invalid=state;invalid.currentY66=invalid.targetX66=0;invalid.stampY6F=1;
        assert(!stream->restore(*original,invalid));
    }
    std::cout<<"PASS fixed Classic shared-ring interleaving: "<<words<<" exact audio words, complete ring/history, copies, guards and no allocations\n";
}
