#include "virion/engine.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>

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
}
int main() {
    retainedDetuneAcrossReset();globalAndLocalMatrices();
    std::cout<<"PASS: cross-call Unison memo lane-count changes and global/local modulation contracts\n";
}
