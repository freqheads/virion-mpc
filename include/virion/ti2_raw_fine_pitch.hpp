#pragma once
#include "ti2_pitch_controls.hpp"
namespace virion::ti2 {
struct HighFineGuards {
    unsigned rate = 48000, lanes = 1, fineRaw = 0, fmRaw = 0, syncRaw = 0;
    double nativeDetune = 0;
};
// The Engine's installed oscillator tables and sanitized raw control have already
// passed range and monotonicity checks.
inline int64_t fineDetuneCoefficientFromValidatedTables(const OscillatorTables& tables,unsigned raw) noexcept {
    const unsigned index=raw>>4,fraction=raw&15;
    const int64_t low=tables.fineDetuneCurve[index],high=tables.fineDetuneCurve[index+1];
    return (16*low+(high-low)*fraction)>>4;
}
// Resource-derived low/high regime. Share the exact lookup with the runtime;
// a raw-number cutoff would be valid only for one private resource cohort.
inline bool fineDetuneCoefficient(const OscillatorTables& tables, unsigned raw,
                                  int64_t& coefficient) noexcept {
    if (raw > 127 || tables.fineDetuneCurve.front() != 0) return false;
    for (unsigned i = 0; i < tables.fineDetuneCurve.size(); ++i)
        if (tables.fineDetuneCurve[i] < 0 || tables.fineDetuneCurve[i] > 0x7fffff ||
            (i && tables.fineDetuneCurve[i] < tables.fineDetuneCurve[i - 1])) return false;
    coefficient=fineDetuneCoefficientFromValidatedTables(tables,raw);
    return true;
}
namespace fine_pitch_detail {
inline bool supported(const RawPitchInputs& input, const HighFineGuards& guards) {
    if (guards.rate != 48000 || guards.lanes != 1 || guards.fineRaw > 127 ||
        guards.fmRaw || guards.syncRaw || input.unisonIndex ||
        !std::isfinite(guards.nativeDetune) ||
        std::abs(guards.nativeDetune - 100.0 * double(guards.fineRaw) / 127.0) > 1e-10)
        return false;
    return input.commonOffset == 0 && input.sourceOffset[0] == 0 && input.sourceOffset[1] == 0;
}
// Caller validates controls. Fine0 retains the unmodified raw-pitch path.
inline bool prepare(const OscillatorTables& tables, const RawPitchInputs& input,
                    const HighFineGuards& guards, int32_t suppliedD, bool highOnly,
                    RawPitchFrame& output) {
    RawPitchFrame result;
    if (!prepareRawPitch(tables, input, result)) return false;
    if (!guards.fineRaw) { output = result; return true; }
    int64_t coefficient = 0;
    if (!fineDetuneCoefficient(tables, guards.fineRaw, coefficient)) return false;
    if (highOnly && coefficient <= 0x300000) return false;
    // The original high-coefficient supplier bypasses state evolution and
    // supplies zero. The lower branch consumes a separately produced quarter.
    const int32_t d = coefficient > 0x300000 ? 0 : suppliedD;
    constexpr int64_t unit = int64_t{1} << 24;
    ClassicRawControls raw;
    raw.midiNote = input.note; raw.transpose = input.transposeWord;
    raw.driftAmount = int32_t(filterFloor(input.allocationWord, 4));
    const auto multiplier = ClassicSpectralVoice::noteScale(raw, tables);
    const auto common = std::max(int64_t{0xc000} * unit,
        ClassicSpectralVoice::commonPitch(raw, tables) + int64_t(input.transposeWord) * (int64_t{1} << 19));
    const int64_t fine = 2 * coefficient * multiplier;
    const int64_t accumulator = filterFloor(common, unit) * unit + fine +
        2 * filterFloor(fine, unit) * (int64_t(raw.driftAmount) + d);
    const auto pitch = classicPitchAttenuation(classicSourcePitch(accumulator,
        classicTuningWord(input.coarse[1], tables.classicCoarseTune),
        classicKeyfollowCorrection(input.keyfollow[1]), int32_t(input.note * 65536u)));
    result.source[1] = filterWord(pitch.pitch); result.attenuation[1] = pitch.attenuation;
    result.advanced[1] = advancedWorkingPitch(result.source[1], tables.classicProfile[0], tables.advancedPitchOffset);
    output = result;
    return true;
}
} // namespace fine_pitch_detail
// Caller supplies validated raw resources. D is explicit, never clocked here. It is
// the signed quarter of the source's evolving 24-bit state, not a fitted offset.
// A caller needs independent state/lifecycle/timing evidence for audible use.
inline bool prepareRawFinePitchWithD(const OscillatorTables& tables,
                                    const RawPitchInputs& input,
                                    const HighFineGuards& guards,
                                    int32_t suppliedD, RawPitchFrame& output) {
    if (!fine_pitch_detail::supported(input, guards) ||
        suppliedD < -0x200000 || suppliedD > 0x1fffff) return false;
    if (tables.fineDetuneCurve.front() != 0) return false;
    for (unsigned i = 0; i < tables.fineDetuneCurve.size(); ++i)
        if (tables.fineDetuneCurve[i] < 0 || tables.fineDetuneCurve[i] > 0x7fffff ||
            (i && tables.fineDetuneCurve[i] < tables.fineDetuneCurve[i - 1])) return false;
    return fine_pitch_detail::prepare(tables, input, guards, suppliedD, false, output);
}
} // namespace virion::ti2
