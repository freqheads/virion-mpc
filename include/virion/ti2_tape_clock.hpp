#pragma once
#include "ti2_musical_clock.hpp"
#include <dsp_lab/runtime_division.hpp>
#include <cmath>

namespace virion::ti2::tape_delay {
// P53F50/P53F62, with the settled internal-clock unity ratio. The fixed
// endpoint and rate expressions reproduce the authenticated 44.1/48 kHz
// loader words. Fractional host tempos and other rates have no admitted
// original control mapping here.
inline std::optional<std::int32_t> settledTempoWord(double bpm,double sampleRate) noexcept {
    if(!(bpm>=63. && bpm<=190.) || std::floor(bpm)!=bpm ||
       (sampleRate!=44100. && sampleRate!=48000.))return {};
    const auto endpoint=[](std::int64_t value) {
        return std::int32_t(((std::int64_t{1}<<31)*value)/1000000);
    };
    const auto rate=std::int64_t(sampleRate);
    const auto rateWord=std::int32_t(((std::int64_t{1}<<17)*100000+rate/2)/rate);
    const auto raw=(std::int32_t(bpm)-63)*65536;
    const auto coordinate=ti2_control_smooth::singleTempoCoordinate(raw,endpoint(63),endpoint(191));
    if(!coordinate)return {};
    const auto nominal=ti2_control_smooth::internalMusicalRate(*coordinate,rateWord,0x400000);
    if(!nominal)return {};
    const auto quotient=dsp_lab::runtime::nonRestoringDivide56x24(
        {std::uint64_t{1}<<39,false,false,false},*nominal,24);
    if(!quotient)return {};
    return std::int32_t(dsp_lab::sign_extend(quotient->accumulator&0xffffffu,24));
}
} // namespace virion::ti2::tape_delay
