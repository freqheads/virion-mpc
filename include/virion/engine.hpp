#pragma once
#include "classic_shape.hpp"
#include "ti2_filter_lfo_gain.hpp"
#include "ti2_high_fine_pitch.hpp"
#include "effects.hpp"
#include "virus_calibration.hpp"
#include "patch_equal.hpp"
#include "ti2_control_runtime.hpp"
#include "ti2_canonical_live_controls.hpp"
#include "ti2_canonical_source_voice_init.hpp"
#include "ti2_canonical_voice_controls.hpp"
#include "ti2_canonical_primary_frontend.hpp"
#include "ti2_canonical_source_cache.hpp"
#include "ti2_canonical_primary_source.hpp"
#include "ti2_canonical_third_source.hpp"
#include "ti2_canonical_voice_graph.hpp"
#include "ti2_canonical_work_voice_graph.hpp"
#include "ti2_canonical_voice_schedule.hpp"
#include "ti2_canonical_supervisor_schedule.hpp"
#include "ti2_canonical_retained_schedule.hpp"
#include "ti2_matrix_target.hpp"
#include "ti2_arp_phaser_frequency.hpp"
#include "polyphony_budget.hpp"
#include "arpeggiator.hpp"
#include "wavetable.hpp"
#include "ti2_waves.hpp"
#include "ti2_oscillators.hpp"
#include "ti2_wave_resources.hpp"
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
#include "ti2_lfo1_section_source.hpp"
#include "ti2_channel_volume.hpp"
#include "ti2_performance_controllers.hpp"
#include "ti2_output_highpass.hpp"
#include "ti2_voice_saturation.hpp"
#include "ti2_saturation_drive.hpp"
#include "ti2_engine_word_bus.hpp"
#include "ti2_compiled_source.hpp"
#include "ti2_word_output_runtime.hpp"
#include "ti2_engine_word_output_pending.hpp"
#include "ti2_canonical_threaded_fx_graph.hpp"
#include "ti2_canonical_graph_construction.hpp"
#include "ti2_canonical_compiled_fx.hpp"
#include "ti2_canonical_program_fx.hpp"
#include "ti2_canonical_program_builder.hpp"
#include "ti2_canonical_load_governor.hpp"
#include "ti2_canonical_global_frame.hpp"
#include "ti2_canonical_pre_serial_frame.hpp"
#include "ti2_canonical_program_messages.hpp"
#include "ti2_canonical_midi_router.hpp"
#include "ti2_canonical_note_queue.hpp"
#include "ti2_canonical_wait_epoch.hpp"
#include "ti2_canonical_esai_irq.hpp"
#include "ti2_canonical_audio_peripherals.hpp"
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <type_traits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace virion {
enum class EventType { noteOn, noteOff, sustain, pitchBend, modWheel, aftertouch, allNotesOff, panic, midiController };
struct Event {
    std::size_t offset = 0;
    EventType type = EventType::noteOn;
    int note = 60;
    double value = 100.0; // Velocity/raw MIDI CC0..127, bend semitones, other controls0..1.
};

// Original portable synthesis engine; no firmware emulation in the audio path.
class Engine {
    enum class SerialDamping : uint8_t { none,legacyHard,classic4,classic6,analog };
public:
    static constexpr std::size_t maxPolyphonicNotes = 16;
    static constexpr std::size_t maxUnisonVoicesPerNote = 8;
    static constexpr std::size_t maxSynthesisVoices = maxPolyphonicNotes * maxUnisonVoicesPerNote;
    static constexpr std::size_t synthesisVoiceBudget = 16;
    static_assert(synthesisVoiceBudget >= maxUnisonVoicesPerNote,
                  "the voice budget must accommodate at least one note");
    // Compatibility name: existing callers used voiceCount for note slots.
    static constexpr std::size_t voiceCount = maxPolyphonicNotes;
    enum class VoiceLimit { adaptiveOnly, perBank };
    using TI2WordBus=ti2::engine_word_bus::Bus<maxSynthesisVoices>;
    // Explicit stage endpoint for an original owner integration. Caller
    // supplies literal ring/history/control/schedule words, never fitted
    // native gains. Native MIDI allocation and FX output are separate owners.
    // Setup allocates; subsequent voice visits and source consumption do not.
    bool setTI2WordBus(const ti2::voice_gain::PanCoefficients& pan,
                       const TI2WordBus::Rings& originalRings) {
        if(activeVoices()||ti2PendingWordOutput_)return false;
        for(auto x:pan.x)if(!ti2::voice_gain::word(x))return false;
        for(auto x:pan.y)if(!ti2::voice_gain::word(x))return false;
        for(const auto& ring:originalRings)for(auto x:ring)if(!ti2::voice_gain::word(x))return false;
        ti2WordBus_=std::make_unique<TI2WordBus>(pan,originalRings);return true;
    }
    std::optional<std::uint64_t> ti2WordVoiceGeneration(unsigned voice,unsigned lane=0)const noexcept {
        if(voice>=voices_.size() || lane>=voices_[voice].usedLanes || !voices_[voice].active())return std::nullopt;
        const auto& v=voices_[voice];
        return lane && lane<v.linkedCount?v.linked[lane-1].serial:v.serial;
    }
    // Explicit original compiler/source service hook. The canonical graph owner
    // supplies its published manifest and memory access, and publishes the
    // returned journal atomically. Ordinary native rendering does not produce
    // that original compiler/control/cache schedule on its own.
    bool bindTI2CompiledSource(unsigned voice,unsigned lane,
            const ti2::descriptor_compiler::Emission& manifest,unsigned source,
            ti2::compiled_source::Owner& owner)const noexcept {
        const auto generation=ti2WordVoiceGeneration(voice,lane);
        return generation&&owner.bind(manifest,source,reinterpret_cast<std::uintptr_t>(this),
            voice*maxUnisonVoicesPerNote+lane,*generation,ti2CompiledSourceEpoch_.value);
    }
    template<class Read>
    ti2::compiled_source::Status processTI2CompiledSource(unsigned voice,unsigned lane,
            const ti2::compiled_source::Owner& owner,const Read& canonicalRead,
            ti2::compiled_source::Journal& writes,ti2::compiled_source::Result& result)const noexcept {
        const auto generation=ti2WordVoiceGeneration(voice,lane);
        if(!generation)return ti2::compiled_source::Status::ownerMismatch;
        return owner.process(reinterpret_cast<std::uintptr_t>(this),
            voice*maxUnisonVoicesPerNote+lane,*generation,canonicalRead,writes,result,ti2CompiledSourceEpoch_.value);
    }
    bool initializeTI2WordVoice(unsigned voice,unsigned lane,
                               const ti2::voice_gain::History& originalHistory) noexcept {
        const auto generation=ti2WordVoiceGeneration(voice,lane);
        return ti2WordBus_ && generation && ti2WordBus_->initialize(
            voice*maxUnisonVoicesPerNote+lane,*generation,originalHistory);
    }
    bool armTI2WordVoiceVisit(unsigned voice,unsigned lane,
                             const ti2::engine_word_bus::Visit& originalVisit) noexcept {
        if(!ti2FiltersLoaded_ || !useOrdinarySerialBalance(patch_) ||
           useSplitFilters(patch_) || useSharedUnisonFilter(patch_) || voiceSaturationMode(patch_))return false;
        const auto generation=ti2WordVoiceGeneration(voice,lane);
        return ti2WordBus_ && generation && ti2WordBus_->arm(
            voice*maxUnisonVoicesPerNote+lane,*generation,originalVisit);
    }
    TI2WordBus::Result ti2WordVoiceResult(unsigned voice,unsigned lane=0)const noexcept {
        return ti2WordBus_ && voice<voices_.size() && lane<maxUnisonVoicesPerNote?
            ti2WordBus_->result(voice*maxUnisonVoicesPerNote+lane):TI2WordBus::Result{};
    }
    template<std::size_t N>
    bool copyTI2WordVoiceSource(unsigned voice,unsigned lane,
                               std::array<std::int32_t,N>& words)const noexcept {
        return ti2WordBus_ && voice<voices_.size() && lane<maxUnisonVoicesPerNote &&
            ti2WordBus_->copySource(voice*maxUnisonVoicesPerNote+lane,words);
    }
    bool takeTI2InsertWords(unsigned originalRingOffset,
                           std::array<ti2::insert_bus::InsertVector,2>& words) noexcept {
        return ti2WordBus_ && ti2WordBus_->take(originalRingOffset,words);
    }
    // Actual word-ring consumer. The concrete original program owner supplies
    // its retained runtime and visit. This is a complete64 scheduler endpoint,
    // not a quantization of processEffects/native audio. Ring source ownership
    // and the ordinary final-source callback remain upstream admission gates.
    // A failed FX/output visit retains drained words for retry; it never falls
    // back to native audio, clears another owner, or consumes the ring twice.
    ti2::word_output::Status processTI2WordOutput(ti2::word_output::Runtime& owner,
            unsigned originalRingOffset,const ti2::word_output::Visit& visit,
            ti2::word_output::SingleOutputOwner& output,ti2::word_output::Result& result) noexcept {
        return processTI2WordOutputImpl(owner,originalRingOffset,visit,output,result,nullptr);
    }
    // All retained graphs on one executing DSP share its actual FX globals.
    // The runtime publishes them only with a successful complete output visit.
    ti2::word_output::Status processTI2WordOutput(ti2::word_output::Runtime& owner,
            unsigned originalRingOffset,const ti2::word_output::Visit& visit,
            ti2::word_output::SingleOutputOwner& output,ti2::word_output::Result& result,
            ti2::fx_global::Owner& globals) noexcept {
        return processTI2WordOutputImpl(owner,originalRingOffset,visit,output,result,&globals);
    }
private:
    ti2::word_output::Status processTI2WordOutputImpl(ti2::word_output::Runtime& owner,
            unsigned originalRingOffset,const ti2::word_output::Visit& visit,
            ti2::word_output::SingleOutputOwner& output,ti2::word_output::Result& result,
            ti2::fx_global::Owner* globals) noexcept {
        using Status=ti2::word_output::Status;
        if(originalRingOffset%64||originalRingOffset>=ti2::insert_bus::ringFrames)return Status::invalidInput;
        if(!owner.initialized())return Status::uninitialized;
        if(globals&&!globals->initialized())return Status::uninitialized;
        if(double(owner.sampleRate())!=sampleRate_)return Status::unsupportedRate;
        if(owner.owner()!=visit.owner||owner.generation()!=visit.generation)return Status::ownerMismatch;
        if(ti2PendingWordOutput_) {
            if(ti2PendingWordOutput_->owner!=visit.owner ||ti2PendingWordOutput_->generation!=visit.generation ||
               ti2PendingWordOutput_->offset!=originalRingOffset)return Status::ownerMismatch;
            if(ti2PendingWordOutput_->insertCopied!=owner.needsInsert(visit))return Status::invalidInput;
        } else {
            ti2::word_output::PendingEngineVector::Value pending;pending.owner=visit.owner;pending.generation=visit.generation;pending.offset=originalRingOffset;
            pending.insertCopied=owner.needsInsert(visit);
            if(pending.insertCopied&&!takeTI2InsertWords(originalRingOffset,pending.words))return Status::sourceUnavailable;
            ti2PendingWordOutput_=pending;
        }
        const auto status=globals?owner.process(ti2PendingWordOutput_->words,visit,output,result,*globals):
                                  owner.process(ti2PendingWordOutput_->words,visit,output,result);
        if(status==Status::applied)ti2PendingWordOutput_.reset();
        return status;
    }
public:
    // Finish once AFTER every retained program graph has contributed to this
    // Single output epoch. Literal signed24 /2^23 decoding only after POSTMIX.
    // Exactly64 floats written on success, none on failure. Host collection
    // latency is external; this complete-vector API adds no sample buffering.
    static ti2::word_output::Status finishTI2WordOutput(
            ti2::word_output::SingleOutputOwner& output,float* left,float* right) noexcept {
        if(!left||!right)return ti2::word_output::Status::invalidInput;
        ti2::word_output::Stereo words;
        const auto status=output.finishEpoch(words);
        if(status==ti2::word_output::Status::applied)ti2::word_output::Runtime::decode(words,left,right);
        return status;
    }
    explicit Engine(double sampleRate = 48000.0, VoiceLimit voiceLimit = VoiceLimit::adaptiveOnly)
        : voiceLimit_(voiceLimit) { prepare(sampleRate); }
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
        if(ti2_phaser::required(patch_) && requested!=48000.)
            throw std::invalid_argument("Native TI2 Phaser requires 48000 Hz");
        if(ti2::equalizer::required(patch_) && requested!=48000.)
            throw std::invalid_argument("Native TI2 EQ requires 48000 Hz");
        if(ti2::distortion_classic_word::CommonRuntime::selected(patch_.effects) && requested!=48000.)
            throw std::invalid_argument("Native TI2 common distortion requires 48000 Hz");
        if(ti2::distortion_rate_word::ModernRuntime::selected(patch_.effects) && requested!=48000.)
            throw std::invalid_argument("Native TI2 modern reducers require 48000 Hz");
        if(ti2::distortion_rate_word::LegacyRuntime::selected(patch_.effects) && requested!=48000.)
            throw std::invalid_argument("Native TI2 legacy reducers require 48000 Hz");
        if(ti2::distortion_classic_word::LegacyCommonRuntime::selected(patch_.effects) && requested!=48000.)
            throw std::invalid_argument("Native TI2 Digital/Rectifier require 48000 Hz");
        if(ti2::distortion_classic_word::PrimaryRuntime::selected(patch_.effects) && requested!=48000. &&
           (!effects_.ti2PrimaryDryWithoutCurves(patch_.effects)||ti2::distortion_classic_word::PrimaryRuntime::hasMixReceiver(patch_)))
            throw std::invalid_argument("Native TI2 Light/Soft/Medium require 48000 Hz");
        if(ti2::distortion_classic_word::WaveShaperRuntime::selected(patch_.effects) && requested!=48000.)
            throw std::invalid_argument("Native TI2 Wave Shaper requires 48000 Hz");
        if(ti2::distortion_spice_word::Runtime::selected(patch_.effects) && requested!=48000.)
            throw std::invalid_argument("Native TI2 spice distortion requires 48000 Hz");
        if((ti2::character::required(patch_.effects)||effects_.ti2CharacterStarted())&&
           requested!=44100.&&requested!=48000.)
            throw std::invalid_argument("Native TI2 Character requires 44100 or 48000 Hz");
        invalidateFilterDesignCache();
        controlsSettled_=false;
        sampleRate_ = requested;
        effects_.prepare(sampleRate_);
        effectsProcessed_=false;
        voiceStealPending_=VoiceSteal::none;
        for (auto& control : controls_) control.prepare(sampleRate_);
        tailDecay_ = std::exp(-1.0 / (0.003 * sampleRate_));
        patch_ = sanitizeFilterPatch(patch_,sampleRate_);
        refreshPatchComplexity();
        refreshEnvelopeRates();
        if(ti2OscillatorsLoaded_&&ti2Oscillators_.hasRawPitch)pitchAllocation_.initialize(ti2Oscillators_);
        refreshTI2Envelope(); refreshModulation(); panic(); setTargets(true); resetFineDriftLifetime();
    }
    // Setup only, while no notes/tails are sounding. Resource is copied, never
    // accessed through a host-owned pointer during rendering.
    // Install private extracted effect data outside the render callback.
    void setTI2EffectPresets(const ti2::EffectPresets& presets) { effects_.setPresets(presets); }
    bool setTI2AnalogBoostResource(ti2::AnalogBoost::Resource resource) noexcept {
        return !activeVoices() && effects_.setTI2AnalogBoostResource(std::move(resource));
    }
    bool setTI2AnalogBoostWordResource(const ti2::analog_boost_word::Resources* resource)noexcept {
        if(activeVoices()||(!resource&&(ti2::character::analogBoostRequired(patch_.effects)||
            effects_.ti2AnalogBoostStarted())))return false;
        return effects_.setTI2AnalogBoostWordResource(resource);
    }
    bool supportsTI2AnalogBoost(const Patch& patch)const noexcept {
        const bool selected=patch.effects.ti2CharacterRawValid&&patch.effects.characterType==0;
        if(!selected||(!ti2::character::analogBoostRequired(patch.effects)&&!effects_.ti2AnalogBoostStarted()))return true;
        return effects_.ti2AnalogBoostWordResource()&&(sampleRate_==44100.||sampleRate_==48000.)&&
            !effects_.ti2ResearchModels();
    }
    bool setTI2CharacterTables(const ti2::character::Tables* tables) {
        if(activeVoices()||(!tables&&(ti2::character::required(patch_.effects)||effects_.ti2CharacterStarted())))return false;
        return effects_.setTI2CharacterTables(tables);
    }
    bool supportsTI2Character(const Patch& patch)const noexcept {
        return ti2::character::selectorSupported(patch)&&effects_.supportsTI2Character(patch.effects);
    }
    bool setTI2CharacterResource(ti2::character::Effect::Resource resource) noexcept {
        if(activeVoices()||(!resource&&(ti2::character::required(patch_.effects)||effects_.ti2CharacterStarted())))return false;
        if(resource&&patch_.effects.ti2CharacterRawValid&&patch_.effects.characterType==3)return false;
        return effects_.setTI2CharacterResource(std::move(resource));
    }
    Effects::TI2CharacterStatus ti2CharacterStatus()const noexcept {return effects_.ti2CharacterStatus();}
    bool setTI2CommonDistortionTables(const ti2::distortion_classic_word::CommonTables* tables) {
        if(activeVoices()||(!tables&&(ti2::distortion_classic_word::CommonRuntime::selected(patch_.effects)||
            effects_.ti2CommonDistortionStarted())))return false;
        return effects_.setTI2CommonDistortionTables(tables);
    }
    bool supportsTI2CommonDistortion(const Patch& patch)const noexcept {
        return effects_.supportsTI2CommonDistortion(patch.effects);
    }
    bool setTI2ModernReducerTables(const ti2::distortion_rate_word::ModernTables* tables) {
        if(activeVoices()||(!tables&&(ti2::distortion_rate_word::ModernRuntime::selected(patch_.effects)||
            effects_.ti2ModernReducersStarted())))return false;
        return effects_.setTI2ModernReducerTables(tables);
    }
    bool supportsTI2ModernReducers(const Patch& patch)const noexcept {
        return effects_.supportsTI2ModernReducers(patch.effects);
    }
    bool setTI2LegacyReducerTables(const ti2::distortion_rate_word::LegacyTables* tables) {
        if(activeVoices()||(!tables&&(ti2::distortion_rate_word::LegacyRuntime::selected(patch_.effects)||
            effects_.ti2LegacyReducersStarted())))return false;
        return effects_.setTI2LegacyReducerTables(tables);
    }
    bool supportsTI2LegacyReducers(const Patch& patch)const noexcept {
        return effects_.supportsTI2LegacyReducers(patch.effects);
    }
    bool setTI2LegacyCommonDistortionTables(const ti2::distortion_classic_word::LegacyCommonTables* tables) {
        if(activeVoices()||(!tables&&(ti2::distortion_classic_word::LegacyCommonRuntime::selected(patch_.effects)||
            effects_.ti2LegacyCommonDistortionStarted())))return false;
        return effects_.setTI2LegacyCommonDistortionTables(tables);
    }
    bool supportsTI2LegacyCommonDistortion(const Patch& patch)const noexcept {
        return effects_.supportsTI2LegacyCommonDistortion(patch.effects);
    }
    bool setTI2PrimaryDistortionTables(const ti2::distortion_classic_word::PrimaryTables* tables) {
        if(tables&&ti2::distortion_classic_word::PrimaryRuntime::selected(patch_.effects)&&!tables->supports(patch_.effects.distortionType)&&
           (!effects_.ti2PrimaryDryWithoutCurves(patch_.effects)||ti2::distortion_classic_word::PrimaryRuntime::hasMixReceiver(patch_)))return false;
        if(activeVoices()||(!tables&&(ti2::distortion_classic_word::PrimaryRuntime::selected(patch_.effects)||
            ti2::distortion_classic_word::WaveShaperRuntime::selected(patch_.effects)||
            effects_.ti2WaveShaperDistortionStarted()||effects_.ti2PrimaryDistortionStarted())))return false;
        return effects_.setTI2PrimaryDistortionTables(tables);
    }
    bool supportsTI2PrimaryDistortion(const Patch& patch)const noexcept {
        if(ti2::distortion_classic_word::PrimaryRuntime::selected(patch.effects)&&
           ti2::distortion_classic_word::PrimaryRuntime::hasMixReceiver(patch)&&!effects_.ti2PrimaryUsableTables(patch.effects))return false;
        return effects_.supportsTI2PrimaryDistortion(patch.effects);
    }
    bool supportsTI2WaveShaperDistortion(const Patch& patch)const noexcept {
        return effects_.supportsTI2WaveShaperDistortion(patch.effects);
    }
    bool setTI2SpiceDistortionTables(const ti2::distortion_spice_word::Tables* tables) {
        if(activeVoices()||(!tables&&(ti2::distortion_spice_word::Runtime::selected(patch_.effects)||
            effects_.ti2SpiceDistortionStarted())))return false;
        return effects_.setTI2SpiceDistortionTables(tables);
    }
    bool supportsTI2SpiceDistortion(const Patch& patch)const noexcept {
        return effects_.supportsTI2SpiceDistortion(patch.effects);
    }
    bool setTI2PhaserTables(const ti2_phaser::words::Tables* tables) noexcept {
        if(activeVoices() || (!tables && (ti2_phaser::required(patch_) ||
            (patch_.effects.ti2PhaserRawValid && effects_.ti2PhaserAllocated()))))return false;
        effects_.setTI2PhaserTables(tables);
        return true;
    }
    bool supportsTI2Phaser(const Patch& patch)const noexcept {
        const bool running=patch.effects.ti2PhaserRawValid && effects_.ti2PhaserAllocated();
        return !(ti2_phaser::required(patch)||running) || (effects_.hasTI2PhaserTables() &&
            sampleRate_==48000. && !effects_.ti2ResearchModels());
    }
    bool setTI2EqualizerTables(const ti2::equalizer::Tables* tables)noexcept {
        if(activeVoices() || (!tables && (ti2::equalizer::required(patch_) ||
            (patch_.effects.ti2EqualizerRawValid&&effects_.ti2EqualizerStarted()))))return false;
        return effects_.setTI2EqualizerTables(tables);
    }
    bool supportsTI2Equalizer(const Patch& patch)const noexcept {
        if(!patch.effects.ti2EqualizerRawValid)return true;
        if(!ti2::equalizer::required(patch) && !effects_.ti2EqualizerStarted())return true;
        return sampleRate_==48000. && !effects_.ti2ResearchModels() &&
            effects_.hasTI2EqualizerTables() && effects_.supportsTI2Equalizer(patch.effects);
    }
    bool hasTI2AmplitudeVelocityResource() const noexcept {
        return ti2TablesLoaded_ && ti2Tables_.hasVelocityGuard &&
            ti2::amplitudeVelocityWord(ti2Tables_,64,127)>0;
    }
    bool setTI2EnvelopeTables(const ti2::EnvelopeTables& tables) {
        if(activeVoices() || (sampleRate_!=44100 && sampleRate_!=48000))return false;
        const auto valid=[](const auto& data,bool ascending) {
            for(std::size_t i=0;i<data.size();++i) {
                if(data[i]<0 || data[i]>0x7fffff)return false;
                if(i && (ascending?data[i]<data[i-1]:data[i]>data[i-1]))return false;
            }
            return true;
        };
        if((tables.hasLfoKeyfollow&&(!valid(tables.lfoKeyfollow,true)||tables.lfoKeyfollow[16]!=0x80000))||
           (tables.hasLfoExponential&&std::any_of(tables.lfoExponential.begin(),tables.lfoExponential.end(),
                [](auto word){return word< -8388608 || word>8388607;}))||
           (tables.hasLfoSawInverse&&(!tables.hasLfoExponential||
                std::any_of(tables.lfoSawInverse.begin(),tables.lfoSawInverse.end(),
                    [](auto word){return word< -8388608 || word>8388607;})))||
           (tables.hasVelocityGuard&&(tables.velocityGuard< -8388608||tables.velocityGuard>8388607))||
           !tables.hasSustainSlope || !valid(tables.attack,false) ||
           !valid(tables.decay,false) || !valid(tables.sustain,true))return false;
        // Nonzero coefficients are required to leave attack/release stages.
        if(tables.attack.back()==0 || tables.decay[32]==0)return false;
        if(patch_.ti2AmplitudeVelocity && (!tables.hasVelocityGuard ||
            ti2::amplitudeVelocityWord(tables,64,127)<=0))return false;
        ti2Tables_=tables;ti2TablesLoaded_=true;refreshTI2Envelope();
        refreshEnvelopeRates();
        tiLfo2PatchVolumeReference_=ti2::channelVolumeWord(tables,123);
        setChannelVolume(channelVolumeInput_);
        effects_.setTI2ClassicChorusRateCurve(tables.decay);
        refreshTI2EffectSends();
        if(ti2SectionGain_ || patch_.ti2OscillatorMix || tiLfo3ClassicPitchDepth_!=0. || patch_.tiModulation.enabled)setTargets(false);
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
        const bool retainedNative=(patch_.effects.ti2PhaserRawValid && effects_.ti2PhaserAllocated()) ||
            (patch_.effects.ti2EqualizerRawValid && effects_.ti2EqualizerStarted()) || effects_.ti2CharacterStarted() || effects_.ti2CommonDistortionStarted() || effects_.ti2WaveShaperDistortionStarted() || effects_.ti2PrimaryWetState() || effects_.ti2LegacyCommonDistortionStarted() || effects_.ti2LegacyReducersStarted() || effects_.ti2ModernReducersStarted() || effects_.ti2SpiceDistortionStarted();
        if(activeVoices() || (enabled && (ti2::distortion_classic_word::WaveShaperRuntime::selected(patch_.effects)||(ti2::distortion_classic_word::PrimaryRuntime::selected(patch_.effects)&&(!effects_.ti2PrimaryDryWithoutCurves(patch_.effects)||ti2::distortion_classic_word::PrimaryRuntime::hasMixReceiver(patch_)))||ti2::distortion_classic_word::LegacyCommonRuntime::selected(patch_.effects)||ti2::distortion_spice_word::Runtime::selected(patch_.effects)||ti2::distortion_rate_word::LegacyRuntime::selected(patch_.effects)||ti2::distortion_rate_word::ModernRuntime::selected(patch_.effects)||ti2::distortion_classic_word::CommonRuntime::selected(patch_.effects)||ti2_phaser::required(patch_)||ti2::equalizer::required(patch_)||ti2::character::required(patch_.effects)||retainedNative)))return false;
        effects_.setTI2ResearchModels(enabled);return true;
    }
    bool ti2EffectResearchModels()const{return effects_.ti2ResearchModels();}
    bool setTI2EffectSends(bool enabled){
        if(activeVoices()||(enabled&&!ti2TablesLoaded_))return false;
        ti2EffectSends_=enabled?EffectSendMode::all:EffectSendMode::off;
        refreshTI2EffectSends();return true;
    }
    // Override the automatic Classic-only scope for comparisons. True also
    // enables the historical correction in generic advanced-source fallthrough.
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
        if(activeVoices()||(!enabled&&(ti2FineBase_||ti2ClassicCyclePitch_))||(enabled&&(ti2ClassicKeyfollow_!=true||!ti2OscillatorsLoaded_||
            !ti2Oscillators_.hasRawPitch||sampleRate_!=48000)))return false;
        ti2ClassicPitch_=enabled;return true;
    }
    // Default-OFF research profile for isolated SOURCE1 spectral cycles.
    // Replaces the exponential pitch anchor with the recovered reset-cycle
    // mean. It supplies no phase initialization, history or drift clock.
    bool setTI2ClassicCyclePitch(bool enabled) noexcept {
        if(enabled==ti2ClassicCyclePitch_)return true;
        if(activeVoices()||(!enabled&&ti2ClassicCycleShapes_)||(enabled&&(!ti2ClassicPitch_||ti2ClassicKeyfollow_!=true||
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
        if(activeVoices()||(!enabled&&ti2FineDrift_)||(enabled&&(!ti2ClassicPitch_||ti2ClassicKeyfollow_!=true||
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
    // Explicit comparison override. Without an override, the verified
    // D-bypass branch is used for eligible imported OSC2 wavetables.
    bool setTI2HighFinePitch(bool enabled) noexcept {
        if(enabled==ti2HighFinePitch_)return true;
        if(activeVoices()||(enabled&&(ti2ClassicKeyfollow_!=true||!ti2OscillatorsLoaded_||
            !ti2Oscillators_.hasRawPitch||sampleRate_!=48000)))return false;
        ti2HighFinePitch_=enabled;return true;
    }
    // Explicit override for comparing ROM startup with the modeled cache wait.
    bool setTI2ResidentWave(bool enabled) noexcept {
        if(enabled==ti2ResidentWave_)return true;
        if(activeVoices()||(enabled&&(!ti2WavesLoaded_||!ti2Waves_.has(0))))return false;
        ti2ResidentWave_=enabled;return true;
    }
    bool setTI2FilterTables(const ti2::FilterTables& tables) {
        if(activeVoices() || (sampleRate_!=44100 && sampleRate_!=48000))return false;
        if((ti2::distortion_classic_word::WaveShaperRuntime::selected(patch_.effects)||effects_.ti2WaveShaperDistortionStarted())&&!tables.hasParallelShaper)return false;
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
        if(tables.hasHardVoiceSaturation && (!valid(tables.hardCurve)||!valid(tables.hardInputGain)||
            !valid(tables.hardOutputGain)||tables.hardCurve[256]!=0||
            tables.hardInputGain.front()<=0||tables.hardOutputGain.back()<=0||
            !std::is_sorted(tables.hardInputGain.begin(),tables.hardInputGain.end())||
            !std::is_sorted(tables.hardOutputGain.rbegin(),tables.hardOutputGain.rend())))return false;
        if(tables.hasParallelShaper && (!tables.hasHardVoiceSaturation||!tables.hasParallelMix||
            !valid(tables.shaperCurve)||!valid(tables.shaperOutputGain)||
            tables.shaperOutputGain.back()<=0||
            !std::is_sorted(tables.shaperOutputGain.rbegin(),tables.shaperOutputGain.rend())))return false;
        if(tables.hasSerialDigital && (!tables.hasHardVoiceSaturation || !tables.hasParallelMix ||
            !valid(tables.digitalOutputGain) ||
            std::any_of(tables.digitalOutputGain.begin(),tables.digitalOutputGain.end(),
                        [](int32_t gain){return gain<=0;})))return false;
        if(tables.hasSerialSoft) {
            const auto& curve=tables.softerCurve[1];
            const auto& gain=tables.softerOutputGain[1];
            if(!tables.hasHardVoiceSaturation || !tables.hasParallelMix ||
               !valid(curve) || curve[256]!=0 || !valid(gain) ||
               std::any_of(gain.begin(),gain.end(),[](int32_t word){return word<=0;}))return false;
        }
        if(tables.hasFullVoiceSaturation) {
            if(!tables.hasSerialDigital || !tables.hasParallelShaper ||
               !valid(tables.voiceSaturationBitGain) || !valid(tables.voiceSaturationRate) ||
               !valid(tables.voiceSaturationFilter) || !valid(tables.voiceSaturationRateCompensation) ||
               std::any_of(tables.voiceSaturationBitGain.begin(),tables.voiceSaturationBitGain.end(),
                           [](int32_t gain){return gain<=0;}) ||
               tables.voiceSaturationRate.front()<=0 ||
               !std::is_sorted(tables.voiceSaturationRate.begin(),tables.voiceSaturationRate.end()) ||
               tables.voiceSaturationRateCompensation[0]<=0 ||
               tables.voiceSaturationRateCompensation[2]<=0)return false;
            for(unsigned i=0;i<tables.softerCurve.size();++i) {
                const auto& curve=tables.softerCurve[i];
                const auto& gain=tables.softerOutputGain[i];
                if(!valid(curve) || curve[256]!=0 || !valid(gain) || gain.back()<=0 ||
                   !std::is_sorted(gain.rbegin(),gain.rend()))return false;
            }
        }
        if(!effects_.setTI2WaveShaperTables(tables))return false;
        ti2FilterTables_=tables;ti2FiltersLoaded_=true;
        ++filterTableGeneration_;invalidateFilterDesignCache();
        for(auto& voice:voices_)for(auto& lane:voice.lanes){lane.filter1={};lane.filter2={};lane.saturation={};}
        refreshPatchComplexity();
        setTargets(false);
        return true;
    }
    // Static previews use the same linked base cutoff as the audio controls.
    Patch settledFilterDisplay(Patch patch,double rate) const {
        patch=sanitizeFilterPatch(patch,rate);
        patch.cutoff2Hz=std::clamp(filter2BaseCutoff(patch,rate),20.,cutoffMaximum(patch,rate,1));
        patch.cutoffHz=std::min(patch.cutoffHz,cutoffMaximum(patch,rate,0));
        if(useCurrentTI2FilterModel(patch)) {
            patch.filter1Mode=filterModel(patch,0);
            patch.filter2Mode=filterModel(patch,1);
            patch.ti2Serial6=serial6Filter(patch);
            patch.ti2ClassicFilters=true;
            patch.analogDriveRaw=uint8_t(filterDrive(patch,patch.filter1Mode));
        }
        return patch;
    }
    struct StaticFilterDisplay {
        FilterMode mode;
        double cutoff,resonance,rate;
        bool recovered,cascade;
        unsigned drive;
        int32_t ingressGain;
        SerialDamping damping;
        bool neutralGain;
        unsigned cutoffCoordinate,precedingCoordinate;
        double precedingResonance;
        std::array<double,12> key() const noexcept {
            return {double(mode),recovered?double(cutoffCoordinate):cutoff,resonance,rate,
                    double(recovered),double(cascade),double(drive),double(ingressGain),double(damping),
                    double(neutralGain),double(precedingCoordinate),precedingResonance};
        }
    };
    StaticFilterDisplay staticFilterDisplay(const Patch& patch,unsigned which,double rate) const {
        const auto mode=filterModel(patch,which);
        const bool analog=analogFilterMode(mode);
        const bool recovered=analog?(ti2FiltersLoaded_ && ti2FilterTables_.hasAnalog):useRecoveredFilter(patch,which,rate);
        const bool current=useCurrentTI2FilterModel(patch);
        const bool currentSecond=which && recovered && current;
        const auto damping=currentSecond?serialDamping(patch):SerialDamping::none;
        const bool classicDamping=damping==SerialDamping::classic4 || damping==SerialDamping::classic6;
        const auto cutoff=which?patch.cutoff2Hz:patch.cutoffHz;
        const auto resonance=which?patch.resonance2Q:patch.resonanceQ;
        const auto first=bounded(patch.cutoffHz,20.,cutoffMaximum(patch,rate,0),1000.);
        unsigned coordinate=0,preceding=0;
        if(recovered) {
            if(current) {
                const auto carrier=which && patch.filterCutoffLink?
                    linkedCutoffCarrier(cutoffWord(first),(patch.filter2OffsetSemitones+64.)*65536.):
                    bounded(cutoff,20.,cutoffMaximum(patch,rate,which),1000.);
                coordinate=ti2FilterCutoffCoordinate(int32_t(std::llround(cutoffWord(carrier))),rate);
                if(damping!=SerialDamping::none)
                    preceding=ti2FilterCutoffCoordinate(int32_t(std::llround(cutoffWord(first))),rate);
            } else coordinate=ti2FilterCoordinates(cutoff,resonance,rate).cutoff;
        }
        return {mode,cutoff,resonance,rate,recovered,filterCascade(patch,which),analog?filterDrive(patch,mode):0u,
                !which && recovered?voiceFilterIngressGain(patch,rate):0x7fffff,damping,
                currentSecond && analogFilterMode(patch.filter1Mode),coordinate,preceding,
                classicDamping?patch.resonanceQ:0.};
    }
    // Worker-only analysis uses immutable coefficient tables and the audio
    // path's configuration function, without advancing voice dither.
    bool configureStaticFilter(Filter& filter,const StaticFilterDisplay& model) const {
        if(!model.recovered)return false;
        TI2FilterCoordinates coordinates{model.cutoffCoordinate,ti2FilterResonanceCoordinate(model.resonance)};
        const TI2FilterCoordinates preceding{model.precedingCoordinate,ti2FilterResonanceCoordinate(model.precedingResonance)};
        const auto gainResonance=filter2GainResonance(model.mode,preceding,coordinates,model.damping,model.neutralGain);
        configureTI2FilterModelAtCoordinates(filter,ti2FilterTables_,coordinates,model.mode,model.cascade,
                                             model.drive,0,model.ingressGain,gainResonance);
        return true;
    }
    bool configureStaticFilter(Filter& filter,const Patch& patch,int which,double rate) const {
        return configureStaticFilter(filter,staticFilterDisplay(patch,unsigned(which),rate));
    }
    static bool supportsTI2HyperSawResources(const Patch& patch,const ti2::OscillatorTables* tables) noexcept {
        const std::array<Waveform,3> waves{patch.oscillator1,patch.oscillator2,patch.oscillator3};
        const unsigned sourceCount=independentOscillator3(patch)?3:2;
        for(unsigned source=0;source<sourceCount;++source) {
            if(!patch.ti2HyperSaw[source] || waves[source]!=Waveform::saw)continue;
            if(!tables || !tables->hasSubMix ||
               (hyperSawNeedsPitchWarp(patch,source) && !tables->hasPitchWarp))return false;
        }
        return true;
    }
    static bool requiresTI2ClassicAtlas(const Patch& patch,unsigned source) noexcept {
        const std::array<Waveform,3> waves{patch.oscillator1,patch.oscillator2,patch.oscillator3};
        if(!patch.ti2OriginalParameters.present || !patch.ti2ClassicSourceGain)return false;
        // Slave renders a separate Classic path from OSC2's controls, and
        // that path can visit the atlas even when OSC2 is not a Classic source.
        if(source==2 && patch.oscillator3Routing==Oscillator3Routing::slave)return true;
        if(source>=waves.size() || (source==2 && !independentOscillator3(patch)))return false;
        return waves[source]==Waveform::sine || waves[source]==Waveform::classic;
    }
    static bool supportsTI2ClassicAtlas(const Patch& patch,const ti2::OscillatorTables* tables) noexcept {
        return (tables && tables->hasClassic) || (!requiresTI2ClassicAtlas(patch,0) &&
            !requiresTI2ClassicAtlas(patch,1) && !requiresTI2ClassicAtlas(patch,2));
    }
    bool supportsTI2ClassicAtlas(const Patch& patch) const noexcept {
        return supportsTI2ClassicAtlas(patch,ti2OscillatorsLoaded_?&ti2Oscillators_:nullptr);
    }
    static bool supportsTI2OscillatorOutputResources(const Patch& patch,const ti2::OscillatorTables* tables) noexcept {
        const bool imported=patch.ti2OriginalParameters.present;
        // An imported patch that requests either recovered stage must keep
        // using it. Native-authored patches keep their existing optional path.
        const bool mixerReady=!patch.ti2OscillatorMix || (tables?tables->hasMix:!imported);
        const bool highpassReady=!patch.ti2OutputHighpass || !imported || (tables && tables->hasOutputHighpass);
        return mixerReady && highpassReady;
    }
    // Setup only. Copy the resource so host lifetime cannot affect rendering.
    bool setTI2OscillatorTables(const ti2::OscillatorTables& tables) {
        if(ti2FineDrift_||activeVoices()||sampleRate_!=48000||(ti2ClassicPitch_&&!tables.hasRawPitch)||
           (ti2ClassicCycleShapes_&&(!tables.hasClassic||!tables.hasClassicPitch))||!tables.valid()||
            !oscillatorResourcesReady(patch_,&tables)||
            !waveResourcesReady(patch_,wavetables_,classicWaves_,ti2WaveLibrary(),&tables,sourcePhaseRoutingMask_))return false;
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
        if(activeVoices() || !library.valid() || (ti2ResidentWave_==true&&!library.has(0)) ||
           !waveResourcesReady(patch_,wavetables_,classicWaves_,&library,ti2WaveOscillators(),sourcePhaseRoutingMask_))return false;
        ti2Waves_=library;ti2WavesLoaded_=true;waveWarmupFrames_={};waveReadThisFrame_={};wavePendingCount_=0;return true;
    }
    const ti2::WaveLibrary* ti2WaveLibrary() const {return ti2WavesLoaded_?&ti2Waves_:nullptr;}
    ti2::WaveResourceStatus ti2WaveResourceStatus(const Patch& patch,unsigned sourceMask=0) const noexcept {
        return ti2::waveResourceStatus(patch,ti2WaveOscillators(),ti2WaveLibrary(),sourceMask);
    }
    bool setWavetables(const WavetableLibrary* library) {
        if(!waveResourcesReady(patch_,library,classicWaves_,ti2WaveLibrary(),ti2WaveOscillators(),sourcePhaseRoutingMask_))return false;
        wavetables_ = library; return true;
    }
    bool setClassicWaveforms(const ClassicWaveLibrary* library) {
        if(!waveResourcesReady(patch_,wavetables_,library,ti2WaveLibrary(),ti2WaveOscillators(),sourcePhaseRoutingMask_))return false;
        classicWaves_ = library; return true;
    }
    bool setArpPatterns(const ArpPatternLibrary* patterns) {
        if (!arpeggiator_.configure(patch_.arpeggiator, patterns, patch_.tiModulation.enabled)) return false;
        arpPatterns_ = patterns; return true;
    }
    bool setPatch(const Patch& patch) {
        return setPatch(patch,sourcePhaseRoutingMask_);
    }
    bool setPatch(Patch patch,unsigned sourceMask) {
        if(!ti2::distortion_parameters::selectorSupported(patch))return false;
        if(patch.ti2ControlSmoothMode>20 || !supportsTI2WaveShaperDistortion(patch) || !supportsTI2PrimaryDistortion(patch) || !supportsTI2LegacyCommonDistortion(patch) || !supportsTI2LegacyReducers(patch) || !supportsTI2SpiceDistortion(patch) || !supportsTI2ModernReducers(patch) || !supportsTI2CommonDistortion(patch) || !supportsTI2Phaser(patch) || !supportsTI2Equalizer(patch) || !supportsTI2AnalogBoost(patch) || !supportsTI2Character(patch))return false;
        // An authored TI2 envelope must not silently become a portable ADSR
        // when its original coefficient resource is unavailable.
        if((patch.ti2Amplitude || patch.ti2FilterEnvelope) && !ti2TablesLoaded_)return false;
        if(patch.ti2AmplitudeVelocity && !hasTI2AmplitudeVelocityResource())return false;
        if((analogFilterMode(patch.filter1Mode)||analogFilterMode(patch.filter2Mode)) &&
            (!ti2FiltersLoaded_||!ti2FilterTables_.hasAnalog))return false;
        for (auto identity : patch.wavetableIds) if (identity > 99) return false;
        for (auto identity : patch.classicWaveIds) if (identity > 63) return false;
        patch=sanitizeFilterPatch(patch,sampleRate_);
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
        if(!oscillatorResourcesReady(patch,ti2OscillatorsLoaded_?&ti2Oscillators_:nullptr))return false;
        if(!waveResourcesReady(patch,wavetables_,classicWaves_,ti2WaveLibrary(),ti2WaveOscillators(),sourceMask))return false;
        if(samePatch(patch,patch_)) {
            applySourcePhaseRouting(sourceMask);
            return true;
        }
        const auto nextSmoothMode=patch.ti2ControlSmoothMode;
        patch.ti2ControlSmoothMode=patch_.ti2ControlSmoothMode;
        if(samePatch(patch,patch_)) {
            applySourcePhaseRouting(sourceMask);
            setTI2ControlSmoothMode(nextSmoothMode);
            return true;
        }
        patch.ti2ControlSmoothMode=nextSmoothMode;
        // The linked phase carrier changes neither the parent LFO clock nor
        // held envelopes. Applying this edit must not restart control ticks.
        const auto nextLfoPhase=patch.tiModulation.unisonLfoPhase;
        patch.tiModulation.unisonLfoPhase=patch_.tiModulation.unisonLfoPhase;
        if(samePatch(patch,patch_)) {
            applySourcePhaseRouting(sourceMask);
            patch_.tiModulation.unisonLfoPhase=nextLfoPhase;
            refreshPatchComplexity();
            return true;
        }
        patch.tiModulation.unisonLfoPhase=nextLfoPhase;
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
        const auto saturationMode=voiceSaturationMode(patch);
        const auto previousSaturation=voiceSaturationMode(patch_);
        const double nextHardScale=serialHardWordScale(patch,saturationMode);
        const double previousHardScale=serialHardWordScale(patch_,previousSaturation);
        const bool hardDomainChanged=nextHardScale!=previousHardScale;
        const bool topologyChanged=useSharedUnisonFilter(patch)!=useSharedUnisonFilter(patch_) ||
            patch.filterRouting!=patch_.filterRouting || useSplitFilters(patch)!=useSplitFilters(patch_) ||
            (!ti2FilterTables_.hasFullVoiceSaturation && patch.filterRouting!=FilterRouting::parallel &&
             saturationMode!=previousSaturation);
        std::array<bool,2> filterModesChanged{{
            topologyChanged || patch.filter1Mode!=patch_.filter1Mode ||
                useRecoveredFilter(patch,0)!=useRecoveredFilter(patch_,0) || serial6Filter(patch)!=serial6Filter(patch_) ||
                filterCascade(patch,0)!=filterCascade(patch_,0),
            topologyChanged || patch.filter2Mode!=patch_.filter2Mode ||
                useRecoveredFilter(patch,1)!=useRecoveredFilter(patch_,1) || filterCascade(patch,1)!=filterCascade(patch_,1)}};
        // A saturation-only edit must not reset an independent F2 history.
        const bool independentSecond=patch.filterRouting==FilterRouting::split ? useSplitFilters(patch) :
            patch.filterRouting==FilterRouting::parallel && (ti2FilterTables_.hasFullVoiceSaturation ||
                independentTI2ParallelFilter2(patch) || independentTI2ParallelFilter2(patch_));
        const bool independentSaturationBackendEdit=
            !topologyChanged && independentSecond &&
            patch.filter1Mode==patch_.filter1Mode && patch.filter2Mode==patch_.filter2Mode &&
            patch.filterSlopeOverrides==patch_.filterSlopeOverrides &&
            patch.ti2Serial6==patch_.ti2Serial6 && patch.filterSaturation!=patch_.filterSaturation &&
            useRecoveredFilter(patch,1)==useRecoveredFilter(patch_,1);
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
            !detail::patchValueEqual(patch.modulationEnvelopes,patch_.modulationEnvelopes) ||
            patch.modulationEnvelopeSlopes!=patch_.modulationEnvelopeSlopes;
        const bool sendProvenanceChanged = patch.tiModulation.enabled!=patch_.tiModulation.enabled;
        const bool smoothModeChanged=patch.ti2ControlSmoothMode!=patch_.ti2ControlSmoothMode;
        unsigned matrixSourceSelections=0;
        for(unsigned row=0;row<patch.tiModulation.slots.size();++row)
            if(patch.tiModulation.slots[row].source!=patch_.tiModulation.slots[row].source) {
                tiControllerSlots_.bindSource(row,patch.tiModulation.slots[row].source);
                matrixSourceSelections|=1u<<row;
            }
        patch_ = patch;
        applySourcePhaseRouting(sourceMask);
        refreshTI2PatchVolumeTarget(matrixSourceSelections);
        if(smoothModeChanged)controlRuntime_.setMode(patch_.ti2ControlSmoothMode);
        for(auto& voice:voices_)voice.linkedCount=std::min(voice.linkedCount,unsigned(patch_.unison));
        refreshPatchComplexity();
        if (sendProvenanceChanged) refreshTI2EffectSends();
        if (!filterEnvelopeOnly && midiBendValue_ != 0.) midiPitchBend(midiBendValue_);
        if(genericEnvelopeRatesChanged)refreshEnvelopeRates();
        refreshTI2Envelope(filterEnvelopeParametersChanged,amplitudeControlsChanged);
        if(ti2TablesLoaded_ && envelopeReset)panic();
        else {
            if(ti2TablesLoaded_ && patch_.ti2Amplitude && amplitudeControlsChanged)
                for(auto& owner:voices_)eachLinkedVoice(owner,[&](Voice& voice) {
                    if(voice.envelope.active())voice.envelope.updateTI2(ti2Amplitude_);
                });
            if(liveFilterEdit)for(auto& owner:voices_)eachLinkedVoice(owner,[&](Voice& voice) {
                if(!voice.envelope.active())return;
                // Preserve each linked lane's independent envelope offsets.
                if(filterEnvelopeOnly && voice.tiFilterEnvPrepared)prepareTIModulatedEnvelope(voice,false);
                else voice.filterEnvelope.updateTI2(ti2FilterEnvelope_);
            });
        }
        if(refreshRouting)refreshModulation();
        if(classicChanged)std::fill(classicVoices_.begin(),classicVoices_.end(),ti2::ClassicSpectralVoice{});
        if(modesChanged)invalidateFilterDesignCache();
        if(modesChanged || saturationMode!=previousSaturation || hardDomainChanged)for(auto& voice:voices_) {
            for(auto& lane:voice.lanes) {
                if(filterModesChanged[0])lane.filter1={};
                else if(hardDomainChanged)lane.filter1.rescaleRecoveredHistory(nextHardScale/previousHardScale);
                if(filterModesChanged[1])lane.filter2={};
                else if(hardDomainChanged)lane.filter2.rescaleRecoveredHistory(nextHardScale/previousHardScale);
                if(filterModesChanged[0] || saturationMode!=previousSaturation)lane.saturation={};
            }
            voice.tick=0;
        }
        if (keyModeChanged) {
            // Voice assignment changes must not clear shared effect tails or
            // reset the player's pitch bend, mod wheel or channel volume.
            resetVoiceAssignment();
        }
        else if (arpChanged) allNotesOff();
        if (addedUnisonLanes && (adaptivePolyphony_ || voiceLimit_ == VoiceLimit::perBank))
            trimSynthesisVoiceBudget();
        if(refreshRouting)for (auto& voice : voices_) {
            eachLinkedVoice(voice,[](Voice& state){state.tick=0;});
            if (addedUnisonLanes && voice.active())
                voice.usedLanes = std::max(voice.usedLanes, std::uint8_t(patch_.unison));
        }
        if(!filterEnvelopeOnly)setTargets(false);
        if(ti2FineDrift_ && !effectsOnly)fineRuntime_.stopForUnsupportedScope();
        return true;
    }
    // A complete Single load replays every descriptor (P:$561AA/$52F75),
    // including all six matrix source receivers even when bytes are unchanged.
    // setPatch remains the incremental/snapshot API and does not imply this event.
    bool loadSingleProgram(const Patch& patch) {
        return loadSingleProgram(patch,sourcePhaseRoutingMask_);
    }
    bool loadSingleProgram(const Patch& patch,unsigned sourceMask) {
        if(!setPatch(patch,sourceMask))return false;
        for(unsigned row=0;row<patch_.tiModulation.slots.size();++row)
            tiControllerSlots_.bindSource(row,patch_.tiModulation.slots[row].source);
        tiPatchVolumeTarget_.reset();refreshTI2PatchVolumeTarget();
        tiLfo2PatchVolumeGain_=tiLfo2PatchVolumeTarget_=tiLfo2PatchVolumeGainStep_=0.;
        tiLfo2PatchVolumeRampRemaining_=0;
        return true;
    }
    const Patch& patch() const { return patch_; }
    // Raw receiver coordinate for the recovered part/output gain consumer.
    // nullopt explicitly marks native authoring or an unqualified source graph.
    std::optional<std::int32_t> ti2PatchVolumeCoordinate() const noexcept {
        return patch_.ti2PatchVolumeControls?tiPatchVolumeTarget_.coordinate():std::nullopt;
    }
    std::int64_t ti2PatchVolumeRetainedForAudit() const noexcept {return tiPatchVolumeTarget_.retained();}
#ifdef VIRION_PRESET_FEATURE_AUDIT
    struct PresetFeatureState {
        unsigned matrixRoutes=0,legacyEffectModules=0;
        std::array<bool,3> lfoNeeded{};
        bool routing=false,effectRoutes=false,arpRoutes=false,classicFm=false;
        bool ampTargets=false,filterEnvelopeTargets=false;
    };
    PresetFeatureState presetFeatureStateForAudit()const {
        return {tiMatrixRouteCount_,tiLegacyEffectModules_,tiLfoNeeded_,tiRoutingActive_,
                tiEffectRoutes_,tiArpRoutes_,tiClassicFm_,tiAmpTargets_,tiFilterEnvTargets_};
    }
    auto presetEffectWorkForAudit()const {return effects_.wetWorkCounts();}
    int32_t presetInitialPhaseWordForAudit(size_t voice=0)const {return voices_[voice].lanes[0].initialPhaseWord;}
    auto presetLaneLfoValuesForAudit(size_t voice,size_t lane)const {
        return lane?voices_[voice].linked[lane-1].lfoOutput:voices_[voice].lfoOutput;
    }
    double presetLaneLfoPhaseForAudit(size_t voice,size_t lane,size_t lfo)const {
        return lane?voices_[voice].linked[lane-1].tiLfo[lfo].phase():voices_[voice].tiLfo[lfo].phase();
    }
    // Test-only read-only given-source receiver observation; no audio or state mutation.
    auto presetTIMatrixForAudit(const std::array<double,3>& lfoOutput,double previousContour=0.,unsigned contourLane=1) const {
        Voice voice;voice.lfoOutput=lfoOutput;voice.tiOffsets[contourLane?51:44]=previousContour;
        std::array<double,controlCount> controls{};
        evaluateTIMatrix(voice,1.,0.,{{0.,0.}},controls,0.,false);
        return voice.tiOffsets;
    }
    auto presetChorusNonzeroInputsForAudit()const {return effects_.presetChorusNonzeroInputsForAudit();}
    const EffectsSettings& presetEffectSettingsForAudit()const {return effects_.presetBaseSettingsForAudit();}
    bool ti2StaticClassicDelayStarted()const noexcept {return effects_.ti2StaticClassicDelayRuntime().started();}
    Stereo processPresetEffectBusForAudit(Stereo input) {
        effectsProcessed_=true;
        return processEffects(input);
    }
#endif

    double sampleRate() const { return sampleRate_; }
    // Host routing augments the retained global policy; zero preserves it.
    bool setSourcePhaseRoutingMask(unsigned mask) {
        if(ti2WaveResourceStatus(patch_,mask)!=ti2::WaveResourceStatus::ready)return false;
        applySourcePhaseRouting(mask);
        return true;
    }
    unsigned sourcePhaseRoutingMask() const {return sourcePhaseRoutingMask_;}
    void setTempo(double bpm) {
        tempo_ = bounded(bpm, 20.0, 300.0, 120.0); setTargets(false);
    }
    void modWheel(double value) {
        const auto normalized=bounded(value,0.,1.,0.);
        tiControllerSlots_.receiveRawQ16(1,std::int32_t(std::llround(normalized*127.*65536.)));
        refreshTI2PatchVolumeTarget(tiControllerNotificationMask(1));
        controlsSettled_=false;controls_[wheel].target(normalized);
    }
    ti2::ChannelVolumeStatus channelVolumeStatus() const noexcept {
        if(!patch_.tiModulation.enabled)return ti2::ChannelVolumeStatus::nativeAuthored;
        if(!ti2TablesLoaded_)return ti2::ChannelVolumeStatus::missingResource;
        return ti2::channelVolumeWord(ti2Tables_,127)>0?ti2::ChannelVolumeStatus::originalCoefficientLaw:
            ti2::ChannelVolumeStatus::invalidResource;
    }
    // Performance state, not stored raw program byte7. Preserve requests until
    // the original table becomes available; report unavailability explicitly.
    ti2::ChannelVolumeStatus setChannelVolume(double value) {
        channelVolumeInput_=bounded(value,0.,1.,1.);
        const auto status=channelVolumeStatus();
        if(status==ti2::ChannelVolumeStatus::missingResource || status==ti2::ChannelVolumeStatus::invalidResource)
            return status;
        const double gain=status==ti2::ChannelVolumeStatus::nativeAuthored?channelVolumeInput_:
            *ti2::channelVolumeGainAtControl(ti2Tables_,std::int32_t(std::llround(channelVolumeInput_*(127.*65536.))));
        controlsSettled_=false;controls_[channelGain].target(gain);
        return status;
    }
    // Actual receiver event, including same-source reselection. setPatch is a
    // snapshot API: identical snapshots do not imply a hardware receiver call.
    bool assignTIMatrixSource(unsigned slot,unsigned sourceId) {
        if(slot>=patch_.tiModulation.slots.size() || sourceId>127)return false;
        auto next=patch_;
        next.tiModulation.slots[slot].source=sourceId;
        if(!setPatch(next))return false;
        const auto accepted=tiControllerSlots_.bindSource(slot,sourceId);
        refreshTI2PatchVolumeTarget(1u<<slot);
        return accepted;
    }
    std::optional<ti2::PerformanceMatrixSlotWord> tiMatrixControllerSlot(unsigned slot) const noexcept {
        return tiControllerSlots_.slot(slot);
    }
    // Byte-preserving MIDI ingress. Controller fanout precedes native special
    // routes, so TI matrix source3 never observes the smoothed wheel target.
    void midiControllerByte(unsigned controller,unsigned value) {
        if(controller>127 || value>127)return;
        if(controller==120){allSoundOff();return;}
        if(controller==121)return; // Original descriptor P:$519B0 is NOP/RTS.
        if(controller==123){midiAllNotesOff(value);return;}
        tiControllerSlots_.receiveMidi(controller,value);
        refreshTI2PatchVolumeTarget(tiControllerNotificationMask(controller));
        restoreNativeControllerByte(controller,value);
    }
    // Compatibility control restoration is not a new MIDI notification and
    // must never seed TI matrix slots from a global last-value snapshot.
    void restoreNativeControllerByte(unsigned controller,unsigned value) {
        if(controller>127 || value>127)return;
        const double normalized=value/127.;
        if(controller==1){controlsSettled_=false;controls_[wheel].target(normalized);}
        else if(controller==7)setChannelVolume(normalized);
        else if(controller==64)sustain(value>=64);
    }
    // Convenience API for callers that only own a normalized MIDI coordinate.
    void midiController(unsigned controller, double value) {
        const auto normalized=bounded(value,0.,1.,0.);
        tiControllerSlots_.receiveMidi(controller,unsigned(std::llround(normalized*127.)));
        refreshTI2PatchVolumeTarget(tiControllerNotificationMask(controller));
        if(controller==1)modWheel(value);
        else if(controller==7)setChannelVolume(value);
        else if(controller==64)sustain(value>=.5);
    }
    void aftertouch(double value) { controlsSettled_=false; controls_[pressure].target(bounded(value, 0.0, 1.0, 0.0)); }
    void midiPitchBend(double wheelValue) {
        midiBendValue_ = bounded(wheelValue,-1.,1.,0.);
        const auto& ti = patch_.tiModulation;
        const double travel = std::abs(midiBendValue_);
        const int endpoint = int(midiBendValue_ < 0. ? ti.bendDown : ti.bendUp) - 64;
        double response = travel;
        if (ti.benderScale != 0) {
            // TI2's exponential mode uses four progressively steeper regions.
            // The quarter-wheel breakpoints match the measured reference.
            response = .5 * travel + .25 * std::max(0.,travel-.25)
                     + .5 * std::max(0.,travel-.5) + .25 * std::max(0.,travel-.75);
        }
        setBend(response * endpoint,midiBendValue_);
    }
    void pitchBend(double semitones) {
        midiBendValue_ = 0.;
        setBend(bounded(semitones,-24.,24.,0.),bounded(semitones/2.,-1.,1.,0.));
    }
private:
    void setBend(double value, double wheelValue) {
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
        for(std::size_t i=0;i<2;++i) {
            envelopeRates_[i+2]=prepareEnvelopeRates(patch_.modulationEnvelopes[i],sampleRate_);
            envelopeRates_[i+2].sustainStep=modulationSustainStep(patch_.modulationEnvelopeSlopes[i]);
        }
    }
    double modulationSustainStep(unsigned raw) const {
        if(raw==64)return 0.0;
        if(ti2TablesLoaded_) {
            const auto scale=sampleRate_==44100?0x4406f7:0x3e8000;
            const auto coefficient=ti2::sustainSlopeCoefficient(ti2Tables_,raw,scale);
            // Adapt the recovered 16-frame coefficient to the existing
            // per-sample modulation ADSR. Rise adds, fall scales the level.
            const double tick=std::max(-1.0,coefficient/2097152.0);
            if(tick>=0.0)return tick/16.0;
            return tick==-1.0?-1.0:std::expm1(std::log1p(tick)/16.0);
        }
        const unsigned distance=raw<64?raw:128-raw;
        const double seconds=std::max(.005,std::exp2(14.0*distance/64)*.001);
        return raw<64?std::expm1(-1.0/(seconds*sampleRate_)):.5/(seconds*sampleRate_);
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
        auto& owner = voices_[0];
        const auto nextSerial=++serial_;
        eachLinkedVoice(owner,[&](Voice& voice) {
        const double previous = voice.note + voice.tiGlide;
        voice.tiGlide = previous - note;
        voice.note = note;
        const double nextVelocity = velocity / 127.;
        if (voice.velocity != nextVelocity) voice.ti2VelocityDepth = 128;
        voice.velocity = nextVelocity;
        voice.frequency = 440. * std::exp2((note - 69.) / 12.);
        voice.held = true; voice.releaseVelocity = 0.; voice.serial = nextSerial;
        voice.tick = 0; voice.controlPhase = 0;
        if (patch_.tiModulation.portamento == 0 && !tiPortamento_) voice.tiGlide = 0.;
        if (retrigger) {
            voice.envelope.start(); voice.filterEnvelope.start();
            for (auto& env : voice.modEnvelopes) env.start();
            voice.punchFrames = 0;
        }
        });
    }
    void startVoice(int note, int velocity, std::uint64_t bankOrder=0,
                    std::optional<double> bankPreviousPitch=std::nullopt) {
        if (note < 0 || note > 127 || velocity < 0 || velocity > 127) return;
        if (velocity == 0) { stopVoice(note); return; }
        if(controlRuntime_.configured() && !ti2ControlExternal_ && sampleRate_==48000.)controlRuntime_.noteOn();
        const bool connected = !heldKeys_.empty();
        const bool mono = monophonic(patch_.keyMode);
        if (patch_.keyMode == KeyMode::hold && !connected)
            for (auto& voice : voices_) { voice.held = false; release(voice); }
        if(!bankOrder)heldKeys_.press(note,velocity);
        if (mono && connected && singleTrigger(patch_.keyMode)) {
            retargetMono(note,velocity,false); return;
        }
        const double previousPitch = bankPreviousPitch.value_or(previousNotePitch());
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
        const auto limit=polyphonicNoteLimit();
        if (!selected && (limit==maxPolyphonicNotes || activeVoices()<limit)) {
            for (auto& voice : voices_) if (!voice.active()) { selected = &voice; break; }
        }
        if (!selected) selected = &voices_[voiceStealIndex(bankOrder!=0)];
        if (!mono && selected->active()) recordVoiceSteal(*selected);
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
        selected->linkedCount=0;selected->linkedFreeAllocationReady=false;
        const auto voiceIndex = std::size_t(selected - voices_.data());
        if (adaptivePolyphony_) selected->controlPhase = unsigned(voiceIndex);
        filterCopyStamps_[voiceIndex] = {};
        // Coupled Classic uses only lane zero. Entering or leaving that
        // mode already resets every sidecar before it can be consumed.
        if (patch_.ti2ClassicCoupled && !classicVoices_.empty())
            classicVoices_[voiceIndex * selected->lanes.size()] = {};
        setVoiceStealTail(*selected, tail);
        selected->note = note; selected->velocity = velocity / 127.0;
        selected->initialPhasePending=selected->initialPhaseRouted=tiInitialPhaseRouted_;
        selected->held = true; selected->serial = ++serial_;
        selected->bankOrder = bankOrder;
        if (previousPitch >= 0. && (!legatoGlide(patch_.keyMode) || connected) &&
            (patch_.tiModulation.portamento != 0 || tiPortamento_))
            selected->tiGlide = previousPitch - note;
        previousVoice_ = voiceIndex;
        if (tiRoutingActive_) {
            selected->tiRandom = Noise(static_cast<std::uint32_t>(serial_)).next();
            for (unsigned i = 0; i < selected->tiLfo.size(); ++i) {
                const auto& control = patch_.tiModulation.lfos[i];
                const double phase = control.trigger ? (control.trigger - 1) / 127.0 :
                    (control.envelope ? 0.0 : lfos_[i].phase());
                if((patch_.tiModulation.unisonLfoPhase!=64 || tiUnisonPhaseRouted_) &&
                   control.mono && !control.trigger && !control.envelope && !control.keyFollow)
                    selected->tiLfo[i]=lfos_[i];
                selected->tiLfo[i].resetPhase(phase);
            }
        }
        selected->frequency = 440.0 * std::exp2((note - 69.0) / 12.0);
        classicFreeFrequency_={{selected->frequency*std::exp2(patch_.oscillator1Semitones/12),
            selected->frequency*std::exp2(patch_.oscillator2Semitones/12+patch_.detuneCents/1200),
            selected->frequency*std::exp2(patch_.oscillator3Semitones/12+patch_.oscillator3DetuneCents/1200)}};
        std::array<int32_t,8> allocation{};
        if(!selected->initialPhasePending && patch_.ti2PitchControls&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasRawPitch)
            allocation=pitchAllocation_.allocate(ti2Oscillators_,patch_.ti2OscInitPhase,unsigned(patch_.unison));
        else allocation.fill(int32_t(patch_.ti2OscInitPhase)*65536);
        // The fixed A163 note-on word is signed and reversed for OSC3.
        // Free phase keeps the existing allocation path.
        const double phaseOffset=patch_.ti2OscInitPhase!=0?
            (int(patch_.ti2OscInitPhase)-64)/128.:0.;
        const auto startsWithResidentWave=[&](unsigned index,Waveform wave) {
            return patch_.ti2OscInitPhase!=0 && patch_.wavetableIds[index]==0 &&
                nativeWavePhase(index,wave) && !patch_.ti2WavePWM[index] && !patch_.ti2GrainMode[index];
        };
        const bool oscillator1Resident=patch_.unison==UnisonCount::one &&
            startsWithResidentWave(0,patch_.oscillator1) && !usesTI2WaveFm(patch_);
        const bool oscillator2Resident=startsWithResidentWave(1,patch_.oscillator2);
        for (std::size_t lane = 0; lane < selected->lanes.size(); ++lane) {
            auto& state = selected->lanes[lane];
            state.allocationPhase=allocation[lane];
            state.initialPhaseWord=int32_t(patch_.ti2OscInitPhase)*65536;
            state.waveSelections[0].residentAtNoteOn=oscillator1Resident;
            state.waveSelections[1].residentAtNoteOn=oscillator2Resident;
            state.noise = Noise(static_cast<std::uint32_t>(serial_ + lane * 104729));
            // Empirical constant-angle approximation for two coincident Classic sine lanes.
            const double phase = usesTIFreePhaseSineUnison(patch_) && lane == 1
                ? 113.0 / 128.0 : std::fmod(lane * 0.6180339887498948, 1.0) * patch_.unisonPhaseSpread;
            const bool freeClassic=!patch_.ti2PitchControls && patch_.ti2OscInitPhase==0;
            const auto initial=[&](Waveform wave,size_t osc){return freeClassic&&wave==Waveform::classic?phase+classicFreePhase_[osc]:phase;};
            state.osc1.reset(initial(patch_.oscillator1,0));state.osc2.reset(initial(patch_.oscillator2,1)+phaseOffset);
            state.osc3.reset(initial(patch_.oscillator3,2)-phaseOffset);state.sub.reset(phase);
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
            mirrorLinkedGate(voice);
            if (!sustain_) release(voice);
            return;
        }
        releasePolyphonicKey(note,releaseVelocity);
    }
    void releasePolyphonicKey(int note,int releaseVelocity) {
        Voice* selected = nullptr;
        for (auto& voice : voices_) if (voice.held && voice.note == note &&
            (!selected || voice.serial < selected->serial)) selected = &voice;
        if (selected) {
            selected->held = false;
            selected->releaseVelocity = bounded(releaseVelocity, 0., 127., 0.) / 127.0;
            mirrorLinkedGate(*selected);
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
        ++ti2CompiledSourceEpoch_.value;
        invalidateFilterDesignCache();
        std::fill(classicVoices_.begin(),classicVoices_.end(),ti2::ClassicSpectralVoice{});
        for(auto& voice:voices_) ::new (static_cast<void*>(&voice)) Voice{};
        heldKeys_.clear();seedPreviousNotePitch(-1.);arpeggiator_.reset();
    }
    // MIDI CC120's P:$53629 path removes notes without replaying controller
    // descriptors or resetting the post-mix processing. Native panic below is
    // a separate host/setup operation with its established stronger reset.
    void allSoundOff() { resetVoiceAssignment(); }
    // P:$535DF resets note queues for every accepted CC123 value. Zero
    // enters the release-status loop; $55 additionally destroys owner voices.
    // Other values leave sounding voice status untouched. Sustain is not reset.
    void midiAllNotesOff(unsigned value=0) {
        if(value>127)return;
        arpeggiator_.reset();heldKeys_.clear();
        if(value==85){allSoundOff();return;}
        if(value==0)for(auto& voice:voices_){voice.held=false;release(voice);}
    }
    void panic() {
        ++ti2CompiledSourceEpoch_.value;
        ti2CanonicalControls_.reset();
        if(ti2WordBus_)ti2WordBus_->invalidateBindings();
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
        linkedGlobalReady_=false;linkedGlobalCount_=1;renderLane_=maxUnisonVoicesPerNote;
        lfos_ = {}; heldKeys_.clear(); seedPreviousNotePitch(-1.); effects_.reset(effectsProcessed_); effectsProcessed_=false; arpeggiator_.reset(); sustain_ = false; serial_ = 0;
        controls_[bend].reset(0.0); controls_[wheel].reset(0.0); controls_[pressure].reset(0.0); controls_[channelGain].reset(1.0);
        channelVolumeInput_=1.;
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
        const bool shared = sharedUnisonFilter && !independentSplitFilters(patch) && patch.unison != UnisonCount::one &&
            (patch.filter1Mode != FilterMode::bypass || patch.filter2Mode != FilterMode::bypass);
        const unsigned filterPaths = shared ? 2 : lanes;
        const std::array<Waveform,3> waves{{patch.oscillator1,patch.oscillator2,patch.oscillator3}};
        unsigned sourceCost = 0;
        for (unsigned i=0; i<waves.size(); ++i) {
            if (i==2 && (!independentOscillator3(patch) ||
                    (patch.oscillator3Level==0 && !patch.tiModulation.enabled && !usesTIMatrix(patch)))) break;
            sourceCost += 2;
            if (patch.ti2HyperSaw[i])
                sourceCost += 1 + 8 * unsigned(patch.hyperDensity[i]) / 127;
            if (waves[i]==Waveform::wavetable || waves[i]==Waveform::classic) sourceCost += 2;
            if (patch.ti2WavePWM[i]) sourceCost += 2;
            if (patch.ti2GrainMode[i]) sourceCost += 4;
        }
        sourceCost += patch.oscillatorSync && oscillator2AcceptsHardSync(patch) ? 2 : 0;
        sourceCost += patch.fmMode != FmMode::off ? 2 : 0;
        sourceCost += patch.subLevel > 0 ? 1 : 0;
        const bool rawMatrix = usesTIMatrix(patch);
        unsigned modulationCost = (patch.tiModulation.enabled || rawMatrix ? 4 : 0) + portableLfoDepths(patch).routeCount();
        if (!rawMatrix)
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
    static std::size_t hardSynthesisNoteLimit(std::size_t unison) noexcept {
        return synthesisVoiceBudget / std::clamp<std::size_t>(unison,1,maxUnisonVoicesPerNote);
    }
    std::size_t polyphonicNoteLimit() const noexcept {
        if(adaptivePolyphony_)return adaptiveVoiceLimit();
        return voiceLimit_==VoiceLimit::perBank?hardSynthesisNoteLimit(unisonVoicesPerNote()):maxPolyphonicNotes;
    }
    std::size_t activePolyphonicNotes() const {
        std::size_t count = 0;
        for (const auto& voice : voices_) if (voice.active()) ++count;
        return count;
    }
    std::size_t unisonVoicesPerNote() const noexcept { return std::size_t(patch_.unison); }
    std::size_t activeSynthesisVoices() const { return activePolyphonicNotes() * unisonVoicesPerNote(); }
    // Compatibility accessor: this counts active/releasing notes, not Unison lanes.
    std::size_t activeVoices() const { return activePolyphonicNotes(); }
    enum class VoiceSteal : uint8_t { none, releaseTail, heldOrSustained };
    // Report the most consequential replacement since the previous read.
    VoiceSteal consumeVoiceStealKind() noexcept {
        return std::exchange(voiceStealPending_,VoiceSteal::none);
    }
    bool consumeVoiceSteal() noexcept {return consumeVoiceStealKind()!=VoiceSteal::none;}
    using TI2CanonicalControlResult=ti2::live_controls::Result;
    using TI2CanonicalControlJournal=ti2::live_controls::Journal;
    // Canonical graph coordinator endpoint. Reads and journals use exactly the
    // same bank identities as compiled-source visits. Setup never captures a
    // part/voice/control snapshot and cannot reset a sounding native owner.
    bool configureFreshTI2CanonicalControls(const ti2::canonical_control::Resources& resources,
            const ti2_control_receivers::Metadata& metadata,unsigned part,unsigned expanded,
            const VirusSingle& carrier,const ti2::matrix_words::Resources* matrix=nullptr)noexcept {
        if(activeVoices()||sampleRate_!=48000.)return false;
        ti2::canonical_control::Receiver receiver;
        if(matrix?!receiver.initialize(resources,metadata,*matrix):!receiver.initialize(resources,metadata))return false;
        ti2::live_controls::CanonicalOwner next;if(!next.initialize(receiver,metadata,part,expanded,carrier))return false;
        std::optional<ti2::canonical_source_init::VoiceOwner<>> source;
        if(matrix){source.emplace();if(!source->initialize(receiver,*matrix))return false;}
        ti2CanonicalControls_=next;ti2CanonicalControls_.source=std::move(source);return true;
    }
    // Actual P564CB/P56119 source calls use the same receiver/resources as
    // canonical control ingress. The executing caller supplies original
    // identities/registers and the provisional canonical word journal.
    bool ti2CanonicalSourceInitializationConfigured()const noexcept {
        return bool(ti2CanonicalControls_.source)&&sampleRate_==48000.;
    }
    template<class Call,class Read> bool initializeTI2CanonicalSource(Call& invocation,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        return ti2CanonicalSourceInitializationConfigured()&&
            (*ti2CanonicalControls_.source)(invocation,read,writes);
    }
    // Complete per-voice canonical envelope/LFO/matrix producer. Uses the same
    // authenticated source binding as ingress, with current caller-owned RAM
    // and timing. This does not infer a firmware schedule from native samples.
    template<class Read,class Advance>
    ti2::canonical_voice_controls::Status serviceTI2CanonicalVoiceControls(
            const ti2::canonical_voice_controls::Registers& input,const Read& read,
            TI2CanonicalControlJournal& writes,ti2::canonical_voice_controls::Result& result,
            const Advance& advance)const noexcept {
        using Controls=ti2::canonical_voice_controls::Owner;
        using Status=ti2::canonical_voice_controls::Status;
        if(!ti2CanonicalSourceInitializationConfigured())return Status::unprepared;
        const auto& matrix=ti2CanonicalControls_.source->matrix;
        const auto* receiver=matrix.receiver();const auto* resources=matrix.resources();
        if(!receiver||!resources)return Status::unprepared;
        return Controls::processWith(*receiver,*resources,input,read,writes,result,advance);
    }
    template<class Read>
    ti2::canonical_primary_frontend::Status serviceTI2CanonicalPrimaryFrontend(
            ti2::quality_owner::OscillatorCode code,const Read& read,
            TI2CanonicalControlJournal& writes,ti2::primary_control::Result& result)const noexcept {
        if(!ti2CanonicalSourceInitializationConfigured())return ti2::canonical_primary_frontend::Status::unprepared;
        return ti2::canonical_primary_frontend::process(code,read,writes,result);
    }
    template<class Read>
    ti2::canonical_source_cache::Status serviceTI2CanonicalSourceCache(const Read& read,
            TI2CanonicalControlJournal& writes,ti2::canonical_source_cache::Result& result)const noexcept {
        using Status=ti2::canonical_source_cache::Status;
        if(!ti2CanonicalSourceInitializationConfigured())return Status::unprepared;
        const auto& matrix=ti2CanonicalControls_.source->matrix;
        const auto* receiver=matrix.receiver();const auto* resources=matrix.resources();
        if(!receiver||!resources)return Status::unprepared;
        return ti2::canonical_source_cache::process(*receiver,*resources,read,writes,result);
    }
    struct TI2CanonicalPrimaryPreparation {
        ti2::canonical_source_cache::Result cache;
        ti2::canonical_voice_controls::Result controls;
        ti2::primary_control::Result primary;
    };
    // One pending transaction from actual source-cache replay through
    // envelope/LFO/matrix production to
    // the source's live pitch/shape/mix/noise frontend. The caller executes the
    // returned source visit; no normalized native controls fill absent RAM.
    template<class Read,class Advance>
    ti2::canonical_primary_frontend::Status prepareTI2CanonicalPrimarySource(
            const ti2::canonical_voice_controls::Registers& input,ti2::quality_owner::OscillatorCode code,
            const Read& read,TI2CanonicalControlJournal& writes,TI2CanonicalPrimaryPreparation& result,
            const Advance& advance)const noexcept {
        using Status=ti2::canonical_primary_frontend::Status;using Control=ti2::canonical_voice_controls::Status;
        auto pending=writes;TI2CanonicalPrimaryPreparation next;
        const auto cache=serviceTI2CanonicalSourceCache(read,pending,next.cache);
        using Cache=ti2::canonical_source_cache::Status;
        if(cache!=Cache::applied)return cache==Cache::unprepared?Status::unprepared:cache==Cache::missingWord?Status::missingWord:cache==Cache::capacity?Status::capacity:cache==Cache::invalidAddress?Status::invalidAddress:Status::controlUnavailable;
        const auto control=serviceTI2CanonicalVoiceControls(input,read,pending,next.controls,advance);
        if(control!=Control::applied)return control==Control::unprepared?Status::unprepared:control==Control::missingWord?Status::missingWord:control==Control::capacity?Status::capacity:control==Control::invalidAddress?Status::invalidAddress:control==Control::invalidInput?Status::invalidInput:Status::controlUnavailable;
        const auto source=serviceTI2CanonicalPrimaryFrontend(code,read,pending,next.primary);
        if(source!=Status::applied)return source;
        writes=pending;result=next;return Status::applied;
    }
    struct TI2CanonicalPrimaryVector {
        TI2CanonicalPrimaryPreparation preparation;
        ti2::canonical_primary::WordResult source;
    };
    // Native cached-source replay -> control producer -> primary frontend ->
    // actual source vector in one journal. ReadCode supplies original P words;
    // XY resources, histories and samples come from the same current RAM bank.
    // Actual incoming modifiers/N6 are required. Outputs are canonical words,
    // not firmware volatile registers or a normalized floating audio bus.
    template<class Read,class ReadCode,class Advance>
    ti2::canonical_primary_frontend::Status renderTI2CanonicalPrimarySource(
            const ti2::canonical_voice_controls::Registers& input,ti2::quality_owner::OscillatorCode code,
            const Read& read,const ReadCode& readCode,TI2CanonicalControlJournal& writes,
            TI2CanonicalPrimaryVector& result,const Advance& advance,
            bool compiledPair=false)const noexcept {
        using Status=ti2::canonical_primary_frontend::Status;using Source=ti2::canonical_primary::Status;
        auto pending=writes;TI2CanonicalPrimaryVector next;
        const auto prepared=prepareTI2CanonicalPrimarySource(input,code,read,pending,next.preparation,advance);
        if(prepared!=Status::applied)return prepared;
        const auto& primary=next.preparation.primary;
        // P72F returns before P430 for a fully compiled pair. Mixed sources
        // execute P430 for the ordinary contribution before the compiled
        // nodes. Split routing still uses the mixed graph's ordinary body.
        if(!primary.ordinarySources&&!compiledPair)return Status::vectorUnavailable;
        if(primary.splitRouting&&primary.ordinarySources<2){
            const auto patched=ti2::canonical_primary_frontend::stageCompiledSplitBody(readCode,pending);
            if(patched!=Status::applied)return patched;
        }
        if(!primary.ordinarySources){
            writes=pending;result=next;return Status::applied;
        }
        const auto canonical=[&](ti2::canonical_memory::Area area,unsigned at)->std::optional<std::int32_t>{
            if(area==ti2::canonical_memory::Area::p)return readCode(at);
            return read(area==ti2::canonical_memory::Area::x?ti2::wave_cache::Space::x:ti2::wave_cache::Space::y,at);
        };
        const auto source=ti2::canonical_primary::processWordImage(next.preparation.primary.visit,
            ti2::canonical_primary::WordContext{input.m,input.n[6]},canonical,pending,next.source);
        if(source!=Source::applied)return source==Source::missingWord?Status::missingWord:source==Source::capacity?Status::capacity:source==Source::invalidAddress?Status::invalidAddress:source==Source::invalidInput?Status::invalidInput:Status::vectorUnavailable;
        writes=pending;result=next;return Status::applied;
    }
    // Actual control/audio graph construction on the caller's retained bank.
    // Resources, program identity and writable policies belong to that bank;
    // the complete plan, code stores, registers and journal publish together.
    template<class Read,class Writable,class PWritable,class Writes>
    ti2::canonical_graph_construction::Result constructTI2CanonicalGraph(
            ti2::canonical_graph_construction::Phase phase,
            const ti2::source_bindings::Resources& sources,
            ti2::canonical_graph_construction::Plan& plan,
            ti2::canonical_registers::State& context,ti2::program_code::Programs& programs,
            const Read& read,const Writable& writable,const PWritable& programWritable,
            Writes& writes)const noexcept {
        return ti2::canonical_graph_construction::process(phase,sources,plan,context,programs,
            read,writable,programWritable,writes);
    }
    // Staged original builder on the executing bank. All returned ownership,
    // code, manifest, RAM and command views publish together; the caller owns
    // genuine peripheral events and actual R7 observations between steps.
    template<class Read,class Writable,class PWritable>
    ti2::canonical_program_builder::Issue stepTI2CanonicalProgramBuilder(
            const ti2::canonical_program_builder::Cursor& cursor,
            const ti2::resource_completion::State& manager,
            const ti2::source_bindings::Resources& sources,
            const ti2::canonical_graph_construction::Plan* actualGraph,
            const ti2::program_code::Programs& programs,
            const Read& read,const Writable& writable,const PWritable& programWritable,
            ti2::canonical_program_builder::Scratch& scratch,
            ti2::canonical_program_builder::Output& output)const noexcept {
        return ti2::canonical_program_builder::step(cursor,manager,sources,actualGraph,programs,
            read,writable,programWritable,scratch,output);
    }
    // Native original load/quality/work governor. The caller owns the physical
    // bank and actual R7, and serializes events between prefix and resume.
    template<class Read,class Writes>
    ti2::canonical_load_governor::Status processTI2CanonicalLoadGovernor(
            ti2::canonical_load_governor::Entry entry,
            ti2::canonical_registers::State& context,const Read& read,Writes& writes,
            ti2::canonical_load_governor::Frontier& frontier,unsigned maximumSteals=1024)const noexcept {
        return ti2::canonical_load_governor::process(entry,context,read,writes,frontier,maximumSteals);
    }
    // Actual matching-program controller/parameter service and scratch-record
    // allocation. Memory/code, native receivers and real entry context belong
    // to the retained caller; this does not manufacture an incoming MIDI epoch.
    template<class Read,class Program,class Writes,class Calls>
    ti2::canonical_program_messages::Status processTI2CanonicalProgramMessage(
            ti2::canonical_program_messages::Entry entry,
            ti2::canonical_registers::State& context,const Read& read,
            const Program& program,Writes& writes,Calls& calls,
            ti2::canonical_program_messages::Result& result,
            const ti2::canonical_registers::ReturnStack* actualEntryStack=nullptr,
            std::optional<unsigned> actualLoopAddress=std::nullopt,
            unsigned maximumVisits=4096)const noexcept {
        return ti2::canonical_program_messages::process(entry,context,read,program,
            writes,calls,result,actualEntryStack,actualLoopAddress,maximumVisits);
    }
    // Native program/part-note routing uses actual incoming registers, canonical
    // RAM, transmit-control word and caller context. Other indirect handlers
    // remain explicit native policies in the same transaction. This callable
    // endpoint does not create a serial/IRQ epoch or activate ordinary playback.
    template<class Read,class Calls>
    ti2::midi_router::Status processTI2CanonicalMidi(
            ti2::midi_router::Entry entry,ti2::midi_router::State& context,
            const Read& read,ti2::midi_router::Journal& writes,Calls& calls,
            const ti2::canonical_registers::ReturnStack* actualEntryStack=nullptr,
            std::optional<unsigned> actualLoopAddress=std::nullopt,
            unsigned maximumVisits=4096,unsigned maximumNoteVisits=4096)const noexcept {
        return ti2::midi_router::process(entry,context,read,writes,calls,
            maximumVisits,actualEntryStack,actualLoopAddress,maximumNoteVisits);
    }
    // Native controller/program handlers require the actual separate P view.
    // The no-code overload remains valid for notes/protocol reset; missing code
    // never redirects a known handler to a caller-supplied accepting policy.
    template<class Read,class ProgramRead,class Calls>
    ti2::midi_router::Status processTI2CanonicalMidi(
            ti2::midi_router::Entry entry,ti2::midi_router::State& context,
            const Read& read,const ProgramRead& program,ti2::midi_router::Journal& writes,Calls& calls,
            const ti2::canonical_registers::ReturnStack* actualEntryStack=nullptr,
            std::optional<unsigned> actualLoopAddress=std::nullopt,
            unsigned maximumVisits=4096,unsigned maximumNoteVisits=4096)const noexcept {
        return ti2::midi_router::process(entry,context,read,program,writes,calls,
            maximumVisits,actualEntryStack,actualLoopAddress,maximumNoteVisits);
    }
    // Actual retained queue parent and packet consumers. This endpoint uses
    // supplied canonical state and actual caller frames; continuous global
    // scheduling and serial/DMA/IRQ instruction epochs remain separate owners.
    template<class Read,class Calls>
    ti2::canonical_note_queue::Status processTI2CanonicalNoteQueue(
            ti2::canonical_note_queue::Entry entry,ti2::canonical_note_queue::State& context,
            const Read& read,ti2::canonical_note_queue::Journal& writes,Calls& calls,
            ti2::canonical_note_queue::Result& result,
            const ti2::canonical_registers::ReturnStack* actualEntryStack=nullptr,
            std::optional<unsigned> actualLoopAddress=std::nullopt,
            unsigned maximumVisits=4096,unsigned maximumDescriptors=4096,
            unsigned maximumNoteVisits=4096)const noexcept {
        return ti2::canonical_note_queue::process(entry,context,read,writes,calls,
            result,maximumVisits,actualEntryStack,actualLoopAddress,maximumDescriptors,maximumNoteVisits);
    }
    // The same original P view reaches embedded MIDI in the retained queue.
    template<class Read,class ProgramRead,class Calls>
    ti2::canonical_note_queue::Status processTI2CanonicalNoteQueue(
            ti2::canonical_note_queue::Entry entry,ti2::canonical_note_queue::State& context,
            const Read& read,const ProgramRead& program,ti2::canonical_note_queue::Journal& writes,Calls& calls,
            ti2::canonical_note_queue::Result& result,
            const ti2::canonical_registers::ReturnStack* actualEntryStack=nullptr,
            std::optional<unsigned> actualLoopAddress=std::nullopt,
            unsigned maximumVisits=4096,unsigned maximumDescriptors=4096,
            unsigned maximumNoteVisits=4096)const noexcept {
        return ti2::canonical_note_queue::process(entry,context,read,program,writes,calls,
            result,maximumVisits,actualEntryStack,actualLoopAddress,maximumDescriptors,maximumNoteVisits);
    }
    // Prepare the actual global services through PC5633F. The caller owns
    // retained memory, downstream policies and the subsequent serial epoch.
    template<class Read,class Program,class Calls,class Writes>
    ti2::canonical_global_frame::Result prepareTI2CanonicalGlobalFrame(
            ti2::canonical_registers::State& context,const Read& read,
            const Program& program,Writes& writes,Calls& calls,
            const ti2::canonical_registers::ReturnStack& actualEntryStack,
            unsigned actualLoopAddress,
            const ti2::canonical_global_frame::Budgets& budgets={})const noexcept {
        return ti2::canonical_global_frame::prepare(context,read,program,writes,
            calls,actualEntryStack,actualLoopAddress,budgets);
    }
    // Native P53840..P5633F join with actual retained queue/controller work.
    // The caller owns RAM/P-code, C2, actual SSH/LA and the pending serial epoch.
    template<class Read,class Program,class Calls,class MidiCalls>
    ti2::canonical_pre_serial_frame::Result prepareTI2CanonicalMidiFrame(
            ti2::canonical_note_queue::State& context,const Read& read,
            const Program& program,ti2::canonical_note_queue::Journal& writes,
            Calls& calls,MidiCalls& midiCalls,ti2::canonical_note_queue::Result& queueResult,
            const ti2::canonical_registers::ReturnStack& actualEntryStack,
            unsigned actualLoopAddress,const ti2::canonical_global_frame::Budgets& budgets={},
            const ti2::canonical_source_midi_frame::Budgets& sourceBudgets={})const noexcept {
        return ti2::canonical_pre_serial_frame::prepare(context,read,program,writes,
            calls,midiCalls,queueResult,actualEntryStack,actualLoopAddress,budgets,sourceBudgets);
    }
    template<class Read,class Writes>
    ti2::canonical_program_supervisor::Result processTI2CanonicalOutputFrame(
            ti2::canonical_registers::State& context,const Read& read,Writes& writes,
            ti2::canonical_output_frame::Statistics& statistics)const noexcept {
        return ti2::canonical_output_frame::process(context,read,writes,statistics);
    }
    // A pending poll is a real state. Completion names the original JMP into
    // the next main epoch; neither a host clock nor a successful RTS is inferred.
    template<class Read,class Writes>
    ti2::canonical_program_supervisor::Result stepTI2CanonicalWaitEpoch(
            const ti2::canonical_wait_epoch::Cursor& cursor,const Read& read,Writes& writes,
            ti2::canonical_wait_epoch::Cursor& output)const noexcept {
        return ti2::canonical_wait_epoch::step(cursor,read,writes,output);
    }
    // Native CPU body of an already admitted ESAI interrupt. The executing
    // owner supplies its actual RAM/I/O snapshot and SSH/SSL return frame;
    // ordered peripheral commands publish with the returned register state.
    // This endpoint does not create a clock tick or admit an interrupt.
    template<class Read,class Writes>
    ti2::canonical_esai_irq::Status processTI2CanonicalEsaiInterrupt(
            unsigned entry,ti2::canonical_registers::State& context,
            const Read& read,Writes& writes,
            const ti2::canonical_registers::ReturnStack* actualEntryStack,
            std::optional<unsigned> actualSavedStatus,
            ti2::canonical_esai_irq::Return& returned)const noexcept {
        return ti2::canonical_esai_irq::process(entry,context,read,writes,
            actualEntryStack,actualSavedStatus,returned);
    }
    template<std::size_t Capacity>
    ti2::canonical_audio_peripherals::Result serviceTI2CanonicalAudioPeripherals(
            ti2::canonical_audio_peripherals::State<Capacity>& state,
            const ti2::canonical_esai_clock::Counters& counters,
            const ti2::canonical_irq_arbitration::Context& context,
            const ti2::canonical_audio_peripherals::Input& input)const noexcept {
        return ti2::canonical_audio_peripherals::service(state,counters,context,input);
    }
    template<std::size_t Capacity,class Read,class ReadP,class Writes>
    ti2::canonical_esai_irq_dispatch::Result dispatchTI2CanonicalAudioInterrupt(
            ti2::canonical_audio_peripherals::State<Capacity>& state,
            ti2::canonical_registers::State& registers,
            const ti2::canonical_esai_clock::Counters& counters,
            const ti2::canonical_irq_arbitration::Context& context,
            const ti2::canonical_esai_irq_dispatch::Caller& caller,
            const Read& read,const ReadP& code,Writes& writes,
            std::uint64_t maximumInstructions)const noexcept {
        return ti2::canonical_audio_peripherals::interrupt(state,registers,counters,
            context,caller,read,code,writes,maximumInstructions);
    }
    // Admit this retained compiler manifest against its actual records and
    // code copies. The immutable original reader belongs to its resource epoch.
    template<class Read,class ReadCode,class ReadOriginal,class Writes>
    ti2::canonical_compiled_fx::Result prepareTI2CanonicalFXBindings(
            const ti2::canonical_graph_construction::Plan& plan,unsigned graph,unsigned continuation,
            const Read& read,const ReadCode& code,const ReadOriginal& authentic,
            const Writes& writes,ti2::canonical_fx_code::Bindings& bindings,unsigned& entry)const noexcept {
        return ti2::canonical_compiled_fx::prepare(plan,graph,continuation,read,code,authentic,writes,bindings,entry);
    }
    // Native control/audio supervisor body with per-visit manifest/code
    // admission, actual prefix/geometry, threaded FX and cost/return stores.
    template<class Read,class ReadCode,class ReadOriginal,class Writes>
    ti2::canonical_program_fx::Result processTI2CanonicalProgramFX(
            ti2::canonical_program_fx::Entry entry,const ti2::canonical_graph_construction::Plan& plan,
            unsigned actualArithmeticModeWord,ti2::canonical_registers::State& context,
            const Read& read,const ReadCode& code,const ReadOriginal& authentic,Writes& writes,
            const ti2::canonical_registers::ReturnStack* actualEntryStack,
            std::optional<unsigned> actualEntryLoopAddress,unsigned maximumNodes=1024)const noexcept {
        return ti2::canonical_program_fx::process(entry,plan,actualArithmeticModeWord,context,
            read,code,authentic,writes,actualEntryStack,actualEntryLoopAddress,maximumNodes);
    }
    // Explicit native FX graph call on the caller's retained canonical bank.
    // Actual entry stack, loop address and arithmetic mode come from its frame
    // owner. No host geometry, control defaults or resource state is inferred.
    template<class Read,class Writes,class Calls>
    ti2::canonical_threaded_fx_graph::Result processTI2CanonicalFXGraph(
            unsigned entry,unsigned continuation,unsigned actualArithmeticModeWord,
            ti2::canonical_registers::State& context,const Read& read,Writes& writes,Calls& calls,
            const ti2::canonical_registers::ReturnStack* actualEntryStack,
            std::optional<unsigned> actualEntryLoopAddress,unsigned maximumNodes=1024,
            const ti2::canonical_fx_code::Bindings* actualCode=nullptr)const noexcept {
        return ti2::canonical_threaded_fx_graph::processGraph(entry,continuation,actualArithmeticModeWord,
            context,read,writes,calls,actualEntryStack,actualEntryLoopAddress,maximumNodes,actualCode);
    }
    template<class Read,class Writes>
    ti2::canonical_threaded_fx_graph::Result processTI2CanonicalFXGraph(
            unsigned entry,unsigned continuation,unsigned actualArithmeticModeWord,
            ti2::canonical_registers::State& context,const Read& read,Writes& writes,
            const ti2::canonical_registers::ReturnStack* actualEntryStack,
            std::optional<unsigned> actualEntryLoopAddress,unsigned maximumNodes=1024,
            const ti2::canonical_fx_code::Bindings* actualCode=nullptr)const noexcept {
        ti2::canonical_threaded_fx_graph::NativeReceiverCalls calls;
        return processTI2CanonicalFXGraph(entry,continuation,actualArithmeticModeWord,
            context,read,writes,calls,actualEntryStack,actualEntryLoopAddress,maximumNodes,actualCode);
    }
    // Native supervisor work call, voice graph and ring-meter return. Each
    // successful stage is published to the same caller-owned canonical bank.
    template<class Read,class ReadCode,class Advance>
    ti2::canonical_work_voice_graph::Status stepTI2CanonicalWorkVoiceGraph(
            ti2::canonical_work_voice_graph::Cursor& cursor,ti2::quality_owner::OscillatorCode sourceEpoch,
            ti2::canonical_work_voice_graph::Registers& context,const Read& read,const ReadCode& readCode,
            TI2CanonicalControlJournal& writes,ti2::canonical_work_voice_graph::Result& result,const Advance& advance,
            const ti2::canonical_graph_construction::Plan* retainedPlan=nullptr)const noexcept {
        namespace Work=ti2::canonical_work_voice_graph;
        const auto voice=ti2CanonicalVoiceDispatch(sourceEpoch,readCode,advance,retainedPlan);
        if(retainedPlan){
            if(!ti2CanonicalSourceInitializationConfigured())return Work::Status::graphRejected;
            const ti2::compiled_source::HyperSawProgramState<ReadCode> program{readCode};
            return Work::stepRetained(*retainedPlan,cursor,context,read,writes,result,voice,program);
        }
        if(cursor.retained.program)return Work::Status::invalidInput;
        return Work::step(cursor,context,read,writes,result,voice);
    }
    // Compose the original selected-program voice scheduler and a graph per
    // allocated work record, publishing each stage to the same canonical RAM.
    template<class Read,class ReadCode,class Advance>
    ti2::canonical_voice_schedule::Status stepTI2CanonicalVoiceSchedule(
            ti2::canonical_voice_schedule::Cursor& cursor,const ti2::canonical_graph_construction::Plan& plan,
            ti2::quality_owner::OscillatorCode sourceEpoch,ti2::canonical_voice_schedule::Registers& context,
            const Read& read,const ReadCode& readCode,TI2CanonicalControlJournal& writes,
            ti2::canonical_voice_schedule::Result& result,const Advance& advance)const noexcept {
        namespace Schedule=ti2::canonical_voice_schedule;
        if(!ti2CanonicalSourceInitializationConfigured())return Schedule::Status::graphRejected;
        const auto voice=ti2CanonicalVoiceDispatch(sourceEpoch,readCode,advance,&plan);
        const ti2::compiled_source::HyperSawProgramState<ReadCode> program{readCode};
        return Schedule::step(plan,cursor,context,read,writes,result,voice,program);
    }
    // Execute the actual DE0 program visits up to cache, or the selected
    // post-cache P545FE visit up to the shared input/builder tail.
    template<class Read,class ReadCode,class Original,class Plans,class Advance>
    ti2::canonical_supervisor_schedule::Result stepTI2CanonicalSupervisorSchedule(
            ti2::canonical_supervisor_schedule::Cursor& cursor,
            ti2::canonical_supervisor_schedule::Registers& context,const Read& read,const ReadCode& readCode,
            const Original& authentic,TI2CanonicalControlJournal& writes,const Plans& findPlan,const Advance& advance,
            const ti2::canonical_registers::ReturnStack& stack,unsigned loopAddress,unsigned arithmeticMode)const noexcept {
        namespace Supervisor=ti2::canonical_supervisor_schedule;
        if(!ti2CanonicalSourceInitializationConfigured())return {{Supervisor::Status::unsupportedGraph}};
        return ti2CanonicalSupervisorCalls(authentic,advance,[&](const auto& voice,const auto& work){
            return Supervisor::step(cursor,context,read,readCode,authentic,writes,findPlan,voice,work,
                stack,loopAddress,arithmeticMode);
        });
    }
    // Retained allocation lookup and supervisor publication on the real bank.
    // Caller owns startup, generation reservation, actual peripheral events and
    // later physical reclamation. Advance must stage into its supplied state;
    // it must not mutate captured external state during a provisional visit.
    template<std::size_t Capacity,class ReadCode,class Original,class Advance>
    ti2::canonical_retained_schedule::Result stepTI2CanonicalRetainedSupervisorSchedule(
            ti2::canonical_program_registry::Registry<Capacity>& programs,
            ti2::canonical_startup::Owner& bank,ti2::canonical_bus::Peripherals& peripherals,
            ti2::canonical_supervisor_schedule::Cursor& cursor,
            ti2::canonical_supervisor_schedule::Registers& context,
            ti2::canonical_retained_schedule::Scratch& scratch,const ReadCode& readCode,
            const Original& authentic,const Advance& advance,
            const ti2::canonical_registers::ReturnStack& stack,unsigned loopAddress,unsigned arithmeticMode)const noexcept {
        namespace Owned=ti2::canonical_retained_schedule;
        if(!ti2CanonicalSourceInitializationConfigured())
            return {Owned::Status::scheduleRejected,{{ti2::canonical_supervisor_schedule::Status::unsupportedGraph}}};
        return ti2CanonicalSupervisorCalls(authentic,advance,[&](const auto& voice,const auto& work){
            return Owned::step(programs,bank,peripherals,cursor,context,scratch,readCode,authentic,
                voice,work,stack,loopAddress,arithmeticMode);
        });
    }
    // One supervisor-owned retained work call. This includes P543D0 allocation
    // and copy when reached, and the original P0F59/P0F60 prefix and return.
    template<class Read,class ReadCode,class Advance>
    ti2::canonical_program_supervisor::Result processTI2CanonicalRetainedWork(
            unsigned entry,const ti2::canonical_graph_construction::Plan& plan,
            ti2::quality_owner::OscillatorCode sourceEpoch,
            ti2::canonical_program_supervisor::Registers& context,const Read& read,const ReadCode& readCode,
            TI2CanonicalControlJournal& writes,const Advance& advance)const noexcept {
        namespace Supervisor=ti2::canonical_program_supervisor;
        if(entry!=0xf51&&entry!=0xf59&&entry!=0x543d0)return {Supervisor::Status::unsupportedEntry,entry};
        if(!ti2CanonicalSourceInitializationConfigured())return {Supervisor::Status::unsupportedGraph,entry};
        const auto voice=ti2CanonicalVoiceDispatch(sourceEpoch,readCode,advance,&plan);
        using ProgramState=ti2::compiled_source::HyperSawProgramState<ReadCode>;
        ti2::canonical_work_voice_graph::SupervisorWork<decltype(voice),ProgramState> work{&plan,&voice,512,ProgramState{readCode}};
        return Supervisor::process(entry,context,read,writes,work);
    }
private:
    template<class Original,class Advance,class Dispatch>
    auto ti2CanonicalSupervisorCalls(const Original& authentic,const Advance& advance,const Dispatch& dispatch)const noexcept {
        namespace Schedule=ti2::canonical_voice_schedule;
        namespace Quality=ti2::canonical_quality;
        const auto sourceEpoch=[&](const auto& actualCode,const auto& journal,auto& epoch){
            const auto live=Quality::readOscillatorCode(actualCode,authentic,journal,epoch);
            if(live==Quality::Status::missingWord)return Schedule::Status::missingWord;
            return live==Quality::Status::applied?Schedule::Status::applied:Schedule::Status::graphRejected;
        };
        const auto voice=[&](auto& selection,const auto& plan,auto& registers,const auto& memory,
                              const auto& actualCode,auto& journal,auto& result)->Schedule::Status {
            ti2::quality_owner::OscillatorCode epoch{};
            const auto admitted=sourceEpoch(actualCode,journal,epoch);
            if(admitted!=Schedule::Status::applied)return admitted;
            return this->stepTI2CanonicalVoiceSchedule(selection,plan,epoch,registers,
                memory,actualCode,journal,result,advance);
        };
        const auto work=[&](auto& selection,const auto& plan,auto& registers,const auto& memory,
                             const auto& actualCode,auto& journal,auto& result)->Schedule::Status {
            ti2::quality_owner::OscillatorCode epoch{};
            const auto admitted=sourceEpoch(actualCode,journal,epoch);
            if(admitted!=Schedule::Status::applied)return admitted;
            return this->stepTI2CanonicalWorkVoiceGraph(selection,epoch,registers,
                memory,actualCode,journal,result,advance,&plan);
        };
        return dispatch(voice,work);
    }
    template<class ReadCode,class Advance>
    auto ti2CanonicalVoiceDispatch(ti2::quality_owner::OscillatorCode sourceEpoch,
            const ReadCode& readCode,const Advance& advance,
            const ti2::canonical_graph_construction::Plan* retainedPlan)const noexcept {
        return [this,sourceEpoch,&readCode,&advance,retainedPlan]
                (unsigned entry,auto& q,const auto& memory,auto& pending,auto& output){
            namespace Graph=ti2::canonical_voice_graph;
            const auto body=Graph::Entry(entry);
            bool compiledPair=false;
            if(retainedPlan&&body==Graph::Entry::source){
                const auto& manifest=retainedPlan->graphs[1];
                if(manifest.sourceCount>manifest.sources.size())return Graph::Status::invalidContext;
                unsigned sources=0;
                for(unsigned i=0;i<manifest.sourceCount;++i){
                    const auto& source=manifest.sources[i];
                    if(source.parent==ti2::descriptor_compiler::noSource&&source.completed&&
                       source.model>0&&source.model<=7&&source.nodeCount)++sources;
                }
                compiledPair=sources==2;
            }
            return this->stepTI2CanonicalVoiceGraph(body,sourceEpoch,q,memory,readCode,pending,output,advance,compiledPair);
        };
    }
public:
    // One actual voice-graph stage. The caller publishes its journal and
    // dispatches the returned native graph continuation before the next stage.
    // No firmware instruction decoder or ordinary-renderer substitute runs.
    template<class Read,class ReadCode,class Advance>
    ti2::canonical_voice_graph::Status stepTI2CanonicalVoiceGraph(
            ti2::canonical_voice_graph::Entry entry,ti2::quality_owner::OscillatorCode sourceEpoch,
            ti2::canonical_voice_graph::Registers& context,
            const Read& read,const ReadCode& readCode,TI2CanonicalControlJournal& writes,
            ti2::canonical_voice_graph::Result& result,const Advance& advance,
            bool compiledPair=false)const noexcept {
        namespace Graph=ti2::canonical_voice_graph;using Status=Graph::Status;
        if(!ti2CanonicalSourceInitializationConfigured())return Status::unprepared;
        const auto* receiver=ti2CanonicalControls_.source->matrix.receiver();if(!receiver)return Status::unprepared;
        switch(entry){
        case Graph::Entry::source:{
            const auto primary=[&](const auto& q,const auto& memory,auto& pending){
                TI2CanonicalPrimaryVector output;
                return renderTI2CanonicalPrimarySource(q,sourceEpoch,memory,readCode,pending,output,advance,compiledPair)==ti2::canonical_primary_frontend::Status::applied;
            };
            return Graph::begin(context,read,writes,result,advance,primary);
        }
        case Graph::Entry::additionalSource:{
            const auto third=[&](const auto& q,const auto& memory,auto& pending){
                ti2::canonical_third::Result output;
                return ti2::canonical_third::process(ti2::canonical_primary::WordContext{q.m,q.n[6]},memory,readCode,pending,output)==ti2::canonical_third::Status::applied;
            };
            return Graph::additionalSource(context,read,writes,result,third);
        }
        case Graph::Entry::preparedSource:case Graph::Entry::firstPass:case Graph::Entry::additionalPass:
            return Graph::audio(entry,context,read,writes,result,advance);
        case Graph::Entry::afterFirst:case Graph::Entry::afterLater:{
            const auto controls=[&](const auto& q,const auto& memory,auto& pending){ti2::canonical_voice_controls::Result output;
                return serviceTI2CanonicalVoiceControls(q,memory,pending,output,advance)==ti2::canonical_voice_controls::Status::applied;};
            return Graph::next(entry,*receiver,context,read,writes,result,advance,controls);
        }
        case Graph::Entry::returnGraph:return Graph::leave(context,read,writes,result);
        }
        return Status::unsupportedEntry;
    }
    const ti2::live_controls::CanonicalOwner* ti2CanonicalControls()const noexcept {
        return ti2CanonicalControls_?&*ti2CanonicalControls_:nullptr;
    }
    template<class Read> TI2CanonicalControlResult receiveTI2CanonicalParameterByte(unsigned ordinal,unsigned value,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->editByte(ordinal,value,read,writes);
    }
    template<class Read> TI2CanonicalControlResult receiveTI2CanonicalParameterQ16(unsigned ordinal,std::int32_t value,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->editQ16(ordinal,value,read,writes);
    }
    template<class Read> TI2CanonicalControlResult receiveTI2CanonicalNativeParameter(std::string_view id,double plain,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->editNativeParameter(id,plain,read,writes);
    }
    template<class Read> TI2CanonicalControlResult receiveTI2CanonicalMidiController(unsigned cc,unsigned value,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->midiControllerByte(cc,value,read,writes);
    }
    template<class Read> TI2CanonicalControlResult beginTI2CanonicalControlPrimary(const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->primary(read,writes);
    }
    template<class Read> TI2CanonicalControlResult serviceTI2CanonicalControlNoteOn(const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->noteOn(read,writes);
    }
    template<class Read> TI2CanonicalControlResult serviceTI2CanonicalControlMusical(ti2_control_smooth::MusicalClockWords clock,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->musical(clock,read,writes);
    }
    ti2_control_runtime::Status elapseTI2CanonicalControlFrames(unsigned frames)noexcept {
        return ti2CanonicalControls_&&sampleRate_==48000.?ti2CanonicalControls_->elapse(frames):
            sampleRate_!=48000.?ti2_control_runtime::Status::unsupportedRate:ti2_control_runtime::Status::missingMetadata;
    }
    std::optional<ti2_control_smooth::ReplayBank> makeTI2CanonicalControlReplay(ti2_control_smooth::BlockLayout layout)const noexcept {
        return ti2CanonicalControls_&&sampleRate_==48000.?ti2CanonicalControls_->replay(layout):std::nullopt;
    }
    template<class Read> TI2CanonicalControlResult replayTI2CanonicalControls(ti2_control_smooth::ReplayBank& bank,std::int32_t gate,
            const Read& read,TI2CanonicalControlJournal& writes,ti2_control_smooth::ReplayStep& step)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->replayNext(bank,gate,read,writes,step);
    }
    template<class Read> TI2CanonicalControlResult selectTI2CanonicalControlPart(unsigned part,const VirusSingle& carrier,
            const Read& read,const TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->selectPart(part,carrier,read,writes);
    }
    template<class Read> TI2CanonicalControlResult retireTI2CanonicalControlPart(unsigned part,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->retirePart(part,read,writes);
    }
    template<class Read> TI2CanonicalControlResult invalidateTI2CanonicalPartReceiver(unsigned part,unsigned ordinal,
            const Read& read,TI2CanonicalControlJournal& writes)noexcept {
        if(!ti2CanonicalControls_||sampleRate_!=48000.)return unavailableTI2CanonicalControls();
        return ti2CanonicalControls_->invalidatePartReceiver(part,ordinal,read,writes);
    }
    TI2CanonicalControlResult unavailableTI2CanonicalControls()const noexcept {
        return {ti2::live_controls::Status::uninitialized,sampleRate_!=48000.?
            ti2_control_runtime::Status::unsupportedRate:ti2_control_runtime::Status::missingMetadata};
    }
    using TI2ControlStatus=ti2_control_runtime::Status;
    using TI2ControlConsumer=ti2_control_runtime::Consumer;
    // Fresh setup only. Ordinary mode/patch edits never call this operation.
    TI2ControlStatus configureFreshTI2Controls(const ti2_control_receivers::Metadata& metadata)noexcept {
        if(activeVoices())return TI2ControlStatus::busy;
        const auto result=controlRuntime_.configureFresh(metadata);
        if(result!=TI2ControlStatus::applied)return result;
        return controlRuntime_.setMode(patch_.ti2ControlSmoothMode);
    }
    TI2ControlStatus updateTI2ControlMetadata(const ti2_control_receivers::Metadata& metadata)noexcept {
        if(activeVoices())return TI2ControlStatus::busy;
        return controlRuntime_.updateMetadata(metadata);
    }
    TI2ControlStatus setTI2ControlConsumer(unsigned ordinal,TI2ControlConsumer consume,void* context)noexcept {
        if(activeVoices())return TI2ControlStatus::busy;
        return controlRuntime_.setConsumer(ordinal,consume,context);
    }
    TI2ControlStatus setTI2ControlSmoothMode(unsigned mode)noexcept {
        if(mode>20)return TI2ControlStatus::invalidMode;
        patch_.ti2ControlSmoothMode=std::uint8_t(mode);
        return controlRuntime_.setMode(mode);
    }
    ti2_control_runtime::ReceiveResult receiveTI2Control(unsigned ordinal,std::int32_t word,
                                                       std::int32_t partYMinusTwo=0)noexcept {
        if(ordinal==ti2_control_receivers::modeOrdinal) {
            if(word<0 || (word&0xffff) || word>(20<<16))return {TI2ControlStatus::invalidMode};
            return {setTI2ControlSmoothMode(unsigned(word)>>16)};
        }
        if(sampleRate_!=48000.)return {TI2ControlStatus::unsupportedRate};
        return controlRuntime_.receive(ordinal,word,partYMinusTwo);
    }
    const ti2_control_runtime::Runtime& ti2ControlRuntime()const noexcept {return controlRuntime_;}
    TI2ControlStatus ti2ControlServiceStatus()const noexcept {
        if(!controlRuntime_.configured())return TI2ControlStatus::missingMetadata;
        if(sampleRate_!=48000.)return TI2ControlStatus::unsupportedRate;
        return ti2ControlExternal_?TI2ControlStatus::externalServiceRequired:TI2ControlStatus::applied;
    }
    // Shared voice-bank callers service one coordinator before each rendered
    // span. They must not run independent primary clocks in helper Engines.
    void setTI2ControlExternalService(bool external)noexcept {ti2ControlExternal_=external;}
    TI2ControlStatus beginTI2ControlPrimary()noexcept {
        if(sampleRate_!=48000.)return TI2ControlStatus::unsupportedRate;
        return controlRuntime_.beginPrimary();
    }
    TI2ControlStatus elapseTI2ControlFrames(unsigned frames)noexcept {
        if(sampleRate_!=48000.)return TI2ControlStatus::unsupportedRate;
        return controlRuntime_.elapse(frames);
    }
    TI2ControlStatus serviceTI2MusicalControl(ti2_control_smooth::MusicalClockWords clock)noexcept {
        if(sampleRate_!=48000.)return TI2ControlStatus::unsupportedRate;
        return controlRuntime_.musical(clock);
    }
    TI2ControlStatus serviceTI2ControlNoteOn()noexcept {
        if(sampleRate_!=48000.)return TI2ControlStatus::unsupportedRate;
        return controlRuntime_.noteOn();
    }
    std::optional<ti2_control_smooth::ReplayBank> makeTI2ControlReplay(ti2_control_smooth::BlockLayout layout)const noexcept {
        return sampleRate_==48000.?controlRuntime_.replay(layout):std::nullopt;
    }
    ti2_control_smooth::ReplayStep replayTI2Controls(ti2_control_smooth::ReplayBank& bank,std::int32_t gate)noexcept {
        return sampleRate_==48000.?controlRuntime_.replayNext(bank,gate):ti2_control_smooth::ReplayStep::unavailable;
    }
    // Overwrite separate L/R float buffers. No allocation, locks or file I/O.
    void render(float* left,float* right,std::size_t frames) {
        if(!controlRuntime_.configured() || ti2ControlExternal_ || sampleRate_!=48000.) {
            renderOutput(left,right,frames,nullptr,nullptr);return;
        }
        while(frames) {
            controlRuntime_.beginPrimary();
            const auto count=std::min(frames,std::size_t(controlRuntime_.untilPrimary()));
            renderOutput(left,right,count,nullptr,nullptr);
            controlRuntime_.elapse(unsigned(count));
            left+=count;right+=count;frames-=count;
        }
    }
    bool supportsParallelVoiceBanks(bool sharedPolyphonicGlide=false) const noexcept {
        const auto arp=patch_.arpeggiator.mode;
        const bool schedulable=arp==ArpMode::off ||
            (!tiArpRoutes_ && (arp==ArpMode::matrix || !arpMatrixSourceUsed_));
        return schedulable && supportsParallelVoiceBanksWithSharedArpeggiator(sharedPolyphonicGlide);
    }
    // The coordinator supplies shared scheduler feedback and, when opted in,
    // the globally previous voice's current pitch at note admission.
    bool supportsParallelVoiceBanksWithSharedArpeggiator(bool sharedPolyphonicGlide=false) const noexcept {
        const bool glideSafe=patch_.tiModulation.portamento==0 ||
            (sharedPolyphonicGlide && patch_.arpeggiator.mode==ArpMode::off);
        return patch_.keyMode==KeyMode::poly && glideSafe && !tiPortamento_ && !ti2FineDrift_;
    }
    bool arpeggiatorIdle() const noexcept {return arpeggiator_.idle();}
    bool hasArpeggiatorFeedback() const noexcept {return tiArpRoutes_;}
    bool usesArpeggiatorSource() const noexcept {return arpMatrixSourceUsed_;}
#ifdef VIRION_ADAPTER_TEST
    void setArpeggiatorObserverForTest(Arpeggiator::EventObserver observer,void* context) noexcept {
        arpeggiator_.setEventObserver(observer,context);
    }
#endif
    void holdArpeggiatorKey(int note,int velocity) {arpeggiator_.noteOn(note,velocity);}
    void releaseArpeggiatorKey(int note) {arpeggiator_.noteOff(note);}
    double arpeggiatorMatrixValue() const noexcept {return arpeggiator_.matrixValue();}
    template<class Emit> void tickBankArpeggiator(Emit&& emit) {
        arpeggiator_.tick(sampleRate_,tempo_,std::forward<Emit>(emit));
    }
    template<class Emit, class BeforeSchedule> void tickBankArpeggiator(Emit&& emit, BeforeSchedule&& beforeSchedule) {
        arpeggiator_.tick(sampleRate_,tempo_,std::forward<Emit>(emit),std::forward<BeforeSchedule>(beforeSchedule));
    }
    void advanceBankFreePhase() noexcept {
        for(size_t osc=0;osc<3;++osc) {
            classicFreePhase_[osc]+=classicFreeFrequency_[osc]/sampleRate_;
            classicFreePhase_[osc]-=std::floor(classicFreePhase_[osc]);
        }
    }
    // Read only setup-time resources. They remain immutable for the lifetime
    // of the MPC engine. The control worker never copies the live voice state.
    std::unique_ptr<Engine> prepareVoiceBank(double rate,bool adaptive,bool sharedFilter,bool neon) const {
        auto bank=std::make_unique<Engine>(rate,voiceLimit_);
        if(!bank->setWavetables(wavetables_) || !bank->setClassicWaveforms(classicWaves_) ||
           (arpPatterns_ && !bank->setArpPatterns(arpPatterns_)) ||
           (effects_.ti2CommonDistortionTables() && !bank->setTI2CommonDistortionTables(effects_.ti2CommonDistortionTables())) ||
           (effects_.ti2ModernReducerTables() && !bank->setTI2ModernReducerTables(effects_.ti2ModernReducerTables())) ||
           (effects_.ti2LegacyReducerTables() && !bank->setTI2LegacyReducerTables(effects_.ti2LegacyReducerTables())) ||
           (effects_.ti2LegacyCommonDistortionTables() && !bank->setTI2LegacyCommonDistortionTables(effects_.ti2LegacyCommonDistortionTables())) ||
           (effects_.ti2PrimaryDistortionTables() && !bank->setTI2PrimaryDistortionTables(effects_.ti2PrimaryDistortionTables())) ||
           (effects_.ti2SpiceDistortionTables() && !bank->setTI2SpiceDistortionTables(effects_.ti2SpiceDistortionTables())) ||
           (effects_.hasTI2PhaserTables() && !bank->setTI2PhaserTables(effects_.ti2PhaserTables())) ||
           (effects_.hasTI2EqualizerTables() && !bank->setTI2EqualizerTables(effects_.ti2EqualizerTables())) ||
           (effects_.ti2CharacterResource() && !bank->setTI2CharacterResource(effects_.ti2CharacterResource())) ||
           (effects_.ti2CharacterTables() && !bank->setTI2CharacterTables(effects_.ti2CharacterTables())) ||
           (effects_.ti2AnalogBoostWordResource() && !bank->setTI2AnalogBoostWordResource(effects_.ti2AnalogBoostWordResource())) ||
           (ti2FiltersLoaded_ && !bank->setTI2FilterTables(ti2FilterTables_)) ||
           (ti2TablesLoaded_ && !bank->setTI2EnvelopeTables(ti2Tables_)) ||
           (ti2WavesLoaded_ && !bank->setTI2Waves(ti2Waves_)) ||
           (ti2OscillatorsLoaded_ && !bank->setTI2OscillatorTables(ti2Oscillators_)))return {};
        bank->ti2ResidentWave_=ti2ResidentWave_;
        bank->ti2HighFinePitch_=ti2HighFinePitch_;
        bank->ti2ClassicKeyfollow_=ti2ClassicKeyfollow_;
        bank->setAdaptivePolyphony(adaptive);
        bank->setSharedUnisonFilter(sharedFilter);
        bank->setNeonVoiceBatching(neon);
        return bank;
    }
    bool voiceBankIdle() const noexcept {
        return std::none_of(voices_.begin(),voices_.end(),[](const auto& voice) {
            return voice.active() || voice.fade>0;
        });
    }
    // Render owner only, before admitting notes into a newly enabled bank.
    // Preserve the primary's control cadence, free-running phases and pedal
    // state. Existing effects histories remain on the primary.
    bool syncIdleVoiceBankFrom(const Engine& primary) {
        if(!setPatch(primary.patch_,primary.sourcePhaseRoutingMask_))return false;
        setTempo(primary.tempo_);
        controls_=primary.controls_;
        channelVolumeInput_=primary.channelVolumeInput_;
        controlsSettled_=primary.controlsSettled_;
        settledControls_=primary.settledControls_;
        tiControllerSlots_=primary.tiControllerSlots_;
        tiPatchVolumeTarget_=primary.tiPatchVolumeTarget_;
        midiBendValue_=primary.midiBendValue_;
        sustain_=primary.sustain_;
        lfos_=primary.lfos_;
        linkedGlobalLfos_=primary.linkedGlobalLfos_;linkedGlobalValues_=primary.linkedGlobalValues_;
        linkedGlobalOffset_=primary.linkedGlobalOffset_;linkedGlobalReady_=primary.linkedGlobalReady_;linkedGlobalCount_=primary.linkedGlobalCount_;
        classicFreePhase_=primary.classicFreePhase_;
        classicFreeFrequency_=primary.classicFreeFrequency_;
        return true;
    }
    struct BankVoicePriority {
        bool releasing;
        double level;
        std::uint64_t order;
        bool precedes(const BankVoicePriority& other) const noexcept {
            if(releasing!=other.releasing)return releasing;
            if(releasing && level!=other.level)return level<other.level;
            return order<other.order;
        }
    };
    // The coordinator owns held-key counts for parallel polyphonic rendering.
    // The shared order ranks victims across banks without changing local RNG seeds.
    void noteOnInVoiceBank(int note,int velocity,std::uint64_t order,
                           std::optional<double> previousPitch=std::nullopt) {
        startVoice(note,velocity,order,previousPitch);
    }
    // Render owner only, with helpers joined. Like single-bank startVoice,
    // retain the last voice's pitch after release, even when its AMP is idle.
    double previousNotePitch() const noexcept {
        return previousVoice_<voices_.size() ?
            voices_[previousVoice_].note+voices_[previousVoice_].tiGlide : previousNotePitch_;
    }
    // Transfer history when an idle bank is retired/reassigned, or its old
    // owner is cleared on a coupled-mode transition. Does not retune any voice.
    void seedPreviousNotePitch(double pitch) noexcept {
        previousVoice_=voices_.size();
        previousNotePitch_=std::isfinite(pitch) && pitch>=0. && pitch<=127. ? pitch : -1.;
    }
    void noteOffInVoiceBank(int note,int velocity) {releasePolyphonicKey(note,velocity);}
    std::optional<BankVoicePriority> bankVoiceStealPriority() const noexcept {
        const auto index=voiceStealIndex(true);
        if(index==voices_.size())return std::nullopt;
        return bankVoicePriority(voices_[index]);
    }
    std::optional<std::uint64_t> oldestBankKeyOrder(int note) const noexcept {
        std::optional<std::uint64_t> oldest;
        for(const auto& voice:voices_)if(voice.held && voice.note==note &&
            (!oldest || voice.bankOrder<*oldest))oldest=voice.bankOrder;
        return oldest;
    }
    // Report the newest sounding voice even between control ticks. An older
    // bank must never update a shared destination while that voice owns it.
    struct BankEffectFrame {
        std::uint64_t order=0;
        bool active=false,update=false;
        Effects::TIMatrixValues values{};
        std::optional<std::int32_t> arpPhaserFrequencyDeltaQ16{};
        std::array<double,3> arpeggiator{};
        double lfo2PatchVolumeSource=0.;
    };
    bool hasSharedEffectModulation() const noexcept {return tiEffectRoutes_;}
    bool hasSharedModulation() const noexcept {
        return hasSharedEffectModulation() || tiArpRoutes_ || usesTILfo2PatchVolume();
    }
    bool effectsUseDeferredPatchVolume() const noexcept {
        return effects_.distortionBeforePatchVolume(tiEffectRoutes_,tiDistortionMixRouted_);
    }
    void renderVoiceBank(Stereo* output,std::size_t frames,BankEffectFrame* sharedEffects=nullptr,
                         bool externalArpClock=false,bool firstPhaseAdvanced=false,
                         bool deferPatchVolume=false,double* postDistortionGains=nullptr,
                         double externalArpMatrix=0.0) {
        renderOutput(nullptr,nullptr,frames,output,sharedEffects,externalArpClock,firstPhaseAdvanced,
            deferPatchVolume,postDistortionGains,externalArpMatrix);
    }
    bool canRenderSettledIdleVoiceBank(bool externalArpClock) const noexcept {
        return controlsSettled_ && !ti2FineDrift_ &&
            (externalArpClock || patch_.arpeggiator.mode==ArpMode::off) && voiceBankIdle();
    }
    bool renderSettledIdleVoiceBank(Stereo* output,std::size_t frames,BankEffectFrame* sharedEffects,
                                   bool externalArpClock,bool firstPhaseAdvanced,bool deferPatchVolume,
                                   double* postDistortionGains) {
        if(!frames || !canRenderSettledIdleVoiceBank(externalArpClock))return false;
        // Keep the bank's own clocks for the next note. There are no voices
        // or steal fades to mix or to supply shared effects modulation.
        const double insertLevel=deferPatchVolume ? virusPatchVolume(123) : 0.0;
        const double inputLevel=usesTILfo2PatchVolume() ? virusPatchVolume(123) :
            insertLevel ? insertLevel : settledControls_[gain];
        const double silence=0.0*inputLevel*settledControls_[channelGain];
        const double postGain=insertLevel ? settledControls_[gain]/insertLevel : 1.0;
        wavePendingCount_=0;
        for(std::size_t i=0;i<frames;++i) {
            if(i || !firstPhaseAdvanced)advanceBankFreePhase();
            advanceLfos(settledControls_);
            output[i]={silence,silence};
            if(sharedEffects)publishGlobalModulation(nullptr,false,&sharedEffects[i]);
            if(postDistortionGains)postDistortionGains[i]=postGain;
        }
        return true;
    }
    void renderEffectsBus(const Stereo* input,float* left,float* right,std::size_t frames,
                          const BankEffectFrame* const* sharedEffects=nullptr,std::size_t banks=0,
                          const double* postDistortionGains=nullptr) {
        if(frames)effectsProcessed_=true;
        if(!sharedEffects) {
            if(!postDistortionGains) {
                for(std::size_t i=0;i<frames;++i)writeOutput(processEffects(input[i]),left[i],right[i]);
            } else {
                for(std::size_t i=0;i<frames;++i)writeOutput(processEffects(input[i],postDistortionGains[i]),left[i],right[i]);
            }
            return;
        }
        const BankEffectFrame* lastArpUpdate=nullptr;
        for(std::size_t i=0;i<frames;++i) {
            const BankEffectFrame* newest=nullptr;
            for(std::size_t bank=0;bank<banks;++bank) {
                const auto& candidate=sharedEffects[bank][i];
                if(candidate.active && (!newest || candidate.order>newest->order))newest=&candidate;
            }
            if(newest && newest->update) {
                if(tiEffectRoutes_)effects_.setTIMatrixValues(newest->values,newest->arpPhaserFrequencyDeltaQ16);
                if(tiArpRoutes_)lastArpUpdate=newest;
                if(usesTILfo2PatchVolume()) updateTILfo2PatchVolume(newest->lfo2PatchVolumeSource);
            }
            const double postGain=postDistortionGains ? postDistortionGains[i] : 1.0;
            writeOutput(processEffects(input[i],postGain),left[i],right[i]);
        }
        // There are no scheduling decisions inside this rendered span. The
        // next decision observes the last update from its newest voice.
        if(lastArpUpdate) {
            const auto& offsets=lastArpUpdate->arpeggiator;
            arpeggiator_.setTIMatrixModulation(offsets[0],offsets[1],offsets[2]);
        }
    }
private:
    static void writeOutput(Stereo output,float& left,float& right) {
        left=static_cast<float>(std::clamp(output.left,-1.0,1.0));
        right=static_cast<float>(std::clamp(output.right,-1.0,1.0));
    }
    void renderOutput(float* left,float* right,std::size_t frames,Stereo* dry,BankEffectFrame* sharedEffects,
                      bool externalArpClock=false,bool firstPhaseAdvanced=false,
                      bool deferBankPatchVolume=false,double* postDistortionGains=nullptr,
                      double externalArpMatrix=0.0) {
        const bool deferPatchVolume=dry ? deferBankPatchVolume : effectsUseDeferredPatchVolume();
        // Use the same input level at which the native inserts were calibrated.
        const double insertReferenceLevel=deferPatchVolume ? virusPatchVolume(123) : 0.0;
        if(needsLinkedLfos()) {
            if(useSerialVoiceSaturation(patch_))
                renderScalar<false,true,true>(left,right,frames,dry,sharedEffects,externalArpClock,firstPhaseAdvanced,insertReferenceLevel,postDistortionGains,externalArpMatrix);
            else renderScalar<false,false,true>(left,right,frames,dry,sharedEffects,externalArpClock,firstPhaseAdvanced,insertReferenceLevel,postDistortionGains,externalArpMatrix);
            return;
        }
        if(useSerialVoiceSaturation(patch_)) {
            renderScalar<false,true>(left,right,frames,dry,sharedEffects,externalArpClock,firstPhaseAdvanced,insertReferenceLevel,postDistortionGains,externalArpMatrix);
            return;
        }
#if defined(__aarch64__) && defined(__ARM_NEON)
        // Only ordinary recovered filters can use the shared integer kernel.
        const bool eligible=!useSharedUnisonFilter(patch_) && !useSplitFilters(patch_) && !voiceSaturationMode(patch_) &&
            (pairedFilterProcessing_ || neonVoiceBatching_) &&
            ti2FiltersLoaded_ && patch_.ti2ClassicFilters &&
            patch_.filter1Mode!=FilterMode::bypass && patch_.filter2Mode!=FilterMode::bypass &&
            !analogFilterMode(patch_.filter1Mode) && !analogFilterMode(patch_.filter2Mode);
        if (eligible) {
            const auto count = unsigned(patch_.unison);
            // Keep the established threshold for pairing Unison lanes.
            if (count >= 4) {
                renderPaired<false>(left,right,frames,dry,sharedEffects,externalArpClock,firstPhaseAdvanced,insertReferenceLevel,postDistortionGains,externalArpMatrix);
                return;
            }
            if (neonVoiceBatching_ && count == 1 && activeVoices() > 1) {
                renderPaired<true>(left,right,frames,dry,sharedEffects,externalArpClock,firstPhaseAdvanced,insertReferenceLevel,postDistortionGains,externalArpMatrix);
                return;
            }
        }
#endif
        // Choose the portable Classic/lowpass24 kernel once per render span.
        // Keep the per-lane dispatch for other patches on its existing path.
        const bool portableClassic24=!ti2FiltersLoaded_ && !ti2OscillatorsLoaded_ && !independentSplitFilters(patch_) &&
            patch_.oscillator1==Waveform::classic && patch_.oscillator2==Waveform::classic &&
            patch_.filter1Mode==FilterMode::lowpass24 && patch_.filter2Mode==FilterMode::lowpass24;
        if(portableClassic24)renderScalar<true>(left,right,frames,dry,sharedEffects,externalArpClock,firstPhaseAdvanced,insertReferenceLevel,postDistortionGains,externalArpMatrix);
        else renderScalar<false>(left,right,frames,dry,sharedEffects,externalArpClock,firstPhaseAdvanced,insertReferenceLevel,postDistortionGains,externalArpMatrix);
    }
    Stereo processEffects(Stereo ingress,double postDistortionGain=1.0) {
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
        if (!usesTILfo2PatchVolume()) return effects_.process(ingress,highpass,postDistortionGain);
        const auto output=effects_.process(ingress,highpass);
        const double current=tiLfo2PatchVolumeGain_;
        if (tiLfo2PatchVolumeRampRemaining_) {
            tiLfo2PatchVolumeGain_+=tiLfo2PatchVolumeGainStep_;
            if (!--tiLfo2PatchVolumeRampRemaining_) tiLfo2PatchVolumeGain_=tiLfo2PatchVolumeTarget_;
        }
        return {output.left*current,output.right*current};
    }
    unsigned voiceSaturationMode(const Patch& patch) const noexcept {
        return voiceSaturationMode(patch,sampleRate_);
    }
    unsigned voiceSaturationMode(const Patch& patch,double rate) const noexcept {
        if(!ti2FiltersLoaded_ || !usesTI2VoiceSaturation(patch))return 0;
        const unsigned mode=patch.filterSaturation;
        if(ti2FilterTables_.hasFullVoiceSaturation)return mode;
        // Older resources keep the qualified topology and rate of each transfer.
        if(mode==7 && rate==48000 && ti2FilterTables_.hasParallelMix &&
           usesTI2Serial6Rectifier(patch))return mode;
        if(ti2FilterTables_.hasParallelShaper &&
           (usesTI2ParallelShaper(patch) || (mode==6 && rate==48000 &&
            patch.filterRouting==FilterRouting::split && patch.ti2OscillatorMix &&
            patch.tiModulation.enabled)))return mode;
        if(!usesTI2SerialVoiceSaturation(patch,mode))return 0;
        if(mode==2 && ti2FilterTables_.hasSerialSoft && patch.filterRouting==FilterRouting::serial)return mode;
        if(mode==4 && ti2FilterTables_.hasHardVoiceSaturation)return mode;
        if(mode==5 && ti2FilterTables_.hasSerialDigital)return mode;
        if(mode==6 && ti2FilterTables_.hasParallelShaper)return mode;
        return 0;
    }
    bool useSerialVoiceSaturation(const Patch& patch) const noexcept {
        return voiceSaturationMode(patch) &&
            (patch.filterRouting==FilterRouting::serial || patch.filterRouting==FilterRouting::serial6);
    }
    double serialHardWordScale(const Patch& patch,unsigned saturation) const noexcept {
        // The calibrated mixer uses a 3 dB lower word domain than the TI2
        // Filter 1 input in the qualified Serial 4 Hard path.
        return sampleRate_==48000 && saturation==4 &&
            (patch.filterRouting==FilterRouting::serial || patch.filterRouting==FilterRouting::serial6) &&
            ti2FilterTables_.hasParallelMix && useCurrentTI2FilterModel(patch) ? std::sqrt(2.0) : 1.0;
    }
    bool useCurrentTI2FilterModel(const Patch& patch) const noexcept {
        const bool classicFirst=patch.filter1Mode<=FilterMode::notch;
        return ti2FiltersLoaded_ && ti2FilterTables_.hasFullVoiceSaturation &&
            hasTI2VoiceFilterProvenance(patch) && (classicFirst || analogFilterMode(patch.filter1Mode)) &&
            patch.filter2Mode<=FilterMode::notch;
    }
    static bool explicitClassicFilterSlope(const Patch& patch,unsigned which,FilterMode mode) noexcept {
        return (patch.filterSlopeOverrides & (1u<<which)) && mode>=FilterMode::lowpass12 && mode<=FilterMode::highpass24;
    }
    FilterMode filterModel(const Patch& patch,unsigned which) const noexcept {
        const auto mode=which?patch.filter2Mode:patch.filter1Mode;
        return !explicitClassicFilterSlope(patch,which,mode) && useCurrentTI2FilterModel(patch)?ti2ClassicFilterShape(mode):mode;
    }
    bool serial6Filter(const Patch& patch) const noexcept {
        return patch.filterRouting==FilterRouting::serial6 ||
            (!useCurrentTI2FilterModel(patch) && patch.ti2Serial6);
    }
    bool filterCascade(const Patch& patch,unsigned which) const noexcept {
        const auto mode=which?patch.filter2Mode:patch.filter1Mode;
        if(explicitClassicFilterSlope(patch,which,mode))
            return mode==FilterMode::lowpass24 || mode==FilterMode::highpass24;
        return !which && serial6Filter(patch);
    }
    static bool usesRecoveredSplitPan(const Patch& patch) noexcept {
        return independentSplitFilters(patch) && patch.ti2OscillatorMix && patch.ti2PitchControls;
    }
    bool useSplitFilters(const Patch& patch) const noexcept {
        return independentSplitFilters(patch) ||
            (patch.filterRouting==FilterRouting::split &&
             (voiceSaturationMode(patch) || useCurrentTI2FilterModel(patch)));
    }
    bool useRecoveredFilter(const Patch& patch,unsigned which) const noexcept {
        return useRecoveredFilter(patch,which,sampleRate_);
    }
    bool useRecoveredFilter(const Patch& patch,unsigned which,double rate) const noexcept {
        if(!ti2FiltersLoaded_)return false;
        if(useCurrentTI2FilterModel(patch) || recoveredTI2Filter(patch,which))return true;
        if(!voiceSaturationMode(patch,rate))return false;
        return !which || patch.filterRouting==FilterRouting::serial || patch.filterRouting==FilterRouting::serial6 ||
            (patch.filterRouting==FilterRouting::split && hasTI2VoiceFilterProvenance(patch));
    }
    double cutoffMaximum(const Patch& patch,double rate,unsigned which) const noexcept {
        const auto mode=which?patch.filter2Mode:patch.filter1Mode;
        const bool recovered=ti2FiltersLoaded_ && (analogFilterMode(mode) || useRecoveredFilter(patch,which,rate));
        return recovered?std::max(20480.0,rate*.45):rate*.45;
    }
    Patch sanitizeFilterPatch(const Patch& patch,double rate) const {
        auto result=sanitized(patch,rate);
        if(useCurrentTI2FilterModel(patch) || voiceSaturationMode(patch,rate)) {
            // Keep the full raw cutoff carrier for the recovered model through
            // a rate change, regardless of the original patch's routing flags.
            result.cutoffHz=bounded(patch.cutoffHz,20.,cutoffMaximum(patch,rate,0),1000.);
            if(useRecoveredFilter(patch,1,rate))
                result.cutoff2Hz=bounded(patch.cutoff2Hz,20.,cutoffMaximum(patch,rate,1),1200.);
        }
        return result;
    }
    static unsigned voiceSaturationRawDrive(const Patch& patch) noexcept {
        return unsigned(std::llround(bounded(patch.oscillatorSectionGain,0.,127./64,1.)*64));
    }
    static unsigned filterDrive(const Patch& patch,FilterMode mode) noexcept {
        // A36 is one firmware control. The retained separate analog drive
        // remains available for native patches with independently authored values.
        return analogFilterMode(mode) && hasTI2VoiceFilterProvenance(patch) ?
            voiceSaturationRawDrive(patch):patch.analogDriveRaw;
    }
    ti2::HardVoiceSaturationDrive voiceSaturationDrive(unsigned mode,unsigned raw) const noexcept {
        const auto& tables=ti2FilterTables_;
        const auto& post=mode<=3?tables.softerOutputGain[mode-1]:
            mode==4?tables.hardOutputGain:mode==5?tables.digitalOutputGain:tables.shaperOutputGain;
        return ti2::voiceSaturationDrive(tables,post,raw);
    }
    bool modulatedSaturationDriveActive() const noexcept {
        // The existing section-modulation producer is unchanged. This only
        // admits its already-prepared coordinate to the qualified paired consumers.
        return patch_.ti2OscillatorMix && ti2OscillatorsLoaded_ && ti2Oscillators_.hasMix &&
            ti2TablesLoaded_ && patch_.tiModulation.enabled &&
            !effects_.ti2ResearchModels() && !ti2SectionGain_ &&
            sampleRate_==48000. && ti2FiltersLoaded_ && ti2FilterTables_.hasFullVoiceSaturation &&
            useRecoveredFilter(patch_,0) && !analogFilterMode(patch_.filter1Mode) &&
            patch_.filter1Mode!=FilterMode::bypass && patch_.filter2Mode!=FilterMode::bypass &&
            !analogFilterMode(patch_.filter2Mode) && voiceSaturationMode(patch_)>=1 &&
            voiceSaturationMode(patch_)<=14;
    }
    bool modulatedAnalogDriveActive() const noexcept {
        return patch_.ti2OscillatorMix && ti2OscillatorsLoaded_ && ti2Oscillators_.hasMix &&
            ti2TablesLoaded_ && patch_.tiModulation.enabled && !effects_.ti2ResearchModels() && !ti2SectionGain_ &&
            sampleRate_==48000. && ti2FiltersLoaded_ && ti2FilterTables_.hasAnalog &&
            useCurrentTI2FilterModel(patch_) && analogFilterMode(patch_.filter1Mode);
    }
    int32_t voiceFilterIngressGain(const Patch& patch,double rate) const noexcept {
        const auto mode=voiceSaturationMode(patch,rate);
        return mode>0 && mode<=6?voiceSaturationDrive(mode,voiceSaturationRawDrive(patch)).pre:0x7fffff;
    }
    bool useOrdinarySerialBalance(const Patch& patch) const noexcept {
        if(!ti2FiltersLoaded_ || !ti2FilterTables_.hasParallelMix)return false;
        if(useCurrentTI2FilterModel(patch) &&
           (patch.filterRouting==FilterRouting::serial || patch.filterRouting==FilterRouting::serial6))return true;
        return usesTI2OrdinarySerialBalance(patch);
    }
    bool useTI2ParallelBalance(const Patch& patch) const noexcept {
        return ti2FiltersLoaded_ && ti2FilterTables_.hasParallelMix && patch.filterRouting==FilterRouting::parallel &&
            (useCurrentTI2FilterModel(patch) ||
             (!analogFilterMode(patch.filter1Mode) && !analogFilterMode(patch.filter2Mode) &&
              ((patch.ti2ParallelMix && patch.ti2ClassicFilters) || independentTI2ParallelFilter2(patch))));
    }
    bool useSharedUnisonFilter(const Patch& patch) const noexcept {
        return sharedUnisonFilter_ && patch.unison != UnisonCount::one &&
            !needsLinkedLfos() &&
            !useSplitFilters(patch) && !voiceSaturationMode(patch) &&
            (patch.filter1Mode != FilterMode::bypass || patch.filter2Mode != FilterMode::bypass);
    }
    bool useTI2FilterControls(const Patch& patch,unsigned which,double rate) const noexcept {
        const auto mode=which?patch.filter2Mode:patch.filter1Mode;
        return ti2FiltersLoaded_ && ti2FilterTables_.hasParallelMix && patch.tiModulation.enabled &&
            mode!=FilterMode::bypass && (analogFilterMode(mode) || useRecoveredFilter(patch,which,rate));
    }
    void refreshPatchComplexity() noexcept {
        patchComplexity_=estimatePatchComplexity(patch_,useSharedUnisonFilter(patch_));
        adaptiveNoteLimit_=adaptiveNoteLimit(estimatePolyphonyBudget(patch_));
    }
    template<bool PortableClassic24,bool SerialSaturation=false,bool LinkedLfos=false>
    void renderScalar(float* left,float* right,std::size_t frames,Stereo* dry,BankEffectFrame* sharedEffects,
                      bool externalArpClock,bool firstPhaseAdvanced,
                      double insertReferenceLevel,double* postDistortionGains,double externalArpMatrix) {
        if(frames && !dry)effectsProcessed_=true;
        // A releasing voice can still own shared effects or arpeggiator modulation.
        const bool retireQuietAmpRelease = !tiEffectRoutes_ && !tiArpRoutes_;
        const bool splitFilters=!SerialSaturation && useSplitFilters(patch_);
        const bool sharedFilter=!SerialSaturation && useSharedUnisonFilter(patch_);
        const unsigned saturation=voiceSaturationMode(patch_);
        const auto rawDrive=saturation?voiceSaturationRawDrive(patch_):0;
        const auto tableDrive=saturation>0 && saturation<=6 ?
            voiceSaturationDrive(saturation,rawDrive):ti2::HardVoiceSaturationDrive{};
        const auto rectifierDrive=saturation==7 ? ti2::rectifierVoiceSaturationDrive(rawDrive):
            ti2::RectifierVoiceSaturationDrive{};
        const auto driveQ16=int32_t(rawDrive*65536u);
        const auto bitDrive=saturation==8 ?
            ti2::bitReducerVoiceSaturationDrive(ti2FilterTables_.voiceSaturationBitGain,driveQ16):
            ti2::BitReducerVoiceSaturationDrive{};
        const unsigned rateIndex=sampleRate_==44100 ? 2 : 0;
        const auto rateMultiplier=ti2FilterTables_.voiceSaturationRateCompensation[rateIndex];
        const auto cutoffOffset=ti2FilterTables_.voiceSaturationRateCompensation[rateIndex+1];
        ti2::VoiceSaturationFilterCoefficients rectifierFilter{};
        if(saturation==7) {
            // The legacy Serial 6 path uses the 48 kHz clamped-zero cutoff.
            rectifierFilter=ti2FilterTables_.hasFullVoiceSaturation ?
                ti2::voiceSaturationFilterCoefficients(ti2FilterTables_.voiceSaturationFilter,cutoffOffset,true) :
                ti2::VoiceSaturationFilterCoefficients{4188777,4183250};
        }
        const auto rateIncrement=saturation==9 ?
            ti2::rateReducerVoiceSaturationIncrement(ti2FilterTables_.voiceSaturationRate,driveQ16,0,rateMultiplier):0;
        const bool highpass=saturation>=13;
        const auto postFilter=saturation==11 || saturation==13 ?
            ti2::voiceSaturationFilterCoefficients(ti2FilterTables_.voiceSaturationFilter,
                ti2::voiceSaturationCutoff(driveQ16,0,cutoffOffset,highpass),highpass):
            ti2::VoiceSaturationFilterCoefficients{};
        const bool serialSaturationBalance=SerialSaturation && ti2FilterTables_.hasParallelMix &&
            (patch_.filterRouting==FilterRouting::serial || ti2FilterTables_.hasFullVoiceSaturation || saturation==7);
        const double filterWordScale=serialHardWordScale(patch_,saturation);
#if defined(__aarch64__) && defined(__ARM_NEON)
        const bool pairedSharedFilter = sharedFilter && (pairedFilterProcessing_ || neonVoiceBatching_) &&
            ti2FiltersLoaded_ && patch_.ti2ClassicFilters &&
            patch_.filter1Mode!=FilterMode::bypass && patch_.filter2Mode!=FilterMode::bypass &&
            !analogFilterMode(patch_.filter1Mode) && !analogFilterMode(patch_.filter2Mode);
#endif
        // Routing may change between event segments, never within this call.
        const bool nativeSecondPhase=nativeWavePhase(1,patch_.oscillator2);
        const bool acceptsHardSync=!nativeSecondPhase && oscillator2AcceptsHardSync(patch_);
        const bool hardSync=patch_.oscillatorSync && acceptsHardSync;
        const bool wavetableSecondFm = !hyperSaw1ReceivesCommonSync(patch_) && nativeSecondPhase;
        const auto sourceLevels=prepareSourceLevels();
        const bool slaveThird=patch_.oscillator3Routing==Oscillator3Routing::slave;
        const bool independentThird=independentOscillator3(patch_);
        const bool thirdUsesSecondWidth=classicWidthSource(patch_,2)==1;
        // Remember pure components only when a later gain/FM consumer can
        // reuse them. Ordinary Classic rendering needs no memo writes.
        const bool classicGainMemo=patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic;
        const bool classicMemoA=patch_.oscillator1==Waveform::classic&&(classicGainMemo||(nativeSecondPhase&&patch_.ti2WaveFmAmount));
        const bool classicMemoB=patch_.oscillator2==Waveform::classic&&classicGainMemo;
        const bool classicMemoThird=patch_.oscillator3==Waveform::classic&&classicGainMemo;
        const bool serialBalance=useOrdinarySerialBalance(patch_);
        const bool parallelFilters=patch_.filterRouting==FilterRouting::parallel || patch_.filterRouting==FilterRouting::split;
        const bool useParallelMix=useTI2ParallelBalance(patch_);
        const bool originalMix=patch_.ti2OscillatorMix&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasMix;
        const bool recoveredNoiseAux=originalMix&&ti2TablesLoaded_&&patch_.tiModulation.enabled;
        const bool sectionModulation=recoveredNoiseAux &&
            !effects_.ti2ResearchModels() && !ti2SectionGain_;
        const bool recoveredRingMix=originalMix&&ti2FiltersLoaded_&&independentTI2RingMix(patch_);
        const bool silentSplitRing=ti2SplitRingIsSilent(patch_);
        const bool recoveredClassicRingAux = recoveredRingMix && ti2TablesLoaded_ &&
            patch_.ti2ClassicSourceGain && ti2Oscillators_.hasClassic && !patch_.ti2ClassicCoupled &&
            !patch_.ti2HyperSaw[0] && !patch_.ti2HyperSaw[1];
        // The Classic sub setter uses its own taper before the filter
        // routing and saturation selectors.
        const bool recoveredClassicSub=recoveredNoiseAux && patch_.ti2ClassicSourceGain &&
            !patch_.ti2ClassicCoupled && !patch_.ti2HyperSaw[0] && patch_.oscillator1!=Waveform::wavetable;
        const bool nativeHyperSub=patch_.ti2HyperSaw[0] && patch_.oscillator1==Waveform::saw;
        const bool nativeHyperSub2=patch_.ti2HyperSaw[1] && patch_.oscillator2==Waveform::saw;
        const bool separateSub=!(nativeHyperSub || ti2WavetableOscillator(patch_,0) ||
                                  nativeWavePhase(0,patch_.oscillator1));
        const bool balanceClassicSub=nativeHyperSub2 || ti2WavetableOscillator(patch_,1) || nativeSecondPhase;
        const auto subWave=patch_.subWaveform==SubWaveform::square?Waveform::pulse:
            patch_.subWaveform==SubWaveform::triangle?Waveform::triangle:Waveform::sine;
        const double subSourceScale = subWave == Waveform::triangle ? 8.0 / 3.0 : 2.0 / 3.0;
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
        ti2::OscillatorAuxiliaryGainMemo subGainMemo, ringGainMemo, noiseGainMemo;
        const bool internalArp=!externalArpClock && patch_.arpeggiator.mode!=ArpMode::off;
        for (std::size_t i = 0; i < frames; ++i) {
            if(i || !firstPhaseAdvanced)advanceBankFreePhase();
            wavePendingCount_=0;
            if(internalArp)
                arpeggiator_.tick(sampleRate_, tempo_, [this](bool on, int note, int velocity) {
                    if (on) startVoice(note, velocity); else stopVoice(note);
                });
            const double arpMatrix=externalArpClock?externalArpMatrix:arpeggiator_.matrixValue();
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
            const double subMix=separateSub?c[subLevel]:0.;
            const bool independentRing=recoveredRingMix && c[ringLevel]!=0.0;
            // Recovered TI2 oscillator balance keeps the dry mix independent of the ring send.
            const double thirdLevel=independentThird?c[osc3Level]:0.;
            const double inputDenominator=originalMix?1.0:std::max(1.0,c[mainLevel]+subMix+c[noiseLevel]+thirdLevel+
                (recoveredRingMix||silentSplitRing?0.0:c[ringLevel]));
            // One division per frame. Multiplication can differ by a double
            // rounding bit; the private reciprocal trial screens raw audio.
            const double inputReciprocal=1.0/inputDenominator;
            Stereo sum{};
            const VoiceState* newestGlobalVoice = nullptr;
            bool globalTick = false;
            for (auto& voice : voices_) {
                if (!(LinkedLfos?voice.active():voice.envelope.active()) && voice.fade == 0.0) continue;
                if constexpr(LinkedLfos)prepareLinkedVoice(voice);
                Stereo groupSample{};
                const unsigned runtimeCount=LinkedLfos?std::max(1u,voice.linkedCount):1u;
                for(unsigned runtime=0;runtime<runtimeCount;++runtime) {
                LinkedVoiceScope runtimeScope(voice,runtime);
                if constexpr(LinkedLfos)renderLane_=runtime;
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
                            evaluateTIMatrix(voice, amp, filterEnv, modEnv, c, arpMatrix, sectionModulation);
                            if (tiAmpTargets_) prepareTIModulatedEnvelope(voice, true);
                            if (tiFilterEnvTargets_) prepareTIModulatedEnvelope(voice, false);
                        }
                        if (hasSharedModulation() && (!newestGlobalVoice || voice.serial > newestGlobalVoice->serial)) {
                            newestGlobalVoice = runtime?&voice.linked[runtime-1]:static_cast<const VoiceState*>(&voice);
                            globalTick = updateControls;
                        }
                    }
                    if (updateControls) advanceTIPortamento(voice);
                    const auto& laneLfo=(LinkedLfos && runtime)?linkedGlobalValues_[runtime]:lfo;
                    const Modulation mod = modulation(voice, laneLfo, modEnv, amp, filterEnv, c[wheel], c[pressure], arpMatrix, updateControls);
                    if(updateControls) {
                        updateVoice(voice,c,mod,filterEnv,detuneRatios);
                        if(saturation==10 || saturation==12 || saturation==14) {
                            const auto effectiveDrive=modulatedSaturationDriveActive() && voice.saturationDriveReady &&
                                voice.saturationDriveMode==saturation ? voice.saturationDriveQ16 : driveQ16;
                            const auto transpose=patch_.ti2PitchControls?ti2::rawTransposeWord(patch_.ti2TransposeRaw):0;
                            const auto follow=ti2::voiceSaturationFollowPitch(unsigned(voice.note),transpose);
                            if(saturation==10)
                                voice.saturationRate=ti2::rateReducerVoiceSaturationIncrement(
                                    ti2FilterTables_.voiceSaturationRate,effectiveDrive,follow,rateMultiplier);
                            else
                                voice.saturationFilter=ti2::voiceSaturationFilterCoefficients(
                                    ti2FilterTables_.voiceSaturationFilter,
                                    ti2::voiceSaturationCutoff(effectiveDrive,follow,cutoffOffset,highpass),highpass);
                        }
                    }
                    // Initialize every note immediately, then spread subsequent
                    // control passes across the 16-sample interval.
                    voice.tick = (voice.tick + 1 + voice.controlPhase) % 16;
                    voice.controlPhase = 0;
                    const double minWidth=patch_.ti2ClassicPulseWidth?0.0:0.05,maxWidth=patch_.ti2ClassicPulseWidth?1.0:0.95;
                    const double width = std::clamp(c[pulse] + mod.pulseWidth + .5*mod.widthFor(0), minWidth, maxWidth);
                    const double width2 = std::clamp(c[pulse2] + mod.pulseWidth + .5*mod.widthFor(1), minWidth, maxWidth);
                    const double mix = std::clamp(c[oscMix] + mod.oscillatorMix, 0.0, 1.0);
                    const auto subVoice=separateSub?std::clamp(subMix + mod.ti(21)*(64./127.),0.,1.):0.;
                    const auto mainVoice = std::clamp(c[mainLevel] + (sectionModulation?0.:mod.ti(22)), 0., 1.);
                    const double sectionVoice=modulatedSectionLevel(c,mod,sectionModulation);
                    const auto noiseVoice = std::clamp(c[noiseLevel] + mod.ti(23)*(64./127.), 0., 1.);
                    const auto noiseGain=recoveredNoiseAux&&noiseVoice!=0.?
                        noiseGainMemo.gain(ti2Tables_,noiseVoice):noiseVoice;
                    const auto thirdVoice = independentThird ? std::clamp(thirdLevel + mod.ti(97), 0., 1.) : 0.;
                    const auto ringVoice = silentSplitRing ? 0. : std::clamp(c[ringLevel] + mod.ti(90), 0., 1.);
                    const auto balanceVoice = std::clamp(c[balance] + mod.ti(32), 0., 1.);
                    const auto dryReciprocal = originalMix?1.0:
                        subMix == subVoice && c[mainLevel] == mainVoice && c[noiseLevel] == noiseVoice &&
                        thirdLevel == thirdVoice && c[ringLevel] == ringVoice ? inputReciprocal :
                        1. / std::max(1., mainVoice + subVoice + noiseVoice + thirdVoice + (recoveredRingMix||silentSplitRing ? 0. : ringVoice));
                    const auto voiceWeights = !useParallelMix || balanceVoice == c[balance] ? parallelWeights :
                        ti2::parallelMixWeights(ti2FilterTables_, int32_t(std::llround(balanceVoice*127*65536)));
                    std::array<double,2> splitWeights{};
                    if (splitFilters) {
                        splitWeights = ti2FiltersLoaded_ && ti2FilterTables_.hasParallelMix ?
                            ti2::splitMixWeights(ti2FilterTables_, int32_t(std::llround(balanceVoice*127*65536))) :
                            std::array<double,2>{{1.0-balanceVoice,balanceVoice}};
                    }
                    const auto serialTap = balanceVoice == c[balance] ? c[serialFirst] :
                        std::clamp(c[serialFirst] - mod.ti(32), 0., 1.);
                    const auto serialCoordinate=serialBalance?ti2::filterBalanceCoordinate(ti2FilterTables_,
                        int32_t(std::llround(balanceVoice*127.0*65536))):0;
                    const auto fmDepthVoice = std::clamp(c[fmDepth] + 48 * mod.fm, 0., 48.);
                    const bool wavetableFm = wavetableSecondFm && (patch_.ti2WaveFmAmount || mod.fm != 0.);
                    const auto filterGain = std::clamp(1. + mod.filterGain, 0., 2.);
                    const auto wave1 = modulatedWaveform(patch_.oscillator1,0,mod);
                    const auto wave2 = modulatedWaveform(patch_.oscillator2,1,mod);
                    const auto wave3 = thirdVoice>0.0 ? modulatedWaveform(patch_.oscillator3,2,mod) : patch_.oscillator3;
                    const auto classicSubGain = recoveredClassicSub && subVoice != 0. && subWave != Waveform::sine ?
                        subSourceScale * subGainMemo.gain(ti2Tables_, subVoice) : subVoice;
                    const bool recoveredRingAux = recoveredClassicRingAux &&
                        wave1 != Waveform::wavetable && wave2 != Waveform::wavetable;
                    const auto ringGain = recoveredRingAux && ringVoice != 0. ?
                        3. * ringGainMemo.gain(ti2Tables_, ringVoice) : ringVoice;
                    const auto ringSubGain = recoveredRingAux && ringVoice != 0. && subVoice != 0. && subWave != Waveform::sine ?
                        subSourceScale * subGainMemo.gain(ti2Tables_, subVoice) : classicSubGain;
                    // The gain mapping follows this voice's modulation, but
                    // does not depend on any lane's pitch or sample phase.
                    std::array<ClassicShapeFrame,3> classicShape;
                    std::array<const ClassicShapeFrame*,3> preparedShape{{nullptr,nullptr,nullptr}};
                    if constexpr(!PortableClassic24)if(count>1) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,wave3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || thirdVoice>0)) {
                                classicShape[source]=prepareClassicShape(source,c,mod);
                                preparedShape[source]=&classicShape[source];
                            }
                    }
                    std::array<ClassicGain,3> classicGain;
                    std::array<const ClassicGain*,3> preparedGain{{nullptr,nullptr,nullptr}};
                    if(count>1 && patch_.ti2ClassicSourceGain && ti2OscillatorsLoaded_ && ti2Oscillators_.hasClassic) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,wave3}};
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
                    // With an advanced OSC2, the Classic sub follows OSC1
                    // in the balance. A HyperSaw receiver has its own sub.
                    const auto subGain=balanceClassicSub?classicSubGain*weights[0]:classicSubGain;
                    const auto slaveShape=slaveThird?prepareSlaveShape(c,mod):ClassicShapeFrame{};
                    const auto firstLane=std::size_t(&voice-voices_.data())*voice.lanes.size();
                    auto* hyperSawCoefficients=hyperSawCoefficients_.empty()?nullptr:hyperSawCoefficients_.data()+firstLane;
                    const auto saturationBalance=serialSaturationBalance?ti2::filterBalanceCoordinate(ti2FilterTables_,
                        int32_t(std::llround(balanceVoice*127.0*65536))):0;
                    const bool dynamicDrive=modulatedSaturationDriveActive() && voice.saturationDriveReady &&
                        voice.saturationDriveMode==saturation;
                    const auto effectiveTableDrive=dynamicDrive && saturation<=6 ? voice.saturationDrive:tableDrive;
                    const auto saturate=[&](Lane& lane,int32_t word) {
                        switch(saturation) {
                        case 1:case 2:case 3:
                            return ti2::voiceSaturationLookup(ti2FilterTables_.softerCurve[saturation-1],word,effectiveTableDrive.post);
                        case 4:return ti2::hardVoiceSaturation(ti2FilterTables_,word,effectiveTableDrive.post);
                        case 5:return ti2::digitalVoiceSaturation(word,effectiveTableDrive);
                        case 6:return ti2::shaperVoiceSaturation(ti2FilterTables_,word,effectiveTableDrive.post);
                        case 7:return ti2::rectifierVoiceSaturation(lane.saturation,
                            dynamicDrive?voice.saturationRectifierDrive:rectifierDrive,rectifierFilter,word);
                        case 8:return ti2::bitReducerVoiceSaturation(word,dynamicDrive?voice.saturationBitDrive:bitDrive);
                        case 9:case 10:
                            return ti2::rateReducerVoiceSaturation(lane.saturation,
                                saturation==9&&!dynamicDrive?rateIncrement:voice.saturationRate,word);
                        case 11:case 12:
                            return ti2::voiceSaturationFilter<false>(lane.saturation,
                                saturation==11&&!dynamicDrive?postFilter:voice.saturationFilter,word);
                        case 13:case 14:
                            return ti2::voiceSaturationFilter<true>(lane.saturation,
                                saturation==13&&!dynamicDrive?postFilter:voice.saturationFilter,word);
                        default:return word;
                        }
                    };
                    const auto filterLane = [&](Lane& lane, double input) {
                        double first,second;
                        if constexpr(SerialSaturation) {
                            consumeTI2WordSource(voice,lane,0,false);
                            const auto word=Filter::inputWord(input*filterWordScale);
                            const auto shaped=saturate(lane,lane.filter1.processWord(word,patch_.filter1Mode));
                            first=shaped/1048576.0/filterWordScale;
                            const auto word2=serialSaturationBalance?
                                ti2::serialFilter2Input(word,shaped,saturationBalance):shaped;
                            second=lane.filter2.processWord(word2,patch_.filter2Mode)/1048576.0/filterWordScale;
                            if(serialSaturationBalance)return ti2::serialFilterOutput(first,second,saturationBalance);
                        } else if constexpr(PortableClassic24) {
                            consumeTI2WordSource(voice,lane,0,false);
                            first=lane.filter1.processGenericLowpass24(input);
                            second=lane.filter2.processGenericLowpass24(parallelFilters?input:first);
                        } else if(saturation) {
                            consumeTI2WordSource(voice,lane,0,false);
                            const auto word=Filter::inputWord(input);
                            first=saturate(lane,lane.filter1.processWord(word,patch_.filter1Mode))/1048576.0;
                            second=lane.filter2.process(input,patch_.filter2Mode);
                        } else if(lane.filter1.wordKernel(patch_.filter1Mode)&&lane.filter2.wordKernel(patch_.filter2Mode)) {
                            const auto word=Filter::inputWord(input);
                            const auto firstWord=lane.filter1.processWord(word,patch_.filter1Mode);
                            consumeTI2WordSource(voice,lane,firstWord,
                                serialBalance && serialCoordinate==-8388608 &&
                                lane.filter1.recoveredWordKernel(patch_.filter1Mode));
                            first=firstWord/1048576.0;
                            const auto secondInput=serialBalance?ti2::serialFilter2Input(word,firstWord,serialCoordinate):
                                (parallelFilters?word:firstWord);
                            second=lane.filter2.processWord(secondInput,patch_.filter2Mode)/1048576.0;
                        } else {
                            consumeTI2WordSource(voice,lane,0,false);
                            first=lane.filter1.process(input,patch_.filter1Mode);
                            second=lane.filter2.process(parallelFilters?input:first,patch_.filter2Mode);
                        }
                        double filtered = 0.0;
                        if(serialBalance)filtered=ti2::serialFilterOutput(first,second,serialCoordinate);
                        else if (parallelFilters) {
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
                    for (std::size_t index = LinkedLfos?runtime:0; index < (LinkedLfos?runtime+1:count); ++index) {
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
                            a = (preparedShape[0]?oscillatorClassicSamplePrepared(lane.osc1,lane.grain[0],lane.dt1,width,classicAPtr,lane.source1CycleFraction,*preparedShape[0]):oscillatorSample<PortableClassic24>(lane.osc1, lane.hyper[0], hyperCache, lane.wavePhase[0], lane.wavePWM[0], lane.grain[0], lane.waveControls[0], lane.waveSelections[0], lane.decodedWave[0], wave1, lane.dt1, width, 0, c, &mod,0,lane.preparedPitch[0],lane.source1CycleFraction,classicAPtr,voice.hyperSyncControl[0]));
                        const auto noiseSample=oscillatorNoise(lane,voice);
                        double carrierStep = lane.dt2;
                        if (mod.classicFm != 0. && patch_.fmMode == FmMode::off)
                            carrierStep *= 1. + 4 * mod.classicFm * classicFmValue(masterPhase,a,noiseSample);
                        if (!nativeSecondPhase&&patch_.fmMode == FmMode::linear) carrierStep *= 1.0 + fmDepthVoice * a;
                        else if (!nativeSecondPhase&&patch_.fmMode == FmMode::exponential) carrierStep *= std::exp2(fmDepthVoice * a / 12.0);
                        const auto wavetableFmInput = wavetableFm ? (originalClassic ? classicVoice->lastOutput :
                            nativeFMSource(masterPhase,lane.dt1,width,a,c,&mod,classicAPtr)) : 0;
                        const double carrierPhase = lane.osc2.phase();
                        double b = (preparedShape[1]?oscillatorClassicSamplePrepared(lane.osc2,lane.grain[1],carrierStep,width2,classicBPtr,false,*preparedShape[1]):oscillatorSample<PortableClassic24>(lane.osc2, lane.hyper[1], hyperCache, lane.wavePhase[1], lane.wavePWM[1], lane.grain[1], lane.waveControls[1], lane.waveSelections[1], lane.decodedWave[1], wave2, carrierStep, width2, 1, c, &mod, wavetableFmInput,carrierStep==lane.dt2?lane.preparedPitch[1]:ti2::unpreparedOscillatorPitch,false,classicBPtr,voice.hyperSyncControl[1])) + (acceptsHardSync?lane.syncCorrection:0.);
                        lane.syncCorrection = 0.0;
                        if (hardSync && lane.osc1.phase() < masterPhase) {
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
                        const double third = thirdVoice > 0.0 ? (preparedShape[2]?oscillatorClassicSamplePrepared(lane.osc3,lane.grain[2],lane.dt3,thirdWidth,classicThirdPtr,false,*preparedShape[2]):oscillatorSample<PortableClassic24>(lane.osc3, lane.hyper[2], hyperCache, lane.wavePhase[2], lane.wavePWM[2], lane.grain[2], lane.waveControls[2], lane.waveSelections[2], lane.decodedWave[2], wave3, lane.dt3, thirdWidth, 2, c, &mod,0,lane.preparedPitch[2],false,classicThirdPtr)) : 0.0;
                        const auto audibleA=wave1!=patch_.oscillator1 || sourceLevels[0]==SourceLevelKind::classicMorph?
                            (preparedShape[0]?oscillatorClassicLevelPrepared(a,masterPhase,lane.dt1,width,classicAPtr,preparedGain[0],*preparedShape[0]):oscillatorLevel(0,wave1,a,masterPhase,lane.dt1,width,c,&mod,classicAPtr,preparedGain[0])):scalarSourceLevel(sourceLevels[0],a);
                        const auto audibleB=wave2!=patch_.oscillator2 || sourceLevels[1]==SourceLevelKind::classicMorph?
                            (preparedShape[1]?oscillatorClassicLevelPrepared(b,carrierPhase,carrierStep,width2,classicBPtr,preparedGain[1],*preparedShape[1]):oscillatorLevel(1,wave2,b,carrierPhase,carrierStep,width2,c,&mod,classicBPtr,preparedGain[1])):scalarSourceLevel(sourceLevels[1],b);
                        const auto audibleThird=thirdVoice>0.0?(wave3!=patch_.oscillator3 || sourceLevels[2]==SourceLevelKind::classicMorph?
                            (preparedShape[2]?oscillatorClassicLevelPrepared(third,thirdPhase,lane.dt3,thirdWidth,classicThirdPtr,preparedGain[2],*preparedShape[2]):oscillatorLevel(2,wave3,third,thirdPhase,lane.dt3,thirdWidth,c,&mod,classicThirdPtr,preparedGain[2])):scalarSourceLevel(sourceLevels[2],third)):0.0;
                        const auto slave=slaveThird?oscillatorSlaveSample(lane,carrierStep,width2,weights[1],slaveShape,originalMix):0.;
                        if (splitFilters) {
                            consumeTI2WordSource(voice,lane,0,false);
                            // Split keeps the OSC1/Sub and OSC2/OSC3/Noise buses
                            // separate through filter processing and stereo pan.
                            const double section = ti2SectionGain_ ? c[sourceSectionLevel] : sectionVoice;
                            const double gain = originalMix ? filterGain :
                                filterGain / std::max(1.0,mainVoice+subVoice+thirdVoice+noiseVoice);
                            const double input1 = section * (mainVoice*weights[0]*audibleA + subGain*sub);
                            const double oscillator2Bus=section * mainVoice*weights[1]*audibleB;
                            const double input2 = (slaveThird ? oscillator2Bus+section*mainVoice*weights[1]*slave : oscillator2Bus) +
                                sectionVoice*thirdVoice*audibleThird + noiseGain*noiseSample;
                            const double firstSample=saturation?
                                saturate(lane,lane.filter1.processWord(Filter::inputWord(gain*input1),patch_.filter1Mode))/1048576.0:
                                lane.filter1.process(gain*input1,patch_.filter1Mode);
                            const double first=splitWeights[0]*firstSample;
                            const double second = splitWeights[1] * lane.filter2.process(gain*input2,patch_.filter2Mode);
                            sample.left += first*lane.panLeft + second*lane.splitPan2.left;
                            sample.right += first*lane.panRight + second*lane.splitPan2.right;
                            continue;
                        }
                        const auto oscillatorInput=originalMix?weights[0]*audibleA+weights[1]*audibleB:audibleA+mix*(audibleB-audibleA);
                        const auto oscillatorBus=slaveThird ? oscillatorInput+weights[1]*slave : oscillatorInput;
                        double mixed;
                        if (independentRing || (recoveredRingMix && ringVoice != 0.)) {
                            // On TI2 the ring product enters after oscillator section gain.
                            const double dry = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorBus+subGain*sub)+
                                    sectionVoice*thirdVoice*audibleThird:
                                sectionVoice*(mainVoice*oscillatorBus+subGain*sub+thirdVoice*audibleThird);
                            // The Classic sub belongs to oscillator 1's ring input,
                            // before the independent dry section gain.
                            const double ringSource = subVoice != 0. && subWave != Waveform::sine ?
                                audibleA + ringSubGain * sub : audibleA;
                            const double ring = recoveredRingAux && ringVoice != 0. ?
                                ringGain * ringSource * audibleB : ringVoice * a * b;
                            mixed=dry+ring+noiseGain*noiseSample;
                        } else {
                            mixed = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorBus+subGain*sub)+
                                    sectionVoice*thirdVoice*audibleThird+sectionVoice*ringVoice*a*b+noiseGain*noiseSample:
                                sectionVoice*(mainVoice*oscillatorBus+subGain*sub+thirdVoice*audibleThird+ringVoice*a*b)+noiseGain*noiseSample;
                        }
                        const double input=mixed*dryReciprocal*filterGain;
                        if (sharedFilter) {
                            consumeTI2WordSource(voice,lane,0,false);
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
                                serialBalance?ti2::serialFilter2Input(x0,firstWords[0],serialCoordinate):(parallelFilters?x0:firstWords[0]),
                                serialBalance?ti2::serialFilter2Input(x1,firstWords[1],serialCoordinate):(parallelFilters?x1:firstWords[1]));
                            const auto finish=[&](unsigned channel) {
                                const double first=firstWords[channel]/1048576.0;
                                const double second=secondWords[channel]/1048576.0;
                                if(serialBalance)return ti2::serialFilterOutput(first,second,serialCoordinate);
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
                    const double velocityGain=amplitudeVelocityGain(voice);
                    const double scale = amp * velocityGain * punchGain(voice,mod) * std::clamp(1.0 + mod.amplitude, 0.0, 2.0) / (sharedFilter ? 1 : unisonDivisor);
                    sample.left *= scale; sample.right *= scale;
                }
                sample.left += voice.tail.left * voice.fade; sample.right += voice.tail.right * voice.fade;
                voice.fade *= tailDecay_; if (voice.fade < 1e-9) voice.fade = 0.0;
                voice.last = sample;
                sum.left += sample.left; sum.right += sample.right;
                if constexpr(LinkedLfos) {groupSample.left+=sample.left;groupSample.right+=sample.right;}
                }
                if constexpr(LinkedLfos)voice.last=groupSample;
            }
            if constexpr(LinkedLfos)renderLane_=maxUnisonVoicesPerNote;
            // A cold shared wave identity returns the dimension-zero lookup for one
            // observed vector. Reads from multiple oscillators/voices share it.
            for(unsigned j=0;j<wavePendingCount_;++j) {
                const auto id=wavePending_[j];waveReadThisFrame_[id]=false;
                if(waveWarmupFrames_[id]<64)++waveWarmupFrames_[id];
            }
            const double inputLevel=usesTILfo2PatchVolume() ? virusPatchVolume(123) :
                insertReferenceLevel ? insertReferenceLevel : c[gain];
            const Stereo ingress{sum.left*inputLevel*c[channelGain],sum.right*inputLevel*c[channelGain]};
            publishGlobalModulation(newestGlobalVoice,globalTick,sharedEffects?&sharedEffects[i]:nullptr);
            const double postGain=insertReferenceLevel ? c[gain]/insertReferenceLevel : 1.0;
            if(dry) {
                dry[i]=ingress;
                if(postDistortionGains)postDistortionGains[i]=postGain;
            } else writeOutput(processEffects(ingress,postGain),left[i],right[i]);
        }
    }
    template<bool AcrossNotes>
    void renderPaired(float* left,float* right,std::size_t frames,Stereo* dry,BankEffectFrame* sharedEffects,
                      bool externalArpClock,bool firstPhaseAdvanced,
                      double insertReferenceLevel,double* postDistortionGains,double externalArpMatrix) {
        if(frames && !dry)effectsProcessed_=true;
        // Routing may change between event segments, never within this call.
        const bool retireQuietAmpRelease = !tiEffectRoutes_ && !tiArpRoutes_;
        const bool nativeSecondPhase=nativeWavePhase(1,patch_.oscillator2);
        const bool acceptsHardSync=!nativeSecondPhase && oscillator2AcceptsHardSync(patch_);
        const bool hardSync=patch_.oscillatorSync && acceptsHardSync;
        const bool wavetableSecondFm = !hyperSaw1ReceivesCommonSync(patch_) && nativeSecondPhase;
        const auto sourceLevels=prepareSourceLevels();
        const bool slaveThird=patch_.oscillator3Routing==Oscillator3Routing::slave;
        const bool independentThird=independentOscillator3(patch_);
        const bool thirdUsesSecondWidth=classicWidthSource(patch_,2)==1;
        // Remember pure components only when a later gain/FM consumer can
        // reuse them. Ordinary Classic rendering needs no memo writes.
        const bool classicGainMemo=patch_.ti2ClassicSourceGain&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic;
        const bool classicMemoA=patch_.oscillator1==Waveform::classic&&(classicGainMemo||(nativeSecondPhase&&patch_.ti2WaveFmAmount));
        const bool classicMemoB=patch_.oscillator2==Waveform::classic&&classicGainMemo;
        const bool classicMemoThird=patch_.oscillator3==Waveform::classic&&classicGainMemo;
        const bool serialBalance=useOrdinarySerialBalance(patch_);
        const bool parallelFilters=patch_.filterRouting==FilterRouting::parallel || patch_.filterRouting==FilterRouting::split;
        const bool useParallelMix=useTI2ParallelBalance(patch_);
        const bool originalMix=patch_.ti2OscillatorMix&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasMix;
        const bool recoveredNoiseAux=originalMix&&ti2TablesLoaded_&&patch_.tiModulation.enabled;
        const bool sectionModulation=recoveredNoiseAux &&
            !effects_.ti2ResearchModels() && !ti2SectionGain_;
        const bool recoveredRingMix=originalMix&&ti2FiltersLoaded_&&independentTI2RingMix(patch_);
        const bool silentSplitRing=ti2SplitRingIsSilent(patch_);
        const bool recoveredClassicRingAux = recoveredRingMix && ti2TablesLoaded_ &&
            patch_.ti2ClassicSourceGain && ti2Oscillators_.hasClassic && !patch_.ti2ClassicCoupled &&
            !patch_.ti2HyperSaw[0] && !patch_.ti2HyperSaw[1];
        // The Classic sub setter uses its own taper before the filter
        // routing and saturation selectors.
        const bool recoveredClassicSub=recoveredNoiseAux && patch_.ti2ClassicSourceGain &&
            !patch_.ti2ClassicCoupled && !patch_.ti2HyperSaw[0] && patch_.oscillator1!=Waveform::wavetable;
        const bool nativeHyperSub=patch_.ti2HyperSaw[0] && patch_.oscillator1==Waveform::saw;
        const bool nativeHyperSub2=patch_.ti2HyperSaw[1] && patch_.oscillator2==Waveform::saw;
        const bool separateSub=!(nativeHyperSub || ti2WavetableOscillator(patch_,0) ||
                                  nativeWavePhase(0,patch_.oscillator1));
        const bool balanceClassicSub=nativeHyperSub2 || ti2WavetableOscillator(patch_,1) || nativeSecondPhase;
        const auto subWave=patch_.subWaveform==SubWaveform::square?Waveform::pulse:
            patch_.subWaveform==SubWaveform::triangle?Waveform::triangle:Waveform::sine;
        const double subSourceScale = subWave == Waveform::triangle ? 8.0 / 3.0 : 2.0 / 3.0;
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
        ti2::OscillatorAuxiliaryGainMemo subGainMemo, ringGainMemo, noiseGainMemo;
        const bool internalArp=!externalArpClock && patch_.arpeggiator.mode!=ArpMode::off;
        for (std::size_t i = 0; i < frames; ++i) {
            if(i || !firstPhaseAdvanced)advanceBankFreePhase();
            wavePendingCount_=0;
            if(internalArp)
                arpeggiator_.tick(sampleRate_, tempo_, [this](bool on, int note, int velocity) {
                    if (on) startVoice(note, velocity); else stopVoice(note);
                });
            const double arpMatrix=externalArpClock?externalArpMatrix:arpeggiator_.matrixValue();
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
            const double subMix=separateSub?c[subLevel]:0.;
            const bool independentRing=recoveredRingMix && c[ringLevel]!=0.0;
            // Recovered TI2 oscillator balance keeps the dry mix independent of the ring send.
            const double thirdLevel=independentThird?c[osc3Level]:0.;
            const double inputDenominator=originalMix?1.0:std::max(1.0,c[mainLevel]+subMix+c[noiseLevel]+thirdLevel+
                (recoveredRingMix||silentSplitRing?0.0:c[ringLevel]));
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
                int32_t serialCoordinate=0;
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
                consumeTI2WordSource(*note.voice,note.voice->lanes[0],firstWord,
                    serialBalance && note.serialCoordinate==-8388608 &&
                    note.voice->lanes[0].filter1.recoveredWordKernel(patch_.filter1Mode));
                const double first = firstWord / 1048576.0;
                const double second = secondWord / 1048576.0;
                double filtered;
                if(serialBalance)filtered=ti2::serialFilterOutput(first,second,note.serialCoordinate);
                else if (parallelFilters) {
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
                const auto secondInput=serialBalance?ti2::serialFilter2Input(pending.input,first,pending.serialCoordinate):
                    (parallelFilters?pending.input:first);
                const auto second = lane.filter2.processWord(secondInput, patch_.filter2Mode);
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
                            evaluateTIMatrix(voice, amp, filterEnv, modEnv, c, arpMatrix, sectionModulation);
                            if (tiAmpTargets_) prepareTIModulatedEnvelope(voice, true);
                            if (tiFilterEnvTargets_) prepareTIModulatedEnvelope(voice, false);
                        }
                        if (hasSharedModulation() && (!newestGlobalVoice || voice.serial > newestGlobalVoice->serial)) {
                            newestGlobalVoice = &voice;
                            globalTick = updateControls;
                        }
                    }
                    if (updateControls) advanceTIPortamento(voice);
                    const Modulation mod = modulation(voice, lfo, modEnv, amp, filterEnv, c[wheel], c[pressure], arpMatrix, updateControls);
                    if (updateControls) updateVoice(voice, c, mod, filterEnv,detuneRatios);
                    // Initialize every note immediately, then spread subsequent
                    // control passes across the 16-sample interval.
                    voice.tick = (voice.tick + 1 + voice.controlPhase) % 16;
                    voice.controlPhase = 0;
                    const double minWidth=patch_.ti2ClassicPulseWidth?0.0:0.05,maxWidth=patch_.ti2ClassicPulseWidth?1.0:0.95;
                    const double width = std::clamp(c[pulse] + mod.pulseWidth + .5*mod.widthFor(0), minWidth, maxWidth);
                    const double width2 = std::clamp(c[pulse2] + mod.pulseWidth + .5*mod.widthFor(1), minWidth, maxWidth);
                    const double mix = std::clamp(c[oscMix] + mod.oscillatorMix, 0.0, 1.0);
                    const auto subVoice=separateSub?std::clamp(subMix + mod.ti(21)*(64./127.),0.,1.):0.;
                    const auto mainVoice = std::clamp(c[mainLevel] + (sectionModulation?0.:mod.ti(22)), 0., 1.);
                    const double sectionVoice=modulatedSectionLevel(c,mod,sectionModulation);
                    const auto noiseVoice = std::clamp(c[noiseLevel] + mod.ti(23)*(64./127.), 0., 1.);
                    const auto noiseGain=recoveredNoiseAux&&noiseVoice!=0.?
                        noiseGainMemo.gain(ti2Tables_,noiseVoice):noiseVoice;
                    const auto thirdVoice = independentThird ? std::clamp(thirdLevel + mod.ti(97), 0., 1.) : 0.;
                    const auto ringVoice = silentSplitRing ? 0. : std::clamp(c[ringLevel] + mod.ti(90), 0., 1.);
                    const auto balanceVoice = std::clamp(c[balance] + mod.ti(32), 0., 1.);
                    const auto dryReciprocal = originalMix?1.0:
                        subMix == subVoice && c[mainLevel] == mainVoice && c[noiseLevel] == noiseVoice &&
                        thirdLevel == thirdVoice && c[ringLevel] == ringVoice ? inputReciprocal :
                        1. / std::max(1., mainVoice + subVoice + noiseVoice + thirdVoice + (recoveredRingMix||silentSplitRing ? 0. : ringVoice));
                    const auto voiceWeights = !useParallelMix || balanceVoice == c[balance] ? parallelWeights :
                        ti2::parallelMixWeights(ti2FilterTables_, int32_t(std::llround(balanceVoice*127*65536)));
                    const auto serialTap = balanceVoice == c[balance] ? c[serialFirst] :
                        std::clamp(c[serialFirst] - mod.ti(32), 0., 1.);
                    const auto serialCoordinate=serialBalance?ti2::filterBalanceCoordinate(ti2FilterTables_,
                        int32_t(std::llround(balanceVoice*127.0*65536))):0;
                    const auto fmDepthVoice = std::clamp(c[fmDepth] + 48 * mod.fm, 0., 48.);
                    const bool wavetableFm = wavetableSecondFm && (patch_.ti2WaveFmAmount || mod.fm != 0.);
                    const auto filterGain = std::clamp(1. + mod.filterGain, 0., 2.);
                    const auto wave1 = modulatedWaveform(patch_.oscillator1,0,mod);
                    const auto wave2 = modulatedWaveform(patch_.oscillator2,1,mod);
                    const auto wave3 = thirdVoice>0.0 ? modulatedWaveform(patch_.oscillator3,2,mod) : patch_.oscillator3;
                    const auto classicSubGain = recoveredClassicSub && subVoice != 0. && subWave != Waveform::sine ?
                        subSourceScale * subGainMemo.gain(ti2Tables_, subVoice) : subVoice;
                    const bool recoveredRingAux = recoveredClassicRingAux &&
                        wave1 != Waveform::wavetable && wave2 != Waveform::wavetable;
                    const auto ringGain = recoveredRingAux && ringVoice != 0. ?
                        3. * ringGainMemo.gain(ti2Tables_, ringVoice) : ringVoice;
                    const auto ringSubGain = recoveredRingAux && ringVoice != 0. && subVoice != 0. && subWave != Waveform::sine ?
                        subSourceScale * subGainMemo.gain(ti2Tables_, subVoice) : classicSubGain;
                    // The gain mapping follows this voice's modulation, but
                    // does not depend on any lane's pitch or sample phase.
                    std::array<ClassicShapeFrame,3> classicShape;
                    std::array<const ClassicShapeFrame*,3> preparedShape{{nullptr,nullptr,nullptr}};
                    if(count>1) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,wave3}};
                        for(std::size_t source=0;source<kinds.size();++source)
                            if(kinds[source]==Waveform::classic && (source<2 || thirdVoice>0)) {
                                classicShape[source]=prepareClassicShape(source,c,mod);
                                preparedShape[source]=&classicShape[source];
                            }
                    }
                    std::array<ClassicGain,3> classicGain;
                    std::array<const ClassicGain*,3> preparedGain{{nullptr,nullptr,nullptr}};
                    if(count>1 && patch_.ti2ClassicSourceGain && ti2OscillatorsLoaded_ && ti2Oscillators_.hasClassic) {
                        const std::array<Waveform,3> kinds{{wave1,wave2,wave3}};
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
                    // With an advanced OSC2, the Classic sub follows OSC1
                    // in the balance. A HyperSaw receiver has its own sub.
                    const auto subGain=balanceClassicSub?classicSubGain*weights[0]:classicSubGain;
                    const auto slaveShape=slaveThird?prepareSlaveShape(c,mod):ClassicShapeFrame{};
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
                            a = (preparedShape[0]?oscillatorClassicSamplePrepared(lane.osc1,lane.grain[0],lane.dt1,width,classicAPtr,lane.source1CycleFraction,*preparedShape[0]):oscillatorSample(lane.osc1, lane.hyper[0], hyperCache, lane.wavePhase[0], lane.wavePWM[0], lane.grain[0], lane.waveControls[0], lane.waveSelections[0], lane.decodedWave[0], wave1, lane.dt1, width, 0, c, &mod,0,lane.preparedPitch[0],lane.source1CycleFraction,classicAPtr,voice.hyperSyncControl[0]));
                        const auto noiseSample=oscillatorNoise(lane,voice);
                        double carrierStep = lane.dt2;
                        if (mod.classicFm != 0. && patch_.fmMode == FmMode::off)
                            carrierStep *= 1. + 4 * mod.classicFm * classicFmValue(masterPhase,a,noiseSample);
                        if (!nativeSecondPhase&&patch_.fmMode == FmMode::linear) carrierStep *= 1.0 + fmDepthVoice * a;
                        else if (!nativeSecondPhase&&patch_.fmMode == FmMode::exponential) carrierStep *= std::exp2(fmDepthVoice * a / 12.0);
                        const auto wavetableFmInput = wavetableFm ? (originalClassic ? classicVoice->lastOutput :
                            nativeFMSource(masterPhase,lane.dt1,width,a,c,&mod,classicAPtr)) : 0;
                        const double carrierPhase = lane.osc2.phase();
                        double b = (preparedShape[1]?oscillatorClassicSamplePrepared(lane.osc2,lane.grain[1],carrierStep,width2,classicBPtr,false,*preparedShape[1]):oscillatorSample(lane.osc2, lane.hyper[1], hyperCache, lane.wavePhase[1], lane.wavePWM[1], lane.grain[1], lane.waveControls[1], lane.waveSelections[1], lane.decodedWave[1], wave2, carrierStep, width2, 1, c, &mod, wavetableFmInput,carrierStep==lane.dt2?lane.preparedPitch[1]:ti2::unpreparedOscillatorPitch,false,classicBPtr,voice.hyperSyncControl[1])) + (acceptsHardSync?lane.syncCorrection:0.);
                        lane.syncCorrection = 0.0;
                        if (hardSync && lane.osc1.phase() < masterPhase) {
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
                        const double third = thirdVoice > 0.0 ? (preparedShape[2]?oscillatorClassicSamplePrepared(lane.osc3,lane.grain[2],lane.dt3,thirdWidth,classicThirdPtr,false,*preparedShape[2]):oscillatorSample(lane.osc3, lane.hyper[2], hyperCache, lane.wavePhase[2], lane.wavePWM[2], lane.grain[2], lane.waveControls[2], lane.waveSelections[2], lane.decodedWave[2], wave3, lane.dt3, thirdWidth, 2, c, &mod,0,lane.preparedPitch[2],false,classicThirdPtr)) : 0.0;
                        const auto audibleA=wave1!=patch_.oscillator1 || sourceLevels[0]==SourceLevelKind::classicMorph?
                            (preparedShape[0]?oscillatorClassicLevelPrepared(a,masterPhase,lane.dt1,width,classicAPtr,preparedGain[0],*preparedShape[0]):oscillatorLevel(0,wave1,a,masterPhase,lane.dt1,width,c,&mod,classicAPtr,preparedGain[0])):scalarSourceLevel(sourceLevels[0],a);
                        const auto audibleB=wave2!=patch_.oscillator2 || sourceLevels[1]==SourceLevelKind::classicMorph?
                            (preparedShape[1]?oscillatorClassicLevelPrepared(b,carrierPhase,carrierStep,width2,classicBPtr,preparedGain[1],*preparedShape[1]):oscillatorLevel(1,wave2,b,carrierPhase,carrierStep,width2,c,&mod,classicBPtr,preparedGain[1])):scalarSourceLevel(sourceLevels[1],b);
                        const auto audibleThird=thirdVoice>0.0?(wave3!=patch_.oscillator3 || sourceLevels[2]==SourceLevelKind::classicMorph?
                            (preparedShape[2]?oscillatorClassicLevelPrepared(third,thirdPhase,lane.dt3,thirdWidth,classicThirdPtr,preparedGain[2],*preparedShape[2]):oscillatorLevel(2,wave3,third,thirdPhase,lane.dt3,thirdWidth,c,&mod,classicThirdPtr,preparedGain[2])):scalarSourceLevel(sourceLevels[2],third)):0.0;
                        const auto oscillatorInput=originalMix?weights[0]*audibleA+weights[1]*audibleB:audibleA+mix*(audibleB-audibleA);
                        const auto slave=slaveThird?oscillatorSlaveSample(lane,carrierStep,width2,weights[1],slaveShape,originalMix):0.;
                        const auto oscillatorBus=slaveThird ? oscillatorInput+weights[1]*slave : oscillatorInput;
                        double mixed;
                        if (independentRing || (recoveredRingMix && ringVoice != 0.)) {
                            // On TI2 the ring product enters after oscillator section gain.
                            const double dry = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorBus+subGain*sub)+
                                    sectionVoice*thirdVoice*audibleThird:
                                sectionVoice*(mainVoice*oscillatorBus+subGain*sub+thirdVoice*audibleThird);
                            // Match the scalar Classic sub/ring topology.
                            const double ringSource = subVoice != 0. && subWave != Waveform::sine ?
                                audibleA + ringSubGain * sub : audibleA;
                            const double ring = recoveredRingAux && ringVoice != 0. ?
                                ringGain * ringSource * audibleB : ringVoice * a * b;
                            mixed=dry+ring+noiseGain*noiseSample;
                        } else {
                            mixed = ti2SectionGain_?
                                c[sourceSectionLevel]*(mainVoice*oscillatorBus+subGain*sub)+
                                    sectionVoice*thirdVoice*audibleThird+sectionVoice*ringVoice*a*b+noiseGain*noiseSample:
                                sectionVoice*(mainVoice*oscillatorBus+subGain*sub+thirdVoice*audibleThird+ringVoice*a*b)+noiseGain*noiseSample;
                        }
                        const double input=mixed*dryReciprocal*filterGain;
                        if(recovered){filterInputs[index]=input;continue;}
                        double first,second;
                        if(lane.filter1.wordKernel(patch_.filter1Mode)&&lane.filter2.wordKernel(patch_.filter2Mode)) {
                            const auto word=Filter::inputWord(input);
                            const auto firstWord=lane.filter1.processWord(word,patch_.filter1Mode);
                            consumeTI2WordSource(voice,lane,firstWord,
                                serialBalance && serialCoordinate==-8388608 &&
                                lane.filter1.recoveredWordKernel(patch_.filter1Mode));
                            first=firstWord/1048576.0;
                            const auto secondInput=serialBalance?ti2::serialFilter2Input(word,firstWord,serialCoordinate):
                                (parallelFilters?word:firstWord);
                            second=lane.filter2.processWord(secondInput,patch_.filter2Mode)/1048576.0;
                        } else {
                            consumeTI2WordSource(voice,lane,0,false);
                            first=lane.filter1.process(input,patch_.filter1Mode);
                            second=lane.filter2.process(parallelFilters?input:first,patch_.filter2Mode);
                        }
                        double filtered = 0.0;
                        if(serialBalance)filtered=ti2::serialFilterOutput(first,second,serialCoordinate);
                        else if (parallelFilters) {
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
                                serialBalance?ti2::serialFilter2Input(x0,f[0],serialCoordinate):(parallelFilters?x0:f[0]),
                                serialBalance?ti2::serialFilter2Input(x1,f[1],serialCoordinate):(parallelFilters?x1:f[1]));
                            consumeTI2WordSource(voice,a,f[0],serialBalance && serialCoordinate==-8388608);
                            consumeTI2WordSource(voice,b,f[1],serialBalance && serialCoordinate==-8388608);
                            for(unsigned j=0;j<2;++j){first[j]=f[j]/1048576.0;second[j]=g[j]/1048576.0;}
                        } else {
                            const auto f=a.filter1.processWord(x0,patch_.filter1Mode);
                            consumeTI2WordSource(voice,a,f,serialBalance && serialCoordinate==-8388608);
                            first[0]=f/1048576.0;
                            second[0]=a.filter2.processWord(serialBalance?ti2::serialFilter2Input(x0,f,serialCoordinate):
                                (parallelFilters?x0:f),patch_.filter2Mode)/1048576.0;
                        }
                        for(unsigned j=0;j<(pair?2u:1u);++j) {
                            double filtered;
                            if(serialBalance)filtered=ti2::serialFilterOutput(first[j],second[j],serialCoordinate);
                            else if(parallelFilters) {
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
                    const double velocityGain=amplitudeVelocityGain(voice);
                    const double scale = amp * velocityGain * punchGain(voice,mod) * std::clamp(1.0 + mod.amplitude, 0.0, 2.0) / (patch_.ti2UnisonMix?1:count);
                    if constexpr (AcrossNotes) {
                        if (recovered) {
                            const FilterVoice note{&voice, Filter::inputWord(filterInputs[0]),
                                scale, balanceVoice, serialTap, voiceWeights, serialCoordinate};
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
                                        currentLane.filter2,
                                        serialBalance?ti2::serialFilter2Input(pending.input,first[0],pending.serialCoordinate):(parallelFilters?pending.input:first[0]),
                                        serialBalance?ti2::serialFilter2Input(note.input,first[1],note.serialCoordinate):(parallelFilters?note.input:first[1]));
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
            const double inputLevel=usesTILfo2PatchVolume() ? virusPatchVolume(123) :
                insertReferenceLevel ? insertReferenceLevel : c[gain];
            const Stereo ingress{sum.left*inputLevel*c[channelGain],sum.right*inputLevel*c[channelGain]};
            publishGlobalModulation(newestGlobalVoice,globalTick,sharedEffects?&sharedEffects[i]:nullptr);
            const double postGain=insertReferenceLevel ? c[gain]/insertReferenceLevel : 1.0;
            if(dry) {
                dry[i]=ingress;
                if(postDistortionGains)postDistortionGains[i]=postGain;
            } else writeOutput(processEffects(ingress,postGain),left[i],right[i]);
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
        gain, envAmount, keyTrack, velocityCutoff, balance, pan, lfoRate1, lfoRate2, osc3Level, osc1Transpose, osc2Transpose, osc3Transpose, osc3Detune, ringLevel, mainLevel, fmDepth, unisonDetune, unisonSpread, tablePosition1, tablePosition2, tablePosition3, classicShape1, classicShape2, classicShape3, sectionLevel, filterEnv1,filterEnv2,filterKey1,filterKey2,filterVelEnv1,filterVelEnv2,filterVelQ1,filterVelQ2, sourceSectionLevel, serialFirst, classicPosition1,classicPosition2,classicPosition3,classicFollow1,classicFollow2, bend, wheel, pressure, channelGain, bendWheel, sectionRaw, staticFineBlend, controlCount };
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
    struct NativeWaveSelection {
        std::uint8_t identity=100;
        bool residentAtNoteOn=false;
        bool residentStartup=false;
    };
    struct Lane {
        Oscillator osc1, osc2, osc3, sub;
        int32_t allocationPhase=0,initialPhaseWord=0;
        std::array<int32_t,3> preparedPitch{{ti2::unpreparedOscillatorPitch,ti2::unpreparedOscillatorPitch,ti2::unpreparedOscillatorPitch}};
        bool rawPitchReady=false;
        bool source1CycleFraction=false;
        std::array<ti2::HyperSawVoice,3> hyper;
        std::array<ti2::WavetablePhase,3> wavePhase;
        std::array<ti2::WavetablePWM,3> wavePWM;
        std::array<ti2::GrainVoice,3> grain;
        std::array<ti2::WaveControls,3> waveControls;
        std::array<NativeWaveSelection,3> waveSelections;
        std::array<DecodedWaveLookup,3> decodedWave{};
        Filter filter1, filter2;
        ti2::VoiceSaturationState saturation;
        Noise noise;
        double dt1 = 0.0, dt2 = 0.0, dt3 = 0.0, dtSub = 0.0, noiseLow = 0.;
        double panLeft = 1.0, panRight = 1.0, syncCorrection = 0.0;
        Stereo splitPan2{};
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
        int32_t saturationRate=0;
        ti2::HardVoiceSaturationDrive saturationDrive{};
        ti2::BitReducerVoiceSaturationDrive saturationBitDrive{};
        ti2::RectifierVoiceSaturationDrive saturationRectifierDrive{};
        int32_t saturationDriveQ16=0;
        std::uint8_t saturationDriveMode=0;
        bool saturationDriveReady=false;
        std::array<int32_t,2> hyperSyncControl{{-1,-1}};
        ti2::VoiceSaturationFilterCoefficients saturationFilter;
        std::uint64_t serial = 0, bankOrder = 0;
        double releaseVelocity = 0, tiRandom = 0;
        std::array<Lfo, 3> tiLfo{};
        std::array<double, 3> lfoOutput{{0., 0., 0.}};
        std::array<double, 3> lfoAge{};
        std::array<bool, 3> lfoComplete{};
        std::array<double,3> appliedUnisonLfoPhase{};
        std::array<double, 128> tiOffsets{};
        std::optional<std::int32_t> tiArpPhaserFrequencyDeltaQ16{};
        std::array<double,2> tiCutoffDestinations{};
        double tiArpResonance1=0.;
        std::array<double, 18> tiDepthOffsets{};
        double tiSyncPhase = 0., tiFilterGain = 0., tiGlide = 0., tiNoiseMix = 0., tiNoisePole = 0.;
        EnvelopeSettings tiAmp{}, tiFilterEnv{};
        EnvelopeRates tiAmpRates{}, tiFilterEnvRates{};
        bool tiAmpPrepared = false, tiFilterEnvPrepared = false;
        bool initialPhasePending=false,initialPhaseRouted=false;
        unsigned punchFrames = 0;
    };
    struct Voice : VoiceState {
        std::array<Lane, maxUnisonVoicesPerNote> lanes{};
        std::array<VoiceState,maxUnisonVoicesPerNote-1> linked{};
        unsigned linkedCount=0;
        std::array<int32_t,maxUnisonVoicesPerNote> linkedFreeAllocation{};
        bool linkedFreeAllocationReady=false;
        bool active() const noexcept {
            if(envelope.active())return true;
            for(unsigned i=1;i<linkedCount;++i)if(linked[i-1].envelope.active())return true;
            return false;
        }
        double peakEnvelope() const noexcept {
            double value=envelope.level();
            for(unsigned i=1;i<linkedCount;++i)value=std::max(value,linked[i-1].envelope.level());
            return value;
        }
        bool releasing() const noexcept {
            bool sounding=envelope.active();
            if(sounding && !envelope.releasing())return false;
            for(unsigned i=1;i<linkedCount;++i)if(linked[i-1].envelope.active()) {
                sounding=true;if(!linked[i-1].envelope.releasing())return false;
            }
            return sounding;
        }
    };
    void consumeTI2WordSource(Voice& voice,Lane& lane,std::int32_t originalFilterWord,
                             bool firstFilterSerialEndpoint) noexcept {
        if(!ti2WordBus_)return;
        const auto id=std::size_t(&voice-voices_.data())*maxUnisonVoicesPerNote+
            std::size_t(&lane-voice.lanes.data());
        ti2WordBus_->append(id,voice.serial,originalFilterWord,firstFilterSerialEndpoint);
    }
    // TI linked voices have distinct control/envelope histories. Reuse the
    // existing voice kernels with a fixed-storage state scope; oscillator,
    // filter and noise histories stay in their physical lane throughout.
    struct LinkedVoiceScope {
        Voice& voice;unsigned lane;
        LinkedVoiceScope(Voice& value,unsigned index):voice(value),lane(index) {
            if(lane)std::swap(static_cast<VoiceState&>(voice),voice.linked[lane-1]);
        }
        ~LinkedVoiceScope() {
            if(lane)std::swap(static_cast<VoiceState&>(voice),voice.linked[lane-1]);
        }
        LinkedVoiceScope(const LinkedVoiceScope&)=delete;
        LinkedVoiceScope& operator=(const LinkedVoiceScope&)=delete;
    };
    template<class Function> void eachLinkedVoice(Voice& voice,Function&& function) {
        function(voice);
        for(unsigned lane=1;lane<voice.linkedCount;++lane) {
            LinkedVoiceScope scope(voice,lane);function(voice);
        }
    }
    static void mirrorLinkedGate(Voice& voice) noexcept {
        for(unsigned lane=1;lane<voice.linkedCount;++lane) {
            voice.linked[lane-1].held=voice.held;
            voice.linked[lane-1].releaseVelocity=voice.releaseVelocity;
        }
    }
    bool needsLinkedLfos() const noexcept {
        if(patch_.unison==UnisonCount::one)return false;
        for(const auto& voice:voices_)if(voice.linkedCount>1 && voice.active())return true;
        return (patch_.tiModulation.unisonLfoPhase!=64 || tiUnisonPhaseRouted_) &&
            (std::any_of(tiLfoNeeded_.begin(),tiLfoNeeded_.end(),[](bool value){return value;}) ||
             std::any_of(lfoOutputNeeded_.begin(),lfoOutputNeeded_.end(),[](bool value){return value;}));
    }
    void prepareLinkedVoice(Voice& voice) {
        if(!voice.active())return;
        const unsigned count=unsigned(patch_.unison);
        const VoiceState* model=&voice;
        if(!voice.envelope.active())for(unsigned lane=1;lane<voice.linkedCount;++lane)
            if(voice.linked[lane-1].envelope.active()){model=&voice.linked[lane-1];break;}
        for(unsigned lane=std::max(1u,voice.linkedCount);lane<count;++lane) {
            voice.linked[lane-1]=*model;
            voice.linked[lane-1].tail={};voice.linked[lane-1].fade=0;
        }
        voice.linkedCount=count;
    }
    static void shiftLinkedLfo(Lfo& lfo,double offset) {
        const double next=lfo.phase()+offset;lfo.resetPhase(next-std::floor(next));
    }
    void publishGlobalModulation(const VoiceState* newest,bool tick,BankEffectFrame* shared) {
        if(shared) {
            shared->active=newest!=nullptr;
            shared->order=newest?newest->bankOrder:0;
            shared->update=newest && tick;
            if(shared->update) {
                const auto& offsets=newest->tiOffsets;
                if(tiEffectRoutes_) {Effects::copyTIMatrixValues(offsets,shared->values);
                    shared->arpPhaserFrequencyDeltaQ16=newest->tiArpPhaserFrequencyDeltaQ16;}
                if(tiArpRoutes_)shared->arpeggiator={offsets[114],offsets[115],offsets[116]};
                if(usesTILfo2PatchVolume()) shared->lfo2PatchVolumeSource=newest->lfoOutput[1];
            }
            return;
        }
        if(!newest || !tick)return;
        const auto& offsets=newest->tiOffsets;
        if(tiEffectRoutes_)effects_.setTIMatrixModulation(offsets,newest->tiArpPhaserFrequencyDeltaQ16);
        if(tiArpRoutes_)arpeggiator_.setTIMatrixModulation(offsets[114],offsets[115],offsets[116]);
        if(usesTILfo2PatchVolume()) updateTILfo2PatchVolume(newest->lfoOutput[1]);
    }
    bool usesTILfo2PatchVolume() const noexcept {
        return tiLfo2PatchVolumeDepth_!=0 && tiLfo2PatchVolumeReference_>0;
    }
    void updateTILfo2PatchVolume(double source) {
        ti2::MatrixTarget target(std::int32_t(patch_.ti2PatchVolumeRaw)*65536);
        const auto word=std::int32_t(std::clamp(source*8388608.,-8388608.,8388607.));
        const auto coordinate=target.replaceSource(0,word,tiLfo2PatchVolumeDepth_);
        const auto coefficient=ti2::channelVolumeWordAtControl(ti2Tables_,coordinate);
        if (!coefficient) return;
        const auto next=double(*coefficient)/tiLfo2PatchVolumeReference_;
        if (next==tiLfo2PatchVolumeTarget_) return;
        // Exploratory float bridge. The original postmix has a signed-word
        // 64-frame ramp; these endpoints use the recovered coefficient law.
        tiLfo2PatchVolumeTarget_=next;
        tiLfo2PatchVolumeGainStep_=(next-tiLfo2PatchVolumeGain_)/64.;
        tiLfo2PatchVolumeRampRemaining_=64;
    }
    unsigned lfo2PatchVolumeRoute() const {
        const auto none=unsigned(patch_.tiModulation.slots.size()*3);
        if (!patch_.ti2PatchVolumeControls || !patch_.tiModulation.enabled) return none;
        auto route=none;
        for(unsigned row=0;row<patch_.tiModulation.slots.size();++row) {
            const auto& slot=patch_.tiModulation.slots[row];
            if (!slot.source) continue;
            for(unsigned leg=0;leg<slot.destinations.size();++leg) {
                if (slot.destinations[leg]!=1) continue;
                if (slot.source!=22 || route!=none) return none;
                route=row*3+leg;
            }
        }
        if (route==none) return none;
        for (const auto& slot:patch_.tiModulation.slots)
            if (slot.source) for (const auto destination:slot.destinations)
                if (tiMatrixDepthLeg(destination)==int(route)) return none;
        for (unsigned i=0;i<2;++i) {
            const auto destination=patch_.tiModulation.lfos[i].destination;
            if (destination==1 || tiMatrixDepthLeg(destination)==int(route)) return none;
        }
        return route;
    }
    static BankVoicePriority bankVoicePriority(const Voice& voice) noexcept {
        return {voice.releasing(),voice.peakEnvelope(),voice.bankOrder};
    }
    std::size_t voiceStealIndex(bool banked=false) const noexcept {
        const auto none=voices_.size();
        auto selected=none;
        for(std::size_t i=0;i<none;++i) {
            const auto& voice=voices_[i];
            if(!voice.active())continue;
            if(selected==none) {selected=i;continue;}
            const auto& incumbent=voices_[selected];
            if(banked) {
                if(bankVoicePriority(voice).precedes(bankVoicePriority(incumbent)))selected=i;
            } else if(voice.releasing()) {
                if(!incumbent.releasing() || voice.peakEnvelope()<incumbent.peakEnvelope())selected=i;
            } else if(!incumbent.releasing() && voice.serial<incumbent.serial)selected=i;
        }
        return selected;
    }
    static void setVoiceStealTail(Voice& voice, Stereo tail) noexcept {
        voice.tail = tail;
        voice.fade = std::max(std::abs(tail.left), std::abs(tail.right)) > 1e-12 ? 1.0 : 0.0;
    }
    void recordVoiceSteal(const Voice& voice) noexcept {
        const auto kind=voice.releasing()?VoiceSteal::releaseTail:VoiceSteal::heldOrSustained;
        voiceStealPending_=std::max(voiceStealPending_,kind);
    }
    void trimSynthesisVoiceBudget() noexcept {
        const auto noteLimit = hardSynthesisNoteLimit(unisonVoicesPerNote());
        for (auto active = activePolyphonicNotes(); active > noteLimit; --active) {
            auto& voice = voices_[voiceStealIndex()];
            // The held sample fades through the existing mix without running
            // any lanes. Keep physical key history for subsequent note-offs.
            setVoiceStealTail(voice, voice.last);
            recordVoiceSteal(voice);
            voice.envelope = {};voice.linkedCount=0;
            voice.held = false;
        }
    }
    struct Modulation { double glide = 0.0, pitch = 0.0, cutoff1 = 0.0, cutoff2 = 0.0, pulseWidth = 0.0,
        oscillatorMix = 0.0, amplitude = 0.0, pan = 0.0;
        std::array<double, 3> wavetable{}, classic{};
        int32_t initialPhaseWord=0;
        const std::array<double, 128>* tiOffsets = nullptr;
        double ti(unsigned index) const { return tiOffsets ? (*tiOffsets)[index] : 0.; }
        double syncPhase = 0., filterGain = 0., fm = 0., classicFm = 0., velocityPulseWidth = 0.;
        double widthFor(unsigned source) const { return ti(source ? 12 : 7) + velocityPulseWidth; }
        double pitchFor(unsigned source, double env) const {
            return source == 0 ? 12 * ti(9) : source == 1 ?
                12 * (ti(14) + env * ti(17)) + ti(15) : 12 * ti(98) + ti(99);
        }
    };
    double modulatedSectionLevel(const std::array<double,controlCount>& c,
                                 const Modulation& mod,bool enabled) const {
        const double offset=mod.ti(22);
        if(!enabled || offset==0.)return c[sectionLevel];
        // Destination 22 adds to the raw A36 word before the section curve.
        const auto rawQ16=int32_t(std::clamp(
            std::floor(c[sectionRaw]*65536. + offset*8388608.),0.,8388607.));
        return ti2::oscillatorSectionGainAtControl(ti2Tables_,rawQ16);
    }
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
    static bool oscillatorResourcesReady(const Patch& patch,const ti2::OscillatorTables* resource) {
        if(!supportsTI2HyperSawResources(patch,resource) || !supportsTI2ClassicAtlas(patch,resource) ||
           !supportsTI2OscillatorOutputResources(patch,resource))return false;
        if(!resource)return true;
        const auto& tables=*resource;
        if(patch.ti2ClassicCoupled&&(patch.classicKeyFollowOverride[0]||patch.classicKeyFollowOverride[1]||!tables.hasClassicPitch||std::any_of(patch.classicWaveBlends.begin(),patch.classicWaveBlends.end(),[](double v){return v!=0;})))return false;
        if(patch.ti2UnisonMix&&!patch.ti2PitchControls)return false;
        if(tables.hasRawPitch&&patch.ti2PitchControls&&(!ti2::rawPitchProfileSupports(tables,0)||!ti2::rawPitchProfileSupports(tables,127)))return false;
        return true;
    }
    const ti2::OscillatorTables* ti2WaveOscillators() const noexcept {
        return ti2OscillatorsLoaded_?&ti2Oscillators_:nullptr;
    }
    static bool waveResourcesReady(const Patch& patch,const WavetableLibrary* library,
                                   const ClassicWaveLibrary* classic,const ti2::WaveLibrary* original,
                                   const ti2::OscillatorTables* oscillators,unsigned sourceMask) {
        if(ti2::waveResourceStatus(patch,oscillators,original,sourceMask)!=ti2::WaveResourceStatus::ready)
            return false;
        const std::array<Waveform, 3> waves{{patch.oscillator1, patch.oscillator2, patch.oscillator3}};
        const auto sourceCount=independentOscillator3(patch)?waves.size():waves.size()-1;
        const bool originalClassic=oscillators && oscillators->hasClassic;
        for (std::size_t i = 0; i < sourceCount; ++i) {
            if (waves[i]==Waveform::wavetable && !(original && original->has(patch.wavetableIds[i])) &&
                (!library || !library->tables[patch.wavetableIds[i]].ready())) return false;
            if(waves[i]==Waveform::classic && !originalClassic && patch.classicWaveBlends[i]>0 && patch.classicWaveIds[i]>=1 && patch.classicWaveIds[i]<63 &&
               (!classic || !classic->tables[patch.classicWaveIds[i]+1].ready()))return false;
            if (waves[i] == Waveform::classic && !originalClassic && patch.classicWaveIds[i] >= 2 &&
                (!classic || !classic->tables[patch.classicWaveIds[i]].ready())) return false;
        }
        return true;
    }
    static ClassicShapeFrame classicShapeAt(double shape,double wave) {
        ClassicShapeFrame frame;
        frame.shape=std::clamp(shape,0.0,1.0);
        frame.raw=frame.shape*127;
        frame.kind=frame.raw==0?ClassicShapeFrame::Kind::spectral:
            std::abs(frame.raw-64)<1e-5?ClassicShapeFrame::Kind::saw:
            frame.raw==127?ClassicShapeFrame::Kind::pulse:
            frame.raw<=64?ClassicShapeFrame::Kind::lower:ClassicShapeFrame::Kind::upper;
        frame.mix=frame.raw<=64?frame.raw/64:(frame.raw-64)/63;
        const double position=std::clamp(wave,0.0,63.0);
        frame.spectralFirst=unsigned(position);frame.spectralBlend=position-frame.spectralFirst;
        return frame;
    }
    ClassicShapeFrame prepareClassicShape(std::size_t index,const std::array<double,controlCount>& controls,const Modulation& mod) const {
        const auto offset=index<2?63*mod.ti(index?13:8):0.;
        return classicShapeAt(controls[classicShape1+index]+mod.classic[index],controls[classicPosition1+index]+offset);
    }
    ClassicShapeFrame prepareSlaveShape(const std::array<double,controlCount>& c,const Modulation& mod) const {
        if(patch_.oscillator2==Waveform::wavetable) {
            const auto wave=patch_.wavetableIds[1];
            return classicShapeAt(c[tablePosition2]+mod.wavetable[1],wave<64?wave:0);
        }
        const auto wave=patch_.oscillator2;
        if(wave==Waveform::saw && patch_.ti2HyperSaw[1])
            return classicShapeAt(patch_.hyperDensity[1]/127.+mod.classic[1],c[classicPosition2]+63.*mod.ti(13));
        if(!patch_.ti2PitchControls && wave!=Waveform::classic) {
            const auto shape=wave==Waveform::saw?64./127.:wave==Waveform::pulse?1.:0.;
            const auto spectral=wave==Waveform::triangle?1.:c[classicPosition2];
            return classicShapeAt(shape+mod.classic[1],spectral+63.*mod.ti(13));
        }
        return prepareClassicShape(1,c,mod);
    }
    double oscillatorSlaveSample(Lane& lane,double increment,double width,double balance,
                                 const ClassicShapeFrame& shape,bool originalMix) {
        // Original Slave uses a separate Classic recurrence at OSC2's balance.
        if(balance==0.) {
            // P4F92B exits at zero ingress, leaving the expanded OSC3
            // history at its last audible visit. Apply the same rule
            // when the imported patch uses the recovered balance law.
            if(originalMix && patch_.ti2OriginalParameters.present)return 0.;
            if(ti2OscillatorsLoaded_ && ti2Oscillators_.hasClassic)lane.osc3.advance24(increment);
            else lane.osc3.advance(increment);
            return 0.;
        }
        const auto phase=lane.osc3.phase();
        ClassicComponents components;
        const auto sample=oscillatorClassicSamplePrepared(lane.osc3,lane.grain[2],increment,width,&components,false,shape);
        return oscillatorClassicLevelPrepared(sample,phase,increment,width,&components,nullptr,shape);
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
    int32_t waveWidthWord(std::size_t source, const Modulation* mod) const {
        constexpr int32_t wordPerWidthStep = 66052;
        const auto base = patch_.ti2WavePWMWidth[source];
        // TI Wave PWM keeps fractional control steps. Its fixed velocity
        // route uses MIDI velocity / 64; the stored velocity is / 127.
        const auto depth = source < 2 && mod ?
            mod->ti(source ? 12 : 7) + mod->velocityPulseWidth*(127./64.) : 0.;
        if (depth == 0.) return int32_t(base)*wordPerWidthStep;
        return int32_t(std::llround(std::clamp(base + 64*depth, 0.0, 127.0)*wordPerWidthStep));
    }
    unsigned waveFmAmount(std::size_t source, const Modulation* mod) const {
        if (source != 1) return 0;
        if (!mod || mod->fm == 0.) return patch_.ti2WaveFmAmount;
        return unsigned(std::clamp(std::lround(patch_.ti2WaveFmAmount + 64*mod->fm), 0L, 127L));
    }
    Waveform modulatedWaveform(Waveform wave, unsigned index, const Modulation& mod) const {
        if ((index==2 && patch_.oscillator3Routing!=Oscillator3Routing::classic) ||
            wave == Waveform::wavetable || wave == Waveform::classic ||
            wave == Waveform::triangle || patch_.ti2HyperSaw[index]) return wave;
        if (mod.classic[index] != 0. || (index<2 && wave == Waveform::sine && mod.ti(index ? 13 : 8) != 0.))
            return Waveform::classic;
        return wave;
    }
    bool usesDecodedWave(std::size_t index) const noexcept {
        const auto identity=patch_.wavetableIds[index];
        return ti2WavesLoaded_ && ti2Waves_.has(identity) &&
            (ti2OscillatorsLoaded_ || !wavetables_ || !wavetables_->tables[identity].ready());
    }
    double oscillatorAt(Waveform wave, double phase, double increment, double width, std::size_t index,
                        const std::array<double, controlCount>& controls, const Modulation* mod = nullptr,
                        DecodedWaveLookup* lookup=nullptr,ClassicComponents* classic=nullptr) const {
        if(wave==Waveform::wavetable && usesDecodedWave(index)) {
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
            return ti2::waveSampleBounded(table,signedPhase,c)/8388608.0;
        }
        if (wave == Waveform::wavetable) {
            return wavetables_->tables[patch_.wavetableIds[index]].sample(phase,increment,
                controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),
                index < 2 && mod && mod->ti(index ? 19 : 2) != 0. ? waveSharpness(index,mod) < 64 :
                    patch_.wavetableInterpolation[index],wavetableBackend_);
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
    void applySourcePhaseRouting(unsigned mask) noexcept {
        sourcePhaseRoutingMask_=mask&7u;
        nativeWavePhaseMask_=0;
        for(unsigned source=0;source<3;++source)
            if(ti2WavetableOscillator(patch_,source,sourcePhaseRoutingMask_))nativeWavePhaseMask_|=1u<<source;
    }
    bool nativeWavePhase(std::size_t index,Waveform wave) const {
        return wave==Waveform::wavetable && (nativeWavePhaseMask_&(1u<<index));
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
        if (mod.classicFm != 0. || tiOsc2FilterPitchSemitones_ != 0.) return reject();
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
    int32_t originalWaveSample(unsigned identity,int32_t phase,const ti2::WaveControls& control,
                               bool residentStartup=false) {
        const bool cold=waveWarmupFrames_[identity]<64;
        if(cold&&!waveReadThisFrame_[identity]) {
            waveReadThisFrame_[identity]=true;wavePending_[wavePendingCount_++]=identity;
        }
        if(cold && patch_.ti2WaveBootstrap) {
            const bool resident=identity==0 && ti2ResidentWave_.value_or(residentStartup);
            if(!resident)return 0;
        }
        return ti2::waveSampleBounded(ti2Waves_.waves[identity],phase,control);
    }
    double grainSample(Oscillator& oscillator,ti2::WavetablePhase& phaseState,ti2::GrainVoice& grain,
                       double increment,std::size_t index,const std::array<double,controlCount>& controls,
                       const Modulation* mod,int32_t fmInput,int32_t preparedPitch,bool residentStartup) {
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
            ti2::wavetableInitialPhaseWord(mod?mod->initialPhaseWord:int32_t(patch_.ti2OscInitPhase)*65536,index),oscillatorRandom_);
        if(boundary&&grain.controls.complex) {
            const auto detune=ti2::wavePWMDetuneControl(ti2Oscillators_,patch_.ti2GrainDetune[index]);
            for(unsigned j=0;j<2;++j)grain.shift[j].begin(grain.drift[j].advance(ti2Oscillators_,j?-detune:detune,grain.controls.increment[j],oscillatorRandom_));
        }
        auto firstPhase=grain.scale[0].sample(phase);
        if(grain.controls.complex)firstPhase=grain.shift[0].sample(firstPhase);
        const auto first=originalWaveSample(identity,firstPhase,grain.lookup[0],residentStartup);
        int32_t second=0x1f03; // Literal fill descriptor at P:$5AF00, not its dereference.
        if(grain.controls.complex) {
            const auto half=grain.half.sample(phase,grain.controls.baseIncrement,0x7fffff,amount);
            const auto secondPhase=grain.shift[1].sample(grain.scale[1].sample(half));
            second=originalWaveSample(identity,secondPhase,grain.lookup[1],residentStartup);
        }
        oscillator.reset(double(uint32_t(phase)&0xffffffu)/16777216.0);
        return ti2::grainMix(ti2Oscillators_,phase,first,second)/8388608.0;
    }
    using HyperSawLaneCoefficients = std::array<ti2::HyperSawVoice::Coefficients,3>;
    template<bool PortableClassic24=false>
    double oscillatorSample(Oscillator& oscillator, ti2::HyperSawVoice& hyper, HyperSawLaneCoefficients* hyperCache, ti2::WavetablePhase& phaseState, ti2::WavetablePWM& pwm, ti2::GrainVoice& grain, ti2::WaveControls& waveControl, NativeWaveSelection& selection, DecodedWaveLookup& decodedWave, Waveform wave, double increment, double width, std::size_t index,
                            const std::array<double, controlCount>& controls, const Modulation* mod = nullptr,int32_t fmInput=0,int32_t preparedPitch=ti2::unpreparedOscillatorPitch,bool fractionalClassic=false,ClassicComponents* classic=nullptr,int32_t hyperSyncControl=-1) {
        if(nativeWavePhase(index,wave)&&patch_.ti2GrainMode[index])
            return grainSample(oscillator,phaseState,grain,increment,index,controls,mod,fmInput,preparedPitch,selection.residentStartup);
        grain.active=false;
        if(nativeWavePhase(index,wave)) {
            const auto& table=ti2Waves_.waves[patch_.wavetableIds[index]];
            auto incrementWord=phaseState.blockIncrement;
            if(phaseState.cursor==phaseState.blockFrames) {
                auto pitch=preparedPitch==ti2::unpreparedOscillatorPitch?ti2::oscillatorWorkingPitch(increment):preparedPitch;
                if(patch_.ti2WavePWM[index])pitch=ti2::wavePWMPitch(pitch,ti2::wavePWMDetuneControl(ti2Oscillators_,patch_.ti2WavePWMDetune[index]));
                incrementWord=ti2::oscillatorPitch(ti2Oscillators_,pitch,ti2Oscillators_.rateOffset);
            }
            if(phaseState.cursor==phaseState.blockFrames||selection.identity!=patch_.wavetableIds[index]) {
                selection.identity=patch_.wavetableIds[index];
                const double position=std::clamp(controls[tablePosition1+index]+(mod?mod->wavetable[index]:0.0),0.0,1.0);
                waveControl=ti2::waveControls(table,incrementWord,int32_t(std::llround(position*8388604.0)),
                    ti2::waveIndexSharpness(ti2Waves_,waveSharpness(index,mod)));
            }
            const bool pwmBoundary=phaseState.cursor==phaseState.blockFrames||!pwm.active;
            const auto amount=ti2::wavetableFMAmount(waveFmAmount(index,mod));
            if(phaseState.needsInitialization) {
                // Confirm the note's original topology at its first wave read,
                // then preserve that startup decision across live edits.
                const bool qualifiedSource=index==1 || (index==0 && sampleRate_==48000 &&
                    !patch_.oscillatorSync && patch_.fmMode==FmMode::off && !tiClassicFm_ &&
                    !usesTI2WaveFm(patch_) && patch_.tiModulation.portamento==0 && !tiPortamento_);
                // A previously admitted plain source keeps its resident identity
                // even if a later held edit selects a two-tap mode.
                selection.residentStartup=qualifiedSource && selection.residentAtNoteOn && selection.identity==0 && !patch_.ti2WavePWM[index] &&
                    patch_.ti2OriginalParameters.present && patch_.unison==UnisonCount::one &&
                    patch_.ti2OscInitPhase!=0 && !tiInitialPhaseRouted_ && !hyperSaw1ReceivesCommonSync(patch_) &&
                    preparedPitch!=ti2::unpreparedOscillatorPitch && patch_.ti2FineRaw==0 && controls[detune]==0. && amount==0;
            }
            const auto phase=phaseState.sample(fmInput,incrementWord,amount,patch_.ti2WaveFmMode+1,
                ti2::wavetableInitialPhaseWord(mod?mod->initialPhaseWord:int32_t(patch_.ti2OscInitPhase)*65536,index),oscillatorRandom_);
            if(patch_.ti2WavePWM[index]) {
                if(pwmBoundary) {
                    const auto detune=ti2::wavePWMDetuneControl(ti2Oscillators_,patch_.ti2WavePWMDetune[index]);
                    const auto drift=pwm.drift.advance(ti2Oscillators_,detune,incrementWord,oscillatorRandom_);
                    pwm.shift.begin(ti2::wavePWMWidth(waveWidthWord(index,mod),drift));pwm.active=true;
                }
            } else pwm.active=false;
            oscillator.reset(double(uint32_t(phase)&0xffffffu)/16777216.0);
            const auto first=originalWaveSample(patch_.wavetableIds[index],phase,waveControl,selection.residentStartup);
            return (patch_.ti2WavePWM[index]?ti2::wavePWMMix(first,originalWaveSample(patch_.wavetableIds[index],
                pwm.shift.sample(phase),waveControl,selection.residentStartup)):first)/8388608.0;
        }
        if(patch_.ti2HyperSaw[index] && wave==Waveform::saw) {
            oscillator.advance(increment);
            const auto density = index < 2 ? rawModulated(patch_.hyperDensity[index],mod,index ? 11 : 6) :
                patch_.hyperDensity[index];
            const auto subLevelRaw=index<2?
                unsigned(std::clamp(std::llround(controls[subLevel]*127+(mod?64.*mod->ti(21):0.)),0LL,127LL)):0;
            auto* coefficients=hyperCache?&(*hyperCache)[index]:nullptr;
            if(hyperSyncControl>=0)
                return hyper.processWithSyncControl(ti2Oscillators_,increment,density,patch_.hyperSpread[index],
                    subLevelRaw,hyperSyncControl,oscillatorRandom_,preparedPitch,coefficients);
            return hyper.process(ti2Oscillators_,increment,density,patch_.hyperSpread[index],subLevelRaw,
                patch_.hyperSync[index],oscillatorRandom_,preparedPitch,coefficients);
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
        const bool decoded = wave==Waveform::wavetable && usesDecodedWave(index);
        if(decoded) {
            oscillator.advance24(increment);
            return oscillatorAt(wave,oscillator.phase(),increment,width,index,controls,mod,&decodedWave);
        }
        const double sample = oscillatorAt(wave, oscillator.phase(), increment, width, index, controls, mod,nullptr,classic);
        if(wave==Waveform::classic&&ti2OscillatorsLoaded_&&ti2Oscillators_.hasClassic&&!fractionalClassic)oscillator.advance24(increment);
        else oscillator.advance(increment);
        return sample;
    }
    void release(Voice& owner) {
        const auto held=owner.held;const auto velocity=owner.releaseVelocity;
        eachLinkedVoice(owner,[&](Voice& voice) {
        voice.held=held;voice.releaseVelocity=velocity;
        voice.envelope.stop(voice.tiAmpPrepared ? voice.tiAmp.release : patch_.amplitude.release, sampleRate_);
        voice.filterEnvelope.stop(voice.tiFilterEnvPrepared ? voice.tiFilterEnv.release : patch_.filterEnvelope.release, sampleRate_);
        for (std::size_t i = 0; i < 2; ++i) voice.modEnvelopes[i].stop(patch_.modulationEnvelopes[i].release, sampleRate_);
        });
    }
    struct PortableLfoDepths {
        double pulseWidth=0., cutoff1=0., cutoff2=0., pan=0., pitch=0.;
        unsigned routeCount() const noexcept {
            return unsigned(pulseWidth!=0.) + unsigned(cutoff1!=0.) + unsigned(cutoff2!=0.) +
                unsigned(pan!=0.) + unsigned(pitch!=0.);
        }
    };
    static PortableLfoDepths portableLfoDepths(const Patch& patch) noexcept {
        const auto& settings = patch.tiModulation;
        if (!settings.portableFixedLfo || settings.enabled) return {};
        const auto& first = settings.lfo1Depths;
        const auto& second = settings.lfo2Depths;
        const auto width = patch.ti2ClassicPulseWidth ? ti2::classicPulseDepth(unsigned(int(first[2])+64)) : .45*(first[2]/64.);
        const auto pitch = first[0] == first[1] ? 12.*(first[0]/64.) : 0.;
        return {width, 8.*(second[2]/64.), 8.*(second[3]/64.), second[4]/64., pitch};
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
        modulationCount_ = modulationAudioCount_ = 0;
        if (!usesTIMatrix(patch_)) {
            appendRoutes(false);
            modulationAudioCount_ = modulationCount_;
            appendRoutes(true);
        }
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
            case ModDestination::classicShape1:destination.vector=&Modulation::classic;destination.index=0;break;
            case ModDestination::classicShape2:destination.vector=&Modulation::classic;destination.index=1;break;
            default:break;
            }
        }

        // Derive only value admission; all existing routes, clocks and RNG
        // advances remain unchanged, including control-only destinations.
        portableLfoDepths_ = portableLfoDepths(patch_);
        portableFixedLfoActive_ = portableLfoDepths_.routeCount()!=0;
        lfoOutputNeeded_ = {{portableLfoDepths_.pulseWidth!=0. || portableLfoDepths_.pitch!=0.,
            portableLfoDepths_.cutoff1!=0. || portableLfoDepths_.cutoff2!=0. || portableLfoDepths_.pan!=0.}};
        arpMatrixSourceUsed_=false;
        for (std::size_t route=0; route<modulationCount_; ++route) {
            const auto source=modulationRoutes_[route].source;
            arpMatrixSourceUsed_|=source==ModSource::arpeggiator;
            if (source==ModSource::lfo1) lfoOutputNeeded_[0]=true;
            if (source==ModSource::lfo2) lfoOutputNeeded_[1]=true;
        }
        refreshTIModulation();
    }

    unsigned tiControllerNotificationMask(unsigned controller) const noexcept {
        unsigned mask=0;
        for(unsigned row=0;row<patch_.tiModulation.slots.size();++row) {
            const auto source=patch_.tiModulation.slots[row].source;
            if(source>=3 && source<=18 && ti2::performanceMatrixControllers[source-3]==controller)mask|=1u<<row;
        }
        return mask;
    }
    void refreshTI2PatchVolumeTarget(unsigned sourceNotifications=0) noexcept {
        if(!patch_.ti2PatchVolumeControls) {tiPatchVolumeTarget_.reset();return;}
        std::array<ti2::PatchVolumeMatrixRoute,18> routes{};
        bool supported=true;
        for(unsigned row=0;row<patch_.tiModulation.slots.size();++row) {
            const auto& slot=patch_.tiModulation.slots[row];
            for(unsigned leg=0;leg<3;++leg)if(slot.destinations[leg]==1) {
                auto& route=routes[row*3+leg];route.active=true;
                route.amount=ti2::matrixDepthWord(slot.amounts[leg]);
                const auto controller=tiControllerSlots_.slot(row);
                if(slot.source==0)route.source=0;
                else if(controller && controller->sourceId==slot.source)route.source=controller->word;
                else supported=false;
                // Modulating an amount needs the actual original producer and
                // receiver clock. Do not quantize an interim floating source.
                for(const auto& writer:patch_.tiModulation.slots)if(writer.source)
                    for(const auto destination:writer.destinations)
                        if(tiMatrixDepthLeg(destination)==int(row*3+leg))supported=false;
                for(const auto& lfo:patch_.tiModulation.lfos)
                    if(tiMatrixDepthLeg(lfo.destination)==int(row*3+leg))supported=false;
            }
        }
        for(unsigned i=0;i<2;++i)
            if(patch_.tiModulation.enabled && patch_.tiModulation.lfos[i].destination==1)supported=false;
        tiPatchVolumeTarget_.update(patch_.ti2PatchVolumeRaw,routes,supported,sourceNotifications);
    }

    void refreshTIModulation() {
        const auto& settings = patch_.tiModulation;
        const bool rawMatrix = usesTIMatrix(patch_);
        const auto volumeRoute=lfo2PatchVolumeRoute();
        tiLfo2PatchVolumeDepth_=volumeRoute<18 ?
            ti2::matrixDepthWord(settings.slots[volumeRoute/3].amounts[volumeRoute%3]) : 0;
        const bool resetOffsets = settings.enabled || rawMatrix || tiRoutingActive_;
        if (tiEffectRoutes_) effects_.setTIMatrixModulation({});
        if (tiArpRoutes_) arpeggiator_.setTIMatrixModulation(0.,0.,0.);
        tiLfoNeeded_.fill(false);
        tiLfoRateModulated_.fill(false);
        tiMatrixRouteCount_ = 0;
        tiEffectRoutes_ = tiArpRoutes_ = tiAmpTargets_ = tiFilterEnvTargets_ = tiPortamento_ = false;
        tiInitialPhaseRouted_=false;
        tiDistortionMixRouted_=false;
        tiLfo1FilterGainDepth_=0;
        tiUnisonPhaseRouted_=false;
        tiLegacyEffectModules_ = 0;
        tiNoiseColor_ = settings.noiseColor != 64;
        tiPunch_ = settings.punch != 0;
        tiOsc2FilterPitchSemitones_ = tiFilterOsc2PitchSemitones(settings.filterOsc2PitchDepth);
        tiVelocityPulseWidth_ = settings.pulseWidthVelocity/64.;
        const auto& lfo3=settings.lfos[2];
        // The measured pitch path uses ordinary Classic oscillators. Sync,
        // FM and the advanced sources have separate pitch consumers.
        const bool classicPitchLfo=settings.enabled && patch_.ti2PitchControls && !patch_.ti2ClassicCoupled &&
            !patch_.oscillatorSync && patch_.fmMode==FmMode::off && !patch_.ti2HyperSaw[0] && !patch_.ti2HyperSaw[1] &&
            patch_.oscillator1!=Waveform::wavetable && patch_.oscillator2!=Waveform::wavetable &&
            settings.classicFmAmount==0 && settings.filterFmDepth==0 && settings.velocityFmDepth==0 &&
            !lfo3.envelope && (tiLfoWave(2)==LfoWave::triangle || tiLfoWave(2)==LfoWave::square);
        const auto lfo3Amount=unsigned(std::max(0,int(lfo3.amount)));
        tiLfo3ClassicPitchDepth_=classicPitchLfo?tiLfo3TrianglePitchSemitones(lfo3Amount)/12.:0.;
        const int panDepth=settings.enabled?settings.lfo2Depths[4]:0;
        // The A90 setter uses the same signed interpolation as the TI filter controls.
        tiLfo2PanDepth_ = patch_.ti2PitchControls?
            ti2::filterSignedOffset((64+panDepth)*65536)/8388608.:panDepth/64.;
        const auto classicDepth=[&](int depth) {return unsigned(64+(settings.enabled?depth:0));};
        // Ordinary TI Classic uses opposite physical duty and a single MAC
        // for Shape versus the double MAC for Panorama. In-play matrix depth
        // offsets are added to these saved direct LFO amounts below.
        tiLfo1ClassicWidthDepth_=2.*ti2::classicPulseDepth(classicDepth(settings.lfo1Depths[2]));
        tiLfo2ClassicShapeDepth_=
            ti2::oscillatorMixCoordinate(int32_t(classicDepth(settings.lfo2Depths[0])*65536))/16777216.;
        const bool oscillator2Fm=!(hyperSaw1ReceivesCommonSync(patch_) || patch_.ti2HyperSaw[1]);
        tiFmDepths_ = oscillator2Fm && (settings.filterFmDepth != 0 || settings.velocityFmDepth != 0);
        const bool classicFmSupported = oscillator2Fm && !patch_.ti2ClassicCoupled && patch_.oscillator2 != Waveform::wavetable &&
            settings.classicFmSource < 4 && patch_.fmMode == FmMode::off;
        tiClassicFm_ = classicFmSupported && (settings.classicFmAmount != 0 || tiFmDepths_);
        tiRoutingActive_ = false;
        for (auto& owner : voices_) eachLinkedVoice(owner,[&](Voice& voice) {
            if (voice.tiAmpPrepared) voice.envelope.updateTI2(ti2Amplitude_);
            if (voice.tiFilterEnvPrepared) voice.filterEnvelope.updateTI2(ti2FilterEnvelope_);
            voice.tiAmpPrepared = voice.tiFilterEnvPrepared = false;
            if(resetOffsets) {
                voice.tiOffsets.fill(0.);
                voice.tiArpPhaserFrequencyDeltaQ16.reset();
                voice.tiDepthOffsets.fill(0.);
                voice.tiCutoffDestinations={};
                voice.tiArpResonance1=0.;
            }
        });
        if (!settings.enabled && !rawMatrix) return;
        bool routedPunch = false, routedFm = false, routedFilterGain = false;
        if (settings.enabled) {
            for (const auto id : settings.softDestinations) {
                tiLegacyEffectModules_ |= Effects::tiLegacyModuleForSoftDestination(id);
                tiPortamento_ |= id == 18;
                tiNoiseColor_ |= id == 83;
                routedPunch |= id == 81;
                routedFilterGain |= id == 53;
                routedFm |= ti2WaveFmSoftDestination(id);
            }
            for (unsigned i = 0; i < 2; ++i)
                tiLegacyEffectModules_ |= Effects::tiLegacyModuleForMatrixDestination(settings.lfos[i].destination);
        }
        if (rawMatrix) {
            for (const auto& slot : settings.slots) {
                if (slot.source) for (const auto id : slot.destinations)
                    tiLegacyEffectModules_ |= Effects::tiLegacyModuleForMatrixDestination(id);
            }
        }
        const auto destination = [&](unsigned id) {
            tiEffectRoutes_ |= Effects::supportsTIMatrixDestination(id, patch_.effects.expanded,tiLegacyEffectModules_);
            tiArpRoutes_ |= patch_.arpeggiator.mode != ArpMode::off && id >= 114 && id <= 116;
            tiPortamento_ |= id == 5;
            tiInitialPhaseRouted_ |= id == 88;
            tiDistortionMixRouted_ |= id == 127;
            tiUnisonPhaseRouted_ |= id == 61;
            tiNoiseColor_ |= id == 91;
            routedPunch |= id == 89;
            routedFilterGain |= id == 49;
            routedFm |= ti2WaveFmDestination(id);
            tiFilterEnvTargets_ |= id >= 33 && id <= 37;
            tiAmpTargets_ |= id >= 38 && id <= 42;
            if (id >= 43 && id <= 49) tiLfoNeeded_[0] = true;
            if (id >= 50 && id <= 56) tiLfoNeeded_[1] = true;
            if (id == 57 || id == 58) tiLfoNeeded_[2] = true;
            if (id == 43 || id == 50 || id == 57) tiLfoRateModulated_[(id - 43) / 7] = true;
            if (id == 100 || id == 101) tiLfoNeeded_[id - 100] = true;
        };
        for (unsigned row = 0; rawMatrix && row < settings.slots.size(); ++row) {
            const auto& slot = settings.slots[row];
            if (!slot.source) continue;
            for (unsigned leg = 0; leg < slot.destinations.size(); ++leg) {
                const auto id = slot.destinations[leg];
                if (!id || !hasTIMatrixDestination(id)) continue;
                // A zero base amount can receive a contribution from another
                // slot. Prepare the leg so those edits can bring it in.
                tiMatrixRoutes_[tiMatrixRouteCount_++] = 3 * row + leg;
                arpMatrixSourceUsed_|=slot.source==28;
                if (slot.source >= 21 && slot.source <= 23) tiLfoNeeded_[slot.source - 21] = true;
                if (slot.source >= 29 && slot.source <= 31) tiLfoNeeded_[slot.source - 29] = true;
                destination(id);
            }
        }
        if (settings.enabled) {
            for (unsigned i = 0; i < settings.lfos.size(); ++i) {
                const auto& lfo = settings.lfos[i];
                const bool assignable = i < 2 && lfo.destination && hasTIMatrixDestination(lfo.destination);
                if (assignable) destination(lfo.destination);
                if (lfo.amount != 0 && (i == 2 || assignable)) tiLfoNeeded_[i] = true;
            }
            for (unsigned i = 0; i < settings.lfo1Depths.size(); ++i) {
                tiLfoNeeded_[0] |= settings.lfo1Depths[i] != 0;
                tiLfoNeeded_[1] |= settings.lfo2Depths[i] != 0;
            }
        }
        const auto filterGainWave = tiLfoWave(0);
        if (settings.enabled && patch_.ti2PitchControls && !settings.lfos[0].envelope && !routedFilterGain &&
            (filterGainWave == LfoWave::triangle || filterGainWave == LfoWave::square))
            tiLfo1FilterGainDepth_ = ti2::filter_lfo_gain::depthWord(settings.lfo1Depths[4]);
        tiPunch_ |= routedPunch;
        tiClassicFm_ |= classicFmSupported && (routedFm || settings.lfo2Depths[1] != 0);
        tiRoutingActive_ = (settings.enabled && (settings.shapeVelocity[0]!=64 ||
            settings.shapeVelocity[1]!=64 || settings.panoramaVelocity!=64)) || tiMatrixRouteCount_ || tiPortamento_ || tiNoiseColor_ || routedPunch || routedFm ||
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
        if (index < 2) return c[lfoRate1 + index]*preparedClassicLfoRateScale_[index];
        const auto& ti = patch_.tiModulation;
        return ti.lfo3Sync ? std::clamp(tempo_ / (60 * ti.lfo3Beats), .01, 40.) : preparedLfo3Rate_;
    }
    LfoWave tiLfoWave(unsigned index) const {
        return index < 2 ? tiLfoWaveform(patch_.lfos[index].waveform,patch_.tiModulation.lfos[index].extraWave) :
            LfoWave(patch_.tiModulation.lfo3Wave);
    }
    bool tiLfoShared(unsigned index) const {
        const auto& setup=patch_.tiModulation.lfos[index];
        return setup.mono && !setup.envelope && !setup.trigger &&
            (index<2 || !setup.keyFollow) && !tiLfoRateModulated_[index] &&
            !(renderLane_<maxUnisonVoicesPerNote && tiUnisonPhaseRouted_);
    }

    std::array<double, 3> advanceLfos(const std::array<double,controlCount>& c) {
        std::array<double, 3> result{};
        if(needsLinkedLfos()) {
            const auto count=unsigned(patch_.unison);
            const double offset=ti2::unisonLfoPhaseOffset(patch_.tiModulation.unisonLfoPhase)/16777216.;
            for(unsigned lane=1;lane<count;++lane) {
                auto& linked=linkedGlobalLfos_[lane-1];
                if(!linkedGlobalReady_ || lane>=linkedGlobalCount_) {
                    linked=lfos_;
                    for(auto& oscillator:linked)shiftLinkedLfo(oscillator,offset*lane);
                } else if(offset!=linkedGlobalOffset_)
                    for(auto& oscillator:linked)shiftLinkedLfo(oscillator,(offset-linkedGlobalOffset_)*lane);
                for(unsigned i=0;i<3;++i) {
                    const auto rate=tiLfoRate(i,c);
                    if(tiLfoNeeded_[i] || (i<lfoOutputNeeded_.size() && lfoOutputNeeded_[i]))
                        linkedGlobalValues_[lane][i]=sampleLfo(linked[i],tiLfoWave(i),rate);
                    else if(i<2)linked[i].advance(rate,sampleRate_);
                }
            }
            linkedGlobalOffset_=offset;linkedGlobalReady_=true;linkedGlobalCount_=count;
        } else {linkedGlobalReady_=false;linkedGlobalCount_=1;}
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

    // Value law only: preserve rate/phase, linked, fade and completion owners.
    bool exactTriangleEnvelopeValue(unsigned i,const Voice& voice) const noexcept {
        return i<2 && ti2TablesLoaded_ && ti2Tables_.hasLfoExponential &&
            patch_.ti2OscillatorMix && patch_.tiModulation.enabled &&
            patch_.tiModulation.lfos[i].envelope && tiLfoWave(i)==LfoWave::triangle &&
            voice.tiOffsets[i?51:44]==0.;
    }
    bool exactTriangleEnvelopeIndex73Value(unsigned i,const Voice& voice) const noexcept {
        return exactTriangleEnvelopeValue(i,voice) && sampleRate_==48000. &&
            patch_.oscillator1==Waveform::wavetable && !patch_.ti2WavePWM[0] &&
            !patch_.ti2GrainMode[0] && !patch_.ti2HyperSaw[0] &&
            nativeWavePhase(0,patch_.oscillator1);
    }
    bool exactTriangleEnvelopeEq118Value(unsigned i,const Voice& voice) const noexcept {
        return exactTriangleEnvelopeValue(i,voice) && sampleRate_==48000. &&
            patch_.effects.ti2EqualizerRawValid && !effects_.ti2ResearchModels();
    }
    bool singleEq118Writer() const noexcept {
        unsigned writers=0;
        for(unsigned route=0;route<tiMatrixRouteCount_;++route) {
            const auto address=tiMatrixRoutes_[route];
            writers+=patch_.tiModulation.slots[address/3].destinations[address%3]==118;
        }
        for(unsigned i=0;i<2;++i)writers+=patch_.tiModulation.lfos[i].destination==118;
        return writers==1;
    }
    static double eq118WordOffset(double source,int amount,bool alias) noexcept {
        const auto word=std::int32_t(std::llround(source*(alias?8388608.:4194304.)));
        const auto product=std::int64_t(word)*ti2::matrixDepthWord(amount);
        return dsp_lab::runtime::floorShiftClampI64x2<23,24>({product,0})[0]/8388608.;
    }
    double tiLfoNotifiedValue(unsigned i,const Voice& voice,bool alias=false) const noexcept {
        const auto value=voice.lfoOutput[i];
        if(!exactTriangleEnvelopeValue(i,voice))return alias?(1+value)*.5:value;
        // Fixed consumers retain unmasked2B; notifications clear9source bits.
        const auto source=ti2::assignedLfoNormalizedQ23Word(alias?(1+value)*.5:value*.5);
        const auto masked=std::int32_t(dsp_lab::sign_extend(std::uint32_t(source)&0xfffe00u,24));
        return double(masked)/(alias?8388608.:4194304.);
    }
    void prepareTILfoValues(Voice& voice, const std::array<double,3>& global,
                           const std::array<double,controlCount>& controls) {
        const auto& ti = patch_.tiModulation;
        constexpr std::array<unsigned,3> rateDestinations{{43,50,57}};
        for (unsigned i = 0; i < ti.lfos.size(); ++i) {
            if (!tiLfoNeeded_[i]) continue;
            const auto& setup = ti.lfos[i];
            const bool exactTriangle=exactTriangleEnvelopeValue(i,voice);
            const auto rateMod = voice.tiOffsets[rateDestinations[i]];
            const bool shared = tiLfoShared(i);
            double value = global[i];
            if(renderLane_<maxUnisonVoicesPerNote) {
                const double phase=std::clamp(double(ti2::unisonLfoPhaseOffset(ti.unisonLfoPhase))+
                    voice.tiOffsets[61]*8388608.,-8388608.,8388607.)/16777216.*renderLane_;
                if(shared) {
                    if(renderLane_)value=linkedGlobalValues_[renderLane_][i];
                    voice.tiLfo[i]=renderLane_?linkedGlobalLfos_[renderLane_-1][i]:lfos_[i];
                    voice.appliedUnisonLfoPhase[i]=phase;
                } else {
                    shiftLinkedLfo(voice.tiLfo[i],phase-voice.appliedUnisonLfoPhase[i]);
                    voice.appliedUnisonLfoPhase[i]=phase;
                }
            }
            if (!shared) {
                if (voice.lfoComplete[i] && setup.envelope) value = 0.;
                else {
                    auto rate = tiLfoRate(i, controls);
                    // The original tempo clock supplies its own rate basis.
                    // Free-running classic mono LFOs also ignore retained Key Follow.
                    // Original free envelopes use a full-scale rate basis instead
                    // of the pitch-dependent basis used by the ordinary free clock.
                    const bool ownsRate = ti.enabled && i < 2 && (patch_.lfos[i].tempoSync || setup.envelope);
                    const auto keyFollow = ownsRate || (i < 2 && setup.mono && !setup.envelope) ?
                        0u : unsigned(setup.keyFollow);
                    if(i<2 && rateMod==0. && keyFollow && preparedClassicLfoKeyRatio_[i][unsigned(voice.note)]>=0.) {
                        rate=std::min(rate*preparedClassicLfoKeyRatio_[i][unsigned(voice.note)],sampleRate_/512.);
                    } else if (rateMod != 0. || keyFollow) {
                        const auto shift = 4 * rateMod + (voice.note - 60.) * keyFollow / (12 * 127.);
                        rate = std::clamp(rate * std::exp2(std::clamp(shift,-8.,8.)), .01, 40.);
                    }
                    const auto wave = tiLfoWave(i);
                    if (i < 2 && setup.envelope && !setup.trigger && wave == LfoWave::saw) {
                        // TI's untriggered saw envelope plays a positive decay
                        // over half the free period, then returns to zero.
                        auto& oneShot = voice.tiLfo[i];
                        value = 1. - oneShot.phase();
                        oneShot.advance(2. * rate, sampleRate_);
                    } else if(exactTriangle) {
                        const auto phase=std::clamp(std::int32_t(std::floor(voice.tiLfo[i].phase()*16777216.))-0x800000,
                            -0x800000,0x7fffff);
                        const auto raw=std::int32_t((int(setup.contour)+64)*65536);
                        const auto contour=raw<0x7e0000?raw:std::min(0x7fffff,2*raw-0x7e0000);
                        const auto result=ti2::lfo_words::triangleAtGivenPhase(phase,contour,ti2Tables_.lfoExponential);
                        // Normalized2B preserves all existing2A receiver scales.
                        value=double(result.unipolar)/4194304.;
                        voice.tiLfo[i].advance(rate,sampleRate_);
                    } else {
                        value = sampleLfo(voice.tiLfo[i], wave, rate);
                    }
                    if (setup.envelope && voice.tiLfo[i].wrapped()) voice.lfoComplete[i] = true;
                }
            }
            if (i < 2 && !exactTriangle) {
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

    double tiSource(unsigned row, unsigned id, const Voice& voice, double amp, double filterEnv,
                    const std::array<double,2>& env, const std::array<double,controlCount>& c, double arpMatrix) const {
        if(id>=3 && id<=18) {
            const auto slot=tiControllerSlots_.slot(row);
            // Exact recovered Q23 view; subsequent native matrix arithmetic
            // is still floating and is not the original fixed-point MAC.
            return slot && slot->sourceId==id?double(slot->word)/8388608.:0.;
        }
        if (id >= 21 && id <= 23) return tiLfoNotifiedValue(id-21,voice);
        if (id >= 29 && id <= 31) return tiLfoNotifiedValue(id-29,voice,true);
        switch (id) {
        case 1: return c[bendWheel];
        case 2: return c[pressure];
        case 19: return amp;
        case 20: return filterEnv;
        case 24: return voice.velocity;
        case 25: return voice.releaseVelocity;
        // The original note word is Q16. The source doubles it around
        // MIDI 60 and the Matrix publication clears the bottom nine bits.
        case 26: return std::clamp((voice.note - 60.) / 64., -1., 8388096./8388608.);
        case 27: return voice.tiRandom;
        // TI Arp Input is centered on step velocity 64. Idle carries raw zero.
        case 28: return arpMatrix*(127./64.)-1.;
        // Original signed 24-bit values held by the prepared Matrix sources.
        case 32: return 83456./8388608.;
        case 33: return 838656./8388608.;
        case 38: return env[0];
        case 39: return env[1];
        default: return 0.;
        }
    }

    // A single proved target owner only. Mixed/depth-writer graphs retain
    // the native policy until their retained source/amount histories close.
    std::optional<unsigned> arpPhaserFrequencyRoute() const noexcept {
        const auto& setup=patch_.tiModulation;
        if(!setup.enabled || !patch_.effects.ti2PhaserRawValid ||
           !effects_.hasTI2PhaserTables() || sampleRate_!=48000. || effects_.ti2ResearchModels())return {};
        std::optional<unsigned> route;
        for(unsigned row=0;row<setup.slots.size();++row)if(setup.slots[row].source)
            for(unsigned leg=0;leg<3;++leg)if(setup.slots[row].destinations[leg]==105) {
                if(route || setup.slots[row].source!=28)return {};
                route=3*row+leg;
            }
        if(!route)return {};
        for(unsigned i=0;i<2;++i)if(setup.lfos[i].destination==105 ||
            tiMatrixDepthLeg(setup.lfos[i].destination)==int(*route))return {};
        for(auto soft:setup.softDestinations)if(soft==97)return {};
        for(const auto& slot:setup.slots)if(slot.source)for(auto destination:slot.destinations)
            if(tiMatrixDepthLeg(destination)==int(*route))return {};
        return route;
    }

    void evaluateTIMatrix(Voice& voice, double amp, double filterEnv,
                          const std::array<double,2>& env, const std::array<double,controlCount>& c,
                          double arpMatrix, bool sectionModulation) const {
        const auto& setup = patch_.tiModulation;
        std::array<double, 128> offsets{};
        std::array<double, 18> amountOffsets{};
        const bool recoveredControls=useCurrentTI2FilterModel(patch_);
        const bool hyperSync=ti2OscillatorsLoaded_ &&
            (hyperSaw1ReceivesCommonSync(patch_) || (patch_.ti2HyperSaw[1] && patch_.oscillator2==Waveform::saw));
        constexpr double cutoffCoordinateScale=80./127.;
        constexpr double envelopeCoordinateScale=64./127.;
        voice.tiArpResonance1=0.;
        voice.tiArpPhaserFrequencyDeltaQ16.reset();
        const auto arpPhaserRoute=arpPhaserFrequencyRoute();
        std::array<double, 6> sources{};
        unsigned previousRow = setup.slots.size();
        // Prepare depth modulation before applying the ordinary destinations.
        // Depth-to-depth feedback observes the previous control tick.
        for (unsigned i = 0; i < tiMatrixRouteCount_; ++i) {
            const auto address = tiMatrixRoutes_[i];
            const unsigned row = address / 3, leg = address % 3;
            const auto& slot = setup.slots[row];
            if (row != previousRow) {
                sources[row] = tiSource(row, slot.source, voice, amp, filterEnv, env, c, arpMatrix);
                previousRow = row;
            }
            const auto destination = slot.destinations[leg];
            const auto depthLeg = tiMatrixDepthLeg(destination);
            if (depthLeg >= 0) {
                const double depth = std::clamp(slot.amounts[leg]/64. + voice.tiDepthOffsets[address], -1., 1.);
                amountOffsets[depthLeg] += sources[row] * depth;
            }
        }
        for (unsigned i = 0; setup.enabled && i < 2; ++i) {
            const auto& lfo = setup.lfos[i];
            const auto depthLeg = tiMatrixDepthLeg(lfo.destination);
            if (depthLeg >= 0) amountOffsets[depthLeg] += tiLfoNotifiedValue(i,voice) *
                std::clamp(tiAssignableLfoStaticDepth(i,lfo.destination,lfo.amount) + voice.tiOffsets[100+i], -1., 1.);
        }
        for (unsigned i = 0; i < tiMatrixRouteCount_; ++i) {
            const auto address = tiMatrixRoutes_[i];
            const unsigned row = address / 3, leg = address % 3;
            const auto& slot = setup.slots[row];
            const auto destination = slot.destinations[leg];
            const bool fullSyncPressure=hyperSync && slot.source==2 &&
                (destination==16 || destination==18);
            const bool fullNoiseLfo=slot.source==22 && destination==23;
            const bool fullSplitSpreadWheel=slot.source==3 && destination==60 && usesRecoveredSplitPan(patch_);
            // These original depth writers expand their positive endpoint.
            const auto amount=slot.amounts[leg];
            const bool fullPitchDepth = setup.enabled && patch_.ti2PitchControls &&
                ti2OscillatorsLoaded_ && ti2Oscillators_.hasRawPitch &&
                (destination==9 || destination==14);
            const bool triangleSection=sectionModulation && destination==22 &&
                (((slot.source==21 || slot.source==29) && exactTriangleEnvelopeValue(0,voice)) ||
                 ((slot.source==22 || slot.source==30) && exactTriangleEnvelopeValue(1,voice)));
            const int indexSource=slot.source>=21 && slot.source<=22 ? int(slot.source-21) :
                slot.source>=29 && slot.source<=30 ? int(slot.source-29) : -1;
            const bool triangleIndex=destination==73 && indexSource>=0 &&
                exactTriangleEnvelopeIndex73Value(unsigned(indexSource),voice);
            const int eqSource=slot.source>=21 && slot.source<=22 ? int(slot.source-21) :
                slot.source>=29 && slot.source<=30 ? int(slot.source-29) : -1;
            const bool triangleEq=destination==118 && eqSource>=0 &&
                exactTriangleEnvelopeEq118Value(unsigned(eqSource),voice);
            const double baseDepth=amount==63 && (fullPitchDepth || triangleSection || triangleIndex || triangleEq) ? 8388607./8388608. :
                amount==63 && (fullSyncPressure || fullNoiseLfo || fullSplitSpreadWheel) ? 1. : amount/64.;
            const auto depth=std::clamp(baseDepth+amountOffsets[address],-1.,1.);
            auto source=sources[row];
            if(destination==1 && !patch_.ti2PatchVolumeControls && slot.source>=3 && slot.source<=18) {
                const auto controller=tiControllerSlots_.slot(row);
                // Preserve the native-authored amplitude coordinate using its
                // original unexpanded notification, alongside the TI Q23 word.
                source=controller?controller->rawQ16/(127.*65536.):0.;
            }
            // Bipolar LFO 3 and Arp Input span one coarse step per depth
            // unit at the recovered direct oscillator pitch receivers.
            const double pitchSourceScale = fullPitchDepth && (slot.source==23 || slot.source==28) ? .5 : 1.;
            const auto contribution=source*depth*pitchSourceScale;
            if(arpPhaserRoute && *arpPhaserRoute==address)
                voice.tiArpPhaserFrequencyDeltaQ16=ti2::arpPhaserFrequencyDeltaQ16(source,slot.amounts[leg]);
            // These receivers add a signed depth to the raw filter control.
            const bool rawCutoff=(slot.source==28 && destination==24) ||
                (recoveredControls && (destination==24 || destination==25) &&
                 (slot.source==28 || (slot.source==22 && !setup.lfos[1].envelope)));
            if(recoveredControls && slot.source==28 && destination==26) {
                voice.tiArpResonance1+=64.*contribution;
            } else if(recoveredControls && slot.source==28 && destination==28) {
                offsets[destination]+=contribution*envelopeCoordinateScale;
            } else if(sectionModulation && destination==22 &&
                (slot.source==22 || slot.source==28 ||
                 (slot.source==21 && exactTriangleEnvelopeValue(0,voice)))) {
                // LFO 2 and Arp Input contribute one A36 step per signed
                // depth unit. The pressure writer contributes two.
                offsets[destination]+=contribution*.5;
            } else if(triangleIndex) {
                // Original Q16 target moves128rawsteps per Q23 source/depth;
                // native wavetable position has127rawsteps per normalizedunit.
                offsets[destination]+=contribution*(slot.source>=29 ? 128./127. : 64./127.);
            } else if(triangleEq) {
                // The raw EQ receiver consumes Q16 words, not normalized Hz.
                // Main envelopes carry 2B; aliases already carry masked Q23 B.
                offsets[destination]+=singleEq118Writer() && amountOffsets[address]==0. ?
                    eq118WordOffset(source,amount,slot.source>=29) :
                    contribution*(slot.source>=29 ? 1. : .5);
            } else {
                offsets[destination]+=rawCutoff?contribution*cutoffCoordinateScale:contribution;
            }
        }

        const auto l1 = voice.lfoOutput[0];
        const auto l2 = voice.lfoOutput[1];
        const auto l3 = voice.lfoOutput[2];
        // Fixed depths are consumed below in this control tick. Ordinary
        // destinations retain their order relative to the fixed LFO outputs.
        std::array<unsigned, 2> lateDestinations{};
        std::array<double, 2> lateContributions{};
        // The one-way LFO2 amount writer must run before its LFO1 consumer.
        // Retain the existing order when the assignments form a cycle.
        const auto lfo1Destination=setup.lfos[0].destination;
        const bool lfo2WritesLfo1Amount=setup.lfos[1].destination==100 &&
            lfo1Destination && lfo1Destination!=100 && lfo1Destination!=101 &&
            tiMatrixDepthLeg(lfo1Destination)<0;
        for (unsigned position = 0; setup.enabled && position < 2; ++position) {
            const unsigned i=lfo2WritesLfo1Amount ? 1-position : position;
            const auto& lfo = setup.lfos[i];
            const auto destination = lfo.destination;
            if (!destination || !hasTIMatrixDestination(destination) || tiMatrixDepthLeg(destination) >= 0) continue;
            const double baseDepth=tiAssignableLfoStaticDepth(i,destination,lfo.amount);
            const double effectiveDepth=std::clamp(baseDepth + offsets[100+i], -1., 1.);
            // Qualified given-word S&H producer: the original assigned LFO1
            // source is half scale and clears nine publication bits. Keep
            // every other waveform/destination and native source clock intact.
            const bool wordSampleHold=sectionModulation && i==0 && destination==22 &&
                tiLfoWave(0)==LfoWave::sampleHold && !lfo.envelope &&
                !lfo.contour && voice.tiOffsets[44]==0. && !lfo.fade;
            const double contribution=wordSampleHold ?
                ti2::lfo1SampleHoldSectionOffset(voice.lfoOutput[0],effectiveDepth) :
                tiLfoNotifiedValue(i,voice)*effectiveDepth;
            const bool fixedDepth = (destination >= 45 && destination <= 49) ||
                                    (destination >= 52 && destination <= 56);
            // Keep the LFO 1 → LFO 2 assignable amount dependency in order.
            if (fixedDepth || destination == 100 || destination == 101) {
                offsets[destination] += contribution;
            } else {
                lateDestinations[i]=destination;
                double receiverScale=1.;
                if(sectionModulation && destination==22 &&
                    (i==1 || (i==0 && exactTriangleEnvelopeValue(0,voice)))) {
                    receiverScale=.5;
                } else if(destination==118 && exactTriangleEnvelopeEq118Value(i,voice)) {
                    receiverScale=.5;
                } else if(destination==73 && exactTriangleEnvelopeIndex73Value(i,voice)) {
                    receiverScale=64./127.;
                } else if(recoveredControls && i==1 && (destination==24 || destination==25)) {
                    if(!lfo.envelope) {
                        const auto wave=tiLfoWave(1);
                        if(destination==24 && patch_.ti2PitchControls && offsets[101]==0. &&
                           (wave==LfoWave::sine || wave==LfoWave::triangle ||
                            wave==LfoWave::square || wave==LfoWave::sampleHold)) {
                            constexpr double cutoffOffsetScale=10./(8.*127.*65536.);
                            lateContributions[i]=ti2::assignedLfo2Cutoff1Offset(voice.lfoOutput[i],lfo.amount)*cutoffOffsetScale;
                            continue;
                        }
                        receiverScale=cutoffCoordinateScale;
                    }
                    // The untriggered one-shot saw writes twice the signed
                    // depth to A40 at a full-scale envelope value.
                    else if(destination==24 && lfo.mono && !lfo.trigger && !lfo.keyFollow &&
                            !patch_.lfos[1].tempoSync && tiLfoWave(1)==LfoWave::saw)
                        receiverScale=2.*cutoffCoordinateScale;
                }
                lateContributions[i]=destination==118 && exactTriangleEnvelopeEq118Value(i,voice) &&
                    singleEq118Writer() && offsets[100+i]==0. ?
                    eq118WordOffset(tiLfoNotifiedValue(i,voice),lfo.amount,false) : contribution*receiverScale;
            }
        }
        const auto depth = [&](unsigned i, unsigned n, unsigned id) {
            const auto& values = i ? setup.lfo2Depths : setup.lfo1Depths;
            return std::clamp((setup.enabled ? values[n]/64. : 0.) + offsets[id], -1., 1.);
        };
        const auto pitchDepth = [&](unsigned source, unsigned destination) {
            if (setup.enabled && patch_.ti2PitchControls)
                return tiLfo1PitchSemitones(setup.lfo1Depths[source],offsets[destination])/12.;
            return depth(0,source,destination);
        };
        if (setup.enabled && patch_.ti2PitchControls && ti2OscillatorsLoaded_ &&
            ti2Oscillators_.hasRawPitch) {
            for (unsigned source = 0; source < 2; ++source) {
                auto& offset = offsets[source == 0 ? 9 : 14];
                if (offset == 0.) continue;
                const auto& table = ti2Oscillators_.classicCoarseTune;
                const auto raw = patch_.ti2CoarseRaw[source];
                const double coordinate = std::clamp(raw + 128.*offset,16.,112.);
                const auto lower = static_cast<unsigned>(coordinate);
                const auto first = ti2::classicTuningWord(lower,table);
                const auto second = ti2::classicTuningWord(lower+1,table);
                const auto base = ti2::classicTuningWord(raw,table);
                offset = (first-base+(coordinate-lower)*(second-first))/(131072.*12.);
            }
        }
        offsets[9] += l1*pitchDepth(0,45);
        offsets[14] += l1*pitchDepth(1,46);
        const bool tiClassic1=patch_.ti2ClassicPulseWidth && !patch_.ti2HyperSaw[0] &&
            patch_.oscillator1!=Waveform::wavetable;
        const bool tiClassic2=patch_.ti2ClassicPulseWidth && !patch_.ti2HyperSaw[1] &&
            patch_.oscillator2!=Waveform::wavetable;
        const auto width=depth(0,2,47);
        const auto classicWidth=std::clamp(tiLfo1ClassicWidthDepth_+offsets[47],-1.,1.);
        offsets[7] += l1 * (tiClassic1?classicWidth:width);
        offsets[12] += l1 * (tiClassic2?classicWidth:width);
        const auto resonance = l1 * depth(0,3,48);
        offsets[26] += resonance; offsets[27] += resonance;
        voice.tiFilterGain = ti2TablesLoaded_ && tiLfo1FilterGainDepth_ != 0 ?
            ti2::filter_lfo_gain::offset(ti2Tables_.sustain, l1, tiLfo1FilterGainDepth_) : l1 * depth(0,4,49);
        const auto shape=depth(1,0,52);
        const auto classicShape=std::clamp(tiLfo2ClassicShapeDepth_+offsets[52],-1.,1.);
        offsets[6] += l2 * (tiClassic1?classicShape:shape);
        offsets[11] += l2 * (tiClassic2?classicShape:shape);
        const auto fixedFM=depth(1,1,53);
        const auto syncDepth=hyperSync?
            ti2::filterSignedOffset(int32_t(std::llround((64.+64.*fixedFM)*65536.)))/8388608.:fixedFM;
        offsets[16] += l2 * syncDepth;
        const auto& lfo2 = setup.lfos[1];
        const bool measuredFixedCutoff = tiLfoWave(1)==LfoWave::triangle && lfo2.trigger==2 &&
            !lfo2.envelope && !lfo2.keyFollow && !patch_.lfos[1].tempoSync;
        const double cutoffLfo2 = measuredFixedCutoff ? l2*.5 : l2;
        const bool triangleFixedCutoff=recoveredControls && sampleRate_==48000. &&
            exactTriangleEnvelopeValue(1,voice) && !analogFilterMode(patch_.filter1Mode) &&
            voiceSaturationMode(patch_)!=7;
        const auto triangleFixedCutoffContribution=[&](unsigned n) {
            const auto raw=std::int32_t((int(setup.lfo2Depths[n])+64)*65536);
            return l2*ti2::filterSignedOffset(raw)*(80./(127.*8388608.));
        };
        // These destinations write the shared cutoff controls. The
        // dedicated cutoff LFO depths enter each filter later.
        voice.tiCutoffDestinations={{offsets[24],offsets[25]}};
        offsets[24] += triangleFixedCutoff && offsets[54]==0. ?
            triangleFixedCutoffContribution(2) : cutoffLfo2 * depth(1,2,54);
        // Fixed LFO2 depth for the recovered Serial 4 Rectifier route is
        // 32 raw cutoff steps. The generic receiver represents 8 octaves.
        constexpr double fixedFilter2Depth=32.*10./(127.*8.);
        const bool recoveredRectifier=patch_.filterRouting==FilterRouting::serial &&
            !patch_.ti2Serial6 && voiceSaturationMode(patch_)==7;
        offsets[25] += triangleFixedCutoff && offsets[55]==0. ?
            triangleFixedCutoffContribution(3) :
            cutoffLfo2 * depth(1,3,55) * (recoveredRectifier?fixedFilter2Depth:1.);
        offsets[3] += l2 * std::clamp(tiLfo2PanDepth_ + offsets[56], -1., 1.);
        for (unsigned i = 0; i < 2; ++i) {
            const auto destination=lateDestinations[i];
            if(destination)offsets[destination]+=lateContributions[i];
            if(destination==24 || destination==25)voice.tiCutoffDestinations[destination-24]+=lateContributions[i];
        }
        const auto& lfo3=setup.lfos[2];
        const auto fixed = l3 * std::clamp((setup.enabled ? lfo3.amount/127. : 0.) + offsets[58], 0., 1.);
        const auto lfo3Target = lfo3.destination;
        if (lfo3Target < 3) {
            double pitch=fixed;
            if(tiLfo3ClassicPitchDepth_!=0. && offsets[58]==0. && tiLfoWave(2)==LfoWave::square) {
                // The physical square shares the measured fixed pitch-depth curve.
                pitch=l3*tiLfo3ClassicPitchDepth_;
            } else if(tiLfo3ClassicPitchDepth_!=0. && offsets[58]==0.) {
                const auto phase=renderLane_<maxUnisonVoicesPerNote?voice.tiLfo[2].phase():
                    (tiLfoShared(2)?lfos_[2].phase():voice.tiLfo[2].phase());
                const auto waveform=tiLfo3TriangleWord(ti2::oscillatorPhaseWord(phase))/4194304.;
                const auto fade=lfo3.fade?std::min(1.,voice.lfoAge[2]/(4.*lfo3.fade/127.)):1.;
                pitch=waveform*fade*tiLfo3ClassicPitchDepth_;
            }
            if (lfo3Target < 2) offsets[9] += pitch;
            if (lfo3Target > 0) offsets[14] += pitch;
        }
        if (lfo3Target == 3 || lfo3Target == 4) offsets[7] += fixed;
        if (lfo3Target == 4 || lfo3Target == 5) offsets[12] += fixed;
        voice.tiSyncPhase = lfo3Target == 6 ? fixed : 0.;
        if (tiNoiseColor_) prepareNoiseColor(voice, offsets[91]);
        if(setup.enabled) {
            const auto velocity=unsigned(std::lround(voice.velocity*127.));
            // Keep the accumulated offset unbounded until it joins the base
            // Shape/Panorama control; early saturation loses opposing edits.
            constexpr double accumulatorUnit=140737488355328.; // 2^47
            for(unsigned source=0;source<2;++source)if(setup.shapeVelocity[source]!=64) {
                const double offset=ti2::velocityControlAccumulator(0,setup.shapeVelocity[source],velocity)/accumulatorUnit;
                offsets[source?11:6]+=offset;
            }
            if(setup.panoramaVelocity!=64)
                offsets[3]+=ti2::velocityControlAccumulator(0,setup.panoramaVelocity,velocity,2)/accumulatorUnit;
        }
        voice.tiOffsets = offsets;
        voice.tiDepthOffsets = amountOffsets;
    }

    void prepareNoiseColor(Voice& voice, double offset) const {
        const auto color = std::clamp((int(patch_.tiModulation.noiseColor) - 64)/64. + offset, -1., 1.);
        if (voice.tiNoiseMix != color || voice.tiNoisePole == 0.) {
            // White at center, with a progressive low or high emphasis
            // on either side. Use the same original RNG word in all cases.
            const double cutoff = color < 0. ? 6000*std::exp2(7*color) : 300*std::exp2(4*color);
            voice.tiNoisePole = 1 - std::exp(-2*pi*std::min(cutoff,sampleRate_*.45)/sampleRate_);
            voice.tiNoiseMix = color;
        }
    }

    void advanceTIPortamento(Voice& voice) const {
        if (voice.tiGlide == 0.) return;
        const double raw = std::clamp(patch_.tiModulation.portamento +
            (tiRoutingActive_ ? 127 * voice.tiOffsets[5] : 0.),0.,127.);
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

    double amplitudeVelocityGain(Voice& voice) const noexcept {
        if(patch_.ti2AmplitudeVelocity) {
            if(voice.ti2VelocityDepth!=patch_.ti2AmplitudeVelocityDepth) {
                voice.ti2VelocityDepth=patch_.ti2AmplitudeVelocityDepth;
                const auto neutral=ti2::amplitudeVelocityWord(ti2Tables_,64,127);
                voice.ti2VelocityGain=double(ti2::amplitudeVelocityWord(ti2Tables_,voice.ti2VelocityDepth,
                    unsigned(std::llround(voice.velocity*127))))/neutral;
            }
            return voice.ti2VelocityGain;
        }
        const double amount=patch_.amplitudeVelocityAmount;
        return amount>=0?1-amount*(1-voice.velocity):1+amount*voice.velocity;
    }
    double punchGain(Voice& voice, const Modulation& mod) const {
        const auto length = unsigned(.008*sampleRate_);
        if (voice.punchFrames >= length) return 1.;
        const auto age = voice.punchFrames++;
        if (!tiPunch_) return 1.;
        // The original static amplitude attack gates Punch in raw control units.
        // Keep the existing estimate for portable and routed-envelope paths.
        if (patch_.tiModulation.enabled && ti2TablesLoaded_ && patch_.ti2Amplitude &&
            !voice.tiAmpPrepared && patch_.ti2AmplitudeControls[0] >= 16)
            return 1.;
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
        return cutoffMaximum(patch_,sampleRate_,which);
    }
    static constexpr double cutoffWordPerOctave=127.0*65536.0/10.0;
    static double cutoffWord(double carrier) {
        return std::log2(carrier/20.0)*cutoffWordPerOctave;
    }
    static double cutoffCarrier(double word) {
        return 20.0*std::exp2(word/cutoffWordPerOctave);
    }
    static double linkedCutoffCarrier(double firstWord,double offsetWord) {
        const auto offset=int32_t(std::llround(std::clamp(offsetWord,0.,8388607.)));
        return cutoffCarrier(std::clamp(firstWord+ti2::filterSignedOffset(offset),-8388608.,8388607.));
    }
    double filter2BaseCutoff(const Patch& patch,double rate) const {
        const double maximum=cutoffMaximum(patch,rate,1);
        if(!patch.filterCutoffLink)return std::min(patch.cutoff2Hz,maximum);
        if(!useTI2FilterControls(patch,1,rate))
            return std::clamp(std::min(patch.cutoffHz,maximum)*
                std::exp2(patch.filter2OffsetSemitones/12),20.0,maximum);
        // Keep the signed base until the voice adds its per-filter controls.
        return linkedCutoffCarrier(cutoffWord(patch.cutoffHz),(patch.filter2OffsetSemitones+64.)*65536.);
    }
    void setTargets(bool immediate) {
        controlsSettled_=false;
        setChannelVolume(channelVolumeInput_);
        const auto& ti=patch_.tiModulation;
        preparedLfo3Rate_=ti.lfo3Rate;
        preparedClassicLfoRateScale_.fill(1.);
        for(auto& curve:preparedClassicLfoKeyRatio_)curve.fill(-1.);
        if(ti2TablesLoaded_ && ti.enabled && patch_.ti2PitchControls)for(unsigned i=0;i<2;++i) {
            const auto& lfo=patch_.lfos[i];
            // Exercise the recovered free-rate lookup on the untriggered saw
            // that feeds the measured part Patch Volume receiver.
            const bool patchVolumeSaw=i==1 && ti.lfos[i].envelope && !ti.lfos[i].trigger &&
                !ti.lfos[i].keyFollow && tiLfoWave(i)==LfoWave::saw && lfo2PatchVolumeRoute()<18;
            if(lfo.tempoSync || (ti.lfos[i].envelope && !patchVolumeSaw))continue;
            const auto raw=127.*std::log(lfo.rateHz/.01)/std::log(4000.);
            const auto index=unsigned(std::clamp(std::llround(raw),0LL,127LL));
            const auto carrier=.01*std::pow(4000.,index/127.);
            if(std::abs(lfo.rateHz-carrier)<=5e-6*std::max(1.,carrier)) {
                // P:$4F731/$4F766 share $4F669. The free phase clock
                // runs twice as fast as Classic Chorus; the stored increment
                // saturates at the maximum 1/512-sample-rate clock.
                const auto physical=std::min(2.*ti2::classicChorusRateHz(ti2Tables_.decay,index,sampleRate_),sampleRate_/512.);
                preparedClassicLfoRateScale_[i]=physical/carrier;
                if(ti2Tables_.hasLfoKeyfollow && !ti.lfos[i].mono) {
                    const int transpose=patch_.ti2PitchControls?int(patch_.ti2TransposeRaw)-64:0;
                    for(unsigned note=0;note<128;++note) {
                        double ratio=0.;
                        if(ti2::classicLfoKeyfollowRatio(ti2Tables_,int(note),ti.lfos[i].keyFollow,transpose,ratio))
                            preparedClassicLfoKeyRatio_[i][note]=ratio;
                    }
                }
            }
        }
        // Keep authored continuous rates and unqualified receiver topologies
        // on their existing path. All curve work stays outside rendering.
        if(ti2TablesLoaded_ && tiLfo3ClassicPitchDepth_>0. && tiLfoWave(2)==LfoWave::triangle &&
           ti.lfos[2].destination<3 &&
           !ti.lfo3Sync && !ti.lfos[2].keyFollow && !tiLfoRateModulated_[2]) {
            const bool otherReceivers=std::any_of(ti.slots.begin(),ti.slots.end(),[](const auto& slot) {
                return slot.source==23 || slot.source==31;
            });
            if(!otherReceivers) {
                const double raw=127.*std::log(ti.lfo3Rate/.01)/std::log(4000.);
                const auto index=unsigned(std::clamp(std::llround(raw),0LL,127LL));
                const double carrier=.01*std::pow(4000.,index/127.);
                if(std::abs(ti.lfo3Rate-carrier)<=5e-6*std::max(1.,carrier))
                    preparedLfo3Rate_=2.*ti2::classicChorusRateHz(ti2Tables_.decay,index,sampleRate_);
            }
        }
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
        const auto cutoff2Target=filter2BaseCutoff(patch_,sampleRate_);
        const std::array<double, bend> values{{patch_.oscillatorMix, patch_.detuneCents, patch_.pulseWidth,
            patch_.pulseWidth2,
            patch_.subLevel, patch_.noiseLevel, std::min(patch_.cutoffHz,cutoffMaximum(0)), cutoff2Target, patch_.resonanceQ,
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
        if(immediate)controls_[sectionRaw].reset(patch_.oscillatorSectionGain*64.);
        else controls_[sectionRaw].target(patch_.oscillatorSectionGain*64.);
        // The MPC carries native fields through normalized floats. Allow
        // their roundoff while distinguishing a manual cents edit, then slew
        // the physical correction with the existing Detune smoother.
        const double importedFine=100.*patch_.ti2FineRaw/127.;
        constexpr double fineCarrierTolerance=200.*std::numeric_limits<float>::epsilon();
        const double fineBlend=patch_.ti2PitchControls && patch_.ti2FineRaw &&
            std::abs(patch_.detuneCents-importedFine)<=fineCarrierTolerance ? 1.0 : 0.0;
        if(immediate)controls_[staticFineBlend].reset(fineBlend);
        else controls_[staticFineBlend].target(fineBlend);
        effects_.setTILegacyModules(tiLegacyEffectModules_);
        effects_.setSettings(patch_.effects, tempo_, immediate, patch_.tiModulation.enabled);
    }
    // The part's recovered Data Entry source is already stored in Q23.
    // A single static controller leg can publish the original phase word
    // when a note starts without approximating it through floating offsets.
    std::optional<int32_t> importedDataEntryInitialPhase() const noexcept {
        constexpr unsigned initialPhase=88, dataEntry=7;
        const auto& settings=patch_.tiModulation;
        if(!settings.enabled || !patch_.ti2OriginalParameters.present || !patch_.ti2PitchControls ||
           !ti2OscillatorsLoaded_ || !ti2Oscillators_.hasRawPitch || sampleRate_!=48000. ||
           patch_.unison!=UnisonCount::one || !patch_.ti2OscInitPhase || patch_.ti2ClassicCoupled ||
           patch_.oscillatorSync || patch_.fmMode!=FmMode::off || usesTI2WaveFm(patch_) ||
           !nativeWavePhase(1,patch_.oscillator2) || patch_.wavetableIds[1]!=0 ||
           patch_.ti2WavePWM[1] || patch_.ti2GrainMode[1])return {};

        std::optional<unsigned> route;
        for(unsigned i=0;i<tiMatrixRouteCount_;++i) {
            const auto address=tiMatrixRoutes_[i];
            const auto& slot=settings.slots[address/3];
            if(slot.destinations[address%3]!=initialPhase)continue;
            if(route || slot.source!=dataEntry)return {};
            route=address;
        }
        if(!route)return {};
        for(unsigned i=0;i<2;++i) {
            const auto destination=settings.lfos[i].destination;
            if(destination==initialPhase || tiMatrixDepthLeg(destination)==int(*route))return {};
        }
        for(unsigned i=0;i<tiMatrixRouteCount_;++i) {
            const auto address=tiMatrixRoutes_[i];
            if(tiMatrixDepthLeg(settings.slots[address/3].destinations[address%3])==int(*route))return {};
        }
        const auto controller=tiControllerSlots_.slot(*route/3);
        if(!controller || controller->sourceId!=dataEntry)return {};
        const auto amount=settings.slots[*route/3].amounts[*route%3];
        ti2::MatrixTarget target(int32_t(patch_.ti2OscInitPhase)*65536);
        // Keep a published zero so the note takes the free-phase branch.
        return target.replaceSource(0,controller->word,ti2::matrixDepthWord(amount));
    }

    void latchTIInitialPhase(Voice& voice) {
        if(!voice.initialPhasePending)return;
        voice.initialPhasePending=false;
        const auto original=importedDataEntryInitialPhase();
        const auto word=original?*original:int32_t(std::clamp(std::llround(patch_.ti2OscInitPhase*65536.+
            voice.tiOffsets[88]*8388608.),0LL,0x7fffffLL));
        std::array<int32_t,8> allocation{};
        if(!word && patch_.ti2PitchControls && ti2OscillatorsLoaded_ && ti2Oscillators_.hasRawPitch) {
            if(renderLane_<maxUnisonVoicesPerNote) {
                if(!voice.linkedFreeAllocationReady) {
                    voice.linkedFreeAllocation=pitchAllocation_.allocate(ti2Oscillators_,0,unsigned(patch_.unison));
                    voice.linkedFreeAllocationReady=true;
                }
                allocation=voice.linkedFreeAllocation;
            } else allocation=pitchAllocation_.allocate(ti2Oscillators_,0,unsigned(patch_.unison));
        }
        else allocation.fill(word);
        const auto oldWord=int32_t(patch_.ti2OscInitPhase)*65536;
        const double oldOffset=oldWord?(oldWord/65536.-64)/128.:0.;
        const double nextOffset=word?(word/65536.-64)/128.:0.;
        for(size_t index=renderLane_<maxUnisonVoicesPerNote?renderLane_:0;
            index<(renderLane_<maxUnisonVoicesPerNote?renderLane_+1:voice.lanes.size());++index) {
            auto& lane=voice.lanes[index];lane.initialPhaseWord=word;lane.allocationPhase=allocation[index];
            if(word!=oldWord) {
                lane.osc2.reset(lane.osc2.phase()+nextOffset-oldOffset);
                lane.osc3.reset(lane.osc3.phase()-nextOffset+oldOffset);
            }
        }
    }
    Modulation modulation(Voice& voice, const std::array<double, 3>& lfo,
        const std::array<double, 2>& env, double amp, double filterEnv, double wheelValue, double pressureValue, double arpMatrix, bool updateControls) {
        latchTIInitialPhase(voice);
        Modulation result;
        result.initialPhaseWord=voice.initialPhaseRouted?voice.lanes[renderLane_<maxUnisonVoicesPerNote?renderLane_:0].initialPhaseWord:int32_t(patch_.ti2OscInitPhase)*65536;
        result.glide = voice.tiGlide;
        if (portableFixedLfoActive_) {
            const auto& depths = portableLfoDepths_;
            if (depths.pulseWidth!=0.) result.pulseWidth += lfo[0] * depths.pulseWidth;
            if (depths.pitch!=0.) result.pitch += lfo[0] * depths.pitch;
            if (updateControls) {
                if (depths.cutoff1!=0.) result.cutoff1 += lfo[1] * depths.cutoff1;
                if (depths.cutoff2!=0.) result.cutoff2 += lfo[1] * depths.cutoff2;
                if (depths.pan!=0.) result.pan += lfo[1] * depths.pan;
            }
        }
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
            case ModSource::arpeggiator: source = arpMatrix; break;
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
            result.pitch += 48 * result.ti(4);
            // Original raw91 owns a part/output receiver, never the per-voice VCA.
            if(!patch_.ti2PatchVolumeControls)result.amplitude += result.ti(1);
            result.pan += result.ti(3);
            result.oscillatorMix += result.ti(20)*(64./127.);
            result.cutoff1 += 8 * result.ti(24);
            result.cutoff2 += 8 * result.ti(25);
            if (patch_.oscillator1 == Waveform::wavetable)
                result.wavetable[0] += result.ti(6) + result.ti(73);
            else result.classic[0] += result.ti(6);
            if (patch_.oscillator2 == Waveform::wavetable)
                result.wavetable[1] += result.ti(11) + result.ti(74);
            else result.classic[1] += result.ti(11);
        }
        const auto& ti = patch_.tiModulation;
        if (tiFmDepths_) result.fm += filterEnv*ti.filterFmDepth/64. + voice.velocity*ti.velocityFmDepth/64.;
        if (tiClassicFm_) result.classicFm = std::clamp(ti.classicFmAmount/127. + result.fm, 0., 1.);
        if (tiVelocityPulseWidth_ != 0.) result.velocityPulseWidth = voice.velocity * tiVelocityPulseWidth_;
        return result;
    }
    SerialDamping serialDamping(const Patch& patch) const noexcept {
        if(patch.filterRouting!=FilterRouting::serial && patch.filterRouting!=FilterRouting::serial6)
            return SerialDamping::none;
        if(useCurrentTI2FilterModel(patch)) {
            if(analogFilterMode(patch.filter1Mode))return SerialDamping::analog;
            return filterCascade(patch,0)?SerialDamping::classic6:SerialDamping::classic4;
        }
        if(!serial6Filter(patch) && patch.filter1Mode==FilterMode::lowpass12 && patch.filter2Mode==FilterMode::lowpass12 &&
           (voiceSaturationMode(patch)==4 || (ti2FilterTables_.hasFullVoiceSaturation && voiceSaturationMode(patch))))
            return SerialDamping::legacyHard;
        return SerialDamping::none;
    }
    static int32_t filter2GainResonance(FilterMode mode,TI2FilterCoordinates first,TI2FilterCoordinates& second,
                                        SerialDamping damping,bool neutralGain) {
        const auto authored=second.resonance;
        if(damping==SerialDamping::analog)
            second.resonance=ti2::analogSerialResonance(first.cutoff,second.cutoff,authored);
        else if(damping!=SerialDamping::none)
            second.resonance=ti2::serialResonance(first.cutoff,first.resonance,second.cutoff,authored,
                                                 damping==SerialDamping::classic6);
        if(neutralGain)return 0;
        if(damping==SerialDamping::none)return -1;
        // Ordinary bandpass shares the damped word with the gain lookup.
        return mode==FilterMode::bandpass?second.resonance:authored;
    }
    // Engine-owned physical designs plus last-filter indices; never Voice/Lane histories.
    struct FilterDesignKey {
        double hz=0,q=0,rate=0;
        FilterMode mode=FilterMode::bypass;
        unsigned drive=0,cutoffCoordinate=0;
        int32_t ingressGain=0x7fffff;
        bool serial6=false,recovered=false,neutralGain=false;
        SerialDamping damping=SerialDamping::none;
        std::uint64_t generation=0;
        TI2FilterCoordinates preceding{};
        int32_t analogDriveQ16=-1;
        bool sameDesignContext(const FilterDesignKey& other) const noexcept {
            return analogDriveQ16==other.analogDriveQ16 && rate==other.rate && mode==other.mode && drive==other.drive && ingressGain==other.ingressGain && serial6==other.serial6 &&
                recovered==other.recovered && neutralGain==other.neutralGain && damping==other.damping &&
                generation==other.generation;
        }
        bool equals(const FilterDesignKey& other) const noexcept {
            return hz==other.hz && q==other.q && cutoffCoordinate==other.cutoffCoordinate &&
                preceding.cutoff==other.preceding.cutoff &&
                preceding.resonance==other.preceding.resonance && sameDesignContext(other);
        }
    };
    struct FilterDesignEntry {
        FilterDesignKey key{};
        Filter model{};
        TI2FilterCoordinates coordinates{};
        int32_t gainResonance=-1;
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
    const FilterDesignEntry& filterDesign(std::size_t slot,double hz,double q,FilterMode mode,bool serial6,
                                          unsigned cutoffCoordinate,SerialDamping damping=SerialDamping::none,
                                          TI2FilterCoordinates preceding={},int32_t ingressOverride=-1,int32_t analogDriveQ16=-1) {
        const bool first=slot%2==0;
        const auto ingressGain=first?(ingressOverride>=0?ingressOverride:voiceFilterIngressGain(patch_,sampleRate_)):0x7fffff;
        const bool neutralGain=!first && useCurrentTI2FilterModel(patch_) && analogFilterMode(patch_.filter1Mode);
        const FilterDesignKey key{hz,q,sampleRate_,mode,filterDrive(patch_,mode),cutoffCoordinate,ingressGain,serial6,
            useRecoveredFilter(patch_,unsigned(slot%2)),neutralGain,damping,filterTableGeneration_,preceding,analogDriveQ16};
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
                auto coordinates=cutoffCoordinate?TI2FilterCoordinates{cutoffCoordinate,ti2FilterResonanceCoordinate(q)}:
                    ti2FilterCoordinates(hz,q,sampleRate_);
                const auto gainResonance=filter2GainResonance(mode,preceding,coordinates,damping,neutralGain);
                // A changed Hz/Q can still resolve to the same recovered
                // coordinates. Keep the version used by lane copy stamps.
                redesigned=!entry.ready || !entry.key.sameDesignContext(key) ||
                    coordinates.cutoff!=entry.coordinates.cutoff ||
                    coordinates.resonance!=entry.coordinates.resonance || gainResonance!=entry.gainResonance;
                if(redesigned) {
                    configureTI2FilterModelAtCoordinates(entry.model,ti2FilterTables_,coordinates,mode,serial6,key.drive,0,ingressGain,gainResonance,key.analogDriveQ16);
                    entry.coordinates=coordinates;
                    entry.gainResonance=gainResonance;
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
        const bool sync1=ti2OscillatorsLoaded_ && hyperSaw1ReceivesCommonSync(patch_);
        const bool sync2=ti2OscillatorsLoaded_ && patch_.ti2HyperSaw[1] && patch_.oscillator2==Waveform::saw;
        voice.hyperSyncControl={{-1,-1}};
        if(sync1 || sync2) {
            const auto& depths=patch_.tiModulation;
            const auto matrixWord=[](double amount){
                return int32_t(std::llround(std::clamp(amount,-4.,4.)*8388608.));
            };
            const auto raw=commonOscillatorFmAmount(patch_);
            const auto direct=mod.ti(16), envelope=mod.ti(18);
            if(depths.filterFmDepth!=0 || depths.velocityFmDepth!=0 || direct!=0. || envelope!=0.) {
                const auto envelopeWord=int32_t(std::llround(voice.filterEnvelope.controlLevel()*8388608.));
                const auto velocityRaw=unsigned(std::llround(voice.velocity*127.));
                const auto syncWord=ti2::hyperSyncWithFilterEnvelope(raw,
                    depths.filterFmDepth,envelopeWord,depths.velocityFmDepth,velocityRaw,
                    matrixWord(direct),matrixWord(envelope));
                if(sync1)voice.hyperSyncControl[0]=syncWord;
                if(sync2)voice.hyperSyncControl[1]=syncWord;
            } else if(sync1)voice.hyperSyncControl[0]=ti2::hyperSyncControlWord(raw);
        }
        if (tiNoiseColor_ && !tiRoutingActive_) prepareNoiseColor(voice, 0.);
        const double base = voice.frequency * sourcePitchRatio(3,(c[bend] + (std::clamp(mod.pitch, -48.0, 48.0) + mod.glide)) / 12.0) / sampleRate_;
        const double common = c[envAmount] * filterEnv + c[keyTrack] * (voice.note + mod.glide - 60.0) / 12.0 +
            c[velocityCutoff] * voice.velocity;
        const bool recoveredControls=useCurrentTI2FilterModel(patch_);
        const auto tracking=[&](double control) {
            if(!recoveredControls)
                return control*((voice.note+mod.glide-double(patch_.filterKeytrackBase))/12);
            const double raw=std::clamp(64.+32.*control,0.,127.);
            // The top step expands to 128 before subtracting the neutral 64.
            const double expanded=raw>=126.?2.*raw-126.:raw;
            const double transpose=patch_.ti2PitchControls?int(patch_.ti2TransposeRaw)-64:0;
            const double note=voice.note+transpose+64.*mod.ti(4)+c[bend];
            constexpr double octavesPerNote=70272./cutoffWordPerOctave;
            return (expanded-64.)/64.*(note-patch_.filterKeytrackBase)*octavesPerNote;
        };
        const double depth1=std::clamp(c[filterEnv1]+8*mod.ti(28),0.,8.);
        const double depth2=std::clamp(c[filterEnv2]+8*mod.ti(29),0.,8.);
        const bool ti2Controls1=useTI2FilterControls(patch_,0,sampleRate_);
        const bool ti2Controls2=useTI2FilterControls(patch_,1,sampleRate_);
        const auto velocity=ti2Controls1||ti2Controls2 ? ti2::filterVelocityWord(unsigned(std::llround(voice.velocity*127))) : 0;
        const auto rawBipolar=[](double value) {return int32_t(std::llround((64.0+64.0*value)*65536));};
        const auto envelopeDepth=[&](bool recovered,double depth,bool positive,double velocityAmount) {
            if(!recovered)return depth*(positive?1:-1)*std::clamp(1+velocityAmount*(voice.velocity-1),0.,2.);
            const int32_t depthWord=ti2::filterDepthControl(ti2FilterTables_,int32_t(std::llround(depth*(127.0*65536/8))),positive);
            const int32_t velocityScale=ti2::filterDepthVelocity(ti2FilterTables_,rawBipolar(velocityAmount),velocity);
            return depthWord*(10.0/(127.0*65536))*velocityScale/8388608.0;
        };
        const auto resonance=[&](bool recovered,double base,double velocityAmount,double modulationAmount,
                                 double rawOffset) {
            if(!recovered)return std::clamp(base+9.5*velocityAmount*voice.velocity+9.5*modulationAmount,.5,10.);
            constexpr double rawScale=127.0*65536.0;
            const double rawBase=std::sqrt(std::clamp((base-.5)/9.5,0.0,1.0))*rawScale;
            const auto adjustment=ti2::filterFloor(int64_t(ti2::filterSignedOffset(rawBipolar(velocityAmount)))*velocity,8388608);
            const double raw=std::clamp(rawBase+adjustment+rawOffset*65536.,0.0,rawScale)/rawScale;
            return std::clamp(.5+9.5*(raw*raw)+9.5*modulationAmount,.5,10.);
        };
        const double env1=envelopeDepth(ti2Controls1,depth1,patch_.filter1EnvelopePositive,c[filterVelEnv1]);
        const double env2=envelopeDepth(ti2Controls2,depth2,patch_.filter2EnvelopePositive,c[filterVelEnv2]);
        const double q1=resonance(ti2Controls1,c[Engine::q1],c[filterVelQ1],mod.ti(26),
                                  mod.tiOffsets?voice.tiArpResonance1:0.);
        const double q2=resonance(ti2Controls2,c[Engine::q2],c[filterVelQ2],mod.ti(27),0.);
        const auto voiceIndex=std::size_t(&voice-voices_.data());
        const double cutoffEnvelope = ti2Controls1 || ti2Controls2 ?
            voice.filterEnvelope.controlLevel() : filterEnv;
        const double envSample1 = ti2Controls1 ? cutoffEnvelope : filterEnv;
        const double envSample2 = ti2Controls2 ? cutoffEnvelope : filterEnv;
        double base1=c[cutoff1],base2=c[cutoff2];
        double local1=mod.cutoff1,local2=mod.cutoff2,legacyLinked=0.;
        const auto saturation=voiceSaturationMode(patch_);
        if(mod.tiOffsets && useCurrentTI2FilterModel(patch_)) {
            const double first=8*voice.tiCutoffDestinations[0];
            const double second=8*voice.tiCutoffDestinations[1];
            if(first!=0. || (patch_.filterCutoffLink && second!=0.)) {
                const auto firstWord=std::clamp(cutoffWord(base1)+first*cutoffWordPerOctave,0.,8388607.);
                if(first!=0.) {
                    base1=cutoffCarrier(firstWord);
                    local1-=first;
                }
                if(patch_.filterCutoffLink)
                    base2=linkedCutoffCarrier(firstWord,(patch_.filter2OffsetSemitones+64.)*65536.+
                                              second*cutoffWordPerOctave);
            }
            if(second!=0.) {
                if(!patch_.filterCutoffLink)
                    base2=cutoffCarrier(std::clamp(cutoffWord(base2)+second*cutoffWordPerOctave,0.,8388607.));
                local2-=second;
            }
        } else if(mod.tiOffsets && ti2Controls2 && patch_.filterCutoffLink &&
                  patch_.filterRouting==FilterRouting::serial6 &&
                  (saturation==7 || (saturation && ti2FilterTables_.hasFullVoiceSaturation))) {
            legacyLinked=8*mod.ti(24);
        }
        const double filter1Octaves=common + env1*envSample1+tracking(c[filterKey1])+local1;
        const double filter2Octaves=common + env2*envSample2+tracking(c[filterKey2])+local2;
        const double linkedOctaves=legacyLinked==0.?filter2Octaves:filter2Octaves+legacyLinked;
        const auto cutoffTarget=[&](double cutoff,double octaves,unsigned which) {
            const double offset=std::clamp(octaves,-16.,16.);
            if(recoveredControls) {
                // The original coefficient path adds its rate offset before
                // clipping. Do not clamp to nominal raw127 or convert through
                // a nominal physical frequency at this boundary.
                const auto raw=int32_t(std::llround(cutoffWord(cutoff)+offset*cutoffWordPerOctave));
                return std::pair<double,unsigned>{0.,ti2FilterCutoffCoordinate(raw,sampleRate_)};
            }
            const auto hz=std::clamp(cutoff*filterCutoffRatio(voiceIndex,which,offset),20.,cutoffMaximum(which));
            return std::pair<double,unsigned>{hz,0};
        };
        const auto cutoff1Target=cutoffTarget(base1,filter1Octaves,0);
        const auto cutoff2Target=cutoffTarget(base2,linkedOctaves,1);
        const auto count = static_cast<std::size_t>(patch_.unison);
        const bool splitFiltersForVoice = useSplitFilters(patch_);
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
        const auto filterMode1=filterModel(patch_,0),filterMode2=filterModel(patch_,1);
        const auto saturationMode=voiceSaturationMode(patch_);
        const bool dynamicSaturation=modulatedSaturationDriveActive() && mod.ti(22)!=0.;
        if(dynamicSaturation) {
            // Same A36 producer, owner and control tick as the paired Medium
            // path, including the recovered Rectifier control-prefix law.
            const auto rawQ16=int32_t(std::clamp(
                std::floor(c[sectionRaw]*65536. + mod.ti(22)*8388608.),0.,8388607.));
            voice.saturationDriveQ16=rawQ16;
            voice.saturationDriveMode=std::uint8_t(saturationMode);
            voice.saturationDriveReady=true;
            if(saturationMode<=6)
                voice.saturationDrive=ti2::voiceSaturationDriveAtControl(ti2FilterTables_,saturationMode,rawQ16);
            else if(saturationMode==7)
                voice.saturationRectifierDrive=ti2::rectifierVoiceSaturationDriveQ16(rawQ16);
            else if(saturationMode==8)
                voice.saturationBitDrive=ti2::bitReducerVoiceSaturationDrive(ti2FilterTables_.voiceSaturationBitGain,rawQ16);
            else {
                const unsigned rateIndex=sampleRate_==44100.?2:0;
                const auto rateMultiplier=ti2FilterTables_.voiceSaturationRateCompensation[rateIndex];
                const auto cutoffOffset=ti2FilterTables_.voiceSaturationRateCompensation[rateIndex+1];
                if(saturationMode==9)
                    voice.saturationRate=ti2::rateReducerVoiceSaturationIncrement(
                        ti2FilterTables_.voiceSaturationRate,rawQ16,0,rateMultiplier);
                else if(saturationMode==11 || saturationMode==13) {
                    const bool highpass=saturationMode==13;
                    voice.saturationFilter=ti2::voiceSaturationFilterCoefficients(
                        ti2FilterTables_.voiceSaturationFilter,
                        ti2::voiceSaturationCutoff(rawQ16,0,cutoffOffset,highpass),highpass);
                }
                // Follow modes10/12/14 retain their existing update site below.
            }
        } else {voice.saturationDriveReady=false;voice.saturationDriveMode=0;}
        const bool dynamicAnalog=modulatedAnalogDriveActive() && mod.ti(22)!=0.;
        const auto analogQ16=dynamicAnalog ? int32_t(std::clamp(
            std::floor(c[sectionRaw]*65536. + mod.ti(22)*8388608.),0.,8388607.)) : -1;
        const bool dynamicIngress=dynamicSaturation && saturationMode<=6;
        const auto& firstFilter=filterDesign(cacheBase,cutoff1Target.first,q1,filterMode1,filterCascade(patch_,0),
            cutoff1Target.second,SerialDamping::none,{},dynamicIngress?voice.saturationDrive.pre:-1,analogQ16);
        const auto damping=serialDamping(patch_);
        const std::array<const FilterDesignEntry*,2> filterTemplates{{&firstFilter,
            &filterDesign(cacheBase+1,cutoff2Target.first,q2,filterMode2,filterCascade(patch_,1),cutoff2Target.second,damping,
                          damping!=SerialDamping::none?firstFilter.coordinates:TI2FilterCoordinates{})}};
        auto& stamp=filterCopyStamps_[voiceIndex];
        const std::array<std::uint8_t,2> designIndices{{
            static_cast<std::uint8_t>(filterTemplates[0]-filterDesignCache_.data()),
            static_cast<std::uint8_t>(filterTemplates[1]-filterDesignCache_.data())}};
        const std::array<bool,2> copyTemplates{{
            renderLane_<count || stamp.count!=filterCount || stamp.indices[0]!=designIndices[0] || stamp.versions[0]!=filterTemplates[0]->version,
            renderLane_<count || stamp.count!=filterCount || stamp.indices[1]!=designIndices[1] || stamp.versions[1]!=filterTemplates[1]->version}};
        const std::array<bool,2> applyTemplates{{
            copyTemplates[0] || analogFilterMode(patch_.filter1Mode),
            copyTemplates[1] || analogFilterMode(patch_.filter2Mode)}};
        const auto classicPitchWave=[](Waveform wave) noexcept {
            return wave==Waveform::sine || wave==Waveform::saw ||
                   wave==Waveform::pulse || wave==Waveform::classic;
        };
        // The recovered raw control is a relative pitch term. For ordinary
        // playback limit its use to the verified uncoupled Classic pair. The
        // historical explicit profile can still exercise advanced fallthrough.
        const bool importedClassicKeyfollow=patch_.ti2OriginalParameters.present &&
            !patch_.ti2ClassicCoupled && count==1 && voice.lanes[0].initialPhaseWord!=0 && !voice.initialPhaseRouted &&
            patch_.tiModulation.portamento==0 && !tiPortamento_ && !patch_.oscillatorSync &&
            patch_.fmMode==FmMode::off && !tiClassicFm_ &&
            classicPitchWave(patch_.oscillator1) && classicPitchWave(patch_.oscillator2) &&
            !(patch_.oscillator1==Waveform::saw && patch_.ti2HyperSaw[0]) &&
            !(patch_.oscillator2==Waveform::saw && patch_.ti2HyperSaw[1]);
        const bool useRawKeyfollow=patch_.ti2PitchControls && ti2ClassicKeyfollow_.value_or(importedClassicKeyfollow);
        const auto sourceKeyfollow=[&](unsigned source) {
            if(!useRawKeyfollow)return 0.0;
            return ti2::classicKeyfollowSemitones(patch_.ti2KeyfollowRaw[source],unsigned(voice.note));
        };
        const auto keyfollowGlide=[&](unsigned source) {
            return mod.glide * ti2::classicKeyfollowCorrection(patch_.ti2KeyfollowRaw[source]) / 524288.0;
        };
        const double glideFollow1=useRawKeyfollow ? keyfollowGlide(0) : 0.;
        const double glideFollow2=useRawKeyfollow ? keyfollowGlide(1) : 0.;
        // Source-local transpose/keyfollow factors are invariant across unison
        // lanes. Keep each original expression and multiply in the same order.
        const double sourcePitch1=sourcePitchRatio(0,(c[osc1Transpose]+sourceKeyfollow(0)+glideFollow1) / 12.0);
        const double sourcePitch2=sourcePitchRatio(1,(c[osc2Transpose]+sourceKeyfollow(1)+glideFollow2) / 12.0 + c[detune] / 1200.0);
        const double sourcePitch3=sourcePitchRatio(2,c[osc3Transpose] / 12.0 + c[osc3Detune] / 1200.0);
        std::array<double,3> pitchOffsets{}, pitchFactors{{1.,1.,1.}};
        const bool hardSync=patch_.oscillatorSync && oscillator2AcceptsHardSync(patch_) &&
            !nativeWavePhase(1,patch_.oscillator2);
        const double fixedOsc2Pitch = filterEnv * tiOsc2FilterPitchSemitones_;
        if (mod.tiOffsets || fixedOsc2Pitch != 0.) for (unsigned source = 0; source < 3; ++source) {
            pitchOffsets[source] = std::clamp(mod.pitchFor(source, filterEnv), -48., 48.);
            if (source == 1) pitchOffsets[source] += fixedOsc2Pitch;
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
        const auto secondWave=patch_.oscillator2;
        const bool ordinarySecond=classicPitchWave(secondWave);
        const bool hyperSaw2=patch_.ti2HyperSaw[1] && secondWave==Waveform::saw;
        const bool wavePhase2=nativeWavePhase(1,secondWave);
        const bool plainWave2=wavePhase2 && !patch_.ti2WavePWM[1] && !patch_.ti2GrainMode[1];
        const bool highFineProfile=ti2HighFinePitch_==true;
        const bool nativeWaveFine=ti2HighFinePitch_!=false && plainWave2 && patch_.ti2OriginalParameters.present &&
            !tiInitialPhaseRouted_ && !hyperSaw1ReceivesCommonSync(patch_) &&
            count==1 && c[staticFineBlend]==1. && c[detune]==patch_.detuneCents &&
            pitchOffsets[1]==0. && patch_.ti2WaveFmAmount==0 && waveFmAmount(1,&mod)==0 &&
            ti2OscillatorsLoaded_ && ti2Oscillators_.hasRawPitch &&
            ti2::fineDetuneCoefficientFromValidatedTables(ti2Oscillators_,patch_.ti2FineRaw)>0x300000;
        const bool nativeHyperFine=hyperSaw2 && patch_.ti2FineRaw;
        const bool explicitFineProfile=ti2ClassicKeyfollow_==true &&
            ((highFineProfile && (plainWave2 || hyperSaw2)) || (ti2FineBase_ && (wavePhase2 || hyperSaw2)));
        const bool fineGeometry=sampleRate_==48000 &&
            count==1 && !patch_.ti2ClassicCoupled && !hardSync && patch_.fmMode==FmMode::off && c[fmDepth]==0;
        const bool classicStaticFine=ordinarySecond && !patch_.ti2HyperSaw[1] &&
            c[staticFineBlend]>0 && count==1 && !patch_.ti2ClassicCoupled && !hardSync &&
            patch_.fmMode==FmMode::off && c[fmDepth]==0 &&
            !ti2ClassicPitch_ && !highFineProfile;
        for (std::size_t index = renderLane_<count?renderLane_:0; index < (renderLane_<count?renderLane_+1:count); ++index) {
            auto& lane = voice.lanes[index];
            lane.source1CycleFraction=false;
            const double position=lanePosition(index);
            const double frequency=base*detuneRatios.ratios[index];
            lane.dt1 = frequency * sourcePitch1;
            lane.dt2 = frequency * sourcePitch2;
            lane.dt3 = frequency * sourcePitch3;
            lane.preparedPitch.fill(ti2::unpreparedOscillatorPitch);lane.rawPitchReady=false;
            const std::array<bool,2> preparedSources{{
                nativeWavePhase(0,patch_.oscillator1)||(patch_.ti2HyperSaw[0]&&patch_.oscillator1==Waveform::saw),
                (wavePhase2||hyperSaw2)&&patch_.ti2FineRaw==0&&std::abs(c[detune])<1e-12}};
            const bool fixedWaveFine=nativeWaveFine && lane.initialPhaseWord!=0;
            const bool fineCandidate=fineGeometry && (fixedWaveFine || nativeHyperFine || explicitFineProfile);
            bool rawSecondPitchApplied=false;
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
                        guards.rate=unsigned(sampleRate_);guards.lanes=unsigned(count);guards.fmRaw=patch_.oscillator2==Waveform::wavetable?patch_.ti2WaveFmAmount:0;guards.syncRaw=hardSync;
                        // A settled MPC normalized parameter can differ from
                        // the imported cents by float roundoff. The existing
                        // Fine carrier identifies that case before conversion.
                        if(fixedWaveFine)guards.nativeDetune=100.*patch_.ti2FineRaw/127.;
                        ti2::RawPitchFrame next;
                        const bool prepared=(ti2FineBase_ || nativeHyperFine)?
                            ti2::prepareRawFinePitchWithD(ti2Oscillators_,input,guards,0,next):
                            ti2::prepareHighFine(ti2Oscillators_,input,guards,next);
                        if(prepared){frame=next;finePrepared=true;}
                    }
                    const std::array<bool,2> effective{{preparedSources[0],preparedSources[1]||finePrepared}};
                    for(unsigned i=0;i<2;++i)if(effective[i] && pitchOffsets[i] == 0.)lane.preparedPitch[i]=frame.advanced[i];
                    if(effective[0])lane.dt1=ti2::oscillatorPitch(ti2Oscillators_,frame.advanced[0],ti2Oscillators_.rateOffset)/16777216.0;
                    if(effective[1]) {
                        lane.dt2=ti2::oscillatorPitch(ti2Oscillators_,frame.advanced[1],ti2Oscillators_.rateOffset)/16777216.0;
                        rawSecondPitchApplied=true;
                    }
                    lane.rawPitchReady=effective[0]||effective[1];
                }
            }
            // Apply the recovered static Fine interval to the relative pitch
            // of an ordinary Classic oscillator, retaining existing bend and
            // pitch modulation. The lower-Fine drift supplier is separate.
            if (!rawSecondPitchApplied && (nativeHyperFine || classicStaticFine) && patch_.ti2PitchControls &&
                ti2OscillatorsLoaded_ && ti2Oscillators_.hasRawPitch && sampleRate_==48000) {
                ti2::RawPitchInputs fine;
                fine.note=unsigned(voice.note);
                fine.transposeWord=ti2::rawTransposeWord(patch_.ti2TransposeRaw);
                fine.allocationWord=lane.allocationPhase;
                for(unsigned source=0;source<2;++source) {
                    fine.coarse[source]=patch_.ti2CoarseRaw[source];
                    fine.keyfollow[source]=patch_.ti2KeyfollowRaw[source];
                }
                ti2::HighFineGuards guards;
                guards.fineRaw=patch_.ti2FineRaw;
                guards.nativeDetune=classicStaticFine ? 100.*patch_.ti2FineRaw/127. : c[detune];
                double ratio=1.0;
                if(ti2::classicFineBasePitchRatio(ti2Oscillators_,fine,guards,ratio)) {
                    lane.dt2*=classicStaticFine && c[staticFineBlend]<1.0 ?
                        std::pow(ratio,c[staticFineBlend]) : ratio;
                }
            }
            if(ti2ClassicPitch_&&ti2ClassicKeyfollow_==true&&patch_.ti2PitchControls&&
               ti2OscillatorsLoaded_&&sampleRate_==48000&&count==1&&!patch_.ti2ClassicCoupled) {
                ti2::ClassicBasePitchInputs input;input.note=unsigned(voice.note);
                input.transpose=patch_.ti2TransposeRaw;input.allocationWord=lane.allocationPhase;
                const auto corrected=[&](unsigned source,Waveform wave,double& increment) {
                    if(!classicPitchWave(wave)||patch_.ti2HyperSaw[source])return;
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
                       patch_.fmMode==FmMode::off&&!tiClassicFm_&&!hardSync&&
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
                    if(source==1&&(highFineProfile||ti2FineBase_)&&!hardSync&&patch_.fmMode==FmMode::off&&c[fmDepth]==0) {
                        ti2::RawPitchInputs fine;fine.note=unsigned(voice.note);fine.allocationWord=lane.allocationPhase;fine.transposeWord=ti2::rawTransposeWord(patch_.ti2TransposeRaw);fine.unisonDetune=patch_.ti2UnisonDetuneRaw;
                        for(unsigned i=0;i<2;++i){fine.coarse[i]=patch_.ti2CoarseRaw[i];fine.keyfollow[i]=patch_.ti2KeyfollowRaw[i];}
                        fine.commonOffset=c[bend]+(std::clamp(mod.pitch,-48.0,48.0) + mod.glide);
                        fine.sourceOffset[0]=c[osc1Transpose]-(int(patch_.ti2CoarseRaw[0])-64)-(int(patch_.ti2TransposeRaw)-64);
                        fine.sourceOffset[1]=c[osc2Transpose]-(int(patch_.ti2CoarseRaw[1])-64)-(int(patch_.ti2TransposeRaw)-64);
                        ti2::HighFineGuards guards;guards.fineRaw=patch_.ti2FineRaw;guards.nativeDetune=c[detune];guards.rate=unsigned(sampleRate_);guards.lanes=unsigned(count);guards.fmRaw=patch_.oscillator2==Waveform::wavetable?patch_.ti2WaveFmAmount:0;guards.syncRaw=hardSync;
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
                    if(useRecoveredFilter(patch_,which)) {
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
            const double voicePan = c[pan] + mod.pan;
            if(splitFiltersForVoice) {
                const bool recoveredPan = usesRecoveredSplitPan(patch_);
                const double panPosition = std::clamp(voicePan + (recoveredPan ? 0.0 : position * spread), -1.0, 1.0);
                constexpr int32_t panCenter=0x50c49c;
                // Ordinary TI Split applies opposite twice-Spread offsets to
                // the two filter outputs, independent of the unison lane index.
                const double panOffset = patch_.ti2OscillatorMix ?
                    ti2::rawPanWord(patch_.ti2PanRaw)/8388608.0-(int(patch_.ti2PanRaw)-64)/64.0 : 0.0;
                const auto basePan=int32_t(std::llround(std::clamp(panPosition+panOffset,-1.0,0x7fffff/8388608.0)*8388608.0));
                const auto spreadWord = recoveredPan ? int32_t(std::llround(spread * 8388608.0)) : 0x400000;
                const int32_t splitIndex = recoveredPan ? 0x800000 : 0x200000;
                const auto firstPan=ti2::unisonPan(basePan,spreadWord,-splitIndex);
                const auto secondPan=ti2::unisonPan(basePan,spreadWord,splitIndex);
                const auto indexWord=ti2::rawUnisonIndex(unsigned(count),unsigned(index));
                const double taper=patch_.ti2UnisonMix ? ti2::unisonAmplitude(int64_t{0x400000}*(int64_t{1}<<24),indexWord)/4194304.0 : 1.0;
                lane.panLeft=taper*firstPan.left/panCenter;
                lane.panRight=taper*firstPan.right/panCenter;
                lane.splitPan2={taper*secondPan.left/panCenter,taper*secondPan.right/panCenter};
            } else if(patch_.ti2UnisonMix || (count==1 && patch_.ti2OscillatorMix && patch_.ti2PitchControls)) {
                // TI Panorama precedes the stereo mixer for a single lane too.
                // A free oscillator phase does not change the pan curve.
                const auto sat=[](int64_t word){return int32_t(std::clamp(word,int64_t{-0x800000},int64_t{0x7fffff}));};
                const auto indexWord=ti2::rawUnisonIndex(unsigned(count),unsigned(index));
                const double savedPan=(int(patch_.ti2PanRaw)-64)/64.0;
                // Expand the saved right endpoint without retaining its bias after an edit.
                const bool originalPan=patch_.ti2UnisonMix || patch_.pan==savedPan;
                const auto panWord=originalPan?ti2::rawPanWord(patch_.ti2PanRaw):0;
                const auto basePan=sat(panWord+std::llround((voicePan-(originalPan?savedPan:0.))*8388608.0));
                const auto spreadWord=sat(int64_t(patch_.ti2UnisonSpreadRaw)*66052+std::llround((spread-patch_.ti2UnisonSpreadRaw/127.0)*8388608.0));
                const auto p=ti2::unisonPan(basePan,spreadWord,indexWord);
                const auto taper=ti2::unisonAmplitude(int64_t{0x400000}*(int64_t{1}<<24),indexWord)/4194304.0;
                // Relative to the existing mono volume adapter. Full envelope,
                // coefficient ramps, source cursors and bus quantization are not
                // replaced by this component-level experimental connection.
                lane.panLeft=taper*p.left/0x50c49c;lane.panRight=taper*p.right/0x50c49c;
            } else {
                const double panPosition = std::clamp(voicePan + position * spread, -1.0, 1.0);
                lane.panLeft = std::sqrt(1.0 - panPosition); lane.panRight = std::sqrt(1.0 + panPosition);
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
        case EventType::midiController:
            if(event.note>=0 && event.note<=127 && std::isfinite(event.value) &&
               event.value>=0 && event.value<=127 && event.value==std::floor(event.value))
                midiControllerByte(unsigned(event.note),unsigned(event.value));
            break;
        default: break;
        }
    }
    bool fineDriftScopeSupported() const noexcept {
        const auto wave=patch_.oscillator2;
        const bool ordinary=wave==Waveform::sine||wave==Waveform::saw||wave==Waveform::pulse||wave==Waveform::classic;
        const auto expected1=(int(patch_.ti2CoarseRaw[0])-64)+(int(patch_.ti2TransposeRaw)-64);
        const auto expected2=(int(patch_.ti2CoarseRaw[1])-64)+(int(patch_.ti2TransposeRaw)-64);
        return sampleRate_==48000 && ti2OscillatorsLoaded_ && ti2ClassicPitch_ && ti2ClassicKeyfollow_==true &&
            patch_.ti2PitchControls && ordinary && !patch_.ti2HyperSaw[1] && !patch_.ti2ClassicCoupled &&
            patch_.unison==UnisonCount::one && patch_.oscillatorMix==1 && patch_.subLevel==0 &&
            patch_.noiseLevel==0 && patch_.oscillator3Level==0 &&
            patch_.oscillator3Routing!=Oscillator3Routing::slave && patch_.ringModLevel==0 &&
            patch_.fmMode==FmMode::off && patch_.fmAmount==0 && !tiClassicFm_ && !patch_.oscillatorSync &&
            !patch_.classicKeyFollowOverride[0] && !patch_.classicKeyFollowOverride[1] &&
            patch_.classicWaveBlends[0]==0 && patch_.classicWaveBlends[1]==0 &&
            patch_.oscillator1Semitones==expected1 && patch_.oscillator2Semitones==expected2 &&
            std::abs(patch_.detuneCents-100.0*patch_.ti2FineRaw/127.0)<1e-10 && modulationCount_==0 && !portableFixedLfoActive_ &&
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
    ti2::PerformanceMatrixSlots tiControllerSlots_{{}};
    ti2::PatchVolumeMatrixTarget tiPatchVolumeTarget_{};
    std::int32_t tiLfo1FilterGainDepth_=0;
    std::int32_t tiLfo2PatchVolumeDepth_=0,tiLfo2PatchVolumeReference_=0;
    unsigned tiLfo2PatchVolumeRampRemaining_=0;
    double tiLfo2PatchVolumeGain_=0.,tiLfo2PatchVolumeTarget_=0.,tiLfo2PatchVolumeGainStep_=0.;
    std::array<bool, 3> tiLfoNeeded_{}, tiLfoRateModulated_{};
    std::array<std::uint8_t, 18> tiMatrixRoutes_{};
    unsigned tiMatrixRouteCount_ = 0, tiLegacyEffectModules_ = 0;
    bool tiDistortionMixRouted_ = false;
    bool tiRoutingActive_ = false, tiEffectRoutes_ = false, tiArpRoutes_ = false, arpMatrixSourceUsed_=false;
    bool tiAmpTargets_ = false, tiFilterEnvTargets_ = false, tiPortamento_ = false, tiNoiseColor_ = false;
    bool tiInitialPhaseRouted_=false;
    bool tiUnisonPhaseRouted_=false;
    unsigned renderLane_=maxUnisonVoicesPerNote;
    std::array<std::array<Lfo,3>,maxUnisonVoicesPerNote-1> linkedGlobalLfos_{};
    std::array<std::array<double,3>,maxUnisonVoicesPerNote> linkedGlobalValues_{};
    double linkedGlobalOffset_=0.;
    bool linkedGlobalReady_=false;
    unsigned linkedGlobalCount_=1;
    bool tiPunch_ = false, tiFmDepths_ = false, tiClassicFm_ = false;
    double tiOsc2FilterPitchSemitones_ = 0., tiVelocityPulseWidth_ = 0., tiLfo2PanDepth_ = 0.;
    std::array<double,2> preparedClassicLfoRateScale_{{1.,1.}};
    std::array<std::array<double,128>,2> preparedClassicLfoKeyRatio_{};
    double tiLfo1ClassicWidthDepth_=0.,tiLfo2ClassicShapeDepth_=0.,tiLfo3ClassicPitchDepth_=0.,preparedLfo3Rate_=0.;
    HeldKeys heldKeys_;
    std::size_t previousVoice_ = std::numeric_limits<std::size_t>::max();
    double previousNotePitch_ = -1.;
    double midiBendValue_ = 0.;
    double channelVolumeInput_=1.;
    std::array<bool, 2> lfoOutputNeeded_{{false,false}};
    std::array<Smoother, controlCount> controls_{};
    std::array<double, controlCount> settledControls_{};
    bool controlsSettled_=false;
    unsigned sourcePhaseRoutingMask_=0,nativeWavePhaseMask_=0;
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
    std::optional<bool> ti2ClassicKeyfollow_;
    bool ti2ClassicPitch_=false;
    bool ti2ClassicCyclePitch_=false;
    bool ti2ClassicCycleShapes_=false;
    bool ti2FineBase_=false;
    std::optional<bool> ti2HighFinePitch_;
    std::optional<bool> ti2ResidentWave_;
    bool ti2OscillatorsLoaded_=false;
    // A copied native worker is not another owner of the original Single graph.
    // Keep its explicit word binding empty; setup must supply its own original
    // rings/visits. Moving an Engine transfers that binding intact.
    struct TI2CompiledSourceEpoch {
        std::uint64_t value=1;
        TI2CompiledSourceEpoch()=default;
        TI2CompiledSourceEpoch(const TI2CompiledSourceEpoch&) noexcept {}
        TI2CompiledSourceEpoch& operator=(const TI2CompiledSourceEpoch& other) noexcept {
            if(this!=&other)++value;
            return *this;
        }
    } ti2CompiledSourceEpoch_;
    struct TI2WordBusOwner {
        std::unique_ptr<TI2WordBus> bus;
        TI2WordBusOwner()=default;
        TI2WordBusOwner(const TI2WordBusOwner&) noexcept {}
        TI2WordBusOwner& operator=(const TI2WordBusOwner& other) noexcept {
            if(this!=&other)bus.reset();
            return *this;
        }
        TI2WordBusOwner(TI2WordBusOwner&&) noexcept=default;
        TI2WordBusOwner& operator=(TI2WordBusOwner&&) noexcept=default;
        TI2WordBusOwner& operator=(std::unique_ptr<TI2WordBus> value) noexcept {
            bus=std::move(value);return *this;
        }
        explicit operator bool()const noexcept {return bool(bus);}
        TI2WordBus* operator->() noexcept {return bus.get();}
        const TI2WordBus* operator->()const noexcept {return bus.get();}
    } ti2WordBus_;
    ti2::word_output::PendingEngineVector ti2PendingWordOutput_;
    ti2::WaveLibrary ti2Waves_;
    bool ti2WavesLoaded_=false;
    std::array<std::uint8_t,100> waveWarmupFrames_{};
    std::array<bool,100> waveReadThisFrame_{};
    std::array<unsigned,100> wavePending_{};
    unsigned wavePendingCount_=0;
    const WavetableLibrary* wavetables_ = nullptr;
    const ClassicWaveLibrary* classicWaves_ = nullptr;
    WavetableBackend wavetableBackend_=WavetableBackend::scalar;
    static constexpr std::size_t modulationRouteCapacity=ModMatrix{}.size()*ModMatrixSlot{}.targets.size();
    struct PreparedMatrixRoute {
        ModSource source=ModSource::none;
        ModDestination destination=ModDestination::none;
        double amount=0.;
    };
    std::array<PreparedMatrixRoute,modulationRouteCapacity> modulationRoutes_{};
    struct PreparedModDestination {
        double Modulation::*scalar=nullptr;
        std::array<double,3> Modulation::*vector=nullptr;
        std::size_t index=0;
    };
    std::array<PreparedModDestination,modulationRouteCapacity> modulationDestinations_{};

    // Keep the total for scope/admission guards, including control-only plans.
    std::size_t modulationCount_ = 0, modulationAudioCount_ = 0;
    PortableLfoDepths portableLfoDepths_{};
    bool portableFixedLfoActive_ = false;
    Patch patch_;
    ti2_control_runtime::Runtime controlRuntime_;
    // A copied native worker cannot fork the executing DSP's control queue.
    // An explicit Engine move transfers it; fresh setup binds a copied worker.
    struct TI2CanonicalControlBinding {
        std::optional<ti2::live_controls::CanonicalOwner> owner;
        std::optional<ti2::canonical_source_init::VoiceOwner<>> source;
        TI2CanonicalControlBinding()=default;
        TI2CanonicalControlBinding(const TI2CanonicalControlBinding&)noexcept {}
        TI2CanonicalControlBinding& operator=(const TI2CanonicalControlBinding& other)noexcept {
            if(this!=&other)reset();return *this;
        }
        TI2CanonicalControlBinding(TI2CanonicalControlBinding&& other)noexcept:
            owner(std::move(other.owner)),source(std::move(other.source)){other.reset();}
        TI2CanonicalControlBinding& operator=(TI2CanonicalControlBinding&& other)noexcept {
            if(this!=&other){owner=std::move(other.owner);source=std::move(other.source);other.reset();}return *this;
        }
        TI2CanonicalControlBinding& operator=(const ti2::live_controls::CanonicalOwner& next)noexcept {owner=next;return *this;}
        explicit operator bool()const noexcept{return bool(owner);}
        ti2::live_controls::CanonicalOwner* operator->()noexcept{return &*owner;}
        const ti2::live_controls::CanonicalOwner* operator->()const noexcept{return &*owner;}
        ti2::live_controls::CanonicalOwner& operator*()noexcept{return *owner;}
        const ti2::live_controls::CanonicalOwner& operator*()const noexcept{return *owner;}
        void reset()noexcept{owner.reset();source.reset();}
    } ti2CanonicalControls_;
    bool ti2ControlExternal_=false;
    double sampleRate_ = 48000.0, tempo_ = 120.0, tailDecay_ = 0.99;
    bool sustain_ = false;
    VoiceSteal voiceStealPending_ = VoiceSteal::none;
    std::uint64_t serial_ = 0;
    // Experimental: enable explicitly at setup after qualifying the workload.
    // Keep the shipping policy scalar while callback extremes remain mixed.
    bool pairedFilterProcessing_=false;
    bool neonVoiceBatching_=false;
    bool sharedUnisonFilter_=false,adaptivePolyphony_=false;
    VoiceLimit voiceLimit_=VoiceLimit::adaptiveOnly;
    unsigned patchComplexity_=1;
    std::size_t adaptiveNoteLimit_=maxPolyphonicNotes;
};
} // namespace virion
