#pragma once
#include "ti2_oscillators.hpp"
namespace virion::ti2 {
// Controller33: P:$1B4-$1C1, $4FCA2-$4FCB5. Input is raw controller Q16.
inline int32_t oscillatorMixCoordinate(int32_t rawQ16) {
    auto expanded=int64_t(std::clamp(rawQ16,0,0x7f0000));
    if(expanded>=0x7e0000)expanded=2*expanded-0x7e0000;
    return int32_t(std::clamp(2*(expanded-0x400000),int64_t{-8388608},int64_t{8388607}));
}
inline std::array<int32_t,2> oscillatorMixAmplitudes(const OscillatorTables& t,int32_t rawQ16,int32_t level) {
    constexpr int64_t unit=int64_t{1}<<24;
    const auto coordinate=oscillatorMixCoordinate(rawQ16);const unsigned slope=coordinate<0?2:4;
    std::array<int32_t,2> result{};
    for(unsigned j=0;j<2;++j) {
        const auto gain=filterWord(int64_t(t.mixProfile[j])*unit+2*int64_t(coordinate)*t.mixProfile[slope+j]);
        result[j]=filterWord(2*int64_t(level)*gain);
    }
    return result;
}
// Adapt the recovered controls to the existing calibrated endpoint-volume scale.
// This does not reproduce the complete firmware ingress or modulation frontend.
inline std::array<double,2> oscillatorMixWeights(const OscillatorTables& t,int32_t rawQ16) {
    const auto amplitudes=oscillatorMixAmplitudes(t,rawQ16,0x1fffff);
    const auto endpoint=oscillatorMixAmplitudes(t,0,0x1fffff)[0];
    if(endpoint<=0)return {0,0};
    return {double(amplitudes[0])/endpoint,double(amplitudes[1])/endpoint};
}
} // namespace virion::ti2
