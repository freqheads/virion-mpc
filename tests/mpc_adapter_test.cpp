#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "../include/virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <iterator>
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

void loadPatchFixture(Virion& plugin,const std::vector<float>& values) {
    // These loops model state input, including inert page/proxy command fields.
    Virion::ChoiceRestoreScope scope(plugin);
    for(int index=0;index<kParamCount;++index)plugin.set(index,values[size_t(index)]);
}

// Model the MPC's cached parameter values: changes are visible only after the
// plugin sends a VST host callback. Reading get() directly would miss this bug.
struct CachedHost {
    std::array<std::atomic<float>,kParamCount> values{};
    std::array<std::atomic<unsigned>,kParamCount> parameterNotifications{};
    std::array<std::atomic<unsigned>,kParamCount> parameterCallbacks{};
    std::atomic<int> notifications{0},notificationCallbacks{0},graphCallbacks{0},audioCallbacks{0},rebuilds{0},equalUpdatesDropped{0};
    std::atomic<bool> echoQLinkProxies{false};
    std::atomic<int> switchPageOnProxy{-1},raceProxyInput{-1};
    std::atomic<float> raceProxyValue{0};
    std::atomic<int> queueDuringCallback{-1},queueCallbackTrigger{-1};
    std::atomic<int> overwriteAfterCallback{-1},callbackOverwrites{0};
    std::atomic<float> overwriteWhenValue{0},overwriteWithValue{0},overwrittenPayload{0};
    std::atomic<uint64_t> callbackTick{~uint64_t(0)};
    std::atomic<int> tickNotifications{0},maxTickNotifications{0};
    // Bounded host-policy probe: 1 echoes changed cache values, 2 echoes every
    // cursor/page notification before equal-value cache suppression.
    std::atomic<int> choiceEchoMode{0},choiceEchoCursor{-1},choiceEchoPage{-1};
    std::atomic<uint64_t> choiceEchoStart{0},choiceEchoThrough{0};
    std::array<std::atomic<unsigned>,6> choiceEchoTicks{};
    std::thread::id audioThread=std::this_thread::get_id();
    inline static const auto graphParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:virion_native_graph::parameters())result[size_t(index)]=true;
        return result;
    }();
    static VstIntPtr callback(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr,void*,float value) {
        auto& host=*static_cast<CachedHost*>(effect->user);
        if(opcode==audioMasterAutomate && index>=0 && index<kParamCount) {
            host.notificationCallbacks.fetch_add(1);
            host.parameterCallbacks[size_t(index)].fetch_add(1);
            if(graphParameters[size_t(index)])host.graphCallbacks.fetch_add(1);
            auto* plugin=static_cast<Virion*>(effect->object);
            const auto tick=plugin->visualWorkerTick();
            if(host.callbackTick.exchange(tick)!=tick)host.tickNotifications.store(0);
            const int burst=host.tickNotifications.fetch_add(1)+1;
            int largest=host.maxTickNotifications.load();
            while(largest<burst && !host.maxTickNotifications.compare_exchange_weak(largest,burst)){}
            if(std::this_thread::get_id()==host.audioThread)host.audioCallbacks.fetch_add(1);
            const int echo=host.choiceEchoMode.load();
            const auto echoStart=host.choiceEchoStart.load();
            if(echo && (index==host.choiceEchoCursor.load() || index==host.choiceEchoPage.load()) &&
               tick>=echoStart && tick<=host.choiceEchoThrough.load() &&
               (echo==2 || host.values[size_t(index)].load()!=value)) {
                host.choiceEchoTicks[size_t(tick-echoStart)].fetch_add(1);
                plugin->setNormalised(index,value);
            }
            if(host.echoQLinkProxies.load() && std::find(kUIQLinkParameters.begin(),kUIQLinkParameters.end(),index)!=kUIQLinkParameters.end()) {
                int racing=index;
                if(host.raceProxyInput.compare_exchange_strong(racing,-1)) {
                    std::thread input([&]{plugin->setNormalised(index,host.raceProxyValue.load());});input.join();
                }
                const int page=host.switchPageOnProxy.exchange(-1);
                if(page>=0)plugin->set(kUIPageIndex,float(page));
                plugin->setNormalised(index,value);
            }
            int trigger=index;
            if(host.queueCallbackTrigger.compare_exchange_strong(trigger,-1))
                plugin->queueTestHostUpdate(host.queueDuringCallback.load());
            // Native MPC caches return before fetching a new display string
            // when the incoming normalized float equals their stored value.
            if(host.values[size_t(index)].load()==value){host.equalUpdatesDropped.fetch_add(1);return 1;}
            host.values[size_t(index)].store(value);host.notifications.fetch_add(1);
            host.parameterNotifications[size_t(index)].fetch_add(1);
            int overwrite=index;
            if(value==host.overwriteWhenValue.load() && host.overwriteAfterCallback.compare_exchange_strong(overwrite,-1)) {
                host.overwrittenPayload.store(value);host.callbackOverwrites.fetch_add(1);
                // Simulate a restore write after the exact callback payload
                // was accepted but before the worker records its history.
                plugin->setNormalised(index,host.overwriteWithValue.load());
            }
        }
        if(opcode==audioMasterUpdateDisplay)host.rebuilds.fetch_add(1);
        return 1;
    }
};
struct ChoiceRestoreTestGate {
    int confirm=-1;
    std::atomic<bool> reached{false},resume{false};
    inline static ChoiceRestoreTestGate* active=nullptr;
    static void observe(int index) {
        auto* gate=active;
        if(!gate || index!=gate->confirm)return;
        gate->reached.store(true,std::memory_order_release);
        while(!gate->resume.load(std::memory_order_acquire))std::this_thread::yield();
    }
};
void testChoiceRestoreDuringAudio() {
    auto* effect=createVirionEffect(nullptr);check(effect && effect->dispatcher==&virionDispatcher,"native factory installs the forwarding dispatcher");
    auto* plugin=static_cast<Virion*>(effect->object);
    std::array<float,128> left{},right{};float* outputs[]{left.data(),right.data()};
    plugin->internalResume();plugin->internalProcess(nullptr,outputs,128);
    const int target=indexOf(*plugin,"lfo0.waveform");
    const ChoicePanelBinding* binding=nullptr;for(const auto& choice:kChoicePanelBindings)if(choice.target==target)binding=&choice;
    check(binding,"restore concurrency probe uses a real dropdown target");
    const auto chunk=[&](float confirmed) {
        std::vector<uint8_t> state{'M','P','C','P'};
        const auto u32=[&](uint32_t value){for(unsigned shift=0;shift<32;shift+=8)state.push_back(uint8_t(value>>shift));};
        const auto f32=[&](float value){uint32_t bits;std::memcpy(&bits,&value,4);u32(bits);};
        u32(2);u32(4);
        for(const auto& value:std::array<std::pair<int,float>,4>{{{target,0},{binding->open,1},{binding->cursor,1},{binding->confirm,confirmed}}}) {
            const auto& p=plugin->param(value.first);state.push_back(uint8_t(p.id.size()));state.insert(state.end(),p.id.begin(),p.id.end());
            f32(p.toPlain(value.second));f32(value.second);
        }
        u32(0);return state;
    };
    const auto waitForGate=[&](ChoiceRestoreTestGate& gate) {
        for(int tick=0;tick<1000 && !gate.reached.load(std::memory_order_acquire);++tick)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check(gate.reached.load(std::memory_order_acquire) && plugin->choiceRestoreInProgress(),"bulk restore is paused at a real confirm setter with its guard active");
    };
    for(const bool native:{false,true})for(const float confirmed:{0.f,1.f}) {
        plugin->setNormalised(target,0);plugin->internalProcess(nullptr,outputs,128);
        const auto state=chunk(confirmed);ChoiceRestoreTestGate gate;gate.confirm=binding->confirm;ChoiceRestoreTestGate::active=&gate;
        plugin->setParameterObserver(&ChoiceRestoreTestGate::observe);bool restored=false;
        std::thread loader([&]{restored=native?effect->dispatcher(effect,effSetChunk,0,VstIntPtr(state.size()),const_cast<uint8_t*>(state.data()),0)==1:plugin->internalLoadState(state.data(),state.size());});
        waitForGate(gate);
        for(int block=0;block<8;++block) {
            plugin->internalProcess(nullptr,outputs,128);
            check(plugin->getNormalised(target)==0,"audio cannot commit a restored staged cursor before the bulk load finishes");
        }
        gate.resume.store(true,std::memory_order_release);loader.join();plugin->setParameterObserver(nullptr);ChoiceRestoreTestGate::active=nullptr;
        check(restored && !plugin->choiceRestoreInProgress(),"typed and native chunk restore release the scoped guard");
        plugin->internalProcess(nullptr,outputs,128);
        check(plugin->getNormalised(target)==0 && plugin->getBool(binding->open) && plugin->getInt(binding->cursor)==binding->count-1,
            "saved confirm zero and one remain inert while uncommitted browsing state restores");
    }
    ChoiceRestoreTestGate gate;gate.confirm=binding->confirm;ChoiceRestoreTestGate::active=&gate;plugin->setParameterObserver(&ChoiceRestoreTestGate::observe);
    VstIntPtr programResult=-1;std::thread programLoader([&]{programResult=effect->dispatcher(effect,effSetProgram,0,1,nullptr,0);});waitForGate(gate);
    check(!plugin->choiceCommandsPending(),"native program restore never stages its restored wheel controls");
    gate.resume.store(true,std::memory_order_release);programLoader.join();plugin->setParameterObserver(nullptr);ChoiceRestoreTestGate::active=nullptr;
    plugin->internalProcess(nullptr,outputs,128);
    check(programResult==0 && !plugin->choiceRestoreInProgress() && plugin->currentProgram()==1,"native program forwarding preserves SDK result and selection");
    check(!plugin->internalLoadState(nullptr,0) && !plugin->choiceRestoreInProgress(),"failed typed restores release the scope");
    check(effect->dispatcher(effect,effSetChunk,0,0,nullptr,0)==0 && !plugin->choiceRestoreInProgress(),"failed native restores release the scope");
    check(effect->dispatcher(effect,effGetVstVersion,0,0,nullptr,0)==kVstVersion,"ordinary native dispatcher operations retain SDK behavior");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
}
void testChoicePanelClose() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(int target=0;target<kParamCount;++target)if(kChoiceOpenForParameter[size_t(target)]>=0)
        check(kChoiceOpenForParameter[size_t(target)]>target,"choice flags follow targets so SDK state restoration supersedes an earlier close");
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,128);
    const auto wait=[&](int open,float expected) {
        for(int tick=0;tick<600;++tick){if(host.values[size_t(open)].load()==expected)return true;std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        return false;
    };
    for(const int target:{indexOf(*plugin,"lfo0.waveform"),kOscillatorTypeParameters[0],indexOf(*plugin,"filter1Mode")}) {
        const int open=kChoiceOpenForParameter[size_t(target)];check(open>=0,"ordinary, source and filter choices have panel flags");
        for(const bool same:{false,true}) {
            plugin->set(open,1);host.values[size_t(open)].store(1);
            const float current=plugin->get(target);
            const float selected=same?current:current<plugin->param(target).max?current+1:plugin->param(target).min;
            const auto audible=plugin->audiblePatch();plugin->set(target,selected);
            check(!plugin->getBool(open) && plugin->get(target)==selected,"choice selections and reselections close their panel immediately");
            check(wait(open,0),"idle choice close reaches the cached native host");
            check(virion::samePatch(audible,plugin->audiblePatch()),"closing a choice panel does not run the audio patch mapper");
        }
    }
    const int target=kOscillatorTypeParameters[0],open=kChoiceOpenForParameter[size_t(target)];
    const std::string pageId="ui.choice."+plugin->param(target).id+".page";
    const int page=indexOf(*plugin,pageId.c_str());
    const float selected=plugin->getNormalised(target);
    plugin->set(open,1);plugin->set(page,1);
    check(plugin->getBool(open) && plugin->getNormalised(target)==selected,"paging a choice list leaves it open and keeps its selection");
    plugin->set(open,0);
    check(plugin->getNormalised(target)==selected,"cancel closes a panel without changing its selected value");
    plugin->set(target,1);plugin->set(open,1);plugin->reset();
    check(plugin->getBool(open),"internal alias publications do not close choice panels");
    const auto saved=plugin->internalSaveState();
    plugin->set(target,2);plugin->set(open,1);host.values[size_t(open)].store(0);
    check(plugin->internalLoadState(saved.data(),saved.size()),"an open-panel snapshot restores after a queued selection close");
    plugin->reset();
    check(plugin->getBool(open) && wait(open,1),"restored open flags win over earlier queued close notifications");
    check(host.maxTickNotifications.load()<=int(Virion::visualHostUpdateBudget) && !host.audioCallbacks.load(),"choice close notifications stay on the bounded worker path");
}
void testChoiceWheel() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(),reference=std::make_unique<Virion>(),loaded=std::make_unique<Virion>();
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    plugin->prepare(48000,128);reference->prepare(48000,128);loaded->prepare(48000,128);
    plugin->process(ctx);reference->process(ctx);loaded->process(ctx);
    const auto bindingFor=[&](int target)->const ChoicePanelBinding& {
        for(const auto& binding:kChoicePanelBindings)if(binding.target==target)return binding;
        std::exit(2);
    };
    const auto& binding=bindingFor(kWavetableIdParameters[0]);
    const auto confirm=[&](const ChoicePanelBinding& b){plugin->set(b.confirm,plugin->getBool(b.confirm)?0.f:1.f);};
    plugin->setNormalised(binding.target,.375f);plugin->process(ctx);
    plugin->set(binding.open,0);const auto audible=plugin->audiblePatch();
    confirm(binding);
    check(!plugin->getBool(binding.open),"closed Enter queues opening until process");
    plugin->process(ctx);
    check(plugin->getBool(binding.open) && plugin->getInt(binding.cursor)==37 && plugin->getInt(binding.page)==3,
        "closed Enter opens and seeds cursor from the normalized target");
    const float initial=plugin->getNormalised(binding.target);
    plugin->set(binding.cursor,64);
    check(plugin->getInt(binding.page)==6 && plugin->getNormalised(binding.target)==initial && plugin->getBool(binding.open),
        "wheel crosses pages while staging only its highlight");
    plugin->set(binding.page,2);
    check(plugin->getInt(binding.cursor)==24,"manual page change preserves the cursor row");
    plugin->set(binding.page,99);
    check(plugin->getInt(binding.page)==9 && plugin->getInt(binding.cursor)==94,"manual pages clamp to the real final page");
    plugin->set(binding.cursor,98);plugin->set(binding.page,9);
    check(plugin->getInt(binding.cursor)==98,"valid final-page rows remain selected");
    check(virion::samePatch(audible,plugin->audiblePatch()),"staged wheel and page edits never mutate the audible patch");
    plugin->set(binding.cursor,23);confirm(binding);
    plugin->set(binding.open,1);plugin->set(binding.cursor,77);
    const auto pending=plugin->internalSaveState();
    check(plugin->getNormalised(binding.target)==initial && plugin->getBool(binding.open),"Enter latches a selection without applying or closing inline");
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;plugin->process(ctx);allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations && plugin->getNormalised(binding.target)==23.f/99 && !plugin->getBool(binding.open),
        "confirmed immutable A applies and closes allocation-free after reopening and staging B");
    check(loaded->internalLoadState(pending.data(),pending.size()),"pending-confirm snapshots load");loaded->reset();loaded->process(ctx);
    check(loaded->getNormalised(binding.target)==23.f/99 && !loaded->getBool(binding.open),"pending-confirm snapshots preserve immutable A and processed popup closure");
    plugin->set(binding.open,1);plugin->set(binding.cursor,44);confirm(binding);plugin->set(binding.open,0);plugin->process(ctx);
    check(plugin->getNormalised(binding.target)==23.f/99,"cancel discards an unapplied confirmed selection");
    plugin->set(binding.open,1);plugin->set(binding.cursor,44);confirm(binding);plugin->setNormalised(binding.target,19.f/99);plugin->process(ctx);
    check(plugin->getNormalised(binding.target)==19.f/99,"touch selection supersedes an older queued wheel confirmation");
    plugin->set(binding.open,1);confirm(binding);plugin->process(ctx);
    check(!plugin->getBool(binding.open) && plugin->getNormalised(binding.target)==19.f/99,"confirming the selected value still closes the popup");
    const auto stable=plugin->internalSaveState();
    plugin->set(binding.open,1);plugin->set(binding.cursor,81);confirm(binding);
    const auto restoreOnly=parameterPrefixState(*plugin,kParamCount);
    check(plugin->internalLoadState(restoreOnly.data(),restoreOnly.size()),"restore-generated wheel command fixture loads");plugin->reset();plugin->process(ctx);
    check(plugin->getNormalised(binding.target)==19.f/99,"reset discards confirm setters generated by ordinary bulk restoration");
    check(plugin->internalLoadState(stable.data(),stable.size()),"wheel baseline restores");plugin->reset();plugin->process(ctx);
    plugin->set(kArpPatternIndex,3);plugin->process(ctx);
    const auto baseline=plugin->internalSaveState();
    for(const auto& choice:kChoicePanelBindings) {
        check(plugin->internalLoadState(baseline.data(),baseline.size()) && reference->internalLoadState(baseline.data(),baseline.size()),"wheel oracle baseline loads");
        plugin->reset();reference->reset();plugin->process(ctx);reference->process(ctx);
        const int current=int(std::lround(plugin->getNormalised(choice.target)*(choice.count-1)));
        const int selected=(current+std::max(1,choice.count/2))%choice.count;const float normal=float(selected)/float(choice.count-1);
        plugin->set(choice.open,1);plugin->set(choice.cursor,float(selected));confirm(choice);
        const auto saved=plugin->internalSaveState();
        reference->setNormalised(choice.target,normal);reference->process(ctx);
        plugin->process(ctx);
        check(plugin->getNormalised(choice.target)==reference->getNormalised(choice.target) && !plugin->getBool(choice.open),"every generated wheel binding applies the normal normalized target and closes");
        check(loaded->internalLoadState(saved.data(),saved.size()),"every generated queued-confirm snapshot loads");loaded->reset();loaded->process(ctx);
        for(const int index:kPatchParameters)if(loaded->getNormalised(index)!=reference->getNormalised(index)) {
            std::cerr<<"wheel saved mismatch target="<<plugin->param(choice.target).id<<" field="<<plugin->param(index).id<<" loaded="<<loaded->getNormalised(index)<<" reference="<<reference->getNormalised(index)<<'\n';
            check(false,"every generated queued-confirm snapshot matches normal processed canonical state");
        }
        check(!loaded->getBool(choice.open),"every generated saved confirmation restores its popup closed");
    }
    const int target=binding.target;
    for(int tick=0;tick<600 && !host.parameterNotifications[size_t(target)].load();++tick)std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(host.parameterNotifications[size_t(target)].load()>0,"wheel commit notifies the original target for native value and selection refresh");
    check(host.maxTickNotifications.load()<=int(Virion::visualHostUpdateBudget) && !host.audioCallbacks.load(),"wheel notifications retain the worker budget and never call the host inline");
}
bool probeChoiceWheelEcho() {
    bool quiescent=true;
    for(const int policy:{1,2}) {
        CachedHost host;AEffect effect{};effect.user=&host;
        auto plugin=std::make_unique<Virion>();
        for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
        effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
        plugin->prepare(48000,128);
        const auto wait=[&](auto predicate) {
            for(int attempt=0;attempt<4000;++attempt) {
                if(predicate())return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return false;
        };
        check(wait([&]{return plugin->visualsReady();}),"echo probe starts after initial graph publication");
        const ChoicePanelBinding* binding=nullptr;
        for(const auto& choice:kChoicePanelBindings)if(choice.target==kWavetableIdParameters[0])binding=&choice;
        check(binding && binding->count>kChoicePanelPageSize,"echo probe uses a real multi-page selector");
        plugin->set(binding->open,1);
        const auto opened=plugin->visualWorkerTick();
        check(wait([&]{return plugin->visualWorkerTick()>=opened+3 && plugin->visualsReady();}),"open and cursor seed notifications settle before echo");
        const float selected=plugin->getNormalised(binding->target);
        const auto audible=plugin->audiblePatch();
        host.choiceEchoCursor.store(binding->cursor);host.choiceEchoPage.store(binding->page);
        const auto start=plugin->visualWorkerTick();
        host.choiceEchoStart.store(start);host.choiceEchoThrough.store(start+5);host.choiceEchoMode.store(policy);
        const int cursor=(plugin->getInt(binding->cursor)+2*kChoicePanelPageSize+1)%binding->count;
        plugin->set(binding->cursor,float(cursor));
        check(wait([&]{return plugin->visualWorkerTick()>=start+6;}),"bounded echo probe observes five completed worker ticks");
        host.choiceEchoMode.store(0);
        unsigned repeated=0;
        std::cout<<"Choice cursor/page echo policy="<<(policy==1?"changed-only":"every-notification")<<" five_ticks=[";
        for(size_t tick=1;tick<=5;++tick) {
            const auto callbacks=host.choiceEchoTicks[tick].load();
            if(tick>1)repeated+=callbacks;
            std::cout<<(tick==1?"":",")<<callbacks;
        }
        std::cout<<"] target_unchanged="<<(plugin->getNormalised(binding->target)==selected)<<'\n';
        if(policy==2 && repeated)quiescent=false;
        check(plugin->getInt(binding->cursor)==cursor && plugin->getInt(binding->page)==cursor/kChoicePanelPageSize,
            "host echoes preserve the staged cursor and automatic page");
        check(plugin->getNormalised(binding->target)==selected && virion::samePatch(audible,plugin->audiblePatch()),
            "cursor/page echoes never apply a target or change the audible patch");
        const auto stopped=plugin->visualWorkerTick();
        check(wait([&]{return plugin->visualWorkerTick()>=stopped+3;}),"echo cleanup drains pending notifications");
        const auto notifications=host.notificationCallbacks.load();const auto drained=plugin->visualWorkerTick();
        check(wait([&]{return plugin->visualWorkerTick()>=drained+2;}),"echo cleanup observes two idle ticks");
        check(host.notificationCallbacks.load()==notifications,"notifications quiesce when host echo is disabled");
        plugin->set(binding->open,0);
        check(plugin->getNormalised(binding->target)==selected,"cancel after an echo probe retains the actual target");
    }
    return quiescent;
}
void testSourceLayoutAliases() {
    check(kSourceLayoutParameters==std::array<int,3>{{4370,4371,4372}},"source layout aliases append after every old parameter ID");
    check(kNativeFieldCount==455,"display layout choices add no native patch fields");
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(size_t osc=0;osc<3;++osc) {
        const int index=kSourceLayoutParameters[osc];const auto& p=plugin->param(index);
        check(p.id=="source"+std::to_string(osc)+".ui.layout" && p.kind==mpc::Param::Kind::Choice && p.min==0 && p.max==2 && !p.automatable,
            "layout aliases are read-only three-choice UI metadata");
        check(std::find(kEditableParameters.begin(),kEditableParameters.end(),index)==kEditableParameters.end() &&
              std::find(kPatchParameters.begin(),kPatchParameters.end(),index)==kPatchParameters.end(),
            "layout aliases never enter editable or native patch bindings");
        check(plugin->getInt(index)==virion_native_graph::sourceLayout(int(osc),plugin->getInt(kOscillatorTypeParameters[osc])),
            "reset derives source layout after oscillator algorithm aliases");
    }
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,128);
    const auto audioPatch=plugin->audiblePatch();
    const auto idle=[&](auto predicate) {
        for(int tick=0;tick<800;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}
        return false;
    };
    constexpr int expected[3][8]={{0,0,0,1,0,1,0,1},{1,1,1,1,1,2,1,2},{0,1,0,1,1,1,1,1}};
    for(int osc=0;osc<3;++osc)for(int type=0;type<8;++type) {
        plugin->set(kOscillatorTypeParameters[size_t(osc)],float(type));
        const int layout=kSourceLayoutParameters[size_t(osc)];
        check(idle([&]{return plugin->visualsReady() && plugin->getInt(layout)==expected[osc][type] &&
            host.values[size_t(layout)].load()==plugin->getNormalised(layout);}),
            "all source types select and notify the correct layout with no audio callback");
    }
    const int corrected=kSourceLayoutParameters[2];plugin->set(corrected,2);
    check(idle([&]{return plugin->visualsReady() && plugin->getInt(corrected)==1 &&
        host.values[size_t(corrected)].load()==plugin->getNormalised(corrected);}),
        "stale externally restored layout metadata is re-derived while idle");
    check(virion::samePatch(audioPatch,plugin->audiblePatch()),"derived layout publication never changes the audible patch");
    const auto full=plugin->internalSaveState();
    const std::string serialized(reinterpret_cast<const char*>(full.data()),full.size());
    const uint32_t count=uint32_t(full[8])|(uint32_t(full[9])<<8)|(uint32_t(full[10])<<16)|(uint32_t(full[11])<<24);
    check(count==uint32_t(kParamCount),"full snapshots include all appended display parameters");
    auto restored=std::make_unique<Virion>();
    check(restored->internalLoadState(full.data(),full.size()),"snapshots with source layouts load");
    for(const int layout:kSourceLayoutParameters) {
        check(serialized.find(plugin->param(layout).id)!=std::string::npos,"full snapshots retain each read-only layout ID");
        check(restored->getNormalised(layout)==plugin->getNormalised(layout),"read-only layout values round trip in a full snapshot");
    }
    const auto old=parameterPrefixState(*plugin,4370);
    auto legacy=std::make_unique<Virion>();
    for(const int layout:kSourceLayoutParameters)legacy->set(layout,2);
    check(legacy->internalLoadState(old.data(),old.size()),"old 4370-parameter snapshots remain readable without layout fields");
    legacy->reset();
    for(size_t osc=0;osc<3;++osc)
        check(legacy->getInt(kSourceLayoutParameters[osc])==expected[osc][legacy->getInt(kOscillatorTypeParameters[osc])],
            "old snapshots derive missing layouts from the restored oscillator aliases");
    check(host.maxTickNotifications.load()<=int(Virion::visualHostUpdateBudget) && !host.audioCallbacks.load(),
        "layout updates share the bounded worker host-notification budget");
}
void testIdleClassicDisplayProjection() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    virion::Patch patch;patch.oscillator1=virion::Waveform::saw;patch.oscillator2=virion::Waveform::sine;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;
    const auto initial=valuesForPatch(patch);
    for(const int index:kPatchParameters)plugin->set(index,initial[size_t(index)]);
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,128);plugin->set(kUIPageIndex,2);
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    plugin->process(ctx);
    const auto idle=[&] {
        for(int tick=0;tick<800;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(plugin->visualsReady())return true;}
        return false;
    };
    check(idle(),"Classic display projection starts from a completed canonical frame");
    const auto points=[&] {
        std::array<float,97> result{};
        for(size_t point=0;point<result.size();++point)
            result[point]=host.values[size_t(virion_native_graph::parameter(0,int(point)))].load();
        return result;
    };
    const auto edit=[&](int parameter,float value) {
        const auto before=points();const auto audible=plugin->audiblePatch();
        std::array<float,kPatchParameters.size()> canonical{};
        for(size_t point=0;point<kPatchParameters.size();++point)canonical[point]=plugin->getNormalised(kPatchParameters[point]);
        plugin->set(parameter,value);
        check(idle(),"pending Classic UI edit publishes while audio is idle");
        const auto projected=points();
        check(before!=projected,"idle Classic edit updates the shared source and overview scalar y points");
        check(virion::samePatch(audible,plugin->audiblePatch()),"idle Classic preview never changes the audible patch");
        for(size_t point=0;point<kPatchParameters.size();++point)
            check(plugin->getNormalised(kPatchParameters[point])==canonical[point],"local display projection leaves canonical audio parameter values untouched");
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        plugin->process(ctx);
        allocation_probe::trackAllocations=false;
        check(!allocation_probe::allocations,"normal Classic reconciliation remains allocation-free");
        check(idle() && points()==projected,"one audio callback reconciles to exactly the projected Classic preview");
    };
    edit(kClassicUIShapeParameters[0],25);
    edit(kClassicDualParameters[0],.5f/63);
    check(plugin->audiblePatch().classicWaveIds[0]==0 && std::abs(plugin->audiblePatch().classicWaveBlends[0]-.5)<1e-6,
        "fractional idle spectral selection reconciles without losing its blend");
    edit(kClassicUIShapeParameters[0],100);
    edit(kClassicDualParameters[0],.5f);
    check(std::abs(plugin->audiblePatch().pulseWidth-.25)<1e-6,"idle dual-function PW75 preview uses the canonical quarter-duty mapping");
    edit(kClassicUIWidthParameters[0],90);
    check(std::abs(plugin->audiblePatch().pulseWidth-.1)<1e-6,"idle explicit width preview uses the same canonical duty mapping");
    check(host.maxTickNotifications.load()<=int(Virion::visualHostUpdateBudget) && !host.audioCallbacks.load(),
        "idle Classic previews retain the worker notification budget and thread ownership");
}
void testCanonicalUIExtras() {
    std::array<float,128> left{},right{};float* outputs[]{left.data(),right.data()};
    auto subject=std::make_unique<Virion>(),reference=std::make_unique<Virion>(),loaded=std::make_unique<Virion>();
    const auto setup=[&](Virion& plugin,const virion::Patch& patch,int source=0,int provenance=0) {
        const auto values=valuesForPatch(patch);
        loadPatchFixture(plugin,values);
        if(provenance){plugin.set(kOscillatorNativeRequiredParameters[size_t(source)],1);plugin.set(kWavetableNativeOptInParameters[size_t(source)],provenance==2?1.f:0.f);}
        plugin.internalSetSampleRate(48000);plugin.internalResume();plugin.internalProcess(nullptr,outputs,128);
    };
    const auto equal=[&](Virion& a,Virion& b) {
        const auto compare=[&](int index){if(a.getNormalised(index)==b.getNormalised(index))return true;std::cerr<<"canonical mismatch: "<<a.param(index).id<<'\n';return false;};
        for(const int index:kPatchParameters)if(!compare(index))return false;
        for(const auto* group:{&kOscillatorNativeRequiredParameters,&kWavetableNativeOptInParameters,&kOscillatorTypeParameters,&kSourceTypeParameters,&kSourceShapeParameters})for(const int index:*group)if(!compare(index))return false;
        return true;
    };
    const auto run=[&](const virion::Patch& patch,const std::vector<std::pair<int,float>>& edits,int source=0,int provenance=0) {
        for(auto* plugin:{subject.get(),reference.get(),loaded.get()})setup(*plugin,patch,source,provenance);
        for(const auto& edit:edits){subject->set(edit.first,edit.second);reference->set(edit.first,edit.second);}
        const auto saved=subject->internalSaveState();reference->internalProcess(nullptr,outputs,128);
        check(loaded->internalLoadState(saved.data(),saved.size()),"canonical UI extension loads through the standard SDK chunk path");
        loaded->internalProcess(nullptr,outputs,128);
        check(equal(*loaded,*reference),"idle-save canonical projection matches normal processed mappings exactly");
        std::vector<uint8_t> extra;reference->saveExtraState(extra);
        check(extra.empty(),"processed controls produce no optional canonical extension");
    };
    for(int provenance=0;provenance<3;++provenance)for(int source=0;source<3;++source)for(int type=0;type<8;++type) {
        virion::Patch patch;patch.oscillator3Level=.1;
        auto* wave=source==0?&patch.oscillator1:source==1?&patch.oscillator2:&patch.oscillator3;
        *wave=provenance==1?virion::Waveform::wavetable:virion::Waveform::saw;
        if(provenance==2)patch.ti2HyperSaw[size_t(source)]=true;
        run(patch,{{kOscillatorTypeParameters[size_t(source)],float(type)}},source,provenance);
    }
    for(int source=0;source<2;++source)for(float value:{-64.f,0.f,30.9f,31.f,32.f,33.f,33.1f,64.f}) {
        virion::Patch patch;patch.oscillator1=patch.oscillator2=virion::Waveform::classic;
        run(patch,{{kClassicKeyFollowParameters[size_t(source)],value}});
    }
    for(int type:{2,3}) {
        virion::Patch patch;patch.oscillator1=virion::Waveform::wavetable;
        run(patch,{{kSourceTypeParameters[0],float(type)}},0,1);
        // A reselected legacy2/3 uses an already matching audio cache; unlike
        // a change from legacy1 it must not clear retained native provenance.
        for(auto* plugin:{subject.get(),reference.get(),loaded.get()}) {
            setup(*plugin,patch,0,1);plugin->set(kSourceTypeParameters[0],float(type));plugin->internalProcess(nullptr,outputs,128);
            plugin->set(kOscillatorNativeRequiredParameters[0],1);plugin->internalProcess(nullptr,outputs,128);
        }
        subject->set(kSourceTypeParameters[0],float(type));reference->set(kSourceTypeParameters[0],float(type));
        const auto saved=subject->internalSaveState();reference->internalProcess(nullptr,outputs,128);
        check(loaded->internalLoadState(saved.data(),saved.size()),"same-value legacy source snapshot loads");loaded->internalProcess(nullptr,outputs,128);
        check(equal(*loaded,*reference) && loaded->getBool(kOscillatorNativeRequiredParameters[0]),"same-value legacy2/3 preserves retained provenance");
    }
    virion::Patch combined;combined.oscillator1=combined.oscillator2=virion::Waveform::classic;combined.filterCutoffLink=true;
    run(combined,{{kSourceShapeParameters[0],1}});
    run(combined,{{kClassicUIShapeParameters[0],25},{kClassicDualParameters[0],.5f/63},{kWavetablePositionParameters[0],40},
        {kWavetableSharpnessParameters[0],83},{kClassicUIShapeParameters[1],100},{kClassicDualParameters[1],.5f},
        {kClassicUIWidthParameters[1],90},{kClassicKeyFollowParameters[1],31},{kFilterGraphOffsetIndex,-12},{kWavetableFMModeUIIndex,1}});
    run(combined,{{kOscillatorTypeParameters[0],3},{kClassicUIShapeParameters[0],25},{kClassicDualParameters[0],.5f/63},
        {kWavetablePositionParameters[0],40},{kWavetableSharpnessParameters[0],83},{kOscillatorTypeParameters[1],2},{kWavetableFMModeUIIndex,1}});
    // Validation is all-or-nothing, even if an earlier entry is valid.
    const auto payload=[&](const std::vector<std::pair<std::string,float>>& entries) {
        std::vector<uint8_t> out{'V','U','I','D'};
        const auto put=[&](uint32_t value){for(unsigned shift=0;shift<32;shift+=8)out.push_back(uint8_t(value>>shift));};
        put(1);put(uint32_t(entries.size()));
        for(const auto& entry:entries){out.push_back(uint8_t(entry.first.size()));out.push_back(uint8_t(entry.first.size()>>8));out.insert(out.end(),entry.first.begin(),entry.first.end());uint32_t bits;std::memcpy(&bits,&entry.second,4);put(bits);}
        return out;
    };
    virion::Patch clean;clean.oscillator1=virion::Waveform::classic;setup(*loaded,clean);
    const std::string shape=loaded->param(kClassicShapeParameters[0]).id,blend=loaded->param(kClassicBlendParameters[0]).id;
    const auto valid=payload({{shape,.37f},{blend,.23f}});
    std::array<float,kParamCount> pristine{};for(int index=0;index<kParamCount;++index)pristine[size_t(index)]=loaded->getNormalised(index);
    const auto untouched=[&]{for(const int index:kPatchParameters)check(loaded->getNormalised(index)==pristine[size_t(index)],"invalid UI extras never partially apply canonical fields");};
    for(size_t size=0;size<valid.size();++size){loaded->loadExtraState(valid.data(),size);untouched();}
    std::vector<std::vector<uint8_t>> invalid{payload({{shape,.8f},{"unknown.parameter",.4f}}),payload({{shape,.8f},{"gain",.4f}}),
        payload({{shape,.8f},{loaded->param(kChoicePanelBindings.front().cursor).id,.4f}}),
        payload({{shape,.8f},{loaded->param(kChoicePanelBindings.front().confirm).id,.4f}}),
        payload({{shape,.8f},{shape,.4f}}),payload({{shape,.8f},{blend,1.5f}}),payload({{shape,.8f},{blend,std::numeric_limits<float>::quiet_NaN()}})};
    auto version=valid;version[4]=2;invalid.push_back(version);auto trailing=valid;trailing.push_back(0);invalid.push_back(trailing);
    for(const auto& bytes:invalid){loaded->loadExtraState(bytes.data(),bytes.size());untouched();}
    const auto audible=loaded->audiblePatch();loaded->loadExtraState(valid.data(),valid.size());
    check(loaded->getNormalised(kClassicShapeParameters[0])==.37f && loaded->getNormalised(kClassicBlendParameters[0])==.23f &&
        virion::samePatch(audible,loaded->audiblePatch()),"validated canonical extras update SDK inputs without touching live Engine state");
    const auto partial=payload({{shape,.42f}});loaded->loadExtraState(partial.data(),partial.size());
    check(loaded->getNormalised(kClassicShapeParameters[0])==.42f && loaded->getNormalised(kClassicBlendParameters[0])==.23f,
        "a complete optional list may contain only one stable canonical ID");
    setup(*reference,clean);const auto old=parameterPrefixState(*reference,4370);
    check(loaded->internalLoadState(old.data(),old.size()),"old extra-empty 4370-parameter state loads after a canonical extension");
    loaded->internalProcess(nullptr,outputs,128);check(equal(*loaded,*reference),"old state loads cannot inherit an earlier canonical extension");
    std::vector<uint8_t> none;loaded->saveExtraState(none);check(none.empty(),"post-reset old imports and no-op saves remain extra-empty");
    loaded->setNormalised(kOscillatorModeParameters[0],.999f);loaded->saveExtraState(none);
    check(none.empty() && loaded->getNormalised(kOscillatorModeParameters[0])==.999f,"no-op saves preserve noncanonical normalized choice bits");
}
bool probeIdleSaveEdits() {
    std::array<float,128> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto setup=[&](const virion::Patch& patch) {
        auto plugin=std::make_unique<Virion>();const auto values=valuesForPatch(patch);
        loadPatchFixture(*plugin,values);
        plugin->set(kUIPageIndex,6);plugin->internalResume();plugin->internalProcess(nullptr,outputs,128);
        return plugin;
    };
    const auto wait=[](Virion& plugin) {
        for(int tick=0;tick<600;++tick){if(plugin.visualsReady())return true;std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        return false;
    };
    const auto filter2=[](const Virion& plugin) {
        std::array<float,289> result{};
        for(size_t point=0;point<result.size();++point)result[point]=plugin.getNormalised(virion_native_graph::parameter(4,int(point)));
        return result;
    };
    const char* names[]={"Shape25","SpectralHalf","PW75","Width90","TypePWM","LinkedOffset12","KeyFollowNorm","WavetableOptIn","FMMode","TableSelection","ExplicitClassic","HyperSawType","GrainType"};
    bool all=true;
    for(size_t scenario=0;scenario<std::size(names);++scenario) {
        virion::Patch patch;patch.oscillator1=virion::Waveform::classic;
        patch.filter1Mode=patch.filter2Mode=virion::FilterMode::lowpass12;patch.cutoffHz=patch.cutoff2Hz=1000;
        if(scenario==0 || scenario==4 || scenario>=9)patch.oscillator1=virion::Waveform::saw;
        if(scenario==2 || scenario==3)patch.classicShapes[0]=1;
        if(scenario==5)patch.filterCutoffLink=true;
        if(scenario==7)patch.oscillator1=virion::Waveform::wavetable;
        if(scenario==8)patch.oscillator2=virion::Waveform::wavetable;
        auto subject=setup(patch),reference=setup(patch);
        int parameter=0;float value=0;
        switch(scenario) {
            case 0:parameter=kClassicUIShapeParameters[0];value=25;break;
            case 1:parameter=kClassicDualParameters[0];value=.5f/63;break;
            case 2:parameter=kClassicDualParameters[0];value=.5f;break;
            case 3:parameter=kClassicUIWidthParameters[0];value=90;break;
            case 4:parameter=kOscillatorTypeParameters[0];value=3;break;
            case 5:parameter=kFilterGraphOffsetIndex;value=12;break;
            case 6:parameter=kClassicKeyFollowParameters[0];value=31;break;
            case 7:parameter=kWavetableSharpnessParameters[0];value=83;break;
            case 8:parameter=kWavetableFMModeUIIndex;value=1;break;
            case 9:parameter=kWavetablePositionParameters[0];value=40;break;
            case 10:parameter=kOscillatorTypeParameters[0];value=0;break;
            case 11:parameter=kOscillatorTypeParameters[0];value=1;break;
            default:parameter=kOscillatorTypeParameters[0];value=5;break;
        }
        subject->set(parameter,value);reference->set(parameter,value);
        const auto saved=subject->internalSaveState();
        reference->internalProcess(nullptr,outputs,128);
        auto loaded=setup(patch);check(loaded->internalLoadState(saved.data(),saved.size()),"idle-save probe chunk loads");
        loaded->internalProcess(nullptr,outputs,128);
        unsigned differences=0;std::string first;
        const auto compare=[&](int index){if(loaded->getNormalised(index)!=reference->getNormalised(index)){++differences;if(first.empty())first=reference->param(index).id;}};
        for(const int index:kPatchParameters)compare(index);
        for(const auto* group:{&kOscillatorNativeRequiredParameters,&kWavetableNativeOptInParameters,&kSourceTypeParameters,&kSourceShapeParameters})for(const int index:*group)compare(index);
        std::cout<<"IDLE-SAVE "<<names[scenario]<<": "<<(differences?"LOST":"PASS")<<", canonical differences="<<differences<<", first="<<first<<'\n';
        all=all && differences==0;
        if(scenario==5) {
            check(wait(*subject)&&wait(*reference),"linked idle-offset probe frames settle");
            std::cout<<"IDLE-PREVIEW LinkedOffset12: "<<(filter2(*subject)==filter2(*reference)?"MATCH":"STALE")<<'\n';
        }
    }
    return all;
}
void testNativeGraphScalars() {
    using namespace virion_native_graph;
    check(graphCount==7 && pointCount==1063 && parameters().size()==1063,"seven scalar graphs retain every point and their final endpoints");
    check(kParamCount>kUINavigationOpenIndex && kUIPageIndex==4725 && kNativeCurveEndParameters==std::array<int,7>{{4717,4718,4719,4720,4721,4722,4723}} &&
          kNativeCurveTimeIndex==4724,"eight native curve parameters append after every old parameter ID");
    constexpr int starts[]={0,97,194,291,580,869,966};
    constexpr int counts[3][8]={{4,4,3,5,4,6,4,6},{5,5,6,8,7,9,7,9},{4,5,4,6,5,7,5,7}};
    for(int osc=0;osc<3;++osc)for(int type=0;type<8;++type) {
        check(sourceControlCount(osc,type)==counts[osc][type],"native scalar geometry matches all 24 source layouts");
        const auto g=geometry({Kind::source,osc,0},type);
        const int columns=(counts[osc][type]+3)/4;
        check(g.step==(columns==1?11:columns==2?9:8) && g.height==416,"source layout sizes do not depend on display strings");
    }
    std::array<bool,kParamCount> unique{};
    for(int graph=0;graph<graphCount;++graph) {
        const int count=segments(graph);
        check(count==(graph>=3 && graph<5?288:96) && offset(graph)==starts[graph],"scalar graph lengths and offsets cover all seven curves");
        std::array<float,289> points{};
        curve(points.data(),count,[](int point,int total){return double(point)/total;},false);
        for(int point=0;point<=count;++point) {
            const int index=parameter(graph,point);
            check(index>=0 && index<kParamCount && !unique[size_t(index)],"every scalar y and endpoint owns one distinct parameter");
            unique[size_t(index)]=true;
            check(parameters()[size_t(offset(graph)+point)]==index,"flattened scalar publication order matches each graph");
            const auto context=pointAt(size_t(offset(graph)+point));
            check(context.kind==(graph<3?Kind::source:graph<5?Kind::filter:Kind::lfo) &&
                  context.channel==(graph<3?graph:graph<5?graph-3:graph-5) && context.point==point,
                  "scalar offsets preserve graph/channel/point identity including endpoints");
            if(point==count)check(index==kNativeCurveEndParameters[size_t(graph)],"each final endpoint uses its appended parameter");
            else {
                const int legacy=graph<3?graph*96+point:graph<5?(point<96?288+(graph-3)*96+point:
                    virion_visual::legacyCount+(graph-3)*192+point-96):480+(graph-5)*96+point;
                check(index==kVisualBank0[size_t(legacy)],"scalar y values reuse the original first-bank IDs");
            }
            const double ideal=double(point)/count;
            check(std::isfinite(points[size_t(point)]) && points[size_t(point)]>=0 && points[size_t(point)]<=1 &&
                  std::abs(points[size_t(point)]-ideal)*415<=415./(2*(levels-1))+1e-4,
                  "native y precision stays below half a pixel in the tallest viewport");
        }
        check(points[0]==0 && points[size_t(count)]==1,"native geometry keeps both ends of a normalized ramp");
    }
    check(pointAt(pointCount).kind==Kind::unused,"scalar point indexing stops after the seventh endpoint");
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,128);
    const auto idle=[&](auto predicate) {
        for(int tick=0;tick<1000;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}
        return false;
    };
    check(idle([&]{return plugin->visualsReady();}),"initial page settles without hidden graph work");
    for(const int page:{2,3,4,6,10}) {
        plugin->set(kUIPageIndex,float(page));
        check(idle([&]{return plugin->visualsReady();}),"each graph page computes its current snapshot on entry");
    }
    for(const int index:parameters()) {
        const auto& p=plugin->param(index);std::string text;
        check(p.min==0 && p.max==1 && !p.automatable,"scalar graph carriers are read-only normalized y parameters");
        check(!plugin->formatValue(index,.5f,text),"graph parameters never format Path commands into VST display text");
        const float normal=plugin->getNormalised(index);
        check(std::isfinite(normal) && normal>=0 && normal<=1 && host.values[size_t(index)].load()==normal,
              "settled native graph scalars are finite and match the cached host");
    }
    const auto& time=plugin->param(kNativeCurveTimeIndex);
    check(time.id=="visual.curve.time" && time.min==0 && time.max==1 && time.def==1 && !time.automatable &&
          plugin->getNormalised(kNativeCurveTimeIndex)==1,"native stage time is the appended fixed-one scalar");
    for(const int index:kVisualBank1)check(host.parameterCallbacks[size_t(index)].load()==0,"retained second-bank fields never publish UI notifications");
    for(const int index:kVisualBank0)if(!unique[size_t(index)])
        check(host.parameterCallbacks[size_t(index)].load()==0,"retained table and overview fields do not duplicate source geometry");
    check(host.parameterCallbacks[kVisualFrameIndex].load()==0,"native geometry never flips a frame selector");
    plugin->set(kUIPageIndex,2);
    check(idle([&]{return plugin->visualsReady();}),"source page is active during scalar overwrite recovery");
    const auto audible=plugin->audiblePatch();
    const int scalar=parameter(0,0);const float canonical=plugin->getNormalised(scalar);
    host.values[size_t(scalar)].store(.333f);
    host.overwriteWhenValue.store(canonical);host.overwriteWithValue.store(.213f);host.overwriteAfterCallback.store(scalar);
    plugin->setNormalised(scalar,.731f);
    check(idle([&]{return host.callbackOverwrites.load()==1 && plugin->visualsReady();}),
          "a scalar restore arriving inside a host callback cancels and restarts derived publication");
    check(plugin->getNormalised(scalar)==canonical && host.values[size_t(scalar)].load()==canonical &&
          host.overwrittenPayload.load()==canonical,"scalar recovery retains the exact delivered callback value");
    plugin->set(kNativeCurveTimeIndex,.125f);
    check(idle([&]{return plugin->visualsReady() && plugin->getNormalised(kNativeCurveTimeIndex)==1;}),
          "restored stage-time corruption is re-derived to the fixed-one geometry contract");
    check(virion::samePatch(audible,plugin->audiblePatch()),"native scalar correction never changes the audible patch");
    check(host.maxTickNotifications.load()<=int(Virion::visualHostUpdateBudget) && !host.audioCallbacks.load(),
          "native geometry retains the combined 64-callback worker budget with no audio-thread host calls");
}
void testGraphInputDirtyGating() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,128);plugin->set(kUIPageIndex,10);
    const auto idle=[&](auto predicate) {
        for(int tick=0;tick<1000;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}
        return false;
    };
    check(idle([&]{return plugin->visualsReady();}),"dirty-input probe starts from settled scalar graphs");
    const ChoicePanelBinding* binding=nullptr;
    for(const auto& choice:kChoicePanelBindings)if(choice.target==indexOf(*plugin,"lfo0.waveform"))binding=&choice;
    check(binding,"dirty-input probe uses a real graph-affecting menu target");
    const auto count=plugin->visualComputeCount();const auto callbacks=host.graphCallbacks.load();
    plugin->set(indexOf(*plugin,"ui.osc.details"),1);plugin->set(indexOf(*plugin,"ui.fx.details"),1);
    plugin->set(binding->open,1);plugin->set(binding->cursor,float((plugin->getInt(binding->cursor)+1)%binding->count));
    plugin->set(binding->page,0);plugin->set(binding->open,0);
    plugin->setNormalised(kVisualBank1[0],.213f);
    plugin->setNormalised(kVisualBank0[virion_visual::primaryCount],.731f);
    plugin->set(kVisualFrameIndex,1);
    const auto tick=plugin->visualWorkerTick();
    check(idle([&]{return plugin->visualWorkerTick()>=tick+8 && plugin->visualsReady();}),"presentation-only changes reach a settled idle boundary");
    if(plugin->visualComputeCount()!=count || host.graphCallbacks.load()!=callbacks)
        std::cerr<<"presentation-only graph deltas: compute="<<plugin->visualComputeCount()-count<<", callbacks="<<host.graphCallbacks.load()-callbacks<<'\n';
    check(plugin->visualComputeCount()==count && host.graphCallbacks.load()==callbacks,
          "navigation, popup browse/open/cancel and retired bank/table/frame writes do not recompute or notify graph points");
    const auto graph=[&] {
        std::array<float,97> points{};
        for(size_t point=0;point<points.size();++point)points[point]=host.values[size_t(virion_native_graph::parameter(5,int(point)))].load();
        return points;
    };
    const auto original=graph();const float actual=plugin->getNormalised(binding->target);
    const int selected=(int(std::lround(actual*(binding->count-1)))+1)%binding->count;
    const auto confirm=[&] {
        plugin->set(binding->open,1);plugin->set(binding->cursor,float(selected));
        plugin->set(binding->confirm,plugin->getBool(binding->confirm)?0.f:1.f);
    };
    confirm();
    check(idle([&]{return plugin->visualsReady() && graph()!=original;}),"queued graph-input confirmation updates its local display projection while idle");
    check(plugin->getNormalised(binding->target)==actual,"projected confirmation remains unapplied until audio processing");
    plugin->set(binding->open,0);
    check(idle([&]{return plugin->visualsReady() && graph()==original;}),"cancel invalidates a pending graph projection without changing its actual input");
    confirm();
    check(idle([&]{return plugin->visualsReady() && graph()!=original;}),"a second immutable graph choice projects before its apply block");
    plugin->setNormalised(binding->target,actual);
    check(idle([&]{return plugin->visualsReady() && graph()==original;}),"same-value touch supersedes a pending choice and refreshes its graph projection");
    check(plugin->getNormalised(binding->target)==actual,"cancel and same-value touch preserve the actual menu value");
}
void testCachedHostRefresh() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(const int index:kEditableParameters)plugin->set(index,plugin->param(index).def);
    plugin->set(indexOf(*plugin,"oscillator1"),2);plugin->set(indexOf(*plugin,"pulseWidth"),20);
    plugin->set(indexOf(*plugin,"lfo0.tempoSync"),0);plugin->set(indexOf(*plugin,"lfo0.rateHz"),.5f);
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,128);plugin->set(kUIPageIndex,2);
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    const auto pump=[&](auto predicate) {
        for(int n=0;n<400;++n){plugin->process(ctx);std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}
        return false;
    };
    const auto idlePump=[&](auto predicate) {
        for(int n=0;n<1000;++n){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}
        return false;
    };
    check(idlePump([&]{return host.graphCallbacks.load()>0 && plugin->visualsReady();}),"initial scalar geometry reaches the cached host while audio is idle");
    check(pump([&]{return plugin->visualsReady();}),"first audio patch application settles scalar geometry");
    const auto graph=[&](int number) {
        std::vector<float> result(size_t(virion_native_graph::segments(number)+1),0.f);
        for(size_t point=0;point<result.size();++point)
            result[point]=host.values[size_t(virion_native_graph::parameter(number,int(point)))].load();
        return result;
    };
    const auto changed=[&](int number,const auto& before) {
        return pump([&]{
            if(!plugin->visualsReady())return false;
            const auto current=graph(number);
            for(size_t point=0;point<current.size();++point)
                if(current[point]!=plugin->getNormalised(virion_native_graph::parameter(number,int(point))))return false;
            return current!=before;
        });
    };
    constexpr int wave=0,filter=3,lfo=5;
    const auto cycles=[](const auto& points){int count=0;for(size_t point=1;point<points.size();++point)if(points[point-1]>=.5f && points[point]<.5f)++count;return count;};
    const int initialCycles=cycles(graph(wave));check(initialCycles>=2,"oscillator scope shows several periods at the C4 reference");
    auto before=graph(wave);plugin->set(indexOf(*plugin,"oscillator1Semitones"),12);
    check(changed(wave,before) && cycles(graph(wave))>initialCycles,"tuning changes the number of periods in the time window");
    before=graph(wave);plugin->set(indexOf(*plugin,"pulseWidth"),80);
    check(changed(wave,before),"oscillator edits reach cached normalized y points");
    plugin->set(kUIPageIndex,6);check(idlePump([&]{return plugin->visualsReady();}),"filter page refreshes on entry");
    before=graph(filter);plugin->set(indexOf(*plugin,"cutoffHz"),7000);
    check(idlePump([&]{return plugin->visualsReady() && graph(filter)!=before;}),"filter edits reach cached scalar geometry with no audio processing");
    plugin->set(indexOf(*plugin,"cutoffHz"),2000);plugin->set(1,60);
    const int effective=indexOf(*plugin,"visual.filter0.cutoff");
    check(pump([&]{return std::abs(plugin->get(effective)-2000*std::exp2(.8))<.01 && host.values[size_t(effective)].load()==plugin->getNormalised(effective);}),"effective filter readout includes the brightness macro and reaches the host");
    plugin->set(kUIPageIndex,10);check(idlePump([&]{return plugin->visualsReady();}),"LFO page refreshes on entry");
    before=graph(lfo);plugin->set(indexOf(*plugin,"lfo0.waveform"),1);
    check(changed(lfo,before),"LFO shape edits reach cached scalar geometry");
    before=graph(lfo);plugin->set(indexOf(*plugin,"lfo0.rateHz"),3);
    check(changed(lfo,before),"LFO rate changes the one-second display");
    plugin->set(indexOf(*plugin,"lfo0.tempoSync"),1);plugin->set(indexOf(*plugin,"lfo0.beatsPerCycle"),2);
    ctx.transport.tempoValid=true;ctx.transport.bpm=120;
    check(pump([&]{return plugin->visualsReady() && graph(lfo)!=before;}),"synced LFO reaches the cached host");
    before=graph(lfo);ctx.transport.bpm=60;
    check(changed(lfo,before),"transport tempo updates synced LFO geometry");
    for(const int row:kBrowserRows)plugin->setNormalised(row,.73f);
    plugin->process(ctx);
    for(const int row:kBrowserRows)check(plugin->getInt(row)>0 && plugin->getInt(row)<=plugin->numPrograms(),"display-only browser rows are rebuilt after external writes");
    plugin->set(kBrowserNextIndex,1);
    check(pump([&]{return plugin->getInt(kBrowserPageIndex)==1 && host.values[kBrowserCountIndex].load()==plugin->getNormalised(kBrowserCountIndex);}),"browser page changes invalidate the host count display");
    plugin->set(kUIPageIndex,6);
    check(pump([&]{return plugin->visualsReady();}),"filter geometry settles before a saved-state test");
    const auto savedGraph=graph(filter);const auto saved=plugin->internalSaveState();
    std::array<float,kParamCount> savedValues{};
    for(int index=0;index<kParamCount;++index)savedValues[size_t(index)]=plugin->getNormalised(index);
    plugin->set(indexOf(*plugin,"cutoffHz"),300);
    check(idlePump([&]{return plugin->visualFramePending();}),"obsolete scalar notifications are queued before state restoration");
    check(plugin->internalLoadState(saved.data(),saved.size()),"state restores with older scalar geometry queued");plugin->reset();
    plugin->process(ctx);plugin->process(ctx);
    for(const int index:kPatchParameters)
        check(plugin->getNormalised(index)==savedValues[size_t(index)],"queued graph work never overwrites freshly restored audio inputs");
    check(idlePump([&]{return plugin->visualsReady();}),"restored patch reaches settled scalar readiness while audio is idle");
    check(graph(filter)==savedGraph,"obsolete queued scalar geometry cannot survive final restored readiness");
    for(int graph=3;graph<5;++graph)for(int point=0;point<=virion_native_graph::segments(graph);++point) {
        const int index=virion_native_graph::parameter(graph,point);
        check(host.values[size_t(index)].load()==plugin->getNormalised(index),"settled restore matches every visible filter scalar in the retained cached host");
    }
    check(host.parameterCallbacks[kVisualFrameIndex].load()==0,"cached native geometry never depends on a frame selector");
    for(const int index:kVisualBank1)check(host.parameterCallbacks[size_t(index)].load()==0,"cached native geometry never publishes the retained inactive bank");
    check(host.audioCallbacks.load()==0,"display host callbacks never run on the audio thread");
    check(host.rebuilds.load()==0,"graphic updates do not rebuild and dismiss the active choice panel");
    check(host.maxTickNotifications.load()<=int(Virion::visualHostUpdateBudget),"all scalar and ordinary host notifications share the worker tick budget");
}

void testLazyGraphPages() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,32);
    const auto wait=[&](auto predicate){for(int tick=0;tick<1200;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}return false;};
    check(wait([&]{return plugin->visualsReady();}),"initial non-graph page settles");
    check(plugin->visualComputeCount()==0 && host.graphCallbacks.load()==0,"hidden graph pages do not compute or notify at startup");
    std::array<float,virion_native_graph::pointCount> hidden{};
    for(size_t point=0;point<hidden.size();++point)hidden[point]=plugin->getNormalised(virion_native_graph::parameters()[point]);
    plugin->set(indexOf(*plugin,"oscillator1Semitones"),12);
    check(wait([&]{return plugin->visualsReady();}),"sound edits settle on a page with no graphs");
    check(plugin->visualComputeCount()==0 && host.graphCallbacks.load()==0,"hidden sound edits leave all graph computation lazy");
    for(size_t point=0;point<hidden.size();++point)check(plugin->getNormalised(virion_native_graph::parameters()[point])==hidden[point],"hidden scalar caches retain their last values");
    plugin->set(kUINavigationOpenIndex,1);plugin->set(kUIPageIndex,2);
    check(!plugin->getBool(kUINavigationOpenIndex),"a page selection closes the page picker immediately");
    check(wait([&]{return plugin->visualsReady();}),"source page computes a fresh current-patch snapshot on entry");
    bool changed=false;
    for(int graph=0;graph<7;++graph)for(int point=0;point<=virion_native_graph::segments(graph);++point) {
        const int index=virion_native_graph::parameter(graph,point);
        if(graph==0)changed=changed || plugin->getNormalised(index)!=hidden[size_t(virion_native_graph::offset(graph)+point)];
        else check(host.parameterCallbacks[size_t(index)].load()==0 && plugin->getNormalised(index)==hidden[size_t(virion_native_graph::offset(graph)+point)],"entry publishes only the visible source graph");
    }
    check(changed && plugin->get(indexOf(*plugin,"oscillator1Semitones"))==12,"entry uses the latest sound controls rather than a previous preset snapshot");
    plugin->set(kUINavigationOpenIndex,1);
    check(wait([&]{return plugin->visualsReady();}),"picker opening cancels visible graph work");
    const auto count=plugin->visualComputeCount();const auto callbacks=host.graphCallbacks.load();
    plugin->set(indexOf(*plugin,"oscillator1Semitones"),-12);
    check(wait([&]{return plugin->visualsReady();}),"sound edits settle while the picker covers every page");
    check(plugin->visualComputeCount()==count && host.graphCallbacks.load()==callbacks,"the page picker hides all graphs from computation and publication");
    plugin->set(kUINavigationOpenIndex,0);
    check(wait([&]{return plugin->visualsReady() && plugin->visualComputeCount()>count;}),"closing the picker refreshes its current page from the latest sound");
    plugin->set(kUIPageIndex,6);
    check(wait([&]{return plugin->visualFramePending();}),"filter page has a bounded multi-tick scalar queue");
    unsigned filters=0;for(int graph=3;graph<5;++graph)for(int point=0;point<=288;++point)filters+=host.parameterCallbacks[size_t(virion_native_graph::parameter(graph,point))].load();
    plugin->set(kUIPageIndex,10);
    check(wait([&]{return plugin->visualsReady();}),"a newer LFO page cancels the prior filter queue");
    unsigned finalFilters=0;for(int graph=3;graph<5;++graph)for(int point=0;point<=288;++point)finalFilters+=host.parameterCallbacks[size_t(virion_native_graph::parameter(graph,point))].load();
    check(finalFilters<=filters+1,"only an already in-flight filter callback may finish after a page switch");
    plugin->setProgram(17);plugin->setProgram(19);plugin->set(kUIPageIndex,3);
    check(wait([&]{return plugin->visualsReady();}),"rapid preset and page changes settle to the newest target");
    check(plugin->currentProgram()==19 && plugin->uiPage()==3,"preset sound selection remains immediate and page state remains independent");
    for(int point=0;point<=96;++point) {
        const int index=virion_native_graph::parameter(1,point);
        check(host.values[size_t(index)].load()==plugin->getNormalised(index),"the final visible source cache matches the latest preset");
    }
    std::string version;check(plugin->formatValue(kVisualFrameIndex,0,version) && version=="0.1.12","the visible runtime version comes from the loaded binary");
}
void testPageQLinkProxies() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto subject=std::make_unique<Virion>(),reference=std::make_unique<Virion>();
    effect.object=subject.get();subject->effect_=&effect;subject->host_=&CachedHost::callback;
    subject->prepare(48000,32);reference->prepare(48000,32);
    const auto wait=[&](auto predicate){for(int tick=0;tick<1200;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}return false;};
    const auto settled=[&]{return subject->uiProxyMirrorsReady() && subject->visualsReady();};
    std::array<float,32> sl{},sr{},rl{},rr{};float* so[]{sl.data(),sr.data()};float* ro[]{rl.data(),rr.data()};
    mpc::ProcessContext sc;sc.outputs=so;sc.numOutputs=2;sc.numFrames=32;sc.sampleRate=48000;auto rc=sc;rc.outputs=ro;
    subject->process(sc);reference->process(rc);
    for(int page=0;page<int(kUIPageQLinkTargets.size());++page) {
        subject->set(kUIPageIndex,float(page));reference->set(kUIPageIndex,float(page));
        check(wait(settled),"each raw page binds its original hardware targets while idle");
        for(size_t slot=0;slot<16;++slot) {
            const int proxy=kUIQLinkParameters[slot],target=kUIPageQLinkTargets[size_t(page)][slot];
            check(subject->uiQLinkTarget(proxy)==target,"every original assigned Q-Link remains safe and assigned on its page");
            if(target<0) {
                std::array<float,kPatchParameters.size()> before{};
                for(size_t i=0;i<before.size();++i)before[i]=subject->getNormalised(kPatchParameters[i]);
                subject->setNormalised(proxy,.73f);
                check(subject->getNormalised(proxy)==0,"unassigned proxies correct to zero immediately");
                for(size_t i=0;i<before.size();++i)check(subject->getNormalised(kPatchParameters[i])==before[i],"unassigned proxies never change sound controls");
                continue;
            }
            const float incoming=.37f;
            const bool realEdit=incoming!=subject->getNormalised(proxy);
            const auto& binding=reference->param(target);
            const float normal=binding.kind==mpc::Param::Kind::Float?incoming:binding.toNormalised(binding.toPlain(incoming));
            if(realEdit)reference->setNormalised(target,normal);
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            subject->setNormalised(proxy,incoming);subject->process(sc);
            allocation_probe::trackAllocations=false;reference->process(rc);
            check(!allocation_probe::allocations,"hardware proxy routing and its audio reconciliation remain allocation-free");
            check(subject->getNormalised(target)==reference->getNormalised(target) && virion::samePatch(subject->audiblePatch(),reference->audiblePatch()),"each proxy uses the original target setter and preserves direct-control sound semantics");
            for(const int index:kPatchParameters)check(subject->getNormalised(index)==reference->getNormalised(index),"proxy control aliases reconcile exactly like direct controls");
            check(wait([&]{return subject->uiProxyMirrorsReady() && subject->getNormalised(proxy)==subject->getNormalised(target);}),"hardware readback mirrors the target normalized value without audio polling");
            char name[64]{};virionDispatcher(&effect,effGetParamName,proxy,0,name,0);
            check(std::string(name)==reference->param(target).name.substr(0,31),"queried proxy labels resolve to immutable target metadata");
            check(subject->param(proxy).kind==mpc::Param::Kind::Float,"proxy metadata storage remains fixed across page changes");
        }
    }
    subject->set(kUIPageIndex,2);check(wait(settled),"source page proxy mirrors settle before picker guard");
    const auto before=subject->audiblePatch();const float algorithm=subject->getNormalised(kOscillatorTypeParameters[0]);
    subject->set(kUINavigationOpenIndex,1);subject->setNormalised(kUIQLinkParameters[0],.9f);subject->process(sc);
    check(subject->getNormalised(kOscillatorTypeParameters[0])==algorithm && virion::samePatch(before,subject->audiblePatch()),"hardware proxies cannot edit underlying controls while the page picker is open");
    subject->setNormalised(0,.23f);subject->process(sc);
    check(subject->getNormalised(0)==.23f,"direct sound automation remains active while the picker is open");
    subject->set(kUINavigationOpenIndex,0);check(wait(settled),"closing the picker rebinds hardware readback");
    std::array<float,kPatchParameters.size()> canonical{};for(size_t i=0;i<canonical.size();++i)canonical[i]=subject->getNormalised(kPatchParameters[i]);
    std::vector<uint8_t> stored;
    {Virion::ChoiceRestoreScope guard(*subject);for(const int proxy:kUIQLinkParameters)subject->setNormalised(proxy,.99f);stored=subject->internalSaveState();}
    check(subject->internalLoadState(stored.data(),stored.size()),"snapshots with arbitrary proxy cache values restore");subject->reset();subject->process(sc);
    for(size_t i=0;i<canonical.size();++i)check(subject->getNormalised(kPatchParameters[i])==canonical[i],"restored proxy fields never route into audio targets");
    check(wait(settled),"restored proxies reproject from the canonical current page");
}
void testImportedQLinkMirrorEcho() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,32);
    host.echoQLinkProxies.store(true);
    std::array<float,32> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=32;ctx.sampleRate=48000;
    const auto wait=[&](auto predicate){for(int tick=0;tick<1000;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(2));if(predicate())return true;}return false;};
    for(int program=0;program<256;++program) {
        plugin->setProgram(program);plugin->reset();plugin->process(ctx);
        const auto audible=plugin->audiblePatch();
        std::array<float,kParamCount> before{};for(int index=0;index<kParamCount;++index)before[size_t(index)]=plugin->getNormalised(index);
        const unsigned routing=plugin->sourcePhaseRoutingMask();
        for(const int page:{2,3,4}) {
        plugin->set(kUIPageIndex,float(page));
        check(wait([&]{return plugin->uiProxyMirrorsReady();}),"fresh imported source page mirrors bind while audio is idle");
        unsigned callbacks=0;for(const int proxy:kUIQLinkParameters)callbacks+=host.parameterCallbacks[size_t(proxy)].load();
        for(const int proxy:kUIQLinkParameters)plugin->queueTestHostUpdate(proxy);
        check(wait([&]{unsigned now=0;for(const int proxy:kUIQLinkParameters)now+=host.parameterCallbacks[size_t(proxy)].load();return now>=callbacks+16;}),"every mirrored proxy callback is synchronously echoed by the fake host");
        for(const int index:kPatchParameters)check(plugin->getNormalised(index)==before[size_t(index)],"idle page navigation and mirrored callbacks preserve every native input before an audio step");
        plugin->process(ctx);
        check(plugin->sourcePhaseRoutingMask()==routing,"navigation and mirrored callbacks preserve per-source native routing");
        check(virion::samePatch(audible,plugin->audiblePatch()),"opening imported pages and echoing every proxy never activates native or Key Follow overrides");
        for(const int index:kPatchParameters)check(plugin->getNormalised(index)==before[size_t(index)],"all 256 imported native snapshots survive proxy mirror echoes unchanged");
        for(const auto* group:{&kOscillatorNativeRequiredParameters,&kWavetableNativeOptInParameters})for(const int index:*group)
            check(plugin->getNormalised(index)==before[size_t(index)],"proxy mirrors preserve imported native provenance metadata");
        }
    }
    plugin->set(kUIPageIndex,0);
    check(wait([&]{return plugin->uiProxyMirrorsReady();}),"page mirrors settle before a concurrent user input");
    const int proxy=kUIQLinkParameters[12],target=kUIPageQLinkTargets[0][12];
    host.raceProxyValue.store(.731f);host.raceProxyInput.store(proxy);plugin->queueTestHostUpdate(proxy);
    check(wait([&]{return plugin->getNormalised(target)==.731f && host.values[size_t(proxy)].load()==.731f;}),
          "a real user input racing an older worker readback survives that callback's echo");
    plugin->process(ctx);
    const auto audible=plugin->audiblePatch();
    check(wait([&]{return plugin->uiProxyMirrorsReady();}),"old page proxy mirrors settle before a crossing echo");
    host.switchPageOnProxy.store(2);plugin->queueTestHostUpdate(kUIQLinkParameters[0]);
    check(wait([&]{return plugin->uiPage()==2 && plugin->uiProxyMirrorsReady();}),"an in-flight old-page callback may cross into a new page");
    plugin->process(ctx);check(virion::samePatch(audible,plugin->audiblePatch()),"own in-flight callbacks cannot route their old value to a new page target");
    std::cout<<"PASS: all 256 imported programs survive all 3 source pages and synchronous cross-page proxy echoes\n";
}

struct FactorySetterCounter {
    inline static std::atomic<unsigned> count{0};
    static void observe(int){count.fetch_add(1,std::memory_order_relaxed);}
};
void testFactoryPresetApply() {
    std::array<bool,kParamCount> transient{};
    for(const auto* group:{&kVisualBank0,&kVisualBank1})for(const int index:*group)transient[size_t(index)]=true;
    for(const int index:kScopeWindowParameters)transient[size_t(index)]=true;
    for(const int index:kNativeCurveEndParameters)transient[size_t(index)]=true;
    transient[kNativeCurveTimeIndex]=true;transient[kVisualFrameIndex]=true;
    transient[kUIPageIndex]=true;transient[kUINavigationOpenIndex]=true;
    for(const int index:kUIQLinkParameters)transient[size_t(index)]=true;
    const auto state=[&](Virion& plugin) {
        auto bytes=plugin.internalSaveState();size_t position=12;
        for(int index=0;index<kParamCount;++index) {
            const size_t length=bytes[position++];position+=length;
            if(transient[size_t(index)])std::fill_n(bytes.begin()+std::ptrdiff_t(position),8,uint8_t(0));
            position+=8;
        }
        return bytes;
    };
    auto subject=std::make_unique<Virion>(),reference=std::make_unique<Virion>();
    std::array<float,kParamCount> preserved{};
    for(int index=0;index<kUIPageIndex;++index)if(transient[size_t(index)]) {
        preserved[size_t(index)]=float((index%13)+1)/16;
        subject->setNormalised(index,preserved[size_t(index)]);
    }
    subject->set(kUIPageIndex,2);subject->set(kUINavigationOpenIndex,1);
    subject->setProgram(17);
    check(subject->uiPage()==2 && subject->getBool(kUINavigationOpenIndex),"sound presets preserve the current page and picker state");
    for(int index=0;index<kUIPageIndex;++index)if(transient[size_t(index)])
        check(subject->getNormalised(index)==preserved[size_t(index)],"sound preset apply retains all graph displays before their worker starts");
    subject->prepare(48000,32);reference->prepare(48000,32);
    std::array<float,32> sl{},sr{},rl{},rr{};float* so[]{sl.data(),sr.data()};float* ro[]{rl.data(),rr.data()};
    const auto note=mpc::MidiEvent::noteOn(0,69,100);
    mpc::ProcessContext sc;sc.outputs=so;sc.numOutputs=2;sc.numFrames=32;sc.sampleRate=48000;sc.midi=&note;sc.numMidiEvents=1;
    auto rc=sc;rc.outputs=ro;
    AEffect factoryEffect{};factoryEffect.object=subject.get();
    const unsigned retained=unsigned(std::count(transient.begin(),transient.end(),false));
    for(int program=0;program<256;++program) {
        FactorySetterCounter::count.store(0);reference->setParameterObserver(&FactorySetterCounter::observe);
        {Virion::ChoiceRestoreScope guard(*reference);reference->mpc::Plugin::setProgram(program);}
        reference->setParameterObserver(nullptr);
        check(FactorySetterCounter::count.load()==kParamCount,"full-setter oracle visits every saved program field");
        reference->reset();reference->process(rc);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        FactorySetterCounter::count.store(0);subject->setParameterObserver(&FactorySetterCounter::observe);
        virionDispatcher(&factoryEffect,effSetProgram,0,program,nullptr,0);
        subject->setParameterObserver(nullptr);
        check(FactorySetterCounter::count.load()==retained,"native program dispatcher applies only the retained persistent/native/UI fields");
        subject->reset();subject->process(sc);
        allocation_probe::trackAllocations=false;
        check(!allocation_probe::allocations,"factory apply and first sound block remain allocation-free");
        check(subject->currentProgram()==program && virion::samePatch(subject->audiblePatch(),reference->audiblePatch()),
              "all 256 optimized factory programs retain the full-setter native patch");
        check(sl==rl && sr==rr,"all 256 factory programs retain exact note-on audio outcomes");
        for(int index=0;index<kParamCount;++index) {
            if(!transient[size_t(index)])check(subject->getNormalised(index)==reference->getNormalised(index),"factory apply preserves every persistent/native/UI alias including optional metadata");
        }
        check(state(*subject)==state(*reference),"all 256 factory saved states differ only in explicitly transient graph displays");
    }
    std::cout<<"Factory program setter calls: "<<kParamCount<<" -> "<<retained<<'\n';
    std::cout<<"PASS: all 256 factory programs match full-setter persistent states, native patches and note-on audio; transient graphs retained, no allocations\n";
}
void testPresetNotificationCoalescing() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>();
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,32);
    const auto idle=[&](auto predicate){for(int tick=0;tick<1000;++tick){std::this_thread::sleep_for(std::chrono::milliseconds(5));if(predicate())return true;}return false;};
    check(idle([&]{return plugin->visualsReady();}),"coalescing probe starts with settled graph notifications");
    auto tick=plugin->visualWorkerTick();check(idle([&]{return plugin->visualWorkerTick()>=tick+3;}),"coalescing probe drains initial metadata");
    const auto scans=plugin->hostUpdateScanCount();tick=plugin->visualWorkerTick();
    check(idle([&]{return plugin->visualWorkerTick()>=tick+4;}),"idle coalescing probe observes four worker ticks");
    check(plugin->hostUpdateScanCount()==scans,"idle worker ticks skip the full pending-parameter scan");
    const int index=kBrowserStatusIndex;const auto callbacks=host.parameterCallbacks[size_t(index)].load();
    host.queueDuringCallback.store(index);host.queueCallbackTrigger.store(index);plugin->queueTestHostUpdate(index);
    check(idle([&]{return host.parameterCallbacks[size_t(index)].load()==callbacks+2;}),"an update enqueued inside its own host callback survives the completed scan");
    std::array<float,32> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=32;ctx.sampleRate=48000;
    plugin->process(ctx);const int initial=plugin->currentProgram();
    const auto refreshes=plugin->browserRefreshCount();
    for(int block=0;block<4;++block)plugin->process(ctx);
    check(plugin->browserRefreshCount()==refreshes,"unchanged audio blocks do not refresh browser metadata");
    const int selected=initial==0?1:0;
    const int expected=plugin->getInt(kBrowserRows[size_t(selected)])-1;
    {Virion::ChoiceRestoreScope guard(*plugin);
        plugin->set(kBrowserLoads[size_t(selected)],1);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;plugin->process(ctx);allocation_probe::trackAllocations=false;
        check(!allocation_probe::allocations && plugin->currentProgram()==initial,"browser apply defers without waiting or allocating while a bulk restore owns its gate");
    }
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;plugin->process(ctx);allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations && plugin->currentProgram()==expected,"deferred browser selection applies the requested program allocation-free after the bulk guard releases");
    const auto beforeRefresh=plugin->browserRefreshCount();
    for(const int row:kBrowserRows)plugin->setNormalised(row,0);
    plugin->process(ctx);plugin->process(ctx);
    check(plugin->getInt(kBrowserRows[0])>0 && plugin->browserRefreshCount()==beforeRefresh+1,
          "multiple external browser-row writes coalesce into one canonical metadata refresh");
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
        // Legacy chunks contain stale display aliases without a pending-edit
        // extension. A current save intentionally preserves a new UI edit.
        const auto stale=parameterPrefixState(*plugin,kParamCount);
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
void testHeldNoteLiveEdits(bool requireNative=false) {
    using namespace virion;
    using Audio=std::array<std::array<float,128>,2>;
    constexpr std::array<const char*,9> names{{"Classic Shape","Wave Select","Pulse Width","Cutoff","Resonance","Mix","Detune","confirmed source algorithm","native FM mode"}};
    unsigned covered=0;
    for(size_t scenario=0;scenario<names.size();++scenario) {
        auto edited=std::make_unique<Virion>(),reference=std::make_unique<Virion>();
        if(scenario>=7 && !edited->nativeOscillatorsReady()) {
            check(!requireNative,"complete held-note native source/FM coverage requires the native oscillator fixture");
            continue;
        }
        Patch patch;patch.oscillator1=patch.oscillator2=Waveform::classic;patch.oscillatorMix=0;patch.detuneCents=0;
        patch.ti2OscInitPhase=1;patch.amplitude={0,0,1,0};patch.gain=.02;
        patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;patch.ti2ClassicFilters=false;
        if(scenario==2)patch.classicShapes[0]=1;
        if(scenario==3 || scenario==4) {
            patch.oscillator1=Waveform::saw;patch.filter1Mode=FilterMode::lowpass12;patch.cutoffHz=scenario==3?6000:1200;
        }
        if(scenario==5){patch.oscillator1=Waveform::sine;patch.oscillator2=Waveform::triangle;patch.oscillatorMix=.25;}
        if(scenario==6){patch.oscillator1=patch.oscillator2=Waveform::sine;patch.oscillatorMix=1;}
        if(scenario==7){patch.hyperDensity[0]=127;patch.hyperSpread[0]=64;}
        if(scenario==8) {
            patch.oscillator1=patch.oscillator2=Waveform::wavetable;patch.oscillatorMix=1;
            patch.ti2WaveFmAmount=64;
        }
        Audio actual{},expected{};
        const auto process=[&](Virion& plugin,Audio& audio,bool note,bool held) {
            float* outputs[]{audio[0].data(),audio[1].data()};
            const auto event=mpc::MidiEvent::noteOn(0,69,100,0);
            mpc::ProcessContext context;context.outputs=outputs;context.numOutputs=2;context.numFrames=128;context.sampleRate=48000;
            if(note){context.midi=&event;context.numMidiEvents=1;}
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;plugin.process(context);allocation_probe::trackAllocations=false;
            check(!allocation_probe::allocations,"held-note UI reconciliation and rendering allocate no audio-thread memory");
            check(plugin.ready(),"held-note test keeps every active source resource available");
            if(held)check(plugin.activeVoices()==1,"live UI edits preserve the existing voice with no further note-on or reset");
            for(const auto& channel:audio)for(const float value:channel)check(std::isfinite(value),"held-note live edits render finite audio");
        };
        const auto values=valuesForPatch(patch);
        for(auto* plugin:{edited.get(),reference.get()}) {
            loadPatchFixture(*plugin,values);
            plugin->prepare(48000,128);
            process(*plugin,actual,false,false);
            // Enable the native FM backend before note-on, isolating the held
            // mode edit from the separate explicit native opt-in operation.
            if(scenario==8){plugin->set(kWavetableFMModeUIIndex,0);process(*plugin,actual,false,false);}
        }
        process(*edited,actual,true,true);process(*reference,expected,true,true);
        for(int block=0;block<8;++block){process(*edited,actual,false,true);process(*reference,expected,false,true);}
        check(actual==expected && energy(actual[0].data(),actual[0].size())>1e-12,
            "held-note edits start from synchronized, audible twin renderers");
        const auto before=edited->audiblePatch();
        const ChoicePanelBinding* sourceChoice=nullptr;
        if(scenario==7) {
            for(const auto& binding:kChoicePanelBindings)if(binding.target==kOscillatorTypeParameters[0])sourceChoice=&binding;
            check(sourceChoice,"live source selection uses its actual choice-panel binding");
            edited->set(sourceChoice->open,1);edited->set(sourceChoice->cursor,1);
            process(*edited,actual,false,true);process(*reference,expected,false,true);
            check(actual==expected && samePatch(before,edited->audiblePatch()),"browsing a source algorithm keeps the held voice audio and DSP patch unchanged");
            edited->set(sourceChoice->confirm,edited->getBool(sourceChoice->confirm)?0.f:1.f);
        } else {
            int target=0;float value=0;
            switch(scenario) {
                case 0:target=kClassicUIShapeParameters[0];value=25;break;
                case 1:target=kClassicDualParameters[0];value=1.f/63;break;
                case 2:target=kClassicDualParameters[0];value=.5f;break;
                case 3:target=indexOf(*edited,"cutoffHz");value=600;break;
                case 4:target=indexOf(*edited,"resonanceQ");value=5;break;
                case 5:target=indexOf(*edited,"oscillatorMix");value=80;break;
                case 6:target=indexOf(*edited,"detuneCents");value=37;break;
                default:target=kWavetableFMModeUIIndex;value=1;break;
            }
            edited->set(target,value);
        }
        check(samePatch(before,edited->audiblePatch()),"UI setters stage held-note input until the next audio block");
        // Deliberately render immediately: no new MIDI, reset, sleep, worker
        // readiness check or graph completion sits between edit and DSP use.
        process(*edited,actual,false,true);process(*reference,expected,false,true);
        const auto& audible=edited->audiblePatch();bool mapped=false;
        switch(scenario) {
            case 0:mapped=std::abs(audible.classicShapes[0]-32.0/127)<1e-6;break;
            case 1:mapped=audible.classicWaveIds[0]==1 && std::abs(audible.classicWaveBlends[0])<1e-6;break;
            case 2:mapped=audible.ti2ClassicPulseWidth && std::abs(audible.pulseWidth-.25)<1e-6;break;
            case 3:mapped=std::abs(audible.cutoffHz-600)<.01;break;
            case 4:mapped=std::abs(audible.resonanceQ-5)<1e-6;break;
            case 5:mapped=std::abs(audible.oscillatorMix-.8)<1e-6;break;
            case 6:mapped=std::abs(audible.detuneCents-37)<1e-6;break;
            case 7:mapped=audible.oscillator1==Waveform::saw && audible.ti2HyperSaw[0] && !edited->getBool(sourceChoice->open);break;
            default:mapped=audible.ti2WaveFmMode==1 && (edited->sourcePhaseRoutingMask()&2u)!=0;break;
        }
        if(!mapped)std::cerr<<"held-note mapping: "<<names[scenario]<<'\n';
        check(mapped,"active UI edit reaches the audible DSP patch by the next process block");
        double delta=0;
        for(size_t channel=0;channel<actual.size();++channel)for(size_t frame=0;frame<actual[channel].size();++frame)
            delta=std::max(delta,std::abs(double(actual[channel][frame])-expected[channel][frame]));
        if(delta<=1e-8)std::cerr<<"held-note audio: "<<names[scenario]<<" delta="<<delta<<'\n';
        check(delta>1e-8,"active held-note edit changes rendered audio in the next block compared with its untouched twin");
        ++covered;
    }
    std::cout<<"PASS: held-note live edits "<<covered<<"/9 (Shape, Wave Select/PW, cutoff/resonance, Mix/Detune"<<(covered==9?", confirmed native source and FM mode":", native source/FM require oscillator resources")<<")\n";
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
        loadPatchFixture(*plugin,values);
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
        loadPatchFixture(*plugin,values);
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
        loadPatchFixture(*plugin,values);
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
        loadPatchFixture(*plugin,values);
        plugin->prepare(48000,128);plugin->process(ctx);
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
        check(plugin->ready(),"ordinary wavetable may use the fixture's sampled fallback for a missing decoded identity");
        const auto checkMissing=[&] {
            check(!plugin->ready(),"editing native wavetable controls rejects a missing decoded identity instead of ignoring the edit");
            std::string text;check(plugin->formatValue(kResourceStatusIndex,plugin->get(kResourceStatusIndex),text) && text=="MISSING NATIVE OSCILLATOR TABLES","edited wavetable identifies its missing native resource honestly");
        };
        const auto fallback=[&] {
            loadPatchFixture(*plugin,values);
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
    if(argc==2 && std::string(argv[1])=="--held-note-live-edit-test"){testHeldNoteLiveEdits(true);return 0;}
    if(argc==2 && (std::string(argv[1])=="--runtime-graph-test" || std::string(argv[1])=="--native-graph-test")){testNativeGraphScalars();testGraphInputDirtyGating();testCachedHostRefresh();return 0;}
    if(argc==2 && std::string(argv[1])=="--choice-restore-test"){testChoiceRestoreDuringAudio();return 0;}
    if(argc==2 && std::string(argv[1])=="--choice-wheel-test"){testChoiceWheel();return 0;}
    if(argc==2 && std::string(argv[1])=="--page-proxy-test"){testLazyGraphPages();testPageQLinkProxies();return 0;}
    if(argc==2 && std::string(argv[1])=="--page-proxy-echo-test"){testImportedQLinkMirrorEcho();return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-preset-test"){testFactoryPresetApply();testPresetNotificationCoalescing();return 0;}
    if(argc==2 && std::string(argv[1])=="--choice-echo-probe")return probeChoiceWheelEcho()?0:1;
    if(argc==2 && std::string(argv[1])=="--choice-ui-test"){testChoicePanelClose();testChoiceWheel();testChoiceRestoreDuringAudio();return 0;}
    if(argc==2 && std::string(argv[1])=="--idle-save-probe")return probeIdleSaveEdits()?0:1;
    if(argc==2 && std::string(argv[1])=="--canonical-ui-state-test"){testCanonicalUIExtras();return 0;}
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
    testHeldNoteLiveEdits();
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
    testCanonicalUIExtras();
    check(probeIdleSaveEdits(),"all thirteen idle-save control families retain their processed semantics");
    testChoicePanelClose();
    testChoiceWheel();
    check(probeChoiceWheelEcho(),"same-value cursor/page host echoes quiesce after their initial notifications");
    testChoiceRestoreDuringAudio();
    testIdleClassicDisplayProjection();
    testSourceLayoutAliases();
    testNativeGraphScalars();testGraphInputDirtyGating();
    testCachedHostRefresh();
    testFactoryPresetApply();testPresetNotificationCoalescing();
    testLazyGraphPages();testPageQLinkProxies();testImportedQLinkMirrorEcho();
    std::cout<<"PASS: cached-host graphic refresh and notifications, all "<<offset<<" bindings, "<<kEditableParameters.size()<<" editable parameters, full ranges, macros, sample offsets, host blocks and resource failure/recovery\n";
}
