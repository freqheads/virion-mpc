#pragma once
#include "ti2_raw_fine_pitch.hpp"
namespace virion::ti2 {
// Original source2 fine branch with the D operand disabled (coefficient >
// 0x300000). Full accumulator fractions are retained for attenuation. The
// legacy interface deliberately rejects lower-fine state evolution.
inline bool prepareHighFine(const OscillatorTables& tables, const RawPitchInputs& input,
                            const HighFineGuards& guards, RawPitchFrame& output) {
    if (!fine_pitch_detail::supported(input, guards)) return false;
    return fine_pitch_detail::prepare(tables, input, guards, 0, true, output);
}
} // namespace virion::ti2
