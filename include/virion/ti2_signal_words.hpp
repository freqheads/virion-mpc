#pragma once
#include <array>
#include <cstdint>
namespace virion::ti2 {
using SignalWords = std::array<int32_t, 4>;
struct SignalWordStep { SignalWords next{}; int32_t output = 0; };
namespace signal_word_detail {
constexpr uint64_t mask24 = 0xffffff, mask56 = (uint64_t{1} << 56) - 1;
inline int32_t word(uint64_t value) noexcept {
    value &= mask24;
    return int32_t(value & 0x800000 ? int64_t(value) - 0x1000000 : int64_t(value));
}
inline uint64_t load(int32_t value) noexcept {
    return uint64_t(int64_t(value) * (int64_t{1} << 24)) & mask56;
}
inline bool valid(const SignalWords& words) noexcept {
    for (auto value : words) if (value < -0x800000 || value > 0x7fffff) return false;
    return true;
}
} // namespace signal_word_detail
// P922..937 DATA recurrence, not a CPU/status/interrupt model. A/B loads
// overwrite their incoming values. Each ADD supplies ROL's carry; ROL changes
// only the middle word, retaining the full accumulator extension and fraction.
// No seed, scheduler, sample clock or statistical equivalence is supplied.
inline bool advanceSignalWords(const SignalWords& input, SignalWordStep& output) noexcept {
    using namespace signal_word_detail;
    if (!valid(input)) return false;
    auto words = input;
    auto a = load(words[0]), b = load(words[1]);
    unsigned at = 1;
    constexpr uint64_t middle = mask24 << 24;
    for (unsigned i = 0; i < 4; ++i) {
        const auto wide = a + b;
        a = wide & mask56;
        b = load(words[at]); at = (at + 1) & 3;
        words[at] = word(a >> 24); // parallel move uses the PRE-ROL word
        const auto rotated = ((((a >> 24) & mask24) << 1) | (wide >> 56)) & mask24;
        a = (a & ~middle) | (rotated << 24);
    }
    a ^= middle; // NOT occurs AFTER the four-iteration loop
    a ^= uint64_t{1} << 33;
    const auto value = word(a >> 24);
    words[at] = value;
    output = {words, value};
    return true;
}
// Cache-miss supplier4FE7E: explicit middle-word slice of a full signed sum.
// This is separate from the four-word service; it changes only word0.
inline bool drawSignalWord(SignalWords& words, int32_t& output) noexcept {
    using namespace signal_word_detail;
    if (!valid(words)) return false;
    const auto value = word(uint64_t(int64_t(words[0]) + words[1]));
    words[0] = value; output = value;
    return true;
}
} // namespace virion::ti2
