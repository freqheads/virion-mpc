#include "virion/ti2_distortion_parameters.hpp"
#include "virion/ti2_distortion_primary_runtime.hpp"
#include "virion/ti2_distortion_legacy_common_runtime.hpp"
#include "virion/ti2_distortion_wave_runtime.hpp"
#include "virion/ti2_distortion_common_runtime.hpp"
#include "virion/ti2_distortion_rate_runtime.hpp"
#include "virion/ti2_distortion_legacy_rate_runtime.hpp"
#include "virion/ti2_distortion_spice_runtime.hpp"
#include "virion/preset_io.hpp"
#include "virion/patch_equal.hpp"
#include "virion/extended_effects.hpp"
#include "../desktop/DesktopParameters.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {
void check(bool good,const char* message) {
    if(!good){std::cerr<<"FAIL "<<message<<'\n';std::exit(1);}
}
}
int main() {
    using namespace virion;
    namespace dp=ti2::distortion_parameters;
    namespace classic=ti2::distortion_classic_word;
    using Axis=dp::Axis;
    Patch baseline;
    baseline.ti2OriginalParameters.present=true;baseline.ti2OriginalParameters.values.fill(42);
    baseline.ti2OriginalParameters.values[339]=baseline.modulationEnvelopeSlopes[0];
    baseline.ti2OriginalParameters.values[344]=baseline.modulationEnvelopeSlopes[1];
    baseline.effects.distortionType=2;baseline.ti2OriginalParameters.values[228]=2;
    check(dp::setParameters(baseline.effects,64,64,64,127,64,127),"native distortion controls initialize");
    check(desktop::findParameter(90)->legacyStorageOnly,
          "the old desktop distortion switch is hidden storage");
    for(unsigned selector=0;selector<=25;++selector)for(unsigned mix:{0u,64u,127u}) {
        auto patch=baseline;patch.effects.distortionType=std::uint8_t(selector);
        patch.effects.ti2DistortionMixRaw=std::uint8_t(mix);
        for(bool retained:{false,true}) {
            patch.effects.distortionEnabled=retained;
            check(dp::enabled(patch.effects) && dp::wet(patch.effects)==bool(selector&&mix),
                  "native selector and Mix own activity independently of the saved switch");
        }
        patch.effects.ti2DistortionRawValid=false;patch.effects.distortionEnabled=false;
        check(!dp::enabled(patch.effects) && !dp::wet(patch.effects),"explicit legacy bypass remains readable");
    }
    for(const auto axis:{Axis::drive,Axis::mix,Axis::highCut}) {
        auto patch=baseline;patch.effects.ti2DistortionRawValid=false;patch.effects.distortionEnabled=false;
        check(dp::setParameter(patch,axis,96) && patch.effects.distortionType==0 &&
              patch.ti2OriginalParameters.values[228]==0,"a migrated legacy bypass becomes original selector Off");
        check(dp::setParameter(patch,Axis::selector,3) && patch.effects.distortionType==3 &&
              !patch.effects.distortionEnabled && dp::wet(patch.effects),"a new selector gesture plays native distortion with the saved switch false");
    }
    {
        auto patch=baseline;patch.effects.ti2DistortionRawValid=false;patch.effects.distortionEnabled=false;
        check(dp::setParameter(patch,Axis::selector,2) && patch.effects.distortionType==2,
              "a first explicit selector gesture supersedes old bypass state");
        ExtendedEffects portable;portable.prepare(48000);
        for(unsigned selector=1;selector<=25;++selector)if(selector!=4) {
            patch.effects.distortionType=std::uint8_t(selector);portable.setSettings(patch.effects,120);
            check(!portable.processDistortion({.125,-.25}),"a saved false switch cannot bypass missing native graph ownership");
        }
    }
    unsigned checks=0;
    for(unsigned axis=0;axis<dp::ordinals.size();++axis)for(unsigned raw=0;raw<=(axis==6?25u:127u);++raw) {
        auto patch=baseline;
        check(dp::setParameter(patch,Axis(axis),raw),"native distortion coordinate accepted");
        check(dp::parameter(patch,Axis(axis))==raw,"all distortion coordinates remain distinct");
        check(patch.ti2OriginalParameters.values[dp::ordinals[axis]]==raw,"distortion original byte synchronized");
        for(unsigned i=0;i<512;++i)if(i!=dp::ordinals[axis])
            check(patch.ti2OriginalParameters.values[i]==baseline.ti2OriginalParameters.values[i],"unrelated original byte preserved");
        if(axis<5) {
            // Native coordinates remain authoritative even if old physical
            // carriers are stale or capped at their historical host maxima.
            patch.effects.drive=1.1;patch.effects.distortionMix=.17;
            patch.effects.distortionTreble=.91;patch.effects.distortionHighCutHz=1234;
            patch.effects.distortionTone=-.73;
            check(dp::coordinate(patch.effects,Axis(axis))==raw,"native runtime never inverts a physical display");
        }
        ++checks;
    }
    // The actual seven ordinary runtime adapters must publish exactly the
    // original unexpanded Q16 receiver inputs, including every High Cut step.
    for(unsigned raw=0;raw<128;++raw) {
        auto fx=baseline.effects;dp::setParameters(fx,raw,raw,raw,raw,raw,raw);
        fx.drive=1.1;fx.distortionMix=.17;fx.distortionTreble=.91;
        fx.distortionHighCutHz=1234;fx.distortionTone=-.73;
        const auto q=std::int32_t(raw*65536u),mix=raw==127?0x7fffff:q;
        classic::PrimaryRuntime primary;primary.setBase(fx,false);const auto p=primary.visit();
        check(p.commonDrive==q && p.mix==mix && p.treble==q && p.highcut==q,"primary native receiver words");
        classic::LegacyCommonRuntime legacy;legacy.setBase(fx,false);const auto l=legacy.visit();
        check(l.commonDrive==q && l.mix==mix && l.treble==q && l.highcut==q,"legacy common native receiver words");
        classic::WaveShaperRuntime wave;wave.setBase(fx,false);const auto w=wave.visit();
        check(w.commonDrive==q && w.mix==mix && w.treble==q && w.highcut==q,"wave shaper native receiver words");
        classic::CommonRuntime common;common.setBase(fx,false);const auto c=common.visit();
        check(c.commonDrive==q && c.mix==mix && c.treble==q && c.highcut==q,"common native receiver words");
        ti2::distortion_rate_word::ModernRuntime modern;modern.setBase(fx,false);const auto m=modern.visit();
        check(m.drive==q && m.mix==mix && m.smoothing==mix,"modern reducer native Drive/Mix/Quality");
        ti2::distortion_rate_word::LegacyRuntime reducer;reducer.setBase(fx,false);const auto r=reducer.visit();
        check(r.drive==q && r.mix==mix,"legacy reducer native Drive/Mix");
        ti2::distortion_spice_word::Runtime spice;spice.setBase(fx,false);const auto s=spice.visit();
        check(s.source.drive==q && s.source.tone==q && s.mix==mix && s.highcut==q,"Spice native Drive/Tone/Mix/High Cut");
        checks+=7;
    }
    for(unsigned id:{70u,71u})for(unsigned raw=0;raw<128;++raw) {
        auto patch=baseline;const auto axis=id==70?Axis::mix:Axis::drive;
        const auto* control=desktop::findParameter(id);
        check(control && control->steps==127 && control->minimum==0 && control->maximum==127,"desktop distortion native range");
        check(desktop::setParameter(patch,id,raw/127.) && dp::parameter(patch,axis)==raw,"desktop distortion exact input");
        check(control->read(patch)==raw && std::abs(desktop::getParameter(patch,id)-raw/127.)<1e-15,"desktop distortion exact readback");
        ++checks;
    }
    for(const auto axis:{Axis::selector,Axis::quality}) {
        auto legacy=baseline;legacy.effects.ti2DistortionRawValid=false;
        check(dp::setParameter(legacy,axis,0) && legacy.effects.ti2DistortionRawValid &&
              legacy.effects.ti2DistortionQualityValid,"selector-only and Quality-only gestures migrate the full native raw bank");
        check(dp::parameter(legacy,axis)==0,"a first native selector/Quality gesture keeps its exact coordinate");
    }
    for(unsigned raw:{0u,127u}) {
        auto patch=baseline;for(unsigned axis=0;axis<6;++axis)dp::setParameter(patch,Axis(axis),raw);
        for(bool sparse:{false,true}) {
            std::stringstream stream;
            check(sparse?saveSparsePreset(stream,patch):savePreset(stream,patch),"distortion native state saves");
            Patch recalled;check(loadPreset(stream,recalled) && samePatch(virion::sanitized(patch,192000),recalled),"native distortion state round trip");
        }
    }
    {
        std::ostringstream complete;
        check(savePreset(complete,baseline),"distortion migration fixture saves");
        const std::array<std::string,6> added{{"effects.ti2DistortionRawValid ","effects.ti2DistortionDriveRaw ",
            "effects.ti2DistortionMixRaw ","effects.ti2DistortionTrebleRaw ","effects.ti2DistortionHighCutRaw ","effects.ti2DistortionToneRaw "}};
        std::string legacy,partial;std::istringstream lines(complete.str());std::string line;
        while(std::getline(lines,line)) {
            bool newField=false;for(const auto& prefix:added)newField|=line.rfind(prefix,0)==0;
            if(!newField)legacy+=line+'\n';
            if(line.rfind(added[0],0)!=0)partial+=line+'\n';
        }
        Patch recalled;std::istringstream old(legacy);
        check(loadPreset(old,recalled) && !recalled.effects.ti2DistortionRawValid &&
              recalled.effects.ti2DistortionQualityValid && recalled.effects.ti2DistortionQualityRaw==127,
              "old Quality-only native metadata remains readable without manufacturing the new raw bank");
        const auto preserved=recalled;std::istringstream missing(partial);
        check(!loadPreset(missing,recalled) && samePatch(recalled,preserved),"partial new raw bank rejects atomically");
    }
    auto invalid=baseline;
    check(!dp::setParameter(invalid,Axis::highCut,128) && samePatch(invalid,baseline),"bad distortion edit is atomic");
    check(!dp::setParameter(invalid,Axis::selector,26) && samePatch(invalid,baseline),"unsupported selector is atomic");
    invalid.effects.ti2DistortionHighCutRaw=128;
    check(!dp::coordinatesSupported(invalid.effects),"invalid native words are never repaired into a processor input");
    check(!dp::selectorSupported(invalid),"invalid native patch is rejected");
    invalid=baseline;invalid.effects.ti2DistortionRawValid=false;invalid.effects.ti2DistortionQualityRaw=128;
    check(!dp::coordinatesSupported(invalid.effects),"invalid historical native Quality is rejected independently of the new raw bank");
    invalid=baseline;invalid.ti2OriginalParameters.values[228]=127;
    check(!dp::selectorSupported(invalid),"unsupported original selector survives until an explicit gesture");
    check(dp::setParameter(invalid,Axis::selector,2) && dp::selectorSupported(invalid),"valid selector gesture replaces unsupported original byte");
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    auto realtime=baseline;
    for(unsigned raw=0;raw<128;++raw)for(unsigned axis=0;axis<6;++axis)dp::setParameter(realtime,Axis(axis),raw);
    allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"native distortion control edits allocate nothing");
    std::cout<<"PASS native distortion coordinates, original bytes, seven runtime receiver-word paths, desktop endpoints, state, invalid inputs and allocations: "<<checks<<" cases\n";
}
