#pragma once
#include "ti2_tape_clock.hpp"
#include <array>
#include <optional>

namespace virion::ti2::effect_tempo {
// The original internal tempo receiver is shared by Classic Delay, Room and
// Tape. Resource rows remain authoritative at integer control coordinates;
// fractional coordinates execute the recovered settled 48-kHz receiver.
inline std::optional<unsigned> controlQ16(double bpm) noexcept {
    if(!(bpm>=63. && bpm<=190.))return {};
    return unsigned(std::llround((bpm-63.)*65536.));
}
inline std::optional<std::int32_t> word48k(
        const std::array<std::int32_t,128>& integerWords,unsigned control) noexcept {
    if(control>0x7f0000u)return {};
    const auto result=(control&0xffffu)
        ? tape_delay::settledTempoWord(63.+double(control)/65536.,48000.)
        : std::optional<std::int32_t>{integerWords[control>>16]};
    if(!result || *result<=0 || *result>0x7fffff)return {};
    return result;
}
} // namespace virion::ti2::effect_tempo
