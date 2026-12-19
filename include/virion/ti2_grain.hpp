#pragma once
#include "ti2_wavetable_pwm.hpp"
namespace virion::ti2 {
// P:$1963-$1972 calls $12D with exponent7, then scales the base increment.
inline std::array<int32_t,2> grainRatio(const OscillatorTables& t,int32_t pitch,int32_t increment) {
    constexpr int64_t unit=int64_t{1}<<24;
    const auto coordinate=filterFloor(2*int64_t(pitch)*0x2aaaaa,262144);
    const auto exponent=filterFloor(coordinate,unit);
    const auto fraction=uint32_t(coordinate)&0xffffffu,index=fraction>>18;
    const auto blend=int64_t(fraction&0x3ffffu)*64;
    auto value=int64_t(t.exponential[index])*unit+blend*(t.exponential[index+1]-t.exponential[index]);
    const auto shift=14-exponent;
    value=shift>=0?filterFloor(value,int64_t{1}<<shift):phaseAccumulator(value*(int64_t{1}<<(-shift)));
    const auto ratio=filterWord(phaseAccumulator(value*256));
    const auto frequency=filterWord(phaseAccumulator(256*int64_t(ratio)*increment));
    return {ratio,frequency};
}
struct GrainControls {
    std::array<int32_t,2> ratio{},increment{};
    int32_t baseIncrement=0;bool complex=false;
};
// Original working-control graph. Center is parameter298/318; separation is
// parameter293/313. Both use the setter's <<16 working coordinate.
inline GrainControls grainControls(const OscillatorTables& t,unsigned mode,int32_t pitch,int32_t increment,
                                   unsigned centerRaw,unsigned separationRaw) {
    constexpr int64_t unit=int64_t{1}<<24;
    GrainControls c;c.complex=mode==5||mode==7;c.baseIncrement=c.complex?int32_t(filterFloor(increment,2)):increment;
    const auto rawCenter=int32_t(std::min(centerRaw,127u)*65536u);
    const auto rawSeparation=int32_t(std::min(separationRaw,127u)*65536u);
    const auto sum=[](int32_t a,int32_t b){return filterWord((int64_t(a)+b)*(int64_t{1}<<24));};
    auto center=rawCenter;
    if(mode>=6) {
        center=filterWord((int64_t(t.grainProfile[mode==6?1:2])-pitch)*unit);
        center=sum(center,t.grainProfile[0]);center=sum(center,rawCenter);
    }
    const auto depth=c.complex?waveRound(2*int64_t(rawSeparation)*t.grainProfile[3]):0;
    for(unsigned j=0;j<(c.complex?2u:1u);++j) {
        auto local=sum(center,j?-depth:depth);
        if(mode<6)local=oscillatorPitchControl(t,0,local,mode==4?0x400000:0x340000,0x7fffff);
        const auto control=grainRatio(t,local,c.baseIncrement);c.ratio[j]=control[0];c.increment[j]=control[1];
    }
    return c;
}
// P:$1947-$1961. The first product rounds before the raw left shift; later
// products retain their fraction. The first gain update retains its fraction.
struct GrainScale {
    int32_t previous=-8388608;int64_t coefficient=0,nextCoefficient=0,step=0;bool first=true;
    void begin(int32_t target,unsigned frames=64) {
        constexpr int64_t unit=int64_t{1}<<24;
        const auto old=previous==-8388608?target:previous;previous=target;first=true;
        coefficient=-int64_t(old)*unit;
        const auto delta=int64_t(old)-target;
        nextCoefficient=coefficient+delta*unit/frames;step=filterFloor(delta,frames)*unit;
    }
    int32_t sample(int32_t phase) {
        const auto gain=filterWord(coefficient);
        const auto product=-2*int64_t(phase)*gain;
        if(first) {first=false;coefficient=nextCoefficient;return OscillatorRandom::wrap(int64_t(phaseRound(product))*128);}
        coefficient+=step;return phaseWord(phaseAccumulator(product*128));
    }
};
// P:$58FF0-$59017. Negative working FM amounts select an independent ramp.
struct GrainHalfPhase {
    unsigned cursor=0;int32_t firstPhase=0;
    void begin(){cursor=0;}
    int32_t sample(int32_t phase,int32_t increment,int32_t offset,int32_t amount) {
        if(!cursor)firstPhase=phase;
        const auto pairStep=filterWord(2*int64_t(increment)*(int64_t{1}<<24));
        const auto ramp=int64_t(firstPhase)+int64_t(cursor/2)*pairStep+(cursor%2?increment:0);
        const auto result=OscillatorRandom::wrap((amount<0?ramp:phase)+offset);
        ++cursor;return result;
    }
};
// P:$591EC-$59218, original129-point complementary grain window.
inline int32_t grainMix(const OscillatorTables& t,int32_t phase,int32_t first,int32_t second) {
    constexpr int64_t unit=int64_t{1}<<24;
    const auto coordinate=64*unit+128*int64_t(phase);
    const auto index=unsigned(filterFloor(coordinate,unit));
    const auto fraction=(uint32_t(coordinate)&0xffffffu)&~1u;
    const auto gain=filterWord(int64_t(t.grainWindow[index])*unit+
        int64_t(fraction)*(t.grainWindow[index+1]-t.grainWindow[index]));
    return filterWord(int64_t(second)*unit+2*int64_t(gain)*(int64_t(first)-second));
}
struct GrainVoice {
    GrainControls controls;
    std::array<GrainScale,2> scale;
    std::array<WavePWMDrift,2> drift;
    std::array<WavePWMShift,2> shift;
    std::array<WaveControls,2> lookup;
    GrainHalfPhase half;
    unsigned identity=100;bool active=false;
};
} // namespace virion::ti2
