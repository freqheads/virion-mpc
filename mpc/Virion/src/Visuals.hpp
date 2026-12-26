#pragma once
#include "../../../include/virion/classic_shape.hpp"
#include "FilterVisualResponse.hpp"
#include <complex>

namespace virion_visual {
constexpr int visualStart=307,wavePoints=96,filterPoints=288;
constexpr int primaryCount=7*96;
constexpr int tableLayers=5,tableRearSegments=32,tableFrontSegments=64;
constexpr int legacyCount=primaryCount+3*(tableLayers*tableRearSegments+tableFrontSegments);
constexpr int visualCount=legacyCount+2*(filterPoints-96);
constexpr double filterDbMin=-60,filterDbMax=42;
constexpr int lineLevels=64,lineFrames=lineLevels*lineLevels;
inline int quantize(double value,int levels=lineLevels){return std::clamp(int(std::lround(value*(levels-1))),0,levels-1);}
inline float segment(double start,double end,int levels=lineLevels){return float(quantize(start,levels)*levels+quantize(end,levels))/float(levels*levels-1);}
template<class Sample> inline void curve(float* output,int segments,Sample sample,bool bipolar,int levels=lineLevels,bool fitRange=false) {
    std::array<double,filterPoints+1> values{};double peak=1e-6,minimum=0,maximum=0;
    for(int point=0;point<=segments;++point) {
        const double value=sample(point,segments);values[size_t(point)]=value;peak=std::max(peak,std::abs(value));
        if(point==0)minimum=maximum=value;
        else {minimum=std::min(minimum,value);maximum=std::max(maximum,value);}
    }
    const double range=maximum-minimum;
    for(int point=0;point<segments;++point) {
        const auto value=[&](int p){
            if(fitRange)return range>1e-12?(values[size_t(p)]-minimum)/range:.5;
            return bipolar?.5+.44*values[size_t(p)]/peak:values[size_t(p)];
        };
        output[point]=segment(value(point),value(point+1),levels);
    }
}

// Magnitude response of the engine's trapezoidal state-variable filter. This is
// the static patch response, excluding envelopes, MIDI and audio-rate modulation.
inline double response(virion::FilterMode mode,double cutoff,double q,double frequency,double rate,bool cascade=false) {
    using namespace virion;
    if(mode==FilterMode::bypass)return 1;
    // The adapter has no analog filter tables loaded; never substitute an SVF
    // lowpass curve for a model that cannot currently produce audio.
    if(analogFilterMode(mode))return 0;
    const double g=std::tan(pi*std::clamp(cutoff,20.0,rate*.45)/rate);
    const std::complex<double> s(0,std::tan(pi*std::clamp(frequency,1.0,rate*.499)/rate)/g);
    const double k=1/std::clamp(q,.5,10.0);
    const auto denominator=s*s+k*s+1.0;
    std::complex<double> h;
    if(mode==FilterMode::highpass12 || mode==FilterMode::highpass24)h=s*s/denominator;
    else if(mode==FilterMode::bandpass)h=k*s/denominator;
    else if(mode==FilterMode::notch)h=(s*s+1.0)/denominator;
    else h=1.0/denominator;
    if(cascade || mode==FilterMode::lowpass24 || mode==FilterMode::highpass24)h*=h;
    return std::abs(h);
}
inline double wave(const virion::Patch& patch,int oscillator,double phase,
                   const virion::WavetableLibrary& tables,const virion::ClassicWaveLibrary& classics,
                   const virion::ti2::OscillatorTables* recovered=nullptr) {
    using namespace virion;
    const Waveform kind=oscillator==0?patch.oscillator1:oscillator==1?patch.oscillator2:patch.oscillator3;
    const double width=classicWidthSource(patch,unsigned(oscillator))==1?patch.pulseWidth2:patch.pulseWidth;
    constexpr double increment=1e-6; // one-cycle shape, without pitch-dependent band limiting
    if(kind==Waveform::wavetable) {
        const auto& table=tables.tables[patch.wavetableIds[size_t(oscillator)]];
        return table.ready()?table.sample(phase,increment,patch.wavetablePositions[size_t(oscillator)],patch.wavetableInterpolation[size_t(oscillator)]):0;
    }
    if(kind==Waveform::classic) {
        const auto id=patch.classicWaveIds[size_t(oscillator)];
        const auto read=[&](unsigned identity) {
            if(recovered&&recovered->hasClassic)return ti2::classicSpectralSample(*recovered,identity,ti2::oscillatorPhaseWord(phase))/8388608.0;
            if(identity==0)return Oscillator::raw(Waveform::sine,phase,width);
            if(identity==1)return Oscillator::raw(Waveform::triangle,phase+.75,width);
            const auto& table=classics.tables[identity];return table.ready()?table.sample(phase,increment,0):0.0;
        };
        const double a=read(id),blend=patch.classicWaveBlends[size_t(oscillator)];
        const double spectral=blend==0?a:a+blend*(read(std::min(unsigned(id)+1,63u))-a);
        const double shape=patch.classicShapes[size_t(oscillator)];
        const double saw=Oscillator::raw(Waveform::saw,phase,width);
        const double pulse=Oscillator::raw(Waveform::pulse,phase,width);
        if(recovered&&recovered->hasClassic&&patch.ti2ClassicSourceGain) {
            const auto raw=int32_t(std::clamp(std::llround(shape*127*65536),0LL,8388607LL));
            const auto weights=ti2::classicAudibleWeights(raw);
            return raw<0x400000?weights[0]*spectral-weights[1]*saw:weights[0]*pulse-weights[1]*saw;
        }
        return classicShapeSample(shape,spectral,saw,pulse);
    }
    return Oscillator::raw(kind,phase,width);
}
}
