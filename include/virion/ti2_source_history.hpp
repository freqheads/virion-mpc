#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace virion::ti2 {
// Explicit data policy of the source-history cache. A payload contains source
// waveform coordinates and a supplier word, NOT fine state or final DDS phase.
// Callers own the cache key, lookup/save events and miss supplier. This component
// supplies no voice allocator, retirement policy, sample clock or audio adapter.
struct SourceHistoryPayload {
    std::array<uint32_t, 3> words{};
};
struct SourceHistoryLookup {
    bool hit = false;
    unsigned entry = 0;
    SourceHistoryPayload payload{};
};
class SourceHistoryCache {
public:
    static constexpr unsigned entryCount = 16, entryWords = 5;
    using Words = std::array<uint32_t, 1 + entryCount * entryWords>;

    SourceHistoryCache() = default;
    void clear() noexcept { words_.fill(0); }
    const Words& words() const noexcept { return words_; }
    // Warm-state component replay only. Invalid words leave the cache intact.
    bool setWords(const Words& value) noexcept {
        for (auto word : value) if (word > mask) return false;
        words_ = value;
        return true;
    }
    bool lookup(uint32_t key, SourceHistoryLookup& output) noexcept {
        if (key > mask) return false;
        SourceHistoryLookup result;
        int32_t best = 0;
        for (unsigned i = 0; i < entryCount; ++i) {
            const auto at = offset(i);
            const auto age = signedWord(words_[at]);
            if (words_[at + 1] == key && age > best) {
                best = age;
                result.hit = true;
                result.entry = i;
            }
        }
        words_[0] = counterStep(words_[0], 2);
        if (result.hit) {
            const auto at = offset(result.entry);
            words_[at] = 0;
            for (unsigned j = 0; j < 3; ++j)
                result.payload.words[j] = words_[at + 2 + j];
        }
        output = result;
        return true;
    }
    // Strict comparisons retain the first entry on an age tie. No eligible
    // entry (<0x7f0000) leaves the cache and returned index unchanged. Actual
    // transitions qualify one key/entry; endpoint arithmetic has opcode tests.
    bool store(uint32_t key, const SourceHistoryPayload& payload,
               unsigned& storedEntry) noexcept {
        if (key > mask) return false;
        for (auto word : payload.words) if (word > mask) return false;
        // MOVE's short immediate expands into the high byte of the data word;
        // unlike ADD's short scalar, original #$7f here means0x7f0000.
        int32_t best = 0x7f0000;
        unsigned selected = entryCount;
        for (unsigned i = 0; i < entryCount; ++i) {
            const auto age = signedWord(words_[offset(i)]);
            if (age < best) { best = age; selected = i; }
        }
        if (selected == entryCount) return false;
        words_[0] = counterStep(words_[0], -1);
        const auto at = offset(selected);
        words_[at] = words_[0];
        words_[at + 1] = key;
        for (unsigned j = 0; j < 3; ++j) words_[at + 2 + j] = payload.words[j];
        storedEntry = selected;
        return true;
    }
private:
    static constexpr uint32_t mask = 0xffffff;
    static constexpr std::size_t offset(unsigned i) noexcept { return 1 + entryWords * i; }
    static constexpr int32_t signedWord(uint32_t value) noexcept {
        return int32_t(value & 0x800000 ? int64_t(value) - 0x1000000 : value);
    }
    // The accumulator-to-memory MOVE saturates the signed word at each store.
    // Only deltas+2/-1 are used; the intermediate stays within int32_t range.
    static constexpr uint32_t counterStep(uint32_t value, int32_t delta) noexcept {
        const auto sum = signedWord(value) + delta;
        return uint32_t(sum > 0x7fffff ? 0x7fffff : sum < -0x800000 ? -0x800000 : sum) & mask;
    }
    Words words_{};
};
} // namespace virion::ti2
