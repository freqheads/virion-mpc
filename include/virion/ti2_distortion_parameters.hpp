#pragma once
#include "patch.hpp"

namespace virion::ti2::distortion_parameters {
enum class Axis : unsigned { drive,mix,treble,highCut,tone,quality,selector };
inline constexpr std::array<unsigned,7> ordinals{{229,328,326,327,330,329,228}};

// The original selector owns Off. The retained Virion switch belongs only to
// explicitly legacy data and cannot bypass a native graph or its admission.
inline bool enabled(const EffectsSettings& fx) noexcept {
    return fx.ti2DistortionRawValid || fx.distortionEnabled;
}
inline bool wet(const EffectsSettings& fx) noexcept {
    return enabled(fx) && fx.distortionType!=0 &&
        (fx.ti2DistortionRawValid ? fx.ti2DistortionMixRaw!=0 : fx.distortionMix>0.);
}

// Original raw controls are authoritative. The inverse physical carriers are
// retained solely for explicitly legacy EffectsSettings and their migration.
// In particular the importer's ten-octave High Cut display is not the native
// receiver's word coordinate and must not be inverted on the native path.
inline double coordinate(const EffectsSettings& fx,Axis axis) noexcept {
    if(fx.ti2DistortionRawValid)switch(axis) {
    case Axis::drive:return fx.ti2DistortionDriveRaw;
    case Axis::mix:return fx.ti2DistortionMixRaw;
    case Axis::treble:return fx.ti2DistortionTrebleRaw;
    case Axis::highCut:return fx.ti2DistortionHighCutRaw;
    case Axis::tone:return fx.ti2DistortionToneRaw;
    default:break;
    }
    switch(axis) {
    case Axis::drive:return (fx.drive-1.)*(127./19.);
    case Axis::mix:return fx.distortionMix*127.;
    case Axis::treble:return fx.distortionTreble*127.;
    case Axis::highCut:return 127.*std::log(fx.distortionHighCutHz/20.)/std::log(1000.);
    case Axis::tone:return 64.+64.*fx.distortionTone;
    case Axis::quality:return fx.ti2DistortionQualityValid ? fx.ti2DistortionQualityRaw : 127.;
    case Axis::selector:return fx.distortionType;
    }
    return 0.;
}
inline unsigned parameter(const Patch& patch,Axis axis) noexcept {
    const unsigned index=unsigned(axis);
    if(index>=ordinals.size())return 0;
    const auto& fx=patch.effects;
    const bool retained=index<5 ? fx.ti2DistortionRawValid : axis==Axis::quality ? fx.ti2DistortionQualityValid : true;
    if(!retained)if(const auto original=patch.ti2OriginalParameters.read(ordinals[index]))return *original;
    const auto raw=coordinate(sanitized(fx),axis);
    return std::isfinite(raw) ? unsigned(std::clamp(std::round(raw),0.,axis==Axis::selector ? 25. : 127.)) : 0;
}
inline bool setParameters(EffectsSettings& fx,unsigned drive,unsigned mix,unsigned treble,unsigned highCut,unsigned tone,unsigned quality) noexcept {
    if(drive>127 || mix>127 || treble>127 || highCut>127 || tone>127 || quality>127)return false;
    fx.ti2DistortionRawValid=true;
    fx.ti2DistortionDriveRaw=std::uint8_t(drive);fx.ti2DistortionMixRaw=std::uint8_t(mix);
    fx.ti2DistortionTrebleRaw=std::uint8_t(treble);fx.ti2DistortionHighCutRaw=std::uint8_t(highCut);
    fx.ti2DistortionToneRaw=std::uint8_t(tone);
    fx.ti2DistortionQualityValid=true;fx.ti2DistortionQualityRaw=std::uint8_t(quality);
    fx.distortionQuality=std::uint8_t(1+std::min(quality,3u));
    fx.drive=1.+19.*drive/127.;fx.distortionMix=mix/127.;fx.distortionTreble=treble/127.;
    fx.distortionHighCutHz=std::min(20000.,20.*std::exp2(10.*highCut/127.));
    fx.distortionTone=(int(tone)-64)/64.;
    return true;
}
inline bool setParameter(Patch& patch,Axis axis,unsigned raw) noexcept {
    const unsigned index=unsigned(axis);
    if(index>=ordinals.size() || raw>(axis==Axis::selector ? 25u : 127u))return false;
    std::array<unsigned,6> values{};
    for(unsigned i=0;i<values.size();++i)values[i]=parameter(patch,Axis(i));
    if(index<values.size())values[index]=raw;
    const bool legacyBypass=!patch.effects.ti2DistortionRawValid &&
        !patch.effects.distortionEnabled && axis!=Axis::selector;
    if(!setParameters(patch.effects,values[0],values[1],values[2],values[3],values[4],values[5]))return false;
    if(legacyBypass) {
        patch.effects.distortionType=0;
        patch.ti2OriginalParameters.write(ordinals[unsigned(Axis::selector)],0);
    }
    if(axis==Axis::selector)patch.effects.distortionType=std::uint8_t(raw);
    patch.ti2OriginalParameters.write(ordinals[index],raw);
    return true;
}
inline bool coordinatesSupported(const EffectsSettings& fx) noexcept {
    if(fx.ti2DistortionQualityValid && fx.ti2DistortionQualityRaw>127)return false;
    return !fx.ti2DistortionRawValid || (fx.ti2DistortionDriveRaw<=127 && fx.ti2DistortionMixRaw<=127 &&
        fx.ti2DistortionTrebleRaw<=127 && fx.ti2DistortionHighCutRaw<=127 && fx.ti2DistortionToneRaw<=127 &&
        fx.distortionType<=25 && fx.ti2DistortionQualityValid && fx.ti2DistortionQualityRaw<=127);
}
inline bool selectorSupported(const Patch& patch) noexcept {
    return !patch.effects.ti2DistortionRawValid || (coordinatesSupported(patch.effects) &&
        (!patch.ti2OriginalParameters.present || patch.ti2OriginalParameters.values[228]<=25));
}
} // namespace virion::ti2::distortion_parameters
