#pragma once
#include "ti2_musical_clock.hpp"
#include "ti2_tape_delay_word.hpp"
#include <dsp_lab/runtime_division.hpp>
#include <cmath>
#include <limits>

namespace virion::ti2::tape_delay {
// P53F50/P53F62, with the settled internal-clock unity ratio. The fixed
// endpoint and rate expressions reproduce the authenticated 44.1/48 kHz
// loader words. Quantize the host BPM to the nearest original Q16 control
// value. This is the settled receiver, independent of MIDI clock tracking.
inline std::optional<std::int32_t> settledTempoWord(double bpm,double sampleRate) noexcept {
    if(!(bpm>=63. && bpm<=190.) ||
       (sampleRate!=44100. && sampleRate!=48000.))return {};
    const auto endpoint=[](std::int64_t value) {
        return std::int32_t(((std::int64_t{1}<<31)*value)/1000000);
    };
    const auto rate=std::int64_t(sampleRate);
    const auto rateWord=std::int32_t(((std::int64_t{1}<<17)*100000+rate/2)/rate);
    const auto raw=std::int32_t(std::llround((bpm-63.)*65536.));
    const auto coordinate=ti2_control_smooth::singleTempoCoordinate(raw,endpoint(63),endpoint(191));
    if(!coordinate)return {};
    const auto nominal=ti2_control_smooth::internalMusicalRate(*coordinate,rateWord,0x400000);
    if(!nominal)return {};
    const auto quotient=dsp_lab::runtime::nonRestoringDivide56x24(
        {std::uint64_t{1}<<39,false,false,false},*nominal,24);
    if(!quotient)return {};
    return std::int32_t(dsp_lab::sign_extend(quotient->accumulator&0xffffffu,24));
}

// Raw Time uses 0.6936 seconds for byte 127 in the host. Anchor a
// round-tripped authored value before converting live edits and modulation to Q16.
class FreeTimeControl {
public:
    static std::optional<FreeTimeControl> prepare(
        double seconds,unsigned ratio,double sampleRate) noexcept {
        if(!std::isfinite(seconds)||ratio>=ratios_.size()||
           (sampleRate!=44100.&&sampleRate!=48000.))return {};

        const auto rate=std::int64_t(sampleRate);
        const auto rateWord=Word((rate*(std::int64_t{1}<<23)+100000)/200000);
        double coordinate=seconds*coordinatesPerSecond_;
        if(seconds>=.001&&seconds<=timeRange_*(1.+carrierTolerance_)) {
            const auto raw=std::llround(seconds*(127./timeRange_));
            const double authored=std::max(.001,timeRange_*(raw/127.));
            if(raw<=127&&std::abs(seconds-authored)<=authored*carrierTolerance_)
                coordinate=double(raw*65536);
        }
        return FreeTimeControl{seconds,coordinate,rateWord,ratios_[ratio],128.*sampleRate};
    }

    const std::array<double,2>& targets(double seconds) noexcept {
        if(seconds==lastSeconds_)return targets_;
        lastSeconds_=seconds;
        const auto coordinate=Word(std::llround(std::clamp(
            baseCoordinate_+(seconds-baseSeconds_)*coordinatesPerSecond_,0.,double(0x7fffff))));
        const auto time=freeTimeWord(coordinate,rateWord_);
        for(unsigned channel=0;channel<2;++channel) {
            const auto target=std::max<Word>(196*128,rounded(2*I(time)*ratiosByChannel_[channel]));
            targets_[channel]=target/samplesPerSecondQ7_;
        }
        return targets_;
    }

private:
    FreeTimeControl(double baseSeconds,double baseCoordinate,Word rateWord,
                    std::array<Word,2> ratios,double samplesPerSecondQ7) noexcept
        : baseSeconds_(baseSeconds),baseCoordinate_(baseCoordinate),
          rateWord_(rateWord),ratiosByChannel_(ratios),samplesPerSecondQ7_(samplesPerSecondQ7) {}

    static constexpr double timeRange_=.6936;
    static constexpr double coordinatesPerSecond_=127.*65536./timeRange_;
    static constexpr double carrierTolerance_=4.*std::numeric_limits<float>::epsilon();
    static constexpr Word one_=0x7fffff,quarter_=0x200000;
    static constexpr std::array<std::array<Word,2>,7> ratios_{{
        {{quarter_,one_}},{{2*quarter_,one_}},{{3*quarter_,one_}},{{one_,one_}},
        {{one_,3*quarter_}},{{one_,2*quarter_}},{{one_,quarter_}}
    }};
    double baseSeconds_,baseCoordinate_;
    Word rateWord_;
    std::array<Word,2> ratiosByChannel_;
    double samplesPerSecondQ7_;
    double lastSeconds_=-1.;
    std::array<double,2> targets_{};
};
} // namespace virion::ti2::tape_delay
