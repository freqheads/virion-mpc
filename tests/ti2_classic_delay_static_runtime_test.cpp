#include "virion/effects.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>

namespace c=virion::ti2::classic_delay;
#include "ti2_classic_delay_static_fixture.hpp"
using namespace classic_delay_static_fixture;

int main() {
    const auto p=presets();const auto f=filters();const auto sustain=curve();
    for(const bool expanded:{false,true})for(unsigned mode=6;mode<=22;++mode) {
        auto fx=std::make_unique<virion::Effects>();fx->prepare(48000.);
        fx->setPresets(p);assert(fx->setTI2WaveShaperTables(f));fx->setTI2SendCurve(&sustain);
        const auto s=settings(mode,expanded);fx->setSettings(s,142.,true,true);
        auto expected=std::make_unique<c::StaticRuntime>();expected->setPresets(p);
        expected->setFilterTables(f);expected->setSendCurve(&sustain);
        assert(expected->configure(mode,95,64,64,142.));
        bool wet=false;
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<40000;++i) {
            const virion::Stereo in{i<5000?.08*std::sin(.071*i):0.,i<5000?.05*std::cos(.039*i):0.};
            const auto want=expected->process(in);assert(want);
            const auto actual=fx->process(in);
            assert(actual.left==want->left && actual.right==want->right);
            wet|=i>10000&&(actual.left!=0. || actual.right!=0.);
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
        assert(wet && fx->ti2StaticClassicDelayRuntime().started());
        auto unchanged=std::make_unique<virion::Effects>(*fx);
        auto edit=s;edit.delaySeconds=1.234;fx->setSettings(edit,142.,true,true);
        for(unsigned i=0;i<1000;++i) {
            const auto a=fx->process({.03,-.02}),b=unchanged->process({.03,-.02});
            assert(a.left==b.left && a.right==b.right);
        }
        auto copy=std::make_unique<c::StaticRuntime>(*expected);
        for(unsigned i=0;i<777;++i) {
            const virion::Stereo in{.01*std::sin(i),-.03};
            const auto a=expected->process(in),b=copy->process(in);assert(a && b && a->left==b->left && a->right==b->right);
        }
        // These two authored integer rows are identical. A host tempo edit
        // that leaves the real target unchanged must preserve the native ring.
        assert(expected->configure(mode,95,64,64,143.));
        for(unsigned i=0;i<73;++i) {
            const auto a=expected->process({.01,-.02}),b=copy->process({.01,-.02});
            assert(a&&b&&a->left==b->left&&a->right==b->right);
        }
        assert(expected->stream()->ring().words==copy->stream()->ring().words);
        assert(!expected->configure(mode,95,64,64,142.5));
        assert(!expected->configure(mode,95,64,64,142.)); // no reentry after a live retune
        expected->reset();assert(expected->configure(mode,95,64,64,143.));
        assert(expected->process({.1,.2}));expected->leaveFixedDomain();
        assert(!expected->configure(mode,95,64,64,143.));
        expected->reset();assert(expected->configure(mode,95,64,64,143.));
        assert(expected->configure(mode,95,64,64,142.5)); // native fractional cold start
        assert(expected->process({.1,.2}));
        assert(!expected->configure(mode,95,64,64,142.25)); // warm retune remains separate
        auto absent=p;absent.hasRoomClock=false;expected->setPresets(absent);
        assert(!expected->configure(mode,95,64,64,142.));
    }
    for(const bool expanded:{false,true})for(unsigned mode:{6u,14u,22u}) {
        auto fx=std::make_unique<virion::Effects>();fx->prepare(48000.);
        fx->setPresets(p);assert(fx->setTI2WaveShaperTables(f));fx->setTI2SendCurve(&sustain);
        auto settings=classic_delay_static_fixture::settings(mode,expanded);fx->setSettings(settings,142.,true,true);
        c::Resources res;res.mix=sustain;res.modes=p.sharedDelayRecords;
        std::copy_n(p.roomColorCurve.begin(),64,res.filter.begin());
        c::State state;int release=0;
        assert(c::mode(state,res,int(mode*65536),release)==c::Status::applied);
        assert(c::mix(state,res,95*65536)&&c::feedback(state,64*65536)&&c::color(state,res,64*65536,f.voiceSaturationRateCompensation[1]));
        c::Context context;context.enabled46D91=1;context.tempo1F75=p.roomTempo48k[142-63];context.rampYB48=1024;
        state.stampY6F=1;assert(c::updateTime(state,context));
        auto ring=std::make_unique<c::Ring>();c::Stereo expected{};
        struct Edit {unsigned frame,mix,feedback,color;};
        constexpr Edit edits[]{{73,31,64,64},{95,127,0,127},{127,127,64,0},{191,95,64,64},
            {2000,0,64,64},{17100,0,64,0},{17201,0,64,127},{17343,0,64,64},{40000,95,64,64}};
        unsigned edit=0,mix=95,feedback=64,color=64;bool tail=false;
        const auto input=[](unsigned i){return virion::Stereo{i<1024?.08*std::sin(.071*i):0.,i<1024?.05*std::cos(.039*i):0.};};
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<41216;++i) {
            if(edit<std::size(edits)&&i==edits[edit].frame) {
                mix=edits[edit].mix;feedback=edits[edit].feedback;color=edits[edit].color;++edit;
                settings.delayMix=mix/127.;settings.delayFeedback=.95*feedback/127.;settings.delayColor=(int(color)-64)/64.;
                fx->setSettings(settings,142.,true,true);
            }
            if(i%64==0) {
                assert(c::mix(state,res,int(mix*65536))&&c::feedback(state,int(feedback*65536))&&
                    c::color(state,res,int(color*65536),f.voiceSaturationRateCompensation[1]));
                for(unsigned j=0;j<64;++j){const auto in=input(i+j);expected[0][j]=int(std::llround(in.left*8388608.));expected[1][j]=int(std::llround(in.right*8388608.));}
                std::array<int,64> mono{};assert(c::preamble(state,context,expected,mono));
                c::I right=2*c::I(state.currentY66)*state.rightY6B;if(right<0)right=c::I(state.currentY66)*c::unit;
                c::I left=2*c::I(state.currentY66)*state.rightY6B;if(left>0)left=c::I(state.currentY66)*c::unit;if(left<0)left=-left;
                assert(c::channel(*ring,state.history[0],right,0,0,1024,state.feedbackY6A,state.filter,state.stampY6F!=0,mono,expected[1]));
                assert(c::channel(*ring,state.history[1],left,0,0,1024,state.feedbackY6A,state.filter,state.stampY6F!=0,mono,expected[0]));
                ring->cursor=ring->index(c::I(ring->cursor)-64);state.stampY6F=0;
            }
            const auto out=fx->process(input(i));
            assert(out.left==expected[0][i%64]/8388608.&&out.right==expected[1][i%64]/8388608.);
            if(i>=2000&&i<40000)tail|=out.left!=0.||out.right!=0.;
            if(i%64==63) {
                const auto* active=fx->ti2StaticClassicDelayRuntime().stream();assert(active&&active->ready());
                assert(active->ring().words==ring->words&&active->ring().cursor==ring->cursor);
                assert(active->state().wetX63==state.wetX63&&active->state().dryY63==state.dryY63&&active->state().feedbackY6A==state.feedbackY6A);
                for(unsigned ch=0;ch<2;++ch){const auto& a=active->state().history[ch];const auto& b=state.history[ch];assert(a.delayHigh==b.delayHigh&&a.delayLow==b.delayLow&&a.input==b.input&&a.output==b.output);}
            }
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&tail&&edit==std::size(edits));
        // A snapshot taken while a new visit is pending preserves the queued
        // receiver words, current sample position, and independent ring.
        settings.delayMix=31./127.;fx->setSettings(settings,142.,true,true);fx->process({.01,-.02});
        settings.delayColor=1.;fx->setSettings(settings,142.,true,true);fx->process({.03,.01});
        auto copy=std::make_unique<virion::Effects>(*fx);
        for(unsigned i=0;i<191;++i){const auto a=fx->process({.03,-.02}),b=copy->process({.03,-.02});assert(a.left==b.left&&a.right==b.right);}
    }
    std::cout<<"PASS static Classic ordinary/Expanded integration, 17 modes, tails, free-time null, odd copies, reset/resources/retune guards, live Send/feedback/Color and zero-Send tails, queued copies, no allocations\n";
}
