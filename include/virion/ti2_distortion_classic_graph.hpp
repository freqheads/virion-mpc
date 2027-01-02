#pragma once
#include "ti2_canonical_memory.hpp"
#include "ti2_distortion_common_word.hpp"

namespace virion::ti2::distortion_classic_word {
// Owner for the common primary template56B80. processOriginal regenerates the
// nested5AC7A and595B7 coefficients; process accepts their actual original
// words as a separately testable boundary. Live receiver ownership is explicit.
// Resource neighborhoods are snapshots for this visit, including mutable words
// beyond the central curves when extreme input addresses those original cells.
struct GraphVisit {
    Word mix=0,treble=0,highcut=0,unity=0,reload=0;
    unsigned legacySelector=0;
    RawControls legacy{};
    Word rate=0;
    // Actual X566A0 drive and P5BCCF's X1FA8/Y17 words. X484B7 owns
    // Rectifier's separate first-order producer; none is inferred from rate.
    Word commonDrive=0,controlOffset=0,controlCoordinate=0,rectifierRateOffset=0;
    std::optional<CommonControls> commonCoefficients;
    // Actual retained legacy PART X35/Y35/X36/Y36. The graph constructor
    // does not own their initialization. Required on EVERY Rectifier
    // visit. The returned history is output to the canonical PART owner.
    std::optional<CommonLegacyState> legacyHistory;
    std::optional<character::FirstOrderCoefficients> trebleCoefficients;
    std::optional<character::BiquadCoefficients> highcutCoefficients;
    // On an actual Hard PART visit, borrow the executing DSP's physical
    // memory at the legacy node. External X/Y/P aliases share this owner.
    // The caller keeps the owner stable for the visit. A missing addressed
    // word fails the transaction even if a snapshot contains an older copy.
    const canonical_memory::Owner* hardCurveOwner=nullptr;
};
class Graph final {
public:
    bool processOriginal(const Resources& resources,const ControlResources& controls,GraphVisit visit,
            std::array<std::array<Word,64>,2>& words,const CommonResources* common=nullptr)noexcept {
        if(selector_>=12)visit.commonCoefficients=common?commonControls(controls,*common,selector_,visit.commonDrive,visit.controlOffset,visit.controlCoordinate):std::nullopt;
        visit.trebleCoefficients=trebleCoefficients(controls,visit.treble,visit.rate);
        visit.highcutCoefficients=highcutCoefficients(controls,visit.highcut,visit.unity,visit.rate);
        if(!visit.trebleCoefficients||!visit.highcutCoefficients)return false;
        return process(resources,visit,words,common);
    }
    bool construct(unsigned selector)noexcept {
        if(!commonSelector(selector))return false;
        *this=Graph{};selector_=selector;return true;
    }
    // Exactly64 original words. This adds no buffering or samples of latency.
    // Failure preserves both caller vector and every retained graph history.
    bool process(const Resources& resources,const GraphVisit& visit,
            std::array<std::array<Word,64>,2>& words,const CommonResources* common=nullptr)noexcept {
        if(!selector_||(selector_<=7&&visit.legacySelector>7))return false;
        for(auto w:{visit.mix,visit.treble,visit.highcut,visit.unity,visit.reload,visit.commonDrive,visit.controlOffset,visit.controlCoordinate,visit.rectifierRateOffset})if(!character::sampleWord(w))return false;
        for(auto channel:words)for(auto w:channel)if(!character::sampleWord(w))return false;
        auto next=*this;auto audio=words;std::array<std::array<Word,64>,2> dry{};
        const bool mix=visit.mix<0x7ffff0;
        Word wet=0;
        if(mix){
            const auto dryGain=transfer(2*std::int64_t(visit.unity)*(8388608-std::int64_t(visit.mix)));
            wet=transfer(2*std::int64_t(visit.unity)*visit.mix);
            for(unsigned ch=0;ch<2;++ch){character::GainVector gain;if(!gain.begin(dryGain,next.dry_[ch],64,6,false))return false;
                for(unsigned i=0;i<64;++i){const auto value=gain.step(audio[ch][i]);if(!value)return false;dry[ch][i]=*value;}}
        }
        const auto gate=[&](Word current,Word& prior){const auto countdown=current?visit.reload:std::max<Word>(0,prior-64);prior=countdown;return std::int64_t(current)+countdown!=0;};
        if(gate(visit.treble,next.trebleCountdown_)){
            if(!visit.trebleCoefficients)return false;const auto c=*visit.trebleCoefficients;
            for(auto w:{c.b0,c.b1,c.feedback})if(!character::sampleWord(w))return false;
            for(unsigned ch=0;ch<2;++ch)for(auto& input:audio[ch]){
                // Only the two actual first-order histories persist. Projected
                // second-order fields have zero coefficients and never persist.
                character::BiquadState projected{};projected.input1=next.treble_[ch].previousInput;projected.output1=next.treble_[ch].previousOutput;
                input=rt::fixedSecondOrder24Q22ShiftedFeedforward<5,rt::FixedFilterRounding::nearestEven>(input,{c.b0,c.b1,0,c.feedback,0},projected);
                next.treble_[ch].previousInput=projected.input1;next.treble_[ch].previousOutput=projected.output1;
            }
        }
        if(selector_<=7){
            if(visit.legacyHistory){for(auto row:visit.legacyHistory->history)for(auto w:row)if(!character::sampleWord(w))return false;next.legacyHistory_=*visit.legacyHistory;}
            if(visit.legacySelector==7&&!visit.legacyHistory)return false;
            if(visit.legacySelector>=5){
                if(!common||!processCommonLegacy(resources,*common,visit.legacySelector,visit.legacy,visit.rectifierRateOffset,next.legacyHistory_,audio))return false;
            }else if(visit.legacySelector==4&&visit.hardCurveOwner){
                const auto control=controls(resources,4,visit.legacy);
                if(!control)return false;
                constexpr unsigned hardCenter=0x45b61;
                const auto read=[&](unsigned at) {
                    return visit.hardCurveOwner->read(canonical_memory::Area::x,hardCenter-512+at);
                };
                for(auto& channel:audio)for(auto& input:channel) {
                    const auto value=processCurve(*control,input,read);
                    if(!value)return false;
                    input=*value;
                }
            }else if(visit.legacySelector&&!processLegacy(resources,visit.legacySelector,visit.legacy,audio))return false;
        }else{
            bool active;
            if(selector_==12){active=std::int64_t(visit.commonDrive)+next.innerHistory_!=0;next.innerHistory_=visit.commonDrive;}
            else active=gate(visit.commonDrive,next.innerHistory_);
            if(active){
                if(!common||!common->valid()||!visit.commonCoefficients)return false;
                for(auto& channel:audio)for(auto& input:channel){const auto value=commonTransfer(*common,selector_,*visit.commonCoefficients,input);if(!value)return false;input=*value;}
            }
        }
        if(gate(visit.highcut,next.highcutCountdown_)){
            if(!visit.highcutCoefficients)return false;const auto c=*visit.highcutCoefficients;
            for(auto w:{c.b0,c.b1,c.b2,c.f1,c.f2})if(!character::sampleWord(w))return false;
            for(unsigned ch=0;ch<2;++ch)for(auto& input:audio[ch])input=character::biquad(input,c,next.highcut_[ch]);
        }
        if(mix)for(unsigned ch=0;ch<2;++ch){character::GainVector gain;if(!gain.begin(wet,next.wet_[ch],64,6,true))return false;
            for(unsigned i=0;i<64;++i){const auto value=gain.stepAdd(audio[ch][i],dry[ch][i]);if(!value)return false;audio[ch][i]=*value;}}
        *this=next;words=audio;return true;
    }
    unsigned selector()const noexcept{return selector_;}
    Word innerHistory()const noexcept{return innerHistory_;}
    // Last successful output, never an independently continuing PART owner.
    const auto& legacyHistory()const noexcept{return legacyHistory_;}
    Word trebleCountdown()const noexcept{return trebleCountdown_;}Word highcutCountdown()const noexcept{return highcutCountdown_;}
    const auto& dryHistory()const noexcept{return dry_;}const auto& wetHistory()const noexcept{return wet_;}
    const auto& trebleHistory()const noexcept{return treble_;}const auto& highcutHistory()const noexcept{return highcut_;}
private:
    unsigned selector_=0;Word trebleCountdown_=0,highcutCountdown_=0,innerHistory_=0;
    CommonLegacyState legacyHistory_{};
    std::array<character::GainHistory,2> dry_{},wet_{};
    std::array<character::FirstOrderState,2> treble_{};
    std::array<character::BiquadState,2> highcut_{};
};
} // namespace virion::ti2::distortion_classic_word
