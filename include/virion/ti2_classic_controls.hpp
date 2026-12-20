#pragma once
#include "ti2_oscillator_mix.hpp"
#include "ti2_wavetable_phase.hpp"
namespace virion::ti2 {
// P:$4FC5F/$4FC62 -> $1B9 normalize raw PW. The unmodulated duty curve
// is independently verified by a128-setting reference harmonic-amplitude sweep.
inline double classicPulseDuty(unsigned raw) {
    return 0.5 - double(std::min(raw, 127u) * 66052u) / 16777216.0;
}
// Bipolar working modulation moves in the opposite direction to physical duty.
// Native LFO timing and the remaining modulation frontend are approximate.
inline double classicPulseDepth(unsigned raw) {
    return -double(oscillatorMixCoordinate(int32_t(std::min(raw, 127u) * 65536u))) / 16777216.0;
}
// Raw source keyfollow21/31, including the original endpoint remap.
inline int32_t classicKeyfollowCorrection(unsigned raw) {
    raw = std::min(raw, 127u);
    const auto mapped = raw == 127 ? 128 : int(raw);
    return (mapped - 96) * 0x4000;
}
// Relative keyfollow correction for the generic classic DDS pitch path.
// Full stored-word rounding remains part of the separate raw-pitch frontend.
inline double classicKeyfollowSemitones(unsigned raw, unsigned note) {
    return double(classicKeyfollowCorrection(raw)) * (double(note) - 60.0) / 524288.0;
}
// Coarse source20/25 uses an original twelve-note remainder table. The caller
// supplies private table data; octave reduction itself contains no payload.
inline int32_t classicTuningWord(unsigned raw, const std::array<int32_t, 12> &remainderPitch) {
    const int n = int(std::clamp(raw, 16u, 112u)) - 64;
    const int octave = n >= 0 ? n / 12 : -((-n + 11) / 12);
    const unsigned remainder = unsigned(n - 12 * octave);
    return int32_t(2 * (int64_t(octave) * 12 * 65536 + remainderPitch[remainder]));
}
inline int64_t classicSourcePitch(int64_t commonPitch, int32_t tuningWord, int32_t keyfollow,
                                  int32_t noteWord) {
    return phaseAccumulator(commonPitch + 2 * int64_t(tuningWord) * 0x40000 +
                            2 * int64_t(keyfollow) * (int64_t(noteWord) - 0x3c0000));
}
struct ClassicPitchAttenuation {
    int64_t pitch;
    int32_t attenuation;
};
// Clamp and attenuation retain the full pitch fraction until the word transfer.
inline ClassicPitchAttenuation classicPitchAttenuation(int64_t accumulator) {
    constexpr int64_t unit = int64_t{1} << 24;
    const auto pitch = std::max(accumulator, 0xc000 * unit);
    const auto gain = std::max(int64_t{0}, (0xb8000 * unit - pitch) * 64);
    return {pitch, int32_t(std::min(int64_t{0x7fffff}, gain / unit))};
}
// P56711..1D / P5674B..57: convert the STORED source pitch word to
// advanced working pitch. Truncation happened before this shift, not after it.
inline int32_t advancedWorkingPitch(int32_t sourcePitch, int32_t rateFine, int32_t rateBase) {
    return int32_t(std::clamp(16 * (int64_t(sourcePitch) - 0x362d0) - rateFine + rateBase, int64_t{-0x800000},
                              int64_t{0x7fffff}));
}
} // namespace virion::ti2
