#pragma once
#include "ti2_envelope_tables.hpp"
#include "ti2_kernels.hpp"

namespace virion::ti2 {
struct EnvelopeParameters {
    std::int32_t attack=1, decay=-1, sustain=0, slope=0, release=-1;
    std::int32_t attackTarget=0x7f0000;
    std::int32_t releaseRetirementLevel=0;
};
inline EnvelopeParameters envelopeParameters(const EnvelopeTables& tables,
    const std::array<std::uint8_t,5>& raw,std::int32_t rateScale) {
    EnvelopeParameters parameters{attackCoefficient(tables,raw[0],rateScale),fallingCoefficient(tables,raw[1],rateScale),
        sustainTarget(tables,raw[2]),sustainSlopeCoefficient(tables,raw[3],rateScale),
        fallingCoefficient(tables,raw[4],rateScale)};
    // Original ordinary AMP stops processing released voices at this high word.
    // Filter and generic envelopes keep their existing terminal level.
    parameters.releaseRetirementLevel=0x100;
    return parameters;
}

inline EnvelopeParameters filterEnvelopeParameters(const EnvelopeTables& tables,
    const std::array<std::uint8_t,5>& raw,std::int32_t rateScale) {
    return {filterAttackCoefficient(tables,raw[0],rateScale),fallingCoefficient(tables,raw[1],rateScale),
        filterSustainTarget(raw[2]),sustainSlopeCoefficient(tables,raw[3],rateScale),
        fallingCoefficient(tables,raw[4],rateScale),0x7fffff};
}

// Native audible adapter for the observed ordinary TI2 amplitude/filter stages.
// The measured live voice uses 16-sample batches with shift 2, independently
// of host buffer size. Linear interpolation between controls is a native adapter;
// full firmware gain routing, marker stages and event-grid phase remain unproved.
class AudibleEnvelope {
public:
    void configure(EnvelopeParameters parameters) { parameters_=parameters; }
    // Live AMP edits preserve the current stage and unfinished output ramp.
    // A sustain edit has no later target lookup in stage 2, so schedule its
    // new level for the next ordinary 16-sample interpolation boundary.
    void update(EnvelopeParameters parameters) {
        if(stage_==2) {
            if(parameters.sustain!=parameters_.sustain)sustainRetarget_=true;
            if(parameters.sustain!=parameters_.sustain || parameters.slope!=parameters_.slope)slopeFinished_=false;
        }
        parameters_=parameters;
    }
    void start() { state_={}; slopeFinished_=sustainRetarget_=false; stage_=0; remaining_=0; output_=increment_=0; }
    void stop() { if(stage_<4){stage_=3;sustainRetarget_=false;} }
    double process(bool retireQuietRelease=true) {
        if(stage_==5)return 0;
        if(!remaining_) {
            if(stage_==4){stage_=5;output_=0;return 0;}
            const auto previousStage=state_.stage;
            switch(stage_) {
            case 0: stepEnvelope(state_,parameters_.attack,parameters_.attackTarget,2);break;
            case 1: stepEnvelope(state_,parameters_.decay,parameters_.sustain,2);break;
            case 2:
                if(sustainRetarget_) {
                    state_.level48=std::int64_t(parameters_.sustain)*(std::int64_t{1}<<24);
                    sustainRetarget_=false;
                }
                if(!slopeFinished_ && parameters_.slope)
                    stepEnvelope(state_,parameters_.slope,parameters_.slope<0?0x100:0x7f0000,2);
                break;
            case 3: stepEnvelope(state_,parameters_.release,0,2);break;
            }
            if(state_.stage!=previousStage) {
                if(stage_<2)++stage_;
                else if(stage_==2)slopeFinished_=true;
            }
            auto high=state_.level48/(std::int64_t{1}<<24);
            if(stage_==3 && (high==0 || (retireQuietRelease && high>0 && high<=parameters_.releaseRetirementLevel))) {
                // Finish the existing interpolation to zero before freeing the voice.
                state_.level48=0;high=0;stage_=4;
            }
            const double target=static_cast<double>(high)/8388608.0;
            increment_=(target-output_)/16.0;remaining_=16;
        }
        output_+=increment_;--remaining_;
        return output_;
    }
    bool active() const { return stage_!=5; }
    bool releasing() const { return stage_==3 || stage_==4; }
    double level() const { return output_; }
private:
    EnvelopeParameters parameters_{};
    EnvelopeState state_{};
    unsigned stage_=5,remaining_=0;
    bool slopeFinished_=false,sustainRetarget_=false;
    double output_=0,increment_=0;
};
} // namespace virion::ti2
