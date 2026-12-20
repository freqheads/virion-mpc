#pragma once
#include "ti2_oscillators.hpp"
namespace virion::ti2 {
struct OutputHighpassCoefficients {int32_t first=0,previous=0,feedback=0;};
// P:$1421 setup with cutoff clamped to table entry0 and canonical unity gain.
inline OutputHighpassCoefficients outputHighpassCoefficients(const OscillatorTables& tables) {
    const auto head=tables.outputHighpassProfile[0],second=tables.outputHighpassProfile[1];
    return {int32_t(filterFloor(int64_t(head)*0x7fffff,8388608)),
        int32_t(filterFloor(-int64_t(head)*0x7fffff,8388608)),head-second};
}
// P:$1442, S1 scaling: Q22 products, convergent rounding, signed24 limiting.
struct OutputHighpass {
    int32_t input=0,output=0;
    int32_t sample(const OutputHighpassCoefficients& c,int32_t value) {
        const auto sum=int64_t(c.first)*value+int64_t(c.previous)*input+int64_t(c.feedback)*output;
        auto word=filterFloor(sum,4194304);const auto fraction=sum-word*4194304;
        if(fraction>2097152||(fraction==2097152&&(word&1)))++word;
        input=value;output=int32_t(std::clamp(word,int64_t{-8388608},int64_t{8388607}));return output;
    }
};
} // namespace virion::ti2
