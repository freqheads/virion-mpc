#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
namespace virion::ti2::classic_setup {
using Wide = int64_t;
constexpr Wide unit = Wide(1) << 24;
inline int32_t signedWord(Wide a) {
    a &= 0xffffff;
    return int32_t(a & 0x800000 ? a - unit : a);
}
inline int32_t fractionalProduct(Wide a, Wide b) {
    return signedWord((2 * Wide(signedWord(a)) * signedWord(b)) >> 24);
}
// Immutable public table views. Their contents are kept separately from voice state.
struct PitchTables {
    const int32_t *powers;
    const int32_t *shape;
};
struct BlockControls {
    int32_t pitch1 = 0, pitch2 = 0, target1 = 0, target2 = 0, previous1 = 0, previous2 = 0;
    int32_t fm = 0, gain1 = 0, gain2 = 0, pitchOffset = 0, rateCorrection = 0;
    bool initialize = false;
};
// Compact persistent memory, including residual/filter histories and both six-word source strides.
// Indices are relative to the captured voice's word65 and workB1C, not allocated DSP memories.
struct State {
    std::array<int32_t, 17> voiceX{}, voiceY{};
    std::array<int32_t, 12> workX{}, workY{};
};
struct Pitch {
    int32_t increment, shape, inverse;
    unsigned tableIndex;
};
inline Pitch lookupPitch(PitchTables t, int32_t pitch) {
    const Wide coordinate = (4 * Wide(pitch) * 0x555555) >> 24;
    const Wide exponent = coordinate >> 16;
    if (exponent < 0 || exponent >= 18)
        throw std::out_of_range("classic pitch exponent");
    const Wide product = 2 * (coordinate & 65535) * 0x600000;
    const Wide whole = product >> 24, tail = product & 0xffffff;
    const Wide rounded = whole + (tail > 0x800000 || (tail == 0x800000 && (whole & 1)));
    const unsigned j = unsigned(4 * (rounded >> 12));
    if (j + 3 >= 65)
        throw std::out_of_range("classic pitch shape");
    const int32_t blend = int32_t((rounded & 4095) << 11);
    return {fractionalProduct(t.shape[j], t.powers[exponent]),
            signedWord(t.shape[j + 1] + fractionalProduct(blend, t.shape[j + 2] - t.shape[j + 1])),
            t.powers[exponent + 18], j};
}
// Four coefficients following each source increment, P40C; blockPosition is the output offset.
inline void sourceCoefficients(State &s, unsigned base, PitchTables t, const Pitch &p, int32_t gain,
                               int32_t previous, int32_t target, unsigned source, unsigned blockPosition = 0,
                               unsigned blockShift = 6) {
    const int32_t alpha = signedWord((Wide(blockPosition) * (Wide(1) << 23)) >> blockShift);
    const int32_t modulation = signedWord(previous + fractionalProduct(target - previous, alpha));
    const int32_t step = fractionalProduct(p.inverse, t.shape[p.tableIndex + 3]);
    const Wide accumulator = (Wide(source) << 24) + 2 * Wide(step) * modulation;
    s.voiceY[base] = step;
    s.voiceY[base + 1] = signedWord(accumulator >> 24);
    s.voiceX[base] = fractionalProduct(gain, signedWord(0x800000 + (accumulator & 0xffffff)));
    s.voiceX[base + 1] = fractionalProduct(-modulation, gain);
}
inline void beginBlock(State &s, BlockControls &c, PitchTables tables, unsigned blockPosition = 0,
                       unsigned blockShift = 6) {
    if (c.initialize) {
        c.initialize = false;
        c.previous1 = c.target1;
        c.previous2 = c.target2;
        const auto first = lookupPitch(tables, signedWord(c.pitch1 + c.pitchOffset - c.rateCorrection));
        const auto second =
            lookupPitch(tables, signedWord(c.pitch2 + c.pitchOffset - c.rateCorrection + 0x4fa0));
        s.voiceY[5] = first.increment; // source1 increment at word6A
        s.voiceY[2] = first.shape;
        sourceCoefficients(s, 6, tables, first, c.gain1, c.previous1, c.target1, 0, blockPosition,
                           blockShift);
        s.voiceX[11] = second.increment; // source2 increment at word70
        s.voiceX[10] = second.shape;
        sourceCoefficients(s, 12, tables, second, c.gain2, c.previous2, c.target2, 1, blockPosition,
                           blockShift);
        const unsigned j = unsigned(first.shape) >> 17;
        const int32_t blend = int32_t((first.shape & 0x1ffff) << 6);
        if (j + 1 >= 65)
            throw std::out_of_range("classic normalization");
        const int32_t norm =
            signedWord(tables.shape[j] + fractionalProduct(blend, tables.shape[j + 1] - tables.shape[j]));
        s.voiceY[8] = fractionalProduct(second.shape, norm);
        s.voiceY[10] = signedWord((2 * Wide(c.fm) * second.increment * 64) >> 24);
        s.workY[4] = c.gain1;
        s.workY[7] = c.gain2;
    }
    // P45D..467 primes the work vector for both warm and cold execution.
    s.workX[5] = s.voiceY[10];
    s.workY[2] = s.voiceY[14];
}
// Register priming after beginBlock, P45D..469. priorWorkY is the one word
// preceding workY; it is an explicit operand, never a fitted correction.
struct PrimedBlock {
    Wide accumulatorA, accumulatorB;
    int32_t x0, x1, y0, y1;
    bool extension;
};
inline PrimedBlock primeBlock(const State &s, int32_t priorWorkY, unsigned blockCount = 64) {
    Wide b = Wide(s.voiceX[2]) * unit + 2 * Wide(s.workY[0]) * s.voiceY[2];
    const bool extension = b < -(Wide(1) << 47) || b >= (Wide(1) << 47);
    if (extension)
        b += Wide(priorWorkY) * unit;
    return {
        Wide(s.voiceX[5]) * unit, b, s.voiceY[3], s.voiceX[3], int32_t(blockCount), s.voiceY[14], extension};
}
// Explicit first/second source-event residual coordinates (X17/X1D), not
// normalized DDS phases. Waveform lookup coordinates X1A/Y20 and the separately
// cached supplier state have their own lifetimes. The caller owns their
// initialization; setting these two residuals alone cannot reconstruct it.
inline void setInitialPhases(State &s, int32_t first, int32_t second) {
    s.voiceX[2] = signedWord(first);
    s.voiceX[8] = signedWord(second);
}
template <class OscillatorTables> inline PitchTables pitchTableView(const OscillatorTables &t) {
    return {t.classicPitchPowers.data(), t.classicPitchShape.data()};
}

template <class State> void resetNote(State &s, int32_t phaseControl, int32_t resetFlag) {
    for (unsigned i : {0u, 1u, 3u, 4u, 9u})
        s.voiceX[i] = s.voiceY[i] = 0;
    s.voiceX[14] = 0;
    s.voiceY[14] = signedWord(resetFlag);
    if (signedWord(phaseControl) != 0) {
        s.voiceX[5] = 0x7fffff;
        s.voiceY[11] = signedWord(2 * (int64_t(signedWord(phaseControl)) - 0x400000));
        s.voiceX[2] = s.voiceX[8] = 0x400000;
    }
}
// P854..85D: preserve current modulation targets for the next block.
template <class State> void storeModulationTargets(State &s, int32_t first, int32_t second) {
    s.voiceX[15] = signedWord(first);
    s.voiceY[15] = signedWord(second);
}

} // namespace virion::ti2::classic_setup
