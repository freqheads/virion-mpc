#pragma once
#include "patch.hpp"
#include "ti2_analog_boost.hpp"
#include "ti2_character_bus.hpp"
#include "ti2_character_runtime.hpp"
#include "effects_common.hpp"
#include "extended_effects.hpp"
#include "ti2_classic_chorus.hpp"
#include "ti2_distortion.hpp"
#include "ti2_distortion_common_runtime.hpp"
#include "ti2_distortion_rate_runtime.hpp"
#include "ti2_distortion_legacy_rate_runtime.hpp"
#include "ti2_distortion_legacy_common_runtime.hpp"
#include "ti2_distortion_primary_runtime.hpp"
#include "ti2_distortion_wave_runtime.hpp"
#include "ti2_distortion_spice_runtime.hpp"
#include "ti2_equalizer_controls.hpp"
#include "ti2_phaser_runtime.hpp"
#include "ti2_equalizer_runtime.hpp"
#include "ti2_room_reverb.hpp"
#include "ti2_classic_delay_static_runtime.hpp"

namespace virion {
// Shared native effect bus, including recovered TI2 and legacy processors.
class Effects : public EffectWork {
    static constexpr std::array<unsigned, 31> matrixDestinations_{{
        62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 78, 81, 92, 95, 96,
        102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 117, 118, 119, 127
    }};
public:
    using TIMatrixValues = std::array<double, matrixDestinations_.size()>;
    const ti2::classic_delay::StaticRuntime& ti2StaticClassicDelayRuntime()const noexcept {return staticDelay_;}
    static std::array<ExtendedEffects::EqualizerSection,3> baseEqualizerCoefficients(
        const Patch& patch,double rate,const ti2::equalizer::Tables* tables=nullptr) {
        const auto settings=sanitized(patch.effects);
        if(settings.ti2EqualizerRawValid) {
            // Display the original processor's small-signal transfer. Word
            // rounding and saturation remain audio-only operations. Missing
            // native resources never select the legacy coefficient designer.
            std::array<ExtendedEffects::EqualizerSection,3> bands{};
            if(!ti2::equalizer::enabledBands(settings) || !tables || !tables->valid() || rate!=48000.)return bands;
            ti2::equalizer::State state{};
            state.X(0x37)=state.Y(0x37)=state.Y(0x3d)=0x400000;
            ti2::classic_eq_phaser::WriteJournal writes;
            for(unsigned axis=0;axis<7;++axis)
                if(ti2::classic_eq_phaser::receive(state,tables->original,
                    ti2::equalizer::parameterOrdinals[axis],
                    std::int32_t(ti2::equalizer::processingParameter(settings,axis)*65536u),writes)!=
                    ti2::classic_eq_phaser::Status::applied)return bands;
            const auto plan=ti2::equalizer::prepare(state,tables->original,tables->rateOffset,true);
            if(!plan)return bands;
            constexpr double scale=4194304.;
            if(plan->middle) {
                const auto& c=*plan->middle;
                bands[1]={c.b0/scale,c.b1/scale,c.b2/scale,-c.f1/scale,-c.f2/scale};
            }
            for(unsigned high=0;high<2;++high)if(plan->shelves[high]) {
                const auto& c=*plan->shelves[high];
                bands[high?2:0]={c.b0/scale,c.b1/scale,0,-c.feedback/scale,0};
            }
            if(plan->scratch.gainXF>0x4000) {
                const auto gain=plan->scratch.gainXF/16384.;
                bands[0].b0*=gain;bands[0].b1*=gain;bands[0].b2*=gain;
            }
            return bands;
        }
        const bool tiEqualizer=patch.tiModulation.enabled && !settings.expanded;
        return ExtendedEffects::equalizerCoefficients(equalizerSettings(settings,rate,tiEqualizer),rate,tiEqualizer);
    }
    bool setTI2CommonDistortionTables(const ti2::distortion_classic_word::CommonTables* tables) {
        return nativeCommonDistortion_.setTables(tables);
    }
    const ti2::distortion_classic_word::CommonTables* ti2CommonDistortionTables()const noexcept {
        return nativeCommonDistortion_.tables();
    }
    bool supportsTI2CommonDistortion(const EffectsSettings& fx)const noexcept {
        return nativeCommonDistortion_.supports(fx,researchModels_);
    }
    bool ti2CommonDistortionStarted()const noexcept{return nativeCommonDistortion_.started();}
    const ti2::distortion_classic_word::CommonRuntime& ti2CommonDistortionRuntime()const noexcept{return nativeCommonDistortion_;}
    bool setTI2ModernReducerTables(const ti2::distortion_rate_word::ModernTables* tables) {
        return nativeModernReducers_.setTables(tables);
    }
    const ti2::distortion_rate_word::ModernTables* ti2ModernReducerTables()const noexcept {
        return nativeModernReducers_.tables();
    }
    bool supportsTI2ModernReducers(const EffectsSettings& settings)const noexcept {
        return nativeModernReducers_.supports(settings,researchModels_);
    }
    bool ti2ModernReducersStarted()const noexcept{return nativeModernReducers_.started();}
    bool setTI2LegacyReducerTables(const ti2::distortion_rate_word::LegacyTables* tables) {
        if(!nativeLegacyReducers_.setTables(tables))return false;
        // The resource also owns the original shared live48kHz X484B5 word.
        // Classic Delay's moving reader must not substitute a static rate.
        return staticDelay_.setRetuneRate(tables?std::optional<std::int32_t>{tables->rateScale}:std::nullopt);
    }
    const ti2::distortion_rate_word::LegacyTables* ti2LegacyReducerTables()const noexcept {
        return nativeLegacyReducers_.tables();
    }
    bool supportsTI2LegacyReducers(const EffectsSettings& settings)const noexcept {
        return nativeLegacyReducers_.supports(settings,researchModels_);
    }
    bool ti2LegacyReducersStarted()const noexcept{return nativeLegacyReducers_.started();}
    bool setTI2LegacyCommonDistortionTables(const ti2::distortion_classic_word::LegacyCommonTables* tables) {
        return nativeLegacyCommonDistortion_.setTables(tables);
    }
    const ti2::distortion_classic_word::LegacyCommonTables* ti2LegacyCommonDistortionTables()const noexcept {
        return nativeLegacyCommonDistortion_.tables();
    }
    bool supportsTI2LegacyCommonDistortion(const EffectsSettings& settings)const noexcept {
        return nativeLegacyCommonDistortion_.supports(settings,researchModels_);
    }
    bool ti2LegacyCommonDistortionStarted()const noexcept{return nativeLegacyCommonDistortion_.started();}
    bool setTI2PrimaryDistortionTables(const ti2::distortion_classic_word::PrimaryTables* tables) {
        std::optional<ti2::distortion_classic_word::WaveShaperTables> wave;
        if(tables&&waveAtlas_&&waveAtlas_->hasParallelShaper) {
            wave=ti2::distortion_classic_word::WaveShaperTables::bind(*tables,*waveAtlas_);
            if(!wave)return false;
        }
        auto primary=nativePrimaryDistortion_;auto nextWave=nativeWaveShaper_;
        if(!primary.setTables(tables)||!nextWave.setTables(wave?&*wave:nullptr))return false;
        nativePrimaryDistortion_=std::move(primary);nativeWaveShaper_=std::move(nextWave);return true;
    }
    const ti2::distortion_classic_word::PrimaryTables* ti2PrimaryDistortionTables()const noexcept {
        return nativePrimaryDistortion_.tables();
    }
    bool supportsTI2PrimaryDistortion(const EffectsSettings& settings)const noexcept {
        return nativePrimaryDistortion_.supports(settings,researchModels_);
    }
    bool ti2PrimaryDistortionStarted()const noexcept{return nativePrimaryDistortion_.started();}
    bool ti2PrimaryDryWithoutCurves(const EffectsSettings& settings)const noexcept{return nativePrimaryDistortion_.canRunDryWithoutCurves(settings);}
    bool ti2PrimaryUsableTables(const EffectsSettings& settings)const noexcept{return nativePrimaryDistortion_.usableTables(settings,researchModels_);}
    bool ti2PrimaryWetState()const noexcept{return nativePrimaryDistortion_.started()&&!nativePrimaryDistortion_.eliminatedWetBranch();}
    bool supportsTI2WaveShaperDistortion(const EffectsSettings& settings)const noexcept {
        return nativeWaveShaper_.supports(settings,researchModels_);
    }
    bool ti2WaveShaperDistortionStarted()const noexcept{return nativeWaveShaper_.started();}
    bool setTI2SpiceDistortionTables(const ti2::distortion_spice_word::Tables* tables) {
        return nativeSpiceDistortion_.setTables(tables);
    }
    const ti2::distortion_spice_word::Tables* ti2SpiceDistortionTables()const noexcept {
        return nativeSpiceDistortion_.tables();
    }
    bool supportsTI2SpiceDistortion(const EffectsSettings& settings)const noexcept {
        return nativeSpiceDistortion_.supports(settings,researchModels_);
    }
    bool ti2SpiceDistortionStarted()const noexcept{return nativeSpiceDistortion_.started();}
    void setTI2PhaserTables(const ti2_phaser::words::Tables* tables) noexcept {
        phaser_.setTables(tables);
        phaser_.setBase(baseSettings_,expanded_,researchModels_);
        phaser_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & phaserModule)!=0,arpPhaserFrequencyDeltaQ16_);
    }
    bool hasTI2PhaserTables()const noexcept {return phaser_.configured();}
    const ti2_phaser::words::Tables* ti2PhaserTables()const noexcept {return phaser_.tables();}
    bool ti2PhaserAllocated()const noexcept {return phaser_.allocated();}
    bool setTI2EqualizerTables(const ti2::equalizer::Tables* tables)noexcept {
        if(!equalizer_.setTables(tables))return false;
        equalizer_.setBase(baseSettings_,researchModels_);
        equalizer_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & eqModule)!=0);
        return true;
    }
    bool hasTI2EqualizerTables()const noexcept{return equalizer_.configured();}
    const ti2::equalizer::Tables* ti2EqualizerTables()const noexcept{return equalizer_.tables();}
    bool ti2EqualizerStarted()const noexcept{return equalizer_.started();}
    bool supportsTI2Equalizer(const EffectsSettings& settings)const noexcept{return equalizer_.supports(settings);}
    bool setTI2AnalogBoostResource(ti2::AnalogBoost::Resource resource) noexcept {
        if(!analogBoost_.setResource(std::move(resource)))return false;
        configureAnalogBoost();
        return true;
    }
    bool setTI2AnalogBoostWordResource(const ti2::analog_boost_word::Resources* resource)noexcept {
        return nativeCharacter_.setAnalogResource(resource);
    }
    const ti2::analog_boost_word::Resources* ti2AnalogBoostWordResource()const noexcept {
        return nativeCharacter_.analogResource();
    }
    bool ti2AnalogBoostStarted()const noexcept{return nativeCharacter_.analogStarted();}
    bool setTI2CharacterTables(const ti2::character::Tables* tables) {
        if(tables&&!tables->valid())return false;
        ti2::character::Effect::Resource profiles;
        if(tables) {
            auto value=std::make_shared<ti2::character::EffectResources>();
            value->fixed=tables->fixed;value->widener=tables->widener;value->speaker=tables->speaker;
            profiles=std::move(value);
        }
        if(!nativeCharacter_.setTables(tables))return false;
        return character_.setResource(std::move(profiles));
    }
    bool setTI2CharacterResource(ti2::character::Effect::Resource resource)noexcept {
        if(resource&&!resource->valid())return false;
        if(!nativeCharacter_.setProfileResource(resource))return false;
        return character_.setResource(std::move(resource));
    }
    const ti2::character::Effect::Resource& ti2CharacterResource()const noexcept{return character_.resource();}
    using TI2CharacterStatus=ti2::character::Effect::Status;
    TI2CharacterStatus ti2CharacterStatus()const noexcept {
        if(!baseSettings_.ti2CharacterRawValid)return character_.status();
        if(!baseSettings_.characterType)return TI2CharacterStatus::notSelected;
        if(!ti2::character::coordinatesSupported(baseSettings_))return TI2CharacterStatus::failed;
        if(rate_!=44100.&&rate_!=48000.)return TI2CharacterStatus::unsupportedRate;
        if(researchModels_)return TI2CharacterStatus::unsupportedProfile;
        return nativeCharacter_.supports(baseSettings_)?TI2CharacterStatus::ready:TI2CharacterStatus::missingResource;
    }
    const ti2::character::Tables* ti2CharacterTables()const noexcept{return nativeCharacter_.tables();}
    bool ti2CharacterStarted()const noexcept{return nativeCharacter_.started();}
    bool supportsTI2Character(const EffectsSettings& settings)const noexcept{return nativeCharacter_.supports(settings);}
    // Legacy component-only resource API. Native raw controls use the complete
    // Character tables above; ready reports bus readiness, not original
    // allocation, scheduler or selector/program lifecycle parity.
    bool setTI2FixedCharacterResource(const ti2::character::FixedCoefficientBank& bank) noexcept {
        return character_.setFixedResource(bank);
    }
    using TI2FixedCharacterStatus=TI2CharacterStatus;
    TI2FixedCharacterStatus ti2FixedCharacterStatus()const noexcept {
        return ti2::character::fixedTopology(baseSettings_.characterType)?ti2CharacterStatus():TI2CharacterStatus::notSelected;
    }
    // Instance-only research profile. New whole-chain models remain opt-in
    // while their full-preset fidelity and stage placement are investigated.
    void setTI2ResearchModels(bool enabled) {
        if(researchModels_==enabled)return;
        const auto settings=baseSettings_;const auto tempo=tempo_;const bool imported=importedTI_;
        researchModels_=enabled;
        // Setup only: changing the experimental topology can resize histories.
        prepare(rate_);setSettings(settings,tempo,true,imported);
    }
    bool ti2ResearchModels()const{return researchModels_;}
    void prepare(double rate) {
        rate_ = bounded(rate, 8000.0, 192000.0, 48000.0);
        for (auto& line : chorus_) line.prepare(static_cast<std::size_t>(rate_ * (researchModels_?.08:.04)) + 4);
        for (auto& line : delay_) line.prepare(static_cast<std::size_t>(rate_ * (researchModels_?8.:2.)) + 4);
        for(std::size_t channel=0;channel<2;++channel) {
            for(std::size_t i=0;i<4;++i) {
                combLength_[channel][i]=std::round(rate_*(combSeconds_[i]+channel*.00079));
                comb_[channel][i].prepare(std::size_t(combLength_[channel][i])+4);
            }
            for(std::size_t i=0;i<2;++i) {
                allpassLength_[channel][i]=std::round(rate_*(allpassSeconds_[i]+channel*.00031));
                allpass_[channel][i].prepare(std::size_t(allpassLength_[channel][i])+4);
            }
        }
        for (auto& value : controls_) value.prepare(rate_);
        extended_.prepare(rate_);
        character_.prepare(rate_);
        tiDistortion_.prepare(rate_);
        nativeCommonDistortion_.prepare(rate_);
        nativeModernReducers_.prepare(rate_);
        nativeLegacyReducers_.prepare(rate_);
        nativeLegacyCommonDistortion_.prepare(rate_);
        nativePrimaryDistortion_.prepare(rate_);
        nativeWaveShaper_.prepare(rate_);
        nativeSpiceDistortion_.prepare(rate_);
        phaser_.prepare(rate_);
        equalizer_.prepare(rate_);
        nativeCharacter_.prepare(rate_);
        matrixOffsets_ = {};
        arpPhaserFrequencyDeltaQ16_.reset();
        setSettings(EffectsSettings{}, 120.0, true); reset();
    }
    void setSettings(EffectsSettings settings, double tempo = 120.0, bool immediate = false,
                     bool importedTI = false) {
        const bool equalizerWasAdmitted=equalizerAdmitted();
        const bool rotaryWasSelected=usesTIRotary();
        const bool staticPhaserWasAdmitted=staticPhaserProfile_;
        const bool originalPhaserWasSelected=baseSettings_.ti2PhaserRawValid;
        const bool originalEqualizerWasSelected=baseSettings_.ti2EqualizerRawValid;
        baseSettings_ = sanitized(settings);
        if(settings.ti2DistortionRawValid) {
            baseSettings_.distortionType=settings.distortionType;
            baseSettings_.ti2DistortionDriveRaw=settings.ti2DistortionDriveRaw;
            baseSettings_.ti2DistortionMixRaw=settings.ti2DistortionMixRaw;
            baseSettings_.ti2DistortionTrebleRaw=settings.ti2DistortionTrebleRaw;
            baseSettings_.ti2DistortionHighCutRaw=settings.ti2DistortionHighCutRaw;
            baseSettings_.ti2DistortionToneRaw=settings.ti2DistortionToneRaw;
            baseSettings_.ti2DistortionQualityRaw=settings.ti2DistortionQualityRaw;
        }
        if(settings.ti2DistortionQualityValid)
            baseSettings_.ti2DistortionQualityRaw=settings.ti2DistortionQualityRaw;
        if(settings.ti2CharacterRawValid) {
            baseSettings_.characterType=settings.characterType;
            baseSettings_.ti2CharacterAmountRaw=settings.ti2CharacterAmountRaw;
            baseSettings_.ti2CharacterTuneRaw=settings.ti2CharacterTuneRaw;
        }
        importedTI_=importedTI;
        staticPhaserProfile_=importedTI_ && !baseSettings_.expanded &&
            !researchModels_ && !(legacyModules_ & phaserModule);
        if(staticPhaserWasAdmitted && !importedTI_ && !baseSettings_.expanded &&
           !researchModels_ && !(legacyModules_ & phaserModule))
            extended_.resetModule(EffectModule::phaser);
        // Static EQ is audible without a matrix/Soft Knob assignment. Those
        // assignments select modulation consumers, not the preset's FX gates.
        staticEqualizer_=baseSettings_.ti2EqualizerRawValid?ti2::equalizer::wet(baseSettings_):
            ExtendedEffects::activeEqualizerBands(baseSettings_)!=0;
        if(equalizerWasAdmitted && !equalizerAdmitted())extended_.resetModule(EffectModule::equalizer);
        tempo_ = tempo;
        // The alternate processor topology owns different rings. Explicitly
        // changing it must not leave a dormant tail that reappears later.
        if(expanded_!=baseSettings_.expanded)reset();
        else if(expanded_) {
            if(originalPhaserWasSelected!=baseSettings_.ti2PhaserRawValid) {
                extended_.resetModule(EffectModule::phaser);
                phaser_.reset();
            }
            if(originalEqualizerWasSelected!=baseSettings_.ti2EqualizerRawValid) {
                extended_.resetModule(EffectModule::equalizer);
                equalizer_.reset();
            }
        }
        expanded_ = baseSettings_.expanded;
        tapeFreeTime_=usesTIFreeTapeTime()
            ? ti2::tape_delay::FreeTimeControl::prepare(baseSettings_.delaySeconds,baseSettings_.tapeRatio,rate_)
            : std::nullopt;
        if(rotaryWasSelected!=usesTIRotary()) {
            extended_.resetModule(EffectModule::chorus);
            resetChorus();
        }
        // The selector owns the transfer. Patch provenance and FX profile
        // only determine the surrounding insert order.
        tiDistortion_.configure(baseSettings_.distortionType,
                                baseSettings_.distortionHighCutHz,true,
                                baseSettings_.distortionTone,baseSettings_.distortionTreble,
                                baseSettings_.ti2DistortionQualityValid?baseSettings_.ti2DistortionQualityRaw:
                                    EffectsSettings{}.ti2DistortionQualityRaw);
        const auto effective = modulatedSettings();
        nativeCommonDistortion_.setBase(baseSettings_,researchModels_);
        nativeCommonDistortion_.setMatrix(matrixOffsets_);
        nativeModernReducers_.setBase(baseSettings_,researchModels_);
        nativeLegacyReducers_.setBase(baseSettings_,researchModels_);
        nativeLegacyCommonDistortion_.setBase(baseSettings_,researchModels_);
        nativePrimaryDistortion_.setBase(baseSettings_,researchModels_);
        nativeWaveShaper_.setBase(baseSettings_,researchModels_);
        nativeModernReducers_.setMatrix(matrixOffsets_);
        nativeLegacyReducers_.setMatrix(matrixOffsets_);
        nativeLegacyCommonDistortion_.setMatrix(matrixOffsets_);
        nativePrimaryDistortion_.setMatrix(matrixOffsets_);
        nativeWaveShaper_.setMatrix(matrixOffsets_);
        nativeSpiceDistortion_.setBase(baseSettings_,researchModels_);
        nativeSpiceDistortion_.setMatrix(matrixOffsets_);
        phaser_.setBase(baseSettings_,expanded_,researchModels_);
        phaser_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & phaserModule)!=0,arpPhaserFrequencyDeltaQ16_);
        equalizer_.setBase(baseSettings_,researchModels_);
        equalizer_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & eqModule)!=0);
        extended_.setTIEqualizerProfile(importedTI_&&!expanded_);
        extended_.setTICharacterProfile(importedTI_&&(!expanded_||!researchModels_));
        // Original-output controls verify the independent post-Distortion
        // Cabinet for every selector, separately from each shaper's fidelity.
        extended_.setTICabinetProfile(importedTI_ && expanded_ && !researchModels_ &&
                                     baseSettings_.characterType==8&&!baseSettings_.ti2CharacterRawValid);
        extended_.setTIVariSlopeProfile(importedTI_&&!researchModels_);
        extended_.setTICarrierFilterBankProfile(importedTI_&&!expanded_&&!researchModels_);
        extended_.setTITapeClockProfile(importedTI_&&!expanded_&&!researchModels_);
        extended_.setSettings(equalizerSettings(effective,rate_,importedTI_&&!expanded_), tempo);
        configureAnalogBoost();
        character_.configure(!baseSettings_.ti2CharacterRawValid && !expanded_ && !researchModels_ && baseSettings_.characterEnabled,
            baseSettings_.characterType,
            baseSettings_.ti2CharacterRawValid?baseSettings_.ti2CharacterAmountRaw/127.:baseSettings_.characterAmount,
            baseSettings_.ti2CharacterRawValid?20.*std::pow(50.,baseSettings_.ti2CharacterTuneRaw/127.):baseSettings_.characterTuneHz);
        setLegacyControls(effective, immediate);
    }
    bool distortionBeforePatchVolume(bool hasMatrixEffectRoutes, bool /*hasDistortionMixRoute*/) const noexcept {
        if(nativeDistortionSelected())return true;
        return ti2::distortion_parameters::enabled(baseSettings_) && tiDistortion_.volumeFollowsShaper() &&
            (hasMatrixEffectRoutes || !controls_[distortionMix].settledAt(0.0));
    }
    static constexpr unsigned tiLegacyModuleForMatrixDestination(unsigned id) {
        if (id == 65 || id == 66) return chorusModule;
        if (id == 70 || id == 71) return delayModule;
        if (id == 92) return delayColorRoute;
        if (id >= 102 && id <= 107) return phaserModule;
        if (id == 111) return reverbModule;
        if (id == 110 || id == 112) return reverbModule | reverbControlRoutes;
        if (id == 72 || id == 108 || id == 109) return reverbControlRoutes;
        if (id >= 117 && id <= 119) return eqModule;
        if (id == 78 || id == 81 || id == 96) return filterBankModule;
        return 0;
    }
    static constexpr unsigned tiLegacyModuleForSoftDestination(unsigned id) {
        if (id == 25 || id == 26) return chorusModule;
        if (id == 30 || id == 31) return delayModule;
        if (id == 84) return delayColorRoute;
        if (id >= 94 && id <= 99) return phaserModule;
        if (id == 102 || id == 103) return reverbModule | reverbControlRoutes;
        if (id >= 112 && id <= 114) return eqModule;
        if (id == 88 || id == 127) return filterBankModule;
        return 0;
    }
    // Rebind before setSettings. The existing module states and all shared
    // delay/reverb histories survive changes to this mask.
    void setTILegacyModules(unsigned mask) {
        const bool equalizerWasAdmitted=equalizerAdmitted();
        legacyModules_ = mask;
        phaser_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & phaserModule)!=0,arpPhaserFrequencyDeltaQ16_);
        equalizer_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & eqModule)!=0);
        if(equalizerWasAdmitted && !equalizerAdmitted())extended_.resetModule(EffectModule::equalizer);
    }
    static constexpr bool supportsTIMatrixDestination(unsigned destination, bool expanded, unsigned legacyModules = 0) {
        if (tiLegacyModuleForMatrixDestination(destination) & legacyModules) return true;
        switch (destination) {
        case 62: case 63: case 64: case 67: case 68: case 69: case 72:
        case 95: case 108: case 109: case 127:
            return true;
        case 65: case 66: case 70: case 71: case 78: case 81: case 92: case 96:
        case 102: case 103: case 104: case 105: case 106: case 107:
        case 110: case 111: case 112: case 117: case 118: case 119:
            return expanded;
        default:
            return false;
        }
    }
    // Additive native-control coordinates keyed by TI destination ordinal.
    // Called at control rate; modulated settings are derived from the preset
    // each time, so an offset never feeds back into its own base value.
    void setTIMatrixModulation(const std::array<double, 128>& offsets,
                               std::optional<std::int32_t> arpPhaserDeltaQ16={}) {
        applyTIMatrixValues([&](std::size_t slot) { return offsets[matrixDestinations_[slot]]; },arpPhaserDeltaQ16);
    }
    static void copyTIMatrixValues(const std::array<double, 128>& offsets,TIMatrixValues& values) noexcept {
        for(std::size_t slot=0;slot<values.size();++slot)values[slot]=offsets[matrixDestinations_[slot]];
    }
    void setTIMatrixValues(const TIMatrixValues& values,
                           std::optional<std::int32_t> arpPhaserDeltaQ16={}) {
        applyTIMatrixValues([&](std::size_t slot) { return values[slot]; },arpPhaserDeltaQ16);
    }
private:
    Stereo processEqualizer(Stereo input)noexcept {
        if(!baseSettings_.ti2EqualizerRawValid)return extended_.processTIEqualizer(input);
        return processRecoveredEqualizer(input).value_or(Stereo{});
    }
    std::optional<Stereo> processRecoveredEqualizer(Stereo input)noexcept {
        const auto output=equalizer_.process(input);
        if(equalizer_.wetWork())recordWetWork(EffectModule::equalizer);
        return output;
    }
    std::optional<Stereo> processRecoveredPhaser(Stereo input)noexcept {
        const auto output=phaser_.process(input);
        if(phaser_.wetWork())recordWetWork(EffectModule::phaser);
        return output;
    }
    template<class ValueAt>
    void applyTIMatrixValues(ValueAt valueAt,std::optional<std::int32_t> arpPhaserDeltaQ16) {
        bool changed = arpPhaserFrequencyDeltaQ16_!=arpPhaserDeltaQ16;
        arpPhaserFrequencyDeltaQ16_=arpPhaserDeltaQ16;
        const bool midEqualizerEnabled=ti2::equalizer::enabledBands(baseSettings_) & ti2::equalizer::midBand;
        for (std::size_t slot=0;slot<matrixDestinations_.size();++slot) {
            const auto id=matrixDestinations_[slot];
            const double value = bounded(valueAt(slot), -1.0, 1.0, 0.0);
            changed |= matrixOffsets_[id] != value && supportsTIMatrixDestination(id, expanded_, legacyModules_) &&
                (midEqualizerEnabled || tiLegacyModuleForMatrixDestination(id)!=eqModule);
            matrixOffsets_[id] = value;
        }
        if (!changed) return;
        applyMatrixModulation(false);
    }
public:
    void setPresets(const ti2::EffectPresets& value) { extended_.setPresets(value);room_.setPresets(value);staticDelay_.setPresets(value); }
    bool setTI2WaveShaperTables(const ti2::FilterTables& tables) {
        std::optional<ti2::distortion_classic_word::WaveShaperTables> wave;
        if(const auto* primary=nativePrimaryDistortion_.tables();primary&&tables.hasParallelShaper) {
            wave=ti2::distortion_classic_word::WaveShaperTables::bind(*primary,tables);
            if(!wave)return false;
        }
        auto atlas=std::make_shared<const ti2::FilterTables>(tables);
        if(!nativeWaveShaper_.setTables(wave?&*wave:nullptr))return false;
        waveAtlas_=std::move(atlas);
        extended_.setClassicDelayColorTables(tables);
        room_.setFilterTables(tables);
        staticDelay_.setFilterTables(tables);
        return true;
    }
    void setTI2ClassicChorusRateCurve(const std::array<std::int32_t, 37>& decay) {
        classicChorusRateCurve_ = decay;
        classicChorusRateCurveLoaded_ = true;
        if (importedTI_) setLegacyControls(modulatedSettings(), false);
    }
    void setTI2SendCurve(const std::array<std::int32_t,33>* sustain,
                         bool legacy = true, bool expanded = true){
        extended_.setTI2SendCurve(sustain,expanded);
        legacySendCurve_=sustain!=nullptr && legacy;
        staticDelay_.setSendCurve(sustain);
        legacyDelayMix_=legacyFeedbackReverbMix_=-1.;
    }
    // clearDelayBuffers may be false only while every ring retains its
    // prepared/full-reset contents and cursor (no intervening process call).
    void reset(bool clearDelayBuffers = true) {
        bool hadModulation = bool(arpPhaserFrequencyDeltaQ16_);
        arpPhaserFrequencyDeltaQ16_.reset();
        for (const auto id : matrixDestinations_) {
            hadModulation |= matrixOffsets_[id] != 0.0 && supportsTIMatrixDestination(id, expanded_, legacyModules_);
            matrixOffsets_[id] = 0.0;
        }
        if (hadModulation) applyMatrixModulation(true);
        extended_.reset(clearDelayBuffers);
        analogBoost_.reset();
        nativeCharacter_.reset();character_.reset();
        tiDistortion_.reset();
        nativeCommonDistortion_.reset();
        nativeModernReducers_.reset();
        nativeLegacyReducers_.reset();
        nativeLegacyCommonDistortion_.reset();
        nativePrimaryDistortion_.reset();
        nativeWaveShaper_.reset();
        nativeSpiceDistortion_.reset();
        phaser_.reset();
        equalizer_.reset();
        room_.reset();
        staticDelay_.reset();
        if(clearDelayBuffers) {
            for (auto& line : chorus_) line.reset();
            for (auto& line : delay_) line.reset();
            for(auto& channel:comb_)for(auto& line:channel)line.reset();
            for(auto& channel:allpass_)for(auto& line:channel)line.reset();
        }
        damping_={};phase_ = 0.0; classicChorusStarted_=false; activeModules_=0;
    }
private:
    void setLegacyControls(const EffectsSettings& settings, bool immediate) {
        double delayTime=settings.delaySeconds;
        // The recorded Classic clock does not own Tape Free/Doppler Time.
        if (settings.delaySync && !usesTIFreeTapeTime()) {
            delayTime=60.0*settings.delayBeats/bounded(tempo_,20.0,300.0,120.0);
            const bool foldsClassicClock=importedTI_ && !expanded_ && !researchModels_ &&
                !(legacyModules_ & delayModule) && settings.delayType==0 && settings.delayMode>=1 &&
                settings.delayMode<=5 && (settings.delayMode==1 || settings.delayBeats==4.) &&
                (rate_==44100. || rate_==48000.);
            if (foldsClassicClock) {
                // Simple and the qualified four-beat ping-pong cases halve the period
                // before applying the mode's right/left tap ratio.
                constexpr double maximumClassicFrames=32512.;
                while (delayTime*rate_>maximumClassicFrames) delayTime*=.5;
            }
            delayTime=bounded(delayTime,.001,2.,.375);
        }
        const bool classicChorus = classicChorusRateCurveLoaded_ && importedTI_ &&
            !researchModels_ && settings.chorusType == 1 && settings.chorusWaveform <= 1;
        if (classicChorus != recoveredClassicChorus_ ||
            (classicChorus && settings.chorusWaveform != classicChorusWaveform_)) {
            extended_.resetModule(EffectModule::chorus);
            resetChorus();
            recoveredClassicChorus_ = classicChorus;
            classicChorusWaveform_ = settings.chorusWaveform;
        }
        double chorusRateHz = settings.chorusRateHz;
        if (recoveredClassicChorus_) {
            const auto rawRate = unsigned(std::llround(127.0 * std::log10(chorusRateHz / .01) / 3.0));
            chorusRateHz = ti2::classicChorusRateHz(classicChorusRateCurve_, rawRate, rate_);
            // Interpret the existing stored control carriers without rewriting
            // saved presets or changing their host parameter indices.
            classicChorusDelay_ = (settings.chorusDelayMs - .05) * (127.0 * 8.0 / 39.95);
            classicChorusFeedback_ = settings.chorusFeedback * (125.0 / (128.0 * .95));
        }
        const std::array<double, controlCount> values{{settings.drive, settings.distortionMix,
            chorusRateHz, settings.chorusDepthMs, usesTIRotary()?settings.chorusSecondaryMix:settings.chorusMix, delayTime,
            settings.delayFeedback, settings.delayMix, settings.reverbSize,
            settings.reverbDamping, settings.reverbMix}};
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (immediate) controls_[i].reset(values[i]); else controls_[i].target(values[i]);
        }
    }
    void applyMatrixModulation(bool immediate) {
        const auto effective = modulatedSettings();
        nativeCommonDistortion_.setMatrix(matrixOffsets_);
        nativeModernReducers_.setMatrix(matrixOffsets_);
        nativeLegacyReducers_.setMatrix(matrixOffsets_);
        nativeLegacyCommonDistortion_.setMatrix(matrixOffsets_);
        nativePrimaryDistortion_.setMatrix(matrixOffsets_);
        nativeWaveShaper_.setMatrix(matrixOffsets_);
        nativeSpiceDistortion_.setMatrix(matrixOffsets_);
        phaser_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & phaserModule)!=0,arpPhaserFrequencyDeltaQ16_);
        equalizer_.setMatrix(matrixOffsets_,expanded_ || (legacyModules_ & eqModule)!=0);
        extended_.setModulatedSettings(equalizerSettings(effective,rate_,importedTI_&&!expanded_));
        if (!expanded_ || tracksClassicChorusCarriers()) setLegacyControls(effective, immediate);
        else if (tracksRoomSendCarrier()) {
            // Refresh only this newly shared consumer. Other legacy targets
            // keep their existing Expanded matrix-update policy.
            if (immediate) controls_[reverbMix].reset(effective.reverbMix);
            else controls_[reverbMix].target(effective.reverbMix);
        }
    }
    static EffectsSettings equalizerSettings(EffectsSettings settings,double rate,bool tiEqualizer) {
        if(tiEqualizer&&!settings.ti2EqualizerRawValid) {
            const auto controls=ti2::midEqualizerControls(settings.eqMidFrequencyHz,settings.eqMidQ,
                                                        settings.eqMidGainDb,rate);
            settings.eqMidFrequencyHz=controls.frequencyHz;
            settings.eqMidQ=controls.q;
        }
        return settings;
    }
    EffectsSettings modulatedSettings() const {
        auto s = baseSettings_;
        const auto linear = [&](unsigned id, double& target, double range, double lo, double hi) {
            const double offset = matrixOffsets_[id];
            if (offset) target = std::clamp(target + range * offset, lo, hi);
        };
        const auto exponential = [&](unsigned id, double& target, double ratio, double lo, double hi) {
            const double offset = matrixOffsets_[id];
            if (offset) target = std::clamp(target * std::pow(ratio, offset), lo, hi);
        };
        // Use the existing native effect parameter units. Delay and reverb
        // retain their selected modes and tempo-sync policy.
        if (s.chorusType) {
            linear(62, s.chorusMix, 1, 0, 1);
            exponential(63, s.chorusRateHz, 1000, .01, 10);
            linear(64, s.chorusDepthMs, 8, 0, 8);
        }
        if (s.delayMode || s.delayType) {
            linear(67, s.delayMix, 1, 0, 1);
            if ((!s.delaySync || usesTIFreeTapeTime()) && (s.delayType != 1 || !expanded_))
                linear(68, s.delaySeconds, .6936, .001, 2);
            linear(69, s.delayFeedback, .95, 0, .95);
        }
        if (s.reverbMode) {
            linear(72, s.reverbMix, 1, 0, 1);
            linear(108, s.reverbSize, 1, 0, 1);
            linear(109, s.reverbDamping, .95, 0, .95);
        }
        if (s.distortionType) {
            linear(95, s.drive, 19, 1, 20);
            linear(127, s.distortionMix, 1, 0, 1);
        }
        if (s.chorusType && (expanded_ || (legacyModules_ & chorusModule))) {
            linear(65, s.chorusDelayMs, 39.95, .05, 40);
            if (s.chorusType == 4) linear(66, s.chorusBalance, 2, -1, 1);
            else linear(66, s.chorusFeedback, 1.9, -.95, .95);
        }
        if ((s.delayMode || s.delayType) && (expanded_ || (legacyModules_ & (delayModule | delayColorRoute)))) {
            exponential(70, s.delayModRateHz, 2000, .01, 20);
            linear(71, s.delayModDepthMs, 50, 0, 50);
            linear(92, s.delayColor, 2, -1, 1);
        }
        if (s.reverbMode && (expanded_ || (legacyModules_ & reverbModule))) {
            linear(110, s.reverbColor, 2, -1, 1);
            if (!s.reverbSync) linear(111, s.reverbPredelayMs, 500, 0, 500);
            if (s.reverbMode >= 2) linear(112, s.reverbFeedback, 1.9, -.95, .95);
        }
        if (s.filterBankType && (expanded_ || (legacyModules_ & filterBankModule))) {
            linear(78, s.filterBankResonanceQ, 19.5, .5, 20);
            linear(81, s.filterBankSlope, 1, 0, 1);
            if (s.filterBankType == 2) linear(96, s.frequencyShiftHz, 40000, -20000, 20000);
            else if (s.filterBankType == 3) linear(96, s.vowelMorph, 1, 0, 1);
            else if (s.filterBankType == 4) linear(96, s.combNote, 96, 0, 96);
            else exponential(96, s.filterBankFrequencyHz, 1024, 20, 20000);
        }
        if (expanded_ || (legacyModules_ & phaserModule)) {
            linear(102, s.phaserMix, 1, 0, 1);
            exponential(103, s.phaserRateHz, 2000, .01, 20);
            linear(104, s.phaserDepth, 1, 0, 1);
            exponential(105, s.phaserFrequencyHz, 1024, 20, 18000);
            linear(106, s.phaserFeedback, 1.9, -.95, .95);
            linear(107, s.phaserSpread, 1, 0, 1);
        }
        if ((ti2::equalizer::enabledBands(s) & ti2::equalizer::midBand) && (expanded_ || (legacyModules_ & eqModule))) {
            // The TI receiver spans -16..+16 dB. Reusing the native EQ's
            // -24..+24 dB carrier made an imported modulation depth 50% too
            // large. Keep the native/research range and the other EQ axes.
            if(importedTI_ && !expanded_ && !researchModels_)
                linear(117, s.eqMidGainDb, 32, -16, 16);
            else linear(117, s.eqMidGainDb, 48, -24, 24);
            exponential(118, s.eqMidFrequencyHz, 1024, 20, 20000);
            exponential(119, s.eqMidQ, 120, .1, 12);
        }
        return s;
    }
public:
    Stereo process(Stereo input) {
        return process(input, [](Stereo signal) { return signal; });
    }
    template <typename BusHighpass>
    Stereo process(Stereo input, BusHighpass busHighpass, double postDistortionGain = 1.0) {
        const auto result=processBeforeCharacter(input,busHighpass,postDistortionGain);
        // MAIN's Character graph consumes the completed per-part FX output,
        // before program tail/POSTMIX. Keep it outside every reverb return path.
        if(character_.status()==TI2CharacterStatus::ready && baseSettings_.characterType!=3)
            recordWetWork(EffectModule::character);
        return character_.process(result);
    }
private:
    template <typename BusHighpass>
    Stereo processBeforeCharacter(Stereo input, BusHighpass busHighpass, double postDistortionGain) {
        if(!ti2::distortion_parameters::coordinatesSupported(baseSettings_))return {};
        if(baseSettings_.ti2PhaserRawValid && phaser_.requiresOriginalProcessing() && !phaser_.eligible())return {};
        if(nativeCharacter_.requiresOriginalProcessing() &&
           !nativeCharacter_.supports(baseSettings_))return {};
        if(!nativeCommonDistortion_.supports(baseSettings_,researchModels_))return {};
        if(!nativeModernReducers_.supports(baseSettings_,researchModels_))return {};
        if(!nativeLegacyReducers_.supports(baseSettings_,researchModels_))return {};
        if(!nativeLegacyCommonDistortion_.supports(baseSettings_,researchModels_))return {};
        if(!nativePrimaryDistortion_.supports(baseSettings_,researchModels_))return {};
        if(!nativeWaveShaper_.supports(baseSettings_,researchModels_))return {};
        if(!nativeSpiceDistortion_.supports(baseSettings_,researchModels_))return {};
        if(expanded_) {
            // Track the ordinary Classic control carriers even while its
            // waveform/resource guard leaves the portable audio path active.
            // This prepares future eligibility without advancing the recovered
            // ring, admission or phase while that audio consumer is dormant.
            std::array<double,3> classicControls{};
            if(tracksClassicChorusCarriers())
                classicControls={{controls_[chorusRate].next(),controls_[chorusDepth].next(),controls_[chorusMix].next()}};
            // Match ordinary Send history even while Room is disabled or its
            // resource/mode/matrix guard selects the portable fallback.
            const double roomMix=tracksRoomSendCarrier()?controls_[reverbMix].next():0.;
            const bool originalInserts=importedTI_&&!researchModels_;
            const bool type5Family=originalInserts&&extended_.settings().distortionType==5;
            const bool deferOutputHP=type5Family || (originalInserts&&recoveredClassicChorus_);
            return extended_.process((originalInserts||nativeDistortionSelected())?input:busHighpass(input),
                [this,&busHighpass,originalInserts](Stereo signal) {
                    return processExpandedInserts(signal,busHighpass,originalInserts);
                },
                [this,postDistortionGain](Stereo signal) {
                    const auto colored=baseSettings_.ti2CharacterRawValid?signal:analogBoost_.process(signal);
                    return Stereo{colored.left*postDistortionGain,colored.right*postDistortionGain};
                },
                [this](Stereo signal)->std::optional<Stereo>{
                    if(!baseSettings_.ti2PhaserRawValid)return extended_.processTIPhaser(signal);
                    if(!phaser_.requiresOriginalProcessing())return signal;
                    return processRecoveredPhaser(signal);
                },originalInserts,originalInserts&&legacySendCurve_,
                [this](Stereo signal){return processNativeCharacter(signal);},
                [&busHighpass,deferOutputHP](Stereo signal){
                    if(!deferOutputHP)return signal;
                    return busHighpass(signal);
                },
                [this,&classicControls](Stereo signal)->std::optional<Stereo>{
                    return processExpandedClassicChorusStage(signal,classicControls);
                },originalInserts&&recoveredClassicChorus_,
                [this,roomMix](Stereo signal)->std::optional<Stereo>{return processExpandedRoom(signal,roomMix);},nativeDistortionSelected(),
                [this](Stereo signal)->std::optional<Stereo>{return processStaticClassicDelay(signal);});
        }

        std::array<double, controlCount> c{};
        for (std::size_t i = 0; i < c.size(); ++i) c[i] = controls_[i].next();
        const auto distortionType = baseSettings_.distortionType;
        const bool nativeDistortion=nativeDistortionSelected();
        // Native graphs own their original Mix0 and cooldown gates.
        const bool distortion = admit(EffectModule::distortion,nativeDistortion || (ti2::distortion_parameters::enabled(baseSettings_) &&
            distortionType && c[distortionMix] > 0.0));
        const bool equalizer=equalizerAdmitted();
        const bool carrierBank=extended_.usesTICarrierFilterBank();
        const bool wetCarrierBank=carrierBank && baseSettings_.filterBankEnabled && baseSettings_.filterBankMix>0;
        const bool equalizerAfterCarrier=equalizer && wetCarrierBank;
        if(distortion&&!nativeDistortion)recordWetWork(EffectModule::distortion);
        Stereo result;
        if(nativeDistortion) {
            // Standard MAIN prefix: Filter Bank -> Distortion -> EQ -> HP.
            // Source/voice and the other FX algorithms retain their own
            // qualification; no empirical modernBusScale enters this join.
            if(carrierBank || extended_.usesTIVariSlope() || (legacyModules_ & filterBankModule))
                input=extended_.processTIFilterBank(input);
            const auto native=processNativeDistortion(input);
            if(!native)return {};
            result=*native;
            if(equalizer)result=processEqualizer(result);
            result=busHighpass(result);
        } else {
            // Qualified ordinary imported path: original EQ completes before the
            // output high-pass. Keep nonlinear/alternate routing cases separate.
            const bool eqBeforeHighpass=importedTI_ && !researchModels_ && equalizer &&
                !distortion && !equalizerAfterCarrier;
            if(!eqBeforeHighpass)input = busHighpass(input);
            result=researchModels_?extended_.processTICharacter(input):input;
            if(equalizer && !equalizerAfterCarrier)result=processEqualizer(result);
            if(eqBeforeHighpass)result=busHighpass(result);
            // All other nonzero selectors are owned by the native branch
            // above, including missing-resource admission. Only Hard4 reaches
            // this branch; its explicitly selected processor is configured.
            if (distortion) {
                result = processTIDistortion(result, c[drive], c[distortionMix]);
            }
        }
        if(!baseSettings_.ti2CharacterRawValid)result=analogBoost_.process(result);
        if (postDistortionGain != 1.0) {
            result.left *= postDistortionGain;
            result.right *= postDistortionGain;
        }
        if(!nativeDistortion && (carrierBank || extended_.usesTIVariSlope() || researchModels_ || (legacyModules_ & filterBankModule)))
            result=extended_.processTIFilterBank(result);
        if(!nativeDistortion && equalizerAfterCarrier)result=processEqualizer(result);
#ifdef VIRION_PRESET_FEATURE_AUDIT
        if(result.left!=0.0 || result.right!=0.0)++presetChorusNonzeroInputs_;
#endif
        const bool rotary=usesTIRotary();
        // Original allocated Classic rings keep advancing at zero wet Mix.
        // A cold zero-Mix instance and explicit bypass retain their prior policy.
        const bool chorus=admit(EffectModule::chorus,baseSettings_.chorusEnabled&&baseSettings_.chorusType&&
            (c[chorusMix]>0 || (recoveredClassicChorus_&&classicChorusStarted_)));
        if (chorus && recoveredClassicChorus_) {
            result = processClassicChorus(result, c[chorusDepth], c[chorusMix]);
        } else if (chorus && (rotary || researchModels_ || (legacyModules_ & chorusModule) ||
                   (importedTI_ && !expanded_ && !researchModels_ &&
                    baseSettings_.chorusType==1 && baseSettings_.chorusWaveform==1))) {
            auto profile = ExtendedEffects::ChorusProfile::native;
            if (rotary) profile = ExtendedEffects::ChorusProfile::importedRotary;
            if (importedTI_ && !expanded_ && !researchModels_ && baseSettings_.chorusType == 1)
                profile = ExtendedEffects::ChorusProfile::importedClassic;
            result = extended_.processTIChorus(result,chorus_,phase_,c[chorusDepth],c[chorusMix],profile);
        } else if(chorus) {
            recordWetWork(EffectModule::chorus);
            const double modLeft=std::sin(2*pi*phase_);
            const double modRight=std::sin(2*pi*(phase_+.25));
            const double left=chorus_[0].read(rate_*(.012+.001*c[chorusDepth]*modLeft));
            const double right=chorus_[1].read(rate_*(.012+.001*c[chorusDepth]*modRight));
            chorus_[0].write(result.left);chorus_[1].write(result.right);
            result.left=blend(result.left,left,c[chorusMix]);
            result.right=blend(result.right,right,c[chorusMix]);
        }
        if (chorus && (!recoveredClassicChorus_ || classicChorusStarted_)) {
            phase_ += c[chorusRate] / rate_;
            if (phase_ >= 1.0) phase_ -= 1.0;
        }
        if(const auto native=processRecoveredPhaser(result)) {
            result=*native;
        } else if(baseSettings_.ti2PhaserRawValid && phaser_.requiresOriginalProcessing()) {
            return {}; // An invalid original vector must not emit dry substitute audio.
        } else if(!baseSettings_.ti2PhaserRawValid && (importedTI_ || researchModels_ || (legacyModules_ & phaserModule))) {
            // Explicit legacy data only. An authored native Phaser never
            // selects the alternate processor when its resource is absent.
            result=extended_.processTIPhaser(result);
        }

        const bool delay=admit(EffectModule::delay,baseSettings_.delayEnabled&&(baseSettings_.delayMode||baseSettings_.delayType)&&c[delayMix]>0);
        const auto* tapeTargets=delay && tapeFreeTime_?&tapeFreeTime_->targets(c[delayTime]):nullptr;
        // A Color assignment can update the ordinary Classic filter without switching histories.
        const bool ordinaryColorRoute = (legacyModules_ & delayColorRoute) && !(legacyModules_ & delayModule) &&
            importedTI_ && !expanded_ && !researchModels_ && baseSettings_.delayType == 0 &&
            baseSettings_.delayMode >= 1 && baseSettings_.delayMode <= 2 &&
            legacySendCurve_ && extended_.hasClassicDelayColor();
        if(const auto recoveredFixedDelay=processStaticClassicDelay(result)) {
            result=*recoveredFixedDelay;
        } else if (delay && (researchModels_ || ((legacyModules_ & (delayModule | delayColorRoute)) && !ordinaryColorRoute))) {
            // A selective modulation route must not replace the measured
            // Classic Simple/Ping Pong Send law with a linear crossfade.
            const bool ordinaryClassic=baseSettings_.delayMode>=1 && baseSettings_.delayMode<=5;
            const bool recoveredLegacy=importedTI_ && !expanded_ && !researchModels_ && ordinaryClassic;
            const bool establishedResearch=baseSettings_.delayMode==1 && !(legacyModules_ & delayModule);
            const bool sendCurve=legacySendCurve_ && baseSettings_.delayType==0 &&
                (recoveredLegacy || establishedResearch);
            // A selective control assignment does not make Tape Bandwidth
            // active in a Classic algorithm. Keep the research profile separate.
            result = extended_.processTIDelay(result,delay_,c[delayTime],c[delayFeedback],c[delayMix],sendCurve,
                importedTI_ && !researchModels_,importedTI_ && !expanded_ && !researchModels_,tapeTargets);
        } else if(delay) {
            recordWetWork(EffectModule::delay);
            const bool classicMono=importedTI_ && !expanded_ && baseSettings_.delayType==0 &&
                baseSettings_.delayMode>=1 && baseSettings_.delayMode<=5;
            constexpr std::array pingPongRatios{1.,.5,.75,.25,.875};
            const auto rightRatio=classicMono?pingPongRatios[baseSettings_.delayMode-1]:1.;
            const auto times = tapeTargets?*tapeTargets:importedTI_ && baseSettings_.delayType==1
                ? extended_.preparedDelayTimes() : std::array<double,2>{c[delayTime],c[delayTime]*rightRatio};
            const double left=delay_[0].read(rate_*times[0]);
            const double right=delay_[1].read(rate_*times[1]);
            if(classicMono) {
                // The imported carrier is .95*raw/127; the TI feedback is raw/128.
                const auto feedback=c[delayFeedback]*(127.0/(128.0*.95));
                const bool recoveredFeedback = extended_.hasClassicDelayColor() &&
                    baseSettings_.delayMode <= 2;
                const double sum = .5*(result.left+result.right)+(recoveredFeedback ? -left : left)*feedback;
                const double input = extended_.hasClassicDelayColor()
                    ? extended_.filterClassicDelayColor(sum) : sum;
                delay_[0].write(input);delay_[1].write(input);
            } else {
                delay_[0].write(result.left+right*c[delayFeedback]);
                delay_[1].write(result.right+left*c[delayFeedback]);
            }
            if(legacySendCurve_ && baseSettings_.delayType==0 && (baseSettings_.delayMode==1 || classicMono)) {
                if(legacyDelayMix_!=c[delayMix]) {
                    legacyDelayMix_=c[delayMix];legacyDelaySend_=extended_.classicDelaySendWeights(legacyDelayMix_);
                }
                result={result.left*legacyDelaySend_[0]+left*legacyDelaySend_[1],
                        result.right*legacyDelaySend_[0]+right*legacyDelaySend_[1]};
            } else if(importedTI_ && !expanded_ && baseSettings_.delayType!=0) {
                // All three Tape graphs use the same dry plateau and fade.
                // Preserve the existing approximate wet path while correcting
                // this independently recovered contribution.
                const auto dry=ti2::tapeDelayDryWeight(c[delayMix]);
                result={result.left*dry+left*c[delayMix],result.right*dry+right*c[delayMix]};
            } else result={blend(result.left,left,c[delayMix]),blend(result.right,right,c[delayMix])};
        }
        if(researchModels_)return extended_.processTIAtomizer(extended_.processTIReverb(result,c[reverbSize],c[reverbDamping],c[reverbMix]));
        if(!admit(EffectModule::reverb,baseSettings_.reverbEnabled&&baseSettings_.reverbMode&&(c[reverbMix]>0 || room_.running())))return processNativeCharacter(result);
        recordWetWork(EffectModule::reverb);
        // Room and Feedback 1 stay on one stream when their free predelay
        // moves. Keep the other control receivers on their existing path.
        const bool routedReverb = (legacyModules_ & reverbModule) != 0;
        const bool routedPredelay = (baseSettings_.reverbMode == 1 || baseSettings_.reverbMode == 2) && routedReverb &&
            !(legacyModules_ & reverbControlRoutes) && !baseSettings_.reverbSync;
        const bool originalRoom=importedTI_ && !researchModels_ && !expanded_ && rate_==48000. &&
            legacySendCurve_ && room_.available() && (baseSettings_.reverbMode==1 ||
                ((baseSettings_.reverbMode==2 || (baseSettings_.reverbMode==3 && !(legacyModules_ & reverbModule) && room_.supportsFeedbackInside(baseSettings_.reverbType))) &&
                 !(legacyModules_ & reverbControlRoutes))) &&
            matrixOffsets_[72]==0. && matrixOffsets_[108]==0. && matrixOffsets_[109]==0. &&
            matrixOffsets_[110]==0. && (routedPredelay || matrixOffsets_[111]==0.) && matrixOffsets_[112]==0.;
        if(originalRoom) {
            const auto raw=[](double v){return unsigned(std::clamp(std::llround(v),0LL,127LL));};
            const auto predelay = baseSettings_.reverbPredelayMs +
                (routedPredelay ? 500. * matrixOffsets_[111] : 0.);
            const auto time=room_.target(baseSettings_.reverbType,raw(predelay*(127./500.)),
                baseSettings_.reverbSync,baseSettings_.reverbBeats,tempo_);
            if(time) {
            const auto feedback=baseSettings_.reverbMode>=2 ? raw(baseSettings_.reverbFeedback*(64./.95)+64.) : 0u;
            if(room_.configure(baseSettings_.reverbType,raw(baseSettings_.reverbSize*127.),
                raw(baseSettings_.reverbDamping*(127./.95)),raw(baseSettings_.reverbColor*64.+64.),*time,feedback,baseSettings_.reverbMode==3)) {
            const auto output=room_.process({result.left,result.right},extended_.tiReverbSendWeights(c[reverbMix]));
            return processNativeCharacter({output[0],output[1]});
            }
            }
        }
        room_.deactivate();
        const bool useTIReverb=(legacyModules_ & reverbModule) && baseSettings_.reverbMode;
        auto reverbInput=result;
        if (!useTIReverb && importedTI_ && baseSettings_.reverbMode==1 && baseSettings_.reverbSync) {
            reverbInput=extended_.processLegacyClockedReverbIngress(result);
        } else {
            extended_.endLegacyClockedReverbIngress();
            if (useTIReverb) reverbInput=extended_.processTIReverbIngress(result,c[reverbMix]);
        }
        const double feedback=.55+.4*c[reverbSize];std::array<double,2> wet{};
        for(std::size_t channel=0;channel<2;++channel) {
            const double signal=channel==0?reverbInput.left:reverbInput.right;
            for(std::size_t i=0;i<4;++i) {
                const double delayed=comb_[channel][i].read(combLength_[channel][i]);
                auto& damp=damping_[channel][i];damp=delayed*(1-c[reverbDamping])+damp*c[reverbDamping];
                if(std::abs(damp)<1e-20)damp=0;
                comb_[channel][i].write(signal*.2+damp*feedback);wet[channel]+=delayed*.25;
            }
            for(std::size_t i=0;i<2;++i) {
                const double delayed=allpass_[channel][i].read(allpassLength_[channel][i]);
                const double value=delayed-.5*wet[channel];allpass_[channel][i].write(wet[channel]+.5*value);wet[channel]=value;
            }
        }
        const Stereo wetReturn=useTIReverb?extended_.processTIReverbColor({wet[0],wet[1]}):Stereo{wet[0],wet[1]};
        if (legacySendCurve_ && importedTI_) {
            // The paired TI weights scale the dry and existing wet outputs.
            if (legacyFeedbackReverbMix_!=c[reverbMix]) {
                legacyFeedbackReverbMix_=c[reverbMix];
                legacyReverbWeights_=extended_.tiReverbSendWeights(legacyFeedbackReverbMix_);
            }
            const double wetWeight=legacyReverbWeights_[1];
            return processNativeCharacter({result.left*legacyReverbWeights_[0]+wetReturn.left*wetWeight,
                    result.right*legacyReverbWeights_[0]+wetReturn.right*wetWeight});
        }
        return processNativeCharacter({blend(result.left,wetReturn.left,c[reverbMix]),blend(result.right,wetReturn.right,c[reverbMix])});
    }
public:
#ifdef VIRION_PRESET_FEATURE_AUDIT
    std::uint64_t presetChorusNonzeroInputsForAudit()const {return presetChorusNonzeroInputs_;}
    const EffectsSettings& presetBaseSettingsForAudit()const {return baseSettings_;}
#endif
#ifdef VIRION_EFFECTS_TEST_COUNTERS
    bool ti2PhaserAllocatedForTest()const noexcept {return phaser_.allocated();}
    auto ti2PhaserPhaseForTest()const noexcept {return phaser_.phase();}
    auto wetWorkCounts()const {
        auto counts=wetWork;
        for(std::size_t i=0;i<counts.size();++i)counts[i]+=extended_.wetWork[i];
        return counts;
    }
#endif
private:
    Stereo processNativeCharacter(Stereo input)noexcept {
        // MAIN's recovered word graph runs Character after post-watch
        // delay/reverb and before the part tail/output owner. Other stages
        // retain their own admission and independent qualification limits.
        if(!baseSettings_.ti2CharacterRawValid)return input;
        const auto output=nativeCharacter_.process(input);
        if(output&&nativeCharacter_.wetWork())recordWetWork(EffectModule::character);
        return output?*output:Stereo{};
    }
    bool nativeDistortionSelected()const noexcept {
        return nativeWaveShaper_.selected()||nativePrimaryDistortion_.selected()||nativeLegacyCommonDistortion_.selected()||nativeLegacyReducers_.selected()||nativeCommonDistortion_.selected()||nativeModernReducers_.selected()||nativeSpiceDistortion_.selected();
    }
    std::optional<Stereo> processStaticClassicDelay(Stereo input) {
        const auto& s=extended_.settings();
        if(!importedTI_ || researchModels_ || rate_!=48000. || !legacySendCurve_ ||
           s.delayType!=0 || s.delayMode<6 || s.delayMode>22 ||
           baseSettings_.delayModDepthMs!=0. || s.delayModDepthMs!=0. ||
           matrixOffsets_[67]!=0. || matrixOffsets_[69]!=0. || matrixOffsets_[70]!=0. ||
           matrixOffsets_[71]!=0. || matrixOffsets_[92]!=0.) {
            staticDelay_.leaveFixedDomain();return {};
        }
        if(!s.delayEnabled || (s.delayMix<=0. && !staticDelay_.started())) {staticDelay_.reset();return input;}
        const auto raw=[](double value){return unsigned(std::clamp(std::llround(value),0LL,127LL));};
        if(!staticDelay_.configure(s.delayMode,raw(s.delayMix*127.),raw(s.delayFeedback*(127./.95)),
                                   raw(s.delayColor*64.+64.),tempo_))return {};
        const auto output=staticDelay_.process(input);
        if(output)recordWetWork(EffectModule::delay);
        return output;
    }
    std::optional<Stereo> processNativeDistortion(Stereo input) {
        if(nativeWaveShaper_.selected()) {
            const auto result=nativeWaveShaper_.process(input);
            if(result&&nativeWaveShaper_.wetWork())recordWetWork(EffectModule::distortion);
            return result;
        }
        if(nativeSpiceDistortion_.selected()) {
            const auto result=nativeSpiceDistortion_.process(input);
            if(result&&nativeSpiceDistortion_.wetWork())recordWetWork(EffectModule::distortion);
            return result;
        }
        if(nativePrimaryDistortion_.selected()) {
            const auto result=nativePrimaryDistortion_.process(input);
            if(result&&nativePrimaryDistortion_.wetWork())recordWetWork(EffectModule::distortion);
            return result;
        }
        if(nativeLegacyCommonDistortion_.selected()) {
            const auto result=nativeLegacyCommonDistortion_.process(input);
            if(result&&nativeLegacyCommonDistortion_.wetWork())recordWetWork(EffectModule::distortion);
            return result;
        }
        if(nativeLegacyReducers_.selected()) {
            const auto result=nativeLegacyReducers_.process(input);
            if(result&&nativeLegacyReducers_.wetWork())recordWetWork(EffectModule::distortion);
            return result;
        }
        if(nativeModernReducers_.selected()) {
            const auto result=nativeModernReducers_.process(input);
            if(result&&nativeModernReducers_.wetWork())recordWetWork(EffectModule::distortion);
            return result;
        }
        const auto result=nativeCommonDistortion_.process(input);
        if(result&&nativeCommonDistortion_.wetWork())recordWetWork(EffectModule::distortion);
        return result;
    }
    template<class BusHighpass>
    std::optional<Stereo> processExpandedInserts(Stereo input,BusHighpass& busHighpass,bool originalInserts) {
        const auto& fx=extended_.settings();
        const bool deferOutputHP=originalInserts&&(fx.distortionType==5||recoveredClassicChorus_);
        if(nativeDistortionSelected()) {
            // Expanded orchestration moved Filter Bank ahead of this callback.
            // The native graph owns Mix0, cooldown and64-word control sampling.
            const auto native=processNativeDistortion(input);
            if(!native)return {};
            const auto equalized=baseSettings_.ti2EqualizerRawValid?processRecoveredEqualizer(*native):
                std::optional<Stereo>{extended_.processTIEqualizer(*native)};
            return equalized?std::optional<Stereo>{deferOutputHP?*equalized:busHighpass(*equalized)}:std::nullopt;
        }
        const bool hasTITransfer=tiDistortion_.enabled();
        const bool distortion=admit(EffectModule::distortion,(originalInserts||hasTITransfer)&&
            ti2::distortion_parameters::enabled(fx)&&fx.distortionType&&fx.distortionMix>0);
        const bool nativeEq=baseSettings_.ti2EqualizerRawValid && ti2::equalizer::enabledBands(baseSettings_);
        const bool eqBeforeHighpass=originalInserts&&nativeEq&&!distortion;
        if(distortion)recordWetWork(EffectModule::distortion);
        if(!deferOutputHP&&originalInserts&&!eqBeforeHighpass)input=busHighpass(input);
        auto signal=nativeEq?processRecoveredEqualizer(input):std::optional<Stereo>{extended_.processTIEqualizer(input)};
        if(!signal)return {};
        if(distortion) {
            *signal=processTIDistortion(*signal,fx.drive,fx.distortionMix);
        }
        if(!deferOutputHP&&eqBeforeHighpass)*signal=busHighpass(*signal);
        if(!originalInserts)signal=extended_.processDistortion(*signal,!hasTITransfer);
        return signal;
    }
    // Private candidate: same ordinary Room domain at the existing expanded
    // reverb slot. The ordinary path above is intentionally left unchanged.
    std::optional<Stereo> processExpandedRoom(Stereo input,double mix) {
        const auto& s=extended_.settings();
        const bool originalRoom=importedTI_ && !researchModels_ && rate_==48000. &&
            legacySendCurve_ && room_.available() && (s.reverbMode==1 ||
                ((s.reverbMode==2 || (s.reverbMode==3 && !(legacyModules_ & reverbModule) && room_.supportsFeedbackInside(s.reverbType))) &&
                 !(legacyModules_ & reverbControlRoutes))) &&
            matrixOffsets_[72]==0. && matrixOffsets_[108]==0. && matrixOffsets_[109]==0. &&
            matrixOffsets_[110]==0. && (matrixOffsets_[111]==0. || !s.reverbSync) &&
            matrixOffsets_[112]==0.;
        if(!originalRoom) {room_.deactivate();return std::nullopt;}
        const auto raw=[](double v){return unsigned(std::clamp(std::llround(v),0LL,127LL));};
        // Free Predelay is already projected from the preset plus destination
        // 111 in modulatedSettings(). Keep the same Room history while its
        // target moves; a route must not switch to the portable wet algorithm.
        // Synced receiver modulation and other Room controls remain guarded.
        const auto time=room_.target(s.reverbType,raw(s.reverbPredelayMs*(127./500.)),
            s.reverbSync,s.reverbBeats,tempo_);
        if(!time) {room_.deactivate();return std::nullopt;}
        // Call before portable mix-zero admission: an already-running Room
        // retains its original tail while zero Mix stops only the new send.
        if(!admit(EffectModule::reverb,s.reverbEnabled&&s.reverbMode&&(mix>0 || room_.running())))
            return input;
        if(!room_.configure(s.reverbType,raw(s.reverbSize*127.),raw(s.reverbDamping*(127./.95)),
            raw(s.reverbColor*64.+64.),*time,
            s.reverbMode>=2 ? raw(s.reverbFeedback*(64./.95)+64.) : 0u,s.reverbMode==3)) {
            room_.deactivate();return std::nullopt;
        }
        recordWetWork(EffectModule::reverb);
        const auto output=room_.process({input.left,input.right},extended_.tiReverbSendWeights(mix));
        return Stereo{output[0],output[1]};
    }
    void configureAnalogBoost() noexcept {
        nativeCharacter_.setBase(baseSettings_,researchModels_);
        analogBoost_.configure(!baseSettings_.ti2CharacterRawValid&&importedTI_&&!researchModels_&&
                               baseSettings_.characterEnabled&&baseSettings_.characterType==0,
                               rate_,baseSettings_.characterAmount,baseSettings_.characterTuneHz);
    }
    bool usesTIRotary() const noexcept {
        return importedTI_ && !expanded_ && !researchModels_ && baseSettings_.chorusType==6;
    }
    bool usesTIFreeTapeTime() const noexcept {
        return importedTI_ && !expanded_ && !researchModels_ && baseSettings_.delayType>=2;
    }
    bool equalizerAdmitted()const {
        return ti2::equalizer::enabledBands(baseSettings_) &&
            (baseSettings_.ti2EqualizerRawValid || staticEqualizer_ || researchModels_ || equalizerRouted());
    }
    bool equalizerRouted()const {
        return (ti2::equalizer::enabledBands(baseSettings_) & ti2::equalizer::midBand) && (legacyModules_ & eqModule);
    }
    static constexpr unsigned bit(EffectModule module){return 1u<<static_cast<unsigned>(module);}
    bool admit(EffectModule module,bool enabled){
        if(enabled)activeModules_|=bit(module);
        else if(activeModules_&bit(module)){
            activeModules_&=~bit(module);
            extended_.resetModule(module);
            if(module==EffectModule::chorus)resetChorus();
            else if(module==EffectModule::delay)for(auto& d:delay_)d.reset();
            else if(module==EffectModule::distortion){tiDistortion_.reset();}
            else if(module==EffectModule::reverb){room_.reset();for(auto& c:comb_)for(auto& d:c)d.reset();for(auto& c:allpass_)for(auto& d:c)d.reset();damping_={};}
        }
        return enabled;
    }
    void resetChorus() {
        for (auto& line : chorus_) line.reset();
        phase_ = 0.0;
        classicChorusStarted_ = false;
    }
    bool tracksClassicChorusCarriers() const noexcept {
        return importedTI_ && !researchModels_ && baseSettings_.chorusType==1;
    }
    bool tracksRoomSendCarrier() const noexcept {
        return importedTI_ && !researchModels_;
    }
    std::optional<Stereo> processExpandedClassicChorusStage(Stereo input,const std::array<double,3>& controls) {
        // An empty result preserves Expanded's existing portable Chorus path.
        if (!recoveredClassicChorus_) return {};
        const double rate = controls[0];
        const double depth = controls[1];
        const double mix = controls[2];
        const bool enabled = admit(EffectModule::chorus, baseSettings_.chorusEnabled &&
            baseSettings_.chorusType && (mix > 0.0 || classicChorusStarted_));
        if (!enabled) return input;
        const auto output = processClassicChorus(input, depth, mix);
        // Match the ordinary consumer: silence before the first input does
        // not advance this ring's modulation phase.
        if (classicChorusStarted_) {
            phase_ += rate / rate_;
            if (phase_ >= 1.0) phase_ -= 1.0;
        }
        return output;
    }
    Stereo processClassicChorus(Stereo input, double depthMs, double mix) {
        if (!classicChorusStarted_) {
            if (input.left == 0.0 && input.right == 0.0) return input;
            classicChorusStarted_ = true;
        }
        recordWetWork(EffectModule::chorus);
        // P:$50C43/$50C4D derive modulation span from the base delay.
        // Fractional reads interpolate the two neighboring history samples.
        const double span = classicChorusDelay_ * depthMs * (127.0 / (8.0 * 128.0));
        double offset = 0.0;
        if (span != 0.0) {
            offset = classicChorusWaveform_ == 1
                ? span * (1.0 - 2.0 * std::abs(phase_ - .5))
                : span * .5 * (1.0 - std::cos(2.0 * pi * phase_));
        }
        const double left = chorus_[0].read(1.0 + classicChorusDelay_ - offset);
        const double right = chorus_[1].read(1.0 + classicChorusDelay_ - span + offset);
        // The delayed input is multiplied by the bipolar feedback before
        // the original fixed-width delay-memory store.
        constexpr double maximum = 8388607.0 / 8388608.0;
        chorus_[0].write(std::clamp(input.left + classicChorusFeedback_ * left, -1.0, maximum));
        chorus_[1].write(std::clamp(input.right + classicChorusFeedback_ * right, -1.0, maximum));
        const auto weights = ti2::classicChorusMix(mix);
        return {input.left * weights[0] + left * weights[1],
                input.right * weights[0] + right * weights[1]};
    }
    unsigned activeModules_=0;
    static constexpr unsigned eqModule = 1, filterBankModule = 2, phaserModule = 4,
        chorusModule = 8, delayModule = 16, reverbModule = 32, reverbControlRoutes = 64, delayColorRoute = 128;
    unsigned legacyModules_ = 0;
    Stereo processTIDistortion(Stereo input, double drive, double mix) {
        const auto wet = tiDistortion_.process({input.left, input.right}, drive);
        if (mix == 0.0) return input;
        if (mix == 1.0) return {wet[0], wet[1]};
        const auto weight = ti2::LegacyDistortion::mixWeight(mix);
        return {blend(input.left, wet[0], weight), blend(input.right, wet[1], weight)};
    }

    EffectsSettings baseSettings_{};
    std::array<double, 128> matrixOffsets_{};
    std::optional<std::int32_t> arpPhaserFrequencyDeltaQ16_{};
    double tempo_ = 120.0;
    ExtendedEffects extended_;
    ti2::LegacyDistortion tiDistortion_;
    ti2::distortion_classic_word::CommonRuntime nativeCommonDistortion_;
    ti2::distortion_rate_word::ModernRuntime nativeModernReducers_;
    ti2::distortion_rate_word::LegacyRuntime nativeLegacyReducers_;
    ti2::distortion_classic_word::LegacyCommonRuntime nativeLegacyCommonDistortion_;
    ti2::distortion_classic_word::PrimaryRuntime nativePrimaryDistortion_;
    ti2::distortion_classic_word::WaveShaperRuntime nativeWaveShaper_;
    std::shared_ptr<const ti2::FilterTables> waveAtlas_;
    ti2::distortion_spice_word::Runtime nativeSpiceDistortion_;
    ti2::AnalogBoost analogBoost_;
    ti2::character::Bus nativeCharacter_;
    ti2::character::Effect character_;
    ti2_phaser::Runtime phaser_;
    ti2::equalizer::Runtime equalizer_;
    ti2::room::Runtime room_;
    ti2::classic_delay::StaticRuntime staticDelay_;
    std::array<std::int32_t, 37> classicChorusRateCurve_{};
    double classicChorusDelay_ = 0.0, classicChorusFeedback_ = 0.0;
    bool classicChorusRateCurveLoaded_ = false, recoveredClassicChorus_ = false, classicChorusStarted_ = false;
    std::uint8_t classicChorusWaveform_ = 0;
    bool expanded_ = false;
#ifdef VIRION_PRESET_FEATURE_AUDIT
    std::uint64_t presetChorusNonzeroInputs_=0;
#endif
    bool researchModels_=false,importedTI_=false,staticEqualizer_=false,staticPhaserProfile_=false;
    bool legacySendCurve_ = false;
    std::optional<ti2::tape_delay::FreeTimeControl> tapeFreeTime_;
    double legacyDelayMix_=-1.;std::array<double,2> legacyDelaySend_{};
    double legacyFeedbackReverbMix_=-1.;std::array<double,2> legacyReverbWeights_{};
    enum Control : std::size_t { drive, distortionMix, chorusRate, chorusDepth, chorusMix,
        delayTime, delayFeedback, delayMix, reverbSize, reverbDamping, reverbMix, controlCount };
    static double blend(double dry, double wet, double mix) { return dry + mix * (wet - dry); }
    std::array<Smoother, controlCount> controls_{};
    std::array<DelayLine, 2> chorus_, delay_;
    static constexpr std::array<double,4> combSeconds_{{.0297,.0371,.0411,.0437}};
    static constexpr std::array<double,2> allpassSeconds_{{.005,.0017}};
    std::array<std::array<DelayLine,4>,2> comb_;
    std::array<std::array<DelayLine,2>,2> allpass_;
    std::array<std::array<double,4>,2> damping_{},combLength_{};
    std::array<std::array<double,2>,2> allpassLength_{};
    double rate_ = 48000.0, phase_ = 0.0;
};
} // namespace virion
