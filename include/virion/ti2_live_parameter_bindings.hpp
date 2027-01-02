#pragma once
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace virion::ti2::live_controls {
// Existing stable MPC parameter IDs whose plain values are exact raw-byte
// coordinates (or integer byte-64 coordinates). These are the inverses of the
// retained mappings in virus_import.hpp, not inverses of its approximate
// physical display curves. Lookup never changes the host parameter schema.
struct ParameterBinding {std::string_view id;unsigned ordinal;int minimum,maximum,offset;};
inline constexpr ParameterBinding parameterBindings[]{
 {"tiModulation.slot0.source",192,0,39,0},
 {"tiModulation.slot0.destination0",193,0,127,0},{"tiModulation.slot0.amount0",194,-64,63,64},
 {"tiModulation.slot0.destination1",346,0,127,0},{"tiModulation.slot0.amount1",347,-64,63,64},
 {"tiModulation.slot0.destination2",348,0,127,0},{"tiModulation.slot0.amount2",349,-64,63,64},
 {"tiModulation.slot1.source",195,0,39,0},
 {"tiModulation.slot1.destination0",196,0,127,0},{"tiModulation.slot1.amount0",197,-64,63,64},
 {"tiModulation.slot1.destination1",198,0,127,0},{"tiModulation.slot1.amount1",199,-64,63,64},
 {"tiModulation.slot1.destination2",350,0,127,0},{"tiModulation.slot1.amount2",351,-64,63,64},
 {"tiModulation.slot2.source",200,0,39,0},
 {"tiModulation.slot2.destination0",201,0,127,0},{"tiModulation.slot2.amount0",202,-64,63,64},
 {"tiModulation.slot2.destination1",203,0,127,0},{"tiModulation.slot2.amount1",204,-64,63,64},
 {"tiModulation.slot2.destination2",205,0,127,0},{"tiModulation.slot2.amount2",206,-64,63,64},
 {"tiModulation.slot3.source",231,0,39,0},
 {"tiModulation.slot3.destination0",232,0,127,0},{"tiModulation.slot3.amount0",233,-64,63,64},
 {"tiModulation.slot3.destination1",352,0,127,0},{"tiModulation.slot3.amount1",353,-64,63,64},
 {"tiModulation.slot3.destination2",354,0,127,0},{"tiModulation.slot3.amount2",355,-64,63,64},
 {"tiModulation.slot4.source",234,0,39,0},
 {"tiModulation.slot4.destination0",235,0,127,0},{"tiModulation.slot4.amount0",236,-64,63,64},
 {"tiModulation.slot4.destination1",356,0,127,0},{"tiModulation.slot4.amount1",357,-64,63,64},
 {"tiModulation.slot4.destination2",358,0,127,0},{"tiModulation.slot4.amount2",359,-64,63,64},
 {"tiModulation.slot5.source",237,0,39,0},
 {"tiModulation.slot5.destination0",238,0,127,0},{"tiModulation.slot5.amount0",239,-64,63,64},
 {"tiModulation.slot5.destination1",360,0,127,0},{"tiModulation.slot5.amount1",361,-64,63,64},
 {"tiModulation.slot5.destination2",362,0,127,0},{"tiModulation.slot5.amount2",363,-64,63,64},
 {"amplitude.attack",59,0,127,0},{"amplitude.decay",60,0,127,0},
 {"amplitude.sustain",61,0,127,0},{"amplitude.release",63,0,127,0},
 {"filterEnvelope.attack",54,0,127,0},{"filterEnvelope.decay",55,0,127,0},
 {"filterEnvelope.sustain",56,0,127,0},{"filterEnvelope.release",58,0,127,0},
 {"amplitudeVelocityAmount",188,0,127,0},
 {"ti2Amplitude0",59,0,127,0},{"ti2Amplitude1",60,0,127,0},
 {"ti2Amplitude2",61,0,127,0},{"ti2Amplitude3",62,0,127,0},{"ti2Amplitude4",63,0,127,0},
 {"ti2FilterEnvelope0",54,0,127,0},{"ti2FilterEnvelope1",55,0,127,0},
 {"ti2FilterEnvelope2",56,0,127,0},{"ti2FilterEnvelope4",58,0,127,0},
 {"filterEnvelopeSlope",57,0,127,0},
 {"modEnvelope0.slope",339,0,127,0},{"modEnvelope1.slope",344,0,127,0},
 {"ti2PanRaw",10,0,127,0},{"ti2UnisonSpreadRaw",506,0,127,0},
 {"ti2TransposeRaw",93,0,127,0},{"ti2FineRaw",26,0,127,0},
 {"ti2UnisonDetuneRaw",505,0,127,0},{"ti2OscInitPhase",163,0,127,0},
 {"ti2CoarseRaw0",20,0,127,0},{"ti2CoarseRaw1",25,0,127,0},
 {"oscillator1Semitones",20,0,127,0},{"oscillator2Semitones",25,0,127,0},
 {"oscillator3Semitones",171,0,127,0},{"detuneCents",26,0,127,0},
 {"unisonDetuneCents",505,0,127,0},{"pan",10,0,127,0},{"unisonStereoSpread",506,0,127,0},
 {"ti2KeyfollowRaw0",21,0,127,0},{"ti2KeyfollowRaw1",31,0,127,0},
 {"ti2AmplitudeVelocityDepth",188,0,127,0},{"ti2WaveFmAmount",27,0,127,0},
 {"tiModulation.noiseColor",39,0,127,0},{"tiModulation.punch",164,0,127,0},
 {"tiModulation.bendUp",154,0,127,0},{"tiModulation.bendDown",155,0,127,0},
 {"tiModulation.portamento",5,0,127,0},
 {"tiModulation.lfo0.envelope",69,0,1,0},{"tiModulation.lfo0.mono",70,0,1,0},
 {"tiModulation.lfo0.contour",71,-64,63,64},{"tiModulation.lfo0.keyFollow",72,0,127,0},
 {"tiModulation.lfo0.trigger",73,0,127,0},{"tiModulation.lfo0.destination",207,0,127,0},
 {"tiModulation.lfo0.amount",208,-64,63,64},
 {"tiModulation.lfo1.envelope",81,0,1,0},{"tiModulation.lfo1.mono",82,0,1,0},
 {"tiModulation.lfo1.contour",83,-64,63,64},{"tiModulation.lfo1.keyFollow",84,0,127,0},
 {"tiModulation.lfo1.trigger",85,0,127,0},{"tiModulation.lfo1.destination",209,0,127,0},
 {"tiModulation.lfo1.amount",210,-64,63,64},
 {"tiModulation.lfo2.mono",137,0,1,0},{"tiModulation.lfo2.keyFollow",138,0,127,0},
 {"tiModulation.lfo2.destination",139,0,6,0},{"tiModulation.lfo2.amount",140,0,127,0},
 {"tiModulation.lfo2.fade",141,0,127,0},
 {"tiModulation.unisonLfoPhase",507,0,127,0},
 {"effects.delayType",266,0,3,0},{"effects.tapeRatio",268,0,6,0},
 {"effects.tapeLeftClock",269,0,8,0},{"effects.tapeRightClock",270,0,8,0},
 {"effects.phaserFrequencyHz",216,0,127,0},{"effects.phaserDepth",215,0,127,0},
 {"effects.phaserSpread",218,0,127,0},{"effects.phaserRateHz",214,0,127,0},
 {"effects.phaserMix",213,0,127,0},{"effects.phaserFeedback",217,0,127,0},
 {"effects.phaserStages",212,0,5,0},
 {"effects.ti2PhaserFrequencyRaw",216,0,127,0},{"effects.ti2PhaserDepthRaw",215,0,127,0},
 {"effects.ti2PhaserSpreadRaw",218,0,127,0},{"effects.ti2PhaserRateRaw",214,0,127,0},
 {"effects.ti2PhaserMixRaw",213,0,127,0},{"effects.ti2PhaserFeedbackRaw",217,0,127,0},
 {"effects.ti2PhaserStageRaw",212,0,5,0},
 {"effects.eqLowGainDb",223,0,127,0},{"effects.eqLowFrequencyHz",173,0,127,0},
 {"effects.eqMidGainDb",220,0,127,0},{"effects.eqMidFrequencyHz",221,0,127,0},
 {"effects.eqMidQ",222,0,127,0},{"effects.eqHighGainDb",224,0,127,0},
 {"effects.eqHighFrequencyHz",174,0,127,0},
 {"effects.ti2EqLowGainRaw",223,0,127,0},{"effects.ti2EqLowFrequencyRaw",173,0,127,0},
 {"effects.ti2EqMidGainRaw",220,0,127,0},{"effects.ti2EqMidFrequencyRaw",221,0,127,0},
 {"effects.ti2EqMidQRaw",222,0,127,0},{"effects.ti2EqHighGainRaw",224,0,127,0},
 {"effects.ti2EqHighFrequencyRaw",174,0,127,0},
 {"effects.characterType",282,0,8,0},
 {"effects.drive",229,0,127,0},{"effects.distortionMix",328,0,127,0},
 {"effects.distortionTreble",326,0,127,0},{"effects.distortionHighCutHz",327,0,127,0},
 {"effects.distortionTone",330,0,127,0},{"effects.distortionQuality",329,0,127,0},
 {"effects.distortionType",228,0,25,0},
 {"effects.ti2DistortionDriveRaw",229,0,127,0},{"effects.ti2DistortionMixRaw",328,0,127,0},
 {"effects.ti2DistortionTrebleRaw",326,0,127,0},{"effects.ti2DistortionHighCutRaw",327,0,127,0},
 {"effects.ti2DistortionToneRaw",330,0,127,0},{"effects.ti2DistortionQualityRaw",329,0,127,0},
 {"effects.characterAmount",225,0,127,0},{"effects.characterTuneHz",226,0,127,0},
 {"effects.ti2CharacterAmountRaw",225,0,127,0},{"effects.ti2CharacterTuneRaw",226,0,127,0},
 {"ti2ControlSmoothMode",153,0,20,0},{"ti2PatchVolumeRaw",91,0,127,0}
};
inline const ParameterBinding* parameterBinding(std::string_view id)noexcept {
 for(const auto& binding:parameterBindings)if(binding.id==id)return &binding;return nullptr;
}
inline std::optional<unsigned> parameterByte(const ParameterBinding& binding,double plain)noexcept {
 if(!std::isfinite(plain)||plain<binding.minimum||plain>binding.maximum||plain!=std::floor(plain))return {};
 const auto byte=int(plain)+binding.offset;if(byte<0||byte>127)return {};return unsigned(byte);
}
} // namespace virion::ti2::live_controls
