#include "../include/virion/engine.hpp"
#include "../include/virion/preset_io.hpp"
#include <iostream>
#include <sstream>
#include <vector>
#include <cstdlib>
using namespace virion;
void require(bool ok,const char* label){if(!ok){std::cerr<<"FAIL: "<<label<<'\n';std::exit(1);}}
std::vector<float> render(const Patch& patch,int note=60,int velocity=100){Engine engine;require(engine.setPatch(patch),"filter patch accepted");engine.noteOn(note,velocity);std::vector<float> left(16384),right(16384);engine.render(left.data(),right.data(),left.size());return {left.end()-4096,left.end()};}
double distance(const std::vector<float>& a,const std::vector<float>& b){double sum=0;for(size_t i=0;i<a.size();++i)sum+=std::abs(a[i]-b[i]);return sum/a.size();}
int main(){
 Patch base;base.oscillatorMix=0;base.subLevel=base.noiseLevel=base.oscillator3Level=0;base.cutoffHz=500;base.cutoff2Hz=500;base.filter1Mode=FilterMode::lowpass12;base.filter2Mode=FilterMode::bypass;base.filterEnvelope={0,0,1,.1};base.amplitude={0,0,1,.1};base.gain=.08;
 auto neutral=render(base);auto changed=base;changed.filter2EnvelopeOctaves=3;
 require(distance(neutral,render(changed))<1e-7,"filter 2 envelope is independent of filter 1");
 changed=base;changed.filter1EnvelopeOctaves=3;require(distance(neutral,render(changed))>1e-4,"filter 1 envelope changes its response");
 auto positive=render(changed);changed.filter1EnvelopePositive=false;require(distance(positive,render(changed))>1e-4,"filter envelope polarity changes direction");
 base.filter1Mode=FilterMode::bypass;base.filter2Mode=FilterMode::lowpass12;neutral=render(base);changed=base;changed.filter1EnvelopeOctaves=3;require(distance(neutral,render(changed))<1e-7,"filter 1 envelope is independent of filter 2");
 changed=base;changed.filter2EnvelopeOctaves=3;require(distance(neutral,render(changed))>1e-4,"filter 2 envelope changes its response");
 changed=base;changed.filterCutoffLink=true;changed.filter2OffsetSemitones=12;auto reference=base;reference.cutoff2Hz=1000;require(distance(render(changed),render(reference))<1e-6,"linked cutoff follows filter 1 with semitone offset");
 changed=base;changed.filter2KeyTracking=1;reference=changed;reference.filterKeytrackBase=72;reference.cutoff2Hz=1000;require(distance(render(changed,72),render(reference,72))<1e-6,"per-filter keyfollow uses its selected base note");
 changed=base;changed.filter2VelocityResonance=.4;require(distance(render(base),render(changed))>1e-4,"velocity controls filter resonance independently");
 changed=base;changed.filter2EnvelopeOctaves=4;reference=changed;changed.filter2VelocityEnvelope=1;require(distance(render(changed,60,48),render(reference,60,48))>1e-4,"velocity controls filter envelope depth");
 changed=base;changed.filter1Mode=FilterMode::lowpass12;changed.filter2Mode=FilterMode::bypass;changed.filterRouting=FilterRouting::serial6;reference=changed;reference.filterRouting=FilterRouting::serial;reference.filter1Mode=FilterMode::lowpass24;require(distance(render(changed),render(reference))<1e-6,"Serial 6 cascades the first native filter");
 changed.filterSaturation=14;changed.filterEnvelopeSlope=127;std::stringstream state;require(savePreset(state,changed),"extended filter state saves");Patch restored;require(loadPreset(state,restored),"extended filter state loads");require(restored.filterSaturation==14 && restored.filterEnvelopeSlope==127 && restored.filterRouting==FilterRouting::serial6,"stored-only filter controls retain their values");
 std::cout<<"PASS: independent filter envelope/polarity/keyfollow/velocity, cutoff link, Serial 6 and retained control state\n";
}
