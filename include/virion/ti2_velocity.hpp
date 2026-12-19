#pragma once
#include "ti2_envelope_tables.hpp"
#include "ti2_oscillator_mix.hpp"
namespace virion::ti2 {
// P:$5047A-$50481, $238-$243, $1B9-$1BC and $1A8-$1B3.
// Depth uses the ordinary bipolar setter; velocity uses the MIDI-byte expansion u + u/128 + u/16384.
inline int32_t amplitudeVelocityWord(const EnvelopeTables& tables,unsigned rawDepth,unsigned rawVelocity) {
    if(rawVelocity==0)return 0; // MIDI velocity zero is note-off, not an active voice.
    constexpr int64_t unit=int64_t{1}<<24;
    const auto depth=oscillatorMixCoordinate(int32_t(std::min(rawDepth,127u)*65536u));
    const auto velocity=int32_t(std::min(rawVelocity,127u)*66052u);
    auto input=int64_t(0x7f0000-std::max(depth,0))*unit+2*int64_t(velocity)*depth;
    const auto high=filterWord(input);
    input+=int64_t(high)*((int64_t{1}<<17)+(int64_t{1}<<10));
    const auto expanded=filterWord(input);
    const auto index=int32_t(filterFloor(expanded,262144));
    const auto fraction=uint32_t(expanded)&0x3ffffu;
    // Inverse depth at velocity127 reaches the word immediately before the
    // table. Version3 preserves that original guard instead of indexing outside.
    const auto first=index<0?tables.velocityGuard:tables.sustain[unsigned(index)];
    const auto second=tables.sustain[unsigned(index+1)];
    const auto interpolated=int64_t(first)*unit+int64_t(fraction)*64*(second-first);
    const auto lookup=int64_t(filterWord(interpolated))*unit; // A->B word transfer drops lookup fraction.
    return filterWord(filterFloor(int64_t(expanded)*unit,4)+filterFloor(lookup,2)+filterFloor(lookup,4));
}
} // namespace virion::ti2
