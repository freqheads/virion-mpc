#pragma once
// Append-only native controls. Existing effect parameter names keep their IDs.
// X(type, name, default, minimum, maximum)
#define VIRION_EFFECT_BYPASS_FIELDS(X) \
 X(bool, distortionEnabled, true, 0, 1) \
 X(bool, filterBankEnabled, true, 0, 1) \
 X(bool, characterEnabled, true, 0, 1) \
 X(bool, eqEnabled, true, 0, 1) \
 X(bool, chorusEnabled, true, 0, 1) \
 X(bool, phaserEnabled, true, 0, 1) \
 X(bool, delayEnabled, true, 0, 1) \
 X(bool, reverbEnabled, true, 0, 1) \
 X(bool, atomizerEnabled, true, 0, 1)

#define VIRION_EXTENDED_EFFECT_FIELDS(X) \
 X(bool, expanded, false, 0, 1) \
 X(std::uint8_t, chorusType, 1, 0, 6) \
 X(std::uint8_t, chorusWaveform, 0, 0, 5) \
 X(double, chorusDelayMs, 12, .05, 40) \
 X(double, chorusFeedback, 0, -.95, .95) \
 X(double, chorusSecondaryMix, 0, 0, 1) \
 X(double, chorusBalance, 0, -1, 1) \
 X(double, chorusCrossoverHz, 1000, 20, 20000) \
 X(std::uint8_t, phaserStages, 4, 1, 6) \
 X(double, phaserMix, 0, 0, 1) \
 X(double, phaserRateHz, .3, .01, 20) \
 X(double, phaserDepth, .8, 0, 1) \
 X(double, phaserFrequencyHz, 1000, 20, 18000) \
 X(double, phaserFeedback, 0, -.95, .95) \
 X(double, phaserSpread, 1, 0, 1) \
 X(std::uint8_t, characterType, 0, 0, 8) \
 X(double, characterAmount, 0, 0, 1) \
 X(double, characterTuneHz, 100, 20, 1000) \
 X(double, eqLowGainDb, 0, -24, 24) \
 X(double, eqLowFrequencyHz, 80, 20, 2000) \
 X(double, eqMidGainDb, 0, -24, 24) \
 X(double, eqMidFrequencyHz, 1000, 20, 20000) \
 X(double, eqMidQ, 1, .1, 12) \
 X(double, eqHighGainDb, 0, -24, 24) \
 X(double, eqHighFrequencyHz, 6000, 1000, 20000) \
 X(std::uint8_t, filterBankType, 0, 0, 11) \
 X(double, filterBankMix, 1, 0, 1) \
 X(double, filterBankFrequencyHz, 1000, 20, 20000) \
 X(double, frequencyShiftHz, 0, -20000, 20000) \
 X(double, combNote, 48, 0, 96) \
 X(double, vowelMorph, 0, 0, 1) \
 X(double, filterBankStereoPhase, 0, -180, 180) \
 X(double, filterBankShapeL, 0, -1, 1) \
 X(double, filterBankShapeR, 0, -1, 1) \
 X(double, filterBankResonanceQ, .707, .5, 20) \
 X(double, filterBankSlope, .5, 0, 1) \
 X(std::uint8_t, distortionType, 1, 0, 25) \
 X(double, distortionHighCutHz, 20000, 20, 20000) \
 X(double, distortionTreble, 0, 0, 1) \
 X(double, distortionTone, 0, -1, 1) \
 X(std::uint8_t, distortionQuality, 2, 1, 4) \
 X(std::uint8_t, delayType, 0, 0, 3) \
 X(std::uint8_t, delayMode, 1, 0, 22) \
 X(std::uint8_t, tapeRatio, 3, 0, 6) \
 X(std::uint8_t, tapeLeftClock, 4, 0, 8) \
 X(std::uint8_t, tapeRightClock, 2, 0, 8) \
 X(double, delayModRateHz, .3, .01, 20) \
 X(double, delayModDepthMs, 0, 0, 50) \
 X(std::uint8_t, delayWaveform, 0, 0, 5) \
 X(double, delayBandwidthHz, 20000, 20, 20000) \
 X(double, delayColor, 0, -1, 1) \
 X(std::uint8_t, reverbMode, 1, 0, 3) \
 X(std::uint8_t, reverbType, 3, 0, 3) \
 X(double, reverbPredelayMs, 20, 0, 500) \
 X(bool, reverbSync, false, 0, 1) \
 X(double, reverbBeats, .25, .0625, 4) \
 X(double, reverbColor, 0, -1, 1) \
 X(double, reverbFeedback, 0, -.95, .95) \
 X(std::uint8_t, atomizerMode, 0, 0, 16) \
 X(double, atomizerMix, 1, 0, 1) \
 X(double, atomizerBeats, 1, .03125, 16) \
 X(bool, atomizerReverse, false, 0, 1) \
 X(bool, atomizerFreeze, false, 0, 1) \
 X(double, atomizerTranspose, 0, -24, 24) \
 X(double, atomizerGate, 1, 0, 1) \
 VIRION_EFFECT_BYPASS_FIELDS(X)

namespace virion {
inline constexpr unsigned extendedEffectFieldCount=0
#define VIRION_COUNT_FX(type,name,value,low,high) +1
    VIRION_EXTENDED_EFFECT_FIELDS(VIRION_COUNT_FX)
#undef VIRION_COUNT_FX
    ;
inline constexpr unsigned effectBypassFieldCount=0
#define VIRION_COUNT_FX_BYPASS(type,name,value,low,high) +1
    VIRION_EFFECT_BYPASS_FIELDS(VIRION_COUNT_FX_BYPASS)
#undef VIRION_COUNT_FX_BYPASS
    ;
}
