#pragma once
#include "ti2_oscillators.hpp"
#include <stdexcept>
namespace virion::ti2 {
inline int64_t phaseAccumulator(int64_t value) {
    const auto bits=uint64_t(value)&((uint64_t{1}<<56)-1);
    return bits&(uint64_t{1}<<55)?int64_t(bits)-(int64_t{1}<<56):int64_t(bits);
}
inline int32_t phaseWord(int64_t accumulator) {
    return int32_t(dsp_lab::sign_extend((uint64_t(accumulator)>>24)&0xffffffu,24));
}
inline int32_t phaseRound(int64_t accumulator) {
    const auto bits=uint64_t(accumulator),fraction=bits&0xffffffu;
    auto word=bits>>24;
    word+=uint64_t(fraction>0x800000u||(fraction==0x800000u&&(word&1)));
    return int32_t(dsp_lab::sign_extend(word&0xffffffu,24));
}
struct WavetablePhase {
    int32_t phase=0,previousAmount=-8388608;
    bool needsInitialization=true;
    unsigned cursor=64,blockFrames=64;
    int32_t blockIncrement=0,gain=0,coefficient=0,coefficientStep=0,blockAmount=0;
    unsigned branch=0;
    int64_t accumulator=0;
    // One streaming sample of P:$17DB-$185D. Controls latch at vector boundaries.
    // frames is a power of two <=512, matching Y:$22; inputs are working words.
    int32_t sample(int32_t input,int32_t increment,int32_t amount,int32_t mode,
                   int32_t phaseControl,OscillatorRandom& random,unsigned frames=64) {
        constexpr int64_t unit=int64_t{1}<<24;
        if(cursor==blockFrames) {
            blockFrames=frames;cursor=0;
            if(needsInitialization){phase=phaseControl?phaseControl:random.advance();needsInitialization=false;}
            accumulator=int64_t(phase)*unit;blockIncrement=increment;blockAmount=amount;
            const int64_t normalizedMode=mode<65536?int64_t(mode)*65536:mode;
            branch=!amount||normalizedMode<65536?0:normalizedMode==65536?1:2;
            if(branch==1)gain=filterWord(2*int64_t(amount)*increment);
            if(branch==2) {
                const auto old=previousAmount;previousAmount=amount;
                if(old==amount||old==-8388608)branch=3;
                else {coefficient=-old;coefficientStep=int32_t(filterFloor(int64_t(old)-amount,frames));}
            }
        }
        accumulator=phaseAccumulator(accumulator+int64_t(blockIncrement)*unit);
        int32_t output=0;
        if(branch==1) {
            accumulator=phaseAccumulator(accumulator+256*int64_t(input)*gain);
            output=cursor+1==blockFrames?phaseRound(accumulator):phaseWord(accumulator);
        } else if(branch==2) {
            output=phaseWord(accumulator-32*int64_t(input)*coefficient);
            coefficient=filterWord(int64_t(coefficient+coefficientStep)*unit);
        } else if(branch==3)output=phaseWord(accumulator+32*int64_t(input)*blockAmount);
        else output=phaseWord(accumulator);
        if(++cursor==blockFrames)phase=branch==1?output:phaseWord(accumulator);
        return output;
    }
    template<std::size_t N> void process(std::array<int32_t,N>& output,const std::array<int32_t,N>& input,
                 int32_t increment,int32_t amount,int32_t mode,int32_t phaseControl,
                 OscillatorRandom& random,unsigned frames=N) {
        if(!frames||frames>N||frames>512||(frames&(frames-1)))throw std::invalid_argument("Invalid TI2 phase vector size");
        for(unsigned j=0;j<frames;++j)output[j]=sample(input[j],increment,amount,mode,phaseControl,random,frames);
    }
};
// P:$7C9-$7F1 ordinary classic oscillator spectral/saw source gains.
// shape is the working [0,1] word; amplitude/attenuation are unsigned Q23.
inline std::array<int32_t,2> classicSourceGains(int32_t shape,int32_t amplitude,int32_t attenuation,bool quarter) {
    const auto delta=int64_t(shape)-0x400000;
    const auto distance=std::abs(std::min(delta,int64_t{0x400000}));
    const auto level=filterWord(2*int64_t(quarter?0x200000:amplitude)*attenuation);
    auto spectral=2*distance*level;
    const auto saw=filterWord(-2*(distance-0x400000)*level);
    if(delta>=0)spectral=filterFloor(spectral,2);
    spectral+=filterFloor(spectral,2);
    return {filterWord(spectral),saw};
}
// Audible classic gains relative to the existing single-sine volume adapter.
// This preserves the recovered shape law, but not the complete gain frontend.
inline std::array<double,2> classicAudibleWeights(int32_t shape) {
    const auto gains=classicSourceGains(shape,0,0x7fffff,true);
    const auto endpoint=classicSourceGains(0,0,0x7fffff,true)[0];
    return {double(gains[0])/endpoint,double(gains[1])/endpoint};
}
// Firmware's $1BD endpoint convention, used by the wavetable FM amount setter.
inline int32_t wavetableFMAmount(unsigned raw) {return raw>=127?0x7fffff:int32_t(raw*65536u);}
// P:$566F1-$566F9: oscillator2 encoded phase is stored in X:$566BE.
inline int32_t secondOscillatorInitialPhase(unsigned raw) {
    return raw?OscillatorRandom::wrap(int64_t(std::min(raw,127u))*131072+0x800001):0;
}
// Oscillator1 reads X:$566B7; oscillator2 reads X:$566BE. Both can be advanced.
// The oscillator3 adapter retains its earlier policy; TI slave coupling is unproved.
inline int32_t wavetableInitialPhase(unsigned raw,unsigned index=0) {
    return index==1?secondOscillatorInitialPhase(raw):(raw?-8388608:0);
}
} // namespace virion::ti2
