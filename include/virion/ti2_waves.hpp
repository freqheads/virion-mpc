#pragma once
#include "ti2_filter.hpp"
#include <vector>
#include <limits>

namespace virion::ti2 {
// User-extracted decoded wave frames and original pitch bands. No sampled or
// firmware wave data is embedded in native code. Immutable during rendering.
struct WaveBand {
    int32_t ceiling=0,scale=0;
    uint32_t center=0;
    bool resample=false;
};
struct WaveTable {
    uint32_t frames=0,stride=0;
    bool resample=false;
    std::vector<WaveBand> bands;
    std::vector<int32_t> samples;
    bool valid() const {
        if(!frames||frames>256||bands.empty()||bands.size()>16||samples.empty()||samples.size()>1048576)return false;
        if(frames>1&&!stride)return false;
        int32_t previous=-1;
        for(const auto& b:bands) {
            if(b.ceiling<=previous||b.ceiling>0x7fffff||b.scale<1||b.scale>4096||b.center<uint32_t(b.scale))return false;
            const uint64_t end=uint64_t(b.center)+b.scale+uint64_t(frames-1)*stride;
            if(end>=samples.size())return false;
            previous=b.ceiling;
        }
        if(previous!=0x7fffff)return false;
        for(auto word:samples)if(word< -8388608||word>8388607)return false;
        return true;
    }
};
struct WaveLibrary {
    std::array<WaveTable,100> waves;
    std::array<int32_t,33> indexSharpness{};
    bool has(unsigned id) const {return id<waves.size()&&waves[id].frames!=0;}
    bool valid() const {
        int32_t previous=32768;bool any=false;
        for(auto v:indexSharpness){if(v<previous||v>0x7fffff)return false;previous=v;}
        for(const auto& w:waves)if(w.frames){if(!w.valid())return false;any=true;}
        return any;
    }
};
inline bool loadWaveLibrary(std::istream& input,WaveLibrary& output,std::string* error=nullptr) {
    const auto fail=[&](){if(error)*error="Invalid TI2 wave resource";return false;};
    std::string label;unsigned version=0,count=0;
    if(!(input>>label>>version>>count)||label!="VirionTI2Waves"||version!=2||!count||count>100)return fail();
    WaveLibrary next;
    if(!(input>>label)||label!="indexSharpness")return fail();
    for(auto& v:next.indexSharpness){int64_t word=0;if(!(input>>word)||word<32768||word>0x7fffff)return fail();v=int32_t(word);}
    uint64_t total=0;
    for(unsigned i=0;i<count;++i) {
        unsigned id=0,frames=0,stride=0,bands=0,words=0,flags=0;
        if(!(input>>label>>id>>frames>>stride>>flags>>bands>>words)||label!="wave"||id>=100||next.has(id)||
            flags>1||!frames||frames>256||bands<1||bands>16||!words||words>1048576)return fail();
        total+=words;if(total>4194304)return fail();
        auto& w=next.waves[id];w.frames=frames;w.stride=stride;w.resample=flags!=0;w.bands.resize(bands);
        for(auto& b:w.bands){unsigned f=0;if(!(input>>b.ceiling>>b.scale>>b.center>>f)||f>1)return fail();b.resample=f!=0;}
        w.samples.resize(words);
        for(auto& v:w.samples){int64_t word=0;if(!(input>>word)||word< -8388608||word>8388607)return fail();v=int32_t(word);}
        if(!w.valid())return fail();
    }
    if(input>>label||input.bad()||!next.valid())return fail();
    output=std::move(next);if(error)error->clear();return true;
}
// Ordinary SR rounding: nearest with ties to even, then signed-word limiting.
inline int32_t waveRound(int64_t accumulator) {
    constexpr int64_t unit=int64_t{1}<<24;
    auto q=dsp_lab::sign_extend(uint64_t(accumulator)>>24,40);
    const auto r=uint64_t(accumulator)&0xffffffu;
    if(r>unit/2||(r==unit/2&&q%2))++q;
    return int32_t(std::clamp(q,int64_t{-8388608},int64_t{8388607}));
}
struct WaveControls {
    int32_t scale=0,blend=0,ratio=32768;
    uint32_t center=0;
};
inline int32_t waveIndexSharpness(const WaveLibrary& library,unsigned raw) {
    const uint32_t coordinate=std::min(raw,127u)*65536u;
    const unsigned index=coordinate>>18;const int64_t fraction=coordinate&0x3ffffu;
    return int32_t(filterFloor(int64_t(library.indexSharpness[index])*262144+
        fraction*(library.indexSharpness[index+1]-library.indexSharpness[index]),262144));
}
// Native decoded-cache selector at $590D3-$59113.
inline WaveControls waveControls(const WaveTable& wave,int32_t increment,int32_t position,int32_t sharpness) {
    const WaveBand* selected=&wave.bands.back();
    for(const auto& band:wave.bands)if(increment<=band.ceiling){selected=&band;break;}
    const int64_t coordinate=2*int64_t(wave.frames-1)*std::clamp(position,0,0x7fffff);
    const auto frame=uint32_t(coordinate>>24);const auto fraction=coordinate&0xffffff;
    const auto blend=std::max(0,filterWord((int64_t{0x400000}<<24)+256*int64_t(sharpness)*(fraction-0x800000)));
    const int32_t ratio=wave.resample && selected->resample?
        int32_t(std::min(int64_t{32767},int64_t(selected->ceiling>>8)*32768/std::max(increment,1))*256):32768;
    return {selected->scale,blend,ratio,selected->center+frame*wave.stride};
}
namespace wave_detail {
template<bool Saturate> inline int32_t rounded(int64_t accumulator) {
    if constexpr(Saturate)return waveRound(accumulator);
    auto q=dsp_lab::sign_extend(uint64_t(accumulator)>>24,40);
    const auto r=uint64_t(accumulator)&0xffffffu;
    if(r>0x800000u||(r==0x800000u&&q%2))++q;
    return int32_t(q);
}
// One body preserves the public saturated kernel and its trusted specialization.
template<bool Saturate> inline int32_t sample(const WaveTable& wave,int32_t phase,const WaveControls& c) {
    const int64_t coordinate=int64_t(c.center)*(int64_t{1}<<24)+2*int64_t(phase)*c.scale;
    const auto index=uint32_t(uint64_t(coordinate)>>24);
    const auto fraction=uint32_t(coordinate)&0xffffffu;
    int32_t weight=int32_t(fraction>>1);
    const auto interpolate=[&](uint32_t start,bool rounded) {
        const auto accumulator=int64_t(wave.samples[start])*(int64_t{1}<<24)+
            2*int64_t(weight)*(int64_t(wave.samples[start+1])-wave.samples[start]);
        if(rounded)return wave_detail::rounded<Saturate>(accumulator);
        if constexpr(Saturate)return filterWord(accumulator);
        return int32_t(dsp_lab::sign_extend(uint64_t(accumulator)>>24,40));
    };
    if(!c.blend&&c.ratio==32768)return interpolate(index,false);
    weight=filterWord(512*int64_t(c.ratio)*weight);
    const auto a=interpolate(index,true);
    if(!c.blend)return a;
    const auto b=interpolate(index+wave.stride,true);
    return rounded<Saturate>(2*(int64_t(a)*(0x7fffff-c.blend)+int64_t(b)*c.blend));
}
} // namespace wave_detail
// Native scalar sample kernel from $59121-$591DA. Controls must select existing
// frames/bands; phase is signed24. Keep saturation for general caller controls.
inline int32_t waveSample(const WaveTable& wave,int32_t phase,const WaveControls& c) {
    return wave_detail::sample<true>(wave,phase,c);
}
// Engine-only trusted route: immutable validated signed24 data, signed24 phase,
// safe indices, ratio>=0 and blend in [0,0x7fffff] from waveControls(). Both
// interpolations are convex; final mix weights sum to less than one. Therefore
// their outputs fit signed24 without clamping. The weight clamp remains needed.
inline int32_t waveSampleBounded(const WaveTable& wave,int32_t phase,const WaveControls& c) {
    return wave_detail::sample<false>(wave,phase,c);
}
} // namespace virion::ti2
