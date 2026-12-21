#pragma once
#include "ti2_fine_supplier.hpp"
#include "ti2_classic_fine_state.hpp"
#include <cstdint>

namespace virion::ti2 {

// Native source-frame clock. The relative quantum is qualified at 48k in the
// bounded singleton fixture. The first-event phase is an EXPLICIT native
// policy, not a recovered C00-to-output epoch. Call exactly once per rendered
// source frame, independently of the caller's host block partition.
class FineRelative64Clock {
public:
    bool beginEpoch(unsigned framesUntilFirstEvent = 0) noexcept {
        if (framesUntilFirstEvent >= 64) return false;
        remaining_ = framesUntilFirstEvent;
        return true;
    }
    bool sourceFrame() noexcept {
        if (remaining_) { --remaining_; return false; }
        remaining_ = 63;
        return true;
    }
    unsigned framesUntilEvent() const noexcept { return remaining_; }
private:
    unsigned remaining_ = 0;
};

struct FineAdmission {
    ClassicFineState state{};
    int32_t quarter = 0;
    bool advanced = false, refreshed = false;
};

// One physical fine pair, deliberately independent of a native Voice object.
// Do not reinitialize this pair on MIDI note-on/off or native Voice erasure.
// No random draws, clock, allocator, note lifetime or resource math live here.
class RetainedClassicFineContext {
public:
    // The qualified loader context50 DATA template. Applying it to a fresh
    // native singleton slot is a declared experimental allocation policy.
    void beginPhysicalContextLifetime() noexcept {
        state_ = classicFineTemplate();
        quarter_ = 0;
        initialized_ = true;
    }
    bool sourceAdmission(int64_t coefficient, int32_t currentSignalWord0,
                         FineAdmission& output) noexcept {
        if (!initialized_ || coefficient < 0 || coefficient > 0x7fffff ||
            !classicFineWord(currentSignalWord0)) return false;
        FineAdmission result{state_, 0, false, false};
        if (coefficient <= 0x300000) {
            ClassicFineAdvance step;
            if (!advanceClassicFine48k(state_.position, state_.derivative, step)) return false;
            auto derivative = state_.derivative;
            if (step.refreshDerivative &&
                !refreshClassicFineDerivative(currentSignalWord0, derivative, derivative)) return false;
            result = {{step.position, derivative}, step.quarter, true, step.refreshDerivative};
        }
        // Coefficient zero still advances. Coefficient >0x300000 skips the
        // pair and commits D0, despite continuing admitted source work.
        state_ = result.state;
        quarter_ = result.quarter;
        output = result;
        return true;
    }
    const ClassicFineState& state() const noexcept { return state_; }
    int32_t quarter() const noexcept { return quarter_; }
    bool initialized() const noexcept { return initialized_; }
private:
    ClassicFineState state_{};
    int32_t quarter_ = 0;
    bool initialized_ = false;
};

// This guard is intentionally narrower than the pitch arithmetic helper.
// Engine must additionally apply its existing exact raw-pitch/resource/control
// guards. Other original shared-region writers and graph policies are unknown.
struct FineRuntimeScope {
    unsigned sourceRate = 48000, lanes = 1, liveContexts = 1;
    bool noiseOff = true, classicSource2 = true, fmOff = true, syncOff = true;
    bool unmodifiedTracking = true, constantRawFine = true;
};
inline bool supportedFineRuntimeScope(const FineRuntimeScope& scope) noexcept {
    return scope.sourceRate == 48000 && scope.lanes == 1 && scope.liveContexts <= 1 &&
        scope.noiseOff && scope.classicSource2 && scope.fmOff && scope.syncOff &&
        scope.unmodifiedTracking && scope.constantRawFine;
}

struct FineRuntimeFrame {
    bool periodicService = false, sourceAdmission = false, advanced = false, refreshed = false;
    int32_t quarter = 0;
};

// Scoped EXPERIMENTAL singleton orchestration, disabled by default.
// Shared service runs through idle. Per-context admission time runs only while
// the Engine explicitly declares source work active. This class never equates
// note-held/envelope-active with original source retirement.
class ExperimentalFineRuntime {
public:
    bool beginExperimentalLifetime(const FineRuntimeScope& scope,
                                   unsigned sharedFirstEventDelay = 0) noexcept {
        if (!supportedFineRuntimeScope(scope) || sharedFirstEventDelay >= 64) return false;
        supplier_.beginDeviceLifetime();
        context_.beginPhysicalContextLifetime();
        (void)sharedClock_.beginEpoch(sharedFirstEventDelay);
        (void)admissionClock_.beginEpoch();
        running_ = true;
        sourceActive_ = false;
        periodicServices_ = admissions_ = advances_ = 0;
        return true;
    }
    // The caller owns actual retirement. Activation restarts only the native
    // admission phase, retaining the pair AND shared clock/supplier. The chosen
    // delay is explicit; unknown startup prefill is not encoded as extra calls.
    bool activateSource(unsigned firstAdmissionDelay = 0) noexcept {
        if (!running_ || sourceActive_ || firstAdmissionDelay >= 64) return false;
        (void)admissionClock_.beginEpoch(firstAdmissionDelay);
        sourceActive_ = true;
        return true;
    }
    void deactivateSource() noexcept { sourceActive_ = false; }
    // Unknown writers/modes invalidate the experiment. Re-entry requires an
    // explicit fresh experimental lifetime; no hidden seed/reset/resume rule.
    void stopForUnsupportedScope() noexcept { running_ = sourceActive_ = false; }

    // Once per native source frame, even with no notes. At coincident native
    // boundaries the chosen policy is periodic922 BEFORE source admission.
    // That same-frame relative ordering is experimental, not claimed recovered.
    bool sourceFrame(int64_t coefficient, FineRuntimeFrame& output) noexcept {
        if (!running_ || coefficient < 0 || coefficient > 0x7fffff) return false;
        FineRuntimeFrame result;
        if (sharedClock_.sourceFrame()) {
            supplier_.serviceEvent();
            result.periodicService = true;
            ++periodicServices_;
        }
        if (sourceActive_ && admissionClock_.sourceFrame()) {
            FineAdmission admitted;
            if (!context_.sourceAdmission(coefficient, supplier_.fineSupplierWord(), admitted)) {
                stopForUnsupportedScope();
                return false;
            }
            result.sourceAdmission = true;
            result.advanced = admitted.advanced;
            result.refreshed = admitted.refreshed;
            ++admissions_;
            advances_ += unsigned(admitted.advanced);
        }
        result.quarter = context_.quarter();
        output = result;
        return true;
    }
    // Explicit event API ONLY. Neither is called implicitly by activation,
    // deactivation, endpoint refresh, note-on/off or the 64-frame ticker.
    bool additionalServiceEvent() noexcept {
        if (!running_) return false;
        supplier_.serviceEvent();
        return true;
    }
    bool additiveDrawEvent(int32_t& output) noexcept {
        if (!running_) return false;
        output = supplier_.additiveDrawEvent();
        return true;
    }
    bool running() const noexcept { return running_; }
    bool sourceActive() const noexcept { return sourceActive_; }
    const FineSignalSupplier& supplier() const noexcept { return supplier_; }
    const RetainedClassicFineContext& context() const noexcept { return context_; }
    uint64_t periodicServices() const noexcept { return periodicServices_; }
    uint64_t admissions() const noexcept { return admissions_; }
    uint64_t advances() const noexcept { return advances_; }
private:
    FineSignalSupplier supplier_{};
    RetainedClassicFineContext context_{};
    FineRelative64Clock sharedClock_{}, admissionClock_{};
    bool running_ = false, sourceActive_ = false;
    uint64_t periodicServices_ = 0, admissions_ = 0, advances_ = 0;
};
} // namespace virion::ti2
