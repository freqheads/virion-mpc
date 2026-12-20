#include "virion/ti2_kernels.hpp"
#include "virion/ti2_oscillator_controls.hpp"
#include <cstdlib>
#include <iostream>

namespace {
void check(bool ok,const char* message) {
    if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
}
int main() {
    using namespace virion::ti2;
    check(quantize(2097152)==0 && quantize(6291456)==2,"positive half ties round to even");
    check(quantize(-2097152)==0 && quantize(-6291456)==-2,"negative half ties round to even");
    check(quantize(int64_t{8388607}*8388607)==8388607,"positive word saturation");
    check(quantize(int64_t{-8388608}*8388607)==-8388608,"negative word saturation");
    Cascade identity;identity.c[0]=identity.c[5]=4194304;
    for(int32_t x:{-8388608,-1,0,1,8388607})check(identity.step(x)==x,"S1-scaled cascade unity path");
    Cascade feedback;feedback.c[0]=feedback.c[3]=2097152;feedback.c[5]=4194304;
    check(feedback.step(1048576)==524288 && feedback.step(0)==262144,"signed-feedback impulse recurrence");
    constexpr int64_t unit=int64_t{1}<<24;
    EnvelopeState state{100*unit+3,0};
    check(stepEnvelope(state,1,103,0)==101 && state.level48==101*unit+3,"attack preserves fractional state");
    stepEnvelope(state,2,103,0);
    check(state.level48==103*unit && state.stage==1,"attack clamps target and advances stage");
    state={int64_t{0x400000}*unit+0x123456,7};
    check(stepEnvelope(state,-500,0,7)==4162304 && state.level48==int64_t{4162304}*unit+0x123456,
        "multiplicative decay retains low 24 bits");
    const auto held=state.level48;stepEnvelope(state,0,0,7);
    check(state.level48==held && state.stage==7,"zero coefficient holds complete state");
    state={unit,0};stepEnvelope(state,-8388608,0,7);
    check(state.level48==0 && state.stage==1,"negative path clamps at target");
    check(expandOscillatorControl(0)==0 && expandOscillatorControl(1)==0x10204 &&
        expandOscillatorControl(127)==0x7ffffc && expandOscillatorControl(128)==0x7ffffc,
        "advanced oscillator raw expansion preserves observed endpoints");
    check(oscillatorDensityControl(0,-1,0,1,0)==0 &&
        oscillatorDensityControl(1,-1,0,1,0)==0,"density clamps negative accumulators and preserves fractional products");
    check(oscillatorSpreadControl(0,-1,0,0,1,0,0)==-1,
        "spread preserves a negative fractional accumulator through floor transfer");
    check(oscillatorDensityControl(0x7fffff,0x7fffff,0x7fffff,0x7fffff,0x7fffff)==0x7fffff &&
        oscillatorSpreadControl(-8388608,-8388608,-8388608,-8388608,0x7fffff,0x7fffff,0x7fffff)==-8388608,
        "advanced oscillator controls saturate at signed word boundaries");
    std::cout<<"PASS: recovered kernel ties, saturation, histories, fractional state and target advancement; controlled DSP modes only\n";
}
