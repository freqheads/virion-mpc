// Virion-specific polyphonic regression stimulus. DSP Lab compiles both
// revisions, compares the unmodified stdout bytes and owns disposable outputs.
#include <virion/engine.hpp>
#include <virion/preset_io.hpp>
#include "patch_files.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace {
template<class T> void emit(T value) {
    if(!std::isfinite(double(value)))std::abort();
    if(std::fwrite(&value,sizeof(value),1,stdout)!=1)std::abort();
}
void check(bool value,int line){if(!value){std::fprintf(stderr,"efficiency probe check failed at line %d\n",line);std::abort();}}
#define require(value) check(bool(value),__LINE__)
template<class T> auto optionalHybrid(T& engine,int)
    -> decltype(engine.setNegativeFilterVelocityHybrid(true),int{}) {
    require(engine.setNegativeFilterVelocityHybrid(true));return 1;
}
template<class T> int optionalHybrid(T&,long){return 0;}
void frames(virion::Engine& engine,unsigned count,unsigned block) {
    std::array<float,512> left{},right{};
    for(unsigned at=0;at<count;at+=block){const auto n=std::min(block,count-at);
        engine.render(left.data(),right.data(),n);
        for(unsigned i=0;i<n;++i){emit(left[i]);emit(right[i]);}}
    emit(engine.activeVoices());
}
void authored() {
    using namespace virion;
    for(double rate:{8000.,44100.,48000.,96000.,192000.})
      for(unsigned block:{1u,37u,511u})
       for(unsigned lanes:{1u,4u,8u}) {
        if((rate==8000||rate>=96000)&&lanes!=1)continue;
        for(unsigned scenario=0;scenario<4;++scenario){
            Engine e(rate);Patch p;p.unison=static_cast<UnisonCount>(lanes);p.gain=.015;
            p.amplitude={.001,.03,.7,.025};p.filterEnvelope={.007,.04,.3,.06};
            p.filter1EnvelopeOctaves=2;p.filter2EnvelopeOctaves=1;
            p.cutoffHz=1700;p.cutoff2Hz=2600;p.resonanceQ=1.7;p.resonance2Q=2.1;
            p.filter2Mode=FilterMode::lowpass24;
            if(scenario==1){p.filterRouting=FilterRouting::parallel;p.filterBalance=.35;p.modulation[0]={ModSource::lfo1,ModDestination::pitch,.25};}
            if(scenario==2){p.effects.expanded=true;p.effects.delayMix=.17;p.effects.delaySeconds=.013;p.effects.reverbMix=.15;p.effects.chorusMix=.2;}
            if(scenario==3){p.oscillator1=Waveform::pulse;p.oscillator2=Waveform::sine;p.fmMode=FmMode::linear;p.fmAmount=.15;p.oscillatorSync=true;}
            require(e.setPatch(p));e.prepare(rate);
            for(unsigned epoch=0;epoch<6;++epoch){
                if(epoch==0)for(int note=48;note<64;++note)e.noteOn(note,60+(note%67));
                if(epoch==1){p.cutoffHz=430;p.resonanceQ=3.7;p.oscillator1Semitones=7;p.pulseWidth=.2;require(e.setPatch(p));e.pitchBend(.5);}
                if(epoch==2){e.sustain(true);for(int note=48;note<64;note+=2)e.noteOff(note);}
                if(epoch==3){e.sustain(false);for(int note=64;note<76;++note)e.noteOn(note,99);}
                if(epoch==4){e.pitchBend(0);for(int note=48;note<76;++note)e.noteOff(note);}
                if(epoch==5){e.panic();e.noteOn(69,100);}
                frames(e,2048,block);
            }
        }
       }
}
void actual(int argc,char** argv) {
    using namespace virion;
    require(argc==9);ArpPatternLibrary arp;WavetableLibrary waves;ClassicWaveLibrary classic;
    ti2::EnvelopeTables envelopes;ti2::FilterTables filters;ti2::WaveLibrary original;ti2::OscillatorTables oscillators;
    std::ifstream a(argv[1]),w(argv[2],std::ios::binary),c(argv[3],std::ios::binary),ev(argv[4]),f(argv[5]),ow(argv[6],std::ios::binary),ot(argv[7]);
    require(loadArpPatterns(a,arp)&&loadWavetables(w,waves)&&loadClassicWaveforms(c,classic));
    require(ti2::loadEnvelopeTables(ev,envelopes)&&ti2::loadFilterTables(f,filters)&&ti2::loadWaveLibrary(ow,original)&&ti2::loadOscillatorTables(ot,oscillators));
    for(unsigned profile=0;profile<2;++profile){
    Engine e(48000);require(e.setArpPatterns(&arp)&&e.setWavetables(&waves)&&e.setClassicWaveforms(&classic));
    require(e.setTI2EnvelopeTables(envelopes)&&e.setTI2FilterTables(filters)&&e.setTI2Waves(original)&&e.setTI2OscillatorTables(oscillators));
    if(profile){
        require(e.setTI2ClassicKeyfollow(true)&&e.setTI2ClassicPitch(true));
        require(e.setTI2ClassicCyclePitch(true)&&e.setTI2ClassicCycleShapes(true));
        require(e.setTI2FineBase(true)&&e.setTI2HighFinePitch(true));
        emit(optionalHybrid(e,0));
    }
    std::ifstream inventory(argv[8]);std::string row;unsigned programs=0;
    require(bool(inventory));
    while(std::getline(inventory,row)){
        const auto split=row.find('\t');require(split!=std::string::npos);
        const auto id=row.substr(0,split),path=row.substr(split+1);++programs;
        Patch p;double tempo=120;std::string error;std::vector<std::string>warnings;
        if(!cli::patch(path,0,p,tempo,warnings,error)){
            std::fprintf(stderr,"preset %s: %s\n",id.c_str(),error.c_str());std::abort();
        }
        require(e.setPatch(p));e.setTempo(tempo);e.prepare(48000);
        for(int note:{48,55,60,67})e.noteOn(note,100);
        frames(e,4096,37);for(int note:{48,55,60,67})e.noteOff(note);
        frames(e,4096,511);
    }
    require(programs==256&&!inventory.bad());
    }
}
}
int main(int argc,char**argv){if(argc==1)authored();else actual(argc,argv);}
