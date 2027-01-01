#pragma once
#include "ti2_distortion_parameters.hpp"
#include "ti2_distortion_legacy_common_resource.hpp"
#include "ti2_distortion_legacy_part.hpp"
#include "ti2_analog_boost_runtime.hpp"
#include <memory>

namespace virion::ti2::distortion_classic_word {
// Native ordinary-bus adapter with explicit48kHz globals. PART histories are
// shared across this family's selectors; graph gains are fresh on selection.
// This adapter policy does not reproduce the complete original program pool.
class LegacyCommonRuntime final {
public:
    bool setTables(const LegacyCommonTables* tables) {
        if(tables&&!tables->valid())return false;
        auto next=tables?std::make_shared<const LegacyCommonTables>(*tables):nullptr;
        tables_=std::move(next);reset();return true;
    }
    const LegacyCommonTables* tables()const noexcept{return tables_.get();}
    void prepare(double rate)noexcept{rate_=rate;reset();}
    void reset()noexcept{stream_={};part_={};current_=0;started_=false;}
    static bool selected(const EffectsSettings& settings)noexcept {
        return distortion_parameters::enabled(settings)&&LegacyCommonStream::supports(settings.distortionType);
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
    const LegacyCommonStream& stream()const noexcept{return stream_;}
    const LegacyPart& part()const noexcept{return part_;}
    GraphVisit visit()const noexcept {
        const auto coordinate=[](double raw,double offset=0.) {
            return Word(std::clamp(std::llround(raw*65536.+8388608.*offset),0LL,0x7fffffLL));
        };
        const auto fx=sanitized(desired_);GraphVisit visit;
        visit.commonDrive=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::drive),driveOffset_);
        const auto mix=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::mix),mixOffset_);
        visit.mix=Word(std::min<std::int64_t>(0x7fffff,mix<0x7e0000?mix:2*std::int64_t(mix)-0x7e0000));
        visit.treble=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::treble));
        visit.highcut=coordinate(distortion_parameters::coordinate(fx,distortion_parameters::Axis::highCut));
        auto part=part_;
        if(!part.select(fx.distortionType)||!part.drive(visit.commonDrive))return visit;
        visit.legacySelector=part.selected();visit.legacy=part.controls();visit.legacyHistory=part.history();
        if(tables_) {
            visit.unity=tables_->unity;visit.reload=tables_->reload;
            visit.rectifierRateOffset=tables_->rateOffset;visit.rate=tables_->controls.firstOrder.rateWords[1];
        }
        return visit;
    }
    std::optional<Stereo> process(Stereo input)noexcept {
        if(!selected()||!supports(desired_,research_))return {};
        auto stream=stream_;auto part=part_;
        if(!stream.active()) {
            if(current_!=desired_.distortionType&&!stream.construct(desired_.distortionType))return {};
            const auto v=visit();if(!part.select(desired_.distortionType)||!part.drive(v.commonDrive)||
                !stream.beginOriginal(tables_->primary,tables_->transfer,tables_->controls,v))return {};
        }
        const auto output=stream.step({analog_boost_word::Runtime::busWord(input.left),
                                       analog_boost_word::Runtime::busWord(input.right)});
        if(!output)return {};
        if(!stream.active()&&!part.publish(stream.legacyHistory()))return {};
        stream_=stream;part_=part;current_=stream.selected();started_=true;
        return Stereo{(*output)[0]/8388608.,(*output)[1]/8388608.};
    }
private:
    std::shared_ptr<const LegacyCommonTables> tables_{};
    LegacyCommonStream stream_{};LegacyPart part_{};EffectsSettings desired_{};
    double rate_=0.,driveOffset_=0.,mixOffset_=0.;unsigned current_=0;
    bool research_=false,started_=false;
};
} // namespace virion::ti2::distortion_classic_word
