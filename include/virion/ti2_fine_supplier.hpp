#pragma once
#include "ti2_signal_words.hpp"

namespace virion::ti2 {
// Instance-local owner of already-recovered DATA arithmetic.
// The Engine must opt in explicitly; this class supplies no clock, voice
// admission, cache policy, noise rendering or extra-caller interpretation.
// Never reset this state on a MIDI note. Every method is allocation-free.
class FineSignalSupplier {
public:
    // Explicit device lifetime policy, supported by the qualified first
    // constructor call: cleared four words followed by one P922 service.
    void beginDeviceLifetime() noexcept {
        words_ = {};
        latest_ = 0;
        serviceEvent();
    }

    // One actual service event. The caller keeps global periodic service and
    // any separately proven lifecycle service in their established order.
    void serviceEvent() noexcept {
        SignalWordStep result;
        if (advanceSignalWords(words_, result)) {
            words_ = result.next;
            latest_ = result.output;
        }
    }

    // One actual P4FE7E event, NOT a P922 service. The cache/allocator owner
    // decides if/when one occurs; this class never invents a draw count.
    int32_t additiveDrawEvent() noexcept {
        int32_t result = latest_;
        if (drawSignalWord(words_, result)) latest_ = result;
        return result;
    }

    // P744's endpoint input. It is generally NOT P922's returned value.
    int32_t fineSupplierWord() const noexcept { return words_[0]; }
    // P934/P4FE86's Y46AC3 and the latest service/draw returned value.
    int32_t latestOutput() const noexcept { return latest_; }
    const SignalWords& words() const noexcept { return words_; }

private:
    // Zero is the pre-first-constructor-call template. No public warm-state
    // loading API is provided; production must not inject captured tuples.
    SignalWords words_{};
    int32_t latest_ = 0;
};
} // namespace virion::ti2
