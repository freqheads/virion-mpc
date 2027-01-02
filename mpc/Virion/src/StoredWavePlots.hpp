#pragma once
#include "NativeGraph.hpp"
#include <cstdint>
#include <istream>
#include <vector>

namespace virion_native_graph {

// A display-only resource. Fixed-width rows share a single flat pool of
// little-endian words. Ordinary frames need only the 24 phase samples used
// by the scope and table plots. Single-frame PWM needs intermediate phases.
class StoredWavePlots {
public:
    static constexpr const char* filename="virion-wave-plots.bin";
    static constexpr char magic[]="VIRION_WAVE_PLOTS_1";
    static constexpr unsigned phases=24, pwmPhases=1536;
    static constexpr unsigned hyperStep=8, hyperSize=17;
    static constexpr size_t hyperWords=hyperSize*hyperSize*hyperSize*(virion_visual::wavePoints+1);
    static constexpr unsigned tableCount=virion::WavetableLibrary::tableCount;
    static constexpr unsigned classicCount=virion::ClassicWaveLibrary::tableCount;
    static constexpr size_t classicWords=(classicCount+2)*phases;

    bool load(std::istream& input) {
        char header[sizeof(magic)]{};
        if(!input.read(header,sizeof(header)) || !std::equal(std::begin(header),std::end(header),std::begin(magic)))
            return false;
        if(!readWords(input,metadata_.data(),metadata_.size()) || metadata_[0]>1 || metadata_[1]>1)return false;
        size_t offset=classicWords+(metadata_[1]?hyperWords:0);
        for(unsigned id=0;id<tableCount;++id) {
            const auto encoded=metadata_[2+id];
            const unsigned count=encoded&511;
            if(count>256 || encoded>=1024 || (encoded!=0 && count==0))return false;
            tableOffsets_[id]=offset;
            offset+=count==1?pwmPhases:count*phases;
        }
        std::vector<uint16_t> words(offset);
        if(!readWords(input,words.data(),words.size()) || input.peek()!=std::char_traits<char>::eof() || input.bad())return false;
        if(metadata_[1] && std::any_of(words.begin()+classicWords,words.begin()+classicWords+hyperWords,
            [](uint16_t sample){return sample>=levels;}))return false;
        words_=std::move(words);
        return true;
    }
    bool hasClassic(const virion::ti2::OscillatorTables* tables) const {
        return !words_.empty() && bool(metadata_[0])==bool(tables && tables->hasClassic);
    }
    bool hasHyperSaw() const {return !words_.empty() && metadata_[1]!=0;}
    bool hasTable(TableSource source) const {
        return !words_.empty() && source.id<tableCount &&
            metadata_[2+source.id]==(source.frames() | (source.decoded?512u:0u)) && source.frames()!=0;
    }
    static uint16_t encode(double value) {
        return uint16_t(std::clamp(std::lround(value*8192),-32768L,32767L));
    }
    static double decode(uint16_t value) {
        return (value<32768?int(value):int(value)-65536)/8192.;
    }
    double classic(unsigned identity,unsigned point) const {return decode(words_[identity*phases+point%phases]);}
    double sine(unsigned point) const {return classic(classicCount,point);}
    double triangle(unsigned point) const {return classic(classicCount+1,point);}

    static size_t hyperOffset(unsigned density,unsigned spread,unsigned sync) {
        return ((size_t(density)*hyperSize+spread)*hyperSize+sync)*(virion_visual::wavePoints+1);
    }
    static unsigned hyperRow(unsigned raw) {return (std::min(raw,127u)+hyperStep/2)/hyperStep;}
    void hyperScope(float* output,unsigned density,unsigned spread,unsigned sync) const {
        const auto* row=words_.data()+classicWords+hyperOffset(hyperRow(density),hyperRow(spread),hyperRow(sync));
        for(int i=0;i<=virion_visual::wavePoints;++i)output[i]=float(row[i])/float(levels-1);
    }

    struct TableTrace {
        const uint16_t* first=nullptr;
        const uint16_t* second=nullptr;
        double mix=0, pwmShift=0;
        unsigned phaseCount=0;
        bool pwm=false;

        double sample(double phase) const {
            const auto lookup=[&](const uint16_t* row,double relative) {
                // The skin's usual 1/24 and 1/12 points land on exact stored samples.
                const double coordinate=(relative-std::floor(relative))*phaseCount;
                const auto index=unsigned(coordinate);
                const auto point=index%phaseCount;
                const double a=decode(row[point]);
                if(coordinate==index)return a;
                return a+(coordinate-index)*(decode(row[(point+1)%phaseCount])-a);
            };
            const auto frame=[&](double relative) {
                const double a=lookup(first,relative);
                return mix==0?a:a+mix*(lookup(second,relative)-a);
            };
            const double a=frame(phase);
            if(!pwm)return a;
            const double difference=a-frame(phase+pwmShift);
            return std::clamp(difference,-1.,1.)*.7071067811865476;
        }
    };
    TableTrace table(TableSource source,const virion::Patch& patch,size_t osc,double position,bool reference) const {
        const auto count=source.frames();
        const unsigned phaseCount=count==1?pwmPhases:phases;
        size_t first=0;
        double mix=0;
        if(source.decoded) {
            const auto& original=source.decoded->waves[source.id];
            const auto controls=virion::ti2::waveControls(original,17,int32_t(std::llround(position*8388604.0)),
                virion::ti2::waveIndexSharpness(*source.decoded,reference?0:patch.wavetableSharpness[osc]));
            if(count>1) {
                // The fixed display increment selects the same band in every frame.
                const auto origin=virion::ti2::waveControls(original,17,0,0).center;
                first=(controls.center-origin)/original.stride;
                mix=controls.blend/8388608.;
            }
        } else {
            const double index=position*double(count-1);
            first=size_t(index);
            if(reference || patch.wavetableInterpolation[osc])mix=index-first;
        }
        const auto* start=words_.data()+tableOffsets_[source.id];
        const bool pwm=!reference && patch.ti2WavePWM[osc];
        const auto shift=pwm?virion::ti2::wavePWMWidth(int32_t(patch.ti2WavePWMWidth[osc])*66052,0):0;
        return {start+first*phaseCount,start+std::min(first+1,count-1)*phaseCount,
            mix,shift/16777216.,phaseCount,pwm};
    }
private:
    static bool readWords(std::istream& stream,uint16_t* words,size_t count) {
        if(!stream.read(reinterpret_cast<char*>(words),std::streamsize(count*sizeof(*words))))return false;
        const uint16_t one=1;
        if(*reinterpret_cast<const unsigned char*>(&one)==0)
            for(size_t i=0;i<count;++i)words[i]=uint16_t((words[i]>>8)|(words[i]<<8));
        return true;
    }
    std::array<uint16_t,2+tableCount> metadata_{};
    std::array<size_t,tableCount> tableOffsets_{};
    std::vector<uint16_t> words_;
};

inline double storedClassicWave(const StoredWavePlots& samples,const virion::Patch& patch,unsigned osc,
                                unsigned point,bool audibleWeights) {
    using namespace virion;
    const auto kind=osc==0?patch.oscillator1:osc==1?patch.oscillator2:patch.oscillator3;
    const double phase=double(point%StoredWavePlots::phases)/StoredWavePlots::phases;
    const double width=classicWidthSource(patch,osc)==1?patch.pulseWidth2:patch.pulseWidth;
    const double saw=2*phase-1;
    const double pulse=(phase<width?1.:-1.)-(2*width-1);
    switch(kind) {
        case Waveform::sine:return samples.sine(point);
        case Waveform::triangle:return samples.triangle(point);
        case Waveform::saw:return virion_visual::classicSawEndpoint(patch,osc,saw,audibleWeights);
        case Waveform::pulse:return pulse;
        case Waveform::classic:break;
        default:return 0;
    }
    const unsigned id=patch.classicWaveIds[osc];
    const double a=samples.classic(id,point);
    const double blend=patch.classicWaveBlends[osc];
    const double spectral=a+blend*(samples.classic(std::min(id+1,63u),point)-a);
    const double shape=patch.classicShapes[osc];
    if(audibleWeights && patch.ti2ClassicSourceGain) {
        const auto raw=int32_t(std::clamp(std::llround(shape*127*65536),0LL,8388607LL));
        const auto weights=ti2::classicAudibleWeights(raw);
        return (raw<0x400000?weights[0]*spectral:weights[0]*pulse)-weights[1]*saw;
    }
    return classicShapeSample(shape,spectral,saw,pulse);
}
} // namespace virion_native_graph
