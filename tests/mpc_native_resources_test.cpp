#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
static void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
static void render(Virion& plugin,float* left,float* right,int frames,int offset=-1){
    float* out[]{left,right};auto event=mpc::MidiEvent::noteOn(0,60,100,offset);
    mpc::ProcessContext ctx;ctx.outputs=out;ctx.numOutputs=2;ctx.numFrames=frames;ctx.sampleRate=44100;
    ctx.midi=&event;ctx.numMidiEvents=offset>=0?1:0;plugin.process(ctx);
}

static void testAmpSustainSlope(){
    auto plugin=std::make_unique<Virion>(true,false);
    plugin->prepare(44100,256);
    virion::Patch tone;
    tone.oscillator1=tone.oscillator2=virion::Waveform::sine;
    tone.filter1Mode=tone.filter2Mode=virion::FilterMode::bypass;
    tone.amplitude={0,0,.65,.4};
    tone.amplitudeVelocityAmount=0;
    tone.gain=.1;
    const auto values=valuesForPatch(tone);
    {
        const Virion::ChoiceRestoreScope restore(*plugin);
        for(int index=0;index<kParamCount;++index)plugin->set(index,values[size_t(index)]);
    }
    constexpr int neutral=64,falling=0;
    const auto slope=std::find_if(kPatchParameters.begin(),kPatchParameters.end(),[&](int index){
        return plugin->param(index).id=="ti2Amplitude3";
    });
    check(slope!=kPatchParameters.end(),"AMP Sustain Slope has a preset binding");
    const int hostIndex=plugin->hostParameter(*slope);
    check(hostIndex>=0,"AMP Sustain Slope is available to the native skin");
    AEffect effect{};
    effect.object=plugin.get();
    const auto setSlope=[&](int value){
        virionSetParameter(&effect,hostIndex,plugin->param(*slope).toNormalised(float(value)));
    };
    std::array<float,256> left{},right{};
    const auto playBlock=[&](int noteOffset=-1){render(*plugin,left.data(),right.data(),int(left.size()),noteOffset);};
    const auto lateEnergy=[&](int value){
        setSlope(neutral);
        plugin->reset();
        playBlock();
        check(plugin->ready(),"the sustain slope fixture is ready before its note-on");
        playBlock(0);
        for(int block=0;block<64;++block)playBlock();
        check(plugin->activeVoices()==1 && plugin->audiblePatch().ti2Amplitude &&
              plugin->audiblePatch().ti2AmplitudeControls[3]==neutral,
              "the held note uses the recovered AMP envelope with a neutral slope");
        setSlope(value);
        playBlock();
        check(plugin->audiblePatch().ti2AmplitudeControls[3]==value,"the skin knob edits the audible sustain slope byte");
        double energy=0;
        for(int block=0;block<32;++block){
            playBlock();
            for(size_t sample=0;sample<left.size();++sample){
                const double l=left[sample],r=right[sample];
                energy+=l*l+r*r;
            }
        }
        check(plugin->activeVoices()==1,"changing the sustain slope must retain the held note");
        return energy;
    };
    const double neutralEnergy=lateEnergy(neutral),fallingEnergy=lateEnergy(falling);
    check(neutralEnergy>1e-4 && fallingEnergy<neutralEnergy*.25,
          "falling sustain slope must reduce rendered energy relative to neutral");
    std::cout<<"AMP Sustain Slope: held note retained, neutral energy "<<neutralEnergy
             <<", falling energy "<<fallingEnergy<<'\n';
}

int main(int argc,char**){
    auto plugin=std::make_unique<Virion>();
    if(argc>1){check(!plugin->nativeOscillatorsReady(),"partial/invalid resource pairs must retain the legacy backend");plugin->prepare(44100,256);check(plugin->info().latencySamples==0,"legacy backend must not add SRC latency");return 0;}
    check(plugin->nativeOscillatorsReady(),"private native resource pair must actually load");
    plugin->prepare(44100,256);check(plugin->info().latencySamples==120,"44.1 kHz native backend declares 120 host frames latency");
    std::array<float,256> l{},r{};
    render(*plugin,l.data(),r.data(),256);
    for(int i=0;i<plugin->numPrograms();++i){
        plugin->setProgram(i);render(*plugin,l.data(),r.data(),256);
        std::array<float,kParamCount> values{};for(const int k:kPatchParameters)values[size_t(k)]=plugin->get(k);
        const auto expected=virion::sanitized(Virion::makePatch(values,true),48000);
        const auto& audible=plugin->audiblePatch();
        check(virion::samePatch(audible,expected),"every EDM program's complete metadata must reach the audible engine");
        check(audible.ti2Amplitude&&audible.ti2FilterEnvelope,"every factory program uses both recovered envelopes");
        constexpr std::array<size_t,4> offsets{{0,1,2,4}};
        for(size_t stage=0;stage<offsets.size();++stage){
            check(audible.ti2AmplitudeControls[offsets[stage]]==plugin->getInt(kRawAmpParameters[stage]),
                  "factory AMP stages retain their exact imported bytes");
            check(audible.ti2FilterEnvelopeControls[offsets[stage]]==plugin->getInt(kRawFilterEnvParameters[stage]),
                  "factory filter stages retain their exact imported bytes");
        }
    }
    // Older projects may have saved the regular ADSR values with both
    // recovered modes disabled. Those values feed the recovered model now.
    plugin->set(kTI2AmplitudeIndex,0);
    plugin->set(kTI2FilterEnvelopeIndex,0);
    constexpr std::array<unsigned,4> authoredStages{{24,57,83,110}};
    constexpr std::array<size_t,4> offsets{{0,1,2,4}};
    for(size_t stage=0;stage<offsets.size();++stage){
        const auto value=authoredStages[stage];
        const auto display=float(stage==2?value/1.27:std::exp2(14.0*value/127)-1);
        plugin->set(kAmpParameters[stage],display);
        plugin->set(kFilterEnvParameters[stage],display);
        plugin->set(kRawAmpParameters[stage],0);
        plugin->set(kRawFilterEnvParameters[stage],0);
    }
    render(*plugin,l.data(),r.data(),256);
    check(plugin->ready()&&plugin->audiblePatch().ti2Amplitude&&plugin->audiblePatch().ti2FilterEnvelope,
          "older ADSR settings play through both recovered models");
    for(size_t stage=0;stage<offsets.size();++stage){
        check(plugin->audiblePatch().ti2AmplitudeControls[offsets[stage]]==authoredStages[stage],
              "legacy amp uses the saved ADSR controls");
        check(plugin->audiblePatch().ti2FilterEnvelopeControls[offsets[stage]]==authoredStages[stage],
              "legacy filter uses the saved ADSR controls");
    }
    check(!plugin->getBool(kTI2AmplitudeIndex)&&!plugin->getBool(kTI2FilterEnvelopeIndex),
          "effective playback policy preserves the legacy saved flags");
    plugin=std::make_unique<Virion>();plugin->prepare(44100,256);plugin->setProgram(72);render(*plugin,l.data(),r.data(),256);plugin->reset();
    auto split=std::make_unique<Virion>();split->prepare(44100,37);split->setProgram(72);render(*split,l.data(),r.data(),256);split->reset();
    std::array<float,4096> wholeL{},wholeR{},splitL{},splitR{};
    for(int i=0;i<4096;i+=256)render(*plugin,wholeL.data()+i,wholeR.data()+i,256,i==0?147:-1);
    for(int i=0;i<4096;){const int n=std::min(37,4096-i);const int event=i<=147&&147<i+n?147-i:-1;render(*split,splitL.data()+i,splitR.data()+i,n,event);i+=n;}
    check(wholeL==splitL&&wholeR==splitR,"resource-backed MIDI and output must be invariant to 256/37 host blocks");
    double energy=0;for(size_t i=0;i<wholeL.size();++i){check(std::isfinite(wholeL[i])&&std::isfinite(wholeR[i]),"native plugin output must be finite");energy+=wholeL[i]*wholeL[i];if(i<147)check(wholeL[i]==0&&wholeR[i]==0,"MIDI may not sound before its host sample offset");}
    check(energy>1e-8,"resource-backed EDM program must be audible");
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(int i=0;i<32;++i)render(*plugin,l.data(),r.data(),256);
    allocation_probe::trackAllocations=false;check(allocation_probe::allocations==0,"native MPC audio path must not allocate");
    plugin->prepare(48000,256);check(plugin->info().latencySamples==0,"48 kHz host uses direct native rendering");
    plugin->prepare(44100,256);check(plugin->info().latencySamples==120,"reprepare restores output conversion latency");
    testAmpSustainSlope();
    std::cout<<"Native MPC resources: 256 complete patch snapshots, 44.1/48k lifecycle, latency, audio, MIDI/block invariance and noalloc pass\n";
}
