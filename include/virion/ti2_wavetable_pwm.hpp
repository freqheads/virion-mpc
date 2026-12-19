#pragma once
#include "ti2_wavetable_phase.hpp"
namespace virion::ti2 {
// P:$124D lookup of the internal-detune spread curve uses raw <<16.
inline int32_t wavePWMDetuneControl(const OscillatorTables& tables,unsigned raw) {
    return oscillatorCurveWord(tables.spread,int32_t(std::min(raw,127u)*65536u));
}
// P:$13F5-$1401: rounded pitch offset for the first member of the pair.
inline int32_t wavePWMPitch(int32_t pitch,int32_t detune) {
    return waveRound(int64_t(pitch)*(int64_t{1}<<24)+2*int64_t(detune)*32768);
}
// P:$12D-$142, with the Wave PWM caller's scale and exponent controls.
inline int32_t wavePWMDetuneRatio(const OscillatorTables& tables,int32_t control) {
    constexpr int64_t unit=int64_t{1}<<24;
    const auto scaled=filterWord(2*int64_t(32768)*control);
    const auto coordinate=filterFloor(2*int64_t(scaled)*0x2aaaaa,262144);
    const auto exponent=filterFloor(coordinate,unit);
    const auto fraction=uint32_t(coordinate)&0xffffffu;
    const auto index=fraction>>18;const auto blend=int64_t(fraction&0x3ffffu)*64;
    auto value=int64_t(tables.exponential[index])*unit+blend*(tables.exponential[index+1]-tables.exponential[index]);
    const auto shift=10-exponent;
    value=shift>=0?filterFloor(value,int64_t{1}<<shift):value*(int64_t{1}<<(-shift));
    return filterWord(phaseAccumulator(value*256));
}
// P:$59094-$5909F. Phase coordinates wrap on the raw A1 transfer.
inline int32_t wavePWMWidth(int32_t width,int32_t drift) {
    return OscillatorRandom::wrap(int64_t(width)+0x800000-2*int64_t(drift));
}
// P:$59029-$59045: interpolate the shortest wrapped phase-offset difference.
struct WavePWMShift {
    int32_t previous=-8388608;
    int64_t coefficient=0,step=0;
    void begin(int32_t offset,unsigned frames=64) {
        constexpr int64_t unit=int64_t{1}<<24;
        const auto old=previous==-8388608?offset:previous;
        previous=offset;
        const auto delta=OscillatorRandom::wrap(int64_t(old)-offset);
        step=filterFloor(delta,frames);
        coefficient=-int64_t(old)*unit+int64_t(delta)*unit/frames;
    }
    int32_t sample(int32_t phase) {
        const auto result=phaseWord(int64_t(phase)*(int64_t{1}<<24)-coefficient);
        coefficient+=step*(int64_t{1}<<24);return result;
    }
};
// P:$59058-$59084: persistent detune phase, updated once per DSP vector.
struct WavePWMDrift {
    bool initialized=false;int32_t phase=0;
    int32_t advance(const OscillatorTables& tables,int32_t detune,int32_t increment,
                    OscillatorRandom& random,unsigned frames=64) {
        constexpr int64_t unit=int64_t{1}<<24;
        if(!initialized){phase=detune?random.advance():0;initialized=true;}
        const auto ratio=wavePWMDetuneRatio(tables,detune);
        const auto delta=(16*int64_t(ratio)*increment-int64_t(increment)*unit)*frames;
        phase=phaseWord(phaseAccumulator(int64_t(phase)*unit+delta));return phase;
    }
};
struct WavetablePWM {WavePWMShift shift;WavePWMDrift drift;bool active=false;};
// Wave PWM's constant -1 subtraction node ($12C9) then 1/sqrt(2) ($12A4).
// Keep both word transfers and roundings, including intermediate saturation.
inline int32_t wavePWMMix(int32_t first,int32_t second) {
    constexpr int64_t unit=int64_t{1}<<24;
    const auto difference=waveRound(int64_t(first)*unit-2*int64_t(second)*0x7fffff);
    return waveRound(2*int64_t(difference)*0x5a827a);
}
} // namespace virion::ti2
