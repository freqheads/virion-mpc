#pragma once
#include "../../../include/virion/patch.hpp"
#include "Parameters.hpp"

// Read plain canonical values, including pending state projections. Width
// edits enable narrow duty in the same transaction, so resolve that final state.
template<class Read>
inline int classicWidthParameter(size_t oscillator,Read read,bool enableNarrow=false) {
    const int mode=int(std::lround(read(kOscillatorModeParameters[2])));
    const auto third=mode==2?virion::Waveform::pulse:
                     mode==5?virion::Waveform::classic:virion::Waveform::saw;
    const unsigned source=virion::classicWidthSource(
        enableNarrow || read(kClassicNarrowWidthIndex)>=.5,
        read(kClassicOriginalMixIndex)>=.5,third,unsigned(oscillator));
    return kClassicWidthParameters[source];
}
