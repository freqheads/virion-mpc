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
        assert(!expected->configure(mode,95,64,64,143.));
        assert(!expected->configure(mode,95,64,64,142.)); // no reentry after a live retune
        expected->reset();assert(expected->configure(mode,95,64,64,143.));
        assert(expected->process({.1,.2}));expected->leaveFixedDomain();
        assert(!expected->configure(mode,95,64,64,143.));
        expected->reset();assert(expected->configure(mode,95,64,64,143.));
        assert(!expected->configure(mode,95,64,64,142.5));
        auto absent=p;absent.hasRoomClock=false;expected->setPresets(absent);
        assert(!expected->configure(mode,95,64,64,142.));
    }
    std::cout<<"PASS static Classic ordinary/Expanded integration, 17 modes, tails, free-time null, odd copies, reset/resources/retune guards, no allocations\n";
}
