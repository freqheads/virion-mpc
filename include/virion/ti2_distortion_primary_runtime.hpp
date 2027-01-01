#pragma once
#include "ti2_distortion_parameters.hpp"
#include "ti2_distortion_primary_resource.hpp"
#include "ti2_distortion_legacy_part.hpp"
#include "ti2_analog_boost_runtime.hpp"
#include <memory>

namespace virion::ti2::distortion_classic_word {
// Native ordinary-bus adapter with explicit48kHz globals. PART histories are
// shared across this family's selectors; graph gains are fresh on selection.
// This adapter policy does not reproduce the complete original program pool.
class PrimaryRuntime final {
public:
    bool setTables(const PrimaryTables* tables) {
        if(tables&&!tables->valid())return false;
        auto next=tables?std::make_shared<const PrimaryTables>(*tables):nullptr;
        tables_=std::move(next);reset();return true;
    }
    const PrimaryTables* tables()const noexcept{return tables_.get();}
    void prepare(double rate)noexcept{rate_=rate;reset();}
    void reset()noexcept{stream_={};part_={};current_=0;started_=eliminated_=false;}
    static bool selected(const EffectsSettings& settings)noexcept {
        return distortion_parameters::enabled(settings)&&PrimaryStream::supports(settings.distortionType);
    }
    bool selected()const noexcept{return selected(desired_);}
    bool usableTables(const EffectsSettings& settings,bool research)const noexcept {
        return rate_==48000.&&!research&&tables_&&tables_->supports(settings.distortionType);
    }
    // Original Mix0 gain nodes have exactly zero wet weight from their fresh
    // sentinel. No wet history can become audible before a table rebind/reset.
    // Eliminate that unobservable branch, never substitute a different shaper.
    bool canRunDryWithoutCurves(const EffectsSettings& settings)const noexcept {
        return selected(settings)&&distortion_parameters::coordinate(sanitized(settings),distortion_parameters::Axis::mix)==0.&&mixOffset_<=0.&&(!started_||eliminated_);
    }
    static bool hasMixReceiver(const Patch& patch)noexcept {
        if(patch.tiModulation.enabled)for(unsigned lane=0;lane<2;++lane)
            if(patch.tiModulation.lfos[lane].destination==127)return true;
        if(usesTIMatrix(patch))for(const auto& slot:patch.tiModulation.slots)if(slot.source)
            for(auto target:slot.destinations)if(target==127)return true;
        return false;
    }
    bool supports(const EffectsSettings& settings,bool research)const noexcept {
        return distortion_parameters::coordinatesSupported(settings)&&(!selected(settings)||usableTables(settings,research)||canRunDryWithoutCurves(settings));
    }
    bool eliminatedWetBranch()const noexcept{return eliminated_;}
    void setBase(const EffectsSettings& settings,bool research)noexcept {
        desired_=settings;research_=research;if(!selected())reset();
    }
    void setMatrix(const std::array<double,128>& offsets)noexcept {
        driveOffset_=bounded(offsets[95],-1.,1.,0.);mixOffset_=bounded(offsets[127],-1.,1.,0.);
    }
    bool started()const noexcept{return started_;}
    bool wetWork()const noexcept{return started_&&!eliminated_;}
    const PrimaryStream& stream()const noexcept{return stream_;}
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
            visit.rate=tables_->controls.firstOrder.rateWords[1];
        }
        return visit;
    }
    std::optional<Stereo> process(Stereo input)noexcept {
        if(!selected()||!supports(desired_,research_))return {};
        auto stream=stream_;auto part=part_;bool eliminated=eliminated_;
        // This contains no initialized lookup cells. The eliminated branch
        // cannot access it; it supplies only the existing stream's dry nodes.
        static const Resources unused{};
        if(!stream.active()) {
            if(current_!=desired_.distortionType&&!stream.construct(desired_.distortionType))return {};
            auto v=visit();if(!part.select(desired_.distortionType)||!part.drive(v.commonDrive))return {};
            eliminated=!usableTables(desired_,research_);
            if(eliminated) {
                if(!canRunDryWithoutCurves(desired_))return {};
                v.mix=v.treble=v.highcut=v.reload=0;v.legacySelector=0;
                // Q23 unity is the authenticated original X1F04 constant;
                // a supplied resource keeps its explicit unity instead.
                v.unity=tables_?tables_->unity:0x7fffff;
                if(!stream.begin(unused,v))return {};
            } else if(!stream.beginOriginal(tables_->transfer,tables_->controls,v))return {};
        }
        const auto output=stream.step(eliminated?unused:tables_->transfer,{analog_boost_word::Runtime::busWord(input.left),
                                       analog_boost_word::Runtime::busWord(input.right)});
        if(!output)return {};
        if(!stream.active()&&!part.publish(stream.legacyHistory()))return {};
        stream_=stream;part_=part;current_=stream.selected();started_=true;eliminated_=eliminated;
        return Stereo{(*output)[0]/8388608.,(*output)[1]/8388608.};
    }
private:
    std::shared_ptr<const PrimaryTables> tables_{};
    PrimaryStream stream_{};LegacyPart part_{};EffectsSettings desired_{};
    double rate_=0.,driveOffset_=0.,mixOffset_=0.;unsigned current_=0;
    bool research_=false,started_=false,eliminated_=false;
};
} // namespace virion::ti2::distortion_classic_word
