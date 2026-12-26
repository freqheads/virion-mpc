#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "../include/virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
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
    std::array<std::atomic<unsigned>,kParamCount> physicalParameterCallbacks{};
    std::atomic<unsigned> highParameterCallbacks{0};
    std::atomic<int> notifications{0},notificationCallbacks{0},graphCallbacks{0},audioCallbacks{0},rebuilds{0},equalUpdatesDropped{0};
    std::atomic<bool> echoQLinkProxies{false};
    std::atomic<int> switchPageOnProxy{-1},raceProxyInput{-1};
    std::atomic<float> raceProxyValue{0};
    std::atomic<int> echoSharedKnob{-1},sharedEchoSelector{-1};
    std::atomic<float> sharedEchoSelection{0};
    std::atomic<unsigned> sharedEchoes{0};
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
    std::atomic<unsigned> headerQueries{0},headerDuringRestore{0};
    struct FilterEvent {int index;float value;uint64_t tick;int visible;bool complete;};
    std::atomic<bool> captureFilterEvents{false},pauseNextFilterCallback{false},filterCallbackPaused{false},resumeFilterCallback{false};
    std::atomic<int> pauseFilterParameter{-1};
    mutable std::mutex filterEventMutex;
    std::vector<FilterEvent> filterEvents;
    std::array<std::array<float,kNativeFilterPreviewParameters[0].size()>,2> pendingPreviewValues{};
    std::array<bool,2> pendingPreviewCaptured{};
    std::atomic<unsigned> visibleFilterWrites{0};
    std::atomic<int> oscillatorsBeforeFirstFilterDetail{-1};
    void resetFilterExpectations() {
        std::lock_guard<std::mutex> lock(filterEventMutex);pendingPreviewCaptured.fill(false);
    }
    std::vector<FilterEvent> recordedFilterEvents(bool includeState=false)const {
        std::lock_guard<std::mutex> lock(filterEventMutex);
        if(includeState)return filterEvents;
        std::vector<FilterEvent> result;
        for(const auto& event:filterEvents)if(event.index!=kNativeFilterPreviewIndex && event.index!=kNativeFilterFrameIndex)result.push_back(event);
        return result;
    }
    mutable std::mutex headerMutex;
    bool headerUsesIndexedName=false;
    int headerProgram=-1;
    std::string headerName;
    void queryHeader(AEffect* effect) {
        if(!effect->dispatcher)return;
        const int program=int(effect->dispatcher(effect,effGetProgram,0,0,nullptr,0));
        char name[64]{};
        if(headerUsesIndexedName)effect->dispatcher(effect,effGetProgramNameIndexed,program,0,name,0);
        else effect->dispatcher(effect,effGetProgramName,0,0,name,0);
        {std::lock_guard<std::mutex> lock(headerMutex);headerProgram=program;headerName=name;}
        headerQueries.fetch_add(1,std::memory_order_release);
    }
    std::pair<int,std::string> header()const {
        std::lock_guard<std::mutex> lock(headerMutex);return {headerProgram,headerName};
    }
    std::thread::id audioThread=std::this_thread::get_id();
    inline static const auto graphParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:virion_native_graph::parameters())result[size_t(index)]=true;
        for(const auto& bank:kNativeFilterPreviewParameters)for(const int index:bank)result[size_t(index)]=true;
        for(const auto& source:kNativeTableParameters)for(const int index:source)result[size_t(index)]=true;
        for(const int index:kNativeTableAvailableParameters)result[size_t(index)]=true;
        for(const int index:kNativeTableSingleParameters)result[size_t(index)]=true;
        return result;
    }();
    inline static const auto filterGraphParameters=[] {
        std::array<bool,kParamCount> result{};
        for(int graph=3;graph<5;++graph)for(int point=0;point<=virion_native_graph::segments(graph);++point)
            result[size_t(virion_native_graph::parameter(graph,point))]=true;
        for(const auto& bank:kNativeFilterPreviewParameters)for(const int index:bank)result[size_t(index)]=true;
        return result;
    }();
    inline static const auto filterLayers=[] {
        std::array<int,kParamCount> result{};result.fill(-1);
        for(int graph=3;graph<5;++graph)for(int point=0;point<=virion_native_graph::segments(graph);++point)
            result[size_t(virion_native_graph::parameter(graph,point))]=0;
        for(size_t bank=0;bank<kNativeFilterPreviewParameters.size();++bank)
            for(const int index:kNativeFilterPreviewParameters[bank])result[size_t(index)]=int(bank)+1;
        return result;
    }();
    static VstIntPtr callback(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr,void*,float value) {
        if(opcode==audioMasterGetTime)return 0;
        auto& host=*static_cast<CachedHost*>(effect->user);
        if(opcode==audioMasterAutomate && index>=0 && index<kParamCount) {
            const int physical=index;
            host.physicalParameterCallbacks[size_t(index)].fetch_add(1);
            if(index>=kNativeMpcParameterLimit)host.highParameterCallbacks.fetch_add(1);
            auto* plugin=static_cast<Virion*>(effect->object);
            index=plugin->canonicalHostParameter(index);
            host.notificationCallbacks.fetch_add(1);
            host.parameterCallbacks[size_t(index)].fetch_add(1);
            if(graphParameters[size_t(index)])host.graphCallbacks.fetch_add(1);
            if(index==kNativeFilterFrameIndex && value==0.f) {
                int ready=0;
                for(int source=0;source<3;++source) {
                    const int end=virion_native_graph::parameter(source,virion_native_graph::segments(source));
                    const int surface=kNativeTableAvailableParameters[size_t(source)];
                    if(host.parameterCallbacks[size_t(end)].load() ||
                       (host.parameterCallbacks[size_t(surface)].load() && host.values[size_t(surface)].load()>.5f))
                        ready|=1<<source;
                }
                int first=-1;
                host.oscillatorsBeforeFirstFilterDetail.compare_exchange_strong(first,ready);
            }
            const auto tick=plugin->visualWorkerTick();
            if(host.captureFilterEvents.load() && (filterGraphParameters[size_t(index)] || index==kNativeFilterPreviewIndex || index==kNativeFilterFrameIndex)) {
                const int visible=int(std::lround(host.values[size_t(kNativeFilterFrameIndex)].load()*2));
                const int layer=filterLayers[size_t(index)];bool complete=true;
                {std::lock_guard<std::mutex> lock(host.filterEventMutex);
                    if(layer>=0 && layer==visible)host.visibleFilterWrites.fetch_add(1);
                    if(layer>0) {
                        const size_t bank=size_t(layer-1);const auto& parameters=kNativeFilterPreviewParameters[bank];
                        if(!host.pendingPreviewCaptured[bank]) {
                            for(size_t slot=0;slot<parameters.size();++slot)
                                host.pendingPreviewValues[bank][slot]=plugin->getNormalised(parameters[slot]);
                            host.pendingPreviewCaptured[bank]=true;
                        }
                        const auto slot=size_t(std::find(parameters.begin(),parameters.end(),index)-parameters.begin());
                        complete=value==host.pendingPreviewValues[bank][slot];
                    }
                    if(index==kNativeFilterFrameIndex) {
                        const int target=int(std::lround(value*2));
                        if(target>0) {
                            const size_t bank=size_t(target-1);const auto& parameters=kNativeFilterPreviewParameters[bank];
                            for(size_t slot=0;slot<parameters.size();++slot) {
                                const float cached=host.values[size_t(parameters[slot])].load();
                                complete=complete && cached==plugin->getNormalised(parameters[slot]) &&
                                    (!host.pendingPreviewCaptured[bank] || cached==host.pendingPreviewValues[bank][slot]);
                            }
                            host.pendingPreviewCaptured[bank]=false;
                        } else for(int graph=3;graph<5;++graph)for(const int point:virion_native_graph::nativeFilterPoints) {
                            const int parameter=virion_native_graph::parameter(graph,point);
                            complete=complete && host.values[size_t(parameter)].load()==plugin->getNormalised(parameter);
                        }
                    }
                    host.filterEvents.push_back({index,value,tick,visible,complete});
                }
                int expected=index;
                const bool pause=filterGraphParameters[size_t(index)] &&
                    (host.pauseNextFilterCallback.exchange(false) || host.pauseFilterParameter.compare_exchange_strong(expected,-1));
                if(pause) {
                    host.filterCallbackPaused.store(true,std::memory_order_release);
                    while(!host.resumeFilterCallback.load(std::memory_order_acquire))std::this_thread::yield();
                }
            }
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
            int shared=index;
            if(host.echoSharedKnob.compare_exchange_strong(shared,-1)) {
                const int selector=host.sharedEchoSelector.load();
                if(selector>=0)effect->setParameter(effect,selector,host.sharedEchoSelection.load());
                // Exercise the real VST setter, including its readback guard.
                effect->setParameter(effect,physical,value);
                host.sharedEchoes.fetch_add(1);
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
        if(opcode==audioMasterUpdateDisplay) {
            if(std::this_thread::get_id()==host.audioThread)host.audioCallbacks.fetch_add(1);
            if(static_cast<Virion*>(effect->object)->choiceRestoreInProgress())host.headerDuringRestore.fetch_add(1);
            host.queryHeader(effect);
            host.rebuilds.fetch_add(1);
        }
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
    check(effect->setParameter==&virionSetParameter && effect->getParameter==&virionGetParameter,
          "native factory installs both directions of the host parameter facade");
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
void testMatrixMenuRestore() {
    auto* effect=createVirionEffect(nullptr);check(effect,"matrix restore uses the real host facade");
    auto& plugin=*static_cast<Virion*>(effect->object);
    const bool compact=effect->numParams<kParamCount;
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(effect,nullptr,outputs,32);};
    const auto write=[&](int index,float plain) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"matrix restore input is actually published by this host profile");
        effect->setParameter(effect,physical,plugin.param(index).toNormalised(plain));
    };
    const auto bindingFor=[&](int target)->const ChoicePanelBinding& {
        for(const auto& binding:kChoicePanelBindings)if(binding.target==target)return binding;
        std::exit(2);
    };
    plugin.internalResume();process();
    for(const bool native:{false,true}) {
        write(kMatrixNativeView,native?1.f:0.f);
        const auto& first=bindingFor(native?indexOf(plugin,"matrix0.source"):kTIMatrixSlots.front().source.input);
        const auto& last=bindingFor(native?indexOf(plugin,"matrix0.target0.destination"):kTIMatrixSlots.front().destinations[0].input);
        write(first.open,1);process();
        constexpr float savedConfirm=.75f;
        if(compact && native) {
            const int confirm=plugin.hostParameter(last.confirm);
            check(confirm>=0,"compact native matrix exposes the picker confirm toggle");
            effect->setParameter(effect,confirm,savedConfirm);
        } else write(last.open,1);
        process();
        const int cursor=std::min(last.count-1,12);
        write(compact?kSharedChoiceCursor:last.cursor,float(cursor));
        check(plugin.getBool(last.open),"canonical matrix menu is open before saving");
        check(plugin.getBool(first.open)==!compact,"only the actual shared picker normalizes to a single owner");
        const auto before=plugin.audiblePatch();
        void* bytes=nullptr;
        const auto length=effect->dispatcher(effect,effGetChunk,0,0,&bytes,0);
        check(length>0 && bytes,"matrix menus save through the VST chunk API");
        std::vector<uint8_t> saved(static_cast<uint8_t*>(bytes),static_cast<uint8_t*>(bytes)+length);
        write(kMatrixNativeView,native?0.f:1.f);
        write(first.open,0);write(last.open,0);
        check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(saved.size()),saved.data(),0)==1,"matrix menu state reloads through the VST chunk API");
        process();
        check(plugin.getBool(kMatrixNativeView)==native,"late-restored matrix view survives readback refresh");
        check(plugin.getBool(last.open) && plugin.getBool(first.open)==!compact,"restoration preserves independent menus or the shared picker owner as appropriate");
        if(compact && native)check(plugin.getNormalised(last.confirm)==savedConfirm,"compact chunk restores the confirm toggle position");
        check(plugin.getInt(compact?kSharedChoiceCursor:last.cursor)==cursor,"the uncommitted matrix highlight survives restoration");
        check(plugin.getInt(compact?kSharedChoicePage:last.page)==cursor/kChoicePanelPageSize+int(compact),"the restored matrix page matches its highlight");
        check(virion::samePatch(before,plugin.audiblePatch()),"restoring an uncommitted matrix menu does not apply its staged selection");
        write(first.open,0);write(last.open,0);
    }
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: full/compact host matrix views, independent flags, shared owner and staged cursor/page round trips\n";
}
void testChoicePanelClose() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(false);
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
    auto plugin=std::make_unique<Virion>(false),reference=std::make_unique<Virion>(false),loaded=std::make_unique<Virion>(false);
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
        const int current=std::clamp(int(std::lround(plugin->getNormalised(choice.target)*(choice.valueCount-1))),0,choice.count-1);
        const int selected=(current+std::max(1,choice.count/2))%choice.count;
        const float normal=float(selected)/float(choice.valueCount-1);
        plugin->set(choice.open,1);plugin->set(choice.cursor,float(selected));confirm(choice);
        const auto saved=plugin->internalSaveState();
        reference->setNormalised(choice.target,normal);reference->process(ctx);
        plugin->process(ctx);
        if(plugin->getNormalised(choice.target)!=reference->getNormalised(choice.target) || plugin->getBool(choice.open)) {
            std::cerr<<"wheel apply mismatch target="<<plugin->param(choice.target).id<<" actual="<<plugin->getNormalised(choice.target)
                     <<" reference="<<reference->getNormalised(choice.target)<<" open="<<plugin->getBool(choice.open)<<'\n';
            check(false,"every generated wheel binding applies the normal normalized target and closes");
        }
        check(loaded->internalLoadState(saved.data(),saved.size()),"every generated queued-confirm snapshot loads");loaded->reset();loaded->process(ctx);
        const auto matrix=virion_ti_matrix::addresses[size_t(choice.target)].field;
        if(matrix==virion_ti_matrix::Field::source || matrix==virion_ti_matrix::Field::destination)
            check(loaded->getNormalised(choice.target)==reference->getNormalised(choice.target),
                  "a queued TI matrix choice restores its editable value");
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
        auto plugin=std::make_unique<Virion>(false);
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
    check(kNativeFieldCount==455+98+int(virion::effectBypassFieldCount)+int(kModulationMatrixParameters.size())+1,
          "native fields include modulation, LFO state, independent effect bypass and Key Mode");
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(false);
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
    auto restored=std::make_unique<Virion>(false);
    check(restored->internalLoadState(full.data(),full.size()),"snapshots with source layouts load");
    for(const int layout:kSourceLayoutParameters) {
        check(serialized.find(plugin->param(layout).id)!=std::string::npos,"full snapshots retain each read-only layout ID");
        check(restored->getNormalised(layout)==plugin->getNormalised(layout),"read-only layout values round trip in a full snapshot");
    }
    const auto old=parameterPrefixState(*plugin,4370);
    auto legacy=std::make_unique<Virion>(false);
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
    auto plugin=std::make_unique<Virion>(false);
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
    // A stored TI parallel marker changes the F2 model without changing F1.
    // Preview cache identity must track that effective model, not one global flag.
    {
        virion::Patch generic;generic.ti2OscillatorMix=true;generic.tiModulation.enabled=true;
        generic.ti2ClassicFilters=false;generic.ti2ParallelMix=false;
        generic.filterRouting=virion::FilterRouting::parallel;generic.filterSaturation=5;
        generic.filter1Mode=generic.filter2Mode=virion::FilterMode::lowpass12;
        auto marked=generic;marked.ti2ParallelMix=true;
        check(inputs(generic,4,48000,120)!=inputs(marked,4,48000,120),"F2 preview key tracks persisted independent backend");
        check(inputs(generic,3,48000,120)==inputs(marked,3,48000,120),"F1 preview key ignores independent F2 marker");
        auto storedOff=marked;storedOff.filterSaturation=0;
        check(inputs(marked,4,48000,120)==inputs(storedOff,4,48000,120),"stored saturation edit preserves F2 preview model key");
        generic.tiModulation.enabled=marked.tiModulation.enabled=false;
        check(inputs(generic,4,48000,120)==inputs(marked,4,48000,120),"native preview key retains generic policy");
        generic.tiModulation.enabled=marked.tiModulation.enabled=true;
        generic.filterRouting=marked.filterRouting=virion::FilterRouting::serial;
        check(inputs(generic,4,48000,120)==inputs(marked,4,48000,120),"serial preview key retains generic policy");
    }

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
    auto plugin=std::make_unique<Virion>(false);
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
    auto plugin=std::make_unique<Virion>(false);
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
    auto plugin=std::make_unique<Virion>(false);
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
    check(cycles(graph(wave))>=2,"oscillator scope shows several periods");
    auto before=graph(wave);
    const auto tuningTick=plugin->visualWorkerTick();
    const auto tuningCallbacks=host.graphCallbacks.load();
    plugin->set(indexOf(*plugin,"oscillator1Semitones"),12);
    check(pump([&]{return plugin->visualsReady() && plugin->visualWorkerTick()>=tuningTick+4;}) &&
          graph(wave)==before && host.graphCallbacks.load()==tuningCallbacks,
          "tuning preserves the cached oscillator scope and its fixed number of periods");
    plugin->set(indexOf(*plugin,"pulseWidth"),80);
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
    auto plugin=std::make_unique<Virion>(false);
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
    const int revision=plugin->info().version;
    const auto expectedVersion=std::to_string(revision/10000)+"."+
        std::to_string((revision/100)%100)+"."+std::to_string(revision%100);
    std::string version;check(plugin->formatValue(kVisualFrameIndex,0,version) && version==expectedVersion,
        "the visible runtime version comes from the loaded binary");
}
void testNativeGraphDemand() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    virion::Patch patch;patch.oscillator1=virion::Waveform::saw;
    patch.filter1Mode=virion::FilterMode::lowpass12;patch.filterCutoffLink=false;patch.cutoffHz=1800;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    for(int i=0;i<kParamCount;++i)host.values[size_t(i)].store(plugin->getNormalised(i));
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;effect.dispatcher=&virionDispatcher;
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    const auto set=[&](int index,float normal){effect.setParameter(&effect,plugin->hostParameter(index),normal);};
    const auto plain=[&](int index,float value){set(index,plugin->param(index).toNormalised(value));};
    const auto wait=[&](auto predicate) {
        for(int i=0;i<2000;++i) {
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto counts=[&] {
        std::array<unsigned,7> result{};
        for(int graph=0;graph<7;++graph)for(int point=0;point<=virion_native_graph::segments(graph);++point)
            result[size_t(graph)]+=host.parameterCallbacks[size_t(virion_native_graph::parameter(graph,point))].load();
        for(const auto& bank:kNativeFilterPreviewParameters)for(size_t slot=0;slot<bank.size();++slot)
            result[3+slot%2]+=host.parameterCallbacks[size_t(bank[slot])].load();
        return result;
    };
    const auto pointCounts=[&] {
        std::array<unsigned,kParamCount> result{};
        for(const int index:virion_native_graph::parameters())result[size_t(index)]=host.parameterCallbacks[size_t(index)].load();
        for(const auto& bank:kNativeFilterPreviewParameters)for(const int index:bank)result[size_t(index)]=host.parameterCallbacks[size_t(index)].load();
        return result;
    };
    const auto quiet=[&] {
        check(wait([&]{return plugin->visualsReady();}),"native demand reaches an idle publication boundary");
        const auto before=counts();const auto computations=plugin->visualComputeCount();const auto tick=plugin->visualWorkerTick();
        check(wait([&]{return plugin->visualWorkerTick()>=tick+5 && plugin->visualsReady();}),"native graph demand stays settled over worker ticks");
        check(counts()==before && plugin->visualComputeCount()==computations,"empty or unchanged demand does not publish or compute another graph frame");
    };
    const std::array<const char*,6> ids{{"ui.graphRequest.oscMix","ui.graphRequest.osc1","ui.graphRequest.osc2",
        "ui.graphRequest.osc3","ui.graphRequest.filters","ui.graphRequest.lfos"}};
    const std::array<unsigned,6> masks{{7,1,2,4,24,96}};
    std::array<int,6> requests{};
    for(size_t i=0;i<ids.size();++i) {
        requests[i]=indexOf(*plugin,ids[i]);
        check(plugin->param(requests[i]).kind==mpc::Param::Kind::Bool,"native graph requests use supported ordinary bool parameters");
        check(requests[i]==kUIGraphRequestParameters[i],"generated native graph request order matches the six public request controls");
    }
    process();quiet();
    check(plugin->visualComputeCount()==0 && host.graphCallbacks.load()==0,"native cold startup has no graph demand or scalar callbacks");
    const int macro=indexOf(*plugin,"macro.character");
    const float character=plugin->getNormalised(macro);
    for(const int index:kUIQLinkParameters)
        if(virion_ti_soft::forHandle(index)<0)set(index,.94338f);
    process();quiet();
    for(const int index:kUIQLinkParameters)if(virion_ti_soft::forHandle(index)<0) {
        check(plugin->getNormalised(index)==.94338f,"unused native Q-Link proxies round-trip without rebinding");
        check(host.parameterCallbacks[size_t(index)].load()==0,"unused proxies produce no native callbacks");
    }
    check(plugin->getNormalised(macro)==character,"native legacy proxy writes cannot alter the direct sound controls");
    for(const int index:requests)set(index,plugin->getNormalised(index));
    plain(kUIPageIndex,6);plain(kFilterBaseCutoffParameters[0],350);process();quiet();
    check(plugin->visualComputeCount()==0 && host.graphCallbacks.load()==0,
          "same-value request readbacks, stale ui.page and sound edits cannot infer a native graph page");
    const auto request=[&](size_t slot) {
        // A real native Toggle Switch changes its host cache before sending
        // the VST input. Either changed bool edge means another explicit tap.
        const float next=plugin->getBool(requests[slot])?0.f:1.f;
        host.values[size_t(requests[slot])].store(next);set(requests[slot],next);
    };
    const auto targetOnly=[&](const auto& before,unsigned mask,const auto& beforePoints) {
        const auto after=counts();
        for(int graph=0;graph<7;++graph) {
            if(mask&(1u<<graph)) {
                check(after[size_t(graph)]>before[size_t(graph)],"an explicit request publishes each graph in its selected page");
                if(graph==3 || graph==4) {
                    const auto delivered=after[size_t(graph)]-before[size_t(graph)];
                    check(delivered==virion_native_graph::nativeFilterPoints.size()+virion_native_graph::nativeFilterPreviewPoints.size(),
                          "a native filter request publishes one independent preview snapshot and the full detailed trace");
                    unsigned previewPoints=0;
                    for(const auto& bank:kNativeFilterPreviewParameters)for(size_t slot=size_t(graph-3);slot<bank.size();slot+=2) {
                        const int index=bank[slot];const auto changed=host.parameterCallbacks[size_t(index)].load()-beforePoints[size_t(index)];
                        if(changed) {
                            ++previewPoints;
                            check(changed==1 && host.values[size_t(index)].load()==plugin->getNormalised(index),
                                  "fresh hidden preview parameters reach their matching cached host bindings once");
                        }
                    }
                    check(previewPoints==virion_native_graph::nativeFilterPreviewPoints.size(),
                          "the settled request populated the active preview points for each filter");
                }
                for(int point=0;point<=virion_native_graph::segments(graph);++point) {
                    const int index=virion_native_graph::parameter(graph,point);
                    if((graph==3 || graph==4) &&
                       std::find(virion_native_graph::nativeFilterPoints.begin(),virion_native_graph::nativeFilterPoints.end(),point)==virion_native_graph::nativeFilterPoints.end()) {
                        check(host.parameterCallbacks[size_t(index)].load()==0,"native filter pages never publish unused original-resolution points");
                        continue;
                    }
                    check(host.parameterCallbacks[size_t(index)].load()>beforePoints[size_t(index)],
                          "every requested sampled graph point receives a fresh host callback");
                    check(host.values[size_t(index)].load()==plugin->getNormalised(index),"requested graph scalars reach the matching cached host bindings");
                }
            } else check(after[size_t(graph)]==before[size_t(graph)],"native requests never publish scalar callbacks for another graph page");
        }
    };
    const auto clearWithRestoredReadbacks=[&] {
        const auto before=counts();const auto computations=plugin->visualComputeCount();
        const auto previewCallbacks=host.parameterCallbacks[size_t(kNativeFilterPreviewIndex)].load();
        const auto frameCallbacks=host.parameterCallbacks[size_t(kNativeFilterFrameIndex)].load();
        std::vector<uint8_t> restored;
        {
            Virion::ChoiceRestoreScope restore(*plugin);
            for(const int index:requests){plugin->setNormalised(index,1);set(index,0);set(index,1);}
            for(const int index:virion_native_graph::parameters())plugin->setNormalised(index,.123f);
            for(const auto& bank:kNativeFilterPreviewParameters)for(const int index:bank)plugin->setNormalised(index,.123f);
            plugin->setNormalised(kNativeFilterPreviewIndex,1);
            const auto tick=plugin->visualWorkerTick();
            check(wait([&]{return plugin->visualWorkerTick()>=tick+3;}),"a bulk load can contain changed normalized native request readbacks");
            check(counts()==before && plugin->visualComputeCount()==computations,"restored request scalar edges cannot become native user demand");
            restored=parameterPrefixState(*plugin,kParamCount);
        }
        check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(restored.size()),restored.data(),0)==1,"raw native request readbacks load through a real guarded state restore");
        process();
        quiet();
        check(host.parameterCallbacks[size_t(kNativeFilterPreviewIndex)].load()==previewCallbacks,
              "native restoration keeps saved preview readbacks inert without unsolicited renderer callbacks");
        check(host.parameterCallbacks[size_t(kNativeFilterFrameIndex)].load()==frameCallbacks,
              "native restoration cannot enqueue a stored frame-selector event");
        for(const int index:requests)set(index,plugin->getNormalised(index));
        quiet();
    };
    for(size_t slot=0;slot<requests.size();++slot) {
        clearWithRestoredReadbacks();
        const auto before=counts();const auto beforePoints=pointCounts();request(slot);
        check(wait([&]{return plugin->visualsReady() && counts()!=before;}),"each native graph button starts a bounded requested publication");
        targetOnly(before,masks[slot],beforePoints);quiet();
        if(slot==0) {
            const int index=virion_native_graph::parameter(0,47);
            const float canonical=plugin->getNormalised(index);
            const auto echoes=counts();const auto computations=plugin->visualComputeCount();
            set(index,canonical<.5f?.873f:.123f);quiet();
            check(plugin->getNormalised(index)==canonical && host.values[size_t(index)].load()==canonical &&
                  counts()==echoes && plugin->visualComputeCount()==computations,
                  "a stale external native Y echo cannot replace the plotted scalar or schedule graph work");
        }
        const auto same=counts();set(requests[slot],plugin->getNormalised(requests[slot]));quiet();
        check(counts()==same,"a same-position normalized request echo cannot choose or redraw a graph page");
        const auto opposite=counts();const auto oppositePoints=pointCounts();request(slot);
        check(wait([&]{return plugin->visualsReady() && counts()!=opposite;}),"the opposite changed bool edge also requests the selected native page");
        targetOnly(opposite,masks[slot],oppositePoints);quiet();
        std::array<unsigned,3> windows{};
        for(size_t osc=0;osc<windows.size();++osc)windows[osc]=host.parameterCallbacks[size_t(kScopeWindowParameters[osc])].load();
        plain(kFilterBaseCutoffParameters[0],slot%2?550:900);quiet();
        for(size_t osc=0;osc<windows.size();++osc)if(!(masks[slot]&(1u<<osc)))
            check(host.parameterCallbacks[size_t(kScopeWindowParameters[osc])].load()==windows[osc],"only requested source pages can publish a scope-window readout");
    }
    const auto saved=plugin->internalSaveState();
    plain(kFilterBaseCutoffParameters[0],2400);request(4);
    check(wait([&]{return plugin->visualFramePending();}),"a filter request stages a multi-tick queue before restore cancellation");
    const auto beforeRestore=host.graphCallbacks.load();
    const auto beforePreviewRestore=host.parameterCallbacks[size_t(kNativeFilterPreviewIndex)].load();
    const auto beforeFrameRestore=host.parameterCallbacks[size_t(kNativeFilterFrameIndex)].load();
    check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(saved.size()),const_cast<uint8_t*>(saved.data()),0)==1,"native graph request flags can be restored through the real VST chunk path");
    process();quiet();
    check(host.graphCallbacks.load()<=beforeRestore+1,"restoration cancels queued native graph callbacks apart from one in-flight callback");
    check(host.parameterCallbacks[size_t(kNativeFilterPreviewIndex)].load()<=beforePreviewRestore+1,
          "restoration also cancels queued preview switches apart from one in-flight callback");
    check(host.parameterCallbacks[size_t(kNativeFilterFrameIndex)].load()<=beforeFrameRestore+1,
          "restoration cancels queued frame commits apart from one in-flight callback");
    auto idle=counts();plain(kFilterBaseCutoffParameters[0],300);process();quiet();
    check(counts()==idle,"restored native state leaves demand empty despite saved request flags and graph values");
    request(4);check(wait([&]{return plugin->visualsReady() && counts()!=idle;}),"a fresh changed edge can request filters again after restoration");
    effect.dispatcher(&effect,effSetProgram,0,17,nullptr,0);process();quiet();
    idle=counts();plain(kOscillatorTypeParameters[0],0);plain(kClassicUIShapeParameters[0],25);process();quiet();
    check(plugin->currentProgram()==17 && counts()==idle,"external native program selection clears graph demand while keeping its selected sound");
    request(1);check(wait([&]{return plugin->visualsReady() && counts()!=idle;}),"native demand may be requested again after an external program change");
    check(host.rebuilds.load()==0,"explicit native graph demand requires no broad editor rebuild");
    int row=-1,target=-1;
    for(size_t i=0;i<kBrowserRows.size();++i)if(plugin->getInt(kBrowserRows[i])>0 && plugin->getInt(kBrowserRows[i])-1!=plugin->currentProgram()) {
        row=int(i);target=plugin->getInt(kBrowserRows[i])-1;break;
    }
    check(row>=0,"in-skin demand reset test has a distinct browser row");
    set(kBrowserLoads[size_t(row)],1);process();quiet();
    idle=counts();plain(kFilterBaseCutoffParameters[0],700);process();quiet();
    check(plugin->currentProgram()==target && counts()==idle,"in-skin sound selection clears graph demand and does not warm hidden pages");
    check(host.maxTickNotifications.load()<=16 && host.audioCallbacks.load()==0,"native graph and ordinary callbacks share the16-per-worker-tick limit off the audio thread");
    check(host.parameterCallbacks[size_t(kNativeCurveTimeIndex)].load()==0,"native demand never publishes the unused legacy graph timing scalar");
    check(host.highParameterCallbacks.load()==0,"native graph demand delivers every physical parameter callback below the MPC limit");
    std::cout<<"PASS: six explicit native graph request pages, empty cold/restore/preset demand, changed edges, targeted scalar callbacks and16-callback worker cap\n";
}

void testNativeFilterLatestFrame() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    virion::Patch patch;patch.oscillator1=virion::Waveform::saw;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::lowpass12;
    patch.filterCutoffLink=true;patch.filter2OffsetSemitones=-12;patch.cutoffHz=200;
    patch.resonanceQ=patch.resonance2Q=.9;patch.ti2ClassicFilters=false;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    effect.object=plugin.get();effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;
    effect.dispatcher=&virionDispatcher;plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    const auto plain=[&](int index,float value) {
        effect.setParameter(&effect,plugin->hostParameter(index),plugin->param(index).toNormalised(value));
    };
    const auto wait=[&](auto predicate) {
        for(int attempt=0;attempt<3000;++attempt) {
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto frames=[&] {
        std::vector<CachedHost::FilterEvent> result;
        for(const auto& event:host.recordedFilterEvents(true))if(event.index==kNativeFilterFrameIndex)result.push_back(event);
        return result;
    };
    const auto selected=[&]{return int(std::lround(host.values[size_t(kNativeFilterFrameIndex)].load()*2));};
    const auto request=[&] {
        const int index=kUIGraphRequestParameters[4];plain(index,plugin->getBool(index)?0.f:1.f);
    };
    const auto checkEvents=[&] {
        for(const auto& event:host.recordedFilterEvents(true)) {
            check(event.index!=kNativeFilterPreviewIndex,"the obsolete preview bool remains inert during native filter publication");
            check(event.complete,"each bank retains one coherent snapshot and selector callbacks follow all destination Y values");
            const int layer=CachedHost::filterLayers[size_t(event.index)];
            if(layer>=0)check(layer!=event.visible,"native filter callbacks never overwrite the currently displayed layer");
        }
        check(host.visibleFilterWrites.load()==0,"no visible filter-bank parameter receives even an equal-value callback");
    };
    const auto finalDetail=[&] {
        check(wait([&]{return plugin->visualsReady();}),"stable filter inputs finish their latest detailed frame");
        check(selected()==0 && plugin->getInt(kNativeFilterFrameIndex)==0,
              "the native host and runtime selector finish on Detail");
        for(int graph=3;graph<5;++graph)for(int point=0;point<=virion_native_graph::segments(graph);++point) {
            const int index=virion_native_graph::parameter(graph,point);
            const bool sampled=std::find(virion_native_graph::nativeFilterPoints.begin(),virion_native_graph::nativeFilterPoints.end(),point)!=virion_native_graph::nativeFilterPoints.end();
            if(sampled)check(host.values[size_t(index)].load()==plugin->getNormalised(index),
                             "every latest detailed Y and original endpoint reaches the cached host");
            else check(host.parameterCallbacks[size_t(index)].load()==0,"native filters leave skipped canonical detail points untouched");
        }
        const auto commits=frames();check(!commits.empty() && commits.back().value==0 && commits.back().complete,
                                         "Detail is committed only after all of its independent points are delivered");
        checkEvents();
    };
    std::array<bool,kParamCount> previewIds{};
    check(kNativeFilterPreviewParameters.size()==2 && kNativeFilterPreviewParameters[0].size()==62 &&
          kAllNativeFilterPreviewParameters[0].size()==98,
          "active preview banks have 31 points per filter and retain their 49-point saved parameter layout");
    for(const auto& bank:kNativeFilterPreviewParameters)for(const int index:bank) {
        check(!previewIds[size_t(index)] && plugin->hostParameter(index)<kNativeMpcParameterLimit &&
              std::find(virion_native_graph::parameters().begin(),virion_native_graph::parameters().end(),index)==virion_native_graph::parameters().end(),
              "both preview banks have distinct canonical IDs, low host aliases and storage independent from Detail");
        previewIds[size_t(index)]=true;
    }
    process();check(wait([&]{return plugin->visualsReady();}),"coherent-frame fixture starts without graph demand");
    host.captureFilterEvents.store(true);host.pauseNextFilterCallback.store(true);request();
    check(wait([&]{return host.filterCallbackPaused.load(std::memory_order_acquire);}),
          "the first preview snapshot pauses at its first hidden-bank callback");
    auto events=host.recordedFilterEvents(true);
    check(events.size()==1 && CachedHost::filterLayers[size_t(events.front().index)]==1 && frames().empty() && selected()==0,
          "the first preview fills hidden A while the previous Detail layer remains visible");
    std::array<float,kNativeFilterPreviewParameters[0].size()> firstSnapshot{};
    for(size_t slot=0;slot<firstSnapshot.size();++slot)firstSnapshot[slot]=plugin->getNormalised(kNativeFilterPreviewParameters[0][slot]);
    plain(kFilterBaseCutoffParameters[0],7000);process();host.resumeFilterCallback.store(true,std::memory_order_release);
    unsigned movingCutoff=0;
    check(wait([&]{
        if(frames().size()>=2)return true;
        // Keep actual motion alive until both snapshots commit. A single edit
        // can legitimately settle to Detail if A's callbacks take over120ms.
        plain(kFilterBaseCutoffParameters[0],float(7000+73*(movingCutoff++%13)));process();
        return false;
    }),"moving input cannot starve completion of consecutive preview snapshots");
    auto commits=frames();check(commits[0].value==.5f && commits[1].value==1.f,
                               "the first complete snapshots commit A then hidden B despite followup edits");
    unsigned firstPoints=0;
    for(const auto& event:host.recordedFilterEvents(true)) {
        if(event.index==kNativeFilterFrameIndex)break;
        check(CachedHost::filterLayers[size_t(event.index)]==1,"the first snapshot sends only its hidden A storage");
        const auto& bank=kNativeFilterPreviewParameters[0];
        const size_t slot=size_t(std::find(bank.begin(),bank.end(),event.index)-bank.begin());
        check(event.value==firstSnapshot[slot],"followup cutoff edits cannot bend an unfinished preview snapshot");++firstPoints;
    }
    check(firstPoints==kNativeFilterPreviewParameters[0].size(),
          "the first selector switch follows both complete active preview curves");
    finalDetail();
    for(size_t bank=0;bank<kAllNativeFilterPreviewParameters.size();++bank) {
        const auto& active=kNativeFilterPreviewParameters[bank];
        const auto& original=kAllNativeFilterPreviewParameters[bank];
        for(const int index:active)
            check(std::find(original.begin(),original.end(),index)!=original.end(),
                  "an active preview value retains its original parameter identity");
        for(const int index:original)if(!previewIds[size_t(index)])
            check(host.parameterCallbacks[size_t(index)].load()==0,
                  "omitted preview samples never publish callbacks");
    }
    const auto saved=plugin->internalSaveState();
    const auto motionBegin=frames().size();
    for(int edit=0;edit<12;++edit) {
        const auto before=frames().size();host.filterCallbackPaused.store(false);host.resumeFilterCallback.store(false);
        host.pauseNextFilterCallback.store(true);
        plain(kFilterBaseCutoffParameters[0],float(350+137*edit));process();
        check(wait([&]{return host.filterCallbackPaused.load(std::memory_order_acquire);}),
              "continued motion starts another hidden preview snapshot");
        events=host.recordedFilterEvents();
        check(CachedHost::filterLayers[size_t(events.back().index)]>0,"moving controls stage preview data before detailed refinement");
        plain(kFilterBaseCutoffParameters[0],float(9000-211*edit));process();
        host.resumeFilterCallback.store(true,std::memory_order_release);
        check(wait([&]{return frames().size()>before;}),"a captured coarse frame finishes even when a later cutoff is already pending");
        checkEvents();
    }
    commits=frames();int previous=0;
    for(size_t position=motionBegin;position<commits.size();++position) {
        const int target=int(std::lround(commits[position].value*2));
        check(target>0 && (previous==0 || target!=previous),"continuous motion alternates coherent A/B snapshots without revealing unfinished Detail");
        previous=target;
    }
    plain(kFilterBaseCutoffParameters[0],1600);process();finalDetail();
    // Create a visible A snapshot, then cancel while B is still hidden. The
    // stored selector is deliberately different from the host's visible A.
    const auto beforeA=frames().size();plain(kFilterBaseCutoffParameters[0],2300);process();
    check(wait([&]{return frames().size()>beforeA;}),"cancellation fixture has a completed visible preview");
    check(selected()==1,"the first preview after Detail uses A");
    host.filterCallbackPaused.store(false);host.resumeFilterCallback.store(false);host.pauseNextFilterCallback.store(true);
    plain(kFilterBaseCutoffParameters[0],450);process();
    check(wait([&]{return host.filterCallbackPaused.load(std::memory_order_acquire);}),"cancellation interrupts an unfinished hidden B snapshot");
    const int visible=selected();const auto beforeCancel=host.recordedFilterEvents(true).size();
    check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(saved.size()),const_cast<uint8_t*>(saved.data()),0)==1,
          "a canonical chunk containing stored Detail can restore while the host shows A");
    process();
    check(plugin->getInt(kNativeFilterFrameIndex)==visible,"chunk restoration cannot replace the runtime-owned visible frame selector");
    plain(kNativeFilterFrameIndex,2);
    check(plugin->getInt(kNativeFilterFrameIndex)==visible,"incoming native writes cannot replace the worker's visible frame selector");
    host.resumeFilterCallback.store(true,std::memory_order_release);
    check(wait([&]{return plugin->visualsReady();}),"canceled native filter demand settles without completing its hidden bank");
    const auto canceledTick=plugin->visualWorkerTick();
    check(wait([&]{return plugin->visualWorkerTick()>=canceledTick+5;}),"canceled demand remains quiet across worker ticks");
    check(host.recordedFilterEvents(true).size()==beforeCancel,"canceled demand emits no pending bank points or selector commits");
    host.resetFilterExpectations();const auto beforeFresh=frames().size();
    plain(kFilterBaseCutoffParameters[0],1234);process();request();
    check(wait([&]{return frames().size()>beforeFresh;}),"fresh demand can publish again after canceled partial work");
    commits=frames();check(int(std::lround(commits[beforeFresh].value*2))!=visible,
                          "the first fresh request fills a layer hidden from the last delivered native selector");
    finalDetail();
    check(host.maxTickNotifications.load()<=16 && host.highParameterCallbacks.load()==0 &&
          host.audioCallbacks.load()==0 && host.rebuilds.load()==0,
          "coherent filter snapshots retain the16-callback cap, low physical indices and no audio/global display callback");
    std::cout<<"PASS: native hidden A/B filter snapshots, complete selector commits, no visible-layer callbacks, motion fairness, canceled-frame ownership and final detailed endpoints\n";
}

void testSharedVisualCurveCache() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    virion::Patch patch;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::lowpass12;
    patch.filterCutoffLink=false;patch.cutoffHz=450;patch.cutoff2Hz=850;
    patch.resonanceQ=.9;patch.resonance2Q=1.2;patch.ti2ClassicFilters=false;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    effect.object=plugin.get();effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;
    effect.dispatcher=&virionDispatcher;plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    const auto plain=[&](int index,float value){effect.setParameter(&effect,plugin->hostParameter(index),plugin->param(index).toNormalised(value));};
    const auto wait=[&](auto predicate){for(int i=0;i<3500;++i){if(predicate())return true;std::this_thread::sleep_for(std::chrono::milliseconds(2));}return false;};
    const auto request=[&](size_t page){const int index=kUIGraphRequestParameters[page];plain(index,plugin->getBool(index)?0.f:1.f);};
    const auto levels=[&]{
        std::vector<float> result;
        for(int graph=3;graph<5;++graph)for(int point:virion_native_graph::nativeFilterPoints)
            result.push_back(plugin->getNormalised(virion_native_graph::parameter(graph,point)));
        return result;
    };
    constexpr auto points=virion_native_graph::nativeFilterPoints.size();
    process();check(wait([&]{return plugin->visualsReady();}),"shared visual fixture starts without demand");
    request(4);
    check(wait([&]{return plugin->visualsReady() && plugin->visualFilterEvaluations(0)==points && plugin->visualFilterEvaluations(1)==points;}),
          "preview and detail jointly evaluate each filter-grid frequency exactly once");
    check(plugin->visualFilterConfigurations(0)==1 && plugin->visualFilterConfigurations(1)==1,
          "both sizes share one configured filter model per parameter snapshot");
    const auto original=levels();const auto beforeSource=plugin->visualComputeCount();
    request(0);
    check(wait([&]{return plugin->visualsReady() && plugin->visualComputeCount()>beforeSource;}),"Main source geometry is requested independently");
    request(4);check(wait([&]{return plugin->visualsReady();}),"detail can be requested again after Main");
    check(levels()==original && plugin->visualFilterEvaluations(0)==points && plugin->visualFilterEvaluations(1)==points,
          "page switches reuse the exact cached normalized filter curves without solving them again");
    int attack=-1;for(int i=0;i<kParamCount;++i)if(plugin->param(i).id=="amplitude.attack")attack=i;
    check(attack>=0,"shared envelope attack has its original control");plain(attack,.3f);request(4);
    check(wait([&]{return plugin->visualsReady();}),"envelope edit and cached filter frame settle");
    check(levels()==original && plugin->visualFilterConfigurations(0)==1 && plugin->visualFilterConfigurations(1)==1,
          "envelope edits do not invalidate an unrelated static filter response");
    plain(kFilterBaseCutoffParameters[0],1200);
    check(wait([&]{return plugin->visualsReady() && plugin->visualFilterEvaluations(0)==2*points;}),"cutoff edit replaces only its own cached model and samples");
    check(levels()!=original && plugin->visualFilterConfigurations(0)==2 && plugin->visualFilterConfigurations(1)==1 &&
          plugin->visualFilterEvaluations(1)==points,"the other filter retains its independent curve cache");
    const bool fixedNativeRate=plugin->nativeOscillatorsReady();
    plugin->internalSetSampleRate(44100);plugin->internalResume();process();request(4);
    const uint64_t extra=fixedNativeRate?0:1;
    check(wait([&]{return plugin->visualsReady() && plugin->visualFilterConfigurations(0)==2+extra && plugin->visualFilterConfigurations(1)==1+extra;}),
          "a changed analysis rate invalidates both models while fixed48k SRC retains its valid geometry");
    check(host.maxTickNotifications.load()<=16 && host.audioCallbacks.load()==0,
          "shared cached geometry keeps bounded worker notifications off the audio thread");
    std::cout<<"PASS: shared Main/detail curve cache, preview-bin reuse, independent invalidation, unchanged page geometry and rate/reset behavior\n";
}

void testAutomaticNativeOscillatorPlots(bool requireTables=false,bool densePaths=false) {
    using namespace virion;
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true);
    const bool hasTables=plugin->nativeOscillatorsReady() || bool(std::ifstream(mpc::contentPath("ti-wavetables.vwt")));
    check(!requireTables || hasTables,"automatic surface test requires a local wavetable resource");
    Patch patch;
    patch.oscillator1=hasTables?Waveform::wavetable:Waveform::classic;
    patch.oscillator2=Waveform::saw;patch.oscillator3=Waveform::triangle;
    patch.wavetableIds[0]=1;
    patch.filter1Mode=FilterMode::lowpass12;patch.ti2ClassicFilters=false;patch.cutoffHz=900;
    patch.lfos[0].waveform=LfoWave::sine;
    patch.lfos[1].waveform=LfoWave::square;
    patch.lfos[0].rateHz=patch.lfos[1].rateHz=1;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    effect.object=plugin.get();effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;
    effect.dispatcher=&virionDispatcher;plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    const auto wait=[&](auto predicate) {
        for(int tick=0;tick<3000;++tick) {
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto callbacks=[&](int index){return host.parameterCallbacks[size_t(index)].load();};
    const auto scopePublished=[&](int osc) {
        for(int point=0;point<=virion_native_graph::segments(osc);++point)
            if(callbacks(virion_native_graph::parameter(osc,point)))return true;
        return false;
    };
    const auto cached=[&](int index){return host.values[size_t(index)].load();};
    const auto& ids=kNativeTableParameters[0];
    const auto surface=[&] {
        std::array<float,kNativeTableParameters[0].size()> points{};
        for(size_t slot=0;slot<ids.size();++slot)points[slot]=cached(ids[slot]);
        return points;
    };
    const int filterRequest=kUIGraphRequestParameters[4];
    const float filterRequestState=plugin->getNormalised(filterRequest);
    check(wait([&]{return plugin->visualsReady() && scopePublished(1) && scopePublished(2) &&
                          scopePublished(3) && scopePublished(5) && scopePublished(6);}),
          "native oscillator, filter and LFO plots publish without a graph request");
    check(host.oscillatorsBeforeFirstFilterDetail.load()==7,
          "cold native views publish all three oscillators before refining the filter preview");
    const auto graphPoints=[&](int graph) {
        std::array<float,virion_visual::wavePoints+1> result{};
        for(size_t point=0;point<result.size();++point)
            result[point]=cached(virion_native_graph::parameter(graph,int(point)));
        return result;
    };
    const auto sine=graphPoints(5),square=graphPoints(6);
    check(std::abs(sine[0]-.5f)<.01f && sine[24]>.93f && sine[72]<.07f &&
          square[0]>.93f && square[24]>.93f && square[72]<.07f,
          "the two LFO plots use their independent selected waveforms");
    const auto& waveBinding=kLfoWaveBindings[0];
    const int shape=waveBinding.editor;
    const auto setLfoShape=[&](LfoWave wave) {
        effect.setParameter(&effect,plugin->hostParameter(shape),plugin->param(shape).toNormalised(float(wave)));
    };
    setLfoShape(LfoWave::triangle);
    check(wait([&]{return plugin->visualsReady() && graphPoints(5)[0]<.07f;}) && graphPoints(6)==square,
          "an LFO waveform edit refreshes only its own automatic plot");
    const int lfoRate=indexOf(*plugin,"lfo0.rateHz");
    effect.setParameter(&effect,plugin->hostParameter(lfoRate),plugin->param(lfoRate).toNormalised(2.f));
    setLfoShape(LfoWave::sampleGlide);
    check(wait([&] {
        const auto glide=graphPoints(5);
        return plugin->visualsReady() && std::abs(glide[24]-.5f)<.01f &&
               glide[60]<.45f && glide[72]<glide[60] && glide[84]<glide[72];
    }) && graphPoints(6)==square,"Sample & Glide renders a ramp on just the selected LFO");
    auto tables=std::make_unique<ti2::OscillatorTables>();
    std::ifstream tableInput(mpc::contentPath("ti2-oscillators.tables"));
    const bool hasSpectral=plugin->nativeOscillatorsReady() && tableInput &&
        ti2::loadOscillatorTables(tableInput,*tables) && tables->hasClassic;
    std::array<float,virion_visual::wavePoints+1> expectedLfo{};
    const double displayRate=plugin->get(lfoRate);
    Lfo oscillator;
    virion_native_graph::curve(expectedLfo.data(),virion_visual::wavePoints,[&](int,int count) {
        if(!hasSpectral)return oscillator.process(LfoWave::sine,displayRate,count);
        const auto phase=ti2::oscillatorPhaseWord(oscillator.phase());
        oscillator.advance(displayRate,count);
        return ti2::classicSpectralSample(*tables,63,phase)/8388608.0;
    },true);
    const int open=kChoiceOpenForParameter[size_t(shape)];
    const auto& menu=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(open)])];
    plugin->set(menu.open,1);plugin->setNormalised(menu.cursor,1);
    check(plugin->getInt(menu.cursor)==67 && plugin->getInt(menu.page)==6,
          "the LFO wheel reaches the last spectral wave across menu pages");
    plugin->set(menu.confirm,1);
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(!plugin->getBool(menu.open) && plugin->getInt(shape)==67 &&
          plugin->audiblePatch().tiModulation.lfos[0].extraWave==63,
          "confirming the wheel's last LFO choice updates the playback patch");
    check(wait([&]{return plugin->visualsReady() && graphPoints(5)==expectedLfo;}) && graphPoints(6)==square,
          "the spectral LFO uses wave 64 with a sine fallback when the spectral resource is absent");
    const auto spectralState=plugin->internalSaveState();
    const auto legacyLfoState=parameterPrefixState(*plugin,kBrowserCommandIndex);
    check(plugin->param(waveBinding.basic).max==4 && plugin->getInt(waveBinding.basic)==1,
          "the legacy LFO automation control retains its five waveforms");
    effect.setParameter(&effect,plugin->hostParameter(waveBinding.basic),.25f);
    check(plugin->getInt(shape)==1 && plugin->getInt(waveBinding.extra)==0,
          "same-value legacy Triangle automation clears the editor's spectral override");
    check(plugin->internalLoadState(spectralState.data(),spectralState.size()) &&
          plugin->getInt(shape)==67 && plugin->getInt(waveBinding.extra)==63,
          "a saved project restores the spectral selection through its canonical fields");
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && graphPoints(5)==expectedLfo;}),
          "restoring the spectral selection refreshes its plot automatically");
    check(plugin->internalLoadState(legacyLfoState.data(),legacyLfoState.size()) &&
          plugin->getInt(shape)==1 && plugin->getInt(waveBinding.extra)==0,
          "old chunks restore their basic waveform and discard an unrelated prior override");
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && graphPoints(5)[0]<.07f;}),
          "old chunks refresh the graph using the original waveform");
    check(cached(kNativeTableAvailableParameters[0])==(hasTables?1.f:0.f),
          "the host sees whether the selected wavetable surface is available");
    check(scopePublished(0)==!hasTables,
          "only the visible graph representation publishes oscillator 1 geometry");
    const auto wavePoints=[&](auto read) {
        std::array<decltype(read(0)),3*(virion_visual::wavePoints+1)> result{};
        size_t next=0;
        for(int osc=0;osc<3;++osc)for(int point=0;point<=virion_native_graph::segments(osc);++point)
            result[next++]=read(virion_native_graph::parameter(osc,point));
        return result;
    };
    const auto tableCallbacks=[&] {
        unsigned count=0;
        for(const int index:ids)count+=callbacks(index);
        return count;
    };
    const auto wavesBeforeTuning=wavePoints(cached);
    const auto waveCallbacksBeforeTuning=wavePoints(callbacks);
    const auto tableBeforeTuning=surface();
    const auto tableCallbacksBeforeTuning=tableCallbacks();
    const auto beforeTuningTick=plugin->visualWorkerTick();
    for(const auto& edit:std::array<std::pair<const char*,float>,5>{{
            {"oscillator1Semitones",12},{"oscillator2Semitones",-7},{"oscillator3Semitones",19},
            {"detuneCents",34},{"oscillator3DetuneCents",-28}}}) {
        const int index=indexOf(*plugin,edit.first);
        effect.setParameter(&effect,plugin->hostParameter(index),plugin->param(index).toNormalised(edit.second));
    }
    check(wait([&]{return plugin->visualsReady() && plugin->visualWorkerTick()>=beforeTuningTick+5;}) &&
          wavePoints(cached)==wavesBeforeTuning && wavePoints(callbacks)==waveCallbacksBeforeTuning &&
          surface()==tableBeforeTuning && tableCallbacks()==tableCallbacksBeforeTuning,
          "semitone and detune edits leave all native waveform and surface geometry unchanged and quiet");
    if(hasTables) {
        const auto before=surface();
        const auto beforeCallbacks=tableCallbacks();
        const auto beforeScopeCallbacks=wavePoints(callbacks);
        const auto activeOffset=virion_native_graph::tableActiveStart;
        const auto referenceEnd=virion_native_graph::tableReferenceSize;
        const auto paths=kNativeTablePathParameters[0];
        const auto pathChosen=[&](int id) {
            return std::all_of(paths.begin(),paths.end(),[&](int index){
                return plugin->hostParameter(index)<kNativeMpcParameterLimit &&
                    int(std::lround(plugin->param(index).toPlain(cached(index))))==id;
            });
        };
        if(densePaths) {
            check(pathChosen(1),"both dense view paths follow the initial table");
            check(std::none_of(ids.begin(),ids.begin()+referenceEnd,[&](int index){return callbacks(index)!=0;}),
                  "dense views do not publish scalar background geometry");
        } else check(std::any_of(before.begin(),before.begin()+referenceEnd,
                    [](float point){return std::abs(point-.5f)>1e-4f;}),
                    "the automatic surface publishes non-flat table rows");
        check(std::none_of(ids.begin()+virion_native_graph::tableFocusDepth+1,ids.begin()+activeOffset,
              [&](int index){return callbacks(index)!=0;}),
              "unused reference slots generate no host traffic");
        const bool compactDense=densePaths && plugin->publishedParameterCount()<kParamCount;
        for(size_t point=0;point<ids.size();++point) {
            const int index=ids[point],physical=plugin->hostParameter(index);
            const bool used=point==virion_native_graph::tableFocusDepth ||
                (point>=activeOffset && (point-activeOffset)%4==0);
            if(compactDense && !used)
                check(physical<0 && callbacks(index)==0,"the compact dense skin omits unused surface levels");
            else
                check(physical>=0 && physical<kNativeMpcParameterLimit && cached(index)==plugin->getNormalised(index),
                      "every bound surface level reaches the host under the MPC parameter limit");
        }
        effect.setParameter(&effect,plugin->hostParameter(kWavetablePositionParameters[0]),.82f);
        check(wait([&]{return plugin->visualsReady() && surface()!=before;}),
              "the surface highlight follows Position while the audio callback is idle");
        const auto after=surface();
        check(std::equal(before.begin(),before.begin()+referenceEnd,after.begin()),
              "moving Position leaves the underlying table surface unchanged");
        check(wavePoints(callbacks)==beforeScopeCallbacks &&
              tableCallbacks()>beforeCallbacks &&
              tableCallbacks()-beforeCallbacks<=unsigned(kNativeTablePoints+1),
              "moving Position publishes only the visible wavetable highlight");
        if(densePaths) {
            constexpr int focusIntervals=kNativeTableFocusLayouts-1;
            const int focusIndex=ids[virion_native_graph::tableFocusDepth];
            check(cached(focusIndex)==7.f/focusIntervals,
                  "the wavetable highlight uses the layout nearest to the current Position");
            effect.setParameter(&effect,plugin->hostParameter(kWavetablePositionParameters[0]),.85f);
            check(wait([&]{return plugin->visualsReady() && surface()!=after;}) && cached(focusIndex)==7.f/focusIntervals,
                  "Position still changes highlight samples within one horizontal focus layout");
            check(pathChosen(1) && callbacks(paths[0])==1 && callbacks(paths[1])==1,
                  "Position leaves both dense reference paths untouched");
            const int table=kWavetableIdParameters[0];
            effect.setParameter(&effect,plugin->hostParameter(table),plugin->param(table).toNormalised(25.f));
            check(wait([&]{return plugin->visualsReady() && pathChosen(25);}),
                  "a new table reaches both dense Path selectors");
            check(callbacks(paths[0])==2 && callbacks(paths[1])==2,
                  "table edits publish only one ordinal per projection");
            effect.setParameter(&effect,plugin->hostParameter(paths[0]),0.f);
            check(pathChosen(25) && plugin->getInt(paths[0])==25,
                  "host writes cannot replace the derived Path selector");
        }
        effect.setParameter(&effect,plugin->hostParameter(kWavetableIdParameters[0]),0.f);
        check(wait([&]{return plugin->visualsReady() && cached(kNativeTableSingleParameters[0])==1.f;}),
              "the first one-frame table presents a single trace instead of a false surface");
        const auto single=surface();
        effect.setParameter(&effect,plugin->hostParameter(kWavetablePositionParameters[0]),.12f);
        check(wait([&]{return plugin->visualsReady();}) && surface()==single,
              "moving Position does not invent another waveform in a one-frame table");
        const int type=kOscillatorTypeParameters[0];
        effect.setParameter(&effect,plugin->hostParameter(type),0.f);
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
        check(plugin->audiblePatch().oscillator1==Waveform::classic,
              "wavetable edits queued while audio was idle cannot override a later Type selection");
        check(wait([&]{return plugin->visualsReady() &&
              cached(kNativeTableAvailableParameters[0])==0.f && scopePublished(0);}),
              "the ordinary scope publishes again after switching back to Classic");
        if(plugin->nativeOscillatorsReady()) {
            effect.setParameter(&effect,plugin->hostParameter(type),plugin->param(type).toNormalised(1.f));
            mpc::detail::processReplacing(&effect,nullptr,outputs,32);
            check(wait([&]{return plugin->visualsReady() && plugin->audiblePatch().ti2HyperSaw[0];}),
                  "HyperSaw publishes a runtime preview after mode selection");
            for(const auto& edit:std::array<std::pair<const char*,float>,3>{{
                    {"hyper0.density",100},{"hyper0.spread",100},{"hyper0.sync",100}}}) {
                const auto previous=wavePoints(cached);
                const int index=indexOf(*plugin,edit.first);
                effect.setParameter(&effect,plugin->hostParameter(index),plugin->param(index).toNormalised(edit.second));
                check(wait([&]{return plugin->visualsReady() && wavePoints(cached)!=previous;}),
                      "HyperSaw density, spread and sync each update the live reference waveform");
            }
        }
    }
    const auto filterCallbacks=[&] {
        unsigned count=0;
        for(const int point:virion_native_graph::nativeFilterPoints)
            count+=callbacks(virion_native_graph::parameter(3,point));
        return count;
    };
    const auto initialFilterCallbacks=filterCallbacks();
    plugin->setProgram(17);
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && filterCallbacks()>initialFilterCallbacks;}) &&
          plugin->getNormalised(filterRequest)==filterRequestState,
          "a preset refreshes the filter response without requiring a new manual request");
    check(wait([&]{return plugin->visualsReady();}),"automatic oscillator plots settle");
    const auto settledTick=plugin->visualWorkerTick();
    const auto settledCallbacks=host.notificationCallbacks.load();
    check(wait([&]{return plugin->visualWorkerTick()>=settledTick+5;}) &&
          host.notificationCallbacks.load()==settledCallbacks,
          "settled automatic plots do not repeat host callbacks");
    // Exercise the plugin boundary used when the native host revisits cached
    // OSC/Main controls. This models parameter reads and harmless readbacks,
    // not native skin construction or its component/listener lifetime.
    const std::array<int,10> oscillatorReadbacks{{kOscillatorTypeParameters[0],
        kClassicUIShapeParameters[0],kClassicDualParameters[0],kWavetableIdParameters[0],
        kWavetablePositionParameters[0],virion_native_graph::parameter(0,0),
        virion_native_graph::parameter(0,48),virion_native_graph::parameter(0,96),
        kNativeTableAvailableParameters[0],kNativeTablePathParameters[0][0]}};
    const std::array<int,10> mainReadbacks{{indexOf(*plugin,"unison"),
        indexOf(*plugin,"oscillatorMix"),indexOf(*plugin,"cutoffHz"),
        indexOf(*plugin,"resonanceQ"),indexOf(*plugin,"cutoff2Hz"),
        indexOf(*plugin,"resonance2Q"),kClassicUIShapeParameters[0],
        kClassicDualParameters[0],kNativeTableAvailableParameters[0],
        kNativeTablePathParameters[0][1]}};
    const std::array<int,2> ordinaryEchoes{{indexOf(*plugin,"unison"),indexOf(*plugin,"cutoffHz")}};
    const auto revisitComputations=plugin->visualComputeCount();
    const auto revisitGraphCallbacks=host.graphCallbacks.load();
    const auto revisitCallbacks=host.notificationCallbacks.load();
    const auto revisitScans=plugin->hostUpdateScanCount();
    for(int revisit=0;revisit<50;++revisit) {
        const auto& readbacks=revisit%2?mainReadbacks:oscillatorReadbacks;
        size_t readCount=0;
        for(const int index:readbacks) {
            const int physical=plugin->hostParameter(index);
            if(physical<0)continue; // Compact skins omit unused graph carriers.
            const float normal=effect.getParameter(&effect,physical);
            check(std::isfinite(normal) && normal>=0.f && normal<=1.f,
                  "revisited native controls retain finite normalized readbacks");
            char text[64]{};
            for(const int opcode:{effGetParamName,effGetParamDisplay,effGetParamLabel})
                effect.dispatcher(&effect,opcode,physical,0,text,0);
            check(effect.getParameter(&effect,physical)==normal,
                  "native value/name/display reads leave their parameter unchanged");
            ++readCount;
        }
        check(readCount>0,"each simulated OSC/Main revisit reads published native handles");
        for(const int index:ordinaryEchoes) {
            const int physical=plugin->hostParameter(index);
            check(physical>=0,"ordinary host readbacks use published sound controls");
            effect.setParameter(&effect,physical,effect.getParameter(&effect,physical));
        }
        const auto revisitTick=plugin->visualWorkerTick();
        check(wait([&]{return plugin->visualWorkerTick()>=revisitTick+2 && plugin->visualsReady();}),
              "every repeated native readback reaches a settled worker boundary");
        check(plugin->visualComputeCount()==revisitComputations &&
              host.graphCallbacks.load()==revisitGraphCallbacks,
              "unchanged native revisits do not accumulate graph computation or publication");
        check(host.notificationCallbacks.load()==revisitCallbacks &&
              plugin->hostUpdateScanCount()==revisitScans,
              "ordinary same-value echoes do not accumulate callback or host-scan work");
    }
    check(host.highParameterCallbacks.load()==0 && host.audioCallbacks.load()==0 && host.maxTickNotifications.load()<=16,
          "automatic oscillator plots retain low handles and a bounded off-audio callback queue");
    std::cout<<"PASS: automatic native oscillator plots"<<(hasTables?", full cached surface and live Position highlight":" with no optional table resource")<<"\n";
}

void testPatchComplexityReadbacksProfile(bool automaticGraphs) {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,automaticGraphs);
    effect.object=plugin.get();effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;
    effect.dispatcher=&virionDispatcher;plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->set(kEngineThreadIndex,0);plugin->set(kAdaptivePolyphonyIndex,1);
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->resumeAudio();
    const auto wait=[&](auto ready){for(int i=0;i<3000;++i){if(ready())return true;std::this_thread::sleep_for(std::chrono::milliseconds(2));}return false;};
    virion::Patch patch;patch.oscillator1=patch.oscillator2=virion::Waveform::sine;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;
    patch.unison=virion::UnisonCount::four;patch.oscillator3Level=0;
    patch.amplitude.release=0.;
    patch.effects.chorusType=0;patch.effects.chorusMix=0;
    patch.effects.eqLowGainDb=patch.effects.eqMidGainDb=patch.effects.eqHighGainDb=0;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && plugin->get(kPatchComplexityIndex)>=4 &&
        plugin->get(kPatchComplexityIndex)<4.10f && plugin->getInt(kPatchNoteLimitIndex)==4;}),
        "a short-release Unison 4 patch reports the four-note limit and near-base complexity");
    const auto shortScore=plugin->get(kPatchComplexityIndex);
    const auto shortCapacity=plugin->get(kPatchCapacityIndex);
    const auto audible=plugin->audiblePatch();
    for(const int index:{kPatchComplexityIndex,kPatchCapacityIndex,kPatchFxIndex,kPatchNoteLimitIndex}) {
        const int physical=plugin->hostParameter(index);check(physical>=0 && physical<kNativeMpcParameterLimit,"complexity output has a native-safe alias");
        const float before=plugin->getNormalised(index);
        effect.setParameter(&effect,physical,before<.5f?1.f:0.f);
        check(plugin->getNormalised(index)==before,"complexity outputs reject live host writes");
        check(!plugin->param(index).automatable,"complexity readouts never become sound automation");
    }
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(virion::samePatch(audible,plugin->audiblePatch()),"reading or editing the meter cannot alter the sound patch");
    const auto baseFx=virion_patch_complexity::globalEffectCount(audible);
    const auto effectEdit=[&](const char* id,float plain,unsigned extra) {
        plugin->set(indexOf(*plugin,id),plain);
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
        check(wait([&]{return plugin->visualsReady() && plugin->getInt(kPatchFxIndex)==int(baseFx+extra);}),
              "global FX readback follows live canonical edits even with no graph demand");
    };
    effectEdit("effects.chorusEnabled",1,0);
    effectEdit("effects.chorusType",1,0);
    effectEdit("effects.chorusMix",50,1);
    effectEdit("effects.chorusMix",0,0);
    effectEdit("effects.chorusMix",50,1);
    effectEdit("effects.chorusEnabled",0,0);
    effectEdit("effects.chorusEnabled",1,1);
    effectEdit("effects.chorusType",0,0);
    effectEdit("effects.eqLowGainDb",6,1);
    effectEdit("effects.eqEnabled",0,0);
    effectEdit("effects.eqEnabled",1,1);
    plugin->set(kAmpParameters[3],2000.f);
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && plugin->get(kPatchComplexityIndex)>shortScore &&
          plugin->get(kPatchCapacityIndex)<shortCapacity && plugin->getInt(kPatchNoteLimitIndex)==4;}) &&
          std::abs(plugin->get(kPatchComplexityIndex)*plugin->get(kPatchCapacityIndex)-100.)<.02,
          "live AMP release increases the score and bar fill with the same allocation limit");
    const auto longScore=plugin->get(kPatchComplexityIndex);
    if(!automaticGraphs)check(plugin->visualComputeCount()==0,"meter-only edits never force graph computation");
    const auto meterCallbacks=[&] {
        unsigned count=0;
        for(const int index:{kPatchComplexityIndex,kPatchCapacityIndex,kPatchFxIndex,kPatchNoteLimitIndex})
            count+=host.parameterCallbacks[size_t(index)].load();
        return count;
    };
    const auto tick=plugin->visualWorkerTick();
    const auto callbacks=meterCallbacks();
    // Native filter detail may still refine its own geometry after a ready
    // preview. Observe the meter's outputs independently from that work.
    check(wait([&]{return plugin->visualWorkerTick()>=tick+5;}) && meterCallbacks()==callbacks,
          "a settled meter adds no recurring idle notifications");
    plugin->set(kAdaptivePolyphonyIndex,0);plugin->resumeAudio();
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && plugin->getInt(kPatchNoteLimitIndex)==16;}) &&
          plugin->get(kPatchComplexityIndex)==longScore,"Adaptive Off restores the hard note maximum with the same occupancy estimate");
    std::cout<<"PASS: readonly Settings release-aware complexity, actual adaptive policy and idle notification gating\n";
}
void testPatchComplexityReadbacks() {
    for(const bool automatic:{false,true})testPatchComplexityReadbacksProfile(automatic);
}

void testPageQLinkProxies() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto subject=std::make_unique<Virion>(false),reference=std::make_unique<Virion>(false);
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
    auto plugin=std::make_unique<Virion>(false);effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;plugin->prepare(48000,32);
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
std::array<uint8_t,28> factoryPresetReference(uint32_t program) {
    std::array<uint8_t,28> chunk{{'M','P','C','P',2,0,0,0,0,0,0,0,12,0,0,0,'V','R','F','P',1,0,0,0}};
    for(size_t i=0;i<4;++i)chunk[24+i]=uint8_t(program>>(8*i));
    return chunk;
}
void testEngineProjectSettings() {
    auto plugin=std::make_unique<Virion>(true,false);
    AEffect effect{};
    effect.object=plugin.get();
    const int worker=plugin->hostParameter(kEngineThreadIndex);
    const int budget=plugin->hostParameter(kAdaptivePolyphonyIndex);
    check(worker>=0 && budget>=0 && worker!=budget,"Engine Thread and Voice Budget have distinct MPC bindings");
    if(plugin->publishedParameterCount()<kParamCount)
        check(plugin->hostParameter(kNeonVoiceBatchingIndex)<0 && plugin->hostParameter(kSharedUnisonFilterIndex)<0,
              "retired engine settings have no compact MPC bindings");
    for(int host:{worker,budget})
        check(!virionDispatcher(&effect,effCanBeAutomated,host,0,nullptr,0),"engine settings are not automatable");
    constexpr std::array<int,4> projectSettings{{
        kEngineThreadIndex,kAdaptivePolyphonyIndex,kNeonVoiceBatchingIndex,kSharedUnisonFilterIndex}};
    const auto allSettingsAre = [&](float value) {
        return std::all_of(projectSettings.begin(),projectSettings.end(),[&](int canonical) {
            return plugin->getNormalised(canonical)==value;
        });
    };
    check(allSettingsAre(1),"project settings default On");
    const auto save=[&](int preset) {
        void* data=nullptr;
        const auto size=virionDispatcher(&effect,effGetChunk,preset,0,&data,0);
        check(size>28 && data,"engine settings fixture exports a valid chunk");
        const auto* bytes=static_cast<const uint8_t*>(data);
        return std::vector<uint8_t>(bytes,bytes+size);
    };
    const auto load=[&](int preset,auto& bytes) {
        return virionDispatcher(&effect,effSetChunk,preset,VstIntPtr(bytes.size()),bytes.data(),0)==1;
    };
    auto enabled=save(0),preset=save(1);
    for(int setting:projectSettings) {
        const auto& id=plugin->param(setting).id;
        const auto contains=[&id](const auto& bytes) {
            return std::search(bytes.begin(),bytes.end(),id.begin(),id.end())!=bytes.end();
        };
        check(contains(enabled) && !contains(preset),"engine settings are saved with the project only");
    }
    virionSetParameter(&effect,worker,0);
    check(!plugin->engineThreadRequested() && virionGetParameter(&effect,budget)==1,
          "Engine Thread and Voice Budget can be configured independently");
    virionSetParameter(&effect,budget,0);
    plugin->set(kNeonVoiceBatchingIndex,0);
    plugin->set(kSharedUnisonFilterIndex,0);
    auto disabled=save(0);
    virionDispatcher(&effect,effSetProgram,0,5,nullptr,0);
    check(allSettingsAre(0),"factory program keeps engine settings");
    auto factory=factoryPresetReference(3);
    check(load(1,factory) && load(1,preset) && load(1,enabled) && allSettingsAre(0),
          "preset loads keep engine settings");
    auto old=parameterPrefixState(*plugin,kEngineThreadIndex);
    check(load(0,old) && allSettingsAre(1),"projects missing engine settings use the current defaults");
    check(load(0,disabled) && allSettingsAre(0),"project reload preserves explicit Off values including legacy settings");
    check(load(0,enabled) && allSettingsAre(1),"project reload restores saved On values");

    virion::Patch patch;
    patch.unison=virion::UnisonCount::eight;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::lowpass12;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    virionSetParameter(&effect,worker,0);
    plugin->set(kSharedUnisonFilterIndex,0);
    auto legacy=save(0);
    check(load(0,legacy) && !plugin->getBool(kSharedUnisonFilterIndex),"legacy Shared Filter Off round-trips");
    plugin->internalSetSampleRate(48000);
    plugin->internalSetBlockSize(32);
    std::array<float,32> left{},right{};
    float* outputs[]{left.data(),right.data()};
    plugin->internalProcess(nullptr,outputs,32);
    const auto audible=plugin->audiblePatch();
    check(plugin->ready() && audible.unison==virion::UnisonCount::eight,
          "lazy processing applies the shared-filter test patch");
    auto reference=std::make_unique<virion::Engine>();
    reference->setPatch(audible);
    const auto separateWork=reference->patchComplexity();
    reference->setSharedUnisonFilter(true);
    const auto sharedWork=reference->patchComplexity();
    check(sharedWork<separateWork && plugin->audiblePatchComplexity()==sharedWork,
          "lazy processing enables shared filtering even with legacy Shared Filter Off");
    plugin->resumeAudio();
    plugin->internalProcess(nullptr,outputs,32);
    check(plugin->audiblePatchComplexity()==sharedWork,
          "host resume keeps shared filtering enabled with legacy Shared Filter Off");
}
void testMasterVolume() {
    auto plugin=std::make_unique<Virion>(true,false);
    AEffect effect{};
    effect.object=plugin.get();
    const int master=plugin->hostParameter(kMasterVolumeIndex);
    check(master>=0 && plugin->getInt(kMasterVolumeIndex)==92 &&
          plugin->displayText(kMasterVolumeIndex)=="0","Master starts at code 92 and 0 dB");
    check(plugin->param(0).name=="Patch" && plugin->param(0).id=="gain","Patch keeps the saved gain identity");
    const auto display=[&](int setting) {
        virionSetParameter(&effect,master,setting/127.f);
        return plugin->displayText(kMasterVolumeIndex);
    };
    check(display(0)=="-inf" && display(32)=="-39.6" && display(127)=="+12.0",
          "the Master readout shows mute, the fade taper and +12 dB");
    char db[]="0";
    check(virionDispatcher(&effect,effString2Parameter,master,0,db,0)==1 &&
          plugin->getInt(kMasterVolumeIndex)==92,"typing 0 dB sets unity rather than mute");
    const auto save=[&](int preset) {
        void* bytes=nullptr;
        auto size=virionDispatcher(&effect,effGetChunk,preset,0,&bytes,0);
        check(size>28 && bytes,"Master state fixture exports a valid chunk");
        auto* begin=static_cast<const uint8_t*>(bytes);
        return std::vector<uint8_t>(begin,begin+size);
    };
    const auto load=[&](int preset,auto& bytes) {
        return virionDispatcher(&effect,effSetChunk,preset,VstIntPtr(bytes.size()),bytes.data(),0)==1;
    };
    plugin->set(kMasterVolumeIndex,110);
    plugin->set(0,42);
    auto project=save(0),preset=save(1);
    const auto containsMaster=[&](const auto& data) {
        const auto& id=plugin->param(kMasterVolumeIndex).id;
        return std::search(data.begin(),data.end(),id.begin(),id.end())!=data.end();
    };
    check(containsMaster(project) && !containsMaster(preset),"only project chunks contain the Master setting");
    plugin->set(kMasterVolumeIndex,64);
    virionDispatcher(&effect,effSetProgram,0,5,nullptr,0);
    check(plugin->getInt(kMasterVolumeIndex)==64 && plugin->get(0)!=42,
          "the factory program restores Patch and keeps Master");
    auto factory=factoryPresetReference(3);
    check(load(1,factory) && plugin->getInt(kMasterVolumeIndex)==64,
          "a portable factory preset leaves Master in place");
    check(load(1,preset) && plugin->getInt(kMasterVolumeIndex)==64 && std::abs(plugin->get(0)-42)<1e-4,
          "loading a user preset restores Patch without replacing Master");
    check(load(1,project) && plugin->getInt(kMasterVolumeIndex)==64,
          "even a full chunk used as a preset leaves Master in place");
    check(load(0,project) && plugin->getInt(kMasterVolumeIndex)==110 && std::abs(plugin->get(0)-42)<1e-4,
          "reopening a project recalls both levels");
    auto old=parameterPrefixState(*plugin,kMasterVolumeIndex);
    check(load(0,old) && plugin->getInt(kMasterVolumeIndex)==92,
          "projects saved before Master was added open at unity");

    auto reference=std::make_unique<Virion>(true,false);
    virion::Patch tone;
    tone.oscillator1=tone.oscillator2=virion::Waveform::sine;
    tone.filter1Mode=tone.filter2Mode=virion::FilterMode::bypass;
    tone.amplitude={0,0,1,.1};tone.gain=.05;
    tone.effects.reverbMix=.25;
    constexpr int frames=128;
    using Block=std::array<std::array<float,frames>,2>;
    Block actual{},expected{};
    for(auto* instance:{plugin.get(),reference.get()}) {
        loadPatchFixture(*instance,valuesForPatch(tone));
        instance->prepare(48000,frames);
    }
    const auto note=mpc::MidiEvent::noteOn(0,69,100);
    const auto render=[&](Virion& instance,Block& block,bool start) {
        float* outputs[]{block[0].data(),block[1].data()};
        mpc::ProcessContext ctx;
        ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=frames;ctx.sampleRate=48000;
        if(start){ctx.midi=&note;ctx.numMidiEvents=1;}
        instance.process(ctx);
    };
    const auto both=[&](bool start=false) {
        render(*plugin,actual,start);render(*reference,expected,start);
    };
    both(true);
    both();
    check(actual==expected && energy(actual[0].data(),frames)>0,"unity passes the sounding patch through exactly");
    plugin->set(kMasterVolumeIndex,127);
    both();
    const double firstRatio=energy(actual[0].data(),frames)/energy(expected[0].data(),frames);
    check(firstRatio>1 && firstRatio<5,"a live level change starts with a smooth gain transition");
    for(int block=0;block<96;++block)both();
    const auto boost=std::pow(10.0,12.0/20.0);
    for(size_t channel=0;channel<actual.size();++channel)
        for(size_t i=0;i<frames;++i)
            check(std::abs(actual[channel][i]-expected[channel][i]*boost)<1e-6,
                  "settled Master scales the full stereo output by +12 dB");
    plugin->set(kMasterVolumeIndex,0);
    for(int block=0;block<96;++block)both();
    check(actual==Block{} && energy(expected[0].data(),frames)>0 && plugin->activeVoices()==1,
          "setting Master to mute silences the output while the held voice continues");
    std::cout<<"PASS: project-only Master, unchanged Patch identity, unity, +12 dB and mute\n";
}

void testFactoryArpRestore(bool withResources=false) {
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numPrograms==256,"Arp regression opens the built-in factory program catalogue");
    auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
    const int mode=indexOf(plugin,"arpeggiator.mode");
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(256);plugin.internalResume();
    std::array<float,256> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{effect->processReplacing(effect,nullptr,outputs,256);};
    struct Case { int program; virion::ArpMode mode; int pattern; };
    // Expectations come from the factory bank bytes, independently of importVirusSingle.
    const Case cases[]{
        {6,virion::ArpMode::up,0},       // BaliaRp BB, version 9, User pattern.
        {1,virion::ArpMode::upDown,0},   // DirtyBitKS, version 11, B:15 = 3, User pattern.
        {9,virion::ArpMode::chord,46},   // Milano KS, version 11, B:15 = 6.
        {0,virion::ArpMode::off,2},      // Cut KS, mode Off with a retained pattern.
        {172,virion::ArpMode::off,0},    // DayZero TU, version 12, B:1 = 3 but B:15 = 0.
        {3,virion::ArpMode::asPlayed,42} // ES Groovy, version 9, Factory pattern 42.
    };
    process();
    for(const auto& fixture:cases) {
        effect->dispatcher(effect,effSetProgram,0,fixture.program,nullptr,0);
        const auto matchesControls=[&] {
            return plugin.getInt(mode)==int(fixture.mode) && plugin.getInt(kArpPatternIndex)==fixture.pattern;
        };
        check(matchesControls(),"factory selection projects the stored Arp mode and pattern to the controls");
        if(withResources) {
            VstMidiEvent note{};
            note.type=kVstMidiType;note.byteSize=sizeof(note);
            note.midiData[0]=char(0x90);note.midiData[1]=60;note.midiData[2]=100;
            VstEvents events{};
            events.numEvents=1;events.events[0]=reinterpret_cast<VstEvent*>(&note);
            effect->dispatcher(effect,effProcessEvents,0,0,&events,0);
        }
        // Only the SDK's pending reset may run. The new preset's step values
        // must never be treated as a step edit that switches the pattern to User.
        process();
        check(matchesControls(),"the first host block preserves the selected mode and pattern");
        if(withResources) {
            const auto& arp=plugin.audiblePatch().arpeggiator;
            check(plugin.ready() && arp.mode==fixture.mode && arp.pattern==fixture.pattern && plugin.activeVoices()>0,
                  "the restored Arp settings reach the engine before the host's first note");
        }
    }
    const int velocity=kArpStepParameters[1];
    effect->setParameter(effect,plugin.hostParameter(velocity),plugin.param(velocity).toNormalised(plugin.getInt(velocity)==1?2.f:1.f));
    process();
    check(plugin.getInt(mode)==int(virion::ArpMode::asPlayed) && plugin.getInt(kArpPatternIndex)==0,
          "a genuine step edit selects the User pattern and retains the active mode");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: host factory presets restore active User and Factory Arps and preserve deliberate Off\n";
}
void testFactoryPresetApply(bool filePreset=false,bool requireResources=false) {
    std::array<bool,kParamCount> transient{};
    for(const auto* group:{&kVisualBank0,&kVisualBank1})for(const int index:*group)transient[size_t(index)]=true;
    for(const int index:kScopeWindowParameters)transient[size_t(index)]=true;
    for(const int index:kNativeCurveEndParameters)transient[size_t(index)]=true;
    transient[kNativeCurveTimeIndex]=true;transient[kVisualFrameIndex]=true;
    for(const int index:{kPatchComplexityIndex,kPatchCapacityIndex,kPatchFxIndex,kPatchNoteLimitIndex})
        transient[size_t(index)]=true;
    transient[kUIPageIndex]=true;transient[kUINavigationOpenIndex]=true;
    for(const int index:kUIQLinkParameters)transient[size_t(index)]=true;
    for(const int index:kArpVelocityKnobParameters)transient[size_t(index)]=true;
    for(const auto& binding:kSharedKnobs)for(const int index:{binding.knob,binding.caption,binding.readout})transient[size_t(index)]=true;
    for(const int index:kUIGraphRequestParameters)transient[size_t(index)]=true;
    transient[size_t(kNativeFilterPreviewIndex)]=true;
    transient[size_t(kNativeFilterFrameIndex)]=true;
    for(const auto& bank:kAllNativeFilterPreviewParameters)for(const int index:bank)transient[size_t(index)]=true;
    for(const auto& source:kNativeTableParameters)for(const int index:source)transient[size_t(index)]=true;
    for(const int index:kNativeTableAvailableParameters)transient[size_t(index)]=true;
    for(const int index:kNativeTableSingleParameters)transient[size_t(index)]=true;
    for(const auto& source:kNativeTablePathParameters)for(const int index:source)transient[size_t(index)]=true;
    for(const int index:kBrowserRows)transient[size_t(index)]=true;
    transient[size_t(kBrowserCategoryIndex)]=true;transient[size_t(kBrowserPageIndex)]=true;
    transient[size_t(kBrowserCountIndex)]=true;transient[size_t(kBrowserStatusIndex)]=true;
    transient[size_t(kBrowserCommandIndex)]=true;
    for(const int index:{kSharedChoiceOpen,kSharedChoiceCursor,kSharedChoiceCommand,kSharedChoiceConfirm,
                         kSharedChoicePage,kSharedChoiceTitle,kSharedChoiceCount,kMatrixNativeView})transient[size_t(index)]=true;
    for(const int index:kSharedChoiceRows)transient[size_t(index)]=true;
    for(const int index:kMatrixQLinks)transient[size_t(index)]=true;
    transient[size_t(kTIMatrixOptionPick)]=true;
    for(const int index:kTIMatrixOptionRows)transient[size_t(index)]=true;
    for(const auto& controls:kMatrixChoiceControls) {
        transient[size_t(controls.cursor)]=true;transient[size_t(controls.page)]=true;
    }
    for(int index=0;index<kParamCount;++index)
        if(virion_ti_matrix::addresses[size_t(index)].field!=virion_ti_matrix::Field::none)
            transient[size_t(index)]=true;
    for(size_t panel=0;panel<kChoicePanelBindings.size();++panel)if(kMatrixChoiceGroup[panel]>=kTIFirstMatrixChoiceGroup) {
        const auto& choice=kChoicePanelBindings[panel];
        for(int index:{choice.open,choice.page,choice.cursor,choice.confirm})transient[size_t(index)]=true;
    }
    const auto state=[&](Virion& plugin) {
        auto bytes=plugin.internalSaveState();size_t position=12;
        for(int index=0;index<kParamCount;++index) {
            const size_t length=bytes[position++];position+=length;
            if(transient[size_t(index)])std::fill_n(bytes.begin()+std::ptrdiff_t(position),8,uint8_t(0));
            position+=8;
        }
        return bytes;
    };
    auto subject=std::make_unique<Virion>(false),reference=std::make_unique<Virion>(false);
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
    const int brightness=indexOf(*subject,"macro.brightness");
    const int character=indexOf(*subject,"macro.character");
    const int glide=indexOf(*subject,"tiModulation.portamento");
    subject->set(brightness,subject->param(brightness).max);
    subject->setNormalised(character,-0.f);
    subject->setProgram(17);
    check(subject->getNormalised(brightness)==subject->param(brightness).toNormalised(subject->param(brightness).def),
          "reselecting a preset restores its default settings after a live edit");
    check(subject->getNormalised(character)==0 && !std::signbit(subject->getNormalised(character)),
          "preset restore preserves the exact normalized value of a zero default");
    subject->prepare(48000,32);reference->prepare(48000,32);
    std::array<float,32> sl{},sr{},rl{},rr{};float* so[]{sl.data(),sr.data()};float* ro[]{rl.data(),rr.data()};
    const auto note=mpc::MidiEvent::noteOn(0,69,100);
    mpc::ProcessContext sc;sc.outputs=so;sc.numOutputs=2;sc.numFrames=32;sc.sampleRate=48000;sc.midi=&note;sc.numMidiEvents=1;
    auto rc=sc;rc.outputs=ro;
    AEffect factoryEffect{};factoryEffect.object=subject.get();
    const unsigned retained=unsigned(std::count(transient.begin(),transient.end(),false));
    unsigned totalWrites=0,maxWrites=0;
    VirionPresetLibrary library;
    library.load([&](size_t program,const VirionPresetEntry&,const virion::Patch& patch) {
        // Rebuild the dense reference from the source preset, independently
        // of the compact program records used by the VST dispatcher.
        auto values=valuesForPatch(patch);
        values[kBrowserCurrentIndex]=float(program);
        // The remembered Mono choice is a project preference. Only the
        // canonical Key Mode and Portamento are part of the factory sound.
        values[kLastMonoModeIndex]=subject->get(kLastMonoModeIndex);
        FactorySetterCounter::count.store(0);reference->setParameterObserver(&FactorySetterCounter::observe);
        {Virion::ChoiceRestoreScope guard(*reference);
            for(int index=0;index<kParamCount;++index)reference->set(index,values[size_t(index)]);
        }
        reference->setParameterObserver(nullptr);
        check(FactorySetterCounter::count.load()==kParamCount,"full-setter oracle visits every saved program field");
        reference->reset();reference->process(rc);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        FactorySetterCounter::count.store(0);subject->setParameterObserver(&FactorySetterCounter::observe);
        if(filePreset) {
            auto chunk=factoryPresetReference(uint32_t(program));
            check(virionDispatcher(&factoryEffect,effSetChunk,1,chunk.size(),chunk.data(),0)==1,"each factory reference loads through the VST chunk dispatcher");
        } else virionDispatcher(&factoryEffect,effSetProgram,0,program,nullptr,0);
        subject->setParameterObserver(nullptr);
        const auto mode=patch.keyMode;
        check(subject->getInt(kKeyModeIndex)==int(mode) && subject->getBool(kMonoSwitchIndex)==virion::monophonic(mode),
              "factory program loads each preset's key mode and derives the Mono indicator");
        check(subject->getInt(glide)==patch.tiModulation.portamento,"factory program loads the preset's full glide setting");
        const unsigned writes=FactorySetterCounter::count.load();
        check(writes<retained,"native program dispatcher skips unchanged values as well as transient display fields");
        totalWrites+=writes;maxWrites=std::max(maxWrites,writes);
        subject->reset();subject->process(sc);
        allocation_probe::trackAllocations=false;
        check(!allocation_probe::allocations,"factory apply and first sound block remain allocation-free");
        check(subject->currentProgram()==int(program) && virion::samePatch(subject->audiblePatch(),reference->audiblePatch()),
              "all 256 optimized factory programs retain the full-setter native patch");
        const bool playable=subject->getInt(kResourceStatusIndex)==0;
        check(!requireResources || playable,"resource-backed factory program is playable");
        if(playable)
            check(subject->audiblePatch().keyMode==mode && subject->audiblePatch().tiModulation.portamento==patch.tiModulation.portamento,
                  "factory program replaces both audible key mode and glide, including zero glide");
        check(sl==rl && sr==rr,"all 256 factory programs retain exact note-on audio outcomes");
        for(int index=0;index<kParamCount;++index) {
            if(!transient[size_t(index)])check(subject->getNormalised(index)==reference->getNormalised(index),"factory apply preserves every persistent/native/UI alias including optional metadata");
        }
        check(state(*subject)==state(*reference),"all 256 factory saved states differ only in explicitly transient graph displays");
    });
    const size_t count=library.entries.size();
    check(count==size_t(filePreset?subject->presetCount():subject->numPrograms()),"independent bank covers every exposed preset");
    const size_t denseBytes=count*kParamCount*sizeof(float);
    check(subject->presetValueStorage()<denseBytes/4,"compact program records use less than one quarter of the old value storage");
    std::cout<<"Preset value storage: "<<subject->presetValueStorage()<<" bytes for "<<count<<" programs (previously "<<denseBytes<<" bytes)\n";
    std::cout<<"Program setter calls: "<<retained<<" -> "<<double(totalWrites)/count
             <<" average, "<<maxWrites<<" maximum\n";
    std::cout<<"PASS: all "<<count<<" programs match full-setter persistent states, native patches and note-on audio; transient graphs retained, no allocations\n";
}
void testFactoryPresetFiles() {
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numPrograms==1,"file catalogue exposes one VST placeholder");
    auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
    check(plugin.usesFactoryPresetFiles(),"test fixture enables the factory file catalogue");
    char name[64]{};
    const auto dispatch=[&](VstInt32 opcode,VstInt32 index=0,VstIntPtr value=0,void* ptr=nullptr) {
        return effect->dispatcher(effect,opcode,index,value,ptr,0);
    };
    const auto checkIndexedTitle=[&](const std::string& expected) {
        check(dispatch(effGetProgramNameIndexed,0,0,name)==1 && name==expected &&
              dispatch(effGetProgramNameIndexed,1,0,name)==0,"only file slot zero is exposed, with the active preset's title");
        dispatch(effGetProgramName,0,0,name);
        check(name==expected,"the unindexed program name also matches the portable factory title");
    };
    checkIndexedTitle("Cut KS");
    const auto load=[&](auto& chunk){return dispatch(effSetChunk,1,VstIntPtr(chunk.size()),chunk.data());};
    auto chosen=factoryPresetReference(211);
    check(load(chosen)==1 && plugin.currentProgram()==211 && dispatch(effGetProgram)==0,"loading an XPL changes the Virion preset while the VST slot stays zero");
    checkIndexedTitle(plugin.filePresetTitle(211));
    dispatch(effSetProgram);
    check(plugin.currentProgram()==211,"a host placeholder selection does not overwrite a loaded XPL");
    for(const size_t offset:{4,8,12,16,20,25}) {
        auto invalid=chosen;invalid[offset]^=1;
        check(load(invalid)==0 && plugin.currentProgram()==211,"invalid XPL references leave the current preset intact");
    }
    check(dispatch(effSetChunk,1,27,chosen.data())==0 && plugin.currentProgram()==211,"truncated XPL references are rejected");
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    effect->processReplacing(effect,nullptr,outputs,32);
    const int macro=indexOf(plugin,"macro.brightness");
    plugin.setNormalised(macro,.321f);
    void* bytes=nullptr;
    const auto size=dispatch(effGetChunk,0,0,&bytes);
    check(size>28 && bytes,"projects still save complete editable state");
    std::vector<uint8_t> project(static_cast<uint8_t*>(bytes),static_cast<uint8_t*>(bytes)+size);
    auto different=factoryPresetReference(0);
    check(load(different)==1 && plugin.currentProgram()==0,"slot zero remains selectable by file");
    check(dispatch(effSetChunk,0,project.size(),project.data())==1,"ordinary project chunks load in the file profile");
    effect->processReplacing(effect,nullptr,outputs,32);
    check(plugin.currentProgram()==211 && plugin.getNormalised(macro)==.321f,"project load restores the saved factory slot and live edits");
    dispatch(effClose);
    std::cout<<"PASS: file catalogue enumeration, placeholder isolation, malformed reference rejection and full project round trip\n";
}
void testPresetNotificationCoalescing() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(false);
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
    plugin->setNormalised(0,1);
    host.values[0].store(1);
    const int rebuilds=host.rebuilds.load();
    {Virion::ChoiceRestoreScope guard(*plugin);
        plugin->set(kBrowserLoads[size_t(selected)],1);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;plugin->process(ctx);allocation_probe::trackAllocations=false;
        check(!allocation_probe::allocations && plugin->currentProgram()==initial,"browser apply defers without waiting or allocating while a bulk restore owns its gate");
    }
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;plugin->process(ctx);allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations && plugin->currentProgram()==expected,"deferred browser selection applies the requested program allocation-free after the bulk guard releases");
    check(idle([&]{return host.values[kBrowserCurrentIndex].load()==plugin->getNormalised(kBrowserCurrentIndex) &&
                    host.values[0].load()==plugin->getNormalised(0) && host.values[0].load()!=1;}),
          "browser selection publishes the new preset name and changed visible controls");
    tick=plugin->visualWorkerTick();
    check(idle([&]{return plugin->visualWorkerTick()>=tick+2;}),"browser refresh worker settles");
    check(host.rebuilds.load()==rebuilds,"browser selection on Main does not request a full display refresh");
    const auto beforeRefresh=plugin->browserRefreshCount();
    for(const int row:kBrowserRows)plugin->setNormalised(row,0);
    plugin->process(ctx);plugin->process(ctx);
    check(plugin->getInt(kBrowserRows[0])>0 && plugin->browserRefreshCount()==beforeRefresh+1,
          "multiple external browser-row writes coalesce into one canonical metadata refresh");
    const int firstPage=plugin->getInt(kBrowserPageIndex);
    const int previousPageCommand=int(kBrowserRows.size())+1;
    const int nextPageCommand=previousPageCommand+1;
    for(int count=1;count<=2;++count) {
        plugin->set(kBrowserCommandIndex,float(nextPageCommand));plugin->process(ctx);
        check(plugin->getInt(kBrowserCommandIndex)==0 && plugin->getInt(kBrowserPageIndex)==firstPage+count,
              "shared browser command rearms for consecutive Next presses");
    }
    check(plugin->currentProgram()==expected,"browser paging does not select a preset");
    plugin->set(kBrowserCommandIndex,float(previousPageCommand));plugin->process(ctx);
    check(plugin->getInt(kBrowserPageIndex)==firstPage+1,"shared browser command handles Previous");
    const int currentRow=plugin->getInt(kBrowserRows[0])-1;
    plugin->set(kUIBrowserOpenIndex,1);
    host.values[kUIBrowserOpenIndex].store(1);
    host.values[kBrowserCommandIndex].store(plugin->param(kBrowserCommandIndex).toNormalised(1));
    plugin->set(kBrowserCommandIndex,1);plugin->process(ctx);
    check(plugin->currentProgram()==currentRow && !plugin->getBool(kUIBrowserOpenIndex),
          "shared browser command loads the row on the current page and closes the picker");
    check(idle([&]{return host.values[kUIBrowserOpenIndex].load()==0 && host.values[kBrowserCommandIndex].load()==0;}),
          "the picker close and command reset reach the host");
}

void testNativePresetHeaderRefresh() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true);
    const bool fileCatalogue=plugin->usesFactoryPresetFiles();
    host.headerUsesIndexedName=fileCatalogue;
    effect.object=plugin.get();effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;effect.dispatcher=&virionDispatcher;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    const auto wait=[&](auto predicate) {
        for(int tick=0;tick<2000;++tick) {
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto expected=[&](int program) {
        const auto title=fileCatalogue?plugin->filePresetTitle(program):plugin->presetName(program);
        return std::make_pair(fileCatalogue?0:program,title.substr(0,kVstMaxProgNameLen));
    };
    const auto metadata=[&] {
        char name[64]{};
        const int program=int(effect.dispatcher(&effect,effGetProgram,0,0,nullptr,0));
        effect.dispatcher(&effect,effGetProgramName,0,0,name,0);
        return std::make_pair(program,std::string(name));
    };
    const auto noRefresh=[&](int count,const char* message) {
        const auto due=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
        const auto tick=plugin->visualWorkerTick();
        check(wait([&]{return std::chrono::steady_clock::now()>=due &&
                              plugin->visualWorkerTick()>=tick+8 && plugin->visualsReady();}),
              "native preset header probe reaches a quiet worker boundary");
        check(host.rebuilds.load()==count,message);
    };
    process();check(wait([&]{return plugin->visualsReady();}),"native preset header probe starts settled");
    host.queryHeader(&effect);
    check(host.header()==expected(plugin->currentProgram()),"initial host header reads the committed native program");
    check(host.rebuilds.load()==0,"native startup needs no preset-header invalidation");
    std::array<int,3> rows{},programs{};size_t found=0;
    for(size_t row=0;row<kBrowserRows.size() && found<rows.size();++row) {
        const int program=plugin->getInt(kBrowserRows[row])-1;
        if(program<0 || program==plugin->currentProgram())continue;
        rows[found]=int(row);programs[found]=program;++found;
    }
    check(found==rows.size(),"native header burst uses three distinct actual browser presets");
    const auto select=[&](int row) {
        const int load=kBrowserLoads[size_t(row)];
        effect.setParameter(&effect,plugin->hostParameter(load),plugin->getBool(load)?0.f:1.f);
        process();
    };
    const auto selectFromHost=[&](int program) {
        if(fileCatalogue) {
            auto chunk=factoryPresetReference(uint32_t(program));
            check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(chunk.size()),chunk.data(),0)==1,
                  "native header probe selects a factory preset through its portable reference");
        } else effect.dispatcher(&effect,effSetProgram,0,program,nullptr,0);
        process();
    };
    const auto beforeQueries=host.headerQueries.load();
    const auto browserRowCallbacks=[&] {
        unsigned result=0;
        for(const int index:kBrowserRows)result+=host.parameterCallbacks[size_t(index)].load();
        return result;
    };
    const auto originalRowCallbacks=browserRowCallbacks();
    for(size_t i=0;i<rows.size();++i) {
        select(rows[i]);
        check(plugin->currentProgram()==programs[i] && plugin->getInt(kBrowserCurrentIndex)==programs[i] &&
              metadata()==expected(programs[i]),"every in-skin selection commits both native metadata opcodes and the local preset label");
    }
    check(wait([&]{return host.rebuilds.load()>0;}),"committed in-skin preset changes eventually invalidate the native host header");
    check(host.rebuilds.load()==1 && host.headerQueries.load()==beforeQueries+1 &&
          host.header()==expected(programs.back()),"one coalesced synchronous host re-query receives the latest program index and title");
    check(wait([&]{return host.values[kBrowserCurrentIndex].load()==plugin->getNormalised(kBrowserCurrentIndex);}),
          "the local cached preset label also reaches the final committed selection");
    noRefresh(1,"the settled in-skin burst produces no second broad refresh");
    check(browserRowCallbacks()==originalRowCallbacks,
          "switching presets without browsing preserves the derived rows without resending them");
    select(rows.back());noRefresh(1,"reselecting the same native preset identity schedules no broad refresh");
    selectFromHost(programs.front());
    check(metadata()==expected(programs.front()),"host-originated program selection publishes its committed metadata");
    noRefresh(1,"host-originated native program selection schedules no redundant broad refresh");
    check(browserRowCallbacks()==originalRowCallbacks,
          "the host's preset selector cannot trigger a redundant browser row refresh");
    const auto state=plugin->internalSaveState();
    select(rows[1]);
    check(plugin->currentProgram()==programs[1],"host cancellation probe first commits a distinct in-skin selection");
    selectFromHost(programs.front());
    noRefresh(1,"host-originated program selection cancels a pending in-skin header refresh");
    select(rows[2]);
    check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(state.size()),const_cast<uint8_t*>(state.data()),0)==1,
          "native header probe restores an actual saved VST chunk");
    process();
    check(plugin->currentProgram()==programs.front() && metadata()==expected(programs.front()),
          "chunk restoration publishes the saved committed native program metadata");
    noRefresh(1,"host-originated chunk restoration cancels a pending in-skin header refresh");
    check(host.headerDuringRestore.load()==0 && host.audioCallbacks.load()==0,
          "native header callbacks run after restoration gates release and outside the audio thread");
    check(host.highParameterCallbacks.load()==0,"native preset operations deliver no parameter callback above the MPC limit");
    std::cout<<"PASS: native preset header "<<(fileCatalogue?"indexed XPL":"program")<<
        " metadata, committed burst coalescing, same-identity suppression and host/chunk cancellation off audio\n";
}

void testNativeSoftKnobs() {
    using namespace virion_ti_soft;
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    effect.object=plugin.get();effect.getParameter=&virionGetParameter;
    effect.setParameter=&virionSetParameter;effect.dispatcher=&virionDispatcher;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    const auto load=[&](const char* name) {
        for(int program=0;program<plugin->presetCount();++program)if(plugin->presetName(program).find(name)!=std::string::npos) {
            effect.dispatcher(&effect,effSetProgram,0,program,nullptr,0);
            process();return;
        }
        check(false,"find TI Soft Knob fixture preset");
    };
    const auto wait=[](auto predicate) {
        for(int tick=0;tick<800;++tick) {
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto text=[&](int index,int opcode) {
        char output[64]{};
        effect.dispatcher(&effect,opcode,plugin->hostParameter(index),0,output,0);
        return std::string(output);
    };
    const auto edit=[&](int slot,float value) {
        effect.setParameter(&effect,plugin->hostParameter(knob(slot)),value);
        process();
    };
    for(const auto& route:std::array<std::pair<unsigned,const char*>,16>{{
            {42,"resonanceQ"},{82,"ringModLevel"},{89,"oscillator3Level"},
            {39,"tiModulation.filterFmDepth"},{65,"tiModulation.velocityFmDepth"},{81,"tiModulation.punch"},
            {48,"tiModulation.lfo0.contour"},{49,"tiModulation.lfo1Depth0"},
            {53,"tiModulation.lfo1Depth4"},{58,"tiModulation.lfo2Depth3"},
            {60,"tiModulation.lfo3Rate"},{61,"tiModulation.lfo2.amount"},
            {92,"tiModulation.lfo0.amount"},{93,"tiModulation.lfo1.amount"},
            {105,"arpeggiator.mode"},{118,"effects.reverbMix"}}})
        check(kTISoftSoundTargets[route.first]==indexOf(*plugin,route.second),
              "direct Soft Knob targets use the TI destination ordinals");
    check(matrixMixEffect(101)==MixEffect::none && matrixMixEffect(102)==MixEffect::phaser,
          "Phaser Mix captions use the matrix destination ordinal");
    const int delay=indexOf(*plugin,"effects.delayMix");
    load("Squashy");
    check(wait([&]{return host.values[enabled(1)].load()==1.f && host.parameterCallbacks[readout(1)].load()>0;}) &&
          text(knob(1),effGetParamName)=="Simple Delay" && text(caption(1),effGetParamDisplay)=="Simple Delay",
          "effect Soft Knob names use the selected delay in the skin and Q-Link");
    check(std::abs(effect.getParameter(&effect,plugin->hostParameter(knob(1)))-plugin->getNormalised(delay))<1e-6,
          "Soft Knob reads the existing delay mix parameter");
    check(effect.dispatcher(&effect,effCanBeAutomated,plugin->hostParameter(knob(1)),0,nullptr,0)==0,
          "TI Soft Knob proxy has no independent automation lane");
    edit(1,.25f);
    check(wait([&]{return std::abs(plugin->getNormalised(delay)-.25f)<1e-6;}),
          "Soft Knob edits the canonical delay mix");
    const auto saved=plugin->internalSaveState();
    const auto priorControllerReadout=host.parameterCallbacks[readout(1)].load();
    load("Cut KS");
    const float unassignedDelay=plugin->getNormalised(delay);
    check(wait([&]{return host.parameterCallbacks[readout(1)].load()>priorControllerReadout &&
                          host.values[enabled(1)].load()==1.f &&
                          text(caption(1),effGetParamDisplay)=="Cutoff" &&
                          text(readout(1),effGetParamDisplay)=="0";}),
          "the preset cutoff controller has its authored name and a live readout");
    edit(1,.85f);
    check(wait([&]{return text(readout(1),effGetParamDisplay)=="108" &&
                          std::abs(host.values[knob(1)].load()-108.f/127)<1e-6;}) &&
          plugin->getNormalised(delay)==unassignedDelay,
          "the gesture drives the current preset's CC15 route after the assignment changes");
    check(plugin->internalLoadState(saved.data(),saved.size()),"restore saved Soft Knob preset");
    plugin->reset();process();
    check(wait([&]{return host.values[enabled(1)].load()==1.f && std::abs(host.values[knob(1)].load()-.25f)<1e-6;}) &&
          text(knob(1),effGetParamName)=="Simple Delay",
          "old chunk mechanism restores canonical sound values and reprojects the TI assignment");
    const unsigned captionCallbacks=host.parameterCallbacks[caption(1)].load();
    plugin->set(kTISoftDelayTypeIndex,3.f);
    process();
    check(wait([&]{return host.parameterCallbacks[caption(1)].load()>captionCallbacks &&
                          text(knob(1),effGetParamName)=="Tape Doppler Delay" &&
                          text(caption(1),effGetParamDisplay)=="Tape Doppler Delay";}),
          "an effect-type edit refreshes both Soft Knob names at the same mix value");
    check(std::abs(plugin->getNormalised(delay)-.25f)<1e-6,
          "changing the caption does not change the canonical mix control");
    const auto waitForAssignment=[&](int slot,unsigned prior,const char* expected,int target) {
        const auto expectedNormal=[&]{return target>=0?plugin->getNormalised(target):0.f;};
        const bool ready=wait([&]{return host.parameterCallbacks[readout(slot)].load()>prior &&
                              host.values[enabled(slot)].load()==1.f &&
                              text(caption(slot),effGetParamDisplay)==expected &&
                              std::abs(host.values[knob(slot)].load()-expectedNormal())<1e-6;});
        if(!ready)std::cerr<<"Soft slot "<<slot+1<<" caption "<<text(caption(slot),effGetParamDisplay)
                           <<", value "<<host.values[knob(slot)].load()<<", expected "<<expectedNormal()
                           <<", enabled "<<host.values[enabled(slot)].load()<<'\n';
        return ready;
    };
    const int resonance=indexOf(*plugin,"resonanceQ");
    auto prior=host.parameterCallbacks[readout(1)].load();
    load("BassdrumBB");
    check(waitForAssignment(1,prior,"Sharpen",resonance),
          "the imported Sharpen caption reads its assigned Filter 1 Resonance");
    edit(1,.375f);
    check(std::abs(plugin->getNormalised(resonance)-.375f)<1e-6,
          "the custom name edits the actual assigned destination");
    const int reverb=indexOf(*plugin,"effects.reverbMix");
    prior=host.parameterCallbacks[readout(1)].load();
    load("BaliaRp BB");
    check(waitForAssignment(1,prior,"Ambience Reverb",reverb),
          "the TI reverb-send destination binds to the canonical reverb amount");
    edit(1,.625f);
    check(std::abs(plugin->getNormalised(reverb)-.625f)<1e-6,
          "TI Reverb Send updates the same sound value as the FX page");
    load("Droplet");
    check(text(caption(2),effGetParamDisplay)=="Soften","a descriptive Soft Knob label takes precedence");
    plugin->set(kTISoftNameParameters[2],0.f);
    check(text(caption(2),effGetParamDisplay)=="Large Room Reverb",
          "an automatic controller label describes its single reverb send");
    load("Plugged KS");
    check(text(knob(1),effGetParamName)=="Mix" && text(caption(1),effGetParamDisplay)=="Mix",
          "the preset's explicit Mix name is preserved");
    const int name=kTISoftNameParameters[1];
    const int destination=kTISoftDestinationParameters[1];
    const int originalDestination=plugin->getInt(destination);
    const int namePanel=kChoicePanelForControl[size_t(kChoiceOpenForParameter[size_t(name)])];
    const auto& picker=kChoicePanelBindings[size_t(namePanel)];
    const auto touch=[&](int index,float normal) {
        effect.setParameter(&effect,plugin->hostParameter(index),normal);
    };
    check(picker.count==88 && picker.valueCount==128 &&
          effect.dispatcher(&effect,effCanBeAutomated,plugin->hostParameter(name),0,nullptr,0)==0,
          "the label picker exposes the TI catalogue using a nonautomatable 7-bit stored value");
    touch(name,100.f/127);
    touch(picker.open,1.f);
    check(plugin->getInt(picker.cursor)==0 && plugin->getInt(name)==100 &&
          text(caption(1),effGetParamDisplay)=="Osc Balance",
          "reserved saved names browse from Auto and survive opening the picker");
    touch(name,36.f/127);
    touch(picker.open,1.f);
    check(plugin->getInt(picker.cursor)==36 && plugin->getInt(picker.page)==3,
          "opening a picker selects the current raw name and page");
    touch(name,87.f/127);
    check(!plugin->getBool(picker.open) && plugin->getInt(name)==87 &&
          text(caption(1),effGetParamDisplay)=="Speaker",
          "tapping the last label stores its TI ordinal and closes the picker");
    const auto named=plugin->internalSaveState();
    load("Cut KS");
    check(plugin->internalLoadState(named.data(),named.size()),"restore the chosen label from a saved project");
    plugin->reset();process();
    check(plugin->getInt(name)==87 && plugin->getInt(destination)==originalDestination &&
          text(caption(1),effGetParamDisplay)=="Speaker",
          "renaming persists and keeps the original assignment");
    virion::Patch namedPatch;
    namedPatch.tiModulation.enabled=true;
    namedPatch.tiModulation.softNames[1]=std::uint8_t(plugin->getInt(name));
    namedPatch.tiModulation.softDestinations[1]=std::uint8_t(plugin->getInt(destination));
    std::stringstream sparse;
    virion::Patch restoredNamed;
    check(virion::saveSparsePreset(sparse,namedPatch) && virion::loadPreset(sparse,restoredNamed) &&
          restoredNamed.tiModulation.softNames[1]==87 &&
          restoredNamed.tiModulation.softDestinations[1]==originalDestination,
          "a sparse Virion preset retains the label and its destination");
    touch(picker.open,1.f);
    check(plugin->getInt(picker.cursor)==87 && plugin->getInt(picker.page)==8,
          "the picker reopens on the restored label");
    touch(picker.cursor,0.f);
    touch(picker.confirm,1.f);
    check(plugin->getInt(name)==87,"wheel confirmation is staged before the next callback");
    const auto pendingLabel=plugin->internalSaveState();
    process();
    check(!plugin->getBool(picker.open) && plugin->getInt(name)==0 &&
          text(caption(1),effGetParamDisplay)=="Osc Balance",
          "wheel-confirmed Auto stores zero and restores the contextual label");
    load("Cut KS");
    check(plugin->internalLoadState(pendingLabel.data(),pendingLabel.size()),"restore immediately saved wheel choice");
    plugin->reset();process();
    check(!plugin->getBool(picker.open) && plugin->getInt(name)==0,
          "saving before the audio callback retains the confirmed name");
    int balanceRoute=-1;
    for(const auto& row:kTIRawMatrixSlots)if(unsigned(plugin->getInt(row.source))==matrixControllerSource(originalDestination))
        for(size_t leg=0;leg<row.destinations.size();++leg)
            if(plugin->getInt(row.destinations[leg])==20 && plugin->getInt(row.amounts[leg])!=0)balanceRoute=row.destinations[leg];
    check(balanceRoute>=0,"Plugged KS has an active oscillator balance route");
    const auto priorRouteCaption=host.parameterCallbacks[caption(1)].load();
    plugin->set(balanceRoute,24.f);
    process();
    check(wait([&]{return host.parameterCallbacks[caption(1)].load()>priorRouteCaption &&
                           text(caption(1),effGetParamDisplay)=="Filter 1 Cutoff";}),
          "changing a matrix route refreshes an Auto label at the current dial value");
    touch(picker.open,1.f);
    touch(picker.cursor,85.f/87);
    check(plugin->getInt(picker.page)==8 && plugin->getInt(name)==0,
          "turning the wheel across pages leaves the saved label alone");
    touch(picker.confirm,0.f);
    const auto pendingVowel=plugin->internalSaveState();
    process();
    check(plugin->getInt(name)==85 && text(caption(1),effGetParamDisplay)=="Vowel",
          "wheel confirmation uses the original 7-bit range on the last page");
    load("Cut KS");
    check(plugin->internalLoadState(pendingVowel.data(),pendingVowel.size()),"restore a pending nonzero label");
    plugin->reset();process();
    check(plugin->getInt(name)==85 && text(caption(1),effGetParamDisplay)=="Vowel",
          "saving immediately retains the pending nonzero label ordinal");
    prior=host.parameterCallbacks[readout(0)].load();
    load("BadWasp");
    const int amount=kTIRawMatrixSlots[0].amounts[0];
    check(waitForAssignment(0,prior,"Depth",amount),
          "the TI Assign 1 Amount 1 destination binds to the first signed matrix amount");
    edit(0,.75f);
    check(std::abs(plugin->get(amount)-plugin->param(amount).toPlain(.75f))<1e-6,
          "an assignment amount Soft Knob edits the existing matrix control");
    plugin->set(kTISoftNameParameters[0],0.f);
    const auto priorAmountCaption=host.parameterCallbacks[caption(0)].load();
    plugin->set(kTIRawMatrixSlots[0].destinations[0],67.f);
    process();
    check(wait([&]{return host.parameterCallbacks[caption(0)].load()>priorAmountCaption &&
                           text(caption(0),effGetParamDisplay)=="Simple Delay";}),
          "a change to the mix destination updates a matrix amount Soft Knob caption");
    prior=host.parameterCallbacks[readout(0)].load();
    load("GaceBs  BB");
    const int cutoffDepth=indexOf(*plugin,"tiModulation.lfo2Depth3");
    check(waitForAssignment(0,prior,"Modulate",cutoffDepth),
          "the imported Soft Knob reads the signed LFO 2 to Cutoff 2 depth");
    edit(0,.25f);
    check(plugin->get(cutoffDepth)==plugin->param(cutoffDepth).toPlain(.25f),
          "the Soft Knob changes the canonical LFO depth");
    prior=host.parameterCallbacks[readout(2)].load();
    load("ChillEP dt");
    const int vibratoDepth=indexOf(*plugin,"tiModulation.lfo2.amount");
    check(waitForAssignment(2,prior,"Mutate",vibratoDepth),
          "a factory Soft Knob reads the unipolar LFO 3 assignment depth");
    edit(2,.75f);
    check(plugin->get(vibratoDepth)==plugin->param(vibratoDepth).toPlain(.75f),
          "the Soft Knob updates the canonical LFO 3 assignment depth");
    prior=host.parameterCallbacks[readout(2)].load();
    load("JB TriLead");
    const int filterFmDepth=indexOf(*plugin,"tiModulation.filterFmDepth");
    check(waitForAssignment(2,prior,"Sharpen",filterFmDepth) && plugin->getInt(filterFmDepth)==0,
          "the Classic Soft Knob reads the signed filter-envelope FM amount");
    edit(2,.25f);
    check(plugin->get(filterFmDepth)==plugin->param(filterFmDepth).toPlain(.25f),
          "the Classic Soft Knob updates the filter-envelope FM amount");
    plugin->set(kTISoftClassicFMModeIndex,4.f);
    process();
    check(wait([&]{return host.values[enabled(2)].load()==0.f &&
                         text(readout(2),effGetParamDisplay)=="Unavailable";}),
          "the FM Soft Knob disables when the source switches to external audio");
    prior=host.parameterCallbacks[readout(2)].load();
    load("Tech   UXS");
    const int velocityFmDepth=indexOf(*plugin,"tiModulation.velocityFmDepth");
    check(waitForAssignment(2,prior,"FM",velocityFmDepth) && plugin->getInt(velocityFmDepth)==-64,
          "the Classic Soft Knob retains the preset's negative velocity FM depth");
    edit(2,.75f);
    check(plugin->get(velocityFmDepth)==plugin->param(velocityFmDepth).toPlain(.75f),
          "the Classic Soft Knob updates the velocity FM depth");
    prior=host.parameterCallbacks[readout(0)].load();
    load("Lift   UXS");
    const int punch=indexOf(*plugin,"tiModulation.punch");
    check(waitForAssignment(0,prior,"Punch",punch) && plugin->getInt(punch)==0,
          "the Punch Soft Knob reads the original unipolar amount");
    edit(0,.75f);
    check(plugin->get(punch)==plugin->param(punch).toPlain(.75f),
          "the Soft Knob updates the canonical Punch amount");
    prior=host.parameterCallbacks[readout(0)].load();
    load("KM Plk2");
    check(waitForAssignment(0,prior,"Tone",modWheel) && text(readout(0),effGetParamDisplay)=="0",
          "the fully mapped multi-leg Mod Wheel assignment is enabled");
    edit(0,.5f);
    check(wait([&]{return std::abs(host.values[knob(0)].load()-64.f/127)<1e-6;}),
          "Soft Knob and Mod Wheel share the same quantized controller state");
    prior=host.parameterCallbacks[readout(1)].load();
    load("HyperLd QR");
    const int wave=kWavetableIdParameters[1];
    check(waitForAssignment(1,prior,"Mutate",wave) && plugin->getInt(wave)==57,
          "Osc 2 Wave Select resolves to the Wavetable selector in table mode");
    edit(1,.25f);
    check(plugin->getInt(wave)==25,"the mode-aware TI Wave Select changes the existing wavetable identity");
    std::cout<<"PASS: TI Soft Knob effect captions, controller routes, direct edits and saved canonical value\n";
}

void testNativeParameterAliases() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    effect.object=plugin.get();effect.getParameter=&virionGetParameter;
    effect.setParameter=&virionSetParameter;effect.dispatcher=&virionDispatcher;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    const auto wait=[&](auto predicate) {
        for(int tick=0;tick<3000;++tick) {
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto physical=[&](int canonical) {
        const int index=plugin->hostParameter(canonical);
        check(index>=0 && index<kNativeMpcParameterLimit,"every native host operation uses a physical index below4096");
        return index;
    };
    const auto read=[&](int canonical){return effect.getParameter(&effect,physical(canonical));};
    const auto set=[&](int canonical,float normal){effect.setParameter(&effect,physical(canonical),normal);};
    const auto plain=[&](int canonical,float value){set(canonical,plugin->param(canonical).toNormalised(value));};
    const auto text=[&](int canonical,int opcode) {
        char output[64]{};effect.dispatcher(&effect,opcode,physical(canonical),0,output,0);return std::string(output);
    };
    std::array<bool,kNativeMpcParameterLimit> used{};
    check(kNativeMpcParameterLimit==4096 && kNativeMpcParameterAliases.size()==size_t(kParamCount-4096),
          "native host alias table covers the complete canonical high-index suffix");
    for(int canonical=kNativeMpcParameterLimit;canonical<kParamCount;++canonical) {
        const int alias=physical(canonical);
        check(!used[size_t(alias)] && std::find(kVisualBank1.begin(),kVisualBank1.end(),alias)!=kVisualBank1.end(),
              "native aliases uniquely borrow retired second-bank display slots");
        used[size_t(alias)]=true;
        check(plugin->canonicalHostParameter(alias)==canonical &&
              read(canonical)==plugin->hostParameterValue(canonical),"every low-index alias resolves and reads its original canonical parameter");
    }
    for(int index=0;index<kNativeMpcParameterLimit;++index) {
        const int canonical=plugin->canonicalHostParameter(index);
        host.values[size_t(canonical)].store(effect.getParameter(&effect,index));
        if(!used[size_t(index)])check(canonical==index && plugin->hostParameter(index)==index,
                                     "all unborrowed low host indices retain their original identity");
    }
    check(plugin->canonicalHostParameter(-1)==-1 && plugin->hostParameter(kParamCount)==kParamCount,
          "host mapping preserves invalid-index guards");
    process();check(wait([&]{return plugin->visualsReady();}),"native alias fixture starts with no graph demand");
    const int mode=kOscillatorTypeParameters[0],shape=kClassicUIShapeParameters[0];
    const int fx=indexOf(*plugin,"effects.delayMode");
    const int request=kUIGraphRequestParameters[1],endpoint=virion_native_graph::parameter(0,96);
    check(mode>=4096 && shape>=4096 && fx>=4096 && request>=4096 && endpoint>=4096,
          "mode, controls, FX, graph request and graph endpoint exercise the formerly inaccessible suffix");
    for(const int canonical:{4096,mode,shape,fx,request,endpoint,kNativeFilterPreviewIndex,kNativeFilterFrameIndex,
                            kNativeFilterPreviewParameters[0].front(),kNativeFilterPreviewParameters[1].back()}) {
        check(text(canonical,effGetParamName)==plugin->param(canonical).name.substr(0,31) &&
              text(canonical,effGetParamDisplay)==plugin->displayText(canonical).substr(0,31) &&
              text(canonical,effGetParamLabel)==plugin->param(canonical).unit.substr(0,31),
              "low physical metadata queries return the canonical name, display and units");
        check(effect.dispatcher(&effect,effCanBeAutomated,physical(canonical),0,nullptr,0)==plugin->param(canonical).automatable,
              "low physical automation queries preserve canonical editability");
    }
    VstParameterProperties properties{};
    check(effect.dispatcher(&effect,effGetParameterProperties,physical(mode),0,&properties,0)==1 &&
          (properties.flags&kVstParameterUsesIntegerMinMax) && properties.minInteger==0 && properties.maxInteger==7,
          "aliased oscillator mode keeps its eight discrete steps for native visibility gates");
    const float retired=plugin->getNormalised(physical(shape));
    plain(mode,0);process();
    const char shapeText[]="37";
    check(effect.dispatcher(&effect,effString2Parameter,physical(shape),0,const_cast<char*>(shapeText),0)==1,
          "typed native control input parses through the low-index dispatcher");
    process();
    check(std::abs(plugin->get(shape)-37)<1e-4 && std::abs(plugin->get(kClassicShapeParameters[0])*.01-37.0*64/50/127)<1e-5 &&
          read(shape)==plugin->getNormalised(shape) && plugin->getNormalised(physical(shape))==retired,
          "aliased native edits reach Classic DSP while leaving the borrowed stored display parameter untouched");
    if(plugin->nativeOscillatorsReady())
        check(std::abs(plugin->audiblePatch().classicShapes[0]-37.0*64/50/127)<1e-5,
              "actual-resource Classic playback receives the aliased Shape edit");
    const ChoicePanelBinding* choice=nullptr;
    for(const auto& binding:kChoicePanelBindings)if(binding.target==mode)choice=&binding;
    check(choice,"native alias gesture fixture uses the real oscillator choice binding");
    plain(choice->open,1);plain(choice->cursor,1);plain(choice->confirm,1);process();
    check(plugin->getInt(mode)==1 && !plugin->getBool(choice->open) && plugin->getBool(indexOf(*plugin,"hyper0.enabled")),
          "aliased dropdown open, wheel browse and confirmation commit the oscillator type and close its panel");
    if(plugin->nativeOscillatorsReady())check(plugin->audiblePatch().ti2HyperSaw[0],
                                            "actual-resource playback receives the confirmed HyperSaw algorithm");
    check(wait([&]{return host.parameterCallbacks[size_t(mode)].load()>0 &&
                         host.values[size_t(mode)].load()==plugin->getNormalised(mode);}),
          "committed high mode readback reaches the host through its low physical alias");
    plain(fx,3);process();
    check(plugin->getInt(fx)==3 && read(fx)==plugin->getNormalised(fx),
          "aliased FX control reads and writes its original DSP parameter");
    if(plugin->nativeOscillatorsReady())check(int(plugin->audiblePatch().effects.delayMode)==3,
                                            "actual-resource playback receives the aliased FX control");
    {
        auto legacy=std::make_unique<Virion>(false);AEffect oldEffect{};oldEffect.object=legacy.get();
        oldEffect.getParameter=&virionGetParameter;oldEffect.setParameter=&virionSetParameter;oldEffect.dispatcher=&virionDispatcher;
        for(int canonical=0;canonical<kParamCount;++canonical)
            check(legacy->hostParameter(canonical)==canonical && legacy->canonicalHostParameter(canonical)==canonical,
                  "legacy host parameters retain identity across the entire existing schema");
        const int alias=physical(shape);const float original=legacy->getNormalised(shape);
        oldEffect.setParameter(&oldEffect,alias,.231f);
        check(legacy->getNormalised(alias)==.231f && legacy->getNormalised(shape)==original &&
              oldEffect.getParameter(&oldEffect,alias)==.231f,"legacy VST access still addresses the original retired display slot");
        legacy->prepare(48000,32);legacy->set(mode,0);legacy->set(shape,29);legacy->set(fx,5);
        mpc::ProcessContext context;context.outputs=outputs;context.numOutputs=2;context.numFrames=32;context.sampleRate=48000;
        legacy->process(context);
        const auto oldState=parameterPrefixState(*legacy,4366);
        const float expectedRetired=legacy->getNormalised(alias);
        check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(oldState.size()),const_cast<uint8_t*>(oldState.data()),0)==1,
              "older canonical-ID chunks load through the native facade without parameter-index rewriting");
        process();
        check(plugin->getInt(mode)==0 && std::abs(plugin->get(shape)-29)<1e-4 && plugin->getInt(fx)==5 &&
              plugin->getNormalised(alias)==expectedRetired && read(shape)==plugin->getNormalised(shape),
              "older chunks restore canonical high controls and borrowed low display state independently");
    }
    const auto state=plugin->internalSaveState();size_t position=12;
    for(int canonical=0;canonical<kParamCount;++canonical) {
        const size_t length=state[position++];const std::string id(state.begin()+std::ptrdiff_t(position),state.begin()+std::ptrdiff_t(position+length));
        check(id==plugin->param(canonical).id,"native aliasing leaves serialized canonical parameter IDs and ordering unchanged");
        position+=length+8;
    }
    const int layout=kSourceLayoutParameters[2];
    set(layout,1.f);
    const auto savedLayout=plugin->internalSaveState();
    set(layout,0.f);
    check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(savedLayout.size()),const_cast<uint8_t*>(savedLayout.data()),0)==1,
          "native state restore accepts the retained legacy layout field");
    process();
    const auto restoredTick=plugin->visualWorkerTick();
    check(wait([&]{return plugin->visualWorkerTick()>=restoredTick+3;}),"native worker settles after layout state restore");
    check(read(layout)==1.f,"native fixed viewports preserve restored legacy layout state without publishing a new layout");
    const auto callbacks=host.physicalParameterCallbacks[size_t(physical(endpoint))].load();
    set(request,plugin->getBool(request)?0.f:1.f);
    check(wait([&]{return plugin->visualsReady() && host.physicalParameterCallbacks[size_t(physical(endpoint))].load()>callbacks;}),
          "a low-index graph request publishes the high canonical endpoint through a low physical callback");
    check(read(endpoint)==plugin->getNormalised(endpoint) && host.values[size_t(endpoint)].load()==read(endpoint),
          "native endpoint reads, callback payload and canonical graph cache agree");
    check(host.highParameterCallbacks.load()==0 && host.audioCallbacks.load()==0,
          "native mode, gestures, FX, chunk restore and graphs emit no callback at4096 or above and none on audio");
    std::cout<<"PASS: all "<<kNativeMpcParameterAliases.size()<<" native low-index aliases, VST metadata/input/choice gestures/FX/graph endpoint, legacy identity and canonical older chunks\n";
}

bool testHeldAmpEnvelopeEdits(bool reportOnly=false) {
    auto plugin=std::make_unique<Virion>();plugin->prepare(48000,32);
    AEffect effect{};effect.object=plugin.get();effect.setParameter=&virionSetParameter;
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=32;ctx.sampleRate=48000;
    const auto render=[&](unsigned blocks){double total=0;for(unsigned block=0;block<blocks;++block){plugin->process(ctx);total+=energy(left.data(),left.size())+energy(right.data(),right.size());}return total;};
    const bool hasTables=bool(std::ifstream(mpc::contentPath("ti2-envelope.tables")));
    bool all=true;unsigned cases=0;
    for(const bool native:{false,true}) {
        if(native && !hasTables)continue;
        const std::array<std::pair<const char*,float>,12> edits{{
            {"amplitude.attack",50},{"amplitude.decay",200},{"amplitude.sustain",70},{"amplitude.release",1000},
            {"ti2Amplitude0",32},{"ti2Amplitude1",64},{"ti2Amplitude2",100},{"ti2Amplitude4",80},
            {"macro.attack",60},{"macro.release",40},
            {"filterEnvelope.release",900},{"modEnvelope0.release",700}}};
        for(const bool tail:{false,true})for(const auto& edit:edits) {
            virion::Patch patch;patch.oscillator1=patch.oscillator2=virion::Waveform::sine;
            patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;
            patch.amplitude={0,0,.8,.7};patch.gain=.1;
            patch.ti2Amplitude=native;patch.ti2AmplitudeControls={0,0,96,64,96};
            loadPatchFixture(*plugin,valuesForPatch(patch));plugin->reset();
            ctx.midi=nullptr;ctx.numMidiEvents=0;render(1);
            check(plugin->ready(),"held AMP edit fixture is renderable with the selected resource cohort");
            const auto note=mpc::MidiEvent::noteOn(0,69,100);ctx.midi=&note;ctx.numMidiEvents=1;
            render(1);ctx.midi=nullptr;ctx.numMidiEvents=0;
            render(32);
            const auto off=mpc::MidiEvent::noteOff(0,69);
            if(tail){ctx.midi=&off;ctx.numMidiEvents=1;render(1);ctx.midi=nullptr;ctx.numMidiEvents=0;}
            const double before=render(2);const auto voices=plugin->activeVoices();
            const int index=indexOf(*plugin,edit.first);
            effect.setParameter(&effect,index,plugin->param(index).toNormalised(edit.second));
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            const double after=render(16);
            allocation_probe::trackAllocations=false;
            const bool ok=voices==1 && before>1e-8 && plugin->activeVoices()==voices && after>1e-8 && !allocation_probe::allocations;
            std::cout<<(tail?"AMP-TAIL ":"AMP-HELD ")<<(native?"TI2 ":"legacy ")<<edit.first<<": "<<(ok?"PASS":"STOPPED")
                     <<", voices="<<voices<<"->"<<plugin->activeVoices()<<", energy="<<before<<"->"<<after<<'\n';
            all=all&&ok;++cases;
        }
    }
    if(!reportOnly)check(all,"held AMP ADSR, raw controls and macros preserve active sounding voices without allocations");
    std::cout<<"AMP-HELD cases="<<cases<<", native_resource="<<hasTables<<'\n';
    return all;
}

void testSharedKnobs() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(false);effect.object=plugin.get();
    effect.setParameter=&virionSetParameter;effect.dispatcher=&virionDispatcher;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* output[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,output,32);};
    const auto wait=[&](auto predicate) {
        for(int tick=0;tick<1500;++tick) {
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto set=[&](int index,float normal){effect.setParameter(&effect,index,normal);};
    const auto plain=[&](int index,float value){set(index,plugin->param(index).toNormalised(value));};
    const auto text=[&](int index,int opcode=effGetParamDisplay) {
        char value[64]{};effect.dispatcher(&effect,opcode,index,0,value,0);return std::string(value);
    };
    const auto targetText=[&](int target) {
        if(target<0)return std::string();
        auto result=plugin->displayText(target);
        if(!plugin->param(target).unit.empty())result+=' '+plugin->param(target).unit;
        return result;
    };
    const auto settled=[&](const SharedKnobBinding& binding,int target,const std::string& caption) {
        const bool result=wait([&] {
            const float normal=target>=0?plugin->getNormalised(target):0;
            return plugin->getNormalised(binding.knob)==normal && host.values[size_t(binding.knob)].load()==normal &&
                plugin->displayText(binding.caption)==caption &&
                host.values[size_t(binding.caption)].load()==plugin->getNormalised(binding.caption) &&
                host.values[size_t(binding.readout)].load()==plugin->getNormalised(binding.readout) &&
                (target<0?plugin->getNormalised(binding.readout)==0:plugin->getNormalised(binding.readout)>0);
        });
        if(!result)std::cerr<<"Shared mirror: knob="<<plugin->param(binding.knob).id<<" target="<<target<<" selector="<<plugin->getInt(binding.selector)
            <<" shape="<<(binding.shape>=0?plugin->get(binding.shape):-1)<<" live="<<plugin->getNormalised(binding.knob)
            <<" expected="<<(target>=0?plugin->getNormalised(target):0)<<" cache="<<host.values[size_t(binding.knob)].load()
            <<" caption='"<<plugin->displayText(binding.caption)<<"' expectedCaption='"<<caption<<"' captionCache="<<host.values[size_t(binding.caption)].load()
            <<" captionLive="<<plugin->getNormalised(binding.caption)<<" readoutCache="<<host.values[size_t(binding.readout)].load()
            <<" readoutLive="<<plugin->getNormalised(binding.readout)<<'\n';
        return result;
    };
    check(kSharedKnobs.size()==28,"all 27 source slots and the Filter 2 slot have generated bindings");
    unsigned active=0,inactive=0;
    // This independent list describes the physical editor's public controls,
    // rather than decoding expected targets from the generated routing table.
    const auto expectedSource=[&](size_t osc,int mode) {
        std::vector<std::pair<int,std::string>> expected;
        const auto add=[&](const std::string& id,const char* caption){expected.emplace_back(indexOf(*plugin,id.c_str()),caption);};
        const auto number=std::to_string(osc);
        if(mode==0) {
            add("source"+number+".classic.shape","");add("source"+number+".classic.waveOrWidth","WAVE TYPE");
            if(osc<2)add("classic"+number+".keyFollow","KEY FOLLOW");
        } else if(mode==1) {
            add("hyper"+number+".density","DENSITY");add("hyper"+number+".spread","SPREAD");add("hyper"+number+".sync","SYNC");
        } else {
            add("wavetable"+number+".position","POSITION");add("wavetable"+number+".sharpness","INTERPOLATION");
            if(mode==3){add("wavePWM"+number+".width","PULSE WIDTH");add("wavePWM"+number+".detune","TABLE DETUNE");}
            if(mode>=4)add("grain"+number+".shift","FORMANT");
            if(mode==5 || mode==7){add("grain"+number+".spread","SPREAD");add("grain"+number+".detune","TABLE DETUNE");}
            if(osc==1)add("ti2WaveFmAmount","FM AMOUNT");
        }
        add("oscillator"+std::to_string(osc+1)+"Semitones","SEMITONE");
        if(osc)add(osc==1?"detuneCents":"oscillator3DetuneCents","DETUNE");
        return expected;
    };
    for(size_t osc=0;osc<3;++osc)for(int mode=0;mode<8;++mode) {
        const auto modeTick=plugin->visualWorkerTick();
        plain(kOscillatorTypeParameters[osc],float(mode));process();
        if(mode==0){plain(kClassicUIShapeParameters[osc],25);process();}
        check(wait([&]{return plugin->visualWorkerTick()>=modeTick+3;}),"new source mode reaches the worker before shared input");
        const auto expected=expectedSource(osc,mode);
        std::vector<int> actualTargets,expectedTargets;
        for(const auto& item:expected)expectedTargets.push_back(item.first);
        for(const auto& binding:kSharedKnobs)if(binding.selector==kOscillatorTypeParameters[osc] && binding.modes[size_t(mode)].target>=0)
            actualTargets.push_back(binding.modes[size_t(mode)].target);
        std::sort(actualTargets.begin(),actualTargets.end());std::sort(expectedTargets.begin(),expectedTargets.end());
        check(actualTargets==expectedTargets,"each oscillator mode exposes exactly its independently specified canonical controls");
        for(const auto& binding:kSharedKnobs)if(binding.selector==kOscillatorTypeParameters[osc]) {
            const int target=binding.modes[size_t(mode)].target;
            const auto found=std::find_if(expected.begin(),expected.end(),[&](const auto& item){return item.first==target;});
            const std::string caption=target<0?"":found->second;
            check(settled(binding,target,caption),"mode target, caption and readout mirror to the cached host");
            check(text(binding.caption)==caption,"shared caption reports the current physical-slot meaning");
            const auto name=target<0?plugin->param(binding.knob).name:caption.empty()?std::string("SHAPE"):caption;
            check(text(binding.knob,effGetParamName)==name,"VST shared-knob name follows its active target");
            check(text(binding.knob)==targetText(target) && text(binding.readout)==targetText(target),"shared knob and readout retain canonical formatting and units");
            if(target<0) {
                std::array<float,kParamCount> before{};
                for(const int index:kPatchParameters)before[size_t(index)]=plugin->getNormalised(index);
                set(binding.knob,.713f);
                for(const int index:kPatchParameters)check(plugin->getNormalised(index)==before[size_t(index)],"an unused shared slot cannot edit any native parameter");
                ++inactive;continue;
            }
            const float previous=plugin->getNormalised(target);
            const bool shape=std::find(kClassicUIShapeParameters.begin(),kClassicUIShapeParameters.end(),target)!=kClassicUIShapeParameters.end();
            const float requested=shape?(previous<.25f?.35f:.15f):(previous<.5f?.713f:.271f);
            const auto& parameter=plugin->param(target);
            const float expectedNormal=parameter.kind==mpc::Param::Kind::Float?requested:parameter.toNormalised(parameter.toPlain(requested));
            set(binding.knob,requested);
            if(plugin->getNormalised(target)!=expectedNormal || expectedNormal==previous)
                std::cerr<<"Shared input: osc="<<osc<<" mode="<<mode<<" knob="<<plugin->param(binding.knob).id<<" target="<<parameter.id
                         <<" before="<<previous<<" requested="<<requested<<" expected="<<expectedNormal<<" actual="<<plugin->getNormalised(target)<<'\n';
            check(plugin->getNormalised(target)==expectedNormal && expectedNormal!=previous,"real VST shared-knob input edits the active canonical target");
            check(settled(binding,target,caption),"edited canonical value returns through the same shared physical slot");
            const float captionBefore=plugin->getNormalised(binding.caption),readoutBefore=plugin->getNormalised(binding.readout);
            set(binding.caption,.99f);set(binding.readout,.99f);
            check(plugin->getNormalised(target)==expectedNormal && plugin->getNormalised(binding.caption)==captionBefore &&
                  plugin->getNormalised(binding.readout)==readoutBefore,"display-only shared handles ignore VST writes");
            ++active;
        }
        process();
    }
    const auto filterKnob=indexOf(*plugin,"ui.filter2.cutoffOrOffset");
    const auto filter=std::find_if(kSharedKnobs.begin(),kSharedKnobs.end(),[&](const auto& binding){return binding.knob==filterKnob;});
    check(filter!=kSharedKnobs.end() && filter->selector==kFilterCutoffLinkIndex &&
          filter->modes[0].target==kFilterBaseCutoffParameters[1] && filter->modes[1].target==kFilterGraphOffsetIndex,
          "Filter 2 shared slot routes independently specified cutoff and legal offset aliases");
    const int cutoff=filter->modes[0].target,offset=filter->modes[1].target;
    plain(kFilterCutoffLinkIndex,0);set(cutoff,.5f);set(offset,.5f);process();
    check(settled(*filter,cutoff,"CUTOFF"),"unlinked Filter 2 mirrors the cutoff control");
    const float firstReadout=host.values[size_t(filter->readout)].load();
    const auto firstNotifications=host.parameterNotifications[size_t(filter->readout)].load();
    plain(kFilterCutoffLinkIndex,1);process();
    check(settled(*filter,offset,"OFFSET"),"linked Filter 2 mirrors the offset control at the same dial position");
    check(plugin->getNormalised(filter->knob)==.5f && host.values[size_t(filter->readout)].load()!=firstReadout &&
          host.parameterNotifications[size_t(filter->readout)].load()>firstNotifications,
          "same-position target changes notify a distinct readout value despite native equal-value suppression");
    set(filter->knob,.75f);process();
    check(std::abs(plugin->get(kFilterOffsetIndex)-31.25f)<1e-4 && plugin->getNormalised(cutoff)==.5f,
          "linked shared edit reaches canonical Filter 2 offset and preserves its retained cutoff");
    plain(kFilterCutoffLinkIndex,0);process();check(settled(*filter,cutoff,"CUTOFF"),"cutoff target becomes writable again after unlinking");
    const float retainedOffset=plugin->get(kFilterOffsetIndex);set(filter->knob,.25f);process();
    check(plugin->getNormalised(cutoff)==.25f && plugin->get(kFilterOffsetIndex)==retainedOffset,
          "unlinked shared edit reaches Filter 2 cutoff and preserves its inactive offset");
    char typedCutoff[]="1000";
    check(effect.dispatcher(&effect,effString2Parameter,filterKnob,0,typedCutoff,0)==1,"shared Filter 2 typed input uses canonical Hz rather than its proxy range");
    process();
    check(std::abs(plugin->get(cutoff)-1000)<.01f && plugin->get(kFilterOffsetIndex)==retainedOffset,
          "typed Filter 2 cutoff preserves canonical Hz and the inactive offset");
    {
        Virion::ChoiceRestoreScope restore(*plugin);
        const float before=plugin->getNormalised(cutoff);char duringRestore[]="2000";
        set(filterKnob,.95f);
        check(effect.dispatcher(&effect,effString2Parameter,filterKnob,0,duringRestore,0)==0 && plugin->getNormalised(cutoff)==before,
              "shared numeric and typed input stay inert while a bulk restore owns the mapping");
    }
    // Force an older cutoff payload to be synchronously echoed after the host
    // changes this same widget to OFFSET. The real VST setter must reject it.
    set(offset,.8f);process();check(settled(*filter,cutoff,"CUTOFF"),"old cutoff mirror settles before crossing callback");
    const float untouchedOffset=plugin->getNormalised(offset);
    host.sharedEchoSelector.store(kFilterCutoffLinkIndex);host.sharedEchoSelection.store(1);
    host.echoSharedKnob.store(filterKnob);set(cutoff,.2f);
    check(wait([&]{return host.sharedEchoes.load()==1 && plugin->getBool(kFilterCutoffLinkIndex) &&
                         host.values[size_t(filterKnob)].load()==untouchedOffset;}),"synchronous stale VST echo crosses a real target-mode change");
    check(plugin->getNormalised(offset)==untouchedOffset && plugin->getNormalised(cutoff)==.2f,
          "old readback echo cannot edit the new offset target or replace either canonical value");
    process();check(settled(*filter,offset,"OFFSET"),"new target and units recover after the stale echo");
    const float savedCutoff=plugin->getNormalised(cutoff),savedOffset=plugin->get(kFilterOffsetIndex);
    std::vector<uint8_t> staleState;
    {
        Virion::ChoiceRestoreScope restore(*plugin);
        for(const int index:{filter->knob,filter->caption,filter->readout})plugin->setNormalised(index,.99f);
        check(plugin->getNormalised(filterKnob)==.99f,"stale-state fixture contains a proxy value different from its canonical target");
        staleState=parameterPrefixState(*plugin,kParamCount);
    }
    set(cutoff,.6f);set(offset,.7f);process();
    check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(staleState.size()),const_cast<uint8_t*>(staleState.data()),0)==1,
          "standard VST chunk path accepts stale transient shared readbacks");
    process();
    const bool restoredMirror=settled(*filter,offset,"OFFSET");
    if(plugin->getNormalised(cutoff)!=savedCutoff || std::abs(plugin->get(kFilterOffsetIndex)-savedOffset)>=1e-4 || !restoredMirror)
        std::cerr<<"Shared restore: cutoff="<<plugin->getNormalised(cutoff)<<" expected="<<savedCutoff<<" offset="<<plugin->get(kFilterOffsetIndex)
                 <<" expected="<<savedOffset<<" proxy="<<plugin->getNormalised(filterKnob)<<" target="<<plugin->getNormalised(offset)
                 <<" cache="<<host.values[size_t(filterKnob)].load()<<" caption="<<plugin->displayText(filter->caption)<<'\n';
    check(plugin->getNormalised(cutoff)==savedCutoff && std::abs(plugin->get(kFilterOffsetIndex)-savedOffset)<1e-4 && restoredMirror,
          "chunk restore derives shared readbacks from restored canonical state without replaying stale proxy values");
    // The official adapter cohort intentionally omits private native tables.
    // Start these audible Classic checks from an authored fallback-safe patch,
    // rather than retaining another source's deliberately unavailable mode.
    virion::Patch classicPatch;
    classicPatch.oscillator1=classicPatch.oscillator2=classicPatch.oscillator3=virion::Waveform::classic;
    classicPatch.filter1Mode=classicPatch.filter2Mode=virion::FilterMode::bypass;
    loadPatchFixture(*plugin,valuesForPatch(classicPatch));plugin->reset();process();
    for(size_t osc=0;osc<3;++osc) {
        plain(kOscillatorTypeParameters[osc],0);plain(kClassicUIShapeParameters[osc],25);process();
        const auto dual=std::find_if(kSharedKnobs.begin(),kSharedKnobs.end(),[&](const auto& binding){return binding.selector==kOscillatorTypeParameters[osc] && binding.wave==kClassicDualParameters[osc];});
        check(dual!=kSharedKnobs.end(),"each Classic wave/pulse control has one shared physical slot");
        set(kClassicDualParameters[osc],0);process();check(settled(*dual,kClassicDualParameters[osc],"WAVE TYPE"),"Classic spectral caption is explicit below center");
        const float oldReadout=host.values[size_t(dual->readout)].load();
        plain(kClassicUIShapeParameters[osc],75);set(kClassicDualParameters[osc],0);process();
        check(settled(*dual,kClassicDualParameters[osc],"PULSE WIDTH"),"Classic shared caption switches at the live Shape boundary");
        check(plugin->getNormalised(dual->knob)==0 && host.values[size_t(dual->readout)].load()!=oldReadout,
              "Classic units refresh when wave and pulse share an equal dial position");
        set(dual->knob,.75f);process();
        check(std::abs((osc==1?plugin->audiblePatch().pulseWidth2:plugin->audiblePatch().pulseWidth)-.125)<1e-5,
              "Classic shared pulse input reaches the existing canonical pulse-width DSP control");
        char typedWidth[]="75";
        check(effect.dispatcher(&effect,effString2Parameter,dual->knob,0,typedWidth,0)==1,"Classic shared numeric input accepts the displayed pulse percentage");
        process();
        check(std::abs((osc==1?plugin->audiblePatch().pulseWidth2:plugin->audiblePatch().pulseWidth)-.25)<1e-5,
              "typed 75 percent width reaches the existing canonical pulse DSP control");
    }
    // Imported Pulse3 edits share PW2 after the cached host acknowledges
    // its physical-slot mode. Stale/unpublished mirrors intentionally ignore input.
    for(const bool narrow:{false,true}) {
        virion::Patch imported;imported.oscillator3=virion::Waveform::pulse;
        imported.ti2OscillatorMix=true;imported.ti2ClassicPulseWidth=narrow;
        imported.pulseWidth=.35;imported.pulseWidth2=.25;
        loadPatchFixture(*plugin,valuesForPatch(imported));plugin->reset();process();
        const auto dual=std::find_if(kSharedKnobs.begin(),kSharedKnobs.end(),[](const auto& binding){
            return binding.selector==kOscillatorTypeParameters[2] && binding.wave==kClassicDualParameters[2];
        });
        check(dual!=kSharedKnobs.end(),"imported OSC3 has a shared physical width slot");
        const auto tick=plugin->visualWorkerTick();
        check(wait([&]{return plugin->visualWorkerTick()>=tick+3;}),"imported OSC3 physical mode reaches worker");
        check(settled(*dual,kClassicDualParameters[2],"PULSE WIDTH"),"imported OSC3 host acknowledges width mirror");
        set(dual->knob,.75f);process();
        const auto edited=plugin->audiblePatch();
        check(edited.oscillator3==virion::Waveform::classic && edited.ti2ClassicPulseWidth,
              "physical OSC3 width edit retains promotion and enables narrow mode");
        check(std::abs(edited.pulseWidth2-.125)<1e-6 && std::abs(edited.pulseWidth-.35)<1e-6,
              "physical imported OSC3 width edits PW2 without changing PW1");
    }
    check(host.rebuilds.load()==0,"shared knob mode and value updates need no broad host display rebuild");
    std::cout<<"PASS: "<<active<<" active and "<<inactive<<" inactive source shared-knob routes, all 8 modes, canonical filter routing, dynamic captions, equal-position units and synchronous stale VST echo\n";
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
    for(int index=0;index<kParamCount;++index)if(plugin->param(index).id.rfind("visual.",0)!=0 &&
        (!kUISkinUsesNativeTabs || virion_ti_soft::forHandle(index)<0) &&
        virion_ti_matrix::addresses[size_t(index)].field==virion_ti_matrix::Field::none &&
        plugin->param(index).id.rfind("ui.lfo",0)!=0 &&
        plugin->getNormalised(index)!=legacyNormals[size_t(index)]) {
        std::cerr<<"Legacy choice round-trip changed "<<plugin->param(index).id<<'\n';
        check(false,"legacy choice state retains every nonvisual normalized value exactly");
    }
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

struct OscillatorTypeDuringReadback {
    AEffect& effect;
    int trigger,physicalType;
    float normal;
    bool delivered=false;
    inline static OscillatorTypeDuringReadback* active=nullptr;
    static void observe(int index) {
        auto* probe=active;
        if(probe && index==probe->trigger && !probe->delivered) {
            probe->delivered=true;
            probe->effect.setParameter(&probe->effect,probe->physicalType,probe->normal);
        }
    }
};

void testHeldWavetablePosition(bool requireResources=false) {
    using namespace virion;
    const bool hasSampled=bool(std::ifstream(mpc::contentPath("ti-wavetables.vwt")));
    auto edited=std::make_unique<Virion>(true),reference=std::make_unique<Virion>(true);
    const bool hasNative=edited->nativeOscillatorsReady();
    if(!hasSampled && !hasNative) {
        check(!requireResources,"held wavetable Position test requires a local wavetable resource");
        return;
    }

    constexpr int frames=32;
    using Audio=std::array<std::array<float,frames>,2>;
    Audio actual{},expected{};
    AEffect effect{};effect.object=edited.get();effect.setParameter=&virionSetParameter;
    AEffect twinEffect{};twinEffect.object=reference.get();twinEffect.setParameter=&virionSetParameter;
    const auto process=[&](Virion& plugin,Audio& audio,double rate,bool start,bool held) {
        float* outputs[]{audio[0].data(),audio[1].data()};
        const auto note=mpc::MidiEvent::noteOn(0,60,100,0);
        mpc::ProcessContext ctx;ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=frames;ctx.sampleRate=rate;
        if(start){ctx.midi=&note;ctx.numMidiEvents=1;}
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        plugin.process(ctx);
        allocation_probe::trackAllocations=false;
        check(!allocation_probe::allocations,"wavetable Position edits allocate no audio-thread memory");
        check(plugin.ready(),"held wavetable Position fixture has its playback resources");
        if(held)check(plugin.activeVoices()==1,"wavetable Position preserves the existing note without retriggering");
    };
    const auto delta=[&] {
        double peak=0;
        for(size_t channel=0;channel<actual.size();++channel)for(size_t sample=0;sample<actual[channel].size();++sample)
            peak=std::max(peak,std::abs(double(actual[channel][sample])-expected[channel][sample]));
        return peak;
    };
    unsigned checked=0,longestResponse=0;
    for(const double rate:{44100.,48000.})for(size_t osc=0;osc<3;++osc)for(int path=0;path<=6;++path) {
        // Ordinary sampled/decoded and imported TI phase at both host rates.
        // The other five native modes share the same 48 kHz backend.
        if((path && !hasNative) || (path>1 && rate!=48000))continue;
        const bool liveType=osc==1 && path<=1;
        Patch patch;
        patch.oscillator1=osc==0?Waveform::wavetable:liveType?Waveform::classic:Waveform::sine;
        patch.oscillator2=osc==1?(liveType?Waveform::saw:Waveform::wavetable):Waveform::sine;
        patch.oscillator3=osc==2?Waveform::wavetable:Waveform::sine;
        patch.oscillatorMix=osc==1?1:0;
        patch.oscillator12Level=osc==2?0:1;
        patch.oscillator3Level=osc==2?1:0;
        patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
        patch.ti2ClassicFilters=false;patch.ti2WavePhase=path!=0;patch.ti2OscInitPhase=1;
        if(path==2)patch.ti2WavePWM[osc]=true;
        if(path>=3)patch.ti2GrainMode[osc]=uint8_t(path+1);
        patch.amplitude={0,0,1,0};patch.gain=.05;
        patch.wavetableIds[osc]=liveType?0:1; // ID 1 has multiple frames in both actual resource formats.
        const auto values=valuesForPatch(patch);
        for(auto* plugin:{edited.get(),reference.get()}) {
            loadPatchFixture(*plugin,values);
            plugin->prepare(rate,frames);
            process(*plugin,actual,rate,false,false);
        }
        process(*edited,actual,rate,true,true);
        process(*reference,expected,rate,true,true);
        for(int block=0;block<8;++block) {
            process(*edited,actual,rate,false,true);
            process(*reference,expected,rate,false,true);
        }
        check(actual==expected && energy(actual[0].data(),frames)>1e-12,
            "wavetable Position test starts with synchronized audible notes");
        if(liveType) {
            const int type=kOscillatorTypeParameters[osc];
            const int physicalType=edited->hostParameter(type);
            check(physicalType<kNativeMpcParameterLimit && edited->canonicalHostParameter(physicalType)==type &&
                  edited->audiblePatch().oscillator2==Waveform::saw,
                "held OSC2 Type switch starts in Classic mode through the native alias");
            const auto choice=std::find_if(kChoicePanelBindings.begin(),kChoicePanelBindings.end(),
                [&](const ChoicePanelBinding& binding){return binding.target==type;});
            check(choice!=kChoicePanelBindings.end(),"held OSC2 Type test uses the real popup option target");
            for(auto* target:{&effect,&twinEffect}) {
                auto& plugin=*static_cast<Virion*>(target->object);
                target->setParameter(target,plugin.hostParameter(choice->open),1.f);
            }
            const float selection=edited->param(type).toNormalised(2);
            if(rate==48000 && path==0) {
                // Drive the same host touch in the window after the first
                // source edit drain but before the final Type readback.
                edited->set(kClassicShapeParameters[0],75);
                reference->set(kClassicShapeParameters[0],75);
                OscillatorTypeDuringReadback probe{effect,kClassicUIShapeParameters[0],physicalType,selection};
                OscillatorTypeDuringReadback::active=&probe;
                edited->setParameterObserver(&OscillatorTypeDuringReadback::observe);
                process(*edited,actual,rate,false,true);
                edited->setParameterObserver(nullptr);
                OscillatorTypeDuringReadback::active=nullptr;
                process(*reference,expected,rate,false,true);
                check(probe.delivered && edited->getInt(type)==2,
                    "a Type touch arriving inside the callback survives the old Type readback");
            } else {
                effect.setParameter(&effect,physicalType,selection);
            }
            twinEffect.setParameter(&twinEffect,physicalType,selection);
            process(*edited,actual,rate,false,true);
            process(*reference,expected,rate,false,true);
            check(edited->audiblePatch().oscillator2==Waveform::wavetable &&
                  edited->audiblePatch().wavetableIds[osc]==1 && !edited->getBool(choice->open) && actual==expected,
                "touching Wavetable applies to held OSC2 and starts from a usable multi-frame table");
        }
        const int index=kWavetablePositionParameters[osc],physical=edited->hostParameter(index);
        check(physical<kNativeMpcParameterLimit && edited->canonicalHostParameter(physical)==index,
            "wavetable Position is bound to its physical MPC parameter");
        effect.setParameter(&effect,physical,1.f);
        unsigned firstResponse=0;
        for(unsigned block=1;block<=8;++block) {
            process(*edited,actual,rate,false,true);
            process(*reference,expected,rate,false,true);
            check(edited->audiblePatch().wavetablePositions[osc]==1 && reference->audiblePatch().wavetablePositions[osc]==0,
                "wavetable Position reaches the intended oscillator's audible patch on the next callback");
            if(!firstResponse && delta()>1e-8)firstResponse=block;
        }
        if(!firstResponse)std::cerr<<"Held Position: OSC "<<osc+1<<" at "<<rate<<" Hz, wavetable path "<<path<<'\n';
        check(firstResponse!=0,"wavetable Position changes audio within eight callback blocks while the note is held");
        longestResponse=std::max(longestResponse,firstResponse*unsigned(frames));

        effect.setParameter(&effect,physical,0.f);
        for(int block=0;block<160;++block) {
            process(*edited,actual,rate,false,true);
            process(*reference,expected,rate,false,true);
        }
        check(edited->audiblePatch().wavetablePositions[osc]==0 && delta()<1e-7,
            "returning Position to its starting value settles to the original sound on the same note");
        if(liveType && rate==48000 && path==0) {
            const int type=kOscillatorTypeParameters[osc],table=kWavetableIdParameters[osc];
            const auto set=[&](AEffect& instance,Virion& plugin,int parameter,float value) {
                instance.setParameter(&instance,plugin.hostParameter(parameter),plugin.param(parameter).toNormalised(value));
            };
            set(effect,*edited,table,0);process(*edited,actual,rate,false,true);
            check(edited->audiblePatch().wavetableIds[osc]==0,"the first single-frame table can still be chosen explicitly");
            set(effect,*edited,type,0);process(*edited,actual,rate,false,true);
            auto savedClassic=edited->internalSaveState();
            auto oldClassic=parameterPrefixState(*edited,5031);
            set(effect,*edited,type,2);process(*edited,actual,rate,false,true);
            check(edited->audiblePatch().oscillator2==Waveform::wavetable && edited->audiblePatch().wavetableIds[osc]==0,
                "leaving and returning to Wavetable preserves an explicitly selected single-frame table");

            auto restored=std::make_unique<Virion>(true);
            AEffect savedEffect{};savedEffect.object=restored.get();savedEffect.setParameter=&virionSetParameter;
            restored->internalSetSampleRate(rate);restored->internalSetBlockSize(frames);restored->internalResume();
            float* savedOutputs[]{actual[0].data(),actual[1].data()};
            const auto renderRestored=[&]{mpc::detail::processReplacing(&savedEffect,nullptr,savedOutputs,frames);};
            const auto restore=[&](std::vector<uint8_t>& state) {
                check(virionDispatcher(&savedEffect,effSetChunk,1,VstIntPtr(state.size()),state.data(),0)==1,
                    "the saved state restores through the native chunk path");
                renderRestored();
            };
            restore(savedClassic);
            check(restored->getInt(type)==0,"the saved source remains Classic until explicitly switched again");
            set(savedEffect,*restored,type,2);renderRestored();
            check(restored->audiblePatch().oscillator2==Waveform::wavetable && restored->audiblePatch().wavetableIds[osc]==0,
                "a formerly chosen single-frame table survives Classic state save and restore");
            auto oldWavetable=parameterPrefixState(*restored,5031);
            restore(oldWavetable);
            check(restored->audiblePatch().oscillator2==Waveform::wavetable && restored->audiblePatch().wavetableIds[osc]==0,
                "loading a pre-selection-marker wavetable project preserves its original sound");
            set(savedEffect,*restored,type,0);renderRestored();
            check(restored->getBool(kWavetableChosenParameters[osc]),"leaving a restored Wavetable remembers its selected table");
            restore(oldClassic);
            set(savedEffect,*restored,type,2);renderRestored();
            check(restored->audiblePatch().oscillator2==Waveform::wavetable && restored->audiblePatch().wavetableIds[osc]==1,
                "an old Classic project does not inherit a later session's authored table marker");
        }
        ++checked;
    }
    std::cout<<"PASS: held wavetable Position across "<<checked<<" source/rate/phase cases using the physical MPC input"
        <<" (first audible change within "<<longestResponse<<" output samples)\n";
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

void testCompactChoicePicker(AEffect& effect,Virion& plugin) {
    const auto write=[&](int index,float plain) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"shared picker gesture has a published handle");
        effect.setParameter(&effect,physical,plugin.param(index).toNormalised(plain));
    };
    const auto text=[&](int index) {
        char display[64]{};
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"shared picker label has a published handle");
        effect.dispatcher(&effect,effGetParamDisplay,physical,0,display,0);
        return std::string(display);
    };
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    plugin.setProgram(0);
    process();
    const auto choosePanel=[&](int index) {
        const int opener=kChoiceOpenForParameter[size_t(index)];
        const auto& binding=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(opener)])];
        write(opener,1);
        check(plugin.getBool(kSharedChoiceOpen) && text(kSharedChoiceTitle)==plugin.param(index).name,
              "choosing a field opens the shared picker with the correct title");
        check(!text(kSharedChoiceRows.front()).empty(),"the opened menu has readable items");
        return binding;
    };
    const auto& ti=kTIMatrixSlots.front();
    const auto& tiRaw=kTIRawMatrixSlots.front();
    check(plugin.getBool(kTIRawMatrixEnabledIndex) && !plugin.getBool(kMatrixNativeView),
          "factory presets open the TI matrix view");
    auto source=choosePanel(ti.source.input);
    write(kSharedChoiceCursor,12);
    check(plugin.getInt(kSharedChoicePage)==2 &&
          text(kSharedChoiceRows[2])=="> "+plugin.param(source.cursor).choices[12],
          "wheel browsing populates and highlights the second source page");
    const auto openState=plugin.internalSaveState();
    write(kSharedChoiceCommand,13);
    check(plugin.internalLoadState(openState.data(),openState.size()) &&
          plugin.getBool(kSharedChoiceOpen) && plugin.getInt(kSharedChoiceCursor)==12 &&
          text(kSharedChoiceRows[2])=="> "+plugin.param(source.cursor).choices[12],
          "project restoration rebuilds the shared picker from its saved field and cursor");
    write(kSharedChoiceConfirm,1);process();
    check(!plugin.getBool(kSharedChoiceOpen) && plugin.getInt(tiRaw.source)==int(kTIMatrixSourceCodes[12]),
          "wheel confirmation applies the TI source to the canonical patch");
    auto destination=choosePanel(ti.destinations[0].input);
    write(kSharedChoiceCursor,float(destination.count-1));
    const int valid=(destination.count-1)%kChoicePanelPageSize+1;
    check(plugin.getInt(kSharedChoiceCount)==valid &&
          text(kSharedChoiceRows[size_t(valid-1)])=="> "+plugin.param(destination.cursor).choices.back(),
          "last destination page exposes its valid choices");
    write(kSharedChoiceCommand,float(valid));process();
    check(!plugin.getBool(kSharedChoiceOpen) &&
          plugin.getInt(tiRaw.destinations[0])==int(kTIMatrixDestinationCodes.back()),
          "touch applies the selected canonical destination");

    const int link=kMatrixQLinks[13];
    effect.setParameter(&effect,plugin.hostParameter(link),plugin.param(ti.amounts[0]).toNormalised(23));
    process();
    check(plugin.getInt(tiRaw.amounts[0])==23,"Q-Link edits the visible TI depth");
    write(kMatrixNativeView,1);
    const int nativeAmount=indexOf(plugin,"matrix0.target0.amount");
    effect.setParameter(&effect,plugin.hostParameter(link),plugin.param(nativeAmount).toNormalised(-.75f));
    process();
    check(std::abs(plugin.audiblePatch().modulationMatrix[0].targets[0].amount+.75)<1e-4 &&
          plugin.getInt(tiRaw.amounts[0])==23,"the same Q-Link edits the native depth in its view");
    const int nativeDestination=indexOf(plugin,"matrix0.target0.destination");
    choosePanel(nativeDestination);
    write(kSharedChoiceCursor,6);write(kSharedChoiceConfirm,1);process();
    check(plugin.getInt(nativeDestination)==6 && !plugin.getBool(kSharedChoiceOpen),
          "the native matrix uses the same picker with its original destination range");

    const int filter=indexOf(plugin,"filter1Mode");
    auto filterChoice=choosePanel(filter);
    const int original=plugin.getInt(filter);
    write(kSharedChoiceCursor,float((original+1)%filterChoice.count));
    write(kSharedChoiceCommand,13);
    process();
    check(plugin.getInt(filter)==original && !plugin.getBool(kSharedChoiceOpen),
          "closing the filter picker cancels a browsed choice");
    const int oscillator=indexOf(plugin,"wavetable0.id");
    if(plugin.hostParameter(kChoiceOpenForParameter[size_t(oscillator)])>=0) {
        const auto tableChoice=choosePanel(oscillator);
        write(kSharedChoiceCursor,95);
        check(text(kSharedChoiceRows[5])=="> "+plugin.param(tableChoice.cursor).choices[95],
              "the oscillator picker fills its tenth page");
        write(kSharedChoiceCommand,6);process();
        check(plugin.getInt(oscillator)==95 && !plugin.getBool(kSharedChoiceOpen),
              "oscillator touch selection closes the picker");
    }
    std::cout<<"PASS: shared picker labels, wheel paging, touch, cancel, both matrix banks and matrix Q-Links\n";
}

void testArpVelocityKnobs(AEffect& effect,Virion& plugin) {
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
    const auto set=[&](int index,int value) {
        effect.setParameter(&effect,plugin.hostParameter(index),plugin.param(index).toNormalised(float(value)));
    };
    for(size_t step=0;step<kArpVelocityKnobParameters.size();++step) {
        const int knob=kArpVelocityKnobParameters[step],physical=plugin.hostParameter(knob);
        const int velocity=kArpStepParameters[3*step+1],enabled=kArpStepParameters[3*step+2];
        check(physical>=0 && !effect.dispatcher(&effect,effCanBeAutomated,physical,0,nullptr,0),
              "each step has a published editor knob outside automation");
        const auto readback=[&](int value,const char* expected) {
            char display[64]{};
            effect.dispatcher(&effect,effGetParamDisplay,physical,0,display,0);
            check(effect.getParameter(&effect,physical)==plugin.param(knob).toNormalised(float(value)) &&
                  std::strcmp(display,expected)==0,"ARP knob readback matches the detent and its display");
        };
        set(enabled,1);set(velocity,127);
        set(knob,-1);readback(-1,"OFF");
        check(plugin.getInt(velocity)==0 && !plugin.getBool(enabled),"OFF writes disabled and velocity zero");
        const auto off=plugin.internalSaveState();
        set(knob,0);readback(0,"0");
        check(plugin.getInt(velocity)==0 && plugin.getBool(enabled),"zero velocity is its own enabled detent");
        process();
        check(plugin.ready(),"ARP fixture supplies the resources required by its selected preset");
        const auto& playing=plugin.audiblePatch().arpeggiator.steps[step];
        check(playing.enabled && playing.velocity==0,"enabled zero velocity reaches the audio patch");
        const auto zero=plugin.internalSaveState();
        set(knob,127);readback(127,"127");
        set(enabled,0);readback(-1,"OFF");
        set(velocity,1);readback(-1,"OFF");
        check(plugin.getInt(velocity)==1 && !plugin.getBool(enabled),"velocity automation keeps Enable independent");
        set(knob,-1);
        check(plugin.getInt(velocity)==0 && !plugin.getBool(enabled),"selecting OFF on an already disabled step clears saved velocity");
        set(velocity,1);
        set(enabled,1);readback(1,"1");
        check(plugin.internalLoadState(off.data(),off.size()),"OFF project restores");
        readback(-1,"OFF");
        check(plugin.getInt(velocity)==0 && !plugin.getBool(enabled),"OFF restores its canonical pair");
        process();
        check(!plugin.audiblePatch().arpeggiator.steps[step].enabled,"disabled step reaches the audio patch");
        std::stringstream preset;
        virion::Patch restored;
        check(virion::saveSparsePreset(preset,plugin.audiblePatch()) && virion::loadPreset(preset,restored) &&
              !restored.arpeggiator.steps[step].enabled && restored.arpeggiator.steps[step].velocity==0,
              "a sparse .virion preset stores the disabled step with velocity zero");
        check(plugin.internalLoadState(zero.data(),zero.size()),"enabled zero project restores");
        readback(0,"0");
        check(plugin.getInt(knob)==0 && plugin.getInt(velocity)==0 && plugin.getBool(enabled),
              "the editor sentinel is absent from canonical project state");
    }
    std::cout<<"PASS: all 32 ARP knobs distinguish OFF from velocity 0 through the host, audio patch and project state\n";
}

void testArpVelocityKnobEcho() {
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect,"ARP echo fixture opens");
    auto& plugin=*static_cast<Virion*>(effect->object);
    effect->user=&host;plugin.host_=&CachedHost::callback;
    const int knob=kArpVelocityKnobParameters[0],velocity=kArpStepParameters[1],enabled=kArpStepParameters[2];
    const auto wait=[](auto ready) {
        for(int tick=0;tick<1500;++tick) {
            if(ready())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    plugin.set(velocity,95);plugin.set(enabled,1);
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    check(wait([&]{return host.values[size_t(knob)].load()==plugin.param(knob).toNormalised(95);}),
          "the hosted knob mirrors canonical velocity");
    host.echoSharedKnob.store(knob);
    effect->setParameter(effect,plugin.hostParameter(enabled),0.f);
    check(wait([&]{return host.sharedEchoes.load()==1 && host.values[size_t(knob)].load()==0.f;}) &&
          !plugin.getBool(enabled) && plugin.getInt(velocity)==95,
          "the MPC's synchronous OFF readback does not turn a touch toggle into a knob gesture");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
}

void testCompactPresetCategories() {
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"preset categories use the compact MPC skin bindings");
    auto& plugin=*static_cast<Virion*>(effect->object);
    VirionPresetLibrary library;library.load();
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{effect->processReplacing(effect,nullptr,outputs,32);};
    const auto write=[&](int index,float plain) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"preset category and row controls have published MPC handles");
        effect->setParameter(effect,physical,plugin.param(index).toNormalised(plain));
    };
    const auto checkRows=[&](int category,int page) {
        check(plugin.getInt(kBrowserCategoryIndex)==category && plugin.getInt(kBrowserPageIndex)==page,
              "preset picker retains the selected category and page");
        const auto& entries=library.categories[size_t(category)];
        for(size_t row=0;row<kBrowserRows.size();++row) {
            const size_t offset=size_t(page)*kBrowserRows.size()+row;
            check(plugin.getInt(kBrowserRows[row])==(offset<entries.size()?entries[offset]+1:0),
                  "each published preset row contains only the selected category");
        }
    };
    process();write(kBrowserNextIndex,1);process();checkRows(0,1);
    const auto oldPreset=plugin.internalSaveState();
    const int categoryOpen=kChoiceOpenForParameter[kBrowserCategoryIndex];
    const int lead=3;
    check(library.categories[lead].size()>kBrowserRows.size(),"factory Lead category spans multiple pages");
    write(categoryOpen,1);
    check(plugin.getBool(kSharedChoiceOpen),"Category opens the shared picker");
    write(kSharedChoiceCommand,float(lead+1));process();
    checkRows(lead,0);
    write(kUIBrowserOpenIndex,1);write(kBrowserNextIndex,0);process();checkRows(lead,1);
    const int selected=library.categories[lead][kBrowserRows.size()];
    write(kBrowserLoads.front(),1);write(kUIBrowserOpenIndex,0);process();
    check(plugin.currentProgram()==selected,"touching PRESET loads the displayed matching preset");
    checkRows(lead,1);
    const auto project=plugin.internalSaveState();
    effect->dispatcher(effect,effSetProgram,0,selected,nullptr,0);process();
    checkRows(lead,1);
    check(plugin.internalLoadState(oldPreset.data(),oldPreset.size(),false),"legacy preset chunk still loads");
    process();checkRows(lead,1);
    write(categoryOpen,1);write(kSharedChoiceCursor,0);write(kSharedChoiceConfirm,1);process();checkRows(0,0);
    check(plugin.internalLoadState(project.data(),project.size()),"project restores the preset browser view");
    process();checkRows(lead,1);
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: compact Category filters PRESET and survives host and saved-preset recall\n";
}

void testCompactHostParameters() {
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"packaged MPC effect advertises the compact parameter count");
    auto& plugin=*static_cast<Virion*>(effect->object);
    int holes=0,canonicalAliases=0,automation=0;
    for(int physical=0;physical<effect->numParams;++physical) {
        const int canonical=plugin.canonicalHostParameter(physical);
        const auto canAutomate=effect->dispatcher(effect,effCanBeAutomated,physical,0,nullptr,0);
        if(canonical<0) {
            ++holes;
            effect->setParameter(effect,physical,.43f);
            char name[64]={'?'};
            effect->dispatcher(effect,effGetParamName,physical,0,name,0);
            check(!canAutomate && !name[0] && effect->getParameter(effect,physical)==0,
                  "unbound slots are inert and have no label or automation");
            continue;
        }
        const int alias=canonical>=kNativeMpcParameterLimit?kNativeMpcParameterAliases[size_t(canonical-kNativeMpcParameterLimit)]:canonical;
        // A smaller skin may fit every existing MPC alias below the last
        // sound-automation slot and need no further compact relocation.
        // Still exercise nonidentity canonical bindings and their inverse.
        canonicalAliases+=canonical!=physical;
        if(canAutomate && plugin.param(canonical).id.rfind("browser.",0)!=0) {
            ++automation;
            check(alias==physical,"MPC sound automation retains its existing numeric index");
        }
        check(plugin.hostParameter(canonical)==physical && effect->getParameter(effect,physical)==plugin.hostParameterValue(canonical),
              "published parameters have a reversible, readable canonical binding");
    }
    check(holes && canonicalAliases && automation,"compact build exercises inert slots, canonical editor aliases and pinned sound automation");
    check(plugin.hostParameter(indexOf(plugin,"source0.algorithm.nativeRequired"))==-1 &&
          plugin.hostParameter(kBrowserCommandIndex)==-1,"hidden engine routing metadata and the unused shared browser command leave the host surface");
    for(const int index:kBrowserLoads)check(plugin.hostParameter(index)>=0,"every preset row retains its direct MPC load action");

    const int amount=indexOf(plugin,"mod31.amount");
    const int amountHost=plugin.hostParameter(amount);
    check(amountHost>=0,"the last modulation route is still editable");
    // This is the SDK's old ID-based state format without appended parameters.
    const auto state=parameterPrefixState(plugin,kBrowserCommandIndex);
    const float saved=plugin.getNormalised(amount);
    const float edit=plugin.param(amount).toNormalised(13);
    effect->setParameter(effect,amountHost,edit);
    check(effect->getParameter(effect,amountHost)==edit,"published automation still reaches the last modulation route");
    check(effect->dispatcher(effect,effSetChunk,1,VstIntPtr(state.size()),const_cast<uint8_t*>(state.data()),0)==1 &&
          effect->getParameter(effect,amountHost)==saved,"an old ID-based chunk restores through the compact interface");
    for(uint32_t slot=0;slot<VirionPresetLibrary::factoryCount;++slot) {
        const auto preset=factoryPresetReference(slot);
        check(effect->dispatcher(effect,effSetChunk,1,VstIntPtr(preset.size()),const_cast<uint8_t*>(preset.data()),0)==1 &&
              plugin.currentProgram()==int(slot),"each existing portable factory reference reaches its original program");
    }
    testArpVelocityKnobs(*effect,plugin);
    testCompactChoicePicker(*effect,plugin);
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto click=[&](int index) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"preset picker action has a published MPC handle");
        effect->setParameter(effect,physical,plugin.getBool(index)?0.f:1.f);
        mpc::detail::processReplacing(effect,nullptr,outputs,32);
    };
    const int initialPage=plugin.getInt(kBrowserPageIndex);
    click(kBrowserNextIndex);
    check(plugin.getInt(kBrowserPageIndex)==initialPage+1,"the installed Next action advances one page");
    const int target=plugin.getInt(kBrowserRows[0])-1;
    click(kBrowserLoads[0]);
    check(target>=0 && plugin.currentProgram()==target,"the installed preset row action loads the displayed preset");
    click(kBrowserPreviousIndex);
    check(plugin.getInt(kBrowserPageIndex)==initialPage,"the installed Previous action returns one page");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: compact VST bindings, preset row and paging actions, retained automation, old chunk and all 256 factory references\n";
}

#include "ti2_osc3_width_adapter_checks.hpp"

int main(int argc,char** argv) {
    if(argc==2 && std::string(argv[1])=="--compact-host-parameter-test"){testCompactHostParameters();testCompactPresetCategories();testArpVelocityKnobEcho();testMatrixMenuRestore();testEngineProjectSettings();return 0;}
    if(argc==2 && std::string(argv[1])=="--compact-preset-category-test"){testCompactPresetCategories();return 0;}
    if(argc==2 && std::string(argv[1])=="--mixed-preset-bank-test") {
        auto plugin=std::make_unique<Virion>();
        check(plugin->numPrograms()==386,"factory, user MIDI, sparse native and legacy native programs coexist");
        check(std::string(plugin->programName(384))=="Other / Compact" && std::string(plugin->programName(385))=="Other / Legacy",
              "native presets use the file names in the browser");
        plugin->setProgram(384);
        check(std::abs(plugin->get(0)-31)<1e-4,
              "sparse native program applies its saved gain");
        plugin->setProgram(385);
        check(std::abs(plugin->get(0)-47)<1e-4,"legacy native program still applies its saved gain");
        VirionPresetLibrary library;library.load();
        check(library.entries[256].name.rfind("USER User bank: ",0)==0,"native preset files leave earlier MIDI program slots in place");
        check(library.userCount==130 && library.rejectedFiles==1 && library.categories[1].size()==130,
              "invalid native file is rejected and valid native files appear in User Files");
        std::cout<<"PASS: mixed MPC preset library and stable program indices\n";
        return 0;
    }
    if(argc==2 && std::string(argv[1])=="--large-preset-bank-test") {
        auto plugin=std::make_unique<Virion>();
        const auto count=size_t(plugin->numPrograms());
        check(count==8192,"stress fixture exposes every program through the supported limit");
        check(plugin->presetValueStorage()<count*2048,"large preset bank stays under 2 KiB of value storage per program");
        check(plugin->presetLibraryStorageEstimate()<10*1024*1024,"large bank values and metadata stay below 10 MiB in this fixture");
        plugin->setProgram(int(count-1));
        check(plugin->currentProgram()==int(count-1) && plugin->getInt(kBrowserCurrentIndex)==int(count-1),
              "last imported program is selectable at the supported limit");
        std::cout<<"Preset value storage: "<<plugin->presetValueStorage()<<" bytes for "<<count<<" programs"
                 <<" ("<<plugin->presetLibraryStorageEstimate()<<" bytes including estimated metadata)\n";
        return 0;
    }
    if(argc==2 && std::string(argv[1])=="--held-note-live-edit-test"){testHeldNoteLiveEdits(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--held-wavetable-position-test"){testHeldWavetablePosition(true);return 0;}
    if(argc==2 && (std::string(argv[1])=="--runtime-graph-test" || std::string(argv[1])=="--native-graph-test")){testNativeGraphScalars();testGraphInputDirtyGating();testCachedHostRefresh();return 0;}
    if(argc==2 && std::string(argv[1])=="--choice-restore-test"){testChoiceRestoreDuringAudio();testMatrixMenuRestore();return 0;}
    if(argc==2 && std::string(argv[1])=="--matrix-menu-restore-test"){testMatrixMenuRestore();return 0;}
    if(argc==2 && std::string(argv[1])=="--choice-wheel-test"){testChoiceWheel();return 0;}
    if(argc==2 && std::string(argv[1])=="--page-proxy-test"){testLazyGraphPages();testPageQLinkProxies();return 0;}
    if(argc==2 && (std::string(argv[1])=="--native-tab-graphs-test" || std::string(argv[1])=="--native-graph-demand-test")){testNativeGraphDemand();return 0;}
    if(argc==2 && (std::string(argv[1])=="--native-filter-latest-frame-test" || std::string(argv[1])=="--native-filter-frame-test")){testNativeFilterLatestFrame();return 0;}
    if(argc==2 && std::string(argv[1])=="--shared-visual-cache-test"){testSharedVisualCurveCache();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-wavetable-surface-test"){testAutomaticNativeOscillatorPlots(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--native-wavetable-path-test"){testAutomaticNativeOscillatorPlots(true,true);return 0;}
    if(argc==2 && std::string(argv[1])=="--patch-complexity-test"){testPatchComplexityReadbacks();return 0;}
    if(argc==2 && std::string(argv[1])=="--page-proxy-echo-test"){testImportedQLinkMirrorEcho();return 0;}
    if(argc==2 && std::string(argv[1])=="--master-volume-test"){testMasterVolume();return 0;}
    if(argc==2 && std::string(argv[1])=="--engine-project-settings-test"){testEngineProjectSettings();return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-preset-test"){testFactoryArpRestore();testFactoryPresetApply();testPresetNotificationCoalescing();return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-preset-resources-test"){testFactoryPresetApply(false,true);return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-arp-test"){testFactoryArpRestore(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-xpl-test"){testFactoryPresetFiles();testFactoryPresetApply(true);testNativePresetHeaderRefresh();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-preset-header-test"){testNativePresetHeaderRefresh();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-parameter-alias-test"){testNativeParameterAliases();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-soft-knob-test"){testNativeSoftKnobs();return 0;}
    if(argc==2 && std::string(argv[1])=="--shared-knob-test"){testSharedKnobs();return 0;}
    if(argc==2 && std::string(argv[1])=="--amp-envelope-live-edit-test"){testHeldAmpEnvelopeEdits();return 0;}
    if(argc==2 && std::string(argv[1])=="--amp-envelope-live-edit-probe")return testHeldAmpEnvelopeEdits(true)?0:1;
    if(argc==2 && std::string(argv[1])=="--choice-echo-probe")return probeChoiceWheelEcho()?0:1;
    if(argc==2 && std::string(argv[1])=="--choice-ui-test"){testChoicePanelClose();testChoiceWheel();testChoiceRestoreDuringAudio();return 0;}
    if(argc==2 && std::string(argv[1])=="--idle-save-probe")return probeIdleSaveEdits()?0:1;
    if(argc==2 && std::string(argv[1])=="--canonical-ui-state-test"){testCanonicalUIExtras();return 0;}
    if(argc==2 && std::string(argv[1])=="--missing-native-wave"){testPartialNativeSelection();return 0;}
    auto plugin=std::make_unique<Virion>();
    check(plugin->numParams()==kParamCount && plugin->numPrograms()==256,"stable parameters and all 256 EDM programs");
    const auto init=[](Virion& p){for(const int i:kEditableParameters)p.set(i,p.param(i).def);for(const int i:kSourceTypeParameters)p.set(i,0);p.reset();};
    check(plugin->param(0).id=="gain","parameter 0 is the existing Patch gain");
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
    check(osc3_width_regression::run()==0,"imported OSC3 effective width, pending state, previews and shared knob");
    testHeldNoteLiveEdits();
    testHeldWavetablePosition();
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
    testMatrixMenuRestore();
    testIdleClassicDisplayProjection();
    testSourceLayoutAliases();
    testNativeGraphScalars();testGraphInputDirtyGating();
    testCachedHostRefresh();
    testMasterVolume();testEngineProjectSettings();testPatchComplexityReadbacks();testFactoryArpRestore();testFactoryPresetApply();testPresetNotificationCoalescing();testNativePresetHeaderRefresh();testNativeParameterAliases();testNativeSoftKnobs();testSharedKnobs();testHeldAmpEnvelopeEdits();
    testLazyGraphPages();testNativeGraphDemand();testNativeFilterLatestFrame();testSharedVisualCurveCache();testPageQLinkProxies();testImportedQLinkMirrorEcho();
    testAutomaticNativeOscillatorPlots();
    testPatchComplexityReadbacks();
    std::cout<<"PASS: cached-host graphic refresh and notifications, all "<<offset<<" bindings, "<<kEditableParameters.size()<<" editable parameters, full ranges, macros, sample offsets, host blocks and resource failure/recovery\n";
}
