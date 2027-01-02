#pragma once
#include "ti2_classic_delay_static.hpp"
#include "ti2_effect_presets.hpp"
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
    void reset() noexcept {configured_=started_=rejected_=false;}
    void leaveFixedDomain() noexcept {if(started_)rejected_=true;}
    bool started()const noexcept{return started_;}
    bool configure(unsigned mode,unsigned mixRaw,unsigned feedbackRaw,unsigned colorRaw,double tempo) noexcept {
        if(rejected_)return false;
        if(!clockReady_ || !filterReady_ || !sendReady_ || stream_.empty() ||
           mode<6 || mode>22 || mixRaw>127 || feedbackRaw>127 || colorRaw>127 ||
           !std::isfinite(tempo) || tempo!=std::floor(tempo) || tempo<63 || tempo>190) {
            leaveFixedDomain();return false;
        }
        const std::array<unsigned,5> controls{{mode,mixRaw,feedbackRaw,colorRaw,unsigned(tempo)}};
        if(configured_ && controls==controls_)return true;
        // Changing an already audible fixed epoch leaves this contract.
        // Do not clear/recreate the ring on the next sample after fallback.
        if(started_) {rejected_=true;return false;}
        State state;Word release=0;
        if(classic_delay::mode(state,resources_,Word(mode*65536u),release)!=Status::applied ||
           !classic_delay::mix(state,resources_,Word(mixRaw*65536u)) ||
           !classic_delay::feedback(state,Word(feedbackRaw*65536u)) ||
           !classic_delay::color(state,resources_,Word(colorRaw*65536u),colorRate_))return false;
        Context context;context.tempo1F75=tempo_[unsigned(tempo)-63];
        // A newly cleared native ring starts at its authored fixed target.
        state.stampY6F=1;
        if(!updateTime(state,context))return false;
        if(!stream_[0].clear(state))return false;
        controls_=controls;configured_=true;return true;
    }
    std::optional<virion::Stereo> process(virion::Stereo input) noexcept {
        if(!configured_ || rejected_ || stream_.empty())return {};
        const auto convert=[](double value) {
            if(!std::isfinite(value))value=0.;
            return Word(std::clamp(std::llround(std::clamp(value,-1.,8388607./8388608.)*8388608.),-8388608LL,8388607LL));
        };
        const auto result=stream_[0].step({{convert(input.left),convert(input.right)}});
        if(!result)return {};
        started_=true;return virion::Stereo{(*result)[0]/8388608.,(*result)[1]/8388608.};
    }
    const StaticStream* stream()const noexcept{return configured_&&!stream_.empty()?&stream_[0]:nullptr;}
private:
    Resources resources_{};std::array<std::array<Word,2>,26> records_{};
    std::array<Word,128> tempo_{};
    std::vector<StaticStream> stream_{};std::array<unsigned,5> controls_{};
    Word colorRate_=0;bool clockReady_=false,filterReady_=false,sendReady_=false;
    bool configured_=false,started_=false,rejected_=false;
};
} // namespace virion::ti2::classic_delay
