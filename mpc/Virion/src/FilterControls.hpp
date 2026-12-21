#pragma once
#include "../../../include/virion/patch.hpp"

namespace virion_filter_ui {
// Match Engine::setTargets after patch sanitization. The old host offset range
// is deliberately retained; its audible range is narrower. Re-link only after
// sanitizing that offset and the first filter's base control.
inline virion::Patch settled(virion::Patch patch,double rate,bool tablesReady) {
    patch=virion::sanitized(patch,rate);
    const auto maximum=[&](unsigned which) {
        return tablesReady?virion::filterCutoffMaximum(patch,rate,which):rate*.45;
    };
    const double first=patch.cutoffHz;
    patch.cutoffHz=std::min(first,maximum(0));
    patch.cutoff2Hz=patch.filterCutoffLink?
        std::clamp(std::min(first,maximum(1))*std::exp2(patch.filter2OffsetSemitones/12),20.,maximum(1)):
        std::min(patch.cutoff2Hz,maximum(1));
    return patch;
}
}
