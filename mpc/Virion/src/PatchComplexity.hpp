#pragma once
#include "../../../include/virion/engine.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace virion_patch_complexity {

// The score describes estimated occupancy at the reference note duration.
// The note limit comes from the same capacity model used by the allocator.
struct Estimate {
    double relativeCost=1,capacityPercent=100;
    unsigned noteLimit=unsigned(virion::Engine::maxPolyphonicNotes),globalEffects=0;
};

// Estimate the time from a full-level note-off to the ordinary AMP retirement
// level. This uses the recovered release coefficient when the engine has its
// tables. The continuous ratio approximates the high-word recurrence; the
// mixer, other envelopes and live matrix edits do not enter this estimate.
inline double ampReleaseSeconds(const virion::Patch& patch,
                                const virion::ti2::EnvelopeTables* tables,
                                double sampleRate) noexcept {
    if (!tables || !patch.ti2Amplitude) return patch.amplitude.release;
    const auto parameters = virion::ti2::envelopeParameters(*tables,patch.ti2AmplitudeControls,
        sampleRate == 44100 ? 0x4406f7 : 0x3e8000);
    // Each 16-sample update adds twice the level times the Q24 coefficient
    // after shifting the coefficient left by two in the ordinary AMP stage.
    constexpr double coefficientScale = 2097152.0;
    const auto fraction = -double(parameters.release)/coefficientScale;
    if (fraction <= 0.) return std::numeric_limits<double>::infinity();
    const auto quietLevel = double(parameters.releaseRetirementLevel)/parameters.attackTarget;
    const auto updates = fraction >= 1. ? 1. : std::ceil(std::log(quietLevel)/std::log1p(-fraction));
    return (updates+1)*16/sampleRate;
}

// Legacy effects count their On switches, including neutral controls. Native
// Distortion, EQ, Phaser and Character count native nonneutral base controls independently
// of their retained software flags. Modulation and running tails are separate.
inline unsigned globalEffectCount(const virion::EffectsSettings& effects) noexcept {
    unsigned count=0;
#define VIRION_COUNT_ENABLED_EFFECT(type,name,initial,low,high) count+=unsigned(effects.name);
    VIRION_EFFECT_BYPASS_FIELDS(VIRION_COUNT_ENABLED_EFFECT)
#undef VIRION_COUNT_ENABLED_EFFECT
    if(effects.ti2DistortionRawValid) {
        count-=unsigned(effects.distortionEnabled);
        count+=unsigned(virion::ti2::distortion_parameters::wet(effects));
    }
    if(effects.ti2EqualizerRawValid) {
        count-=unsigned(effects.eqEnabled);
        count+=unsigned(virion::ti2::equalizer::wet(effects));
    }
    if(effects.ti2PhaserRawValid) {
        count-=unsigned(effects.phaserEnabled);
        count+=unsigned(virion::ti2_phaser::parameter(effects,4)!=0);
    }
    if(effects.ti2CharacterRawValid) {
        count-=unsigned(effects.characterEnabled);
        count+=unsigned(virion::ti2::character::wet(effects));
    }
    return count;
}

inline unsigned noteLimit(virion::KeyMode keyMode,const virion::PolyphonyBudget& capacity,
                          bool adaptivePolyphony) noexcept {
    return virion::monophonic(keyMode)?1u:
        unsigned(adaptivePolyphony?virion::Engine::adaptiveNoteLimit(capacity):
            virion::Engine::hardSynthesisNoteLimit(capacity.unisonVoicesPerNote));
}

// Requires a sanitized patch. The Global FX count describes the shared bus.
inline Estimate estimate(const virion::Patch& patch,bool adaptivePolyphony,
                         const virion::ti2::EnvelopeTables* tables=nullptr,
                         double sampleRate=48000) noexcept {
    const auto capacity=virion::estimatePolyphonyBudget(patch);
    // One second held is the reference. At that keying rate a polyphonic
    // patch with a one-second release occupies twice as much of the pool.
    constexpr double referenceNoteSeconds=1.;
    const double release=virion::monophonic(patch.keyMode)?0.:ampReleaseSeconds(patch,tables,sampleRate);
    const double score=std::min(128.,capacity.relativeComplexity()*(1.+release/referenceNoteSeconds));
    return {score,100/score,noteLimit(patch.keyMode,capacity,adaptivePolyphony),
            globalEffectCount(patch.effects)};
}

} // namespace virion_patch_complexity
