#pragma once
#include "classic_shape.hpp"
#include "ti2_high_fine_pitch.hpp"
#include "effects.hpp"
#include "patch_equal.hpp"
#include "polyphony_budget.hpp"
#include "arpeggiator.hpp"
#include "wavetable.hpp"
#include "ti2_waves.hpp"
#include "ti2_oscillators.hpp"
#include "ti2_classic_voice.hpp"
#include "ti2_pitch_controls.hpp"
#include "ti2_unison.hpp"
#include "ti2_classic_controls.hpp"
#include "ti2_classic_pitch.hpp"
#include "ti2_classic_cycle.hpp"
#include "ti2_fine_runtime.hpp"
#include "ti2_wavetable_phase.hpp"
#include "ti2_wavetable_pwm.hpp"
#include "ti2_grain.hpp"
#include "ti2_oscillator_mix.hpp"
#include "ti2_velocity.hpp"
#include "ti2_section_gain.hpp"
#include "ti2_output_highpass.hpp"
#include <cstring>
#include <new>
#include <type_traits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace virion {
enum class EventType { noteOn, noteOff, sustain, pitchBend, modWheel, aftertouch, allNotesOff, panic };
struct Event {
    std::size_t offset = 0;
    EventType type = EventType::noteOn;
    int note = 60;
    double value = 100.0; // Velocity 0..127, bend in semitones, controllers 0..1.
};

// Original portable synthesis engine; no firmware emulation in the audio path.
class Engine {
public:
    static constexpr std::size_t maxPolyphonicNotes = 16;
    static constexpr std::size_t maxUnisonVoicesPerNote = 8;
    static constexpr std::size_t maxSynthesisVoices = maxPolyphonicNotes * maxUnisonVoicesPerNote;
    static constexpr std::size_t synthesisVoiceBudget = 16;
    static_assert(synthesisVoiceBudget >= maxUnisonVoicesPerNote,
                  "the voice budget must accommodate at least one note");
    // Compatibility name: existing callers used voiceCount for note slots.
    static constexpr std::size_t voiceCount = maxPolyphonicNotes;
    explicit Engine(double sampleRate = 48000.0) { prepare(sampleRate); }
    // Experimental portable-table lookup profile. Configuration survives
    // prepare/panic, is not a Patch field, and never selects native TI2 kernels.
    bool setWavetableBackend(WavetableBackend backend) noexcept {
        if(!wavetableBackendAvailable(backend))return false;
        if(backend==wavetableBackend_)return true;
        if(activeVoices())return false;
        wavetableBackend_=backend;return true;
    }
    WavetableBackend wavetableBackend() const noexcept {return wavetableBackend_;}
    // Allocates effect storage. The host must stop rendering before calling.
    void prepare(double sampleRate) {
        const double requested=bounded(sampleRate,8000.0,192000.0,48000.0);
        if(ti2OscillatorsLoaded_ && requested!=48000)throw std::invalid_argument("TI2 oscillator adapter requires 48000 Hz");
        if((ti2TablesLoaded_ || ti2FiltersLoaded_) && requested!=48000 && requested!=44100)
            throw std::invalid_argument("TI2 envelopes require 44100 or 48000 Hz");
        invalidateFilterDesignCache();
        controlsSettled_=false;
        sampleRate_ = requested;
        effects_.prepare(sampleRate_);
        effectsProcessed_=false;
        voiceStealPending_=false;
        for (auto& control : controls_) control.prepare(sampleRate_);
        tailDecay_ = std::exp(-1.0 / (0.003 * sampleRate_));
        patch_ = sanitized(patch_, sampleRate_);
        refreshPatchComplexity();
        refreshEnvelopeRates();
        if(ti2OscillatorsLoaded_&&ti2Oscillators_.hasRawPitch)pitchAllocation_.initialize(ti2Oscillators_);
        refreshTI2Envelope(); refreshModulation(); panic(); setTargets(true); resetFineDriftLifetime();
    }
    // Setup only, while no notes/tails are sounding. Resource is copied, never
    // accessed through a host-owned pointer during rendering.
    // Install private extracted effect data outside the render callback.
    void setTI2EffectPresets(const ti2::EffectPresets& presets) { effects_.setPresets(presets); }
    bool setTI2EnvelopeTables(const ti2::EnvelopeTables& tables) {
        if(activeVoices() || (sampleRate_!=44100 && sampleRate_!=48000))return false;
        const auto valid=[](const auto& data,bool ascending) {
            for(std::size_t i=0;i<data.size();++i) {
                if(data[i]<0 || data[i]>0x7fffff)return false;
                if(i && (ascending?data[i]<data[i-1]:data[i]>data[i-1]))return false;
            }
            return true;
        };
        if((tables.hasVelocityGuard&&(tables.velocityGuard< -8388608||tables.velocityGuard>8388607))||
           !tables.hasSustainSlope || !valid(tables.attack,false) ||
           !valid(tables.decay,false) || !valid(tables.sustain,true))return false;
        // Nonzero coefficients are required to leave attack/release stages.
        if(tables.attack.back()==0 || tables.decay[32]==0)return false;
        ti2Tables_=tables;ti2TablesLoaded_=true;refreshTI2Envelope();
        refreshTI2EffectSends();
        if(ti2SectionGain_ || patch_.ti2OscillatorMix)setTargets(false);
        return true;
    }
    // Explicit, instance-local comparison override for the main/sub route,
    // including native-authored patches; not stored in presets. Ordinary TI
    // imports with mix/envelope resources already use the recovered section
    // coefficient for main/sub/OSC3 without this research override.
    bool setTI2SectionGain(bool enabled) {
        if(enabled&&!ti2TablesLoaded_)return false;
        if(enabled==ti2SectionGain_)return true;
        ti2SectionGain_=enabled;setTargets(false);return true;
    }
    // Explicit comparison override. Without it, imported presets use the
    // recovered weights for ordinary legacy Classic Delay mode 1 only.
    // Instance-only sonic research. The validated reset/bypass, preset and
    // control-lifetime fixes are automatic and do not need this profile.
    bool setTI2EffectResearchModels(bool enabled){
        if(activeVoices())return false;
        effects_.setTI2ResearchModels(enabled);return true;
    }
    bool ti2EffectResearchModels()const{return effects_.ti2ResearchModels();}
    bool setTI2EffectSends(bool enabled){
        if(activeVoices()||(enabled&&!ti2TablesLoaded_))return false;
        ti2EffectSends_=enabled?EffectSendMode::all:EffectSendMode::off;
        refreshTI2EffectSends();return true;
    }
    // Instance-only comparison profile. Isolated pitch is verified; complete
    // preset gain/phase composition still has a known clipping regression.
    bool setTI2ClassicKeyfollow(bool enabled) noexcept {
        if(enabled==ti2ClassicKeyfollow_)return true;
        if(activeVoices()||(!enabled&&ti2ClassicPitch_))return false;
        ti2ClassicKeyfollow_=enabled;return true;
    }
    // Functional classic base-pitch comparison profile, default OFF. Recover
    // coarse/keyfollow/allocation behavior while preserving native continuous
    // fine/host offsets; this is not the original fine-control or clock law.
    // The separate high-fine profile can replace a guarded source2 interval.
    bool setTI2ClassicPitch(bool enabled) noexcept {
        if(enabled==ti2ClassicPitch_)return true;
        if(activeVoices()||(!enabled&&(ti2FineBase_||ti2ClassicCyclePitch_))||(enabled&&(!ti2ClassicKeyfollow_||!ti2OscillatorsLoaded_||
            !ti2Oscillators_.hasRawPitch||sampleRate_!=48000)))return false;
        ti2ClassicPitch_=enabled;return true;
    }
    // Default-OFF research profile for isolated SOURCE1 spectral cycles.
    // Replaces the exponential pitch anchor with the recovered reset-cycle
    // mean. It supplies no phase initialization, history or drift clock.
    bool setTI2ClassicCyclePitch(bool enabled) noexcept {
        if(enabled==ti2ClassicCyclePitch_)return true;
        if(activeVoices()||(!enabled&&ti2ClassicCycleShapes_)||(enabled&&(!ti2ClassicPitch_||!ti2ClassicKeyfollow_||
            !ti2OscillatorsLoaded_||!ti2Oscillators_.hasRawPitch||sampleRate_!=48000)))return false;
        ti2ClassicCyclePitch_=enabled;return true;
    }
    // Separate opt-in extension for static SOURCE1 Saw/Pulse endpoints. The
    // old spectral-only profile keeps its exact meaning when this is off.
    // Both profiles correct mean period, not waveform/history initialization.
    bool setTI2ClassicCycleShapes(bool enabled) noexcept {
        if(enabled==ti2ClassicCycleShapes_)return true;
        if(activeVoices()||(enabled&&(!ti2ClassicCyclePitch_||!ti2OscillatorsLoaded_||
            !ti2Oscillators_.hasClassic||!ti2Oscillators_.hasClassicPitch||sampleRate_!=48000)))return false;
        ti2ClassicCycleShapes_=enabled;return true;
    }
    // Static fine BASE for ordinary and advanced OSC2, default OFF. The evolving
    // lower-fine term is deliberately zero here; no original state initializer,
    // random-phase lifecycle or drift clock is supplied by this profile.
    bool setTI2FineBase(bool enabled) noexcept {
        if(enabled==ti2FineBase_)return true;
        if(activeVoices()||(!enabled&&ti2FineDrift_)||(enabled&&(!ti2ClassicPitch_||!ti2ClassicKeyfollow_||
            !ti2OscillatorsLoaded_||!ti2Oscillators_.hasRawPitch||sampleRate_!=48000)))return false;
        ti2FineBase_=enabled;return true;
    }
    // Experimental retained OSC2 fine evolution. No Patch/MPC state is added.
    // Native lifetime/epoch and unknown phase/cache draws remain explicit
    // approximations; the recovered pair arithmetic and relative64 cadence
    // are independent of host block size. Configure only with inactive voices.
    bool setTI2FineDrift(bool enabled) noexcept {
        if (activeVoices()) return false;
        if (enabled == ti2FineDrift_) return !enabled || fineRuntime_.running();
        if (enabled && (!ti2FineBase_ || !fineDriftScopeSupported() || !fineDriftControlsSettled() ||
            !ti2::fineDetuneCoefficient(ti2Oscillators_, patch_.ti2FineRaw, fineCoefficient_))) return false;
        ti2FineDrift_ = enabled;
        resetFineDriftLifetime();
        return true;
    }
    bool ti2FineDriftEnabled() const noexcept { return ti2FineDrift_; }
    const ti2::ExperimentalFineRuntime& ti2FineDriftRuntime() const noexcept { return fineRuntime_; }
    // Instance-only, default-OFF high-fine comparison profile. The executed
    // D-bypass branch is verified; lower fine values retain their old guard.
    bool setTI2HighFinePitch(bool enabled) noexcept {
        if(enabled==ti2HighFinePitch_)return true;
        if(activeVoices()||(enabled&&(!ti2ClassicKeyfollow_||!ti2OscillatorsLoaded_||
            !ti2Oscillators_.hasRawPitch||sampleRate_!=48000)))return false;
        ti2HighFinePitch_=enabled;return true;
    }
    // Instance-only, default-OFF resident-wave comparison profile. Exact cold
    // source words do not yet establish full onset/gain integration.
    bool setTI2ResidentWave(bool enabled) noexcept {
        if(enabled==ti2ResidentWave_)return true;
        if(activeVoices()||(enabled&&(!ti2WavesLoaded_||!ti2Waves_.has(0))))return false;
        ti2ResidentWave_=enabled;return true;
    }
    bool setTI2FilterTables(const ti2::FilterTables& tables) {
        if(activeVoices() || (sampleRate_!=44100 && sampleRate_!=48000))return false;
        const auto valid=[](const auto& values) {
            return std::all_of(values.begin(),values.end(),[](auto word){return word>=-8388608 && word<=8388607;});
        };
        if(!valid(tables.feedback)||!valid(tables.frequency))return false;
        for(const auto& values:tables.gain)if(!valid(values))return false;
        if(tables.hasAnalog) {
            if(!valid(tables.analogResonance)||!valid(tables.analogWarp)||!valid(tables.exponential))return false;
            if(std::any_of(tables.exponential.begin(),tables.exponential.end(),[](auto v){return v<=0;}))return false;
        } else if(analogFilterMode(patch_.filter1Mode)||analogFilterMode(patch_.filter2Mode))return false;
        if(tables.hasParallelMix && (!valid(tables.balanceCurve)||!valid(tables.parallelProfile)||
            int64_t(tables.parallelProfile[0])*2+tables.parallelProfile[1]<=0))return false;
        ti2FilterTables_=tables;ti2FiltersLoaded_=true;
        ++filterTableGeneration_;invalidateFilterDesignCache();
        for(auto& voice:voices_)for(auto& lane:voice.lanes){lane.filter1={};lane.filter2={};}
        setTargets(false);
        return true;
    }
    // Worker-only analysis uses the same immutable coefficient tables and
    // configuration function as the audio path, without advancing voice dither.
    bool configureStaticFilter(Filter& filter,const Patch& patch,int which,double rate) const {
        const auto mode=which?patch.filter2Mode:patch.filter1Mode;
        if(!(analogFilterMode(mode)||(ti2FiltersLoaded_ && recoveredTI2Filter(patch,unsigned(which)))))return false;
        if(!ti2FiltersLoaded_ || (analogFilterMode(mode)&&!ti2FilterTables_.hasAnalog))return false;
        configureTI2FilterModel(filter,ti2FilterTables_,which?patch.cutoff2Hz:patch.cutoffHz,which?patch.resonance2Q:patch.resonanceQ,mode,which==0&&(patch.ti2Serial6||patch.filterRouting==FilterRouting::serial6),rate,patch.analogDriveRaw);
        return true;
    }
    // Setup only. Copy the resource so host lifetime cannot affect rendering.
    bool setTI2OscillatorTables(const ti2::OscillatorTables& tables) {
        if(ti2FineDrift_||activeVoices()||sampleRate_!=48000||(ti2ClassicPitch_&&!tables.hasRawPitch)||
           (ti2ClassicCycleShapes_&&(!tables.hasClassic||!tables.hasClassicPitch))||!tables.valid()||
            !oscillatorResourcesReady(patch_,tables)||
            !waveResourcesReady(patch_,wavetables_,classicWaves_,ti2WavesLoaded_?&ti2Waves_:nullptr,tables.hasClassic))return false;
        std::vector<ti2::ClassicSpectralVoice> classicVoices;
        if(tables.hasClassicPitch)classicVoices.resize(voiceCount*8);
        std::vector<HyperSawLaneCoefficients> hyperSawCoefficients(voiceCount*8);
        ti2Oscillators_=tables;classicVoices_=std::move(classicVoices);
        hyperSawCoefficients_=std::move(hyperSawCoefficients);ti2OscillatorsLoaded_=true;
        if(tables.hasRawPitch)pitchAllocation_.initialize(tables);
        outputHighpass_={};if(tables.hasOutputHighpass)outputHighpassCoefficients_=ti2::outputHighpassCoefficients(tables);
        if(patch_.ti2OscillatorMix)setTargets(false);
        return true;
    }
    bool setTI2Waves(const ti2::WaveLibrary& library) {
        if(activeVoices() || !library.valid() || (ti2ResidentWave_&&!library.has(0)) || !waveResourcesReady(patch_,wavetables_,classicWaves_,&library,ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic))return false;
        ti2Waves_=library;ti2WavesLoaded_=true;waveWarmupFrames_={};waveReadThisFrame_={};wavePendingCount_=0;return true;
    }
    const ti2::WaveLibrary* ti2WaveLibrary() const {return ti2WavesLoaded_?&ti2Waves_:nullptr;}
    bool setWavetables(const WavetableLibrary* library) {
        if (!waveResourcesReady(patch_, library, classicWaves_,ti2WavesLoaded_?&ti2Waves_:nullptr,ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic)) return false;
        wavetables_ = library; return true;
    }
    bool setClassicWaveforms(const ClassicWaveLibrary* library) {
        if (!waveResourcesReady(patch_, wavetables_, library,ti2WavesLoaded_?&ti2Waves_:nullptr,ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic)) return false;
        classicWaves_ = library; return true;
    }
    bool setArpPatterns(const ArpPatternLibrary* patterns) {
        if (!arpeggiator_.configure(patch_.arpeggiator, patterns, patch_.tiModulation.enabled)) return false;
        arpPatterns_ = patterns; return true;
    }
    bool setPatch(Patch patch) {
        if((analogFilterMode(patch.filter1Mode)||analogFilterMode(patch.filter2Mode)) &&
            (!ti2FiltersLoaded_||!ti2FilterTables_.hasAnalog))return false;
        for (auto identity : patch.wavetableIds) if (identity > 99) return false;
        for (auto identity : patch.classicWaveIds) if (identity > 63) return false;
        patch = sanitized(patch, sampleRate_);
        // Unison pan/taper uses retained raw controls and static arithmetic,
        // not the optional oscillator/pitch lookup resources.
        if(patch.ti2UnisonMix&&!patch.ti2PitchControls)return false;
        const auto coupledShape=unsigned(std::llround(patch.classicShapes[0]*127));
        const bool spectralSource=(patch.oscillator1==Waveform::sine||patch.oscillator1==Waveform::classic)&&coupledShape==0;
        const bool endpointSource=((patch.oscillator1==Waveform::saw&&coupledShape==64)||(patch.oscillator1==Waveform::pulse&&coupledShape==127))&&
            patch.ti2GrainMode[1]==7&&patch.wavetableIds[1]==13&&patch.classicWaveIds[0]==0&&patch.ti2OscInitPhase==1&&
            patch.ti2WaveFmMode==1&&patch.ti2WaveFmAmount==32&&patch.oscillatorMix==1&&patch.ringModLevel==0;
        if(patch.ti2ClassicCoupled && (!ti2OscillatorsLoaded_ || sampleRate_!=48000 ||
            !patch.ti2ClassicPulseWidth || !patch.ti2ClassicSourceGain || !patch.ti2WavePhase ||
            patch.oscillator2!=Waveform::wavetable || patch.oscillatorSync ||
            patch.unison!=UnisonCount::one || patch.ti2OscInitPhase==0 ||
            (patch.ti2OscInitPhase!=1 && (!ti2Oscillators_.hasRawPitch || !patch.ti2PitchControls || patch.ti2FineRaw!=0)) ||
            patch.ti2WaveFmMode>1 || patch.oscillator1Semitones!=0 || patch.oscillator2Semitones!=0 ||
            patch.detuneCents!=0 || (!spectralSource&&!endpointSource) ||
            std::abs(patch.classicShapes[0]-coupledShape/127.0)>1e-12))return false;
        if(ti2OscillatorsLoaded_&&!oscillatorResourcesReady(patch,ti2Oscillators_))return false;
        if (!waveResourcesReady(patch, wavetables_, classicWaves_,ti2WavesLoaded_?&ti2Waves_:nullptr,ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic)) return false;
        if(samePatch(patch,patch_))return true;
        // FX edits do not change source/control routing. In particular, do
        // not restore base AMP targets for one tick or restart every voice's
        // control cadence while changing an unrelated, possibly dry effect.
        const auto nextEffects=patch.effects;
        patch.effects=patch_.effects;
        const bool effectsOnly=nextEffects.expanded==patch_.effects.expanded && samePatch(patch,patch_);
        patch.effects=nextEffects;
        const bool filterEnvelopeParametersChanged=
            patch.ti2FilterEnvelopeControls!=patch_.ti2FilterEnvelopeControls ||
            patch.filterEnvelopeSlope!=patch_.filterEnvelopeSlope;
        const bool liveFilterEdit=ti2TablesLoaded_ && patch.ti2FilterEnvelope && filterEnvelopeParametersChanged;
        bool filterEnvelopeOnly=false;
        if (liveFilterEdit && patch_.ti2FilterEnvelope) {
            // The editor sends the display ADSR and recovered bytes together.
            const auto envelope=std::exchange(patch.filterEnvelope,patch_.filterEnvelope);
            const auto raw=std::exchange(patch.ti2FilterEnvelopeControls,patch_.ti2FilterEnvelopeControls);
            const auto slope=std::exchange(patch.filterEnvelopeSlope,patch_.filterEnvelopeSlope);
            filterEnvelopeOnly=samePatch(patch,patch_);
            patch.filterEnvelope=envelope;
            patch.ti2FilterEnvelopeControls=raw;
            patch.filterEnvelopeSlope=slope;
        }
        const bool refreshRouting=!effectsOnly && !filterEnvelopeOnly;
        if (refreshRouting && !arpeggiator_.configure(patch.arpeggiator, arpPatterns_, patch.tiModulation.enabled)) return false;
        const bool keyModeChanged = patch.keyMode != patch_.keyMode;
        const bool arpChanged = patch.arpeggiator.mode != patch_.arpeggiator.mode;
        const bool addedUnisonLanes = unsigned(patch.unison) > unsigned(patch_.unison);
        const bool topologyChanged=useSharedUnisonFilter(patch)!=useSharedUnisonFilter(patch_) ||
            patch.filterRouting!=patch_.filterRouting;
        std::array<bool,2> filterModesChanged{{
            topologyChanged || patch.filter1Mode!=patch_.filter1Mode ||
                recoveredTI2Filter(patch,0)!=recoveredTI2Filter(patch_,0) || patch.ti2Serial6!=patch_.ti2Serial6,
            topologyChanged || patch.filter2Mode!=patch_.filter2Mode ||
                recoveredTI2Filter(patch,1)!=recoveredTI2Filter(patch_,1)}};
        // Preserve F2 history only for the proven imported TI saturation-only
        // backend transition. All other edits retain historical global resets.
        const bool independentSaturationBackendEdit=
            patch.ti2OscillatorMix && patch_.ti2OscillatorMix &&
            patch.tiModulation.enabled && patch_.tiModulation.enabled &&
            !topologyChanged && patch.filterRouting==FilterRouting::parallel &&
            patch.filter1Mode==patch_.filter1Mode && patch.filter2Mode==patch_.filter2Mode &&
            patch.ti2Serial6==patch_.ti2Serial6 && patch.filterSaturation!=patch_.filterSaturation &&
            (independentTI2ParallelFilter2(patch) || independentTI2ParallelFilter2(patch_)) &&
            recoveredTI2Filter(patch,1)==recoveredTI2Filter(patch_,1);
        if((filterModesChanged[0] || filterModesChanged[1]) && !independentSaturationBackendEdit)
            filterModesChanged.fill(true);
        const bool modesChanged=filterModesChanged[0] || filterModesChanged[1];
        const bool classicChanged=patch.ti2ClassicCoupled!=patch_.ti2ClassicCoupled || (patch.ti2ClassicCoupled&&patch.classicShapes[0]!=patch_.classicShapes[0]);
        const bool amplitudeControlsChanged=patch.ti2AmplitudeControls!=patch_.ti2AmplitudeControls;
        const bool envelopeReset=patch.ti2Amplitude!=patch_.ti2Amplitude ||
            patch.ti2FilterEnvelope!=patch_.ti2FilterEnvelope;
        const std::array<Waveform,3> previousWaves{{patch_.oscillator1,patch_.oscillator2,patch_.oscillator3}};
        const std::array<Waveform,3> nextWaves{{patch.oscillator1,patch.oscillator2,patch.oscillator3}};
        for(size_t source=0;activeVoices()>0 && source<previousWaves.size();++source) {
            const auto previous=previousWaves[source];
            if(nextWaves[source]!=Waveform::classic || (previous!=Waveform::sine && previous!=Waveform::saw && previous!=Waveform::pulse && previous!=Waveform::triangle))continue;
            // These controls were inaudible in the basic mode. Start their
            // first Classic ramp at that source's old audible endpoint, rather
            // than an unrelated retained spectral choice. Keep live phases,
            // random state, filters and envelopes intact. Legacy triangle and
            // spectral Triangle have different phase conventions; choosing
            // Classic intentionally changes the source in that case.
            const double shape=previous==Waveform::saw?64.0/127:previous==Waveform::pulse?1.0:0.0;
            const double position=previous==Waveform::sine?0.0:previous==Waveform::triangle?1.0:patch_.classicWaveIds[source]+patch_.classicWaveBlends[source];
            controlsSettled_=false;
            controls_[classicShape1+source].reset(shape);
            controls_[classicPosition1+source].reset(position);
        }
        // Only pure, unchanged patch-level preparation is elided. Setup and
        // resource replacement retain the unconditional refresh entrypoints.
        const bool genericEnvelopeRatesChanged=
            !detail::patchValueEqual(patch.amplitude,patch_.amplitude) ||
            !detail::patchValueEqual(patch.filterEnvelope,patch_.filterEnvelope) ||
            !detail::patchValueEqual(patch.modulationEnvelopes,patch_.modulationEnvelopes);
        const bool sendProvenanceChanged = patch.tiModulation.enabled!=patch_.tiModulation.enabled;
        patch_ = patch;
        refreshPatchComplexity();
        if (sendProvenanceChanged) refreshTI2EffectSends();
        if (!filterEnvelopeOnly && midiBendValue_ != 0.) midiPitchBend(midiBendValue_);
        if(genericEnvelopeRatesChanged)refreshEnvelopeRates();
        refreshTI2Envelope(filterEnvelopeParametersChanged,amplitudeControlsChanged);
        if(ti2TablesLoaded_ && envelopeReset)panic();
        else {
            if(ti2TablesLoaded_ && patch_.ti2Amplitude && amplitudeControlsChanged)
                for(auto& voice:voices_)if(voice.envelope.active())voice.envelope.updateTI2(ti2Amplitude_);
            if(liveFilterEdit)for(auto& voice:voices_)if(voice.envelope.active()) {
                // A filter-only edit retains the last matrix offsets and
                // control tick. Reapply those offsets before the next ramp.
                if(filterEnvelopeOnly && voice.tiFilterEnvPrepared)prepareTIModulatedEnvelope(voice,false);
                else voice.filterEnvelope.updateTI2(ti2FilterEnvelope_);
            }
        }
        if(refreshRouting)refreshModulation();
        if(classicChanged)std::fill(classicVoices_.begin(),classicVoices_.end(),ti2::ClassicSpectralVoice{});
        if(modesChanged)invalidateFilterDesignCache();
        if (modesChanged) for (auto& voice : voices_) {
            for (auto& lane : voice.lanes) {
                if(filterModesChanged[0])lane.filter1={};
                if(filterModesChanged[1])lane.filter2={};
            }
            voice.tick = 0;
        }
        if (keyModeChanged) {
            // Voice assignment changes must not clear shared effect tails or
            // reset the player's pitch bend, mod wheel or channel volume.
            resetVoiceAssignment();
        }
        else if (arpChanged) allNotesOff();
        if (addedUnisonLanes && adaptivePolyphony_) trimSynthesisVoiceBudget();
        if(refreshRouting)for (auto& voice : voices_) {
            voice.tick = 0;
            if (addedUnisonLanes && voice.envelope.active())
                voice.usedLanes = std::max(voice.usedLanes, std::uint8_t(patch_.unison));
        }
        if(!filterEnvelopeOnly)setTargets(false);
        if(ti2FineDrift_ && !effectsOnly)fineRuntime_.stopForUnsupportedScope();
        return true;
    }
    const Patch& patch() const { return patch_; }
    double sampleRate() const { return sampleRate_; }
    // Host routing augments the retained global policy; zero preserves it.
    void setSourcePhaseRoutingMask(unsigned mask) {sourcePhaseRoutingMask_=mask&7u;}
    unsigned sourcePhaseRoutingMask() const {return sourcePhaseRoutingMask_;}
    void setTempo(double bpm) {
        tempo_ = bounded(bpm, 20.0, 300.0, 120.0); setTargets(false);
    }
    void modWheel(double value) { controlsSettled_=false; controls_[wheel].target(bounded(value, 0.0, 1.0, 0.0)); }
    void midiController(unsigned controller, double value) {
        if (controller == 1) { modWheel(value); return; }
        if (controller == 7) {
            controlsSettled_ = false;
            controls_[channelGain].target(bounded(value,0.,1.,1.));
            return;
        }
        const auto it = std::find(tiMatrixControllers.begin(), tiMatrixControllers.end(), controller);
        if (it != tiMatrixControllers.end())
            tiControllers_[std::size_t(it - tiMatrixControllers.begin())] = bounded(value, 0., 1., 0.);
        if (controller == 64) sustain(value >= .5);
    }
    void aftertouch(double value) { controlsSettled_=false; controls_[pressure].target(bounded(value, 0.0, 1.0, 0.0)); }
    void midiPitchBend(double wheelValue) {
        midiBendValue_ = bounded(wheelValue,-1.,1.,0.);
        const auto& ti = patch_.tiModulation;
        const auto assignment = std::find_if(ti.softDestinations.begin(),ti.softDestinations.end(),
            [](unsigned code){return code == 62 || code == 63;});
        const double semitones = ti.enabled && assignment != ti.softDestinations.end() ?
            (wheelValue < 0. ? -wheelValue * (int(ti.bendDown)-64) : wheelValue * (int(ti.bendUp)-64)) :
            wheelValue * 2.;
        setBend(semitones,midiBendValue_);
    }
    void pitchBend(double semitones) {
        midiBendValue_ = 0.;
        setBend(semitones,bounded(semitones/2.,-1.,1.,0.));
    }
private:
    void setBend(double semitones, double wheelValue) {
        const double value=bounded(semitones, -24.0, 24.0, 0.0);
        if(ti2FineDrift_ && value!=0)fineRuntime_.stopForUnsupportedScope();
        controlsSettled_=false;
        controls_[bend].target(value);
        controls_[bendWheel].target(wheelValue);
    }
public:
    void noteOn(int note, int velocity) {
        if (note < 0 || note > 127 || velocity < 0 || velocity > 127) return;
        if (velocity == 0) { noteOff(note); return; }
        if (patch_.arpeggiator.mode != ArpMode::off) arpeggiator_.noteOn(note, velocity);
        if (patch_.arpeggiator.mode == ArpMode::off || patch_.arpeggiator.mode == ArpMode::matrix) startVoice(note, velocity);
    }
    void noteOff(int note, int releaseVelocity = 0) {
        if (patch_.arpeggiator.mode != ArpMode::off) arpeggiator_.noteOff(note);
        if (patch_.arpeggiator.mode == ArpMode::off || patch_.arpeggiator.mode == ArpMode::matrix) stopVoice(note, releaseVelocity);
    }
private:
    void refreshTI2EffectSends() {
        const bool expanded=ti2EffectSends_==EffectSendMode::all;
        const bool legacy=expanded || (ti2EffectSends_==EffectSendMode::imported && patch_.tiModulation.enabled);
        effects_.setTI2SendCurve(ti2TablesLoaded_?&ti2Tables_.sustain:nullptr,legacy,expanded);
    }
    void refreshEnvelopeRates() {
        envelopeRates_[0]=prepareEnvelopeRates(patch_.amplitude,sampleRate_);
        envelopeRates_[1]=prepareEnvelopeRates(patch_.filterEnvelope,sampleRate_);
        for(std::size_t i=0;i<2;++i)
            envelopeRates_[i+2]=prepareEnvelopeRates(patch_.modulationEnvelopes[i],sampleRate_);
    }
    void refreshTI2Envelope(bool filterParametersChanged=true,bool amplitudeParametersChanged=true) {
        if(ti2TablesLoaded_) {
            const auto scale=sampleRate_==44100?0x4406f7:0x3e8000;
            if(amplitudeParametersChanged)ti2Amplitude_=ti2::envelopeParameters(ti2Tables_,patch_.ti2AmplitudeControls,scale);
            if(filterParametersChanged) {
                auto raw=patch_.ti2FilterEnvelopeControls;raw[3]=patch_.filterEnvelopeSlope;
                ti2FilterEnvelope_=ti2::filterEnvelopeParameters(ti2Tables_,raw,scale);
            }
        }
    }
    ti2::AnalogDither analogDither_;
    ti2::FilterTables ti2FilterTables_{};
    bool ti2FiltersLoaded_=false;
    ti2::EnvelopeTables ti2Tables_{};
    ti2::EnvelopeParameters ti2Amplitude_{},ti2FilterEnvelope_{};
    std::array<EnvelopeRates,4> envelopeRates_{};
    bool ti2TablesLoaded_=false;
    void retargetMono(int note, int velocity, bool retrigger) {
        auto& voice = voices_[0];
        const double previous = voice.note + voice.tiGlide;
        voice.tiGlide = previous - note;
        voice.note = note;
        const double nextVelocity = velocity / 127.;
        if (voice.velocity != nextVelocity) voice.ti2VelocityDepth = 128;
        voice.velocity = nextVelocity;
        voice.frequency = 440. * std::exp2((note - 69.) / 12.);
        voice.held = true; voice.releaseVelocity = 0.; voice.serial = ++serial_;
        voice.tick = 0; voice.controlPhase = 0;
        if (patch_.tiModulation.portamento == 0 && !tiPortamento_) voice.tiGlide = 0.;
        if (retrigger) {
            voice.envelope.start(); voice.filterEnvelope.start();
            for (auto& env : voice.modEnvelopes) env.start();
            voice.punchFrames = 0;
        }
    }
    void startVoice(int note, int velocity) {
        if (note < 0 || note > 127 || velocity < 0 || velocity > 127) return;
        if (velocity == 0) { stopVoice(note); return; }
        const bool connected = !heldKeys_.empty();
        const bool mono = monophonic(patch_.keyMode);
        if (patch_.keyMode == KeyMode::hold && !connected)
            for (auto& voice : voices_) { voice.held = false; release(voice); }
        heldKeys_.press(note,velocity);
        if (mono && connected && singleTrigger(patch_.keyMode)) {
            retargetMono(note,velocity,false); return;
        }
        const double previousPitch = previousVoice_ < voices_.size() ?
            voices_[previousVoice_].note + voices_[previousVoice_].tiGlide : -1.;
        if(ti2FineDrift_ && fineRuntime_.running()) {
            if(activeVoices()!=0)fineRuntime_.stopForUnsupportedScope();
            else {
                // One separately observed initialization922 per accepted note.
                // Cache/additive draws are not guessed or folded into this call.
                fineRuntime_.deactivateSource();
                (void)fineRuntime_.additionalServiceEvent();
                (void)fineRuntime_.activateSource();
            }
        }
        Voice* selected = mono ? &voices_[0] : nullptr;
        if (!selected && (!adaptivePolyphony_ || activeVoices() < adaptiveVoiceLimit())) {
            for (auto& voice : voices_) if (!voice.envelope.active()) { selected = &voice; break; }
        }
        if (!selected) selected = voiceStealCandidate();
        if (!mono && selected->envelope.active()) voiceStealPending_=true;
        const Stereo tail = selected->last;
        // Only lanes admitted by the old note can contain oscillator or
        // filter histories. Every lane still receives the new phase, noise
        // seed and allocation word below for a later held Unison edit.
        static_assert(std::is_trivially_destructible<Voice>::value &&
                      std::is_trivially_copy_assignable<Voice>::value &&
                      std::is_nothrow_default_constructible<Voice>::value,
                      "Voice reset requires fixed-storage, nonthrowing value state");
        const unsigned usedLanes = selected->usedLanes;
        if (usedLanes == selected->lanes.size()) {
            ::new (static_cast<void*>(selected)) Voice{};
        } else {
            static_cast<VoiceState&>(*selected) = VoiceState{};
            for (unsigned lane = 0; lane < usedLanes; ++lane)
                ::new (static_cast<void*>(&selected->lanes[lane])) Lane{};
        }
        selected->usedLanes = std::uint8_t(patch_.unison);
        const auto voiceIndex = std::size_t(selected - voices_.data());
        if (adaptivePolyphony_) selected->controlPhase = unsigned(voiceIndex);
        filterCopyStamps_[voiceIndex] = {};
        // Coupled Classic uses only lane zero. Entering or leaving that
        // mode already resets every sidecar before it can be consumed.
        if (patch_.ti2ClassicCoupled && !classicVoices_.empty())
            classicVoices_[voiceIndex * selected->lanes.size()] = {};
        setVoiceStealTail(*selected, tail);
        selected->note = note; selected->velocity = velocity / 127.0;
        selected->held = true; selected->serial = ++serial_;
        if (previousPitch >= 0. && (!legatoGlide(patch_.keyMode) || connected) &&
            (patch_.tiModulation.portamento != 0 || tiPortamento_))
            selected->tiGlide = previousPitch - note;
        previousVoice_ = voiceIndex;
        if (patch_.tiModulation.enabled && tiRoutingActive_) {
            selected->tiRandom = Noise(static_cast<std::uint32_t>(serial_)).next();
            for (unsigned i = 0; i < selected->tiLfo.size(); ++i) {
                const auto& control = patch_.tiModulation.lfos[i];
                const double phase = control.trigger ? (control.trigger - 1) / 127.0 :
                    (control.envelope ? 0.0 : lfos_[i].phase());
                selected->tiLfo[i].resetPhase(phase);
            }
        }
        selected->frequency = 440.0 * std::exp2((note - 69.0) / 12.0);
        classicFreeFrequency_={{selected->frequency*std::exp2(patch_.oscillator1Semitones/12),
            selected->frequency*std::exp2(patch_.oscillator2Semitones/12+patch_.detuneCents/1200),
            selected->frequency*std::exp2(patch_.oscillator3Semitones/12+patch_.oscillator3DetuneCents/1200)}};
        std::array<int32_t,8> allocation{};
        if(patch_.ti2PitchControls&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasRawPitch)
            allocation=pitchAllocation_.allocate(ti2Oscillators_,patch_.ti2OscInitPhase,unsigned(patch_.unison));
        else allocation.fill(int32_t(patch_.ti2OscInitPhase)*65536);
        for (std::size_t lane = 0; lane < selected->lanes.size(); ++lane) {
            auto& state = selected->lanes[lane];
            state.allocationPhase=allocation[lane];
            state.noise = Noise(static_cast<std::uint32_t>(serial_ + lane * 104729));
            const double phase = std::fmod(lane * 0.6180339887498948, 1.0) * patch_.unisonPhaseSpread;
            const bool freeClassic=!patch_.ti2PitchControls && patch_.ti2OscInitPhase==0;
            const auto initial=[&](Waveform wave,size_t osc){return freeClassic&&wave==Waveform::classic?phase+classicFreePhase_[osc]:phase;};
            state.osc1.reset(initial(patch_.oscillator1,0));state.osc2.reset(initial(patch_.oscillator2,1));
            state.osc3.reset(initial(patch_.oscillator3,2));state.sub.reset(phase);
        }
        selected->envelope.configureTI2(ti2TablesLoaded_ && patch_.ti2Amplitude?&ti2Amplitude_:nullptr);
        selected->filterEnvelope.configureTI2(ti2TablesLoaded_ && patch_.ti2FilterEnvelope?&ti2FilterEnvelope_:nullptr);
        selected->envelope.start(); selected->filterEnvelope.start();
        for (auto& env : selected->modEnvelopes) env.start();
    }
    void stopVoice(int note, int releaseVelocity = 0) {
        if (!heldKeys_.release(note)) return;
        if (patch_.keyMode == KeyMode::hold) return;
        if (monophonic(patch_.keyMode)) {
            auto& voice = voices_[0];
            if (voice.note != note || heldKeys_.contains(note)) return;
            const int fallback = heldKeys_.newest();
            if (fallback >= 0) {
                retargetMono(fallback,heldKeys_.velocity(fallback),!singleTrigger(patch_.keyMode));
                return;
            }
            voice.held = false;
            voice.releaseVelocity = bounded(releaseVelocity,0.,127.,0.) / 127.;
            if (!sustain_) release(voice);
            return;
        }
        Voice* selected = nullptr;
        for (auto& voice : voices_) if (voice.held && voice.note == note &&
            (!selected || voice.serial < selected->serial)) selected = &voice;
        if (selected) {
            selected->held = false;
            selected->releaseVelocity = bounded(releaseVelocity, 0., 127., 0.) / 127.0;
            if (!sustain_) release(*selected);
        }
    }
public:
    void sustain(bool down) {
        sustain_ = down;
        if (!down) for (auto& voice : voices_) if (!voice.held) release(voice);
    }
    void allNotesOff() {
        arpeggiator_.reset(); sustain_ = false; heldKeys_.clear();
        for (auto& voice : voices_) { voice.held = false; release(voice); }
    }
    // Clear note ownership while keeping post-mix tails and MIDI controls.
    void resetVoiceAssignment() {
        invalidateFilterDesignCache();
        std::fill(classicVoices_.begin(),classicVoices_.end(),ti2::ClassicSpectralVoice{});
        for(auto& voice:voices_) ::new (static_cast<void*>(&voice)) Voice{};
        heldKeys_.clear();previousVoice_=voices_.size();arpeggiator_.reset();
    }
    void panic() {
        controlsSettled_=false;
        invalidateFilterDesignCache();
        std::fill(classicVoices_.begin(),classicVoices_.end(),ti2::ClassicSpectralVoice{});
        outputHighpass_={};analogDither_={};oscillatorRandom_={};
        // Reconstruct each voice in its existing storage to keep large voice
        // temporaries off audio worker stacks.
        static_assert(std::is_trivially_destructible<Voice>::value &&
                      std::is_nothrow_default_constructible<Voice>::value,
                      "Voice reset requires nonthrowing construction and trivial destruction");
        for (auto& voice : voices_) ::new (static_cast<void*>(&voice)) Voice{};
        lfos_ = {}; heldKeys_.clear(); previousVoice_ = voices_.size(); tiControllers_.fill(0); effects_.reset(effectsProcessed_); effectsProcessed_=false; arpeggiator_.reset(); sustain_ = false; serial_ = 0;
        controls_[bend].reset(0.0); controls_[wheel].reset(0.0); controls_[pressure].reset(0.0); controls_[channelGain].reset(1.0);
        midiBendValue_ = 0.; controls_[bendWheel].reset(0.);
        resetFineDriftLifetime();
    }
    bool setPairedFilterProcessing(bool enabled) {
        if(activeVoices())return false;
        pairedFilterProcessing_=enabled;return true;
    }
    static constexpr bool supportsNeonVoiceBatching() noexcept {
#if defined(__aarch64__) && defined(__ARM_NEON)
        return true;
#else
        return false;
#endif
    }
    // Configure between renders while idle. This instance policy survives
    // prepare/panic and is independent of the preset and the render thread.
    bool setNeonVoiceBatching(bool enabled) noexcept {
        if (enabled == neonVoiceBatching_) return true;
        if ((enabled && !supportsNeonVoiceBatching()) || activeVoices()) return false;
        neonVoiceBatching_ = enabled;
        return true;
    }
    // Like NEON batching, this is an instance preference applied while idle.
    bool setSharedUnisonFilter(bool enabled) noexcept {
        if (enabled == sharedUnisonFilter_) return true;
        if (activeVoices()) return false;
        sharedUnisonFilter_ = enabled;
        refreshPatchComplexity();
        return true;
    }
    bool setAdaptivePolyphony(bool enabled) noexcept {
        if (enabled == adaptivePolyphony_) return true;
        if (activeVoices()) return false;
        adaptivePolyphony_ = enabled;
        return true;
    }
    // Virion-specific relative work units, not the unpublished TI2 meter formula.
    // This pure estimator shares the existing adaptive-budget calculation with
    // offline/display consumers without constructing or reading a live Engine.
    static unsigned estimatePatchComplexity(const Patch& patch,bool sharedUnisonFilter=false) noexcept {
        const auto filterCost = [](FilterMode mode) -> unsigned {
            if (mode == FilterMode::bypass) return 0;
            if (analogFilterMode(mode)) return 10;
            if (mode == FilterMode::lowpass24 || mode == FilterMode::highpass24) return 4;
            return 2;
        };
        const unsigned lanes = unsigned(patch.unison);
        const bool shared = sharedUnisonFilter && patch.unison != UnisonCount::one &&
            (patch.filter1Mode != FilterMode::bypass || patch.filter2Mode != FilterMode::bypass);
        const unsigned filterPaths = shared ? 2 : lanes;
        const std::array<Waveform,3> waves{{patch.oscillator1,patch.oscillator2,patch.oscillator3}};
        unsigned sourceCost = 0;
        for (unsigned i=0; i<waves.size(); ++i) {
            if (i==2 && patch.oscillator3Level==0 && !patch.tiModulation.enabled) break;
            sourceCost += 2;
            if (patch.ti2HyperSaw[i])
                sourceCost += 1 + 8 * unsigned(patch.hyperDensity[i]) / 127;
            if (waves[i]==Waveform::wavetable || waves[i]==Waveform::classic) sourceCost += 2;
            if (patch.ti2WavePWM[i]) sourceCost += 2;
            if (patch.ti2GrainMode[i]) sourceCost += 4;
        }
        sourceCost += patch.oscillatorSync ? 2 : 0;
        sourceCost += patch.fmMode != FmMode::off ? 2 : 0;
        sourceCost += patch.subLevel > 0 ? 1 : 0;
        unsigned modulationCost = patch.tiModulation.enabled ? 4 : 0;
        for (const auto& route : patch.modulation)
            modulationCost += route.source != ModSource::none && route.amount != 0;
        for (const auto& slot : patch.modulationMatrix)
            if (slot.source != ModSource::none)
                for (const auto& target : slot.targets)
                    modulationCost += target.destination != ModDestination::none && target.amount != 0;
        return 4 + lanes * sourceCost + modulationCost +
            filterPaths * (filterCost(patch.filter1Mode) + filterCost(patch.filter2Mode)) +
            (patch.filterRouting == FilterRouting::serial6 ? 2 * filterPaths : 0);
    }
    // Relative work per note, independent of wall-clock scheduling and block size.
    unsigned patchComplexity() const noexcept {
        return patchComplexity_;
    }
    std::size_t adaptiveVoiceLimit() const noexcept {
        return adaptiveNoteLimit_;
    }
    static std::size_t adaptiveNoteLimit(const PolyphonyBudget& budget) noexcept {
        return std::min(maxPolyphonicNotes, budget.noteLimit(synthesisVoiceBudget));
    }
    std::size_t polyphonicNoteLimit() const noexcept {
        return adaptivePolyphony_?adaptiveVoiceLimit():maxPolyphonicNotes;
    }
    std::size_t activePolyphonicNotes() const {
        std::size_t count = 0;
        for (const auto& voice : voices_) if (voice.envelope.active()) ++count;
        return count;
    }
    std::size_t unisonVoicesPerNote() const noexcept { return std::size_t(patch_.unison); }
    std::size_t activeSynthesisVoices() const { return activePolyphonicNotes() * unisonVoicesPerNote(); }
    // Compatibility accessor: this counts active/releasing notes, not Unison lanes.
    std::size_t activeVoices() const { return activePolyphonicNotes(); }
    // Render-owner readout. One event covers all capacity replacements since
    // the previous read (or prepare), including a release replaced by a new note.
    bool consumeVoiceSteal() noexcept {
        if (!voiceStealPending_) return false;
        voiceStealPending_ = false;
        return true;
    }
    // Overwrite separate L/R float buffers. No allocation, locks or file I/O.
    void render(float* left,float* right,std::size_t frames) {
        renderOutput(left,right,frames,nullptr);
    }
    // Voice banks share one effects bus. Globally coupled patches stay on the
    // original render path so they retain their note and modulation ordering.
    bool supportsParallelVoiceBanks() const noexcept {
        return patch_.keyMode==KeyMode::poly && patch_.arpeggiator.mode==ArpMode::off &&
            patch_.tiModulation.portamento==0 && !tiPortamento_ && !tiEffectRoutes_ && !ti2FineDrift_;
    }
    void renderVoiceBank(Stereo* output,std::size_t frames) {
        renderOutput(nullptr,nullptr,frames,output);
    }
    void renderEffectsBus(const Stereo* input,float* left,float* right,std::size_t frames) {
        if(frames)effectsProcessed_=true;
        for(std::size_t i=0;i<frames;++i)writeOutput(processEffects(input[i]),left[i],right[i]);
    }
private:
    static void writeOutput(Stereo output,float& left,float& right) {
        left=static_cast<float>(std::clamp(output.left,-1.0,1.0));
        right=static_cast<float>(std::clamp(output.right,-1.0,1.0));
    }
    void renderOutput(float* left,float* right,std::size_t frames,Stereo* dry) {
#if defined(__aarch64__) && defined(__ARM_NEON)
        // Only ordinary recovered filters can use the shared integer kernel.
        const bool eligible=!useSharedUnisonFilter(patch_) && (pairedFilterProcessing_ || neonVoiceBatching_) &&
            ti2FiltersLoaded_ && patch_.ti2ClassicFilters &&
            patch_.filter1Mode!=FilterMode::bypass && patch_.filter2Mode!=FilterMode::bypass &&
            !analogFilterMode(patch_.filter1Mode) && !analogFilterMode(patch_.filter2Mode);
        if (eligible) {
            const auto count = unsigned(patch_.unison);
            // Keep the established threshold for pairing Unison lanes.
            if (count >= 4) {
                renderPaired<false>(left,right,frames,dry);
                return;
            }
            if (neonVoiceBatching_ && count == 1 && activeVoices() > 1) {
                renderPaired<true>(left,right,frames,dry);
                return;
            }
        }
#endif
        // Choose the portable Classic/lowpass24 kernel once per render span.
        // Keep the per-lane dispatch for other patches on its existing path.
        const bool portableClassic24=!ti2FiltersLoaded_ && !ti2OscillatorsLoaded_ &&
            patch_.oscillator1==Waveform::classic && patch_.oscillator2==Waveform::classic &&
            patch_.filter1Mode==FilterMode::lowpass24 && patch_.filter2Mode==FilterMode::lowpass24;
        if(portableClassic24)renderScalar<true>(left,right,frames,dry);
        else renderScalar<false>(left,right,frames,dry);
    }
    Stereo processEffects(Stereo ingress) {
        const auto highpass=[this](Stereo signal) {
            if (!patch_.ti2OutputHighpass || !ti2OscillatorsLoaded_ || !ti2Oscillators_.hasOutputHighpass)
                return signal;
            const auto read = [this](unsigned channel, double sample) {
                const auto value = bounded(sample, -1.0, 8388607.0 / 8388608.0, 0.0);
                const auto word = int32_t(std::clamp(std::llround(value * 8388608.0), -8388608LL, 8388607LL));
                return outputHighpass_[channel].sample(outputHighpassCoefficients_, word) / 8388608.0;
            };
            return Stereo{read(0, signal.left), read(1, signal.right)};
        };
        // Effects owns the selector-specific ordering. In particular, Old
        // Rate Reducer precedes this bus only when the EQ path is inactive.
        return effects_.process(ingress,highpass);
    }
    bool useSharedUnisonFilter(const Patch& patch) const noexcept {
        return sharedUnisonFilter_ && patch.unison != UnisonCount::one &&
            (patch.filter1Mode != FilterMode::bypass || patch.filter2Mode != FilterMode::bypass);
    }
    void refreshPatchComplexity() noexcept {
        patchComplexity_=estimatePatchComplexity(patch_,sharedUnisonFilter_);
        adaptiveNoteLimit_=adaptiveNoteLimit(estimatePolyphonyBudget(patch_));
    }
    template<bool PortableClassic24>
    void renderScalar(float* left,float* right,std::size_t frames,Stereo* dry) {
        if(frames && !dry)effectsProcessed_=true;
        // A releasing voice can still own shared effects or arpeggiator modulation.
        const bool retireQuietAmpRelease = !tiEffectRoutes_ && !tiArpRoutes_;
        const bool sharedFilter = useSharedUnisonFilter(patch_);
#if defined(__aarch64__) && defined(__ARM_NEON)
        const bool pairedSharedFilter = sharedFilter && (pairedFilterProcessing_ || neonVoiceBatching_) &&
            ti2FiltersLoaded_ && patch_.ti2ClassicFilters &&
            patch_.filter1Mode!=FilterMode::bypass && patch_.filter2Mode!=FilterMode::bypass &&
            !analogFilterMode(patch_.filter1Mode) && !analogFilterMode(patch_.filter2Mode);
#endif
        // Routing may change between event segments, never within this call.
        const bool nativeSecondPhase=nativeWavePhase(1,patch_.oscillator2);
        const auto sourceLevels=prepareSourceLevels();
        const bool thirdUsesSecondWidth=classicWidthSource(patch_,2)==1;
        // Remember pure components only when a later gain/FM consumer can
        // reuse them. Ordinary Classic rendering needs no memo writes.
        const bool classicGainMemo=patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic;
        const bool classicMemoA=patch_.oscillator1==Waveform::classic&&(classicGainMemo||(nativeSecondPhase&&patch_.ti2WaveFmAmount));
        const bool classicMemoB=patch_.oscillator2==Waveform::classic&&classicGainMemo;
        const bool classicMemoThird=patch_.oscillator3==Waveform::classic&&classicGainMemo;
        const bool parallelFilters=patch_.filterRouting==FilterRouting::parallel || patch_.filterRouting==FilterRouting::split;
        const bool useParallelMix=ti2FiltersLoaded_ && ti2FilterTables_.hasParallelMix &&
            ((patch_.ti2ParallelMix && patch_.ti2ClassicFilters) || independentTI2ParallelFilter2(patch_)) &&
            patch_.filterRouting==FilterRouting::parallel &&
            !analogFilterMode(patch_.filter1Mode) && !analogFilterMode(patch_.filter2Mode);
        const bool originalMix=patch_.ti2OscillatorMix&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasMix;
        const bool recoveredRingMix=originalMix&&ti2FiltersLoaded_&&independentTI2RingMix(patch_);
        const bool nativeHyperSub=ti2OscillatorsLoaded_&&ti2Oscillators_.hasSubMix&&patch_.ti2HyperSaw[0]&&patch_.oscillator1==Waveform::saw;
        const auto subWave=patch_.subWaveform==SubWaveform::square?Waveform::pulse:
            patch_.subWaveform==SubWaveform::triangle?Waveform::triangle:Waveform::sine;
        const auto count=static_cast<std::size_t>(patch_.unison);
        // Keep render reads local; restore a persisted admitted vector once.
        // Every Engine target/reset/coefficient writer still invalidates it;
        // event, voice, LFO, envelope and fine-runtime clocks still run below.
        std::array<double,controlCount> c{};
        bool controlsSettled=controlsSettled_;
        if(controlsSettled)c=settledControls_;
        auto& detuneRatios=unisonDetuneMemo_;
        // The mix resource is immutable during render. Cache only its last
        // quantized coordinate; sources and all lane histories still advance.
        bool mixWeightsReady=false;
        int32_t mixWeightsCoordinate=0;
        std::array<double,2> mixWeights{};
        for (std::size_t i = 0; i < frames; ++i) {
            for(size_t osc=0;osc<3;++osc) {
                classicFreePhase_[osc]+=classicFreeFrequency_[osc]/sampleRate_;
                classicFreePhase_[osc]-=std::floor(classicFreePhase_[osc]);
            }
            wavePendingCount_=0;
            if (patch_.arpeggiator.mode != ArpMode::off)
                arpeggiator_.tick(sampleRate_, tempo_, [this](bool on, int note, int velocity) {
                    if (on) startVoice(note, velocity); else stopVoice(note);
                });
            ti2::FineRuntimeFrame fineFrame;
            if(ti2FineDrift_ && fineRuntime_.running()) {
                // Frame-entry native amplitude activity approximates admitted
                // source work. Fade-only tails do not advance the physical pair.
                const auto active=activeVoices();
                if(active>1)fineRuntime_.stopForUnsupportedScope();
                else {
                    if(!active)fineRuntime_.deactivateSource();
                    (void)fineRuntime_.sourceFrame(fineCoefficient_,fineFrame);
                }
            }
            if(!controlsSettled) {
                for(std::size_t j=0;j<c.size();++j)c[j]=controls_[j].next();
                // Read-only probes do not change smoothing arithmetic/cadence.
                // Bound probe overhead while any target is still moving.
                if(frames>16 && (i&15u)==0) {
                    controlsSettled=true;
                    for(std::size_t j=0;j<c.size();++j)
                        if(!controls_[j].stationaryAt(c[j])){controlsSettled=false;break;}
                    if(controlsSettled) {
                        settledControls_=c;
                        controlsSettled_=true;
                    }
                }
            }
            const auto lfo = advanceLfos(c);
            const auto parallelWeights=useParallelMix?ti2::parallelMixWeights(ti2FilterTables_,
                int32_t(std::llround(c[balance]*127*65536))):std::array<double,2>{0,0};
            // All lanes and voices use this frame's identical section balance.
            const double subMix=nativeHyperSub?0:c[subLevel];
            const bool independentRing=recoveredRingMix && c[ringLevel]!=0.0;
            // Recovered TI2 oscillator balance keeps the dry mix independent of the ring send.
            const double inputDenominator=originalMix?1.0:std::max(1.0,c[mainLevel]+subMix+c[noiseLevel]+c[osc3Level]+
                (recoveredRingMix?0.0:c[ringLevel]));
            // One division per frame. Multiplication can differ by a double
            // rounding bit; the private reciprocal trial screens raw audio.
            const double inputReciprocal=1.0/inputDenominator;
            Stereo sum{};
            Voice* newestGlobalVoice = nullptr;
            bool globalTick = false;
            for (auto& voice : voices_) {
                if (!voice.envelope.active() && voice.fade == 0.0) continue;
                Stereo sample{};
                if (voice.envelope.active()) {
                    const double amp = voice.tiAmpPrepared ?
                        voice.envelope.process(voice.tiAmp, voice.tiAmpRates, retireQuietAmpRelease) :
                        voice.envelope.process(patch_.amplitude, envelopeRates_[0], retireQuietAmpRelease);
                    const double filterEnv = voice.tiFilterEnvPrepared ?
                        voice.filterEnvelope.process(voice.tiFilterEnv, voice.tiFilterEnvRates) :
                        voice.filterEnvelope.process(patch_.filterEnvelope, envelopeRates_[1]);
                    const std::array<double, 2> modEnv{{voice.modEnvelopes[0].process(patch_.modulationEnvelopes[0], envelopeRates_[2]),
                        voice.modEnvelopes[1].process(patch_.modulationEnvelopes[1], envelopeRates_[3])}};
                    const bool updateControls = voice.tick == 0 || fineFrame.sourceAdmission;
                    if (tiRoutingActive_) {
                        prepareTILfoValues(voice, lfo, c);
                        if (updateControls) {
                            evaluateTIMatrix(voice, amp, filterEnv, modEnv, c);
                            if (tiAmpTargets_) prepareTIModulatedEnvelope(voice, true);
                            if (tiFilterEnvTargets_) prepareTIModulatedEnvelope(voice, false);
                        }
                        if ((tiEffectRoutes_ || tiArpRoutes_) && (!newestGlobalVoice || voice.serial > newestGlobalVoice->serial)) {
                            newestGlobalVoice = &voice;
                            globalTick = updateControls;
                        }
                    }
                    if (updateControls) advanceTIPortamento(voice);
                    const Modulation mod = modulation(voice, lfo, modEnv, amp, filterEnv, c[wheel], c[pressure], updateControls);
                    if (updateControls) updateVoice(voice, c, mod, filterEnv,detuneRatios);
                    // Initialize every note immediately, then spread subsequent
                    // control passes across the 16-sample interval.
                    voice.tick = (voice.tick + 1 + voice.controlPhase) % 16;
                    voice.controlPhase = 0;
                    const double minWidth=patch_.ti2ClassicPulseWidth?0.0:0.05,maxWidth=patch_.ti2ClassicPulseWidth?1.0:0.95;
                    const double width = std::clamp(c[pulse] + mod.pulseWidth + .5*mod.ti(7), minWidth, maxWidth);
                    const double width2 = std::clamp(c[pulse2] + mod.pulseWidth + .5*mod.ti(12), minWidth, maxWidth);
                    const double mix = std::clamp(c[oscMix] + mod.oscillatorMix, 0.0, 1.0);
                    const auto subVoice = nativeHyperSub ? 0. : std::clamp(subMix + mod.ti(21), 0., 1.);
                    const auto mainVoice = std::clamp(c[mainLevel] + mod.ti(22), 0., 1.);
                    const auto noiseVoice = std::clamp(c[noiseLevel] + mod.ti(23), 0., 1.);
                    const auto thirdVoice = std::clamp(c[osc3Level] + mod.ti(97), 0., 1.);
                    const auto ringVoice = std::clamp(c[ringLevel] + mod.ti(90), 0., 1.);
                    const auto balanceVoice = std::clamp(c[balance] + mod.ti(32), 0., 1.);
                    const auto dryReciprocal = originalMix?1.0:
                        subMix == subVoice && c[mainLevel] == mainVoice && c[noiseLevel] == noiseVoice &&
                        c[osc3Level] == thirdVoice && c[ringLevel] == ringVoice ? inputReciprocal :
                        1. / std::max(1., mainVoice + subVoice + noiseVoice + thirdVoice + (recoveredRingMix ? 0. : ringVoice));
                    const auto voiceWeights = !useParallelMix || balanceVoice == c[balance] ? parallelWeights :
                        ti2::parallelMixWeights(ti2FilterTables_, int32_t(std::llround(balanceVoice*127*65536)));
                    const auto serialTap = balanceVoice == c[balance] ? c[serialFirst] :
                        std::clamp(c[serialFirst] - mod.ti(32), 0., 1.);
                    const auto fmDepthVoice = std::clamp(c[fmDepth] + 48 * mod.fm, 0., 48.);
                    const auto filterGain = std::clamp(1. + mod.filterGain, 0., 2.);
                    const auto wave1 = modulatedWaveform(patch_.oscillator1,0,mod);
                    const auto wave2 = modulatedWaveform(patch_.oscillator2,1,mod);
                    // The gain mapping follows this voice's modulation, but
                    // does not depend on any lane's pitch or sample phase.
                    std::array<ClassicShapeFrame,3> classicShape;
                    std::array<const ClassicShapeFrame*,3> preparedShape{{nullptr,nullptr,nullptr}};
                    if constexpr(!PortableClassic24)if(count>1) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,patch_.oscillator3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || thirdVoice>0)) {
                                classicShape[source]=prepareClassicShape(source,c,mod);
                                preparedShape[source]=&classicShape[source];
                            }
                    }
                    std::array<ClassicGain,3> classicGain;
                    std::array<const ClassicGain*,3> preparedGain{{nullptr,nullptr,nullptr}};
                    if(count>1 && patch_.ti2ClassicSourceGain && ti2OscillatorsLoaded_ && ti2Oscillators_.hasClassic) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,patch_.oscillator3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || thirdVoice>0)) {
                                classicGain[source]=preparedShape[source]?prepareClassicGainPrepared(*preparedShape[source]):prepareClassicGain(source,c,&mod);
                                preparedGain[source]=&classicGain[source];
                            }
                    }
                    const auto weights=[&]() {
                        if(!originalMix)return std::array<double,2>{1-mix,mix};
                        const auto coordinate=int32_t(std::llround(mix*127*65536));
                        if(!mixWeightsReady || coordinate!=mixWeightsCoordinate) {
                            mixWeights=ti2::oscillatorMixWeights(ti2Oscillators_,coordinate);
                            mixWeightsCoordinate=coordinate;mixWeightsReady=true;
                        }
                        return mixWeights;
                    }();
                    const auto firstLane=std::size_t(&voice-voices_.data())*voice.lanes.size();
                    auto* hyperSawCoefficients=hyperSawCoefficients_.empty()?nullptr:hyperSawCoefficients_.data()+firstLane;
                    const auto filterLane = [&](Lane& lane, double input) {
                        double first,second;
                        if constexpr(PortableClassic24) {
                            first=lane.filter1.processGenericLowpass24(input);
                            second=lane.filter2.processGenericLowpass24(parallelFilters?input:first);
                        } else if(lane.filter1.wordKernel(patch_.filter1Mode)&&lane.filter2.wordKernel(patch_.filter2Mode)) {
                            const auto word=Filter::inputWord(input);
                            const auto firstWord=lane.filter1.processWord(word,patch_.filter1Mode);
                            first=firstWord/1048576.0;
                            second=lane.filter2.processWord(parallelFilters?word:firstWord,patch_.filter2Mode)/1048576.0;
                        } else {
                            first=lane.filter1.process(input,patch_.filter1Mode);
                            second=lane.filter2.process(parallelFilters?input:first,patch_.filter2Mode);
                        }
                        double filtered = 0.0;
                        if (parallelFilters) {
                            if(useParallelMix)filtered=voiceWeights[0]*first+voiceWeights[1]*second;
                            else filtered = first + balanceVoice * (second - first);
                        } else {
                            // Serial balance0 selects F1; keep F2 history running.
                            // Other serial balance coordinates remain approximate.
                            const double tapMix = serialTap;
                            filtered = tapMix >= 1.0 ? first : tapMix <= 0.0 ? second :
                                first * tapMix + second * (1.0 - tapMix);
                        }
                        return filtered;
                    };
                    for (std::size_t index = 0; index < count; ++index) {
                        auto& lane = voice.lanes[index];
                        const double masterPhase = lane.osc1.phase();
                        auto* classicVoice=classicVoices_.empty()?nullptr:&classicVoices_[firstLane+index];
                        auto* hyperCache=hyperSawCoefficients?hyperSawCoefficients+index:nullptr;
                        ClassicComponents classicA,classicB,classicThird;
                        auto* classicAPtr=classicMemoA?&classicA:nullptr;
                        auto* classicBPtr=classicMemoB?&classicB:nullptr;
                        auto* classicThirdPtr=classicMemoThird?&classicThird:nullptr;
                        double a=0;
                        const bool originalClassic=classicVoice&&recoveredClassicSample(lane,*classicVoice,voice.note,voice.frequency/sampleRate_,width,width2,c,mod,a);
                        if(!originalClassic)
                            a = (preparedShape[0]?oscillatorClassicSamplePrepared(lane.osc1,lane.grain[0],lane.dt1,width,classicAPtr,lane.source1CycleFraction,*preparedShape[0]):oscillatorSample<PortableClassic24>(lane.osc1, lane.hyper[0], hyperCache, lane.wavePhase[0], lane.wavePWM[0], lane.grain[0], lane.waveControls[0], lane.waveControlIds[0], lane.decodedWave[0], wave1, lane.dt1, width, 0, c, &mod,0,lane.preparedPitch[0],lane.source1CycleFraction,classicAPtr));
                        const auto noiseSample=oscillatorNoise(lane,voice);
                        double carrierStep = lane.dt2;
                        if (mod.classicFm != 0. && patch_.fmMode == FmMode::off)
                            carrierStep *= 1. + 4 * mod.classicFm * classicFmValue(masterPhase,a,noiseSample);
                        if (!nativeSecondPhase&&patch_.fmMode == FmMode::linear) carrierStep *= 1.0 + fmDepthVoice * a;
                        else if (!nativeSecondPhase&&patch_.fmMode == FmMode::exponential) carrierStep *= std::exp2(fmDepthVoice * a / 12.0);
                        const double carrierPhase = lane.osc2.phase();
                        double b = (preparedShape[1]?oscillatorClassicSamplePrepared(lane.osc2,lane.grain[1],carrierStep,width2,classicBPtr,false,*preparedShape[1]):oscillatorSample<PortableClassic24>(lane.osc2, lane.hyper[1], hyperCache, lane.wavePhase[1], lane.wavePWM[1], lane.grain[1], lane.waveControls[1], lane.waveControlIds[1], lane.decodedWave[1], wave2, carrierStep, width2, 1, c, &mod, (nativeSecondPhase&&(patch_.ti2WaveFmAmount||mod.fm!=0.)?(originalClassic?classicVoice->lastOutput:nativeFMSource(masterPhase,lane.dt1,width,a,c,&mod,classicAPtr)):0),carrierStep==lane.dt2?lane.preparedPitch[1]:ti2::unpreparedOscillatorPitch,false,classicBPtr)) + lane.syncCorrection;
                        lane.syncCorrection = 0.0;
                        if (patch_.oscillatorSync && lane.osc1.phase() < masterPhase) {
                            const double masterStep = std::clamp(lane.dt1, 1e-9, 0.45);
                            const double fraction = std::clamp((1.0 - masterPhase) / masterStep, 0.0, 1.0);
                            const double step = std::clamp(carrierStep, -0.45, 0.45);
                            const double effectiveWidth = std::clamp(width2, std::abs(step), 1.0 - std::abs(step));
                            const double before = oscillatorAt(wave2, carrierPhase + fraction * step, step, effectiveWidth, 1, c, &mod);
                            const double jump = oscillatorAt(wave2, mod.syncPhase, step, effectiveWidth, 1, c, &mod) - before;
                            // Fractional two-sample correction for the sync reset's value discontinuity.
                            b += 0.5 * jump * (1.0 - fraction) * (1.0 - fraction);
                            lane.syncCorrection = -0.5 * jump * fraction * fraction;
                            lane.osc2.reset(mod.syncPhase + (1.0 - fraction) * step);
                            if(nativeSecondPhase) {
                                lane.wavePhase[1].phase=ti2::oscillatorPhaseWord(lane.osc2.phase());
                                lane.wavePhase[1].cursor=lane.wavePhase[1].blockFrames;lane.wavePhase[1].needsInitialization=false;
                            }
                        }
                        // Preserve the inaudible sub's phase clock without
                        // evaluating its stateless waveform until it contributes.
                        double sub=0;
                        if(subVoice!=0)sub=lane.sub.process(subWave,lane.dtSub,0.5);
                        else lane.sub.advance(lane.dtSub);
                        const double thirdPhase=lane.osc3.phase();
                        // TI OSC3 Pulse/Classic shares oscillator 2's static and matrix width.
                        // Native-authored controls and other source-3 waveforms retain their path.
                        const double thirdWidth=thirdUsesSecondWidth ? width2 : width;
                        const double third = thirdVoice > 0.0 ? (preparedShape[2]?oscillatorClassicSamplePrepared(lane.osc3,lane.grain[2],lane.dt3,thirdWidth,classicThirdPtr,false,*preparedShape[2]):oscillatorSample<PortableClassic24>(lane.osc3, lane.hyper[2], hyperCache, lane.wavePhase[2], lane.wavePWM[2], lane.grain[2], lane.waveControls[2], lane.waveControlIds[2], lane.decodedWave[2], patch_.oscillator3, lane.dt3, thirdWidth, 2, c, &mod,0,lane.preparedPitch[2],false,classicThirdPtr)) : 0.0;
                        const auto audibleA=wave1!=patch_.oscillator1 || sourceLevels[0]==SourceLevelKind::classicMorph?
                            (preparedShape[0]?oscillatorClassicLevelPrepared(a,masterPhase,lane.dt1,width,classicAPtr,preparedGain[0],*preparedShape[0]):oscillatorLevel(0,wave1,a,masterPhase,lane.dt1,width,c,&mod,classicAPtr,preparedGain[0])):scalarSourceLevel(sourceLevels[0],a);
                        const auto audibleB=wave2!=patch_.oscillator2 || sourceLevels[1]==SourceLevelKind::classicMorph?
                            (preparedShape[1]?oscillatorClassicLevelPrepared(b,carrierPhase,carrierStep,width2,classicBPtr,preparedGain[1],*preparedShape[1]):oscillatorLevel(1,wave2,b,carrierPhase,carrierStep,width2,c,&mod,classicBPtr,preparedGain[1])):scalarSourceLevel(sourceLevels[1],b);
                        const auto audibleThird=thirdVoice>0.0?(sourceLevels[2]==SourceLevelKind::classicMorph?
                            (preparedShape[2]?oscillatorClassicLevelPrepared(third,thirdPhase,lane.dt3,thirdWidth,classicThirdPtr,preparedGain[2],*preparedShape[2]):oscillatorLevel(2,patch_.oscillator3,third,thirdPhase,lane.dt3,thirdWidth,c,&mod,classicThirdPtr,preparedGain[2])):scalarSourceLevel(sourceLevels[2],third)):0.0;
                        const auto oscillatorInput=originalMix?weights[0]*audibleA+weights[1]*audibleB:audibleA+mix*(audibleB-audibleA);
                        double mixed;
                        if (independentRing || (recoveredRingMix && ringVoice != 0.)) {
                            // On TI2 the ring product enters after oscillator section gain.
                            const double dry = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorInput+subVoice*sub)+
                                    c[sectionLevel]*thirdVoice*audibleThird:
                                c[sectionLevel]*(mainVoice*oscillatorInput+subVoice*sub+thirdVoice*audibleThird);
                            mixed=dry+ringVoice*a*b+noiseVoice*noiseSample;
                        } else {
                            mixed = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorInput+subVoice*sub)+
                                    c[sectionLevel]*thirdVoice*audibleThird+c[sectionLevel]*ringVoice*a*b+noiseVoice*noiseSample:
                                c[sectionLevel]*(mainVoice*oscillatorInput+subVoice*sub+thirdVoice*audibleThird+ringVoice*a*b)+noiseVoice*noiseSample;
                        }
                        const double input=mixed*dryReciprocal*filterGain;
                        if (sharedFilter) {
                            sample.left += input * lane.panLeft;
                            sample.right += input * lane.panRight;
                        } else {
                            const double filtered = filterLane(lane, input);
                            sample.left += filtered * lane.panLeft;
                            sample.right += filtered * lane.panRight;
                        }
                    }
                    const auto unisonDivisor = patch_.ti2UnisonMix ? 1 : count;
                    if (sharedFilter) {
                        // Reuse the first two filter states as left and right.
                        // Normalize the mix before it reaches nonlinear drive.
#if defined(__aarch64__) && defined(__ARM_NEON)
                        auto& a=voice.lanes[0];
                        auto& b=voice.lanes[1];
                        if(pairedSharedFilter && a.filter1.recoveredWordKernel(patch_.filter1Mode) &&
                           b.filter1.recoveredWordKernel(patch_.filter1Mode) &&
                           a.filter2.recoveredWordKernel(patch_.filter2Mode) &&
                           b.filter2.recoveredWordKernel(patch_.filter2Mode)) {
                            // Both stereo histories receive the same per-voice
                            // templates in updateVoice; only their state differs.
                            const auto x0=Filter::inputWord(sample.left/unisonDivisor);
                            const auto x1=Filter::inputWord(sample.right/unisonDivisor);
                            const auto firstWords=Filter::processRecoveredPair(a.filter1,b.filter1,x0,x1);
                            const auto secondWords=Filter::processRecoveredPair(a.filter2,b.filter2,
                                parallelFilters?x0:firstWords[0],parallelFilters?x1:firstWords[1]);
                            const auto finish=[&](unsigned channel) {
                                const double first=firstWords[channel]/1048576.0;
                                const double second=secondWords[channel]/1048576.0;
                                if(parallelFilters) {
                                    if(useParallelMix)return voiceWeights[0]*first+voiceWeights[1]*second;
                                    return first+balanceVoice*(second-first);
                                }
                                const double tapMix=serialTap;
                                return tapMix>=1.0?first:tapMix<=0.0?second:
                                    first*tapMix+second*(1.0-tapMix);
                            };
                            sample.left=finish(0);sample.right=finish(1);
                        } else
#endif
                        {
                            sample.left = filterLane(voice.lanes[0], sample.left / unisonDivisor);
                            sample.right = filterLane(voice.lanes[1], sample.right / unisonDivisor);
                        }
                    }
                    const double velocityAmount = patch_.amplitudeVelocityAmount;
                    double velocityGain = velocityAmount >= 0 ? 1-velocityAmount*(1-voice.velocity) :
                        1+velocityAmount*voice.velocity;
                    if(patch_.ti2AmplitudeVelocity&&ti2TablesLoaded_&&ti2Tables_.hasVelocityGuard) {
                        if(voice.ti2VelocityDepth!=patch_.ti2AmplitudeVelocityDepth) {
                            voice.ti2VelocityDepth=patch_.ti2AmplitudeVelocityDepth;
                            const auto neutral=ti2::amplitudeVelocityWord(ti2Tables_,64,127);
                            voice.ti2VelocityGain=neutral>0?double(ti2::amplitudeVelocityWord(ti2Tables_,voice.ti2VelocityDepth,
                                unsigned(std::llround(voice.velocity*127))))/neutral:0.0;
                        }
                        velocityGain=voice.ti2VelocityGain;
                    }
                    const double scale = amp * velocityGain * punchGain(voice,mod) * std::clamp(1.0 + mod.amplitude, 0.0, 2.0) / (sharedFilter ? 1 : unisonDivisor);
                    sample.left *= scale; sample.right *= scale;
                }
                sample.left += voice.tail.left * voice.fade; sample.right += voice.tail.right * voice.fade;
                voice.fade *= tailDecay_; if (voice.fade < 1e-9) voice.fade = 0.0;
                voice.last = sample;
                sum.left += sample.left; sum.right += sample.right;
            }
            // A cold shared wave identity returns the dimension-zero lookup for one
            // observed vector. Reads from multiple oscillators/voices share it.
            for(unsigned j=0;j<wavePendingCount_;++j) {
                const auto id=wavePending_[j];waveReadThisFrame_[id]=false;
                if(waveWarmupFrames_[id]<64)++waveWarmupFrames_[id];
            }
            const Stereo ingress{sum.left*c[gain]*c[channelGain],sum.right*c[gain]*c[channelGain]};
            if (globalTick && newestGlobalVoice) {
                const auto& offsets = newestGlobalVoice->tiOffsets;
                if (tiEffectRoutes_) effects_.setTIMatrixModulation(offsets);
                if (tiArpRoutes_) arpeggiator_.setTIMatrixModulation(offsets[114], offsets[115], offsets[116]);
            }
            if(dry)dry[i]=ingress;
            else writeOutput(processEffects(ingress),left[i],right[i]);
        }
    }
    template<bool AcrossNotes>
    void renderPaired(float* left,float* right,std::size_t frames,Stereo* dry) {
        if(frames && !dry)effectsProcessed_=true;
        // Routing may change between event segments, never within this call.
        const bool retireQuietAmpRelease = !tiEffectRoutes_ && !tiArpRoutes_;
        const bool nativeSecondPhase=nativeWavePhase(1,patch_.oscillator2);
        const auto sourceLevels=prepareSourceLevels();
        const bool thirdUsesSecondWidth=classicWidthSource(patch_,2)==1;
        // Remember pure components only when a later gain/FM consumer can
        // reuse them. Ordinary Classic rendering needs no memo writes.
        const bool classicGainMemo=patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic;
        const bool classicMemoA=patch_.oscillator1==Waveform::classic&&(classicGainMemo||(nativeSecondPhase&&patch_.ti2WaveFmAmount));
        const bool classicMemoB=patch_.oscillator2==Waveform::classic&&classicGainMemo;
        const bool classicMemoThird=patch_.oscillator3==Waveform::classic&&classicGainMemo;
        const bool parallelFilters=patch_.filterRouting==FilterRouting::parallel || patch_.filterRouting==FilterRouting::split;
        const bool useParallelMix=ti2FiltersLoaded_ && ti2FilterTables_.hasParallelMix &&
            ((patch_.ti2ParallelMix && patch_.ti2ClassicFilters) || independentTI2ParallelFilter2(patch_)) &&
            patch_.filterRouting==FilterRouting::parallel &&
            !analogFilterMode(patch_.filter1Mode) && !analogFilterMode(patch_.filter2Mode);
        const bool originalMix=patch_.ti2OscillatorMix&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasMix;
        const bool recoveredRingMix=originalMix&&ti2FiltersLoaded_&&independentTI2RingMix(patch_);
        const bool nativeHyperSub=ti2OscillatorsLoaded_&&ti2Oscillators_.hasSubMix&&patch_.ti2HyperSaw[0]&&patch_.oscillator1==Waveform::saw;
        const auto subWave=patch_.subWaveform==SubWaveform::square?Waveform::pulse:
            patch_.subWaveform==SubWaveform::triangle?Waveform::triangle:Waveform::sine;
        const auto count=AcrossNotes ? std::size_t{1} : static_cast<std::size_t>(patch_.unison);
        // Keep render reads local; restore a persisted admitted vector once.
        // Every Engine target/reset/coefficient writer still invalidates it;
        // event, voice, LFO, envelope and fine-runtime clocks still run below.
        std::array<double,controlCount> c{};
        bool controlsSettled=controlsSettled_;
        if(controlsSettled)c=settledControls_;
        auto& detuneRatios=unisonDetuneMemo_;
        // The mix resource is immutable during render. Cache only its last
        // quantized coordinate; sources and all lane histories still advance.
        bool mixWeightsReady=false;
        int32_t mixWeightsCoordinate=0;
        std::array<double,2> mixWeights{};
        for (std::size_t i = 0; i < frames; ++i) {
            for(size_t osc=0;osc<3;++osc) {
                classicFreePhase_[osc]+=classicFreeFrequency_[osc]/sampleRate_;
                classicFreePhase_[osc]-=std::floor(classicFreePhase_[osc]);
            }
            wavePendingCount_=0;
            if (patch_.arpeggiator.mode != ArpMode::off)
                arpeggiator_.tick(sampleRate_, tempo_, [this](bool on, int note, int velocity) {
                    if (on) startVoice(note, velocity); else stopVoice(note);
                });
            ti2::FineRuntimeFrame fineFrame;
            if(ti2FineDrift_ && fineRuntime_.running()) {
                // Frame-entry native amplitude activity approximates admitted
                // source work. Fade-only tails do not advance the physical pair.
                const auto active=activeVoices();
                if(active>1)fineRuntime_.stopForUnsupportedScope();
                else {
                    if(!active)fineRuntime_.deactivateSource();
                    (void)fineRuntime_.sourceFrame(fineCoefficient_,fineFrame);
                }
            }
            if(!controlsSettled) {
                for(std::size_t j=0;j<c.size();++j)c[j]=controls_[j].next();
                // Read-only probes do not change smoothing arithmetic/cadence.
                // Bound probe overhead while any target is still moving.
                if(frames>16 && (i&15u)==0) {
                    controlsSettled=true;
                    for(std::size_t j=0;j<c.size();++j)
                        if(!controls_[j].stationaryAt(c[j])){controlsSettled=false;break;}
                    if(controlsSettled) {
                        settledControls_=c;
                        controlsSettled_=true;
                    }
                }
            }
            const auto lfo = advanceLfos(c);
            const auto parallelWeights=useParallelMix?ti2::parallelMixWeights(ti2FilterTables_,
                int32_t(std::llround(c[balance]*127*65536))):std::array<double,2>{0,0};
            // All lanes and voices use this frame's identical section balance.
            const double subMix=nativeHyperSub?0:c[subLevel];
            const bool independentRing=recoveredRingMix && c[ringLevel]!=0.0;
            // Recovered TI2 oscillator balance keeps the dry mix independent of the ring send.
            const double inputDenominator=originalMix?1.0:std::max(1.0,c[mainLevel]+subMix+c[noiseLevel]+c[osc3Level]+
                (recoveredRingMix?0.0:c[ringLevel]));
            // One division per frame. Multiplication can differ by a double
            // rounding bit; the private reciprocal trial screens raw audio.
            const double inputReciprocal=1.0/inputDenominator;
            Stereo sum{};
            // Cross-note batches defer only the recovered filter and mix
            // for one note. Oscillators, RNG, envelopes, and modulation
            // still run in voice order, and the mix commits in that order.
            struct FilterVoice {
                Voice* voice = nullptr;
                int32_t input = 0;
                double scale = 0.;
                double balance = 0., serialTap = 0.;
                std::array<double, 2> weights{};
            };
            FilterVoice pending;
            const auto finishVoice = [&](Voice& voice, Stereo sample) {
                sample.left += voice.tail.left * voice.fade;
                sample.right += voice.tail.right * voice.fade;
                voice.fade *= tailDecay_;
                if (voice.fade < 1e-9) voice.fade = 0.0;
                voice.last = sample;
                sum.left += sample.left;
                sum.right += sample.right;
            };
            const auto finishFilteredVoice = [&](const FilterVoice& note, int32_t firstWord, int32_t secondWord) {
                const double first = firstWord / 1048576.0;
                const double second = secondWord / 1048576.0;
                double filtered;
                if (parallelFilters) {
                    if (useParallelMix) filtered = note.weights[0] * first + note.weights[1] * second;
                    else filtered = first + note.balance * (second - first);
                } else {
                    const double tapMix = note.serialTap;
                    filtered = tapMix >= 1.0 ? first : tapMix <= 0.0 ? second :
                        first * tapMix + second * (1.0 - tapMix);
                }
                const auto& lane = note.voice->lanes[0];
                Stereo sample{};
                sample.left += filtered * lane.panLeft;
                sample.right += filtered * lane.panRight;
                sample.left *= note.scale;
                sample.right *= note.scale;
                finishVoice(*note.voice, sample);
            };
            const auto flushPending = [&] {
                if (!pending.voice) return;
                auto& lane = pending.voice->lanes[0];
                const auto first = lane.filter1.processWord(pending.input, patch_.filter1Mode);
                const auto second = lane.filter2.processWord(parallelFilters ? pending.input : first, patch_.filter2Mode);
                finishFilteredVoice(pending, first, second);
                pending.voice = nullptr;
            };
            Voice* newestGlobalVoice = nullptr;
            bool globalTick = false;
            for (auto& voice : voices_) {
                if (!voice.envelope.active() && voice.fade == 0.0) continue;
                Stereo sample{};
                if (voice.envelope.active()) {
                    const double amp = voice.tiAmpPrepared ?
                        voice.envelope.process(voice.tiAmp, voice.tiAmpRates, retireQuietAmpRelease) :
                        voice.envelope.process(patch_.amplitude, envelopeRates_[0], retireQuietAmpRelease);
                    const double filterEnv = voice.tiFilterEnvPrepared ?
                        voice.filterEnvelope.process(voice.tiFilterEnv, voice.tiFilterEnvRates) :
                        voice.filterEnvelope.process(patch_.filterEnvelope, envelopeRates_[1]);
                    const std::array<double, 2> modEnv{{voice.modEnvelopes[0].process(patch_.modulationEnvelopes[0], envelopeRates_[2]),
                        voice.modEnvelopes[1].process(patch_.modulationEnvelopes[1], envelopeRates_[3])}};
                    const bool updateControls = voice.tick == 0 || fineFrame.sourceAdmission;
                    if (tiRoutingActive_) {
                        prepareTILfoValues(voice, lfo, c);
                        if (updateControls) {
                            evaluateTIMatrix(voice, amp, filterEnv, modEnv, c);
                            if (tiAmpTargets_) prepareTIModulatedEnvelope(voice, true);
                            if (tiFilterEnvTargets_) prepareTIModulatedEnvelope(voice, false);
                        }
                        if ((tiEffectRoutes_ || tiArpRoutes_) && (!newestGlobalVoice || voice.serial > newestGlobalVoice->serial)) {
                            newestGlobalVoice = &voice;
                            globalTick = updateControls;
                        }
                    }
                    if (updateControls) advanceTIPortamento(voice);
                    const Modulation mod = modulation(voice, lfo, modEnv, amp, filterEnv, c[wheel], c[pressure], updateControls);
                    if (updateControls) updateVoice(voice, c, mod, filterEnv,detuneRatios);
                    // Initialize every note immediately, then spread subsequent
                    // control passes across the 16-sample interval.
                    voice.tick = (voice.tick + 1 + voice.controlPhase) % 16;
                    voice.controlPhase = 0;
                    const double minWidth=patch_.ti2ClassicPulseWidth?0.0:0.05,maxWidth=patch_.ti2ClassicPulseWidth?1.0:0.95;
                    const double width = std::clamp(c[pulse] + mod.pulseWidth + .5*mod.ti(7), minWidth, maxWidth);
                    const double width2 = std::clamp(c[pulse2] + mod.pulseWidth + .5*mod.ti(12), minWidth, maxWidth);
                    const double mix = std::clamp(c[oscMix] + mod.oscillatorMix, 0.0, 1.0);
                    const auto subVoice = nativeHyperSub ? 0. : std::clamp(subMix + mod.ti(21), 0., 1.);
                    const auto mainVoice = std::clamp(c[mainLevel] + mod.ti(22), 0., 1.);
                    const auto noiseVoice = std::clamp(c[noiseLevel] + mod.ti(23), 0., 1.);
                    const auto thirdVoice = std::clamp(c[osc3Level] + mod.ti(97), 0., 1.);
                    const auto ringVoice = std::clamp(c[ringLevel] + mod.ti(90), 0., 1.);
                    const auto balanceVoice = std::clamp(c[balance] + mod.ti(32), 0., 1.);
                    const auto dryReciprocal = originalMix?1.0:
                        subMix == subVoice && c[mainLevel] == mainVoice && c[noiseLevel] == noiseVoice &&
                        c[osc3Level] == thirdVoice && c[ringLevel] == ringVoice ? inputReciprocal :
                        1. / std::max(1., mainVoice + subVoice + noiseVoice + thirdVoice + (recoveredRingMix ? 0. : ringVoice));
                    const auto voiceWeights = !useParallelMix || balanceVoice == c[balance] ? parallelWeights :
                        ti2::parallelMixWeights(ti2FilterTables_, int32_t(std::llround(balanceVoice*127*65536)));
                    const auto serialTap = balanceVoice == c[balance] ? c[serialFirst] :
                        std::clamp(c[serialFirst] - mod.ti(32), 0., 1.);
                    const auto fmDepthVoice = std::clamp(c[fmDepth] + 48 * mod.fm, 0., 48.);
                    const auto filterGain = std::clamp(1. + mod.filterGain, 0., 2.);
                    const auto wave1 = modulatedWaveform(patch_.oscillator1,0,mod);
                    const auto wave2 = modulatedWaveform(patch_.oscillator2,1,mod);
                    // The gain mapping follows this voice's modulation, but
                    // does not depend on any lane's pitch or sample phase.
                    std::array<ClassicShapeFrame,3> classicShape;
                    std::array<const ClassicShapeFrame*,3> preparedShape{{nullptr,nullptr,nullptr}};
                    if(count>1) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,patch_.oscillator3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || thirdVoice>0)) {
                                classicShape[source]=prepareClassicShape(source,c,mod);
                                preparedShape[source]=&classicShape[source];
                            }
                    }
                    std::array<ClassicGain,3> classicGain;
                    std::array<const ClassicGain*,3> preparedGain{{nullptr,nullptr,nullptr}};
                    if(count>1 && patch_.ti2ClassicSourceGain && ti2OscillatorsLoaded_ && ti2Oscillators_.hasClassic) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,patch_.oscillator3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || thirdVoice>0)) {
                                classicGain[source]=preparedShape[source]?prepareClassicGainPrepared(*preparedShape[source]):prepareClassicGain(source,c,&mod);
                                preparedGain[source]=&classicGain[source];
                            }
                    }
                    const auto weights=[&]() {
                        if(!originalMix)return std::array<double,2>{1-mix,mix};
                        const auto coordinate=int32_t(std::llround(mix*127*65536));
                        if(!mixWeightsReady || coordinate!=mixWeightsCoordinate) {
                            mixWeights=ti2::oscillatorMixWeights(ti2Oscillators_,coordinate);
                            mixWeightsCoordinate=coordinate;mixWeightsReady=true;
                        }
                        return mixWeights;
                    }();
                    const auto firstLane=std::size_t(&voice-voices_.data())*voice.lanes.size();
                    auto* hyperSawCoefficients=hyperSawCoefficients_.empty()?nullptr:hyperSawCoefficients_.data()+firstLane;
                    const bool recovered=
                        voice.lanes[0].filter1.recoveredWordKernel(patch_.filter1Mode) &&
                        voice.lanes[0].filter2.recoveredWordKernel(patch_.filter2Mode);
                    std::array<double, AcrossNotes ? 1 : 8> filterInputs{};
                    for (std::size_t index = 0; index < count; ++index) {
                        auto& lane = voice.lanes[index];
                        const double masterPhase = lane.osc1.phase();
                        auto* classicVoice=classicVoices_.empty()?nullptr:&classicVoices_[firstLane+index];
                        auto* hyperCache=hyperSawCoefficients?hyperSawCoefficients+index:nullptr;
                        ClassicComponents classicA,classicB,classicThird;
                        auto* classicAPtr=classicMemoA?&classicA:nullptr;
                        auto* classicBPtr=classicMemoB?&classicB:nullptr;
                        auto* classicThirdPtr=classicMemoThird?&classicThird:nullptr;
                        double a=0;
                        const bool originalClassic=classicVoice&&recoveredClassicSample(lane,*classicVoice,voice.note,voice.frequency/sampleRate_,width,width2,c,mod,a);
                        if(!originalClassic)
                            a = (preparedShape[0]?oscillatorClassicSamplePrepared(lane.osc1,lane.grain[0],lane.dt1,width,classicAPtr,lane.source1CycleFraction,*preparedShape[0]):oscillatorSample(lane.osc1, lane.hyper[0], hyperCache, lane.wavePhase[0], lane.wavePWM[0], lane.grain[0], lane.waveControls[0], lane.waveControlIds[0], lane.decodedWave[0], wave1, lane.dt1, width, 0, c, &mod,0,lane.preparedPitch[0],lane.source1CycleFraction,classicAPtr));
                        const auto noiseSample=oscillatorNoise(lane,voice);
                        double carrierStep = lane.dt2;
                        if (mod.classicFm != 0. && patch_.fmMode == FmMode::off)
                            carrierStep *= 1. + 4 * mod.classicFm * classicFmValue(masterPhase,a,noiseSample);
                        if (!nativeSecondPhase&&patch_.fmMode == FmMode::linear) carrierStep *= 1.0 + fmDepthVoice * a;
                        else if (!nativeSecondPhase&&patch_.fmMode == FmMode::exponential) carrierStep *= std::exp2(fmDepthVoice * a / 12.0);
                        const double carrierPhase = lane.osc2.phase();
                        double b = (preparedShape[1]?oscillatorClassicSamplePrepared(lane.osc2,lane.grain[1],carrierStep,width2,classicBPtr,false,*preparedShape[1]):oscillatorSample(lane.osc2, lane.hyper[1], hyperCache, lane.wavePhase[1], lane.wavePWM[1], lane.grain[1], lane.waveControls[1], lane.waveControlIds[1], lane.decodedWave[1], wave2, carrierStep, width2, 1, c, &mod, (nativeSecondPhase&&(patch_.ti2WaveFmAmount||mod.fm!=0.)?(originalClassic?classicVoice->lastOutput:nativeFMSource(masterPhase,lane.dt1,width,a,c,&mod,classicAPtr)):0),carrierStep==lane.dt2?lane.preparedPitch[1]:ti2::unpreparedOscillatorPitch,false,classicBPtr)) + lane.syncCorrection;
                        lane.syncCorrection = 0.0;
                        if (patch_.oscillatorSync && lane.osc1.phase() < masterPhase) {
                            const double masterStep = std::clamp(lane.dt1, 1e-9, 0.45);
                            const double fraction = std::clamp((1.0 - masterPhase) / masterStep, 0.0, 1.0);
                            const double step = std::clamp(carrierStep, -0.45, 0.45);
                            const double effectiveWidth = std::clamp(width2, std::abs(step), 1.0 - std::abs(step));
                            const double before = oscillatorAt(wave2, carrierPhase + fraction * step, step, effectiveWidth, 1, c, &mod);
                            const double jump = oscillatorAt(wave2, mod.syncPhase, step, effectiveWidth, 1, c, &mod) - before;
                            // Fractional two-sample correction for the sync reset's value discontinuity.
                            b += 0.5 * jump * (1.0 - fraction) * (1.0 - fraction);
                            lane.syncCorrection = -0.5 * jump * fraction * fraction;
                            lane.osc2.reset(mod.syncPhase + (1.0 - fraction) * step);
                            if(nativeSecondPhase) {
                                lane.wavePhase[1].phase=ti2::oscillatorPhaseWord(lane.osc2.phase());
                                lane.wavePhase[1].cursor=lane.wavePhase[1].blockFrames;lane.wavePhase[1].needsInitialization=false;
                            }
                        }
                        // Preserve the inaudible sub's phase clock without
                        // evaluating its stateless waveform until it contributes.
                        double sub=0;
                        if(subVoice!=0)sub=lane.sub.process(subWave,lane.dtSub,0.5);
                        else lane.sub.advance(lane.dtSub);
                        const double thirdPhase=lane.osc3.phase();
                        // TI OSC3 Pulse/Classic shares oscillator 2's static and matrix width.
                        // Native-authored controls and other source-3 waveforms retain their path.
                        const double thirdWidth=thirdUsesSecondWidth ? width2 : width;
                        const double third = thirdVoice > 0.0 ? (preparedShape[2]?oscillatorClassicSamplePrepared(lane.osc3,lane.grain[2],lane.dt3,thirdWidth,classicThirdPtr,false,*preparedShape[2]):oscillatorSample(lane.osc3, lane.hyper[2], hyperCache, lane.wavePhase[2], lane.wavePWM[2], lane.grain[2], lane.waveControls[2], lane.waveControlIds[2], lane.decodedWave[2], patch_.oscillator3, lane.dt3, thirdWidth, 2, c, &mod,0,lane.preparedPitch[2],false,classicThirdPtr)) : 0.0;
                        const auto audibleA=wave1!=patch_.oscillator1 || sourceLevels[0]==SourceLevelKind::classicMorph?
                            (preparedShape[0]?oscillatorClassicLevelPrepared(a,masterPhase,lane.dt1,width,classicAPtr,preparedGain[0],*preparedShape[0]):oscillatorLevel(0,wave1,a,masterPhase,lane.dt1,width,c,&mod,classicAPtr,preparedGain[0])):scalarSourceLevel(sourceLevels[0],a);
                        const auto audibleB=wave2!=patch_.oscillator2 || sourceLevels[1]==SourceLevelKind::classicMorph?
                            (preparedShape[1]?oscillatorClassicLevelPrepared(b,carrierPhase,carrierStep,width2,classicBPtr,preparedGain[1],*preparedShape[1]):oscillatorLevel(1,wave2,b,carrierPhase,carrierStep,width2,c,&mod,classicBPtr,preparedGain[1])):scalarSourceLevel(sourceLevels[1],b);
                        const auto audibleThird=thirdVoice>0.0?(sourceLevels[2]==SourceLevelKind::classicMorph?
                            (preparedShape[2]?oscillatorClassicLevelPrepared(third,thirdPhase,lane.dt3,thirdWidth,classicThirdPtr,preparedGain[2],*preparedShape[2]):oscillatorLevel(2,patch_.oscillator3,third,thirdPhase,lane.dt3,thirdWidth,c,&mod,classicThirdPtr,preparedGain[2])):scalarSourceLevel(sourceLevels[2],third)):0.0;
                        const auto oscillatorInput=originalMix?weights[0]*audibleA+weights[1]*audibleB:audibleA+mix*(audibleB-audibleA);
                        double mixed;
                        if (independentRing || (recoveredRingMix && ringVoice != 0.)) {
                            // On TI2 the ring product enters after oscillator section gain.
                            const double dry = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorInput+subVoice*sub)+
                                    c[sectionLevel]*thirdVoice*audibleThird:
                                c[sectionLevel]*(mainVoice*oscillatorInput+subVoice*sub+thirdVoice*audibleThird);
                            mixed=dry+ringVoice*a*b+noiseVoice*noiseSample;
                        } else {
                            mixed = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorInput+subVoice*sub)+
                                    c[sectionLevel]*thirdVoice*audibleThird+c[sectionLevel]*ringVoice*a*b+noiseVoice*noiseSample:
                                c[sectionLevel]*(mainVoice*oscillatorInput+subVoice*sub+thirdVoice*audibleThird+ringVoice*a*b)+noiseVoice*noiseSample;
                        }
                        const double input=mixed*dryReciprocal*filterGain;
                        if(recovered){filterInputs[index]=input;continue;}
                        double first,second;
                        if(lane.filter1.wordKernel(patch_.filter1Mode)&&lane.filter2.wordKernel(patch_.filter2Mode)) {
                            const auto word=Filter::inputWord(input);
                            const auto firstWord=lane.filter1.processWord(word,patch_.filter1Mode);
                            first=firstWord/1048576.0;
                            second=lane.filter2.processWord(parallelFilters?word:firstWord,patch_.filter2Mode)/1048576.0;
                        } else {
                            first=lane.filter1.process(input,patch_.filter1Mode);
                            second=lane.filter2.process(parallelFilters?input:first,patch_.filter2Mode);
                        }
                        double filtered = 0.0;
                        if (parallelFilters) {
                            if(useParallelMix)filtered=voiceWeights[0]*first+voiceWeights[1]*second;
                            else filtered = first + balanceVoice * (second - first);
                        } else {
                            // Serial balance0 selects F1; keep F2 history running.
                            // Other serial balance coordinates remain approximate.
                            const double tapMix = serialTap;
                            filtered = tapMix >= 1.0 ? first : tapMix <= 0.0 ? second :
                                first * tapMix + second * (1.0 - tapMix);
                        }
                        sample.left += filtered * lane.panLeft;
                        sample.right += filtered * lane.panRight;
                    }
                    if(!AcrossNotes && recovered)for(std::size_t index=0;index<count;index+=2) {
                        auto& a=voice.lanes[index];
                        std::array<double,2> first{},second{};
                        const auto x0=Filter::inputWord(filterInputs[index]);
                        const bool pair=index+1<count;
                        if(pair) {
                            auto& b=voice.lanes[index+1];
                            const auto x1=Filter::inputWord(filterInputs[index+1]);
                            const auto f=Filter::processRecoveredPair(a.filter1,b.filter1,x0,x1);
                            const auto g=Filter::processRecoveredPair(a.filter2,b.filter2,
                                parallelFilters?x0:f[0],parallelFilters?x1:f[1]);
                            for(unsigned j=0;j<2;++j){first[j]=f[j]/1048576.0;second[j]=g[j]/1048576.0;}
                        } else {
                            const auto f=a.filter1.processWord(x0,patch_.filter1Mode);
                            first[0]=f/1048576.0;
                            second[0]=a.filter2.processWord(parallelFilters?x0:f,patch_.filter2Mode)/1048576.0;
                        }
                        for(unsigned j=0;j<(pair?2u:1u);++j) {
                            double filtered;
                            if(parallelFilters) {
                                if(useParallelMix)filtered=voiceWeights[0]*first[j]+voiceWeights[1]*second[j];
                                else filtered=first[j]+balanceVoice*(second[j]-first[j]);
                            } else {
                                const double tapMix=serialTap;
                                filtered=tapMix>=1.0?first[j]:tapMix<=0.0?second[j]:
                                    first[j]*tapMix+second[j]*(1.0-tapMix);
                            }
                            const auto& lane=voice.lanes[index+j];
                            sample.left+=filtered*lane.panLeft;sample.right+=filtered*lane.panRight;
                        }
                    }
                    const double velocityAmount = patch_.amplitudeVelocityAmount;
                    double velocityGain = velocityAmount >= 0 ? 1-velocityAmount*(1-voice.velocity) :
                        1+velocityAmount*voice.velocity;
                    if(patch_.ti2AmplitudeVelocity&&ti2TablesLoaded_&&ti2Tables_.hasVelocityGuard) {
                        if(voice.ti2VelocityDepth!=patch_.ti2AmplitudeVelocityDepth) {
                            voice.ti2VelocityDepth=patch_.ti2AmplitudeVelocityDepth;
                            const auto neutral=ti2::amplitudeVelocityWord(ti2Tables_,64,127);
                            voice.ti2VelocityGain=neutral>0?double(ti2::amplitudeVelocityWord(ti2Tables_,voice.ti2VelocityDepth,
                                unsigned(std::llround(voice.velocity*127))))/neutral:0.0;
                        }
                        velocityGain=voice.ti2VelocityGain;
                    }
                    const double scale = amp * velocityGain * punchGain(voice,mod) * std::clamp(1.0 + mod.amplitude, 0.0, 2.0) / (patch_.ti2UnisonMix?1:count);
                    if constexpr (AcrossNotes) {
                        if (recovered) {
                            const FilterVoice note{&voice, Filter::inputWord(filterInputs[0]),
                                scale, balanceVoice, serialTap, voiceWeights};
                            if (pending.voice) {
                                const auto& a = filterCopyStamps_[std::size_t(pending.voice - voices_.data())];
                                const auto& b = filterCopyStamps_[std::size_t(&voice - voices_.data())];
                                // The shared NEON kernel needs the same
                                // coefficient design and cascade mode.
                                if (a.count == count && b.count == count &&
                                    a.indices == b.indices && a.versions == b.versions) {
                                    auto& pendingLane = pending.voice->lanes[0];
                                    auto& currentLane = voice.lanes[0];
                                    const auto first = Filter::processRecoveredPair(pendingLane.filter1,
                                        currentLane.filter1, pending.input, note.input);
                                    const auto second = Filter::processRecoveredPair(pendingLane.filter2,
                                        currentLane.filter2, parallelFilters ? pending.input : first[0],
                                        parallelFilters ? note.input : first[1]);
                                    finishFilteredVoice(pending, first[0], second[0]);
                                    finishFilteredVoice(note, first[1], second[1]);
                                    pending.voice = nullptr;
                                    continue;
                                }
                                flushPending();
                            }
                            pending = note;
                            continue;
                        }
                    }
                    sample.left *= scale; sample.right *= scale;
                }
                if constexpr (AcrossNotes) flushPending();
                finishVoice(voice, sample);
            }
            if constexpr (AcrossNotes) flushPending();
            // A cold shared wave identity returns the dimension-zero lookup for one
            // observed vector. Reads from multiple oscillators/voices share it.
            for(unsigned j=0;j<wavePendingCount_;++j) {
                const auto id=wavePending_[j];waveReadThisFrame_[id]=false;
                if(waveWarmupFrames_[id]<64)++waveWarmupFrames_[id];
            }
            const Stereo ingress{sum.left*c[gain]*c[channelGain],sum.right*c[gain]*c[channelGain]};
            if (globalTick && newestGlobalVoice) {
                const auto& offsets = newestGlobalVoice->tiOffsets;
                if (tiEffectRoutes_) effects_.setTIMatrixModulation(offsets);
                if (tiArpRoutes_) arpeggiator_.setTIMatrixModulation(offsets[114], offsets[115], offsets[116]);
            }
            if(dry)dry[i]=ingress;
            else writeOutput(processEffects(ingress),left[i],right[i]);
        }
    }
public:
    // Validate the entire sorted event list before changing state or output.
    // Events at offset == frames apply after audio. Equal offsets retain input order.
    bool renderEvents(float* left, float* right, std::size_t frames, const Event* events, std::size_t count) {
        if (count && !events) return false;
        for (std::size_t i = 0; i < count; ++i)
            if (events[i].offset > frames || (i && events[i].offset < events[i-1].offset)) return false;
        std::size_t position = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto offset = events[i].offset;
            if (offset > position) render(left + position, right + position, offset - position);
            position = offset; apply(events[i]);
        }
        if (frames > position) render(left + position, right + position, frames - position);
        return true;
    }
private:
    enum Control : std::size_t { oscMix, detune, pulse, pulse2, subLevel, noiseLevel, cutoff1, cutoff2, q1, q2,
        gain, envAmount, keyTrack, velocityCutoff, balance, pan, lfoRate1, lfoRate2, osc3Level, osc1Transpose, osc2Transpose, osc3Transpose, osc3Detune, ringLevel, mainLevel, fmDepth, unisonDetune, unisonSpread, tablePosition1, tablePosition2, tablePosition3, classicShape1, classicShape2, classicShape3, sectionLevel, filterEnv1,filterEnv2,filterKey1,filterKey2,filterVelEnv1,filterVelEnv2,filterVelQ1,filterVelQ2, sourceSectionLevel, serialFirst, classicPosition1,classicPosition2,classicPosition3,classicFollow1,classicFollow2, bend, wheel, pressure, channelGain, bendWheel, controlCount };
    // Ephemeral, caller-owned components for one source sample. It never
    // stores oscillator clocks, random state or control history.
    struct ClassicComponents {
        // A value is read only after its corresponding ready bit was set.
        double spectral,saw,pulse;
        unsigned ready=0;
    };
    // Pure control coordinates shared by one note's detuned lanes for one
    // sample. Phase, pitch-dependent reads and component histories stay local.
    struct ClassicShapeFrame {
        enum class Kind { spectral, saw, pulse, lower, upper };
        double shape, raw, mix, spectralBlend;
        unsigned spectralFirst;
        Kind kind;
    };
    struct ClassicGain {
        std::array<double,2> weights;
        double originalShape,morphRaw;
        bool lowerMix;
    };
    struct DecodedWaveLookup {
        ti2::WaveControls controls{};
        double increment=0,position=0;
        unsigned id=100,sharpness=0;
    };
    struct Lane {
        Oscillator osc1, osc2, osc3, sub;
        int32_t allocationPhase=0;
        std::array<int32_t,3> preparedPitch{{ti2::unpreparedOscillatorPitch,ti2::unpreparedOscillatorPitch,ti2::unpreparedOscillatorPitch}};
        bool rawPitchReady=false;
        bool source1CycleFraction=false;
        std::array<ti2::HyperSawVoice,3> hyper;
        std::array<ti2::WavetablePhase,3> wavePhase;
        std::array<ti2::WavetablePWM,3> wavePWM;
        std::array<ti2::GrainVoice,3> grain;
        std::array<ti2::WaveControls,3> waveControls;
        std::array<unsigned,3> waveControlIds{{100,100,100}};
        std::array<DecodedWaveLookup,3> decodedWave{};
        Filter filter1, filter2;
        Noise noise;
        double dt1 = 0.0, dt2 = 0.0, dt3 = 0.0, dtSub = 0.0, noiseLow = 0.;
        double panLeft = 1.0, panRight = 1.0, syncCorrection = 0.0;
    };
    struct VoiceState {
        Envelope envelope, filterEnvelope;
        std::array<Envelope, 2> modEnvelopes;
        int note = 0;
        bool held = false;
        std::uint8_t usedLanes = 0;
        double frequency = 0.0, velocity = 0.0, fade = 0.0;
        Stereo tail{}, last{};
        unsigned tick = 0, controlPhase = 0, ti2VelocityDepth=128;
        double ti2VelocityGain=1.0;
        std::uint64_t serial = 0;
        double releaseVelocity = 0, tiRandom = 0;
        std::array<Lfo, 3> tiLfo{};
        std::array<double, 3> lfoOutput{{0., 0., 0.}};
        std::array<double, 3> lfoAge{};
        std::array<bool, 3> lfoComplete{};
        std::array<double, 128> tiOffsets{};
        std::array<double, 18> tiDepthOffsets{};
        double tiSyncPhase = 0., tiFilterGain = 0., tiGlide = 0., tiNoiseMix = 0., tiNoisePole = 0.;
        EnvelopeSettings tiAmp{}, tiFilterEnv{};
        EnvelopeRates tiAmpRates{}, tiFilterEnvRates{};
        bool tiAmpPrepared = false, tiFilterEnvPrepared = false;
        unsigned punchFrames = 0;
    };
    struct Voice : VoiceState {
        std::array<Lane, maxUnisonVoicesPerNote> lanes{};
    };
    Voice* voiceStealCandidate() noexcept {
        Voice* selected = nullptr;
        for (auto& voice : voices_) if (voice.envelope.releasing() &&
            (!selected || voice.envelope.level() < selected->envelope.level())) selected = &voice;
        if (!selected) for (auto& voice : voices_) if (voice.envelope.active() &&
            (!selected || voice.serial < selected->serial)) selected = &voice;
        return selected;
    }
    static void setVoiceStealTail(Voice& voice, Stereo tail) noexcept {
        voice.tail = tail;
        voice.fade = std::max(std::abs(tail.left), std::abs(tail.right)) > 1e-12 ? 1.0 : 0.0;
    }
    void trimSynthesisVoiceBudget() noexcept {
        const auto noteLimit = synthesisVoiceBudget / unisonVoicesPerNote();
        for (auto active = activePolyphonicNotes(); active > noteLimit; --active) {
            auto& voice = *voiceStealCandidate();
            // The held sample fades through the existing mix without running
            // any lanes. Keep physical key history for subsequent note-offs.
            setVoiceStealTail(voice, voice.last);
            voice.envelope = {};
            voice.held = false;
            voiceStealPending_ = true;
        }
    }
    struct Modulation { double glide = 0.0, pitch = 0.0, cutoff1 = 0.0, cutoff2 = 0.0, pulseWidth = 0.0,
        oscillatorMix = 0.0, amplitude = 0.0, pan = 0.0;
        std::array<double, 3> wavetable{}, classic{};
        const std::array<double, 128>* tiOffsets = nullptr;
        double ti(unsigned index) const { return tiOffsets ? (*tiOffsets)[index] : 0.; }
        double syncPhase = 0., filterGain = 0., fm = 0., classicFm = 0.;
        double pitchFor(unsigned source, double env) const {
            return source == 0 ? 12 * ti(9) : source == 1 ?
                12 * (ti(14) + env * ti(17)) + ti(15) : 12 * ti(98) + ti(99);
        }
    };
    ClassicGain prepareClassicGain(std::size_t index,const std::array<double,controlCount>& controls,const Modulation* mod) const {
        const auto rawShape=std::clamp(controls[classicShape1+index]+(mod?mod->classic[index]:0.0),0.0,1.0)*127;
        const auto shape=int32_t(std::clamp(std::llround(rawShape*65536.0),0LL,8388607LL));
        const auto weights=ti2::classicAudibleWeights(shape);
        const auto originalShape=rawShape/127;
        const auto morphRaw=originalShape*127;
        return {weights,originalShape,morphRaw,shape<0x400000};
    }
    // Pitch ratios are pure functions of the complete final exponent.
    // Keep source ratios and the common ratio across voices/control ticks/render calls;
    // Callers keep their remaining frequency/rate arithmetic in its original order.
    double sourcePitchRatio(unsigned source,double exponent) {
        // Nonfinite values retain the original libm call behavior.
        if(!std::isfinite(exponent))return std::exp2(exponent);
        std::uint64_t key;
        static_assert(sizeof(key)==sizeof(exponent),"source exponent key size");
        std::memcpy(&key,&exponent,sizeof(key));
        if(!sourcePitchReady_[source] || sourcePitchKeys_[source]!=key) {
            sourcePitchRatios_[source]=std::exp2(exponent);
            sourcePitchKeys_[source]=key;sourcePitchReady_[source]=true;
        }
        return sourcePitchRatios_[source];
    }
    struct UnisonDetune {
        std::size_t count=0;
        double cents=std::numeric_limits<double>::quiet_NaN();
        std::array<double,8> ratios{};
    };
    static bool oscillatorResourcesReady(const Patch& patch,const ti2::OscillatorTables& tables) {
        if(patch.ti2ClassicCoupled&&(patch.classicKeyFollowOverride[0]||patch.classicKeyFollowOverride[1]||!tables.hasClassicPitch||std::any_of(patch.classicWaveBlends.begin(),patch.classicWaveBlends.end(),[](double v){return v!=0;})))return false;
        if(patch.ti2UnisonMix&&!patch.ti2PitchControls)return false;
        if(tables.hasRawPitch&&patch.ti2PitchControls&&(!ti2::rawPitchProfileSupports(tables,0)||!ti2::rawPitchProfileSupports(tables,127)))return false;
        if(patch.ti2OscillatorMix&&!tables.hasMix)return false;
        for(auto mode:patch.ti2GrainMode)if(mode&&!tables.hasGrain)return false;
        for(unsigned i=0;i<3;++i)if(patch.ti2HyperSaw[i]&&patch.hyperSync[i]&&!tables.hasPitchWarp)return false;
        return true;
    }
    static bool waveResourcesReady(const Patch& patch, const WavetableLibrary* library, const ClassicWaveLibrary* classic,const ti2::WaveLibrary* original=nullptr,bool originalClassic=false) {
        const std::array<Waveform, 3> waves{{patch.oscillator1, patch.oscillator2, patch.oscillator3}};
        for (std::size_t i = 0; i < waves.size(); ++i) {
            if (waves[i] == Waveform::wavetable && !(original && original->has(patch.wavetableIds[i])) && (!library || !library->tables[patch.wavetableIds[i]].ready())) return false;
            if(waves[i]==Waveform::classic && !originalClassic && patch.classicWaveBlends[i]>0 && patch.classicWaveIds[i]>=1 && patch.classicWaveIds[i]<63 &&
               (!classic || !classic->tables[patch.classicWaveIds[i]+1].ready()))return false;
            if (waves[i] == Waveform::classic && !originalClassic && patch.classicWaveIds[i] >= 2 &&
                (!classic || !classic->tables[patch.classicWaveIds[i]].ready())) return false;
        }
        return true;
    }
    ClassicShapeFrame prepareClassicShape(std::size_t index,const std::array<double,controlCount>& controls,const Modulation& mod) const {
        ClassicShapeFrame frame;
        frame.shape=std::clamp(controls[classicShape1+index]+mod.classic[index],0.0,1.0);
        frame.raw=frame.shape*127;
        frame.kind=frame.raw==0?ClassicShapeFrame::Kind::spectral:
            std::abs(frame.raw-64)<1e-5?ClassicShapeFrame::Kind::saw:
            frame.raw==127?ClassicShapeFrame::Kind::pulse:
            frame.raw<=64?ClassicShapeFrame::Kind::lower:ClassicShapeFrame::Kind::upper;
        frame.mix=frame.raw<=64?frame.raw/64:(frame.raw-64)/63;
        const auto offset=index<2?63*mod.ti(index?13:8):0.;
        const double position=std::clamp(controls[classicPosition1+index]+offset,0.0,63.0);
        frame.spectralFirst=unsigned(position);frame.spectralBlend=position-frame.spectralFirst;
        return frame;
    }
    // A non-null render preparation already proves Classic and Unison > 1.
    // Keep the original nonprepared helpers below unchanged for U1 and all
    // unrelated waveforms, rather than threading an optional pointer through
    // their out-of-line ABI. No complete render loop is duplicated.
    ClassicGain prepareClassicGainPrepared(const ClassicShapeFrame& prepared) const {
        const auto rawShape=prepared.raw;
        const auto shape=int32_t(std::clamp(std::llround(rawShape*65536.0),0LL,8388607LL));
        const auto weights=ti2::classicAudibleWeights(shape);
        const auto originalShape=rawShape/127;
        const auto morphRaw=originalShape*127;
        return {weights,originalShape,morphRaw,shape<0x400000};
    }
    double classicSpectralAtPrepared(double phase,double increment,double width,
                                     const ClassicShapeFrame& prepared) const {
        const unsigned first=prepared.spectralFirst;
        const double blend=prepared.spectralBlend;
        const auto read=[&](unsigned id) {
            if(ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic)return ti2::classicSpectralSample(ti2Oscillators_,id,ti2::oscillatorPhaseWord(phase))/8388608.0;
            if(id<2){Oscillator wave;wave.reset(phase+(id?.75:0));return wave.process(id?Waveform::triangle:Waveform::sine,increment,width,patch_.ti2ClassicPulseWidth);}
            return classicWaves_&&classicWaves_->tables[id].ready()?classicWaves_->tables[id].sample(phase,increment,0,true,wavetableBackend_):0.0;
        };
        const double a=read(first);return blend==0?a:a+blend*(read(std::min(first+1,63u))-a);
    }
    double oscillatorClassicAtPrepared(double phase,double increment,double width,
                                       ClassicComponents* classic,const ClassicShapeFrame& prepared) const {
        const auto evaluate = [&](Waveform kind,double offset=0.0) {
            if(classic && kind==Waveform::saw && (classic->ready&2))return classic->saw;
            if(classic && kind==Waveform::pulse && (classic->ready&4))return classic->pulse;
            Oscillator copy;copy.reset(phase+offset);
            const auto value=copy.process(kind,increment,width,patch_.ti2ClassicPulseWidth);
            if(classic && kind==Waveform::saw){classic->saw=value;classic->ready|=2;}
            if(classic && kind==Waveform::pulse){classic->pulse=value;classic->ready|=4;}
            return value;
        };
        const auto spectral=[&]() {
            if(classic && (classic->ready&1))return classic->spectral;
            const auto value=classicSpectralAtPrepared(phase,increment,width,prepared);
            if(classic){classic->spectral=value;classic->ready|=1;}
            return value;
        };
        switch(prepared.kind) {
        case ClassicShapeFrame::Kind::spectral:return spectral();
        case ClassicShapeFrame::Kind::saw:return evaluate(Waveform::saw);
        case ClassicShapeFrame::Kind::pulse:return evaluate(Waveform::pulse);
        case ClassicShapeFrame::Kind::lower: {
            const double saw=evaluate(Waveform::saw),source=spectral();
            return source+prepared.mix*(saw-source);
        }
        case ClassicShapeFrame::Kind::upper: {
            const double saw=evaluate(Waveform::saw);
            return saw+prepared.mix*(evaluate(Waveform::pulse)-saw);
        }
        }
        // prepareClassicShape produces only the five enumerated values.
        return 0.0;
    }
    double oscillatorClassicSamplePrepared(Oscillator& oscillator,ti2::GrainVoice& grain,
                                           double increment,double width,ClassicComponents* classic,
                                           bool fractionalClassic,const ClassicShapeFrame& prepared) {
        grain.active=false;
        const double sample=oscillatorClassicAtPrepared(oscillator.phase(),increment,width,classic,prepared);
        if(ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic&&!fractionalClassic)oscillator.advance24(increment);
        else oscillator.advance(increment);
        return sample;
    }
    double oscillatorClassicLevelPrepared(double value,double phase,double increment,double width,
                                          ClassicComponents* classic,const ClassicGain* preparedGain,
                                          const ClassicShapeFrame& prepared) const {
        // Original advanced level calibration does not apply to Classic.
        if(!patch_.ti2ClassicSourceGain||!ti2OscillatorsLoaded_||!ti2Oscillators_.hasClassic)return value;
        ClassicGain local;
        if(!preparedGain){local=prepareClassicGainPrepared(prepared);preparedGain=&local;}
        const auto& weights=preparedGain->weights;
        const auto originalShape=preparedGain->originalShape;
        const auto morphRaw=preparedGain->morphRaw;
        const bool lowerMix=preparedGain->lowerMix;
        const auto spectral=lowerMix || morphRaw<64?
            classic && (classic->ready&1)?classic->spectral:classicSpectralAtPrepared(phase,increment,width,prepared):0.0;
        const auto sawSample=[&]() {
            if(classic && (classic->ready&2))return classic->saw;
            Oscillator saw;saw.reset(phase);
            return saw.process(Waveform::saw,increment,width,patch_.ti2ClassicPulseWidth);
        }();
        double pulseSample=0;
        if(!lowerMix || morphRaw>64) {
            if(classic && (classic->ready&4))pulseSample=classic->pulse;
            else {
                Oscillator pulse;pulse.reset(phase);
                pulseSample=pulse.process(Waveform::pulse,increment,width,patch_.ti2ClassicPulseWidth);
            }
        }
        const auto original=classicShapeSample(originalShape,spectral,sawSample,pulseSample);
        const auto mixed=lowerMix?weights[0]*spectral-weights[1]*sawSample:weights[0]*pulseSample-weights[1]*sawSample;
        return mixed+(value-original);
    }
    double classicSpectralAt(std::size_t index,double phase,double increment,double width,
                             const std::array<double,controlCount>& controls,const Modulation* mod=nullptr) const {
        const auto offset = mod && index < 2 ? 63 * mod->ti(index ? 13 : 8) : 0.;
        const double position=std::clamp(controls[classicPosition1+index] + offset,0.0,63.0);
        const unsigned first=unsigned(position);const double blend=position-first;
        const auto read=[&](unsigned id) {
            if(ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic)return ti2::classicSpectralSample(ti2Oscillators_,id,ti2::oscillatorPhaseWord(phase))/8388608.0;
            if(id<2){Oscillator wave;wave.reset(phase+(id?.75:0));return wave.process(id?Waveform::triangle:Waveform::sine,increment,width,patch_.ti2ClassicPulseWidth);}
            return classicWaves_&&classicWaves_->tables[id].ready()?classicWaves_->tables[id].sample(phase,increment,0,true,wavetableBackend_):0.0;
        };
        const double a=read(first);return blend==0?a:a+blend*(read(std::min(first+1,63u))-a);
    }
    static unsigned rawModulated(unsigned base, const Modulation* mod, unsigned target) {
        if (!mod || !mod->tiOffsets || mod->ti(target) == 0.) return base;
        return unsigned(std::clamp(std::lround(base + 64*mod->ti(target)), 0L, 127L));
    }
    unsigned waveSharpness(std::size_t source, const Modulation* mod) const {
        return source < 2 ? rawModulated(patch_.wavetableSharpness[source], mod, source ? 19 : 2) :
            patch_.wavetableSharpness[source];
    }
    unsigned waveWidth(std::size_t source, const Modulation* mod) const {
        return source < 2 ? rawModulated(patch_.ti2WavePWMWidth[source], mod, source ? 12 : 7) :
            patch_.ti2WavePWMWidth[source];
    }
    unsigned waveFmAmount(std::size_t source, const Modulation* mod) const {
        if (source != 1) return 0;
        if (!mod || mod->fm == 0.) return patch_.ti2WaveFmAmount;
        return unsigned(std::clamp(std::lround(patch_.ti2WaveFmAmount + 64*mod->fm), 0L, 127L));
    }
    Waveform modulatedWaveform(Waveform wave, unsigned index, const Modulation& mod) const {
        if (index > 1 || wave == Waveform::wavetable || wave == Waveform::classic ||
            wave == Waveform::triangle || patch_.ti2HyperSaw[index]) return wave;
        if (mod.classic[index] != 0. || (wave == Waveform::sine && mod.ti(index ? 13 : 8) != 0.))
            return Waveform::classic;
        return wave;
    }
    double oscillatorAt(Waveform wave, double phase, double increment, double width, std::size_t index,
                        const std::array<double, controlCount>& controls, const Modulation* mod = nullptr,
                        DecodedWaveLookup* lookup=nullptr,ClassicComponents* classic=nullptr) const {
        if(wave==Waveform::wavetable && ti2WavesLoaded_ && ti2Waves_.has(patch_.wavetableIds[index])) {
            const unsigned id=patch_.wavetableIds[index],sharpness=waveSharpness(index,mod);
            const auto& table=ti2Waves_.waves[id];
            const double position=std::clamp(controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),0.0,1.0);
            // Ordinary decoded waves use current controls on every sample.
            // Memoize only that pure lookup. The native path has a separate
            // block-latched state, and sync-edge reads still use fresh inputs.
            ti2::WaveControls c;
            if(lookup && lookup->id==id && lookup->increment==increment &&
               lookup->position==position && lookup->sharpness==sharpness)c=lookup->controls;
            else {
                const auto step=int32_t(std::llround(std::abs(bounded(increment,-0.45,0.45,0.0))*16777216.0));
                c=ti2::waveControls(table,step,int32_t(std::llround(position*8388604.0)),
                    ti2::waveIndexSharpness(ti2Waves_,sharpness));
                if(lookup)*lookup={c,increment,position,id,sharpness};
            }
            phase-=std::floor(phase);
            const auto bits=uint32_t(phase*16777216.0);
            const auto signedPhase=bits&0x800000u?int32_t(bits)-0x1000000:int32_t(bits);
            const auto first=ti2::waveSampleBounded(table,signedPhase,c);
            if(patch_.ti2WavePWM[index]) {
                const auto offset=ti2::wavePWMWidth(int32_t(waveWidth(index,mod))*66052,0);
                return ti2::wavePWMMix(first,ti2::waveSampleBounded(table,ti2::OscillatorRandom::wrap(int64_t(signedPhase)+offset),c))/8388608.0;
            }
            return first/8388608.0;
        }
        if (wave == Waveform::wavetable) {
            const auto read=[&](double p){return wavetables_->tables[patch_.wavetableIds[index]].sample(p,increment,
                controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),
                index < 2 && mod && mod->ti(index ? 19 : 2) != 0. ? waveSharpness(index,mod) < 64 :
                    patch_.wavetableInterpolation[index],wavetableBackend_);};
            const auto first=read(phase);
            if(!patch_.ti2WavePWM[index])return first;
            const auto offset=ti2::wavePWMWidth(int32_t(waveWidth(index,mod))*66052,0);
            return std::clamp(first-read(phase+offset/16777216.0),-1.0,1.0)*0.7071067811865476;
        }
        if(wave==Waveform::sine&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic)
            return ti2::classicSpectralSample(ti2Oscillators_,0,ti2::oscillatorPhaseWord(phase))/8388608.0;
        if (wave == Waveform::classic) {
            const auto evaluate = [&](Waveform kind, double offset = 0.0) {
                if(classic && kind==Waveform::saw && (classic->ready&2))return classic->saw;
                if(classic && kind==Waveform::pulse && (classic->ready&4))return classic->pulse;
                Oscillator copy;copy.reset(phase+offset);
                const auto value=copy.process(kind,increment,width,patch_.ti2ClassicPulseWidth);
                if(classic && kind==Waveform::saw){classic->saw=value;classic->ready|=2;}
                if(classic && kind==Waveform::pulse){classic->pulse=value;classic->ready|=4;}
                return value;
            };
            const auto spectral=[&]() {
                if(classic && (classic->ready&1))return classic->spectral;
                const auto value=classicSpectralAt(index,phase,increment,width,controls,mod);
                if(classic){classic->spectral=value;classic->ready|=1;}
                return value;
            };
            const double shape = std::clamp(controls[classicShape1 + index] + (mod ? mod->classic[index] : 0.0), 0.0, 1.0);
            const double raw=shape*127;
            if(raw==0)return spectral();
            if(std::abs(raw-64)<1e-5)return evaluate(Waveform::saw);
            if(raw==127)return evaluate(Waveform::pulse);
            const double saw=evaluate(Waveform::saw);
            if(raw<=64)return classicShapeSample(shape,spectral(),saw,0);
            return classicShapeSample(shape,0,saw,evaluate(Waveform::pulse));
        }
        return Oscillator::raw(wave, phase, width);
    }
    bool nativeWavePhase(std::size_t index,Waveform wave) const {
        return (patch_.ti2WavePhase || (sourcePhaseRoutingMask_&(1u<<index)))&&wave==Waveform::wavetable&&ti2WavesLoaded_&&
            ti2Waves_.has(patch_.wavetableIds[index])&&ti2OscillatorsLoaded_;
    }
    // Patch/type/resource admission is constant within a render segment. Keep
    // the per-sample Classic morph on its original path, and hoist only the
    // routing checks for the three fixed scalar level laws.
    enum class SourceLevelKind {direct,saw,pulse,classicMorph,advanced};
    std::array<SourceLevelKind,3> prepareSourceLevels() const {
        const std::array<Waveform,3> waves{patch_.oscillator1,patch_.oscillator2,patch_.oscillator3};
        std::array<SourceLevelKind,3> levels{};
        for(std::size_t index=0;index<waves.size();++index) {
            const auto wave=waves[index];
            const bool originalHyper=ti2OscillatorsLoaded_&&patch_.ti2HyperSaw[index]&&wave==Waveform::saw;
            if(patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic&&!originalHyper) {
                if(wave==Waveform::saw){levels[index]=SourceLevelKind::saw;continue;}
                if(wave==Waveform::pulse){levels[index]=SourceLevelKind::pulse;continue;}
                if(wave==Waveform::classic){levels[index]=SourceLevelKind::classicMorph;continue;}
            }
            levels[index]=patch_.ti2LevelCalibration&&(nativeWavePhase(index,wave)||originalHyper)?
                SourceLevelKind::advanced:SourceLevelKind::direct;
        }
        return levels;
    }
    static double scalarSourceLevel(SourceLevelKind kind,double value) {
        switch(kind) {
        case SourceLevelKind::saw:return -value*ti2::classicAudibleWeights(0x400000)[1];
        case SourceLevelKind::pulse:return value*ti2::classicAudibleWeights(0x7fffff)[0];
        case SourceLevelKind::advanced:return value*(-2.8284271247461900976);
        default:return value;
        }
    }
    double oscillatorLevel(std::size_t index,Waveform wave,double value,double phase,double increment,double width,
                           const std::array<double,controlCount>& controls,const Modulation* mod,ClassicComponents* classic=nullptr,const ClassicGain* preparedGain=nullptr) const {
        const bool originalHyper=ti2OscillatorsLoaded_&&patch_.ti2HyperSaw[index]&&wave==Waveform::saw;
        if(patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic&&!originalHyper) {
            if(wave==Waveform::saw)return -value*ti2::classicAudibleWeights(0x400000)[1];
            if(wave==Waveform::pulse)return value*ti2::classicAudibleWeights(0x7fffff)[0];
            if(wave==Waveform::classic) {
                ClassicGain local;
                if(!preparedGain){local=prepareClassicGain(index,controls,mod);preparedGain=&local;}
                const auto& weights=preparedGain->weights;
                const auto originalShape=preparedGain->originalShape;
                const auto morphRaw=preparedGain->morphRaw;
                const bool lowerMix=preparedGain->lowerMix;
                // The integer gain split and the continuous blend can land
                // on different sides of the saw center. Keep both inputs
                // when needed to preserve the original sync correction.
                const auto spectral=lowerMix || morphRaw<64?
                    classic && (classic->ready&1)?classic->spectral:classicSpectralAt(index,phase,increment,width,controls,mod):0.0;
                const auto sawSample=[&]() {
                    if(classic && (classic->ready&2))return classic->saw;
                    Oscillator saw;saw.reset(phase);
                    return saw.process(Waveform::saw,increment,width,patch_.ti2ClassicPulseWidth);
                }();
                double pulseSample=0;
                if(!lowerMix || morphRaw>64) {
                    if(classic && (classic->ready&4))pulseSample=classic->pulse;
                    else {
                        Oscillator pulse;pulse.reset(phase);
                        pulseSample=pulse.process(Waveform::pulse,increment,width,patch_.ti2ClassicPulseWidth);
                    }
                }
                const auto original=classicShapeSample(originalShape,spectral,sawSample,pulseSample);
                const auto mixed=lowerMix?weights[0]*spectral-weights[1]*sawSample:weights[0]*pulseSample-weights[1]*sawSample;
                return mixed+(value-original); // Retain any existing sync correction.
            }
        }
        if(!patch_.ti2LevelCalibration)return value;
        // The advanced source enters the firmware mixer with negative polarity.
        // Its magnitude is a shared reference calibration relative to the
        // classic-volume adapter, not a recovered full firmware gain law.
        return (nativeWavePhase(index,wave)||originalHyper)?value*(-2.8284271247461900976):value;
    }
    bool recoveredClassicSample(Lane& lane,ti2::ClassicSpectralVoice& classicSource,int note,double reference,double width1,double width2,
                                const std::array<double,controlCount>& controls,const Modulation& mod,double& value) {
        if(!patch_.ti2ClassicCoupled)return false;
        const auto reject=[&](){classicSource.active=false;return false;};
        const auto shape=unsigned(std::llround(patch_.classicShapes[0]*127));
        if (mod.classicFm != 0.) return reject();
        if (mod.tiOffsets && (mod.pitchFor(0,0.) != 0. || mod.pitchFor(1,0.) != 0. ||
            mod.ti(8) != 0. || mod.ti(13) != 0. || mod.ti(16) != 0.)) return reject();
        if(std::abs(controls[classicShape1]+mod.classic[0]-shape/127.0)>1e-12)return reject();
        if(shape&&std::abs(controls[oscMix]+mod.oscillatorMix-1)>1e-12)return reject();
        if(lane.rawPitchReady) {
            if(patch_.ti2CoarseRaw[0]!=64||patch_.ti2CoarseRaw[1]!=64||patch_.ti2KeyfollowRaw[0]!=96||patch_.ti2KeyfollowRaw[1]!=96||
               std::abs(controls[bend]+mod.pitch+mod.glide)>1e-12||std::abs(controls[osc1Transpose])>1e-12||std::abs(controls[osc2Transpose])>1e-12||std::abs(controls[detune])>1e-12)return reject();
        } else if(std::abs(lane.dt1-reference)>1e-12||std::abs(lane.dt2-reference)>1e-12)return reject();
        const auto rawWidth=[](double width){return unsigned(std::clamp(std::llround((0.5-width)*16777216.0/66052.0),0LL,127LL));};
        const auto raw1=rawWidth(width1),raw2=rawWidth(width2);
        if(std::abs(width1-ti2::classicPulseDuty(raw1))>1e-12||
           std::abs(width2-ti2::classicPulseDuty(raw2))>1e-12)return reject();
        ti2::ClassicRawControls raw;
        raw.shape=shape;raw.midiNote=unsigned(note);raw.wave=patch_.classicWaveIds[0];
        raw.width1=raw1;raw.width2=raw2;raw.fmAmount=patch_.ti2WaveFmAmount;raw.phase=patch_.ti2OscInitPhase;raw.driftAmount=int32_t(ti2::filterFloor(lane.allocationPhase,4));
        raw.known48kProfile=true;raw.coupledSpectral=true;raw.initialize=true;
        raw.pendingSecond=classicSource.initialized;
        if(!classicSource.active&&!classicSource.reset(raw,ti2Oscillators_))return false;
        int32_t output=0;
        if(!classicSource.process(&output,1,raw,ti2Oscillators_))return reject();
        // Preserve real high-pitch attenuation. The existing audible classic
        // bus uses a unit sine adapter; FM consumes lastOutput directly above.
        value=double(output)/1572863.0;lane.osc1.advance24(lane.dt1);return true;
    }
    int32_t nativeFMSource(double phase,double increment,double width,double output,
                           const std::array<double,controlCount>& c,const Modulation* mod,ClassicComponents* classic=nullptr) const {
        const auto word=[](double v){return int32_t(std::clamp(std::llround(v*8388608.0),-8388608LL,8388607LL));};
        const auto wave=patch_.oscillator1;
        // Advanced oscillator graph buffers connect directly to the FM input.
        if(wave==Waveform::wavetable||(patch_.ti2HyperSaw[0]&&wave==Waveform::saw))return word(output);
        const double rawShape=std::clamp(c[classicShape1]+(mod?mod->classic[0]:0.0),0.0,1.0)*127;
        const auto shape=ti2::wavetableFMAmount(unsigned(std::llround(rawShape)));
        const auto gains=ti2::classicSourceGains(shape,0,0x7fffff,true);
        if(wave!=Waveform::classic)return ti2::filterWord(2*int64_t(word(output))*(wave==Waveform::saw?gains[1]:gains[0]));
        // Reuse only the caller's same-source/sample components. Keep the
        // FM consumer's signed24 rounding and gain arithmetic below intact.
        const auto component=[&](Waveform kind) {
            const unsigned bit=kind==Waveform::saw?2u:4u;
            if(classic&&(classic->ready&bit))return kind==Waveform::saw?classic->saw:classic->pulse;
            Oscillator wave;wave.reset(phase);
            const auto value=wave.process(kind,increment,width,patch_.ti2ClassicPulseWidth);
            if(classic){if(kind==Waveform::saw)classic->saw=value;else classic->pulse=value;classic->ready|=bit;}
            return value;
        };
        const auto sawWord=word(component(Waveform::saw));
        if(shape>=0x400000) {
            const auto pulseWord=word(component(Waveform::pulse));
            return ti2::filterWord(2*(int64_t(pulseWord)*gains[0]+int64_t(sawWord)*gains[1]));
        }
        const auto spectralSample=classic&&(classic->ready&1)?classic->spectral:classicSpectralAt(0,phase,increment,width,c,mod);
        if(classic){classic->spectral=spectralSample;classic->ready|=1;}
        const auto spectral=word(spectralSample);
        return ti2::filterWord(2*(int64_t(spectral)*gains[0]+int64_t(sawWord)*gains[1]));
    }
    int32_t originalWaveSample(unsigned identity,int32_t phase,const ti2::WaveControls& control) {
        const bool cold=waveWarmupFrames_[identity]<64;
        if(cold&&!waveReadThisFrame_[identity]) {
            waveReadThisFrame_[identity]=true;wavePending_[wavePendingCount_++]=identity;
        }
        // The opt-in profile reads firmware-resident identity zero immediately.
        // Streamed identities retain shared warm state; eviction is unproved.
        return cold&&patch_.ti2WaveBootstrap&&!(ti2ResidentWave_&&identity==0)?0:ti2::waveSampleBounded(ti2Waves_.waves[identity],phase,control);
    }
    double grainSample(Oscillator& oscillator,ti2::WavetablePhase& phaseState,ti2::GrainVoice& grain,
                       double increment,std::size_t index,const std::array<double,controlCount>& controls,
                       const Modulation* mod,int32_t fmInput,int32_t preparedPitch=ti2::unpreparedOscillatorPitch) {
        if(!grain.active&&phaseState.cursor!=phaseState.blockFrames) {
            phaseState.phase=ti2::phaseWord(phaseState.accumulator);phaseState.cursor=phaseState.blockFrames;
        }
        const bool boundary=phaseState.cursor==phaseState.blockFrames;
        if(boundary) {
            const auto pitch=preparedPitch==ti2::unpreparedOscillatorPitch?ti2::oscillatorWorkingPitch(increment):preparedPitch;
            const auto frequency=ti2::oscillatorPitch(ti2Oscillators_,pitch,ti2Oscillators_.rateOffset);
            grain.controls=ti2::grainControls(ti2Oscillators_,patch_.ti2GrainMode[index],pitch,frequency,
                index < 2 ? rawModulated(patch_.ti2GrainShift[index], mod, 123 + unsigned(index)) : patch_.ti2GrainShift[index],
                index < 2 ? rawModulated(patch_.ti2GrainSpread[index], mod, 125 + unsigned(index)) : patch_.ti2GrainSpread[index]);
            for(unsigned j=0;j<(grain.controls.complex?2u:1u);++j)grain.scale[j].begin(grain.controls.ratio[j]);
            grain.half.begin();grain.active=true;
        }
        const auto identity=patch_.wavetableIds[index];const auto& table=ti2Waves_.waves[identity];
        if(boundary||grain.identity!=identity) {
            grain.identity=identity;
            const auto position=int32_t(std::llround(std::clamp(controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),0.0,1.0)*8388604.0));
            const auto sharpness=ti2::waveIndexSharpness(ti2Waves_,waveSharpness(index,mod));
            for(unsigned j=0;j<(grain.controls.complex?2u:1u);++j)grain.lookup[j]=ti2::waveControls(table,grain.controls.increment[j],position,sharpness);
        }
        const auto amount=ti2::wavetableFMAmount(waveFmAmount(index,mod));
        const auto phase=phaseState.sample(fmInput,grain.controls.baseIncrement,amount,patch_.ti2WaveFmMode+1,
            ti2::wavetableInitialPhase(patch_.ti2OscInitPhase,index),oscillatorRandom_);
        if(boundary&&grain.controls.complex) {
            const auto detune=ti2::wavePWMDetuneControl(ti2Oscillators_,patch_.ti2GrainDetune[index]);
            for(unsigned j=0;j<2;++j)grain.shift[j].begin(grain.drift[j].advance(ti2Oscillators_,j?-detune:detune,grain.controls.increment[j],oscillatorRandom_));
        }
        auto firstPhase=grain.scale[0].sample(phase);
        if(grain.controls.complex)firstPhase=grain.shift[0].sample(firstPhase);
        const auto first=originalWaveSample(identity,firstPhase,grain.lookup[0]);
        int32_t second=0x1f03; // Literal fill descriptor at P:$5AF00, not its dereference.
        if(grain.controls.complex) {
            const auto half=grain.half.sample(phase,grain.controls.baseIncrement,0x7fffff,amount);
            const auto secondPhase=grain.shift[1].sample(grain.scale[1].sample(half));
            second=originalWaveSample(identity,secondPhase,grain.lookup[1]);
        }
        oscillator.reset(double(uint32_t(phase)&0xffffffu)/16777216.0);
        return ti2::grainMix(ti2Oscillators_,phase,first,second)/8388608.0;
    }
    using HyperSawLaneCoefficients = std::array<ti2::HyperSawVoice::Coefficients,3>;
    template<bool PortableClassic24=false>
    double oscillatorSample(Oscillator& oscillator, ti2::HyperSawVoice& hyper, HyperSawLaneCoefficients* hyperCache, ti2::WavetablePhase& phaseState, ti2::WavetablePWM& pwm, ti2::GrainVoice& grain, ti2::WaveControls& waveControl, unsigned& waveControlId, DecodedWaveLookup& decodedWave, Waveform wave, double increment, double width, std::size_t index,
                            const std::array<double, controlCount>& controls, const Modulation* mod = nullptr,int32_t fmInput=0,int32_t preparedPitch=ti2::unpreparedOscillatorPitch,bool fractionalClassic=false,ClassicComponents* classic=nullptr) {
        if(nativeWavePhase(index,wave)&&patch_.ti2GrainMode[index])return grainSample(oscillator,phaseState,grain,increment,index,controls,mod,fmInput,preparedPitch);
        grain.active=false;
        if(nativeWavePhase(index,wave)) {
            const auto& table=ti2Waves_.waves[patch_.wavetableIds[index]];
            auto incrementWord=phaseState.blockIncrement;
            if(phaseState.cursor==phaseState.blockFrames) {
                auto pitch=preparedPitch==ti2::unpreparedOscillatorPitch?ti2::oscillatorWorkingPitch(increment):preparedPitch;
                if(patch_.ti2WavePWM[index])pitch=ti2::wavePWMPitch(pitch,ti2::wavePWMDetuneControl(ti2Oscillators_,patch_.ti2WavePWMDetune[index]));
                incrementWord=ti2::oscillatorPitch(ti2Oscillators_,pitch,ti2Oscillators_.rateOffset);
            }
            if(phaseState.cursor==phaseState.blockFrames||waveControlId!=patch_.wavetableIds[index]) {
                waveControlId=patch_.wavetableIds[index];
                const double position=std::clamp(controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),0.0,1.0);
                waveControl=ti2::waveControls(table,incrementWord,int32_t(std::llround(position*8388604.0)),
                    ti2::waveIndexSharpness(ti2Waves_,waveSharpness(index,mod)));
            }
            const bool pwmBoundary=phaseState.cursor==phaseState.blockFrames||!pwm.active;
            const auto amount=ti2::wavetableFMAmount(waveFmAmount(index,mod));
            const auto phase=phaseState.sample(fmInput,incrementWord,amount,patch_.ti2WaveFmMode+1,
                ti2::wavetableInitialPhase(patch_.ti2OscInitPhase,index),oscillatorRandom_);
            if(patch_.ti2WavePWM[index]) {
                if(pwmBoundary) {
                    const auto detune=ti2::wavePWMDetuneControl(ti2Oscillators_,patch_.ti2WavePWMDetune[index]);
                    const auto drift=pwm.drift.advance(ti2Oscillators_,detune,incrementWord,oscillatorRandom_);
                    pwm.shift.begin(ti2::wavePWMWidth(int32_t(waveWidth(index,mod))*66052,drift));pwm.active=true;
                }
            } else pwm.active=false;
            oscillator.reset(double(uint32_t(phase)&0xffffffu)/16777216.0);
            const auto first=originalWaveSample(patch_.wavetableIds[index],phase,waveControl);
            return (patch_.ti2WavePWM[index]?ti2::wavePWMMix(first,originalWaveSample(patch_.wavetableIds[index],pwm.shift.sample(phase),waveControl)):first)/8388608.0;
        }
        if(ti2OscillatorsLoaded_ && patch_.ti2HyperSaw[index] && wave==Waveform::saw) {
            oscillator.advance(increment);
            const auto density = index < 2 ? rawModulated(patch_.hyperDensity[index],mod,index ? 11 : 6) :
                patch_.hyperDensity[index];
            return hyper.process(ti2Oscillators_,increment,density,patch_.hyperSpread[index],
                index==0?unsigned(std::clamp(std::llround((controls[subLevel]+(mod?mod->ti(21):0.))*127),0LL,127LL)):0,
                patch_.hyperSync[index],oscillatorRandom_,preparedPitch,hyperCache?&(*hyperCache)[index]:nullptr);
        }
        if(wave==Waveform::sine&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic) {
            const auto sample=oscillatorAt(wave,oscillator.phase(),increment,width,index,controls,mod);
            if(fractionalClassic)oscillator.advance(increment);else oscillator.advance24(increment);
            return sample;
        }
        if (wave != Waveform::wavetable && wave != Waveform::classic) return oscillator.process(wave, increment, width,patch_.ti2ClassicPulseWidth);
        if constexpr(PortableClassic24) {
            if(wave==Waveform::classic &&
               controls[classicShape1+index]==0.0 && controls[classicPosition1+index]==0.0 &&
               oscillator.phase()>0.0 && oscillator.phase()<1.0 &&
               (!mod || (mod->classic[index]==0.0 && (index==2 || mod->ti(index?13:8)==0.0)))) {
                // The fallback spectral endpoint is the ordinary sine. Its
                // sample and phase advance are already combined in Oscillator.
                const auto value=oscillator.process(Waveform::sine,increment,width);
                if(classic){classic->spectral=value;classic->ready|=1;}
                return value;
            }
        }
        if(wave==Waveform::wavetable && ti2WavesLoaded_ && ti2Waves_.has(patch_.wavetableIds[index])) {
            oscillator.advance24(increment);
            return oscillatorAt(wave,oscillator.phase(),increment,width,index,controls,mod,&decodedWave);
        }
        const double sample = oscillatorAt(wave, oscillator.phase(), increment, width, index, controls, mod,nullptr,classic);
        if(wave==Waveform::classic&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic&&!fractionalClassic)oscillator.advance24(increment);
        else oscillator.advance(increment);
        return sample;
    }
    void release(Voice& voice) {
        voice.envelope.stop(voice.tiAmpPrepared ? voice.tiAmp.release : patch_.amplitude.release, sampleRate_);
        voice.filterEnvelope.stop(voice.tiFilterEnvPrepared ? voice.tiFilterEnv.release : patch_.filterEnvelope.release, sampleRate_);
        for (std::size_t i = 0; i < 2; ++i) voice.modEnvelopes[i].stop(patch_.modulationEnvelopes[i].release, sampleRate_);
    }
    void refreshModulation() {
        // These destinations are consumed only by updateVoice. Pitch must
        // remain audio-rate: the coupled Classic guard reads it every sample.
        // A stable partition preserves every destination's addition order.
        const auto controlOnly = [](ModDestination destination) {
            return destination == ModDestination::cutoff1 || destination == ModDestination::cutoff2 || destination == ModDestination::pan;
        };
        const auto appendRoutes = [&](bool onControlTick) {
            const auto add = [&](ModSource source, ModDestination destination, double amount) {
                if (source != ModSource::none && destination != ModDestination::none &&
                    amount != 0.0 && controlOnly(destination) == onControlTick)
                    modulationRoutes_[modulationCount_++] = {source,destination,amount};
            };
            for (const auto& slot : patch_.modulation) add(slot.source,slot.destination,slot.amount);
            for (bool extension : {false,true}) {
                for (std::size_t slot=0;slot<patch_.modulationMatrix.size();++slot) {
                    const auto& group=patch_.modulationMatrix[slot];
                    const auto split=tiMatrixOriginalTargetCounts[slot];
                    const auto begin=extension?split:0;
                    const auto end=extension?group.targets.size():split;
                    for (auto i=begin;i<end;++i) add(group.source,group.targets[i].destination,group.targets[i].amount);
                }
            }
        };
        modulationCount_ = 0;
        appendRoutes(false);
        modulationAudioCount_ = modulationCount_;
        appendRoutes(true);
        // Prepare type-safe scalar/array destinations once; preserve route order.
        for(std::size_t route=0;route<modulationCount_;++route) {
            auto& destination=modulationDestinations_[route];destination={};
            switch(modulationRoutes_[route].destination) {
            case ModDestination::pitch:destination.scalar=&Modulation::pitch;break;
            case ModDestination::cutoff1:destination.scalar=&Modulation::cutoff1;break;
            case ModDestination::cutoff2:destination.scalar=&Modulation::cutoff2;break;
            case ModDestination::pulseWidth:destination.scalar=&Modulation::pulseWidth;break;
            case ModDestination::oscillatorMix:destination.scalar=&Modulation::oscillatorMix;break;
            case ModDestination::amplitude:destination.scalar=&Modulation::amplitude;break;
            case ModDestination::pan:destination.scalar=&Modulation::pan;break;
            case ModDestination::wavetablePosition1:destination.vector=&Modulation::wavetable;destination.index=0;break;
            case ModDestination::wavetablePosition2:destination.vector=&Modulation::wavetable;destination.index=1;break;
            case ModDestination::wavetablePosition3:destination.vector=&Modulation::wavetable;destination.index=2;break;
            case ModDestination::classicShape1:destination.vector=&Modulation::classic;destination.index=0;break;
            case ModDestination::classicShape2:destination.vector=&Modulation::classic;destination.index=1;break;
            case ModDestination::classicShape3:destination.vector=&Modulation::classic;destination.index=2;break;
            default:break;
            }
        }

        // Derive only value admission; all existing routes, clocks and RNG
        // advances remain unchanged, including control-only destinations.
        lfoOutputNeeded_.fill(false);
        for (std::size_t route=0; route<modulationCount_; ++route) {
            const auto source=modulationRoutes_[route].source;
            if (source==ModSource::lfo1) lfoOutputNeeded_[0]=true;
            if (source==ModSource::lfo2) lfoOutputNeeded_[1]=true;
        }
        refreshTIModulation();
    }

    void refreshTIModulation() {
        const auto& settings = patch_.tiModulation;
        if (tiEffectRoutes_) effects_.setTIMatrixModulation({});
        if (tiArpRoutes_) arpeggiator_.setTIMatrixModulation(0.,0.,0.);
        tiLfoNeeded_.fill(false);
        tiLfoRateModulated_.fill(false);
        tiMatrixRouteCount_ = 0;
        tiEffectRoutes_ = tiArpRoutes_ = tiAmpTargets_ = tiFilterEnvTargets_ = tiPortamento_ = tiNoiseColor_ = false;
        tiLegacyEffectModules_ = 0;
        tiPunch_ = tiFmDepths_ = false;
        tiRoutingActive_ = false;
        for (auto& voice : voices_) {
            if (voice.tiAmpPrepared) voice.envelope.updateTI2(ti2Amplitude_);
            if (voice.tiFilterEnvPrepared) voice.filterEnvelope.updateTI2(ti2FilterEnvelope_);
            voice.tiAmpPrepared = voice.tiFilterEnvPrepared = false;
            if (settings.enabled) { voice.tiOffsets.fill(0.); voice.tiDepthOffsets.fill(0.); }
        }
        if (!settings.enabled) return;
        tiNoiseColor_ = settings.noiseColor != 64;
        for (const auto id : settings.softDestinations) {
            tiLegacyEffectModules_ |= Effects::tiLegacyModuleForSoftDestination(id);
            tiPortamento_ |= id == 18;
            tiNoiseColor_ |= id == 83;
            tiPunch_ |= id == 81;
            tiFmDepths_ |= id == 39 || id == 65;
        }
        for (const auto& slot : settings.slots) {
            if (slot.source) for (const auto id : slot.destinations)
                tiLegacyEffectModules_ |= Effects::tiLegacyModuleForMatrixDestination(id);
        }
        for (unsigned i = 0; i < 2; ++i)
            tiLegacyEffectModules_ |= Effects::tiLegacyModuleForMatrixDestination(settings.lfos[i].destination);
        const auto destination = [&](unsigned id) {
            tiEffectRoutes_ |= Effects::supportsTIMatrixDestination(id, patch_.effects.expanded,tiLegacyEffectModules_);
            tiArpRoutes_ |= patch_.arpeggiator.mode != ArpMode::off && id >= 114 && id <= 116;
            tiPortamento_ |= id == 5;
            tiNoiseColor_ |= id == 91;
            tiPunch_ |= id == 89;
            tiFmDepths_ |= id == 16 || id == 18 || id == 53;
            tiFilterEnvTargets_ |= id >= 33 && id <= 37;
            tiAmpTargets_ |= id >= 38 && id <= 42;
            if (id >= 43 && id <= 49) tiLfoNeeded_[0] = true;
            if (id >= 50 && id <= 56) tiLfoNeeded_[1] = true;
            if (id == 57 || id == 58) tiLfoNeeded_[2] = true;
            if (id == 43 || id == 50 || id == 57) tiLfoRateModulated_[(id - 43) / 7] = true;
            if (id == 100 || id == 101) tiLfoNeeded_[id - 100] = true;
        };
        for (unsigned row = 0; row < settings.slots.size(); ++row) {
            const auto& slot = settings.slots[row];
            if (!slot.source) continue;
            for (unsigned leg = 0; leg < slot.destinations.size(); ++leg) {
                const auto id = slot.destinations[leg];
                if (!id) continue;
                // A zero base amount can receive a contribution from another
                // slot. Prepare the leg so those edits can bring it in.
                tiMatrixRoutes_[tiMatrixRouteCount_++] = 3 * row + leg;
                if (slot.source >= 21 && slot.source <= 23) tiLfoNeeded_[slot.source - 21] = true;
                if (slot.source >= 29 && slot.source <= 31) tiLfoNeeded_[slot.source - 29] = true;
                destination(id);
            }
        }
        for (unsigned i = 0; i < settings.lfos.size(); ++i) {
            const auto& lfo = settings.lfos[i];
            if (lfo.destination && i < 2) destination(lfo.destination);
            if (lfo.amount != 0 && (i == 2 || lfo.destination)) tiLfoNeeded_[i] = true;
        }
        for (unsigned i = 0; i < settings.lfo1Depths.size(); ++i) {
            tiLfoNeeded_[0] |= settings.lfo1Depths[i] != 0;
            tiLfoNeeded_[1] |= settings.lfo2Depths[i] != 0;
        }
        tiRoutingActive_ = tiMatrixRouteCount_ || tiPortamento_ || tiNoiseColor_ || tiPunch_ || tiFmDepths_ ||
            std::any_of(tiLfoNeeded_.begin(), tiLfoNeeded_.end(), [](bool active){return active;});
    }

    double sampleLfo(Lfo& oscillator, LfoWave wave, double rate) const {
        if (unsigned(wave) < 6 || !ti2OscillatorsLoaded_ || !ti2Oscillators_.hasClassic)
            return oscillator.process(wave, rate, sampleRate_);
        const auto value = ti2::classicSpectralSample(ti2Oscillators_, unsigned(wave) - 4,
            ti2::oscillatorPhaseWord(oscillator.phase()));
        oscillator.advance(rate, sampleRate_);
        return value / 8388608.0;
    }

    double tiLfoRate(unsigned index, const std::array<double,controlCount>& c) const {
        if (index < 2) return c[lfoRate1 + index];
        const auto& ti = patch_.tiModulation;
        return ti.lfo3Sync ? std::clamp(tempo_ / (60 * ti.lfo3Beats), .01, 40.) : ti.lfo3Rate;
    }
    LfoWave tiLfoWave(unsigned index) const {
        return index < 2 ? tiLfoWaveform(patch_.lfos[index].waveform,patch_.tiModulation.lfos[index].extraWave) :
            LfoWave(patch_.tiModulation.lfo3Wave);
    }

    std::array<double, 3> advanceLfos(const std::array<double,controlCount>& c) {
        std::array<double, 3> result{};
        if (tiRoutingActive_) {
            for (unsigned i = 0; i < lfos_.size(); ++i) {
                const auto rate = tiLfoRate(i, c);
                if ((i < lfoOutputNeeded_.size() && lfoOutputNeeded_[i]) ||
                    (tiLfoNeeded_[i] && patch_.tiModulation.lfos[i].mono))
                    result[i] = sampleLfo(lfos_[i], tiLfoWave(i), rate);
                else if (i < 2 || tiLfoNeeded_[i]) lfos_[i].advance(rate, sampleRate_);
            }
        } else for (unsigned i = 0; i < lfoOutputNeeded_.size(); ++i) {
            if (lfoOutputNeeded_[i]) result[i] = sampleLfo(lfos_[i], tiLfoWave(i), c[lfoRate1+i]);
            else lfos_[i].advance(c[lfoRate1+i], sampleRate_);
        }
        return result;
    }

    void prepareTILfoValues(Voice& voice, const std::array<double,3>& global,
                           const std::array<double,controlCount>& controls) {
        const auto& ti = patch_.tiModulation;
        constexpr std::array<unsigned,3> rateDestinations{{43,50,57}};
        for (unsigned i = 0; i < ti.lfos.size(); ++i) {
            if (!tiLfoNeeded_[i]) continue;
            const auto& setup = ti.lfos[i];
            const auto rateMod = voice.tiOffsets[rateDestinations[i]];
            const bool shared = setup.mono && !setup.envelope && !setup.trigger &&
                                !setup.keyFollow && !tiLfoRateModulated_[i];
            double value = global[i];
            if (!shared) {
                if (voice.lfoComplete[i] && setup.envelope) value = 0.;
                else {
                    auto rate = tiLfoRate(i, controls);
                    if (rateMod != 0. || setup.keyFollow) {
                        const auto shift = 4 * rateMod + (voice.note - 60.) * setup.keyFollow / (12 * 127.);
                        rate = std::clamp(rate * std::exp2(std::clamp(shift,-8.,8.)), .01, 40.);
                    }
                    value = sampleLfo(voice.tiLfo[i], tiLfoWave(i), rate);
                    if (setup.envelope && voice.tiLfo[i].wrapped()) voice.lfoComplete[i] = true;
                }
            }
            if (i < 2) {
                const auto contour = std::clamp(setup.contour / 64. + voice.tiOffsets[i ? 51 : 44], -1., 1.);
                value += contour * (1. - std::abs(value)) * value;
            }
            if (setup.fade) {
                // Use an incremental fade so held notes follow a changed rate.
                voice.lfoAge[i] += 1. / sampleRate_;
                value *= std::min(1., voice.lfoAge[i] / (4. * setup.fade / 127.));
            }
            voice.lfoOutput[i] = value;
        }
    }

    double tiSource(unsigned id, const Voice& voice, double amp, double filterEnv,
                    const std::array<double,2>& env, const std::array<double,controlCount>& c) const {
        if (id == 3) return c[wheel];
        if (id >= 4 && id <= 18) return tiControllers_[id - 3];
        if (id >= 21 && id <= 23) return voice.lfoOutput[id - 21];
        if (id >= 29 && id <= 31) return (1 + voice.lfoOutput[id - 29]) * .5;
        switch (id) {
        case 1: return c[bendWheel];
        case 2: return c[pressure];
        case 19: return amp;
        case 20: return filterEnv;
        case 24: return voice.velocity;
        case 25: return voice.releaseVelocity;
        case 26: return std::clamp((voice.note - 60.) / 60., -1., 1.);
        case 27: return voice.tiRandom;
        case 28: return arpeggiator_.matrixValue();
        case 32: return .01;
        case 33: return .1;
        case 38: return env[0];
        case 39: return env[1];
        default: return 0.;
        }
    }

    void evaluateTIMatrix(Voice& voice, double amp, double filterEnv,
                          const std::array<double,2>& env, const std::array<double,controlCount>& c) const {
        const auto& setup = patch_.tiModulation;
        std::array<double, 128> offsets{};
        std::array<double, 18> amountOffsets{};
        std::array<double, 6> sources{};
        unsigned previousRow = setup.slots.size();
        // Prepare depth modulation before applying the ordinary destinations.
        // Depth-to-depth feedback observes the previous control tick.
        for (unsigned i = 0; i < tiMatrixRouteCount_; ++i) {
            const auto address = tiMatrixRoutes_[i];
            const unsigned row = address / 3, leg = address % 3;
            const auto& slot = setup.slots[row];
            if (row != previousRow) {
                sources[row] = tiSource(slot.source, voice, amp, filterEnv, env, c);
                previousRow = row;
            }
            const auto destination = slot.destinations[leg];
            const auto depthLeg = tiMatrixDepthLeg(destination);
            if (depthLeg >= 0) {
                const double depth = std::clamp(slot.amounts[leg]/64. + voice.tiDepthOffsets[address], -1., 1.);
                amountOffsets[depthLeg] += sources[row] * depth;
            }
        }
        for (unsigned i = 0; i < 2; ++i) {
            const auto& lfo = setup.lfos[i];
            const auto depthLeg = tiMatrixDepthLeg(lfo.destination);
            if (depthLeg >= 0) amountOffsets[depthLeg] += voice.lfoOutput[i] *
                std::clamp(lfo.amount/64. + voice.tiOffsets[100+i], -1., 1.);
        }
        for (unsigned i = 0; i < tiMatrixRouteCount_; ++i) {
            const auto address = tiMatrixRoutes_[i];
            const unsigned row = address / 3, leg = address % 3;
            const auto& slot = setup.slots[row];
            const auto destination = slot.destinations[leg];
            const auto depth = std::clamp(slot.amounts[leg]/64. + amountOffsets[address], -1., 1.);
            offsets[destination] += sources[row] * depth;
        }

        const auto l1 = voice.lfoOutput[0];
        const auto l2 = voice.lfoOutput[1];
        const auto l3 = voice.lfoOutput[2];
        const auto depth = [&](unsigned i, unsigned n, unsigned id) {
            const auto& values = i ? setup.lfo2Depths : setup.lfo1Depths;
            return std::clamp(values[n]/64. + offsets[id], -1., 1.);
        };
        offsets[9] += l1 * depth(0,0,45); offsets[14] += l1 * depth(0,1,46);
        const auto width = l1 * depth(0,2,47);
        offsets[7] += width; offsets[12] += width;
        const auto resonance = l1 * depth(0,3,48);
        offsets[26] += resonance; offsets[27] += resonance;
        voice.tiFilterGain = l1 * depth(0,4,49);
        const auto shape = l2 * depth(1,0,52);
        offsets[6] += shape; offsets[11] += shape;
        offsets[16] += l2 * depth(1,1,53);
        offsets[24] += l2 * depth(1,2,54); offsets[25] += l2 * depth(1,3,55);
        offsets[3] += l2 * depth(1,4,56);
        for (unsigned i = 0; i < 2; ++i) {
            if (setup.lfos[i].destination && tiMatrixDepthLeg(setup.lfos[i].destination) < 0)
                offsets[setup.lfos[i].destination] +=
                voice.lfoOutput[i] * std::clamp(setup.lfos[i].amount/64. + offsets[100+i], -1., 1.);
        }
        const auto fixed = l3 * std::clamp(setup.lfos[2].amount/127. + offsets[58], 0., 1.);
        const auto lfo3Target = setup.lfos[2].destination;
        if (lfo3Target < 2) offsets[9] += fixed;
        if (lfo3Target == 1 || lfo3Target == 2) offsets[14] += fixed;
        if (lfo3Target == 3 || lfo3Target == 4) offsets[7] += fixed;
        if (lfo3Target == 4 || lfo3Target == 5) offsets[12] += fixed;
        voice.tiSyncPhase = lfo3Target == 6 ? fixed : 0.;
        if (tiNoiseColor_) {
            const auto color = std::clamp((int(setup.noiseColor) - 64)/64. + offsets[91], -1., 1.);
            if (voice.tiNoiseMix != color || voice.tiNoisePole == 0.) {
                // White at center, with a progressive low or high emphasis
                // on either side. Use the same original RNG word in all cases.
                const double cutoff = color < 0. ? 6000*std::exp2(7*color) : 300*std::exp2(4*color);
                voice.tiNoisePole = 1 - std::exp(-2*pi*std::min(cutoff,sampleRate_*.45)/sampleRate_);
                voice.tiNoiseMix = color;
            }
        }
        voice.tiOffsets = offsets;
        voice.tiDepthOffsets = amountOffsets;
    }

    void advanceTIPortamento(Voice& voice) const {
        if (voice.tiGlide == 0.) return;
        const double raw = std::clamp(patch_.tiModulation.portamento +
            (patch_.tiModulation.enabled ? 127 * voice.tiOffsets[5] : 0.),0.,127.);
        if (raw == 0. || std::abs(voice.tiGlide) < 1e-5) { voice.tiGlide = 0.; return; }
        voice.tiGlide = dsp_lab::runtime::smooth(voice.tiGlide,0.,portamentoCoefficient(raw,sampleRate_,16));
    }

    double classicFmValue(double phase, double oscillator, double noise) const {
        switch (patch_.tiModulation.classicFmSource) {
        case 0: return (1 + Oscillator::raw(Waveform::triangle,phase,.5))*.5;
        case 1: return Oscillator::raw(Waveform::triangle,phase,.5);
        case 2: return oscillator;
        case 3: return noise;
        default: return 0.;
        }
    }

    double punchGain(Voice& voice, const Modulation& mod) const {
        const auto length = unsigned(.008*sampleRate_);
        if (voice.punchFrames >= length) return 1.;
        const auto age = voice.punchFrames++;
        if (!tiPunch_) return 1.;
        const auto attack = voice.tiAmpPrepared ? voice.tiAmp.attack : patch_.amplitude.attack;
        const auto shortAttack = std::clamp(1. - attack/.024, 0., 1.);
        const auto decay = 1. - double(age) / length;
        const auto depth = std::clamp(patch_.tiModulation.punch/127. + mod.ti(89), 0., 1.);
        return 1. + depth*shortAttack*decay*decay;
    }

    double oscillatorNoise(Lane& lane, const Voice& voice) const {
        const double white = lane.noise.next();
        if (!tiNoiseColor_) return white;
        lane.noiseLow = dsp_lab::runtime::smooth(lane.noiseLow,white,voice.tiNoisePole);
        return voice.tiNoiseMix < 0. ? white + (-voice.tiNoiseMix) * (lane.noiseLow-white) :
            white - voice.tiNoiseMix * lane.noiseLow;
    }

    void prepareTIModulatedEnvelope(Voice& voice, bool amplitude) {
        const unsigned base = amplitude ? 38 : 33;
        const auto& offsets = voice.tiOffsets;
        auto& envelope = amplitude ? voice.envelope : voice.filterEnvelope;
        auto& prepared = amplitude ? voice.tiAmpPrepared : voice.tiFilterEnvPrepared;
        const bool recovered = ti2TablesLoaded_ && (amplitude ? patch_.ti2Amplitude : patch_.ti2FilterEnvelope);
        // A routed controller can sit at zero indefinitely. Use the patch's
        // prepared TI2 coefficients and restore them once when modulation ends.
        if (recovered && std::all_of(offsets.begin()+base, offsets.begin()+base+5,
                                     [](double offset) { return offset == 0.; })) {
            if (prepared) envelope.updateTI2(amplitude ? ti2Amplitude_ : ti2FilterEnvelope_);
            prepared = false;
            return;
        }
        auto adjusted = amplitude ? patch_.amplitude : patch_.filterEnvelope;
        if (recovered) {
            auto raw = amplitude ? patch_.ti2AmplitudeControls : patch_.ti2FilterEnvelopeControls;
            if (!amplitude) raw[3] = patch_.filterEnvelopeSlope;
            for (unsigned i = 0; i < raw.size(); ++i)
                raw[i] = std::uint8_t(std::clamp(std::lround(raw[i] + 64*offsets[base+i]), 0L, 127L));
            const auto scale = sampleRate_ == 44100 ? 0x4406f7 : 0x3e8000;
            envelope.updateTI2(amplitude ? ti2::envelopeParameters(ti2Tables_, raw, scale) :
                ti2::filterEnvelopeParameters(ti2Tables_, raw, scale));
        } else {
            const auto time = [](double seconds, double offset) {
                return std::clamp((seconds + .001) * std::exp2(std::clamp(8*offset,-8.,8.)) - .001, 0., 30.);
            };
            adjusted.attack = time(adjusted.attack, offsets[base]);
            adjusted.decay = time(adjusted.decay, offsets[base+1]);
            adjusted.sustain = std::clamp(adjusted.sustain + offsets[base+2], 0., 1.);
            adjusted.release = time(adjusted.release, offsets[base+4]);
        }
        auto& settings = amplitude ? voice.tiAmp : voice.tiFilterEnv;
        settings = adjusted;
        (amplitude ? voice.tiAmpRates : voice.tiFilterEnvRates) = prepareEnvelopeRates(settings, sampleRate_);
        prepared = true;
    }
    double cutoffMaximum(unsigned which) const {
        return ti2FiltersLoaded_?filterCutoffMaximum(patch_,sampleRate_,which):sampleRate_*.45;
    }
    void setTargets(bool immediate) {
        controlsSettled_=false;
        // The TI section coefficient saturates at raw64; higher raw values
        // remain available independently as filter drive. Keep the raw Patch
        // carrier intact for state, live edits and the analog filter setter.
        const double sectionGain=patch_.ti2OscillatorMix && ti2OscillatorsLoaded_ &&
            ti2Oscillators_.hasMix && ti2TablesLoaded_ ?
            ti2::oscillatorSectionGain(ti2Tables_,unsigned(std::llround(patch_.oscillatorSectionGain*64))) :
            patch_.oscillatorSectionGain;
        const auto rate = [this](std::size_t index) {
            const auto& lfo = patch_.lfos[index];
            return lfo.tempoSync ? std::clamp(tempo_ / (60.0 * lfo.beatsPerCycle), 0.01, 40.0) : lfo.rateHz;
        };
        const std::array<double, bend> values{{patch_.oscillatorMix, patch_.detuneCents, patch_.pulseWidth,
            patch_.pulseWidth2,
            patch_.subLevel, patch_.noiseLevel, std::min(patch_.cutoffHz,cutoffMaximum(0)), patch_.filterCutoffLink?std::clamp(std::min(patch_.cutoffHz,cutoffMaximum(1))*std::exp2(patch_.filter2OffsetSemitones/12),20.,cutoffMaximum(1)):std::min(patch_.cutoff2Hz,cutoffMaximum(1)), patch_.resonanceQ,
            patch_.resonance2Q, patch_.gain, patch_.filterEnvelopeOctaves, patch_.keyTracking,
            patch_.velocityToCutoff, patch_.filterBalance, patch_.pan, rate(0), rate(1), patch_.oscillator3Level,
            patch_.oscillator1Semitones, patch_.oscillator2Semitones, patch_.oscillator3Semitones,
            patch_.oscillator3DetuneCents, patch_.ringModLevel, patch_.oscillator12Level, patch_.fmAmount, patch_.unisonDetuneCents, patch_.unisonStereoSpread,
            patch_.wavetablePositions[0], patch_.wavetablePositions[1], patch_.wavetablePositions[2],
            patch_.classicShapes[0], patch_.classicShapes[1], patch_.classicShapes[2],sectionGain,patch_.filter1EnvelopeOctaves,patch_.filter2EnvelopeOctaves,patch_.filter1KeyTracking,patch_.filter2KeyTracking,patch_.filter1VelocityEnvelope,patch_.filter2VelocityEnvelope,patch_.filter1VelocityResonance,patch_.filter2VelocityResonance,
            ti2SectionGain_?ti2::oscillatorSectionGain(ti2Tables_,unsigned(std::llround(patch_.oscillatorSectionGain*64))):patch_.oscillatorSectionGain,patch_.filterBalance==0.0?1.0:0.0,
            patch_.classicWaveIds[0]+patch_.classicWaveBlends[0],patch_.classicWaveIds[1]+patch_.classicWaveBlends[1],patch_.classicWaveIds[2]+patch_.classicWaveBlends[2],patch_.classicKeyFollow[0],patch_.classicKeyFollow[1]}};
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (immediate) controls_[i].reset(values[i]); else controls_[i].target(values[i]);
        }
        effects_.setTILegacyModules(tiLegacyEffectModules_);
        effects_.setSettings(patch_.effects, tempo_, immediate, patch_.tiModulation.enabled);
    }
    Modulation modulation(const Voice& voice, const std::array<double, 3>& lfo,
        const std::array<double, 2>& env, double amp, double filterEnv, double wheelValue, double pressureValue, bool updateControls = true) const {
        Modulation result;
        result.glide = voice.tiGlide;
        const auto count = updateControls ? modulationCount_ : modulationAudioCount_;
        for (std::size_t route = 0; route < count; ++route) {
            const auto& slot = modulationRoutes_[route];
            double source = 0.0;
            switch (slot.source) {
            case ModSource::lfo1: source = lfo[0]; break;
            case ModSource::lfo2: source = lfo[1]; break;
            case ModSource::filterEnvelope: source = filterEnv; break;
            case ModSource::envelope1: source = env[0]; break;
            case ModSource::envelope2: source = env[1]; break;
            case ModSource::arpeggiator: source = arpeggiator_.matrixValue(); break;
            case ModSource::amplitudeEnvelope: source = amp; break;
            case ModSource::velocity: source = voice.velocity; break;
            case ModSource::key: source = std::clamp((voice.note - 60.0) / 60.0, -1.0, 1.0); break;
            case ModSource::modWheel: source = wheelValue; break;
            case ModSource::aftertouch: source = pressureValue; break;
            default: break;
            }
            const double value = source * slot.amount;
            const auto& destination=modulationDestinations_[route];
            if(destination.scalar)result.*destination.scalar += value;
            else if(destination.vector)(result.*destination.vector)[destination.index] += value;
        }
        if (tiRoutingActive_) {
            result.tiOffsets = &voice.tiOffsets;
            result.syncPhase = voice.tiSyncPhase * .5;
            result.filterGain = voice.tiFilterGain;
            result.fm = result.ti(16) + filterEnv*result.ti(18);
            if (tiFmDepths_) {
                const auto& ti = patch_.tiModulation;
                result.fm += filterEnv*ti.filterFmDepth/64. + voice.velocity*ti.velocityFmDepth/64.;
                if (patch_.oscillator2 != Waveform::wavetable && !patch_.ti2HyperSaw[1] && ti.classicFmSource < 4)
                    result.classicFm = std::clamp(ti.classicFmAmount/127. + result.fm, 0., 1.);
            }
            result.pitch += 48 * result.ti(4);
            result.amplitude += result.ti(1);
            result.pan += result.ti(3);
            result.oscillatorMix += result.ti(20);
            result.cutoff1 += 8 * result.ti(24);
            result.cutoff2 += 8 * result.ti(25);
            if (patch_.oscillator1 == Waveform::wavetable)
                result.wavetable[0] += result.ti(6) + result.ti(73);
            else result.classic[0] += result.ti(6);
            if (patch_.oscillator2 == Waveform::wavetable)
                result.wavetable[1] += result.ti(11) + result.ti(74);
            else result.classic[1] += result.ti(11);
        }
        return result;
    }
    // Engine-owned physical designs plus last-filter indices; never Voice/Lane histories.
    struct FilterDesignKey {
        double hz=0,q=0,rate=0;
        FilterMode mode=FilterMode::bypass;
        unsigned drive=0;
        bool serial6=false,recovered=false;
        std::uint64_t generation=0;
        bool sameDesignContext(const FilterDesignKey& other) const noexcept {
            return rate==other.rate && mode==other.mode && drive==other.drive && serial6==other.serial6 &&
                recovered==other.recovered && generation==other.generation;
        }
        bool equals(const FilterDesignKey& other) const noexcept {
            return hz==other.hz && q==other.q && sameDesignContext(other);
        }
    };
    struct FilterDesignEntry {
        FilterDesignKey key{};
        Filter model{};
        TI2FilterCoordinates coordinates{};
        std::uint64_t version=0;
        bool ready=false;
    };
    // Engine-owned copy stamps; neither coefficients nor histories live here.
    struct FilterCopyStamp {
        std::array<std::uint64_t,2> versions{};
        std::array<std::uint8_t,2> indices{{2*voiceCount,2*voiceCount}};
        std::size_t count=0;
    };
    std::array<FilterCopyStamp,voiceCount> filterCopyStamps_{};
    std::array<FilterDesignEntry,2*voiceCount> filterDesignCache_{};
    std::array<std::uint8_t,2> filterDesignLastIndices_{{2*voiceCount,2*voiceCount}};
    // The final exponent is the complete key for this pure ratio. Keep each
    // voice/filter's last value so interleaved keytracked notes cannot evict it.
    std::array<std::array<std::uint64_t,2>,voiceCount> filterExponentKeys_{};
    std::array<std::array<double,2>,voiceCount> filterExponentRatios_{};
    std::array<std::array<bool,2>,voiceCount> filterExponentReady_{};
    std::uint64_t filterTableGeneration_=0;
    void invalidateFilterDesignCache() noexcept {
        for(auto& stamp:filterCopyStamps_)stamp={};
        for(auto& entry:filterDesignCache_)entry.ready=false;
        filterDesignLastIndices_.fill(2*voiceCount);
        for(auto& ready:filterExponentReady_)ready.fill(false);
    }
    double filterCutoffRatio(std::size_t voice,unsigned filter,double exponent) {
        // Retain the original libm behavior for nonfinite input.
        if(!std::isfinite(exponent))return std::exp2(exponent);
        std::uint64_t key;
        static_assert(sizeof(key)==sizeof(exponent),"filter exponent key size");
        std::memcpy(&key,&exponent,sizeof(key));
        if(!filterExponentReady_[voice][filter] || filterExponentKeys_[voice][filter]!=key) {
            filterExponentRatios_[voice][filter]=std::exp2(exponent);
            filterExponentKeys_[voice][filter]=key;
            filterExponentReady_[voice][filter]=true;
        }
        return filterExponentRatios_[voice][filter];
    }
    const FilterDesignEntry& filterDesign(std::size_t slot,double hz,double q,FilterMode mode,bool serial6) {
        const FilterDesignKey key{hz,q,sampleRate_,mode,patch_.analogDriveRaw,serial6,
            ti2FiltersLoaded_ && recoveredTI2Filter(patch_,unsigned(slot%2)),filterTableGeneration_};
        const auto filterSlot=slot%2;
        const auto lastIndex=filterDesignLastIndices_[filterSlot];
        if(lastIndex<filterDesignCache_.size()) {
            const auto& last=filterDesignCache_[lastIndex];
            if(last.ready && last.key.equals(key)) return last;
        }
        auto& entry=filterDesignCache_[slot];
        if(!entry.ready || !entry.key.equals(key)) {
            bool redesigned=true;
            if(analogFilterMode(mode)||key.recovered) {
                const auto coordinates=ti2FilterCoordinates(hz,q,sampleRate_);
                // A changed Hz/Q can still resolve to the same recovered
                // coordinates. Keep the version used by lane copy stamps.
                redesigned=!entry.ready || !entry.key.sameDesignContext(key) ||
                    coordinates.cutoff!=entry.coordinates.cutoff ||
                    coordinates.resonance!=entry.coordinates.resonance;
                if(redesigned) {
                    configureTI2FilterModelAtCoordinates(entry.model,ti2FilterTables_,coordinates,mode,serial6,patch_.analogDriveRaw);
                    entry.coordinates=coordinates;
                }
            } else entry.model.configure(hz,q,sampleRate_,serial6);
            // Identity includes the physical entry and its version. An
            // overwrite changes the version even if a prior voice used it.
            if(redesigned && ++entry.version==0) {
                entry.version=1;
                for(auto& stamp:filterCopyStamps_)stamp={};
            }
            entry.key=key;entry.ready=true;
        }
        filterDesignLastIndices_[filterSlot]=static_cast<std::uint8_t>(slot);
        return entry;
    }
    void updateVoice(Voice& voice, const std::array<double, controlCount>& c, const Modulation& mod, double filterEnv,
                     UnisonDetune& detuneRatios) {
        const double base = voice.frequency * sourcePitchRatio(3,(c[bend] + (std::clamp(mod.pitch, -48.0, 48.0) + mod.glide)) / 12.0) / sampleRate_;
        const double common = c[envAmount] * filterEnv + c[keyTrack] * (voice.note + mod.glide - 60.0) / 12.0 +
            c[velocityCutoff] * voice.velocity;
        const double key=(voice.note+mod.glide-double(patch_.filterKeytrackBase))/12;
        const double env1=std::clamp(c[filterEnv1]+8*mod.ti(28),0.,8.)*(patch_.filter1EnvelopePositive?1:-1)*std::clamp(1+c[filterVelEnv1]*(voice.velocity-1),0.,2.);
        const double env2=std::clamp(c[filterEnv2]+8*mod.ti(29),0.,8.)*(patch_.filter2EnvelopePositive?1:-1)*std::clamp(1+c[filterVelEnv2]*(voice.velocity-1),0.,2.);
        const double q1=std::clamp(c[Engine::q1]+9.5*c[filterVelQ1]*voice.velocity+9.5*mod.ti(26),.5,10.);
        const double q2=std::clamp(c[Engine::q2]+9.5*c[filterVelQ2]*voice.velocity+9.5*mod.ti(27),.5,10.);
        const auto voiceIndex=std::size_t(&voice-voices_.data());
        const double hz1 = std::clamp(c[cutoff1] * filterCutoffRatio(voiceIndex,0,std::clamp(common + env1*filterEnv+c[filterKey1]*key + mod.cutoff1, -16.0, 16.0)), 20.0, cutoffMaximum(0));
        const double hz2 = std::clamp(c[cutoff2] * filterCutoffRatio(voiceIndex,1,std::clamp(common + env2*filterEnv+c[filterKey2]*key + mod.cutoff2, -16.0, 16.0)), 20.0, cutoffMaximum(1));
        const auto count = static_cast<std::size_t>(patch_.unison);
        const auto lanePosition=[count](size_t index) {
            return count>1?2.0*index/static_cast<double>(count-1)-1.0:0.0;
        };
        // Pure ratios survive event-segment boundaries. The lane count and
        // cents are both keys; all voices share a matching preparation.
        const auto unisonCents = std::clamp(c[unisonDetune] + 100*mod.ti(59), 0., 100.);
        if(detuneRatios.count!=count || detuneRatios.cents!=unisonCents) {
            detuneRatios.count=count;
            detuneRatios.cents=unisonCents;
            for(size_t index=0;index<count;++index)
                detuneRatios.ratios[index]=std::exp2(lanePosition(index)*unisonCents/1200.0);
        }
        // Shared stereo needs two filter histories regardless of lane count.
        const auto filterCount = useSharedUnisonFilter(patch_) ? 2 : count;
        const auto cacheBase=voiceIndex*2;
        const std::array<const FilterDesignEntry*,2> filterTemplates{{
            &filterDesign(cacheBase,hz1,q1,patch_.filter1Mode,patch_.ti2Serial6 || patch_.filterRouting==FilterRouting::serial6),
            &filterDesign(cacheBase+1,hz2,q2,patch_.filter2Mode,false)}};
        auto& stamp=filterCopyStamps_[voiceIndex];
        const std::array<std::uint8_t,2> designIndices{{
            static_cast<std::uint8_t>(filterTemplates[0]-filterDesignCache_.data()),
            static_cast<std::uint8_t>(filterTemplates[1]-filterDesignCache_.data())}};
        const std::array<bool,2> copyTemplates{{
            stamp.count!=filterCount || stamp.indices[0]!=designIndices[0] || stamp.versions[0]!=filterTemplates[0]->version,
            stamp.count!=filterCount || stamp.indices[1]!=designIndices[1] || stamp.versions[1]!=filterTemplates[1]->version}};
        const std::array<bool,2> applyTemplates{{
            copyTemplates[0] || analogFilterMode(patch_.filter1Mode),
            copyTemplates[1] || analogFilterMode(patch_.filter2Mode)}};
        // Prepared sources overwrite these generic increments below. Keep the
        // relative correction here for fine/detune and resource fallthroughs.
        const auto sourceKeyfollow=[&](unsigned source) {
            if(!ti2ClassicKeyfollow_||!patch_.ti2PitchControls)return 0.0;
            return ti2::classicKeyfollowSemitones(patch_.ti2KeyfollowRaw[source],unsigned(voice.note));
        };
        const auto keyfollowGlide=[&](unsigned source) {
            return mod.glide * ti2::classicKeyfollowCorrection(patch_.ti2KeyfollowRaw[source]) / 524288.0;
        };
        const double glideFollow1=ti2ClassicKeyfollow_&&patch_.ti2PitchControls ? keyfollowGlide(0) : 0.;
        const double glideFollow2=ti2ClassicKeyfollow_&&patch_.ti2PitchControls ? keyfollowGlide(1) : 0.;
        // Source-local transpose/keyfollow factors are invariant across unison
        // lanes. Keep each original expression and multiply in the same order.
        const double sourcePitch1=sourcePitchRatio(0,(c[osc1Transpose]+sourceKeyfollow(0)+glideFollow1) / 12.0);
        const double sourcePitch2=sourcePitchRatio(1,(c[osc2Transpose]+sourceKeyfollow(1)+glideFollow2) / 12.0 + c[detune] / 1200.0);
        const double sourcePitch3=sourcePitchRatio(2,c[osc3Transpose] / 12.0 + c[osc3Detune] / 1200.0);
        std::array<double,3> pitchOffsets{}, pitchFactors{{1.,1.,1.}};
        if (mod.tiOffsets) for (unsigned source = 0; source < 3; ++source) {
            pitchOffsets[source] = std::clamp(mod.pitchFor(source, filterEnv), -48., 48.);
            if (pitchOffsets[source] != 0.) pitchFactors[source] = std::exp2(pitchOffsets[source] / 12.);
        }
        const auto follows=[&](unsigned source,Waveform wave) {
            if(!patch_.classicKeyFollowOverride[source] || (wave==Waveform::saw && patch_.ti2HyperSaw[source]))return false;
            return wave==Waveform::sine || wave==Waveform::saw || wave==Waveform::pulse ||
                wave==Waveform::triangle || wave==Waveform::classic;
        };
        const std::array<bool,2> followEnabled{{follows(0,patch_.oscillator1),follows(1,patch_.oscillator2)}};
        std::array<double,2> followFactor{{1,1}};
        for(unsigned source=0;source<2;++source)if(followEnabled[source]) {
            const double correction=(c[classicFollow1+source]-1)*(voice.note+mod.glide-60)-sourceKeyfollow(source)-
                (source ? glideFollow2 : glideFollow1);
            followFactor[source]=std::exp2(correction/12);
        }
        for (std::size_t index = 0; index < count; ++index) {
            auto& lane = voice.lanes[index];
            lane.source1CycleFraction=false;
            const double position=lanePosition(index);
            const double frequency=base*detuneRatios.ratios[index];
            lane.dt1 = frequency * sourcePitch1;
            lane.dt2 = frequency * sourcePitch2;
            lane.dt3 = frequency * sourcePitch3;
            lane.preparedPitch.fill(ti2::unpreparedOscillatorPitch);lane.rawPitchReady=false;
            const std::array<bool,2> preparedSources{{nativeWavePhase(0,patch_.oscillator1)||(patch_.ti2HyperSaw[0]&&patch_.oscillator1==Waveform::saw),(nativeWavePhase(1,patch_.oscillator2)||(patch_.ti2HyperSaw[1]&&patch_.oscillator2==Waveform::saw))&&patch_.ti2FineRaw==0&&std::abs(c[detune])<1e-12}};
            const bool fineMode=nativeWavePhase(1,patch_.oscillator2)||(patch_.ti2HyperSaw[1]&&patch_.oscillator2==Waveform::saw);
            const bool highFineMode=(patch_.ti2HyperSaw[1]&&patch_.oscillator2==Waveform::saw)||(nativeWavePhase(1,patch_.oscillator2)&&!patch_.ti2WavePWM[1]&&!patch_.ti2GrainMode[1]);
            const bool fineCandidate=((ti2HighFinePitch_&&highFineMode)||(ti2FineBase_&&fineMode))&&ti2ClassicKeyfollow_&&sampleRate_==48000&&count==1&&!patch_.ti2ClassicCoupled&&!patch_.oscillatorSync&&patch_.fmMode==FmMode::off&&c[fmDepth]==0;
            if(patch_.ti2PitchControls&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasRawPitch&&(preparedSources[0]||preparedSources[1]||fineCandidate)) {
                ti2::RawPitchInputs input;input.note=unsigned(voice.note);input.allocationWord=lane.allocationPhase;input.transposeWord=ti2::rawTransposeWord(patch_.ti2TransposeRaw);input.unisonIndex=ti2::rawUnisonIndex(unsigned(count),unsigned(index));input.unisonDetune=patch_.ti2UnisonDetuneRaw;
                for(unsigned i=0;i<2;++i){input.coarse[i]=patch_.ti2CoarseRaw[i];input.keyfollow[i]=patch_.ti2KeyfollowRaw[i];}
                input.commonOffset=c[bend]+(std::clamp(mod.pitch,-48.0,48.0) + mod.glide)+position*(unisonCents-100.0*patch_.ti2UnisonDetuneRaw/127.0)/100.0;
                input.sourceOffset[0]=c[osc1Transpose]-(int(patch_.ti2CoarseRaw[0])-64)-(int(patch_.ti2TransposeRaw)-64);
                input.sourceOffset[1]=c[osc2Transpose]-(int(patch_.ti2CoarseRaw[1])-64)-(int(patch_.ti2TransposeRaw)-64);
                if (mod.glide != 0.) {
                    input.sourceOffset[0] += keyfollowGlide(0);
                    input.sourceOffset[1] += keyfollowGlide(1);
                }
                ti2::RawPitchFrame frame;
                if(ti2::prepareRawPitch(ti2Oscillators_,input,frame)) {
                    bool finePrepared=false;
                    if(fineCandidate) {
                        ti2::HighFineGuards guards;guards.fineRaw=patch_.ti2FineRaw;guards.nativeDetune=c[detune];
                        guards.rate=unsigned(sampleRate_);guards.lanes=unsigned(count);guards.fmRaw=patch_.ti2WaveFmAmount;guards.syncRaw=patch_.oscillatorSync;
                        ti2::RawPitchFrame next;
                        const bool prepared=ti2FineBase_?ti2::prepareRawFinePitchWithD(ti2Oscillators_,input,guards,0,next):
                            ti2::prepareHighFine(ti2Oscillators_,input,guards,next);
                        if(prepared){frame=next;finePrepared=true;}
                    }
                    const std::array<bool,2> effective{{preparedSources[0],preparedSources[1]||finePrepared}};
                    for(unsigned i=0;i<2;++i)if(effective[i] && pitchOffsets[i] == 0.)lane.preparedPitch[i]=frame.advanced[i];
                    if(effective[0])lane.dt1=ti2::oscillatorPitch(ti2Oscillators_,frame.advanced[0],ti2Oscillators_.rateOffset)/16777216.0;
                    if(effective[1])lane.dt2=ti2::oscillatorPitch(ti2Oscillators_,frame.advanced[1],ti2Oscillators_.rateOffset)/16777216.0;
                    lane.rawPitchReady=effective[0]||effective[1];
                }
            }
            if(ti2ClassicPitch_&&ti2ClassicKeyfollow_&&patch_.ti2PitchControls&&
               ti2OscillatorsLoaded_&&sampleRate_==48000&&count==1&&!patch_.ti2ClassicCoupled) {
                ti2::ClassicBasePitchInputs input;input.note=unsigned(voice.note);
                input.transpose=patch_.ti2TransposeRaw;input.allocationWord=lane.allocationPhase;
                const auto corrected=[&](unsigned source,Waveform wave,double& increment) {
                    const bool ordinary=wave==Waveform::sine||wave==Waveform::saw||
                        wave==Waveform::pulse||wave==Waveform::classic;
                    if(!ordinary||patch_.ti2HyperSaw[source])return;
                    input.coarse=patch_.ti2CoarseRaw[source];input.keyfollow=patch_.ti2KeyfollowRaw[source];
                    double ratio=1;
                    bool cycleReady=false;
                    const auto zero=[](double value){return std::abs(value)<1e-12;};
                    const auto shape=patch_.classicShapes[0];
                    const bool spectralCycle=(wave==Waveform::sine||wave==Waveform::classic)&&shape==0;
                    const bool shapeCycle=ti2ClassicCycleShapes_&&
                        patch_.ti2ClassicSourceGain&&patch_.ti2ClassicPulseWidth&&zero(c[detune])&&
                        (((wave==Waveform::saw||wave==Waveform::classic)&&shape==64.0/127)||
                         ((wave==Waveform::pulse||wave==Waveform::classic)&&shape==1&&
                          patch_.classicWaveIds[0]==0&&c[pulse]>0&&c[pulse]<1));
                    // At exact Saw64 the spectral table is inaudible: all64
                    // WaveIDs null in the two qualified original contexts.
                    // Keep the existing WaveID0 restriction for Pulse; that
                    // endpoint was not part of the expanded qualification.
                    // The optional shape extension retains the same proven
                    // scheduler/reset profile. Unsupported morphs and controls
                    // keep the existing path; no phase or fine clock is added.
                    if(ti2ClassicCyclePitch_&&source==0&&patch_.classicWaveBlends[0]==0&&
                       !patch_.classicKeyFollowOverride[0]&&!patch_.classicKeyFollowOverride[1]&&
                       (spectralCycle||shapeCycle)&&
                       patch_.oscillator2==Waveform::sine&&!patch_.ti2HyperSaw[1]&&patch_.classicShapes[1]==0&&
                       patch_.classicWaveIds[1]==0&&patch_.ti2FineRaw==0&&
                       patch_.fmMode==FmMode::off&&patch_.ti2WaveFmAmount==0&&!patch_.oscillatorSync&&
                       zero(c[fmDepth])&&zero(c[oscMix])&&zero(mod.oscillatorMix)&&
                       zero(c[subLevel])&&zero(c[noiseLevel])&&zero(c[osc3Level])&&zero(c[ringLevel])&&
                       zero(c[bend])&&zero(mod.pitch)&&zero(mod.glide)&&zero(pitchOffsets[0])&&zero(c[classicShape1]-shape)&&zero(mod.classic[0])&&
                       zero(c[classicPosition1]-patch_.classicWaveIds[0])&&
                       zero(c[pulse]-patch_.pulseWidth)&&zero(c[pulse2]-patch_.pulseWidth2)&&zero(mod.pulseWidth)&&
                       zero(c[osc1Transpose]-(int(input.coarse)-64)-(int(input.transpose)-64))) {
                        ti2::RawPitchInputs raw;
                        raw.note=input.note;raw.allocationWord=input.allocationWord;
                        raw.transposeWord=ti2::rawTransposeWord(input.transpose);
                        raw.coarse[0]=input.coarse;raw.keyfollow[0]=input.keyfollow;
                        ti2::RawPitchFrame frame;ti2::ClassicSource1CycleAdvance cycle;
                        if(ti2::prepareRawPitch(ti2Oscillators_,raw,frame)&&frame.attenuation[0]==0x7fffff&&
                           ti2::classicSource1CycleFromStoredPitch(ti2Oscillators_,ti2::classicSource1Coupled48kProfile(),frame.source[0],cycle)&&
                           cycle.cyclesPerOutputSample<0.45) {
                            const double legacy=double(input.note)-69+(int(input.coarse)-64)+(int(input.transpose)-64)+
                                ti2::classicKeyfollowSemitones(input.keyfollow,input.note);
                            const double next=48000*cycle.cyclesPerOutputSample/(440*std::exp2(legacy/12));
                            if(std::isfinite(next)&&next>0){ratio=next;cycleReady=true;lane.source1CycleFraction=true;}
                        }
                    }
                    if(!cycleReady&&!ti2::classicBasePitchRatio(ti2Oscillators_,input,source,ratio)) {
                        if(source==1 && ti2FineDrift_ && fineRuntime_.running())fineRuntime_.stopForUnsupportedScope();
                        return;
                    }
                    increment*=ratio;
                    if(source==1&&(ti2HighFinePitch_||ti2FineBase_)&&!patch_.oscillatorSync&&patch_.fmMode==FmMode::off&&c[fmDepth]==0) {
                        ti2::RawPitchInputs fine;fine.note=unsigned(voice.note);fine.allocationWord=lane.allocationPhase;fine.transposeWord=ti2::rawTransposeWord(patch_.ti2TransposeRaw);fine.unisonDetune=patch_.ti2UnisonDetuneRaw;
                        for(unsigned i=0;i<2;++i){fine.coarse[i]=patch_.ti2CoarseRaw[i];fine.keyfollow[i]=patch_.ti2KeyfollowRaw[i];}
                        fine.commonOffset=c[bend]+(std::clamp(mod.pitch,-48.0,48.0) + mod.glide);
                        fine.sourceOffset[0]=c[osc1Transpose]-(int(patch_.ti2CoarseRaw[0])-64)-(int(patch_.ti2TransposeRaw)-64);
                        fine.sourceOffset[1]=c[osc2Transpose]-(int(patch_.ti2CoarseRaw[1])-64)-(int(patch_.ti2TransposeRaw)-64);
                        ti2::HighFineGuards guards;guards.fineRaw=patch_.ti2FineRaw;guards.nativeDetune=c[detune];guards.rate=unsigned(sampleRate_);guards.lanes=unsigned(count);guards.fmRaw=patch_.ti2WaveFmAmount;guards.syncRaw=patch_.oscillatorSync;
                        double fineRatio=1;
                        const bool ready=ti2FineDrift_&&fineRuntime_.running()?
                            ti2::classicFinePitchRatioWithD(ti2Oscillators_,fine,guards,fineRuntime_.context().quarter(),fineRatio):
                            ti2FineBase_?ti2::classicFineBasePitchRatio(ti2Oscillators_,fine,guards,fineRatio):
                            ti2::classicHighFinePitchRatio(ti2Oscillators_,fine,guards,fineRatio);
                        if(ready)increment*=fineRatio;
                        else if(ti2FineDrift_ && fineRuntime_.running())fineRuntime_.stopForUnsupportedScope();
                    }
                };
                corrected(0,patch_.oscillator1,lane.dt1);corrected(1,patch_.oscillator2,lane.dt2);
            }
            // Apply after prepared/classic pitch exactly as before; only the
            // identical per-source exponential is shared across lanes.
            if(followEnabled[0])lane.dt1*=followFactor[0];
            if(followEnabled[1])lane.dt2*=followFactor[1];
            lane.dt1 *= pitchFactors[0]; lane.dt2 *= pitchFactors[1]; lane.dt3 *= pitchFactors[2];
            lane.dtSub = lane.dt1 * 0.5;
            const auto applyTemplate=[&](Filter& target,const Filter& model,FilterMode mode,bool copy,unsigned which) {
                // Do not cache this draw or injection; order is lane1/lane2
                // for every original control tick, including cache hits.
                if(analogFilterMode(mode)) {
                    if(copy)target.configureAnalog(model.analogCoefficients(),analogDither_.next());
                    else target.injectAnalogNoise(analogDither_.next());
                } else if(copy) {
                    if(ti2FiltersLoaded_ && recoveredTI2Filter(patch_,which)) {
                        std::array<int32_t,10> coefficients{};
                        (void)model.recoveredCoefficients(coefficients);
                        target.configureTI2(coefficients);
                    } else target.copyGenericConfigurationFrom(model);
                }
            };
            if (index < filterCount) {
                if(applyTemplates[0])applyTemplate(lane.filter1,filterTemplates[0]->model,patch_.filter1Mode,copyTemplates[0],0);
                if(applyTemplates[1])applyTemplate(lane.filter2,filterTemplates[1]->model,patch_.filter2Mode,copyTemplates[1],1);
            } else {
                // Keep the analog dither sequence for other notes and edits.
                if (analogFilterMode(patch_.filter1Mode)) (void)analogDither_.next();
                if (analogFilterMode(patch_.filter2Mode)) (void)analogDither_.next();
            }
            const auto spread = std::clamp(c[unisonSpread] + mod.ti(60), 0., 1.);
            const double panPosition = std::clamp(c[pan] + mod.pan + position * spread, -1.0, 1.0);
            lane.panLeft = std::sqrt(1.0 - panPosition); lane.panRight = std::sqrt(1.0 + panPosition);
            if(patch_.ti2UnisonMix) {
                const auto sat=[](int64_t word){return int32_t(std::clamp(word,int64_t{-0x800000},int64_t{0x7fffff}));};
                const auto indexWord=ti2::rawUnisonIndex(unsigned(count),unsigned(index));
                const auto basePan=sat(ti2::rawPanWord(patch_.ti2PanRaw)+std::llround((c[pan]+mod.pan-(int(patch_.ti2PanRaw)-64)/64.0)*8388608.0));
                const auto spreadWord=sat(int64_t(patch_.ti2UnisonSpreadRaw)*66052+std::llround((spread-patch_.ti2UnisonSpreadRaw/127.0)*8388608.0));
                const auto p=ti2::unisonPan(basePan,spreadWord,indexWord);
                const auto taper=ti2::unisonAmplitude(int64_t{0x400000}*(int64_t{1}<<24),indexWord)/4194304.0;
                // Relative to the existing mono volume adapter. Full envelope,
                // coefficient ramps, source cursors and bus quantization are not
                // replaced by this component-level experimental connection.
                lane.panLeft=taper*p.left/0x50c49c;lane.panRight=taper*p.right/0x50c49c;
            }
        }
        stamp.count=filterCount;stamp.indices=designIndices;
        for(unsigned i=0;i<2;++i)stamp.versions[i]=filterTemplates[i]->version;
    }
    void apply(const Event& event) {
        switch (event.type) {
        case EventType::noteOn: noteOn(event.note, static_cast<int>(bounded(event.value, 0.0, 127.0, 0.0))); break;
        case EventType::noteOff: noteOff(event.note); break;
        case EventType::sustain: sustain(std::isfinite(event.value) && event.value >= 0.5); break;
        case EventType::pitchBend: pitchBend(event.value); break;
        case EventType::modWheel: modWheel(event.value); break;
        case EventType::aftertouch: aftertouch(event.value); break;
        case EventType::allNotesOff: allNotesOff(); break;
        case EventType::panic: panic(); break;
        default: break;
        }
    }
    bool fineDriftScopeSupported() const noexcept {
        const auto wave=patch_.oscillator2;
        const bool ordinary=wave==Waveform::sine||wave==Waveform::saw||wave==Waveform::pulse||wave==Waveform::classic;
        const auto expected1=(int(patch_.ti2CoarseRaw[0])-64)+(int(patch_.ti2TransposeRaw)-64);
        const auto expected2=(int(patch_.ti2CoarseRaw[1])-64)+(int(patch_.ti2TransposeRaw)-64);
        return sampleRate_==48000 && ti2OscillatorsLoaded_ && ti2ClassicPitch_ && ti2ClassicKeyfollow_ &&
            patch_.ti2PitchControls && ordinary && !patch_.ti2HyperSaw[1] && !patch_.ti2ClassicCoupled &&
            patch_.unison==UnisonCount::one && patch_.oscillatorMix==1 && patch_.subLevel==0 &&
            patch_.noiseLevel==0 && patch_.oscillator3Level==0 && patch_.ringModLevel==0 &&
            patch_.fmMode==FmMode::off && patch_.fmAmount==0 && patch_.ti2WaveFmAmount==0 && !patch_.oscillatorSync &&
            !patch_.classicKeyFollowOverride[0] && !patch_.classicKeyFollowOverride[1] &&
            patch_.classicWaveBlends[0]==0 && patch_.classicWaveBlends[1]==0 &&
            patch_.oscillator1Semitones==expected1 && patch_.oscillator2Semitones==expected2 &&
            std::abs(patch_.detuneCents-100.0*patch_.ti2FineRaw/127.0)<1e-10 && modulationCount_==0 &&
            patch_.arpeggiator.mode==ArpMode::off;
    }
    bool fineDriftControlsSettled() const noexcept {
        return controls_[bend].settledAt(0) && controls_[detune].settledAt(patch_.detuneCents) &&
            controls_[osc1Transpose].settledAt(patch_.oscillator1Semitones) &&
            controls_[osc2Transpose].settledAt(patch_.oscillator2Semitones) &&
            controls_[oscMix].settledAt(1) && controls_[subLevel].settledAt(0) &&
            controls_[noiseLevel].settledAt(0) && controls_[osc3Level].settledAt(0) &&
            controls_[ringLevel].settledAt(0) && controls_[fmDepth].settledAt(0) &&
            controls_[classicShape2].settledAt(patch_.classicShapes[1]) &&
            controls_[classicPosition2].settledAt(patch_.classicWaveIds[1]+patch_.classicWaveBlends[1]) &&
            controls_[pulse2].settledAt(patch_.pulseWidth2);
    }
    void resetFineDriftLifetime() noexcept {
        fineRuntime_={};
        if(ti2FineDrift_ && fineDriftScopeSupported() && fineDriftControlsSettled() &&
            ti2::fineDetuneCoefficient(ti2Oscillators_,patch_.ti2FineRaw,fineCoefficient_)) {
            (void)fineRuntime_.beginExperimentalLifetime(ti2::FineRuntimeScope{});
        }
    }
    ti2::ExperimentalFineRuntime fineRuntime_{};
    bool ti2FineDrift_=false;
    int64_t fineCoefficient_=0;
    UnisonDetune unisonDetuneMemo_{};
    std::array<std::uint64_t,4> sourcePitchKeys_{};
    std::array<double,4> sourcePitchRatios_{};
    std::array<bool,4> sourcePitchReady_{};
    std::array<Voice, maxPolyphonicNotes> voices_{};
    std::array<Lfo, 3> lfos_{};
    std::array<double, tiMatrixControllers.size()> tiControllers_{};
    std::array<bool, 3> tiLfoNeeded_{}, tiLfoRateModulated_{};
    std::array<std::uint8_t, 18> tiMatrixRoutes_{};
    unsigned tiMatrixRouteCount_ = 0, tiLegacyEffectModules_ = 0;
    bool tiRoutingActive_ = false, tiEffectRoutes_ = false, tiArpRoutes_ = false;
    bool tiAmpTargets_ = false, tiFilterEnvTargets_ = false, tiPortamento_ = false, tiNoiseColor_ = false;
    bool tiPunch_ = false, tiFmDepths_ = false;
    HeldKeys heldKeys_;
    std::size_t previousVoice_ = std::numeric_limits<std::size_t>::max();
    double midiBendValue_ = 0.;
    std::array<bool, 2> lfoOutputNeeded_{{false,false}};
    std::array<Smoother, controlCount> controls_{};
    std::array<double, controlCount> settledControls_{};
    bool controlsSettled_=false;
    unsigned sourcePhaseRoutingMask_=0;
    Effects effects_;
    // Engine owns every effect process call; setters cannot mutate delay rings.
    bool effectsProcessed_=false;
    Arpeggiator arpeggiator_;
    const ArpPatternLibrary* arpPatterns_ = nullptr;
    ti2::OscillatorRandom oscillatorRandom_;
    std::array<ti2::OutputHighpass,2> outputHighpass_;
    ti2::OutputHighpassCoefficients outputHighpassCoefficients_;
    ti2::OscillatorTables ti2Oscillators_;
    ti2::PitchAllocation pitchAllocation_;
    std::vector<ti2::ClassicSpectralVoice> classicVoices_;
    // Pure setup coefficients are discardable and live off the audio stack.
    // Replaced with the tables; lane histories remain in the Voice.
    std::vector<HyperSawLaneCoefficients> hyperSawCoefficients_;
    bool ti2SectionGain_=false;
    enum class EffectSendMode { imported, off, all };
    EffectSendMode ti2EffectSends_=EffectSendMode::imported;
    std::array<double,3> classicFreePhase_{{0,.2718281828,.6180339887}},classicFreeFrequency_{{440,440,440}};
    bool ti2ClassicKeyfollow_=false;
    bool ti2ClassicPitch_=false;
    bool ti2ClassicCyclePitch_=false;
    bool ti2ClassicCycleShapes_=false;
    bool ti2FineBase_=false;
    bool ti2HighFinePitch_=false;
    bool ti2ResidentWave_=false;
    bool ti2OscillatorsLoaded_=false;
    ti2::WaveLibrary ti2Waves_;
    bool ti2WavesLoaded_=false;
    std::array<std::uint8_t,100> waveWarmupFrames_{};
    std::array<bool,100> waveReadThisFrame_{};
    std::array<unsigned,100> wavePending_{};
    unsigned wavePendingCount_=0;
    const WavetableLibrary* wavetables_ = nullptr;
    const ClassicWaveLibrary* classicWaves_ = nullptr;
    WavetableBackend wavetableBackend_=WavetableBackend::scalar;
    static constexpr std::size_t modulationRouteCapacity=Patch{}.modulation.size()+ModMatrix{}.size()*ModMatrixSlot{}.targets.size();
    std::array<ModSlot,modulationRouteCapacity> modulationRoutes_{};
    struct PreparedModDestination {
        double Modulation::*scalar=nullptr;
        std::array<double,3> Modulation::*vector=nullptr;
        std::size_t index=0;
    };
    std::array<PreparedModDestination,modulationRouteCapacity> modulationDestinations_{};

    // Keep the total for scope/admission guards, including control-only plans.
    std::size_t modulationCount_ = 0, modulationAudioCount_ = 0;
    Patch patch_;
    double sampleRate_ = 48000.0, tempo_ = 120.0, tailDecay_ = 0.99;
    bool sustain_ = false, voiceStealPending_ = false;
    std::uint64_t serial_ = 0;
    // Experimental: enable explicitly at setup after qualifying the workload.
    // Keep the shipping policy scalar while callback extremes remain mixed.
    bool pairedFilterProcessing_=false;
    bool neonVoiceBatching_=false;
    bool sharedUnisonFilter_=false,adaptivePolyphony_=false;
    unsigned patchComplexity_=1;
    std::size_t adaptiveNoteLimit_=maxPolyphonicNotes;
};
} // namespace virion
