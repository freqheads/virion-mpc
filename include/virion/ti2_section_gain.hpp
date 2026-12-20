#pragma once
#include "ti2_envelope_tables.hpp"
namespace virion::ti2 {
// Controller36: signed-word expansion, shared sustain interpolation, then
// accumulator shifts in the source coefficient setter. No firmware data here.
inline std::int32_t oscillatorSectionCoefficient(const EnvelopeTables& tables,unsigned raw) {
    const auto expanded=std::min(std::min(raw,127u)*132104u,0x7fffffu);
    return std::int32_t((interpolateEnvelopeWord(tables.sustain,expanded)+expanded)/8);
}
// Relative to the existing native source adapter's neutral raw64 setting.
// This is not a complete original ingress or output-headroom model.
inline double oscillatorSectionGain(const EnvelopeTables& tables,unsigned raw) {
    return double(oscillatorSectionCoefficient(tables,raw))/oscillatorSectionCoefficient(tables,64);
}
} // namespace virion::ti2
