#pragma once
#include "ti2_distortion_parameters.hpp"
#include "ti2_distortion_common_resource.hpp"
#include "ti2_analog_boost_runtime.hpp"
#include <memory>

namespace virion::ti2::distortion_classic_word {
// Ordinary native adapter: same normalized signed24 bus as the Engine output
// high-pass and native Character. No fitted gain or LegacyDistortion smoothing.
// Its native64-frame clock and fresh histories on selector changes are explicit
// adapter policies; they do not assert full original program-pool scheduling.
class CommonRuntime final {
public:
    bool setTables(const CommonTables* tables) {
        if(tables&&!tables->valid())return false;
        auto next=tables?std::make_shared<const CommonTables>(*tables):nullptr;
        tables_=std::move(next);reset();return true;
    }
    const CommonTables* tables()const noexcept{return tables_.get();}
    void prepare(double rate)noexcept {rate_=rate;reset();}
    void reset()noexcept {stream_={};current_=0;started_=false;}
    static bool selected(const EffectsSettings& settings)noexcept {
        return distortion_parameters::enabled(settings)&&CommonStream::supports(settings.distortionType);
    }
    bool supports(const EffectsSettings& settings,bool research)const noexcept {
        return distortion_parameters::coordinatesSupported(settings)&&(!selected(settings)||(rate_==48000.&&!research&&tables_));
    }
    void setBase(const EffectsSettings& settings,bool research)noexcept {
        desired_=settings;research_=research;
        if(!selected(desired_))reset();
    }
    void setMatrix(const std::array<double,128>& offsets)noexcept {
        driveOffset_=bounded(offsets[95],-1.,1.,0.);mixOffset_=bounded(offsets[127],-1.,1.,0.);
    }
    bool selected()const noexcept{return selected(desired_);}
    bool started()const noexcept{return started_;}
    bool wetWork()const noexcept{return stream_.processingWet();}
    unsigned index()const noexcept{return stream_.active()?stream_.index():0;}
    const CommonStream& stream()const noexcept{return stream_;}
    GraphVisit visit()const noexcept {
        const auto coordinate=[](double raw,double offset=0.) {
            return Word(std::clamp(std::llround(raw*65536.+8388608.*offset),0LL,0x7fffffLL));
        };
        const auto fx=sanitized(desired_);GraphVisit v;
        // Native receiver coordinates never pass through a physical display.
        // Fractional matrix publication stays unexpanded for Drive/Treble/
        // HighCut; only Mix uses callback56C90's endpoint law.
        v.commonDrive=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::drive),driveOffset_);
        const auto mix=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::mix),mixOffset_);
        v.mix=Word(std::min<std::int64_t>(0x7fffff,mix<0x7e0000?mix:2*std::int64_t(mix)-0x7e0000));
        v.treble=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::treble));
        v.highcut=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::highCut));
        if(tables_) {
            v.unity=tables_->unity;v.controlOffset=tables_->offset;
            v.controlCoordinate=tables_->coordinate;v.reload=tables_->reload;
            v.rate=tables_->controls.firstOrder.rateWords[1];
        }
        return v;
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
            output=next.step(tables_->transfer,words);
            if(!output)return {};
            stream_=next;current_=desired_.distortionType;
        } else output=stream_.step(tables_->transfer,words);
        if(!output)return {};
        started_=true;
        return Stereo{(*output)[0]/8388608.,(*output)[1]/8388608.};
    }
private:
    std::shared_ptr<const CommonTables> tables_{};
    CommonStream stream_{};EffectsSettings desired_{};
    double rate_=0.,driveOffset_=0.,mixOffset_=0.;unsigned current_=0;
    bool research_=false,started_=false;
};
} // namespace virion::ti2::distortion_classic_word
