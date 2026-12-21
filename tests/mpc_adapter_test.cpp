#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "../include/virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>

void check(bool ok,const char* message) {
    if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
int indexOf(const Virion& plugin,const char* id) {
    for(int i=0;i<plugin.numParams();++i)if(plugin.param(i).id==id)return i;
    std::exit(2);
}
double energy(const float* input,size_t count){double sum=0;for(size_t i=0;i<count;++i)sum+=input[i]*input[i];return sum;}

// Model the MPC's cached parameter values: changes are visible only after the
// plugin sends a VST host callback. Reading get() directly would miss this bug.
struct CachedHost {
    std::array<std::atomic<float>,kParamCount> values{};
    std::atomic<int> notifications{0},audioCallbacks{0},rebuilds{0},tornFrames{0};
    std::thread::id audioThread=std::this_thread::get_id();
    static VstIntPtr callback(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr,void*,float value) {
        auto& host=*static_cast<CachedHost*>(effect->user);
        if(opcode==audioMasterAutomate && index>=0 && index<kParamCount) {
            if(index==kVisualFrameIndex) {
                const auto& parameters=value>=.5f?kVisualBank1:kVisualBank0;
                const auto* plugin=static_cast<Virion*>(effect->object);
                for(const int p:parameters)if(host.values[size_t(p)].load()!=plugin->getNormalised(p))host.tornFrames.fetch_add(1);
            }
            host.values[size_t(index)].store(value);host.notifications.fetch_add(1);
            if(std::this_thread::get_id()==host.audioThread)host.audioCallbacks.fetch_add(1);
        }
        if(opcode==audioMasterUpdateDisplay)host.rebuilds.fetch_add(1);
        return 1;
    }
};
void testCachedHostRefresh() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(const int index:kEditableParameters)plugin->set(index,plugin->param(index).def);
    plugin->set(indexOf(*plugin,"oscillator1"),2);plugin->set(indexOf(*plugin,"pulseWidth"),20);
    plugin->set(indexOf(*plugin,"lfo0.tempoSync"),0);plugin->set(indexOf(*plugin,"lfo0.rateHz"),.5f);
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,128);
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    const auto pump=[&](auto predicate) {
        for(int n=0;n<400;++n){plugin->process(ctx);std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}
        return false;
    };
    check(pump([&]{return host.notifications.load()>0 && plugin->visualsReady();}),"host receives initial graphic updates");
    const auto graphOffset=[&](int start,int point) {
        if(plugin->param(start).id.find("visual.filter.")==0 && point>=96) {
            const int channel=plugin->param(start).id.find("visual.filter.1.")==0?1:0;
            return virion_visual::legacyCount+channel*(virion_visual::filterPoints-96)+point-96;
        }
        return start-virion_visual::visualStart+point;
    };
    const auto graph=[&](int start) {
        const auto& parameters=host.values[kVisualFrameIndex].load()>=.5f?kVisualBank1:kVisualBank0;
        const int count=plugin->param(start).id.find("visual.filter.")==0?virion_visual::filterPoints:96;
        std::vector<float> result(size_t(count),0.f);
        for(int n=0;n<count;++n)result[size_t(n)]=host.values[size_t(parameters[size_t(graphOffset(start,n))])].load();return result;
    };
    const auto changed=[&](int start,const auto& before) {
        return pump([&]{
            if(!plugin->visualsReady())return false;
            bool different=false;const auto& parameters=host.values[kVisualFrameIndex].load()>=.5f?kVisualBank1:kVisualBank0;
            for(size_t n=0;n<before.size();++n){const int p=parameters[size_t(graphOffset(start,int(n)))];const float v=host.values[size_t(p)].load();different=different || v!=before[n];if(v!=plugin->getNormalised(p))return false;}
            return different;
        });
    };
    const int wave=indexOf(*plugin,"visual.wave.0.0"),filter=indexOf(*plugin,"visual.filter.0.0"),lfo=indexOf(*plugin,"visual.lfo.0.0");
    const auto cycles=[](const auto& points){int count=0;for(size_t p=1;p<points.size();++p){const int a=int(std::lround(points[p-1]*4095))/64,b=int(std::lround(points[p]*4095))/64;if(a>=32 && b<32)++count;}return count;};
    const int initialCycles=cycles(graph(wave));check(initialCycles>=2,"oscillator scope shows several periods at the C4 reference");
    auto before=graph(wave);plugin->set(indexOf(*plugin,"oscillator1Semitones"),12);
    check(changed(wave,before) && cycles(graph(wave))>initialCycles,"tuning changes the number of periods in the time window");
    before=graph(wave);plugin->set(indexOf(*plugin,"pulseWidth"),80);
    check(changed(wave,before),"oscillator edits reach the cached host waveform");
    before=graph(filter);plugin->set(indexOf(*plugin,"cutoffHz"),7000);
    check(changed(filter,before),"filter edits reach the cached host response");
    plugin->set(indexOf(*plugin,"cutoffHz"),2000);plugin->set(1,60);
    const int effective=indexOf(*plugin,"visual.filter0.cutoff");
    check(pump([&]{return std::abs(plugin->get(effective)-2000*std::exp2(.8))<.01 && host.values[size_t(effective)].load()==plugin->getNormalised(effective);}),"effective filter readout includes the brightness macro and reaches the host");
    before=graph(lfo);plugin->set(indexOf(*plugin,"lfo0.waveform"),1);
    check(changed(lfo,before),"LFO shape edits reach the cached host display");
    before=graph(lfo);plugin->set(indexOf(*plugin,"lfo0.rateHz"),3);
    check(changed(lfo,before),"LFO rate changes the one-second display");
    plugin->set(indexOf(*plugin,"lfo0.tempoSync"),1);plugin->set(indexOf(*plugin,"lfo0.beatsPerCycle"),2);
    ctx.transport.tempoValid=true;ctx.transport.bpm=120;
    check(pump([&]{return graph(lfo)!=before;}),"synced LFO reaches the host");
    // Let the requested tempo frame reach the host before comparing another tempo.
    for(int n=0;n<30;++n){plugin->process(ctx);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    before=graph(lfo);ctx.transport.bpm=60;
    check(changed(lfo,before),"transport tempo updates synced LFO graphics");
    for(const int row:kBrowserRows)plugin->setNormalised(row,.73f);
    plugin->process(ctx);
    for(const int row:kBrowserRows)check(plugin->getInt(row)>0 && plugin->getInt(row)<=plugin->numPrograms(),"display-only browser rows are rebuilt after external writes");
    plugin->set(kBrowserNextIndex,1);
    check(pump([&]{return plugin->getInt(kBrowserPageIndex)==1 && host.values[kBrowserCountIndex].load()==plugin->getNormalised(kBrowserCountIndex);}),"browser page changes invalidate the host count display");
    check(pump([&]{return plugin->visualsReady();}),"visuals settle before a saved-state test");
    const auto saved=plugin->internalSaveState();std::array<float,kParamCount> savedValues{};
    for(int p=0;p<kParamCount;++p)savedValues[size_t(p)]=plugin->getNormalised(p);
    plugin->set(indexOf(*plugin,"cutoffHz"),300);std::this_thread::sleep_for(std::chrono::milliseconds(30));
    check(plugin->internalLoadState(saved.data(),saved.size()),"state restores with an older graphic queued");plugin->reset();
    plugin->process(ctx);plugin->process(ctx);
    for(int p=0;p<kParamCount;++p)check(plugin->getNormalised(p)==savedValues[size_t(p)],"queued graphics do not overwrite freshly restored state");
    for(int p=0;p<kParamCount;++p)host.values[size_t(p)].store(plugin->getNormalised(p));
    check(pump([&]{return plugin->visualsReady();}),"restored patch produces a fresh complete display frame");
    check(host.tornFrames.load()==0,"a graph becomes visible only after the host has its complete frame");
    check(host.audioCallbacks.load()==0,"display host callbacks never run on the audio thread");
    check(host.rebuilds.load()==0,"graphic updates do not rebuild and dismiss the active choice panel");
}

void testClassicControls() {
    auto plugin=std::make_unique<Virion>();for(const int i:kPatchParameters)plugin->set(i,plugin->param(i).def);plugin->prepare(48000,128);
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    for(size_t osc=0;osc<3;++osc) {
        plugin->set(kOscillatorModeParameters[osc],5);
        for(const float value:{0.f,25.f,50.f,75.f,100.f}) {
            plugin->set(kClassicUIShapeParameters[osc],value);plugin->process(ctx);
            const double expected=value<=50?value*64/50:(64+(value-50)*63/50);
            check(std::abs(plugin->audiblePatch().classicShapes[osc]-expected/127)<1e-6,"Classic Shape reaches the native DSP continuously with exact midpoint");
            check(plugin->getBool(kClassicPulseRegionParameters[osc])==(value>=50),"shared control switches at pure saw");
        }
        plugin->set(kClassicUIShapeParameters[osc],0);plugin->process(ctx);
        plugin->set(kClassicDualParameters[osc],.5f/63);plugin->process(ctx);
        check(plugin->audiblePatch().classicWaveIds[osc]==0 && std::abs(plugin->audiblePatch().classicWaveBlends[osc]-.5)<1e-5,"shared knob continuously blends adjacent spectral waves");
        plugin->set(kClassicDualParameters[osc],1.f/63);plugin->process(ctx);
        check(plugin->audiblePatch().classicWaveIds[osc]==1,"same knob selects Triangle as spectral wave 2");
        plugin->set(kClassicUIShapeParameters[osc],50);plugin->process(ctx);
        plugin->set(kClassicDualParameters[osc],.5);plugin->process(ctx);
        check(std::abs((osc==1?plugin->audiblePatch().pulseWidth2:plugin->audiblePatch().pulseWidth)-.25)<1e-6,"same knob becomes 75 percent pulse width at and above midpoint");
        check(plugin->audiblePatch().classicWaveIds[osc]==1,"pulse width edits preserve the spectral selection");
        plugin->set(kClassicUIWidthParameters[osc],50);plugin->process(ctx);
        check(std::abs((osc==1?plugin->audiblePatch().pulseWidth2:plugin->audiblePatch().pulseWidth)-.5)<1e-6,"50 percent Classic width is square duty");
        plugin->set(kClassicUIWidthParameters[osc],100);plugin->process(ctx);
        check((osc==1?plugin->audiblePatch().pulseWidth2:plugin->audiblePatch().pulseWidth)==0 && plugin->audiblePatch().ti2ClassicPulseWidth,"100 percent Classic width enables the truly silent duty endpoint");
        std::string text;check(!plugin->formatValue(kClassicUIShapeParameters[osc],50,text),"Shape uses the standard percentage-only readout");
    }
    for(size_t osc=0;osc<2;++osc) {
        plugin->set(kClassicKeyFollowParameters[osc],16);plugin->process(ctx);
        check(std::abs(plugin->audiblePatch().classicKeyFollow[osc]-.5)<1e-6&&plugin->audiblePatch().classicKeyFollowOverride[osc],"Classic Key Follow knob enables its oscillator's DSP override");
    }
    for(const int control:kClassicKeyFollowParameters) {
        check(std::abs(plugin->param(control).toNormalised(32)-.5)<1e-6,"Norm is physically centered on the Key Follow knob");
        for(const float value:{31.f,32.f,33.f}) {
            plugin->set(control,value);plugin->process(ctx);
            const size_t osc=control==kClassicKeyFollowParameters[0]?0:1;
            check(plugin->audiblePatch().classicKeyFollow[osc]==1,"displayed 31..33 snap to exact normal DSP tracking");
            std::string text;check(plugin->formatValue(control,plugin->get(control),text)&&text=="Norm","snapped tracking is labeled Norm");
        }
    }
    plugin->set(kClassicShapeParameters[0],64.f*100/127);plugin->process(ctx);
    check(std::abs(plugin->get(kClassicUIShapeParameters[0])-50)<1e-4,"native preset or automation refreshes centered Shape alias");
    const auto state=plugin->internalSaveState();auto restored=std::make_unique<Virion>();restored->internalLoadState(state.data(),state.size());restored->prepare(48000,128);restored->process(ctx);
    check(std::abs(restored->get(kClassicUIShapeParameters[0])-50)<1e-4,"centered Classic controls survive state restoration");
}

void testLegacyClassicControls() {
    using namespace virion;
    auto plugin=std::make_unique<Virion>();
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    const auto load=[&](int mode) {
        Patch p;p.oscillator1=p.oscillator2=p.oscillator3=static_cast<Waveform>(mode);
        p.classicShapes={{.17,.23,.39}};p.classicWaveIds={{1,0,1}};
        p.filter1Mode=p.filter2Mode=FilterMode::bypass;
        const auto values=valuesForPatch(p);
        for(int index=0;index<kParamCount;++index)plugin->set(index,values[size_t(index)]);
        plugin->prepare(48000,128);plugin->process(ctx);
    };
    const auto modeOf=[](const Patch& p,size_t osc){return osc==0?p.oscillator1:osc==1?p.oscillator2:p.oscillator3;};
    for(size_t osc=0;osc<3;++osc)for(int mode=0;mode<4;++mode) {
        load(mode);
        const auto before=plugin->audiblePatch();
        const double shape=mode==1?50:mode==2?100:0;
        check(std::abs(plugin->get(kClassicUIShapeParameters[osc])-shape)<1e-4,"legacy endpoint displays its audible Classic Shape");
        check(plugin->getBool(kClassicPulseRegionParameters[osc])==(mode==1 || mode==2),"legacy saw and pulse display Pulse Width mode");
        if(mode==0 || mode==3)check(std::abs(plugin->get(kClassicDualParameters[osc])-(mode==3?1.f/63:0.f))<1e-6,"legacy spectral endpoint displays Sine or Triangle");
        check(std::abs(before.classicShapes[osc]-(osc==0?.17:osc==1?.23:.39))<1e-6,"displaying a legacy endpoint preserves retained native Shape metadata");
        plugin->process(ctx);plugin->process(ctx);
        check(samePatch(before,plugin->audiblePatch()),"derived Classic labels do not mutate untouched legacy patches");
        const auto state=plugin->internalSaveState();
        check(plugin->internalLoadState(state.data(),state.size()),"legacy endpoint state reloads");plugin->reset();plugin->process(ctx);
        check(samePatch(before,plugin->audiblePatch()),"legacy state restoration does not activate Classic");
        const float edit=mode==2?75.f:25.f;
        plugin->set(kClassicUIShapeParameters[osc],edit);plugin->process(ctx);
        const double raw=edit<=50?edit*64/50:64+(edit-50)*63/50;
        check(modeOf(plugin->audiblePatch(),osc)==Waveform::classic && std::abs(plugin->audiblePatch().classicShapes[osc]-raw/127)<1e-6,"first Shape edit activates Classic and preserves the actual requested value");
        if(mode==0 || mode==3)check(plugin->audiblePatch().classicWaveIds[osc]==(mode==3?1:0),"promotion seeds the previously audible spectral endpoint");
        load(mode);
        plugin->set(kSourceTypeParameters[osc],0);plugin->process(ctx);
        check(modeOf(plugin->audiblePatch(),osc)==Waveform::classic,"reselecting the current Classic type activates its actual engine");
        check(std::abs(plugin->get(kClassicUIShapeParameters[osc])-shape)<1e-4,"explicit Classic selection preserves the old audible Shape endpoint");
    }
    for(size_t osc=0;osc<3;++osc) {
        load(3);plugin->set(kClassicDualParameters[osc],.5f/63);plugin->process(ctx);
        check(modeOf(plugin->audiblePatch(),osc)==Waveform::classic && plugin->audiblePatch().classicWaveIds[osc]==0 && std::abs(plugin->audiblePatch().classicWaveBlends[osc]-.5)<1e-5,"first Wave Type edit keeps its requested continuous selection when promoting legacy Triangle");
        load(2);plugin->set(kClassicDualParameters[osc],.5);plugin->process(ctx);
        check(modeOf(plugin->audiblePatch(),osc)==Waveform::classic && std::abs((osc==1?plugin->audiblePatch().pulseWidth2:plugin->audiblePatch().pulseWidth)-.25)<1e-6,"first Pulse Width edit promotes the audible legacy pulse");
        load(1);
        const std::array<const char*,3> hyperIds{{"hyper0.enabled","hyper1.enabled","hyper2.enabled"}};
        plugin->set(indexOf(*plugin,hyperIds[osc]),1);plugin->process(ctx);
        check(plugin->audiblePatch().ti2HyperSaw[osc],"retained HyperSaw remains enabled before Classic selection");
        plugin->set(kSourceTypeParameters[osc],0);plugin->process(ctx);
        check(modeOf(plugin->audiblePatch(),osc)==Waveform::classic && !plugin->audiblePatch().ti2HyperSaw[osc],"explicit Classic selection disables only the selected HyperSaw source");
    }
    for(auto wave:{Waveform::saw,Waveform::pulse}) {
        Patch p;p.oscillator1=p.oscillator2=wave;p.oscillatorMix=0;p.detuneCents=0;
        p.classicWaveIds[0]=1;p.classicShapes[0]=0;p.amplitude={0,0,1,0};p.gain=.02;
        p.filter1Mode=p.filter2Mode=FilterMode::bypass;
        auto held=std::make_unique<Engine>(),baseline=std::make_unique<Engine>();
        std::array<float,512> actual{},expected{},unused{};
        for(auto* engine:{held.get(),baseline.get()}) {
            check(engine->setPatch(p),"held legacy endpoint binds");engine->prepare(48000);engine->noteOn(69,100);engine->render(actual.data(),unused.data(),173);
        }
        p.oscillator1=Waveform::classic;p.classicShapes[0]=wave==Waveform::saw?64.0/127:1;
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        const bool accepted=held->setPatch(p);allocation_probe::trackAllocations=false;
        check(accepted && held->activeVoices()==1 && !allocation_probe::allocations,"held basic-to-Classic edit retains its voice without allocation");
        held->render(actual.data(),unused.data(),actual.size());baseline->render(expected.data(),unused.data(),expected.size());
        check(actual==expected,"held portable saw/pulse conversion starts at the audible endpoint without a spectral burst or phase reset");
    }
    load(3);const auto note=mpc::MidiEvent::noteOn(0,69,100,0);ctx.midi=&note;ctx.numMidiEvents=1;plugin->process(ctx);
    ctx.midi=nullptr;ctx.numMidiEvents=0;plugin->set(kClassicUIShapeParameters[0],10);plugin->process(ctx);
    check(plugin->activeVoices()==1,"intentional legacy Triangle-to-Classic conversion retains the held voice");
    for(float value:left)check(std::isfinite(value),"intentional Triangle conversion renders finite audio despite its different phase convention");
}

int main() {
    auto plugin=std::make_unique<Virion>();
    check(plugin->numParams()==kParamCount && plugin->numPrograms()==256,"stable parameters and all 256 EDM programs");
    const auto init=[](Virion& p){for(const int i:kEditableParameters)p.set(i,p.param(i).def);for(const int i:kSourceTypeParameters)p.set(i,0);p.reset();};
    check(plugin->param(0).id=="gain","parameter 0 is safe master gain");
    // All native fields survive direct bindings; float host storage has float precision.
    auto native=virion::presets::make("motion");native.arpeggiator.pattern=0;
    native.ti2PitchControls=true;native.ti2CoarseRaw={63,71};native.ti2KeyfollowRaw={96,127};
    native.ti2FineRaw=17;native.ti2OscInitPhase=64;native.ti2WavePhase=true;
    native.ti2GrainMode[1]=7;native.hyperDensity[0]=96;native.wavetableSharpness[2]=127;
    native.arpeggiator.steps[31]={17,81,false};
    native.modulation[31]={virion::ModSource::aftertouch,virion::ModDestination::classicShape3,2.125};
    const auto values=valuesForPatch(native);
    virion::Patch copy;applyNative(copy,[&](int index){return double(values[size_t(index)]);});
    std::vector<double> original;
    virion::detail::visitPatch(native,[&](const auto&,auto& value){original.push_back(double(value));});
    size_t offset=0;
    virion::detail::visitPatch(copy,[&](const auto&,auto& value) {
        const double expected=original[offset++];
        check(std::abs(double(value)-expected)<1e-5*std::max(1.0,std::abs(expected)),"every native field has a correct direct binding");
    });
    check(offset==kNativeFieldCount,"all native fields inspected");
    check(!plugin->param(indexOf(*plugin,"ti2PitchControls")).automatable&&
        !plugin->param(indexOf(*plugin,"grain1.mode")).automatable,
        "internal source metadata survives state binding without exposing automation controls");
    std::array<float,kParamCount> macroValues{};std::copy(values.begin(),values.end(),macroValues.begin());macroValues[3]=100;
    const auto macroPatch=Virion::makePatch(macroValues);
    check(macroPatch.modulation[31].source==native.modulation[31].source && macroPatch.modulation[31].amount==native.modulation[31].amount,"macros do not steal the final modulation slot");
    // Zero-ms stages and full FM amount are reachable through the adapter.
    check(plugin->param(indexOf(*plugin,"amplitude.attack")).min==0,"instant attack remains reachable");
    check(plugin->param(indexOf(*plugin,"fmAmount")).max==48,"full native FM range exposed");
    auto split=std::make_unique<Virion>();init(*plugin);init(*split);
    plugin->prepare(48000,256);split->prepare(48000,256);
    std::array<float,256> left{},right{},sl{},sr{};float* outputs[]{left.data(),right.data()};
    const auto note=mpc::MidiEvent::noteOn(0,60,100,100);
    mpc::ProcessContext ctx;ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=256;ctx.midi=&note;ctx.numMidiEvents=1;ctx.sampleRate=48000;
    plugin->process(ctx);
    check(energy(left.data(),100)==0 && energy(left.data()+100,156)>0,"MIDI note begins at its exact sample offset");
    for(int block=0;block<8;++block) {
        float* smallOutputs[]{sl.data()+block*32,sr.data()+block*32};
        auto smallNote=note;smallNote.sampleOffset=4;
        auto small=ctx;small.outputs=smallOutputs;small.numFrames=32;small.numMidiEvents=block==3?1:0;small.midi=&smallNote;
        split->process(small);
    }
    check(left==sl && right==sr,"adapter rendering is independent of host block splits");
    // Missing optional resources produce silence, never an undisclosed saw fallback.
    const int osc=indexOf(*plugin,"oscillator1");plugin->set(osc,4);
    plugin->process(ctx);
    check(!plugin->ready() && energy(left.data(),left.size())==0,"unavailable wavetable mode is silent");
    std::string message;check(plugin->formatValue(osc,4,message)&&message.find("load library")!=std::string::npos,"missing resource is identified in value text");
    plugin->set(osc,1);plugin->process(ctx);
    check(plugin->ready() && energy(left.data(),left.size())>0,"analytic mode recovers after missing resources");
    // Exercise every parameter change and native patch rebuild under an allocation probe.
    ctx.midi=nullptr;ctx.numMidiEvents=0;ctx.numFrames=128;
    for(int i=0;i<kParamCount;++i) {
        init(*plugin);
        plugin->setNormalised(i,.73f);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        plugin->process(ctx);
        allocation_probe::trackAllocations=false;
        check(allocation_probe::allocations==0,"parameter edits and rendering allocate no memory");
        for(int n=0;n<128;++n)check(std::isfinite(left[size_t(n)]) && std::isfinite(right[size_t(n)]),"parameter edits produce finite audio");
    }
    // Every table selection, including reselecting the current ID, activates
    // the intended oscillator without changing another oscillator's mode.
    init(*plugin);
    for(size_t osc=0;osc<3;++osc) {
        plugin->set(kOscillatorModeParameters[osc],1);plugin->process(ctx);
        for(int table=0;table<100;++table) {
            plugin->set(kWavetableIdParameters[osc],float(table));plugin->process(ctx);
            check(plugin->getInt(kWavetableIdParameters[osc])==table && plugin->getInt(kOscillatorModeParameters[osc])==4,"all 100 individual wavetable IDs remain selectable");
        }
        plugin->set(kOscillatorModeParameters[osc],1);plugin->process(ctx);
        plugin->set(kWavetableIdParameters[osc],99);plugin->process(ctx);
        check(plugin->getInt(kOscillatorModeParameters[osc])==4,"reselecting the current table activates wavetable mode");
    }
    init(*plugin);
    for(size_t osc=0;osc<3;++osc) {
        plugin->set(kSourceTypeParameters[osc],0);plugin->process(ctx);
        for(int shape=0;shape<5;++shape) {
            plugin->set(kSourceShapeParameters[osc],float(shape));plugin->process(ctx);
            check(plugin->getInt(kOscillatorModeParameters[osc])==(shape==4?5:shape),"waveform selector maps all native oscillator shapes");
        }
        plugin->set(kSourceTypeParameters[osc],1);plugin->process(ctx);
        check(plugin->getInt(kOscillatorModeParameters[osc])==4,"wavetable family selects actual wavetable engine");
        for(int grain=2;grain<=3;++grain) {
            plugin->set(kSourceTypeParameters[osc],float(grain));plugin->process(ctx);
            plugin->set(kWavetableIdParameters[osc],42);plugin->process(ctx);
            check(plugin->getInt(kSourceTypeParameters[osc])==grain,"table selection preserves grain skin type");
            check(plugin->getInt(kOscillatorModeParameters[osc])==4,"grain skin does not invent a DSP implementation");
            const auto grainState=plugin->internalSaveState();
            plugin->set(kSourceTypeParameters[osc],0);plugin->process(ctx);
            check(plugin->internalLoadState(grainState.data(),grainState.size()),"grain skin state reloads");
            plugin->reset();plugin->process(ctx);
            check(plugin->getInt(kSourceTypeParameters[osc])==grain,"grain skin type survives project state restore");
        }
        plugin->set(kSourceTypeParameters[osc],0);plugin->process(ctx);
        check(plugin->getInt(kOscillatorModeParameters[osc])==5,"leaving grain restores the chosen oscillator waveform");
    }
    init(*plugin);plugin->process(ctx);plugin->set(kTI2FilterEnvelopeIndex,1);plugin->process(ctx);
    plugin->set(kFilterEnvParameters[0],1000);plugin->process(ctx);
    const int expectedAttack=int(std::lround(std::log2(1001.)*127/14));
    check(plugin->getInt(kRawFilterEnvParameters[0])==expectedAttack,"filter envelope time knob updates recovered raw attack control");
    plugin->set(kRawFilterEnvParameters[2],77);plugin->process(ctx);
    check(std::abs(plugin->get(kFilterEnvParameters[2])-77/1.27)<.01,"recovered filter sustain control updates the ordinary envelope editor");
    plugin->set(kTI2AmplitudeIndex,1);plugin->process(ctx);
    for(const bool filter:{false,true})for(size_t stage=0;stage<4;++stage) {
        const int normal=filter?kFilterEnvParameters[stage]:kAmpParameters[stage];
        const int raw=filter?kRawFilterEnvParameters[stage]:kRawAmpParameters[stage];
        plugin->set(normal,stage==2?25.f:float(1091+91*stage));plugin->set(raw,100);plugin->process(ctx);
        const double displayed=stage==2?100/1.27:std::exp2(1400./127)-1;
        check(plugin->getInt(raw)==100 && std::abs(plugin->get(normal)-displayed)<.02,"simultaneous ADSR edits display the raw program already used by DSP");
        plugin->process(ctx);
        check(std::abs(plugin->get(normal)-displayed)<.02,"simultaneous ADSR reconciliation remains stable on the next callback");
    }
    testClassicControls();
    testLegacyClassicControls();
    testCachedHostRefresh();
    std::cout<<"PASS: cached-host graphic refresh and notifications, all "<<offset<<" bindings, "<<kEditableParameters.size()<<" editable parameters, full ranges, macros, sample offsets, host blocks and resource failure/recovery\n";
}
