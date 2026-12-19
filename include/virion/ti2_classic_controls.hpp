#pragma once
#include "ti2_oscillator_mix.hpp"
namespace virion::ti2 {
// P:$4FC5F/$4FC62 -> $1B9 normalize raw PW. The unmodulated duty curve
// is independently verified by a128-setting reference harmonic-amplitude sweep.
inline double classicPulseDuty(unsigned raw) {
    return 0.5-double(std::min(raw,127u)*66052u)/16777216.0;
}
// Bipolar working modulation moves in the opposite direction to physical duty.
// Native LFO timing and the remaining modulation frontend are approximate.
inline double classicPulseDepth(unsigned raw) {
    return -double(oscillatorMixCoordinate(int32_t(std::min(raw,127u)*65536u)))/16777216.0;
}
} // namespace virion::ti2
