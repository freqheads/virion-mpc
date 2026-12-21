#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "../include/virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <cstring>

void check(bool ok,const char* message) {
    if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
int indexOf(const Virion& plugin,const char* id) {
    for(int i=0;i<plugin.numParams();++i)if(plugin.param(i).id==id)return i;
    std::exit(2);
}
double energy(const float* input,size_t count){double sum=0;for(size_t i=0;i<count;++i)sum+=input[i]*input[i];return sum;}
std::vector<uint8_t> parameterPrefixState(const Virion& plugin,int count) {
    std::vector<uint8_t> state{'M','P','C','P'};
    const auto u32=[&](uint32_t value){for(unsigned shift=0;shift<32;shift+=8)state.push_back(uint8_t(value>>shift));};
    const auto f32=[&](float value){uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));u32(bits);};
    u32(2);u32(uint32_t(count));
    for(int index=0;index<count;++index) {
        const auto& id=plugin.param(index).id;state.push_back(uint8_t(id.size()));state.insert(state.end(),id.begin(),id.end());
        f32(plugin.get(index));f32(plugin.getNormalised(index));
    }
    u32(0);return state;
}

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

void testFilterReadoutsAndOffset() {
    for(const double rate:{44100.,48000.}) {
        CachedHost host;AEffect effect{};effect.user=&host;
        auto plugin=std::make_unique<Virion>();
        for(const int index:kPatchParameters)plugin->set(index,plugin->param(index).def);
        plugin->set(indexOf(*plugin,"filter1Mode"),0);plugin->set(indexOf(*plugin,"filter2Mode"),0);
        for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
        effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
        plugin->prepare(rate,128);
        std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
        mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=rate;
        const auto step=[&](Virion& instance) {
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            instance.process(ctx);allocation_probe::trackAllocations=false;
            check(!allocation_probe::allocations,"filter readout and offset updates allocate nothing in process");
            check(instance.ready(),"filter patch remains audible at both host rates");
        };
        const auto near=[](double a,double b){return std::abs(a-b)<1e-5*std::max(1.,std::abs(b));};
        plugin->set(kFilterBaseCutoffParameters[0],1500);plugin->set(kFilterBaseCutoffParameters[1],2200);
        plugin->set(kFilterBaseQParameters[0],2);plugin->set(kFilterBaseQParameters[1],3);
        const float rawFirst=plugin->get(kFilterBaseCutoffParameters[0]),rawSecond=plugin->get(kFilterBaseCutoffParameters[1]);
        const float rawFirstQ=plugin->get(kFilterBaseQParameters[0]),rawSecondQ=plugin->get(kFilterBaseQParameters[1]);
        plugin->set(1,55);plugin->set(2,60);step(*plugin);
        const double brightness=std::exp2(.4);
        check(near(plugin->get(kFilterCutoffParameters[0]),1500*brightness)&&near(plugin->get(kFilterCutoffParameters[1]),2200*brightness),"static effective cutoff readouts include brightness independently");
        check(near(plugin->get(kFilterQParameters[0]),3)&&near(plugin->get(kFilterQParameters[1]),4),"static resonance readouts include the resonance macro");
        check(plugin->get(kFilterBaseCutoffParameters[0])==rawFirst&&plugin->get(kFilterBaseCutoffParameters[1])==rawSecond,"read-only displays do not edit stored base cutoffs");
        plugin->set(kFilterCutoffLinkIndex,1);plugin->set(kFilterGraphOffsetIndex,12);step(*plugin);
        check(near(plugin->get(kFilterOffsetIndex),12),"legal offset control edits the retained native offset");
        check(near(plugin->get(kFilterCutoffParameters[0]),1500*brightness)&&near(plugin->get(kFilterCutoffParameters[1]),3000*brightness),"linked filter readout uses the first cutoff and octave offset");
        check(plugin->get(kFilterBaseCutoffParameters[0])==rawFirst&&plugin->get(kFilterBaseCutoffParameters[1])==rawSecond,"offset edits preserve both raw cutoffs");
        check(plugin->get(kFilterBaseQParameters[0])==rawFirstQ&&plugin->get(kFilterBaseQParameters[1])==rawSecondQ,"offset edits preserve both stored resonance values");
        plugin->set(kFilterBaseCutoffParameters[0],18000);plugin->set(1,100);plugin->set(2,100);
        plugin->set(kFilterBaseQParameters[1],8);plugin->set(kFilterGraphOffsetIndex,-12);step(*plugin);
        check(near(plugin->get(kFilterCutoffParameters[0]),rate*.45)&&near(plugin->get(kFilterCutoffParameters[1]),rate*.225),"linked readout applies the first filter clamp before the offset, as the engine does");
        check(plugin->get(kFilterQParameters[1])==10,"effective resonance readout shows the audible clamp");
        plugin->set(kFilterBaseCutoffParameters[0],1500);plugin->set(kFilterBaseQParameters[1],3);
        plugin->set(1,55);plugin->set(2,60);plugin->set(kFilterOffsetIndex,96);step(*plugin);
        for(int block=0;block<3;++block)step(*plugin);
        check(plugin->param(kFilterOffsetIndex).min==-96&&plugin->param(kFilterOffsetIndex).max==96,"legacy offset parameter keeps its published normalized range");
        check(plugin->param(kFilterGraphOffsetIndex).min==-64&&plugin->param(kFilterGraphOffsetIndex).max==63,"new offset control exposes only its audible range");
        check(plugin->get(kFilterOffsetIndex)==96&&plugin->get(kFilterGraphOffsetIndex)==63,"displaying a legacy offset does not rewrite its canonical value");
        bool published=false;
        for(int block=0;block<300&&!published;++block) {
            step(*plugin);std::this_thread::sleep_for(std::chrono::milliseconds(5));published=true;
            for(const int index:{kFilterCutoffParameters[0],kFilterCutoffParameters[1],kFilterQParameters[0],kFilterQParameters[1],kFilterGraphOffsetIndex})
                published=published&&host.values[size_t(index)].load()==plugin->getNormalised(index);
        }
        check(published,"effective filter readouts reach the cached MPC host through notifications");
        check(host.audioCallbacks.load()==0,"filter readout notifications stay off the audio thread");
        const auto canonical=plugin->audiblePatch();
        const float effectiveFirst=plugin->get(kFilterCutoffParameters[0]),effectiveSecond=plugin->get(kFilterCutoffParameters[1]);
        plugin->set(kFilterGraphOffsetIndex,-64);
        const auto stale=plugin->internalSaveState();
        const auto oldState=parameterPrefixState(*plugin,kParamCount-1);
        auto restored=std::make_unique<Virion>();
        check(restored->internalLoadState(stale.data(),stale.size()),"state with a stale offset UI value loads");
        restored->prepare(rate,128);step(*restored);
        check(virion::samePatch(canonical,restored->audiblePatch())&&restored->get(kFilterOffsetIndex)==96,"restoring offset UI state preserves the canonical patch and legacy offset");
        check(restored->get(kFilterGraphOffsetIndex)==63&&near(restored->get(kFilterCutoffParameters[0]),effectiveFirst)&&near(restored->get(kFilterCutoffParameters[1]),effectiveSecond),"restored offset and readouts rebuild from canonical controls");
        auto legacy=std::make_unique<Virion>();
        check(legacy->internalLoadState(oldState.data(),oldState.size()),"older state without the offset alias loads");
        legacy->prepare(rate,128);step(*legacy);
        check(virion::samePatch(canonical,legacy->audiblePatch())&&legacy->get(kFilterOffsetIndex)==96&&legacy->get(kFilterGraphOffsetIndex)==63,"older state derives the legal UI offset without changing its canonical carrier");
        restored->set(kFilterGraphOffsetIndex,-12);step(*restored);
        check(near(restored->get(kFilterOffsetIndex),-12)&&near(restored->get(kFilterCutoffParameters[1]),750*brightness),"explicit legal offset edits replace the old carrier and update linked filter readouts");
    }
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
    load(3);
    for(const int parameter:kSourceShapeParameters)plugin->setNormalised(parameter,.6905f);
    plugin->process(ctx);
    std::array<float,kParamCount> legacyNormals{};
    for(int index=0;index<kParamCount;++index)legacyNormals[size_t(index)]=plugin->getNormalised(index);
    const auto legacyPatch=plugin->audiblePatch();const auto legacyState=plugin->internalSaveState();
    check(plugin->internalLoadState(legacyState.data(),legacyState.size()),"valid noncanonical normalized legacy choices reload");
    plugin->reset();plugin->process(ctx);plugin->process(ctx);
    for(int index=0;index<kParamCount;++index)if(plugin->param(index).id.rfind("visual.",0)!=0)
        check(plugin->getNormalised(index)==legacyNormals[size_t(index)],"legacy choice state retains every nonvisual normalized value exactly");
    check(samePatch(legacyPatch,plugin->audiblePatch()),"preserving legacy normalized choice bits does not alter the audible patch");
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

void testOscillatorTypes() {
    using namespace virion;
    auto plugin=std::make_unique<Virion>();
    // Freeze the IDs and float range/default/skew bits of the complete
    // pre-selector schema, including the normalized four-choice aliases.
    uint64_t fingerprint=14695981039346656037ULL;
    const auto byte=[&](uint8_t value){fingerprint=(fingerprint^value)*1099511628211ULL;};
    for(int index=0;index<4351;++index) {
        const auto& p=plugin->param(index);
        for(unsigned char value:p.id)byte(value);byte(0);
        for(float value:{p.min,p.max,p.def,p.skew}) {
            uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
            for(unsigned shift=0;shift<32;shift+=8)byte(uint8_t(bits>>shift));
        }
    }
    check(fingerprint==0xbe5482f7cc38e53fULL,"all original 4351 parameter IDs, ranges, defaults and skews remain stable");
    for(int index=4351;index<4363;++index) {
        const auto& p=plugin->param(index);
        for(unsigned char value:p.id)byte(value);byte(0);
        for(float value:{p.min,p.max,p.def,p.skew}) {
            uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
            for(unsigned shift=0;shift<32;shift+=8)byte(uint8_t(bits>>shift));
        }
    }
    check(fingerprint==0x03491151d652eecdULL,"all 4363 pre-FM parameter IDs, ranges, defaults and skews remain stable");
    for(int index=4363;index<4366;++index) {
        const auto& p=plugin->param(index);
        for(unsigned char value:p.id)byte(value);byte(0);
        for(float value:{p.min,p.max,p.def,p.skew}) {
            uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
            for(unsigned shift=0;shift<32;shift+=8)byte(uint8_t(bits>>shift));
        }
    }
    check(fingerprint==0xdd06b525a2cfb98fULL,"all 4366 pre-retention parameter IDs, ranges, defaults and skews remain stable");
    const std::array<const char*,8> labels{{"Classic","Hypersaw","Wavetable","Wavetable PWM","Simple Grain Table","Complex Grain Table","Simple Formant Table","Complex Formant Table"}};
    for(size_t osc=0;osc<3;++osc) {
        check(kOscillatorTypeParameters[osc]>=4351,"eight-type selector is appended after every existing parameter");
        const auto& p=plugin->param(kOscillatorTypeParameters[osc]);
        check(p.choices.size()==labels.size() && !p.automatable,"visible oscillator types are explicit frontend aliases");
        for(size_t type=0;type<labels.size();++type)check(p.choices[type]==labels[type],"oscillator type names and order match the native family list");
        const auto& legacy=plugin->param(kSourceTypeParameters[osc]);
        check(legacy.min==0 && legacy.max==3 && legacy.choices.size()==4,"legacy source type keeps its four-choice stored range");
        for(int type=0;type<4;++type)check(std::abs(legacy.toNormalised(float(type))-float(type)/3)<1e-7,"legacy type normalized positions remain unchanged");
    }
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    const auto requested=[&] {
        std::array<float,kParamCount> values{};
        for(const int index:kPatchParameters)values[size_t(index)]=plugin->get(index);
        return Virion::makePatch(values);
    };
    const auto load=[&](const Patch& patch) {
        const auto values=valuesForPatch(patch);
        for(int index=0;index<kParamCount;++index)plugin->set(index,values[size_t(index)]);
        plugin->prepare(48000,128);plugin->process(ctx);
    };
    const auto modeOf=[](const Patch& p,size_t osc){return osc==0?p.oscillator1:osc==1?p.oscillator2:p.oscillator3;};
    Patch base;base.filter1Mode=base.filter2Mode=FilterMode::bypass;base.oscillator3Level=.1;
    for(size_t osc=0;osc<3;++osc)for(int type=0;type<8;++type) {
        auto retained=base;
        retained.ti2HyperSaw[osc]=retained.ti2WavePWM[osc]=true;retained.ti2GrainMode[osc]=7;
        load(retained);
        const auto before=requested();plugin->process(ctx);
        check(samePatch(before,requested()),"deriving an imported algorithm label never changes retained native metadata");
        plugin->set(kOscillatorTypeParameters[osc],float(type));plugin->process(ctx);
        const auto changed=requested();
        check(modeOf(changed,osc)==(type==0?Waveform::classic:type==1?Waveform::saw:Waveform::wavetable),"all eight type choices select their real native waveform engine");
        check(changed.ti2HyperSaw[osc]==(type==1) && changed.ti2WavePWM[osc]==(type==3) && changed.ti2GrainMode[osc]==(type>=4?type:0),"explicit type selection clears conflicting source algorithms");
        check(plugin->getInt(kOscillatorTypeParameters[osc])==type,"selected algorithm remains stable after internal alias publication");
        check(plugin->getBool(kOscillatorNativeRequiredParameters[osc])==(type==1 || type>=3),"explicit native resource requirement is saved per source");
        const unsigned mask=type>=3?1u<<osc:0;
        check(plugin->sourcePhaseRoutingMask()==mask,"new native phase routing is scoped to the selected PWM/grain source");
        check(!changed.ti2WavePhase && !changed.ti2WaveBootstrap,"type selection preserves both global phase and bootstrap policies");
        for(size_t other=0;other<3;++other)if(other!=osc)
            check(modeOf(changed,other)==modeOf(before,other) && changed.ti2HyperSaw[other]==before.ti2HyperSaw[other] && changed.ti2WavePWM[other]==before.ti2WavePWM[other] && changed.ti2GrainMode[other]==before.ti2GrainMode[other],"type selection preserves the other sources' native algorithms");
        if(!plugin->nativeOscillatorsReady() && (type==1 || type>=3))check(!plugin->ready(),"explicit native algorithms require resources instead of silently using a fallback");
        if(plugin->ready())check(modeOf(plugin->audiblePatch(),osc)==modeOf(changed,osc),"accepted type choice reaches the audible native engine");
        const auto saved=plugin->internalSaveState();
        check(plugin->internalLoadState(saved.data(),saved.size()),"eight-type source state reloads");plugin->reset();plugin->process(ctx);
        check(samePatch(changed,requested()) && plugin->getInt(kOscillatorTypeParameters[osc])==type,"source algorithm and native metadata survive state restoration");
        check(plugin->sourcePhaseRoutingMask()==mask && plugin->getBool(kOscillatorNativeRequiredParameters[osc])==(type==1 || type>=3),"restored source state retains its scoped native routing requirement");
    }
    // Canonical advanced controls use the existing serialized fields directly.
    load(base);
    for(size_t osc=0;osc<3;++osc) {
        plugin->set(kHyperDensityParameters[osc],87);plugin->set(kHyperSpreadParameters[osc],73);plugin->set(kHyperSyncParameters[osc],19);
        plugin->set(kWavePWMWidthParameters[osc],91);plugin->set(kWavePWMDetuneParameters[osc],57);
        plugin->set(kGrainShiftParameters[osc],68);plugin->set(kGrainSpreadParameters[osc],39);plugin->set(kGrainDetuneParameters[osc],25);
        plugin->set(kWavetablePositionParameters[osc],37);plugin->process(ctx);
        const auto edited=requested();
        check(edited.hyperDensity[osc]==87 && edited.hyperSpread[osc]==73 && edited.hyperSync[osc]==19,"HyperSaw controls bind existing density/spread/sync fields");
        check(edited.ti2WavePWMWidth[osc]==91 && edited.ti2WavePWMDetune[osc]==57,"Wave PWM controls bind existing width/detune fields");
        check(edited.ti2GrainShift[osc]==68 && edited.ti2GrainSpread[osc]==39 && edited.ti2GrainDetune[osc]==25 && std::abs(edited.wavetablePositions[osc]-.37)<1e-6,"grain/formant controls bind canonical index/shift/spread/detune fields");
        check(!plugin->param(kGrainShiftParameters[osc]).automatable && !plugin->param(kWavePWMWidthParameters[osc]).automatable && !plugin->param(kHyperDensityParameters[osc]).automatable,"exposing advanced controls does not expose raw metadata automation");
    }
    for(int program:{0,17,100,255}) {
        plugin->setProgram(program);const auto stored=requested();plugin->reset();plugin->process(ctx);
        check(samePatch(stored,requested()),"loading imported programs derives new aliases without rewriting their native fields");
        for(size_t osc=0;osc<3;++osc) {
            const auto values=valuesForPatch(stored);
            check(plugin->getInt(kOscillatorTypeParameters[osc])==int(values[size_t(kOscillatorTypeParameters[osc])]),"program aliases derive from its existing native type flags");
            check(!plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"factory programs preserve legacy native resource policy");
        }
    }
    // Recreate a genuine old chunk with no new selector/provenance IDs.
    load(base);const auto oldPatch=requested();
    const auto old=parameterPrefixState(*plugin,4351);
    plugin->set(kOscillatorTypeParameters[0],3);plugin->process(ctx);
    check(plugin->getBool(kOscillatorNativeRequiredParameters[0]),"old-chunk fixture begins with an explicit native selection");
    check(plugin->internalLoadState(old.data(),old.size()),"4351-parameter legacy chunk remains readable");plugin->reset();plugin->process(ctx);
    check(samePatch(oldPatch,requested()) && !plugin->getBool(kOscillatorNativeRequiredParameters[0]) && plugin->sourcePhaseRoutingMask()==0,"legacy chunks cannot inherit a later native requirement or per-source routing mask");
}

void testWavetableControls() {
    using namespace virion;
    auto plugin=std::make_unique<Virion>();
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    const auto requested=[&] {
        std::array<float,kParamCount> values{};
        for(const int index:kPatchParameters)values[size_t(index)]=plugin->get(index);
        return Virion::makePatch(values);
    };
    Patch base;base.oscillator1=base.oscillator2=base.oscillator3=Waveform::wavetable;base.oscillator3Level=.1;
    base.filter1Mode=base.filter2Mode=FilterMode::bypass;base.wavetableSharpness={17,38,79};base.ti2WaveFmMode=76;
    const auto load=[&] {
        const auto values=valuesForPatch(base);
        for(int index=0;index<kParamCount;++index)plugin->set(index,values[size_t(index)]);
        plugin->prepare(48000,128);plugin->process(ctx);
    };
    load();
    check(kWavetableFMModeUIIndex>=4363 && plugin->param(kWavetableFMModeUIIndex).choices==std::vector<std::string>{"Frequency","Phase"},"wavetable FM mode appends a two-choice frontend alias");
    check(plugin->param(kTI2WaveFMModeIndex).min==0 && plugin->param(kTI2WaveFMModeIndex).max==127,"legacy raw FM mode keeps its complete stored range");
    check(plugin->getInt(kWavetableFMModeUIIndex)==1 && plugin->getInt(kTI2WaveFMModeIndex)==76,"loaded raw FM metadata derives a Phase label without canonical rewrites");
    const auto before=requested();plugin->process(ctx);plugin->process(ctx);
    check(samePatch(before,requested()) && plugin->sourcePhaseRoutingMask()==0,"loaded Interpolation/FM values retain the existing wavetable backend");
    for(size_t osc=0;osc<3;++osc)check(!plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"derived native control displays do not opt loaded sources into native playback");
    for(size_t osc=0;osc<3;++osc) {
        load();plugin->set(kWavetableSharpnessParameters[osc],83);plugin->process(ctx);
        check(requested().wavetableSharpness[osc]==83,"Interpolation edits reach the canonical native index sharpness field");
        check(plugin->sourcePhaseRoutingMask()==(1u<<osc),"Interpolation enables only its ordinary wavetable source's native phase path");
        for(size_t other=0;other<3;++other)check(plugin->getBool(kOscillatorNativeRequiredParameters[other])==(other==osc),"Interpolation preserves every other source's backend policy");
        check(!requested().ti2WavePhase && !requested().ti2WaveBootstrap,"Interpolation does not change global phase/bootstrap flags");
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
        check(plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"reselecting an edited wavetable preserves its audible native controls");
        for(const int away:{0,1}) {
            plugin->set(kOscillatorTypeParameters[osc],float(away));plugin->process(ctx);
            check(requested().wavetableSharpness[osc]==83,"inactive wavetable Interpolation retains its stored value");
            plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
            check(plugin->getBool(kOscillatorNativeRequiredParameters[osc]) && plugin->sourcePhaseRoutingMask()==(1u<<osc),"returning from Classic/HyperSaw restores the edited wavetable's native control behavior");
        }
        plugin->set(kOscillatorTypeParameters[osc],0);plugin->process(ctx);
        plugin->setNormalised(kWavetableNativeOptInParameters[osc],.8f);plugin->process(ctx);
        const float optInNormal=plugin->getNormalised(kWavetableNativeOptInParameters[osc]);
        const auto inactive=plugin->internalSaveState();
        check(plugin->internalLoadState(inactive.data(),inactive.size()),"inactive wavetable opt-in state reloads");plugin->reset();plugin->process(ctx);
        check(plugin->getNormalised(kWavetableNativeOptInParameters[osc])==optInNormal && !plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"inactive saved opt-in preserves exact normalized bits without enabling the current Classic source");
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
        check(plugin->getBool(kOscillatorNativeRequiredParameters[osc]) && plugin->sourcePhaseRoutingMask()==(1u<<osc),"restoring an inactive wavetable opt-in re-enables its native controls when selected");
        const auto saved=plugin->internalSaveState();const auto edited=requested();
        check(plugin->internalLoadState(saved.data(),saved.size()),"edited Interpolation state reloads");plugin->reset();plugin->process(ctx);
        check(samePatch(edited,requested()) && plugin->sourcePhaseRoutingMask()==(1u<<osc),"state restore preserves an explicitly edited wavetable's native routing");
    }
    load();plugin->set(kTI2WaveFMAmountIndex,91);plugin->process(ctx);
    check(requested().ti2WaveFmAmount==91 && plugin->getBool(kOscillatorNativeRequiredParameters[1]) && plugin->sourcePhaseRoutingMask()==2,"FM Amount reaches its native field and enables only OSC2's native phase path");
    check(!plugin->getBool(kOscillatorNativeRequiredParameters[0]) && !plugin->getBool(kOscillatorNativeRequiredParameters[2]),"OSC2 FM does not enable the other source backends");
    plugin->set(kOscillatorTypeParameters[1],0);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],2);plugin->process(ctx);
    check(requested().ti2WaveFmAmount==91 && plugin->sourcePhaseRoutingMask()==2,"returning to wavetable restores the saved native FM Amount behavior");
    load();plugin->setNormalised(kWavetableFMModeUIIndex,.8f);plugin->process(ctx);
    check(requested().ti2WaveFmMode==1 && plugin->sourcePhaseRoutingMask()==2,"Phase mode selects native raw mode1 and enables OSC2");
    const float modeNormal=plugin->getNormalised(kWavetableFMModeUIIndex);const auto phaseState=plugin->internalSaveState();
    check(plugin->internalLoadState(phaseState.data(),phaseState.size()),"FM mode state reloads");plugin->reset();plugin->process(ctx);
    check(plugin->getNormalised(kWavetableFMModeUIIndex)==modeNormal && plugin->sourcePhaseRoutingMask()==2,"valid noncanonical FM mode normalization and native routing restore exactly");
    plugin->set(kWavetableFMModeUIIndex,0);plugin->process(ctx);
    check(requested().ti2WaveFmMode==0,"Frequency mode selects native raw mode0");
    plugin->set(kOscillatorTypeParameters[1],1);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],2);plugin->process(ctx);
    check(requested().ti2WaveFmMode==0 && plugin->sourcePhaseRoutingMask()==2,"returning from HyperSaw retains native FM mode behavior");
    load();plugin->set(kTI2WaveFMModeIndex,127);plugin->process(ctx);
    check(plugin->getInt(kWavetableFMModeUIIndex)==1 && plugin->getInt(kTI2WaveFMModeIndex)==127 && plugin->sourcePhaseRoutingMask()==0,"legacy raw FM clients retain their metadata/backend policy while the display derives Phase");
    load();plugin->set(kOscillatorTypeParameters[1],3);plugin->process(ctx);
    plugin->set(kTI2WaveFMAmountIndex,91);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],0);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],2);plugin->process(ctx);
    check(plugin->getBool(kWavetableNativeOptInParameters[1]) && plugin->sourcePhaseRoutingMask()==2,"shared native table controls edited in PWM remain audible when returning to ordinary wavetable");
    for(const int count:{4363,4366}) {
        load();plugin->set(kWavetableSharpnessParameters[0],83);plugin->process(ctx);
        plugin->setNormalised(kSourceTypeParameters[0],.45f);
        plugin->setNormalised(kWavetableFMModeUIIndex,.8f);
        std::vector<float> normals(size_t(count),0);
        for(int index=0;index<count;++index)normals[size_t(index)]=plugin->getNormalised(index);
        const auto oldNative=parameterPrefixState(*plugin,count);
        plugin->set(kOscillatorTypeParameters[0],0);plugin->process(ctx);
        check(plugin->internalLoadState(oldNative.data(),oldNative.size()),"pre-retention native wavetable chunk reloads");plugin->reset();plugin->process(ctx);
        for(int index=0;index<count;++index)if(plugin->param(index).id.rfind("visual.",0)!=0)
            check(plugin->getNormalised(index)==normals[size_t(index)],"old 4363/4366 chunks retain every stored nonvisual normalized value during opt-in migration");
        check(plugin->getBool(kWavetableNativeOptInParameters[0]) && plugin->sourcePhaseRoutingMask()==1,"old active native wavetable requirement migrates into its saved opt-in");
        plugin->set(kOscillatorTypeParameters[0],0);plugin->process(ctx);
        plugin->set(kOscillatorTypeParameters[0],2);plugin->process(ctx);
        check(plugin->sourcePhaseRoutingMask()==1,"migrated native wavetable controls survive a later type switch");
        for(const int oldType:{0,1,3}) {
            load();plugin->set(kOscillatorTypeParameters[0],float(oldType));plugin->process(ctx);
            const auto oldOther=parameterPrefixState(*plugin,count);
            plugin->set(kOscillatorTypeParameters[0],2);plugin->process(ctx);
            plugin->set(kWavetableSharpnessParameters[0],83);plugin->process(ctx);
            check(plugin->getBool(kWavetableNativeOptInParameters[0]),"old-chunk test starts with a newer saved wavetable opt-in");
            check(plugin->internalLoadState(oldOther.data(),oldOther.size()),"old non-wavetable chunk reloads");plugin->reset();plugin->process(ctx);
            check(!plugin->getBool(kWavetableNativeOptInParameters[0]),"old other-source chunks clear newer stale wavetable opt-in history");
            plugin->set(kOscillatorTypeParameters[0],2);plugin->process(ctx);
            check(!plugin->getBool(kOscillatorNativeRequiredParameters[0]) && plugin->sourcePhaseRoutingMask()==0,"fresh wavetable selection after old other-source chunks retains its original fallback policy");
        }
    }
}

void testSourcePhaseRouting(const virion::ti2::WaveLibrary& library,const virion::ti2::OscillatorTables& tables) {
    using namespace virion;
    using Audio=std::array<std::vector<float>,2>;
    unsigned identity=0;while(identity<100 && !library.has(identity))++identity;
    check(identity<100 && tables.hasGrain,"source-routing fixture supplies decoded waves and grain kernels");
    unsigned multiIdentity=0;while(multiIdentity<100 && library.waves[multiIdentity].frames<2)++multiIdentity;
    check(multiIdentity<100,"Interpolation fixture contains a multi-frame decoded wave");
    const auto render=[&](unsigned selected,unsigned audible,int type,unsigned mask,int interpolation=-1,unsigned fmAmount=0,unsigned fmMode=0) {
        auto engine=std::make_unique<Engine>();
        check(engine->sourcePhaseRoutingMask()==0,"source phase routing defaults to zero on every Engine instance");
        check(engine->setTI2Waves(library) && engine->setTI2OscillatorTables(tables),"source routing installs decoded wave and oscillator resources");
        Patch p;p.oscillator1=p.oscillator2=Waveform::wavetable;p.oscillatorMix=audible?1:0;p.detuneCents=0;
        const auto wave=uint8_t(interpolation>=0?multiIdentity:identity);
        p.wavetableIds={wave,wave,0};p.wavetablePositions={.25,.25,0};
        p.wavetableSharpness[selected]=uint8_t(std::max(interpolation,0));
        p.ti2WaveFmAmount=uint8_t(fmAmount);p.ti2WaveFmMode=uint8_t(fmMode);
        p.ti2OscInitPhase=1;p.amplitude={0,0,1,0};p.gain=.02;
        p.filter1Mode=p.filter2Mode=FilterMode::bypass;
        if(type==3){p.ti2WavePWM[selected]=true;p.ti2WavePWMWidth[selected]=96;p.ti2WavePWMDetune[selected]=32;}
        if(type>=4){p.ti2GrainMode[selected]=uint8_t(type);p.ti2GrainShift[selected]=64;p.ti2GrainSpread[selected]=64;p.ti2GrainDetune[selected]=32;}
        check(engine->setPatch(p),"source-specific native selection binds without a global phase flag");
        engine->prepare(48000);engine->setSourcePhaseRoutingMask(mask|8u);
        check(engine->sourcePhaseRoutingMask()==(mask&7u),"source routing masks only the three source bits");
        check(!engine->patch().ti2WavePhase && !engine->patch().ti2WaveBootstrap,"source routing does not rewrite canonical phase/bootstrap policies");
        engine->noteOn(69,100);Audio audio{{std::vector<float>(4096),std::vector<float>(4096)}};
        engine->render(audio[0].data(),audio[1].data(),audio[0].size());return audio;
    };
    const auto delta=[](const Audio& a,const Audio& b) {
        double result=0;
        for(size_t channel=0;channel<a.size();++channel)for(size_t frame=0;frame<a[channel].size();++frame)
            result=std::max(result,std::abs(double(a[channel][frame])-b[channel][frame]));
        return result;
    };
    for(unsigned selected=0;selected<2;++selected) {
        const auto other=render(selected,1-selected,2,0);
        const auto baseline=render(selected,selected,2,0);
        for(int type=3;type<8;++type) {
            check(delta(other,render(selected,1-selected,type,1u<<selected))<1e-12,"native PWM/grain routing preserves the untouched fixed-phase wavetable source");
            const auto native=render(selected,selected,type,1u<<selected);
            check(delta(baseline,native)>1e-5 && energy(native[0].data(),native[0].size())>0,"selected PWM/grain flags reach their native audible kernels without global phase activation");
        }
        const auto soft=render(selected,selected,2,1u<<selected,0);
        check(delta(soft,render(selected,selected,2,1u<<selected,127))>1e-6,"Interpolation raw sharpness changes native wavetable frame blending audibly");
        check(delta(render(selected,1-selected,2,1u<<selected,0),render(selected,1-selected,2,1u<<selected,127))<1e-12,"Interpolation preserves the other wavetable source's audio");
    }
    const auto noFM=render(1,1,2,2,-1,0,0),frequencyFM=render(1,1,2,2,-1,73,0),phaseFM=render(1,1,2,2,-1,73,1);
    check(delta(noFM,frequencyFM)>1e-5 && delta(noFM,phaseFM)>1e-5 && delta(frequencyFM,phaseFM)>1e-5,"native FM Amount and Frequency/Phase modes produce distinct OSC2 audio");
    const auto source=render(1,0,2,2,-1,0,0);
    check(delta(source,render(1,0,2,2,-1,73,0))<1e-12 && delta(source,render(1,0,2,2,-1,73,1))<1e-12,"OSC2 FM preserves the source oscillator's audio");
}

void testAuthoredSourcePhaseRouting() {
    // Authored functional fixtures exercise native consumers without private
    // table dependencies. The same comparisons can also use the real resource
    // pair passed as argv[1:3] to this executable.
    virion::ti2::WaveLibrary library;
    for(unsigned j=0;j<library.indexSharpness.size();++j)library.indexSharpness[j]=int32_t(32768u*(j+1));
    auto& w=library.waves[1];w.frames=2;w.stride=5;w.bands.push_back({0x7fffff,2,2,false});
    w.samples={-4194304,0,4194304,0,-4194304,4194304,0,-4194304,0,4194304};
    auto tables=std::make_unique<virion::ti2::OscillatorTables>();tables->rateOffset=0x18b4ec;tables->hasGrain=tables->hasPitchWarp=true;
    tables->grainProfile={-0x220000,-0x40000,0x80000,0x300000};
    for(unsigned j=0;j<129;++j)tables->grainWindow[j]=int32_t(std::min(8388607u,(j<=64?j:128-j)*131072u));
    for(unsigned j=0;j<13;++j)tables->pitchWarp[j]=int32_t(j*65536u);
    for(unsigned j=0;j<65;++j)tables->exponential[j]=int32_t(std::min(8388607.0,std::round(std::exp2(double(j)/64-1)*8388608.0)));
    tables->distribution.fill(0x400000);
    for(unsigned j=19;j<28;++j)tables->distribution[j]=0x7fffff;
    for(unsigned j=0;j<5;++j)tables->density[j]=int32_t(std::min(8388607u,j*2097152u));
    for(unsigned j=0;j<33;++j)tables->spread[j]=int32_t(std::min(8388607u,j*262144u));
    for(unsigned j=0;j<128;++j)tables->impulse[j]=0x7fffff;
    check(library.valid() && tables->valid(),"authored source-routing resources satisfy native loader invariants");
    testSourcePhaseRouting(library,*tables);
}

void testPartialNativeSelection() {
    using namespace virion;
    auto library=std::make_unique<ti2::WaveLibrary>();std::ifstream input(mpc::contentPath("ti2-waves.t2w"));
    check(ti2::loadWaveLibrary(input,*library),"partial native-wave fixture loads");
    unsigned missing=0;while(missing<100 && library->has(missing))++missing;
    check(missing<100,"partial native-wave fixture omits at least one identity");
    auto plugin=std::make_unique<Virion>();check(plugin->nativeOscillatorsReady(),"partial but valid native resource pair installs");
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    for(size_t osc=0;osc<3;++osc) {
        Patch p;p.filter1Mode=p.filter2Mode=FilterMode::bypass;p.oscillator3Level=.1;
        p.wavetableIds[osc]=uint8_t(missing);
        const auto values=valuesForPatch(p);
        for(int index=0;index<kParamCount;++index)plugin->set(index,values[size_t(index)]);
        plugin->prepare(48000,128);plugin->process(ctx);
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
        check(plugin->ready(),"ordinary wavetable may use the fixture's sampled fallback for a missing decoded identity");
        const auto checkMissing=[&] {
            check(!plugin->ready(),"editing native wavetable controls rejects a missing decoded identity instead of ignoring the edit");
            std::string text;check(plugin->formatValue(kResourceStatusIndex,plugin->get(kResourceStatusIndex),text) && text=="MISSING NATIVE OSCILLATOR TABLES","edited wavetable identifies its missing native resource honestly");
        };
        const auto fallback=[&] {
            for(int index=0;index<kParamCount;++index)plugin->set(index,values[size_t(index)]);
            plugin->prepare(48000,128);plugin->process(ctx);
            plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
            check(plugin->ready() && !plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"fresh ordinary wavetable selection retains the sampled fallback policy");
        };
        plugin->set(kWavetableSharpnessParameters[osc],83);plugin->process(ctx);checkMissing();
        plugin->set(kOscillatorTypeParameters[osc],0);plugin->process(ctx);
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);checkMissing();
        fallback();
        if(osc==1) {
            plugin->set(kTI2WaveFMAmountIndex,73);plugin->process(ctx);checkMissing();fallback();
            plugin->set(kWavetableFMModeUIIndex,1);plugin->process(ctx);checkMissing();fallback();
        }
        for(int type=3;type<8;++type) {
            plugin->set(kOscillatorTypeParameters[osc],float(type));plugin->process(ctx);
            check(!plugin->ready(),"explicit PWM/grain/formant rejects missing decoded identity even with sampled fallback");
            // resource.status keeps its original stored 0..1 range; the
            // formatter reads the actual internal error code.
            std::string text;check(plugin->formatValue(kResourceStatusIndex,plugin->get(kResourceStatusIndex),text) && text=="MISSING NATIVE OSCILLATOR TABLES","missing decoded native identity is identified honestly");
        }
    }
}

int main(int argc,char** argv) {
    if(argc==2 && std::string(argv[1])=="--missing-native-wave"){testPartialNativeSelection();return 0;}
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
    testFilterReadoutsAndOffset();
    testClassicControls();
    testLegacyClassicControls();
    testOscillatorTypes();
    testWavetableControls();
    testAuthoredSourcePhaseRouting();
    if(argc==3) {
        auto library=std::make_unique<virion::ti2::WaveLibrary>();auto tables=std::make_unique<virion::ti2::OscillatorTables>();
        std::ifstream waveInput(argv[1]),tableInput(argv[2]);
        check(virion::ti2::loadWaveLibrary(waveInput,*library) && virion::ti2::loadOscillatorTables(tableInput,*tables),"optional actual source-routing resources load");
        testSourcePhaseRouting(*library,*tables);
    }
    testCachedHostRefresh();
    std::cout<<"PASS: cached-host graphic refresh and notifications, all "<<offset<<" bindings, "<<kEditableParameters.size()<<" editable parameters, full ranges, macros, sample offsets, host blocks and resource failure/recovery\n";
}
