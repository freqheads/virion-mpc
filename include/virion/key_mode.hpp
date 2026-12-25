#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace virion {
// Virus parameter A94 ordinals. Keep these stable for SysEx and saved states.
enum class KeyMode { poly, mono1, mono2, mono3, mono4, hold };
inline constexpr bool monophonic(KeyMode mode) { return mode >= KeyMode::mono1 && mode <= KeyMode::mono4; }
inline constexpr bool singleTrigger(KeyMode mode) { return mode == KeyMode::mono3 || mode == KeyMode::mono4; }
inline constexpr bool legatoGlide(KeyMode mode) { return mode == KeyMode::mono2 || mode == KeyMode::mono4; }

// One fixed slot per MIDI key; repeated note-ons require matching note-offs.
// Pedal-held voices are deliberately distinct from physically held keys.
class HeldKeys {
public:
    bool empty() const { return size_ == 0; }
    bool contains(int note) const { return note >= 0 && note < 128 && counts_[unsigned(note)] != 0; }
    void press(int note, int velocity) {
        if(note<0 || note>127 || velocity<1 || velocity>127)return;
        const auto n = unsigned(note);
        if (!counts_[n]) ++size_;
        if (counts_[n] != std::numeric_limits<std::uint32_t>::max()) ++counts_[n];
        order_[n] = ++serial_; velocity_[n] = velocity;
    }
    bool release(int note) {
        if (!contains(note)) return false;
        if (!--counts_[unsigned(note)]) --size_;
        return true;
    }
    int newest() const {
        int result = -1;
        for (unsigned n = 0; n < 128; ++n)
            if (counts_[n] && (result < 0 || order_[n] > order_[unsigned(result)])) result = int(n);
        return result;
    }
    int velocity(int note) const { return velocity_[unsigned(note)]; }
    void clear() { *this = {}; }
private:
    std::array<std::uint32_t,128> counts_{};
    std::array<std::uint64_t,128> order_{};
    std::array<int,128> velocity_{};
    std::uint64_t serial_ = 0;
    unsigned size_ = 0;
};

// Portable glide profile, NOT a recovered TI2 timing law. Raw zero is Off.
// Retain Virion's existing exponential semitone response until measured TI2
// timing/curve data is available. Cadence is expressed in samples, not blocks.
inline double portamentoCoefficient(double raw, double sampleRate, unsigned frames) {
    const double amount = std::clamp(raw / 127., 0., 1.);
    return amount == 0. ? 1. : -std::expm1(-double(frames) / (sampleRate * .005 * std::exp2(8*amount)));
}
} // namespace virion
