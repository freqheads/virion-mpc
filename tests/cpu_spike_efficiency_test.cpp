#include "virion/engine.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using virion::Engine;
bool equalAudio(Engine& first,Engine& second,unsigned frames) {
    std::array<float,128> al{},ar{},bl{},br{};
    bool same=true;
    while(frames) {
        const auto n=std::min(frames,37u);
        first.render(al.data(),ar.data(),n);second.render(bl.data(),br.data(),n);
        same=same && std::memcmp(al.data(),bl.data(),n*sizeof(float))==0 &&
            std::memcmp(ar.data(),br.data(),n*sizeof(float))==0;
        assert(first.activeVoices()==second.activeVoices());
        frames-=n;
    }
    return same;
}
virion::Patch patch(unsigned count) {
    virion::Patch p;p.unison=static_cast<virion::UnisonCount>(count);
    p.unisonDetuneCents=13;p.gain=.03;p.amplitude={0,0,1,.03};
    p.filter1Mode=p.filter2Mode=virion::FilterMode::bypass;
    return p;
}
void retainedDetuneAcrossReset() {
    for(double rate:{44100.,48000.,96000.})
      for(auto counts:{std::array<unsigned,2>{8,3},{3,1},{8,2},{6,4},{8,8}}) {
        auto reused=std::make_unique<Engine>(),fresh=std::make_unique<Engine>();
        assert(reused->setPatch(patch(counts[0])));reused->prepare(rate);reused->noteOn(60,100);
        std::array<float,37> l{},r{};reused->render(l.data(),r.data(),l.size());
        const auto desired=patch(counts[1]);
        assert(reused->setPatch(desired) && fresh->setPatch(desired));
        // Public prepare resets audible state. A retained pure detune memo
        // must produce the same sound as a fresh engine at the new lane count.
        reused->prepare(rate);fresh->prepare(rate);
        reused->noteOn(69,100);fresh->noteOn(69,100);
        assert(equalAudio(*reused,*fresh,2048));
    }
}
void globalAndLocalMatrices() {
    auto global=std::make_unique<Engine>(),local=std::make_unique<Engine>();
    auto a=patch(4);a.oscillator1=a.oscillator2=virion::Waveform::pulse;
    a.lfos[0].rateHz=17;
    a.modulation[0]={virion::ModSource::lfo1,virion::ModDestination::pulseWidth,.3};
    a.modulation[1]={virion::ModSource::modWheel,virion::ModDestination::pitch,.2};
    auto b=a;
    // Key is a local source. It contributes exact zero at C4, independently
    // forcing the original local path without altering the audible matrix.
    b.modulation[2]={virion::ModSource::key,virion::ModDestination::pan,.9};
    assert(global->setPatch(a) && local->setPatch(b));
    global->prepare(48000);local->prepare(48000);
    for(unsigned i=0;i<8;++i){global->noteOn(60,100);local->noteOn(60,100);}
    assert(global->activeVoices()==8 && local->activeVoices()==8);
    assert(equalAudio(*global,*local,1024));
    global->modWheel(.7);local->modWheel(.7);
    assert(equalAudio(*global,*local,1024));
    // A different key must now make the local route audible. Sharing that
    // voice's matrix with the C4 voices would incorrectly turn this into a null.
    global->noteOn(62,100);local->noteOn(62,100);
    assert(!equalAudio(*global,*local,1024));
}
void retainedSourcePitchRatios() {
    for(double rate:{8000.,44100.,48000.,96000.,192000.})
      for(unsigned lanes:{1u,8u}) {
        auto reused=std::make_unique<Engine>(),fresh=std::make_unique<Engine>();
        auto previous=patch(lanes);previous.oscillator3Level=.2;
        assert(reused->setPatch(previous));reused->prepare(rate);reused->noteOn(57,100);
        std::array<float,37> l{},r{};reused->render(l.data(),r.data(),l.size());
        auto next=previous;next.oscillator1Semitones=7;next.oscillator2Semitones=-5;
        next.oscillator3Semitones=3;next.detuneCents=32;next.oscillator3DetuneCents=-11;
        assert(reused->setPatch(next) && fresh->setPatch(next));
        reused->prepare(rate);fresh->prepare(rate);
        reused->noteOn(69,100);fresh->noteOn(69,100);
        assert(equalAudio(*reused,*fresh,2048));
    }
}
void retainedAnalogInjection() {
    // Reusing coefficients must still inject each control tick's own dither.
    const virion::ti2::AnalogCoefficients coefficients{
        0x180000,0x67ffff,0x100000,0x080000,0x140000,256,0x5a7efa};
    for(auto mode:{virion::FilterMode::analog1,virion::FilterMode::analog2,
                   virion::FilterMode::analog3,virion::FilterMode::analog4}) {
        virion::Filter configured,injected;
        virion::ti2::AnalogDither noise;
        injected.configureAnalog(coefficients);
        for(unsigned frame=0;frame<4096;++frame) {
            if(frame%16==0) {
                const auto value=noise.next();
                configured.configureAnalog(coefficients,value);
                injected.injectAnalogNoise(value);
            }
            const double input=frame<3072?.1*std::sin(frame*.031):0;
            assert(configured.process(input,mode)==injected.process(input,mode));
        }
    }
}
void repeatedEffectSettings() {
    auto repeated=std::make_unique<virion::ExtendedEffects>();
    auto sparse=std::make_unique<virion::ExtendedEffects>();
    virion::EffectsSettings settings;
    settings.expanded=true;settings.delaySeconds=.013;settings.delayMix=.4;
    settings.delayFeedback=.7;settings.reverbMix=.3;settings.eqMidGainDb=4;
    settings.phaserMix=.2;settings.chorusMix=.3;
    // Re-prepare one retained instance at a new rate, then compare a fresh one.
    repeated->prepare(48000);
    for(double rate:{44100.,48000.,96000.}) {
        repeated->prepare(rate);sparse->prepare(rate);
        repeated->setSettings(settings,93);sparse->setSettings(settings,93);
        for(unsigned frame=0;frame<8192;++frame) {
            if(frame==2001) {
                settings.delaySync=true;settings.delayBeats=.125;
                repeated->setSettings(settings,137);sparse->setSettings(settings,137);
            }
            if(frame%37==0)repeated->setSettings(settings,frame<2001?93:137);
            const double input=frame<2048?.1*std::sin(frame*.037):0;
            const auto a=repeated->process({input,.7*input});
            const auto b=sparse->process({input,.7*input});
            assert(a.left==b.left && a.right==b.right);
        }
    }
}
void alreadyZeroEffectResets() {
    for(double rate:{44100.,48000.})for(unsigned type:{0u,2u,3u}) {
        auto retained=std::make_unique<virion::ExtendedEffects>();
        auto cleared=std::make_unique<virion::ExtendedEffects>();
        retained->prepare(rate);cleared->prepare(rate);
        virion::EffectsSettings settings;
        settings.delayType=type;settings.delaySeconds=.013;
        settings.delayFeedback=.6;settings.delayMix=.5;settings.reverbMix=.3;
        // No process call has changed the prepared zero rings or their cursors.
        // Tape's delayPrevious and all other scalar history still need reset
        // after these new settings, even while its storage is already zero.
        retained->setSettings(settings,137);cleared->setSettings(settings,137);
        retained->reset(false);cleared->reset();
        for(unsigned frame=0;frame<8192;++frame) {
            const double input=frame<2048?.1*std::sin(frame*.043):0;
            const auto a=retained->process({input,.7*input});
            const auto b=cleared->process({input,.7*input});
            assert(a.left==b.left && a.right==b.right);
        }
    }
}
void partitionedControlWriters() {
    auto broad=std::make_unique<Engine>(),tiny=std::make_unique<Engine>();
    auto p=patch(4);p.oscillator2=virion::Waveform::pulse;
    p.modulation[0]={virion::ModSource::modWheel,virion::ModDestination::pitch,.2};
    p.modulation[1]={virion::ModSource::aftertouch,virion::ModDestination::pan,.4};
    assert(broad->setPatch(p) && tiny->setPatch(p));
    broad->prepare(48000);tiny->prepare(48000);
    for(int note:{60,64,67}){broad->noteOn(note,100);tiny->noteOn(note,100);}
    const auto compare=[&](unsigned frames) {
        std::vector<float> al(frames),ar(frames),bl(frames),br(frames);
        for(unsigned at=0;at<frames;at+=511)
            broad->render(al.data()+at,ar.data()+at,std::min(511u,frames-at));
        for(unsigned at=0;at<frames;++at)tiny->render(bl.data()+at,br.data()+at,1);
        assert(al==bl && ar==br && broad->activeVoices()==tiny->activeVoices());
    };
    compare(8192); // Admit the stationary cache only in the broad callbacks.
    broad->modWheel(.7);tiny->modWheel(.7);compare(2049);
    broad->aftertouch(.6);tiny->aftertouch(.6);compare(2049);
    broad->pitchBend(-.5);tiny->pitchBend(-.5);compare(2049);
    p.oscillator2Semitones=3;
    assert(broad->setPatch(p) && tiny->setPatch(p));compare(2049);
    broad->panic();tiny->panic();
    broad->noteOn(69,100);tiny->noteOn(69,100);compare(2049);
}
void controlDestinationsRemainAudible() {
    for(auto destination:{virion::ModDestination::cutoff1,
                          virion::ModDestination::cutoff2,virion::ModDestination::pan}) {
        auto routed=std::make_unique<Engine>(),plain=std::make_unique<Engine>();
        auto p=patch(3);
        if(destination==virion::ModDestination::cutoff1) {
            p.filter1Mode=virion::FilterMode::lowpass12;p.cutoffHz=600;
        } else if(destination==virion::ModDestination::cutoff2) {
            p.filter2Mode=virion::FilterMode::lowpass12;p.cutoff2Hz=600;
        }
        auto changed=p;
        changed.modulation[7]={virion::ModSource::velocity,destination,.7};
        assert(routed->setPatch(changed) && plain->setPatch(p));
        routed->prepare(48000);plain->prepare(48000);
        routed->noteOn(60,100);plain->noteOn(60,100);
        assert(!equalAudio(*routed,*plain,2048));
    }
}
void interleavedRoutesAcrossBlocks() {
    using virion::ModDestination;using virion::ModSource;
    constexpr std::array<ModDestination,8> destinations{{ModDestination::cutoff1,
        ModDestination::pitch,ModDestination::pan,ModDestination::pulseWidth,
        ModDestination::cutoff2,ModDestination::amplitude,ModDestination::cutoff1,
        ModDestination::oscillatorMix}};
    constexpr std::array<ModSource,7> sources{{ModSource::lfo1,ModSource::velocity,
        ModSource::aftertouch,ModSource::filterEnvelope,ModSource::key,
        ModSource::modWheel,ModSource::envelope1}};
    for(double rate:{44100.,48000.})for(unsigned lanes:{1u,8u}) {
        auto broad=std::make_unique<Engine>(),tiny=std::make_unique<Engine>();
        auto p=patch(lanes);p.oscillator2=virion::Waveform::pulse;
        p.filter1Mode=virion::FilterMode::lowpass12;
        p.filter2Mode=virion::FilterMode::highpass12;
        p.cutoffHz=1700;p.cutoff2Hz=90;
        p.filterEnvelope={.001,.02,.4,.03};
        p.modulationEnvelopes[0]={.002,.01,.3,.02};
        p.lfos[0].waveform=virion::LfoWave::sampleHold;p.lfos[0].rateHz=31;
        for(unsigned i=0;i<p.modulation.size();++i)
            p.modulation[i]={sources[i%sources.size()],destinations[i%destinations.size()],
                             (i%2?-.003:.004)*(1+i%5)};
        assert(broad->setPatch(p) && tiny->setPatch(p));
        broad->prepare(rate);tiny->prepare(rate);
        for(int note:{48,60,73}){broad->noteOn(note,100);tiny->noteOn(note,100);}
        const auto compare=[&](unsigned frames) {
            std::vector<float> al(frames),ar(frames),bl(frames),br(frames);
            for(unsigned at=0;at<frames;at+=511)
                broad->render(al.data()+at,ar.data()+at,std::min(511u,frames-at));
            for(unsigned at=0;at<frames;++at)tiny->render(bl.data()+at,br.data()+at,1);
            assert(al==bl && ar==br && broad->activeVoices()==tiny->activeVoices());
        };
        compare(4097);
        broad->aftertouch(.7);tiny->aftertouch(.7);
        broad->modWheel(.6);tiny->modWheel(.6);compare(2049);
        // Rebuild the mixed plan while notes remain held, including inactive
        // slots and a sparse control destination later in the original order.
        p.modulation[0]={};p.modulation[1].amount=-0.0;
        p.modulation[31]={ModSource::modWheel,ModDestination::cutoff2,.07};
        assert(broad->setPatch(p) && tiny->setPatch(p));compare(2049);
        broad->allNotesOff();tiny->allNotesOff();compare(4097);
    }
}
}
int main() {
    retainedDetuneAcrossReset();globalAndLocalMatrices();
    retainedSourcePitchRatios();retainedAnalogInjection();repeatedEffectSettings();alreadyZeroEffectResets();
    partitionedControlWriters();
    controlDestinationsRemainAudible();interleavedRoutesAcrossBlocks();
    std::cout<<"PASS: cross-call Unison, modulation, analog injection and effect setup contracts\n";
}
