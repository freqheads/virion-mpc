#pragma once
#include "virion/effects_common.hpp"
#include "virion/ti2_distortion_classic_controls.hpp"
#include "virion/ti2_main_graph_plan.hpp"
#include "virion/ti2_distortion_parameters.hpp"
#include "allocation_probe.hpp"
#include <cassert>

// Synthetic native contract inputs, never an original TI2 resource or fidelity
// fixture. Explicit command-line resources still run the original-data cohorts.
namespace distortion_native_fixture {
namespace c=virion::ti2::distortion_classic_word;
// The retained software bit must change neither native samples nor graph
// lifetime, including edits inside a 64-word vector. Real selector Off still
// owns retirement, and explicitly legacy data still owns its old switch.
template<class Runtime,class Tables>inline void nativeBypass(const Tables& tables) {
    unsigned exercised=0;
    for(unsigned selector=1;selector<=25;++selector) {
        virion::EffectsSettings fx;fx.distortionType=std::uint8_t(selector);
        assert(virion::ti2::distortion_parameters::setParameters(fx,64,96,32,100,64,64));
        if(!Runtime::selected(fx))continue;
        Runtime reference,retained;
        for(auto* runtime:{&reference,&retained}) {runtime->prepare(48000);assert(runtime->setTables(&tables));}
        if(!reference.supports(fx,false))continue;
        ++exercised;
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<513;++i) {
            if(i%73==0)assert(virion::ti2::distortion_parameters::setParameters(fx,64,(i/73)%2?0:96,32,100,64,64));
            std::array<double,128> matrix{};
            matrix[95]=(i/67)%2?.125:-.125;matrix[127]=(i/71)%2?.125:-.125;
            fx.distortionEnabled=true;reference.setBase(fx,false);reference.setMatrix(matrix);
            fx.distortionEnabled=(i/17)%2!=0;retained.setBase(fx,false);retained.setMatrix(matrix);
            assert(retained.selected() && retained.supports(fx,false));
            const virion::Stereo input{(int(i%31)-15)/64.,(int(i%23)-11)/64.};
            const auto a=reference.process(input),b=retained.process(input);
            assert(a&&b&&a->left==b->left&&a->right==b->right);
        }
        allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
        assert(virion::ti2::distortion_parameters::setParameters(fx,64,96,32,100,64,64));
        fx.distortionEnabled=false;
        Runtime missing;missing.prepare(48000);missing.setBase(fx,false);
        assert(missing.selected() && !missing.supports(fx,false) && !missing.process({.125,-.25}));
        retained.prepare(44100);retained.setBase(fx,false);
        assert(!retained.supports(fx,false)&&!retained.process({.125,-.25}));
        retained.prepare(48000);retained.setBase(fx,true);
        assert(!retained.supports(fx,true)&&!retained.process({.125,-.25}));
        fx.distortionType=0;retained.setBase(fx,false);
        assert(!retained.selected()&&!retained.started());
        fx.distortionType=std::uint8_t(selector);fx.ti2DistortionRawValid=false;
        retained.setBase(fx,false);assert(!retained.selected()&&!retained.started());
    }
    assert(exercised);
}
inline c::Resources legacy() {
    c::Resources r;
    for(unsigned row=0;row<4;++row)for(unsigned i=0;i<1026;++i) {
        r.curve[row][i]=(int(i)-512)*4096;r.initialized[row][i]=1;
    }
    r.drive.fill(0x400000);for(auto& row:r.gain)row.fill(0x400000);
    return r;
}
inline c::ControlResources controls() {
    c::ControlResources r;
    for(unsigned i=0;i<129;++i){r.firstOrder.curve[i]=0x400000;r.firstOrder.curve[i+129]=0x200000;}
    r.firstOrder.rateWords={0,1};r.denominator.rateWords={0,1};
    r.denominator.resonance.fill(-0x100000);r.denominator.frequency.fill(0x200000);
    r.exponential.fill(0x400000);r.half=0x400000;r.frequencyBase=0x200000;r.frequencyScale=0x100000;
    r.highcutLow=0x100000;r.highcutHigh=0x600000;r.resonance=0x100000;
    return r;
}
inline virion::ti2::main_graph::Plan plan(unsigned selector) {
    namespace mg=virion::ti2::main_graph;
    mg::Plan result;result.owner=67;result.generation=1;
    for(unsigned i=0;i<7;++i) {
        auto& s=result.selections[i];s.module=mg::Module(i);s.selector=i==2?selector:i==5?1:0;
        auto& p=s.choice;p.wrapper=0x51000+i*16;p.body=i==2?0x56b80:i==4?0x57346:i==5?0x5de2d:0x52000+i*16;
        p.empty=i==0||i==1||i==3||i==6;p.portCount=i==0||i==6?6:i==2?2:4;
        for(unsigned j=0;j<p.portCount;++j)p.ports[j]=(j<2?0x980000u:0xa80000u)|(p.empty||i==4?0:p.body+j);
    }
    return result;
}
}
