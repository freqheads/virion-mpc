#pragma once
#include "ti2_pitch_controls.hpp"
#include "ti2_high_fine_pitch.hpp"

namespace virion::ti2 {
// SOURCE-local raw BASE controls only. Offsets in the caller's existing DDS
// increment (fine, bend, modulation, user transpose) are intentionally absent.
// Multiply that increment by the returned ratio; do not replace it. Fine tuning
// remains the caller's approximation unless a separate fine profile is enabled.
struct ClassicBasePitchInputs {
    unsigned note = 69, coarse = 64, keyfollow = 96, transpose = 64;
    int32_t allocationWord = 0;
};

// Consumed fields only: unrelated advanced/wavetable resources are irrelevant.
inline bool classicBasePitchTablesSupported(const OscillatorTables& t) {
    if (!t.hasRawPitch || !t.hasClassicPitch || t.classicProfile[0] < -0x800000 ||
        t.classicProfile[0] > 0x7fffff) return false;
    for (unsigned i : {1u, 2u})
        if (t.classicProfile[i] < 0 || t.classicProfile[i] > 0x7fffff) return false;
    for (auto value : t.noteScaleExtended)
        if (value <= 0 || value > 0x7fffff) return false;
    if (t.classicCoarseTune[0] != 0) return false;
    for (unsigned i = 1; i < 12; ++i)
        if (t.classicCoarseTune[i] < t.classicCoarseTune[i - 1] ||
            t.classicCoarseTune[i] >= 0xc0000) return false;
    return true;
}

// source is zero-based: source2 transfers the common WORD before local tuning.
// No advanced working-pitch converter is used. Stored SOURCE words represent
// 4096 units/semitone. The physical anchor is MIDI69=440Hz with coarse64,
// keyfollow96, transpose64 and allocation0 through the SAME frontend.
// Caller owns ordinary-classic/singleton/48k/resource/keyfollow/coupled guards.
// Invalid controls, consumed tables or note-table coordinates leave ratio intact.
inline bool classicBasePitchRatio(const OscillatorTables& tables,
                                  const ClassicBasePitchInputs& input,
                                  unsigned source, double& ratio) {
    if (source > 1 || input.note > 127 || input.coarse > 127 || input.keyfollow > 127 ||
        input.transpose > 127 || input.allocationWord < -0x800000 ||
        input.allocationWord > 0x7fffff || !classicBasePitchTablesSupported(tables)) return false;
    const auto transpose = rawTransposeWord(input.transpose);
    if (!rawPitchProfileSupports(tables, input.note, transpose) ||
        !rawPitchProfileSupports(tables, 69, 0)) return false;
    const auto stored = [&](const ClassicBasePitchInputs& in) {
        constexpr int64_t unit = int64_t{1} << 24;
        ClassicRawControls raw;
        raw.midiNote = in.note;
        raw.transpose = rawTransposeWord(in.transpose);
        raw.driftAmount = int32_t(filterFloor(in.allocationWord, 4));
        auto common = std::max(int64_t{0xc000} * unit,
            ClassicSpectralVoice::commonPitch(raw, tables) + int64_t(raw.transpose) * (int64_t{1} << 19));
        if (source == 1) common = filterFloor(common, unit) * unit;
        return filterWord(classicPitchAttenuation(classicSourcePitch(common,
            classicTuningWord(in.coarse, tables.classicCoarseTune),
            classicKeyfollowCorrection(in.keyfollow), int32_t(in.note * 65536u))).pitch);
    };
    const auto anchor = stored(ClassicBasePitchInputs{});
    const double physical = double(int64_t(stored(input)) - anchor) / 4096.0;
    const double legacy = double(input.note) - 69 + (int(input.coarse) - 64) +
        (int(input.transpose) - 64) + classicKeyfollowSemitones(input.keyfollow, input.note);
    const auto result = std::exp2((physical - legacy) / 12.0);
    if (!std::isfinite(result) || result <= 0) return false;
    ratio = result;
    return true;
}

// SOURCE2 interval adapters for the independently recovered fine producer.
// Apply AFTER the base correction, only to ordinary classic source2. Its generic
// DDS increment already contains nativeDetune in cents; replace that interval
// with the SOURCE-word difference (4096 units/semitone). No advanced clock
// conversion is involved. The caller owns ordinary mode/FM/coupled guards.
// Unsaturated attenuation deliberately falls through unchanged. The explicit-D
// interface owns no evolving state, supplier calls, clock or lifecycle policy.
namespace classic_fine_detail {
inline bool intervalRatio(const OscillatorTables& tables, const RawPitchInputs& input,
                          const HighFineGuards& guards, bool explicitD, int32_t suppliedD,
                          double& ratio) {
    if (!classicBasePitchTablesSupported(tables) || input.unisonDetune > 127 ||
        input.allocationWord < -0x800000 || input.allocationWord > 0x7fffff)
        return false;
    for (unsigned i = 0; i < 2; ++i)
        if (input.coarse[i] > 127 || input.keyfollow[i] > 127) return false;
    for (auto word : tables.fineDetuneCurve)
        if (word < 0 || word > 0x7fffff) return false;
    RawPitchFrame base, high;
    if (!prepareRawPitch(tables, input, base) ||
        !(explicitD ? prepareRawFinePitchWithD(tables, input, guards, suppliedD, high) :
            prepareHighFine(tables, input, guards, high)) ||
        base.attenuation[1] != 0x7fffff || high.attenuation[1] != 0x7fffff)
        return false;
    const double semitones = double(int64_t(high.source[1]) - base.source[1]) / 4096.0;
    const double result = std::exp2((semitones - guards.nativeDetune / 100.0) / 12.0);
    if (!std::isfinite(result) || result <= 0) return false;
    ratio = result;
    return true;
}
} // namespace classic_fine_detail
inline bool classicHighFinePitchRatio(const OscillatorTables& tables,
                                     const RawPitchInputs& input,
                                     const HighFineGuards& guards,
                                     double& ratio) {
    return classic_fine_detail::intervalRatio(tables, input, guards, false, 0, ratio);
}
// Static BASE diagnostic, deliberately omitting the evolving lower-fine D
// term. This is not an initializer or a substitute for its state/clock model.
inline bool classicFineBasePitchRatio(const OscillatorTables& tables,
                                     const RawPitchInputs& input,
                                     const HighFineGuards& guards,
                                     double& ratio) {
    return classic_fine_detail::intervalRatio(tables, input, guards, true, 0, ratio);
}
// D is the freshly committed signed quarter from the separately owned retained
// state, held between admissions. Raw0 remains identity; the recovered high
// coefficient branch ignores D. Apply after the Classic base correction and
// before any unsupported native KeyFollow override. The caller owns the scope,
// admission cadence and source-specific eligibility; no state is advanced here.
inline bool classicFinePitchRatioWithD(const OscillatorTables& tables,
                                      const RawPitchInputs& input,
                                      const HighFineGuards& guards,
                                      int32_t suppliedD, double& ratio) {
    return classic_fine_detail::intervalRatio(tables, input, guards, true, suppliedD, ratio);
}
} // namespace virion::ti2
