// Exact-output oracle for pan preparation. Authored diagnostic notes only.
// DSP Lab compares this stream with the frozen pre-optimization engine.
#include <virion/engine.hpp>
#include <virion/preset_io.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>

namespace {
void checked(bool condition,int line) {
    if(!condition){std::fprintf(stderr,"probe failed at line %d\n",line);std::abort();}
}
#define require(condition) checked((condition),__LINE__)
void emit(float value) {
    require(std::isfinite(value));
    require(std::fwrite(&value,sizeof(value),1,stdout)==1);
}
virion::ti2::OscillatorTables authoredTables() {
    virion::ti2::OscillatorTables t;
    t.hasRawPitch=t.hasClassicPitch=t.hasClassic=true;
    t.noteScaleExtended.fill(0x400000);
    t.classicPitchPowers.fill(0x400000);t.classicPitchShape.fill(0x400000);
    t.classicNoteScale.fill(0x400000);t.classicFMcurve={0,1,2,3,4};
    t.classicSamples={-4194304,0,4194304,0};
    for(auto& wave:t.classic){wave.center=16;wave.scale=1;}
    for(unsigned i=0;i<65;++i)t.exponential[i]=int32_t(std::min(8388607.0,std::round(std::exp2(double(i)/64-1)*8388608.0)));
    for(unsigned i=0;i<5;++i)t.density[i]=int32_t(std::min(8388607u,i*2097152u));
    for(unsigned i=0;i<33;++i)t.spread[i]=int32_t(std::min(8388607u,i*262144u));
    require(t.valid());return t;
}
virion::Patch fixture(unsigned lanes,bool recovered,unsigned modulation) {
    using namespace virion;
    Patch p;
    p.unison=UnisonCount(lanes);
    p.unisonStereoSpread=.73;
    p.pan=-.21;
    p.ti2UnisonMix=recovered;p.ti2PitchControls=true;
    p.ti2PanRaw=51;p.ti2UnisonSpreadRaw=93;
    p.amplitude={.001,.01,.8,.012};
    p.filter1Mode=p.filter2Mode=FilterMode::bypass;
    if(modulation) {
        // Velocity forces cache misses between voices; LFO moves every tick.
        p.modulation[0]={modulation==1?ModSource::velocity:ModSource::lfo1,
            ModDestination::pan,.67};
    }
    return p;
}
}

int main(int argc,char** argv) {
    using namespace virion;
    if(argc==3 && std::string(argv[1])=="--presets") {
        for(unsigned lanes:{1u,8u})for(bool recovered:{false})for(unsigned modulation:{0u,1u,2u}) {
            const auto name=std::string(argv[2])+"/u"+std::to_string(lanes)+
                "-r"+std::to_string(recovered)+"-m"+std::to_string(modulation)+".virion";
            auto patch=fixture(lanes,recovered,modulation);
            // The legacy timing CLI sends velocity100 to every note. Key
            // modulation makes its per-note pan distinct without changing it.
            if(modulation==1)patch.modulation[0].source=ModSource::key;
            std::ofstream out(name);require(savePreset(out,patch));
        }
        return 0;
    }
    require(argc==1);
    for(double rate:{44100.,48000.,96000.})for(unsigned lanes:{1u,2u,4u,8u})
        for(bool recovered:{false,true})for(unsigned modulation:{0u,1u,2u})
            for(bool shared:{false,true}) {
                if(recovered && rate!=48000.)continue;
                auto engine=std::make_unique<Engine>(rate);
                if(rate==48000.)require(engine->setTI2OscillatorTables(authoredTables()));
                auto p=fixture(lanes,recovered,modulation);
                require(engine->setSharedUnisonFilter(shared));
                require(engine->setPatch(p));
                for(int note=48;note<64;++note)engine->noteOn(note,60+(note-48)*4);
                std::array<float,257> left{},right{};
                double energy=0;
                for(unsigned epoch=0;epoch<12;++epoch) {
                    // Each mode/count/raw field changes alone while notes sound.
                    if(epoch==1)p.pan=1.;
                    if(epoch==2)p.pan=-1.;
                    if(epoch==3)p.unisonStereoSpread=0.;
                    if(epoch==4)p.ti2PanRaw=127;
                    if(epoch==5)p.ti2UnisonSpreadRaw=0;
                    if(epoch==6 && rate==48000.)p.ti2UnisonMix=!recovered;
                    if(epoch==7){p.unison=UnisonCount::one;p.pan=-0.;}
                    if(epoch==8){p.unison=UnisonCount::eight;p.pan=0.;p.unisonStereoSpread=1.;}
                    require(engine->setPatch(p));
                    if(epoch==9){engine->sustain(true);for(int note=48;note<64;++note)engine->noteOff(note);}
                    if(epoch==10){engine->sustain(false);engine->noteOff(55);}
                    if(epoch==11){engine->panic();engine->prepare(rate);engine->noteOn(69,100);}
                    for(unsigned at=0;at<1024;) {
                        const auto n=std::min<unsigned>(epoch%2?37:257,1024-at);
                        engine->render(left.data(),right.data(),n);
                        for(unsigned i=0;i<n;++i){emit(left[i]);emit(right[i]);energy+=std::abs(left[i])+std::abs(right[i]);}
                        at+=n;
                    }
                }
                require(energy>1e-6);
            }
}
