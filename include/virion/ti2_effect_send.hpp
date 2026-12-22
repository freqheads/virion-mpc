#pragma once
#include "ti2_envelope_tables.hpp"
#include <cmath>

namespace virion::ti2 {
struct EffectSendWords { std::int32_t wet=0,dry=0; };
// Identified shared Send setter, ordinary SR, integer MIDI coordinate.
// Delay's wrapper expands its top endpoint; Reverb's wrapper does not.
// The sustain curve is the existing private envelope resource, not new data.
inline EffectSendWords effectSendWords(const std::array<std::int32_t,33>& sustain,
                                      unsigned raw,bool delay) {
    const auto word=[](std::int64_t n) {
        return std::int32_t(std::clamp(n,std::int64_t{-8388608},std::int64_t{8388607}));
    };
    std::int64_t input=std::int64_t(std::min(raw,127u))<<16;
    if(delay&&input>=0x7e0000)input=2*input-0x7e0000;
    const auto saved=word(input);
    std::int64_t a=input*(std::int64_t{1}<<24)+
        std::int64_t(saved)*(std::int64_t{1}<<22)+
        std::int64_t(saved)*(std::int64_t{1}<<21);
    const auto source=word(a>>24);
    a+=std::int64_t(source)*(std::int64_t{1}<<17)+
       std::int64_t(source)*(std::int64_t{1}<<10);
    const auto coordinate=word(a>>24);
    // The original limiting A-to-B transfer discards interpolation fractions
    // before the half/quarter combination. Retaining them changes 40 words.
    const auto curve=interpolateEnvelopeWord(sustain,std::uint32_t(coordinate));
    return {word((std::int64_t(coordinate)+3*std::int64_t(curve))/4),
            word(4*(std::int64_t{0x7f0000}-saved))};
}
// Continuous host controls interpolate qualified integer knots. This is a
// native UI policy, not proof of original fractional-parameter processing.
inline std::array<double,2> effectSendWeights(const std::array<std::int32_t,33>& sustain,
                                            double mix,bool delay) {
    const double position=std::clamp(std::isfinite(mix)?mix:0.,0.,1.)*127;
    const auto lower=unsigned(position);
    const auto a=effectSendWords(sustain,lower,delay);
    const auto b=effectSendWords(sustain,std::min(lower+1,127u),delay);
    const auto fraction=position-lower;
    return {{(a.dry+fraction*(b.dry-double(a.dry)))/8388608.,
             (a.wet+fraction*(b.wet-double(a.wet)))/8388608.}};
}
} // namespace virion::ti2
