#pragma once
#include "ti2_classic_delay_static.hpp"
#include "ti2_effect_presets.hpp"
#include "ti2_effect_tempo.hpp"
#include "ti2_filter.hpp"
#include "effects_common.hpp"
#include <vector>

namespace virion::ti2::classic_delay {
// Native cold-clear activation policy, like the ordinary Room adapter. This
// does not manufacture an original allocation, graph epoch or LFO history.
// Only fixed clocked records with zero modulation use this streaming owner.
class StaticRuntime final {
public:
    void setPresets(const EffectPresets& presets) {
        records_=presets.sharedDelayRecords;tempo_=presets.roomTempo48k;
        std::copy_n(presets.roomColorCurve.begin(),64,resources_.filter.begin());
        resources_.modes=records_;clockReady_=presets.hasRoomClock;
        if(clockReady_)stream_.resize(1);else stream_.clear();
        reset();
    }
    void setFilterTables(const FilterTables& tables) noexcept {
        filterReady_=tables.hasFullVoiceSaturation;
        colorRate_=tables.voiceSaturationRateCompensation[1];reset();
    }
    void setSendCurve(const std::array<Word,33>* curve) noexcept {
        sendReady_=curve!=nullptr;if(curve)resources_.mix=*curve;reset();
    }
    // Shared X484B5 from the qualified live48kHz resource, not the similarly
    // named static filter-table rate carriers. Removing/replacing a running
    // clock requires reset before this owner can reenter its domain.
    bool setRetuneRate(std::optional<Word> rate484B5) noexcept {
        if(rate484B5&&(!word(*rate484B5)||*rate484B5<=0))return false;
        if(rate484B5!=retuneRate_&&started_&&!stream_.empty()&&(stream_[0].hasTimeClock()||pendingTime_))rejected_=true;
        retuneRate_=rate484B5;return true;
    }
    void reset() noexcept {configured_=started_=rejected_=pending_=pendingTime_=false;}
    void leaveFixedDomain() noexcept {if(started_)rejected_=true;}
    bool started()const noexcept{return started_;}
    bool configure(unsigned mode,unsigned mixRaw,unsigned feedbackRaw,unsigned colorRaw,double tempo) noexcept {
        if(rejected_)return false;
        const auto tempoControl=effect_tempo::controlQ16(tempo);
        if(!clockReady_ || !filterReady_ || !sendReady_ || stream_.empty() ||
           mode<6 || mode>22 || mixRaw>127 || feedbackRaw>127 || colorRaw>127 ||
           !tempoControl) {
            leaveFixedDomain();return false;
        }
        const std::array<unsigned,5> controls{{mode,mixRaw,feedbackRaw,colorRaw,*tempoControl}};
        if(configured_ && controls==controls_)return true;
        // Compare the recovered word-domain time producer before leaving the
        // fixed reader. Distinct host/Q16 tempos can be exact firmware nulls
        // after clock quantization and maximum-time halving. No moving reader
        // or interpolation history is needed when its actual target is equal.
        if(started_) {
            auto state=stream_[0].state();
            Word release=0;
            if(classic_delay::mode(state,resources_,Word(mode*65536u),release)!=Status::applied ||
               !classic_delay::mix(state,resources_,Word(mixRaw*65536u)) ||
               !classic_delay::feedback(state,Word(feedbackRaw*65536u)) ||
               !classic_delay::color(state,resources_,Word(colorRaw*65536u),colorRate_))return false;
            const auto tempoWord=effect_tempo::word48k(tempo_,*tempoControl);
            Context context;if(tempoWord)context.tempo1F75=*tempoWord;
            auto target=state;
            if(!tempoWord||!updateTime(target,context)){rejected_=true;return false;}
            const auto& previous=stream_[0].state();
            const bool moving=state.modeX64!=previous.modeX64||target.targetX66!=previous.targetX66||
                              target.currentY66!=previous.currentY66||target.depthY69!=previous.depthY69;
            if(moving&&!retuneRate_){rejected_=true;return false;}
            pendingTime_=retuneRate_&&(moving||stream_[0].hasTimeClock());
            if(pendingTime_) {
                pendingState_=state;
                // P50C89's literal YB48=400h producer; this adapter retains
                // its64-word geometry and continuation event policy.
                pendingClock_={*tempoWord,*retuneRate_,0,0,1024};
            }
            pendingWet_=state.wetX63;pendingDry_=state.dryY63;
            pendingFeedback_=state.feedbackY6A;pendingFilter_=state.filter;
            controls_=controls;pending_=true;return true;
        }
        State state;Word release=0;
        if(classic_delay::mode(state,resources_,Word(mode*65536u),release)!=Status::applied ||
           !classic_delay::mix(state,resources_,Word(mixRaw*65536u)) ||
           !classic_delay::feedback(state,Word(feedbackRaw*65536u)) ||
           !classic_delay::color(state,resources_,Word(colorRaw*65536u),colorRate_))return false;
        const auto tempoWord=effect_tempo::word48k(tempo_,*tempoControl);
        if(!tempoWord)return false;
        Context context;context.tempo1F75=*tempoWord;
        // A newly cleared native ring starts at its authored fixed target.
        state.stampY6F=1;
        if(!updateTime(state,context))return false;
        if(!stream_[0].clear(state))return false;
        controls_=controls;configured_=true;pending_=false;return true;
    }
    std::optional<virion::Stereo> process(virion::Stereo input) noexcept {
        if(!configured_ || rejected_ || stream_.empty())return {};
        if(pending_ && stream_[0].index()==0) {
            if(pendingTime_) {
                if(!stream_[0].setTimeControls(pendingState_,pendingClock_)){rejected_=true;return {};}
            } else if(!stream_[0].setControls(pendingWet_,pendingDry_,pendingFeedback_,pendingFilter_))return {};
            pending_=false;
        }
        const auto convert=[](double value) {
            if(!std::isfinite(value))value=0.;
            return Word(std::clamp(std::llround(std::clamp(value,-1.,8388607./8388608.)*8388608.),-8388608LL,8388607LL));
        };
        const auto result=stream_[0].step({{convert(input.left),convert(input.right)}});
        if(!result){if(started_)rejected_=true;return {};}
        started_=true;return virion::Stereo{(*result)[0]/8388608.,(*result)[1]/8388608.};
    }
    const StaticStream* stream()const noexcept{return configured_&&!stream_.empty()?&stream_[0]:nullptr;}
private:
    Resources resources_{};std::array<std::array<Word,2>,26> records_{};
    std::array<Word,128> tempo_{};
    std::vector<StaticStream> stream_{};std::array<unsigned,5> controls_{};
    Word colorRate_=0;bool clockReady_=false,filterReady_=false,sendReady_=false;
    Word pendingWet_=0,pendingDry_=0,pendingFeedback_=0;Coefficients pendingFilter_{};
    std::optional<Word> retuneRate_;State pendingState_{};StaticStream::TimeClock pendingClock_{};
    bool configured_=false,started_=false,rejected_=false,pending_=false,pendingTime_=false;
};
} // namespace virion::ti2::classic_delay
