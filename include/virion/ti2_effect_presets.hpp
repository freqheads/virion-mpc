#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <istream>
#include <string>
#include <string_view>

namespace virion::ti2 {
// Private extracted data only. These profiles do not implement the reverb DSP.
struct ReverbProfile {
    std::array<std::int32_t,43> geometry{};
    std::array<std::int32_t,9> decayCurve{};
};
struct EffectPresets {
    std::array<ReverbProfile,4> reverb{};
    std::array<std::array<std::int32_t,2>,26> sharedDelayRecords{};
};
inline constexpr std::array<std::string_view,4> reverbProfileNames{
    "Ambience","Small Room","Large Room","Hall"};
inline constexpr unsigned reverbProfileIndex(unsigned raw) {return std::min(raw,3u);}
inline constexpr unsigned classicDelayIndex(unsigned raw) {
    return raw<2?raw:raw<=22?raw+3:1;
}
inline constexpr unsigned sharedReverbModeIndex(unsigned raw) {
    return raw==0?0:std::min(raw,3u)+1;
}
inline bool loadEffectPresets(std::istream& input,EffectPresets& destination,std::string* error=nullptr) {
    const auto fail=[&](const char* message){if(error)*error=message;return false;};
    std::string key;unsigned version=0;
    if(!(input>>key>>version)||key!="VirionEffectPresets"||version!=1)return fail("Invalid effect preset header");
    EffectPresets candidate;
    const auto section=[&](const std::string& expected,auto& words) {
        if(!(input>>key)||key!=expected)return false;
        for(auto& word:words) {
            std::int64_t value;
            if(!(input>>value)||value< -8388608||value>8388607)return false;
            word=static_cast<std::int32_t>(value);
        }
        return true;
    };
    for(unsigned i=0;i<4;++i) {
        auto& room=candidate.reverb[i];
        if(!section("geometry"+std::to_string(i),room.geometry)||!section("curve"+std::to_string(i),room.decayCurve))
            return fail("Incomplete effect preset profile");
        if(room.decayCurve.front()!=0||room.decayCurve.back()!=8388607||
           !std::is_sorted(room.decayCurve.begin(),room.decayCurve.end()))return fail("Invalid effect decay curve");
    }
    if(!(input>>key)||key!="sharedDelayRecords")return fail("Missing delay records");
    for(auto& record:candidate.sharedDelayRecords)for(auto& word:record) {
        std::int64_t value;
        if(!(input>>value)||value< -8388608||value>8388607)return fail("Invalid delay record");
        word=static_cast<std::int32_t>(value);
    }
    const auto& records=candidate.sharedDelayRecords;
    if(records[0]!=std::array<std::int32_t,2>{0,0}||records[1]!=std::array<std::int32_t,2>{0,8388607})
        return fail("Invalid delay dispatch records");
    for(unsigned i=2;i<5;++i)if(records[i]!=std::array<std::int32_t,2>{1-static_cast<std::int32_t>(i),0})
        return fail("Invalid reverb dispatch marker");
    if(input>>key)return fail("Trailing effect preset data");
    if(input.bad())return fail("Effect preset stream error");
    destination=candidate;if(error)error->clear();return true;
}
} // namespace virion::ti2
