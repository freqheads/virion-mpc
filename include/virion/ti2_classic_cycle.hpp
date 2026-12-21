#pragma once
#include "ti2_classic_setup.hpp"
#include "ti2_oscillators.hpp"
#include <cmath>
#include <cstdint>

namespace virion::ti2 {
// This profile describes the verified coupled SOURCE1 consumer. Spectral and
// Saw/Pulse endpoints share this scheduler/reset law; the latter have separate
// opt-in engine eligibility. It does not select a renderer. The caller must
// establish source1, a qualified endpoint, FM0, constant controls and the actual
// renderer profile. Complete cold waveform/history behavior is separate.
// Default construction is deliberately unsupported.
struct ClassicSource1CycleProfile {
    unsigned sampleRate = 0, innerSteps = 0;
    int32_t schedulerGainWord = 0, schedulerWrapWord = 0;
    int32_t waveformResetWord = 0, rateCorrectionWord = 0;
};
inline constexpr ClassicSource1CycleProfile classicSource1Coupled48kProfile() noexcept {
    return {48000, 2, 0x7fffff, -0x800000, -0x7ff000, 0xc000};
}

struct ClassicSource1CycleAdvance {
    // Stored scheduler-coordinate units per internal iteration.
    uint32_t schedulerDeltaWord = 0;
    // Source update events in one complete reset-coordinate cycle.
    uint32_t sourceUpdatesPerCycle = 0;
    // Mean normalized waveform-coordinate cycles per OUTPUT sample, not Hz.
    // This is not a fundamental-frequency claim for arbitrary digital waves.
    double cyclesPerOutputSample = 0;
};
inline bool classicSource1CycleProfileSupported(const ClassicSource1CycleProfile& p) noexcept {
    return p.sampleRate == 48000 && p.innerSteps == 2 && p.schedulerGainWord == 0x7fffff &&
           p.schedulerWrapWord == -0x800000 && p.waveformResetWord == -0x7ff000 &&
           p.rateCorrectionWord == 0xc000;
}

// shapeWord is Y67 and incrementWord is Y6A in the bounded SOURCE1 consumer.
// The scheduler discards its fractional product at each stored-word transfer.
// The waveform coordinate resets on extension; it does not wrap modulo 2^24.
// The long-run cycle is therefore ceil((2^23-reset)/(2*increment)) events.
// No MIDI69/440Hz calibration or fitted frequency factor is involved.
// Unsupported inputs leave output intact. This function allocates and throws
// nothing; steady coefficients and caller-owned mode guards remain required.
inline bool classicSource1CycleFromCoefficients(const ClassicSource1CycleProfile& profile,
                                                int32_t shapeWord, int32_t incrementWord,
                                                ClassicSource1CycleAdvance& output) noexcept {
    if (!classicSource1CycleProfileSupported(profile) || shapeWord <= 0 || shapeWord > 0x7fffff ||
        incrementWord <= 0 || incrementWord > 0x7fffff)
        return false;
    constexpr int64_t unit = int64_t{1} << 24, half = int64_t{1} << 23;
    const int64_t delta = (2 * int64_t(profile.schedulerGainWord) * shapeWord) / unit;
    if (delta <= 0 || delta >= half)
        return false;
    const int64_t step = 2 * int64_t(incrementWord);
    const int64_t distance = half - profile.waveformResetWord;
    const int64_t updates = (distance + step - 1) / step;
    const double advance = double(profile.innerSteps) * double(delta) / (double(half) * double(updates));
    if (!std::isfinite(advance) || advance <= 0)
        return false;
    output = {uint32_t(delta), uint32_t(updates), advance};
    return true;
}

// storedSourcePitch is the already transferred SOURCE word, in4096 units per
// semitone, including the caller's proven frontend controls. It is not an
// advanced/wavetable working-pitch coordinate. Rate correction is part of the
// explicit supported profile. Only the lookup operands consumed here matter.
inline bool classicSource1CycleFromStoredPitch(const OscillatorTables& tables,
                                               const ClassicSource1CycleProfile& profile,
                                               int32_t storedSourcePitch,
                                               ClassicSource1CycleAdvance& output) noexcept {
    if (!classicSource1CycleProfileSupported(profile) || !tables.hasClassicPitch ||
        storedSourcePitch < -0x800000 || storedSourcePitch > 0x7fffff)
        return false;
    const int64_t pitch = int64_t(storedSourcePitch) - profile.rateCorrectionWord;
    if (pitch < -0x800000 || pitch > 0x7fffff)
        return false;
    // Prevalidate the exact existing lookupPitch exponent and rounded index.
    // Its only throwing paths are consequently unreachable for this call.
    const int64_t coordinate = (4 * pitch * 0x555555) >> 24;
    const int64_t exponent = coordinate >> 16;
    if (exponent < 0 || exponent >= 18)
        return false;
    const int64_t product = 2 * (coordinate & 65535) * 0x600000;
    const int64_t whole = product >> 24, tail = product & 0xffffff;
    const int64_t rounded = whole + (tail > 0x800000 || (tail == 0x800000 && (whole & 1)));
    const auto index = unsigned(4 * (rounded >> 12));
    if (index + 3 >= tables.classicPitchShape.size())
        return false;
    const auto validWord = [](int32_t value) { return value > 0 && value <= 0x7fffff; };
    if (!validWord(tables.classicPitchPowers[unsigned(exponent)]) ||
        !validWord(tables.classicPitchShape[index]) ||
        !validWord(tables.classicPitchShape[index + 1]) ||
        !validWord(tables.classicPitchShape[index + 2]))
        return false;
    const auto coefficients = classic_setup::lookupPitch(classic_setup::pitchTableView(tables),
                                                         int32_t(pitch));
    return classicSource1CycleFromCoefficients(profile, coefficients.shape, coefficients.increment,
                                              output);
}
} // namespace virion::ti2
