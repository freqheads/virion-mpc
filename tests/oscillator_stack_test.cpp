#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <vector>

namespace {
void check(bool value, const char* message) { if (!value) { std::cerr << message << '\n'; std::exit(1); } }
struct Audio { std::vector<float> left, right; };
Audio render(virion::Patch patch, std::size_t count = 48000) {
    virion::Engine engine; engine.setPatch(patch); engine.prepare(48000); engine.noteOn(69,127);
    Audio audio{std::vector<float>(count), std::vector<float>(count)};
    engine.render(audio.left.data(),audio.right.data(),count);
    for (std::size_t i=0;i<count;++i)check(std::isfinite(audio.left[i])&&std::isfinite(audio.right[i]),"Finite oscillator stack");
    return audio;
}
double magnitude(const std::vector<float>& audio,double frequency) {
    double real=0,imaginary=0;
    for(std::size_t i=0;i<audio.size();++i) {
        const double phase=2*virion::pi*frequency*i/48000;
        real+=audio[i]*std::cos(phase);imaginary+=audio[i]*std::sin(phase);
    }
    return 2*std::hypot(real,imaginary)/audio.size();
}
virion::Patch base() {
    virion::Patch patch;patch.oscillator1=patch.oscillator2=patch.oscillator3=virion::Waveform::sine;
    patch.detuneCents=0;patch.oscillatorMix=0;patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;
    patch.amplitude={0,0,1,.01};patch.gain=.2;return patch;
}
}
int main() {
    auto patch=base();const auto single=render(patch);
    patch.unison=virion::UnisonCount::eight;patch.unisonDetuneCents=0;patch.unisonStereoSpread=0;patch.unisonPhaseSpread=0;
    const auto identical=render(patch);
    check(identical.left==single.left&&identical.right==single.right,"Coherent unison preserves normalized level");
    patch.unisonDetuneCents=20;patch.unisonStereoSpread=1;patch.unisonPhaseSpread=.75;
    const auto wide=render(patch);double difference=0;
    for(std::size_t i=0;i<wide.left.size();++i)difference+=std::abs(wide.left[i]-wide.right[i]);
    check(difference>100,"Unison provides stereo separation");
    patch=base();patch.oscillator12Level=0;patch.oscillator3Level=1;patch.oscillator3Semitones=12;
    auto audio=render(patch);
    check(magnitude(audio.left,880)>.19&&magnitude(audio.left,440)<1e-5,"Third oscillator independent pitch and isolation");
    auto sub=base();sub.oscillator12Level=0;sub.subLevel=1;
    sub.subWaveform=virion::SubWaveform::sine;const auto sineSub=render(sub);
    sub.subWaveform=virion::SubWaveform::square;const auto squareSub=render(sub);
    sub.subWaveform=virion::SubWaveform::triangle;const auto triangleSub=render(sub);
    check(magnitude(sineSub.left,220)>.19&&magnitude(sineSub.left,660)<1e-5,"legacy sine sub remains one octave below oscillator 1");
    check(magnitude(squareSub.left,660)>.08&&magnitude(triangleSub.left,660)>.015,"square and triangle sub retain odd harmonics");
    patch.oscillator3Level=0;patch.ringModLevel=1;patch.oscillator2Semitones=-12;
    audio=render(patch);
    check(magnitude(audio.left,220)>.09&&magnitude(audio.left,660)>.09,"Ring modulation difference and sum tones");
    check(magnitude(audio.left,440)<1e-5,"Isolated ring excludes dry oscillator");
    patch=base();const auto dry=render(patch);patch.fmMode=virion::FmMode::linear;
    check(render(patch).left==dry.left,"Zero FM is exact bypass");
    patch.oscillatorMix=1;patch.oscillator1Semitones=-12;patch.fmAmount=.5;
    audio=render(patch);
    check(magnitude(audio.left,220)>.07&&magnitude(audio.left,660)>.07,"Linear FM sidebands");
    patch=base();patch.oscillatorMix=1;patch.oscillator2Semitones=7;patch.oscillatorSync=true;
    audio=render(patch);
    check(magnitude(audio.left,440)>20*magnitude(audio.left,440*std::exp2(7.0/12)),"Hard sync locks carrier period to master");
    patch.fmMode=virion::FmMode::linear;patch.fmAmount=48;patch.unison=virion::UnisonCount::eight;
    render(patch,4096);patch.fmMode=virion::FmMode::exponential;render(patch,4096);
    patch=base();patch.oscillator1Semitones=-12;
    check(magnitude(render(patch).left,220)>.19,"Independent oscillator transpose");
    for (const auto lanes : {virion::UnisonCount::one, virion::UnisonCount::eight}) {
        auto pulse=base();pulse.oscillator2=virion::Waveform::pulse;pulse.oscillatorMix=1;
        pulse.unison=lanes;pulse.unisonDetuneCents=0;pulse.unisonStereoSpread=0;pulse.unisonPhaseSpread=0;
        pulse.pulseWidth=.25;pulse.pulseWidth2=.5;
        check(magnitude(render(pulse).left,880)<1e-4,"Oscillator 2 uses its own pulse width in every unison lane");
        pulse.pulseWidth=.5;pulse.pulseWidth2=.25;
        check(magnitude(render(pulse).left,880)>.1,"Independent oscillator 2 width retains even harmonics");
    }
    patch.unison=virion::UnisonCount::eight;patch.oscillator3Level=.4;patch.oscillator3DetuneCents=13;patch.ringModLevel=.2;
    std::ostringstream serialized;check(virion::savePreset(serialized,patch),"Advanced preset saves");
    virion::Patch loaded;std::istringstream input(serialized.str());check(virion::loadPreset(input,loaded),"Advanced preset loads");
    check(loaded.unison==patch.unison&&loaded.oscillator3Level==patch.oscillator3Level&&loaded.ringModLevel==patch.ringModLevel,"Advanced fields preserved");
    // Build a genuine version 1 document with the original schema.
    auto legacy=base();std::ostringstream v1;v1<<"VirionPatch 1\n";
    virion::detail::visitPatch(legacy,[&](const auto& name,auto& field){v1<<name<<' '<<static_cast<double>(field)<<'\n';},false);
    std::istringstream old(v1.str());check(virion::loadPreset(old,loaded),"Version 1 remains readable");
    check(loaded.unison==virion::UnisonCount::one&&loaded.oscillator3Level==0,"Legacy presets retain disabled extensions");
    virion::Engine engine;engine.setPatch(patch);engine.prepare(48000);
    for(int i=0;i<16;++i)engine.noteOn(48+i,100);
    check(engine.activeVoices()==16,"Full note polyphony retained with eight unison lanes");
    std::vector<float> left(1024),right(1024);engine.render(left.data(),right.data(),1024);
    engine.allNotesOff();engine.render(left.data(),right.data(),1024);
    check(engine.activeVoices()==0,"All unison lanes share note lifecycle");
    // Noise is independently mixed after the section gain, as in TI2 firmware.
    for(int source=0;source<6;++source) {
        auto bus=base();bus.oscillator12Level=0;
        if(source==0)bus.oscillator12Level=1;
        if(source==1){bus.oscillator12Level=1;bus.oscillatorMix=1;}
        if(source==2)bus.oscillator3Level=1;
        if(source==3)bus.subLevel=1;
        if(source==4)bus.noiseLevel=1;
        if(source==5)bus.ringModLevel=1;
        const auto reference=render(bus,4096);bus.oscillatorSectionGain=.5;const auto half=render(bus,4096);
        bus.oscillatorSectionGain=0;const auto mute=render(bus,4096);
        double energy=0,halfEnergy=0;
        for(size_t n=0;n<reference.left.size();++n){energy+=reference.left[n]*reference.left[n];halfEnergy+=half.left[n]*half.left[n];check(source==4?(mute.left[n]==reference.left[n] && mute.right[n]==reference.right[n]):(mute.left[n]==0 && mute.right[n]==0),"Section volume leaves independent noise audible and scales the other retained source paths");}
        check(energy>0 && std::abs(halfEnergy/energy-(source==4?1.:.25))<1e-5,"Section volume does not scale the independent noise contribution");
    }
    auto previous=base();std::ostringstream oldVersion2;virion::savePreset(oldVersion2,previous);
    auto oldText=oldVersion2.str();const auto start=oldText.find("oscillatorSectionGain ");oldText.erase(start,oldText.find('\n',start)-start+1);
    std::istringstream oldBus(oldText);check(virion::loadPreset(oldBus,loaded)&&loaded.oscillatorSectionGain==1,"Earlier version 2 presets keep neutral section volume");
    for(double phase:{0.0,.125,.5,.999999})for(double step:{-0.45,0.0,.000001,.01,.45})for(double width:{0.0,1.0}) {
        virion::Oscillator edge;edge.reset(phase);const auto sample=edge.process(virion::Waveform::pulse,step,width,true);
        check(std::isfinite(sample)&&std::abs(sample)<1e-12,"overlapping narrow-pulse corrections preserve silent zero/full duties");
    }
    std::cout<<"PASS: section mixer volume, oscillator 3, transpose, ring/FM sidebands, sync, stereo unison, full polyphony and legacy presets\n";
}
