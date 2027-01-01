#pragma once
#include "ti2_distortion_parameters.hpp"
#include "ti2_distortion_spice_resource.hpp"
#include "ti2_analog_boost_runtime.hpp"
#include <memory>

namespace virion::ti2::distortion_spice_word {
// Native ordinary-bus adapter. The existing normalized signed24 Engine bus
// replaces the former fitted scale; original coefficients are fixed for each
//64-frame vector. Fresh selector construction is an explicit adapter policy.
class Runtime final {
public:
    bool setTables(const Tables* tables) {
        if(tables&&!tables->valid())return false;
        auto next=tables?std::make_shared<const Tables>(*tables):nullptr;
        tables_=std::move(next);reset();return true;
    }
    const Tables* tables()const noexcept{return tables_.get();}
    void prepare(double rate)noexcept{rate_=rate;reset();}
    void reset()noexcept{stream_={};current_=0;started_=false;}
    static bool selected(const EffectsSettings& settings)noexcept {
        return distortion_parameters::enabled(settings)&&selector(settings.distortionType);
    }
    bool selected()const noexcept{return selected(desired_);}
    bool supports(const EffectsSettings& settings,bool research)const noexcept {
        return distortion_parameters::coordinatesSupported(settings)&&(!selected(settings)||(rate_==48000.&&!research&&tables_));
    }
    void setBase(const EffectsSettings& settings,bool research)noexcept {
        desired_=settings;research_=research;if(!selected())reset();
    }
    void setMatrix(const std::array<double,128>& offsets)noexcept {
        driveOffset_=bounded(offsets[95],-1.,1.,0.);mixOffset_=bounded(offsets[127],-1.,1.,0.);
    }
    bool started()const noexcept{return started_;}
    bool wetWork()const noexcept{return started_;}
    const Stream& stream()const noexcept{return stream_;}
    Visit visit()const noexcept {
        const auto coordinate=[](double raw,double offset=0.) {
            return Word(std::clamp(std::llround(raw*65536.+8388608.*offset),0LL,0x7fffffLL));
        };
        const auto fx=sanitized(desired_);Visit visit;
        visit.source.drive=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::drive),driveOffset_);
        visit.source.tone=coordinate(std::clamp(distortion_parameters::coordinate(fx,distortion_parameters::Axis::tone),0.,127.));
        const auto mix=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::mix),mixOffset_);
        visit.mix=Word(std::min<std::int64_t>(0x7fffff,mix<0x7e0000?mix:2*std::int64_t(mix)-0x7e0000));
        visit.highcut=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::highCut));
        if(tables_) {
            visit.source.unity=tables_->unity;visit.source.controlOffset=tables_->offset;
            visit.source.controlCoordinate=tables_->coordinate;visit.source.lookupOffset=tables_->lookupOffset;
            visit.source.rate=tables_->controls.firstOrder.rateWords[1];visit.reload=tables_->reload;
        }
        return visit;
    }
    std::optional<Stereo> process(Stereo input)noexcept {
        if(!selected()||!supports(desired_,research_))return {};
        const character::WordStereo words{{analog_boost_word::Runtime::busWord(input.left),
                                           analog_boost_word::Runtime::busWord(input.right)}};
        std::optional<character::WordStereo> output;
        if(!stream_.active()) {
            auto next=stream_;
            if(current_!=desired_.distortionType&&!next.construct(desired_.distortionType))return {};
            if(!next.beginOriginal(tables_->transfer,tables_->controls,visit()))return {};
            output=next.step(tables_->transfer,words);if(!output)return {};
            stream_=next;current_=desired_.distortionType;
        } else output=stream_.step(tables_->transfer,words);
        if(!output)return {};started_=true;
        return Stereo{(*output)[0]/8388608.,(*output)[1]/8388608.};
    }
private:
    std::shared_ptr<const Tables> tables_{};
    Stream stream_{};EffectsSettings desired_{};
    double rate_=0.,driveOffset_=0.,mixOffset_=0.;unsigned current_=0;
    bool research_=false,started_=false;
};
} // namespace virion::ti2::distortion_spice_word
