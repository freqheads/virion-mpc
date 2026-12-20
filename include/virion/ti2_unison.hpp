#pragma once
#include "ti2_filter.hpp"
namespace virion::ti2 {
// Per-voice amplitude stage before stereo pan. The original operation retains
// the input accumulator fraction; only the feedback multiplicand is a word.
inline int32_t unisonAmplitude(int64_t amplitude, int32_t signedIndex) {
    const auto quarter = std::abs(int64_t(signedIndex)) / 4;
    return filterWord(amplitude - 2 * int64_t(filterWord(amplitude)) * quarter);
}
// Actual Panorama callback: expand127 to128, saturate, then clear the marker bit.
inline int32_t rawPanWord(unsigned raw) {
    raw = std::min(raw, 127u);
    const auto mapped = raw == 127 ? 128 : int(raw);
    return int32_t(std::clamp(int64_t(mapped - 64) * 131072, int64_t{-0x800000}, int64_t{0x7fffff})) &
           ~int32_t{1};
}
struct UnisonPan {
    int32_t position = 0, left = 0, right = 0;
};
// Working pan and spread words, not UI values. Preserve the doubled spread,
// saturated transfer, base-pan interaction and the original piecewise law.
inline UnisonPan unisonPan(int32_t basePan, int32_t spread, int32_t signedIndex) {
    constexpr int64_t q = int64_t{1} << 23, center = 0x50c49c;
    const auto sat = [](int64_t a) { return int32_t(std::clamp(a, int64_t{-0x800000}, int64_t{0x7fffff})); };
    const auto offset = sat(filterFloor(2 * int64_t(spread) * signedIndex, q));
    const auto p =
        sat(int64_t(basePan) + offset + filterFloor(int64_t(basePan) * std::abs(int64_t(offset)), q));
    return {p, sat(center + filterFloor((p >= 0 ? -center : -(q - center)) * p, q)),
            sat(center + filterFloor((p >= 0 ? q - center : center) * p, q))};
}
} // namespace virion::ti2
