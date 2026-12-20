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
        const auto expected=virion::sanitized(Virion::makePatch(values),48000);
        check(virion::samePatch(plugin->audiblePatch(),expected),"every EDM program's complete metadata must reach the audible engine");
    }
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
    std::cout<<"Native MPC resources: 256 complete patch snapshots, 44.1/48k lifecycle, latency, audio, MIDI/block invariance and noalloc pass\n";
}
