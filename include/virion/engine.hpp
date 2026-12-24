#pragma once
#include "classic_shape.hpp"
#include "ti2_high_fine_pitch.hpp"
#include "effects.hpp"
#include "patch_equal.hpp"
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
    static constexpr std::size_t voiceCount = 16;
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
        for (auto& control : controls_) control.prepare(sampleRate_);
        tailDecay_ = std::exp(-1.0 / (0.003 * sampleRate_));
        patch_ = sanitized(patch_, sampleRate_);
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
        if(ti2EffectSends_)effects_.setTI2SendCurve(&ti2Tables_.sustain);
        if(ti2SectionGain_)setTargets(false);
        return true;
    }
    // Experimental, instance-local comparison profile; default off and not
    // stored in presets. Bounded coefficient tests match the original, while
    // the experimental full-bank trial worsens aggregate sound error.
    bool setTI2SectionGain(bool enabled) {
        if(enabled&&!ti2TablesLoaded_)return false;
        if(enabled==ti2SectionGain_)return true;
        ti2SectionGain_=enabled;setTargets(false);return true;
    }
    // Experimental expanded Classic Delay/Reverb-mode1 return Send curve.
    // Default OFF; other topology, ramps and Tape modes remain independent.
    bool setTI2EffectSends(bool enabled){
        if(activeVoices()||(enabled&&!ti2TablesLoaded_))return false;
        ti2EffectSends_=enabled;
        effects_.setTI2SendCurve(enabled?&ti2Tables_.sustain:nullptr);return true;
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
        if(!(analogFilterMode(mode)||(ti2FiltersLoaded_ && patch.ti2ClassicFilters)))return false;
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
        outputHighpass_={};if(tables.hasOutputHighpass)outputHighpassCoefficients_=ti2::outputHighpassCoefficients(tables);return true;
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
        if (!arpeggiator_.configure(patch_.arpeggiator, patterns)) return false;
        arpPatterns_ = patterns; return true;
    }
    bool setPatch(Patch patch) {
        if((analogFilterMode(patch.filter1Mode)||analogFilterMode(patch.filter2Mode)) &&
            (!ti2FiltersLoaded_||!ti2FilterTables_.hasAnalog))return false;
        for (auto identity : patch.wavetableIds) if (identity > 99) return false;
        for (auto identity : patch.classicWaveIds) if (identity > 63) return false;
        patch = sanitized(patch, sampleRate_);
        if(patch.ti2UnisonMix&&(!patch.ti2PitchControls||!ti2OscillatorsLoaded_||!ti2Oscillators_.hasRawPitch))return false;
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
        if (!arpeggiator_.configure(patch.arpeggiator, arpPatterns_)) return false;
        const bool arpChanged = patch.arpeggiator.mode != patch_.arpeggiator.mode;
        const bool addedUnisonLanes = unsigned(patch.unison) > unsigned(patch_.unison);
        const bool modesChanged = patch.filter1Mode != patch_.filter1Mode ||
            patch.filter2Mode != patch_.filter2Mode || patch.filterRouting != patch_.filterRouting ||
            patch.ti2ClassicFilters!=patch_.ti2ClassicFilters || patch.ti2Serial6!=patch_.ti2Serial6;
        const bool classicChanged=patch.ti2ClassicCoupled!=patch_.ti2ClassicCoupled || (patch.ti2ClassicCoupled&&patch.classicShapes[0]!=patch_.classicShapes[0]);
        const bool amplitudeControlsChanged=patch.ti2AmplitudeControls!=patch_.ti2AmplitudeControls;
        const bool envelopeReset=patch.ti2Amplitude!=patch_.ti2Amplitude ||
            patch.ti2FilterEnvelope!=patch_.ti2FilterEnvelope ||
            (patch.ti2FilterEnvelope && (patch.ti2FilterEnvelopeControls!=patch_.ti2FilterEnvelopeControls ||
                patch.filterEnvelopeSlope!=patch_.filterEnvelopeSlope));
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
        const bool filterEnvelopeParametersChanged=
            patch.ti2FilterEnvelopeControls!=patch_.ti2FilterEnvelopeControls ||
            patch.filterEnvelopeSlope!=patch_.filterEnvelopeSlope;
        patch_ = patch;
        if(genericEnvelopeRatesChanged)refreshEnvelopeRates();
        refreshTI2Envelope(filterEnvelopeParametersChanged,amplitudeControlsChanged);
        if(ti2TablesLoaded_ && envelopeReset)panic();
        else if(ti2TablesLoaded_ && patch_.ti2Amplitude && amplitudeControlsChanged)
            for(auto& voice:voices_)if(voice.envelope.active())voice.envelope.updateTI2(ti2Amplitude_);
        refreshModulation();
        if(classicChanged)std::fill(classicVoices_.begin(),classicVoices_.end(),ti2::ClassicSpectralVoice{});
        if(modesChanged)invalidateFilterDesignCache();
        if (modesChanged) for (auto& voice : voices_) {
            for (auto& lane : voice.lanes) { lane.filter1 = {}; lane.filter2 = {}; }
            voice.tick = 0;
        }
        for (auto& voice : voices_) {
            voice.tick = 0;
            if (addedUnisonLanes && voice.envelope.active())
                voice.usedLanes = std::max(voice.usedLanes, std::uint8_t(patch_.unison));
        }
        if (arpChanged) allNotesOff();
        setTargets(false);
        if(ti2FineDrift_)fineRuntime_.stopForUnsupportedScope();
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
    void aftertouch(double value) { controlsSettled_=false; controls_[pressure].target(bounded(value, 0.0, 1.0, 0.0)); }
    void pitchBend(double semitones) {
        const double value=bounded(semitones, -24.0, 24.0, 0.0);
        if(ti2FineDrift_ && value!=0)fineRuntime_.stopForUnsupportedScope();
        controlsSettled_=false;
        controls_[bend].target(value);
    }
    void noteOn(int note, int velocity) {
        if (note < 0 || note > 127 || velocity < 0 || velocity > 127) return;
        if (velocity == 0) { noteOff(note); return; }
        if (patch_.arpeggiator.mode != ArpMode::off) arpeggiator_.noteOn(note, velocity);
        if (patch_.arpeggiator.mode == ArpMode::off || patch_.arpeggiator.mode == ArpMode::matrix) startVoice(note, velocity);
    }
    void noteOff(int note) {
        if (patch_.arpeggiator.mode != ArpMode::off) arpeggiator_.noteOff(note);
        if (patch_.arpeggiator.mode == ArpMode::off || patch_.arpeggiator.mode == ArpMode::matrix) stopVoice(note);
    }
private:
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
    void startVoice(int note, int velocity) {
        if (note < 0 || note > 127 || velocity < 0 || velocity > 127) return;
        if (velocity == 0) { noteOff(note); return; }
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
        Voice* selected = nullptr;
        for (auto& voice : voices_) if (!voice.envelope.active()) { selected = &voice; break; }
        if (!selected) for (auto& voice : voices_) if (voice.envelope.releasing() &&
            (!selected || voice.envelope.level() < selected->envelope.level())) selected = &voice;
        if (!selected) selected = &*std::min_element(voices_.begin(), voices_.end(),
            [](const Voice& a, const Voice& b) { return a.serial < b.serial; });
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
        filterCopyStamps_[voiceIndex] = {};
        // Coupled Classic uses only lane zero. Entering or leaving that
        // mode already resets every sidecar before it can be consumed.
        if (patch_.ti2ClassicCoupled && !classicVoices_.empty())
            classicVoices_[voiceIndex * selected->lanes.size()] = {};
        selected->tail = tail; selected->fade = std::max(std::abs(tail.left), std::abs(tail.right)) > 1e-12 ? 1.0 : 0.0;
        selected->note = note; selected->velocity = velocity / 127.0;
        selected->held = true; selected->serial = ++serial_;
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
    void stopVoice(int note) {
        Voice* selected = nullptr;
        for (auto& voice : voices_) if (voice.held && voice.note == note &&
            (!selected || voice.serial < selected->serial)) selected = &voice;
        if (selected) { selected->held = false; if (!sustain_) release(*selected); }
    }
public:
    void sustain(bool down) {
        sustain_ = down;
        if (!down) for (auto& voice : voices_) if (!voice.held) release(voice);
    }
    void allNotesOff() {
        arpeggiator_.reset(); sustain_ = false;
        for (auto& voice : voices_) { voice.held = false; release(voice); }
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
        lfos_ = {}; effects_.reset(effectsProcessed_); effectsProcessed_=false; arpeggiator_.reset(); sustain_ = false; serial_ = 0;
        controls_[bend].reset(0.0); controls_[wheel].reset(0.0); controls_[pressure].reset(0.0);
        resetFineDriftLifetime();
    }
    bool setPairedFilterProcessing(bool enabled) {
        if(activeVoices())return false;
        pairedFilterProcessing_=enabled;return true;
    }
    std::size_t activeVoices() const {
        std::size_t count = 0;
        for (const auto& voice : voices_) if (voice.envelope.active()) ++count;
        return count;
    }
    // Overwrite separate L/R float buffers. No allocation, locks or file I/O.
    void render(float* left,float* right,std::size_t frames) {
#if defined(__aarch64__) && defined(__ARM_NEON)
        // Amortize packing only across at least two lane pairs. Other paths
        // retain the complete original renderer, without per-voice scratch.
        const bool eligible=pairedFilterProcessing_ && unsigned(patch_.unison)>=4 &&
            ti2FiltersLoaded_ && patch_.ti2ClassicFilters &&
            patch_.filter1Mode!=FilterMode::bypass && patch_.filter2Mode!=FilterMode::bypass &&
            !analogFilterMode(patch_.filter1Mode) && !analogFilterMode(patch_.filter2Mode);
        if(eligible){renderPaired(left,right,frames);return;}
#endif
        renderScalar(left,right,frames);
    }
private:
    void renderScalar(float* left, float* right, std::size_t frames) {
        if(frames)effectsProcessed_=true;
        // Routing may change between event segments, never within this call.
        const bool nativeSecondPhase=nativeWavePhase(1,patch_.oscillator2);
        const auto sourceLevels=prepareSourceLevels();
        // Remember pure components only when a later gain/FM consumer can
        // reuse them. Ordinary Classic rendering needs no memo writes.
        const bool classicGainMemo=patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic;
        const bool classicMemoA=patch_.oscillator1==Waveform::classic&&(classicGainMemo||(nativeSecondPhase&&patch_.ti2WaveFmAmount));
        const bool classicMemoB=patch_.oscillator2==Waveform::classic&&classicGainMemo;
        const bool classicMemoThird=patch_.oscillator3==Waveform::classic&&classicGainMemo;
        const bool parallelFilters=patch_.filterRouting==FilterRouting::parallel || patch_.filterRouting==FilterRouting::split;
        const bool useParallelMix=ti2FiltersLoaded_ && ti2FilterTables_.hasParallelMix && patch_.ti2ParallelMix &&
            patch_.ti2ClassicFilters && patch_.filterRouting==FilterRouting::parallel &&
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
            std::array<double, 2> lfo{};
            for (std::size_t index=0; index<lfo.size(); ++index) {
                if (lfoOutputNeeded_[index])
                    lfo[index]=lfos_[index].process(patch_.lfos[index].waveform,c[lfoRate1+index],sampleRate_);
                else
                    lfos_[index].advance(c[lfoRate1+index],sampleRate_);
            }
            const auto parallelWeights=useParallelMix?ti2::parallelMixWeights(ti2FilterTables_,
                int32_t(std::llround(c[balance]*127*65536))):std::array<double,2>{0,0};
            // All lanes and voices use this frame's identical section balance.
            const double subMix=nativeHyperSub?0:c[subLevel];
            const bool independentRing=recoveredRingMix && c[ringLevel]!=0.0;
            // Recovered TI2 oscillator balance keeps the dry mix independent of the ring send.
            const double inputDenominator=std::max(1.0,c[mainLevel]+subMix+c[noiseLevel]+c[osc3Level]+
                (recoveredRingMix?0.0:c[ringLevel]));
            // One division per frame. Multiplication can differ by a double
            // rounding bit; the private reciprocal trial screens raw audio.
            const double inputReciprocal=1.0/inputDenominator;
            Stereo sum{};
            for (auto& voice : voices_) {
                if (!voice.envelope.active() && voice.fade == 0.0) continue;
                Stereo sample{};
                if (voice.envelope.active()) {
                    const double amp = voice.envelope.process(patch_.amplitude, envelopeRates_[0]);
                    const double filterEnv = voice.filterEnvelope.process(patch_.filterEnvelope, envelopeRates_[1]);
                    const std::array<double, 2> modEnv{{voice.modEnvelopes[0].process(patch_.modulationEnvelopes[0], envelopeRates_[2]),
                        voice.modEnvelopes[1].process(patch_.modulationEnvelopes[1], envelopeRates_[3])}};
                    const bool updateControls = voice.tick == 0 || fineFrame.sourceAdmission;
                    const Modulation mod = modulation(voice, lfo, modEnv, amp, filterEnv, c[wheel], c[pressure], updateControls);
                    if (updateControls) updateVoice(voice, c, mod, filterEnv,detuneRatios);
                    voice.tick = (voice.tick + 1) % 16;
                    const double minWidth=patch_.ti2ClassicPulseWidth?0.0:0.05,maxWidth=patch_.ti2ClassicPulseWidth?1.0:0.95;
                    const double width = std::clamp(c[pulse] + mod.pulseWidth, minWidth, maxWidth);
                    const double width2 = std::clamp(c[pulse2] + mod.pulseWidth, minWidth, maxWidth);
                    const double mix = std::clamp(c[oscMix] + mod.oscillatorMix, 0.0, 1.0);
                    // The gain mapping follows this voice's modulation, but
                    // does not depend on any lane's pitch or sample phase.
                    std::array<ClassicGain,3> classicGain;
                    std::array<const ClassicGain*,3> preparedGain{{nullptr,nullptr,nullptr}};
                    if(count>1 && patch_.ti2ClassicSourceGain && ti2OscillatorsLoaded_ && ti2Oscillators_.hasClassic) {
                        const std::array<Waveform,3> kinds{{patch_.oscillator1,patch_.oscillator2,patch_.oscillator3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || c[osc3Level]>0)) {
                                classicGain[source]=prepareClassicGain(source,c,&mod);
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
                            a = oscillatorSample(lane.osc1, lane.hyper[0], hyperCache, lane.wavePhase[0], lane.wavePWM[0], lane.grain[0], lane.waveControls[0], lane.waveControlIds[0], lane.decodedWave[0], patch_.oscillator1, lane.dt1, width, 0, c, &mod,0,lane.preparedPitch[0],lane.source1CycleFraction,classicAPtr);
                        double carrierStep = lane.dt2;
                        if (!nativeSecondPhase&&patch_.fmMode == FmMode::linear) carrierStep *= 1.0 + c[fmDepth] * a;
                        else if (!nativeSecondPhase&&patch_.fmMode == FmMode::exponential) carrierStep *= std::exp2(c[fmDepth] * a / 12.0);
                        const double carrierPhase = lane.osc2.phase();
                        double b = oscillatorSample(lane.osc2, lane.hyper[1], hyperCache, lane.wavePhase[1], lane.wavePWM[1], lane.grain[1], lane.waveControls[1], lane.waveControlIds[1], lane.decodedWave[1], patch_.oscillator2, carrierStep, width2, 1, c, &mod, (nativeSecondPhase&&patch_.ti2WaveFmAmount?(originalClassic?classicVoice->lastOutput:nativeFMSource(masterPhase,lane.dt1,width,a,c,&mod,classicAPtr)):0),carrierStep==lane.dt2?lane.preparedPitch[1]:ti2::unpreparedOscillatorPitch,false,classicBPtr) + lane.syncCorrection;
                        lane.syncCorrection = 0.0;
                        if (patch_.oscillatorSync && lane.osc1.phase() < masterPhase) {
                            const double masterStep = std::clamp(lane.dt1, 1e-9, 0.45);
                            const double fraction = std::clamp((1.0 - masterPhase) / masterStep, 0.0, 1.0);
                            const double step = std::clamp(carrierStep, -0.45, 0.45);
                            const double effectiveWidth = std::clamp(width2, std::abs(step), 1.0 - std::abs(step));
                            const double before = oscillatorAt(patch_.oscillator2, carrierPhase + fraction * step, step, effectiveWidth, 1, c, &mod);
                            const double jump = oscillatorAt(patch_.oscillator2, 0.0, step, effectiveWidth, 1, c, &mod) - before;
                            // Fractional two-sample correction for the sync reset's value discontinuity.
                            b += 0.5 * jump * (1.0 - fraction) * (1.0 - fraction);
                            lane.syncCorrection = -0.5 * jump * fraction * fraction;
                            lane.osc2.reset((1.0 - fraction) * step);
                            if(nativeSecondPhase) {
                                lane.wavePhase[1].phase=ti2::oscillatorPhaseWord(lane.osc2.phase());
                                lane.wavePhase[1].cursor=lane.wavePhase[1].blockFrames;lane.wavePhase[1].needsInitialization=false;
                            }
                        }
                        // Preserve the inaudible sub's phase clock without
                        // evaluating its stateless waveform until it contributes.
                        double sub=0;
                        if(subMix!=0)sub=lane.sub.process(subWave,lane.dtSub,0.5);
                        else lane.sub.advance(lane.dtSub);
                        const double thirdPhase=lane.osc3.phase();
                        const double third = c[osc3Level] > 0.0 ? oscillatorSample(lane.osc3, lane.hyper[2], hyperCache, lane.wavePhase[2], lane.wavePWM[2], lane.grain[2], lane.waveControls[2], lane.waveControlIds[2], lane.decodedWave[2], patch_.oscillator3, lane.dt3, width, 2, c, &mod,0,lane.preparedPitch[2],false,classicThirdPtr) : 0.0;
                        const auto audibleA=sourceLevels[0]==SourceLevelKind::classicMorph?
                            oscillatorLevel(0,patch_.oscillator1,a,masterPhase,lane.dt1,width,c,&mod,classicAPtr,preparedGain[0]):scalarSourceLevel(sourceLevels[0],a);
                        const auto audibleB=sourceLevels[1]==SourceLevelKind::classicMorph?
                            oscillatorLevel(1,patch_.oscillator2,b,carrierPhase,carrierStep,width2,c,&mod,classicBPtr,preparedGain[1]):scalarSourceLevel(sourceLevels[1],b);
                        const auto audibleThird=c[osc3Level]>0.0?(sourceLevels[2]==SourceLevelKind::classicMorph?
                            oscillatorLevel(2,patch_.oscillator3,third,thirdPhase,lane.dt3,width,c,&mod,classicThirdPtr,preparedGain[2]):scalarSourceLevel(sourceLevels[2],third)):0.0;
                        const auto oscillatorInput=originalMix?weights[0]*audibleA+weights[1]*audibleB:audibleA+mix*(audibleB-audibleA);
                        const auto noiseSample=lane.noise.next();
                        double mixed;
                        if (independentRing) {
                            // On TI2 the ring product enters after oscillator section gain.
                            const double dry = ti2SectionGain_?
                                c[sourceSectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub)+
                                    c[sectionLevel]*c[osc3Level]*audibleThird:
                                c[sectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub+c[osc3Level]*audibleThird);
                            mixed=dry+c[ringLevel]*a*b+c[noiseLevel]*noiseSample;
                        } else {
                            mixed = ti2SectionGain_?
                                c[sourceSectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub)+
                                    c[sectionLevel]*c[osc3Level]*audibleThird+c[sectionLevel]*c[ringLevel]*a*b+c[noiseLevel]*noiseSample:
                                c[sectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub+c[osc3Level]*audibleThird+c[ringLevel]*a*b)+c[noiseLevel]*noiseSample;
                        }
                        const double input=mixed*inputReciprocal;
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
                            if(useParallelMix)filtered=parallelWeights[0]*first+parallelWeights[1]*second;
                            else filtered = first + c[balance] * (second - first);
                        } else {
                            // Serial balance0 selects F1; keep F2 history running.
                            // Other serial balance coordinates remain approximate.
                            const double tapMix = c[serialFirst];
                            filtered = tapMix >= 1.0 ? first : tapMix <= 0.0 ? second :
                                first * tapMix + second * (1.0 - tapMix);
                        }
                        sample.left += filtered * lane.panLeft;
                        sample.right += filtered * lane.panRight;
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
                    const double scale = amp * velocityGain * std::clamp(1.0 + mod.amplitude, 0.0, 2.0) / (patch_.ti2UnisonMix?1:count);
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
            Stereo ingress{sum.left*c[gain],sum.right*c[gain]};
            if(patch_.ti2OutputHighpass&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasOutputHighpass) {
                const auto read=[&](unsigned channel,double value){
                    const auto word=int32_t(std::clamp(std::llround(bounded(value,-1.0,8388607.0/8388608.0,0.0)*8388608.0),-8388608LL,8388607LL));
                    return outputHighpass_[channel].sample(outputHighpassCoefficients_,word)/8388608.0;
                };
                ingress={read(0,ingress.left),read(1,ingress.right)};
            }
            // The recovered global bus HP precedes further firmware processing.
            // Its placement relative to all approximate native effects is unproved.
            const Stereo output = effects_.process(ingress);
            left[i] = static_cast<float>(std::clamp(output.left, -1.0, 1.0));
            right[i] = static_cast<float>(std::clamp(output.right, -1.0, 1.0));
        }
    }
    void renderPaired(float* left, float* right, std::size_t frames) {
        if(frames)effectsProcessed_=true;
        // Routing may change between event segments, never within this call.
        const bool nativeSecondPhase=nativeWavePhase(1,patch_.oscillator2);
        const auto sourceLevels=prepareSourceLevels();
        // Remember pure components only when a later gain/FM consumer can
        // reuse them. Ordinary Classic rendering needs no memo writes.
        const bool classicGainMemo=patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic;
        const bool classicMemoA=patch_.oscillator1==Waveform::classic&&(classicGainMemo||(nativeSecondPhase&&patch_.ti2WaveFmAmount));
        const bool classicMemoB=patch_.oscillator2==Waveform::classic&&classicGainMemo;
        const bool classicMemoThird=patch_.oscillator3==Waveform::classic&&classicGainMemo;
        const bool parallelFilters=patch_.filterRouting==FilterRouting::parallel || patch_.filterRouting==FilterRouting::split;
        const bool useParallelMix=ti2FiltersLoaded_ && ti2FilterTables_.hasParallelMix && patch_.ti2ParallelMix &&
            patch_.ti2ClassicFilters && patch_.filterRouting==FilterRouting::parallel &&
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
            std::array<double, 2> lfo{};
            for (std::size_t index=0; index<lfo.size(); ++index) {
                if (lfoOutputNeeded_[index])
                    lfo[index]=lfos_[index].process(patch_.lfos[index].waveform,c[lfoRate1+index],sampleRate_);
                else
                    lfos_[index].advance(c[lfoRate1+index],sampleRate_);
            }
            const auto parallelWeights=useParallelMix?ti2::parallelMixWeights(ti2FilterTables_,
                int32_t(std::llround(c[balance]*127*65536))):std::array<double,2>{0,0};
            // All lanes and voices use this frame's identical section balance.
            const double subMix=nativeHyperSub?0:c[subLevel];
            const bool independentRing=recoveredRingMix && c[ringLevel]!=0.0;
            // Recovered TI2 oscillator balance keeps the dry mix independent of the ring send.
            const double inputDenominator=std::max(1.0,c[mainLevel]+subMix+c[noiseLevel]+c[osc3Level]+
                (recoveredRingMix?0.0:c[ringLevel]));
            // One division per frame. Multiplication can differ by a double
            // rounding bit; the private reciprocal trial screens raw audio.
            const double inputReciprocal=1.0/inputDenominator;
            Stereo sum{};
            for (auto& voice : voices_) {
                if (!voice.envelope.active() && voice.fade == 0.0) continue;
                Stereo sample{};
                if (voice.envelope.active()) {
                    const double amp = voice.envelope.process(patch_.amplitude, envelopeRates_[0]);
                    const double filterEnv = voice.filterEnvelope.process(patch_.filterEnvelope, envelopeRates_[1]);
                    const std::array<double, 2> modEnv{{voice.modEnvelopes[0].process(patch_.modulationEnvelopes[0], envelopeRates_[2]),
                        voice.modEnvelopes[1].process(patch_.modulationEnvelopes[1], envelopeRates_[3])}};
                    const bool updateControls = voice.tick == 0 || fineFrame.sourceAdmission;
                    const Modulation mod = modulation(voice, lfo, modEnv, amp, filterEnv, c[wheel], c[pressure], updateControls);
                    if (updateControls) updateVoice(voice, c, mod, filterEnv,detuneRatios);
                    voice.tick = (voice.tick + 1) % 16;
                    const double minWidth=patch_.ti2ClassicPulseWidth?0.0:0.05,maxWidth=patch_.ti2ClassicPulseWidth?1.0:0.95;
                    const double width = std::clamp(c[pulse] + mod.pulseWidth, minWidth, maxWidth);
                    const double width2 = std::clamp(c[pulse2] + mod.pulseWidth, minWidth, maxWidth);
                    const double mix = std::clamp(c[oscMix] + mod.oscillatorMix, 0.0, 1.0);
                    // The gain mapping follows this voice's modulation, but
                    // does not depend on any lane's pitch or sample phase.
                    std::array<ClassicGain,3> classicGain;
                    std::array<const ClassicGain*,3> preparedGain{{nullptr,nullptr,nullptr}};
                    if(count>1 && patch_.ti2ClassicSourceGain && ti2OscillatorsLoaded_ && ti2Oscillators_.hasClassic) {
                        const std::array<Waveform,3> kinds{{patch_.oscillator1,patch_.oscillator2,patch_.oscillator3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || c[osc3Level]>0)) {
                                classicGain[source]=prepareClassicGain(source,c,&mod);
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
                    const bool paired=pairedFilterProcessing_ && count>1 &&
                        voice.lanes[0].filter1.recoveredWordKernel(patch_.filter1Mode) &&
                        voice.lanes[0].filter2.recoveredWordKernel(patch_.filter2Mode);
                    std::array<double,8> filterInputs{};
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
                            a = oscillatorSample(lane.osc1, lane.hyper[0], hyperCache, lane.wavePhase[0], lane.wavePWM[0], lane.grain[0], lane.waveControls[0], lane.waveControlIds[0], lane.decodedWave[0], patch_.oscillator1, lane.dt1, width, 0, c, &mod,0,lane.preparedPitch[0],lane.source1CycleFraction,classicAPtr);
                        double carrierStep = lane.dt2;
                        if (!nativeSecondPhase&&patch_.fmMode == FmMode::linear) carrierStep *= 1.0 + c[fmDepth] * a;
                        else if (!nativeSecondPhase&&patch_.fmMode == FmMode::exponential) carrierStep *= std::exp2(c[fmDepth] * a / 12.0);
                        const double carrierPhase = lane.osc2.phase();
                        double b = oscillatorSample(lane.osc2, lane.hyper[1], hyperCache, lane.wavePhase[1], lane.wavePWM[1], lane.grain[1], lane.waveControls[1], lane.waveControlIds[1], lane.decodedWave[1], patch_.oscillator2, carrierStep, width2, 1, c, &mod, (nativeSecondPhase&&patch_.ti2WaveFmAmount?(originalClassic?classicVoice->lastOutput:nativeFMSource(masterPhase,lane.dt1,width,a,c,&mod,classicAPtr)):0),carrierStep==lane.dt2?lane.preparedPitch[1]:ti2::unpreparedOscillatorPitch,false,classicBPtr) + lane.syncCorrection;
                        lane.syncCorrection = 0.0;
                        if (patch_.oscillatorSync && lane.osc1.phase() < masterPhase) {
                            const double masterStep = std::clamp(lane.dt1, 1e-9, 0.45);
                            const double fraction = std::clamp((1.0 - masterPhase) / masterStep, 0.0, 1.0);
                            const double step = std::clamp(carrierStep, -0.45, 0.45);
                            const double effectiveWidth = std::clamp(width2, std::abs(step), 1.0 - std::abs(step));
                            const double before = oscillatorAt(patch_.oscillator2, carrierPhase + fraction * step, step, effectiveWidth, 1, c, &mod);
                            const double jump = oscillatorAt(patch_.oscillator2, 0.0, step, effectiveWidth, 1, c, &mod) - before;
                            // Fractional two-sample correction for the sync reset's value discontinuity.
                            b += 0.5 * jump * (1.0 - fraction) * (1.0 - fraction);
                            lane.syncCorrection = -0.5 * jump * fraction * fraction;
                            lane.osc2.reset((1.0 - fraction) * step);
                            if(nativeSecondPhase) {
                                lane.wavePhase[1].phase=ti2::oscillatorPhaseWord(lane.osc2.phase());
                                lane.wavePhase[1].cursor=lane.wavePhase[1].blockFrames;lane.wavePhase[1].needsInitialization=false;
                            }
                        }
                        // Preserve the inaudible sub's phase clock without
                        // evaluating its stateless waveform until it contributes.
                        double sub=0;
                        if(subMix!=0)sub=lane.sub.process(subWave,lane.dtSub,0.5);
                        else lane.sub.advance(lane.dtSub);
                        const double thirdPhase=lane.osc3.phase();
                        const double third = c[osc3Level] > 0.0 ? oscillatorSample(lane.osc3, lane.hyper[2], hyperCache, lane.wavePhase[2], lane.wavePWM[2], lane.grain[2], lane.waveControls[2], lane.waveControlIds[2], lane.decodedWave[2], patch_.oscillator3, lane.dt3, width, 2, c, &mod,0,lane.preparedPitch[2],false,classicThirdPtr) : 0.0;
                        const auto audibleA=sourceLevels[0]==SourceLevelKind::classicMorph?
                            oscillatorLevel(0,patch_.oscillator1,a,masterPhase,lane.dt1,width,c,&mod,classicAPtr,preparedGain[0]):scalarSourceLevel(sourceLevels[0],a);
                        const auto audibleB=sourceLevels[1]==SourceLevelKind::classicMorph?
                            oscillatorLevel(1,patch_.oscillator2,b,carrierPhase,carrierStep,width2,c,&mod,classicBPtr,preparedGain[1]):scalarSourceLevel(sourceLevels[1],b);
                        const auto audibleThird=c[osc3Level]>0.0?(sourceLevels[2]==SourceLevelKind::classicMorph?
                            oscillatorLevel(2,patch_.oscillator3,third,thirdPhase,lane.dt3,width,c,&mod,classicThirdPtr,preparedGain[2]):scalarSourceLevel(sourceLevels[2],third)):0.0;
                        const auto oscillatorInput=originalMix?weights[0]*audibleA+weights[1]*audibleB:audibleA+mix*(audibleB-audibleA);
                        const auto noiseSample=lane.noise.next();
                        double mixed;
                        if (independentRing) {
                            // On TI2 the ring product enters after oscillator section gain.
                            const double dry = ti2SectionGain_?
                                c[sourceSectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub)+
                                    c[sectionLevel]*c[osc3Level]*audibleThird:
                                c[sectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub+c[osc3Level]*audibleThird);
                            mixed=dry+c[ringLevel]*a*b+c[noiseLevel]*noiseSample;
                        } else {
                            mixed = ti2SectionGain_?
                                c[sourceSectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub)+
                                    c[sectionLevel]*c[osc3Level]*audibleThird+c[sectionLevel]*c[ringLevel]*a*b+c[noiseLevel]*noiseSample:
                                c[sectionLevel]*(c[mainLevel]*oscillatorInput+subMix*sub+c[osc3Level]*audibleThird+c[ringLevel]*a*b)+c[noiseLevel]*noiseSample;
                        }
                        const double input=mixed*inputReciprocal;
                        if(paired){filterInputs[index]=input;continue;}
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
                            if(useParallelMix)filtered=parallelWeights[0]*first+parallelWeights[1]*second;
                            else filtered = first + c[balance] * (second - first);
                        } else {
                            // Serial balance0 selects F1; keep F2 history running.
                            // Other serial balance coordinates remain approximate.
                            const double tapMix = c[serialFirst];
                            filtered = tapMix >= 1.0 ? first : tapMix <= 0.0 ? second :
                                first * tapMix + second * (1.0 - tapMix);
                        }
                        sample.left += filtered * lane.panLeft;
                        sample.right += filtered * lane.panRight;
                    }
                    if(paired)for(std::size_t index=0;index<count;index+=2) {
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
                                if(useParallelMix)filtered=parallelWeights[0]*first[j]+parallelWeights[1]*second[j];
                                else filtered=first[j]+c[balance]*(second[j]-first[j]);
                            } else {
                                const double tapMix=c[serialFirst];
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
                    const double scale = amp * velocityGain * std::clamp(1.0 + mod.amplitude, 0.0, 2.0) / (patch_.ti2UnisonMix?1:count);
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
            Stereo ingress{sum.left*c[gain],sum.right*c[gain]};
            if(patch_.ti2OutputHighpass&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasOutputHighpass) {
                const auto read=[&](unsigned channel,double value){
                    const auto word=int32_t(std::clamp(std::llround(bounded(value,-1.0,8388607.0/8388608.0,0.0)*8388608.0),-8388608LL,8388607LL));
                    return outputHighpass_[channel].sample(outputHighpassCoefficients_,word)/8388608.0;
                };
                ingress={read(0,ingress.left),read(1,ingress.right)};
            }
            // The recovered global bus HP precedes further firmware processing.
            // Its placement relative to all approximate native effects is unproved.
            const Stereo output = effects_.process(ingress);
            left[i] = static_cast<float>(std::clamp(output.left, -1.0, 1.0));
            right[i] = static_cast<float>(std::clamp(output.right, -1.0, 1.0));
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
        gain, envAmount, keyTrack, velocityCutoff, balance, pan, lfoRate1, lfoRate2, osc3Level, osc1Transpose, osc2Transpose, osc3Transpose, osc3Detune, ringLevel, mainLevel, fmDepth, unisonDetune, unisonSpread, tablePosition1, tablePosition2, tablePosition3, classicShape1, classicShape2, classicShape3, sectionLevel, filterEnv1,filterEnv2,filterKey1,filterKey2,filterVelEnv1,filterVelEnv2,filterVelQ1,filterVelQ2, sourceSectionLevel, serialFirst, classicPosition1,classicPosition2,classicPosition3,classicFollow1,classicFollow2, bend, wheel, pressure, controlCount };
    // Ephemeral, caller-owned components for one source sample. It never
    // stores oscillator clocks, random state or control history.
    struct ClassicComponents {
        // A value is read only after its corresponding ready bit was set.
        double spectral,saw,pulse;
        unsigned ready=0;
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
        double dt1 = 0.0, dt2 = 0.0, dt3 = 0.0, dtSub = 0.0;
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
        unsigned tick = 0,ti2VelocityDepth=128;
        double ti2VelocityGain=1.0;
        std::uint64_t serial = 0;
    };
    struct Voice : VoiceState {
        std::array<Lane, 8> lanes{};
    };
    struct Modulation { double pitch = 0.0, cutoff1 = 0.0, cutoff2 = 0.0, pulseWidth = 0.0,
        oscillatorMix = 0.0, amplitude = 0.0, pan = 0.0;
        std::array<double, 3> wavetable{}, classic{};
    };
    ClassicGain prepareClassicGain(std::size_t index,const std::array<double,controlCount>& controls,const Modulation* mod) const {
        const auto rawShape=std::clamp(controls[classicShape1+index]+(mod?mod->classic[index]:0.0),0.0,1.0)*127;
        const auto shape=int32_t(std::clamp(std::llround(rawShape*65536.0),0LL,8388607LL));
        const auto weights=ti2::classicAudibleWeights(shape);
        const auto originalShape=rawShape/127;
        const auto morphRaw=originalShape*127;
        return {weights,originalShape,morphRaw,shape<0x400000};
    }
    // Source-local ratios are pure functions of the complete final exponent.
    // Keep these three last values across voices/control ticks/render calls;
    // all note/keyfollow/detune contributions are already present in each key.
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
        if(patch.ti2UnisonMix&&(!tables.hasRawPitch||!patch.ti2PitchControls))return false;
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
    double classicSpectralAt(std::size_t index,double phase,double increment,double width,const std::array<double,controlCount>& controls) const {
        const double position=std::clamp(controls[classicPosition1+index],0.0,63.0);
        const unsigned first=unsigned(position);const double blend=position-first;
        const auto read=[&](unsigned id) {
            if(ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic)return ti2::classicSpectralSample(ti2Oscillators_,id,ti2::oscillatorPhaseWord(phase))/8388608.0;
            if(id<2){Oscillator wave;wave.reset(phase+(id?.75:0));return wave.process(id?Waveform::triangle:Waveform::sine,increment,width,patch_.ti2ClassicPulseWidth);}
            return classicWaves_&&classicWaves_->tables[id].ready()?classicWaves_->tables[id].sample(phase,increment,0,true,wavetableBackend_):0.0;
        };
        const double a=read(first);return blend==0?a:a+blend*(read(std::min(first+1,63u))-a);
    }
    double oscillatorAt(Waveform wave, double phase, double increment, double width, std::size_t index,
                        const std::array<double, controlCount>& controls, const Modulation* mod = nullptr,
                        DecodedWaveLookup* lookup=nullptr,ClassicComponents* classic=nullptr) const {
        if(wave==Waveform::wavetable && ti2WavesLoaded_ && ti2Waves_.has(patch_.wavetableIds[index])) {
            const unsigned id=patch_.wavetableIds[index],sharpness=patch_.wavetableSharpness[index];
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
                const auto offset=ti2::wavePWMWidth(int32_t(patch_.ti2WavePWMWidth[index])*66052,0);
                return ti2::wavePWMMix(first,ti2::waveSampleBounded(table,ti2::OscillatorRandom::wrap(int64_t(signedPhase)+offset),c))/8388608.0;
            }
            return first/8388608.0;
        }
        if (wave == Waveform::wavetable) {
            const auto read=[&](double p){return wavetables_->tables[patch_.wavetableIds[index]].sample(p,increment,
                controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),patch_.wavetableInterpolation[index],wavetableBackend_);};
            const auto first=read(phase);
            if(!patch_.ti2WavePWM[index])return first;
            const auto offset=ti2::wavePWMWidth(int32_t(patch_.ti2WavePWMWidth[index])*66052,0);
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
                const auto value=classicSpectralAt(index,phase,increment,width,controls);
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
                    classic && (classic->ready&1)?classic->spectral:classicSpectralAt(index,phase,increment,width,controls):0.0;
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
        if(std::abs(controls[classicShape1]+mod.classic[0]-shape/127.0)>1e-12)return reject();
        if(shape&&std::abs(controls[oscMix]+mod.oscillatorMix-1)>1e-12)return reject();
        if(lane.rawPitchReady) {
            if(patch_.ti2CoarseRaw[0]!=64||patch_.ti2CoarseRaw[1]!=64||patch_.ti2KeyfollowRaw[0]!=96||patch_.ti2KeyfollowRaw[1]!=96||
               std::abs(controls[bend]+mod.pitch)>1e-12||std::abs(controls[osc1Transpose])>1e-12||std::abs(controls[osc2Transpose])>1e-12||std::abs(controls[detune])>1e-12)return reject();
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
        const auto spectralSample=classic&&(classic->ready&1)?classic->spectral:classicSpectralAt(0,phase,increment,width,c);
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
                patch_.ti2GrainShift[index],patch_.ti2GrainSpread[index]);
            for(unsigned j=0;j<(grain.controls.complex?2u:1u);++j)grain.scale[j].begin(grain.controls.ratio[j]);
            grain.half.begin();grain.active=true;
        }
        const auto identity=patch_.wavetableIds[index];const auto& table=ti2Waves_.waves[identity];
        if(boundary||grain.identity!=identity) {
            grain.identity=identity;
            const auto position=int32_t(std::llround(std::clamp(controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),0.0,1.0)*8388604.0));
            const auto sharpness=ti2::waveIndexSharpness(ti2Waves_,patch_.wavetableSharpness[index]);
            for(unsigned j=0;j<(grain.controls.complex?2u:1u);++j)grain.lookup[j]=ti2::waveControls(table,grain.controls.increment[j],position,sharpness);
        }
        const auto amount=index==1?ti2::wavetableFMAmount(patch_.ti2WaveFmAmount):0;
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
                    ti2::waveIndexSharpness(ti2Waves_,patch_.wavetableSharpness[index]));
            }
            const bool pwmBoundary=phaseState.cursor==phaseState.blockFrames||!pwm.active;
            const auto amount=index==1?ti2::wavetableFMAmount(patch_.ti2WaveFmAmount):0;
            const auto phase=phaseState.sample(fmInput,incrementWord,amount,patch_.ti2WaveFmMode+1,
                ti2::wavetableInitialPhase(patch_.ti2OscInitPhase,index),oscillatorRandom_);
            if(patch_.ti2WavePWM[index]) {
                if(pwmBoundary) {
                    const auto detune=ti2::wavePWMDetuneControl(ti2Oscillators_,patch_.ti2WavePWMDetune[index]);
                    const auto drift=pwm.drift.advance(ti2Oscillators_,detune,incrementWord,oscillatorRandom_);
                    pwm.shift.begin(ti2::wavePWMWidth(int32_t(patch_.ti2WavePWMWidth[index])*66052,drift));pwm.active=true;
                }
            } else pwm.active=false;
            oscillator.reset(double(uint32_t(phase)&0xffffffu)/16777216.0);
            const auto first=originalWaveSample(patch_.wavetableIds[index],phase,waveControl);
            return (patch_.ti2WavePWM[index]?ti2::wavePWMMix(first,originalWaveSample(patch_.wavetableIds[index],pwm.shift.sample(phase),waveControl)):first)/8388608.0;
        }
        if(ti2OscillatorsLoaded_ && patch_.ti2HyperSaw[index] && wave==Waveform::saw) {
            oscillator.advance(increment);
            return hyper.process(ti2Oscillators_,increment,patch_.hyperDensity[index],patch_.hyperSpread[index],
                index==0?unsigned(std::clamp(std::llround(controls[subLevel]*127),0LL,127LL)):0,
                patch_.hyperSync[index],oscillatorRandom_,preparedPitch,hyperCache?&(*hyperCache)[index]:nullptr);
        }
        if(wave==Waveform::sine&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic) {
            const auto sample=oscillatorAt(wave,oscillator.phase(),increment,width,index,controls,mod);
            if(fractionalClassic)oscillator.advance(increment);else oscillator.advance24(increment);
            return sample;
        }
        if (wave != Waveform::wavetable && wave != Waveform::classic) return oscillator.process(wave, increment, width,patch_.ti2ClassicPulseWidth);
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
        voice.envelope.stop(patch_.amplitude.release, sampleRate_);
        voice.filterEnvelope.stop(patch_.filterEnvelope.release, sampleRate_);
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
    }
    double cutoffMaximum(unsigned which) const {
        return ti2FiltersLoaded_?filterCutoffMaximum(patch_,sampleRate_,which):sampleRate_*.45;
    }
    void setTargets(bool immediate) {
        controlsSettled_=false;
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
            patch_.classicShapes[0], patch_.classicShapes[1], patch_.classicShapes[2],patch_.oscillatorSectionGain,patch_.filter1EnvelopeOctaves,patch_.filter2EnvelopeOctaves,patch_.filter1KeyTracking,patch_.filter2KeyTracking,patch_.filter1VelocityEnvelope,patch_.filter2VelocityEnvelope,patch_.filter1VelocityResonance,patch_.filter2VelocityResonance,
            ti2SectionGain_?ti2::oscillatorSectionGain(ti2Tables_,unsigned(std::llround(patch_.oscillatorSectionGain*64))):patch_.oscillatorSectionGain,patch_.filterBalance==0.0?1.0:0.0,
            patch_.classicWaveIds[0]+patch_.classicWaveBlends[0],patch_.classicWaveIds[1]+patch_.classicWaveBlends[1],patch_.classicWaveIds[2]+patch_.classicWaveBlends[2],patch_.classicKeyFollow[0],patch_.classicKeyFollow[1]}};
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (immediate) controls_[i].reset(values[i]); else controls_[i].target(values[i]);
        }
        effects_.setSettings(patch_.effects, tempo_, immediate);
    }
    Modulation modulation(const Voice& voice, const std::array<double, 2>& lfo,
        const std::array<double, 2>& env, double amp, double filterEnv, double wheelValue, double pressureValue, bool updateControls = true) const {
        Modulation result;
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
    std::uint64_t filterTableGeneration_=0;
    void invalidateFilterDesignCache() noexcept {
        for(auto& stamp:filterCopyStamps_)stamp={};
        for(auto& entry:filterDesignCache_)entry.ready=false;
        filterDesignLastIndices_.fill(2*voiceCount);
    }
    const FilterDesignEntry& filterDesign(std::size_t slot,double hz,double q,FilterMode mode,bool serial6) {
        const FilterDesignKey key{hz,q,sampleRate_,mode,patch_.analogDriveRaw,serial6,
            ti2FiltersLoaded_ && patch_.ti2ClassicFilters,filterTableGeneration_};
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
        const double base = voice.frequency * std::exp2((c[bend] + std::clamp(mod.pitch, -48.0, 48.0)) / 12.0) / sampleRate_;
        const double common = c[envAmount] * filterEnv + c[keyTrack] * (voice.note - 60.0) / 12.0 +
            c[velocityCutoff] * voice.velocity;
        const double key=(voice.note-double(patch_.filterKeytrackBase))/12;
        const double env1=c[filterEnv1]*(patch_.filter1EnvelopePositive?1:-1)*std::clamp(1+c[filterVelEnv1]*(voice.velocity-1),0.,2.);
        const double env2=c[filterEnv2]*(patch_.filter2EnvelopePositive?1:-1)*std::clamp(1+c[filterVelEnv2]*(voice.velocity-1),0.,2.);
        const double q1=std::clamp(c[Engine::q1]+9.5*c[filterVelQ1]*voice.velocity,.5,10.);
        const double q2=std::clamp(c[Engine::q2]+9.5*c[filterVelQ2]*voice.velocity,.5,10.);
        const double hz1 = std::clamp(c[cutoff1] * std::exp2(std::clamp(common + env1*filterEnv+c[filterKey1]*key + mod.cutoff1, -16.0, 16.0)), 20.0, cutoffMaximum(0));
        const double hz2 = std::clamp(c[cutoff2] * std::exp2(std::clamp(common + env2*filterEnv+c[filterKey2]*key + mod.cutoff2, -16.0, 16.0)), 20.0, cutoffMaximum(1));
        const auto count = static_cast<std::size_t>(patch_.unison);
        const auto lanePosition=[count](size_t index) {
            return count>1?2.0*index/static_cast<double>(count-1)-1.0:0.0;
        };
        // Pure ratios survive event-segment boundaries. The lane count and
        // cents are both keys; all voices share a matching preparation.
        if(detuneRatios.count!=count || detuneRatios.cents!=c[unisonDetune]) {
            detuneRatios.count=count;
            detuneRatios.cents=c[unisonDetune];
            for(size_t index=0;index<count;++index)
                detuneRatios.ratios[index]=std::exp2(lanePosition(index)*c[unisonDetune]/1200.0);
        }
        // Skip only unchanged coefficient payload copies. Every lane retains
        // its original processing, clocks and analog-noise injection tick.
        const auto voiceIndex=std::size_t(&voice-voices_.data());
        const auto cacheBase=voiceIndex*2;
        const std::array<const FilterDesignEntry*,2> filterTemplates{{
            &filterDesign(cacheBase,hz1,q1,patch_.filter1Mode,patch_.ti2Serial6 || patch_.filterRouting==FilterRouting::serial6),
            &filterDesign(cacheBase+1,hz2,q2,patch_.filter2Mode,false)}};
        auto& stamp=filterCopyStamps_[voiceIndex];
        const std::array<std::uint8_t,2> designIndices{{
            static_cast<std::uint8_t>(filterTemplates[0]-filterDesignCache_.data()),
            static_cast<std::uint8_t>(filterTemplates[1]-filterDesignCache_.data())}};
        const std::array<bool,2> copyTemplates{{
            stamp.count!=count || stamp.indices[0]!=designIndices[0] || stamp.versions[0]!=filterTemplates[0]->version,
            stamp.count!=count || stamp.indices[1]!=designIndices[1] || stamp.versions[1]!=filterTemplates[1]->version}};
        const std::array<bool,2> applyTemplates{{
            copyTemplates[0] || analogFilterMode(patch_.filter1Mode),
            copyTemplates[1] || analogFilterMode(patch_.filter2Mode)}};
        // Prepared sources overwrite these generic increments below. Keep the
        // relative correction here for fine/detune and resource fallthroughs.
        const auto sourceKeyfollow=[&](unsigned source) {
            if(!ti2ClassicKeyfollow_||!patch_.ti2PitchControls)return 0.0;
            return ti2::classicKeyfollowSemitones(patch_.ti2KeyfollowRaw[source],unsigned(voice.note));
        };
        // Source-local transpose/keyfollow factors are invariant across unison
        // lanes. Keep each original expression and multiply in the same order.
        const double sourcePitch1=sourcePitchRatio(0,(c[osc1Transpose]+sourceKeyfollow(0)) / 12.0);
        const double sourcePitch2=sourcePitchRatio(1,(c[osc2Transpose]+sourceKeyfollow(1)) / 12.0 + c[detune] / 1200.0);
        const double sourcePitch3=sourcePitchRatio(2,c[osc3Transpose] / 12.0 + c[osc3Detune] / 1200.0);
        const auto follows=[&](unsigned source,Waveform wave) {
            if(!patch_.classicKeyFollowOverride[source] || (wave==Waveform::saw && patch_.ti2HyperSaw[source]))return false;
            return wave==Waveform::sine || wave==Waveform::saw || wave==Waveform::pulse ||
                wave==Waveform::triangle || wave==Waveform::classic;
        };
        const std::array<bool,2> followEnabled{{follows(0,patch_.oscillator1),follows(1,patch_.oscillator2)}};
        std::array<double,2> followFactor{{1,1}};
        for(unsigned source=0;source<2;++source)if(followEnabled[source]) {
            const double correction=(c[classicFollow1+source]-1)*(voice.note-60)-sourceKeyfollow(source);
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
                input.commonOffset=c[bend]+std::clamp(mod.pitch,-48.0,48.0)+position*(c[unisonDetune]-100.0*patch_.ti2UnisonDetuneRaw/127.0)/100.0;
                input.sourceOffset[0]=c[osc1Transpose]-(int(patch_.ti2CoarseRaw[0])-64)-(int(patch_.ti2TransposeRaw)-64);
                input.sourceOffset[1]=c[osc2Transpose]-(int(patch_.ti2CoarseRaw[1])-64)-(int(patch_.ti2TransposeRaw)-64);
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
                    for(unsigned i=0;i<2;++i)if(effective[i])lane.preparedPitch[i]=frame.advanced[i];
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
                       zero(c[bend])&&zero(mod.pitch)&&zero(c[classicShape1]-shape)&&zero(mod.classic[0])&&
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
                        fine.commonOffset=c[bend]+std::clamp(mod.pitch,-48.0,48.0);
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
            lane.dtSub = lane.dt1 * 0.5;
            const auto applyTemplate=[&](Filter& target,const Filter& model,FilterMode mode,bool copy) {
                // Do not cache this draw or injection; order is lane1/lane2
                // for every original control tick, including cache hits.
                if(analogFilterMode(mode)) {
                    if(copy)target.configureAnalog(model.analogCoefficients(),analogDither_.next());
                    else target.injectAnalogNoise(analogDither_.next());
                } else if(copy) {
                    if(ti2FiltersLoaded_ && patch_.ti2ClassicFilters) {
                        std::array<int32_t,10> coefficients{};
                        (void)model.recoveredCoefficients(coefficients);
                        target.configureTI2(coefficients);
                    } else target.copyGenericConfigurationFrom(model);
                }
            };
            if(applyTemplates[0])applyTemplate(lane.filter1,filterTemplates[0]->model,patch_.filter1Mode,copyTemplates[0]);
            if(applyTemplates[1])applyTemplate(lane.filter2,filterTemplates[1]->model,patch_.filter2Mode,copyTemplates[1]);
            const double panPosition = std::clamp(c[pan] + mod.pan + position * c[unisonSpread], -1.0, 1.0);
            lane.panLeft = std::sqrt(1.0 - panPosition); lane.panRight = std::sqrt(1.0 + panPosition);
            if(patch_.ti2UnisonMix) {
                const auto sat=[](int64_t word){return int32_t(std::clamp(word,int64_t{-0x800000},int64_t{0x7fffff}));};
                const auto indexWord=ti2::rawUnisonIndex(unsigned(count),unsigned(index));
                const auto basePan=sat(ti2::rawPanWord(patch_.ti2PanRaw)+std::llround((c[pan]+mod.pan-(int(patch_.ti2PanRaw)-64)/64.0)*8388608.0));
                const auto spreadWord=sat(int64_t(patch_.ti2UnisonSpreadRaw)*66052+std::llround((c[unisonSpread]-patch_.ti2UnisonSpreadRaw/127.0)*8388608.0));
                const auto p=ti2::unisonPan(basePan,spreadWord,indexWord);
                const auto taper=ti2::unisonAmplitude(int64_t{0x400000}*(int64_t{1}<<24),indexWord)/4194304.0;
                // Relative to the existing mono volume adapter. Full envelope,
                // coefficient ramps, source cursors and bus quantization are not
                // replaced by this component-level experimental connection.
                lane.panLeft=taper*p.left/0x50c49c;lane.panRight=taper*p.right/0x50c49c;
            }
        }
        stamp.count=count;stamp.indices=designIndices;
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
    std::array<std::uint64_t,3> sourcePitchKeys_{};
    std::array<double,3> sourcePitchRatios_{};
    std::array<bool,3> sourcePitchReady_{};
    std::array<Voice, voiceCount> voices_{};
    std::array<Lfo, 2> lfos_{};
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
    bool ti2EffectSends_=false;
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
    bool sustain_ = false;
    std::uint64_t serial_ = 0;
    // Experimental: enable explicitly at setup after qualifying the workload.
    // Keep the shipping policy scalar while callback extremes remain mixed.
    bool pairedFilterProcessing_=false;
};
} // namespace virion
