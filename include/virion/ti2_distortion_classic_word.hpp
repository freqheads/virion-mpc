#pragma once
#include "ti2_character_graph.hpp"
#include <dsp_lab/runtime_fixed_interpolation.hpp>
#include <dsp_lab/words.hpp>

namespace virion::ti2::distortion_classic_word {
using Word=std::int32_t;
namespace rt=dsp_lab::runtime;
inline constexpr std::int64_t unit=std::int64_t{1}<<24;
inline Word transfer(std::int64_t a)noexcept {return rt::floorShiftClampI64x2<24,24>({a,0})[0];}
struct Resources {
    // Preserve the complete address neighborhood actually reachable by P0B62.
    // Adjacent original words are intentional: do not clamp to a guessed curve.
    std::array<std::array<Word,1026>,4> curve{};
    std::array<std::array<std::uint8_t,1026>,4> initialized{};
    std::array<Word,9> drive{};
    std::array<std::array<Word,9>,4> gain{};
    static constexpr unsigned words=4*1026+9+4*9,byteSize=32+3*words+4*1026;
    bool valid()const noexcept {
        for(auto row:curve)for(auto w:row)if(!character::sampleWord(w))return false;
        for(unsigned row=0;row<4;++row)for(unsigned i=0;i<1026;++i)
            if(initialized[row][i]>1||(!initialized[row][i]&&curve[row][i]))return false;
        for(auto w:drive)if(!character::sampleWord(w)||w<0)return false;
        for(auto row:gain)for(auto w:row)if(!character::sampleWord(w))return false;
        return true;
    }
    static std::optional<Resources> parse(const std::uint8_t* data,std::size_t size)noexcept {
        if(!data||size!=byteSize)return {};
        constexpr std::array<unsigned,8> header{{0x57434456,2,4,1026,9,0xb62,0x506de,words}};
        for(unsigned i=0;i<8;++i)if(dsp_lab::read_unsigned_word(data,32,i,{4,32,dsp_lab::ByteOrder::little})!=header[i])return {};
        Resources r;unsigned at=0;
        const auto get=[&](){return Word(dsp_lab::read_signed_word(data+32,size-32,at++,{3,24,dsp_lab::ByteOrder::little}));};
        for(auto& row:r.curve)for(auto& w:row)w=get();for(auto& w:r.drive)w=get();for(auto& row:r.gain)for(auto& w:row)w=get();
        at=32+3*words;for(auto& row:r.initialized)for(auto& w:row)w=data[at++];
        if(!r.valid())return {};return r;
    }
};
// Actual owner X34 and Y34 words, after their receiver callbacks. These are
// deliberately not presented as panel Drive/Mix: graph control ownership is
// separate from the legacy callback P506DE qualified by this component.
struct RawControls {Word x34=0,y34=0;};
struct LegacyOwner {unsigned selector=0;RawControls controls{};};
// P506DE consumes this distinct retained part word, not X5669F's graph
// selector. Accept only the four authenticated primary records and its real
// null word; do not reinterpret other record flags as one of these families.
inline std::optional<LegacyOwner> legacyOwner(Word x33,Word x34,Word y34)noexcept {
    if(!character::sampleWord(x34)||!character::sampleWord(y34))return {};
    if(!x33)return LegacyOwner{0,{x34,y34}};
    if(x33<0x1453e4||x33>0x1453f0||(x33-0x1453e4)%4)return {};
    return LegacyOwner{unsigned(x33-0x1453e4)/4+1,{x34,y34}};
}
struct Controls {Word scale=0,gain=0;};
inline std::optional<Controls> controls(const Resources& r,unsigned selector,RawControls raw)noexcept {
    if(!r.valid()||selector<1||selector>4||!character::sampleWord(raw.x34)||!character::sampleWord(raw.y34))return {};
    const auto coordinate=std::max<std::int64_t>(0,2*(std::int64_t(raw.y34)-0x400000));
    const auto phase=16*coordinate;const auto at=unsigned(phase/unit);
    const auto fraction=Word((std::uint64_t(phase)&0xffffffu)>>1);
    if(at>=8)return {};
    const auto drive=transfer(rt::interpolateSigned24Accumulator(r.drive[at],r.drive[at+1],fraction));
    const auto gain=transfer(rt::interpolateSigned24Accumulator(r.gain[selector-1][at],r.gain[selector-1][at+1],fraction));
    return Controls{transfer(4*std::int64_t(256)*drive),transfer(4*std::int64_t(raw.x34)*gain)};
}
// P0B62: table-address MAC, unsigned fractional interpolation, limiting move,
// then output MPY. The interpolation fraction is floored to23 bits by ASR.
// No histories, allocation, sample buffering or added latency belong here.
template<class Read>
inline std::optional<Word> processCurve(Controls c,Word input,const Read& read)noexcept {
    if(c.scale<0||c.scale>512||!character::sampleWord(c.gain)||!character::sampleWord(input))return {};
    const auto phase=2*std::int64_t(c.scale)*input;
    const auto index=rt::detail::floorShiftI64<24>(phase);
    const auto fraction=Word((std::uint64_t(phase)&0xffffffu)>>1);
    const auto at=unsigned(index+512);if(at>=1025)return {};
    const auto first=read(at),second=read(at+1);
    if(!first||!second||!character::sampleWord(*first)||!character::sampleWord(*second))return {};
    const auto shaped=transfer(rt::interpolateSigned24Accumulator(*first,*second,fraction));
    return transfer(2*std::int64_t(shaped)*c.gain);
}
inline std::optional<Word> process(const Resources& r,unsigned selector,Controls c,Word input)noexcept {
    if(selector<1||selector>4)return {};
    return processCurve(c,input,[&](unsigned at)->std::optional<Word>{
        return r.initialized[selector-1][at]?std::optional<Word>{r.curve[selector-1][at]}:std::nullopt;
    });
}
template<std::size_t N>
inline bool processLegacy(const Resources& r,unsigned selector,RawControls raw,
        std::array<std::array<Word,N>,2>& stereo)noexcept {
    if(N<2||N>128||(N&1))return false;
    const auto c=controls(r,selector,raw);if(!c)return false;
    auto next=stereo;
    for(auto& channel:next)for(auto& input:channel){const auto out=process(r,selector,*c,input);if(!out)return false;input=*out;}
    stereo=next;return true;
}
} // namespace virion::ti2::distortion_classic_word
