#pragma once
#include "dsp.hpp"
#include "key_mode.hpp"
#include "ti_modulation.hpp"
#include "arp_settings.hpp"
#include "extended_effect_fields.hpp"

namespace virion {
enum class FmMode { off, linear, exponential };
enum class SubWaveform { sine, square, triangle };
enum class UnisonCount { one = 1, two, three, four, five, six, seven, eight };
enum class FilterRouting { serial, parallel, serial6, split };
enum class ModSource { none, lfo1, lfo2, filterEnvelope, envelope1, envelope2,
                       velocity, key, modWheel, aftertouch, amplitudeEnvelope, arpeggiator };
enum class ModDestination { pitch, cutoff1, cutoff2, pulseWidth, oscillatorMix, amplitude, pan,
    wavetablePosition1, wavetablePosition2, wavetablePosition3, classicShape1, classicShape2, classicShape3, none };
struct ModSlot {
    ModSource source = ModSource::none;
    ModDestination destination = ModDestination::cutoff1;
    double amount = 0.0;
};
struct ModMatrixTarget {
    ModDestination destination = ModDestination::none;
    double amount = 0.0;
};
struct ModMatrixSlot {
    ModSource source = ModSource::none;
    std::array<ModMatrixTarget,3> targets{};
};
// The TI added targets to the six slots of the earlier matrix. Retain the
// original routing evaluation order for patches imported by earlier Virion.
inline constexpr std::array<std::size_t,6> tiMatrixOriginalTargetCounts{{1,2,3,1,1,1}};
using ModMatrix = std::array<ModMatrixSlot,tiMatrixOriginalTargetCounts.size()>;
struct EffectsSettings {
    double drive = 1.0, distortionMix = 0.0;
    double chorusRateHz = 0.3, chorusDepthMs = 3.0, chorusMix = 0.0;
    double delaySeconds = 0.375, delayFeedback = 0.35, delayMix = 0.0;
    bool delaySync = false;
    double delayBeats = 0.75;
    double reverbSize = 0.7, reverbDamping = 0.4, reverbMix = 0.0;
#define VIRION_DECLARE_FX(type,name,value,low,high) type name=value;
    VIRION_EXTENDED_EFFECT_FIELDS(VIRION_DECLARE_FX)
#undef VIRION_DECLARE_FX
};
inline LfoWave tiLfoWaveform(LfoWave basic, unsigned extra) {
    return extra == 0 ? basic : LfoWave(std::min(extra,63u)+4);
}

struct Patch {
    KeyMode keyMode = KeyMode::poly;
    Waveform oscillator1 = Waveform::saw, oscillator2 = Waveform::saw;
    double oscillatorMix = 0.5, detuneCents = 7.0, pulseWidth = 0.5;
    double oscillator1Semitones = 0.0, oscillator2Semitones = 0.0, pulseWidth2 = 0.5;
    double subLevel = 0.0, noiseLevel = 0.0;
    SubWaveform subWaveform = SubWaveform::sine;
    Waveform oscillator3 = Waveform::saw;
    std::array<std::uint8_t, 3> wavetableIds{}, classicWaveIds{};
    std::array<double, 3> classicShapes{},classicWaveBlends{};
    std::array<double,2> classicKeyFollow{{1,1}};
    std::array<bool,2> classicKeyFollowOverride{};
    std::array<double, 3> wavetablePositions{};
    std::array<bool, 3> wavetableInterpolation{{true, true, true}};
    bool ti2OutputHighpass=false,ti2WaveBootstrap=false,ti2ClassicPulseWidth=false;
    bool ti2LevelCalibration=false,ti2OscillatorMix=false,ti2ClassicSourceGain=false;
    // Opt-in captured 48-kHz coupled spectral-source profile; raw UI renderer
    // eligibility has not yet been recovered for automatic SysEx selection.
    bool ti2ClassicCoupled=false;
    bool ti2PitchControls=false;
    // Fixed-phase TI sum/pan/taper adapter; full bus scheduling remains separate.
    bool ti2UnisonMix=false;
    std::uint8_t ti2PanRaw=64,ti2UnisonSpreadRaw=127;
    std::uint8_t ti2TransposeRaw=64,ti2FineRaw=32,ti2UnisonDetuneRaw=0;
    std::array<std::uint8_t,2> ti2CoarseRaw{{64,64}},ti2KeyfollowRaw{{96,96}};
    bool ti2WavePhase=false;
    std::array<std::uint8_t,3> ti2GrainMode{},ti2GrainSpread{},ti2GrainShift{},ti2GrainDetune{};
    std::array<bool,3> ti2WavePWM{};
    std::array<std::uint8_t,3> ti2WavePWMWidth{},ti2WavePWMDetune{};
    std::uint8_t ti2WaveFmAmount=0,ti2WaveFmMode=0,ti2OscInitPhase=0;
    std::array<bool,3> ti2HyperSaw{};
    std::array<std::uint8_t,3> hyperDensity{},hyperSpread{},hyperSync{};
    std::array<std::uint8_t, 3> wavetableSharpness{}; // Original continuous TI index control.
    double oscillator3Level = 0.0, oscillator3Semitones = 0.0, oscillator3DetuneCents = 0.0;
    double ringModLevel = 0.0, oscillator12Level = 1.0;
    double oscillatorSectionGain = 1.0;
    FmMode fmMode = FmMode::off;
    double fmAmount = 0.0;
    bool oscillatorSync = false;
    UnisonCount unison = UnisonCount::one;
    double unisonDetuneCents = 12.0, unisonStereoSpread = 0.7, unisonPhaseSpread = 0.75;
    double cutoffHz = 5000.0, resonanceQ = 0.707, gain = 0.18;
    double amplitudeVelocityAmount = 1.0;
    bool ti2AmplitudeVelocity=false;
    std::uint8_t ti2AmplitudeVelocityDepth=64;
    FilterMode filter1Mode = FilterMode::lowpass12;
    FilterMode filter2Mode = FilterMode::bypass;
    double cutoff2Hz = 1200.0, resonance2Q = 0.707;
    FilterRouting filterRouting = FilterRouting::serial;
    double filterBalance = 0.5;
    bool ti2ClassicFilters=true,ti2Serial6=false,ti2ParallelMix=false;
    std::uint8_t analogDriveRaw=64;
    // Cutoff modulation units are octaves; key tracking 1 follows semitones 1:1.
    double filterEnvelopeOctaves = 0.0, keyTracking = 0.0, velocityToCutoff = 0.0;
    double filter1EnvelopeOctaves=0,filter2EnvelopeOctaves=0;
    bool filter1EnvelopePositive=true,filter2EnvelopePositive=true;
    double filter1KeyTracking=0,filter2KeyTracking=0;
    std::uint8_t filterKeytrackBase=60;
    bool filterCutoffLink=false;
    double filter2OffsetSemitones=0;
    double filter1VelocityEnvelope=0,filter2VelocityEnvelope=0;
    double filter1VelocityResonance=0,filter2VelocityResonance=0;
    // Retained TI controls awaiting their corresponding DSP implementations.
    std::uint8_t filterEnvelopeSlope=64,filterSaturation=0;
    double pan = 0.0;
    EnvelopeSettings amplitude;
    // Imported raw amplitude controls: attack, decay, sustain, slope, release.
    // Used when the host installs the user's TI2 envelope resource.
    bool ti2Amplitude=false;
    std::array<std::uint8_t,5> ti2AmplitudeControls{{0,0,127,64,0}};
    bool ti2FilterEnvelope=false;
    // Raw54,55,56,58 use slots0,1,2,4. Slot3 is reconstructed from the
    // existing serialized filterEnvelopeSlope field, preserving its MPC ID.
    std::array<std::uint8_t,5> ti2FilterEnvelopeControls{{0,0,0,64,0}};
    EnvelopeSettings filterEnvelope{0.005, 0.25, 0.0, 0.2};
    std::array<EnvelopeSettings, 2> modulationEnvelopes{};
    std::array<LfoSettings, 2> lfos{};
    std::array<ModSlot, 32> modulation{};
    TIModulationSettings tiModulation;
    EffectsSettings effects;
    ArpSettings arpeggiator;
    ModMatrix modulationMatrix{};
};


// Imported OSC3 Pulse and the pulse component of its Classic continuation
// share oscillator 2's duty/modulation bus. Native-authored routes stay intact.
inline unsigned classicWidthSource(bool narrow, bool originalMix, Waveform third,
                                   unsigned oscillator) noexcept {
    return oscillator==1 || (oscillator==2 && narrow && originalMix &&
        (third==Waveform::pulse || third==Waveform::classic)) ? 1u : 0u;
}
inline unsigned classicWidthSource(const Patch& patch,unsigned oscillator) noexcept {
    return classicWidthSource(patch.ti2ClassicPulseWidth,patch.ti2OscillatorMix,
                              patch.oscillator3,oscillator);
}

inline void sanitize(EnvelopeSettings& env) {
    env.attack = bounded(env.attack, 0.0, 30.0, 0.01);
    env.decay = bounded(env.decay, 0.0, 30.0, 0.15);
    env.sustain = bounded(env.sustain, 0.0, 1.0, 0.65);
    env.release = bounded(env.release, 0.0, 30.0, 0.25);
}
inline EffectsSettings sanitized(EffectsSettings fx) {
    fx.drive = bounded(fx.drive, 1.0, 20.0, 1.0);
    fx.distortionMix = bounded(fx.distortionMix, 0.0, 1.0, 0.0);
    fx.chorusRateHz = bounded(fx.chorusRateHz, 0.01, 10.0, 0.3);
    fx.chorusDepthMs = bounded(fx.chorusDepthMs, 0.0, 8.0, 3.0);
    fx.chorusMix = bounded(fx.chorusMix, 0.0, 1.0, 0.0);
    fx.delaySeconds = bounded(fx.delaySeconds, 0.001, 2.0, 0.375);
    fx.delayFeedback = bounded(fx.delayFeedback, 0.0, 0.95, 0.35);
    fx.delayMix = bounded(fx.delayMix, 0.0, 1.0, 0.0);
    fx.delayBeats = bounded(fx.delayBeats, 0.03125, 16.0, 0.75);
    fx.reverbSize = bounded(fx.reverbSize, 0.0, 1.0, 0.7);
    fx.reverbDamping = bounded(fx.reverbDamping, 0.0, 0.95, 0.4);
    fx.reverbMix = bounded(fx.reverbMix, 0.0, 1.0, 0.0);
#define VIRION_SANITIZE_FX(type,name,value,low,high) fx.name=static_cast<type>(bounded(double(fx.name),low,high,value));
    VIRION_EXTENDED_EFFECT_FIELDS(VIRION_SANITIZE_FX)
#undef VIRION_SANITIZE_FX
    return fx;
}
inline bool independentTI2RingMix(const Patch& patch) noexcept {
    // The recovered ring placement is qualified with ordinary filters and
    // the separate saturation stage bypassed.
    return patch.ti2OscillatorMix && patch.ti2ClassicFilters && patch.filterSaturation==0 &&
        patch.filter1Mode<=FilterMode::notch && patch.filter2Mode<=FilterMode::notch;
}
// Recovered filters interpret this value as a reversible raw-control carrier.
// Raw127 maps to20480 here; it is not a measured physical cutoff in Hz.
// F1 saturation does not change the independent ordinary parallel F2.
// The persisted parallel-mix marker survives stored-only saturation edits.
// Legacy false/false model flags remain generic until original preset reimport.
inline bool independentTI2ParallelFilter2(const Patch& patch) noexcept {
    return patch.ti2OscillatorMix && patch.tiModulation.enabled && patch.ti2ParallelMix &&
        patch.filterRouting==FilterRouting::parallel &&
        patch.filter1Mode<=FilterMode::notch && patch.filter2Mode<=FilterMode::notch;
}
inline bool recoveredTI2Filter(const Patch& patch,unsigned which) noexcept {
    return patch.ti2ClassicFilters || (which==1 && independentTI2ParallelFilter2(patch));
}
inline double filterCutoffMaximum(const Patch& patch,double sampleRate,unsigned which) {
    const bool recovered=recoveredTI2Filter(patch,which) || analogFilterMode(which?patch.filter2Mode:patch.filter1Mode);
    return recovered?std::max(20480.0,sampleRate*.45):sampleRate*.45;
}
inline Patch sanitized(Patch patch, double sampleRate) {
    if (int(patch.keyMode) < 0 || int(patch.keyMode) > 5) patch.keyMode = KeyMode::poly;
    for (auto& identity : patch.classicWaveIds) identity = std::min<std::uint8_t>(identity, 63);
    for(auto& follow:patch.classicKeyFollow) {
        follow=bounded(follow,-2,2,1);
        if(std::abs(follow-1)<=1./32+1e-6)follow=1;
    }
    for(size_t i=0;i<3;++i)patch.classicWaveBlends[i]=patch.classicWaveIds[i]>=63?0:bounded(patch.classicWaveBlends[i],0,1,0);
    for (auto& shape : patch.classicShapes) shape = bounded(shape, 0, 1, 0);
    patch.ti2WaveFmAmount=std::min(patch.ti2WaveFmAmount,std::uint8_t{127});
    patch.ti2WaveFmMode=std::min(patch.ti2WaveFmMode,std::uint8_t{1});
    patch.ti2PanRaw=std::min(patch.ti2PanRaw,std::uint8_t{127});patch.ti2UnisonSpreadRaw=std::min(patch.ti2UnisonSpreadRaw,std::uint8_t{127});
    patch.ti2TransposeRaw=std::min(patch.ti2TransposeRaw,std::uint8_t{127});patch.ti2FineRaw=std::min(patch.ti2FineRaw,std::uint8_t{127});patch.ti2UnisonDetuneRaw=std::min(patch.ti2UnisonDetuneRaw,std::uint8_t{127});
    for(unsigned i=0;i<2;++i){patch.ti2CoarseRaw[i]=std::min(patch.ti2CoarseRaw[i],std::uint8_t{127});patch.ti2KeyfollowRaw[i]=std::min(patch.ti2KeyfollowRaw[i],std::uint8_t{127});}
    patch.ti2OscInitPhase=std::min(patch.ti2OscInitPhase,std::uint8_t{127});
    for(auto& mode:patch.ti2GrainMode)mode=mode>=4?std::min(mode,std::uint8_t{7}):0;
    for(auto* values:{&patch.ti2GrainSpread,&patch.ti2GrainShift,&patch.ti2GrainDetune})for(auto& raw:*values)raw=std::min(raw,std::uint8_t{127});
    for(auto& raw:patch.ti2WavePWMWidth)raw=std::min(raw,std::uint8_t{127});
    for(auto& raw:patch.ti2WavePWMDetune)raw=std::min(raw,std::uint8_t{127});
    for(auto& raw:patch.hyperDensity)raw=std::min(raw,std::uint8_t{127});
    for(auto& raw:patch.hyperSync)raw=std::min(raw,std::uint8_t{127});
    for(auto& raw:patch.hyperSpread)raw=std::min(raw,std::uint8_t{127});
    for(auto& raw:patch.wavetableSharpness)raw=std::min(raw,std::uint8_t{127});
    for (auto& identity : patch.wavetableIds) identity = std::min<std::uint8_t>(identity, 99);
    for (auto& position : patch.wavetablePositions) position = bounded(position, 0, 1, 0);
    patch.oscillatorSectionGain=bounded(patch.oscillatorSectionGain,0.0,2.0,1.0);
    patch.oscillatorMix = bounded(patch.oscillatorMix, 0.0, 1.0, 0.5);
    patch.detuneCents = bounded(patch.detuneCents, -100.0, 100.0, 0.0);
    patch.pulseWidth = bounded(patch.pulseWidth, patch.ti2ClassicPulseWidth?0.0:0.05, patch.ti2ClassicPulseWidth?1.0:0.95, 0.5);
    patch.pulseWidth2 = bounded(patch.pulseWidth2, patch.ti2ClassicPulseWidth?0.0:0.05, patch.ti2ClassicPulseWidth?1.0:0.95, 0.5);
    patch.oscillator1Semitones = bounded(patch.oscillator1Semitones, -96.0, 96.0, 0.0);
    patch.oscillator2Semitones = bounded(patch.oscillator2Semitones, -96.0, 96.0, 0.0);
    patch.subLevel = bounded(patch.subLevel, 0.0, 1.0, 0.0);
    patch.noiseLevel = bounded(patch.noiseLevel, 0.0, 1.0, 0.0);
    patch.oscillator3Level = bounded(patch.oscillator3Level, 0.0, 1.0, 0.0);
    patch.oscillator3Semitones = bounded(patch.oscillator3Semitones, -48.0, 48.0, 0.0);
    patch.oscillator3DetuneCents = bounded(patch.oscillator3DetuneCents, -100.0, 100.0, 0.0);
    patch.ringModLevel = bounded(patch.ringModLevel, 0.0, 1.0, 0.0);
    patch.fmAmount = bounded(patch.fmAmount, 0.0, 48.0, 0.0);
    patch.oscillator12Level = bounded(patch.oscillator12Level, 0.0, 1.0, 1.0);
    if (static_cast<int>(patch.unison) < 1 || static_cast<int>(patch.unison) > 8) patch.unison = UnisonCount::one;
    patch.unisonDetuneCents = bounded(patch.unisonDetuneCents, 0.0, 100.0, 12.0);
    patch.unisonStereoSpread = bounded(patch.unisonStereoSpread, 0.0, 1.0, 0.7);
    patch.unisonPhaseSpread = bounded(patch.unisonPhaseSpread, 0.0, 1.0, 0.75);
    patch.cutoffHz = bounded(patch.cutoffHz, 20.0, filterCutoffMaximum(patch,sampleRate,0), 1000.0);
    patch.cutoff2Hz = bounded(patch.cutoff2Hz, 20.0, filterCutoffMaximum(patch,sampleRate,1), 1200.0);
    patch.resonanceQ = bounded(patch.resonanceQ, 0.5, 10.0, 0.707);
    patch.resonance2Q = bounded(patch.resonance2Q, 0.5, 10.0, 0.707);
    patch.gain = bounded(patch.gain, 0.0, 1.0, 0.18);
    patch.amplitudeVelocityAmount = bounded(patch.amplitudeVelocityAmount, -1.0, 1.0, 1.0);
    patch.ti2AmplitudeVelocityDepth=std::min(patch.ti2AmplitudeVelocityDepth,std::uint8_t{127});
    patch.filterEnvelopeOctaves = bounded(patch.filterEnvelopeOctaves, -8.0, 8.0, 0.0);
    patch.keyTracking = bounded(patch.keyTracking, -2.0, 2.0, 0.0);
    patch.velocityToCutoff = bounded(patch.velocityToCutoff, -8.0, 8.0, 0.0);
    patch.analogDriveRaw=std::min(patch.analogDriveRaw,std::uint8_t{127});
    patch.filterBalance = bounded(patch.filterBalance, 0.0, 1.0, 0.5);
    for(auto* value:{&patch.filter1EnvelopeOctaves,&patch.filter2EnvelopeOctaves})*value=bounded(*value,0,8,0);
    for(auto* value:{&patch.filter1KeyTracking,&patch.filter2KeyTracking})*value=bounded(*value,-2,2,0);
    for(auto* value:{&patch.filter1VelocityEnvelope,&patch.filter2VelocityEnvelope,&patch.filter1VelocityResonance,&patch.filter2VelocityResonance})*value=bounded(*value,-1,1,0);
    patch.filterKeytrackBase=std::min(patch.filterKeytrackBase,std::uint8_t{127});
    patch.filter2OffsetSemitones=bounded(patch.filter2OffsetSemitones,-64,63,0);
    patch.filterEnvelopeSlope=std::min(patch.filterEnvelopeSlope,std::uint8_t{127});
    patch.filterSaturation=std::min(patch.filterSaturation,std::uint8_t{14});
    patch.pan = bounded(patch.pan, -1.0, 1.0, 0.0);
    for(auto& raw:patch.ti2AmplitudeControls)raw=std::min(raw,std::uint8_t{127});
    for(auto& raw:patch.ti2FilterEnvelopeControls)raw=std::min(raw,std::uint8_t{127});
    sanitize(patch.amplitude); sanitize(patch.filterEnvelope);
    for (auto& env : patch.modulationEnvelopes) sanitize(env);
    for (auto& lfo : patch.lfos) {
        lfo.rateHz = bounded(lfo.rateHz, 0.01, 40.0, 1.0);
        lfo.beatsPerCycle = bounded(lfo.beatsPerCycle, 0.0625, 64.0, 1.0);
    }
    for (auto& slot : patch.modulation) slot.amount = bounded(slot.amount, -48.0, 48.0, 0.0);
    for (auto& slot : patch.modulationMatrix)
        for (auto& target : slot.targets) target.amount = bounded(target.amount, -48.0, 48.0, 0.0);
    auto& ti = patch.tiModulation;
    const auto depth = [](std::int8_t value) { return std::clamp<int>(value, -64, 63); };
    for (auto& slot : ti.slots) {
        if (slot.source >= 40) slot.source = 0;
        for (auto& destination : slot.destinations) if (destination >= 128) destination = 0;
        for (auto& amount : slot.amounts) amount = depth(amount);
    }
    for (auto& amount : ti.lfo1Depths) amount = depth(amount);
    for (auto& amount : ti.lfo2Depths) amount = depth(amount);
    for (unsigned i = 0; i < ti.lfos.size(); ++i) {
        auto& lfo = ti.lfos[i];
        lfo.contour = depth(lfo.contour);
        lfo.destination = std::min<int>(lfo.destination, i == 2 ? 6 : 127);
        lfo.amount = i == 2 ? std::max<int>(lfo.amount, 0) : depth(lfo.amount);
        lfo.trigger = std::min<int>(lfo.trigger, 127);
        lfo.fade = std::min<int>(lfo.fade, 127);
        lfo.extraWave = std::min<int>(lfo.extraWave, 63);
        lfo.keyFollow = std::min<int>(lfo.keyFollow, 127);
    }
    ti.lfo3Rate = bounded(ti.lfo3Rate, .01, 40., .01);
    ti.lfo3Wave = std::min(ti.lfo3Wave, 67u);
    ti.lfo3Beats = bounded(ti.lfo3Beats, .0625, 64., 1.);
    patch.effects = sanitized(patch.effects);
    patch.arpeggiator = sanitized(patch.arpeggiator);
    return patch;
}
} // namespace virion
