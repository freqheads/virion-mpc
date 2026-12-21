#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include <sstream>
#include "../mpc/Virion/src/Visuals.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
virion::Patch base(){virion::Patch p;p.oscillator1=virion::Waveform::classic;p.oscillatorMix=0;p.detuneCents=0;p.filter1Mode=p.filter2Mode=virion::FilterMode::bypass;p.amplitude={0,0,1,.001};p.gain=.2;return p;}
std::vector<float> render(virion::Patch p){auto e=std::make_unique<virion::Engine>();check(e->setPatch(p),"Classic patch accepted");e->prepare(48000);e->noteOn(69,127);std::vector<float> l(4096),r(4096);e->render(l.data(),r.data(),l.size());return l;}
}
int main(int argc,char** argv){
    virion::WavetableLibrary tables;virion::ClassicWaveLibrary classics;
    for(unsigned id=2;id<64;++id){std::vector<float> samples(256);for(size_t n=0;n<samples.size();++n)samples[n]=float(std::sin(2*virion::pi*n/256)+.2*std::sin(2*virion::pi*(id+1)*n/256));check(classics.tables[id].prepare({samples}),"Synthetic single-cycle spectral resource prepares");}
    // Audible endpoints and intermediate morphs, with filters/FX bypassed.
    auto p=base();const auto spectral=render(p);p.classicShapes[0]=64./127;const auto saw=render(p);p.classicShapes[0]=1;const auto pulse=render(p);
    auto direct=p;direct.oscillator1=virion::Waveform::saw;check(render(direct)==saw,"Classic center is pure saw");direct.oscillator1=virion::Waveform::pulse;check(render(direct)==pulse,"Classic maximum is pure pulse");
    direct.oscillator1=virion::Waveform::sine;check(render(direct)==spectral,"Spectral waveform 1 is pure sine");
    for(double shape:{32./127,95.5/127}){p.classicShapes[0]=shape;const auto blended=render(p);for(size_t n=0;n<blended.size();++n){const double expected=shape<64./127?.5*(spectral[n]+saw[n]):.5*(saw[n]+pulse[n]);check(std::abs(blended[n]-expected)<2e-7,"Actual audio morph is continuous and equals adjacent waveform blend");}}
    p.classicShapes[0]=1;p.ti2ClassicPulseWidth=true;p.pulseWidth=0;for(float value:render(p))check(value==0,"Infinitely thin Classic pulse is silent");
    p=base();p.classicWaveIds[0]=1;const auto triangle=render(p);
    p.classicWaveIds[0]=0;p.classicWaveBlends[0]=.5;const auto spectralBlend=render(p);
    for(size_t n=0;n<spectralBlend.size();++n)check(std::abs(spectralBlend[n]-.5*(spectral[n]+triangle[n]))<2e-7,"Actual audio crossfades continuously between adjacent spectral waves");
    p.classicWaveBlends[0]=0;
    // Every selected waveform and blend is represented by the display, including
    // shape changes between the old 7-bit steps and the silent pulse endpoint.
    for(unsigned id=0;id<64;++id)for(double shape:{0.,.12345,32./127,64./127,.87654,1.})for(double width:{.5,.125,0.})for(double blend:{0.,.25,.5,.75}) {
        p.classicWaveIds[0]=uint8_t(id);p.classicShapes[0]=shape;p.pulseWidth=width;p.classicWaveBlends[0]=blend;
        for(unsigned n=1;n<99;++n){double phase=n/100.;double source=id==0?virion::Oscillator::raw(virion::Waveform::sine,phase,width):id==1?virion::Oscillator::raw(virion::Waveform::triangle,phase+.75,width):classics.tables[id].sample(phase,1e-6,0);
            double a=virion::Oscillator::raw(virion::Waveform::saw,phase,width),b=virion::Oscillator::raw(virion::Waveform::pulse,phase,width);
            const unsigned next=std::min(id+1,63u);
            const double nextSource=next==1?virion::Oscillator::raw(virion::Waveform::triangle,phase+.75,width):classics.tables[next].sample(phase,1e-6,0);
            source+=blend*(nextSource-source);
            double raw=shape*127;double expected=raw<=64?(1-raw/64)*source+(raw/64)*a:(1-(raw-64)/63)*a+((raw-64)/63)*b;
            check(std::abs(virion_visual::wave(p,0,phase,tables,classics)-expected)<1e-10,"Visualization matches selected spectral wave, continuous blend and duty");
        }
    }
    if(argc==2) {
        std::ifstream input(argv[1]);auto recovered=std::make_unique<virion::ti2::OscillatorTables>();
        check(virion::ti2::loadOscillatorTables(input,*recovered)&&recovered->hasClassic,"Actual recovered 64-wave resource loads");
        for(unsigned id=0;id<64;++id)for(double shape:{0.,.12345,64./127,.87654,1.})for(double width:{.5,.125,0.})for(double blend:{0.,.25,.5,.75})for(unsigned n=0;n<257;++n) {
            const double phase=n/257.;p.classicWaveIds[0]=uint8_t(id);p.classicShapes[0]=shape;p.pulseWidth=width;p.classicWaveBlends[0]=blend;p.ti2ClassicSourceGain=false;
            const double first=virion::ti2::classicSpectralSample(*recovered,id,virion::ti2::oscillatorPhaseWord(phase))/8388608.0;
            const double next=virion::ti2::classicSpectralSample(*recovered,std::min(id+1,63u),virion::ti2::oscillatorPhaseWord(phase))/8388608.0;
            const double source=blend==0?first:first+blend*(next-first);
            const double sawValue=virion::Oscillator::raw(virion::Waveform::saw,phase,width),pulseValue=virion::Oscillator::raw(virion::Waveform::pulse,phase,width);
            check(virion_visual::wave(p,0,phase,tables,classics,recovered.get())==virion::classicShapeSample(shape,source,sawValue,pulseValue),"Display uses the actual recovered integer waveform table, with identical shape and width");
        }
        std::cout<<"PASS: all 64 actual recovered waveforms across shape/duty/phase visual sweeps\n";
    }
    auto stored=base();stored.classicWaveBlends[0]=.375;
    std::ostringstream saved;check(virion::savePreset(saved,stored),"Continuous spectral blend serializes");
    virion::Patch restored;std::istringstream savedInput(saved.str());check(virion::loadPreset(savedInput,restored)&&restored.classicWaveBlends[0]==.375,"Continuous spectral blend restores exactly");
    restored.classicWaveBlends[0]=.5;check(!virion::samePatch(stored,restored),"Fractional spectral changes update the DSP patch");
    // Consecutive native Classic notes sample the running clock, including idle
    // time. Explicit imported/fixed phase remains repeatable.
    for(bool imported:{false,true}){auto e=std::make_unique<virion::Engine>();p=base();p.ti2PitchControls=imported;check(e->setPatch(p),"Phase test patch accepted");e->prepare(48000);std::vector<float>a(2048),b(2048),r(2048);e->noteOn(69,127);e->render(a.data(),r.data(),a.size());e->noteOff(69);e->render(b.data(),r.data(),b.size());e->render(b.data(),r.data(),173);e->noteOn(69,127);e->render(b.data(),r.data(),b.size());check((a==b)==imported,"Native Classic phase runs between notes; imported phase policy is preserved");}
    std::cout<<"PASS: Classic spectral/saw/pulse audio, continuous blends, silent pulse, all 64 visual wave selections, and scoped free-running phase\n";
}
