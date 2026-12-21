#pragma once
#include "ti2_classic_controls.hpp"
#include "ti2_classic_voice.hpp"
namespace virion::ti2 {
// Native semantic model of the original 16-position note allocation sequence.
// Boot initializes 55 voice records before the first user note. Fixed phase
// bypasses consumption; each unison pair shares one selected allocation word.
struct PitchAllocation {
    unsigned cursor = 0;
    int32_t next(const OscillatorTables &tables, unsigned phase) {
        if (phase)
            return int32_t(std::min(phase, 127u) * 65536u);
        if (cursor >= 16)
            cursor = 0;
        return tables.phaseAllocation[cursor++];
    }
    void initialize(const OscillatorTables &tables) {
        cursor = 0;
        for (unsigned i = 0; i < 55; ++i)
            (void)next(tables, 0);
    }
    std::array<int32_t, 8> allocate(const OscillatorTables &tables, unsigned phase, unsigned count) {
        std::array<int32_t, 8> result{};
        count = std::clamp(count, 1u, 8u);
        unsigned at = 0;
        if (count & 1)
            result[at++] = next(tables, phase);
        while (at < count) {
            const auto word = next(tables, phase);
            result[at++] = word;
            result[at++] = word;
        }
        return result;
    }
};
struct RawPitchInputs {
    unsigned note = 69;
    int32_t allocationWord = 0x10000, transposeWord = 0, unisonIndex = 0;
    unsigned unisonDetune = 0;
    std::array<unsigned, 2> coarse{{64, 64}}, keyfollow{{96, 96}};
    double commonOffset = 0;
    std::array<double, 2> sourceOffset{};
};
struct RawPitchFrame {
    std::array<int32_t, 2> source{}, advanced{{unpreparedOscillatorPitch, unpreparedOscillatorPitch}},
        attenuation{};
};
inline int32_t rawTransposeWord(unsigned raw) { return (int32_t(std::min(raw, 127u)) - 64) * 131072; }
inline int32_t rawUnisonIndex(unsigned count, unsigned lane) {
    count = std::clamp(count, 1u, 8u);
    if (lane >= count)
        return 0;
    const unsigned odd = count & 1;
    if (odd && lane == 0)
        return 0;
    const unsigned pairLane = lane - odd, pairs = count / 2;
    if (!pairs)
        return 0;
    const int32_t step = 2 * (0x7fffff / int32_t(2 * pairs));
    const auto index = int32_t(pairLane / 2 + 1) * step;
    return pairLane & 1 ? -index : index;
}
inline int32_t rawUnisonCoefficient(const OscillatorTables &t, unsigned raw) {
    raw = std::min(raw, 127u);
    const unsigned i = raw >> 4, f = raw & 15;
    return int32_t(
        (16 * int64_t(t.fineDetuneCurve[i]) + (int64_t(t.fineDetuneCurve[i + 1]) - t.fineDetuneCurve[i]) * f) >>
        5);
}
inline bool rawPitchProfileSupports(const OscillatorTables &tables, unsigned note,
                                    int32_t transposeWord = 0) {
    if (!tables.hasRawPitch || !tables.hasClassicPitch || note > 127)
        return false;
    const auto a = int64_t(transposeWord) * tables.classicProfile[1] +
                   2 * int64_t(tables.classicProfile[1]) * (int64_t(note) * 65536 - 0x3c0000);
    const auto index = ((int64_t{5} << 24) + (a >> 19)) >> 24;
    return index >= 0 && index + 1 < int64_t(tables.noteScaleExtended.size());
}
// Source1 retains shared fractions. Source2 reloads the shared WORD before its
// own offsets; neither source's coarse/keyfollow controls feed the other one.
inline bool prepareRawPitch(const OscillatorTables &tables, const RawPitchInputs &input,
                            RawPitchFrame &output) {
    if (!rawPitchProfileSupports(tables, input.note, input.transposeWord) ||
        !std::isfinite(input.commonOffset))
        return false;
    for (auto value : input.sourceOffset)
        if (!std::isfinite(value) || std::abs(value) > 256)
            return false;
    if (std::abs(input.commonOffset) > 256)
        return false;
    constexpr int64_t unit = int64_t{1} << 24;
    ClassicRawControls raw;
    raw.midiNote = input.note;
    raw.transpose = input.transposeWord;
    raw.driftAmount = int32_t(filterFloor(input.allocationWord, 4));
    const auto multiplier = ClassicSpectralVoice::noteScale(raw, tables);
    const auto coefficient = rawUnisonCoefficient(tables, input.unisonDetune);
    const auto detuneWord = filterWord(2 * int64_t(multiplier) * coefficient);
    const auto common =
        std::max(int64_t{0xc000} * unit, ClassicSpectralVoice::commonPitch(raw, tables) +
                                             int64_t(input.transposeWord) * (int64_t{1} << 19) +
                                             2 * int64_t(detuneWord) * input.unisonIndex +
                                             int64_t(std::llround(input.commonOffset * 4096.0 * double(unit))));
    RawPitchFrame result;
    for (unsigned i = 0; i < 2; ++i) {
        const auto sourceCommon = i == 0 ? common : filterFloor(common, unit) * unit;
        const auto tuning = classicTuningWord(input.coarse[i], tables.classicCoarseTune);
        const auto key = classicKeyfollowCorrection(input.keyfollow[i]);
        const auto extra = std::llround(input.sourceOffset[i] * 4096.0 * double(unit));
        const auto pitch = classicPitchAttenuation(
            classicSourcePitch(sourceCommon + extra, tuning, key, int32_t(input.note * 65536u)));
        result.source[i] = filterWord(pitch.pitch);
        result.attenuation[i] = pitch.attenuation;
        result.advanced[i] =
            advancedWorkingPitch(result.source[i], tables.classicProfile[0], tables.advancedPitchOffset);
    }
    output = result;
    return true;
}
} // namespace virion::ti2
