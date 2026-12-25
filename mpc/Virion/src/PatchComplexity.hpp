#pragma once
#include "../../../include/virion/engine.hpp"
#include <array>

namespace virion_patch_complexity {

// Relative complexity is the inverse of the unrounded remaining polyphony
// fraction. It has no invented official five-level thresholds. The shared core
// helper also supplies the integer note budget used by the adaptive allocator.
struct Estimate {
    double relativeCost=1,capacityPercent=100;
    unsigned noteLimit=unsigned(virion::Engine::maxPolyphonicNotes),globalEffects=0;
};

// Settled, unmodulated module admission only. Shared FX are counted separately
// from per-note work, never multiplied by active voices or Unison. Live tails,
// modulated mixes, resources and scheduling require runtime measurements.
inline unsigned globalEffectCount(const virion::Patch& patch,bool researchModels=false) noexcept {
    using virion::Effects;
    unsigned mask=0;
    if(patch.tiModulation.enabled) {
        for(auto id:patch.tiModulation.softDestinations)mask|=Effects::tiLegacyModuleForSoftDestination(id);
        for(const auto& slot:patch.tiModulation.slots)if(slot.source)
            for(auto id:slot.destinations)mask|=Effects::tiLegacyModuleForMatrixDestination(id);
        for(unsigned i=0;i<2;++i)mask|=Effects::tiLegacyModuleForMatrixDestination(patch.tiModulation.lfos[i].destination);
    }
    const auto route=[&](unsigned id){return (mask&Effects::tiLegacyModuleForMatrixDestination(id))!=0;};
    const auto& fx=patch.effects;
    const bool extended=fx.expanded||researchModels;
    const std::array<bool,9> admitted{{
        fx.distortionEnabled&&fx.distortionType&&fx.distortionMix>0,
        extended&&fx.characterEnabled&&(fx.characterType!=0||fx.characterAmount>0),
        (extended||route(117))&&fx.eqEnabled&&(std::abs(fx.eqLowGainDb)>1e-10||std::abs(fx.eqMidGainDb)>1e-10||std::abs(fx.eqHighGainDb)>1e-10),
        (extended||route(78))&&fx.filterBankEnabled&&fx.filterBankType&&fx.filterBankMix>0,
        fx.chorusEnabled&&fx.chorusType&&fx.chorusMix>0,
        (extended||route(102))&&fx.phaserEnabled&&fx.phaserMix>0,
        fx.delayEnabled&&(fx.delayType||fx.delayMode)&&fx.delayMix>0,
        fx.reverbEnabled&&fx.reverbMode&&fx.reverbMix>0,
        extended&&fx.atomizerEnabled&&fx.atomizerMode&&fx.atomizerMix>0
    }};
    unsigned count=0;
    for(const bool active:admitted)count+=active?1u:0u;
    return count;
}

// Requires a sanitized patch. Global FX admission remains a separate fact;
// Access does not publish numeric per-effect capacity penalties to apply here.
inline Estimate estimate(const virion::Patch& patch,bool adaptivePolyphony,
                         bool researchModels=false) noexcept {
    const auto capacity=virion::estimatePolyphonyBudget(patch);
    return {capacity.relativeComplexity(),100*capacity.remainingFraction(),
            unsigned(adaptivePolyphony?capacity.noteLimit(virion::Engine::maxPolyphonicNotes):
                                      virion::Engine::maxPolyphonicNotes),
            globalEffectCount(patch,researchModels)};
}

} // namespace virion_patch_complexity
