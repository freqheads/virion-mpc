#pragma once
#include "Parameters.hpp"
#include "Visuals.hpp"
#include <array>
#include <algorithm>
#include <cmath>

// Scalar geometry bindings for the MPC's native PitchEnvelope renderer.
// Bank-zero IDs carry normalized y values for the scope and table surfaces.
namespace virion_native_graph {
constexpr int graphCount=7;
constexpr int levels=512;
constexpr int pointCount=3*97+2*289+2*97;
constexpr int scopePeriods=4;
constexpr int lfoScopePeriods=3;
constexpr size_t tableActiveStart=kNativeTableLayers*kNativeTablePoints;
// MAIN and OSC share the same 13 levels for the native Envelope highlight.
constexpr size_t tableActiveStride=2;
constexpr size_t tableReferenceSize=kNativeTableReferenceLayers*kNativeTableReferencePoints;
constexpr size_t tableFocusDepth=tableReferenceSize;
static_assert(tableFocusDepth<tableActiveStart);
constexpr unsigned nativeFilterMask=(1u<<3)|(1u<<4);
constexpr unsigned nativeAutomaticMask=(1u<<graphCount)-1;
// Use alternate bins on most of the log axis and preserve the original
// spacing near the upper edge, where high-Q responses can narrow sharply.
// The skin uses the same breakpoint and retains the original Y parameter IDs.
constexpr int nativeFilterDenseStart=264;
constexpr int nativeFilterSegments=nativeFilterDenseStart/2+virion_visual::filterPoints-nativeFilterDenseStart;
static_assert(nativeFilterDenseStart%6==0 && (virion_visual::filterPoints-nativeFilterDenseStart)%3==0);
inline constexpr auto nativeFilterPoints=[] {
    std::array<int,nativeFilterSegments+1> points{};
    size_t index=0;
    for(int point=0;point<nativeFilterDenseStart;point+=2)points[index++]=point;
    for(int point=nativeFilterDenseStart;point<=virion_visual::filterPoints;++point)points[index++]=point;
    return points;
}();
// Keep the preview banks small without thinning the narrow high-frequency peaks.
constexpr int nativeFilterPreviewFineStart=216;
constexpr int nativeFilterPreviewCoarseStride=12,nativeFilterPreviewFineStride=6;
constexpr int nativeFilterPreviewSegments=nativeFilterPreviewFineStart/nativeFilterPreviewCoarseStride+
    (virion_visual::filterPoints-nativeFilterPreviewFineStart)/nativeFilterPreviewFineStride;
static_assert(nativeFilterPreviewFineStart%(3*nativeFilterPreviewCoarseStride)==0 &&
              (virion_visual::filterPoints-nativeFilterPreviewFineStart)%(3*nativeFilterPreviewFineStride)==0);
inline constexpr auto nativeFilterPreviewPoints=[] {
    std::array<int,nativeFilterPreviewSegments+1> points{};
    size_t index=0;
    for(int point=0;point<nativeFilterPreviewFineStart;point+=nativeFilterPreviewCoarseStride)points[index++]=point;
    for(int point=nativeFilterPreviewFineStart;point<=virion_visual::filterPoints;point+=nativeFilterPreviewFineStride)
        points[index++]=point;
    return points;
}();
static_assert(kNativeFilterPreviewParameters[0].size()==2*nativeFilterPreviewPoints.size());
static_assert([] {
    size_t detail=0;
    int nextMainPoint=0;
    for(const int point:nativeFilterPreviewPoints) {
        while(detail<nativeFilterPoints.size() && nativeFilterPoints[detail]<point)++detail;
        if(detail==nativeFilterPoints.size() || nativeFilterPoints[detail]!=point)return false;
        if(point==nextMainPoint)nextMainPoint+=12;
    }
    return nextMainPoint==virion_visual::filterPoints+12;
}(),"Preview retains all Main frequencies and is a subset of Detail");
enum class Kind { source,overview,filter,lfo,unused };
struct Point {Kind kind=Kind::unused;int channel=0,point=0;};
struct Geometry {int step=0,height=0;};
constexpr int segments(int graph) {return graph>=3 && graph<5?virion_visual::filterPoints:virion_visual::wavePoints;}
constexpr int offset(int graph) {int result=0;for(int index=0;index<graph;++index)result+=segments(index)+1;return result;}
constexpr Point pointAt(size_t position) {
    for(int graph=0;graph<graphCount;++graph)if(position<size_t(offset(graph)+segments(graph)+1))
        return {graph<3?Kind::source:graph<5?Kind::filter:Kind::lfo,graph<3?graph:graph<5?graph-3:graph-5,int(position)-offset(graph)};
    return {};
}
constexpr int parameter(int graph,int point) {
    if(point==segments(graph))return kNativeCurveEndParameters[size_t(graph)];
    if(graph<3)return kVisualBank0[size_t(graph*96+point)];
    if(graph<5) {
        const int channel=graph-3;
        return kVisualBank0[size_t(point<96?288+channel*96+point:virion_visual::legacyCount+channel*192+point-96)];
    }
    return kVisualBank0[size_t(480+(graph-5)*96+point)];
}
inline constexpr auto kParameters=[] {
    std::array<int,pointCount> result{};
    for(int graph=0;graph<graphCount;++graph)for(int point=0;point<=segments(graph);++point)
        result[size_t(offset(graph)+point)]=parameter(graph,point);
    return result;
}();
constexpr const std::array<int,pointCount>& parameters(){return kParameters;}
using Inputs=std::array<double,12>;

inline virion::LfoWave lfoWave(const virion::Patch& patch,size_t channel) {
    return virion::tiLfoWaveform(patch.lfos[channel].waveform,patch.tiModulation.lfos[channel].extraWave);
}

// Filter graphs use Engine::StaticFilterDisplay::key() so their cache follows
// the same model selection as the coefficient response.
inline Inputs scopeInputs(const virion::Patch& patch,int graph) {
    if(graph<3) {
        const size_t osc=size_t(virion_visual::waveformSource(patch,graph));
        const auto wave=osc==0?patch.oscillator1:osc==1?patch.oscillator2:patch.oscillator3;
        Inputs key{double(wave)};
        if(graph==2)key[8]=double(patch.oscillator3Routing);
        if(graph==2 && patch.oscillator3Routing==virion::Oscillator3Routing::off)return key;
        if(wave==virion::Waveform::saw && patch.ti2HyperSaw[osc]) {
            key[1]=1;key[2]=patch.hyperDensity[osc];key[3]=patch.hyperSpread[osc];key[4]=patch.hyperSync[osc];
        } else if(wave==virion::Waveform::saw)key[5]=patch.ti2ClassicSourceGain;
        if(wave==virion::Waveform::pulse || wave==virion::Waveform::classic)key[1]=virion::classicWidthSource(patch,unsigned(osc))==1?patch.pulseWidth2:patch.pulseWidth;
        if(wave==virion::Waveform::classic) {
            key[2]=patch.classicWaveIds[osc];key[3]=patch.classicWaveBlends[osc];
            key[4]=patch.classicShapes[osc];key[5]=patch.ti2ClassicSourceGain;
        } else if(wave==virion::Waveform::wavetable) {
            key[2]=patch.wavetableIds[osc];key[3]=patch.wavetablePositions[osc];key[4]=patch.wavetableInterpolation[osc];
            key[5]=patch.wavetableSharpness[osc];key[6]=patch.ti2WavePWM[osc]?1+patch.ti2WavePWMWidth[osc]:0;
        }
        return key;
    }
    return {double(lfoWave(patch,size_t(graph-5)))};
}

// Use the same immutable source tables as the oscillator. The display is a
// static single-cycle view of the table, without voice grain windows or drift.
struct TableSource {
    const virion::ti2::WaveLibrary* decoded=nullptr;
    const virion::Wavetable* sampled=nullptr;
    unsigned id=0;
    size_t frames() const {
        return decoded?decoded->waves[id].frames:sampled?sampled->frameCount():0;
    }
    double sample(const virion::Patch& patch,size_t osc,double phase,double position,bool reference=false) const {
        constexpr double increment=1e-6;
        if(decoded) {
            const auto& table=decoded->waves[id];
            const auto control=virion::ti2::waveControls(table,17,
                int32_t(std::llround(position*8388604.0)),
                virion::ti2::waveIndexSharpness(*decoded,reference?0:patch.wavetableSharpness[osc]));
            const auto phaseWord=virion::ti2::oscillatorPhaseWord(phase);
            const auto first=virion::ti2::waveSample(table,phaseWord,control);
            if(reference || !patch.ti2WavePWM[osc])return first/8388608.0;
            const auto offset=virion::ti2::wavePWMWidth(int32_t(patch.ti2WavePWMWidth[osc])*66052,0);
            const auto shifted=virion::ti2::OscillatorRandom::wrap(int64_t(phaseWord)+offset);
            return virion::ti2::wavePWMMix(first,virion::ti2::waveSample(table,shifted,control))/8388608.0;
        }
        if(!sampled)return 0;
        const auto read=[&](double p){return sampled->sample(p,increment,position,reference || patch.wavetableInterpolation[osc]);};
        const double first=read(phase);
        if(reference || !patch.ti2WavePWM[osc])return first;
        const auto offset=virion::ti2::wavePWMWidth(int32_t(patch.ti2WavePWMWidth[osc])*66052,0);
        return std::clamp(first-read(phase+offset/16777216.0),-1.0,1.0)*0.7071067811865476;
    }
};

inline double tableProjection(double sample,double position) {
    // Keep the phase guides in mpc_native_table_surface.py on these centerlines.
    // The closer centerlines leave room for taller waves and a margin at either edge.
    const double center=.73-.46*position;
    const double amplitude=.20+.04*position;
    return center+amplitude*std::clamp(sample,-1.0,1.0);
}
// Keep the source control count aligned with mpc_source_grid.controls().
constexpr int sourceControlCount(int oscillator,int algorithm) {
    int count=algorithm==0?2+(oscillator<2):algorithm==1?3:
        2+(algorithm==3?2:0)+(algorithm>=4?1:0)+(algorithm==5 || algorithm==7?2:0);
    return count+1+(oscillator>0);
}
constexpr int sourceLayout(int oscillator,int algorithm) {
    const int layout=(sourceControlCount(oscillator,algorithm)+3)/4-1;
    return oscillator==1?std::max(1,layout):layout;
}
constexpr Geometry geometry(Point point,int algorithm) {
    switch(point.kind) {
        case Kind::source:return {sourceLayout(point.channel,algorithm)==0?11:sourceLayout(point.channel,algorithm)==1?9:8,416};
        case Kind::overview:return {4,316};
        case Kind::filter:return {2,192};
        case Kind::lfo:return {6,192};
        default:return {};
    }
}
template<class Sample> inline void curve(float* output,int count,Sample sample,bool bipolar,bool fitRange=false) {
    std::array<float,virion_visual::filterPoints> packed{};
    virion_visual::curve(packed.data(),count,sample,bipolar,levels,fitRange);
    constexpr int last=levels*levels-1;
    int code=0;
    for(int point=0;point<count;++point) {
        code=int(std::lround(double(packed[size_t(point)])*last));
        output[point]=float(code/levels)/float(levels-1);
    }
    output[count]=float(code%levels)/float(levels-1);
}

inline void lfoScope(float* output,virion::LfoWave wave,
                     const virion::ti2::OscillatorTables* tables) {
    virion::Lfo generator;
    const bool spectral=unsigned(wave)>unsigned(virion::LfoWave::sampleGlide);
    curve(output,virion_visual::wavePoints,[&](int,int count) {
        if(!spectral || !tables || !tables->hasClassic)
            return generator.process(spectral?virion::LfoWave::sine:wave,lfoScopePeriods,count);
        const auto phase=virion::ti2::oscillatorPhaseWord(generator.phase());
        generator.advance(lfoScopePeriods,count);
        return virion::ti2::classicSpectralSample(*tables,unsigned(wave)-4,phase)/8388608.0;
    },true);
}

inline void hyperSawScope(float* output,const virion::ti2::OscillatorTables& tables,
                          unsigned density,unsigned spread,unsigned sync) {
    constexpr double increment=261.625565/48000.0;
    virion::ti2::HyperSawVoice voice;
    virion::ti2::HyperSawVoice::Coefficients coefficients;
    virion::ti2::OscillatorRandom random;
    const auto next=[&] {
        return voice.process(tables,increment,density,spread,0,sync,random,
                             virion::ti2::unpreparedOscillatorPitch,&coefficients);
    };
    // Take a repeatable reference once the generator has filled its blocks.
    for(int frame=0;frame<128;++frame)next();
    int frame=0;
    double sample=next();
    curve(output,virion_visual::wavePoints,[&](int point,int count) {
        const int target=int(std::lround(double(point)*scopePeriods/(increment*count)));
        while(frame<target){sample=next();++frame;}
        return sample;
    },true,true);
}
}
