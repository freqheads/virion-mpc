#pragma once
#include <dsp_lab/words.hpp>
#include <dsp_lab/runtime_integer.hpp>
#include <algorithm>
#include <array>
#include <cstdint>

// Original native ports of identified TI2 firmware arithmetic kernels.
// The ordinary envelope kernel is used by the optional native audible adapter.
// Filter coefficients/routing and full-patch sound matching remain unverified.
// Inputs must satisfy the explicit signed-word/state preconditions below.
// Optional pinned-core differential drivers live in comparison/reference/.
namespace virion::ti2 {
// Original portable scalar implementation. Preconditions: all operands signed 24-bit;
// S1=1, S0=RM=SA=SM=DM=0. Coefficients are in instruction consumption order.
inline int32_t quantize(int64_t sum) {
    constexpr uint64_t mask=(uint64_t{1}<<22)-1,half=uint64_t{1}<<21;
    const uint64_t r=uint64_t(sum)&mask;
    auto q=dsp_lab::sign_extend(uint64_t(sum)>>22,42);
    q+=int64_t(r>half || (r==half && (uint64_t(q)&1)));
    return static_cast<int32_t>(std::clamp(q,int64_t{-8388608},int64_t{8388607}));
}
struct Cascade {
    std::array<int32_t,10> c{};
    std::array<int32_t,2> hx{},hz{},hy{}; // previous, second previous
    // Two independent lanes, identical coefficient arrays. Ordered scalar
    // quantization and every history update remain the ordinary kernel's.
    static std::array<int32_t,2> stepPair(Cascade& a,Cascade& b,
                                       int32_t x0,int32_t x1,bool secondStage) {
        const std::array<int32_t,5> first{{a.c[0],a.c[1],a.c[2],a.c[3],a.c[4]}};
        const auto zs=dsp_lab::runtime::dot5I32x2(first,
            {{{{x0,x1}},{{a.hx[0],b.hx[0]}},{{a.hx[1],b.hx[1]}},
              {{a.hz[0],b.hz[0]}},{{a.hz[1],b.hz[1]}}}});
        // The five signed24 products provide the shared transfer's positive
        // headroom. Their shifted sum also fits signed32, so native narrowing
        // does not set the architecture's cumulative saturation flag here.
        const auto z=dsp_lab::runtime::roundShiftEvenClampI64x2<22,24>(zs);
        auto y=z;
        if(secondStage) {
            const std::array<int32_t,5> second{{a.c[5],a.c[6],a.c[7],a.c[8],a.c[9]}};
            const auto ys=dsp_lab::runtime::dot5I32x2(second,
                {{{{z[0],z[1]}},{{a.hz[0],b.hz[0]}},{{a.hz[1],b.hz[1]}},
                  {{a.hy[0],b.hy[0]}},{{a.hy[1],b.hy[1]}}}});
            y=dsp_lab::runtime::roundShiftEvenClampI64x2<22,24>(ys);
        }
        a.hx={{x0,a.hx[0]}};b.hx={{x1,b.hx[0]}};
        a.hz={{z[0],a.hz[0]}};b.hz={{z[1],b.hz[0]}};
        a.hy={{y[0],a.hy[0]}};b.hy={{y[1],b.hy[0]}};
        return y;
    }
    int32_t step(int32_t x) {return step(x,true);}
    int32_t step(int32_t x,bool secondStage) {
        auto z=quantize(int64_t(c[0])*x+int64_t(c[1])*hx[0]+int64_t(c[2])*hx[1]+int64_t(c[3])*hz[0]+int64_t(c[4])*hz[1]);
        auto y=secondStage?quantize(int64_t(c[5])*z+int64_t(c[6])*hz[0]+int64_t(c[7])*hz[1]+int64_t(c[8])*hy[0]+int64_t(c[9])*hy[1]):z;
        hx={x,hx[0]}; hz={z,hz[0]}; hy={y,hy[0]};
        return y;
    }
};

// Original scalar implementation of an ordinary external envelope stage.
// Preconditions: SR S0=S1=SA=SM=DM=0; 0 <= level48 < 2^47;
// coefficient is signed 24 bit; 0 <= target24 <= 0x7fffff; shift <= 7.
// Excludes negative target marker stages and internal $B12/$B14 special stages.
// level48 combines the unsigned low 24-bit fraction with the high level word.
struct EnvelopeState { int64_t level48=0; uint32_t stage=0; };
inline int32_t stepEnvelope(EnvelopeState& s,int32_t coefficient,int32_t target24,unsigned shift=7) {
    const int64_t unit=int64_t{1}<<24;
    const int64_t shifted=int64_t(coefficient)*(int64_t{1}<<shift);
    if(shifted==0)return int32_t(s.level48/unit);
    int64_t next;
    if(shifted>0)next=s.level48+shifted*unit;
    else {
        const int64_t c=std::clamp(shifted,int64_t{-8388608},int64_t{8388607});
        const int64_t high=s.level48/unit;
        next=s.level48+2*high*c;
    }
    const int64_t target=int64_t(target24)*unit;
    if((shifted>0 && next>=target)||(shifted<0 && next<=target)) {
        s.level48=target;++s.stage;
    } else s.level48=next;
    return int32_t(s.level48/unit);
}

} // namespace virion::ti2
