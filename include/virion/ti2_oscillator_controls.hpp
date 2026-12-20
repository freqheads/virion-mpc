#pragma once
#include "ti2_filter.hpp"

namespace virion::ti2 {
// Mode-dependent advanced-oscillator control boundary. These are not a
// HyperSaw audio implementation or a claim about voice count/detune laws.
inline int32_t expandOscillatorControl(unsigned raw) {
    return static_cast<int32_t>(std::min(raw,127u)*66052u);
}
// P:$5671F-$56728: preserve both product fractions, clear a negative accumulator
// before transfer, then limit the signed 24-bit working density word.
inline int32_t oscillatorDensityControl(int32_t base,int32_t depth0,int32_t depth1,
    int32_t modulation0,int32_t modulation1) {
    const auto sum=int64_t(base)*(int64_t{1}<<24)+
        2*(int64_t(depth0)*modulation0+int64_t(depth1)*modulation1);
    return filterWord(std::max(int64_t{0},sum));
}
// P:$5672A-$56735: spread retains its signed value and all three modulation
// products until the final signed-word transfer. Inputs are signed 24-bit.
inline int32_t oscillatorSpreadControl(int32_t base,int32_t depth0,int32_t depth1,int32_t depth2,
    int32_t modulation0,int32_t modulation1,int32_t modulation2) {
    const auto sum=int64_t(base)*(int64_t{1}<<24)+
        2*(int64_t(depth0)*modulation0+int64_t(depth1)*modulation1+int64_t(depth2)*modulation2);
    return filterWord(sum);
}
} // namespace virion::ti2
