#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <istream>
#include <string>

namespace virion::ti2 {
// User-extracted data only. No firmware table contents are embedded here.
struct EnvelopeTables {
    std::array<std::int32_t,33> attack{},sustain{};
    std::array<std::int32_t,37> decay{};
    bool hasSustainSlope=false,hasVelocityGuard=false;
    std::int32_t velocityGuard=0;
};
inline bool loadEnvelopeTables(std::istream& input,EnvelopeTables& destination,std::string* error=nullptr) {
    const auto fail=[&](const char* message){if(error)*error=message;return false;};
    std::string magic;unsigned version=0,count=0;
    if(!(input>>magic>>version>>count)||magic!="VirionEnvelopeTables"||!((version==1&&count==33)||((version==2||version==3)&&count==37)))
        return fail("Invalid TI2 envelope table header");
    EnvelopeTables candidate;
    const auto section=[&](const char* label,auto& table,unsigned size,bool ascending) {
        std::string name;if(!(input>>name)||name!=label)return false;
        for(unsigned i=0;i<size;++i) {
            std::int64_t number=0;
            if(!(input>>number)||number<0||number>0x7fffff)return false;
            table[i]=static_cast<std::int32_t>(number);
            if(i && (ascending?table[i]<table[i-1]:table[i]>table[i-1]))return false;
        }
        for(unsigned i=size;i<table.size();++i)table[i]=table[size-1];
        return true;
    };
    if(!section("attack",candidate.attack,33,false)||
       !section("decay",candidate.decay,version>=2?37:33,false)||
       !section("sustain",candidate.sustain,33,true))return fail("Invalid TI2 envelope table section");
    candidate.hasSustainSlope=version>=2;
    if(version>=3) {
        std::string label;std::int64_t word=0;
        if(!(input>>label>>word)||label!="velocityGuard"||word< -8388608||word>8388607)return fail("Invalid TI2 velocity lookup guard");
        candidate.velocityGuard=static_cast<std::int32_t>(word);candidate.hasVelocityGuard=true;
    }
    std::string extra;if(input>>extra||input.bad())return fail("Trailing or unreadable envelope data");
    destination=candidate;if(error)error->clear();return true;
}
template<std::size_t N> inline std::int32_t interpolateEnvelopeWord(const std::array<std::int32_t,N>& table,std::uint32_t coordinate) {
    // Ordinary nonnegative Q23 table coordinate used by the identified setters.
    // Division rounds down, including a descending interpolation segment.
    coordinate=std::min(coordinate,static_cast<std::uint32_t>((N-1)*262144-1));
    const auto index=coordinate>>18;const std::int64_t fraction=coordinate&0x3ffffu;
    const std::int64_t numerator=std::int64_t(table[index])*262144+
        std::int64_t(table[index+1]-table[index])*fraction;
    return static_cast<std::int32_t>(numerator/262144);
}
inline std::int32_t attackCoefficient(const EnvelopeTables& tables,unsigned raw,std::int32_t rateScaleQ23) {
    const auto word=interpolateEnvelopeWord(tables.attack,std::min(raw,127u)<<16);
    // A transfer to a data word limits positive overflow (visible at raw zero
    // in the 44.1 kHz runtime), even though the accumulator itself is wider.
    return static_cast<std::int32_t>(std::min<std::int64_t>(0x7fffff,(std::int64_t(word)*rateScaleQ23)/4194304));
}
inline std::int32_t fallingCoefficient(const EnvelopeTables& tables,unsigned raw,std::int32_t rateScaleQ23) {
    const auto word=interpolateEnvelopeWord(tables.decay,std::min(raw,127u)<<16);
    // NEG occurs before accumulator transfer: floor(-positive), not -floor.
    const auto product=std::int64_t(word)*rateScaleQ23;
    return static_cast<std::int32_t>(-(product+4194303)/4194304);
}
inline std::int32_t sustainTarget(const EnvelopeTables& tables,unsigned raw) {
    const std::uint32_t expanded=std::min(raw,127u)*66052u; // u + u/128 + u/16384, u=raw<<16
    const auto table=interpolateEnvelopeWord(tables.sustain,expanded);
    return static_cast<std::int32_t>(std::min<std::int64_t>(0x7fffff,(std::int64_t(expanded)+table)/2+256));
}
inline std::int32_t sustainSlopeCoefficient(const EnvelopeTables& tables,unsigned raw,std::int32_t rateScaleQ23) {
    raw=std::min(raw,127u);
    if(raw==64)return 0;
    // Setter $04F451 and helper $0002F1: mirrored distance to an endpoint,
    // doubled, with lookup-address contributions 2^-18 and 2^-21.
    const auto coordinate=(raw<64?raw:128-raw)*147456u;
    const auto word=interpolateEnvelopeWord(tables.decay,coordinate);
    const auto product=std::int64_t(word)*rateScaleQ23;
    // The helper transfers A into the outer handler without data-word rounding;
    // retain its fraction through NEG/ASR to obtain floor of the signed result.
    return raw<64?static_cast<std::int32_t>(-(product+8388607)/8388608):
        static_cast<std::int32_t>(product/16777216);
}
// Filter attack setter $04F40C differs from the amplitude attack lookup. It
// retains the falling-lookup fraction through ASR and the quadratic correction.
inline std::int32_t filterAttackCoefficient(const EnvelopeTables& tables,unsigned raw,std::int32_t rateScaleQ23) {
    raw=std::min(raw,127u);
    if(raw==0)return 0x7fffff;
    const std::int64_t word=interpolateEnvelopeWord(tables.decay,raw<<16);
    const auto half=2*word*rateScaleQ23;
    const auto high=half/16777216;
    return static_cast<std::int32_t>(std::min<std::int64_t>(0x7fffff,(half+word*high)/16777216));
}
// Filter sustain setter $04F4A8 expands linearly rather than applying the
// amplitude sustain table, and limits its maximum at signed Q23 full scale.
inline std::int32_t filterSustainTarget(unsigned raw) {
    return static_cast<std::int32_t>(std::min(std::min(raw,127u)*66052u+256u,0x7fffffu));
}
// Control conversion uses user-extracted resources; no firmware runs in audio.
} // namespace virion::ti2
