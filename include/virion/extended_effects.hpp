#pragma once
#include "ti2_filter.hpp"
#include <dsp_lab/runtime_filters.hpp>
#include "effects_common.hpp"
#include "patch.hpp"
#include "ti2_effect_presets.hpp"
#include "ti2_effect_send.hpp"
#include "ti2_equalizer_controls.hpp"
#include "ti2_distortion_parameters.hpp"
#include "ti2_filterbank_carrier.hpp"
#include "ti2_tape_clock.hpp"
#include "ti2_vari_slope.hpp"
#include <complex>
#include <optional>

namespace virion {
// Native processors. Firmware selector/profile data is separate from proof of
// complete TI2 topology, gain, interpolation and MIDI-performance equivalence.
class ExtendedEffects : public EffectWork {
    static constexpr unsigned eqLowBand=1u<<0,eqMidBand=1u<<1,eqHighBand=1u<<2;
    struct Biquad {
        double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
        void reset(){z1=z2=0;}
        double process(double x){
            // Preserve DF2-transposed state, double precision and denormal floor.
            return dsp_lab::runtime::biquadTransposed(x,b0,b1,b2,a1,a2,z1,z2,1e-20);
        }
        void setTIShelf(double frequency,double db,double rate,bool high) {
            const double pole=ti2::shelfEqualizerPole(frequency,db,rate,high);
            const double amount=std::exp2(db/6.)-1.;
            const double weight=.5*amount*(high?1+pole:1-pole);
            b0=1+weight;b1=-pole+(high?-weight:weight);b2=a2=0;a1=-pole;
        }
        void set(double frequency,double q,double db,double rate,int kind,double maximum=.45){
            const double w=2*pi*std::clamp(frequency,10.,rate*maximum)/rate,c=std::cos(w),s=std::sin(w);
            const double A=std::pow(10.,db/40),alpha=s/(2*std::max(.1,q));double n=1;
            if(kind==0){b0=1+alpha*A;b1=-2*c;b2=1-alpha*A;n=1+alpha/A;a1=-2*c;a2=1-alpha/A;}
            else if(kind==1||kind==2){const double t=2*std::sqrt(A)*s/std::sqrt(2.);
                if(kind==1){b0=A*((A+1)-(A-1)*c+t);b1=2*A*((A-1)-(A+1)*c);b2=A*((A+1)-(A-1)*c-t);n=(A+1)+(A-1)*c+t;a1=-2*((A-1)+(A+1)*c);a2=(A+1)+(A-1)*c-t;}
                else {b0=A*((A+1)+(A-1)*c+t);b1=-2*A*((A-1)+(A+1)*c);b2=A*((A+1)+(A-1)*c-t);n=(A+1)-(A-1)*c+t;a1=2*((A-1)-(A+1)*c);a2=(A+1)-(A-1)*c-t;}}
            else {n=1+alpha;a1=-2*c;a2=1-alpha;if(kind==3){b0=(1-c)*.5;b1=1-c;b2=b0;}else if(kind==4){b0=(1+c)*.5;b1=-(1+c);b2=b0;}else {b0=alpha;b1=0;b2=-alpha;}}
            b0/=n;b1/=n;b2/=n;a1/=n;a2/=n;
        }
    };
    static EffectsSettings sanitizeSettingsForRate(const EffectsSettings& value,double rate,bool tiEqualizer) {
        auto settings=sanitized(value);
        if(tiEqualizer)
            settings.eqMidFrequencyHz=bounded(value.eqMidFrequencyHz,10.,rate*.4999,1000.);
        return settings;
    }
    static void configureEqualizer(std::array<Biquad,3>& bands,const EffectsSettings& settings,
                                   double rate,bool tiEqualizer) {
        if(tiEqualizer) {
            bands[0].setTIShelf(settings.eqLowFrequencyHz,settings.eqLowGainDb,rate,false);
            bands[2].setTIShelf(settings.eqHighFrequencyHz,settings.eqHighGainDb,rate,true);
        } else {
            bands[0].set(settings.eqLowFrequencyHz,.707,settings.eqLowGainDb,rate,1);
            bands[2].set(settings.eqHighFrequencyHz,.707,settings.eqHighGainDb,rate,2);
        }
        bands[1].set(settings.eqMidFrequencyHz,settings.eqMidQ,settings.eqMidGainDb,rate,0,tiEqualizer?.4999:.45);
    }
    static unsigned enabledEqualizerBands(const EffectsSettings& settings) noexcept {
        return (settings.eqLowEnabled?eqLowBand:0u) | (settings.eqMidEnabled?eqMidBand:0u) |
            (settings.eqHighEnabled?eqHighBand:0u);
    }
    void updateEqualizerActivity(const EffectsSettings& next) {
        // An explicit bypass discards only that band's old filter history.
        const unsigned disabled=enabledEqualizerBands(settings_) & ~enabledEqualizerBands(next);
        if(disabled)for(auto& channel:eq_)for(std::size_t band=0;band<channel.size();++band)
            if(disabled & (1u<<band))channel[band].reset();
        activeEqualizerBands_=activeEqualizerBands(next);
    }
public:
    struct EqualizerSection {
        double b0=1,b1=0,b2=0,a1=0,a2=0;
    };
    static unsigned activeEqualizerBands(const EffectsSettings& settings) noexcept {
        if(!settings.eqEnabled)return 0;
        const unsigned nonflat=(std::abs(settings.eqLowGainDb)>1e-10?eqLowBand:0u) |
            (std::abs(settings.eqMidGainDb)>1e-10?eqMidBand:0u) |
            (std::abs(settings.eqHighGainDb)>1e-10?eqHighBand:0u);
        return enabledEqualizerBands(settings) & nonflat;
    }
    static std::array<EqualizerSection,3> equalizerCoefficients(const EffectsSettings& value,
                                                               double rate,bool tiEqualizer) {
        const auto settings=sanitizeSettingsForRate(value,rate,tiEqualizer);
        std::array<EqualizerSection,3> coefficients{};
        const unsigned activeBands=activeEqualizerBands(settings);
        if(!activeBands)return coefficients;
        std::array<Biquad,3> bands{};
        configureEqualizer(bands,settings,rate,tiEqualizer);
        for(std::size_t i=0;i<bands.size();++i) {
            if(!(activeBands & (1u<<i)))continue;
            const auto& band=bands[i];
            coefficients[i]={band.b0,band.b1,band.b2,band.a1,band.a2};
        }
        return coefficients;
    }
    ExtendedEffects(){configureDerived();}
    void prepare(double rate){
        settingsPrepared_=false;rate_=rate;
        for(auto& d:chorus_)d.prepare(size_t(rate*.09)+4);
        for(auto& d:delay_)d.prepare(size_t(rate*8.1)+4);
        for(auto& d:comb_)d.prepare(size_t(rate*.1)+4);
        for(auto& d:predelay_)d.prepare(size_t(rate*4.1)+4);
        for(auto& channel:reverb_)for(auto& d:channel)d.prepare(size_t(rate*.13)+4);
        for(auto& channel:diffuser_)for(auto& d:channel)d.prepare(size_t(rate*.04)+4);
        for(auto& d:atomizer_)d.prepare(size_t(rate*8.1)+4);
        // Every ring was just cleared by prepare; settings do not write samples.
        delayStateDirty_=false;
        for(size_t n=0;n<hilbert_.size();++n){const int k=int(n)-31;hilbert_[n]=k&&std::abs(k)%2?2./(pi*k)*(.54-.46*std::cos(2*pi*n/62)):0;}
        setSettings(EffectsSettings{},120);reset();
    }
    void setPresets(const ti2::EffectPresets& presets){presets_=presets;hasPresets_=true;configureReverb();}
    bool hasPresets()const{return hasPresets_;}
    void setTICharacterProfile(bool enabled) {
        if(tiCharacterProfile_==enabled)return;
        tiCharacterProfile_=enabled;
        settingsPrepared_=false;
        resetModule(EffectModule::character);
    }
    void setTICabinetProfile(bool enabled) {
        if(tiCabinetProfile_==enabled)return;
        tiCabinetProfile_=enabled;
        settingsPrepared_=false;
        resetModule(EffectModule::character);
    }
    bool usesTICabinet() const noexcept {return tiCabinetProfile_;}
    void setTIEqualizerProfile(bool enabled) {
        if(enabled!=tiEqualizerProfile_){tiEqualizerProfile_=enabled;settingsPrepared_=false;}
    }
    void setTITapeClockProfile(bool enabled) {
        if(enabled!=tiTapeClockProfile_){tiTapeClockProfile_=enabled;settingsPrepared_=false;}
    }
    void setTIVariSlopeProfile(bool enabled) {
        if(enabled==tiVariSlopeProfile_)return;
        tiVariSlopeProfile_=enabled;
        settingsPrepared_=false;
        if(settings_.filterBankType==ti2::bpVariSlopeType)
            resetModule(EffectModule::filterBank);
    }
    bool usesTIVariSlope() const {
        return tiVariSlopeProfile_ && settings_.filterBankType==ti2::bpVariSlopeType;
    }
    void setTICarrierFilterBankProfile(bool enabled) {
        if(tiCarrierFilterBankProfile_==enabled)return;
        tiCarrierFilterBankProfile_=enabled;
        settingsPrepared_=false;
        resetModule(EffectModule::filterBank);
    }
    bool usesTICarrierFilterBank() const noexcept {
        return tiCarrierFilterBankProfile_ && (settings_.filterBankType==1 || settings_.filterBankType==2);
    }
    // Copy the table for both return paths. Expanded Effects remains an
    // independent comparison option.
    void setTI2SendCurve(const std::array<std::int32_t,33>* sustain, bool expanded){
        hasSendCurve_=sustain!=nullptr;sendCurve_=hasSendCurve_&&expanded;if(sustain)sendSustain_=*sustain;
        delaySendMix_=-1.;
        configureSendWeights();
    }
    std::array<double,2> classicDelaySendWeights(double mix) const {
        return ti2::effectSendWeights(sendSustain_,mix,true);
    }
    std::array<double,2> tiReverbSendWeights(double mix) const {
        return ti2::effectSendWeights(sendSustain_,mix,false);
    }
    std::array<double,2> preparedDelayTimes() const { return {delayL_,delayR_}; }
    void setSettings(const EffectsSettings& value,double tempo){
        const auto next=sanitizeSettingsForRate(value,rate_,tiEqualizerProfile_);
        const double nextTempo=bounded(tempo,20.,300.,120.);
        if(settingsPrepared_ && sameSettings(next,settings_) && sameControl(nextTempo,tempo_))return;
        settingsPrepared_=true;

        if(next.atomizerMode!=settings_.atomizerMode || next.atomizerBeats!=settings_.atomizerBeats){atomizerAnchored_=false;atomizerPhase_=0;}
        if((tiVariSlopeProfile_ && (next.filterBankType==ti2::bpVariSlopeType)!=usesTIVariSlope()) ||
           (tiCarrierFilterBankProfile_ && next.filterBankType!=settings_.filterBankType &&
            (usesTICarrierFilterBank() || next.filterBankType==1 || next.filterBankType==2)))
            resetModule(EffectModule::filterBank);
        else if(usesTIVariSlope() && !next.filterBankEnabled)
            resetVariSlope();
        updateEqualizerActivity(next);
        settings_=next;tempo_=nextTempo;
        for(auto& eq:eq_)configureEqualizer(eq,settings_,rate_,tiEqualizerProfile_);
        configureDelayTimes();
        for(unsigned c=0;c<2;++c){delayTone_[c].set(settings_.delayBandwidthHz,.707,0,rate_,3);distTone_[c].set(settings_.distortionHighCutHz,.707,0,rate_,3);}
        configureReverb();configureDerived();
    }
    // Called after setSettings with bounded, continuously modulated controls.
    // Rebuild only the coefficients that depend on the moved targets.
    void setModulatedSettings(const EffectsSettings& next) {
        const bool midEqChanged = next.eqMidGainDb != settings_.eqMidGainDb ||
            next.eqMidFrequencyHz != settings_.eqMidFrequencyHz || next.eqMidQ != settings_.eqMidQ;
        const bool delayTimeChanged = next.delaySeconds != settings_.delaySeconds;
        const bool sendChanged = next.delayMix != settings_.delayMix || next.reverbMix != settings_.reverbMix;
        const bool decayChanged = next.reverbSize != settings_.reverbSize;
        const bool predelayChanged = next.reverbPredelayMs != settings_.reverbPredelayMs;
        const bool filterBankChanged = next.filterBankFrequencyHz != settings_.filterBankFrequencyHz ||
            next.filterBankResonanceQ != settings_.filterBankResonanceQ || next.combNote != settings_.combNote ||
            (usesTIVariSlope() && (next.filterBankShapeL!=settings_.filterBankShapeL ||
                                   next.filterBankSlope!=settings_.filterBankSlope)) ||
            (usesTICarrierFilterBank() && (next.filterBankMix!=settings_.filterBankMix ||
                next.frequencyShiftHz!=settings_.frequencyShiftHz || next.filterBankShapeL!=settings_.filterBankShapeL ||
                next.filterBankShapeR!=settings_.filterBankShapeR));
        updateEqualizerActivity(next);
        settings_ = next;
        if (midEqChanged && next.eqMidEnabled)
            for (auto& eq : eq_) eq[1].set(next.eqMidFrequencyHz,next.eqMidQ,next.eqMidGainDb,rate_,0,tiEqualizerProfile_?.4999:.45);
        if (delayTimeChanged) configureDelayTimes();
        if (sendChanged) configureSendWeights();
        if (decayChanged) configureReverbGain();
        if (predelayChanged) configureReverbPredelay();
        if (filterBankChanged) configureFilterBank();
    }
    Stereo processTIEqualizer(Stereo input) {
        return {equalize(input.left,0),equalize(input.right,1)};
    }
    bool hasActiveEqualizer() const {
        return activeEqualizerBands_!=0;
    }
    Stereo processTICharacter(Stereo input) {
        if(!admit(EffectModule::character,characterActive()))return input;
        recordWetWork(EffectModule::character);
        std::array<double,2> x{{character(input.left,0),character(input.right,1)}};
        widen(x);
        return {x[0],x[1]};
    }
    Stereo processTIAtomizer(Stereo input) {
        delayStateDirty_=true;
        const auto result=atomizer({input.left,input.right});
        return {result[0],result[1]};
    }
    Stereo processTIFilterBank(Stereo input) {
        if(usesTIVariSlope()) {
            if(!settings_.filterBankEnabled)return input;
            recordWetWork(EffectModule::filterBank);
            // TI BP VariSlope is an insert. Its stored Mix byte is inactive.
            return {processVariSlope(input.left,0),processVariSlope(input.right,1)};
        }
        const auto result=filterBank({input.left,input.right});
        return {result[0],result[1]};
    }
    Stereo processTIPhaser(Stereo input) {
        const auto result=phaser({input.left,input.right});
        if(active(EffectModule::phaser))phaserPhase_=fract(phaserPhase_+settings_.phaserRateHz/rate_);
        return {result[0],result[1]};
    }
    enum class ChorusProfile { native, importedClassic, importedRotary };
    Stereo processTIChorus(Stereo input,std::array<DelayLine,2>& history,double phase,double depth,double mix,
                           ChorusProfile profile = ChorusProfile::native) {
        const auto result=chorus({input.left,input.right},history,phase,depth,mix,profile);
        return {result[0],result[1]};
    }
    Stereo processTIDelay(Stereo input,std::array<DelayLine,2>& history,double seconds,double feedback,double mix,bool sendCurve,bool classicBandwidthBypass=false,bool tapeDrySend=false,
                          const std::array<double,2>* tapeTargets=nullptr) {
        delayStateDirty_=true;
        const auto result=delay({input.left,input.right},history,sendCurve,seconds,feedback,mix,classicBandwidthBypass,tapeDrySend,tapeTargets);
        if(active(EffectModule::delay))delayPhase_=fract(delayPhase_+settings_.delayModRateHz/rate_);
        return {result[0],result[1]};
    }
    void setClassicDelayColorTables(const ti2::FilterTables& tables) {
        classicColorTablesLoaded_=tables.hasFullVoiceSaturation;
        classicColorPairs_=tables.voiceSaturationFilter;
        classicColorRateOffsets_={tables.voiceSaturationRateCompensation[1],
                                  tables.voiceSaturationRateCompensation[3]};
        classicColorCached_=-2.;
        classicColorInput_=classicColorOutput_=0.;
    }
    bool hasClassicDelayColor()const noexcept {
        return classicColorTablesLoaded_ && (rate_==48000. || rate_==44100.);
    }
    double filterClassicDelayColor(double input) {
        if(settings_.delayColor!=classicColorCached_) {
            classicColorCached_=settings_.delayColor;
            const double coordinate=std::clamp(64.*(1.+settings_.delayColor),0.,127.);
            const auto left=std::min(126u,unsigned(coordinate));
            const auto rateOffset=classicColorRateOffsets_[rate_==44100.];
            const auto first=ti2::classicDelayColorWords(classicColorPairs_,left,rateOffset);
            const auto second=ti2::classicDelayColorWords(classicColorPairs_,left+1,rateOffset);
            for(unsigned i=0;i<3;++i)
                classicColorCoefficients_[i]=blend(double(first[i]),double(second[i]),coordinate-left)/8388608.;
        }
        const auto& c=classicColorCoefficients_;
        const double output=dsp_lab::runtime::biquadValue<dsp_lab::runtime::BiquadArithmetic::sequential>(
            input,c[2],c[1],0.,-c[0],0.,classicColorInput_,0.,classicColorOutput_,0.);
        classicColorInput_=input;
        classicColorOutput_=std::abs(output)<1e-30 ? 0. : output;
        return output;
    }
    // The legacy adapter retains its mix/size/damping smoothers, while all
    // room selections now consume the same recovered profile resource.
    Stereo processTIReverb(Stereo input,double size,double damping,double mix) {
        delayStateDirty_=true;
        if(settings_.reverbSize!=size){settings_.reverbSize=size;configureReverbGain();}
        settings_.reverbDamping=damping;
        if(settings_.reverbMix!=mix){settings_.reverbMix=mix;configureSendWeights();}
        const auto result=reverb({input.left,input.right});
        return {result[0],result[1]};
    }
    // A bypass transition discards the wet tail. Logical delay reset masks
    // stale samples in constant time; re-enable starts with empty history.
    void resetModule(EffectModule module) {
        activeModules_&=~bit(module);
        switch(module) {
        case EffectModule::character:
            characterLow_={};
            for(auto& channel:cabinet_)for(auto& filter:channel)filter.reset();
            break;
        case EffectModule::equalizer:for(auto& c:eq_)for(auto& f:c)f.reset();break;
        case EffectModule::distortion:
            low_={};distPrevious_={};
            for(auto& f:distTone_)f.reset();break;
        case EffectModule::filterBank:
            for(auto& d:comb_)d.reset();bankLow_={};bankBand_={};bankPole_={};hilbertHistory_={};ringPhase_=0;sample_=0;
            resetVariSlope();break;
        case EffectModule::chorus:
            for(auto& d:chorus_)d.reset();chorusFeedback_={};chorusLow_={};phase_=0;break;
        case EffectModule::phaser:phaserState_={};phaserPrevious_={};phaserPhase_=0;break;
        case EffectModule::delay:
            for(auto& d:delay_)d.reset();for(auto& f:delayTone_)f.reset();
            classicColorInput_=classicColorOutput_=0.;
            delayLow_={};delayPrevious_={delayL_,delayR_};delayPhase_=0;break;
        case EffectModule::reverb:
            for(auto& d:predelay_)d.reset();
            legacyClockedReverbIngress_=false;
            for(auto* group:{&reverb_,&diffuser_})for(auto& c:*group)for(auto& d:c)d.reset();
            reverbDamp_={};reverbLast_={};break;
        case EffectModule::atomizer:
            for(auto& d:atomizer_)d.reset();atomizerWrites_=atomizerStart_=0;
            atomizerPhase_=0;atomizerAnchored_=false;break;
        case EffectModule::count:break;
        }
    }
    Stereo processTIReverbIngress(Stereo input) {
        return processTIReverbIngress(input,settings_.reverbMix);
    }
    Stereo processTIReverbIngress(Stereo input,double effectiveMix) {
        if(!admit(EffectModule::reverb,settings_.reverbEnabled&&settings_.reverbMode&&effectiveMix>0))return input;
        delayStateDirty_=true;recordWetWork(EffectModule::reverb);
        const auto previous=reverbLast_;
        return {reverbInput(input.left,previous,0),reverbInput(input.right,previous,1)};
    }
    Stereo processLegacyClockedReverbIngress(Stereo input) {
        // The clock delays the input to the room while leaving the dry output
        // sample-aligned. Use the existing prepared predelay rings.
        if (!legacyClockedReverbIngress_) {
            for (auto& line:predelay_) line.reset();
            legacyClockedReverbIngress_=true;
        }
        delayStateDirty_=true;
        const Stereo delayed{predelay_[0].read(legacyClockedReverbSamples_),
                             predelay_[1].read(legacyClockedReverbSamples_)};
        predelay_[0].write(input.left);
        predelay_[1].write(input.right);
        return delayed;
    }
    void endLegacyClockedReverbIngress() {
        if (!legacyClockedReverbIngress_) return;
        for (auto& line:predelay_) line.reset();
        legacyClockedReverbIngress_=false;
    }
    Stereo processTIReverbColor(Stereo wet) {
        if(!active(EffectModule::reverb))return wet;
        return {reverbOutput(wet.left,0),reverbOutput(wet.right,1)};
    }
    // False preserves only already-zero ring storage/cursors; all scalar history resets.
    void reset(bool clearDelayBuffers=true){
        if(clearDelayBuffers && delayStateDirty_) {
            for(auto* group:{&chorus_,&delay_,&comb_,&predelay_,&atomizer_})for(auto& d:*group)d.reset();
            for(auto* group:{&reverb_,&diffuser_})for(auto& c:*group)for(auto& d:c)d.reset();
        }
        if(clearDelayBuffers)delayStateDirty_=false;
        classicColorInput_=classicColorOutput_=0.;classicColorCached_=-2.;
        legacyClockedReverbIngress_=false;
        resetVariSlope();
        for(auto& c:eq_)for(auto& b:c)b.reset();
        for(auto& b:delayTone_)b.reset();
        for(auto& b:distTone_)b.reset();
        for(auto& channel:cabinet_)for(auto& filter:channel)filter.reset();
        low_={};chorusLow_={};delayLow_={};characterLow_={};distPrevious_={};chorusFeedback_={};phaserState_={};phaserPrevious_={};bankLow_={};bankBand_={};bankPole_={};hilbertHistory_={};reverbDamp_={};reverbLast_={};delayPrevious_={delayL_,delayR_};atomizerWrites_=atomizerStart_=0;atomizerPhase_=0;atomizerAnchored_=false;phase_=delayPhase_=ringPhase_=phaserPhase_=0;sample_=0;noise_=0x68127531;activeModules_=0;
    }
    std::optional<Stereo> processDistortion(Stereo input,bool usePortableTransfer=true) {
        const auto& s=settings_;
        // These selectors belong to native graph owners, including Mix0 visits.
        // A standalone portable caller must supply that owner rather than
        // selecting a different transfer or treating the request as bypass.
        if(usePortableTransfer&&ti2::distortion_parameters::enabled(s)&&((s.distortionType>=1&&s.distortionType<=3)||(s.distortionType>=5&&s.distortionType<=25))) {
            admit(EffectModule::distortion,false);
            return std::nullopt;
        }
        if(!admit(EffectModule::distortion,usePortableTransfer&&ti2::distortion_parameters::enabled(s)&&s.distortionType&&s.distortionMix>0))return input;
        recordWetWork(EffectModule::distortion);
        std::array<double,2> x{{input.left,input.right}};
        for(unsigned c=0;c<2;++c) {
            const double dry=x[c];
            double wet=0;
            const unsigned quality=s.distortionQuality;
            for(unsigned n=0;n<quality;++n)wet+=distort(distPrevious_[c]+(dry-distPrevious_[c])*(n+1)/quality);
            distPrevious_[c]=dry;wet/=quality;
            low_[c]+=.05*(dry-low_[c]);wet+=s.distortionTreble*(dry-low_[c]);
            x[c]=blend(dry,distTone_[c].process(wet),s.distortionMix);
        }
        return Stereo{x[0],x[1]};
    }
    const EffectsSettings& settings() const noexcept {return settings_;}
    Stereo process(Stereo input){
        return process(input,
            [this](Stereo signal)->std::optional<Stereo>{return processDistortion(processTIEqualizer(signal));},
            [](Stereo signal){return signal;},
            [this](Stereo signal)->std::optional<Stereo>{return processTIPhaser(signal);});
    }
    template<class InsertStage,class PostInsertStage,class PhaserStage>
    Stereo process(Stereo input,InsertStage inserts,PostInsertStage postInsert,PhaserStage phaserStage,
                   bool imported=false,bool importedSend=false){
        return process(input,inserts,postInsert,phaserStage,imported,importedSend,
                       [](Stereo signal){return signal;});
    }
    template<class InsertStage,class PostInsertStage,class PhaserStage,class CharacterStage>
    Stereo process(Stereo input,InsertStage inserts,PostInsertStage postInsert,PhaserStage phaserStage,
                   bool imported,bool importedSend,CharacterStage characterStage,bool filterBankBeforeInserts=false){
        return process(input,inserts,postInsert,phaserStage,imported,importedSend,characterStage,
                       [](Stereo signal){return signal;},
                       [](Stereo)->std::optional<Stereo>{return {};},false,
                       [](Stereo)->std::optional<Stereo>{return std::nullopt;},filterBankBeforeInserts);
    }
    template<class InsertStage,class PostInsertStage,class PhaserStage,class CharacterStage,class PostChorusStage>
    Stereo process(Stereo input,InsertStage inserts,PostInsertStage postInsert,PhaserStage phaserStage,
                   bool imported,bool importedSend,CharacterStage characterStage,PostChorusStage postChorusStage){
        return process(input,inserts,postInsert,phaserStage,imported,importedSend,
                       characterStage,postChorusStage,
                       [](Stereo)->std::optional<Stereo>{return {};});
    }
    template<class InsertStage,class PostInsertStage,class PhaserStage,class CharacterStage,class PostChorusStage,class ChorusStage>
    Stereo process(Stereo input,InsertStage inserts,PostInsertStage postInsert,PhaserStage phaserStage,
                   bool imported,bool importedSend,CharacterStage characterStage,PostChorusStage postChorusStage,
                   ChorusStage chorusStage,bool phaserBeforeChorus=false){
        return process(input,inserts,postInsert,phaserStage,imported,importedSend,characterStage,
                       postChorusStage,chorusStage,phaserBeforeChorus,
                       [](Stereo)->std::optional<Stereo>{return std::nullopt;});
    }
    template<class InsertStage,class PostInsertStage,class PhaserStage,class CharacterStage,class PostChorusStage,class ChorusStage,class ReverbStage>
    Stereo process(Stereo input,InsertStage inserts,PostInsertStage postInsert,PhaserStage phaserStage,
                   bool imported,bool importedSend,CharacterStage characterStage,PostChorusStage postChorusStage,
                   ChorusStage chorusStage,bool phaserBeforeChorus,ReverbStage reverbStage,bool filterBankBeforeInserts=false){
        return process(input,inserts,postInsert,phaserStage,imported,importedSend,characterStage,
                       postChorusStage,chorusStage,phaserBeforeChorus,reverbStage,filterBankBeforeInserts,
                       [](Stereo)->std::optional<Stereo>{return std::nullopt;});
    }
    template<class InsertStage,class PostInsertStage,class PhaserStage,class CharacterStage,class PostChorusStage,class ChorusStage,class ReverbStage,class DelayStage>
    Stereo process(Stereo input,InsertStage inserts,PostInsertStage postInsert,PhaserStage phaserStage,
                   bool imported,bool importedSend,CharacterStage characterStage,PostChorusStage postChorusStage,
                   ChorusStage chorusStage,bool phaserBeforeChorus,ReverbStage reverbStage,bool filterBankBeforeInserts,
                   DelayStage delayStage){
        // Native and portable inserts share the expanded time effects.
        delayStateDirty_=true;
        const auto& s=settings_;std::array<double,2> x{{input.left,input.right}};
        // Native Character0 runs through the final part-stage callback below.
        const bool color=admit(EffectModule::character,characterActive()&&!((tiCharacterProfile_||s.ti2CharacterRawValid)&&s.characterType==0));
        const bool cabinet=color&&tiCabinetProfile_;
        // Effects supplies imported only for its nonresearch imported path.
        const bool lateCabinet=cabinet&&imported&&s.expanded&&s.characterType==8;
        if(color)recordWetWork(EffectModule::character);
        if(color&&!cabinet)for(unsigned c=0;c<2;++c)x[c]=character(x[c],c);
        if(filterBankBeforeInserts){const auto bank=processTIFilterBank({x[0],x[1]});x={bank.left,bank.right};}
        const auto inserted=inserts({x[0],x[1]});
        if(!inserted)return {};
        x={inserted->left,inserted->right};
        if(cabinet&&!lateCabinet)for(unsigned c=0;c<2;++c)x[c]=character(x[c],c);
        if(color&&!lateCabinet)widen(x);
        const auto post=postInsert({x[0],x[1]});
        x={post.left,post.right};
        if(!filterBankBeforeInserts){const auto bank=processTIFilterBank({x[0],x[1]});x={bank.left,bank.right};}
        // The same optional Phaser consumer executes exactly once. Its empty
        // result is a hard failure, not a request for portable Chorus fallback.
        if(phaserBeforeChorus){
            const auto phased=phaserStage({x[0],x[1]});
            if(!phased)return {};
            x={phased->left,phased->right};
        }
        const auto recoveredChorus=chorusStage({x[0],x[1]});
        if(recoveredChorus)x={recoveredChorus->left,recoveredChorus->right};
        else x=chorus(x,chorus_,phase_,s.chorusDepthMs,s.chorusMix,imported&&s.chorusType==1?ChorusProfile::importedClassic:ChorusProfile::native);
        const auto afterChorus=postChorusStage({x[0],x[1]});x={afterChorus.left,afterChorus.right};
        if(!phaserBeforeChorus){
            const auto phased=phaserStage({x[0],x[1]});
            if(!phased)return {};
            x={phased->left,phased->right};
        }
        const bool classicDelay=s.delayMode>=1&&s.delayMode<=22;
        // All positive Classic records share receiver113 / the Send preamble.
        // Keep bandwidth admission separate from the shared Send policy.
        const bool classicSendFamily=s.delayType==0&&s.delayMode>=1&&s.delayMode<=22;
        const bool classicDelaySend=sendCurve_||(importedSend&&classicSendFamily);
        const bool expandedTapeDrySend=imported&&s.delayType==1;
        if(const auto recoveredDelay=delayStage({x[0],x[1]})) {
            if(active(EffectModule::delay))resetModule(EffectModule::delay);
            x={recoveredDelay->left,recoveredDelay->right};
        } else x=delay(x,delay_,classicDelaySend,delayTime_,s.delayFeedback,s.delayMix,imported&&classicDelay,expandedTapeDrySend);
        if(const auto room=reverbStage({x[0],x[1]})) {
            // Replace only the reverb wet owner; do not revive its portable
            // history after a later native-to-portable transition.
            if(active(EffectModule::reverb))resetModule(EffectModule::reverb);
            x={room->left,room->right};
        } else x=reverb(x,importedSend);
        // Placement-only candidate: MAIN's common Character ports follow the
        // Classic Reverb caller. Keep the existing Cabinet transfer/history;
        // its original word clock and bus bridge remain separate questions.
        if(lateCabinet) {
            for(unsigned c=0;c<2;++c)x[c]=character(x[c],c);
            widen(x);
        }
        const auto characterized=characterStage({x[0],x[1]});
        x={characterized.left,characterized.right};
        x=atomizer(x);
        if(active(EffectModule::chorus))phase_=fract(phase_+s.chorusRateHz/rate_);
        if(active(EffectModule::delay))delayPhase_=fract(delayPhase_+s.delayModRateHz/rate_);
        return {finite(x[0]),finite(x[1])};
    }
private:
    static constexpr unsigned bit(EffectModule module){return 1u<<static_cast<unsigned>(module);}
    bool active(EffectModule module)const{return (activeModules_&bit(module))!=0;}
    bool admit(EffectModule module,bool enabled){
        if(enabled)activeModules_|=bit(module);
        else if(active(module))resetModule(module);
        return enabled;
    }
    bool characterActive()const{
        // Native raw controls select the recovered final part-stage owner.
        // Its resource/lifecycle failure cannot select an approximate color.
        if(settings_.ti2CharacterRawValid)return false;
        // OS5.1.7 Vintage3 selects the copy-only four-relocation template.
        // Keep the native-authored approximation outside the imported profile.
        if(tiCharacterProfile_&&settings_.characterType==3)return false;
        // Amount is Analog Boost intensity, not a universal wet/dry control.
        // Fixed presets and the other algorithms can remain active at zero.
        return settings_.characterEnabled&&(settings_.characterType!=0||settings_.characterAmount>0);
    }
    double character(double v,unsigned c){
        const auto& s=settings_;
        if(tiCabinetProfile_) {
            const auto amount=s.characterAmount*(127./128.);
            return (3.-2.*amount)*cabinet_[c][0].process(v)+
                   (1.+2.*amount)*cabinet_[c][1].process(v);
        }
        characterLow_[c]+=characterPole_*(v-characterLow_[c]);
        const double bass=characterLow_[c],high=v-bass;
        double shaped=v;
        switch(s.characterType){
        case 0:shaped=v+2*bass;break;
        case 1:shaped=std::tanh(1.5*v)/std::tanh(1.5)+.15*bass;break;
        case 2:shaped=std::tanh(2*v+.1)-std::tanh(.1);break;
        case 3:shaped=std::tanh(3*v-.1)-std::tanh(-.1)+.2*high;break;
        case 4:shaped=v+.8*high;break;
        case 5:shaped=v+.8*std::tanh(2*high);break;
        case 6:shaped=v+1.5*bass-.2*high;break;
        case 7:break;
        default:shaped=std::tanh(2*(bass+.25*high));break;
        }
        // TI2 control contrasts establish that types1..6 are fixed profiles:
        // changing Amount/Tune is a null. These native transfer shapes remain
        // approximations; this rule does not establish their sonic fidelity.
        return s.characterType>=1&&s.characterType<=6?shaped:blend(v,shaped,s.characterAmount);
    }
    void widen(std::array<double,2>& x)const{
        if(settings_.characterType!=7)return;
        const double mid=(x[0]+x[1])*.5,side=(x[0]-x[1])*.5*(1+2*settings_.characterAmount);
        x={mid+side,mid-side};
    }
    std::array<double,2> chorus(std::array<double,2> x,std::array<DelayLine,2>& history,double phase,double depth,double mix,
                                ChorusProfile profile = ChorusProfile::native) {
        const auto& s=settings_;
        if(admit(EffectModule::chorus,s.chorusEnabled&&s.chorusType&&mix>0)){
            recordWetWork(EffectModule::chorus);
            const bool rotaryMix = profile == ChorusProfile::importedRotary;
            const double rotaryAngle=rotaryMix?((s.chorusDelayMs-.05)*(127./39.95)-64.)/128.:0.;
            for(unsigned c=0;c<2;++c){double wet=0;unsigned voices=s.chorusType==3?4:s.chorusType==4?3:1;
                for(unsigned n=0;n<voices;++n){const double offset=c*(rotaryMix?rotaryAngle:.25)+n/double(voices);double mod=wave(s.chorusWaveform,phase+offset);
                    const double age=rate_*std::clamp((rotaryMix?.012:.001*s.chorusDelayMs)+.001*depth*mod,.00002,.08);
                    wet+=history[c].read(age)/voices;}
                history[c].write(softLimit(x[c]+s.chorusFeedback*chorusFeedback_[c]));chorusFeedback_[c]=wet;
                if(s.chorusType==2)wet=std::tanh(1.4*wet)/1.4;
                if(s.chorusType==4){const double a=chorusPole_;chorusLow_[c]+=a*(wet-chorusLow_[c]);wet=chorusLow_[c]*(1-s.chorusBalance)+ (wet-chorusLow_[c])*(1+s.chorusBalance);}
                if(s.chorusType==6)wet*=.7+.3*std::sin(2*pi*(phase+c*(rotaryMix?rotaryAngle:.5)));
                const double mixed=s.chorusType==5?wet:blend(x[c],wet,mix);
                // Classic ignores A104, and Rotary uses it as the main wet mix.
                x[c]=profile == ChorusProfile::native
                    ? mixed+s.chorusSecondaryMix*.25*history[c].read(rate_*.0037) : mixed;
            }
        }
        return x;
    }
    // Compare every sanitized setting, retaining signed-zero dependencies.
    template<class T> static bool sameControl(T a,T b){return a==b && std::signbit(double(a))==std::signbit(double(b));}
    static bool sameSettings(const EffectsSettings& a,const EffectsSettings& b){
#define VIRION_SAME_FX(type,name,initial,minimum,maximum) if(!sameControl(a.name,b.name))return false;
        VIRION_EXTENDED_EFFECT_FIELDS(VIRION_SAME_FX)
        VIRION_TI_PHASER_FIELDS(VIRION_SAME_FX)
    VIRION_TI_DISTORTION_FIELDS(VIRION_SAME_FX)
#undef VIRION_SAME_FX
        if(!sameControl(a.drive,b.drive))return false;
        if(!sameControl(a.distortionMix,b.distortionMix))return false;
        if(!sameControl(a.chorusRateHz,b.chorusRateHz))return false;
        if(!sameControl(a.chorusDepthMs,b.chorusDepthMs))return false;
        if(!sameControl(a.chorusMix,b.chorusMix))return false;
        if(!sameControl(a.delaySeconds,b.delaySeconds))return false;
        if(!sameControl(a.delayFeedback,b.delayFeedback))return false;
        if(!sameControl(a.delayMix,b.delayMix))return false;
        if(!sameControl(a.delaySync,b.delaySync))return false;
        if(!sameControl(a.delayBeats,b.delayBeats))return false;
        if(!sameControl(a.reverbSize,b.reverbSize))return false;
        if(!sameControl(a.reverbDamping,b.reverbDamping))return false;
        if(!sameControl(a.reverbMix,b.reverbMix))return false;
        return true;
    }
    static double blend(double a,double b,double t){return a+t*(b-a);}
    static double fract(double x){return x-std::floor(x);}
    static double softLimit(double x){return std::clamp(x,-32.,32.);}
    static double finite(double x){return std::isfinite(x)&&std::abs(x)>=1e-20?softLimit(x):0;}
    double equalize(double sample,unsigned channel) {
        if(!admit(EffectModule::equalizer,hasActiveEqualizer()))return sample;
        recordWetWork(EffectModule::equalizer);
        if(activeEqualizerBands_ & eqLowBand)sample=eq_[channel][0].process(sample);
        if(activeEqualizerBands_ & eqMidBand)sample=eq_[channel][1].process(sample);
        if(activeEqualizerBands_ & eqHighBand)sample=eq_[channel][2].process(sample);
        return sample;
    }
    std::array<double,2> phaser(std::array<double,2> x) {
        const auto& s=settings_;
        if(admit(EffectModule::phaser,s.phaserEnabled&&s.phaserMix>0)){recordWetWork(EffectModule::phaser);for(unsigned c=0;c<2;++c){const double sweep=std::sin(2*pi*(phaserPhase_+c*.5*s.phaserSpread));
                const double f=std::clamp(s.phaserFrequencyHz*std::exp2(3*s.phaserDepth*sweep),10.,rate_*.45),g=std::tan(pi*f/rate_),a=(1-g)/(1+g);
                double wet=x[c]+s.phaserFeedback*phaserPrevious_[c];for(unsigned stage=0;stage<s.phaserStages;++stage){const double y=-a*wet+phaserState_[c][stage];phaserState_[c][stage]=wet+a*y;wet=y;}phaserPrevious_[c]=softLimit(wet);x[c]=blend(x[c],wet,s.phaserMix);}}
        return x;
    }
    double wave(unsigned shape,double phase){const double p=fract(phase);
        switch(shape){case 1:return 1-4*std::abs(p-.5);case 2:return 2*p-1;case 3:return p<.5?1:-1;case 4:case 5:{const auto cell=std::uint32_t(std::int64_t(std::floor(phase*16)));const auto hash=[](std::uint32_t n){n^=n>>16;n*=0x7feb352d;n^=n>>15;n*=0x846ca68b;n^=n>>16;return n/2147483648.-1;};const double a=hash(cell+noise_),b=hash(cell+noise_+1);return shape==4?a:blend(a,b,fract(phase*16));}default:return std::sin(2*pi*p);}}
    double distort(double input){
        const auto& s=settings_;const double v=input*s.drive;double y=v;
        switch(s.distortionType){
        case 4:y=std::clamp(v,-1.,1.);break;

        }
        return y*(1+.25*s.distortionTone);
    }
    std::array<double,2> filterBank(std::array<double,2> x){
        const auto& s=settings_;if(!admit(EffectModule::filterBank,s.filterBankEnabled&&s.filterBankType&&s.filterBankMix>0))return x;
        recordWetWork(EffectModule::filterBank);
        if(usesTICarrierFilterBank())return carrierFilterBank(x);
        const double shift=s.frequencyShiftHz,ringHz=s.filterBankFrequencyHz;
        ringPhase_=fract(ringPhase_+(s.filterBankType==2?shift:ringHz)/rate_);
        for(unsigned c=0;c<2;++c){const double dry=x[c],p=ringPhase_+c*s.filterBankStereoPhase/360;double wet=dry;
            if(s.filterBankType==1)wet*=std::sin(2*pi*p);
            else if(s.filterBankType==2){hilbertHistory_[c][sample_%63]=dry;double q=0;for(unsigned n=0;n<63;++n)q+=hilbert_[n]*hilbertHistory_[c][(sample_+63-n)%63];const double i=hilbertHistory_[c][(sample_+63-31)%63];wet=i*std::cos(2*pi*p)-q*std::sin(2*pi*p);}
            else if(s.filterBankType==3){static constexpr double vowels[5][3]{{800,1150,2900},{500,1700,2500},{300,2200,3000},{500,900,2400},{350,700,2200}};const double morph=std::clamp(s.vowelMorph+c*s.filterBankStereoPhase/720,0.,1.)*4;const auto a=std::min(3u,unsigned(morph));wet=0;for(unsigned band=0;band<3;++band){const double f=blend(vowels[a][band],vowels[a+1][band],morph-a);const double k=std::min(.8,2*std::sin(pi*f/rate_)),q=1/std::max(.5,s.filterBankResonanceQ);auto& lo=bankLow_[c][band];auto& bp=bankBand_[c][band];const double high=dry-lo-q*bp;bp+=k*high;lo+=k*bp;wet+=bp/(2+band);} }
            else if(s.filterBankType==4){delayStateDirty_=true;const double past=comb_[c].read(combAge_);comb_[c].write(softLimit(dry+past*combFeedback_));wet=past;}
            else {const unsigned stages=s.filterBankType<=8?(s.filterBankType==5?1:s.filterBankType==6?2:s.filterBankType==7?4:6):6;
                const double k=bankPoleCoefficient_;double low=softLimit(dry-bankFeedback_*bankPole_[c][stages-1]),high=dry;std::array<double,7> taps{};taps[0]=dry;
                for(unsigned n=0;n<stages;++n){auto& state=bankPole_[c][n];state+=k*(low-state);high=low-state;low=state;taps[n+1]=low;}
                const double shape=(c?s.filterBankShapeR:s.filterBankShapeL)+1;
                if(s.filterBankType<=8)wet=shape<1?blend(low,low-high,shape):blend(low-high,high,shape-1);
                else {const double slope=s.filterBankSlope*(stages-1)+1;const unsigned a=std::min(stages-1,unsigned(slope));const double lp=blend(taps[a],taps[a+1],slope-a);wet=s.filterBankType==9?lp:s.filterBankType==10?dry-lp:taps[std::max(1u,a)]-taps[std::min(stages,std::max(1u,a)+1)];}
            }
            x[c]=blend(dry,finite(wet),s.filterBankMix);
        }++sample_;return x;
    }
    std::array<double,2> carrierFilterBank(std::array<double,2> x) {
        const bool shifting=settings_.filterBankType==2;
        if(carrierHz_==0.)return x;
        ringPhase_=fract(ringPhase_+carrierHz_/rate_);
        for(unsigned channel=0;channel<2;++channel) {
            const double phase=2*pi*(ringPhase_+channel*settings_.filterBankStereoPhase/360.);
            const double cosine=std::cos(phase);
            double wet;
            if(shifting) {
                // Retain the existing quadrature FIR and its delay. Shape
                // controls the blend between the two analytic sidebands.
                auto& history=hilbertHistory_[channel];
                history[sample_%63]=x[channel];
                double quadrature=0.;
                for(unsigned n=0;n<63;++n)quadrature+=hilbert_[n]*history[(sample_+63-n)%63];
                const double inPhase=history[(sample_+63-31)%63]*cosine;
                const double rotated=quadrature*std::sin(phase);
                const auto& shape=shifterShapeWeights_[channel];
                wet=shape[0]*(inPhase+rotated)+shape[1]*(inPhase-rotated);
            } else {
                constexpr double equalRms=1.4142135623730950488;
                wet=equalRms*x[channel]*cosine;
            }
            x[channel]=carrierMix_[0]*x[channel]+carrierMix_[1]*finite(wet);
        }
        ++sample_;
        return x;
    }
    std::array<double,2> delay(std::array<double,2> x,std::array<DelayLine,2>& history,bool applySendCurve,double seconds,double feedback,double mix,bool classicBandwidthBypass=false,bool tapeDrySend=false,
                               const std::array<double,2>* tapeTargets=nullptr){
        const auto& s=settings_;
        const bool coldTape=tapeTargets && !active(EffectModule::delay);
        if(!admit(EffectModule::delay,s.delayEnabled&&(s.delayMode||s.delayType)&&mix>0))return x;
        if(coldTape)delayPrevious_=*tapeTargets;
        recordWetWork(EffectModule::delay);
        const double mod=.001*s.delayModDepthMs*wave(s.delayWaveform,delayPhase_);std::array<double,2> wet{};
        const double timeScale=s.delayType==1?1.:seconds/delayTime_;
        for(unsigned c=0;c<2;++c) {
            const double base=tapeTargets?(*tapeTargets)[c]:(c?delayR_:delayL_)*timeScale;
            const double target=std::clamp(base+mod,.0001,8.);
            const double smooth=s.delayType==3?.0001:.01;
            delayPrevious_[c]+=smooth*(target-delayPrevious_[c]);
            const double readSeconds=s.delayType==3?delayPrevious_[c]:target;
            wet[c]=history[c].read(rate_*readSeconds);
        }
        // Audible taps retain their equal-power sum. Recirculate their mean:
        // otherwise N coherent taps multiply feedback by sqrt(N), making
        // legal feedback settings grow during silence until the ring clips.
        std::array<double,2> feedbackWet=wet;
        if(s.delayType==0&&s.delayMode>=6){static constexpr unsigned patterns[17][2]{{1,1},{2,1},{3,1},{4,1},{5,1},{2,3},{2,5},{3,2},{3,3},{3,4},{3,5},{4,3},{4,5},{5,2},{5,3},{5,4},{5,5}};
            std::array<unsigned,2> pattern{{patterns[s.delayMode-6][0],patterns[s.delayMode-6][1]}};
            if(hasPresets_){const auto& record=presets_.sharedDelayRecords[ti2::classicDelayIndex(s.delayMode)];const auto maximum=std::clamp(unsigned(std::max(0,record[0]))/12,1u,5u);const auto minimum=std::clamp(unsigned(std::lround(maximum*std::abs(double(record[1]))/8388608.)),1u,maximum);pattern=record[1]<0?std::array<unsigned,2>{{minimum,maximum}}:std::array<unsigned,2>{{maximum,minimum}};}
            for(unsigned c=0;c<2;++c){wet[c]=0;for(unsigned tap=1;tap<=pattern[c];++tap)wet[c]+=history[c].read(rate_*std::max(.0001,seconds*tap/std::max(pattern[0],pattern[1])))/std::sqrt(double(pattern[c]));feedbackWet[c]=wet[c]/std::sqrt(double(pattern[c]));}}
        for(unsigned c=0;c<2;++c){
            double signal=x[c]+feedbackWet[s.delayType==0&&s.delayMode==1?c:1-c]*feedback;
            if(!(classicBandwidthBypass && s.delayType==0))signal=delayTone_[c].process(signal);
            if(s.delayType)signal=std::tanh(signal*(1+.5*s.delayColor));
            history[c].write(softLimit(signal));
        }
        for(unsigned c=0;c<2;++c){delayLow_[c]+=.08*(wet[c]-delayLow_[c]);
            wet[c]=s.delayColor<0?blend(wet[c],delayLow_[c],-s.delayColor):blend(wet[c],wet[c]-delayLow_[c],s.delayColor);}
        if(s.delayMode==0&&s.delayType==0)return x;
        if(applySendCurve&&s.delayType==0) {
            if(delaySendMix_!=mix){delaySendMix_=mix;delaySend_=classicDelaySendWeights(mix);}
            return {x[0]*delaySend_[0]+wet[0]*delaySend_[1],x[1]*delaySend_[0]+wet[1]*delaySend_[1]};
        }
        if(tapeDrySend && s.delayType!=0) {
            const auto dry=ti2::tapeDelayDryWeight(mix);
            return {x[0]*dry+wet[0]*mix,x[1]*dry+wet[1]*mix};
        }
        return {blend(x[0],wet[0],mix),blend(x[1],wet[1],mix)};
    }
    void configureDelayTimes() {
        const auto& s=settings_;
        const bool classicClock=s.delaySync && !(tiTapeClockProfile_ && s.delayType>=2);
        delayTime_=classicClock?std::clamp(60*s.delayBeats/tempo_,.001,8.):s.delaySeconds;
        static constexpr double clocks[]{.125,.25,.5,.75,1,1.25,1.5,1.75,2};
        static constexpr double ratios[]{.25,.5,.75,1,4./3,2,4};
        delayL_=delayR_=delayTime_;
        if(s.delayType==1) {
            const auto tempoWord=tiTapeClockProfile_?ti2::tape_delay::settledTempoWord(tempo_,rate_):std::nullopt;
            if(tempoWord) {
                const auto seconds=[&](unsigned clock) {
                    const auto coefficient=ti2::tape_delay::clockedTempoCoefficients[clock];
                    return ti2::tape_delay::clockedTempoTarget(*tempoWord,coefficient)/(128.*rate_);
                };
                delayL_=seconds(s.tapeLeftClock);
                delayR_=seconds(s.tapeRightClock);
            } else {
                delayL_=60*clocks[s.tapeLeftClock]/tempo_;
                delayR_=60*clocks[s.tapeRightClock]/tempo_;
            }
        }
        else if(s.delayType>=2){const double ratio=ratios[s.tapeRatio];delayL_*=std::min(1.,ratio);delayR_*=std::min(1.,1/ratio);}
        else if(s.delayMode>=2&&s.delayMode<=5){static constexpr double ping[]{.5,.75,.25,.875};delayR_*=ping[s.delayMode-2];}
    }
    // Exact settings-only coefficient work. No delay, filter, RNG or phase
    // state is advanced here. prepare() reaches this through setSettings().
    void configureDerived(){
        const auto& s=settings_;
        const double characterTune=s.characterType>=1&&s.characterType<=6?100.:s.characterTuneHz;
        characterPole_=1-std::exp(-2*pi*std::min(characterTune,rate_*.4)/rate_);
        if(tiCabinetProfile_) {
            // The original controls select two bandpasses in parallel.
            // Keep the imported 20..1000 Hz parameter carrier intact.
            const auto raw=std::log(std::clamp(characterTune,20.,1000.)/20.)*(127./std::log(50.));
            const auto center=2000.*std::exp2(raw/64.);
            for(auto& channel:cabinet_) {
                channel[0].set(120.,.696,0.,rate_,5);
                channel[1].set(center,.697+raw*(.006/127.),0.,rate_,5);
            }
        }
        chorusPole_=1-std::exp(-2*pi*std::min(s.chorusCrossoverHz,rate_*.4)/rate_);
        configureFilterBank();
        atomizerLength_=std::clamp(rate_*60*s.atomizerBeats/tempo_*std::exp2(-(s.atomizerMode-1)/4.),16.,rate_*8.);
        atomizerStep_=std::exp2(s.atomizerTranspose/12);
        configureSendWeights();
    }
    void resetVariSlope() {
        for(auto& channel:variSlopeBandpass_)for(auto& stage:channel)stage.reset();
        for(auto& peak:variSlopePeak_)peak.reset();
    }
    double processVariSlope(double input,unsigned channel) {
        auto& stages=variSlopeBandpass_[channel];
        double wet=input;
        for(unsigned i=0;i<variSlopeStages_;++i)wet=stages[i].process(wet,FilterMode::bandpass);
        if(variSlopeFraction_>0)
            wet=blend(wet,stages[variSlopeStages_].process(wet,FilterMode::bandpass),variSlopeFraction_);
        if(variSlopePeakGain_>0)
            wet+=variSlopePeakGain_*variSlopePeak_[channel].process(wet,FilterMode::bandpass);
        return finite(wet);
    }
    void configureVariSlope() {
        const auto& s=settings_;
        const auto response=ti2::variSlopeBandpass(s.filterBankFrequencyHz,s.filterBankShapeL,
                                                   s.filterBankSlope,s.filterBankResonanceQ);
        const unsigned previousStages=variSlopeStages_+(variSlopeFraction_>0);
        variSlopeStages_=unsigned(response.order);
        variSlopeFraction_=response.order-variSlopeStages_;
        const unsigned activeStages=variSlopeStages_+(variSlopeFraction_>0);

        // These integrator memories can follow cutoff changes without
        // converting old coefficient-dependent transposed-biquad state.
        FilterStage bandpass,peak;
        bandpass.configureBandpass(response.frequencyHz,response.bandwidthQ,rate_);
        const double amplitude=std::pow(10.,response.resonanceGainDb/40.);
        variSlopePeakGain_=amplitude*amplitude-1.;
        if(variSlopePeakGain_>0)
            peak.configureBandpass(response.frequencyHz,response.resonanceQ*amplitude,rate_);
        for(auto& channel:variSlopeBandpass_) {
            for(unsigned i=std::min(activeStages,previousStages);i<channel.size();++i)channel[i].reset();
            for(unsigned i=0;i<activeStages;++i)channel[i].copyCoefficientsFrom(bandpass);
        }
        for(auto& stage:variSlopePeak_) {
            if(variSlopePeakGain_>0)stage.copyCoefficientsFrom(peak);
            else stage.reset();
        }
    }
    void configureFilterBank() {
        const auto& s=settings_;
        if(usesTICarrierFilterBank()) {
            const bool shifting=s.filterBankType==2;
            carrierHz_=shifting?s.frequencyShiftHz:ti2::ringCarrierHz(s.filterBankFrequencyHz);
            carrierMix_=ti2::filterBankCarrierMix(s.filterBankMix,shifting);
            for(unsigned channel=0;channel<2;++channel) {
                double shape=channel?s.filterBankShapeR:s.filterBankShapeL;
                if(shape>0.)shape=std::min(1.,shape*(64./63.));
                const double angle=(1.+shape)*pi/4.;
                shifterShapeWeights_[channel]={std::cos(angle),std::sin(angle)};
            }
        }
        if(usesTIVariSlope() && s.filterBankEnabled)configureVariSlope();
        bankPoleCoefficient_=1-std::exp(-2*pi*std::min(s.filterBankFrequencyHz,rate_*.4)/rate_);
        const double frequency=16.3515978313*std::exp2(s.combNote/12);combAge_=rate_/frequency;
        combFeedback_=std::clamp((s.filterBankResonanceQ-.5)/20,0.,.95);
        bankFeedback_=std::clamp((s.filterBankResonanceQ-.5)/20,0.,.9);
    }
    void configureSendWeights(){
        if(!hasSendCurve_)return;
        delaySendMix_=settings_.delayMix;
        delaySend_=classicDelaySendWeights(delaySendMix_);
        reverbSend_=ti2::effectSendWeights(sendSustain_,settings_.reverbMix,false);
    }
    void configureReverb(){
        const auto& s=settings_;const double scale[4]{.45,.65,.85,1.15};
        for(unsigned c=0;c<2;++c){for(unsigned i=0;i<4;++i){const double samples=hasPresets_?std::abs(double(presets_.reverb[s.reverbType].geometry[i+6])):48000*(.0297+.0047*i)*scale[s.reverbType];reverbLengths_[c][i]=std::clamp(samples*rate_/48000+c*37,1.,rate_*.12);}
            for(unsigned i=0;i<2;++i){const double samples=hasPresets_?std::abs(double(presets_.reverb[s.reverbType].geometry[i])):48000*(.005+.002*i)*scale[s.reverbType];diffuserLengths_[c][i]=std::clamp(samples*rate_/48000+c*13,1.,rate_*.03);}}
        configureReverbGain();
        configureReverbPredelay();
    }
    void configureReverbGain() {
        const auto& s=settings_;
        if(hasPresets_){const double coord=s.reverbSize*8;const auto i=std::min(7u,unsigned(coord));const auto& curve=presets_.reverb[s.reverbType].decayCurve;const double gain=blend(curve[i],curve[i+1],coord-i)/8388608;reverbGain_=std::min(.995,gain*gain);}
        else reverbGain_=.55+.44*s.reverbSize;
    }
    void configureReverbPredelay() {
        const auto& s=settings_;
        predelaySeconds_=s.reverbSync?std::clamp(60*s.reverbBeats/tempo_,0.,4.):s.reverbPredelayMs*.001;
        // Original room clocks keep a beat subdivision by halving the delay
        // until it fits the room's predelay span. These estimates use the
        // measured maximum and the observed tempo transition in each room.
        constexpr std::array roomSpanFrames{23584.,18848.,14128.,7040.};
        double nativeFrames=48000.*60.*s.reverbBeats/tempo_;
        while (nativeFrames>roomSpanFrames[s.reverbType]) nativeFrames*=.5;
        legacyClockedReverbSamples_=nativeFrames*(rate_/48000.);
    }
    double reverbInput(double input,const std::array<double,2>& previous,unsigned c) {
        const auto& s=settings_;
        const double feedback=s.reverbMode>=2?s.reverbFeedback*previous[s.reverbMode==3?1-c:c]:0;
        predelay_[c].write(softLimit(input+feedback));
        return predelay_[c].read(std::max(1.,rate_*predelaySeconds_));
    }
    double reverbOutput(double wet,unsigned c) {
        wet*=1+.4*settings_.reverbColor;
        reverbLast_[c]=finite(wet);
        return wet;
    }
    std::array<double,2> reverb(std::array<double,2> x,bool importedSend=false){
        const auto& s=settings_;
        if(!admit(EffectModule::reverb,s.reverbEnabled&&s.reverbMode&&s.reverbMix>0))return x;
        recordWetWork(EffectModule::reverb);
        std::array<double,2> wet{};const auto previous=reverbLast_;
        for(unsigned c=0;c<2;++c){const double source=reverbInput(x[c],previous,c);
            for(unsigned i=0;i<4;++i){const double past=reverb_[c][i].read(reverbLengths_[c][i]);auto& damp=reverbDamp_[c][i];damp=(1-s.reverbDamping)*past+s.reverbDamping*damp;reverb_[c][i].write(softLimit(source*.2+damp*reverbGain_));wet[c]+=past*.25;}
            for(unsigned i=0;i<2;++i){const double past=diffuser_[c][i].read(diffuserLengths_[c][i]),v=past-.5*wet[c];diffuser_[c][i].write(wet[c]+.5*v);wet[c]=v;}
            wet[c]=reverbOutput(wet[c],c);}
        if(!s.reverbMode)return x;
        if((sendCurve_||importedSend)&&s.reverbMode==1)
            return {x[0]*reverbSend_[0]+wet[0]*reverbSend_[1],x[1]*reverbSend_[0]+wet[1]*reverbSend_[1]};
        return {blend(x[0],wet[0],s.reverbMix),blend(x[1],wet[1],s.reverbMix)};
    }
    std::array<double,2> atomizer(std::array<double,2> x){
        const auto& s=settings_;
        if(!admit(EffectModule::atomizer,s.atomizerEnabled&&s.atomizerMode&&s.atomizerMix>0))return x;
        recordWetWork(EffectModule::atomizer);
        if(!s.atomizerFreeze){for(unsigned c=0;c<2;++c)atomizer_[c].write(x[c]);++atomizerWrites_;}
        if(!s.atomizerMode)return x;
        const double length=atomizerLength_;
        if(atomizerWrites_<std::uint64_t(length))return x;
        if(atomizerPhase_>=length||!atomizerAnchored_){atomizerAnchored_=true;atomizerPhase_=std::fmod(atomizerPhase_,length);atomizerStart_=atomizerWrites_>=std::uint64_t(length)?atomizerWrites_-std::uint64_t(length):0;}
        const double pos=s.atomizerReverse?length-1-atomizerPhase_:atomizerPhase_;const double age=std::max(1.,double(atomizerWrites_)-double(atomizerStart_)-pos);
        std::array<double,2> wet{};for(unsigned c=0;c<2;++c)wet[c]=atomizer_[c].read(age)*(atomizerPhase_/length<s.atomizerGate?1:0);
        atomizerPhase_+=atomizerStep_;
        return {blend(x[0],wet[0],s.atomizerMix),blend(x[1],wet[1],s.atomizerMix)};
    }
    bool settingsPrepared_=false;
    bool tiEqualizerProfile_=false,tiCharacterProfile_=false,legacyClockedReverbIngress_=false;
    bool tiCabinetProfile_=false;
    std::array<std::array<Biquad,2>,2> cabinet_{};
    double legacyClockedReverbSamples_=0.;
    unsigned activeModules_=0;
    unsigned activeEqualizerBands_=0;
    EffectsSettings settings_{};ti2::EffectPresets presets_{};bool hasPresets_=false,atomizerAnchored_=false,tiTapeClockProfile_=false;
    double rate_=48000,tempo_=120,phase_=0,delayPhase_=0,ringPhase_=0,phaserPhase_=0,delayTime_=.375,delayL_=.375,delayR_=.375,reverbGain_=.8,predelaySeconds_=.02;
    double characterPole_=0,chorusPole_=0,bankPoleCoefficient_=0,combAge_=0,combFeedback_=0,bankFeedback_=0;
    double atomizerLength_=0,atomizerStep_=1;
    bool tiVariSlopeProfile_=false;
    std::array<std::array<FilterStage,3>,2> variSlopeBandpass_{};
    std::array<FilterStage,2> variSlopePeak_{};
    unsigned variSlopeStages_=1;
    double variSlopeFraction_=0,variSlopePeakGain_=0;
    double classicColorInput_=0.,classicColorOutput_=0.,classicColorCached_=-2.;
    bool classicColorTablesLoaded_=false;
    std::array<std::int32_t,64> classicColorPairs_{};
    std::array<std::int32_t,2> classicColorRateOffsets_{};
    std::array<double,3> classicColorCoefficients_{};
    bool hasSendCurve_=false,sendCurve_=false,delayStateDirty_=false;std::array<std::int32_t,33> sendSustain_{};
    std::array<double,2> delaySend_{},reverbSend_{};
    double delaySendMix_=0;
    std::uint64_t sample_=0,atomizerWrites_=0,atomizerStart_=0;double atomizerPhase_=0;std::uint32_t noise_=0x68127531;
    std::array<DelayLine,2> chorus_,delay_,comb_,predelay_,atomizer_;
    std::array<std::array<DelayLine,4>,2> reverb_,diffuser_;
    std::array<std::array<Biquad,3>,2> eq_{};std::array<Biquad,2> delayTone_{},distTone_{};
    std::array<double,2> low_{},characterLow_{},distPrevious_{},chorusFeedback_{},chorusLow_{},delayLow_{},phaserPrevious_{},reverbLast_{},delayPrevious_{};
    std::array<std::array<double,6>,2> phaserState_{},bankPole_{};
    std::array<std::array<double,3>,2> bankLow_{},bankBand_{};
    std::array<std::array<double,63>,2> hilbertHistory_{};std::array<double,63> hilbert_{};
    double carrierHz_=0.;
    std::array<double,2> carrierMix_{};
    std::array<std::array<double,2>,2> shifterShapeWeights_{};
    bool tiCarrierFilterBankProfile_=false;
    std::array<std::array<double,4>,2> reverbDamp_{},reverbLengths_{},diffuserLengths_{};
};
} // namespace virion
