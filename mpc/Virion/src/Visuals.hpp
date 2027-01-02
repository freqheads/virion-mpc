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
constexpr double filterDbMin=-40,filterDbMax=44;
constexpr double filterAxisLowHz=5.,filterAxisKnee=.7,filterAxisKneeLog=.84;
inline double filterAxisLogPosition(double position) {
    // Give upper cutoffs some room before Nyquist. Join the logarithmic
    // regions with the same slope so a moving cutoff crosses no visual seam.
    const double x=std::clamp(position,0.,1.);
    if(x<=filterAxisKnee)return x*filterAxisKneeLog/filterAxisKnee;
    constexpr double width=1.-filterAxisKnee;
    constexpr double remaining=1.-filterAxisKneeLog;
    constexpr double start=width*filterAxisKneeLog/filterAxisKnee;
    constexpr double finish=.012;
    const double t=(x-filterAxisKnee)/width;
    return filterAxisKneeLog+t*(start+t*((3*remaining-2*start-finish)+t*(start+finish-2*remaining)));
}
inline double filterResponseFrequencyAt(double position,double rate) {
    return filterAxisLowHz*std::pow(.499*rate/filterAxisLowHz,filterAxisLogPosition(position));
}
inline double filterResponseFrequency(int point,int segments,double rate) {
    return filterResponseFrequencyAt(double(point)/segments,rate);
}
inline double filterResponseLevel(double magnitude) {
    const double db=20*std::log10(std::max(1e-6,magnitude));
    return std::clamp((db-filterDbMin)/(filterDbMax-filterDbMin),0.,1.);
}

// One extra extremum search keeps sharp peaks and notches visible during a
// drag. Only the nearest displayed vertex carries the refined value.
template<size_t N,class Level>
void refineFilterMotion(std::array<double,N>& samples,const std::array<int,N>& bins,bool notch,Level level) {
    const double direction=notch?-1.:1.;
    size_t best=0;
    double prominence=0;
    for(size_t i=1;i+1<N;++i) {
        const double contrast=std::min(direction*(samples[i]-samples[i-1]),
                                       direction*(samples[i]-samples[i+1]));
        if(contrast>prominence){best=i;prominence=contrast;}
    }
    if(!best)return;
    double left=bins[best-1],right=bins[best+1];
    constexpr double fraction=.381966011250105;
    double a=left+(right-left)*fraction,b=right-(right-left)*fraction;
    double fa=direction*level(a),fb=direction*level(b);
    for(int step=0;step<8;++step) {
        if(fa<fb) {
            left=a;a=b;fa=fb;b=right-(right-left)*fraction;fb=direction*level(b);
        } else {
            right=b;b=a;fb=fa;a=left+(right-left)*fraction;fa=direction*level(a);
        }
    }
    const double where=fa>fb?a:b;
    auto closest=best;
    for(const size_t neighbour:{best-1,best+1})
        if(std::abs(bins[neighbour]-where)<std::abs(bins[closest]-where))closest=neighbour;
    const double refined=std::max(fa,fb);
    if(refined>direction*samples[closest])samples[closest]=direction*refined;
}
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
inline int waveformSource(const virion::Patch& patch,int oscillator) {
    return oscillator==2 && patch.oscillator3Routing==virion::Oscillator3Routing::slave ? 1 : oscillator;
}
inline double classicSpectrum(unsigned identity,double phase,const virion::ClassicWaveLibrary& classics,
                              const virion::ti2::OscillatorTables* recovered) {
    using namespace virion;
    if(recovered && recovered->hasClassic)
        return ti2::classicSpectralSample(*recovered,identity,ti2::oscillatorPhaseWord(phase))/8388608.0;
    if(identity==0)return Oscillator::raw(Waveform::sine,phase,.5);
    if(identity==1)return Oscillator::raw(Waveform::triangle,phase+.75,.5);
    const auto& table=classics.tables[identity];
    return table.ready()?table.sample(phase,1e-6,0):0.;
}
inline double classicSawEndpoint(const virion::Patch& patch,unsigned osc,double saw,bool recoveredClassic) {
    // The TI2 source mixer inverts the discrete saw just as it does the saw in a Classic morph.
    if(recoveredClassic && patch.ti2ClassicSourceGain && !patch.ti2HyperSaw[osc])
        return -saw*virion::ti2::classicAudibleWeights(0x400000)[1];
    return saw;
}
inline double classicScopeSample(double shape,double spectral,double saw,double pulse,bool useOriginalGain) {
    // Shape at maximum selects the pulse endpoint. With zero duty the pulse
    // vanishes, so fitting the residual saw from the playback gain law would
    // draw a full-height saw instead of a centered line.
    if(shape>=1.)return pulse;
    if(!useOriginalGain)return virion::classicShapeSample(shape,spectral,saw,pulse);
    const auto raw=int32_t(std::clamp(std::llround(shape*127*65536),0LL,8388607LL));
    const auto weights=virion::ti2::classicAudibleWeights(raw);
    return (raw<0x400000?weights[0]*spectral:weights[0]*pulse)-weights[1]*saw;
}
inline double wave(const virion::Patch& patch,int oscillator,double phase,
                   const virion::WavetableLibrary& tables,const virion::ClassicWaveLibrary& classics,
                   const virion::ti2::OscillatorTables* recovered=nullptr) {
    using namespace virion;
    if(oscillator==2 && patch.oscillator3Routing==Oscillator3Routing::off)return 0.;
    oscillator=waveformSource(patch,oscillator);
    const Waveform kind=oscillator==0?patch.oscillator1:oscillator==1?patch.oscillator2:patch.oscillator3;
    const double width=classicWidthSource(patch,unsigned(oscillator))==1?patch.pulseWidth2:patch.pulseWidth;
    constexpr double increment=1e-6; // one-cycle shape, without pitch-dependent band limiting
    const bool recoveredClassic=recovered && recovered->hasClassic;
    if(kind==Waveform::wavetable) {
        const auto& table=tables.tables[patch.wavetableIds[size_t(oscillator)]];
        return table.ready()?table.sample(phase,increment,patch.wavetablePositions[size_t(oscillator)],patch.wavetableInterpolation[size_t(oscillator)]):0;
    }
    if(kind==Waveform::classic) {
        const auto id=patch.classicWaveIds[size_t(oscillator)];
        const auto read=[&](unsigned identity){return classicSpectrum(identity,phase,classics,recovered);};
        const double a=read(id),blend=patch.classicWaveBlends[size_t(oscillator)];
        const double spectral=blend==0?a:a+blend*(read(std::min(unsigned(id)+1,63u))-a);
        const double shape=patch.classicShapes[size_t(oscillator)];
        const double saw=Oscillator::raw(Waveform::saw,phase,width);
        const double pulse=Oscillator::raw(Waveform::pulse,phase,width);
        return classicScopeSample(shape,spectral,saw,pulse,recoveredClassic && patch.ti2ClassicSourceGain);
    }
    if(kind==Waveform::saw)
        return classicSawEndpoint(patch,unsigned(oscillator),Oscillator::raw(kind,phase,width),recoveredClassic);
    return Oscillator::raw(kind,phase,width);
}
}
