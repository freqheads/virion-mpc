#pragma once
#include "ti2_waves.hpp"
#include <cmath>
namespace virion::ti2 {
struct OscillatorTables {
    int32_t rateOffset=0; // Captured Y:$43 at 48 kHz.
    std::array<int32_t,65> exponential{};
    std::array<int32_t,28> distribution{};
    std::array<int32_t,5> density{};
    std::array<int32_t,33> spread{};
    // Fourteen samples at each of 128 event-time fractions, interleaved.
    std::array<int32_t,1792> impulse{};
    bool valid() const {
        if(rateOffset< -8388608||rateOffset>8388607)return false;
        if(exponential.front()!=0x400000||exponential.back()!=0x7fffff)return false;
        for(unsigned i=1;i<65;++i)if(exponential[i]<exponential[i-1]||exponential[i]>0x7fffff)return false;
        for(auto v:distribution)if(v<0||v>0x7fffff)return false;
        if(density.front()!=0||spread.front()!=0)return false;
        for(unsigned i=1;i<5;++i)if(density[i]<density[i-1]||density[i]>0x7fffff)return false;
        for(unsigned i=1;i<33;++i)if(spread[i]<spread[i-1]||spread[i]>0x7fffff)return false;
        for(auto v:impulse)if(v< -8388608||v>8388607)return false;
        return density.back()==0x7fffff&&spread.back()==0x7fffff;
    }
};
inline bool loadOscillatorTables(std::istream& input,OscillatorTables& output,std::string* error=nullptr) {
    std::string label;unsigned version=0;OscillatorTables next;
    const auto fail=[&](){if(error)*error="Invalid TI2 oscillator tables";return false;};
    if(!(input>>label>>version)||label!="VirionOscillatorTables"||version!=1)return fail();
    const auto section=[&](const char* name,auto& values){
        if(!(input>>label)||label!=name)return false;
        for(auto& v:values){int64_t word=0;if(!(input>>word)||word< -8388608||word>8388607)return false;v=int32_t(word);}return true;
    };
    unsigned rate=0;
    if(!(input>>label>>rate>>next.rateOffset)||label!="rate"||rate!=48000)return fail();
    if(!section("exponential",next.exponential)||!section("distribution",next.distribution)||
       !section("density",next.density)||!section("spread",next.spread)||!section("impulse",next.impulse)||
       input>>label||input.bad()||!next.valid())return fail();
    output=next;if(error)error->clear();return true;
}
// P:$1263/$1283. Input is the firmware's signed working-pitch word, not
// a MIDI note number. rate is Y:$43; no MIDI/control calibration is implied.
inline int32_t oscillatorPitch(const OscillatorTables& t,int32_t pitch,int32_t rate,bool period=false) {
    constexpr int64_t unit=int64_t{1}<<24;
    int64_t value=(period?int64_t(-0x2aaaab):int64_t(0x2aaaab))*unit+
        2*int64_t(period?-0x555555:0x555555)*(int64_t(pitch)+rate);
    if(!period&&(value>=0x800000*unit||value< -0x800000*unit))value=0x7fffff*unit;
    value=filterFloor(value,524288);
    const auto exponent=filterFloor(value,unit);const auto fraction=uint32_t(value)&0xffffffu,index=fraction>>18;
    const auto blend=int64_t(fraction&0x3ffffu)*64;
    int64_t result=int64_t(t.exponential[index])*unit+blend*(t.exponential[index+1]-t.exponential[index]);
    const int64_t shift=(period?-2:15)-exponent;
    if(shift>=63)result=0;
    else if(shift<0)result=0x7fffff*unit;
    else result=filterFloor(result,int64_t{1}<<shift);
    const auto word=filterWord(result);return period?std::max(word,256):word;
}
struct HyperDistribution {
    std::array<int32_t,9> pitches{},gains{};
    int32_t dc=0;
};
inline HyperDistribution hyperDistribution(const OscillatorTables& t,int32_t density,int32_t spread,
                                          int32_t pitch,int32_t amplitude,int32_t increment) {
    constexpr int64_t unit=int64_t{1}<<24;
    density=std::clamp(density,0,0x7fffff);
    const unsigned count=unsigned(density>>20)+1;
    const int64_t fraction=int64_t(density&0xfffff)*16;
    const auto lookup=[&](unsigned first){return filterWord(int64_t(t.distribution[first])*unit+
        fraction*(t.distribution[first+1]-t.distribution[first]));};
    const auto width=filterWord(8*int64_t(spread)*32768);
    const auto spacing=filterWord(2*int64_t(width)*lookup(count));
    int64_t working=int64_t(pitch)*unit-2*int64_t(lookup(count+9))*width;
    const auto gain=filterWord(2*int64_t(lookup(count+18))*amplitude);
    HyperDistribution out;
    for(unsigned i=0;i<count;++i){out.pitches[i]=filterWord(working);out.gains[i]=gain;working+=int64_t(spacing)*unit;}
    out.pitches[count]=filterWord(working);
    out.gains[count]=filterWord(int64_t(gain)*fraction);
    for(unsigned i=count+1;i<9;++i)out.pitches[i]=filterWord(working);
    const auto full=filterWord(filterFloor(int64_t(count)*gain*unit,256));
    const auto sum=filterWord(int64_t(full)*unit+filterFloor(int64_t(gain)*fraction,256));
    out.dc=filterWord(128*int64_t(sum)*increment);
    return out;
}
// Recovered un-synchronized, fixed-period saw impulse branch. Event time and
// period are measured in 1/128 sample units. Caller supplies the original table.
inline void hyperSawImpulses(const OscillatorTables& t,std::array<int32_t,96>& buffer,
                             int32_t period,int32_t amplitude,int32_t& eventTime) {
    const auto gain=filterWord(2*int64_t(amplitude)*0x3fffff);
    period=std::max(period,256);
    while(eventTime<8192) {
        const auto time=std::max(eventTime,0);
        const unsigned sample=10+unsigned(time)/128,fraction=unsigned(time)&127;
        for(unsigned j=0;j<14;++j)buffer[sample+j]=filterWord(int64_t(buffer[sample+j])*(int64_t{1}<<24)+
            2*int64_t(gain)*t.impulse[127-fraction+128*j]);
        eventTime+=period;
    }
    eventTime-=8192;
}
struct HyperSawBlock {
    std::array<int32_t,96> buffer{};
    std::array<int32_t,24> pending{};
    int32_t previous=0;
    bool initialized=false;
    void prepare(int32_t dc) {
        if(!initialized){buffer.fill(0);std::fill(buffer.begin()+16,buffer.begin()+80,-dc);initialized=true;return;}
        const auto baseline=int32_t(filterFloor(pending[0],256))-dc;
        for(unsigned j=0;j<16;++j)buffer[j]=pending[j+1];
        for(unsigned j=0;j<7;++j){buffer[j+16]=filterWord(int64_t(pending[j+17]+baseline)*(int64_t{1}<<24));buffer[j+80]=0;}
        std::fill(buffer.begin()+23,buffer.begin()+80,baseline);
    }
    void integrate(int32_t increment,int32_t tailGain=32) {
        constexpr int64_t unit=int64_t{1}<<24;
        const auto retain=filterWord(int64_t(0x7fffff)*unit-filterFloor(int64_t(increment)*unit,4));
        int64_t history=int64_t(pending[0])*unit;
        for(unsigned j=0;j<64;++j){
            const auto next=waveRound(int64_t(buffer[j])*unit+2*int64_t(previous)*retain);
            history-=2*int64_t(previous)*tailGain;previous=next;buffer[j]=next;
        }
        pending[0]=filterWord(history);
        for(unsigned j=0;j<23;++j)pending[j+1]=buffer[j+64];
    }
};
// Portable voice adapter around the recovered fixed-period sample kernels.
// The pitch anchor is observed for the neutral MIDI-69 reference; upstream
// tuning/modulation, note-on phase and period-change behavior are unverified.
inline int32_t oscillatorWorkingPitch(double normalizedIncrement) {
    if(!std::isfinite(normalizedIncrement))normalizedIncrement=0;
    const double frequency=std::clamp(std::abs(normalizedIncrement)*48000.0,0.01,21600.0);
    return int32_t(std::clamp(std::llround(0x220f82+12*65536*std::log2(frequency/440.0)),
        -8388608LL,8388607LL));
}
template<std::size_t N> inline int32_t oscillatorCurve(const std::array<int32_t,N>& curve,unsigned raw) {
    const uint64_t coordinate=uint64_t(std::min(raw,127u)*66052u)*(N-1)*2;
    const auto index=unsigned(coordinate>>24);const auto fraction=int64_t(coordinate&0xffffff);
    return filterWord(int64_t(curve[index])*(int64_t{1}<<24)+fraction*(curve[index+1]-curve[index]));
}
struct HyperSawVoice {
    HyperSawBlock block;
    std::array<int32_t,9> events{},periods{};
    unsigned cursor=64;
    double process(const OscillatorTables& t,double increment,unsigned rawDensity,unsigned rawSpread) {
        if(cursor==64) {
            const auto pitch=oscillatorWorkingPitch(increment);
            const auto phaseIncrement=oscillatorPitch(t,pitch,t.rateOffset);
            const auto controls=hyperDistribution(t,oscillatorCurve(t.density,rawDensity),
                oscillatorCurve(t.spread,rawSpread),pitch,0x7fffff,phaseIncrement);
            block.prepare(controls.dc);
            for(unsigned i=0;i<9;++i) {
                const auto period=oscillatorPitch(t,controls.pitches[i],t.rateOffset,true);
                if(!periods[i])events[i]=int32_t(int64_t(period)*i/9);
                else if(period!=periods[i])events[i]=int32_t(int64_t(events[i])*period/periods[i]);
                periods[i]=period;
                hyperSawImpulses(t,block.buffer,period,controls.gains[i],events[i]);
            }
            block.integrate(phaseIncrement);cursor=0;
        }
        return block.buffer[cursor++]/8388608.0;
    }
};
} // namespace virion::ti2
