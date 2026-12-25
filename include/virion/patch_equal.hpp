#pragma once
#include "patch.hpp"

namespace virion {
namespace detail {
template<class T> inline bool patchValueEqual(const T& a,const T& b) { return a==b; }
template<class T,std::size_t N> inline bool patchValueEqual(const std::array<T,N>& a,const std::array<T,N>& b);
inline bool patchValueEqual(const EnvelopeSettings& a,const EnvelopeSettings& b) {
    return patchValueEqual(a.attack,b.attack) &&
        patchValueEqual(a.decay,b.decay) &&
        patchValueEqual(a.sustain,b.sustain) &&
        patchValueEqual(a.release,b.release);
}
inline bool patchValueEqual(const LfoSettings& a,const LfoSettings& b) {
    return patchValueEqual(a.waveform,b.waveform) &&
        patchValueEqual(a.rateHz,b.rateHz) &&
        patchValueEqual(a.tempoSync,b.tempoSync) &&
        patchValueEqual(a.beatsPerCycle,b.beatsPerCycle);
}
inline bool patchValueEqual(const TIMatrixSlot& a, const TIMatrixSlot& b) {
    return a.source == b.source && a.destinations == b.destinations && a.amounts == b.amounts;
}
inline bool patchValueEqual(const TILfoControls& a, const TILfoControls& b) {
    return a.envelope == b.envelope && a.mono == b.mono && a.contour == b.contour &&
        a.keyFollow == b.keyFollow && a.trigger == b.trigger && a.fade == b.fade &&
        a.destination == b.destination && a.extraWave == b.extraWave && a.amount == b.amount;
}
inline bool patchValueEqual(const TIModulationSettings& a, const TIModulationSettings& b) {
    return a.enabled == b.enabled && patchValueEqual(a.slots, b.slots) &&
        patchValueEqual(a.lfos, b.lfos) && a.softDestinations == b.softDestinations &&
        a.softNames == b.softNames && a.lfo1Depths == b.lfo1Depths && a.lfo2Depths == b.lfo2Depths &&
        a.portamento == b.portamento && a.noiseColor == b.noiseColor &&
        a.bendUp == b.bendUp && a.bendDown == b.bendDown &&
        a.classicFmSource == b.classicFmSource && a.classicFmAmount == b.classicFmAmount &&
        a.filterFmDepth == b.filterFmDepth && a.velocityFmDepth == b.velocityFmDepth && a.punch == b.punch && a.lfo3Rate == b.lfo3Rate && a.lfo3Wave == b.lfo3Wave && a.lfo3Sync == b.lfo3Sync &&
        a.lfo3Beats == b.lfo3Beats;
}
inline bool patchValueEqual(const ModSlot& a,const ModSlot& b) {
    return patchValueEqual(a.source,b.source) &&
        patchValueEqual(a.destination,b.destination) &&
        patchValueEqual(a.amount,b.amount);
}
inline bool patchValueEqual(const ModMatrixTarget& a,const ModMatrixTarget& b) {
    return a.destination==b.destination && patchValueEqual(a.amount,b.amount);
}
inline bool patchValueEqual(const ModMatrixSlot& a,const ModMatrixSlot& b) {
    return a.source==b.source && patchValueEqual(a.targets,b.targets);
}
inline bool patchValueEqual(const EffectsSettings& a,const EffectsSettings& b) {
#define VIRION_EQUAL_FX_FIELD(type,name,initial,minimum,maximum) if(!patchValueEqual(a.name,b.name))return false;
    VIRION_EXTENDED_EFFECT_FIELDS(VIRION_EQUAL_FX_FIELD)
#undef VIRION_EQUAL_FX_FIELD
    return patchValueEqual(a.drive,b.drive) &&
        patchValueEqual(a.distortionMix,b.distortionMix) &&
        patchValueEqual(a.chorusRateHz,b.chorusRateHz) &&
        patchValueEqual(a.chorusDepthMs,b.chorusDepthMs) &&
        patchValueEqual(a.chorusMix,b.chorusMix) &&
        patchValueEqual(a.delaySeconds,b.delaySeconds) &&
        patchValueEqual(a.delayFeedback,b.delayFeedback) &&
        patchValueEqual(a.delayMix,b.delayMix) &&
        patchValueEqual(a.delaySync,b.delaySync) &&
        patchValueEqual(a.delayBeats,b.delayBeats) &&
        patchValueEqual(a.reverbSize,b.reverbSize) &&
        patchValueEqual(a.reverbDamping,b.reverbDamping) &&
        patchValueEqual(a.reverbMix,b.reverbMix);
}
inline bool patchValueEqual(const ArpUserStep& a,const ArpUserStep& b) {
    return patchValueEqual(a.length,b.length) &&
        patchValueEqual(a.velocity,b.velocity) &&
        patchValueEqual(a.enabled,b.enabled);
}
inline bool patchValueEqual(const ArpSettings& a,const ArpSettings& b) {
    return patchValueEqual(a.mode,b.mode) &&
        patchValueEqual(a.pattern,b.pattern) &&
        patchValueEqual(a.octaves,b.octaves) &&
        patchValueEqual(a.clock,b.clock) &&
        patchValueEqual(a.noteLength,b.noteLength) &&
        patchValueEqual(a.swing,b.swing) &&
        patchValueEqual(a.userLength,b.userLength) &&
        patchValueEqual(a.hold,b.hold) &&
        patchValueEqual(a.tempoSync,b.tempoSync) &&
        patchValueEqual(a.tempo,b.tempo) &&
        patchValueEqual(a.steps,b.steps);
}
template<class T,std::size_t N> inline bool patchValueEqual(const std::array<T,N>& a,const std::array<T,N>& b) {
    for(std::size_t i=0;i<N;++i)if(!patchValueEqual(a[i],b[i]))return false;
    return true;
}
} // namespace detail
// Compare values explicitly: object padding is not part of patch identity.
// The preset field coverage test checks every serialized field independently.
inline bool samePatch(const Patch& a,const Patch& b) {
    return detail::patchValueEqual(a.keyMode,b.keyMode) &&
        detail::patchValueEqual(a.oscillator1,b.oscillator1) &&
        detail::patchValueEqual(a.oscillator2,b.oscillator2) &&
        detail::patchValueEqual(a.oscillatorMix,b.oscillatorMix) &&
        detail::patchValueEqual(a.detuneCents,b.detuneCents) &&
        detail::patchValueEqual(a.pulseWidth,b.pulseWidth) &&
        detail::patchValueEqual(a.oscillator1Semitones,b.oscillator1Semitones) &&
        detail::patchValueEqual(a.oscillator2Semitones,b.oscillator2Semitones) &&
        detail::patchValueEqual(a.pulseWidth2,b.pulseWidth2) &&
        detail::patchValueEqual(a.subLevel,b.subLevel) &&
        detail::patchValueEqual(a.noiseLevel,b.noiseLevel) &&
        detail::patchValueEqual(a.subWaveform,b.subWaveform) &&
        detail::patchValueEqual(a.oscillator3,b.oscillator3) &&
        detail::patchValueEqual(a.wavetableIds,b.wavetableIds) &&
        detail::patchValueEqual(a.classicWaveIds,b.classicWaveIds) &&
        detail::patchValueEqual(a.classicShapes,b.classicShapes) &&
        detail::patchValueEqual(a.classicWaveBlends,b.classicWaveBlends) &&
        detail::patchValueEqual(a.classicKeyFollow,b.classicKeyFollow) &&
        detail::patchValueEqual(a.classicKeyFollowOverride,b.classicKeyFollowOverride) &&
        detail::patchValueEqual(a.wavetablePositions,b.wavetablePositions) &&
        detail::patchValueEqual(a.wavetableInterpolation,b.wavetableInterpolation) &&
        detail::patchValueEqual(a.ti2OutputHighpass,b.ti2OutputHighpass) &&
        detail::patchValueEqual(a.ti2WaveBootstrap,b.ti2WaveBootstrap) &&
        detail::patchValueEqual(a.ti2ClassicPulseWidth,b.ti2ClassicPulseWidth) &&
        detail::patchValueEqual(a.ti2LevelCalibration,b.ti2LevelCalibration) &&
        detail::patchValueEqual(a.ti2OscillatorMix,b.ti2OscillatorMix) &&
        detail::patchValueEqual(a.ti2ClassicSourceGain,b.ti2ClassicSourceGain) &&
        detail::patchValueEqual(a.ti2ClassicCoupled,b.ti2ClassicCoupled) &&
        detail::patchValueEqual(a.ti2PitchControls,b.ti2PitchControls) &&
        detail::patchValueEqual(a.ti2UnisonMix,b.ti2UnisonMix) &&
        detail::patchValueEqual(a.ti2PanRaw,b.ti2PanRaw) &&
        detail::patchValueEqual(a.ti2UnisonSpreadRaw,b.ti2UnisonSpreadRaw) &&
        detail::patchValueEqual(a.ti2TransposeRaw,b.ti2TransposeRaw) &&
        detail::patchValueEqual(a.ti2FineRaw,b.ti2FineRaw) &&
        detail::patchValueEqual(a.ti2UnisonDetuneRaw,b.ti2UnisonDetuneRaw) &&
        detail::patchValueEqual(a.ti2CoarseRaw,b.ti2CoarseRaw) &&
        detail::patchValueEqual(a.ti2KeyfollowRaw,b.ti2KeyfollowRaw) &&
        detail::patchValueEqual(a.ti2WavePhase,b.ti2WavePhase) &&
        detail::patchValueEqual(a.ti2GrainMode,b.ti2GrainMode) &&
        detail::patchValueEqual(a.ti2GrainSpread,b.ti2GrainSpread) &&
        detail::patchValueEqual(a.ti2GrainShift,b.ti2GrainShift) &&
        detail::patchValueEqual(a.ti2GrainDetune,b.ti2GrainDetune) &&
        detail::patchValueEqual(a.ti2WavePWM,b.ti2WavePWM) &&
        detail::patchValueEqual(a.ti2WavePWMWidth,b.ti2WavePWMWidth) &&
        detail::patchValueEqual(a.ti2WavePWMDetune,b.ti2WavePWMDetune) &&
        detail::patchValueEqual(a.ti2WaveFmAmount,b.ti2WaveFmAmount) &&
        detail::patchValueEqual(a.ti2WaveFmMode,b.ti2WaveFmMode) &&
        detail::patchValueEqual(a.ti2OscInitPhase,b.ti2OscInitPhase) &&
        detail::patchValueEqual(a.ti2HyperSaw,b.ti2HyperSaw) &&
        detail::patchValueEqual(a.hyperDensity,b.hyperDensity) &&
        detail::patchValueEqual(a.hyperSpread,b.hyperSpread) &&
        detail::patchValueEqual(a.hyperSync,b.hyperSync) &&
        detail::patchValueEqual(a.wavetableSharpness,b.wavetableSharpness) &&
        detail::patchValueEqual(a.oscillator3Level,b.oscillator3Level) &&
        detail::patchValueEqual(a.oscillator3Semitones,b.oscillator3Semitones) &&
        detail::patchValueEqual(a.oscillator3DetuneCents,b.oscillator3DetuneCents) &&
        detail::patchValueEqual(a.ringModLevel,b.ringModLevel) &&
        detail::patchValueEqual(a.oscillator12Level,b.oscillator12Level) &&
        detail::patchValueEqual(a.oscillatorSectionGain,b.oscillatorSectionGain) &&
        detail::patchValueEqual(a.fmMode,b.fmMode) &&
        detail::patchValueEqual(a.fmAmount,b.fmAmount) &&
        detail::patchValueEqual(a.oscillatorSync,b.oscillatorSync) &&
        detail::patchValueEqual(a.unison,b.unison) &&
        detail::patchValueEqual(a.unisonDetuneCents,b.unisonDetuneCents) &&
        detail::patchValueEqual(a.unisonStereoSpread,b.unisonStereoSpread) &&
        detail::patchValueEqual(a.unisonPhaseSpread,b.unisonPhaseSpread) &&
        detail::patchValueEqual(a.cutoffHz,b.cutoffHz) &&
        detail::patchValueEqual(a.resonanceQ,b.resonanceQ) &&
        detail::patchValueEqual(a.gain,b.gain) &&
        detail::patchValueEqual(a.amplitudeVelocityAmount,b.amplitudeVelocityAmount) &&
        detail::patchValueEqual(a.ti2AmplitudeVelocity,b.ti2AmplitudeVelocity) &&
        detail::patchValueEqual(a.ti2AmplitudeVelocityDepth,b.ti2AmplitudeVelocityDepth) &&
        detail::patchValueEqual(a.filter1Mode,b.filter1Mode) &&
        detail::patchValueEqual(a.filter2Mode,b.filter2Mode) &&
        detail::patchValueEqual(a.cutoff2Hz,b.cutoff2Hz) &&
        detail::patchValueEqual(a.resonance2Q,b.resonance2Q) &&
        detail::patchValueEqual(a.filterRouting,b.filterRouting) &&
        detail::patchValueEqual(a.filterBalance,b.filterBalance) &&
        detail::patchValueEqual(a.ti2ClassicFilters,b.ti2ClassicFilters) &&
        detail::patchValueEqual(a.ti2Serial6,b.ti2Serial6) &&
        detail::patchValueEqual(a.ti2ParallelMix,b.ti2ParallelMix) &&
        detail::patchValueEqual(a.analogDriveRaw,b.analogDriveRaw) &&
        detail::patchValueEqual(a.filterEnvelopeOctaves,b.filterEnvelopeOctaves) &&
        detail::patchValueEqual(a.keyTracking,b.keyTracking) &&
        detail::patchValueEqual(a.velocityToCutoff,b.velocityToCutoff) &&
        detail::patchValueEqual(a.filter1EnvelopeOctaves,b.filter1EnvelopeOctaves) &&
        detail::patchValueEqual(a.filter2EnvelopeOctaves,b.filter2EnvelopeOctaves) &&
        detail::patchValueEqual(a.filter1EnvelopePositive,b.filter1EnvelopePositive) &&
        detail::patchValueEqual(a.filter2EnvelopePositive,b.filter2EnvelopePositive) &&
        detail::patchValueEqual(a.filter1KeyTracking,b.filter1KeyTracking) &&
        detail::patchValueEqual(a.filter2KeyTracking,b.filter2KeyTracking) &&
        detail::patchValueEqual(a.filterKeytrackBase,b.filterKeytrackBase) &&
        detail::patchValueEqual(a.filterCutoffLink,b.filterCutoffLink) &&
        detail::patchValueEqual(a.filter2OffsetSemitones,b.filter2OffsetSemitones) &&
        detail::patchValueEqual(a.filter1VelocityEnvelope,b.filter1VelocityEnvelope) &&
        detail::patchValueEqual(a.filter2VelocityEnvelope,b.filter2VelocityEnvelope) &&
        detail::patchValueEqual(a.filter1VelocityResonance,b.filter1VelocityResonance) &&
        detail::patchValueEqual(a.filter2VelocityResonance,b.filter2VelocityResonance) &&
        detail::patchValueEqual(a.filterEnvelopeSlope,b.filterEnvelopeSlope) &&
        detail::patchValueEqual(a.filterSaturation,b.filterSaturation) &&
        detail::patchValueEqual(a.pan,b.pan) &&
        detail::patchValueEqual(a.amplitude,b.amplitude) &&
        detail::patchValueEqual(a.ti2Amplitude,b.ti2Amplitude) &&
        detail::patchValueEqual(a.ti2AmplitudeControls,b.ti2AmplitudeControls) &&
        detail::patchValueEqual(a.ti2FilterEnvelope,b.ti2FilterEnvelope) &&
        detail::patchValueEqual(a.ti2FilterEnvelopeControls,b.ti2FilterEnvelopeControls) &&
        detail::patchValueEqual(a.filterEnvelope,b.filterEnvelope) &&
        detail::patchValueEqual(a.modulationEnvelopes,b.modulationEnvelopes) &&
        detail::patchValueEqual(a.lfos,b.lfos) &&
        detail::patchValueEqual(a.modulation,b.modulation) &&
        detail::patchValueEqual(a.modulationMatrix,b.modulationMatrix) &&
        detail::patchValueEqual(a.tiModulation,b.tiModulation) &&
        detail::patchValueEqual(a.effects,b.effects) &&
        detail::patchValueEqual(a.arpeggiator,b.arpeggiator);
}
} // namespace virion
