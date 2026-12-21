#pragma once
#include "virion/ti2_filter.hpp"

namespace virion::ti2 {
// Explicit-state arithmetic. No random-service scheduling or sample clock is
// supplied here. The caller must recover those before audible integration.
struct ClassicFineState { int32_t position = 0, derivative = 0; };
// Initial fine pair in the firmware loader's context0x50 record. Existing
// qualified boot captures bracket both payload writes. This is a DATA template,
// not a universal voice allocator or a per-note reset: the observed physical
// context retains its warm pair through idle gaps and subsequent note starts.
inline constexpr ClassicFineState classicFineTemplate() noexcept {
    return {0x7fffff, 0x7fffff};
}
struct ClassicFineAdvance {
    int32_t position = 0, quarter = 0;
    bool refreshDerivative = false;
};
inline bool classicFineWord(int32_t value) {
    return value >= -0x800000 && value <= 0x7fffff;
}
// Executed ASR7/ASL6 chain: retain the full half-word derivative fraction
// until the following saturated word store. Qualified scale word is6 at48k.
inline bool advanceClassicFine48k(int32_t position, int32_t derivative,
                                 ClassicFineAdvance& output) {
    if (!classicFineWord(position) || !classicFineWord(derivative)) return false;
    constexpr int64_t unit = int64_t{1} << 24;
    const int64_t accumulator = int64_t(position) * unit + int64_t(derivative) * (unit / 2);
    const auto whole = filterFloor(accumulator, unit);
    const auto stored = std::clamp(whole, int64_t{-0x800000}, int64_t{0x7fffff});
    output = {int32_t(stored), int32_t(filterFloor(stored, 4)), stored != whole};
    return true;
}
// Actual endpoint branch uses the externally supplied global service word.
// P747's encoded #2 coefficient is0x200000, not the integer2. Negative slope
// stores use floor after negating the FULL accumulator, not after its word.
inline bool refreshClassicFineDerivative(int32_t serviceWord, int32_t priorDerivative,
                                         int32_t& output) {
    if (!classicFineWord(serviceWord) || !classicFineWord(priorDerivative)) return false;
    constexpr int64_t unit = int64_t{1} << 24;
    auto accumulator = filterFloor(int64_t{0x400000} * unit +
        2 * int64_t(serviceWord) * 0x200000, 128);
    if (priorDerivative > 0) accumulator = -accumulator;
    output = int32_t(std::clamp(filterFloor(accumulator, unit),
                               int64_t{-0x800000}, int64_t{0x7fffff}));
    return true;
}
} // namespace virion::ti2
