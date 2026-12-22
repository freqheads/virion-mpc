#pragma once
#include "ti2_waves.hpp"
#include <cmath>
#include <limits>
namespace virion::ti2 {
inline constexpr int32_t unpreparedOscillatorPitch=std::numeric_limits<int32_t>::min();
struct OscillatorTables {
    struct ClassicWave {int32_t center=0,scale=0;};
    bool hasMix=false,hasOutputHighpass=false;
    std::array<int32_t,2> outputHighpassProfile{};
    std::array<int32_t,6> mixProfile{};
    bool hasGrain=false;
    std::array<int32_t,4> grainProfile{};
    std::array<int32_t,129> grainWindow{};
    bool hasPitchWarp=false;
    std::array<int32_t,13> pitchWarp{};
    bool hasRawPitch=false;
    std::array<int32_t,12> classicCoarseTune{};
    std::array<int32_t,16> phaseAllocation{};
    std::array<int32_t,12> noteScaleExtended{};
    std::array<int32_t,9> fineDetuneCurve{};
    int32_t advancedPitchOffset=0;
    bool hasClassicPitch=false;
    std::array<int32_t,36> classicPitchPowers{};
    std::array<int32_t,65> classicPitchShape{};
    std::array<int32_t,7> classicNoteScale{};
    std::array<int32_t,5> classicFMcurve{};
    // Captured 48-kHz control profile: rate tuning, key scale, drift scale,
    // and output compensation coefficient. Producer/lifetime scope is documented.
    std::array<int32_t,4> classicProfile{};
    bool hasClassic=false;
    std::array<ClassicWave,64> classic{};
    std::vector<int32_t> classicSamples;
    bool hasSubMix=false;
    std::array<int32_t,33> subMix{},pairedGain{};
    int32_t rateOffset=0; // Captured Y:$43 at 48 kHz.
    std::array<int32_t,65> exponential{};
    std::array<int32_t,28> distribution{};
    std::array<int32_t,5> density{};
    std::array<int32_t,33> spread{};
    // Fourteen samples at each of 128 event-time fractions, interleaved.
    std::array<int32_t,1792> impulse{};
    bool valid() const {
        if(hasOutputHighpass&&(outputHighpassProfile[0]<=0||outputHighpassProfile[0]>=0x400000||
            outputHighpassProfile[1]<=0||outputHighpassProfile[1]>outputHighpassProfile[0]))return false;
        if(hasMix) {
            for(auto value:mixProfile)if(value< -8388608||value>8388607)return false;
            if(mixProfile[0]<=0||mixProfile[1]<=0)return false;
        }
        if(hasGrain) {
            if(!hasPitchWarp||grainWindow.front()!=0||grainWindow.back()!=0||grainWindow[64]!=0x7fffff)return false;
            for(auto value:grainProfile)if(value< -8388608||value>8388607)return false;
            for(unsigned j=0;j<129;++j)if(grainWindow[j]<0||grainWindow[j]>0x7fffff)return false;
            for(unsigned j=1;j<=64;++j)if(grainWindow[j]<grainWindow[j-1]||grainWindow[128-j]!=grainWindow[j])return false;
        }
        if(hasPitchWarp) {
            if(pitchWarp.front()!=0||pitchWarp.back()!=0xc0000)return false;
            for(unsigned j=1;j<13;++j)if(pitchWarp[j]<pitchWarp[j-1]||pitchWarp[j]>0xc0000)return false;
        }
        if(hasRawPitch) {
            for(auto value:noteScaleExtended)if(value<=0||value>0x7fffff)return false;
            if(fineDetuneCurve.front()!=0)return false;
            for(unsigned i=1;i<9;++i)if(fineDetuneCurve[i]<fineDetuneCurve[i-1]||fineDetuneCurve[i]>0x7fffff)return false;
            for(auto value:phaseAllocation)if(value< -0x800000||value>0x7fffff)return false;
            if(!hasClassicPitch||classicCoarseTune.front()!=0||advancedPitchOffset< -0x800000||advancedPitchOffset>0x7fffff)return false;
            for(unsigned i=1;i<12;++i)if(classicCoarseTune[i]<classicCoarseTune[i-1]||classicCoarseTune[i]>=0xc0000)return false;
        }
        if(hasClassicPitch) {
            if(!hasClassic)return false;
            for(auto value:classicPitchPowers)if(value<=0||value>0x7fffff)return false;
            for(auto value:classicPitchShape)if(value<=0||value>0x7fffff)return false;
            for(auto value:classicNoteScale)if(value<=0||value>0x7fffff)return false;
            if(classicFMcurve.front()!=0||classicFMcurve.back()<=0)return false;
            for(unsigned i=1;i<5;++i)if(classicFMcurve[i]<classicFMcurve[i-1]||classicFMcurve[i]>0x7fffff)return false;
            if(classicProfile[0]<-0x800000||classicProfile[0]>0x7fffff)return false;
            for(unsigned i=1;i<4;++i)if(classicProfile[i]<0||classicProfile[i]>0x7fffff)return false;
        }
        if(hasClassic) {
            if(classicSamples.size()<2||classicSamples.size()>65536)return false;
            for(const auto& w:classic) {
                if(w.scale<1||w.scale>65536)return false;
                const int64_t low=filterFloor(int64_t(w.center)-w.scale,16);
                const int64_t high=filterFloor(int64_t(w.center)+w.scale,16)+1;
                if(low<0||high>=int64_t(classicSamples.size()))return false;
            }
            for(auto sample:classicSamples)if(sample< -8388608||sample>8388607)return false;
        }
        if(hasSubMix)for(const auto* curve:{&subMix,&pairedGain}) {
            if(curve->front()!=0||curve->back()!=0x7fffff)return false;
            for(unsigned j=1;j<33;++j)if((*curve)[j]<(*curve)[j-1]||(*curve)[j]>0x7fffff)return false;
        }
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
    if(!(input>>label>>version)||label!="VirionOscillatorTables"||(version<1||version>9))return fail();
    const auto section=[&](const char* name,auto& values){
        if(!(input>>label)||label!=name)return false;
        for(auto& v:values){int64_t word=0;if(!(input>>word)||word< -8388608||word>8388607)return false;v=int32_t(word);}return true;
    };
    unsigned rate=0;
    if(!(input>>label>>rate>>next.rateOffset)||label!="rate"||rate!=48000)return fail();
    if(!section("exponential",next.exponential)||!section("distribution",next.distribution)||
       !section("density",next.density)||!section("spread",next.spread)||!section("impulse",next.impulse))return fail();
    if(version>=2){next.hasSubMix=true;if(!section("subMix",next.subMix)||!section("pairedGain",next.pairedGain))return fail();}
    if(version>=3) {
        next.hasClassic=true;unsigned words=0;
        if(!(input>>label>>words)||label!="classic"||words<2||words>65536)return fail();
        for(auto& wave:next.classic)if(!(input>>wave.center>>wave.scale))return fail();
        next.classicSamples.resize(words);
        for(auto& sample:next.classicSamples){int64_t v=0;if(!(input>>v)||v< -8388608||v>8388607)return fail();sample=int32_t(v);}
    }
    if(version>=4){next.hasPitchWarp=true;if(!section("pitchWarp",next.pitchWarp))return fail();}
    if(version>=5){next.hasGrain=true;if(!section("grainProfile",next.grainProfile)||!section("grainWindow",next.grainWindow))return fail();}
    if(version>=6){next.hasMix=true;if(!section("mixProfile",next.mixProfile))return fail();}
    if(version>=7){next.hasOutputHighpass=true;if(!section("outputHighpass",next.outputHighpassProfile))return fail();}
    if(version>=8){next.hasClassicPitch=true;if(!section("classicPitchPowers",next.classicPitchPowers)||!section("classicPitchShape",next.classicPitchShape)||!section("classicNoteScale",next.classicNoteScale)||!section("classicFMcurve",next.classicFMcurve)||!section("classicProfile",next.classicProfile))return fail();}
    if(version>=9){
        next.hasRawPitch=true;int64_t offset=0;
        if(!section("classicCoarseTune",next.classicCoarseTune)||!section("phaseAllocation",next.phaseAllocation)||!section("noteScaleExtended",next.noteScaleExtended)||!section("fineDetuneCurve",next.fineDetuneCurve)||!(input>>label>>offset)||label!="advancedPitchOffset"||offset< -0x800000||offset>0x7fffff)return fail();
        next.advancedPitchOffset=int32_t(offset);
    }
    if(input>>label||input.bad()||!next.valid())return fail();
    output=next;if(error)error->clear();return true;
}
inline int32_t oscillatorPhaseWord(double phase) {
    phase-=std::floor(phase);const auto bits=uint32_t(phase*16777216.0);
    return bits&0x800000u?int32_t(bits)-0x1000000:int32_t(bits);
}
// P:$4BC-$4D6 spectral lookup, before the coupled oscillator mixer. Table
// center is in sixteenths of a sample; phase is a signed 24-bit accumulator.
inline int32_t classicSpectralSample(const OscillatorTables& t,unsigned id,int32_t phase) {
    const auto& wave=t.classic[std::min(id,63u)];constexpr int64_t unit=int64_t{1}<<24;
    const auto coordinate=filterFloor(int64_t(wave.center)*unit+2*int64_t(phase)*wave.scale,16);
    const auto index=unsigned(filterFloor(coordinate,unit));const auto fraction=(uint32_t(coordinate)&0xffffffu)>>1;
    return filterWord(int64_t(t.classicSamples[index])*unit+
        2*int64_t(fraction)*(t.classicSamples[index+1]-t.classicSamples[index]));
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
inline std::array<int32_t,2> hyperPairedAmplitude(const OscillatorTables& t,int32_t mix,int32_t level) {
    constexpr int64_t unit=int64_t{1}<<24;
    mix=std::clamp(mix,0,0x7fffff);
    const auto lookup=[&](int64_t coordinate) {
        const auto index=unsigned(coordinate>>24);if(index>=32)return t.pairedGain.back();
        const auto fraction=coordinate&0xffffff;
        return filterWord(int64_t(t.pairedGain[index])*unit+fraction*(t.pairedGain[index+1]-t.pairedGain[index]));
    };
    const auto coordinate=64*int64_t(mix);
    return {filterWord(2*int64_t(lookup(32*unit-coordinate))*level),filterWord(2*int64_t(lookup(coordinate))*level)};
}
// P:$17A0-$17BD: octave wrapping and original within-octave pitch curve.
inline int32_t oscillatorPitchControl(const OscillatorTables& t,int32_t pitch,int32_t control,
                                      int32_t bias=0,int32_t coefficient=0x300000) {
    constexpr int64_t unit=int64_t{1}<<24,octave=0xc0000;
    const auto coordinate=2*int64_t(coefficient)*control-int64_t(bias)*unit;
    const auto coarse=filterFloor(coordinate,octave*unit);
    const auto residual=filterFloor(coordinate-coarse*octave*unit,65536);
    const auto index=unsigned(residual>>24);const auto fraction=(uint32_t(residual)&0xffffffu)&~1u;
    return filterWord((int64_t(pitch)+coarse*octave+t.pitchWarp[index])*unit+
        int64_t(fraction)*(t.pitchWarp[index+1]-t.pitchWarp[index]));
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
// Twelve quotient-bit steps used by P:$1713/$174B. This preserves the
// non-restoring fractional divide's quantization, including signed numerators.
inline int32_t hyperEventFraction(int32_t numerator,int32_t denominator) {
    constexpr uint64_t mask=(uint64_t{1}<<56)-1,sign=uint64_t{1}<<55;
    uint64_t value=uint64_t(int64_t(numerator)*(int64_t{1}<<24))&mask;
    const auto divisor=uint64_t(int64_t(denominator)*(int64_t{1}<<24));bool carry=false;
    for(unsigned j=0;j<12;++j) {
        const bool opposite=((value&sign)!=0)!=(denominator<0);
        value=((value<<1)|unsigned(carry))&mask;
        value=(opposite?value+divisor:value-divisor)&mask;
        carry=(value&sign)==0;
    }
    const auto bits=uint32_t(value<<12)&0xffffffu;
    return bits&0x800000u?int32_t(bits)-0x1000000:int32_t(bits);
}
struct HyperEventState {
    int32_t signedOther=0,nextOther=0,time=0,syncTime=0,previousPeriod=0;
};
// P:$177C-$179E: oscillator-specific noise/phase initialization. This is
// the synth's audible phase sequence, with deterministic native initial seed.
struct OscillatorRandom {
    int32_t first=0x12345,second=0x23456;
    static int32_t wrap(int64_t value){const auto bits=uint32_t(value)&0xffffffu;return bits&0x800000u?int32_t(bits)-0x1000000:int32_t(bits);}
    int32_t advance(){const auto old=first;const int64_t sum=int64_t(first)+second;first=wrap(sum);second=wrap(sum+filterFloor(second,2));return old;}
};
inline void hyperInitialize(std::array<int32_t,96>& buffer,int32_t period,int32_t amplitude,
                            int32_t otherAmplitude,HyperEventState& state,OscillatorRandom& random) {
    constexpr int64_t unit=int64_t{1}<<24;const auto phase=random.advance();
    state.time=state.syncTime=filterWord(int64_t(period)*(0x800000-phase));state.previousPeriod=period;
    buffer[15]=filterWord(int64_t(buffer[15])*unit-2*filterFloor(phase,4)*amplitude-
        2*int64_t(otherAmplitude)*0x200000);
}
inline int32_t hyperDensityLimit(int32_t pitch,int32_t requested) {
    return int32_t(std::min(int64_t(std::clamp(requested,0,0x7fffff)),
        std::max(int64_t{0},int64_t{0xe00000}-2*int64_t(pitch))));
}
inline int32_t hyperDensitySlew(int32_t target,int32_t previous) {
    if(previous<0)return target;
    return previous<target?std::min(target,previous+32768):std::max(target,previous-32768);
}
// P:$1706-$177B, including unequal periods, the alternate impulse stream,
// and the firmware's conditional synchronization reset. No opcode emulation.
inline void hyperEvents(const OscillatorTables& t,std::array<int32_t,96>& buffer,
                        int32_t period,int32_t syncPeriod,int32_t amplitude,int32_t otherAmplitude,
                        HyperEventState& state) {
    constexpr int64_t unit=int64_t{1}<<24;
    period=std::max(period,256);syncPeriod=std::max(syncPeriod,256);
    if(period!=state.previousPeriod) {
        const auto oldTime=state.time;
        state.time=waveRound(2*int64_t(period)*hyperEventFraction(oldTime,state.previousPeriod));
        if(state.syncTime==oldTime)state.syncTime=state.time;
        state.previousPeriod=period;
    }
    const auto main=filterWord(2*int64_t(amplitude)*0x3fffff);
    auto other=waveRound(2*int64_t(otherAmplitude)*0x3fffff);
    if(state.signedOther<0)other=-other;
    auto next=std::abs(other);
    if(state.nextOther<0)next=-next;
    if(state.nextOther==0)next=-other;
    state.signedOther=other;state.nextOther=next;
    const bool synchronized=period!=syncPeriod;
    if(!synchronized&&state.time==state.syncTime)state.nextOther=0;
    int64_t time=state.time,syncTime=state.syncTime;int32_t impulse=main;
    for(;;) {
        if((synchronized?syncTime<=time:syncTime<time)&&syncTime<8192) {
            const auto fraction=hyperEventFraction(int32_t(time-syncTime),period);
            int64_t reset=int64_t(main)*unit-2*int64_t(main)*fraction;
            const auto flipped=-state.nextOther;
            if(flipped!=state.signedOther)reset+=int64_t(state.signedOther)*unit;
            state.signedOther=flipped;state.nextOther=flipped;impulse=filterWord(reset);
            time=syncTime;syncTime+=syncPeriod;
        }
        if(time>=8192) {state.time=int32_t(time-8192);state.syncTime=int32_t(syncTime-8192);return;}
        const auto gain=filterWord(int64_t(state.signedOther+impulse)*unit);
        state.signedOther=-state.signedOther;impulse=main;
        const int sample=10+int(filterFloor(time,128));const unsigned fraction=unsigned(time)&127;
        for(unsigned j=0;j<14;++j)if(sample+int(j)>=0&&sample+int(j)<96) {
            auto& v=buffer[unsigned(sample+int(j))];
            v=filterWord(int64_t(v)*unit+2*int64_t(gain)*t.impulse[127-fraction+128*j]);
        }
        if(syncTime==time)syncTime+=syncPeriod;
        time+=period;
    }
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
// The pitch anchor is observed for the neutral MIDI-69 reference. Upstream
// tuning/modulation, global phase seed/call order and sync routing are unverified.
inline int32_t oscillatorWorkingPitch(double normalizedIncrement) {
    if(!std::isfinite(normalizedIncrement))normalizedIncrement=0;
    const double frequency=std::clamp(std::abs(normalizedIncrement)*48000.0,0.01,21600.0);
    return int32_t(std::clamp(std::llround(0x220f82+12*65536*std::log2(frequency/440.0)),
        -8388608LL,8388607LL));
}
template<std::size_t N> inline int32_t oscillatorCurveWord(const std::array<int32_t,N>& curve,int32_t word) {
    const uint64_t coordinate=uint64_t(std::clamp(word,0,0x7fffff))*(N-1)*2;
    const auto index=unsigned(coordinate>>24);const auto fraction=int64_t(coordinate&0xffffff);
    return filterWord(int64_t(curve[index])*(int64_t{1}<<24)+fraction*(curve[index+1]-curve[index]));
}
template<std::size_t N> inline int32_t oscillatorCurve(const std::array<int32_t,N>& curve,unsigned raw) {
    return oscillatorCurveWord(curve,int32_t(std::min(raw,127u)*66052u));
}
struct HyperSawVoice {
    struct NodeCoefficients {
        int32_t period=0,resetPeriod=0,amplitude=0,otherAmplitude=0;
    };
    // The caller owns this setup storage. Tables stay immutable until it is
    // replaced; the cache never holds event history, phase or random state.
    struct Coefficients {
        std::array<NodeCoefficients,9> nodes{};
        const OscillatorTables* tables=nullptr;
        double increment=0;
        int32_t preparedPitch=0,pitch=0,syncPitch=0,density=0,dc=0,phaseIncrement=0;
        uint8_t sync=0,spread=0,subMix=0;
    };
    HyperSawBlock block;
    std::array<HyperEventState,9> events{};
    int32_t densityState=-8388608;
    unsigned cursor=64;
    double process(const OscillatorTables& t,double increment,unsigned rawDensity,unsigned rawSpread,
                   unsigned rawSub,unsigned rawSync,OscillatorRandom& random,int32_t preparedPitch=unpreparedOscillatorPitch,
                   Coefficients* cache=nullptr) {
        if(cursor==64) {
            if(cache)generateBlock(t,increment,rawDensity,rawSpread,rawSub,rawSync,random,preparedPitch,*cache);
            else {
                Coefficients scratch;
                generateBlock(t,increment,rawDensity,rawSpread,rawSub,rawSync,random,preparedPitch,scratch);
            }
        }
        return block.buffer[cursor++]/8388608.0;
    }
private:
    void generateBlock(const OscillatorTables& t,double increment,unsigned rawDensity,unsigned rawSpread,
                       unsigned rawSub,unsigned rawSync,OscillatorRandom& random,int32_t preparedPitch,
                       Coefficients& coefficients) {
        const bool sameTables=coefficients.tables==&t;
        const bool samePitchInput=sameTables&&coefficients.preparedPitch==preparedPitch&&
            (preparedPitch!=unpreparedOscillatorPitch||coefficients.increment==increment);
        const auto pitch=samePitchInput?coefficients.pitch:
            preparedPitch==unpreparedOscillatorPitch?oscillatorWorkingPitch(increment):preparedPitch;
        const auto sync=std::min(rawSync,127u);
        const auto spread=std::min(rawSpread,127u);
        const auto subMix=std::min(rawSub,127u);
        const bool samePitch=sameTables&&coefficients.pitch==pitch&&coefficients.sync==sync;
        const auto syncWord=sync==127?0x7fffff:int32_t(sync*65536u);
        const auto syncPitch=samePitch?coefficients.syncPitch:
            t.hasPitchWarp?oscillatorPitchControl(t,pitch,syncWord):pitch;
        const auto requested=hyperDensityLimit(syncPitch,int32_t(std::min(rawDensity,127u)*66052u));
        densityState=hyperDensitySlew(oscillatorCurveWord(t.density,requested),densityState);
        if(!samePitch||coefficients.density!=densityState||coefficients.spread!=spread||coefficients.subMix!=subMix) {
            prepareCoefficients(t,pitch,syncPitch,syncWord,densityState,spread,subMix,coefficients);
            coefficients.tables=&t;
            coefficients.pitch=pitch;
            coefficients.syncPitch=syncPitch;
            coefficients.density=densityState;
            coefficients.sync=static_cast<uint8_t>(sync);
            coefficients.spread=static_cast<uint8_t>(spread);
            coefficients.subMix=static_cast<uint8_t>(subMix);
        }
        coefficients.increment=increment;
        coefficients.preparedPitch=preparedPitch;
        block.prepare(coefficients.dc);
        for(unsigned i=0;i<events.size();++i) {
            // The graph skips zero-gain nodes without advancing their state.
            const auto& node=coefficients.nodes[i];
            if(!node.period)continue;
            if(!events[i].previousPeriod)hyperInitialize(block.buffer,node.period,node.amplitude,node.otherAmplitude,events[i],random);
            hyperEvents(t,block.buffer,node.period,node.resetPeriod,node.amplitude,node.otherAmplitude,events[i]);
        }
        block.integrate(coefficients.phaseIncrement);cursor=0;
    }
    static void prepareCoefficients(const OscillatorTables& t,int32_t pitch,int32_t syncPitch,int32_t syncWord,
                                    int32_t density,unsigned spread,unsigned subMix,Coefficients& coefficients) {
        const auto phaseIncrement=oscillatorPitch(t,syncPitch,t.rateOffset);
        const auto sub=t.hasSubMix?oscillatorCurveWord(t.subMix,int32_t(subMix*65536u)):0;
        const auto weighted=t.hasSubMix?hyperPairedAmplitude(t,sub,phaseIncrement)[0]:phaseIncrement;
        const auto controls=hyperDistribution(t,density,oscillatorCurve(t.spread,spread),pitch,0x7fffff,weighted);
        coefficients.phaseIncrement=phaseIncrement;
        coefficients.dc=controls.dc;
        for(unsigned i=0;i<coefficients.nodes.size();++i) {
            auto& node=coefficients.nodes[i];
            node.period=0;
            if(!controls.gains[i])continue;
            const auto resetPeriod=oscillatorPitch(t,controls.pitches[i],t.rateOffset,true);
            const auto localPitch=t.hasPitchWarp?oscillatorPitchControl(t,controls.pitches[i],syncWord):controls.pitches[i];
            const auto period=oscillatorPitch(t,localPitch,t.rateOffset,true);
            const auto gains=t.hasSubMix?hyperPairedAmplitude(t,sub,controls.gains[i]):
                std::array<int32_t,2>{controls.gains[i],0};
            node={period,resetPeriod,gains[0],gains[1]};
        }
    }
};
} // namespace virion::ti2
