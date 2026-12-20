#pragma once
#include "virion/ti2_pitch_controls.hpp"
namespace virion::ti2 {
// Original source2 fine branch with the D operand disabled (coefficient >
// 0x300000). The full accumulator fraction is required for attenuation.
// Verified from raw controls against132 executed pitch/attenuation pairs,
// including33 non-saturated attenuation cases; not the lower-fine lifecycle.
// Engine additionally limits this comparison profile to tested source modes.
struct HighFineGuards {
    unsigned rate = 48000, lanes = 1, fineRaw = 0, fmRaw = 0, syncRaw = 0;
    double nativeDetune = 0;
};
inline bool prepareHighFine(const virion::ti2::OscillatorTables& tables,
                            const virion::ti2::RawPitchInputs& input,
                            const HighFineGuards& guards,
                            virion::ti2::RawPitchFrame& output) {
    using namespace virion::ti2;
    if (guards.rate != 48000 || guards.lanes != 1 || guards.fineRaw > 127 ||
        guards.fmRaw || guards.syncRaw || input.unisonIndex ||
        !std::isfinite(guards.nativeDetune) ||
        std::abs(guards.nativeDetune - 100.0 * double(guards.fineRaw) / 127.0) > 1e-10)
        return false;
    // Retained unisonDetune is inactive at the required singleton/index0:
    // prepareRawPitch multiplies its detune word by the signed unison index.
    // Recovered fixtures have no dynamic pitch routes; caller must retain this domain.
    if (input.commonOffset != 0 || input.sourceOffset[0] != 0 || input.sourceOffset[1] != 0)
        return false;
    RawPitchFrame result;
    if (!prepareRawPitch(tables, input, result))
        return false;
    if (!guards.fineRaw) {
        output = result;
        return true;
    }
    const unsigned i = guards.fineRaw >> 4, f = guards.fineRaw & 15;
    const int64_t coefficient = (16 * int64_t(tables.fineDetuneCurve[i]) +
        int64_t(tables.fineDetuneCurve[i + 1] - tables.fineDetuneCurve[i]) * f) >> 4;
    if (coefficient <= 0x300000)
        return false;
    constexpr int64_t unit = int64_t{1} << 24;
    ClassicRawControls raw;
    raw.midiNote = input.note;
    raw.transpose = input.transposeWord;
    raw.driftAmount = int32_t(filterFloor(input.allocationWord, 4));
    const auto multiplier = ClassicSpectralVoice::noteScale(raw, tables);
    const auto common = std::max(int64_t{0xc000} * unit,
        ClassicSpectralVoice::commonPitch(raw, tables) + int64_t(input.transposeWord) * (int64_t{1} << 19));
    const int64_t fine = 2 * coefficient * multiplier;
    const int64_t accumulator = filterFloor(common, unit) * unit + fine +
        2 * filterFloor(fine, unit) * raw.driftAmount;
    const auto pitch = classicPitchAttenuation(classicSourcePitch(accumulator,
        classicTuningWord(input.coarse[1], tables.classicCoarseTune),
        classicKeyfollowCorrection(input.keyfollow[1]), int32_t(input.note * 65536u)));
    result.source[1] = filterWord(pitch.pitch);
    result.attenuation[1] = pitch.attenuation;
    result.advanced[1] = advancedWorkingPitch(result.source[1], tables.classicProfile[0], tables.advancedPitchOffset);
    output = result;
    return true;
}
}
