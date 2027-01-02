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
std::vector<float> render(virion::Patch p,int note=69,size_t frames=4096){auto e=std::make_unique<virion::Engine>();check(e->setPatch(p),"Classic patch accepted");e->prepare(48000);e->noteOn(note,127);std::vector<float> l(frames),r(frames);e->render(l.data(),r.data(),l.size());return l;}
void checkDisplayRange() {
    constexpr int segments=96,levels=virion_visual::lineLevels;
    const auto encoded=[&](auto sample,bool fit=true) {
        std::array<float,segments> trace{};
        virion_visual::curve(trace.data(),segments,sample,true,levels,fit);return trace;
    };
    const auto extent=[](const auto& trace,int count=virion_visual::lineLevels) {
        int minimum=count,maximum=-1;
        for(const float value:trace) {
            check(std::isfinite(value) && value>=0 && value<=1,"display curve encodes finite atlas frame coordinates");
            const int frame=int(std::lround(double(value)*(count*count-1)));
            for(const int point:{frame/count,frame%count}){minimum=std::min(minimum,point);maximum=std::max(maximum,point);}
        }
        return std::pair<int,int>{minimum,maximum};
    };
    const auto fills=[&](const auto& trace){check(extent(trace)==std::pair<int,int>{0,63},"fitted oscillator trace reaches encoded frame endpoints 0 and 63");};
    for(const double width:{.125,.25,.75,.875})for(const double offset:{-.3,0.,.7}) {
        fills(encoded([&](int p,int n){return offset+virion::Oscillator::raw(virion::Waveform::pulse,double(p)/n,width);}));
    }
    fills(encoded([](int p,int n){return std::sin(2*virion::pi*p/n);}));
    fills(encoded([](int p,int n){return virion::Oscillator::raw(virion::Waveform::saw,double(p)/n,.5);}));
    fills(encoded([](int p,int n){
        const double phase=double(p)/n;
        return .4+.35*std::sin(2*virion::pi*phase)+.65*virion::Oscillator::raw(virion::Waveform::saw,phase,.5);
    }));
    for(const double constant:{0.,.7,-.9,1e-15}) {
        check(extent(encoded([&](int,int){return constant;}))==std::pair<int,int>{32,32},"silent or constant oscillator traces stay at the center");
    }
    check(extent(encoded([](int p,int n){return .2+1e-14*std::sin(2*virion::pi*p/n);}))==std::pair<int,int>{32,32},"a nearly constant tiny range is not magnified into a full-height waveform");
    check(extent(encoded([](int p,int n){return virion::Oscillator::raw(virion::Waveform::pulse,double(p)/n,0);}))==std::pair<int,int>{32,32},"infinitely thin silent pulse remains centered");
    std::array<float,virion_visual::tableFrontSegments> front{};
    virion_visual::curve(front.data(),int(front.size()),[](int p,int n){return .6+.2*std::sin(2*virion::pi*p/n);},true,levels,true);
    fills(front);
    // Default callers retain their physical coordinate ranges. In particular,
    // filters do not expand their dB interval and LFOs retain their old padding.
    std::array<float,segments> lfo{};virion::Lfo generator;
    virion_visual::curve(lfo.data(),segments,[&](int,int n){return generator.process(virion::LfoWave::square,1,n);},true);
    check(extent(lfo)==std::pair<int,int>{4,59},"default LFO curve retains symmetric scaling and padding");
    check(extent(encoded([](int p,int n){return virion::Oscillator::raw(virion::Waveform::pulse,double(p)/n,.75);},false))==std::pair<int,int>{4,41},"default asymmetric curve mapping remains unchanged");
    std::array<float,4> filter{};
    virion_visual::curve(filter.data(),int(filter.size()),[](int p,int n){return .2+.6*p/n;},false,128);
    check(extent(filter,128)==std::pair<int,int>{25,102},"default filter coordinates retain their original unipolar scale");
}
}
int main(int argc,char** argv){
    checkDisplayRange();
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
    for(unsigned osc=0;osc<2;++osc)for(double follow:{-1.,0.,1.,2.})for(int note:{57,60,69,81})for(int context=0;context<3;++context) {
        auto key=base();key.oscillator2=virion::Waveform::classic;key.oscillatorMix=osc;
        key.classicKeyFollowOverride[osc]=true;key.classicKeyFollow[osc]=follow;
        const double transpose=context==1?7:0;
        if(osc==0)key.oscillator1Semitones=transpose;else key.oscillator2Semitones=transpose;
        if(context==2){key.unison=virion::UnisonCount::eight;key.unisonDetuneCents=0;key.unisonStereoSpread=0;key.unisonPhaseSpread=0;}
        const auto audio=render(key,note,48000);
        const double hz=440*std::exp2((60+(note-60)*follow+transpose-69)/12);
        double re=0,im=0;for(size_t n=0;n<audio.size();++n){const double a=2*virion::pi*hz*n/48000;re+=audio[n]*std::cos(a);im+=audio[n]*std::sin(a);}
        check(2*std::hypot(re,im)/audio.size()>.19,"Independent Classic key follow maps notes at 0/100/200 percent");
        key.oscillatorMix=1-osc;const auto other=render(key,note);key.classicKeyFollow[osc]=-2;
        check(other==render(key,note),"Key follow does not retune the other oscillator");
    }
    {
        auto held=std::make_unique<virion::Engine>(),unchanged=std::make_unique<virion::Engine>();
        auto key=base();key.classicKeyFollowOverride[0]=true;
        for(auto* e:{held.get(),unchanged.get()}){check(e->setPatch(key),"Held keyfollow patch binds");e->prepare(48000);e->noteOn(69,127);}
        std::vector<float> a(48000),b(48000),r(48000);
        held->render(a.data(),r.data(),4096);unchanged->render(b.data(),r.data(),4096);
        key.classicKeyFollow[0]=0;check(held->setPatch(key)&&held->activeVoices()==1,"Held Key Follow edits retain the voice");
        held->render(a.data(),r.data(),2);unchanged->render(b.data(),r.data(),2);
        check(std::abs(a[0]-b[0])<1e-6&&std::abs(a[1]-b[1])<1e-3,"Key Follow edits preserve phase and begin with a smoothed increment");
        held->render(a.data(),r.data(),4096);held->render(a.data(),r.data(),a.size());
        const double hz=440*std::exp2((60.-69)/12);double re=0,im=0;
        for(size_t n=0;n<a.size();++n){const double phase=2*virion::pi*hz*n/48000;re+=a[n]*std::cos(phase);im+=a[n]*std::sin(phase);}
        check(2*std::hypot(re,im)/a.size()>.19,"Held note settles to zero-tracking C4 without retriggering");
    }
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
        auto endpoint=base();
        endpoint.classicShapes[0]=1;
        endpoint.ti2ClassicPulseWidth=endpoint.ti2ClassicSourceGain=true;
        for(const double width:{0.,.25,.5,1.}) {
            endpoint.pulseWidth=width;
            for(unsigned n=0;n<24;++n) {
                const double phase=n/24.;
                check(virion_visual::wave(endpoint,0,phase,tables,classics,recovered.get())==
                      virion::Oscillator::raw(virion::Waveform::pulse,phase,width),
                      "Maximum Classic Shape displays only the selected pulse, including zero duty");
            }
        }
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
    auto stored=base();stored.classicWaveBlends[0]=.375;stored.classicKeyFollow[0]=.5;stored.classicKeyFollowOverride[0]=true;
    std::ostringstream saved;check(virion::savePreset(saved,stored),"Continuous spectral blend serializes");
    virion::Patch restored;std::istringstream savedInput(saved.str());check(virion::loadPreset(savedInput,restored)&&restored.classicWaveBlends[0]==.375&&restored.classicKeyFollow[0]==.5&&restored.classicKeyFollowOverride[0],"Continuous spectral blend restores exactly");
    restored.classicWaveBlends[0]=.5;check(!virion::samePatch(stored,restored),"Fractional spectral changes update the DSP patch");
    // Consecutive native Classic notes sample the running clock, including idle
    // time. Explicit imported/fixed phase remains repeatable.
    for(bool imported:{false,true}){auto e=std::make_unique<virion::Engine>();p=base();p.ti2PitchControls=imported;check(e->setPatch(p),"Phase test patch accepted");e->prepare(48000);std::vector<float>a(2048),b(2048),r(2048);e->noteOn(69,127);e->render(a.data(),r.data(),a.size());e->noteOff(69);e->render(b.data(),r.data(),b.size());e->render(b.data(),r.data(),173);e->noteOn(69,127);e->render(b.data(),r.data(),b.size());check((a==b)==imported,"Native Classic phase runs between notes; imported phase policy is preserved");}
    std::cout<<"PASS: Classic spectral/saw/pulse audio, continuous blends, fitted display ranges, silent pulse, all 64 visual wave selections, and scoped free-running phase\n";
}
