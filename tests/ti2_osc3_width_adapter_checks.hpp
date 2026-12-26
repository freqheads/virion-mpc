#pragma once
#include "../include/virion/patch_equal.hpp"
#include <iostream>
#include <memory>
#include <stdexcept>

namespace osc3_width_regression {
namespace {
unsigned checks=0;
void check(bool ok,const char* label){++checks;if(!ok)throw std::runtime_error(label);}
void load(Virion& plugin,const virion::Patch& patch) {
    const auto values=valuesForPatch(patch);
    Virion::ChoiceRestoreScope scope(plugin);
    for(int index=0;index<kParamCount;++index)plugin.set(index,values[size_t(index)]);
}
}
inline int run() {
    try {
        auto plugin=std::make_unique<Virion>(false,false);
        std::array<float,128> left{},right{};float* outputs[]{left.data(),right.data()};
        mpc::ProcessContext ctx{};ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
        for(unsigned flags=0;flags<4;++flags)for(unsigned pending=0;pending<2;++pending)
        for(unsigned edit=0;edit<2;++edit) {
            virion::Patch p;p.oscillator3=virion::Waveform::pulse;
            p.pulseWidth=.35;p.pulseWidth2=.25;
            p.ti2ClassicPulseWidth=(flags&1)!=0;p.ti2OscillatorMix=(flags&2)!=0;
            load(*plugin,p);plugin->prepare(48000,128);plugin->process(ctx);
            const int handle=edit?kClassicDualParameters[2]:kClassicUIWidthParameters[2];
            plugin->set(handle,edit?.5f:80.f);
            std::vector<uint8_t> state;
            if(pending)state=plugin->internalSaveState();
            plugin->process(ctx);
            const auto after=plugin->audiblePatch();
            check(after.oscillator3==virion::Waveform::classic,"width edit preserves Classic promotion");
            check(after.ti2ClassicPulseWidth,"edit enables narrow duty");
            check(std::abs(after.classicShapes[2]-1)<1e-6,"Pulse endpoint retained on promotion");
            const bool second=p.ti2OscillatorMix;
            const double expected=edit?.25:.2;
            check(std::abs((second?after.pulseWidth2:after.pulseWidth)-expected)<1e-6,"effective target receives width edit");
            check(std::abs((second?after.pulseWidth:after.pulseWidth2)-(second?.35:.25))<1e-6,"other width remains independent");
            if(pending) {
                check(plugin->internalLoadState(state.data(),state.size()),"pending edit state loads");
                plugin->reset();plugin->process(ctx);
                check(virion::samePatch(after,plugin->audiblePatch()),"save-before-process projects same effective target");
            }
            state=plugin->internalSaveState();
            check(plugin->internalLoadState(state.data(),state.size()),"settled state loads");
            plugin->reset();plugin->process(ctx);
            check(virion::samePatch(after,plugin->audiblePatch()),"effective width survives settled state");
        }
        virion::WavetableLibrary tables;virion::ClassicWaveLibrary classics;
        for(unsigned flags=0;flags<4;++flags)for(auto wave:{virion::Waveform::pulse,virion::Waveform::classic}) {
            virion::Patch p;p.oscillator3=wave;p.classicShapes[2]=1;
            p.ti2ClassicPulseWidth=(flags&1)!=0;p.ti2OscillatorMix=(flags&2)!=0;
            p.pulseWidth=.35;p.pulseWidth2=.75;
            const auto a=virion_native_graph::inputs(p,2,48000,120);
            const auto first=virion_visual::wave(p,2,.4,tables,classics);
            auto q=p;q.pulseWidth=.45;
            const bool second=flags==3;
            check((a==virion_native_graph::inputs(q,2,48000,120))==second,"PW1 cache invalidation follows routing");
            check((first==virion_visual::wave(q,2,.4,tables,classics))==second,"PW1 preview follows routing");
            q=p;q.pulseWidth2=.25;
            check((a!=virion_native_graph::inputs(q,2,48000,120))==second,"PW2 cache invalidation follows routing");
            check((first!=virion_visual::wave(q,2,.4,tables,classics))==second,"PW2 preview follows routing");
        }
        std::cout<<"{\"checks\":"<<checks<<",\"errors\":0,\"schema_count\":"<<kParamCount<<"}\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}

} // namespace osc3_width_regression
