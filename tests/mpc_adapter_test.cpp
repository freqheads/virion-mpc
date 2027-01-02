#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "../include/virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <initializer_list>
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
std::vector<uint8_t> parameterPrefixState(const Virion& plugin,int count,int omitted=-1) {
    std::vector<uint8_t> state{'M','P','C','P'};
    const auto u32=[&](uint32_t value){for(unsigned shift=0;shift<32;shift+=8)state.push_back(uint8_t(value>>shift));};
    const auto f32=[&](float value){uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));u32(bits);};
    u32(2);u32(uint32_t(count-(omitted>=0 && omitted<count)));
    for(int index=0;index<count;++index) {
        if(index==omitted)continue;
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

virion::Patch withInactiveEditorEffects(virion::Patch patch) {
    // Portable default selector zeros encode Off. The active editor retains
    // its first selectable type and bypasses it with the explicit switch.
    patch.effects.filterBankType=1;patch.effects.filterBankEnabled=false;
    patch.effects.atomizerMode=1;patch.effects.atomizerEnabled=false;
    return patch;
}

bool durableStateParameter(const Virion& plugin,int index) {
    const auto& id=plugin.param(index).id;
    return id.rfind("visual.",0)!=0 && id.rfind("ui.presetCategories.",0)!=0 &&
           id.rfind("ui.softDestinationPicker.",0)!=0 && id.rfind("browser.row.",0)!=0 &&
           id.rfind("ui.filterCommon.link",0)!=0 &&
           index!=kTIMatrixClearCommand && index!=kTIMatrixClearPending &&
           index!=kBrowserCountIndex && index!=kBrowserSearchTextIndex &&
           std::none_of(kLfoWaveBindings.begin(),kLfoWaveBindings.end(),
                       [index](const auto& binding){return binding.editor==index;}) &&
           std::none_of(kFilterEnvelopeAmountBindings.begin(),kFilterEnvelopeAmountBindings.end(),
                       [index](const auto& binding){return binding.knob==index;}) &&
           index!=kSoftKnobNameCommandIndex && index!=kSoftKnobNameDraftIndex && index!=kBrowserCursorIndex &&
           index!=kBrowserConfirmIndex && index!=kBrowserDragIndex &&
           index!=kBrowserCategoryCursorIndex && index!=kBrowserCategoryScrollIndex &&
           index!=kBrowserCategoryConfirmIndex && index!=kBrowserCategoryCursorRowIndex &&
           index!=kBrowserCategorySelectIndex &&
           std::find(kBrowserSelectRows.begin(),kBrowserSelectRows.end(),index)==kBrowserSelectRows.end();
}

void testTransientPlotState() {
    auto plugin=std::make_unique<Virion>(false,false);
    AEffect effect{};effect.object=plugin.get();
    const auto save=[&](int preset) {
        void* data=nullptr;
        const auto size=virionDispatcher(&effect,effGetChunk,preset,0,&data,0);
        check(size>16 && data,"project and preset chunk dispatch return state");
        return std::vector<uint8_t>(static_cast<uint8_t*>(data),static_cast<uint8_t*>(data)+size);
    };
    const auto ids=[](const std::vector<uint8_t>& chunk) {
        const auto word=[&](size_t offset) {uint32_t n=0;for(unsigned i=0;i<4;++i)n|=uint32_t(chunk.at(offset+i))<<(8*i);return n;};
        std::vector<std::string> names;size_t offset=12;
        const size_t bytes=word(4)>=2?8:4;
        for(uint32_t n=word(8);n>0;--n) {
            const size_t length=chunk.at(offset++);
            names.emplace_back(reinterpret_cast<const char*>(chunk.data()+offset),length);
            offset+=length+bytes;
            check(offset<=chunk.size(),"filtered state record boundaries remain valid");
        }
        check(offset+4<=chunk.size() && offset+4+word(offset)==chunk.size(),
              "filtered record count and optional canonical extension remain coherent");
        return names;
    };
    const auto contains=[](const auto& names,const std::string& id) {
        return std::find(names.begin(),names.end(),id)!=names.end();
    };
    plugin->set(kClassicWidthParameters[0],23);
    plugin->set(kWavetableIdParameters[0],17);
    plugin->set(kWavetablePositionParameters[0],37);
    plugin->set(kMasterVolumeIndex,73);
    // The legacy UI worker mirrors these sound edits asynchronously. Its
    // counter advances at loop entry, so cross two boundaries to finish the
    // initial mirroring before taking a display-only state baseline.
    const auto setupTick=plugin->visualWorkerTick();
    for(unsigned attempt=0;attempt<1000 && plugin->visualWorkerTick()<setupTick+2;++attempt)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(plugin->visualWorkerTick()>=setupTick+2,"legacy display state fixture finishes its initial UI mirroring");
    const auto project=save(0),preset=save(1);
    const auto projectIds=ids(project),presetIds=ids(preset);
    for(int index=0;index<kParamCount;++index) {
        const auto& id=plugin->param(index).id;
        check(contains(projectIds,id)==durableStateParameter(*plugin,index),
              "project snapshots retain durable fields and omit derived visuals and browser navigation");
        if(id.rfind("visual.",0)==0)
            check(!plugin->param(index).automatable && virionDispatcher(&effect,effCanBeAutomated,index,0,nullptr,0)==0,
                  "all visual outputs reject host automation eligibility");
    }
    for(const auto& page:kUIPageQLinkTargets)for(const int index:page)if(index>=0)
        check(plugin->param(index).id.rfind("visual.",0)!=0,"page Q-Links never target visual outputs");
    for(const auto& knob:kSharedKnobs)for(const auto& mode:knob.modes)if(mode.target>=0)
        check(plugin->param(mode.target).id.rfind("visual.",0)!=0,"dynamic Q-Link destinations never target visual outputs");
    for(const auto* names:{&projectIds,&presetIds}) {
        check(std::none_of(names->begin(),names->end(),[](const auto& id){return id.rfind("visual.",0)==0;}),
              "all generated waveform, wavetable, filter and LFO geometry is absent from saved chunks");
        for(const int index:{kClassicWidthParameters[0],kClassicShapeParameters[0],kWavetableIdParameters[0],kWavetablePositionParameters[0]})
            check(contains(*names,plugin->param(index).id),"musical shape, width, table and position controls remain serialized");
    }
    check(contains(projectIds,plugin->param(kMasterVolumeIndex).id) &&
          !contains(presetIds,plugin->param(kMasterVolumeIndex).id),
          "projects keep their master setting while portable presets still omit it");
    for(const int index:{kVisualBank0[0],kVisualBank1[0],kNativeCurveEndParameters[0],kNativeTableParameters[0][0],kNativeTablePathParameters[0][0]})
        plugin->setNormalised(index,.17f);
    check(save(0)==project && save(1)==preset,"display-only changes cannot change project or preset bytes");
    // Explicitly use the old all-parameter SDK encoder to model existing projects.
    const auto legacy=plugin->mpc::Plugin::internalSaveState();
    auto restored=std::make_unique<Virion>(false,false);
    const int wave=kVisualBank0[0],table=kNativeTableParameters[0][0];
    restored->setNormalised(wave,.83f);restored->setNormalised(table,.79f);
    check(restored->internalLoadState(legacy.data(),legacy.size()),"old full SDK chunks still load");
    check(restored->getNormalised(wave)==.83f && restored->getNormalised(table)==.79f,
          "old geometry never overwrites the destination's transient frame");
    for(const int index:{kClassicWidthParameters[0],kWavetableIdParameters[0],kWavetablePositionParameters[0],kMasterVolumeIndex})
        check(restored->getNormalised(index)==plugin->getNormalised(index),"old chunks retain canonical controls and project settings");
    const auto resaved=ids(restored->internalSaveState());
    check(std::none_of(resaved.begin(),resaved.end(),[](const auto& id){return id.rfind("visual.",0)==0;}),
          "loading and resaving an old project removes its display cache");
    // Version-one records have only a plain value, including obsolete points.
    std::vector<uint8_t> v1{'M','P','C','P'};
    const auto put=[&](uint32_t n){for(unsigned i=0;i<4;++i)v1.push_back(uint8_t(n>>(8*i)));};
    put(1);put(3);
    for(const int index:{wave,table,kWavetablePositionParameters[0]}) {
        const auto& id=plugin->param(index).id;v1.push_back(uint8_t(id.size()));v1.insert(v1.end(),id.begin(),id.end());
        const float value=index==kWavetablePositionParameters[0]?61.f:.05f;
        uint32_t bits;std::memcpy(&bits,&value,4);put(bits);
    }
    put(0);
    check(restored->internalLoadState(v1.data(),v1.size()) && restored->get(kWavetablePositionParameters[0])==61.f &&
          restored->getNormalised(wave)==.83f && restored->getNormalised(table)==.79f,
          "version-one state discards geometry while restoring its musical values");
    std::cout<<"PASS: transient plot state, legacy chunks and project/preset separation; project "
             <<project.size()<<" bytes, preset "<<preset.size()<<" bytes, legacy all-parameter chunk "<<legacy.size()<<" bytes\n";
}

void resetEditableParameterFixture(Virion& plugin) {
    for(const int index:kEditableParameters)plugin.set(index,plugin.param(index).def);
    // A portable test patch cannot inherit an imported recovery mode or its
    // saved ADSR bytes merely because those fields left the host editor.
    for(const int index:{kTI2AmplitudeIndex,kTI2FilterEnvelopeIndex})
        plugin.set(index,plugin.param(index).def);
    for(const auto& raw:{kRawAmpParameters,kRawFilterEnvParameters})
        for(const int index:raw)plugin.set(index,plugin.param(index).def);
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
    std::atomic<bool> checkMainBindingsOnHeader{false};
    std::atomic<bool> checkRenameDraftOnShow{false};
    std::atomic<unsigned> headerWithStaleMainBindings{0};
    std::atomic<unsigned> browserCloses{0},closeWithStaleMainBindings{0};
    bool cachedSoftKnobsMatch(AEffect* effect,Virion& plugin) const {
        using namespace virion_ti_soft;
        for(int slot=0;slot<count;++slot)
            for(const int index:{knob(slot),caption(slot),readout(slot),enabled(slot)}) {
                const int physical=plugin.hostParameter(index);
                if(physical<0 || values[size_t(index)].load()!=effect->getParameter(effect,physical))return false;
            }
        return true;
    }
    struct FilterEvent {
        int index;
        float value;
        uint64_t tick;
        int visible;
        bool complete;
        std::chrono::steady_clock::time_point at;
    };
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
            check(index>=0,"host notifications never target an unbound slot");
            host.notificationCallbacks.fetch_add(1);
            host.parameterCallbacks[size_t(index)].fetch_add(1);
            if(index==kSettingsViewIndex && host.checkRenameDraftOnShow.load() && plugin->param(index).toPlain(value)==1)
                check(host.values[kSoftKnobNameDraftIndex].load()==plugin->hostParameterValue(kSoftKnobNameDraftIndex),
                      "the rename text is delivered before the MPC shows its keyboard");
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
                    host.filterEvents.push_back({index,value,tick,visible,complete,std::chrono::steady_clock::now()});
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
            if(index==kUIBrowserOpenIndex && value==0 && host.checkMainBindingsOnHeader.load()) {
                if(!host.cachedSoftKnobsMatch(effect,*plugin))host.closeWithStaleMainBindings.fetch_add(1);
                host.browserCloses.fetch_add(1);
            }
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
            auto* plugin=static_cast<Virion*>(effect->object);
            if(std::this_thread::get_id()==host.audioThread)host.audioCallbacks.fetch_add(1);
            if(plugin->choiceRestoreInProgress())host.headerDuringRestore.fetch_add(1);
            if(host.checkMainBindingsOnHeader.load()) {
                const bool ready=!plugin->getBool(kUIBrowserOpenIndex) && host.values[kUIBrowserOpenIndex].load()==0 &&
                    host.cachedSoftKnobsMatch(effect,*plugin);
                if(!ready)host.headerWithStaleMainBindings.fetch_add(1);
            }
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
    VstIntPtr programResult=-1;std::thread programLoader([&]{programResult=effect->dispatcher(effect,effSetProgram,0,plugin->presetHostSlot(1),nullptr,0);});waitForGate(gate);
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
    const auto checkNotAutomatable=[&](int index) {
        const int physical=plugin.hostParameter(index);
        check(!plugin.param(index).automatable && (physical<0 ||
              !effect->dispatcher(effect,effCanBeAutomated,physical,0,nullptr,0)),
              "matrix controls remain outside the VST automation surface");
    };
    for(const int index:kModulationMatrixParameters) {
        checkNotAutomatable(index);
        check(plugin.hostParameter(index)<0,"native matrix fields are available only to legacy state");
    }
    for(const int index:virion_ti_matrix::rawParameters)checkNotAutomatable(index);
    for(const int index:kMatrixQLinks)checkNotAutomatable(index);
    for(const int index:{kMatrixModeIndex,kMatrixNativeView})
        check(plugin.hostParameter(index)<0,"matrix mode and view are absent from host bindings");
    for(int index=0;index<kParamCount;++index) {
        if(virion_ti_matrix::addresses[size_t(index)].field!=virion_ti_matrix::Field::none)checkNotAutomatable(index);
        if(isRetiredLegacyModulationParameter(index))check(plugin.hostParameter(index)==-1 && !plugin.param(index).automatable,
            "retired flat matrix controls have no published or automatable host binding");
    }
    plugin.internalResume();process();
    const auto& raw=kTIRawMatrixSlots.front();
    const int nativeAmount=indexOf(plugin,"matrix0.target0.amount");
    plugin.set(kMatrixModeIndex,float(virion::MatrixMode::native));
    plugin.set(kTIRawMatrixEnabledIndex,0); // The other TI synth modules keep their own provenance.
    // Raw input can precede its deferred UI mirror. Editing the other field
    // must preserve that input rather than replaying the stale mirror.
    plugin.set(raw.amounts.front(),17);
    write(kTIMatrixSlots.front().destinations.front().input,1);
    check(plugin.getInt(raw.destinations.front())==1 && plugin.getInt(raw.amounts.front())==17,
          "a destination edit preserves the current raw amount before UI readback");
    write(kTIMatrixSlots.front().destinations.front().input,0);
    plugin.set(raw.source,7);
    plugin.set(raw.destinations.front(),1);
    plugin.set(nativeAmount,-.75f);
    write(kTIMatrixSlots.front().amounts.front(),-24);
    check(plugin.getInt(raw.source)==7 && plugin.getInt(raw.destinations.front())==1 &&
          plugin.getInt(raw.amounts.front())==-24,
          "an amount edit preserves the current raw source and destination before UI readback");
    process();
    check(plugin.getInt(raw.amounts.front())==-24,"the TI amount is editable on a patch saved in Native mode");

    const auto& first=bindingFor(kTIMatrixSlots.front().source.input);
    const auto& last=bindingFor(kTIMatrixSlots.front().destinations[0].input);
    write(first.open,1);process();
    write(last.open,1);process();
    const int cursor=std::min(last.count-1,12);
    write(compact?kSharedChoiceCursor:last.cursor,float(cursor));
    if(compact)check(plugin.getInt(kSharedChoiceTitle)==kChoicePanelStableTitles[size_t(&last-kChoicePanelBindings.data())],
          "the shared picker writes its original state token");
    check(plugin.getBool(last.open) && plugin.getBool(first.open)==!compact,
          "TI menus use individual flags or one shared picker");
    const auto before=plugin.audiblePatch();
    void* bytes=nullptr;
    const auto length=effect->dispatcher(effect,effGetChunk,0,0,&bytes,0);
    check(length>0 && bytes,"matrix menus save through the VST chunk API");
    std::vector<uint8_t> saved(static_cast<uint8_t*>(bytes),static_cast<uint8_t*>(bytes)+length);
    write(first.open,0);write(last.open,0);
    check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(saved.size()),saved.data(),0)==1,
          "matrix menu state reloads through the VST chunk API");
    process();
    check(plugin.getBool(last.open) && plugin.getBool(first.open)==!compact,
          "restoration preserves independent menus or the shared picker owner");
    check(plugin.getInt(compact?kSharedChoiceCursor:last.cursor)==cursor,
          "the uncommitted TI highlight survives restoration");
    if(compact) {
        const int row=plugin.getInt(kSharedChoicePage)-1;
        check(row>=0 && row<7 && plugin.getInt(kSharedChoiceRows[size_t(row)])>0,
              "the restored destination is highlighted in the visible list");
    } else check(plugin.getInt(last.page)==cursor/kChoicePanelPageSize,"the restored matrix page matches its highlight");
    check(virion::samePatch(before,plugin.audiblePatch()),"restoring a browsed menu never applies its pending value");
    if(compact) {
        // The selected ordinal alone does not determine the scrolled viewport.
        // Keep the highlight on each visible row while recalling the same menu.
        check(last.count>40,"destination recall covers a scrollable menu");
        for(int row=1;row<=VirionMatrixChoiceSearch::visibleRows;++row) {
            write(kSharedChoiceCursor,40);
            write(kSoftDestinationPickerScroll,1.f-float(41-row)/float(last.count-VirionMatrixChoiceSearch::visibleRows));
            check(plugin.getInt(kSharedChoicePage)==row,"recall fixture positions the highlighted row explicitly");
            std::vector<std::pair<int,float>> viewport;
            for(const int index:{kSharedChoiceOpen,kSharedChoiceTitle,kSharedChoicePage,kSharedChoiceCount,
                                 kSharedChoiceCursor,kSoftDestinationPickerScroll,last.cursor})
                viewport.emplace_back(index,plugin.getNormalised(index));
            for(const int index:kSharedChoiceRows)viewport.emplace_back(index,plugin.getNormalised(index));
            const auto snapshot=plugin.internalSaveState();
            write(last.open,0);
            check(plugin.internalLoadState(snapshot.data(),snapshot.size()),"scrolled matrix menu reloads its project state");
            process();
            for(const auto& value:viewport)
                check(plugin.getNormalised(value.first)==value.second,
                      "matrix recall preserves the viewport, highlight, row identities and scrollbar exactly");
            check(virion::samePatch(before,plugin.audiblePatch()),"viewport recall keeps its pending selection inaudible");
        }
    }
    write(first.open,0);write(last.open,0);
    check(!plugin.getBool(kTIRawMatrixEnabledIndex) && plugin.getInt(raw.amounts.front())==-24 &&
          std::abs(plugin.get(nativeAmount)+.75f)<1e-4f,
          "chunk recall keeps raw TI routing and the original synth provenance");
    if(plugin.getInt(kResourceStatusIndex)==0) {
        const auto& patch=plugin.audiblePatch();
        if(!virion::usesTIMatrix(patch) || patch.tiModulation.slots.front().amounts.front()!=-24 ||
           patch.modulationMatrix.front().targets.front().amount!=0)
            std::cerr<<"matrix recall witness: mode="<<int(patch.matrixMode)
                     <<" enabled="<<patch.tiModulation.enabled
                     <<" source="<<int(patch.tiModulation.slots.front().source)
                     <<" destination="<<int(patch.tiModulation.slots.front().destinations.front())
                     <<" TI amount="<<int(patch.tiModulation.slots.front().amounts.front())
                     <<" native amount="<<patch.modulationMatrix.front().targets.front().amount
                     <<" rate="<<plugin.audibleSampleRate()
                     <<" UI source="<<plugin.getInt(raw.source)
                     <<" UI destination="<<plugin.getInt(raw.destinations.front())<<'\n';
        check(virion::usesTIMatrix(patch) && patch.tiModulation.slots.front().amounts.front()==-24 &&
              patch.modulationMatrix.front().targets.front().amount==0,
              "the render engine applies the TI slot exclusively even when an old chunk selected Native");
    }
    std::vector<uint8_t> legacyExtra{'V','U','I','D',1,0,0,0,5,0,0,0};
    for(const std::string_view id:std::array<std::string_view,5>{
            "mod31.destination","ui.choice.mod31.destination.open","matrix0.source",
            "ui.choice.matrix0.source.open",plugin.param(kFilterOffsetIndex).id}) {
        legacyExtra.push_back(uint8_t(id.size()));legacyExtra.push_back(0);
        legacyExtra.insert(legacyExtra.end(),id.begin(),id.end());
        legacyExtra.insert(legacyExtra.end(),{0,0,0,0x3f}); // 0.5f
    }
    plugin.setNormalised(kFilterOffsetIndex,0);
    plugin.loadExtraState(legacyExtra.data(),legacyExtra.size());
    check(plugin.getNormalised(kFilterOffsetIndex)==.5f && plugin.getInt(raw.amounts.front())==-24,
          "an old mixed pending-edit extension applies surviving values after skipping obsolete matrix records");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: TI-only matrix playback, hidden old controls, shared owner and staged cursor/page round trips\n";
}
void testMatrixRowClear() {
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);check(effect,"matrix row clear uses the real host facade");
    auto& plugin=*static_cast<Virion*>(effect->object);
    effect->user=&host;
    plugin.host_=&CachedHost::callback;
    plugin.prepare(48000,128);
    const int command=indexOf(plugin,"ui.tiMatrix.clearCommand");
    const int pending=indexOf(plugin,"ui.tiMatrix.clearPending");
    const int commandHost=plugin.hostParameter(command);
    const int pendingHost=plugin.hostParameter(pending);
    check(commandHost>=0 && pendingHost>=0 &&
          !effect->dispatcher(effect,effCanBeAutomated,commandHost,0,nullptr,0) &&
          !effect->dispatcher(effect,effCanBeAutomated,pendingHost,0,nullptr,0),
          "the host publishes both clear controls without offering them for automation");
    const auto send=[&](int value) {
        effect->setParameter(effect,commandHost,plugin.param(command).toNormalised(float(value)));
    };
    const auto pendingRow=[&] {
        return int(plugin.param(pending).toPlain(effect->getParameter(effect,pendingHost)));
    };
    const auto waitForDisplayedRow=[&](int row) {
        const float expected=plugin.param(pending).toNormalised(float(row));
        for(int attempt=0;attempt<1000;++attempt) {
            if(host.values[size_t(pending)].load()==expected)return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    using Row=std::array<int,7>;
    using Matrix=std::array<Row,kTIRawMatrixSlots.size()>;
    const auto matrix=[&] {
        Matrix result{};
        for(size_t row=0;row<result.size();++row) {
            const auto& raw=kTIRawMatrixSlots[row];
            result[row][0]=plugin.getInt(raw.source);
            for(size_t target=0;target<raw.destinations.size();++target) {
                result[row][1+target]=plugin.getInt(raw.destinations[target]);
                result[row][4+target]=plugin.getInt(raw.amounts[target]);
            }
        }
        return result;
    };
    const auto seed=[&] {
        for(size_t row=0;row<kTIRawMatrixSlots.size();++row) {
            const auto& raw=kTIRawMatrixSlots[row];
            plugin.set(raw.source,float(kTIMatrixSourceCodes[row+1]));
            for(size_t target=0;target<raw.destinations.size();++target) {
                plugin.set(raw.destinations[target],float(kTIMatrixDestinationCodes[1+3*row+target]));
                plugin.set(raw.amounts[target],float(row+target+1)*(target==1?-1.f:1.f));
            }
        }
    };
    seed();
    const auto populated=matrix();
    for(const auto& row:populated)
        check(std::all_of(row.begin(),row.end(),[](int value){return value!=0;}),
              "each clear fixture row has a source, three destinations, and three nonzero amounts");
    send(8);
    check(pendingRow()==0 && matrix()==populated,"confirmation without a selected row does nothing");
    send(3);
    check(pendingRow()==3 && matrix()==populated,"selecting a row stages the confirmation without editing it");
    check(waitForDisplayedRow(3),"the host receives the selected confirmation row");
    send(7);send(8);
    check(pendingRow()==0 && matrix()==populated,"cancel closes the confirmation and a late confirm does nothing");
    check(waitForDisplayedRow(0),"the host hides a cancelled confirmation");
    const float stale=plugin.param(pending).toNormalised(3.f);
    host.values[size_t(pending)].store(stale);
    effect->setParameter(effect,pendingHost,stale);
    check(pendingRow()==0,"a stale host write cannot re-arm the dialog");
    check(waitForDisplayedRow(0),"Virion repairs the host display after a rejected pending-row write");

    for(size_t row=0;row<populated.size();++row) {
        seed();
        send(int(row)+1);
        check(pendingRow()==int(row)+1 && matrix()==populated,"selecting any row leaves its contents intact");
        send(8);
        auto expected=populated;
        expected[row]={};
        check(pendingRow()==0 && matrix()==expected,"confirm resets only the selected row to Off and zero");
        check(effect->getParameter(effect,commandHost)==0.f,"the clear command returns to its neutral value");
    }

    seed();
    send(2);
    void* bytes=nullptr;
    const auto length=effect->dispatcher(effect,effGetChunk,0,0,&bytes,0);
    check(length>0 && bytes,"matrix data saves through the VST chunk API while the dialog is open");
    std::vector<uint8_t> saved(static_cast<uint8_t*>(bytes),static_cast<uint8_t*>(bytes)+length);
    check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(saved.size()),saved.data(),0)==1,
          "matrix data reloads through the VST chunk API");
    send(8);
    check(pendingRow()==0 && matrix()==populated,"chunk recall restores the matrix without arming a stale confirmation");

    send(5);
    const int program=(plugin.currentProgram()+1)%256;
    effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(program),nullptr,0);
    check(plugin.currentProgram()==program && pendingRow()==0,"recalling a different factory preset closes the confirmation");
    const auto recalled=matrix();
    send(8);
    check(matrix()==recalled,"a late confirm after selecting a factory preset leaves its matrix intact");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: TI matrix row clear, cancellation, and stale-confirm guards\n";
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
        // The former oversampling menu keeps reserved handles. Quality is
        // now a seven-bit knob covered by testNativeDistortionCoordinates.
        if(choice.target==kDistortionParameters[5]) {
            check(choice.count==0 && choice.valueCount==0,"the retired Quality menu reserves no selectable rows");
            continue;
        }
        check(choice.count>1 && choice.valueCount>1,"every live wheel menu has selectable rows");
        check(plugin->internalLoadState(baseline.data(),baseline.size()) && reference->internalLoadState(baseline.data(),baseline.size()),"wheel oracle baseline loads");
        plugin->reset();reference->reset();plugin->process(ctx);reference->process(ctx);
        const int savedValue=int(std::lround(plugin->getNormalised(choice.target)*(choice.valueCount-1)));
        int current=std::clamp(savedValue,0,choice.count-1);
        if(choice.menuValues) {
            const auto end=choice.menuValues+choice.count;
            const auto found=std::find(choice.menuValues,end,savedValue);
            const int fallback=choice.missingCursor<0?choice.count-1:choice.missingCursor;
            current=found==end?fallback:int(found-choice.menuValues);
        }
        const int selected=(current+std::max(1,choice.count/2))%choice.count;
        const int selectedValue=choice.menuValues?choice.menuValues[selected]:selected;
        const float normal=float(selectedValue)/float(choice.valueCount-1);
        plugin->set(choice.open,1);
        if(choice.menuValues)
            check(plugin->getInt(choice.cursor)==current,"the wheel starts at the saved destination's menu row");
        plugin->set(choice.cursor,float(selected));confirm(choice);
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
    constexpr int nativeFieldsInVersion043=1055;
    constexpr int explicitEnvelopeSlopeFields=3;
    check(kNativeFieldCount==nativeFieldsInVersion043+int(virion::ti2CharacterFieldCount)+
          explicitEnvelopeSlopeFields+int(virion::eqBandEnableFieldCount),
          "native fields include Analog Boost, the three new sustain slopes and the EQ band switches");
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
    constexpr int expected[3][8]={{0,0,0,1,0,1,0,1},{1,1,1,1,1,1,1,1},{0,1,0,1,1,1,1,1}};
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
    uint32_t durableCount=0;
    for(int index=0;index<kParamCount;++index)if(durableStateParameter(*plugin,index))++durableCount;
    check(count==durableCount,"full snapshots omit derived plot data and live browser navigation");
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
        const auto values=valuesForPatch(withInactiveEditorEffects(patch));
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
    loadPatchFixture(*reference,valuesForPatch(clean));
    const auto old=parameterPrefixState(*reference,4370);
    setup(*reference,clean);
    check(loaded->internalLoadState(old.data(),old.size()),"old extra-empty 4370-parameter state loads after a canonical extension");
    loaded->internalProcess(nullptr,outputs,128);check(equal(*loaded,*reference),"old state loads cannot inherit an earlier canonical extension");
    std::vector<uint8_t> none;loaded->saveExtraState(none);check(none.empty(),"post-reset old imports and no-op saves remain extra-empty");
    loaded->setNormalised(kOscillatorModeParameters[0],.999f);loaded->saveExtraState(none);
    check(none.empty() && loaded->getNormalised(kOscillatorModeParameters[0])==.999f,"no-op saves preserve noncanonical normalized choice bits");
}
bool probeIdleSaveEdits() {
    std::array<float,128> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto setup=[&](const virion::Patch& patch) {
        auto plugin=std::make_unique<Virion>();const auto values=valuesForPatch(withInactiveEditorEffects(patch));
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
        auto engine=std::make_unique<virion::Engine>();
        check(engine->setTI2FilterTables(virion::ti2::FilterTables{}),"legacy filter tables support preview model selection");
        const auto key=[&](const virion::Patch& patch,unsigned which){return engine->staticFilterDisplay(patch,which,48000.).key();};
        virion::Patch generic;generic.ti2OscillatorMix=true;generic.tiModulation.enabled=true;
        generic.ti2ClassicFilters=false;generic.ti2ParallelMix=false;
        generic.filterRouting=virion::FilterRouting::parallel;generic.filterSaturation=5;
        generic.filter1Mode=generic.filter2Mode=virion::FilterMode::lowpass12;
        auto marked=generic;marked.ti2ParallelMix=true;
        check(key(generic,1)!=key(marked,1),"F2 preview key tracks persisted independent backend");
        check(key(generic,0)==key(marked,0),"F1 preview key ignores independent F2 marker");
        auto storedOff=marked;storedOff.filterSaturation=0;
        check(key(marked,1)==key(storedOff,1),"stored saturation edit preserves F2 preview model key");
        generic.tiModulation.enabled=marked.tiModulation.enabled=false;
        check(key(generic,1)==key(marked,1),"native preview key retains generic policy");
        generic.tiModulation.enabled=marked.tiModulation.enabled=true;
        generic.filterRouting=marked.filterRouting=virion::FilterRouting::serial;
        check(key(generic,1)==key(marked,1),"serial preview key retains generic policy");
    }

    check(graphCount==7 && pointCount==1063 && parameters().size()==1063,"seven scalar graphs retain every point and their final endpoints");
    check(kParamCount>kUINavigationOpenIndex && kUIPageIndex==4725 && kNativeCurveEndParameters==std::array<int,7>{{4717,4718,4719,4720,4721,4722,4723}} &&
          kNativeCurveTimeIndex==4724,"eight native curve parameters append after every old parameter ID");
    constexpr int starts[]={0,97,194,291,580,869,966};
    constexpr int counts[3][8]={{4,4,3,5,4,6,4,6},{5,5,4,6,5,7,5,7},{4,5,4,6,5,7,5,7}};
    for(int osc=0;osc<3;++osc)for(int type=0;type<8;++type) {
        check(sourceControlCount(osc,type)==counts[osc][type],"native scalar geometry matches all 24 source layouts");
        const auto g=geometry({Kind::source,osc,0},type);
        const int columns=std::max(osc==1?2:1,(counts[osc][type]+3)/4);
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
    resetEditableParameterFixture(*plugin);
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
    check(pump([&]{return std::abs(plugin->get(effective)-2000)<.01 && host.values[size_t(effective)].load()==plugin->getNormalised(effective);}),"effective filter readout preserves cutoff despite a retained legacy brightness value");
    plugin->set(kUIPageIndex,10);check(idlePump([&]{return plugin->visualsReady();}),"LFO page refreshes on entry");
    before=graph(lfo);plugin->set(indexOf(*plugin,"lfo0.waveform"),1);
    check(changed(lfo,before),"LFO shape edits reach cached scalar geometry");
    before=graph(lfo);
    check(cycles(before)==virion_native_graph::lfoScopePeriods,"the LFO preview shows three periods");
    const auto timingCallbacks=host.graphCallbacks.load();
    const auto checkTimingEdit=[&](auto applied,const char* message) {
        const auto tick=plugin->visualWorkerTick();
        check(pump([&]{return plugin->visualsReady() && plugin->visualWorkerTick()>=tick+4 && applied();}) &&
              graph(lfo)==before && host.graphCallbacks.load()==timingCallbacks,message);
    };
    for(const float rate:{.01f,40.f}) {
        plugin->set(indexOf(*plugin,"lfo0.rateHz"),rate);
        checkTimingEdit([&]{return std::abs(plugin->audiblePatch().lfos[0].rateHz-rate)<1e-4;},
                        "free rate reaches playback without changing LFO geometry");
    }
    plugin->set(indexOf(*plugin,"lfo0.tempoSync"),1);plugin->set(indexOf(*plugin,"lfo0.beatsPerCycle"),2);
    ctx.transport.tempoValid=true;ctx.transport.bpm=120;
    checkTimingEdit([&]{
        const auto& settings=plugin->audiblePatch().lfos[0];
        return settings.tempoSync && std::abs(settings.beatsPerCycle-2.)<1e-5;
    },"sync and division reach playback without changing LFO geometry");
    ctx.transport.bpm=60;
    checkTimingEdit([]{return true;},"transport tempo leaves synced LFO geometry and host notifications alone");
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
    effect.dispatcher(&effect,effSetProgram,0,plugin->presetHostSlot(17),nullptr,0);process();quiet();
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
    const auto motionEventsBegin=host.recordedFilterEvents(true).size();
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
    const auto motionEvents=host.recordedFilterEvents(true);
    for(size_t position=motionEventsBegin+1;position<motionEvents.size();++position)
        if(motionEvents[position-1].index==kNativeFilterFrameIndex)
            check(motionEvents[position].at-motionEvents[position-1].at>=std::chrono::milliseconds(80),
                  "moving filters leave time for control updates after each completed preview");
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
    const double previousAnalysisRate=plugin->audibleSampleRate();
    plugin->internalSetSampleRate(44100);plugin->internalResume();process();request(4);
    const uint64_t extra=previousAnalysisRate==plugin->audibleSampleRate()?0:1;
    check(wait([&]{return plugin->visualsReady() && plugin->visualFilterConfigurations(0)==2+extra && plugin->visualFilterConfigurations(1)==1+extra;}),
          "a changed analysis rate invalidates both models while fixed48k SRC retains its valid geometry");
    check(host.maxTickNotifications.load()<=16 && host.audioCallbacks.load()==0,
          "shared cached geometry keeps bounded worker notifications off the audio thread");
    std::cout<<"PASS: shared Main/detail curve cache, preview-bin reuse, independent invalidation, unchanged page geometry and rate/reset behavior\n";
}

void testStoredPlots() {
    using namespace virion;
    using namespace virion_native_graph;
    const auto plugin=std::make_unique<Virion>(false);
    const auto& samples=plugin->previewStoredWavePlots();
    const auto* oscillators=plugin->previewOscillatorTables();
    check(samples.hasClassic(oscillators),"the wrapper built and loaded the Classic plot samples");
    if(oscillators && oscillators->hasClassic) {
        Patch sawPatch;
        sawPatch.oscillator1=Waveform::classic;
        sawPatch.oscillator2=Waveform::saw;
        sawPatch.ti2ClassicSourceGain=true;
        sawPatch.ti2ClassicPulseWidth=true;
        sawPatch.classicShapes[0]=1.;
        sawPatch.pulseWidth=0.; // The Classic editor's Pulse Width 100%.
        const WavetableLibrary waves;
        const ClassicWaveLibrary classics;
        const auto sample=[&](unsigned osc,unsigned point,bool recovered=true) {
            const double phase=double(point)/StoredWavePlots::phases;
            const double analytic=virion_visual::wave(sawPatch,int(osc),phase,waves,classics,
                                                     recovered?oscillators:nullptr);
            check(analytic==storedClassicWave(samples,sawPatch,osc,point,recovered),
                  "Stored and analytic Classic saw plots agree");
            return analytic;
        };
        constexpr unsigned first=StoredWavePlots::phases/4,last=3*first;
        check(sample(0,first)>sample(0,last),"TI2 Shape 100% and Width 100% leave a falling saw component");
        check(sample(1,first)>sample(1,last),"Loaded TI2 saw uses the same falling polarity at Shape 50%");
        sawPatch.classicShapes[0]=64./127;
        for(unsigned point=0;point<StoredWavePlots::phases;++point)
            check(sample(0,point)==sample(1,point),"Loaded and edited TI2 saw endpoints match over a cycle");

        check(sample(1,first,false)<sample(1,last,false),"The portable saw keeps its rising preview without recovered tables");
        const auto sawCacheKey=scopeInputs(sawPatch,1);
        sawPatch.ti2HyperSaw[1]=true;
        check(sample(1,first)<sample(1,last),"The Classic polarity rule excludes HyperSaw");
        sawPatch.ti2HyperSaw[1]=false;
        sawPatch.ti2ClassicSourceGain=false;
        check(sample(1,first)<sample(1,last),"The portable saw keeps its rising preview without TI2 source gain");
        check(sawCacheKey!=scopeInputs(sawPatch,1),"Loading a saw with a different polarity invalidates the scope cache");
    }

    double waveError=0,pwmError=0;
    unsigned tables=0;
    for(unsigned id=0;id<StoredWavePlots::tableCount;++id) {
        const auto source=plugin->previewTableReference(id);
        if(!source.frames())continue;
        ++tables;
        check(samples.hasTable(source),"the stored wave rows cover the loaded table source");
        Patch patch;
        for(double position:{0.,.13,.38,.52,.991,1.}) {
            const auto trace=samples.table(source,patch,0,position,true);
            for(unsigned i=0;i<=StoredWavePlots::phases;++i) {
                const double phase=double(i)/StoredWavePlots::phases;
                waveError=std::max(waveError,std::abs(trace.sample(phase)-source.sample(patch,0,phase,position,true)));
            }
        }
        if(source.frames()==1) {
            patch.ti2WavePWM[0]=true;
            for(unsigned width:{0,1,31,63,64,65,96,127}) {
                patch.ti2WavePWMWidth[0]=uint8_t(width);
                const auto trace=samples.table(source,patch,0,.5,false);
                for(unsigned i=0;i<=StoredWavePlots::phases;++i) {
                    const double phase=double(i)/StoredWavePlots::phases;
                    pwmError=std::max(pwmError,std::abs(trace.sample(phase)-source.sample(patch,0,phase,.5,false)));
                }
            }
        }
    }
    check(tables>0 && waveError<.00013,"all projected reference tables stay within one stored sample step");
    check(pwmError<.012,"single-frame PWM lookup preserves the original active trace to within one display pixel");

    if(oscillators && oscillators->hasSubMix && oscillators->hasPitchWarp) {
        check(samples.hasHyperSaw(),"the offline HyperSaw grid is loaded");
        std::array<float,virion_visual::wavePoints+1> live{},baked{};
        for(unsigned d:{0,32,64,96,127})for(unsigned s:{0,48,104,127})for(unsigned sync:{0,64,127}) {
            hyperSawScope(live.data(),*oscillators,d,s,sync);
            samples.hyperScope(baked.data(),d,s,sync);
            check(live==baked,"HyperSaw grid nodes reproduce the original quantized trace");
        }
    }

    std::ifstream filterFile(mpc::contentPath("ti2-filter.tables"));
    ti2::FilterTables filters;
    check(filterFile && ti2::loadFilterTables(filterFile,filters),"stored filter contrast requires the packaged filter tables");
    constexpr std::array modes{FilterMode::lowpass12,FilterMode::lowpass24,FilterMode::highpass12,
        FilterMode::highpass24,FilterMode::bandpass,FilterMode::notch,FilterMode::bypass,
        FilterMode::analog1,FilterMode::analog2,FilterMode::analog3,FilterMode::analog4};
    using namespace virion_visual;
    filter_plot::Axis axis;
    double filterError=0;
    unsigned responses=0;
    for(double rate:{44100.,48000.,96000.}) {
        axis.updateRate(rate);
        for(auto mode:modes)for(double cutoff:{20.,42.,600.,4700.,21000.})for(double q:{.5,1.5,5.,10.})
            for(unsigned drive:{0,64,127})for(bool cascade:{false,true}) {
                if(analogFilterMode(mode) && !filters.hasAnalog)continue;
                Filter filter;
                configureTI2FilterModel(filter,filters,cutoff,q,mode,cascade,rate,drive);
                const ConfiguredFilterResponse original(filter,mode,rate);
                const filter_plot::Response stored(filter,mode,cutoff,q,rate,cascade,true);
                const filter_plot::Response fallback(filter,mode,cutoff,q,rate,cascade,false);
                for(int point=0;point<=filterPoints;++point) {
                    const double hz=filterResponseFrequency(point,filterPoints,rate);
                    const auto& basis=axis.atBin(point);
                    const double exact=filterResponseLevel(original(hz)), actual=filterResponseLevel(stored(basis));
                    const double generic=filterResponseLevel(response(mode,cutoff,q,hz,rate,cascade));
                    filterError=std::max({filterError,std::abs(actual-exact),
                        std::abs(filterResponseLevel(fallback(basis))-generic)});
                    responses+=2;
                }
            }
    }
    std::cout<<"Stored plots: "<<tables<<" tables, max reference error "<<waveError
        <<", max PWM error "<<pwmError<<", "<<responses<<" filter points (analog "<<filters.hasAnalog
        <<"), max level error "<<filterError<<'\n';
    check(filterError<1e-5,"stored filter basis retains the original clean, analog and generic curve shapes");
}

void testAutomaticNativeOscillatorPlots(bool requireTables=false,bool densePaths=false) {
    using namespace virion;
    for(int position=0;position<=100;++position) {
        const double depth=position/100.;
        const double low=virion_native_graph::tableProjection(-1.,depth);
        const double high=virion_native_graph::tableProjection(1.,depth);
        const double center=virion_native_graph::tableProjection(0.,depth);
        check(low>=.029 && high<=.971 && high-low>=.399,
              "the taller waveform leaves room for the stroke at every depth");
        check(std::abs((high+low)*.5-center)<1.e-12 &&
              std::abs(center-(.73-.46*depth))<1.e-12,
              "each waveform stays centered on its phase guides");
    }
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
    constexpr int period=virion_visual::wavePoints/virion_native_graph::lfoScopePeriods;
    check(std::abs(sine[0]-.5f)<.01f && sine[period/4]>.93f && sine[3*period/4]<.07f &&
          square[0]>.93f && square[period/4]>.93f && square[3*period/4]<.07f &&
          std::equal(sine.begin()+period,sine.end(),sine.begin()) &&
          std::equal(square.begin()+period,square.end(),square.begin()),
          "the two LFO plots independently repeat their selected shapes for three periods");
    const auto& waveBinding=kLfoWaveBindings[0];
    const int shape=waveBinding.editor;
    const auto setLfoShape=[&](LfoWave wave) {
        effect.setParameter(&effect,plugin->hostParameter(shape),plugin->param(shape).toNormalised(float(wave)));
    };
    setLfoShape(LfoWave::triangle);
    check(wait([&]{return plugin->visualsReady() && graphPoints(5)[0]<.07f;}) && graphPoints(6)==square,
          "an LFO waveform edit refreshes only its own automatic plot");
    const int lfoRate=indexOf(*plugin,"lfo0.rateHz");
    const auto triangle=graphPoints(5);
    const auto rateTick=plugin->visualWorkerTick();
    effect.setParameter(&effect,plugin->hostParameter(lfoRate),plugin->param(lfoRate).toNormalised(2.f));
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && plugin->visualWorkerTick()>=rateTick+4;}) &&
          graphPoints(5)==triangle && graphPoints(6)==square,
          "a native LFO rate change keeps both previews fixed at three periods");
    setLfoShape(LfoWave::sampleGlide);
    check(wait([&] {
        const auto glide=graphPoints(5);
        return plugin->visualsReady() && std::abs(glide[period]-.5f)<.01f &&
               glide[period+8]>glide[period+16] && glide[period+16]>glide[period+24];
    }) && graphPoints(6)==square,"Sample & Glide renders a ramp on just the selected LFO");
    auto tables=std::make_unique<ti2::OscillatorTables>();
    std::ifstream tableInput(mpc::contentPath("ti2-oscillators.tables"));
    const bool hasSpectral=plugin->nativeOscillatorsReady() && tableInput &&
        ti2::loadOscillatorTables(tableInput,*tables) && tables->hasClassic;
    std::array<float,virion_visual::wavePoints+1> expectedLfo{};
    Lfo oscillator;
    virion_native_graph::curve(expectedLfo.data(),virion_visual::wavePoints,[&](int,int count) {
        constexpr auto cycles=virion_native_graph::lfoScopePeriods;
        if(!hasSpectral)return oscillator.process(LfoWave::sine,cycles,count);
        const auto phase=ti2::oscillatorPhaseWord(oscillator.phase());
        oscillator.advance(cycles,count);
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
    const auto filterDetail=[&] {
        std::array<float,virion_native_graph::nativeFilterPoints.size()> detail{};
        for(size_t point=0;point<detail.size();++point)
            detail[point]=cached(virion_native_graph::parameter(3,virion_native_graph::nativeFilterPoints[point]));
        return detail;
    };
    const auto edit=[&](int index,float plain) {
        const int physical=plugin->hostParameter(index);
        check(physical>=0,"the automatic filter and browser controls are mapped in the active profile");
        effect.setParameter(&effect,physical,plugin->param(index).toNormalised(plain));
    };
    const int resonance=indexOf(*plugin,"resonanceQ");
    float cutoff=2800.f,q=3.5f;
    for(const int overlay:{kUIBrowserOpenIndex,kBrowserCategoriesOpenIndex}) {
        // The native FILTER tab switch does not write a plugin parameter.
        // Its controls must work even when MAIN left an overlay open.
        const auto openingTick=plugin->visualWorkerTick();
        edit(overlay,1.f);
        check(wait([&]{return plugin->getBool(overlay) && plugin->visualsReady() &&
                              plugin->visualWorkerTick()>=openingTick+2;}),"the MAIN overlay is open before switching to FILTER");
        const auto scopes=wavePoints(callbacks);
        const auto table=tableCallbacks();
        for(const auto& [index,value]:std::array{std::pair{kFilterBaseCutoffParameters[0],cutoff},std::pair{resonance,q}}) {
            const auto prior=filterDetail();
            edit(index,value);
            check(wait([&]{return plugin->visualsReady() && cached(kNativeFilterFrameIndex)==0.f && filterDetail()!=prior;}),
                  "a cutoff or resonance edit refreshes Detail even while a MAIN browser flag remains open");
            check(plugin->getBool(overlay) && wavePoints(callbacks)==scopes && tableCallbacks()==table,
                  "live filters leave the browser open and do not refresh hidden oscillator plots");
        }
        edit(overlay,0.f);
        check(wait([&]{return !plugin->getBool(overlay) && plugin->visualsReady();}),"the browser closes normally after editing filters");
        cutoff=540.f;q=6.f;
    }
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
        std::string scopeText;
        const bool scopePaths=densePaths && plugin->formatValue(ids[0],plugin->get(ids[0]),scopeText);
        for(size_t point=0;point<ids.size();++point) {
            const int index=ids[point],physical=plugin->hostParameter(index);
            const bool used=point==virion_native_graph::tableFocusDepth ||
                (point>=activeOffset && (point-activeOffset)%2==0);
            if(isHostHiddenParameter(index))
                check(point>virion_native_graph::tableFocusDepth && point<activeOffset &&
                      physical<0 && callbacks(index)==0,
                      "the EQ aliases reclaim only silent, unused wavetable storage");
            else if(compactDense && scopePaths && point<size_t(virion_scope_paths::intervals))
                check(physical>=0 && physical<kNativeMpcParameterLimit && callbacks(index)==0,
                      "the opt-in OSC Path carriers stay bound and quiet while their wavetable surface is visible");
            else if(compactDense && !used)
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
        effect.setParameter(&effect,plugin->hostParameter(kWavetableIdParameters[0]),plugin->param(kWavetableIdParameters[0]).toNormalised(1.f));
        effect.setParameter(&effect,plugin->hostParameter(kWavetablePositionParameters[0]),.35f);
        check(wait([&]{return plugin->visualsReady() && cached(kNativeTableSingleParameters[0])==0.f;}),
              "project reload probe starts with a multi-frame table");
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
        const auto tableState=plugin->internalSaveState();const auto savedSurface=surface();
        effect.setParameter(&effect,plugin->hostParameter(kWavetablePositionParameters[0]),.75f);
        check(wait([&]{return plugin->visualsReady() && surface()!=savedSurface;}),"position changes the transient reload probe");
        check(effect.dispatcher(&effect,effSetChunk,0,VstIntPtr(tableState.size()),const_cast<uint8_t*>(tableState.data()),0)==1,
              "project containing only table controls reloads");
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
        check(wait([&]{return plugin->visualsReady() && surface()==savedSurface;}),
              "table geometry is rebuilt from restored controls without saved points");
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
    // OSC, FILTER and MAIN controls. This models parameter reads and harmless readbacks,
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
    const std::array<int,10> filterReadbacks{{kFilterBaseCutoffParameters[0],kFilterBaseCutoffParameters[1],
        indexOf(*plugin,"resonanceQ"),indexOf(*plugin,"resonance2Q"),kFilterResponseParameters[0],
        kFilterResponseParameters[1],virion_native_graph::parameter(3,0),virion_native_graph::parameter(3,288),
        virion_native_graph::parameter(4,0),virion_native_graph::parameter(4,288)}};
    const std::array pageReadbacks{mainReadbacks,oscillatorReadbacks,filterReadbacks};
    const std::array<int,2> ordinaryEchoes{{indexOf(*plugin,"unison"),indexOf(*plugin,"cutoffHz")}};
    const auto revisitComputations=plugin->visualComputeCount();
    const auto revisitGraphCallbacks=host.graphCallbacks.load();
    const auto revisitCallbacks=host.notificationCallbacks.load();
    const auto revisitScans=plugin->hostUpdateScanCount();
    for(int revisit=0;revisit<50;++revisit) {
        const auto& readbacks=pageReadbacks[size_t(revisit)%pageReadbacks.size()];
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
        check(readCount>0,"each simulated OSC, FILTER or MAIN revisit reads published native handles");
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
    const auto savedWave=graphPoints(1);const auto waveState=plugin->internalSaveState();
    const int mode=kOscillatorModeParameters[1];
    effect.setParameter(&effect,plugin->hostParameter(mode),plugin->param(mode).toNormalised(float(Waveform::triangle)));
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && graphPoints(1)!=savedWave;}),"waveform reload probe changes the visible curve");
    check(effect.dispatcher(&effect,effSetChunk,0,VstIntPtr(waveState.size()),const_cast<uint8_t*>(waveState.data()),0)==1,
          "project containing only waveform controls reloads");
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && graphPoints(1)==savedWave;}),
          "waveform geometry is rebuilt from restored controls without saved points");
    if(plugin->nativeOscillatorsReady() && tables->hasGrain) {
        const auto initialTable=plugin->previewTableReference(0);
        check(initialTable.decoded && initialTable.frames()==1,
              "the fresh-source fixture starts with the decoded one-frame WT 00");
        int firstScanning=1;
        while(firstScanning<int(WavetableLibrary::tableCount)) {
            const auto table=plugin->previewTableReference(unsigned(firstScanning));
            if(table.decoded && table.frames()>1)break;
            ++firstScanning;
        }
        check(firstScanning<int(WavetableLibrary::tableCount),"the decoded library includes a scanning table");
        const auto setPlain=[&](int index,float plain) {
            const int physical=plugin->hostParameter(index);
            check(physical>=0 && physical<kNativeMpcParameterLimit,"advanced table controls have low native host handles");
            effect.setParameter(&effect,physical,plugin->param(index).toNormalised(plain));
        };
        const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};
        for(size_t osc=0;osc<2;++osc)for(bool hypersaw:{false,true})for(int type=3;type<=7;++type) {
            Patch firstUse;
            firstUse.oscillator1=firstUse.oscillator2=hypersaw?Waveform::saw:Waveform::classic;
            firstUse.ti2HyperSaw[osc]=hypersaw;
            firstUse.ti2WavePWMWidth[osc]=43;
            firstUse.wavetableSharpness[osc]=113;
            firstUse.wavetablePositions[osc]=.5;
            firstUse.filter1Mode=firstUse.filter2Mode=FilterMode::bypass;
            loadPatchFixture(*plugin,valuesForPatch(firstUse));
            plugin->reset();
            process();
            const int table=kWavetableIdParameters[osc],mode=kOscillatorTypeParameters[osc];
            const int available=kNativeTableAvailableParameters[osc],single=kNativeTableSingleParameters[osc];
            const int position=kWavetablePositionParameters[osc];
            check(wait([&]{return plugin->visualsReady() && cached(available)==0.f;}) &&
                  plugin->getInt(mode)==int(hypersaw) && plugin->getInt(table)==0 &&
                  !plugin->getBool(kWavetableChosenParameters[osc]),
                  "advanced source starts in Classic or HyperSaw with untouched WT 00");
            setPlain(mode,float(type));
            const auto stackVisible=[&] {
                if(cached(available)!=1.f || cached(single)!=0.f || !plugin->visualsReady())return false;
                if(densePaths)
                    for(const int path:kNativeTablePathParameters[osc])
                        if(int(std::lround(plugin->param(path).toPlain(cached(path))))!=firstScanning)return false;
                return true;
            };
            if(!wait(stackVisible)) {
                std::cerr<<"OSC "<<osc+1<<" advanced mode "<<type<<" from "
                         <<(hypersaw?"HyperSaw":"Classic")<<'\n';
                check(false,"first advanced type selection exposes a multi-frame stack while audio is idle");
            }
            check(plugin->getInt(table)==0 && plugin->audiblePatch().wavetableIds[osc]==0,
                  "displaying the pending selection does not change the canonical table or DSP state");
            if(!densePaths) {
                std::array<float,kNativeTableReferencePoints> reference{};
                const auto scanning=plugin->previewTableReference(unsigned(firstScanning));
                virion_native_graph::curve(reference.data(),kNativeTableReferencePoints-1,[&](int point,int count) {
                    return virion_native_graph::tableProjection(
                        scanning.sample(firstUse,osc,double(point)/count,0.,true),0.);
                },false);
                for(size_t point=0;point<reference.size();++point)
                    check(cached(kNativeTableParameters[osc][point])==reference[point],
                          "the scalar surface publishes the correct decoded reference slice");
            }
            process();
            check(wait(stackVisible) && plugin->ready() && plugin->getInt(table)==firstScanning &&
                  plugin->audiblePatch().wavetableIds[osc]==firstScanning &&
                  plugin->audiblePatch().wavetableIds[1-osc]==0,
                  "the next callback selects the displayed scanning table only for the edited source");

            const auto activeTrace=[&] {
                std::array<float,kNativeTablePoints> points{};
                for(size_t point=0;point<points.size();++point)
                    points[point]=cached(kNativeTableParameters[osc][virion_native_graph::tableActiveStart+point]);
                return points;
            };
            const auto& audible=plugin->audiblePatch();
            check(audible.wavetablePositions[osc]==.5 && audible.wavetableSharpness[osc]==113 &&
                  audible.ti2WavePWMWidth[osc]==43,
                  "the alignment fixture retains midpoint Position and its authored oscillator controls");
            constexpr int referenceIntervals=(kNativeTablePoints-1)/2;
            constexpr int middleLayer=(kNativeTableReferenceLayers-1)/2;
            constexpr int levels=virion_native_graph::levels;
            const auto projectedLevel=[](double sample,double depth) {
                const double level=virion_native_graph::tableProjection(sample,depth);
                return float(virion_visual::quantize(level,levels))/float(levels-1);
            };
            const auto scanning=plugin->previewTableReference(unsigned(firstScanning));
            const auto midpoint=activeTrace();
            bool processedDiffers=false;
            for(int point=0;point<=referenceIntervals;++point) {
                // The 51-slice Path package exports these same thirteen phase
                // vertices at its exact midpoint. The scalar stack has every
                // other one on its own exact midpoint layer.
                const double phase=double(point)/referenceIntervals;
                const auto expected=projectedLevel(scanning.sample(audible,osc,phase,.5,true),.5);
                check(midpoint[size_t(point)*2]==expected,
                      "the live highlight matches the neutral reference at a shared Position and phase");
                if(!densePaths && point%2==0) {
                    const auto index=middleLayer*kNativeTableReferencePoints+point/2;
                    check(midpoint[size_t(point)*2]==cached(kNativeTableParameters[osc][size_t(index)]),
                          "the live and scalar reference vertices coincide at their midpoint");
                }
                processedDiffers|=projectedLevel(scanning.sample(audible,osc,phase,.5),.5)!=expected;
            }
            if(type==3)check(audible.ti2WavePWM[osc] && processedDiffers,
                             "the processed PWM positive control differs from the neutral reference");
            const auto before=activeTrace();
            setPlain(position,100);
            check(wait([&]{return stackVisible() && activeTrace()!=before;}),
                  "Position changes the live highlight while keeping the advanced reference stack");

            if(!hypersaw) {
                setPlain(table,0);
                process();
                check(wait([&]{return plugin->visualsReady() && cached(single)==1.f;}),
                      "explicitly selecting WT 00 displays its genuine single frame");
                const auto oneFrame=activeTrace();
                const auto& oneFramePatch=plugin->audiblePatch();
                for(int point=0;point<=referenceIntervals;++point) {
                    const double phase=double(point)/referenceIntervals;
                    const auto expected=projectedLevel(
                        initialTable.sample(oneFramePatch,osc,phase,oneFramePatch.wavetablePositions[osc]),.5);
                    check(oneFrame[size_t(point)*2]==expected,
                          "a one-frame table keeps its processed waveform preview without a reference stack");
                }
                setPlain(mode,0);
                process();
                check(wait([&]{return plugin->visualsReady() && cached(available)==0.f;}),
                      "leaving the table algorithm hides its surface");
                setPlain(mode,float(type));
                check(wait([&]{return plugin->visualsReady() && cached(available)==1.f && cached(single)==1.f;}),
                      "returning to an advanced algorithm preserves the intentionally chosen single frame");
                process();
                check(plugin->audiblePatch().wavetableIds[osc]==0,
                      "the audio callback preserves the intentionally chosen WT 00");
            }
        }
    }
    std::cout<<"PASS: automatic native oscillator plots"<<(hasTables?", full cached surface and live Position highlight":" with no optional table resource")<<"\n";
}

void testColdOscillatorPlotEdits() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true);
    virion::Patch patch;
    patch.oscillator1=virion::Waveform::classic;
    patch.classicShapes[0]=0;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    effect.object=plugin.get();effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;
    effect.dispatcher=&virionDispatcher;plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    const auto initial=plugin->internalSaveState();
    const auto wait=[&](auto ready) {
        for(int tick=0;tick<2500;++tick) {
            if(ready())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    std::ifstream marker(mpc::contentPath("virion-adaptive-plot-paths.profile"));
    std::string profile;
    const bool nativePaths=std::getline(marker,profile) && profile=="VIRION_ADAPTIVE_PLOT_PATHS_4";
    const auto points=[&] {
        std::pair<std::array<float,virion_native_graph::segments(0)+1>,
                  std::array<std::string,virion_plot_paths::scopeChunks>> trace{};
        if(nativePaths) {
            for(size_t tile=0;tile<trace.second.size();++tile) {
                const auto slot=virion_plot_paths::scopeSlot(0,false,tile);
                const int index=virion_plot_paths::parameterAt(slot);
                const int physical=plugin->hostParameter(index);
                check(physical>=0,"the cold oscillator scope has a published native Path tile");
                char display[32]{};
                effect.dispatcher(&effect,effGetParamDisplay,physical,0,display,0);
                trace.second[tile]=display;
            }
        } else {
            for(size_t point=0;point<trace.first.size();++point)
                trace.first[point]=host.values[size_t(virion_native_graph::parameter(0,int(point)))].load();
        }
        return trace;
    };
    const auto load=[&] {
        check(effect.dispatcher(&effect,effSetChunk,0,VstIntPtr(initial.size()),const_cast<uint8_t*>(initial.data()),0)==1 &&
              wait([&]{return plugin->visualsReady();}),"the newly loaded Classic preset publishes its first scope");
    };
    const auto write=[&](int index,float plain) {
        const int physical=plugin->hostParameter(index);
        check(physical>=0,"early oscillator edits use their published host handles");
        effect.setParameter(&effect,physical,plugin->param(index).toNormalised(plain));
    };
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{mpc::detail::processReplacing(&effect,nullptr,outputs,32);};

    load();const auto unedited=points();
    write(kUIBrowserOpenIndex,1);
    check(plugin->getBool(kUIBrowserOpenIndex) && wait([&]{return plugin->visualsReady();}),
          "the MAIN browser remains open before an OSC gesture arrives");
    write(kClassicUIShapeParameters[0],75);
    check(wait([&]{return plugin->visualsReady() && points()!=unedited;}) && !plugin->getBool(kUIBrowserOpenIndex),
          "the first Shape gesture updates the host scope while audio is idle after leaving the browser");
    const auto changed=points();
    process();
    check(wait([&]{return plugin->visualsReady();}) && points()==changed &&
          std::abs(plugin->get(kClassicUIShapeParameters[0])-75)<1e-4,
          "the initial state-load reset preserves that Shape gesture and its plot");

    const int type=kOscillatorTypeParameters[0];
    const auto checkTypeEdit=[&](bool sharedMenu) {
        load();const auto classic=points();
        if(sharedMenu) {
            write(kChoiceOpenForParameter[size_t(type)],1);
            write(kSharedChoiceCursor,1);
            write(kSharedChoiceConfirm,1);
        } else write(type,1);
        check(wait([&]{return plugin->visualsReady() && points()!=classic;}),
              "the first Type selection changes the scope before audio resumes");
        const auto hypersaw=points();
        process();
        check(plugin->getInt(type)==1 && wait([&]{return plugin->visualsReady();}) && points()==hypersaw,
              "the initial state-load reset preserves the Type selection and preview");
    };
    checkTypeEdit(false);
    if(plugin->hostParameter(kSharedChoiceOpen)>=0 && plugin->publishedParameterCount()<kParamCount)
        checkTypeEdit(true);

    patch.oscillator1=virion::Waveform::saw;
    patch.ti2HyperSaw[0]=true;
    loadPatchFixture(*plugin,valuesForPatch(patch));plugin->internalResume();process();
    check(wait([&]{return plugin->visualsReady();}),"the saved HyperSaw reference scope settles");
    const auto hypersaw=points();
    const auto hyperState=plugin->internalSaveState();
    check(effect.dispatcher(&effect,effSetChunk,0,VstIntPtr(hyperState.size()),const_cast<uint8_t*>(hyperState.data()),0)==1 &&
          wait([&]{return plugin->visualsReady();}) && points()==hypersaw,
          "restoring a HyperSaw source keeps its scope before the next audio block");
    std::cout<<"PASS: first loaded Classic Shape and Type update the cached OSC plot before and after the first audio block\n";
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
    // Use active legacy selectors with neutral controls, so state migration
    // does not interpret their original Off ordinals as disabled modules.
    patch.effects.chorusType=patch.effects.filterBankType=patch.effects.atomizerMode=1;
    patch.effects.chorusMix=0;
    patch.effects.eqLowGainDb=patch.effects.eqMidGainDb=patch.effects.eqHighGainDb=0;
    check(virion::ti2_phaser::setParameter(patch,4,0) &&
          virion::ti2::character::setParameter(patch,0,0),"meter fixture has neutral native insert controls");
#define VIRION_TEST_DISABLE_EFFECT(type,name,initial,low,high) patch.effects.name=false;
    VIRION_EFFECT_BYPASS_FIELDS(VIRION_TEST_DISABLE_EFFECT)
#undef VIRION_TEST_DISABLE_EFFECT
    auto values=valuesForPatch(patch);
    values[kEngineThreadIndex]=0;
    loadPatchFixture(*plugin,values);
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
    check(plugin->getBool(kTI2EqualizerRawValidIndex) && plugin->getInt(kPatchFxIndex)==0,
          "neutral native EQ and no legacy effect flags report zero base effects");
    const auto effectEdit=[&](const char* id,float plain,int expected) {
        plugin->set(indexOf(*plugin,id),plain);
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
        check(wait([&]{return plugin->visualsReady() && plugin->getInt(kPatchFxIndex)==expected;}),
              "global FX readback follows live canonical edits even with no graph demand");
    };
    int enabled=0;
    for(const auto* id:{"distortionEnabled","filterBankEnabled","characterEnabled",
                        "eqEnabled","chorusEnabled","phaserEnabled",
                        "delayEnabled","reverbEnabled","atomizerEnabled"}) {
        const auto parameter=std::string("effects.")+id;
        if(std::string_view(id)!="distortionEnabled" && std::string_view(id)!="eqEnabled" && std::string_view(id)!="phaserEnabled" &&
           std::string_view(id)!="characterEnabled")++enabled;
        effectEdit(parameter.c_str(),1,enabled);
    }
    effectEdit("effects.chorusMix",50,5);
    effectEdit("effects.chorusMix",0,5);
    effectEdit("effects.phaserMix",64,6);
    effectEdit("effects.characterAmount",64,7);
    effectEdit("effects.eqLowGainDb",88,8);
    effectEdit("effects.eqEnabled",0,8);
    effectEdit("effects.eqEnabled",1,8);
    for(unsigned mask=0;mask<16;++mask) {
        size_t bit=0;
        for(const auto* id:{"effects.phaserEnabled","effects.characterEnabled","effects.eqEnabled","effects.distortionEnabled"}) {
            const auto canonical=indexOf(*plugin,id);
            check(plugin->hostParameter(canonical)<0 && !plugin->param(canonical).automatable,
                  "retired insert bypasses remain hidden nonautomatable state");
            effectEdit(id,float((mask>>bit++)&1u),8);
        }
    }
    const auto activeInserts=plugin->internalSaveState();
    effectEdit("effects.phaserMix",0,7);
    effectEdit("effects.characterAmount",0,6);
    effectEdit("effects.eqLowGainDb",64,5);
    check(plugin->internalLoadState(activeInserts.data(),activeInserts.size()),"recall native insert coordinates");
    mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    check(wait([&]{return plugin->visualsReady() && plugin->getInt(kPatchFxIndex)==8;}),
          "recall restores native insert activity independently of retained flags");
    plugin->set(kAmpParameters[3],100.f);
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
    check(wait([&]{return plugin->visualsReady() && plugin->getInt(kPatchNoteLimitIndex)==4;}) &&
          plugin->get(kPatchComplexityIndex)==longScore,"Adaptive Off keeps the hard synthesis limit and occupancy estimate");
    for(const std::string_view name:{"FullonTB","DystanceBE"}) {
        int program=0;
        while(program<256 && plugin->presetName(program).find(name)==std::string::npos)++program;
        check(program<256,"factory FX count fixture exists");
        plugin->setProgram(program);
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
        // Original Low/Mid/High gains distinguish the wet EQ in FullonTB
        // from DystanceBE's neutral64/64/64; the retired flag is irrelevant.
        const std::array<int,3> gains=name=="FullonTB"?std::array<int,3>{0,114,78}:std::array<int,3>{64,64,64};
        for(size_t i=0;i<gains.size();++i)
            check(plugin->getInt(kRawEqualizerParameters[std::array<size_t,3>{0,2,5}[i]])==gains[i],
                  "the factory count fixture retains its original three EQ gains");
        check(plugin->getInt(indexOf(*plugin,"effects.phaserMix"))==(name=="FullonTB"?0:48) &&
              plugin->getInt(indexOf(*plugin,"effects.characterAmount"))==(name=="FullonTB"?40:63) &&
              plugin->getInt(indexOf(*plugin,"effects.characterType"))==0,
              "factory count fixtures retain original Phaser Mix and Analog Boost coordinates");
        const int expected=6;
        check(wait([&]{return plugin->visualsReady() && plugin->getInt(kPatchFxIndex)==expected;}) &&
              plugin->displayText(kPatchFxIndex)=="Global FX: "+std::to_string(expected)+" enabled",
              "factory effect counts follow native EQ, Phaser and Character controls alongside legacy module flags");
    }
    std::cout<<"PASS: Settings complexity, native EQ/Phaser/Character base controls and original factory fixtures\n";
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
            const int proxy=kUIQLinkParameters[slot],pageTarget=kUIPageQLinkTargets[size_t(page)][slot];
            const int matrix=Virion::matrixQLinkSlot(pageTarget);
            const int target=matrix>=0?subject->matrixQLinkTarget(size_t(matrix)):pageTarget;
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
            const char* hostName=mpcParameterNameOverride(target);
            const std::string_view expectedName=hostName?hostName:reference->param(target).name.c_str();
            check(std::string_view(name)==expectedName.substr(0,31),"queried proxy labels resolve to the target's host metadata");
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
    constexpr size_t resonanceSlot=5;
    const int proxy=kUIQLinkParameters[resonanceSlot],target=kUIPageQLinkTargets[0][resonanceSlot];
    check(target==indexOf(*plugin,"resonanceQ"),"the race fixture uses Main's assigned Filter 1 Resonance Q-Link");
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
    virionDispatcher(&effect,effSetProgram,0,plugin->presetHostSlot(5),nullptr,0);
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
    virion::ti2::EnvelopeTables envelopeResource;
    std::ifstream envelopeInput(mpc::contentPath("ti2-envelope.tables"));
    check(virion::ti2::loadEnvelopeTables(envelopeInput,envelopeResource) &&
          reference->setTI2EnvelopeTables(envelopeResource) && reference->setPatch(audible),
          "shared-filter reference binds the same native envelope resource as the plugin");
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
    virionDispatcher(&effect,effSetProgram,0,plugin->presetHostSlot(5),nullptr,0);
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
    check(effect && size_t(effect->numPrograms)==VirionPresetLibrary::factoryCount,"Arp regression opens the built-in factory program catalogue");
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
        effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(fixture.program),nullptr,0);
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
    for(const auto& binding:kSharedKnobs)for(const int index:{binding.knob,binding.caption,binding.readout})
        if(index>=0)transient[size_t(index)]=true;
    for(const int index:kUIGraphRequestParameters)transient[size_t(index)]=true;
    transient[size_t(kNativeFilterPreviewIndex)]=true;
    transient[size_t(kNativeFilterFrameIndex)]=true;
    for(const auto& bank:kAllNativeFilterPreviewParameters)for(const int index:bank)transient[size_t(index)]=true;
    for(const auto& source:kNativeTableParameters)for(const int index:source)transient[size_t(index)]=true;
    for(const int index:kNativeTableAvailableParameters)transient[size_t(index)]=true;
    for(const int index:kNativeTableSingleParameters)transient[size_t(index)]=true;
    for(const auto& source:kNativeTablePathParameters)for(const int index:source)transient[size_t(index)]=true;
    for(const int index:kBrowserRows)transient[size_t(index)]=true;
    for(const int index:kBrowserRowCategories)transient[size_t(index)]=true;
    transient[kBrowserFavoriteIndex]=true;
    transient[kBrowserFavoritesFilterIndex]=true;
    transient[size_t(kBrowserCategoryIndex)]=true;transient[size_t(kBrowserPageIndex)]=true;
    transient[size_t(kBrowserCountIndex)]=true;transient[size_t(kBrowserStatusIndex)]=true;
    transient[size_t(kBrowserCommandIndex)]=true;
    for(const int index:{kBrowserScrollIndex,kBrowserSearchCommandIndex,kBrowserSearchTextIndex,
                         kBrowserSearchOpenIndex,kBrowserCategoriesIndex,kBrowserCategoryCommandIndex,
                         kBrowserCategorySummaryIndex,kBrowserCategoriesOpenIndex,kBrowserCursorIndex,
                         kBrowserConfirmIndex,kBrowserDragIndex,kBrowserSelectionRowIndex})transient[size_t(index)]=true;
    for(const int index:kBrowserSelectRows)transient[size_t(index)]=true;
    for(const int index:{kBrowserCategoryCursorIndex,kBrowserCategoryScrollIndex,kBrowserCategoryConfirmIndex,
                         kBrowserCategoryCursorRowIndex,kBrowserCategorySelectIndex})transient[size_t(index)]=true;
    for(const auto* rows:{&kBrowserCategoryRows,&kBrowserCategoryCheckedRows})
        for(const int index:*rows)transient[size_t(index)]=true;
    transient[kSoftKnobNameCommandIndex]=true;transient[kSoftKnobNameDraftIndex]=true;
    for(int index=kPresetCategoryEditorCommand;index<=kPresetCategoryEditorRows.back();++index)
        transient[size_t(index)]=true;
    for(int index=kPresetCategoryEditorCursor;index<=kPresetCategoryEditorCount;++index)
        transient[size_t(index)]=true;
    for(int index=kSoftDestinationPickerCommand;index<=kSoftDestinationPickerMode;++index)
        transient[size_t(index)]=true;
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
    for(size_t panel=0;panel<kChoicePanelBindings.size();++panel)if(kMatrixChoiceGroup[panel]>=0) {
        const auto& choice=kChoicePanelBindings[panel];
        for(int index:{choice.open,choice.page,choice.cursor,choice.confirm})transient[size_t(index)]=true;
    }
    const auto state=[&](Virion& plugin) {
        auto bytes=plugin.internalSaveState();size_t position=12;
        const uint32_t count=uint32_t(bytes[8])|(uint32_t(bytes[9])<<8)|(uint32_t(bytes[10])<<16)|(uint32_t(bytes[11])<<24);
        for(uint32_t record=0;record<count;++record) {
            check(position<bytes.size(),"factory state comparison reads the encoded record count");
            const size_t length=bytes[position++];
            check(length+8<=bytes.size()-position,"factory state comparison has a complete ID/value record");
            const std::string id(reinterpret_cast<const char*>(bytes.data()+position),length);position+=length;
            const int index=indexOf(plugin,id.c_str());
            if(transient[size_t(index)])std::fill_n(bytes.begin()+std::ptrdiff_t(position),8,uint8_t(0));
            position+=8;
        }
        return bytes;
    };
    auto subject=std::make_unique<Virion>(false),reference=std::make_unique<Virion>(false);
    auto legacyAudio=std::make_unique<Virion>(false);
    std::array<float,kParamCount> preserved{};
    for(int index=0;index<kUIPageIndex;++index)if(transient[size_t(index)]) {
        if(index==kBrowserCountIndex)preserved[size_t(index)]=subject->getNormalised(index);
        else {
            preserved[size_t(index)]=float((index%13)+1)/16;
            subject->setNormalised(index,preserved[size_t(index)]);
        }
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
    subject->prepare(48000,32);reference->prepare(48000,32);legacyAudio->prepare(48000,32);
    std::array<float,32> sl{},sr{},rl{},rr{},legacyLeft{},legacyRight{};
    float* so[]{sl.data(),sr.data()};float* ro[]{rl.data(),rr.data()};
    float* legacyOutputs[]{legacyLeft.data(),legacyRight.data()};
    const auto note=mpc::MidiEvent::noteOn(0,69,100);
    mpc::ProcessContext sc;sc.outputs=so;sc.numOutputs=2;sc.numFrames=32;sc.sampleRate=48000;sc.midi=&note;sc.numMidiEvents=1;
    auto rc=sc;rc.outputs=ro;
    auto legacyContext=sc;legacyContext.outputs=legacyOutputs;
    AEffect factoryEffect{};factoryEffect.object=subject.get();
    const unsigned retained=unsigned(std::count(transient.begin(),transient.end(),false));
    unsigned totalWrites=0,maxWrites=0;
    VirionPresetLibrary library;
    library.load([&](size_t program,const VirionPresetEntry& entry,const virion::Patch& patch) {
        if(filePreset && entry.init)return; // The 256 portable references address the EDM banks.
        // Check the new editor form against the original imported sound.
        loadPatchFixture(*legacyAudio,valuesForPatch(patch));
        legacyAudio->reset();legacyAudio->process(legacyContext);

        // Rebuild the dense reference from the source preset, independently
        // of the compact program records used by the VST dispatcher.
        auto editorPatch=patch;
        auto& fx=editorPatch.effects;
        const auto prepareMode=[](uint8_t& mode,bool& enabled,bool classic=true) {
            if(mode==0) {
                mode=1;
                if(classic)enabled=false;
            }
        };
        prepareMode(fx.chorusType,fx.chorusEnabled);
        if(!fx.ti2DistortionRawValid)prepareMode(fx.distortionType,fx.distortionEnabled);
        prepareMode(fx.filterBankType,fx.filterBankEnabled);
        prepareMode(fx.delayMode,fx.delayEnabled,fx.delayType==0);
        prepareMode(fx.reverbMode,fx.reverbEnabled);
        prepareMode(fx.atomizerMode,fx.atomizerEnabled);
        auto values=valuesForPatch(editorPatch);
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
        } else virionDispatcher(&factoryEffect,effSetProgram,0,subject->presetHostSlot(program),nullptr,0);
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
              "each optimized factory program retains the full-setter native patch");
        const bool playable=subject->getInt(kResourceStatusIndex)==0;
        check(!requireResources || playable,"resource-backed factory program is playable");
        if(playable)
            check(subject->audiblePatch().keyMode==mode && subject->audiblePatch().tiModulation.portamento==patch.tiModulation.portamento,
                  "factory program replaces both audible key mode and glide, including zero glide");
        if(sl!=rl || sr!=rr || sl!=legacyLeft || sr!=legacyRight)
            std::cerr<<entry.name<<": dense match "<<(sl==rl && sr==rr)
                     <<", legacy FX match "<<(sl==legacyLeft && sr==legacyRight)<<'\n';
        check(sl==rl && sr==rr,"each factory program retains exact note-on audio outcomes");
        check(sl==legacyLeft && sr==legacyRight,"moving legacy FX bypass to the switches preserves factory note-on audio");
        for(int index=0;index<kParamCount;++index) {
            if(!transient[size_t(index)])check(subject->getNormalised(index)==reference->getNormalised(index),"factory apply preserves every persistent/native/UI alias including optional metadata");
        }
        check(state(*subject)==state(*reference),"factory saved states differ only in explicitly transient graph displays");
    });
    const size_t count=library.entries.size();
    check(count==size_t(filePreset?subject->presetCount():subject->numPrograms()),"independent bank covers every exposed preset");
    const size_t denseBytes=count*kParamCount*sizeof(float);
    check(subject->presetValueStorage()<denseBytes/4,"compact program records use less than one quarter of the old value storage");
    std::cout<<"Preset value storage: "<<subject->presetValueStorage()<<" bytes for "<<count<<" programs (previously "<<denseBytes<<" bytes)\n";
    const size_t exercised=count-(filePreset?1:0);
    std::cout<<"Program setter calls: "<<retained<<" -> "<<double(totalWrites)/exercised
             <<" average, "<<maxWrites<<" maximum\n";
    std::cout<<"PASS: "<<exercised<<" programs match full-setter persistent states, native patches and note-on audio; transient graphs retained, no allocations\n";
}
void testSwitchedEffectModes() {
    auto plugin=std::make_unique<Virion>(true,false);
    AEffect effect{};effect.object=plugin.get();
    const auto set=[&](int index,float value) {
        const int hostIndex=plugin->hostParameter(index);
        check(hostIndex>=0,"FX mode and switch are both published");
        virionSetParameter(&effect,hostIndex,plugin->param(index).toNormalised(value));
    };
    std::vector<uint8_t> legacy;
    {
        Virion::ChoiceRestoreScope restoring(*plugin);
        plugin->set(kTISoftDelayTypeIndex,0);
        for(const auto& fx:kSwitchedEffectModes) {
            plugin->set(fx.mode,0);
            plugin->set(fx.enabled,1);
        }
        plugin->set(kTI2DistortionRawValidIndex,0); // Historical pre-native selector state.
        legacy=parameterPrefixState(*plugin,kParamCount);
    }
    check(plugin->internalLoadState(legacy.data(),legacy.size()),"legacy FX Off choices load");
    for(const auto& fx:kSwitchedEffectModes) {
        check(plugin->getInt(fx.mode)==1 && !plugin->getBool(fx.enabled),
              "old Off restores the first active mode with the switch off");
        if(fx.mode==kDistortionTypeIndex) {
            check(plugin->hostParameter(fx.enabled)<0 && !plugin->param(fx.enabled).automatable,
                  "the retained distortion switch has no live host control");
            set(fx.mode,2);
            check(plugin->getInt(fx.mode)==2 && !plugin->getBool(fx.enabled) &&
                  plugin->getBool(kTI2DistortionRawValidIndex),"a native selector gesture supersedes the legacy bypass");
            set(fx.mode,0);
            check(plugin->getInt(fx.mode)==0 && !plugin->getBool(fx.enabled),"native Off is owned by the selector");
            set(fx.mode,2);
            continue;
        }
        set(fx.mode,2);
        check(plugin->getInt(fx.mode)==2 && !plugin->getBool(fx.enabled),"choosing a type does not switch on the effect");
        set(fx.enabled,1);
        check(plugin->getInt(fx.mode)==2 && plugin->getBool(fx.enabled),"enabling recalls the chosen type");
        set(fx.mode,0);
        check(plugin->getInt(fx.mode)==(fx.mode==kDistortionTypeIndex?0:1) && plugin->getBool(fx.enabled),
              "the native Distortion zero detent stays Off; legacy switched editors keep their first mode");
        set(fx.enabled,0);
        set(fx.mode,2);
    }
    const auto saved=plugin->internalSaveState();
    check(plugin->internalLoadState(saved.data(),saved.size()),"saved independent FX types and switches restore");
    for(const auto& fx:kSwitchedEffectModes)
        check(plugin->getInt(fx.mode)==2 && !plugin->getBool(fx.enabled),"a bypassed effect retains its saved type");
    const auto gainOnly=parameterPrefixState(*plugin,1);
    check(plugin->internalLoadState(gainOnly.data(),gainOnly.size()),"unrelated sparse control state loads");
    for(const auto& fx:kSwitchedEffectModes)
        check(!plugin->getBool(fx.enabled),"sparse state leaves omitted effects switched off");
    const int delayEnabled=indexOf(*plugin,"effects.delayEnabled");
    {
        Virion::ChoiceRestoreScope restoring(*plugin);
        plugin->set(kTISoftDelayTypeIndex,1);
        plugin->set(kTIDelayModeIndex,0);
        legacy=parameterPrefixState(*plugin,kParamCount,delayEnabled);
    }
    check(plugin->internalLoadState(legacy.data(),legacy.size()) && plugin->getBool(delayEnabled) &&
          plugin->getInt(kTISoftDelayTypeIndex)==1 && plugin->getInt(kTIDelayModeIndex)==1,
          "an active old Tape preset with a latent Classic Off value stays active");
    const auto [leftClock,originalLeftClock]=kTapeOriginalChoices[2];
    {
        Virion::ChoiceRestoreScope restoring(*plugin);
        plugin->set(kTIOriginalCharacterPresentIndex,1);
        plugin->set(leftClock,8);
        plugin->set(originalLeftClock,12);
        legacy=parameterPrefixState(*plugin,kParamCount);
    }
    check(plugin->internalLoadState(legacy.data(),legacy.size()) && plugin->getInt(originalLeftClock)==12,
          "bulk recall preserves original Tape Clocked choices outside the editor range");
    plugin->setNormalised(leftClock,plugin->getNormalised(leftClock));
    check(plugin->getInt(originalLeftClock)==12,
          "an unchanged Tape clock host write preserves the original out-of-range byte");
    const auto& tapeClockPicker=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(kChoiceOpenForParameter[size_t(leftClock)])])];
    plugin->set(tapeClockPicker.open,1);
    plugin->set(tapeClockPicker.cursor,8);
    plugin->set(tapeClockPicker.confirm,1);
    const auto pendingTapeChoice=plugin->internalSaveState();
    check(plugin->internalLoadState(pendingTapeChoice.data(),pendingTapeChoice.size()) &&
          plugin->getInt(originalLeftClock)==8,
          "saving an explicit Tape clock re-selection writes the selected byte");
    constexpr std::array<float,4> editedTapeValues{{3,6,5,2}};
    for(size_t axis=0;axis<kTapeOriginalChoices.size();++axis) {
        const auto [editor,original]=kTapeOriginalChoices[axis];
        const auto before=plugin->getInt(editor);
        const int selected=before==int(editedTapeValues[axis])?0:int(editedTapeValues[axis]);
        set(editor,float(selected));
        if(plugin->getInt(original)!=selected)
            std::cerr<<"Tape choice "<<axis<<" previous="<<before<<" selected="<<selected
                     <<" editor="<<plugin->getInt(editor)<<" original="<<plugin->getInt(original)<<'\n';
        check(plugin->getInt(editor)==selected && plugin->getInt(original)==selected,
              "a changed Tape menu value updates the corresponding original parameter");
    }
    std::cout<<"PASS: legacy FX bypass, active-only mode changes, switches, and Tape recall\n";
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
    checkIndexedTitle("Init");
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

void testInitLegacyOscillator3State() {
    auto* effect=createVirionEffect(nullptr);
    check(effect,"Init OSC3 state probe opens the actual adapter");
    auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
    check(plugin.presetName(plugin.currentProgram())=="Init" &&
          plugin.getInt(kOscillator3RoutingIndex)==0 && plugin.getInt(kOscillator3ModeIndex)==0,
          "Init starts with a silent legacy OSC3 and an Off readout");
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&] {mpc::detail::processReplacing(effect,nullptr,outputs,32);};
    const int level=indexOf(plugin,"oscillator3Level"),mode=plugin.hostParameter(kOscillator3ModeIndex);
    check(plugin.hostParameter(level)>=0 && mode>=0,"OSC3 level and mode have real host handles");
    effect->setParameter(effect,plugin.hostParameter(level),.75f);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;process();allocation_probe::trackAllocations=false;
    std::cout<<"Init OSC3 witness: route="<<plugin.getInt(kOscillator3RoutingIndex)<<" mode="<<plugin.getInt(kOscillator3ModeIndex)<<" level="<<plugin.get(level)<<" allocations="<<allocation_probe::allocations<<'\n';
    check(!allocation_probe::allocations && plugin.getInt(kOscillator3RoutingIndex)==0 &&
          plugin.getInt(kOscillator3ModeIndex)==2,
          "a legacy level edit updates Classic readout without changing routing or allocating");
    const auto audible=plugin.audiblePatch();
    check(audible.oscillator3Routing==virion::Oscillator3Routing::legacy && audible.oscillator3Level==.75,
          "the legacy sound keeps its original route and authored level");
    std::vector<std::pair<int,float>> mirrors;
    for(const auto& binding:kSharedKnobs)if(binding.selector==kOscillator3ModeIndex)
        for(const int index:{binding.knob,binding.caption,binding.readout})if(index>=0 && plugin.hostParameter(index)>=0)
            mirrors.push_back({index,effect->getParameter(effect,plugin.hostParameter(index))});
    void* bytes=nullptr;const auto size=effect->dispatcher(effect,effGetChunk,0,0,&bytes,0);
    check(size>0 && bytes,"legacy OSC3 readouts save in a real project chunk");
    const auto* first=static_cast<const uint8_t*>(bytes);const std::vector<uint8_t> saved(first,first+size);
    effect->setParameter(effect,mode,.5f);effect->setParameter(effect,plugin.hostParameter(level),0);process();
    check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(saved.size()),const_cast<uint8_t*>(saved.data()),0)==1,
          "the changed oscillator reloads the saved Init project");process();
    check(plugin.getInt(kOscillator3RoutingIndex)==0 && plugin.getInt(kOscillator3ModeIndex)==2 &&
          virion::samePatch(plugin.audiblePatch(),audible),"project recall preserves the effective mode and exact native patch");
    for(const auto& entry:mirrors)check(effect->getParameter(effect,plugin.hostParameter(entry.first))==entry.second,
          "every OSC3 shared handle retains its saved value");
    effect->setParameter(effect,plugin.hostParameter(level),0);process();
    check(plugin.getInt(kOscillator3RoutingIndex)==0 && plugin.getInt(kOscillator3ModeIndex)==0,
          "returning the legacy level to zero restores the Off readout");
    for(int selection=0;selection<3;++selection) {
        effect->setParameter(effect,mode,float((selection+1)%3)/2);effect->setParameter(effect,mode,float(selection)/2);
        effect->setParameter(effect,plugin.hostParameter(level),selection&1?0.f:1.f);process();
        check(plugin.getInt(kOscillator3RoutingIndex)==selection+1 && plugin.getInt(kOscillator3ModeIndex)==selection,
              "level edits preserve each explicit Off, Slave and Classic selection");
    }
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: Init legacy OSC3 level/readout/shared-handle recall, native route preservation, zero allocation and explicit-mode null controls\n";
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
        return std::make_pair(fileCatalogue?0:plugin->presetHostSlot(program),title.substr(0,kVstMaxProgNameLen));
    };
    const auto metadata=[&] {
        char name[64]{};
        const int program=int(effect.dispatcher(&effect,effGetProgram,0,0,nullptr,0));
        effect.dispatcher(&effect,effGetProgramName,0,0,name,0);
        return std::make_pair(program,std::string(name));
    };
    const auto localHeaderMatches=[&](int program) {
        const auto read=[&](int index) {
            char text[32]{};
            const int physical=plugin->hostParameter(index);
            check(physical>=0,"the MAIN preset title and category readouts are published");
            effect.dispatcher(&effect,effGetParamDisplay,physical,0,text,0);
            return std::string(text);
        };
        const auto displayName=plugin->presetName(program);
        const auto separator=displayName.find(" / ");
        const auto bare=separator==std::string::npos?displayName:displayName.substr(separator+3,31);
        return read(kBrowserCurrentIndex)==bare &&
            read(kBrowserCurrentCategoriesIndex)==plugin->browserCategoryText(program);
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
    check(host.header()==std::make_pair(0,std::string("Init")) &&
          host.header()==expected(plugin->currentProgram()),"initial native host title is Init");
    check(wait([&]{return localHeaderMatches(plugin->currentProgram());}),
          "the initial MAIN header shows the bare preset title and its category tags");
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
        const int program=plugin->getInt(kBrowserRows[size_t(row)])-1;
        effect.setParameter(&effect,plugin->hostParameter(load),plugin->getBool(load)?0.f:1.f);
        check(wait([&]{process();return plugin->currentProgram()==program;}),
              "the hosted selection commits through its display-thread edit");
    };
    const auto selectFromHost=[&](int program) {
        if(fileCatalogue) {
            auto chunk=factoryPresetReference(uint32_t(program));
            check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(chunk.size()),chunk.data(),0)==1,
                  "native header probe selects a factory preset through its portable reference");
        } else effect.dispatcher(&effect,effSetProgram,0,plugin->presetHostSlot(program),nullptr,0);
        process();
    };
    const auto beforeQueries=host.headerQueries.load();
    const auto browserRowCallbacks=[&] {
        unsigned result=0;
        for(const int index:kBrowserRows)result+=host.parameterCallbacks[size_t(index)].load();
        return result;
    };
    const auto originalRowCallbacks=browserRowCallbacks();
    plugin->deferHostUpdatesForTest(true);
    for(size_t i=0;i<rows.size();++i) {
        select(rows[i]);
        check(plugin->currentProgram()==programs[i] && plugin->getInt(kBrowserCurrentIndex)==programs[i] &&
              metadata()==expected(programs[i]),"every in-skin selection commits both native metadata opcodes and the local preset label");
    }
    check(host.headerQueries.load()==beforeQueries && host.header()==std::make_pair(0,std::string("Init")),
          "the cached header remains unchanged before the host queries it");
    plugin->deferHostUpdatesForTest(false);
    noRefresh(0,"committed in-skin presets do not invalidate the host display");
    host.queryHeader(&effect);
    check(host.headerQueries.load()==beforeQueries+1 && host.header()==expected(programs.back()),
          "the next host query receives the latest program index and title");
    check(wait([&]{return host.values[kBrowserCurrentIndex].load()==plugin->getNormalised(kBrowserCurrentIndex) &&
                          host.values[kBrowserCurrentCategoriesIndex].load()==plugin->hostParameterValue(kBrowserCurrentCategoriesIndex) &&
                          localHeaderMatches(programs.back());}),
          "the local cached title and category tags reach the same final browser selection");
    check(browserRowCallbacks()==originalRowCallbacks,
          "switching presets without browsing preserves the derived rows without resending them");
    select(rows.back());noRefresh(0,"reselecting the same native preset identity schedules no broad refresh");
    selectFromHost(programs.front());
    check(metadata()==expected(programs.front()),"host-originated program selection publishes its committed metadata");
    check(wait([&]{return localHeaderMatches(programs.front()) &&
                          host.values[kBrowserCurrentCategoriesIndex].load()==plugin->hostParameterValue(kBrowserCurrentCategoriesIndex);}),
          "the MAIN title and category tags also follow a host-originated preset change");
    noRefresh(0,"host-originated native program selection schedules no redundant broad refresh");
    check(browserRowCallbacks()==originalRowCallbacks,
          "the host's preset selector cannot trigger a redundant browser row refresh");
    const auto state=plugin->internalSaveState();
    select(rows[1]);
    check(plugin->currentProgram()==programs[1],"host cancellation probe first commits a distinct in-skin selection");
    selectFromHost(programs.front());
    noRefresh(0,"an in-skin selection followed by a host selection requests no broad refresh");
    select(rows[2]);
    check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(state.size()),const_cast<uint8_t*>(state.data()),0)==1,
          "native header probe restores an actual saved VST chunk");
    process();
    check(plugin->currentProgram()==programs.front() && metadata()==expected(programs.front()),
          "chunk restoration publishes the saved committed native program metadata");
    check(wait([&]{return localHeaderMatches(programs.front()) &&
                          host.values[kBrowserCurrentCategoriesIndex].load()==plugin->hostParameterValue(kBrowserCurrentCategoriesIndex);}),
          "chunk restoration derives the bare MAIN title and category tags from the saved preset identity");
    noRefresh(0,"an in-skin selection followed by a chunk restore requests no broad refresh");
    check(host.headerDuringRestore.load()==0 && host.audioCallbacks.load()==0,
          "native header callbacks run after restoration gates release and outside the audio thread");
    check(host.highParameterCallbacks.load()==0,"native preset operations deliver no parameter callback above the MPC limit");
    std::cout<<"PASS: native preset header "<<(fileCatalogue?"indexed XPL":"program")<<
        " metadata on the next host query, without a forced display refresh\n";
}

void testHostedPickerUndo() {
    struct UndoHost {
        struct Edit {
            int index=-1;
            int writes=0;
            float beforeValue=0,afterValue=0;
            std::vector<uint8_t> before,after;
        };
        static std::vector<uint8_t> snapshot(AEffect* effect) {
            void* bytes=nullptr;
            const auto size=effect->dispatcher(effect,effGetChunk,0,0,&bytes,0);
            check(bytes && size>16,"the MPC host receives a complete project snapshot");
            const auto* first=static_cast<const uint8_t*>(bytes);
            return {first,first+size};
        }
        static VstIntPtr callback(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr,void*,float value) {
            if(opcode==audioMasterGetTime)return 0;
            auto& host=*static_cast<UndoHost*>(effect->user);
            if(opcode==audioMasterBeginEdit) {
                check(index>=0 && index<effect->numParams && host.current.index<0,"an edit has one valid host handle");
                check(host.audioThread!=std::this_thread::get_id(),"picker edit callbacks stay off audio");
                host.current.index=index;
                host.current.beforeValue=effect->getParameter(effect,index);
                host.current.before=snapshot(effect);
            } else if(opcode==audioMasterAutomate && index==host.current.index) {
                ++host.current.writes;
                host.current.afterValue=value;
                effect->setParameter(effect,index,value);
            } else if(opcode==audioMasterAutomate && index==host.watchedParameter.load()) {
                host.duplicateWrites.fetch_add(1);
            } else if(opcode==audioMasterEndEdit) {
                check(index==host.current.index,"the host closes the same edit it began");
                host.current.after=snapshot(effect);
                const std::lock_guard<std::mutex> lock(host.mutex);
                host.edits.push_back(std::move(host.current));
                host.current={};
            } else if(opcode==audioMasterUpdateDisplay)host.rebuilds.fetch_add(1);
            return 1;
        }
        Edit current;
        std::mutex mutex;
        std::vector<Edit> edits;
        std::atomic<int> watchedParameter{-1},duplicateWrites{0};
        std::atomic<int> rebuilds{0};
        const std::thread::id audioThread=std::this_thread::get_id();
    } host;
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"picker history test uses the compact MPC profile");
    auto& plugin=*static_cast<Virion*>(effect->object);
    effect->user=&host;
    plugin.host_=&UndoHost::callback;
    plugin.setHostCallbackDurationForTest(std::chrono::nanoseconds(0));
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};
    float* outputs[]{left.data(),right.data()};
    const auto wait=[&](auto predicate) {
        for(int tick=0;tick<1500;++tick) {
            effect->processReplacing(effect,nullptr,outputs,32);
            if(predicate())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto write=[&](int canonical,float plain) {
        const int physical=plugin.hostParameter(canonical);
        check(physical>=0,"the picker control is exposed on MPC");
        effect->setParameter(effect,physical,plugin.param(canonical).toNormalised(plain));
    };
    const auto restore=[&](const auto& state) {
        check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(state.size()),
                                 const_cast<uint8_t*>(state.data()),0)==1,"a recorded history snapshot restores through the VST facade");
    };
    size_t observed=0;
    const auto nextEdit=[&](int canonical) {
        check(wait([&]{const std::lock_guard<std::mutex> lock(host.mutex);return host.edits.size()>observed;}),
              "the picker publishes a complete host edit");
        const std::lock_guard<std::mutex> lock(host.mutex);
        auto edit=host.edits[observed++];
        check(edit.index==plugin.hostParameter(canonical) && edit.writes==1 && edit.beforeValue!=edit.afterValue,
              "exactly one changed sound value is sent between BeginEdit and EndEdit");
        check(!effect->dispatcher(effect,effCanBeAutomated,edit.index,0,nullptr,0),
              "tracking a picker edit does not add an MPC automation target");
        return edit;
    };
    const auto watch=[&](int canonical) {
        const auto tick=plugin.visualWorkerTick();
        check(wait([&]{return plugin.visualWorkerTick()>=tick+12;}),"preceding readbacks settle before watching the next edit");
        host.duplicateWrites.store(0);
        host.watchedParameter.store(plugin.hostParameter(canonical));
    };
    const auto checkOnePublication=[&] {
        const auto tick=plugin.visualWorkerTick();
        check(wait([&]{return plugin.visualWorkerTick()>=tick+12;}),"the worker drains picker readbacks");
        check(host.duplicateWrites.load()==0,"the committed picker handle is not sent again outside its edit");
        host.watchedParameter.store(-1);
    };
    check(wait([&]{return plugin.visualsReady();}),"the host initializes the Virion editor");
    const int initial=plugin.currentProgram();
    const int cutoff=kFilterBaseCutoffParameters[0];
    write(cutoff,1750);
    const float edited=plugin.getNormalised(cutoff);
    watch(kBrowserCurrentIndex);
    write(kBrowserNextIndex,1);
    const auto next=nextEdit(kBrowserCurrentIndex);
    checkOnePublication();
    const int stepped=plugin.currentProgram();
    check(stepped!=initial,"Next selects a different preset");
    restore(next.before);
    check(wait([&]{return plugin.currentProgram()==initial && plugin.getNormalised(cutoff)==edited;}),
          "preset Undo restores the prior preset and its unsaved cutoff edit");
    restore(next.after);
    check(wait([&]{return plugin.currentProgram()==stepped;}),"preset Redo restores the selected preset");
    effect->setParameter(effect,next.index,next.beforeValue);
    check(wait([&]{return plugin.currentProgram()==initial;}),"a host that replays just the program handle can step back");
    effect->setParameter(effect,next.index,next.afterValue);
    check(wait([&]{return plugin.currentProgram()==stepped;}),"program handle replay can also step forward");
    write(kBrowserPreviousIndex,1);
    nextEdit(kBrowserCurrentIndex);
    check(plugin.currentProgram()==initial,"Previous uses the same single-edit path as Next");

    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return plugin.getBool(kUIBrowserOpenIndex) &&
                          plugin.getInt(kBrowserSelectionRowIndex)==1 && plugin.getInt(kBrowserRows[1])>0;}),
          "the browser opens on its active first row");
    const int selected=plugin.getInt(kBrowserRows[1])-1;
    write(kBrowserSelectRows[1],1);
    check(wait([&]{return plugin.getInt(kBrowserSelectionRowIndex)==2;}),"the second row is highlighted");
    watch(kBrowserCurrentIndex);
    write(kBrowserConfirmIndex,1);
    const auto list=nextEdit(kBrowserCurrentIndex);
    checkOnePublication();
    restore(list.before);
    check(wait([&]{return plugin.currentProgram()==initial && !plugin.getBool(kUIBrowserOpenIndex);}),
          "list selection Undo restores the previous preset with the picker closed");
    restore(list.after);
    check(wait([&]{return plugin.currentProgram()==selected;}),"list selection Redo restores the confirmed preset");
    effect->setParameter(effect,list.index,list.beforeValue);
    check(wait([&]{return plugin.currentProgram()==initial && !plugin.getBool(kUIBrowserOpenIndex);}),
          "list selection also handles scalar Undo");
    effect->setParameter(effect,list.index,list.afterValue);
    check(wait([&]{return plugin.currentProgram()==selected;}),"list selection also handles scalar Redo");

    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return plugin.getBool(kUIBrowserOpenIndex) &&
                          plugin.getInt(kBrowserSelectionRowIndex)==2 &&
                          plugin.getInt(kBrowserRows[0])-1==initial;}),
          "the preset list opens on the newly loaded patch");
    watch(kBrowserCurrentIndex);
    write(kBrowserLoads[0],1);
    const auto doubleTap=nextEdit(kBrowserCurrentIndex);
    checkOnePublication();
    check(plugin.currentProgram()==initial,"double tap selects the visible first preset");
    restore(doubleTap.before);
    check(wait([&]{return plugin.currentProgram()==selected && !plugin.getBool(kUIBrowserOpenIndex);}),
          "double-tap Undo restores the prior preset with the picker closed");
    restore(doubleTap.after);
    check(wait([&]{return plugin.currentProgram()==initial;}),"double-tap Redo restores the tapped preset");

    const auto& controls=kTIMatrixSlots[0];
    const auto& raw=kTIRawMatrixSlots[0];
    const std::array<std::pair<int,int>,2> routes{{{controls.source.input,raw.source},
                                                   {controls.destinations[0].input,raw.destinations[0]}}};
    for(const auto& route:routes) {
        const int target=route.first,canonical=route.second;
        plugin.set(canonical,0);
        check(wait([&]{return plugin.getInt(target)==0;}),"the Matrix selector starts at Off");
        const int open=kChoiceOpenForParameter[size_t(target)];
        write(open,1);
        check(wait([&]{return plugin.getBool(open) && plugin.getInt(kSharedChoiceRows[1])>0;}),
              "the Matrix list opens with another available option");
        write(kSharedChoiceCursor,1);
        watch(target);
        write(kSharedChoiceConfirm,1);
        const auto choice=nextEdit(target);
        checkOnePublication();
        const int after=plugin.getInt(canonical);
        check(after!=0,"the picker writes the actual TI route");
        restore(choice.before);
        check(wait([&]{return plugin.getInt(canonical)==0;}),"Matrix Undo restores the raw route from before confirmation");
        restore(choice.after);
        check(wait([&]{return plugin.getInt(canonical)==after;}),"Matrix Redo restores the raw selected route");
        effect->setParameter(effect,choice.index,choice.beforeValue);
        check(wait([&]{return plugin.getInt(canonical)==0;}),"Matrix scalar Undo reaches the raw route too");
        effect->setParameter(effect,choice.index,choice.afterValue);
        check(wait([&]{return plugin.getInt(canonical)==after;}),"Matrix scalar Redo reaches the raw route too");
    }
    const auto settled=plugin.visualWorkerTick()+4;
    check(wait([&]{return plugin.visualWorkerTick()>=settled;}),"host replay notifications settle");
    {const std::lock_guard<std::mutex> lock(host.mutex);
        check(host.edits.size()==observed && observed==6 && host.rebuilds.load()==0,
              "replay and picker browsing create neither new undo entries nor global Q-Link refreshes");}
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: MPC preset and Matrix pickers send one edit each; simulated Undo and Redo restore presets and TI routes\n";
}

void testPatchCategoryReadouts() {
    CachedHost host;
    AEffect effect{};effect.user=&host;effect.dispatcher=&virionDispatcher;
    effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;
    auto plugin=std::make_unique<Virion>(true,false);
    effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->prepare(48000,32);
    VirionPresetLibrary library;library.load();
    const auto display=[&](int index) {
        const int physical=plugin->hostParameter(index);
        check(physical>=0 && !effect.dispatcher(&effect,effCanBeAutomated,physical,0,nullptr,0),
              "patch category readouts are excluded from automation");
        char text[32]{};
        effect.dispatcher(&effect,effGetParamDisplay,physical,0,text,0);
        return std::string(text);
    };
    const auto verify=[&](int program) {
        plugin->setProgram(program);
        const auto& entry=library.entries[size_t(program)];
        check(display(kBrowserCurrentCategoriesIndex)==VirionPresetLibrary::categoryText(entry),
              "MAIN uses the loaded patch categories");
        for(size_t slot=0;slot<entry.categories.size();++slot) {
            const auto code=entry.categories[slot];
            const auto& names=VirionPresetLibrary::categoryNames;
            check(display(kPresetCategoryEditorSlots[slot])==names[code<names.size()?code:0],
                  "Settings shows each category in its original slot");
        }
    };
    verify(plugin->currentProgram());
    const auto dual=std::find_if(library.entries.begin(),library.entries.end(),[](const auto& entry) {
        return entry.categories[0] && entry.categories[1] && entry.categories[0]!=entry.categories[1];
    });
    check(dual!=library.entries.end(),"the factory fixture has a patch with two distinct categories");
    const int program=int(dual-library.entries.begin());
    verify(program);
    // A former Manage Categories command must not open a panel, even in a
    // host profile that still exposes its numeric slot.
    const int command=plugin->hostParameter(kPresetCategoryEditorCommand);
    check(command>=0,"the retired editor keeps its prior host slot");
    effect.setParameter(&effect,command,plugin->param(kPresetCategoryEditorCommand).toNormalised(3.f));
    check(effect.getParameter(&effect,command)==0.f &&
          effect.getParameter(&effect,plugin->hostParameter(kSettingsViewIndex))==0.f,
          "writes to the retired category editor are inert");
    verify(program);
    std::cout<<"PASS: patch-owned category readouts and inert Settings category commands\n";
}

void testSoftKnobDestinationPicker() {
    CachedHost host;
    AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    effect.object=plugin.get();effect.getParameter=&virionGetParameter;
    effect.setParameter=&virionSetParameter;effect.dispatcher=&virionDispatcher;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->prepare(48000,32);
    const auto write=[&](int index,float plain) {
        const int physical=plugin->hostParameter(index);
        check(physical>=0,"the destination picker control is in the host map");
        virionSetParameter(&effect,physical,plugin->param(index).toNormalised(plain));
    };
    const auto key=[&](int code) {write(kSoftDestinationPickerCommand,float(code));};
    std::array<float,32> left{},right{};
    float* outputs[]{left.data(),right.data()};
    mpc::ProcessContext ctx;
    ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=32;ctx.sampleRate=48000;
    const auto wait=[&](auto done) {
        for(int tick=0;tick<1200;++tick) {
            plugin->process(ctx);
            if(done())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto mode=[&](int state) {return plugin->getInt(kSoftDestinationPickerMode)==state;};
    const auto cursor=[&]{return plugin->getInt(kSoftDestinationPickerCursor);};
    const auto count=[&]{return plugin->getInt(kSoftDestinationPickerCount);};
    const auto token=[&](size_t row){return plugin->getInt(kSoftDestinationPickerRows[row]);};
    const auto confirm=[&]{write(kSoftDestinationPickerConfirm,1);};
    const auto tap=[&](size_t row){write(kBrowserSelectRows[row],1);};
    const auto doubleTap=[&](size_t row){write(kBrowserLoads[row],1);};
    const auto presented=[&](size_t row) {
        const int index=kSoftDestinationPickerRows[row];
        return host.parameterNotifications[size_t(index)].load()>0 &&
            host.values[size_t(index)].load()==plugin->getNormalised(index);
    };
    const auto eachControl=[](auto checkControl) {
        for(int index=kSoftDestinationPickerCommand;index<=kSoftDestinationPickerMode;++index)checkControl(index);
        for(const int index:{kSoftDestinationPickerCursor,kSoftDestinationPickerConfirm,kSoftDestinationPickerCount})checkControl(index);
    };
    eachControl([&](int index) {
        check(!virionDispatcher(&effect,effCanBeAutomated,plugin->hostParameter(index),0,nullptr,0),
              "destination picker controls are not automatable");
    });
    plugin->set(kTISoftDestinationParameters[0],81);
    plugin->set(kTISoftDestinationParameters[1],0);
    plugin->set(kTISoftDestinationParameters[2],0);
    key(1);
    check(wait([&]{return mode(1) && count()==128 && cursor()>6 && token(6)==210 && presented(6);}),
          "opening scrolls to and highlights the Soft Knob's existing Punch Intensity destination");
    key(4);
    for(unsigned char letter:std::string("oSc 2 InTeR"))key(letter);
    check(mode(2) && plugin->displayText(kSoftDestinationPickerSearchText)=="oSc 2 InTeR",
          "the on-screen keyboard writes the destination search text");
    confirm();tap(0);doubleTap(0);
    check(mode(2) && plugin->getInt(kTISoftDestinationParameters[0])==81,
          "Select and row taps cannot commit a destination while the search keyboard is open");
    key(13);
    check(wait([&]{return mode(1) && count()==1 && cursor()==0 && token(0)==255 && token(1)==0 && presented(0);}),
          "case-insensitive search shows and highlights the original Osc 2 Interpolation destination code");
    check(plugin->getInt(kTISoftDestinationParameters[0])==81,"searching does not apply a destination");
    tap(0);
    check(mode(1) && plugin->getInt(kTISoftDestinationParameters[0])==81,
          "the first touch stages even a result that already has the highlight");
    confirm();
    check(wait([&]{return mode(0) && plugin->getInt(kTISoftDestinationParameters[0])==126;}) &&
          plugin->getInt(kTISoftDestinationParameters[1])==0,
          "Select confirms the staged result for the intended Soft Knob");

    key(2);
    check(wait([&]{return mode(1) && count()==128 && cursor()==0 && token(0)==129 && presented(0) && presented(1);}),
          "opening another Soft Knob starts with fresh search and highlights Off");
    plugin->deferHostUpdatesForTest(true);
    write(kSoftDestinationPickerScroll,0);
    check(cursor()==121 && token(0)>128 && token(0)!=129 && !presented(0) && !presented(1),
          "scrolling reaches the last viewport and moves selection to its first visible row");
    tap(1);doubleTap(1);
    check(mode(1) && cursor()==121 && plugin->getInt(kTISoftDestinationParameters[1])==0,
          "stale single and double taps cannot stage or assign a row the screen has yet to receive");
    plugin->deferHostUpdatesForTest(false);
    check(wait([&]{return presented(0) && presented(1);}),"the host receives the scrolled destination rows");
    tap(0);tap(0);
    check(mode(1) && plugin->getInt(kTISoftDestinationParameters[1])==0,
          "repeated single taps on a delivered row stage without committing");
    const int rowBeforeHighlight=token(1);
    check(rowBeforeHighlight>0 && rowBeforeHighlight<=128,"the next delivered destination is initially unhighlighted");
    plugin->deferHostUpdatesForTest(true);
    tap(1);
    check(mode(1) && cursor()==122 && token(1)==rowBeforeHighlight+128 && !presented(1) &&
          plugin->getInt(kTISoftDestinationParameters[1])==0,
          "the first tap stages a different row while the highlight callback remains deferred");
    doubleTap(1);
    plugin->deferHostUpdatesForTest(false);
    const int destination=rowBeforeHighlight-1;
    check(wait([&]{return mode(0) && plugin->getInt(kTISoftDestinationParameters[1])==int(destination);}),
          "a native double tap accepts the still-delivered row identity despite a deferred highlight");

    key(3);
    check(wait([&]{return mode(1) && count()==128 && token(0)==129;}),"wheel test opens on Off in the third picker");
    write(kSoftDestinationPickerCount,1);
    check(count()==128,"writing the count readout cannot change the available destinations");
    const int wheel=plugin->hostParameter(kSoftDestinationPickerCursor);
    const int enter=plugin->hostParameter(kSoftDestinationPickerConfirm);
    VstParameterProperties wheelProperties{};
    constexpr int stepFlags=kVstParameterUsesIntegerMinMax|kVstParameterUsesIntStep;
    check(wheel>=0 && enter>=0 && wheel!=plugin->hostParameter(kPresetCategoryEditorSelectionRow) &&
          enter!=plugin->hostParameter(kPresetCategoryEditorConfirm) &&
          effect.dispatcher(&effect,effGetParameterProperties,wheel,0,&wheelProperties,0)==1 &&
          (wheelProperties.flags&stepFlags)==stepFlags && wheelProperties.minInteger==0 &&
          wheelProperties.maxInteger==127 && wheelProperties.stepInteger==1,
          "the destination list exposes its own 128 wheel detents and confirmation control");
    const auto turn=[&](int delta) {
        const int previous=int(std::lround(127.f*effect.getParameter(&effect,wheel)));
        const int next=std::clamp(previous+delta,0,127);
        effect.setParameter(&effect,wheel,float(next)/127.f);
        check(cursor()==next,"each wheel detent advances the Soft Knob destination cursor");
    };
    for(int rank=1;rank<=10;++rank)turn(1);
    check(wait([&]{return cursor()==10 && token(6)>128 && presented(6) &&
                          plugin->getNormalised(kSoftDestinationPickerScroll)<1.f;}),
          "consecutive wheel turns scroll the viewport past the original seven rows");
    turn(-1);
    check(wait([&]{return cursor()==9 && token(5)>128 && presented(5);}),
          "turning the wheel back moves the highlight without changing the assignment");
    write(kSoftDestinationPickerCursor,127);
    check(wait([&]{return cursor()==127 && token(6)>128 && presented(6) &&
                          plugin->getNormalised(kSoftDestinationPickerScroll)==0;}),
          "wheel focus crosses viewports and reveals the final result and scrollbar position");
    const int wheelDestination=token(6)-129;
    check(plugin->getInt(kTISoftDestinationParameters[2])==0,"wheel browsing stages without applying the destination");
    confirm();
    check(wait([&]{return mode(0) && count()==0 && cursor()==0 &&
                          plugin->getInt(kTISoftDestinationParameters[2])==wheelDestination;}),
          "wheel push confirms only the focused destination and clears the transient readouts");

    key(3);key(4);key('X');key(5);
    check(mode(0) && plugin->displayText(kSoftDestinationPickerSearchText)=="Search destinations...",
          "closing search discards it");
    key(3);key(4);key('Z');
    const auto chunk=plugin->internalSaveState();
    eachControl([&](int index) {
        const auto& id=plugin->param(index).id;
        check(std::search(chunk.begin(),chunk.end(),id.begin(),id.end())==chunk.end(),
              "search, scroll, cursor, confirmation, count and rows are absent from saved state");
    });
    plugin->setProgram(1);
    check(wait([&]{return mode(0);}),"recalling a preset closes the destination editor");
    key(1);
    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return mode(0) && plugin->getBool(kUIBrowserOpenIndex) &&
                          plugin->getInt(kBrowserRows[0])>0;}),
          "opening MAIN presets releases the Settings picker and the shared row actions");
    size_t different=0;
    while(different<kBrowserSelectRows.size() &&
          (plugin->getInt(kBrowserRows[different])<=0 ||
           plugin->getInt(kBrowserRows[different])==plugin->currentProgram()+1))++different;
    check(different<kBrowserSelectRows.size(),"MAIN shows another preset to select");
    const int nextProgram=plugin->getInt(kBrowserRows[different])-1;
    tap(different);
    doubleTap(different);
    check(wait([&]{return plugin->currentProgram()==nextProgram;}),
          "the borrowed double-tap action returns to MAIN preset selection");
    write(kUIBrowserOpenIndex,1);
    key(1);
    check(mode(1) && !plugin->getBool(kUIBrowserOpenIndex),
          "opening the Soft Knob picker releases a previously open MAIN browser");
    key(5);
    const int scroll=plugin->hostParameter(kSoftDestinationPickerScroll);
    const auto scrollReadback=[&]{return virionGetParameter(&effect,scroll);};
    const auto savedClosed=plugin->internalSaveState();
    const auto openAtTail=[&] {
        key(3);
        write(kSoftDestinationPickerScroll,0);
        check(mode(1) && scrollReadback()==0,"an open destination picker reports the live scrollbar position");
    };
    openAtTail();
    plugin->reset();
    check(mode(0) && count()==0 && cursor()==0 && scrollReadback()==1,
          "reset closes the picker and clears its focus and scrollbar readbacks");
    openAtTail();
    check(plugin->internalLoadState(savedClosed.data(),savedClosed.size()),"closed destination project state reloads");
    plugin->reset();
    check(mode(0) && scrollReadback()==1,"recalled projects show the default scroll readback without saving transient picker state");
    std::cout<<"PASS: Soft Knob destination search, scrollbar, wheel, double tap and Select, stale rows and transient state\n";
}

void testSoftKnobSettings() {
    auto plugin=std::make_unique<Virion>(true,false);
    AEffect effect{};effect.object=plugin.get();
    plugin->prepare(48000,128);plugin->set(kEngineThreadIndex,0);
    const auto name=[&](int slot) {
        std::string text;
        check(plugin->formatValue(kSoftKnobNameEditors[size_t(slot)],0,text),"name editor formats text");
        return text;
    };
    const auto rename=[&](int slot,const char* text) {
        return virionDispatcher(&effect,effString2Parameter,plugin->hostParameter(kSoftKnobNameEditors[size_t(slot)]),
                                0,const_cast<char*>(text),0);
    };
    plugin->set(kTIRawMatrixEnabledIndex,0);
    plugin->set(kMatrixModeIndex,float(virion::MatrixMode::automatic));
    const int nativeMatrixAmount=indexOf(*plugin,"matrix0.target0.amount");
    plugin->set(nativeMatrixAmount,1.25f);
    plugin->set(kTISoftDestinationParameters[0],81);
    check(plugin->getBool(kTIRawMatrixEnabledIndex),"a Settings assignment enables the TI controls without a matrix slot");
    check(plugin->hostParameter(nativeMatrixAmount)<0 &&
          plugin->getInt(kMatrixModeIndex)==int(virion::MatrixMode::automatic) &&
          std::abs(plugin->get(nativeMatrixAmount)-1.25f)<1e-4f,
          "assigning a Soft Knob preserves hidden legacy data without switching the TI editor");
    const auto importedLabel=plugin->getInt(kTISoftNameParameters[0]);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    const auto renamed=rename(0,"007 Punch");
    allocation_probe::trackAllocations=false;
    check(renamed==1 && !allocation_probe::allocations,"native keyboard text commit is bounded and allocation-free");
    check(name(0)=="007 Punch","text beginning with digits remains a name");
    check(plugin->getInt(kTISoftNameParameters[0])==importedLabel,"custom names retain the imported TI label byte");
    check(rename(1,"Filter warmth")==1 && rename(2,"Space / Width")==1,"all three names can be edited");
    char caption[32]{};
    virionDispatcher(&effect,effGetParamName,plugin->hostParameter(virion_ti_soft::knob(0)),0,caption,0);
    check(std::string(caption)==(plugin->sortedHostParameters()?"Main / Soft Knob 1":"Soft Knob 1"),"Project Q-Link list names the Soft Knob explicitly");
    virionDispatcher(&effect,effGetParamDisplay,plugin->hostParameter(virion_ti_soft::caption(0)),0,caption,0);
    check(std::string(caption)=="007 Punch","MAIN retains the custom name independently of the host list");
    const auto saved=plugin->internalSaveState();
    check(rename(0,"Changed")==1 && plugin->internalLoadState(saved.data(),saved.size()),"custom-name project state reloads");
    check(name(0)=="007 Punch" && name(1)=="Filter warmth" && name(2)=="Space / Width","all three names survive project recall");
    const auto& portable=plugin->savePresetState();
    const std::vector<uint8_t> preset(portable.begin(),portable.end());
    check(rename(1,"Changed again")==1 && plugin->internalLoadState(preset.data(),preset.size(),false),"named preset state reloads");
    check(name(1)=="Filter warmth","custom names survive preset recall");
    const std::string boundary=std::string(30,'A')+"\xc3\xa9";
    check(rename(0,boundary.c_str())==1 && name(0)==std::string(30,'A'),"31-byte limit never splits a UTF-8 character");
    check(rename(0,"Caf\xc3\xa9")==1 && name(0)=="Caf\xc3\xa9","native names retain UTF-8 text");
    check(rename(0,"bad\nname")==0 && name(0)=="Caf\xc3\xa9","invalid control characters do not overwrite the current name");
    check(rename(0,"\xc0\xaf")==0,"malformed UTF-8 is rejected");
    plugin->setProgram(0);
    for(const auto& bytes:kSoftKnobNameWords)for(const int index:bytes)
        check(plugin->getNormalised(index)==0,"factory program selection clears prior custom names");
    check(rename(0,"Temporary")==1,"old-state fixture starts with a custom name");
    const int oldCount=kSoftKnobNameEditors[0]-4;
    const auto old=parameterPrefixState(*plugin,oldCount);
    check(plugin->internalLoadState(old.data(),old.size()),"older chunks without custom-name metadata load");
    for(const auto& bytes:kSoftKnobNameWords)for(const int index:bytes)
        check(plugin->getNormalised(index)==0,"an older chunk does not inherit the previous patch's name");
    check(rename(0,"")==1,"an empty name restores automatic labelling");

    const int command=plugin->hostParameter(kSoftKnobNameCommandIndex);
    const int draft=plugin->hostParameter(kSoftKnobNameDraftIndex);
    check(command>=0 && draft>=0 && command!=draft,"the Settings keyboard has both compact host bindings");
    for(const int index:{command,draft})
        check(!virionDispatcher(&effect,effCanBeAutomated,index,0,nullptr,0),"the Settings keyboard cannot be automated");
    const auto key=[&](int code) {
        virionSetParameter(&effect,command,plugin->param(kSoftKnobNameCommandIndex).toNormalised(float(code)));
        check(virionGetParameter(&effect,command)==0.f,"each keyboard command resets for the next key");
    };
    const auto draftText=[&] {
        char text[32]{};
        virionDispatcher(&effect,effGetParamDisplay,draft,0,text,0);
        return std::string(text);
    };
    const auto keyboardOpen=[&]{return virionGetParameter(&effect,draft)>=.5f;};
    plugin->set(kTISoftNameParameters[0],0);
    plugin->set(kTISoftDestinationParameters[0],27);
    plugin->set(kTISoftDelayTypeIndex,1);
    const auto autoName=name(0);
    const auto search=plugin->displayText(kBrowserSearchTextIndex);
    const auto program=plugin->currentProgram();
    key(1);
    check(keyboardOpen() && autoName=="Tape Clocked Delay" && draftText()==autoName,
          "an automatic effect caption, including its suffix, prefills the rename draft");
    key(13);
    check(!keyboardOpen() && name(0)==autoName &&
          std::all_of(kSoftKnobNameWords[0].begin(),kSoftKnobNameWords[0].end(),
                      [&](int index){return plugin->getNormalised(index)==0.f;}),
          "saving an untouched draft preserves the automatic name instead of creating a custom one");
    plugin->set(kTISoftDelayTypeIndex,3);
    const auto updatedName=name(0);
    key(1);
    check(keyboardOpen() && updatedName=="Tape Doppler Delay" && draftText()==updatedName,
          "renaming again prefills the current caption after its effect type changes");
    const float revision=virionGetParameter(&effect,draft);
    key(127);key('A');key('A');key(32);key('1');key(8);key('!');
    check(draftText()=="AA !" && std::abs(virionGetParameter(&effect,draft)-revision)>.1f && name(0)==updatedName,
          "the keyboard handles repeated keys, spaces, symbols and editing in a live unsaved draft");
    key(13);
    check(!keyboardOpen() && name(0)=="AA !" && plugin->currentProgram()==program &&
          plugin->displayText(kBrowserSearchTextIndex)==search,"Save renames only the selected knob without editing the browser");
    virionSetParameter(&effect,draft,1.f);
    check(!keyboardOpen(),"a host echo of the draft readout cannot reopen the keyboard");
    key('A');key(13);
    check(name(0)=="AA !","typing and saving while closed does not edit any knob");

    const auto secondAutoName=name(1);
    check(rename(1,"Caf\xc3\xa9")==1,"reuse an existing UTF-8 label");
    key(2);
    check(draftText()=="Caf\xc3\xa9","an existing custom name is loaded into the draft");
    key(8);
    check(draftText()=="Caf","Backspace deletes a complete UTF-8 character");
    key(127);key('Z');key(27);
    check(!keyboardOpen() && name(1)=="Caf\xc3\xa9","Cancel preserves the saved name");
    key(2);key(127);key(13);
    check(!keyboardOpen() && name(1)==secondAutoName,"Clear and Save restore the automatic label");

    const std::string fullUtf8Name=std::string(29,'B')+"\xc3\xa9";
    check(rename(2,fullUtf8Name.c_str())==1,"store a custom name ending with UTF-8 at the ABI limit");
    key(3);
    key('X');
    check(draftText()==fullUtf8Name,"prefill retains a whole UTF-8 character at the 31-byte limit");
    key(127);
    for(int i=0;i<36;++i)key('X');
    check(draftText()==std::string(31,'X'),"the draft fits the MPC's 31-byte text display");
    key(13);
    check(name(2)==std::string(31,'X') && name(0)=="AA !","the third knob accepts a full-length name independently");
    // Let the display worker publish the committed names and their readouts
    // before comparing chunks across an unrelated, unsaved draft.
    const auto renameTick=plugin->visualWorkerTick();
    for(int retry=0;retry<400 && plugin->visualWorkerTick()<renameTick+2;++retry)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(plugin->visualWorkerTick()>=renameTick+2,"committed Soft Knob labels have reached the display worker");
    const auto savedKeyboardNames=plugin->internalSaveState();
    key(1);key(127);key('N');
    check(plugin->internalSaveState()==savedKeyboardNames,"open drafts and keyboard commands never enter saved state");
    check(plugin->internalLoadState(savedKeyboardNames.data(),savedKeyboardNames.size()) && !keyboardOpen(),
          "state recall discards the unsaved draft");
    key(13);
    check(name(0)=="AA !" && name(2)==std::string(31,'X'),"recall preserves only the saved custom names");
    key(2);key('Y');plugin->reset();key(13);
    check(!keyboardOpen() && name(1)!="Y","a reset invalidates an uncommitted rename");
    key(3);key(127);key('Q');plugin->setProgram(1);key(13);
    check(!keyboardOpen() && name(2)!="Q","changing presets cannot transfer an open draft to a new preset");
    std::cout<<"PASS: Soft Knob assignments, text callback, compact keyboard drafts, UTF-8 edits, cancel/save and preset/project recall\n";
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
            effect.dispatcher(&effect,effSetProgram,0,plugin->presetHostSlot(program),nullptr,0);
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
    for(const auto& route:std::array<std::pair<unsigned,const char*>,18>{{
            {42,"resonanceQ"},{82,"ringModLevel"},{89,"oscillator3Level"},
            {39,"tiModulation.filterFmDepth"},{65,"tiModulation.velocityFmDepth"},{81,"tiModulation.punch"},
            {48,"tiModulation.lfo0.contour"},{49,"tiModulation.lfo1Depth0"},
            {53,"tiModulation.lfo1Depth4"},{58,"tiModulation.lfo2Depth3"},
            {60,"tiModulation.lfo3Rate"},{61,"tiModulation.lfo2.amount"},
            {92,"tiModulation.lfo0.amount"},{93,"tiModulation.lfo1.amount"},
            {105,"arpeggiator.mode"},{118,"effects.reverbMix"},
            {85,"effects.characterAmount"},{86,"effects.characterTuneHz"}}})
        check(kTISoftSoundTargets[route.first]==indexOf(*plugin,route.second),
              "direct Soft Knob targets use the TI destination ordinals");
    check(matrixMixEffect(101)==MixEffect::none && matrixMixEffect(102)==MixEffect::phaser,
          "Phaser Mix captions use the matrix destination ordinal");
    const int delay=indexOf(*plugin,"effects.delayMix");
    load("Squashy");
    check(wait([&]{return host.values[enabled(1)].load()==1.f && host.parameterCallbacks[readout(1)].load()>0;}) &&
          text(knob(1),effGetParamName)=="Soft Knob 2" && text(caption(1),effGetParamDisplay)=="Simple Delay",
          "stable Soft Knob host name accompanies the selected delay caption");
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
          text(knob(1),effGetParamName)=="Soft Knob 2",
          "old chunk mechanism restores canonical sound values and reprojects the TI assignment");
    const unsigned captionCallbacks=host.parameterCallbacks[caption(1)].load();
    plugin->set(kTISoftDelayTypeIndex,3.f);
    process();
    check(wait([&]{return host.parameterCallbacks[caption(1)].load()>captionCallbacks &&
                          text(knob(1),effGetParamName)=="Soft Knob 2" &&
                          text(caption(1),effGetParamDisplay)=="Tape Doppler Delay";}),
          "an effect-type edit refreshes the screen caption while preserving the host name");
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
    check(text(knob(1),effGetParamName)=="Soft Knob 2" && text(caption(1),effGetParamDisplay)=="Mix",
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
    std::ifstream oscillatorResource(mpc::contentPath("ti2-oscillators.tables"));
    const auto oscillatorTables=std::make_unique<virion::ti2::OscillatorTables>();
    const bool nativeTables=plugin->nativeOscillatorsReady() && oscillatorResource &&
        virion::ti2::loadOscillatorTables(oscillatorResource,*oscillatorTables);
    const bool nativeCrossSync=nativeTables && oscillatorTables->hasPitchWarp;
    std::ifstream waveResource(mpc::contentPath("ti2-waves.t2w"));
    const auto waveLibrary=std::make_unique<virion::ti2::WaveLibrary>();
    const bool nativeWave=nativeTables && waveResource &&
        virion::ti2::loadWaveLibrary(waveResource,*waveLibrary) && waveLibrary->has(1);
    const auto fmUnavailable=[&]{return host.values[enabled(2)].load()==0.f &&
        text(readout(2),effGetParamDisplay)=="Unavailable";};
    const auto checkNativeFm=[&](bool available,unsigned previous,const char* caption,int depth,float gesture) {
        const int before=plugin->getInt(depth);
        if(available) {
            check(waitForAssignment(2,previous,caption,depth) && before<0 &&
                  text(readout(2),effGetParamDisplay)==std::to_string(before),
                  "native oscillator Soft Knob exposes its signed FM depth");
            edit(2,gesture);
            check(plugin->get(depth)==plugin->param(depth).toPlain(gesture),
                  "native oscillator Soft Knob writes its canonical FM depth");
        } else {
            check(wait(fmUnavailable),"FM Soft Knob is unavailable without the active native receiver");
            edit(2,gesture);
            check(plugin->getInt(depth)==before,"an unavailable FM Soft Knob leaves the depth alone");
        }
    };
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
    check(wait(fmUnavailable),
          "the FM Soft Knob disables when the source switches to external audio");
    prior=host.parameterCallbacks[readout(2)].load();
    plugin->set(kOscillatorTypeParameters[1],1.f);
    process();
    check(plugin->getInt(kTISoftClassicFMModeIndex)==4,"OSC2 HyperSaw retains the Classic FM selector");
    checkNativeFm(nativeCrossSync,prior,"Sharpen",filterFmDepth,.875f);
    prior=host.parameterCallbacks[readout(2)].load();
    load("Tech   UXS");
    const int velocityFmDepth=indexOf(*plugin,"tiModulation.velocityFmDepth");
    check(waitForAssignment(2,prior,"FM",velocityFmDepth) && plugin->getInt(velocityFmDepth)==-64,
          "the Classic Soft Knob retains the preset's negative velocity FM depth");
    edit(2,.75f);
    check(plugin->get(velocityFmDepth)==plugin->param(velocityFmDepth).toPlain(.75f),
          "the Classic Soft Knob updates the velocity FM depth");
    prior=host.parameterCallbacks[readout(2)].load();
    plugin->set(velocityFmDepth,-27.f);
    plugin->set(kOscillatorSyncIndex,0.f);
    plugin->set(kTI2WavePhaseIndex,0.f);
    plugin->set(kOscillatorTypeParameters[0],1.f);
    plugin->set(kOscillatorTypeParameters[1],2.f);
    plugin->set(kWavetableIdParameters[1],1.f);
    process();
    checkNativeFm(nativeWave,prior,"FM",velocityFmDepth,.625f);
    prior=host.parameterCallbacks[readout(2)].load();
    plugin->set(velocityFmDepth,-29.f);
    plugin->set(kOscillatorSyncIndex,1.f);
    process();
    checkNativeFm(nativeCrossSync,prior,"FM",velocityFmDepth,.625f);
    prior=host.parameterCallbacks[readout(2)].load();
    plugin->set(velocityFmDepth,-28.f);
    plugin->set(kOscillatorTypeParameters[1],0.f);
    process();
    checkNativeFm(nativeCrossSync,prior,"FM",velocityFmDepth,.625f);
    plugin->set(kOscillatorSyncIndex,0.f);
    plugin->set(kOscillatorTypeParameters[0],0.f);
    for(int type=2;type<=7;++type) {
        const int depth=type%2?velocityFmDepth:filterFmDepth;
        prior=host.parameterCallbacks[readout(2)].load();
        plugin->set(kTISoftDestinationParameters[2],type%2?65.f:39.f);
        plugin->set(depth,float(-28-type));
        plugin->set(kTI2WavePhaseIndex,type==2?1.f:0.f);
        plugin->set(kOscillatorTypeParameters[1],float(type));
        process();
        check(plugin->getInt(kOscillatorTypeParameters[1])==type,"the test selected the requested Wavetable-family type");
        checkNativeFm(nativeWave && (type<4 || oscillatorTables->hasGrain),prior,"FM",depth,.75f);
    }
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

void testGroupedHostParameterNames(AEffect& effect,Virion& plugin) {
    constexpr std::pair<const char*,const char*> controls[]={
        {"pan","Patch Pan"},
        {"cutoffHz","Filter 1 Cutoff"},{"resonanceQ","Filter 1 Res"},
        {"filter1Mode","Filter 1 Mode"},{"filter1EnvelopePositive","Filter 1 Envelope Polarity"},
        {"cutoff2Hz","Filter 2 Cutoff"},{"resonance2Q","Filter 2 Res"},
        {"filter2Mode","Filter 2 Mode"},{"filter2VelocityResonance","Filter 2 Velocity to Res"},
        {"filterRouting","Filter Routing"},{"filterBalance","Filter Balance"},
        {"filterCutoffLink","Filter Cutoff Link"},{"filter1.graph.offset","Filter 2 Linked Offset"},
        {"filterKeytrackBase","Filter Key Tracking Base"},{"filterSaturation","Saturation Curve"},
        {"ui.filter.settings","Filter Settings"},
        {"wavetable0.position","Osc 1 Wavetable Position"},{"classic0.keyFollow","Osc 1 Classic Key Follow"},
        {"wavetable1.sharpness","Osc 2 Wavetable Interpolation"},{"detuneCents","Osc 2 Detune"},
        {"oscillator3Mode","Osc 3 Mode"},{"oscillator3Semitones","Osc 3 Semitones"},
        {"oscillatorMix","Osc Mixer 1/2 Balance"},{"oscillator3Level","Osc Mixer 3 Volume"},
        {"tiModulation.portamento","Osc Portamento / Glide"},{"tiModulation.filterOsc2PitchDepth","Osc Filter Env to Pitch"},
        {"source1.wavetable.fmMode","Osc FM Wavetable Mode"},{"hyper1.sync","Osc FM X-Sync"},
        {"unisonStereoSpread","Osc Unison Pan Spread"},{"tiModulation.noiseColor","Osc Noise Color"},
        {"tiModulation.punch","Osc Punch Intensity"},
        {"lfo0.waveform","LFO 1 Waveform"},{"lfo0.rateHz","LFO 1 Rate Hz"},
        {"lfo0.tempoSync","LFO 1 Tempo Sync"},{"lfo0.beatsPerCycle","LFO 1 Beats per Cycle"},
        {"lfo1.waveform","LFO 2 Waveform"},{"lfo1.rateHz","LFO 2 Rate Hz"},
        {"lfo1.tempoSync","LFO 2 Tempo Sync"},{"lfo1.beatsPerCycle","LFO 2 Beats per Cycle"},
        {"ui.lfo0.waveform","LFO 1 Waveform"},{"ui.lfo1.waveform","LFO 2 Waveform"},
        {"effects.expanded","FX Expanded"},{"ui.fx.details","FX Details"},
        {"effects.drive","FX Distortion Drive"},{"effects.characterAmount","FX Character Amount"},
        {"effects.frequencyShiftHz","FX Filter Bank Frequency Shift"},
        {"effects.combNote","FX Filter Bank Comb Note"},{"effects.vowelMorph","FX Filter Bank Vowel Morph"},
        {"effects.eqMidFrequencyHz","FX EQ Mid Frequency"},{"effects.chorusMix","FX Chorus Mix"},
        {"effects.phaserMix","FX Phaser Mix"},{"effects.tapeRatio","FX Delay Tape Ratio"},
        {"effects.tapeLeftClock","FX Delay Tape Left Clock"},{"effects.tapeRightClock","FX Delay Tape Right Clock"},
        {"effects.reverbMix","FX Reverb Mix"},{"effects.atomizerEnabled","FX Atomizer Enabled"},
        {"arpeggiator.mode","Arp mode"},{"arpeggiator.pattern","Arp pattern"},
        {"arpStep0.length","Arp Step 01 length"},{"arpStep0.enabled","Arp Step 01 enabled"},
        {"arpStep31.velocity","Arp Step 32 velocity"},{"ui.arp.velocity.31","Arp Step 32 Velocity"},
        {"ui.choice.arpeggiator.mode.open","Arp Mode Open"},
        {"ui.choice.arpeggiator.pattern.confirm","Arp Pattern Confirm"},
    };
    for(const auto& [id,expectedName]:controls) {
        const int physical=plugin.hostParameter(indexOf(plugin,id));
        check(physical>=0,"a named control has a host binding");
        char name[64]{};
        effect.dispatcher(&effect,effGetParamName,physical,0,name,0);
        check(std::string_view(name)==expectedName,"the host presents the control with its group prefix");
        VstParameterProperties properties{};
        check(effect.dispatcher(&effect,effGetParameterProperties,physical,0,&properties,0)==1 &&
              std::string_view(properties.label)==expectedName,
              "the host reports the same group prefix in parameter properties");
    }
    check(plugin.param(indexOf(plugin,"effects.delayType")).name=="Delay Type" &&
          plugin.param(indexOf(plugin,"effects.frequencyShiftHz")).name=="Frequency Shift Hz",
          "FX menu titles still use the existing skin names");
}

void testEnvelopeHostParameters(AEffect& effect,Virion& plugin,bool identity) {
    constexpr std::array<std::pair<const char*,const char*>,21> publicControls{{
        {"amplitude.attack","Env Amp Attack"},{"amplitude.decay","Env Amp Decay"},
        {"amplitude.sustain","Env Amp Sustain"},{"amplitude.release","Env Amp Release"},
        {"ti2Amplitude3","Env Amp Slope"},{"amplitudeVelocityAmount","Env Amp Velocity Amount"},
        {"filterEnvelope.attack","Env Filter Attack"},{"filterEnvelope.decay","Env Filter Decay"},
        {"filterEnvelope.sustain","Env Filter Sustain"},{"filterEnvelope.release","Env Filter Release"},
        {"filterEnvelopeSlope","Env Filter Slope"},
        {"modEnvelope0.attack","Env Mod 1 Attack"},{"modEnvelope0.decay","Env Mod 1 Decay"},
        {"modEnvelope0.sustain","Env Mod 1 Sustain"},{"modEnvelope0.release","Env Mod 1 Release"},
        {"modEnvelope0.slope","Env Mod 1 Slope"},
        {"modEnvelope1.attack","Env Mode 2 Attack"},{"modEnvelope1.decay","Env Mode 2 Decay"},
        {"modEnvelope1.sustain","Env Mode 2 Sustain"},{"modEnvelope1.release","Env Mode 2 Release"},
        {"modEnvelope1.slope","Env Mode 2 Slope"},
    }};
    for(const auto& [id,expectedName]:publicControls) {
        const int canonical=indexOf(plugin,id),physical=plugin.hostParameter(canonical);
        check(physical>=0 && plugin.canonicalHostParameter(physical)==canonical,
              "each envelope control has a reversible host binding");
        char name[64]{};
        effect.dispatcher(&effect,effGetParamName,physical,0,name,0);
        const char* orderedName=plugin.orderedHostParameterName(physical);
        check(std::string_view(name)==(orderedName?orderedName:expectedName) &&
              effect.dispatcher(&effect,effCanBeAutomated,physical,0,nullptr,0),
              "the host exposes the envelope control with its public name and editability");
        const auto& parameter=plugin.param(canonical);
        const float prior=effect.getParameter(&effect,physical);
        const float gesture=parameter.toNormalised(parameter.toPlain(prior<.5f?.75f:.25f));
        const float readback=plugin.isNativeEnvelopeSlope(canonical)?
            Virion::envelopeSlopeHostValue(int(parameter.toPlain(gesture))):gesture;
        effect.setParameter(&effect,physical,gesture);
        check(std::abs(effect.getParameter(&effect,physical)-readback)<1.e-5f &&
              std::abs(plugin.getNormalised(canonical)-gesture)<1.e-5f,
              (std::string("turning an envelope Q-Link updates its own control and host readback: ")+id).c_str());
        effect.setParameter(&effect,physical,prior);
    }

    const auto checkHidden=[&](int canonical) {
        check(plugin.hostParameter(canonical)<0 && !plugin.param(canonical).automatable,
              "envelope backing fields and retired mode pickers have no host binding or automation");
        if(!identity)return;
        const float stored=plugin.getNormalised(canonical);
        char name[64]={'?'};
        effect.dispatcher(&effect,effGetParamName,canonical,0,name,0);
        effect.setParameter(&effect,canonical,stored==0.f?1.f:0.f);
        check(plugin.canonicalHostParameter(canonical)<0 && !name[0] &&
              !effect.dispatcher(&effect,effCanBeAutomated,canonical,0,nullptr,0) &&
              effect.getParameter(&effect,canonical)==0 && plugin.getNormalised(canonical)==stored,
              "full VST access through an obsolete envelope slot is inert");
    };
    constexpr std::array<std::pair<const char*,int>,12> backing{{
        {"ti2Amplitude",1},{"ti2Amplitude0",17},{"ti2Amplitude1",41},
        {"ti2Amplitude2",73},{"ti2Amplitude4",109},{"ti2AmplitudeVelocity",1},
        {"ti2AmplitudeVelocityDepth",87},{"ti2FilterEnvelope",1},{"ti2FilterEnvelope0",23},
        {"ti2FilterEnvelope1",53},{"ti2FilterEnvelope2",79},{"ti2FilterEnvelope4",113},
    }};
    for(const auto& field:backing)checkHidden(indexOf(plugin,field.first));
    for(const std::string_view mode:{"ti2Amplitude","ti2FilterEnvelope"})
        for(const std::string_view action:{"open","page","cursor","confirm"}) {
            const auto id="ui.choice."+std::string(mode)+"."+std::string(action);
            checkHidden(indexOf(plugin,id.c_str()));
        }

    const auto original=plugin.internalSaveState();
    const auto changeMetadata=[&](bool authored) {
        for(const auto& [id,value]:backing)plugin.set(indexOf(plugin,id),authored?float(value):0.f);
    };
    const auto checkMetadata=[&] {
        for(const auto& [id,value]:backing)check(plugin.getInt(indexOf(plugin,id))==value,
                                               "the state chunk preserves each hidden envelope field exactly");
    };
    changeMetadata(true);
    const auto old=parameterPrefixState(plugin,kBrowserCommandIndex);
    changeMetadata(false);
    check(effect.dispatcher(&effect,effSetChunk,0,VstIntPtr(old.size()),const_cast<uint8_t*>(old.data()),0)==1,
          "an older canonical-ID chunk still restores through the envelope facade");
    checkMetadata();
    void* chunk=nullptr;
    const auto size=effect.dispatcher(&effect,effGetChunk,0,0,&chunk,0);
    check(size>0 && chunk,"a project chunk saves the retained envelope state");
    const auto* bytes=static_cast<const uint8_t*>(chunk);
    auto saved=std::vector<uint8_t>(bytes,bytes+size);
    changeMetadata(false);
    check(effect.dispatcher(&effect,effSetChunk,0,VstIntPtr(saved.size()),saved.data(),0)==1,
          "the current project chunk reloads through the envelope facade");
    checkMetadata();
    check(plugin.internalLoadState(original.data(),original.size()),"the envelope test restores its original fixture");
}

void testModEnvelopeSlopeState() {
    auto* effect=createVirionEffect(nullptr);
    check(effect,"the modulation envelope fixture opens through the VST facade");
    auto& plugin=*static_cast<Virion*>(effect->object);
    const auto& first=kModEnvelopeSlopeBindings[0];
    const auto& second=kModEnvelopeSlopeBindings[1];
    const auto set=[&](int parameter,int plain) {
        const int host=plugin.hostParameter(parameter);
        check(host>=0 && plugin.canonicalHostParameter(host)==parameter,"the slope has a reversible host binding");
        effect->setParameter(effect,host,plugin.param(parameter).toNormalised(float(plain)));
        check(plugin.getInt(parameter)==plain,"the MPC knob reaches its own slope");
    };
    for(const int parameter:kEnvelopeSlopeParameters) {
        const int physical=plugin.hostParameter(parameter);
        float previous=-1.f;
        for(int raw=0;raw<=127;++raw) {
            set(parameter,raw);
            const float position=effect->getParameter(effect,physical);
            check(position>previous && (raw<64?position<.5f:raw==64?position==.5f:position>.5f),
                  "every slope step stays ordered and only Hold draws at the exact native midpoint");
            if(raw==0 || raw==127)
                check(position==float(raw)/127.f,"the slope knob retains both endpoints");
            plugin.set(parameter,raw==0?127.f:0.f);
            effect->setParameter(effect,physical,position);
            check(plugin.getNormalised(parameter)==plugin.param(parameter).toNormalised(float(raw)),
                  "editing the slope knob preserves the original raw slope and chunk encoding");
            previous=position;
        }
    }
    for(const auto& binding:kEnvelopeFadeBindings) {
        const int sustain=plugin.hostParameter(binding.sustain);
        const int fade=plugin.hostParameter(binding.level);
        check(sustain>=0 && fade>=0,"each native envelope has separate Sustain and Fade handles");
        const auto end=[&] {return effect->getParameter(effect,fade);};
        for(const float position:{0.f,.24f,.77f,1.f}) {
            effect->setParameter(effect,sustain,position);
            const float level=effect->getParameter(effect,sustain);
            float previous=0;
            for(int raw=0;raw<=127;++raw) {
                set(binding.slope,raw);
                const float endpoint=end();
                check(endpoint>=previous && endpoint<=1.f,"Fade rises monotonically from zero to one");
                if(raw==64)check(endpoint==level,"Hold makes Fade exactly equal Sustain");
                if(raw<64)check(level==0.f?endpoint==0.f:endpoint<level,"negative Slope places Fade below Sustain");
                if(raw>64)check(level==1.f?endpoint==1.f:endpoint>level,"positive Slope places Fade above Sustain");
                if(raw==0 || raw==127)check(endpoint==float(raw==127),"full Slope reaches the matching graph boundary");
                previous=endpoint;
            }
            set(binding.slope,64);
            effect->setParameter(effect,fade,1.f-level);
            check(end()==level && plugin.getInt(binding.slope)==64,"the Fade readback cannot edit the envelope");
        }
    }
    const auto expect=[&](int mod1,int mod2) {
        check(plugin.getInt(first.slope)==mod1 && plugin.getInt(second.slope)==mod2,
              "state restore preserves the two independent slopes");
    };
    const int earliest=std::min(first.slope,second.slope);
    plugin.set(kTIOriginalCharacterPresentIndex,1);
    plugin.set(first.original,17);plugin.set(second.original,114);
    const auto originalOnly=parameterPrefixState(plugin,earliest);
    plugin.set(kTIOriginalCharacterPresentIndex,0);
    const auto noProvenance=parameterPrefixState(plugin,earliest);
    for(const int preset:{0,1}) {
        const auto restore=[&](const auto& state) {
            check(effect->dispatcher(effect,effSetChunk,preset,VstIntPtr(state.size()),
                                    const_cast<uint8_t*>(state.data()),0)==1,"VST envelope state loads");
        };
        set(first.slope,0);set(second.slope,127);
        void* chunk=nullptr;
        const auto size=effect->dispatcher(effect,effGetChunk,preset,0,&chunk,0);
        check(size>0 && chunk,"VST envelope state saves");
        const auto* bytes=static_cast<const uint8_t*>(chunk);
        const std::vector<uint8_t> saved(bytes,bytes+size);
        restore(originalOnly);expect(17,114);
        restore(noProvenance);expect(64,64);
        restore(saved);expect(0,127);
    }
    CachedHost host;
    effect->user=&host;plugin.host_=&CachedHost::callback;
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    for(const int parameter:kEnvelopeSlopeParameters) {
        const float legacy=plugin.param(parameter).toNormalised(64);
        plugin.set(parameter,64);
        host.values[size_t(parameter)].store(legacy);
        effect->setParameter(effect,plugin.hostParameter(parameter),legacy);
    }
    const auto delivered=[&] {
        for(const int parameter:kEnvelopeSlopeParameters)
            if(host.values[size_t(parameter)].load()!=.5f)return false;
        return true;
    };
    for(int tick=0;tick<1000 && !delivered();++tick)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(delivered(),"a legacy Hold write refreshes all four bipolar slope knobs at exactly 0.5");
    for(const auto& binding:kEnvelopeFadeBindings) {
        const int sustain=plugin.hostParameter(binding.sustain);
        host.values[size_t(binding.level)].store(-1.f);
        effect->setParameter(effect,sustain,.37f);
    }
    const auto levelsDelivered=[&] {
        for(const auto& binding:kEnvelopeFadeBindings)
            if(host.values[size_t(binding.level)].load()!=plugin.getNormalised(binding.sustain))return false;
        return true;
    };
    for(int tick=0;tick<1000 && !levelsDelivered();++tick)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(levelsDelivered(),"the visual worker republishes all four Fade endpoints when Sustain changes at Hold");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: Fade follows Sustain at Hold, signed slopes, readback delivery and Mod 1/2 recall\n";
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
    std::array<bool,kNativeMpcParameterLimit> used{},retiredAliases{};
    check(kNativeMpcParameterLimit==4096 && kNativeMpcParameterAliases.size()==size_t(kParamCount-4096),
          "native host alias table covers the complete canonical high-index suffix");
    for(int canonical=kNativeMpcParameterLimit;canonical<kParamCount;++canonical) {
        if(kNativeMpcParameterAliases[size_t(canonical-kNativeMpcParameterLimit)]<0) {
            check(plugin->hostParameter(canonical)==-1,
                  "saved-state and unused legacy UI carriers have no physical native MPC handle");
            continue;
        }
        if(isRetiredLegacyModulationParameter(canonical) || isHostHiddenParameter(canonical)) {
            check(plugin->hostParameter(canonical)==-1,"hidden high-index controls have no native alias");
            const int oldAlias=kNativeMpcParameterAliases[size_t(canonical-kNativeMpcParameterLimit)];
            if(oldAlias>=0)retiredAliases[size_t(oldAlias)]=true;
            continue;
        }
        const int alias=physical(canonical);
        const bool eqSlot=Virion::isEQResponse(canonical) &&
            alias==kNativeTableParameters[0][120+size_t(canonical-kFirstEQResponseParameter)] &&
            isHostHiddenParameter(alias);
        check(!used[size_t(alias)] && (std::find(kVisualBank1.begin(),kVisualBank1.end(),alias)!=kVisualBank1.end() ||
                                     isRetiredLegacyModulationParameter(alias) || eqSlot),
              "native aliases uniquely borrow retired display and picker slots");
        used[size_t(alias)]=true;
        check(plugin->canonicalHostParameter(alias)==canonical &&
              read(canonical)==plugin->hostParameterValue(canonical),"every low-index alias resolves and reads its original canonical parameter");
    }
    for(int index=0;index<kNativeMpcParameterLimit;++index) {
        const int canonical=plugin->canonicalHostParameter(index);
        if(canonical<0) {
            check((isRetiredLegacyModulationParameter(index) || isHostHiddenParameter(index) || retiredAliases[size_t(index)]) &&
                  plugin->hostParameter(index)==-1,
                  "a retired direct slot or old alias is inert in both mapping directions");
            continue;
        }
        host.values[size_t(canonical)].store(effect.getParameter(&effect,index));
        if(!used[size_t(index)])check(canonical==index && plugin->hostParameter(index)==index,
                                     "all unborrowed low host indices retain their original identity");
    }
    check(plugin->canonicalHostParameter(-1)==-1 && plugin->hostParameter(kParamCount)==-1,
          "host mapping rejects invalid indices");
    process();check(wait([&]{return plugin->visualsReady();}),"native alias fixture starts with no graph demand");
    const int mode=kOscillatorTypeParameters[0],shape=kClassicUIShapeParameters[0];
    const int fx=indexOf(*plugin,"effects.delayMode");
    const int request=kUIGraphRequestParameters[1],endpoint=virion_native_graph::parameter(0,96);
    check(mode>=4096 && shape>=4096 && fx>=4096 && request>=4096 && endpoint>=4096,
          "mode, controls, FX, graph request and graph endpoint exercise the formerly inaccessible suffix");
    for(const int canonical:{4096,mode,shape,fx,request,endpoint,kNativeFilterPreviewIndex,kNativeFilterFrameIndex,
                            kNativeFilterPreviewParameters[0].front(),kNativeFilterPreviewParameters[1].back()}) {
        const std::string_view expectedName=canonical==fx?"FX Delay Mode":plugin->param(canonical).name.c_str();
        check(text(canonical,effGetParamName)==expectedName.substr(0,31) &&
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
        for(int canonical=0;canonical<kParamCount;++canonical) {
            const int expected=isRetiredLegacyModulationParameter(canonical) || isHostHiddenParameter(canonical)?-1:canonical;
            check(legacy->hostParameter(canonical)==expected && legacy->canonicalHostParameter(canonical)==expected,
                  "legacy host parameters retain identity for every surviving parameter");
        }
        testEnvelopeHostParameters(oldEffect,*legacy,true);
        testGroupedHostParameterNames(oldEffect,*legacy);
        const int alias=physical(shape);const float original=legacy->getNormalised(shape);
        oldEffect.setParameter(&oldEffect,alias,.231f);
        check(legacy->getNormalised(alias)==.231f && legacy->getNormalised(shape)==original &&
              oldEffect.getParameter(&oldEffect,alias)==.231f,"legacy VST access still addresses the original retired display slot");
        legacy->prepare(48000,32);legacy->set(mode,0);legacy->set(shape,29);legacy->set(fx,5);
        mpc::ProcessContext context;context.outputs=outputs;context.numOutputs=2;context.numFrames=32;context.sampleRate=48000;
        legacy->process(context);
        const auto oldState=parameterPrefixState(*legacy,4366);
        const float expectedRetired=plugin->getNormalised(alias);
        check(effect.dispatcher(&effect,effSetChunk,1,VstIntPtr(oldState.size()),const_cast<uint8_t*>(oldState.data()),0)==1,
              "older canonical-ID chunks load through the native facade without parameter-index rewriting");
        process();
        check(plugin->getInt(mode)==0 && std::abs(plugin->get(shape)-29)<1e-4 && plugin->getInt(fx)==5 &&
              plugin->getNormalised(alias)==expectedRetired && read(shape)==plugin->getNormalised(shape),
              "older chunks restore canonical high controls while ignoring borrowed low display cache records");
    }
    const auto state=plugin->internalSaveState();size_t position=12;
    for(int canonical=0;canonical<kParamCount;++canonical) {
        // A native project chunk omits whether the preset popup was open.
        if(canonical==kUIBrowserOpenIndex || !durableStateParameter(*plugin,canonical))continue;
        check(position<state.size(),"native alias state retains every durable record");
        const size_t length=state[position++];const std::string id(state.begin()+std::ptrdiff_t(position),state.begin()+std::ptrdiff_t(position+length));
        check(id==plugin->param(canonical).id,"native aliasing preserves durable canonical IDs and relative state ordering");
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
            {"amplitude.attack",50},{"amplitude.decay",70},{"amplitude.sustain",89},{"amplitude.release",100},
            {"ti2Amplitude3",63},{"macro.attack",60},{"macro.release",40},
            {"filterEnvelope.attack",40},{"filterEnvelope.decay",68},
            {"filterEnvelope.sustain",64},{"filterEnvelope.release",98},{"modEnvelope0.release",700}}};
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
            const int physical=plugin->hostParameter(index);
            if(std::string_view(edit.first).rfind("macro.",0)==0) {
                check(physical==-1,"legacy macros are absent from the host interface");
                plugin->set(index,edit.second);
            } else {
                check(physical>=0,"held envelope edits use an exposed host binding");
                effect.setParameter(&effect,physical,plugin->param(index).toNormalised(edit.second));
            }
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            const double after=render(16);
            allocation_probe::trackAllocations=false;
            const bool ok=voices==1 && before>1e-8 && plugin->activeVoices()==voices && after>1e-8 && !allocation_probe::allocations;
            std::cout<<(tail?"AMP-TAIL ":"AMP-HELD ")<<(native?"TI2 ":"legacy ")<<edit.first<<": "<<(ok?"PASS":"STOPPED")
                     <<", voices="<<voices<<"->"<<plugin->activeVoices()<<", energy="<<before<<"->"<<after<<'\n';
            all=all&&ok;++cases;
        }
    }
    if(!reportOnly)check(all,"held envelope controls and macros preserve active sounding voices without allocations");
    std::cout<<"AMP-HELD cases="<<cases<<", native_resource="<<hasTables<<'\n';
    return all;
}

void testFilterBalanceDisplay() {
    auto plugin=std::make_unique<Virion>(true,false);
    AEffect effect{};effect.object=plugin.get();
    const int balance=plugin->hostParameter(indexOf(*plugin,"filterBalance"));
    check(balance>=0,"Filter Balance keeps its published host parameter");
    const auto display=[&] {
        char value[64]{};
        virionDispatcher(&effect,effGetParamDisplay,balance,0,value,0);
        return std::string(value);
    };
    const auto verify=[&](float normal,int signedValue) {
        virionSetParameter(&effect,balance,normal);
        const std::string expected=(signedValue>0?"+":"")+std::to_string(signedValue);
        check(display()==expected,"Filter Balance displays its signed TI2 value");
        check(std::abs(virionGetParameter(&effect,balance)-normal)<1e-6f,
              "Filter Balance retains the existing normalized host value");
    };
    for(int raw=0;raw<=127;++raw) {
        const auto normal=float(raw)/127.f;
        verify(normal,raw-64);
        auto text=display();
        virionSetParameter(&effect,balance,0.f);
        check(virionDispatcher(&effect,effString2Parameter,balance,0,text.data(),0)==1 &&
              std::abs(virionGetParameter(&effect,balance)-normal)<1e-6f,
              "Filter Balance text entry round-trips the signed value");
    }
    char percent[]="50%";
    check(virionDispatcher(&effect,effString2Parameter,balance,0,percent,0)==1 &&
          virionGetParameter(&effect,balance)==.5f && display()=="0",
          "Filter Balance text entry also accepts explicit percent values");
    char outside[]="+64";
    check(!virionDispatcher(&effect,effString2Parameter,balance,0,outside,0) &&
          virionGetParameter(&effect,balance)==.5f,"Filter Balance rejects out-of-range text");
    verify(.5f,0);
    verify(37.f/127.f,-27);
    const auto state=plugin->internalSaveState();
    verify(1.f,63);
    check(plugin->internalLoadState(state.data(),state.size()),"Filter Balance project state restores");
    check(display()=="-27" && std::abs(virionGetParameter(&effect,balance)-37.f/127.f)<1e-6f,
          "Filter Balance state retains the previous normalized value and its signed display");
    std::cout<<"PASS: Filter Balance signed TI2 readouts and normalized project state\n";
}

void testNativePageQLinks() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    effect.object=plugin.get();effect.getParameter=&virionGetParameter;
    effect.setParameter=&virionSetParameter;effect.dispatcher=&virionDispatcher;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto change=[&](const char* id,int value) {
        const auto tick=plugin->visualWorkerTick();
        plugin->set(indexOf(*plugin,id),float(value));
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
        for(int retry=0;retry<400 && plugin->visualWorkerTick()<tick+4;++retry)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(plugin->visualWorkerTick()>=tick+4,"native Q-Link mode change reaches the host worker");
    };
    const auto verify=[&](const char* alias,const char* targetId,const char* label) {
        const int slot=plugin->hostParameter(indexOf(*plugin,alias));
        const int target=targetId?indexOf(*plugin,targetId):-1;
        check(slot>=0 && !effect.dispatcher(&effect,effCanBeAutomated,slot,0,nullptr,0),
              "the screen Q-Link handle is published for editing outside automation");
        char name[64]{};
        effect.dispatcher(&effect,effGetParamName,slot,0,name,0);
        if(std::string_view(name)!=label)std::cerr<<alias<<": expected '"<<label<<"', got '"<<name<<"'\n";
        check(std::string_view(name)==label,"the current screen control supplies the Q-Link label");
        VstParameterProperties properties{};
        check(effect.dispatcher(&effect,effGetParameterProperties,slot,0,&properties,0)==1 &&
              std::string_view(properties.label)==label,"properties use the same current Q-Link label");
        if(target<0) {
            std::array<float,kPatchParameters.size()> before{};
            for(size_t i=0;i<before.size();++i)before[i]=plugin->getNormalised(kPatchParameters[i]);
            check(effect.getParameter(&effect,slot)==0,"an empty position reads zero");
            effect.setParameter(&effect,slot,.73f);
            for(size_t i=0;i<before.size();++i)
                check(plugin->getNormalised(kPatchParameters[i])==before[i],"an empty position edits no sound controls");
            return;
        }
        check(effect.getParameter(&effect,slot)==plugin->getNormalised(target),"Q-Link value follows its visible target");
        const int targetHost=plugin->hostParameter(target);
        VstParameterProperties direct{};
        check(targetHost>=0 && effect.dispatcher(&effect,effGetParameterProperties,targetHost,0,&direct,0)==1 &&
              properties.flags==direct.flags,"Q-Links inherit the target's discrete or continuous metadata");
        const auto& parameter=plugin->param(target);
        const float next=plugin->getNormalised(target)<.5f?1.f:0.f;
        effect.setParameter(&effect,slot,next);
        check(plugin->getNormalised(target)==parameter.toNormalised(parameter.toPlain(next)),
              "rotating the physical Q-Link writes the active target");
        mpc::detail::processReplacing(&effect,nullptr,outputs,32);
    };
    change("source0.algorithm",0);
    verify("ui.osc1.link1","source0.classic.shape","SHAPE");
    change("source0.classic.shape",75);
    verify("ui.osc1.link2","source0.classic.waveOrWidth","PULSE WIDTH");
    change("source0.algorithm",1);
    verify("ui.osc1.link1","hyper0.density","DENSITY");
    verify("ui.osc1.link15",nullptr,"Unassigned");
    change("source0.algorithm",2);
    verify("ui.osc1.link15","wavetable0.id","WAVETABLE");
    verify("ui.osc1.link2","wavetable0.sharpness","INTERP");
    change("source1.algorithm",3);
    verify("ui.oscCommon.link7","source1.wavetable.fmMode","FM MODE");
    verify("ui.oscCommon.link16","ti2WaveFmAmount","FM");
    verify("ui.oscCommon.link5",nullptr,"Unassigned");
    change("source0.algorithm",0);
    verify("ui.oscCommon.link5","subWaveform","SUB SHAPE");
    change("source1.algorithm",1);
    verify("ui.oscCommon.link5","subWaveform","SUB SHAPE");
    // Sub availability follows OSC1, independently of OSC2's algorithm.
    change("source0.algorithm",1);
    verify("ui.oscCommon.link5",nullptr,"Unassigned");
    change("source0.algorithm",0);
    verify("ui.oscCommon.link5","subWaveform","SUB SHAPE");
    verify("ui.oscCommon.link7",nullptr,"Unassigned");
    verify("ui.oscCommon.link16","hyper1.sync","X-SYNC");
    change("oscillator3Mode",1);
    verify("ui.osc3.link1",nullptr,"Unassigned");
    verify("ui.oscCommon.link3",nullptr,"Unassigned");
    change("oscillator3Mode",2);
    verify("ui.osc3.link7","oscillator3DetuneCents","DETUNE");
    verify("ui.oscCommon.link3","oscillator3Level","OSC 3");
    change("ui.filter.settings",0);
    verify("ui.filterCommon.link13","filter1EnvelopePositive","F1 ENV POLARITY");
    verify("ui.filterCommon.link16",nullptr,"Unassigned");
    change("ui.filter.settings",1);
    verify("ui.filterCommon.link13","filterRouting","ROUTING");
    verify("ui.filterCommon.link14","filterBalance","FILTER BALANCE");
    verify("ui.filterCommon.link15","filterCutoffLink","CUTOFF LINK");
    verify("ui.filterCommon.link10","filterSaturation","SATURATION CURVE");
    verify("ui.filterCommon.link12","tiModulation.filterFmDepth","FILTER ENVELOPE > FM");
    change("ui.filter.settings",2);
    verify("ui.filterCommon.link13","filterEnvelope.attack","ENV ATTACK");
    std::cout<<"PASS: native OSC and FILTER Q-Links follow visible controls, names, metadata and inactive positions\n";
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
    check(std::count_if(kSharedKnobs.begin(),kSharedKnobs.end(),[](const auto& binding){return binding.caption>=0;})==24,
          "all 23 source slots and the Filter 2 slot have legacy display bindings");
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
            add("wavetable"+number+".position","POSITION");add("wavetable"+number+".sharpness","INTERP");
            if(mode==3){add("wavePWM"+number+".width","PULSE WIDTH");add("wavePWM"+number+".detune","DETUNE");}
            if(mode>=4)add("grain"+number+".shift","FORMANT");
            if(mode==5 || mode==7){add("grain"+number+".spread","SPREAD");add("grain"+number+".detune","DETUNE");}
        }
        add("oscillator"+std::to_string(osc+1)+"Semitones","SEMITONE");
        if(osc)add(osc==1?"detuneCents":"oscillator3DetuneCents",
                   mode==3 || mode==5 || mode==7?"FINE TUNE":"DETUNE");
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
        for(const auto& binding:kSharedKnobs)if(binding.caption>=0 && binding.selector==kOscillatorTypeParameters[osc] && binding.modes[size_t(mode)].target>=0)
            actualTargets.push_back(binding.modes[size_t(mode)].target);
        std::sort(actualTargets.begin(),actualTargets.end());std::sort(expectedTargets.begin(),expectedTargets.end());
        check(actualTargets==expectedTargets,"each oscillator mode exposes exactly its independently specified canonical controls");
        for(const auto& binding:kSharedKnobs)if(binding.caption>=0 && binding.selector==kOscillatorTypeParameters[osc]) {
            const int target=binding.modes[size_t(mode)].target;
            const auto found=std::find_if(expected.begin(),expected.end(),[&](const auto& item){return item.first==target;});
            const std::string caption=target<0?"":found->second;
            check(settled(binding,target,caption),"mode target, caption and readout mirror to the cached host");
            check(text(binding.caption)==caption,"shared caption reports the current physical-slot meaning");
            const auto name=target<0?plugin->param(binding.knob).name:
                "Osc "+std::to_string(osc+1)+" "+(caption.empty()?"SHAPE":caption);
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
    // This presentation fixture exercises the portable independent values.
    // Imported TI patches' shared raw A41 behavior has its own host test.
    plugin->set(kClassicOriginalMixIndex,0);
    const int cutoff=filter->modes[0].target,offset=filter->modes[1].target;
    plain(kFilterCutoffLinkIndex,0);set(cutoff,.5f);set(offset,.5f);process();
    check(settled(*filter,cutoff,"CUTOFF"),"unlinked Filter 2 mirrors the cutoff control");
    check(text(filter->knob,effGetParamName)=="Filter 2 Cutoff","the shared host name identifies Filter 2 cutoff");
    const float firstReadout=host.values[size_t(filter->readout)].load();
    const auto firstNotifications=host.parameterNotifications[size_t(filter->readout)].load();
    plain(kFilterCutoffLinkIndex,1);process();
    check(settled(*filter,offset,"OFFSET"),"linked Filter 2 mirrors the offset control at the same dial position");
    check(text(filter->knob,effGetParamName)=="Filter 2 Linked Offset","the shared host name identifies Filter 2 offset");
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

void testTICommonOscillatorFM() {
    AEffect effect{};
    auto plugin=std::make_unique<Virion>(true,false);
    effect.object=plugin.get();
    const auto set=[&](int index,int value) {
        const int physical=plugin->hostParameter(index);
        check(physical>=0,"Common FM uses existing MPC bindings");
        virionSetParameter(&effect,physical,plugin->param(index).toNormalised(float(value)));
    };
    const auto amountsEqual=[&](int value) {
        return std::all_of(kTIFMAmountParameters.begin(),kTIFMAmountParameters.end(),
                           [&](int index){return plugin->getInt(index)==value;});
    };
    const auto modeEquals=[&](int raw,int wave) {
        return plugin->getInt(kTIClassicFMModeIndex)==raw && plugin->getInt(kTI2WaveFMModeIndex)==wave &&
            plugin->getInt(kWavetableFMModeUIIndex)==wave;
    };
    virion::Patch patch;
    patch.oscillator2=virion::Waveform::saw;
    patch.ti2OscillatorMix=patch.tiModulation.enabled=true;
    patch.tiModulation.classicFmAmount=21;
    patch.hyperSync[1]=43;
    patch.ti2WaveFmAmount=67;
    patch.tiModulation.classicFmSource=5;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(amountsEqual(21)&&modeEquals(5,1),"Legacy TI Classic restore takes audible FM and retains raw A162");
    for(size_t algorithm=0;algorithm<kTIFMAmountParameters.size();++algorithm) {
        const auto value=32+int(algorithm)*17;
        set(kTIFMAmountParameters[algorithm],value);
        check(amountsEqual(value),"A27 gestures update all three TI algorithm projections");
    }
    const auto project=plugin->internalSaveState();
    set(kWavetableFMModeUIIndex,0);
    check(modeEquals(0,0),"A Wave FM mode edit is reflected in the Classic selector");
    set(kTIClassicFMModeIndex,6);
    check(modeEquals(6,1),"Classic mode 6 maps to Wave Phase Modulation without losing its number");
    check(plugin->internalLoadState(project.data(),project.size()) && amountsEqual(66) && modeEquals(5,1),
          "TI FM amount and mode survive a project save and restore");

    patch.ti2HyperSaw[1]=true;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(amountsEqual(43),"Legacy TI HyperSaw restore preserves the active Cross-Sync value");
    patch.ti2HyperSaw[1]=false;
    patch.oscillator2=virion::Waveform::wavetable;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(amountsEqual(67)&&modeEquals(0,0),"Legacy TI Wavetable restore preserves active FM and mode edits");

    patch.ti2OscillatorMix=patch.tiModulation.enabled=false;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    set(kTIFMAmountParameters[1],17);
    check(plugin->getInt(kTIFMAmountParameters[0])==21 && plugin->getInt(kTIFMAmountParameters[2])==67,
          "Native authored FM fields retain their independent behavior");
}

void testTIOscillatorDrive() {
    CachedHost host;AEffect effect{};effect.user=&host;
    auto plugin=std::make_unique<Virion>(true,false);
    effect.object=plugin.get();effect.setParameter=&virionSetParameter;effect.dispatcher=&virionDispatcher;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    const int volume=kOscillatorSectionVolumeIndex,drive=kFilterAnalogDriveIndex;
    const auto set=[&](int index,float value) {
        const int physical=plugin->hostParameter(index);
        check(physical>=0,"TI alias test targets mapped MPC controls");
        effect.setParameter(&effect,physical,plugin->param(index).toNormalised(value));
    };
    const auto same=[&](int value) {
        return plugin->getInt(volume)==value && plugin->getInt(drive)==value;
    };
    virion::Patch patch;
    patch.oscillator1=patch.oscillator2=virion::Waveform::sine;
    patch.oscillatorMix=0;
    patch.ti2OscillatorMix=true;patch.tiModulation.enabled=true;
    patch.amplitude={0,0,1,.1};patch.gain=.1;
    patch.analogDriveRaw=99;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(same(64),"restoring conflicting legacy TI slots takes Osc Volume as the A36 source");
    plugin->prepare(48000,128);
    const auto sound=[&] {
        plugin->reset();
        std::array<float,128> left{},right{};float* outputs[]{left.data(),right.data()};
        const auto note=mpc::MidiEvent::noteOn(0,69,100);
        mpc::ProcessContext ctx;ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
        double sum=0;
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        // Apply the new patch and settle the oscillator gain before starting
        // the isolated note. The previous volume fades out on a live edit.
        for(unsigned block=0;block<128;++block)plugin->process(ctx);
        ctx.midi=&note;ctx.numMidiEvents=1;
        for(unsigned block=0;block<24;++block) {
            plugin->process(ctx);
            sum+=energy(left.data(),left.size())+energy(right.data(),right.size());
            ctx.midi=nullptr;ctx.numMidiEvents=0;
        }
        allocation_probe::trackAllocations=false;
        check(plugin->ready() && allocation_probe::allocations==0,"A36 audio fixture is ready and allocation free");
        return sum;
    };
    check(sound()>1e-7,"Osc Volume 64 drives a sounding source");
    check(plugin->hostParameter(drive)<0,"Analog Drive is stored behind the TI Osc Volume control");
    set(volume,0);check(same(0),"Osc Volume owns the ladder drive setting");
    check(sound()<1e-12,"the shared TI control mutes an isolated oscillator at zero");
    set(volume,87);check(same(87),"the Osc Volume host edit changes Analog Drive");
    check(sound()>1e-7,"restoring Osc Volume restores oscillator ingress");

    const auto saved=plugin->internalSaveState();
    set(volume,28);check(same(28),"the paired value can change before project reload");
    check(plugin->internalLoadState(saved.data(),saved.size()) && same(87),
          "saved state restores the TI A36 edit");
    patch.ti2OscillatorMix=false;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(plugin->getInt(drive)==99 && plugin->getInt(volume)==64,
          "recalling an authored patch preserves its stored drive");
    set(volume,77);
    check(same(77),"the remaining knob also edits drive after an older patch is recalled");

    const int cutoff=kFilterBaseCutoffParameters[1],offset=kFilterOffsetIndex,graphOffset=kFilterGraphOffsetIndex;
    const auto cutoffHz=[](unsigned raw){return float(virion::virusFilterCutoff(raw));};
    const auto matchingCutoff=[&](int raw){
        const auto label=std::min(cutoffHz(unsigned(raw)),plugin->param(cutoff).max);
        return plugin->getInt(offset)==raw-64 && plugin->getInt(graphOffset)==raw-64 && std::abs(plugin->get(cutoff)-label)<.01f;
    };
    patch.ti2OscillatorMix=true;
    patch.filterCutoffLink=true;patch.filter2OffsetSemitones=-51;
    patch.cutoff2Hz=2000.; // Old linked chunks stored a derived, unusable absolute value.
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(matchingCutoff(13),"TI2 linked recall restores the shared A41 raw 13 to the inactive absolute knob");
    set(kFilterCutoffLinkIndex,0);
    (void)sound();
    check(!plugin->audiblePatch().filterCutoffLink && std::abs(plugin->audiblePatch().cutoff2Hz-cutoffHz(13))<.01,
          "toggling TI2 Link off uses the original A41 byte as absolute cutoff");
    set(cutoff,cutoffHz(76));check(matchingCutoff(76),"a TI2 absolute cutoff edit also updates its signed offset");
    set(kFilterCutoffLinkIndex,1);check(matchingCutoff(76),"toggling TI2 Link on retains the A41 byte");
    set(graphOffset,63);check(matchingCutoff(127),"the TI2 linked editor retains A41 maximum above the legacy knob cap");
    set(kFilterCutoffLinkIndex,0);(void)sound();
    check(std::abs(plugin->audiblePatch().cutoff2Hz-cutoffHz(127))<.01,
          "the original A41 maximum reaches DSP with Link off");

    const auto cutoffState=plugin->internalSaveState();
    set(offset,-8);check(matchingCutoff(56),"the canonical TI2 offset edit updates both editors");
    check(plugin->internalLoadState(cutoffState.data(),cutoffState.size()) && matchingCutoff(127),
          "A41 maximum and both MPC controls survive saved-state recall");
    host.sharedEchoes.store(0);
    host.sharedEchoSelector.store(plugin->hostParameter(cutoff));
    host.sharedEchoSelection.store(plugin->param(cutoff).toNormalised(cutoffHz(71)));
    host.echoSharedKnob.store(graphOffset);
    set(offset,-12);
    for(unsigned attempt=0;attempt<1000 && !(host.sharedEchoes.load()==1 && matchingCutoff(71));++attempt)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(host.sharedEchoes.load()==1 && matchingCutoff(71),
          "a stale A41 linked readback cannot undo a newer absolute cutoff gesture");

    patch.filterCutoffLink=false;patch.cutoff2Hz=cutoffHz(40);
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(matchingCutoff(40),"legacy TI chunks saved with Link off retain a separately edited absolute cutoff");
    patch.ti2OscillatorMix=false;patch.filter2OffsetSemitones=7;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    set(cutoff,440);set(offset,-12);
    check(std::abs(plugin->get(cutoff)-440.)<.01 && plugin->getInt(offset)==-12,
          "portable patches keep independent absolute and linked filter values");
    std::cout<<"PASS: TI2 A36/A41 share their MPC controls, preserve original endpoints, guard stale echoes and round-trip state\n";
}

void testRecoveredFilterReadouts() {
    std::ifstream input(mpc::contentPath("ti2-filter.tables"));
    virion::ti2::FilterTables tables;
    if(!virion::ti2::loadFilterTables(input,tables) || !tables.hasFullVoiceSaturation)return;
    auto plugin=std::make_unique<Virion>(true,false);
    virion::Patch patch;
    patch.ti2OscillatorMix=true;patch.tiModulation.enabled=true;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::lowpass12;
    patch.cutoffHz=1500.;patch.cutoff2Hz=2200.;patch.filterCutoffLink=true;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    plugin->prepare(48000,128);
    std::array<float,128> left{},right{};float* outputs[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    for(const int offset:{-12,12}) {
        plugin->set(kFilterGraphOffsetIndex,float(offset));
        plugin->process(ctx);
        constexpr double wordPerOctave=127.*65536./10.;
        const auto word=virion::ti2::filterSignedOffset((64+offset)*65536);
        const double expected=1500.*std::exp2(word/wordPerOctave);
        check(plugin->ready() && plugin->getInt(kFilterOffsetIndex)==offset &&
            std::abs(plugin->get(kFilterCutoffParameters[1])-expected)<.02,
            "TI2 linked filter readout applies the original signed cutoff curve");
        check(std::abs(plugin->audiblePatch().cutoff2Hz-virion::virusFilterCutoff(unsigned(64+offset)))<.02,
            "TI2 linked offsets retain the same raw carrier for absolute cutoff");
    }
    auto engine=std::make_unique<virion::Engine>();
    check(engine->setTI2FilterTables(tables),"recovered filter-key fixture installs original tables");
    const auto key=[&](unsigned which){return engine->staticFilterDisplay(patch,which,48000.).key();};
    const auto serialKey=key(1);
    patch.resonanceQ=3.;
    check(key(1)!=serialKey,"recovered serial F2 graph tracks preceding resonance");
    patch.filterRouting=virion::FilterRouting::parallel;
    const auto parallelKey=key(1);
    patch.resonanceQ=4.;
    check(key(1)==parallelKey,"parallel F2 graph ignores independent F1 resonance edits");
    patch.ti2Serial6=true;
    const auto serial4First=key(0);
    patch.filterRouting=virion::FilterRouting::serial6;
    check(key(0)!=serial4First,"F1 preview cache follows live routing instead of the original Serial 6 marker");
    std::cout<<"PASS: TI2 linked readouts use the recovered signed law and cache follows only effective coupling\n";
}

void testFilterReadoutsAndOffset() {
    for(const double rate:{44100.,48000.}) {
        CachedHost host;AEffect effect{};effect.user=&host;
        auto plugin=std::make_unique<Virion>();
        {
            Virion::ChoiceRestoreScope restore(*plugin);
            for(const int index:kPatchParameters)plugin->set(index,plugin->param(index).def);
            plugin->set(indexOf(*plugin,"ti2ClassicFilters"),0);
            plugin->set(indexOf(*plugin,"filter1Mode"),0);plugin->set(indexOf(*plugin,"filter2Mode"),0);
        }
        for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin->getNormalised(index));
        effect.object=plugin.get();plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
        plugin->prepare(rate,128);
        // Native resources can pin the core independently of the host rate.
        const double engineRate=plugin->audibleSampleRate();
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
        const double brightness=1.;
        check(near(plugin->get(kFilterCutoffParameters[0]),1500*brightness)&&near(plugin->get(kFilterCutoffParameters[1]),2200*brightness),"legacy brightness cannot alter original cutoff controls");
        check(near(plugin->get(kFilterQParameters[0]),2)&&near(plugin->get(kFilterQParameters[1]),3),"legacy resonance cannot alter original resonance controls");
        check(plugin->get(kFilterBaseCutoffParameters[0])==rawFirst&&plugin->get(kFilterBaseCutoffParameters[1])==rawSecond,"read-only displays do not edit stored base cutoffs");
        plugin->set(kFilterCutoffLinkIndex,1);plugin->set(kFilterGraphOffsetIndex,12);step(*plugin);
        check(near(plugin->get(kFilterOffsetIndex),12),"legal offset control edits the retained native offset");
        check(near(plugin->get(kFilterCutoffParameters[0]),1500*brightness)&&near(plugin->get(kFilterCutoffParameters[1]),3000*brightness),"linked filter readout uses the first cutoff and octave offset");
        check(plugin->get(kFilterBaseCutoffParameters[0])==rawFirst&&plugin->get(kFilterBaseCutoffParameters[1])==rawSecond,"offset edits preserve both raw cutoffs");
        check(plugin->get(kFilterBaseQParameters[0])==rawFirstQ&&plugin->get(kFilterBaseQParameters[1])==rawSecondQ,"offset edits preserve both stored resonance values");
        plugin->set(kFilterBaseCutoffParameters[0],18000);plugin->set(1,100);plugin->set(2,100);
        plugin->set(kFilterBaseQParameters[1],8);plugin->set(kFilterGraphOffsetIndex,-12);step(*plugin);
        const double limited=std::min(18000.,engineRate*.45);
        check(near(plugin->get(kFilterCutoffParameters[0]),limited)&&near(plugin->get(kFilterCutoffParameters[1]),limited*.5),"linked readout follows the cutoff and offset without a legacy macro override");
        check(plugin->get(kFilterQParameters[1])==8,"legacy macro values cannot force an unintended resonance clamp");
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
        const auto oldState=parameterPrefixState(*plugin,kParamCount,kFilterGraphOffsetIndex);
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

void testPatchVolumeProvenance() {
    auto plugin=std::make_unique<Virion>(false,false);
    virion::Patch patch;patch.ti2PatchVolumeControls=true;patch.ti2PatchVolumeRaw=93;
    patch.gain=virion::virusPatchVolume(93);
    loadPatchFixture(*plugin,valuesForPatch(patch));
    check(plugin->getBool(kTIPatchVolumeControlsIndex) && plugin->getInt(kTIPatchVolumeRawIndex)==93,
          "original raw91 provenance survives canonical snapshot bindings");
    check(!plugin->param(kTIPatchVolumeControlsIndex).automatable &&
          !plugin->param(kTIPatchVolumeRawIndex).automatable,
          "original Patch Volume metadata does not advertise an unfinished control");
    const auto state=plugin->internalSaveState();
    plugin->set(kPatchGainIndex,plugin->get(kPatchGainIndex));
    check(plugin->getBool(kTIPatchVolumeControlsIndex),"unchanged native gain echo preserves original raw91");
    plugin->set(kPatchGainIndex,25);
    check(!plugin->getBool(kTIPatchVolumeControlsIndex),"explicit native gain edit replaces original raw91 provenance");
    check(plugin->internalLoadState(state.data(),state.size()) &&
          plugin->getBool(kTIPatchVolumeControlsIndex) && plugin->getInt(kTIPatchVolumeRawIndex)==93,
          "full project restore preserves original Patch Volume target and provenance");
    const auto legacy=parameterPrefixState(*plugin,kTIPatchVolumeControlsIndex);
    check(plugin->internalLoadState(legacy.data(),legacy.size()) &&
          !plugin->getBool(kTIPatchVolumeControlsIndex) && plugin->getInt(kTIPatchVolumeRawIndex)==127,
          "older host state restores frozen native Patch Volume defaults");
}

void testPresetFeatureState() {
    auto plugin=std::make_unique<Virion>(true,false);
    plugin->set(kEngineThreadIndex,0);plugin->internalSetSampleRate(48000);plugin->internalSetBlockSize(32);plugin->internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto step=[&]{for(unsigned i=0;i<4;++i)plugin->internalProcess(nullptr,outputs,32);};
    virion::Patch patch;patch.ti2OscillatorMix=true;patch.tiModulation.enabled=true;
    patch.cutoffHz=patch.ti2Filter1CarrierHz=20480.;
    patch.tiModulation.shapeVelocity={{0,127}};patch.tiModulation.panoramaVelocity=96;
    patch.tiModulation.unisonLfoPhase=96;
    patch.ti2ControlSmoothMode=20;
    loadPatchFixture(*plugin,valuesForPatch(patch));plugin->reset();step();
    check(plugin->param(kFilterBaseCutoffParameters[0]).max==18000,"existing cutoff automation range stays fixed");
    if(std::abs(plugin->get(kFilterBaseCutoffParameters[0])-18000)>=.02 ||
       std::abs(plugin->audiblePatch().cutoffHz-20480)>=.02)
        std::cerr<<"F1 carrier diagnostic: knob="<<plugin->get(kFilterBaseCutoffParameters[0])
                 <<" retained="<<plugin->get(kTIFilter1CarrierIndex)<<" engine="<<plugin->audiblePatch().cutoffHz
                 <<" engine-retained="<<plugin->audiblePatch().ti2Filter1CarrierHz<<'\n';
    check(std::abs(plugin->get(kFilterBaseCutoffParameters[0])-18000)<.02&&
          std::abs(plugin->audiblePatch().cutoffHz-20480)<.02,"original high cutoff survives capped display");
    check(plugin->audiblePatch().tiModulation.shapeVelocity==patch.tiModulation.shapeVelocity&&
          plugin->audiblePatch().tiModulation.panoramaVelocity==96,"velocity controls survive host snapshot conversion");
    const auto phase=indexOf(*plugin,"tiModulation.unisonLfoPhase");
    check(plugin->audiblePatch().tiModulation.unisonLfoPhase==96 && plugin->param(phase).automatable,
          "linked phase is an editable native control with host state");
    check(kTISoftSoundTargets[21]==phase,"original Soft Knob destination21 reaches linked LFO phase");
    const auto smooth=indexOf(*plugin,"ti2ControlSmoothMode");
    check(plugin->audiblePatch().ti2ControlSmoothMode==20 && !plugin->param(smooth).automatable &&
          plugin->param(smooth).min==0 && plugin->param(smooth).max==20,
          "authored Smooth mode survives the snapshot without advertising complete audible binding");
    const auto saved=plugin->internalSaveState();
    plugin->set(kFilterBaseCutoffParameters[0],4000);step();
    check(std::abs(plugin->audiblePatch().cutoffHz-4000)<.02,"live cutoff edit supersedes retained carrier");
    check(plugin->internalLoadState(saved.data(),saved.size()),"high cutoff project restores");step();
    check(std::abs(plugin->audiblePatch().cutoffHz-20480)<.02,"high cutoff survives project state roundtrip");
    check(plugin->audiblePatch().tiModulation.unisonLfoPhase==96,"linked LFO phase survives project state roundtrip");
    check(plugin->audiblePatch().ti2ControlSmoothMode==20,"authored Smooth target survives project state roundtrip");
    {
        const auto legacy=parameterPrefixState(*plugin,smooth);
        auto restored=std::make_unique<Virion>(false,false);
        restored->set(smooth,11);
        check(restored->internalLoadState(legacy.data(),legacy.size()) && restored->get(smooth)==0,
              "older host state without Smooth metadata retains the frozen Off default");
    }
    patch.ti2Filter1CarrierHz=0;patch.cutoffHz=17000;
    loadPatchFixture(*plugin,valuesForPatch(patch));plugin->reset();step();
    check(std::abs(plugin->audiblePatch().cutoffHz-17000)<.02,"legacy patch without carrier retains its saved cutoff");
    virion::VirusSingle phaserSource;phaserSource.parameters[0]=12;
    phaserSource.parameters[212]=5;phaserSource.parameters[213]=64;phaserSource.parameters[214]=37;
    phaserSource.parameters[215]=80;phaserSource.parameters[216]=127;phaserSource.parameters[217]=64;phaserSource.parameters[218]=64;
    patch.effects=virion::importVirusSingle(phaserSource).patch.effects;
    loadPatchFixture(*plugin,valuesForPatch(patch));plugin->reset();step();
    check(plugin->audiblePatch().effects.ti2PhaserFrequencyRaw==127 &&
          !plugin->audiblePatch().effects.ti2PhaserFrequencyEdited,"original high Phaser coordinate survives a clipped display");
    const auto phaserSaved=plugin->internalSaveState();
    for(unsigned raw:{64u,125u,126u,127u}) {
        plugin->set(kPhaserFrequencyIndex,float(raw));step();
        check(plugin->audiblePatch().effects.ti2PhaserFrequencyRaw==raw &&
              !plugin->audiblePatch().effects.ti2PhaserFrequencyEdited,
              "native Phaser frequency gestures retain all original coordinates including the three high endpoints");
    }
    check(plugin->internalLoadState(phaserSaved.data(),phaserSaved.size()),"original Phaser state restores");step();
    check(plugin->audiblePatch().effects.ti2PhaserFrequencyRaw==127 &&
          !plugin->audiblePatch().effects.ti2PhaserFrequencyEdited,"state restore keeps the original coordinate authoritative");
    {
        Virion::ChoiceRestoreScope restoring(*plugin);
        plugin->set(kPhaserFrequencyIndex,127);plugin->set(kRawPhaserParameters[0],125);
    }
    const auto clippedLegacy=plugin->internalSaveState();
    check(plugin->internalLoadState(clippedLegacy.data(),clippedLegacy.size()),"historical clipped frequency state reloads");step();
    check(plugin->getInt(kPhaserFrequencyIndex)==125 && plugin->audiblePatch().effects.ti2PhaserFrequencyRaw==125,
          "restored original raw125 stays authoritative over a historical display ceiling");
    plugin->set(kPhaserFrequencyIndex,126);step();
    check(plugin->getInt(kRawPhaserParameters[0])==126 && plugin->audiblePatch().effects.ti2PhaserFrequencyRaw==126,
          "a new editor gesture replaces the restored original coordinate");
    const auto oldState=parameterPrefixState(*plugin,5826);
    check(plugin->internalLoadState(oldState.data(),oldState.size()),"pre-recovered-control project loads");step();
    const auto& old=plugin->audiblePatch();
    check(old.effects.ti2PhaserRawValid && !old.effects.ti2PhaserFrequencyEdited && old.tiModulation.unisonLfoPhase==64 &&
          old.tiModulation.shapeVelocity==std::array<std::uint8_t,2>{{64,64}} &&
          old.tiModulation.panoramaVelocity==64 && old.ti2Filter1CarrierHz==0,
          "old project omissions reset later TI playback metadata and migrate Phaser to native editor coordinates");
    for(unsigned axis=0;axis<7;++axis)
        check(virion::ti2_phaser::parameter(old.effects,axis)==unsigned(plugin->getInt(kPhaserParameters[axis])),
              "legacy omitted raw Phaser metadata is rebuilt from the current native editors");
}

void testFixedOsc2PitchState() {
    auto plugin = std::make_unique<Virion>();
    plugin->set(kFilterOsc2PitchDepthIndex, -48);
    const auto full = plugin->internalSaveState();
    const auto legacy = parameterPrefixState(*plugin,kFilterOsc2PitchDepthIndex);
    check(plugin->internalLoadState(legacy.data(),legacy.size()) &&
          plugin->getInt(kFilterOsc2PitchDepthIndex)==0,"a legacy chunk clears the prior dedicated OSC2 pitch depth");
    check(plugin->internalLoadState(full.data(),full.size()) &&
          plugin->getInt(kFilterOsc2PitchDepthIndex)==-48,"MPC state restores a stored signed OSC2 pitch depth");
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
            case 6:mapped=audible.ti2PitchControls && audible.ti2FineRaw==37 &&
                std::abs(audible.detuneCents-100.*37/127.)<1e-6;break;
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
        const auto values=valuesForPatch(withInactiveEditorEffects(p));
        loadPatchFixture(*plugin,values);
        plugin->prepare(48000,128);plugin->process(ctx);
    };
    const auto modeOf=[](const Patch& p,size_t osc){return osc==0?p.oscillator1:osc==1?p.oscillator2:p.oscillator3;};
    load(3);
    for(const int parameter:kSourceShapeParameters)plugin->setNormalised(parameter,.6905f);
    plugin->process(ctx);
    std::array<float,kParamCount> legacyNormals{};
    for(int index=0;index<kParamCount;++index)legacyNormals[size_t(index)]=plugin->getNormalised(index);
    std::array<std::string,kSoftKnobNameEditors.size()> legacySoftNames{};
    std::transform(kSoftKnobNameEditors.begin(),kSoftKnobNameEditors.end(),legacySoftNames.begin(),
        [&](int editor){return plugin->displayText(editor);});
    const auto legacyPatch=plugin->audiblePatch();const auto legacyState=plugin->internalSaveState();
    check(plugin->internalLoadState(legacyState.data(),legacyState.size()),"valid noncanonical normalized legacy choices reload");
    plugin->reset();plugin->process(ctx);plugin->process(ctx);
    for(size_t slot=0;slot<kSoftKnobNameEditors.size();++slot)
        check(plugin->displayText(kSoftKnobNameEditors[slot])==legacySoftNames[slot],
            "legacy choice state retains Soft Knob name text");
    for(int index=0;index<kParamCount;++index)if(durableStateParameter(*plugin,index) &&
        (!kUISkinUsesNativeTabs || virion_ti_soft::forHandle(index)<0) &&
        // Name editor values are runtime display-cache tokens. The actual
        // label and its stored name words are checked independently.
        std::find(kSoftKnobNameEditors.begin(),kSoftKnobNameEditors.end(),index)==kSoftKnobNameEditors.end() &&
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
    auto hyperTables=std::make_unique<ti2::OscillatorTables>();
    std::ifstream hyperInput(mpc::contentPath("ti2-oscillators.tables"),std::ios::binary);
    const bool hasHyperTables=hyperInput && ti2::loadOscillatorTables(hyperInput,*hyperTables);
    for(size_t osc=0;osc<3;++osc) {
        load(3);plugin->set(kClassicDualParameters[osc],.5f/63);plugin->process(ctx);
        check(modeOf(plugin->audiblePatch(),osc)==Waveform::classic && plugin->audiblePatch().classicWaveIds[osc]==0 && std::abs(plugin->audiblePatch().classicWaveBlends[osc]-.5)<1e-5,"first Wave Type edit keeps its requested continuous selection when promoting legacy Triangle");
        load(2);plugin->set(kClassicDualParameters[osc],.5);plugin->process(ctx);
        check(modeOf(plugin->audiblePatch(),osc)==Waveform::classic && std::abs((osc==1?plugin->audiblePatch().pulseWidth2:plugin->audiblePatch().pulseWidth)-.25)<1e-6,"first Pulse Width edit promotes the audible legacy pulse");
        load(1);
        const std::array<const char*,3> hyperIds{{"hyper0.enabled","hyper1.enabled","hyper2.enabled"}};
        const auto beforeHyper=plugin->audiblePatch();
        auto requestedHyper=beforeHyper;requestedHyper.ti2HyperSaw[osc]=true;
        const bool supportsHyper=Engine::supportsTI2HyperSawResources(requestedHyper,
            hasHyperTables?hyperTables.get():nullptr);
        const int hyperParameter=indexOf(*plugin,hyperIds[osc]);
        plugin->set(hyperParameter,1);plugin->process(ctx);
        check(plugin->getBool(hyperParameter),"HyperSaw authoring survives resource admission");
        check(plugin->ready()==supportsHyper,"HyperSaw selection follows actual native resource admission");
        if(supportsHyper)
            check(plugin->audiblePatch().ti2HyperSaw[osc],"admitted HyperSaw remains enabled before Classic selection");
        else
            check(samePatch(beforeHyper,plugin->audiblePatch()),
                  "unavailable HyperSaw retains the prior audible patch without admitting a substitute");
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
    // Freeze the original IDs and float range/default/skew bits, including
    // the normalized four-choice aliases. Retired modulation IDs are inert.
    uint64_t fingerprint=14695981039346656037ULL;
    const auto byte=[&](uint8_t value){fingerprint=(fingerprint^value)*1099511628211ULL;};
    const std::array<std::pair<const char*,float>,8> migratedEnvelopes{{
        {"amplitude.attack",10},{"amplitude.decay",150},{"amplitude.sustain",65},{"amplitude.release",250},
        {"filterEnvelope.attack",5},{"filterEnvelope.decay",250},{"filterEnvelope.sustain",0},{"filterEnvelope.release",200}}};
    unsigned envelopeMigrations=0;
    unsigned velocityMigrations=0,phaserMigrations=0,equalizerMigrations=0,characterMigrations=0,pitchDistortionMigrations=0;
    struct PhaserMigration {const char* id;std::array<float,4> old;float nativeDefault;};
    const std::array<PhaserMigration,7> phaserRanges{{
        {"effects.phaserStages",{1,6,4,1},3},{"effects.phaserMix",{0,100,0,1},0},
        {"effects.phaserRateHz",{.01f,20,.3f,1},57},{"effects.phaserDepth",{0,100,80,1},102},
        {"effects.phaserFrequencyHz",{20,18000,1000,1},72},{"effects.phaserFeedback",{-95,95,0,1},64},
        {"effects.phaserSpread",{0,100,100,1},127}}};
    const std::array<PhaserMigration,7> equalizerRanges{{
        {"effects.eqLowGainDb",{-24,24,0,1},64},{"effects.eqLowFrequencyHz",{20,2000,80,1},42},
        {"effects.eqMidGainDb",{-24,24,0,1},64},{"effects.eqMidFrequencyHz",{20,20000,1000,1},72},
        {"effects.eqMidQ",{.1f,12,1,1},61},{"effects.eqHighGainDb",{-24,24,0,1},64},
        {"effects.eqHighFrequencyHz",{1000,20000,6000,1},76}}};
    const std::array<PhaserMigration,14> pitchDistortionRanges{{
        {"oscillator3Semitones",{-96,96,0,1},64},{"unisonDetuneCents",{0,100,12,1},15},
        {"unisonStereoSpread",{0,100,70,1},89},{"detuneCents",{-100,100,7,1},9},
        {"oscillator1Semitones",{-96,96,0,1},64},{"oscillator2Semitones",{-96,96,0,1},64},
        {"pan",{-100,100,0,1},64},{"ti2TransposeRaw",{0,127,64,1},64},
        {"effects.drive",{1,20,1,1},0},{"effects.distortionMix",{0,100,0,1},0},
        {"effects.distortionHighCutHz",{20,20000,20000,1},127},
        {"effects.distortionTreble",{0,100,0,1},0},{"effects.distortionTone",{-100,100,0,1},64},
        {"effects.distortionQuality",{1,4,2,1},127}}};
    for(int index=0;index<4351;++index) {
        if(isRetiredLegacyModulationParameter(index))continue;
        const auto& p=plugin->param(index);
        for(unsigned char value:p.id)byte(value);byte(0);
        // FILTER opens on Common and the FX selectors open on the first
        // active mode. Verify those editor defaults separately.
        const bool filterSettings=p.id=="ui.filter.settings";
        if(filterSettings)check(p.def==1.0f && !p.automatable,"FILTER opens on its Common page");
        const bool activeModeDefault=p.id=="effects.filterBankType" || p.id=="effects.atomizerMode";
        if(activeModeDefault)check(p.def==1.0f,"FX selector defaults to its first active mode");
        std::array<float,4> metadata{{p.min,p.max,(filterSettings||activeModeDefault)?0.f:p.def,p.skew}};
        if(p.id=="effects.expanded") {
            check(p.min==0 && p.max==1 && p.def==1 && p.skew==1,
                  "the retained FX parameter has the new default and its existing range");
            metadata[2]=0.f; // Compare every other legacy default against its stored fingerprint.
        }
        if(p.id=="amplitudeVelocityAmount") {
            check(p.min==0 && p.max==127 && p.def==127 && p.skew==1,
                  "amplitude velocity exposes original raw188 coordinates");
            metadata={-100,100,100,1};++velocityMigrations;
        }
        for(const auto& migration:phaserRanges)if(p.id==migration.id) {
            check(p.min==0 && p.max==(p.id=="effects.phaserStages"?5:127) && p.def==migration.nativeDefault && p.skew==1,
                  "authorized Phaser migration exposes original coordinate range and migrated default");
            metadata=migration.old;++phaserMigrations;
        }
        for(const auto& migration:equalizerRanges)if(p.id==migration.id) {
            check(p.min==0 && p.max==127 && p.def==migration.nativeDefault && p.skew==1,
                  "authorized EQ migration exposes original integer coordinates and native default");
            metadata=migration.old;++equalizerMigrations;
        }
        for(const auto& migration:pitchDistortionRanges)if(p.id==migration.id) {
            check(p.min==0 && p.max==127 && p.def==migration.nativeDefault && p.skew==1,
                  "authorized pitch/distortion ranges expose their original native coordinates");
            metadata=migration.old;++pitchDistortionMigrations;
        }
        if(p.id=="effects.characterAmount"||p.id=="effects.characterTuneHz") {
            const bool tune=p.id=="effects.characterTuneHz";
            check(p.min==0&&p.max==127&&p.def==(tune?52:0)&&p.skew==1,
                  "authorized Character migration exposes original receiver coordinates");
            metadata=tune?std::array<float,4>{20,1000,100,1}:std::array<float,4>{0,100,0,1};
            ++characterMigrations;
        }
        for(const auto& migration:migratedEnvelopes)if(p.id==migration.first) {
            const bool sustain=p.id.find("sustain")!=std::string::npos;
            const float expected=float(std::lround(sustain?migration.second*1.27:std::log2(1.+migration.second)*127/14));
            check(p.min==0 && p.max==127 && p.def==expected && p.skew==1,
                  "authorized envelope migration exposes original coordinates with a converted native default");
            // Freeze every other original field using the historical metadata
            // for these eight explicitly authorized range migrations only.
            metadata={0,sustain?100.f:30000.f,migration.second,sustain?1.f:.25f};
            ++envelopeMigrations;
        }
        for(float value:metadata) {
            uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
            for(unsigned shift=0;shift<32;shift+=8)byte(uint8_t(bits>>shift));
        }
    }
    check(envelopeMigrations==8,"all authorized native envelope ranges are verified separately");
    check(phaserMigrations==7,"all seven authorized Phaser ranges are verified separately");
    check(equalizerMigrations==7,"all seven authorized EQ ranges are verified separately");
    check(characterMigrations==2,"both authorized Character ranges are verified separately");
    check(velocityMigrations==1,"native amplitude velocity migration is verified separately");
    check(pitchDistortionMigrations==14,"all authorized pitch/distortion metadata migrations are verified separately");
    check(fingerprint==0x26c1fba0b684b7bfULL,"surviving original parameter IDs, ranges, defaults and skews remain stable");
    for(int index=4351;index<4363;++index) {
        const auto& p=plugin->param(index);
        for(unsigned char value:p.id)byte(value);byte(0);
        for(float value:{p.min,p.max,p.def,p.skew}) {
            uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
            for(unsigned shift=0;shift<32;shift+=8)byte(uint8_t(bits>>shift));
        }
    }
    check(fingerprint==0x827a0ae93c4abc4dULL,"surviving pre-FM parameter IDs, ranges, defaults and skews remain stable");
    for(int index=4363;index<4366;++index) {
        const auto& p=plugin->param(index);
        for(unsigned char value:p.id)byte(value);byte(0);
        for(float value:{p.min,p.max,p.def,p.skew}) {
            uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
            for(unsigned shift=0;shift<32;shift+=8)byte(uint8_t(bits>>shift));
        }
    }
    check(fingerprint==0x872f3f8403df4c0fULL,"surviving pre-retention parameter IDs, ranges, defaults and skews remain stable");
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
    base=withInactiveEditorEffects(base);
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
        check(plugin->getBool(kOscillatorNativeRequiredParameters[osc])==(type!=0),"explicit native resource requirement is saved per source");
        const unsigned mask=type>=2?1u<<osc:0;
        if(plugin->ready())check(plugin->sourcePhaseRoutingMask()==mask,"new native phase routing is scoped to the selected PWM/grain source");
        check(!changed.ti2WavePhase && !changed.ti2WaveBootstrap,"type selection preserves both global phase and bootstrap policies");
        for(size_t other=0;other<3;++other)if(other!=osc)
            check(modeOf(changed,other)==modeOf(before,other) && changed.ti2HyperSaw[other]==before.ti2HyperSaw[other] && changed.ti2WavePWM[other]==before.ti2WavePWM[other] && changed.ti2GrainMode[other]==before.ti2GrainMode[other],"type selection preserves the other sources' native algorithms");
        if(!plugin->nativeOscillatorsReady() && type!=0)check(!plugin->ready(),"explicit native algorithms require resources instead of silently using a fallback");
        if(plugin->ready())check(modeOf(plugin->audiblePatch(),osc)==modeOf(changed,osc),"accepted type choice reaches the audible native engine");
        const auto saved=plugin->internalSaveState();
        check(plugin->internalLoadState(saved.data(),saved.size()),"eight-type source state reloads");plugin->reset();plugin->process(ctx);
        check(samePatch(changed,requested()) && plugin->getInt(kOscillatorTypeParameters[osc])==type,"source algorithm and native metadata survive state restoration");
        check(plugin->getBool(kOscillatorNativeRequiredParameters[osc])==(type!=0),"restored source state retains its scoped native routing requirement");
        if(plugin->ready())check(plugin->sourcePhaseRoutingMask()==mask,"the scoped routing reaches the accepted restored source");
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
    auto legacyBase=base;
    legacyBase.effects.filterBankType=0;legacyBase.effects.atomizerMode=0;
    loadPatchFixture(*plugin,valuesForPatch(legacyBase));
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
    const auto routingMatches=[&](unsigned expected) {
        unsigned mask=0;
        for(unsigned source=0;source<3;++source)
            if(plugin->getBool(kOscillatorNativeRequiredParameters[source]) && plugin->getInt(kOscillatorTypeParameters[source])>=2)
                mask|=1u<<source;
        // Only a resource-backed patch can replace the running engine mask.
        return mask==expected && (!plugin->ready() || plugin->sourcePhaseRoutingMask()==expected);
    };
    Patch base;base.oscillator1=base.oscillator2=base.oscillator3=Waveform::wavetable;base.oscillator3Level=.1;
    base.filter1Mode=base.filter2Mode=FilterMode::bypass;base.wavetableSharpness={17,38,79};base.ti2WaveFmMode=76;
    base.wavetableInterpolation={false,true,false};
    const auto load=[&] {
        const auto values=valuesForPatch(base);
        loadPatchFixture(*plugin,values);
        plugin->prepare(48000,128);plugin->process(ctx);
    };
    load();
    for(const int index:kWavetableInterpolateParameters)
        check(plugin->hostParameter(index)==-1 && !plugin->param(index).automatable,
              "legacy interpolation switches are absent from the host interface");
    check(requested().wavetableInterpolation==base.wavetableInterpolation,
          "loading the saved patch preserves nondefault portable interpolation flags");
    check(kWavetableFMModeUIIndex>=4363 && plugin->param(kWavetableFMModeUIIndex).choices==std::vector<std::string>{"Frequency","Phase"},"wavetable FM mode appends a two-choice frontend alias");
    check(plugin->param(kTI2WaveFMModeIndex).min==0 && plugin->param(kTI2WaveFMModeIndex).max==127,"legacy raw FM mode keeps its complete stored range");
    check(plugin->getInt(kWavetableFMModeUIIndex)==1 && plugin->getInt(kTI2WaveFMModeIndex)==76,"loaded raw FM metadata derives a Phase label without canonical rewrites");
    const auto before=requested();plugin->process(ctx);plugin->process(ctx);
    check(samePatch(before,requested()) && routingMatches(0),"loaded Interpolation/FM values retain the existing wavetable backend");
    for(size_t osc=0;osc<3;++osc)check(!plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"derived native control displays do not opt loaded sources into native playback");
    for(size_t osc=0;osc<3;++osc) {
        load();plugin->set(kWavetableSharpnessParameters[osc],83);plugin->process(ctx);
        check(requested().wavetableSharpness[osc]==83,"Interpolation edits reach the canonical native index sharpness field");
        check(routingMatches(1u<<osc),"Interpolation selects only its ordinary wavetable source's native phase path");
        for(size_t other=0;other<3;++other)check(plugin->getBool(kOscillatorNativeRequiredParameters[other])==(other==osc),"Interpolation preserves every other source's backend policy");
        check(!requested().ti2WavePhase && !requested().ti2WaveBootstrap,"Interpolation does not change global phase/bootstrap flags");
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
        check(plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"reselecting an edited wavetable preserves its audible native controls");
        for(const int away:{0,1}) {
            plugin->set(kOscillatorTypeParameters[osc],float(away));plugin->process(ctx);
            check(requested().wavetableSharpness[osc]==83,"inactive wavetable Interpolation retains its stored value");
            plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
            check(routingMatches(1u<<osc),"returning from Classic/HyperSaw restores the edited wavetable's native control behavior");
        }
        plugin->set(kOscillatorTypeParameters[osc],0);plugin->process(ctx);
        plugin->setNormalised(kWavetableNativeOptInParameters[osc],.8f);plugin->process(ctx);
        const float optInNormal=plugin->getNormalised(kWavetableNativeOptInParameters[osc]);
        const auto inactive=plugin->internalSaveState();
        check(plugin->internalLoadState(inactive.data(),inactive.size()),"inactive wavetable opt-in state reloads");plugin->reset();plugin->process(ctx);
        check(plugin->getNormalised(kWavetableNativeOptInParameters[osc])==optInNormal && !plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"inactive saved opt-in preserves exact normalized bits without enabling the current Classic source");
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
        check(routingMatches(1u<<osc),"restoring an inactive wavetable opt-in re-enables its native controls when selected");
        const auto saved=plugin->internalSaveState();const auto edited=requested();
        check(plugin->internalLoadState(saved.data(),saved.size()),"edited Interpolation state reloads");plugin->reset();plugin->process(ctx);
        check(samePatch(edited,requested()) && routingMatches(1u<<osc),"state restore preserves an explicitly edited wavetable's native routing");
    }
    load();plugin->set(kTI2WaveFMAmountIndex,91);plugin->process(ctx);
    check(requested().ti2WaveFmAmount==91 && routingMatches(2),"FM Amount reaches its native field and enables only OSC2's native phase path");
    check(!plugin->getBool(kOscillatorNativeRequiredParameters[0]) && !plugin->getBool(kOscillatorNativeRequiredParameters[2]),"OSC2 FM does not enable the other source backends");
    plugin->set(kOscillatorTypeParameters[1],0);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],2);plugin->process(ctx);
    check(requested().ti2WaveFmAmount==91 && routingMatches(2),"returning to wavetable restores the saved native FM Amount behavior");
    load();plugin->setNormalised(kWavetableFMModeUIIndex,.8f);plugin->process(ctx);
    check(requested().ti2WaveFmMode==1 && routingMatches(2),"Phase mode selects native raw mode1 and enables OSC2");
    const float modeNormal=plugin->getNormalised(kWavetableFMModeUIIndex);const auto phaseState=plugin->internalSaveState();
    check(plugin->internalLoadState(phaseState.data(),phaseState.size()),"FM mode state reloads");plugin->reset();plugin->process(ctx);
    check(plugin->getNormalised(kWavetableFMModeUIIndex)==modeNormal && routingMatches(2),"valid noncanonical FM mode normalization and native routing restore exactly");
    plugin->set(kWavetableFMModeUIIndex,0);plugin->process(ctx);
    check(requested().ti2WaveFmMode==0,"Frequency mode selects native raw mode0");
    plugin->set(kOscillatorTypeParameters[1],1);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],2);plugin->process(ctx);
    check(requested().ti2WaveFmMode==0 && routingMatches(2),"returning from HyperSaw retains native FM mode behavior");
    load();plugin->set(kTI2WaveFMModeIndex,127);plugin->process(ctx);
    check(plugin->getInt(kWavetableFMModeUIIndex)==1 && plugin->getInt(kTI2WaveFMModeIndex)==127 && routingMatches(0),"legacy raw FM clients retain their metadata/backend policy while the display derives Phase");
    load();plugin->set(kOscillatorTypeParameters[1],3);plugin->process(ctx);
    plugin->set(kTI2WaveFMAmountIndex,91);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],0);plugin->process(ctx);
    plugin->set(kOscillatorTypeParameters[1],2);plugin->process(ctx);
    check(plugin->getBool(kWavetableNativeOptInParameters[1]) && routingMatches(2),"shared native table controls edited in PWM remain active when returning to ordinary wavetable");
    for(const int count:{4363,4366}) {
        load();plugin->set(kWavetableSharpnessParameters[0],83);plugin->process(ctx);
        // This prefix predates the searchable browser/scroll state. Capture
        // its legacy viewport, rather than asynchronous searchable rows that
        // the legacy restore deliberately rebuilds in a different order.
        plugin->set(kBrowserCategoryIndex,0);
        plugin->set(kBrowserPageIndex,0);
        const auto browserTick=plugin->visualWorkerTick();
        for(unsigned tick=0;tick<1000 && plugin->visualWorkerTick()<browserTick+2;++tick)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(plugin->visualWorkerTick()>=browserTick+2,"legacy viewport settles before prefix capture");
        plugin->process(ctx);
        // Keep these edits pending until the legacy chunk is captured.
        plugin->setNormalised(kSourceTypeParameters[0],.45f);
        plugin->setNormalised(kWavetableFMModeUIIndex,.8f);
        std::vector<float> normals(size_t(count),0);
        for(int index=0;index<count;++index)normals[size_t(index)]=plugin->getNormalised(index);
        const auto oldNative=parameterPrefixState(*plugin,count);
        plugin->set(kOscillatorTypeParameters[0],0);plugin->process(ctx);
        check(plugin->internalLoadState(oldNative.data(),oldNative.size()),"pre-retention native wavetable chunk reloads");plugin->reset();plugin->process(ctx);
        std::array<bool,kParamCount> migratedEffects{};
        for(const auto effect:kSwitchedEffectModes)if(effect.mode<count && normals[size_t(effect.mode)]==0) {
            check(plugin->getInt(effect.mode)==1 && !plugin->getBool(effect.enabled),
                  "old Off selector becomes first active type with its switch off");
            migratedEffects[size_t(effect.mode)]=true;
        }
        for(int index=0;index<count;++index) {
            const auto& id=plugin->param(index).id;
            // The browser rebuilds the displayed rows from the restored filter and scroll.
            if(id.rfind("visual.",0)==0 || id.rfind("browser.row.",0)==0 || migratedEffects[size_t(index)])continue;
            if(plugin->getNormalised(index)!=normals[size_t(index)])
                std::cerr<<"Legacy native wavetable state changed "<<id<<'\n';
            check(plugin->getNormalised(index)==normals[size_t(index)],"old 4363/4366 chunks retain stored control values during opt-in migration");
        }
        check(plugin->getBool(kWavetableNativeOptInParameters[0]) && routingMatches(1),"old active native wavetable requirement migrates into its saved opt-in");
        plugin->set(kOscillatorTypeParameters[0],0);plugin->process(ctx);
        plugin->set(kOscillatorTypeParameters[0],2);plugin->process(ctx);
        check(routingMatches(1),"migrated native wavetable controls survive a later type switch");
        for(const int oldType:{0,1,3}) {
            load();plugin->set(kOscillatorTypeParameters[0],float(oldType));plugin->process(ctx);
            const auto oldOther=parameterPrefixState(*plugin,count);
            plugin->set(kOscillatorTypeParameters[0],2);plugin->process(ctx);
            plugin->set(kWavetableSharpnessParameters[0],83);plugin->process(ctx);
            check(plugin->getBool(kWavetableNativeOptInParameters[0]),"old-chunk test starts with a newer saved wavetable opt-in");
            check(plugin->internalLoadState(oldOther.data(),oldOther.size()),"old non-wavetable chunk reloads");plugin->reset();plugin->process(ctx);
            check(!plugin->getBool(kWavetableNativeOptInParameters[0]),"old other-source chunks clear newer stale wavetable opt-in history");
            plugin->set(kOscillatorTypeParameters[0],2);plugin->process(ctx);
            check(plugin->getBool(kWavetableNativeOptInParameters[0]) && routingMatches(1),"an explicit wavetable selection requests the native backend after old other-source chunks");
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
    unsigned available=0;while(available<100 && !library->has(available))++available;
    check(available<100,"partial native-wave fixture contains at least one decoded identity");
    auto plugin=std::make_unique<Virion>();check(plugin->nativeOscillatorsReady(),"partial but valid native resource pair installs");
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    for(size_t osc=0;osc<3;++osc) {
        Patch p;p.filter1Mode=p.filter2Mode=FilterMode::bypass;p.oscillator3Level=.1;
        p.wavetableIds[osc]=uint8_t(missing);
        auto beforeSelection=valuesForPatch(p);
        beforeSelection[size_t(kWavetableChosenParameters[osc])]=1;
        const std::array<Waveform*,3> waveforms{&p.oscillator1,&p.oscillator2,&p.oscillator3};
        *waveforms[osc]=Waveform::wavetable;
        const auto portable=valuesForPatch(p);
        const auto loadPortable=[&] {
            loadPatchFixture(*plugin,portable);
            plugin->reset();plugin->prepare(48000,128);plugin->process(ctx);
            check(plugin->ready() && !plugin->getBool(kOscillatorNativeRequiredParameters[osc]),"an old portable wavetable state retains its authored sample library");
        };
        const auto checkMissing=[&] {
            check(!plugin->ready(),"a native wavetable selection rejects a missing decoded identity");
            check(plugin->sourcePhaseRoutingMask()==0,"rejected native wavetable cannot change the active source routing mask");
            std::string text;check(plugin->formatValue(kResourceStatusIndex,plugin->get(kResourceStatusIndex),text) && text=="MISSING NATIVE WAVETABLE","edited wavetable identifies its missing native identity");
        };
        loadPatchFixture(*plugin,beforeSelection);
        plugin->reset();plugin->prepare(48000,128);plugin->process(ctx);
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);
        check(plugin->getBool(kWavetableNativeOptInParameters[osc]),"a fresh explicit wavetable type selection records native intent");
        checkMissing();
        loadPortable();
        plugin->set(kWavetableSharpnessParameters[osc],83);plugin->process(ctx);checkMissing();
        plugin->set(kOscillatorTypeParameters[osc],0);plugin->process(ctx);
        plugin->set(kOscillatorTypeParameters[osc],2);plugin->process(ctx);checkMissing();
        loadPortable();
        if(osc==1) {
            plugin->set(kTI2WaveFMAmountIndex,73);plugin->process(ctx);checkMissing();loadPortable();
            plugin->set(kWavetableFMModeUIIndex,1);plugin->process(ctx);checkMissing();loadPortable();
        }
        for(int type=3;type<8;++type) {
            plugin->set(kOscillatorTypeParameters[osc],float(type));plugin->process(ctx);
            check(!plugin->ready(),"explicit PWM/grain/formant rejects missing decoded identity even with sampled fallback");
            // resource.status keeps its original stored 0..1 range; the
            // formatter reads the actual internal error code.
            std::string text;check(plugin->formatValue(kResourceStatusIndex,plugin->get(kResourceStatusIndex),text) && text=="MISSING NATIVE WAVETABLE","missing decoded native identity is identified honestly");
        }
    }

    Patch imported;
    imported.filter1Mode=imported.filter2Mode=FilterMode::bypass;
    imported.oscillator1=Waveform::wavetable;
    imported.ti2OriginalParameters.present=true;
    imported.ti2OriginalParameters.values[0]=12;
    imported.ti2OriginalParameters.values[286]=2;
    imported.ti2OriginalParameters.values[19]=uint8_t(available);
    imported.wavetableIds[0]=uint8_t(available);
    // Simulate older project state that retains the original record but lacks
    // the per-source native option and the global phase compatibility flag.
    loadPatchFixture(*plugin,valuesForPatch(imported));
    plugin->reset();plugin->prepare(48000,128);plugin->process(ctx);
    check(plugin->ready() && !plugin->getBool(kOscillatorNativeRequiredParameters[0]),"a retained TI wavetable uses the decoded library without a UI opt-in");
    plugin->set(kWavetableSharpnessParameters[0],83);plugin->process(ctx);
    check(plugin->ready() && plugin->sourcePhaseRoutingMask()==1,"the last successful preset has a nonzero committed routing mask");
    imported.ti2OriginalParameters.values[19]=uint8_t(missing);
    imported.wavetableIds[0]=uint8_t(missing);
    loadPatchFixture(*plugin,valuesForPatch(imported));
    plugin->reset();plugin->process(ctx);
    check(plugin->getInt(kWavetableIdParameters[0])==int(missing),"the restored wavetable identity survives host state loading");
    check(!plugin->getBool(kOscillatorNativeRequiredParameters[0]),"the retained wavetable fixture keeps its legacy resource flags");
    check(!plugin->ready(),"a retained TI wavetable rejects the missing decoded identity despite sampled data");
    check(plugin->sourcePhaseRoutingMask()==1,"a rejected preset restore leaves the last committed routing mask intact");
    std::string description;
    check(plugin->formatValue(kResourceStatusIndex,plugin->get(kResourceStatusIndex),description) && description=="MISSING NATIVE WAVETABLE","a retained TI wavetable reports the missing identity");
}

void testOscillatorOutputAdmission(bool ready) {
    using namespace virion;
    auto plugin=std::make_unique<Virion>(false,false);
    Patch patch;
    patch.oscillator1=Waveform::saw;
    patch.oscillator2=Waveform::pulse;
    patch.oscillator3Routing=Oscillator3Routing::off;
    patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
    patch.amplitude={0,0,1,0};
    patch.gain=.05;
    patch.ti2OscillatorMix=patch.ti2OutputHighpass=true;
    patch.ti2OriginalParameters.present=true;
    patch.ti2OriginalParameters.values[0]=12;
    loadPatchFixture(*plugin,valuesForPatch(patch));
    plugin->set(kEngineThreadIndex,0);
    plugin->prepare(48000,128);
    std::array<float,128> left{},right{};float* output[]{left.data(),right.data()};
    const auto note=mpc::MidiEvent::noteOn(0,69,100);
    mpc::ProcessContext ctx;ctx.outputs=output;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    plugin->process(ctx);
    ctx.midi=&note;ctx.numMidiEvents=1;
    plugin->process(ctx);
    std::string status;
    check(plugin->formatValue(kResourceStatusIndex,plugin->get(kResourceStatusIndex),status),"MPC formats the oscillator output resource status");
    if(plugin->ready()!=ready)std::cerr<<"Expected MPC ready="<<ready<<", status="<<status<<'\n';
    check(plugin->ready()==ready,"retained TI2 output resource admission reaches ordinary MPC processing");
    check(status==(ready?"READY":"MISSING NATIVE OSCILLATOR TABLES"),"MPC identifies missing oscillator output resources");
    ctx.midi=nullptr;ctx.numMidiEvents=0;
    plugin->process(ctx);
    check((energy(left.data(),left.size())>0)==ready,"MPC only renders the retained patch when its resources are complete");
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
    const auto search=[&](std::string_view query) {
        check(plugin.getInt(kSharedChoiceOpen)==2,"a matrix field opens the searchable list");
        write(kSoftDestinationPickerCommand,4);
        for(unsigned char letter:query)write(kSoftDestinationPickerCommand,float(letter));
        write(kSoftDestinationPickerCommand,13);
        for(size_t row=0;row<7;++row)
            if(text(kSharedChoiceRows[row])==query)return row;
        check(false,"the choice is present in its filtered result list");
        return size_t(0);
    };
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
    check(plugin.getBool(kTIRawMatrixEnabledIndex) && plugin.hostParameter(kMatrixNativeView)<0,
          "factory presets use the single TI matrix");
    const int closedChoice=kChoiceOpenForParameter[size_t(ti.destinations[2].input)];
    const int closedHost=plugin.hostParameter(closedChoice);
    check(closedHost>=0 && !plugin.getBool(kSharedChoiceOpen),"the matrix picker starts closed");
    effect.setParameter(&effect,closedHost,.006f);
    check(plugin.getNormalised(closedChoice)==0.f && !plugin.getBool(kSharedChoiceOpen),
          "a fractional host write to a closed picker saves the canonical Off value");
    auto source=choosePanel(ti.source.input);
    check(text(kSoftDestinationPickerSearchText)=="Search sources...","Source opens with its search hint");
    write(kSharedChoiceCursor,12);
    const int sourceOption=plugin.getInt(source.cursor);
    const auto& sourceName=plugin.param(source.cursor).choices[size_t(sourceOption)];
    const int highlighted=plugin.getInt(kSharedChoicePage)-1;
    check(plugin.getInt(kSharedChoiceCursor)==12 && highlighted>=0 &&
          highlighted<VirionMatrixChoiceSearch::visibleRows &&
          text(kSharedChoiceRows[size_t(highlighted)])==sourceName,
          "the wheel scrolls the source list and highlights the chosen TI ordinal");
    const size_t sourceRow=search(sourceName);
    const int oldSource=plugin.getInt(tiRaw.source);
    write(kBrowserSelectRows[sourceRow],1);
    check(plugin.getInt(tiRaw.source)==oldSource &&
          plugin.getInt(kSharedChoicePage)==int(sourceRow+1) && plugin.getInt(source.cursor)==sourceOption,
          "touch highlights a filtered source without changing the matrix");
    const auto openState=plugin.internalSaveState();
    write(kSoftDestinationPickerCommand,5);
    check(plugin.internalLoadState(openState.data(),openState.size()) &&
          plugin.getInt(kSharedChoiceOpen)==2 && plugin.getInt(kSharedChoiceCursor)==12 &&
          plugin.getInt(source.cursor)==sourceOption && text(kSoftDestinationPickerSearchText)=="Search sources...",
          "project restore reopens the source picker at its saved choice with a cleared search");
    write(kSharedChoiceConfirm,1);process();
    check(!plugin.getBool(kSharedChoiceOpen) && plugin.getInt(tiRaw.source)==int(kTIMatrixSourceCodes[size_t(sourceOption)]),
          "wheel confirmation applies the TI source to the canonical patch");
    effect.setParameter(&effect,plugin.hostParameter(kMatrixQLinks[12]),plugin.param(ti.source.input).toNormalised(1));
    process();
    check(plugin.getInt(tiRaw.source)==int(kTIMatrixSourceCodes[1]) && !plugin.getBool(kSharedChoiceOpen),
          "the Source Q-Link edits the actual TI source independently of the picker");
    auto destination=choosePanel(ti.destinations[0].input);
    check(text(kSoftDestinationPickerSearchText)=="Search destinations...",
          "switching from Source to Destination updates the search hint");
    const auto initialPhase=std::find(kTIMatrixDestinationCodes.begin(),kTIMatrixDestinationCodes.end(),88);
    check(kTIMatrixDestinationCodes.size()==128 && initialPhase!=kTIMatrixDestinationCodes.end() &&
          plugin.param(destination.cursor).choices[size_t(initialPhase-kTIMatrixDestinationCodes.begin())]=="Osc Initial Phase",
          "the TI destination picker includes the recovered original initial-phase receiver");
    const size_t last=search(plugin.param(destination.cursor).choices.back());
    const int oldDestination=plugin.getInt(tiRaw.destinations[0]);
    write(kBrowserSelectRows[last],1);process();
    check(plugin.getInt(tiRaw.destinations[0])==oldDestination &&
          plugin.getInt(kSharedChoicePage)==int(last+1),"touch highlights a destination before confirmation");
    write(kSharedChoiceConfirm,1);process();
    check(!plugin.getBool(kSharedChoiceOpen) &&
          plugin.getInt(tiRaw.destinations[0])==int(kTIMatrixDestinationCodes.back()),
          "touch applies the selected canonical destination");
    for(unsigned code:{114u,115u,116u}) {
        const auto entry=std::find(kTIMatrixDestinationCodes.begin(),kTIMatrixDestinationCodes.end(),code);
        check(entry!=kTIMatrixDestinationCodes.end(),"each documented Arp destination remains in the TI matrix");
        choosePanel(ti.destinations[0].input);
        const size_t row=search(plugin.param(destination.cursor).choices[size_t(entry-kTIMatrixDestinationCodes.begin())]);
        write(kBrowserLoads[row],1);process();
        check(plugin.getInt(tiRaw.destinations[0])==int(code),"the Arp destination retains its TI ordinal");
    }

    const int link=kMatrixQLinks[13];
    effect.setParameter(&effect,plugin.hostParameter(link),plugin.param(ti.amounts[0]).toNormalised(23));
    process();
    check(plugin.getInt(tiRaw.amounts[0])==23,"Q-Link edits the visible TI depth");
    choosePanel(ti.destinations[0].input);
    const size_t off=search("Off");
    write(kBrowserSelectRows[off],1);
    write(kSharedChoiceConfirm,1);
    const auto pendingOff=plugin.internalSaveState();
    check(plugin.internalLoadState(pendingOff.data(),pendingOff.size()) &&
          plugin.getInt(tiRaw.destinations[0])==0,
          "saving a pending TI destination restores its exact Off ordinal");

    for(const char* field:{"filterEnvelopeOctaves","keyTracking","velocityToCutoff",
                           "ti2ClassicFilters","ti2Serial6","ti2ParallelMix","analogDriveRaw"})
        check(plugin.hostParameter(indexOf(plugin,field))<0,"non-TI filter fields are absent from the host interface");
    plugin.set(kFilterRoutingIndex,float(virion::FilterRouting::serial6));
    const int filter=kFilterModeParameters[0];
    plugin.set(filter,float(virion::FilterMode::highpass24));
    auto filterChoice=choosePanel(filter);
    check(filterChoice.count==11 && plugin.getInt(kSharedChoiceCursor)==3 &&
          text(kSharedChoiceRows[3])=="> HP24",
          "Filter 1 opens on its stored 24 dB option");
    const int original=plugin.getInt(filter);
    write(kSharedChoiceCursor,2);
    write(kSharedChoiceCommand,13);
    process();
    check(plugin.getInt(filter)==original && !plugin.getBool(kSharedChoiceOpen),
          "closing the filter picker cancels a browsed choice");
    for(size_t which=0;which<kFilterModeParameters.size();++which) {
        const int mode=kFilterModeParameters[which],knob=kFilterModeCursors[which];
        const auto modeMenu=choosePanel(mode);
        check(modeMenu.count==(which?7:11) && text(kSharedChoiceRows[1])=="LP24" &&
              text(kSharedChoiceRows[6])=="Bypass","each filter offers its original slope and bypass options");
        write(kSharedChoiceCursor,0);
        write(kSharedChoiceConfirm,1);
        process();
        check(plugin.getInt(mode)==int(virion::FilterMode::lowpass12) &&
              (plugin.getInt(kFilterSlopeOverridesIndex)&(1<<which)),
              "selecting LP12 saves an explicit 12 dB slope even with Serial 6 routing");
        write(knob,3);
        process();
        check(!plugin.getBool(kSharedChoiceOpen) && text(knob)=="HP24" &&
              plugin.getInt(mode)==int(virion::FilterMode::highpass24),
              "the physical mode Q-Link selects HP24 without opening its picker");
    }
    choosePanel(kFilterRoutingIndex);
    check(text(kSharedChoiceRows[1])=="> Serial 6" && text(kSharedChoiceRows[2])=="Parallel 4",
          "Routing uses the TI menu order");
    write(kSharedChoiceCursor,0);
    write(kSharedChoiceConfirm,1);
    process();
    check(plugin.getInt(kFilterRoutingIndex)==int(virion::FilterRouting::serial) &&
          !plugin.getBool(kLegacyFilterSerial6Index) && plugin.getInt(filter)==int(virion::FilterMode::highpass24),
          "routing changes preserve an explicitly selected independent slope");
    const auto oldFilters=parameterPrefixState(plugin,kFilterSlopeOverridesIndex);
    check(plugin.internalLoadState(oldFilters.data(),oldFilters.size()) &&
          !plugin.getInt(kFilterSlopeOverridesIndex),"older host chunks restore routing-controlled filter slopes");
    process();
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
    std::cout<<"PASS: searchable matrix sources and destinations, staged touch and wheel confirmation, recall and matrix Q-Links\n";
}

void testMatrixDestinationSearchDelivery() {
    CachedHost host;
    AEffect effect{};
    auto plugin=std::make_unique<Virion>(true,false);
    effect.user=&host;effect.object=plugin.get();
    effect.getParameter=&virionGetParameter;effect.setParameter=&virionSetParameter;
    plugin->effect_=&effect;plugin->host_=&CachedHost::callback;
    plugin->prepare(48000,32);
    plugin->setProgram(0);
    const auto write=[&](int index,float plain) {
        const int physical=plugin->hostParameter(index);
        check(physical>=0,"matrix search uses published editor handles");
        effect.setParameter(&effect,physical,plugin->param(index).toNormalised(plain));
    };
    std::array<float,32> left{},right{};
    float* outputs[]{left.data(),right.data()};
    mpc::ProcessContext ctx;
    ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=32;ctx.sampleRate=48000;
    const auto wait=[&](auto done) {
        for(int tick=0;tick<1200;++tick) {
            plugin->process(ctx);
            if(done())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto firstRow=kSharedChoiceRows.front();
    const auto presented=[&] {
        return host.parameterNotifications[size_t(firstRow)].load()>0 &&
               host.values[size_t(firstRow)].load()==plugin->getNormalised(firstRow);
    };
    const auto& raw=kTIRawMatrixSlots[0];
    const int target=kTIMatrixSlots[0].destinations[1].input;
    const int opener=kChoiceOpenForParameter[size_t(target)];
    const int fieldConfirm=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(opener)])].confirm;
    const int program=plugin->currentProgram();
    const int adjacent=plugin->getInt(raw.destinations[0]);
    plugin->set(raw.destinations[1],0);
    plugin->set(raw.amounts[1],19);
    check(wait([&]{return plugin->getInt(target)==0;}),"the route starts with Off selected");
    const int waveMenu=kChoiceOpenForParameter[size_t(kLfoWaveBindings[0].editor)];
    write(waveMenu,1);
    check(plugin->getInt(kSharedChoiceRows.back())>0,"a ten-row picker populates the shared tail");
    write(kUIBrowserOpenIndex,1);
    write(kBrowserSearchOpenIndex,1);
    check(plugin->getBool(kUIBrowserOpenIndex) && plugin->getBool(kBrowserSearchOpenIndex),
          "the preset search can stay open when navigating to MATRIX");
    write(opener,1);
    check(!plugin->getBool(kUIBrowserOpenIndex) && !plugin->getBool(kBrowserSearchOpenIndex),
          "opening a Matrix destination closes the preset browser and its search");
    check(wait([&]{return plugin->getInt(kSharedChoiceOpen)==2 && presented();}),
          "the host has displayed the first destination page");
    check(std::all_of(kSharedChoiceRows.begin()+VirionMatrixChoiceSearch::visibleRows,
                      kSharedChoiceRows.end(),[&](int index){return plugin->getInt(index)==0;}),
          "switching to the seven-row search clears options from the previous menu");
    plugin->deferHostUpdatesForTest(true);
    write(kSoftDestinationPickerScroll,0);
    check(!presented(),"the viewport changes before its new rows reach the host");
    write(kBrowserLoads[0],1);plugin->process(ctx);
    check(plugin->getInt(raw.destinations[1])==0 && plugin->getInt(kSharedChoiceOpen)==2 &&
          plugin->currentProgram()==program,"a double tap on a stale row cannot commit a route or load a preset");
    plugin->deferHostUpdatesForTest(false);
    const auto query=[&](std::string_view text,int confirm,int route) {
        write(kSoftDestinationPickerCommand,4);
        write(kSoftDestinationPickerCommand,127);
        const int secondRow=kSharedChoiceRows[1];
        check(wait([&]{return plugin->getInt(secondRow)>0 &&
                     host.values[size_t(secondRow)].load()==plugin->getNormalised(secondRow);}),
              "the keyboard can be open while the host has cached valid list rows");
        const int cursor=plugin->getInt(kSharedChoiceCursor);
        const int highlighted=plugin->getInt(kSharedChoicePage);
        const int original=plugin->getInt(route);
        write(kSharedChoiceCursor,cursor+9);
        write(kBrowserSelectRows[1],1);
        write(kBrowserLoads[1],1);
        write(kSharedChoiceConfirm,1);
        plugin->process(ctx);
        check(plugin->getInt(kSharedChoiceOpen)==3 && plugin->getInt(kSharedChoiceCursor)==cursor &&
              plugin->getInt(kSharedChoicePage)==highlighted && plugin->getInt(route)==original &&
              plugin->currentProgram()==program,
              "wheel, list touch and Select gestures cannot change a route while the keyboard is open");
        for(unsigned char c:text)write(kSoftDestinationPickerCommand,float(c));
        write(confirm,1);
        check(plugin->getInt(kSharedChoiceOpen)==3 &&
              plugin->displayText(kSoftDestinationPickerSearchText)==text,
              "a wheel press still focused on the field leaves the search draft open");
        write(kSoftDestinationPickerCommand,13);
    };
    query("OsC iNiTiAl PhAsE",fieldConfirm,raw.destinations[1]);
    check(wait([&]{return presented() && plugin->displayText(firstRow)=="Osc Initial Phase" &&
                          plugin->getInt(kSharedChoiceCount)==1;}),
          "case-insensitive search returns the original TI destination");
    write(kBrowserSelectRows[0],1);
    check(plugin->getInt(raw.destinations[1])==0,"highlighting is separate from applying");
    write(kBrowserLoads[0],1);
    check(wait([&]{return plugin->getInt(kSharedChoiceOpen)==0 && plugin->getInt(raw.destinations[1])==88;}) &&
          plugin->getInt(raw.amounts[1])==19 && plugin->getInt(raw.destinations[0])==adjacent &&
          plugin->currentProgram()==program,"double tap commits only that destination and retains its amount");

    write(opener,1);query("No such destination",fieldConfirm,raw.destinations[1]);
    check(plugin->getInt(kSharedChoiceCount)==0,"a query can have no matches");
    write(kSharedChoiceConfirm,1);plugin->process(ctx);
    check(plugin->getInt(kSharedChoiceOpen)==2 && plugin->getInt(raw.destinations[1])==88,
          "confirmation cannot apply an empty result");
    write(kSoftDestinationPickerCommand,5);write(kBrowserLoads[0],1);
    check(wait([&]{return plugin->getInt(kSharedChoiceOpen)==0;}) &&
          plugin->currentProgram()==program && plugin->getInt(raw.destinations[1])==88,
          "closing the destination picker drops a late touch");
    const auto& lastRaw=kTIRawMatrixSlots.back();
    const int sourceTarget=kTIMatrixSlots.back().source.input;
    const int sourceOpen=kChoiceOpenForParameter[size_t(sourceTarget)];
    const int sourceConfirm=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(sourceOpen)])].confirm;
    plugin->set(lastRaw.source,0);
    plugin->set(lastRaw.destinations[0],88);
    plugin->set(lastRaw.amounts[0],-23);
    write(opener,1);
    check(wait(presented),"the host sees Destination rows before opening Source");
    const float destinationHint=plugin->getNormalised(kSoftDestinationPickerSearchText);
    plugin->deferHostUpdatesForTest(true);
    write(sourceOpen,1);
    check(plugin->getInt(kSharedChoiceOpen)==2 &&
          plugin->displayText(kSoftDestinationPickerSearchText)=="Search sources..." &&
          plugin->getNormalised(kSoftDestinationPickerSearchText)!=destinationHint,
          "opening Source changes the placeholder and its host revision");
    write(kBrowserSelectRows[0],1);
    write(kBrowserLoads[0],1);plugin->process(ctx);
    check(!presented() && plugin->getInt(kSharedChoiceOpen)==2 && plugin->getInt(lastRaw.source)==0 &&
          plugin->getInt(raw.destinations[1])==88 && plugin->currentProgram()==program,
          "stale Destination taps cannot confirm a Source or load a preset");
    plugin->deferHostUpdatesForTest(false);
    query("lFo 2 BiPoLaR",sourceConfirm,lastRaw.source);
    check(wait([&]{return presented() && plugin->displayText(firstRow)=="LFO 2 bipolar" &&
                          plugin->getInt(kSharedChoiceCount)==1;}),
          "the last matrix slot supports case-insensitive source search");
    write(kBrowserLoads[0],1);
    check(wait([&]{return plugin->getInt(kSharedChoiceOpen)==0 && plugin->getInt(lastRaw.source)==22;}) &&
          plugin->getInt(lastRaw.destinations[0])==88 && plugin->getInt(lastRaw.amounts[0])==-23 &&
          plugin->currentProgram()==program,"Source double tap commits the TI code and preserves destination and amount");

    const auto confirmWheelChoice=[&](int open,int confirm,int route,const auto& codes) {
        const auto& binding=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(open)])];
        const int original=plugin->getInt(route);
        write(open,1);
        check(wait([&]{return plugin->getInt(kSharedChoiceOpen)==2 && presented();}),
              "the host displays the initial wheel selection");
        const int rank=plugin->getInt(kSharedChoiceCursor)<14?20:1;
        plugin->deferHostUpdatesForTest(true);
        write(kSharedChoiceCursor,rank);
        check(plugin->getInt(kSharedChoiceCursor)==rank,"the wheel moves the Matrix cursor");
        write(kSharedChoiceCursor,rank+1);
        const int selected=plugin->getInt(binding.cursor);
        const int row=plugin->getInt(kSharedChoicePage)-1;
        check(selected>=0 && size_t(selected)<codes.size() && row>=0 &&
              row<VirionMatrixChoiceSearch::visibleRows && plugin->getInt(kSharedChoiceCursor)==rank+1 &&
              plugin->displayText(kSharedChoiceRows[size_t(row)])==plugin->param(binding.cursor).choices[size_t(selected)] &&
              !presented(),"a second wheel detent stages the matching row before the host receives it");
        const int expected=int(codes[size_t(selected)]);
        check(expected!=original,"wheel navigation stages a different TI code");
        write(kBrowserSelectRows[0],1);
        write(kBrowserLoads[0],1);
        plugin->process(ctx);
        check(plugin->getInt(kSharedChoiceOpen)==2 && plugin->getInt(kSharedChoiceCursor)==rank+1 &&
              plugin->getInt(route)==original && plugin->currentProgram()==program,
              "stale touch gestures cannot replace or apply the staged wheel choice");
        const auto rowNotifications=host.parameterNotifications[size_t(firstRow)].load();
        write(confirm,plugin->getBool(confirm)?0.f:1.f);
        check(wait([&]{return plugin->getInt(kSharedChoiceOpen)==0 && plugin->getInt(route)==expected;}) &&
              plugin->currentProgram()==program &&
              host.parameterNotifications[size_t(firstRow)].load()==rowNotifications,
              "one confirmation applies the staged TI option before the scrolled rows reach the host");
        plugin->deferHostUpdatesForTest(false);
    };
    confirmWheelChoice(opener,kSharedChoiceConfirm,raw.destinations[1],kTIMatrixDestinationCodes);
    check(plugin->getInt(raw.amounts[1])==19 && plugin->getInt(raw.destinations[0])==adjacent,
          "Select preserves the Matrix destination amount and the adjacent destination");
    confirmWheelChoice(sourceOpen,sourceConfirm,lastRaw.source,kTIMatrixSourceCodes);
    check(plugin->getInt(lastRaw.destinations[0])==88 && plugin->getInt(lastRaw.amounts[0])==-23,
          "the Source field's wheel press preserves its destination and amount");
    std::cout<<"PASS: matrix source and destination search, wheel and Select, stale row guards and cancellation\n";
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
        const int length=kArpStepParameters[3*step],velocity=kArpStepParameters[3*step+1],enabled=kArpStepParameters[3*step+2];
        check(physical>=0 && !effect.dispatcher(&effect,effCanBeAutomated,physical,0,nullptr,0),
              "each step has a published editor knob outside automation");
        for(size_t field=0;field<3;++field) {
            const int host=plugin.hostParameter(kArpStepParameters[3*step+field]);
            check(host>=0 && !effect.dispatcher(&effect,effCanBeAutomated,host,0,nullptr,0),
                  "step length, velocity and enable remain bound for the editor and excluded from automation");
        }
        const auto readback=[&](int value,const char* expected) {
            char display[64]{};
            effect.dispatcher(&effect,effGetParamDisplay,physical,0,display,0);
            check(effect.getParameter(&effect,physical)==plugin.param(knob).toNormalised(float(value)) &&
                  std::strcmp(display,expected)==0,"ARP knob readback matches the detent and its display");
        };
        const int editedLength=17+int(step);
        set(length,editedLength);set(enabled,1);set(velocity,127);
        set(knob,-1);readback(-1,"OFF");
        check(plugin.getInt(velocity)==0 && !plugin.getBool(enabled),"OFF writes disabled and velocity zero");
        const auto off=plugin.internalSaveState();
        set(knob,0);readback(0,"0");
        check(plugin.getInt(velocity)==0 && plugin.getBool(enabled),"zero velocity is its own enabled detent");
        process();
        check(plugin.ready(),"ARP fixture supplies the resources required by its selected preset");
        const auto& playing=plugin.audiblePatch().arpeggiator.steps[step];
        check(playing.length==editedLength && playing.enabled && playing.velocity==0,
              "the edited step length and enabled zero velocity reach the audio patch");
        const auto zero=plugin.internalSaveState();
        set(knob,127);readback(127,"127");
        set(enabled,0);readback(-1,"OFF");
        set(velocity,1);readback(-1,"OFF");
        check(plugin.getInt(velocity)==1 && !plugin.getBool(enabled),"editing velocity directly keeps Enable independent");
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
              restored.arpeggiator.steps[step].length==editedLength && !restored.arpeggiator.steps[step].enabled &&
              restored.arpeggiator.steps[step].velocity==0,
              "a sparse .virion preset stores the disabled step's length and velocity zero");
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

void testFilterEnvelopeAmountKnobs() {
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect,"the bipolar filter envelope fixture opens");
    auto& plugin=*static_cast<Virion*>(effect->object);
    effect->user=&host;plugin.host_=&CachedHost::callback;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin.hostParameterValue(index));
    effect->setParameter(effect,plugin.hostParameter(kEngineThreadIndex),0.f);
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    const auto physical=[&](int index) {
        const int slot=plugin.hostParameter(index);
        check(slot>=0 && plugin.canonicalHostParameter(slot)==index,"the filter envelope control has a reversible binding");
        return slot;
    };
    const auto write=[&](int index,float normal){effect->setParameter(effect,physical(index),normal);};
    const auto read=[&](int index){return effect->getParameter(effect,physical(index));};
    const auto checkPair=[&](const auto& binding,float amount,bool positive) {
        check(plugin.getNormalised(binding.depth)==amount && plugin.getBool(binding.positive)==positive,
              "the canonical envelope amount and polarity remain independent");
        check(read(binding.knob)==(positive?.5f+.5f*amount:.5f-.5f*amount),
              "the signed editor reads both canonical controls");
    };
    const int initial=plugin.currentProgram();
    const std::array initialValues{read(kFilterEnvelopeAmountBindings[0].knob),
                                   read(kFilterEnvelopeAmountBindings[1].knob)};
    for(size_t filter=0;filter<kFilterEnvelopeAmountBindings.size();++filter) {
        const auto& binding=kFilterEnvelopeAmountBindings[filter];
        const auto& other=kFilterEnvelopeAmountBindings[1-filter];
        const float otherDepth=plugin.getNormalised(other.depth);
        const bool otherPolarity=plugin.getBool(other.positive);
        check(!effect->dispatcher(effect,effCanBeAutomated,physical(binding.knob),0,nullptr,0) &&
              effect->dispatcher(effect,effCanBeAutomated,physical(binding.depth),0,nullptr,0) &&
              effect->dispatcher(effect,effCanBeAutomated,physical(binding.positive),0,nullptr,0),
              "the editor knob preserves the two original automation controls");
        write(binding.knob,0.f);checkPair(binding,1.f,false);
        write(binding.knob,.5f);checkPair(binding,0.f,false);
        write(binding.knob,1.f);checkPair(binding,1.f,true);
        write(binding.knob,.5f);checkPair(binding,0.f,true);
        write(binding.positive,0.f);
        constexpr float precise=.23741543f;
        write(binding.depth,precise);
        write(binding.knob,read(binding.knob));
        checkPair(binding,precise,false);
        write(binding.knob,std::numeric_limits<float>::quiet_NaN());
        checkPair(binding,precise,false);
        char edit[]="-3.25";
        check(effect->dispatcher(effect,effString2Parameter,physical(binding.knob),0,edit,0)==1,
              "signed text uses the same editor path");
        checkPair(binding,3.25f/8.f,false);
        char display[64]{};
        effect->dispatcher(effect,effGetParamDisplay,physical(binding.knob),0,display,0);
        check(std::strtof(display,nullptr)==-3.25f,"the editor display reads the signed amount in octaves");

        host.echoSharedKnob.store(binding.knob);
        const unsigned echoes=host.sharedEchoes.load();
        write(binding.positive,1.f);
        for(int tick=0;tick<1500 && (host.sharedEchoes.load()==echoes ||
                host.values[size_t(binding.knob)].load()!=read(binding.knob));++tick)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(host.sharedEchoes.load()==echoes+1 &&
              host.values[size_t(binding.knob)].load()==read(binding.knob),
              "canonical automation refreshes the bipolar knob and its echoed host value");
        checkPair(binding,3.25f/8.f,true);
        checkPair(other,otherDepth,otherPolarity);
    }

    const auto& first=kFilterEnvelopeAmountBindings[0];
    const auto& second=kFilterEnvelopeAmountBindings[1];
    write(first.knob,0.f);write(first.knob,.5f);
    write(second.knob,.75f);
    for(const bool project:{false,true}) {
        const auto saved=project?plugin.internalSaveState():plugin.savePresetState();
        for(const auto& binding:kFilterEnvelopeAmountBindings) {
            const auto& id=plugin.param(binding.knob).id;
            check(std::search(saved.begin(),saved.end(),id.begin(),id.end())==saved.end(),
                  "preset and project chunks omit the derived editor value");
        }
        write(first.knob,1.f);write(second.knob,0.f);
        check(plugin.internalLoadState(saved.data(),saved.size(),project),"the signed envelope settings recall");
        checkPair(first,0.f,false);checkPair(second,.5f,true);
    }
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    effect->processReplacing(effect,nullptr,outputs,32);
    const auto& patch=plugin.audiblePatch();
    check(plugin.ready() && patch.filter1EnvelopeOctaves==0 && !patch.filter1EnvelopePositive &&
          patch.filter2EnvelopeOctaves==4 && patch.filter2EnvelopePositive,
          "audio uses the retained negative zero and the independent second filter");
    effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(initial),nullptr,0);
    check(read(first.knob)==initialValues[0] && read(second.knob)==initialValues[1],
          "factory recall derives the knob readings from the preset's original fields");

    write(first.knob,.75f);
    effect->processReplacing(effect,nullptr,outputs,32);
    ChoiceRestoreTestGate gate;
    gate.confirm=first.positive;
    ChoiceRestoreTestGate::active=&gate;
    plugin.setParameterObserver(&ChoiceRestoreTestGate::observe);
    std::thread edit([&]{write(first.knob,.375f);});
    for(int tick=0;tick<1500 && !gate.reached.load(std::memory_order_acquire);++tick)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(gate.reached.load(std::memory_order_acquire),"the signed edit reaches the polarity write");
    effect->processReplacing(effect,nullptr,outputs,32);
    check(plugin.audiblePatch().filter1EnvelopePositive && plugin.audiblePatch().filter1EnvelopeOctaves==4,
          "audio keeps the previous pair while the signed edit is in flight");
    gate.resume.store(true,std::memory_order_release);
    edit.join();
    plugin.setParameterObserver(nullptr);
    ChoiceRestoreTestGate::active=nullptr;
    effect->processReplacing(effect,nullptr,outputs,32);
    check(!plugin.audiblePatch().filter1EnvelopePositive && plugin.audiblePatch().filter1EnvelopeOctaves==2,
          "audio adopts both values once the signed edit has committed");

    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: bipolar Filter Env Amount preserves polarity at zero, canonical automation and preset state\n";
}

void testColdSoftKnobPresetSteppers() {
    using namespace virion_ti_soft;
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"the cold preset stepper uses the compact MPC bindings");
    auto& plugin=*static_cast<Virion*>(effect->object);
    check(!plugin.usesFactoryPresetFiles(),"the compact stepper fixture uses built-in factory programs");
    effect->user=&host;plugin.host_=&CachedHost::callback;
    host.headerUsesIndexedName=true;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin.getNormalised(index));
    host.checkMainBindingsOnHeader.store(true);
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();

    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto wait=[&](auto ready) {
        for(int tick=0;tick<1500;++tick) {
            effect->processReplacing(effect,nullptr,outputs,32);
            if(ready())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    std::array<int,count> physical{};
    for(int slot=0;slot<count;++slot)physical[size_t(slot)]=plugin.hostParameter(knob(slot));
    const auto checkMain=[&] {
        check(!plugin.getBool(kUIBrowserOpenIndex) && plugin.getInt(kUIPageIndex)==0,
              "stepping leaves the cold MAIN view and closed preset list in place");
        for(int slot=0;slot<count;++slot) {
            const int index=physical[size_t(slot)];
            check(index>=0 && plugin.hostParameter(knob(slot))==index && plugin.canonicalHostParameter(index)==knob(slot),
                  "each MAIN Soft Knob keeps its original compact host parameter");
            char name[64]{};
            VstParameterProperties properties{};
            effect->dispatcher(effect,effGetParamName,index,0,name,0);
            check(effect->dispatcher(effect,effGetParameterProperties,index,0,&properties,0)==1 &&
                  std::string_view(name)==hostNames[size_t(slot)] &&
                  std::string_view(properties.label)==hostNames[size_t(slot)],
                  "each MAIN Q-Link retains its Soft Knob name and properties");
        }
    };

    VirionPresetLibrary library;library.load();
    auto order=library.categories[0];
    std::stable_sort(order.begin(),order.end(),[&](int left,int right) {
        if(library.entries[size_t(left)].init!=library.entries[size_t(right)].init)
            return library.entries[size_t(left)].init;
        return VirionPresetLibrary::searchTitle(library.entries[size_t(left)])<
               VirionPresetLibrary::searchTitle(library.entries[size_t(right)]);
    });
    const int initial=plugin.currentProgram();
    const auto starting=std::find(order.begin(),order.end(),initial);
    check(order.size()>=3 && starting==order.begin() && plugin.presetName(initial)=="Init",
          "a cold instance starts from Init at the top of the browser");
    const std::array slopes{indexOf(plugin,"ti2Amplitude3"),indexOf(plugin,"filterEnvelopeSlope")};
    for(const int slope:slopes)
        host.values[size_t(slope)].store(effect->getParameter(effect,plugin.hostParameter(slope)));
    const std::array fades{kEnvelopeFadeBindings[0].level,kEnvelopeFadeBindings[1].level};
    for(const int fade:fades)
        host.values[size_t(fade)].store(effect->getParameter(effect,plugin.hostParameter(fade)));
    const std::array initialSlopes{plugin.getInt(slopes[0]),plugin.getInt(slopes[1])};
    const auto cachedSlopesMatch=[&] {
        return std::all_of(slopes.begin(),slopes.end(),[&](int slope){
            return host.values[size_t(slope)].load()==effect->getParameter(effect,plugin.hostParameter(slope));
        });
    };
    const auto cachedFadesMatch=[&] {
        return std::all_of(fades.begin(),fades.end(),[&](int fade){
            return host.values[size_t(fade)].load()==effect->getParameter(effect,plugin.hostParameter(fade));
        });
    };
    const auto filterModes=[&] {
        return std::array{plugin.getInt(kFilterModeParameters[0]),plugin.getInt(kFilterModeParameters[1])};
    };
    const auto initialFilterModes=filterModes();
    const auto cachedFilterModesMatch=[&] {
        for(const int mode:kFilterModeParameters) {
            if(host.values[size_t(mode)].load()!=plugin.getNormalised(mode))return false;
        }
        return true;
    };
    const auto editFilterModes=[&] {
        for(const int mode:kFilterModeParameters) {
            const int physical=plugin.hostParameter(mode);
            check(physical>=0,"the MAIN type label reads the current filter's published mode");
            const auto next=plugin.getInt(mode)==int(virion::FilterMode::bypass)?
                            virion::FilterMode::highpass24:virion::FilterMode::bypass;
            const float normal=plugin.param(mode).toNormalised(float(next));
            host.values[size_t(mode)].store(normal);
            effect->setParameter(effect,physical,normal);
            check(plugin.getInt(mode)==int(next),"editing the exposed filter mode changes its readout");
        }
    };
    int position=int(starting-order.begin());
    const int size=int(order.size());
    checkMain();
    const auto step=[&](int command,int delta,bool updatesDeferred=false) {
        const int button=plugin.hostParameter(command);
        check(button>=0 && !effect->dispatcher(effect,effCanBeAutomated,button,0,nullptr,0),
              "preset steppers are published momentary UI commands with automation disabled");
        const auto priorRefreshes=host.rebuilds.load();
        position=(position+size+delta)%size;
        const int program=order[size_t(position)];
        const auto expected=std::make_pair(plugin.presetHostSlot(program),
                                           plugin.presetName(program).substr(0,kVstMaxProgNameLen));
        effect->setParameter(effect,button,1.f);
        check(effect->getParameter(effect,button)==0.f,"the command resets for the next touch");
        if(updatesDeferred) {
            check(wait([&]{return plugin.currentProgram()==program;}),
                  "the step commits while an earlier row refresh is still pending");
            plugin.deferHostUpdatesForTest(false);
        }
        if(!wait([&]{return plugin.currentProgram()==program &&
                            host.values[kBrowserCurrentIndex].load()==plugin.getNormalised(kBrowserCurrentIndex) &&
                            host.cachedSoftKnobsMatch(effect,plugin);})) {
            std::cerr<<"Preset step "<<delta<<": expected program "<<program<<", got "<<plugin.currentProgram()
                     <<'\n';
            check(false,"one step updates the skin title and publishes the MAIN Soft Knobs");
        }
        const auto settled=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
        const auto tick=plugin.visualWorkerTick();
        check(wait([&]{return std::chrono::steady_clock::now()>=settled && plugin.visualWorkerTick()>=tick+8;}),
              "the visual worker settles after the preset step");
        check(host.rebuilds.load()==priorRefreshes && host.audioCallbacks.load()==0 &&
              host.maxTickNotifications.load()<=int(Virion::visualHostUpdateBudget),
              "a preset step stays within the notification budget and leaves Screen Q-Links loaded");
        host.queryHeader(effect);
        check(host.header()==expected,"the next host refresh reads the newly committed preset name");
        char title[64]{};
        effect->dispatcher(effect,effGetProgramName,0,0,title,0);
        check(std::string_view(title)==expected.second,"the direct native name query reads the same preset");
        const auto displayName=plugin.presetName(program);
        const auto separator=displayName.find(" / ");
        effect->dispatcher(effect,effGetParamDisplay,plugin.hostParameter(kBrowserCurrentIndex),0,title,0);
        const auto bare=separator==std::string::npos?displayName:displayName.substr(separator+3,31);
        check(std::string_view(title)==bare,
              "Virion's MAIN title agrees with the committed preset");
        check(wait(cachedFilterModesMatch),"the two MAIN filter type labels receive the loaded preset's modes");
        check(wait(cachedSlopesMatch),"the MAIN slope knobs receive the preset's slopes");
        check(wait(cachedFadesMatch),"the MAIN envelope plots receive both fade levels after the preset change");
        checkMain();
    };
    const auto otherPageLinkCallbacks=[&] {
        unsigned callbacks=0;
        for(const auto& binding:kSharedKnobs)
            if(plugin.isNativePageQLink(binding.knob) && binding.knob!=kTIMainFilter2QLinkIndex)
                callbacks+=host.parameterCallbacks[size_t(binding.knob)].load();
        return callbacks;
    };
    // Send the first tap before processing audio or switching tabs.
    step(kBrowserNextIndex,1);
    const auto callbacksBeforeSecondNext=otherPageLinkCallbacks();
    step(kBrowserNextIndex,1);
    check(otherPageLinkCallbacks()==callbacksBeforeSecondNext,
          "stepping on MAIN leaves other tabs' Q-Link notifications alone");
    step(kBrowserPreviousIndex,-1);step(kBrowserPreviousIndex,-1);
    editFilterModes();
    for(const int slope:slopes) {
        const int physical=plugin.hostParameter(slope);
        check(physical>=0,"the MAIN envelope plot reads the published slope");
        const float normal=plugin.param(slope).toNormalised(plugin.getInt(slope)<64?127.f:0.f);
        host.values[size_t(slope)].store(normal);
        effect->setParameter(effect,physical,normal);
        check(plugin.getNormalised(slope)==normal,"the slope control replaces the current envelope slope");
    }
    step(kBrowserNextIndex,1);step(kBrowserPreviousIndex,-1);
    check(filterModes()==initialFilterModes,"returning to the original preset restores both filter types");
    check(std::array{plugin.getInt(slopes[0]),plugin.getInt(slopes[1])}==initialSlopes,
          "returning to the original preset restores both envelope slopes");

    auto saved=parameterPrefixState(plugin,kBrowserCurrentIndex+1);
    const auto& oldCommand=plugin.param(kBrowserNextIndex).id;
    const auto record=std::search(saved.begin(),saved.end(),oldCommand.begin(),oldCommand.end());
    check(record!=saved.end() && saved.end()-record>=std::ptrdiff_t(oldCommand.size()+2*sizeof(float)),
          "the legacy chunk contains the old Next command record");
    const std::array<float,2> pressed{{1.f,1.f}};
    std::memcpy(&*(record+std::ptrdiff_t(oldCommand.size())),pressed.data(),sizeof(pressed));
    editFilterModes();
    const int refreshes=host.rebuilds.load();
    check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(saved.size()),saved.data(),0)==1,
          "the host accepts a legacy project containing a pressed preset stepper");
    const auto quiet=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
    check(wait([&]{return std::chrono::steady_clock::now()>=quiet;}) &&
          plugin.currentProgram()==initial && host.rebuilds.load()==refreshes,
          "restoring a saved command cannot replay the preset step or refresh the header");
    check(filterModes()==initialFilterModes && wait(cachedFilterModesMatch),
          "project recall refreshes both MAIN filter type labels");
    checkMain();

    const auto write=[&](int index,float plain) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"the compact browser has a published control");
        effect->setParameter(effect,physical,plugin.param(index).toNormalised(plain));
    };
    const auto stageRow=[&] {
        const auto highlighted=[&] {
            const int row=plugin.getInt(kBrowserSelectionRowIndex);
            return row>0 && size_t(row)<=VirionPresetSearch::visibleRows?
                plugin.getInt(kBrowserRows[size_t(row-1)])-1:-1;
        };
        const int current=plugin.currentProgram();
        host.values[kUIBrowserOpenIndex].store(1);
        write(kUIBrowserOpenIndex,1);
        check(wait([&]{return plugin.getBool(kUIBrowserOpenIndex) && highlighted()==current;}),
              "the open list highlights the current preset");
        const int cursor=plugin.getInt(kBrowserCursorIndex);
        check(cursor>=0 && cursor<size && order[size_t(cursor)]==current,"the cursor matches the stepper's preset order");
        const int target=cursor+1<size?cursor+1:cursor-1;
        const int program=order[size_t(target)];
        write(kBrowserCursorIndex,float(target));
        check(wait([&]{return highlighted()==program;}),"moving the list cursor highlights a different preset");
        return program;
    };
    const int queued=stageRow();
    plugin.deferHostUpdatesForTest(true);
    write(kBrowserConfirmIndex,1);
    check(wait([&]{return plugin.currentProgram()==queued && !plugin.getBool(kUIBrowserOpenIndex);}) &&
          host.rebuilds.load()==refreshes,"the confirmed preset commits while the browser close is queued");
    const auto queuedPosition=std::find(order.begin(),order.end(),queued);
    check(queuedPosition!=order.end(),"the confirmed preset is in the stepper order");
    position=int(queuedPosition-order.begin());
    step(kBrowserNextIndex,1,true);

    const int confirmed=stageRow();
    const int refreshesBeforeConfirm=host.rebuilds.load();
    const auto callbacksBeforePickerConfirm=otherPageLinkCallbacks();
    write(kBrowserConfirmIndex,1);
    check(wait([&]{return plugin.currentProgram()==confirmed &&
                         host.values[kBrowserCurrentIndex].load()==plugin.getNormalised(kBrowserCurrentIndex) &&
                         host.cachedSoftKnobsMatch(effect,plugin);}),
          "list confirmation publishes the same local title and Soft Knob updates as Previous and Next");
    const auto confirmedUntil=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
    check(wait([&]{return std::chrono::steady_clock::now()>=confirmedUntil;}) &&
          host.rebuilds.load()==refreshesBeforeConfirm,
          "list confirmation also leaves the Screen Q-Link bank loaded");
    host.queryHeader(effect);
    check(host.header()==std::make_pair(plugin.presetHostSlot(confirmed),
                                       plugin.presetName(confirmed).substr(0,kVstMaxProgNameLen)),
          "the native title query also follows the confirmed list selection");
    check(otherPageLinkCallbacks()==callbacksBeforePickerConfirm,
          "confirming a preset on MAIN leaves other tabs' Q-Link notifications alone");
    checkMain();
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: MAIN starts at Init; steps and list loads publish the title on the next host query without changing Q-Link banks\n";
}

void testSoftKnobBrowserRecall() {
    using namespace virion_ti_soft;
    constexpr int slot=1;
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect,"the browser recall test creates a native MPC plugin");
    auto& plugin=*static_cast<Virion*>(effect->object);
    // Isolate preset refreshes from callback overrun warnings in this
    // unpaced host fixture. Engine health has separate deadline tests.
    plugin.setHostCallbackDurationForTest(std::chrono::nanoseconds(0));
    effect->user=&host;plugin.host_=&CachedHost::callback;
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin.getNormalised(index));
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{effect->processReplacing(effect,nullptr,outputs,32);};
    const auto wait=[&](auto ready) {
        for(int tick=0;tick<1500;++tick) {
            process();
            if(ready())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto write=[&](int index,float plain) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"the browser recall control has a published MPC handle");
        effect->setParameter(effect,physical,plugin.param(index).toNormalised(plain));
    };
    const auto saveProject=[&] {
        void* chunk=nullptr;
        const auto size=effect->dispatcher(effect,effGetChunk,0,0,&chunk,0);
        check(size>0 && chunk,"the host can snapshot a preset and its current edits");
        const auto* bytes=static_cast<const uint8_t*>(chunk);
        return std::vector<uint8_t>(bytes,bytes+size);
    };
    const auto findProgram=[&](const char* name) {
        for(int program=0;program<plugin.presetCount();++program)
            if(plugin.presetName(program).find(name)!=std::string::npos)return program;
        return -1;
    };
    const int knobIndex=knob(slot),readoutIndex=readout(slot);
    const int knobHost=plugin.hostParameter(knobIndex),captionHost=plugin.hostParameter(caption(slot));
    check(knobHost>=0 && captionHost>=0 && plugin.hostParameter(readoutIndex)>=0,
          "MAIN Soft Knob 2, its caption, and its readout are bound in this host profile");
    const auto checkQLinkNames=[&] {
        for(int dial=0;dial<count;++dial) {
            const int physical=plugin.hostParameter(knob(dial));
            check(physical>=0 && plugin.canonicalHostParameter(physical)==knob(dial),
                  "each MAIN Soft Knob Q-Link is a distinct physical parameter");
            char label[64]{};
            VstParameterProperties properties{};
            effect->dispatcher(effect,effGetParamName,physical,0,label,0);
            check(effect->dispatcher(effect,effGetParameterProperties,physical,0,&properties,0)==1 &&
                  std::string_view(label)==hostNames[size_t(dial)] &&
                  std::string_view(properties.label)==hostNames[size_t(dial)],
                  "the MPC name and properties identify the same stable Soft Knob slot");
        }
    };
    checkQLinkNames();
    const auto softCaption=[&] {
        char label[64]{};
        effect->dispatcher(effect,effGetParamDisplay,captionHost,0,label,0);
        return std::string(label);
    };
    const auto turn=[&](float normal){effect->setParameter(effect,knobHost,normal);};
    const int delay=indexOf(plugin,"effects.delayMix"),resonance=indexOf(plugin,"resonanceQ");
    const int squashy=findProgram("Squashy"),bassdrum=findProgram("BassdrumBB");
    check(squashy>=0 && bassdrum>=0 && squashy!=bassdrum,"both factory presets offer different Soft Knob 2 routes");
    const auto turnBassdrumQLinks=[&] {
        checkQLinkNames();
        check(plugin.getInt(kUIPageIndex)==0 && !plugin.getBool(kUIBrowserOpenIndex),
              "all three Q-Links are tested on MAIN immediately after leaving the selector");
        const std::array destinations{indexOf(plugin,"filter1EnvelopeOctaves"),resonance,
                                      indexOf(plugin,"effects.drive")};
        for(int dial=0;dial<count;++dial) {
            std::array<float,count> values{};
            for(int other=0;other<count;++other)
                values[size_t(other)]=plugin.getNormalised(destinations[size_t(other)]);
            const auto& target=plugin.param(destinations[size_t(dial)]);
            const float requested=values[size_t(dial)]==.25f?.75f:.25f;
            const float expected=target.toNormalised(target.toPlain(requested));
            check(expected!=values[size_t(dial)],"the first turn changes the test destination");
            values[size_t(dial)]=expected;
            effect->setParameter(effect,plugin.hostParameter(knob(dial)),requested);
            for(int other=0;other<count;++other)
                check(std::abs(plugin.getNormalised(destinations[size_t(other)])-values[size_t(other)])<1.e-6f,
                      "each MAIN Q-Link edits only its assigned Soft Knob destination after picker confirmation");
        }
    };
    effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(squashy),nullptr,0);
    check(wait([&]{return plugin.currentProgram()==squashy && softCaption()=="Simple Delay" &&
                         host.parameterCallbacks[size_t(readoutIndex)].load()>0 &&
                         host.values[size_t(knobIndex)].load()==plugin.getNormalised(delay);}),
          "Squashy has delivered its MAIN Soft Knob 2 assignment and value");
    const float squashyDelay=plugin.getNormalised(delay);
    turn(.25f);
    check(wait([&]{return plugin.getNormalised(delay)==.25f && host.values[size_t(knobIndex)].load()==.25f;}),
          "the original Q-Link edits the delay mix and delivers the edited value");

    const auto stage=[&](int program,const char* query) {
        const int active=plugin.currentProgram();
        // The host applies the touch to its own open handle before calling the plugin.
        host.values[kUIBrowserOpenIndex].store(1);
        write(kUIBrowserOpenIndex,1);
        check(wait([&]{
            const int row=plugin.getInt(kBrowserSelectionRowIndex);
            return plugin.getBool(kUIBrowserOpenIndex) && row>0 &&
                row<=int(VirionPresetSearch::visibleRows) && plugin.getInt(kBrowserRows[size_t(row-1)])==active+1;
        }),"the preset selector opens on the active preset");
        write(kBrowserSearchOpenIndex,1);
        write(kBrowserSearchCommandIndex,127);
        for(const unsigned char letter:std::string_view(query))write(kBrowserSearchCommandIndex,letter);
        write(kBrowserSearchOpenIndex,0);
        const bool delivered=wait([&]{return plugin.getInt(kBrowserRows[0])==program+1 &&
                             host.values[size_t(kBrowserRows[0])].load()==plugin.getNormalised(kBrowserRows[0]);});
        if(!delivered)std::cerr<<"browser delivery query="<<query<<" target="<<program
            <<" row="<<plugin.getInt(kBrowserRows[0])
            <<" host="<<host.values[size_t(kBrowserRows[0])].load()
            <<" normal="<<plugin.getNormalised(kBrowserRows[0])
            <<" text="<<plugin.displayText(kBrowserSearchTextIndex)
            <<" open="<<plugin.getBool(kUIBrowserOpenIndex)
            <<" keyboard="<<plugin.getBool(kBrowserSearchOpenIndex)<<'\n';
        check(delivered,"the browser delivers the matching row before it is tapped");
        write(kBrowserSelectRows[0],1);
        check(wait([&]{return plugin.getInt(kBrowserSelectionRowIndex)==1;}),"the matching browser row is selected");
    };
    const auto confirm=[&](int program) {
        write(kBrowserConfirmIndex,1);
        check(wait([&]{return plugin.currentProgram()==program && !plugin.getBool(kUIBrowserOpenIndex);}),
              "the skin confirms the staged preset and returns to MAIN");
    };
    const auto checkRecallPublication=[&](int program,int previousRebuilds) {
        check(wait([&]{return plugin.currentProgram()==program && !plugin.getBool(kUIBrowserOpenIndex) &&
                             host.values[kUIBrowserOpenIndex].load()==0 &&
                             host.values[kBrowserCurrentIndex].load()==plugin.getNormalised(kBrowserCurrentIndex) &&
                             host.cachedSoftKnobsMatch(effect,plugin);}),
              "the preset title and all three Soft Knobs reach the host when the picker closes");
        const auto settled=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
        const auto tick=plugin.visualWorkerTick();
        check(wait([&]{return std::chrono::steady_clock::now()>=settled && plugin.visualWorkerTick()>=tick+8;}),
              "the visual worker settles after picker recall");
        check(host.rebuilds.load()==previousRebuilds,"preset recall does not force a global display refresh");
        host.queryHeader(effect);
        const auto title=host.headerUsesIndexedName?plugin.filePresetTitle(program):plugin.presetName(program);
        check(host.header()==std::make_pair(host.headerUsesIndexedName?0:plugin.presetHostSlot(program),
                                           title.substr(0,kVstMaxProgNameLen)),
              "the native title query returns the newly selected preset");
    };
    stage(bassdrum,"BASSDRUMBB");
    const int refreshesBeforeRecall=host.rebuilds.load();
    host.checkMainBindingsOnHeader.store(true);
    plugin.deferHostUpdatesForTest(true);
    const auto readoutsBeforeRecall=host.parameterCallbacks[size_t(readoutIndex)].load();
    confirm(bassdrum);
    const float recalledDelay=plugin.getNormalised(delay),recalledResonance=plugin.getNormalised(resonance);
    check(host.parameterCallbacks[size_t(readoutIndex)].load()==readoutsBeforeRecall &&
          host.values[size_t(knobIndex)].load()==.25f && recalledResonance!=.25f && softCaption()=="Sharpen",
          "the new assignment is active while the host still caches the distinct old dial value");
    turn(.25f);
    check(plugin.getNormalised(resonance)==recalledResonance && plugin.getNormalised(delay)==recalledDelay,
          "a replay of the cached dial value does not overwrite either preset field");
    const float firstValue=recalledResonance==.375f?.625f:.375f;
    turn(firstValue);
    check(plugin.getNormalised(resonance)==firstValue && plugin.getNormalised(delay)==recalledDelay,
          "the first real MAIN Q-Link turn uses the new resonance route before host readouts catch up");
    check(effect->getParameter(effect,knobHost)==firstValue,
          "a fresh host read sees the current Q-Link value before queued readouts arrive");
    const auto heldUntil=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
    check(wait([&]{return std::chrono::steady_clock::now()>=heldUntil;}) &&
          host.rebuilds.load()==refreshesBeforeRecall,
          "a preset confirmed in the visible list cannot refresh the header while MAIN is stale");
    host.echoSharedKnob.store(knobIndex);
    plugin.deferHostUpdatesForTest(false,kUIBrowserOpenIndex);
    check(wait([&]{return host.parameterCallbacks[size_t(readoutIndex)].load()>readoutsBeforeRecall &&
                          host.sharedEchoes.load()==1 && host.values[size_t(knobIndex)].load()==firstValue;}) &&
          plugin.getNormalised(resonance)==firstValue && plugin.getNormalised(delay)==recalledDelay,
          "the delayed host readout and synchronous dial echo preserve the user's edit");
    check(wait([&]{return host.browserCloses.load()==1;}) && host.closeWithStaleMainBindings.load()==0,
          "the browser closes only after the MPC has all three current Soft Knob bindings");
    checkRecallPublication(bassdrum,refreshesBeforeRecall);
    host.checkMainBindingsOnHeader.store(false);
    const auto publicationTick=plugin.visualWorkerTick();
    check(wait([&]{return plugin.visualWorkerTick()>publicationTick;}),"the dial publication completes");
    turnBassdrumQLinks();
    check(plugin.getNormalised(resonance)==.25f && plugin.getNormalised(delay)==recalledDelay,
          "after publication, Q-Link 2 accepts the former dial value on its new destination");

    plugin.setNormalised(resonance,squashyDelay);
    check(wait([&]{return plugin.getNormalised(resonance)==squashyDelay &&
                         host.values[size_t(knobIndex)].load()==squashyDelay;}),
          "the current dial is set to the exact value of the next preset's different destination");
    stage(squashy,"SQUASHY");
    const auto captionBeforeRecall=host.parameterNotifications[size_t(caption(slot))].load();
    const auto dialBeforeRecall=host.parameterCallbacks[size_t(knobIndex)].load();
    confirm(squashy);
    check(wait([&]{return host.parameterNotifications[size_t(caption(slot))].load()>captionBeforeRecall &&
                          host.parameterCallbacks[size_t(knobIndex)].load()>dialBeforeRecall &&
                          softCaption()=="Simple Delay" &&
                          effect->getParameter(effect,knobHost)==squashyDelay;}),
          "the new route publishes its dial and caption even though the knob value stays the same");
    const float unchangedResonance=plugin.getNormalised(resonance);
    const float nextValue=squashyDelay==.5f?.75f:.5f;
    turn(nextValue);
    check(plugin.getNormalised(delay)==nextValue && plugin.getNormalised(resonance)==unchangedResonance,
          "the same physical MAIN Q-Link follows the second preset's delay assignment");
    turn(0.f);
    check(wait([&]{return host.values[size_t(knobIndex)].load()==0.f;}),"the host caches the prior dial at zero");
    const int cut=findProgram("Cut KS");
    check(cut>=0,"the Cut KS fixture has a controller assignment");
    stage(cut,"CUT KS");
    plugin.deferHostUpdatesForTest(true);
    confirm(cut);
    turn(.5f);
    turn(0.f);
    process();
    check(effect->getParameter(effect,knobHost)==64.f/127.f,
          "an old zero from the host cannot replace a pending CC15 gesture before the next callback");
    plugin.deferHostUpdatesForTest(false);
    check(wait([&]{return host.values[size_t(knobIndex)].load()==64.f/127.f;}),
          "the old controller value is cached before the native preset change");
    const int mainCutoff=kFilterBaseCutoffParameters[0];
    effect->setParameter(effect,plugin.hostParameter(mainCutoff),.9375f);
    const float previousMainCutoff=plugin.getNormalised(mainCutoff);
    check(previousMainCutoff>.9f,"the MAIN filter knob holds a high cutoff before host recall");
    const auto cutoffRecallCount=host.parameterCallbacks[size_t(mainCutoff)].load();
    const auto hostRecallCount=host.parameterCallbacks[size_t(resonance)].load();
    plugin.deferHostUpdatesForTest(true);
    effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(bassdrum),nullptr,0);
    check(plugin.currentProgram()==bassdrum && softCaption()=="Sharpen",
          "the MPC preset menu commits the new resonance assignment without processing audio");
    const float nativeResonance=plugin.getNormalised(resonance);
    check(plugin.getNormalised(mainCutoff)!=previousMainCutoff,"the native preset also replaces the previous MAIN cutoff");
    check(nativeResonance!=64.f/127.f,"the recalled resonance differs from the cached controller value");
    turn(64.f/127.f);
    check(plugin.getNormalised(resonance)==nativeResonance,"the old controller readback leaves recalled resonance alone");
    const float nativeTurn=nativeResonance==.4375f?.5625f:.4375f;
    turn(nativeTurn);
    check(plugin.getNormalised(resonance)==nativeTurn,
          "the first real turn after native preset selection edits the new parameter before audio resumes");
    plugin.deferHostUpdatesForTest(false);
    check(wait([&]{return host.parameterCallbacks[size_t(resonance)].load()>hostRecallCount &&
                         host.values[size_t(knobIndex)].load()==nativeTurn &&
                         host.parameterCallbacks[size_t(mainCutoff)].load()>cutoffRecallCount &&
                         host.values[size_t(mainCutoff)].load()==plugin.getNormalised(mainCutoff);}),
          "the recalled MAIN cutoff and adopted Soft Knob reach the host after the native preset change");

    const auto bassdrumState=plugin.savePresetState();
    // Leave a controller gesture in flight and replace the preset again.
    // Only gestures accepted after that replacement belong to the new patch.
    auto controllerPreset=factoryPresetReference(uint32_t(cut));
    const auto loadControllerPreset=[&] {
        check(effect->dispatcher(effect,effSetChunk,1,VstIntPtr(controllerPreset.size()),controllerPreset.data(),0)==1,
              "a preset reference commits the controller assignment");
    };
    loadControllerPreset();
    turn(.875f);
    check(effect->getParameter(effect,knobHost)==111.f/127.f,
          "MAIN shows the queued controller gesture while the host is still stopped");
    loadControllerPreset();
    check(effect->getParameter(effect,knobHost)==0.f,"the newly loaded controller displays its reset value immediately");
    process();
    check(effect->getParameter(effect,knobHost)==0.f,"replacing a patch discards a pending controller turn for the old patch");
    loadControllerPreset();
    turn(.625f);
    process();
    check(effect->getParameter(effect,knobHost)==79.f/127.f,
          "the first controller turn after loading a preset survives the deferred audio reset");
    check(effect->dispatcher(effect,effSetChunk,1,VstIntPtr(bassdrumState.size()),
                             const_cast<uint8_t*>(bassdrumState.data()),0)==1 &&
          plugin.currentProgram()==bassdrum && softCaption()=="Sharpen",
          "a full preset chunk commits its program and assignment before the deferred audio reset");
    const float restoredTurn=nativeTurn==.75f?.5f:.75f;
    turn(restoredTurn);
    check(plugin.getNormalised(resonance)==restoredTurn,"the first turn after a full preset uses its restored assignment");
    // Full preset recall preserves the project's browser filters. Verify that
    // contract before clearing the prior search for the next recall fixture.
    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return plugin.getBool(kUIBrowserOpenIndex) &&
                         plugin.displayText(kBrowserSearchTextIndex)=="CUT KS" &&
                         plugin.getInt(kBrowserCountIndex)==1 &&
                         plugin.getInt(kBrowserRows[0])==cut+1 &&
                         host.values[size_t(kBrowserRows[0])].load()==plugin.getNormalised(kBrowserRows[0]);}) &&
          plugin.currentProgram()==bassdrum,
          "a full preset recall preserves the existing search without changing the active preset");
    write(kBrowserSearchOpenIndex,1);
    write(kBrowserSearchCommandIndex,127);
    write(kBrowserSearchOpenIndex,0);
    check(wait([&]{return plugin.displayText(kBrowserSearchTextIndex)=="Search presets..." &&
                         plugin.getInt(kBrowserCountIndex)==plugin.presetCount();}),
          "the browser keyboard clears the preserved search before the next recall fixture");
    write(kUIBrowserOpenIndex,0);
    const int airwave=findProgram("Airwave");
    check(airwave>=0,"Airwave is a factory preset with Soft Knob 1 unassigned");
    stage(airwave,"AIRWAVE");
    const auto closesBefore=host.browserCloses.load();
    const int refreshesBeforeAirwave=host.rebuilds.load();
    host.checkMainBindingsOnHeader.store(true);
    plugin.deferHostUpdatesForTest(true);
    confirm(airwave);
    check(!plugin.previewSoftKnobEnabled(0),"Airwave leaves Soft Knob 1 unassigned");
    plugin.deferHostUpdatesForTest(false,kUIBrowserOpenIndex);
    check(wait([&]{return host.browserCloses.load()>closesBefore;}) && host.closeWithStaleMainBindings.load()==0,
          "an unassigned first Soft Knob still delivers the complete bank before the browser closes");
    checkQLinkNames();
    checkRecallPublication(airwave,refreshesBeforeAirwave);

    // The snapshot test checks the patch applied to the Engine after replay.
    write(kEngineThreadIndex,0);
    process();
    const auto factoryAirwave=plugin.audiblePatch();
    const int cutoffHost=plugin.hostParameter(mainCutoff);
    const float previousCutoff=effect->getParameter(effect,cutoffHost);
    effect->setParameter(effect,cutoffHost,previousCutoff<.5f?.8125f:.1875f);
    process();
    const auto beforePicker=plugin.audiblePatch();
    check(!virion::samePatch(factoryAirwave,beforePicker),"the prior preset has an unsaved cutoff edit");
    auto beforeChunk=saveProject();
    stage(bassdrum,"BASSDRUMBB");
    const int rebuildsBeforeDoubleTap=host.rebuilds.load();
    write(kBrowserLoads[0],1);
    checkRecallPublication(bassdrum,rebuildsBeforeDoubleTap);
    turnBassdrumQLinks();
    process();
    const auto afterPicker=plugin.audiblePatch();
    check(!virion::samePatch(beforePicker,afterPicker),"the two browser selections have different sound settings");
    auto afterChunk=saveProject();
    write(kBrowserLoads[0],0);
    process();
    check(plugin.currentProgram()==bassdrum && virion::samePatch(afterPicker,plugin.audiblePatch()),
          "replaying the browser button's resting value has no preset state to restore");
    const auto restoreProject=[&](auto& state,int program,const virion::Patch& expected) {
        check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(state.size()),state.data(),0)==1,
              "the host can replay a complete project snapshot");
        check(wait([&]{return plugin.currentProgram()==program &&
                              virion::samePatch(expected,plugin.audiblePatch()) &&
                              host.values[kBrowserCurrentIndex].load()==plugin.getNormalised(kBrowserCurrentIndex) &&
                              host.cachedSoftKnobsMatch(effect,plugin);}),
              "the replay restores the edited patch, its skin title, and current Soft Knob values");
        host.queryHeader(effect);
        const auto title=host.headerUsesIndexedName?plugin.filePresetTitle(program):plugin.presetName(program);
        check(host.header()==std::make_pair(host.headerUsesIndexedName?0:plugin.presetHostSlot(program),
                                           title.substr(0,kVstMaxProgNameLen)),
              "the native title query follows the replayed patch");
        checkQLinkNames();
    };
    restoreProject(beforeChunk,airwave,beforePicker);
    restoreProject(afterChunk,bassdrum,afterPicker);
    std::cout<<"PASS: host project snapshots replay the original edited preset and the new selection\n";
    check(host.closeWithStaleMainBindings.load()==0 && host.headerWithStaleMainBindings.load()==0,
          "both picker confirm gestures deliver the MAIN Soft Knobs before closing");
    std::cout<<"PASS: browser, native menu and chunk Soft Knob recall, first Q-Link move, stale echoes, and equal-value route change ("
             <<effect->numParams<<" host slots, readout "<<plugin.hostParameter(readoutIndex)<<")\n";
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
}

void testCompactPresetCategories(bool requireUserPreset=false) {
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"the preset browser uses the compact MPC skin bindings");
    auto& plugin=*static_cast<Virion*>(effect->object);
    effect->user=&host;plugin.host_=&CachedHost::callback;
    host.headerUsesIndexedName=plugin.usesFactoryPresetFiles();
    for(int index=0;index<kParamCount;++index)host.values[size_t(index)].store(plugin.getNormalised(index));
    VirionPresetLibrary library;library.load();
    auto ordered=library.categories[0];
    check(!ordered.empty() && library.entries[size_t(ordered.front())].init,"Init is first in the compact browser");
    std::stable_sort(ordered.begin()+1,ordered.end(),[&](int a,int b) {
        return VirionPresetLibrary::searchTitle(library.entries[size_t(a)])<
               VirionPresetLibrary::searchTitle(library.entries[size_t(b)]);
    });
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{effect->processReplacing(effect,nullptr,outputs,32);};
    const auto wait=[&](auto ready) {
        for(int tick=0;tick<1500;++tick) {
            process();
            if(ready())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto write=[&](int index,float plain) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"the preset browser control has a published MPC handle");
        const float normal=plugin.param(index).toNormalised(plain);
        effect->setParameter(effect,physical,normal);
    };
    const int scrollbar=plugin.hostParameter(kBrowserScrollIndex);
    check(scrollbar>=0,"the native scrollbar has a published MPC handle");
    const auto drag=[&](float normal){effect->setParameter(effect,scrollbar,normal);};
    const int retiredDrag=plugin.hostParameter(kBrowserDragIndex);
    check(retiredDrag>=0,"the former row drag handle keeps its compact host slot");
    const int wheel=plugin.hostParameter(kBrowserCursorIndex);
    VstParameterProperties wheelProperties{};
    constexpr int integerWheelFlags=kVstParameterUsesIntegerMinMax|kVstParameterUsesIntStep;
    check(wheel>=0 && effect->dispatcher(effect,effGetParameterProperties,wheel,0,&wheelProperties,0)==1 &&
          (wheelProperties.flags&integerWheelFlags)==integerWheelFlags && wheelProperties.minInteger==0 &&
          wheelProperties.maxInteger==int(VirionPresetLibrary::maxPresets)-1 && wheelProperties.stepInteger==1 &&
          wheelProperties.largeStepInteger==1,"the VST cursor publishes its integer range and unit step");
    const auto nudgeCursor=[&](int delta) {
        const int lastDetent=int(VirionPresetLibrary::maxPresets)-1;
        const int detent=int(std::lround(effect->getParameter(effect,wheel)*float(lastDetent)));
        effect->setParameter(effect,wheel,float(std::clamp(detent+delta,0,lastDetent))/float(lastDetent));
    };
    const auto selectedRow=[&] {
        const int index=kBrowserSelectionRowIndex;
        const float normal=effect->getParameter(effect,plugin.hostParameter(index));
        return int(plugin.param(index).toPlain(normal));
    };
    const auto highlightedProgram=[&] {
        const int row=selectedRow();
        return row>0 && size_t(row)<=VirionPresetSearch::visibleRows ?
            plugin.getInt(kBrowserRows[size_t(row-1)])-1 : -1;
    };
    const auto selectionMatches=[&](uint32_t mask) {
        const int index=kBrowserCategoriesIndex,physical=plugin.hostParameter(index);
        const float normal=plugin.param(index).toNormalised(float(mask));
        return physical>=0 && uint32_t(plugin.getInt(index))==mask && host.values[size_t(index)].load()==normal &&
               effect->getParameter(effect,physical)==normal;
    };
    const auto save=[&](int selector) {
        void* chunk=nullptr;
        const auto size=effect->dispatcher(effect,effGetChunk,selector,0,&chunk,0);
        check(size>0 && chunk,"the compact plugin saves a valid state chunk");
        const auto* bytes=static_cast<const uint8_t*>(chunk);
        return std::vector<uint8_t>(bytes,bytes+size);
    };
    const auto restore=[&](int selector,std::vector<uint8_t>& state) {
        check(effect->dispatcher(effect,effSetChunk,selector,VstIntPtr(state.size()),state.data(),0)==1,
              "the compact plugin restores the saved state chunk");
    };
    constexpr size_t visibleRows=7;
    const auto& categoryNames=plugin.param(kBrowserCategoryIndex).choices;
    std::vector<std::string> categoryOrder{"All / Clear","Favorites","User","Uncategorized"};
    for(size_t code=1;code<VirionPresetLibrary::categoryNames.size();++code)
        if(!library.categories[code+2].empty())categoryOrder.emplace_back(VirionPresetLibrary::categoryNames[code]);
    std::sort(categoryOrder.begin()+3,categoryOrder.end(),[](const auto& left,const auto& right) {
        return std::lexicographical_compare(left.begin(),left.end(),right.begin(),right.end(),
            [](char a,char b) {
                const auto lowercase=[](char ch) {return ch>='A' && ch<='Z'?ch-'A'+'a':int(ch);};
                return lowercase(a)<lowercase(b);
            });
    });
    const int categoryWheel=plugin.hostParameter(kBrowserCategoryCursorIndex);
    const int categoryScrollbar=plugin.hostParameter(kBrowserCategoryScrollIndex);
    VstParameterProperties categoryWheelProperties{};
    check(categoryWheel>=0 && categoryScrollbar>=0 &&
          effect->dispatcher(effect,effGetParameterProperties,categoryWheel,0,&categoryWheelProperties,0)==1 &&
          (categoryWheelProperties.flags&integerWheelFlags)==integerWheelFlags &&
          categoryWheelProperties.minInteger==0 && categoryWheelProperties.maxInteger==49 &&
          categoryWheelProperties.stepInteger==1 && categoryWheelProperties.largeStepInteger==1,
          "the category list exposes a native integer wheel cursor and a scrollbar");
    const auto categoryValue=[&](int index) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"the category list control has a published MPC handle");
        return effect->getParameter(effect,physical);
    };
    const auto showCategory=[&](size_t row) {
        const int index=kBrowserCategoryRows[row],physical=plugin.hostParameter(index);
        check(physical>=0,"the category row has a published MPC handle");
        const float value=categoryValue(index);
        if(value==0.f || host.values[size_t(index)].load()!=value)return std::string{};
        char label[64]{};
        effect->dispatcher(effect,effGetParamDisplay,physical,0,label,0);
        return std::string(label);
    };
    const auto categoryViewportMatches=[&](size_t top) {
        for(size_t row=0;row<kBrowserCategoryRows.size();++row) {
            const auto label=showCategory(row);
            if(label!=categoryOrder[top+row])return false;
            // The skin shows the divider for the upper row-value band only.
            const float value=categoryValue(kBrowserCategoryRows[row]);
            if(label=="User"?value<.75f:value>=.25f)return false;
        }
        return true;
    };
    const auto focusedCategory=[&] {
        const auto index=kBrowserCategoryCursorRowIndex;
        const float value=categoryValue(index);
        if(host.values[size_t(index)].load()!=value)return std::string{};
        const auto row=size_t(plugin.param(index).toPlain(value));
        return row>0 && row<=kBrowserCategoryRows.size()?showCategory(row-1):std::string{};
    };
    const auto categoryChecked=[&](std::string_view name,bool checked) {
        for(size_t row=0;row<kBrowserCategoryRows.size();++row)if(showCategory(row)==name) {
            const int index=kBrowserCategoryCheckedRows[row];
            const float value=checked?1.f:0.f;
            return categoryValue(index)==value && host.values[size_t(index)].load()==value;
        }
        return false;
    };
    const auto onlyCategoriesChecked=[&](std::initializer_list<std::string_view> selected) {
        for(size_t row=0;row<kBrowserCategoryRows.size();++row) {
            const auto name=showCategory(row);
            const bool checked=std::find(selected.begin(),selected.end(),name)!=selected.end();
            if(name.empty() || !categoryChecked(name,checked))return false;
        }
        return true;
    };
    const auto tapCategory=[&](std::string_view name) {
        for(size_t row=0;row<kBrowserCategoryRows.size();++row)if(showCategory(row)==name) {
            write(kBrowserCategorySelectIndex,float(row+1));
            return;
        }
        check(false,"the tapped category is visible in the published viewport");
    };
    const auto nudgeCategory=[&](int delta) {
        const auto& parameter=plugin.param(kBrowserCategoryCursorIndex);
        const int detent=int(parameter.toPlain(effect->getParameter(effect,categoryWheel)));
        write(kBrowserCategoryCursorIndex,float(detent+delta));
    };
    const auto categoryName=[&](unsigned code)->std::string {
        const size_t index=size_t(code)+2;
        return code && index<categoryNames.size()?categoryNames[index]:"";
    };
    const auto expectedCategory=[&](int program)->std::string {
        if(program<0)return {};
        const auto codes=library.entries[size_t(program)].categories;
        const auto first=categoryName(codes[0]),second=categoryName(codes[1]);
        if(first.empty())return second;
        return second.empty()?first:first+" / "+second;
    };
    int starredProgram=-1;
    const auto presetCategoriesMatch=[&](int index,int program) {
        const int physical=plugin.hostParameter(index);
        check(physical>=0,"the existing preset category handle carries the User badge");
        const float value=effect->getParameter(effect,physical);
        if(host.values[size_t(index)].load()!=value)return false;
        const bool user=program>=0 && library.entries[size_t(program)].user;
        if(index==kBrowserCurrentCategoriesIndex) {
            if(user ? value<.75f : value>=.25f)return false;
        } else {
            const int expected=2*int(user)+int(program>=0 && program==starredProgram);
            if(int(std::lround(3.f*value))!=expected || std::min(3,int(4.f*value))!=expected)return false;
        }
        char categoryText[64]{};
        effect->dispatcher(effect,effGetParamDisplay,physical,0,categoryText,0);
        return categoryText==expectedCategory(program);
    };
    const auto bottom=[](const auto& entries) {return entries.size()>visibleRows?entries.size()-visibleRows:0;};
    const auto viewMatches=[&](const std::vector<int>& entries,size_t top) {
        if(plugin.getInt(kBrowserCountIndex)!=int(entries.size()) ||
           host.values[kBrowserCountIndex].load()!=plugin.getNormalised(kBrowserCountIndex))return false;
        for(size_t row=0;row<visibleRows;++row) {
            const int index=kBrowserRows[row],category=kBrowserRowCategories[row];
            const size_t offset=top+row;
            const int value=offset<entries.size()?entries[offset]+1:0;
            const float normal=plugin.param(index).toNormalised(float(value));
            if(plugin.getInt(index)!=value || host.values[size_t(index)].load()!=normal ||
               !presetCategoriesMatch(category,value-1))return false;
        }
        return true;
    };
    const int initialProgram=plugin.currentProgram();
    const auto activeRank=size_t(std::find(ordered.begin(),ordered.end(),initialProgram)-ordered.begin());
    check(activeRank<ordered.size(),"the initial preset is in the unfiltered catalogue");
    const auto openTop=activeRank<visibleRows?size_t(0):activeRank-visibleRows+1;

    // Open Categories directly on MAIN with the preset list closed.
    check(!library.entries[size_t(initialProgram)].user,"the starting factory preset is excluded by the User filter");
    write(kBrowserCategoriesOpenIndex,1);
    check(wait([&]{return plugin.getBool(kBrowserCategoriesOpenIndex) && categoryViewportMatches(0);}) &&
          categoryValue(kUIBrowserOpenIndex)==0.f,
          "touching Categories opens only the category picker");
    write(kBrowserConfirmIndex,1);
    effect->setParameter(effect,plugin.hostParameter(kUIBrowserOpenIndex),0.f);
    check(plugin.getBool(kBrowserCategoriesOpenIndex) && categoryValue(kUIBrowserOpenIndex)==0.f,
          "a stale preset Enter or closed-value echo cannot open Presets or dismiss Categories");
    tapCategory("User");
    check(wait([&]{return selectionMatches(1u) && onlyCategoriesChecked({"User"});}) &&
          plugin.getBool(kBrowserCategoriesOpenIndex) && categoryValue(kUIBrowserOpenIndex)==0.f,
          "tapping a category updates filters without opening Presets");
    write(kBrowserCategoriesOpenIndex,0);
    check(!plugin.getBool(kBrowserCategoriesOpenIndex) && categoryValue(kUIBrowserOpenIndex)==0.f &&
          plugin.currentProgram()==initialProgram,
          "Done returns to MAIN without opening Presets or changing the active preset");

    std::vector<int> filteredUser;
    for(int program:ordered)if(library.entries[size_t(program)].user)filteredUser.push_back(program);
    if(requireUserPreset)check(!filteredUser.empty(),"the User badge fixture contains a real external user preset");
    write(kBrowserConfirmIndex,1);
    check(wait([&]{return viewMatches(filteredUser,0) && selectionMatches(1u) &&
                         highlightedProgram()==(filteredUser.empty()?-1:filteredUser.front());}) &&
          !plugin.getBool(kBrowserCategoriesOpenIndex) && plugin.currentProgram()==initialProgram,
          "explicitly opening Presets honors the category chosen on MAIN even when it excludes the active preset");
    if(!filteredUser.empty()) {
        constexpr int header=kBrowserCurrentCategoriesIndex;
        const auto closedHeaderMatches=[&](int program,unsigned before) {
            return plugin.currentProgram()==program && !plugin.getBool(kUIBrowserOpenIndex) &&
                   host.values[kUIBrowserOpenIndex].load()==0.f &&
                   host.parameterCallbacks[header].load()>before && presetCategoriesMatch(header,program);
        };
        const auto beforeUser=host.parameterCallbacks[header].load();
        write(kBrowserConfirmIndex,1);
        check(wait([&]{return closedHeaderMatches(filteredUser.front(),beforeUser);}),
              "confirming a User row shows the closed MAIN badge and preserves the category text");
        starredProgram=filteredUser.front();
        write(kBrowserSearchCommandIndex,float(VirionPresetSearch::toggleFavorite));
        check(wait([&]{return host.values[kBrowserFavoriteIndex].load()==1.f && viewMatches(filteredUser,0);}),
              "a User favorite changes the cached row star while the list is closed");
        write(kBrowserConfirmIndex,1);
        check(wait([&]{return plugin.getBool(kUIBrowserOpenIndex) && viewMatches(filteredUser,0);}),
              "the User favorite carries both its origin and star when the picker reopens");
        starredProgram=-1;
        write(kBrowserSearchCommandIndex,float(VirionPresetSearch::toggleFavorite));
        check(wait([&]{return host.values[kBrowserFavoriteIndex].load()==0.f && viewMatches(filteredUser,0);}),
              "removing the User favorite clears its visible star without changing the filter");
        const auto beforeFactory=host.parameterCallbacks[header].load();
        effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(initialProgram),nullptr,0);
        check(wait([&]{return closedHeaderMatches(initialProgram,beforeFactory);}),
              "a native factory selection clears the closed MAIN User badge");
    }
    write(kUIBrowserOpenIndex,0);
    const float earlierCategoryRow=categoryValue(kBrowserCategoryRows.front());
    write(kBrowserCategoryConfirmIndex,1);
    check(wait([&]{return plugin.getBool(kBrowserCategoriesOpenIndex) && categoryViewportMatches(0) &&
                          categoryValue(kBrowserCategoryRows.front())!=earlierCategoryRow;}) &&
          categoryValue(kUIBrowserOpenIndex)==0.f,
          "the hardware confirm opens Categories independently from MAIN and publishes its new viewport");
    tapCategory("All / Clear");
    check(wait([&]{return onlyCategoriesChecked({"All / Clear"}) && selectionMatches(0);}),
          "All / Clear clears filters without opening the preset list");
    write(kBrowserCategoriesOpenIndex,0);
    write(kBrowserConfirmIndex,1);
    check(wait([&]{return viewMatches(ordered,openTop) && highlightedProgram()==initialProgram;}),
          "the compact host receives a viewport highlighting the active preset on first open");
    check(plugin.getBool(kUIBrowserOpenIndex) && plugin.currentProgram()==initialProgram,
          "pressing Enter on the closed preset field opens the list without loading a preset");
    check(selectionMatches(0),"all category selections are initially off");
    check(plugin.displayText(kBrowserCountIndex)==std::to_string(ordered.size())+" presets",
          "the unfiltered browser displays its total preset count");
    check(std::abs(effect->getParameter(effect,scrollbar)-
                   (1.f-float(openTop)/float(bottom(ordered))))<1.e-6f,
          "the native scrollbar represents the active preset viewport");
    const auto audibleBeforeNavigation=plugin.audiblePatch();
    const auto nativeBeforeNavigation=effect->dispatcher(effect,effGetProgram,0,0,nullptr,0);
    constexpr int wheelTarget=11;
    write(kBrowserCursorIndex,wheelTarget);
    check(wait([&]{return highlightedProgram()==ordered[wheelTarget];}),
          "turning the wheel moves the highlighted preset into view across the viewport boundary");
    nudgeCursor(1);
    check(wait([&]{return highlightedProgram()==ordered[wheelTarget+1];}),
          "one native increment moves down to the next preset");
    nudgeCursor(-1);
    check(wait([&]{return highlightedProgram()==ordered[wheelTarget];}),
          "one native decrement highlights the previous preset");
    check(plugin.currentProgram()==initialProgram && virion::samePatch(audibleBeforeNavigation,plugin.audiblePatch()) &&
          effect->dispatcher(effect,effGetProgram,0,0,nullptr,0)==nativeBeforeNavigation,
          "turning the wheel leaves the current preset, audible patch, and native program unchanged");
    const auto topAt=[&](float scroll){return size_t(std::lround(scroll*float(bottom(ordered))));};
    drag(.625f);
    const auto touchTop=topAt(.375f);
    check(wait([&]{return viewMatches(ordered,touchTop) && highlightedProgram()==ordered[touchTop];}),
          "dragging the scrollbar reanchors the wheel inside the visible results");
    write(kBrowserSelectRows[3],1);
    effect->setParameter(effect,retiredDrag,0.f);
    effect->setParameter(effect,retiredDrag,.875f);
    effect->setParameter(effect,retiredDrag,.25f);
    effect->setParameter(effect,wheel,effect->getParameter(effect,wheel));
    check(wait([&]{return viewMatches(ordered,touchTop) && highlightedProgram()==ordered[touchTop+3];}),
          "a row tap highlights the displayed preset after scrolling, including a native focus echo");
    check(effect->getParameter(effect,retiredDrag)==.5f && effect->getParameter(effect,scrollbar)==.625f &&
          plugin.currentProgram()==initialProgram && plugin.getBool(kUIBrowserOpenIndex),
          "the retired drag handle cannot scroll, load a program, or close the browser");
    if(!filteredUser.empty()) {
        const auto limit=ordered.begin()+bottom(ordered)+1;
        const auto factory=std::find_if(ordered.begin(),limit,[&](int program) {
            return !library.entries[size_t(program)].user;
        });
        check(factory!=limit,"the User badge fixture can recycle its first row for a factory preset");
        const auto factoryTop=size_t(factory-ordered.begin());
        drag(1.f-float(factoryTop)/float(bottom(ordered)));
        check(wait([&]{return viewMatches(ordered,factoryTop);}),
              "the recycled first row clears the User badge when it displays a factory preset");
    }
    drag(1.f);
    check(wait([&]{return viewMatches(ordered,0);}),"the scrollbar still reaches the start");
    const int markedProgram=plugin.currentProgram();
    const std::vector<int> markedOnly{markedProgram};
    check(!library.entries[size_t(markedProgram)].user,"the active preset is a factory program");
    const auto markedRank=size_t(std::find(ordered.begin(),ordered.end(),markedProgram)-ordered.begin());
    const auto markedTop=std::min(markedRank,bottom(ordered));
    drag(1.f-float(markedTop)/float(bottom(ordered)));
    check(wait([&]{return viewMatches(ordered,markedTop);}),"the unfiltered list shows the active factory preset");
    starredProgram=markedProgram;
    write(kBrowserSearchCommandIndex,float(VirionPresetSearch::toggleFavorite));
    check(wait([&]{return host.values[kBrowserFavoriteIndex].load()==1.f && viewMatches(ordered,markedTop);}),
          "favoriting the visible factory preset updates its row star without refiltering");
    const auto otherTop=markedRank<bottom(ordered)?bottom(ordered):size_t(0);
    drag(1.f-float(otherTop)/float(bottom(ordered)));
    check(wait([&]{return viewMatches(ordered,otherTop);}),"recycling the rows does not attach the star to another preset");
    drag(1.f);
    check(wait([&]{return viewMatches(ordered,0);}),"the scrollbar returns to the first preset");
    std::vector<int> userPresets,userOrFavorite;
    for(int program:ordered) {
        const bool user=library.entries[size_t(program)].user;
        if(user)userPresets.push_back(program);
        if(user || program==markedProgram)userOrFavorite.push_back(program);
    }
    write(kBrowserCategoryConfirmIndex,1);
    check(wait([&]{return plugin.getBool(kBrowserCategoriesOpenIndex) && categoryViewportMatches(0) &&
                         onlyCategoriesChecked({"All / Clear"}) && focusedCategory()=="All / Clear";}),
          "Enter on Categories opens the unfiltered list with only All / Clear checked");
    check(effect->getParameter(effect,categoryScrollbar)==1.f,"the category scrollbar starts at the top");
    plugin.deferHostUpdatesForTest(true);
    effect->setParameter(effect,categoryScrollbar,0.f);
    const auto stalledTick=plugin.visualWorkerTick();
    check(wait([&]{return plugin.visualWorkerTick()>=stalledTick+2;}),
          "the category scroll is processed while the host viewport is deferred");
    write(kBrowserCategorySelectIndex,3);
    const auto staleTapTick=plugin.visualWorkerTick();
    check(wait([&]{return plugin.visualWorkerTick()>=staleTapTick+2;}) &&
          plugin.getInt(kBrowserCategoriesIndex)==0,
          "tapping a stale category row while scrolling cannot select the wrong filter");
    plugin.deferHostUpdatesForTest(false);
    const size_t categoryBottom=categoryOrder.size()-kBrowserCategoryRows.size();
    check(wait([&]{return categoryViewportMatches(categoryBottom);}) &&
          effect->getParameter(effect,categoryScrollbar)==0.f,
          "dragging the category scrollbar reaches the final alphabetical rows");
    effect->setParameter(effect,categoryScrollbar,1.f-1.f/float(categoryBottom));
    check(wait([&]{return categoryViewportMatches(1);}),"the divider follows User when the list scrolls one row");
    effect->setParameter(effect,categoryScrollbar,1.f);
    check(wait([&]{return categoryViewportMatches(0);}),"dragging the category scrollbar back reaches the special rows");
    tapCategory("User");
    check(wait([&]{return selectionMatches(1u) && viewMatches(userPresets,0) && onlyCategoriesChecked({"User"}) &&
                         focusedCategory()=="User";}) && plugin.getBool(kBrowserCategoriesOpenIndex),
          "tapping User unchecks All / Clear and keeps the category list open");
    nudgeCategory(-1);
    check(wait([&]{return focusedCategory()=="Favorites" && categoryChecked("Favorites",false) &&
                         categoryChecked("User",true);}),
          "a wheel step focuses Favorites with the existing checkmark still on User");
    write(kBrowserCategoryConfirmIndex,1);
    check(wait([&]{return viewMatches(userOrFavorite,0) && selectionMatches(1u) &&
                         host.values[kBrowserFavoriteIndex].load()==1.f &&
                         host.values[kBrowserFavoritesFilterIndex].load()==1.f &&
                         onlyCategoriesChecked({"Favorites","User"});}) &&
          plugin.getBool(kBrowserCategoriesOpenIndex),
          "the wheel press adds Favorites alongside User and keeps the list open");
    tapCategory("All / Clear");
    check(wait([&]{return viewMatches(ordered,0) && selectionMatches(0) &&
                         onlyCategoriesChecked({"All / Clear"});}) && plugin.getBool(kBrowserCategoriesOpenIndex),
          "All / Clear clears both filters and checks only itself while the list stays open");
    tapCategory("Favorites");tapCategory("User");
    check(wait([&]{return onlyCategoriesChecked({"Favorites","User"});}),
          "new selections replace All / Clear and remain independently checked");
    tapCategory("User");
    check(wait([&]{return onlyCategoriesChecked({"Favorites"});}),
          "tapping a checked category removes only that category from the filter");
    write(kBrowserCategoriesOpenIndex,0);
    check(wait([&]{return viewMatches(markedOnly,0) && selectionMatches(0) &&
                          host.values[kBrowserFavoritesFilterIndex].load()==1.f &&
                          highlightedProgram()==markedProgram;}),
          "Done returns focus to the active preset in the filtered list");
    starredProgram=-1;
    write(kBrowserSearchCommandIndex,float(VirionPresetSearch::toggleFavorite));
    check(wait([&]{return viewMatches({},0) && host.values[kBrowserFavoriteIndex].load()==0.f;}),
          "the compact host clears the star and favorite result when the same button is tapped again");
    write(kBrowserCategoryCommandIndex,1);
    check(wait([&]{return viewMatches(ordered,0) && host.values[kBrowserFavoritesFilterIndex].load()==0.f;}),
          "All / Clear resets the compact Favorites filter");
    auto preset=save(1);
    drag(.5f);
    check(wait([&]{return viewMatches(ordered,(bottom(ordered)+1)/2);}),"the native thumb drags to the middle of the list");
    drag(0.f);
    check(wait([&]{return viewMatches(ordered,bottom(ordered));}) && effect->getParameter(effect,scrollbar)==0.f,
          "dragging the thumb down reaches the final seven presets");
    check(plugin.currentProgram()==markedProgram,"dragging the browser scroll control does not load presets");

    const int lead=int(std::find(categoryNames.begin(),categoryNames.end(),"Lead")-categoryNames.begin());
    const int bass=int(std::find(categoryNames.begin(),categoryNames.end(),"Bass")-categoryNames.begin());
    check(lead>0 && bass>0 && size_t(std::max(lead,bass))<library.categories.size(),"the factory catalogue has Lead and Bass categories");
    const auto mask=(1u<<(lead-1))|(1u<<(bass-1));
    std::vector<bool> inUnion(library.entries.size());
    for(int category:{lead,bass})for(int program:library.categories[size_t(category)])inUnion[size_t(program)]=true;
    std::vector<int> combined;
    for(int program:ordered)if(inUnion[size_t(program)])combined.push_back(program);
    check(combined.size()>visibleRows,"Lead and Bass span a scrollable viewport");
    const auto toggle=[&](int category) {write(kBrowserCategoryCommandIndex,float(category+1));};
    write(kBrowserCategoriesOpenIndex,1);
    check(wait([&]{return categoryViewportMatches(0);}),"opening categories resets its own viewport");
    const auto focusCategory=[&](const std::string& name) {
        const auto found=std::find(categoryOrder.begin(),categoryOrder.end(),name);
        check(found!=categoryOrder.end(),"the factory category has a list position");
        write(kBrowserCategoryCursorIndex,float(found-categoryOrder.begin()));
        check(wait([&]{return focusedCategory()==name;}),"the hardware wheel scrolls the focused category into view");
    };
    focusCategory("Lead");
    const auto leadPosition=std::find(categoryOrder.begin(),categoryOrder.end(),"Lead");
    nudgeCategory(1);
    check(wait([&]{return focusedCategory()==*(leadPosition+1);}),
          "one clockwise wheel detent moves down after scrolling beyond the first page");
    nudgeCategory(-1);
    check(wait([&]{return focusedCategory()=="Lead" && categoryChecked("Lead",false);}),
          "one counterclockwise wheel detent returns to Lead without selecting it");
    write(kBrowserCategoryConfirmIndex,1);
    check(wait([&]{return selectionMatches(1u<<(lead-1)) && categoryChecked("Lead",true);}) &&
          plugin.getBool(kBrowserCategoriesOpenIndex) && plugin.currentProgram()==markedProgram,
          "the hardware confirm toggles Lead without loading a preset or closing the category picker");
    focusCategory("Bass");
    tapCategory("Bass");
    check(wait([&]{return selectionMatches(mask) && categoryChecked("Bass",true);}),
          "touch selection and wheel confirmation combine across category viewports");
    focusCategory("Lead");
    tapCategory("Lead");
    check(wait([&]{return selectionMatches(1u<<(bass-1)) && categoryChecked("Lead",false);}),
          "returning to an earlier category shows its checkmark and allows deselection");
    tapCategory("Lead");
    check(wait([&]{return categoryChecked("Lead",true);}),"a second touch reselects Lead");
    write(kBrowserCategoriesOpenIndex,0);
    check(wait([&]{return uint32_t(plugin.getInt(kBrowserCategoriesIndex))==mask &&
                          selectionMatches(mask) && viewMatches(combined,0);}),
          "both categories form one alphabetic, duplicate-free result list and reset the scroll");

    std::vector<int> matching;
    for(int program:combined)
        if(VirionPresetLibrary::searchTitle(library.entries[size_t(program)]).find('a')!=std::string::npos)matching.push_back(program);
    check(!matching.empty() && matching.size()<combined.size(),"the search has a nonempty, strictly narrower factory result");
    const int original=plugin.currentProgram();
    write(kBrowserSearchOpenIndex,1);
    const auto searchText=kBrowserSearchTextIndex;
    const auto oldSearchValue=host.values[searchText].load();
    write(kBrowserSearchCommandIndex,'A');
    check(wait([&]{return plugin.displayText(searchText)=="A" &&
                         std::abs(host.values[searchText].load()-oldSearchValue)>.1f;}),
          "the visible search edit sends a full-sized host display refresh");
    write(kBrowserSearchCommandIndex,'A');
    check(wait([&]{return plugin.displayText(searchText)=="AA";}),"a repeated key types twice with the keyboard open");
    write(kBrowserSearchCommandIndex,8);
    check(wait([&]{return plugin.displayText(searchText)=="A";}),"Backspace removes the second letter");
    write(kBrowserSearchOpenIndex,0);
    check(wait([&]{return plugin.displayText(kBrowserSearchTextIndex)=="A" && viewMatches(matching,0);}),
          "a case-insensitive search narrows the category results through the compact host");
    check(plugin.displayText(kBrowserCountIndex)==std::to_string(matching.size())+" of "+std::to_string(ordered.size())+" presets" &&
          plugin.currentProgram()==original,"search displays both counts without selecting a preset");
    const std::string emptyQuery="~!~";
    check(std::none_of(combined.begin(),combined.end(),[&](int program) {
        return VirionPresetLibrary::searchTitle(library.entries[size_t(program)]).find(emptyQuery)!=std::string::npos;
    }),"the blank-row fixture has no matching title");
    write(kBrowserSearchOpenIndex,1);
    write(kBrowserSearchCommandIndex,127);
    for(unsigned char letter:emptyQuery)write(kBrowserSearchCommandIndex,letter);
    write(kBrowserSearchOpenIndex,0);
    check(wait([&]{return viewMatches({},0);}),"no matches clear all seven native title and category labels");
    write(kBrowserConfirmIndex,1);
    process();
    check(plugin.getBool(kUIBrowserOpenIndex) && selectedRow()==0 && plugin.currentProgram()==original,
          "confirming an empty search cannot load a previously highlighted preset");
    for(size_t row=0;row<visibleRows;++row)
        check(host.parameterCallbacks[size_t(kBrowserRows[row])].load()==
              host.parameterCallbacks[size_t(kBrowserRowCategories[row])].load(),
              "each title notification has a matching category and favorite notification");

    write(kBrowserSearchOpenIndex,1);
    write(kBrowserSearchCommandIndex,127);
    write(kBrowserSearchOpenIndex,0);
    check(wait([&]{return viewMatches(combined,0);}),"clearing the search restores both selected categories");

    drag(0.f);
    const auto last=bottom(combined);
    check(wait([&]{return viewMatches(combined,last);}),"the selected categories scroll through the last matching preset");
    write(kBrowserCategoriesIndex,float(mask));
    check(plugin.get(kBrowserScrollIndex)==1.f,"an echoed category mask does not reset the scroll");

    const int selected=combined.back();
    check(selected!=original && selected!=combined[visibleRows-1],"the two viewports offer distinct preset identities");
    plugin.deferHostUpdatesForTest(true);
    drag(1.f);
    const auto scrolled=plugin.visualWorkerTick();
    check(wait([&]{return plugin.visualWorkerTick()>=scrolled+3;}),"the display worker prepares the scrolled rows");
    check(viewMatches(combined,last),
          "pending rows and their category text remain at the last delivered viewport until the host receives the update");
    write(kBrowserSelectRows[visibleRows-1],1);
    process();
    check(plugin.currentProgram()==original && plugin.getBool(kUIBrowserOpenIndex),
          "the first tap only stages the last delivered row and leaves playback alone");
    write(kBrowserConfirmIndex,1);
    drag(0.f);
    plugin.deferHostUpdatesForTest(false);
    check(wait([&]{return plugin.currentProgram()==selected && plugin.getInt(kBrowserCurrentIndex)==selected;}),
          "OK confirms the staged preset by identity even if the underlying viewport is changing");
    write(kUIBrowserOpenIndex,1);
    drag(0.f);
    check(wait([&]{return viewMatches(combined,last);}),"the filtered view can be reopened and scrolled after a selection");
    auto project=save(0);
    for(const int category:kBrowserRowCategories) {
        const auto& id=plugin.param(category).id;
        check(std::search(project.begin(),project.end(),id.begin(),id.end())==project.end() &&
              std::search(preset.begin(),preset.end(),id.begin(),id.end())==preset.end(),
              "derived row categories and User badges do not enter project or preset chunks");
        check(!effect->dispatcher(effect,effCanBeAutomated,plugin.hostParameter(category),0,nullptr,0),
              "the reused category and User badge handles stay out of automation");
    }
    const auto transientAbsent=[&](int index) {
        const auto& id=plugin.param(index).id;
        return std::search(project.begin(),project.end(),id.begin(),id.end())==project.end() &&
               std::search(preset.begin(),preset.end(),id.begin(),id.end())==preset.end();
    };
    check(transientAbsent(kBrowserCurrentCategoriesIndex),"the derived MAIN category and User badge are transient");
    check(!effect->dispatcher(effect,effCanBeAutomated,plugin.hostParameter(kBrowserCurrentCategoriesIndex),0,nullptr,0),
          "the reused MAIN category and User badge handle stays out of automation");
    for(const int index:{kBrowserCursorIndex,kBrowserConfirmIndex,kBrowserDragIndex,kBrowserSelectionRowIndex})
        check(transientAbsent(index),"preset navigation and highlighting are transient UI state");
    for(const int index:kBrowserSelectRows)
        check(transientAbsent(index),"row selection actions are absent from saved state");
    for(const int index:{kBrowserCategoryCursorIndex,kBrowserCategoryScrollIndex,kBrowserCategoryConfirmIndex,
                         kBrowserCategoryCursorRowIndex,kBrowserCategorySelectIndex})
        check(transientAbsent(index),"the category list cursor and inputs are transient");
    for(const auto* rows:{&kBrowserCategoryRows,&kBrowserCategoryCheckedRows})
        for(const int index:*rows)
            check(transientAbsent(index),"category list readbacks and taps are transient");

    restore(1,preset);
    const auto reopenedTick=plugin.visualWorkerTick();
    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return plugin.visualWorkerTick()>=reopenedTick+3 &&
                          selectionMatches(mask) && plugin.get(kBrowserScrollIndex)==1.f && viewMatches(combined,last);}),
          "recalling a preset preserves the project's multi-category filter and scroll position");
    write(kBrowserCategoriesOpenIndex,1);
    toggle(VirionPresetSearch::favoritesCategoryCommand-1);
    check(wait([&]{return host.values[kBrowserFavoritesFilterIndex].load()==1.f &&
                          selectionMatches(mask);}),
          "selecting Favorites retains both ordinary category highlights");
    toggle(0);
    write(kBrowserCategoriesOpenIndex,0);
    check(wait([&]{return viewMatches(ordered,0) && selectionMatches(0) &&
                          host.values[kBrowserFavoritesFilterIndex].load()==0.f;}),
          "All clears every highlight and returns to the first viewport");
    restore(0,project);
    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return uint32_t(plugin.getInt(kBrowserCategoriesIndex))==mask &&
                          plugin.get(kBrowserScrollIndex)==1.f && plugin.currentProgram()==selected &&
                          viewMatches(combined,last) && selectionMatches(mask);}),
          "reloading a project restores the exact multi-category viewport and highlights");

    const auto step=[&](int command){write(kBrowserSearchCommandIndex,float(command));};
    step(VirionPresetSearch::previousPreset);step(VirionPresetSearch::previousPreset);
    check(wait([&]{return plugin.currentProgram()==combined[combined.size()-3];}),
          "two rapid Previous taps load two entries back in the filtered list");
    step(VirionPresetSearch::nextPreset);
    check(wait([&]{return plugin.currentProgram()==combined[combined.size()-2];}),
          "Next returns one preset forward in the filtered list");
    step(VirionPresetSearch::nextPreset);step(VirionPresetSearch::nextPreset);
    check(wait([&]{return plugin.currentProgram()==combined.front() &&
                         effect->dispatcher(effect,effGetProgram,0,0,nullptr,0)==plugin.presetHostSlot(combined.front());}),
          "Next wraps to the first match and keeps the native preset identity in sync");
    check(uint32_t(plugin.getInt(kBrowserCategoriesIndex))==mask && plugin.get(kBrowserScrollIndex)==1.f &&
          plugin.displayText(kBrowserSearchTextIndex)=="Search presets...",
          "previous and next preserve categories, search and scroll");
    const auto excluded=std::find_if(ordered.begin(),ordered.end(),[&](int program){return !inUnion[size_t(program)];});
    check(excluded!=ordered.end(),"the category filter omits at least one factory preset");
    effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(*excluded),nullptr,0);
    process();
    check(plugin.currentProgram()==*excluded && uint32_t(plugin.getInt(kBrowserCategoriesIndex))==mask,
          "a host preset change can leave the active browser filter in place");
    step(VirionPresetSearch::previousPreset);
    check(wait([&]{return plugin.currentProgram()==combined.back();}),
          "Previous enters the last match when the current preset is outside the filter");

    write(kUIBrowserOpenIndex,1);
    drag(0.f);
    check(wait([&]{return viewMatches(combined,last);}),"the touch confirmation fixture starts in the final filtered viewport");
    const int doubleTapped=combined[last];
    check(doubleTapped!=plugin.currentProgram(),"the touch confirmation fixture selects a different preset");
    write(kBrowserSelectRows[0],1);
    check(wait([&]{return highlightedProgram()==doubleTapped;}) && plugin.currentProgram()==combined.back(),
          "the first tap highlights a filtered row without loading it");
    write(kBrowserLoads[0],1);
    check(wait([&]{return plugin.currentProgram()==doubleTapped && !plugin.getBool(kUIBrowserOpenIndex);}),
          "double-tapping the row confirms it and closes the browser");

    write(kBrowserConfirmIndex,1);
    check(wait([&]{return plugin.getBool(kUIBrowserOpenIndex) && highlightedProgram()==doubleTapped &&
                          viewMatches(combined,last);}),
          "reopening after a double tap retains the viewport and highlights the active preset");
    write(kBrowserCursorIndex,float(last+1));
    check(wait([&]{return highlightedProgram()==combined[last+1];}),"wheel movement stages an adjacent filtered result");
    write(kUIBrowserOpenIndex,0);
    check(plugin.currentProgram()==doubleTapped,"closing the list discards the staged change");
    write(kBrowserConfirmIndex,1);
    check(wait([&]{return plugin.getBool(kUIBrowserOpenIndex) && highlightedProgram()==doubleTapped;}),
          "reopening does not treat a cancelled wheel selection as confirmed");
    write(kBrowserCursorIndex,float(last+2));
    check(wait([&]{return highlightedProgram()==combined[last+2];}),"the wheel stages another filtered result");
    write(kBrowserConfirmIndex,1);
    check(wait([&]{return plugin.currentProgram()==combined[last+2] && !plugin.getBool(kUIBrowserOpenIndex);}),
          "pressing Enter confirms the wheel-highlighted preset and closes the list");
    // A native-menu preset change can set the active patch on either side
    // of the saved browser viewport. Opening moves only as far as needed.
    const auto loadHost=[&](int program) {
        effect->dispatcher(effect,effSetProgram,0,plugin.presetHostSlot(program),nullptr,0);
        check(wait([&]{return plugin.currentProgram()==program;}),"the native header selects the requested preset");
    };
    drag(1.f);
    loadHost(combined.back());
    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return highlightedProgram()==combined.back() && viewMatches(combined,last) &&
                          effect->getParameter(effect,scrollbar)==0.f;}),
          "opening scrolls down to the active preset below the saved viewport and updates the native thumb");
    write(kUIBrowserOpenIndex,0);
    constexpr size_t above=2;
    loadHost(combined[above]);
    write(kBrowserConfirmIndex,1);
    check(wait([&]{return highlightedProgram()==combined[above] && viewMatches(combined,above) &&
                          std::abs(effect->getParameter(effect,scrollbar)-
                                   (1.f-float(above)/float(last)))<1.e-6f;}),
          "Enter opens and scrolls up only far enough to highlight the active preset");

    write(kBrowserSearchOpenIndex,1);
    for(unsigned char letter:emptyQuery)write(kBrowserSearchCommandIndex,letter);
    write(kBrowserSearchOpenIndex,0);
    check(wait([&]{return viewMatches({},0);}),"an incompatible search can hide the active preset while the browser is open");
    write(kUIBrowserOpenIndex,0);
    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return highlightedProgram()==combined[above] &&
                          viewMatches(combined,0) && selectionMatches(mask) &&
                          plugin.displayText(kBrowserSearchTextIndex)=="Search presets...";}),
          "opening clears a search that hides the active preset and preserves the matching category filter");

    const auto excludedTitle=VirionPresetLibrary::searchTitle(library.entries[size_t(*excluded)]);
    const auto letter=excludedTitle.find_first_of("abcdefghijklmnopqrstuvwxyz");
    check(letter!=std::string::npos,"the excluded preset has a letter for a compatible search");
    const std::string query(1,excludedTitle[letter]);
    write(kBrowserSearchOpenIndex,1);
    write(kBrowserSearchCommandIndex,query[0]);
    write(kBrowserSearchOpenIndex,0);
    check(wait([&]{return plugin.displayText(kBrowserSearchTextIndex)==query;}),
          "the search remains independent of the selected categories");
    write(kUIBrowserOpenIndex,0);
    loadHost(*excluded);
    write(kUIBrowserOpenIndex,1);
    check(wait([&]{return highlightedProgram()==*excluded && selectionMatches(0) &&
                          plugin.displayText(kBrowserSearchTextIndex)==query;}),
          "opening clears category filters that exclude the active preset and keeps a search that includes it");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: compact preset opening, active highlight and autoscroll, filters, wheel, row taps and state recall\n";
}

void testCompactHostParameters() {
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"packaged MPC effect advertises the compact parameter count");
    auto& plugin=*static_cast<Virion*>(effect->object);
    const bool grouped=plugin.groupedHostParameters();
    const bool reordered=grouped || plugin.sortedHostParameters();
    std::ifstream profile(mpc::contentPath("virion-mpc-parameters.profile"));
    std::string version;
    int internal=0,advertised=0;
    check(bool(profile>>version>>internal>>advertised) && internal==kParamCount && advertised==effect->numParams,
          "the declared compact profile matches the effect");
    int holes=0,canonicalAliases=0,automation=0;
    for(int physical=0;physical<effect->numParams;++physical) {
        int listed=-1;
        check(bool(profile>>listed),"the profile identifies every host slot");
        const int canonical=plugin.canonicalHostParameter(physical);
        const auto canAutomate=effect->dispatcher(effect,effCanBeAutomated,physical,0,nullptr,0);
        if(canonical<0) {
            if(reordered) {
                const bool retiredInsert=std::find(kRetainedInsertBypassParameters.begin(),
                    kRetainedInsertBypassParameters.end(),listed)!=kRetainedInsertBypassParameters.end();
                check(retiredInsert || (version=="VIRION_MPC_PARAMETERS_4" && listed==-1),
                      "reordered holes belong to retained insert slots or a sparse grouped profile");
            }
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
            if(!reordered)check(alias==physical,"legacy MPC sound automation retains its existing numeric index");
        }
        check(plugin.hostParameter(canonical)==physical && effect->getParameter(effect,physical)==plugin.hostParameterValue(canonical),
              "published parameters have a reversible, readable canonical binding");
    }
    check(canonicalAliases && automation,"compact build exercises canonical editor aliases and sound automation");
    if(!reordered)check(holes>0,"legacy slots preserve their holes");
    if(grouped) {
        int previous=-1;
        for(const char* id:{"gain","oscillatorMix","amplitude.attack","cutoffHz","lfo0.rateHz",
                            "ui.tiMatrix.0.source","arpeggiator.pattern","effects.delayMix","keyMode",
                            "browser.categories","visual.settings.health"}) {
            const int index=plugin.hostParameter(indexOf(plugin,id));
            check(index>previous,"the actual host slots follow the parameter group order");
            previous=index;
        }
    }
    check(plugin.hostParameter(indexOf(plugin,"source0.algorithm.nativeRequired"))==-1,
          "hidden engine routing metadata leaves the host surface");
    testEnvelopeHostParameters(*effect,plugin,false);
    if(!plugin.sortedHostParameters())testGroupedHostParameterNames(*effect,plugin);
    for(const auto* readouts:{&kFilterAvailableParameters,&kFilterCutoffParameters,&kFilterQParameters}) {
        for(int canonical:*readouts) {
            const int physical=plugin.hostParameter(canonical);
            check(physical>=0,"the native filter readout is published");
            const float before=effect->getParameter(effect,physical);
            effect->setParameter(effect,physical,before<.5f?1.f:0.f);
            check(effect->getParameter(effect,physical)==before,"host writes cannot replace derived filter readouts");
        }
    }
    const auto checkBrowserControl=[&](int index) {
        const int host=plugin.hostParameter(index);
        check(host>=0 && !effect->dispatcher(effect,effCanBeAutomated,host,0,nullptr,0),
              "preset browser controls are available to the skin and excluded from automation");
    };
    for(const int index:{kUIBrowserOpenIndex,kBrowserCurrentIndex,kBrowserCountIndex,kBrowserScrollIndex,
                         kBrowserSearchCommandIndex,kBrowserSearchTextIndex,kBrowserSearchOpenIndex,
                         kBrowserCategoriesIndex,kBrowserCategoryCommandIndex,kBrowserCategorySummaryIndex,
                         kBrowserCategoriesOpenIndex,kBrowserFavoritesFilterIndex,kBrowserFavoriteIndex,
                         kBrowserCursorIndex,kBrowserConfirmIndex,kBrowserDragIndex,kBrowserSelectionRowIndex})
        checkBrowserControl(index);
    for(const int index:kBrowserSelectRows)checkBrowserControl(index);
    for(const int index:{kBrowserCategoryCursorIndex,kBrowserCategoryScrollIndex,kBrowserCategoryConfirmIndex,
                         kBrowserCategoryCursorRowIndex,kBrowserCategorySelectIndex})
        checkBrowserControl(index);
    for(const auto* rows:{&kBrowserCategoryRows,&kBrowserCategoryCheckedRows})
        for(const int index:*rows)checkBrowserControl(index);
    const int countHost=plugin.hostParameter(kBrowserCountIndex);
    const float presetCount=effect->getParameter(effect,countHost);
    effect->setParameter(effect,countHost,1.f);
    check(effect->getParameter(effect,countHost)==presetCount,
          "the catalogue count rejects host writes before the browser opens");
    for(size_t row=0;row<kBrowserRows.size();++row) {
        if(row<7) {
            checkBrowserControl(kBrowserRows[row]);
            checkBrowserControl(kBrowserLoads[row]);
        } else check(plugin.hostParameter(kBrowserRows[row])<0 && plugin.hostParameter(kBrowserLoads[row])<0,
                     "legacy row pairs beyond the seven visible results remain internal");
    }
    for(const int index:kBrowserRowCategories) {
        checkBrowserControl(index);
        const int physical=plugin.hostParameter(index);
        const float normal=effect->getParameter(effect,physical);
        char before[64]{},after[64]{};
        effect->dispatcher(effect,effGetParamDisplay,physical,0,before,0);
        effect->setParameter(effect,physical,normal<.5f?1.f:0.f);
        effect->dispatcher(effect,effGetParamDisplay,physical,0,after,0);
        check(effect->getParameter(effect,physical)==normal && std::strcmp(before,after)==0,
              "host writes cannot alter a preset row category readback");
    }
    const auto checkCategoryReadback=[&](int index) {
        const int physical=plugin.hostParameter(index);
        const float normal=effect->getParameter(effect,physical);
        effect->setParameter(effect,physical,1.f-normal);
        check(effect->getParameter(effect,physical)==normal,"host writes cannot alter a category list readback");
    };
    checkCategoryReadback(kBrowserCategoryCursorRowIndex);
    for(const auto* rows:{&kBrowserCategoryRows,&kBrowserCategoryCheckedRows})
        for(const int index:*rows)checkCategoryReadback(index);
    for(const int index:{kBrowserCategoryIndex,kBrowserPageIndex,kBrowserCommandIndex})
        check(plugin.hostParameter(index)<0,"legacy category and paging actions remain internal");

    // This is the SDK's old ID-based state format without appended parameters.
    const auto state=parameterPrefixState(plugin,kBrowserCommandIndex);
    const int gainHost=plugin.hostParameter(0);
    const float saved=plugin.getNormalised(0);
    effect->setParameter(effect,gainHost,.37f);
    check(effect->getParameter(effect,gainHost)==.37f,"published automation still reaches an existing sound parameter");
    check(effect->dispatcher(effect,effSetChunk,1,VstIntPtr(state.size()),const_cast<uint8_t*>(state.data()),0)==1 &&
          effect->getParameter(effect,gainHost)==saved,"an old ID-based chunk restores through the compact interface");
    const std::array<float,3> bendEdits{{76,0,1}};
    for(size_t i=0;i<bendEdits.size();++i) {
        const int canonical=kPitchBendParameters[i],physical=plugin.hostParameter(canonical);
        const float normal=plugin.param(canonical).toNormalised(bendEdits[i]);
        check(physical>=0,"each Settings bend control has a compact host slot");
        effect->setParameter(effect,physical,normal);
        check(plugin.get(canonical)==bendEdits[i] && effect->getParameter(effect,physical)==normal,
              "the compact host can edit bend range and scale");
    }
    const int tiEnabled=indexOf(plugin,"tiModulation.enabled");
    const bool wasTIEnabled=plugin.getBool(tiEnabled);
    const std::array<int,2> oscillatorEdits{{indexOf(plugin,"tiModulation.noiseColor"),
                                          indexOf(plugin,"tiModulation.punch")}};
    const std::array<int,2> editedValues{{19,103}};
    for(size_t i=0;i<oscillatorEdits.size();++i) {
        const int canonical=oscillatorEdits[i],physical=plugin.hostParameter(canonical);
        check(physical>=0 && effect->dispatcher(effect,effCanBeAutomated,physical,0,nullptr,0)==1,
              "Noise Color and Punch Intensity have editable compact aliases");
        effect->setParameter(effect,physical,plugin.param(canonical).toNormalised(editedValues[i]));
        check(plugin.getInt(canonical)==editedValues[i],"each OSC 3 alias edits the original patch field");
    }
    check(plugin.getBool(tiEnabled)==wasTIEnabled,"editing Color and Intensity preserves the TI modulation switch");
    void* oscillatorChunk=nullptr;
    const auto oscillatorSize=effect->dispatcher(effect,effGetChunk,0,0,&oscillatorChunk,0);
    check(oscillatorSize>0 && oscillatorChunk,"the OSC 3 compact controls save a project chunk");
    const auto* oscillatorBytes=static_cast<const uint8_t*>(oscillatorChunk);
    std::vector<uint8_t> oscillatorState(oscillatorBytes,oscillatorBytes+oscillatorSize);
    for(int canonical:oscillatorEdits)effect->setParameter(effect,plugin.hostParameter(canonical),1);
    check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(oscillatorState.size()),oscillatorState.data(),0)==1,
          "the OSC 3 controls reload from a project chunk");
    for(size_t i=0;i<oscillatorEdits.size();++i)
        check(plugin.getInt(oscillatorEdits[i])==editedValues[i],"Color and Intensity reload their saved values");

    const int osc3Mode=plugin.hostParameter(kOscillator3ModeIndex);
    check(osc3Mode>=0,"OSC3 mode has a compact touch and Q-Link handle");
    // Start on Classic so setting Off is a gesture, even for an Init patch
    // whose OSC3 already displays Off using the imported legacy routing.
    effect->setParameter(effect,osc3Mode,1);
    for(int selection=0;selection<3;++selection) {
        effect->setParameter(effect,osc3Mode,plugin.param(kOscillator3ModeIndex).toNormalised(float(selection)));
        check(plugin.getInt(kOscillator3ModeIndex)==selection &&
              plugin.getInt(kOscillator3RoutingIndex)==selection+1,
              "the OSC3 selector writes the corresponding native mode");
    }
    const std::array<int,2> oscillatorDepths{{-36,57}};
    for(size_t i=0;i<oscillatorDepths.size();++i) {
        const int canonical=kOscillatorDepthParameters[i],physical=plugin.hostParameter(canonical);
        check(physical>=0,"each new Common knob has a compact host handle");
        effect->setParameter(effect,physical,plugin.param(canonical).toNormalised(float(oscillatorDepths[i])));
        check(plugin.getInt(canonical)==oscillatorDepths[i],"Common knobs write their signed oscillator depths");
    }
    effect->setParameter(effect,osc3Mode,.5f);
    void* osc3Chunk=nullptr;
    const auto osc3Size=effect->dispatcher(effect,effGetChunk,0,0,&osc3Chunk,0);
    check(osc3Size>0 && osc3Chunk,"OSC3 Slave saves to a project chunk");
    const auto* osc3Bytes=static_cast<const uint8_t*>(osc3Chunk);
    std::vector<uint8_t> osc3State(osc3Bytes,osc3Bytes+osc3Size);
    effect->setParameter(effect,osc3Mode,0);
    for(const int index:kOscillatorDepthParameters)effect->setParameter(effect,plugin.hostParameter(index),0.f);
    check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(osc3State.size()),osc3State.data(),0)==1 &&
          plugin.getInt(kOscillator3ModeIndex)==1 && plugin.getInt(kOscillator3RoutingIndex)==2,
          "project restore keeps the OSC3 Slave mode and its selector");
    for(size_t i=0;i<oscillatorDepths.size();++i)
        check(plugin.getInt(kOscillatorDepthParameters[i])==oscillatorDepths[i],
              "Filter Env and PW Vel keep their signed depths through project reload");
    const auto restoreLegacyOscillator3=[&](const virion::Patch& patch,int expected) {
        const auto values=valuesForPatch(patch);
        check(values[kOscillator3ModeIndex]==float(expected),"the native preset uses the same OSC3 menu value");
        loadPatchFixture(plugin,values);
        const auto legacyState=parameterPrefixState(plugin,kOscillatorDepthParameters[0]);
        check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(legacyState.size()),
                                 const_cast<uint8_t*>(legacyState.data()),0)==1 &&
              plugin.getInt(kOscillator3RoutingIndex)==0 && plugin.getInt(kOscillator3ModeIndex)==expected,
              "pre-selector projects show the effective OSC3 mode and keep their legacy routing");
    };
    virion::Patch legacyThird;
    restoreLegacyOscillator3(legacyThird,0);
    effect->setParameter(effect,osc3Mode,1);
    check(plugin.getInt(kOscillator3ModeIndex)==2 && plugin.getInt(kOscillator3RoutingIndex)==3,
          "Classic can be selected at zero level to expose its mixer knob");
    legacyThird.oscillator3Level=.5;
    restoreLegacyOscillator3(legacyThird,2);
    legacyThird.oscillator3Level=0;
    legacyThird.tiModulation.enabled=true;
    legacyThird.tiModulation.slots[0].source=3;
    legacyThird.tiModulation.slots[0].destinations[0]=97;
    restoreLegacyOscillator3(legacyThird,2);
    for(const int index:kOscillatorDepthParameters)
        check(plugin.getInt(index)==0,"projects saved before the Common depths get the neutral values");

    for(uint32_t slot=0;slot<VirionPresetLibrary::edmCount;++slot) {
        const auto preset=factoryPresetReference(slot);
        check(effect->dispatcher(effect,effSetChunk,1,VstIntPtr(preset.size()),const_cast<uint8_t*>(preset.data()),0)==1 &&
              plugin.currentProgram()==int(slot),"each existing portable factory reference reaches its original program");
    }
    testArpVelocityKnobs(*effect,plugin);
    testCompactChoicePicker(*effect,plugin);
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: compact VST bindings, browser automation exclusion, old chunk and all 256 factory references\n";
}

#include "ti2_osc3_width_adapter_checks.hpp"

void testSoftKnobControllerProjectRecall() {
    constexpr int slot=1;
    constexpr float liveValue=79.f/127.f;
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"controller recall uses a compact MPC host profile");
    auto& plugin=*static_cast<Virion*>(effect->object);
    const int assignment=kTISoftDestinationParameters[slot];
    const int assignedHost=plugin.hostParameter(assignment);
    const int knobHost=plugin.hostParameter(virion_ti_soft::knob(slot));
    check(assignedHost>=0 && knobHost>=0,"Soft Knob 2 and its TI destination are available through the host");
    effect->setParameter(effect,plugin.hostParameter(kEngineThreadIndex),0.f);
    effect->dispatcher(effect,effSetSampleRate,0,0,nullptr,48000.f);
    effect->dispatcher(effect,effSetBlockSize,0,32,nullptr,0.f);
    effect->dispatcher(effect,effMainsChanged,0,1,nullptr,0.f);
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{effect->processReplacing(effect,nullptr,outputs,32);};
    const auto settle=[&] {
        const auto tick=plugin.visualWorkerTick();
        for(int attempt=0;attempt<800 && plugin.visualWorkerTick()<tick+2;++attempt)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(plugin.visualWorkerTick()>=tick+2,"Soft Knob readbacks settle before saving project state");
    };
    const auto assign=[&](unsigned code) {
        effect->setParameter(effect,assignedHost,plugin.param(assignment).toNormalised(float(code)));
    };
    const auto save=[&] {
        void* bytes=nullptr;
        const auto size=effect->dispatcher(effect,effGetChunk,0,0,&bytes,0);
        check(size>16 && bytes,"Soft Knob assignment saves in a genuine MPC project chunk");
        const auto* first=static_cast<const uint8_t*>(bytes);
        return std::vector<uint8_t>(first,first+size);
    };
    const auto restore=[&](std::vector<uint8_t>& project) {
        check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(project.size()),project.data(),0)==1,
              "the host can reload the saved CC1 project");
        process();settle();
    };
    assign(1); // The TI Soft Knob destination for MIDI CC1 (Mod Wheel).
    process();settle();
    check(plugin.getInt(assignment)==1 && effect->getParameter(effect,knobHost)==0.f,
          "Soft Knob 2 starts at zero with the CC1 destination");
    // The first project load rebuilds its browser rows. Capture the byte
    // comparison baseline after those unrelated readbacks have settled.
    auto initial=save();
    restore(initial);
    const auto baseline=save();
    effect->setParameter(effect,knobHost,liveValue);
    process();settle();
    check(effect->getParameter(effect,knobHost)==liveValue,"Soft Knob 2 reports the live CC1 value of 79");
    auto project=save();
    restore(project);
    check(plugin.getInt(assignment)==1 && effect->getParameter(effect,knobHost)==0.f,
          "project recall keeps the CC1 route and resets the live gesture");
    check(save()==baseline,"after recall, settled project bytes match the baseline before the live gesture");
    assign(2);
    check(plugin.getInt(assignment)==2,"the current Soft Knob route differs before the second recall");
    restore(project);
    check(plugin.getInt(assignment)==1 && effect->getParameter(effect,knobHost)==0.f,
          "the project stores the original route independently of the live value");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: Soft Knob 2 project recall preserves CC1, clears the live gesture, and retains exact saved bytes\n";
}

void testNativeEQResponse() {
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect,"the native EQ fixture opens");
    auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
    effect->user=&host;plugin.host_=&CachedHost::callback;
    plugin.prepare(48000,32);
    if(std::filesystem::exists(mpc::contentPath("virion-mpc-parameters.profile")))
        check(plugin.publishedParameterCount()>0 && plugin.publishedParameterCount()<=kNativeMpcParameterLimit,
              "a compact profile retains its EQ holes without rejecting the host permutation");
    const auto set=[&](const char* id,float value) {
        const int canonical=indexOf(plugin,id),physical=plugin.hostParameter(canonical);
        check(physical>=0,"each EQ gesture writes a published sound control");
        effect->setParameter(effect,physical,plugin.param(canonical).toNormalised(value));
    };
    using Curve=std::array<float,kEQResponseParameterCount>;
    std::array<int,kEQResponseParameterCount> output{};
    for(size_t point=0;point<output.size();++point) {
        const int physical=plugin.hostParameter(kFirstEQResponseParameter+int(point));
        check(physical>=0 && !effect->dispatcher(effect,effCanBeAutomated,physical,0,nullptr,0),
              "EQ curve points are read-only display bindings");
        output[point]=physical;
        host.values[size_t(kFirstEQResponseParameter)+point].store(effect->getParameter(effect,physical));
    }
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto wait=[&](auto ready) {
        for(int tick=0;tick<1200;++tick) {
            mpc::detail::processReplacing(effect,nullptr,outputs,32);
            if(ready())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto response=[&] {
        Curve values{};
        for(size_t point=0;point<values.size();++point)
            values[point]=effect->getParameter(effect,output[point]);
        return values;
    };
    const auto displayed=[&](const Curve& expected) {
        for(size_t point=0;point<expected.size();++point)
            if(host.values[size_t(kFirstEQResponseParameter)+point].load()!=expected[point])return false;
        return response()==expected;
    };
    const auto displayPaths=[&] {
        std::array<std::string,kEQPathParameterCount> paths{};
        for(size_t segment=0;segment<paths.size();++segment) {
            const auto physical=plugin.hostParameter(kFirstEQPathParameter+int(segment));
            check(physical>=0 && !effect->dispatcher(effect,effCanBeAutomated,physical,0,nullptr,0),
                  "EQ Paths are published display bindings");
            char text[32]{};
            effect->dispatcher(effect,effGetParamDisplay,physical,0,text,0);
            paths[segment]=text;
            check(paths[segment].empty() || paths[segment].back()=='z',"each active EQ Path is closed");
        }
        return paths;
    };
    set("effects.eqLowGainDb",112);
    // The former18dB fixture exceeds the original TI2 gain range. Exercise
    // its actual +16dB endpoint, keeping the positive shelf/bell assertions.
    set("effects.eqMidGainDb",127);
    set("effects.eqMidFrequencyHz",72);
    set("effects.eqMidQ",50);
    set("effects.eqHighGainDb",16);
    constexpr float neutralGain=64.f;
    check(plugin.getBool(kTI2EqualizerRawValidIndex),"the EQ gestures select the recovered native EQ path");
    Curve edited{};
    const bool editedReady=wait([&]{
        edited=response();
        return edited.front()>.6f && edited.back()<.45f &&
               *std::max_element(edited.begin(),edited.end())>.7f && displayed(edited);
    });
    if(!editedReady) {
        std::cerr<<"Native EQ response: ";for(auto value:edited)std::cerr<<value<<' ';
        std::cerr<<" ready="<<plugin.ready()<<'\n';
    }
    check(editedReady,"edited shelves and bell update the complete curve delivered to the host");
    const auto editedPaths=displayPaths();
    const auto segments=std::count_if(editedPaths.begin(),editedPaths.end(),[](const auto& path){return !path.empty();});
    check(size_t(segments)>virion_visual::eqTileCount,"the edited bands refine the response beyond a flat trace");
    set("effects.eqMidFrequencyHz",84);
    set("effects.eqMidQ",90);
    check(wait([&]{const auto moved=response();return moved!=edited && displayed(moved);}),
          "the frequency and Q controls update the displayed response");
    check(displayPaths()!=editedPaths,"the frequency and Q controls invalidate the actual Path display");
    const auto allBands=response();
    constexpr std::array switches{"effects.eqEnabled","effects.eqLowEnabled","effects.eqMidEnabled","effects.eqHighEnabled"};
    constexpr std::array gains{"effects.eqLowGainDb","effects.eqMidGainDb","effects.eqHighGainDb"};
    constexpr std::array frequencies{"effects.eqLowFrequencyHz","effects.eqMidFrequencyHz","effects.eqHighFrequencyHz"};
    for(unsigned mask=0;mask<16;++mask) {
        const auto tick=plugin.visualWorkerTick();
        for(size_t flag=0;flag<switches.size();++flag) {
            const int canonical=indexOf(plugin,switches[flag]);
            check(plugin.hostParameter(canonical)<0 && !plugin.param(canonical).automatable,
                  "retained EQ bypass slots cannot become new automation or live controls");
            plugin.set(canonical,float((mask>>flag)&1u));
        }
        check(wait([&]{return plugin.visualWorkerTick()>tick+2 && displayed(allBands);}),
              "all retained bypass combinations leave the native EQ curve unchanged");
        const size_t band=mask%gains.size();
        const float gain=plugin.get(indexOf(plugin,gains[band]));
        const int frequency=indexOf(plugin,frequencies[band]);
        const float savedFrequency=plugin.get(frequency);
        set(gains[band],neutralGain);
        Curve oneFlat{};
        check(wait([&]{oneFlat=response();return oneFlat!=allBands && displayed(oneFlat);}),
               "native neutral gain isolates the response of the other two bands");
        check(plugin.get(indexOf(plugin,gains[band]))==neutralGain,
              "a retained disabled flag cannot block a native gain gesture");
        const float movedFrequency=savedFrequency==0?127.f:0.f;
        set(frequencies[band],movedFrequency);
        check(plugin.get(frequency)==movedFrequency,"a retained disabled flag cannot block a native frequency gesture");
        set(frequencies[band],savedFrequency);set(gains[band],gain);
        check(wait([&]{return displayed(allBands);}),"restoring native coordinates restores the combined response");
    }
    Curve flat;flat.fill(.5f);
    effect->setParameter(effect,output[0],0);
    check(response().front()>.6f,"host echo cannot overwrite the EQ response");
    const auto saved=plugin.internalSaveState();
    const std::string_view chunk(reinterpret_cast<const char*>(saved.data()),saved.size());
    check(chunk.find("visual.eq.")==std::string_view::npos &&
          chunk.find("visual.eqPath.")==std::string_view::npos,"EQ points and Paths stay out of the project chunk");
    const auto eqValues=[&](const auto& indices) {
        std::array<float,kEqualizerParameters.size()> values{};
        for(size_t axis=0;axis<indices.size();++axis)values[axis]=plugin.get(indices[axis]);
        return values;
    };
    const auto knobValues=eqValues(kEqualizerParameters);
    const auto rawValues=eqValues(kRawEqualizerParameters);
    for(const auto* toggle:switches)plugin.set(indexOf(plugin,toggle),0);
    check(wait([&]{return displayed(allBands);}),"retained zero bypass flags cannot flatten native EQ");
    check(knobValues==eqValues(kEqualizerParameters) && rawValues==eqValues(kRawEqualizerParameters),
          "retained flags leave native controls and their original bytes intact");
    const auto bypassed=plugin.internalSaveState();
    for(const auto* gain:gains)set(gain,neutralGain);
    check(wait([&]{return displayed(flat);}),"native neutral gains flatten the graph");
    check(plugin.internalLoadState(bypassed.data(),bypassed.size()) &&
          knobValues==eqValues(kEqualizerParameters) && rawValues==eqValues(kRawEqualizerParameters) &&
          wait([&]{return displayed(allBands);}),"recall with retained zero bypass flags restores the native curve");
    for(const auto* toggle:switches)check(!plugin.getBool(indexOf(plugin,toggle)),"retired flags remain readable legacy state");
    check(plugin.internalLoadState(saved.data(),saved.size()),"the EQ settings reload");
    check(wait([&]{return displayed(allBands);}),"the graph redraws the exact restored EQ");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: EQ response and native edits ignore all16 retained bypass masks; neutral-gain and chunk restore use native host bindings\n";
}

#include "mpc_native_matrix_state_fixture.hpp"

void testNativeDistortionBypassState() {
    using namespace virion;
    namespace dp=ti2::distortion_parameters;
    for(unsigned selector:{2u,5u,6u,9u,15u,18u,20u}) {
        auto* effect=createVirionEffect(nullptr);auto* referenceEffect=createVirionEffect(nullptr);
        check(effect&&referenceEffect,"native distortion comparison opens both real host projections");
        auto& plugin=*static_cast<Virion*>(effect->object);
        auto& reference=*static_cast<Virion*>(referenceEffect->object);
        for(auto* p:{&plugin,&reference}) {
            p->internalSetSampleRate(48000);p->internalSetBlockSize(32);p->internalResume();
            check(p->hostParameter(kLegacyDistortionEnabledIndex)<0 && !p->param(kLegacyDistortionEnabledIndex).automatable,
                  "the distortion bypass remains hidden nonautomatable state");
        }
        auto patch=presets::make("init");patch.effects.expanded=true;
        patch.effects.distortionType=std::uint8_t(selector);
        check(dp::setParameters(patch.effects,64,64,32,100,64,64),"the native comparison authors original distortion controls");
        auto values=valuesForPatch(patch);values[kEngineThreadIndex]=0;
        for(auto* p:{&plugin,&reference}) {loadPatchFixture(*p,values);p->reset();}
        using Audio=std::array<std::array<float,32>,2>;
        Audio actual{},expected{};double energy=0;
        const auto process=[&](Virion& p,Audio& output,bool note=false) {
            float* channels[]{output[0].data(),output[1].data()};
            const auto event=mpc::MidiEvent::noteOn(0,60,100,0);
            mpc::ProcessContext context;context.outputs=channels;context.numOutputs=2;
            context.numFrames=32;context.sampleRate=48000;
            if(note){context.midi=&event;context.numMidiEvents=1;}
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            p.process(context);allocation_probe::trackAllocations=false;
            check(!allocation_probe::allocations && p.ready(),"native distortion edits render without allocation or missing-resource substitution");
        };
        for(unsigned block=0;block<24;++block) {
            plugin.set(kLegacyDistortionEnabledIndex,float((block/3)&1u));
            process(plugin,actual,block==0);process(reference,expected,block==0);
            check(actual==expected,"the saved bypass bit changes neither native audio nor a running graph");
            for(const auto& channel:actual)for(const float sample:channel)energy+=double(sample)*sample;
        }
        check(energy>0,"the native bypass comparison is audible");
        plugin.set(kLegacyDistortionEnabledIndex,0);process(plugin,actual);
        const auto saved=plugin.internalSaveState();
        const int typeHost=plugin.hostParameter(kDistortionTypeIndex);check(typeHost>=0,"the original selector is editable");
        effect->setParameter(effect,typeHost,0);process(plugin,actual);
        check(plugin.internalLoadState(saved.data(),saved.size()),"native distortion state recalls");process(plugin,actual);
        check(plugin.getInt(kDistortionTypeIndex)==int(selector) && !plugin.getBool(kLegacyDistortionEnabledIndex) &&
              plugin.audiblePatch().effects.ti2DistortionRawValid && plugin.audiblePatch().effects.distortionType==selector,
              "recall keeps native selection with the retained switch false");
        if(selector==2) {
            patch.effects.ti2DistortionRawValid=false;patch.effects.distortionEnabled=false;
            values=valuesForPatch(patch);values[kEngineThreadIndex]=0;loadPatchFixture(plugin,values);plugin.reset();
            const auto old=plugin.internalSaveState();process(plugin,actual);
            check(plugin.getInt(kDistortionTypeIndex)==0 && plugin.getBool(kTI2DistortionRawValidIndex) &&
                  plugin.audiblePatch().effects.distortionType==0,"a legacy bypass migrates once into original selector Off");
            check(plugin.internalLoadState(old.data(),old.size()),"an old bypassed chunk reloads");process(plugin,actual);
            check(plugin.getInt(kDistortionTypeIndex)==0,"saving before audio preserves legacy bypass migration");
            effect->setParameter(effect,typeHost,plugin.param(kDistortionTypeIndex).toNormalised(2));process(plugin,actual);
            check(plugin.getInt(kDistortionTypeIndex)==2 && !plugin.getBool(kLegacyDistortionEnabledIndex) &&
                  plugin.audiblePatch().effects.distortionType==2,"a selector gesture enables the original processor without a Virion switch");
        }
        effect->dispatcher(effect,effClose,0,0,nullptr,0);
        referenceEffect->dispatcher(referenceEffect,effClose,0,0,nullptr,0);
    }
    std::cout<<"PASS: seven native distortion families ignore the saved switch during audio and recall; old bypassed state migrates to selector Off\n";
}

void testLegacyOscillator3StateRecall() {
    auto* effect=createVirionEffect(nullptr);
    check(effect,"legacy OSC3 recall uses the real host projection");
    auto& plugin=*static_cast<Virion*>(effect->object);
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    std::array<float,32> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto process=[&]{effect->processReplacing(effect,nullptr,outputs,32);};
    const int level=indexOf(plugin,"oscillator3Level");
    const auto set=[&](int index,float value) {
        const int host=plugin.hostParameter(index);check(host>=0,"OSC3 edits use published host controls");
        effect->setParameter(effect,host,plugin.param(index).toNormalised(value));
    };
    const auto fixture=[&] {
        auto patch=virion::presets::make("init");patch.effects.expanded=true;
        loadPatchFixture(plugin,valuesForPatch(patch));plugin.reset();process();
        check(plugin.getInt(kOscillator3RoutingIndex)==0 && plugin.getInt(kOscillator3ModeIndex)==0,
              "legacy Init starts with zero OSC3 level and an Off editor");
    };
    const auto coherent=[&](int mode) {
        check(plugin.getInt(kOscillator3ModeIndex)==mode && plugin.getInt(kOscillator3RoutingIndex)==0,
              "derived OSC3 mode follows its live receivers without replacing legacy routing");
    };
    const auto roundtrip=[&](int mode) {
        coherent(mode);
        std::array<float,kSharedKnobs.size()> mirrors{};
        for(size_t i=0;i<kSharedKnobs.size();++i)mirrors[i]=plugin.getNormalised(kSharedKnobs[i].knob);
        const auto saved=plugin.internalSaveState();
        set(kOscillator3ModeIndex,1);process();
        check(plugin.internalLoadState(saved.data(),saved.size()),"the legacy OSC3 project reloads");process();
        coherent(mode);
        for(size_t i=0;i<kSharedKnobs.size();++i) {
            const auto& binding=kSharedKnobs[i];
            if(binding.selector==kOscillator3ModeIndex || binding.requireZero==kOscillator3ModeIndex)
                check(plugin.getNormalised(binding.knob)==mirrors[i],"OSC3 Q-Link values survive project recall");
        }
    };
    for(const bool audioBeforeSave:{false,true}) {
        fixture();set(level,37);coherent(2);
        if(audioBeforeSave)process();
        roundtrip(2);
        set(level,0);coherent(0);roundtrip(0);
    }
    for(const int destination:kTISoftDestinationParameters) {
        fixture();plugin.set(destination,89);coherent(2);roundtrip(2);
        plugin.set(destination,0);coherent(0);
    }
    for(const auto& slot:kTIRawMatrixSlots)for(const int destination:slot.destinations) {
        fixture();plugin.set(slot.source,3);plugin.set(destination,97);coherent(2);roundtrip(2);
        plugin.set(destination,0);coherent(0);
    }
    for(const auto* id:{"tiModulation.lfo0.destination","tiModulation.lfo1.destination"}) {
        fixture();plugin.set(kTIRawMatrixEnabledIndex,1);plugin.set(indexOf(plugin,id),97);coherent(2);roundtrip(2);
        plugin.set(indexOf(plugin,id),0);coherent(0);
    }
    fixture();set(kOscillator3ModeIndex,2);set(kOscillator3ModeIndex,0);set(level,81);process();
    check(plugin.getInt(kOscillator3RoutingIndex)==int(virion::Oscillator3Routing::off) &&
          plugin.getInt(kOscillator3ModeIndex)==0 &&
          plugin.audiblePatch().oscillator3Routing==virion::Oscillator3Routing::off,
          "an explicit OSC3 Off selection remains Off when its level is raised");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS legacy OSC3 live level/Soft Knob/LFO/matrix activity, idle/running recall, Q-Link state and explicit Off ownership\n";
}

void testPresetMenuOrder() {
    auto* effect=createVirionEffect(nullptr);
    check(effect,"the host opens the built-in preset catalogue");
    auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
    constexpr int count=int(VirionPresetLibrary::factoryCount);
    check(!plugin.usesFactoryPresetFiles() && effect->numPrograms==count,"the host exposes Init and all 256 EDM presets");
    const int init=plugin.currentProgram();
    check(plugin.presetName(init)=="Init" && plugin.presetProgramAtHostSlot(0)==init &&
          effect->dispatcher(effect,effGetProgram,0,0,nullptr,0)==0,
          "cold startup and host slot zero identify the same Init patch");
    std::string previous;
    std::array<bool,count> seen{};
    for(int slot=0;slot<effect->numPrograms;++slot) {
        const int canonical=plugin.presetProgramAtHostSlot(slot);
        check(canonical>=0 && canonical<count && !seen[size_t(canonical)],"sorted host slots form a complete bank permutation");
        seen[size_t(canonical)]=true;
        auto title=plugin.presetName(canonical);
        for(auto& ch:title)if(ch>='A' && ch<='Z')ch=char(ch-'A'+'a');
        if(slot>0) {
            check(previous<=title,"Category / Name titles following Init are alphabetical");
            previous=title;
        }
        char indexed[64]{},current[64]{};
        check(effect->dispatcher(effect,effGetProgramNameIndexed,slot,0,indexed,0)==1 &&
              std::string(indexed)==plugin.presetName(canonical).substr(0,kVstMaxProgNameLen),
              "host indexed name uses its sorted slot");
        plugin.setProgram(canonical);
        std::array<float,kParamCount> expected{};
        for(const int parameter:kPatchParameters)expected[size_t(parameter)]=plugin.get(parameter);
        plugin.setProgram((canonical+1)%count);
        effect->dispatcher(effect,effSetProgram,0,slot,nullptr,0);
        check(plugin.currentProgram()==canonical && plugin.getInt(kBrowserCurrentIndex)==canonical &&
              effect->dispatcher(effect,effGetProgram,0,0,nullptr,0)==slot,
              "host selection loads the canonical patch and reports the sorted position");
        for(const int parameter:kPatchParameters)
            check(plugin.get(parameter)==expected[size_t(parameter)],"sorting preserves every loaded patch field");
        effect->dispatcher(effect,effGetProgramName,0,0,current,0);
        check(std::string(current)==indexed,"active and indexed host names agree");
    }
    effect->dispatcher(effect,effSetProgram,0,0,nullptr,0);
    const int canonical=plugin.currentProgram(),slot=plugin.presetHostSlot(canonical);
    const auto saved=plugin.internalSaveState();
    effect->dispatcher(effect,effSetProgram,0,(slot+1)%count,nullptr,0);
    check(plugin.internalLoadState(saved.data(),saved.size()),"canonical project chunk restores after sorted selection");
    // The SDK applies a loaded chunk's pending reset at the next process boundary.
    plugin.reset();
    check(plugin.currentProgram()==canonical && effect->dispatcher(effect,effGetProgram,0,0,nullptr,0)==slot,
          "restored canonical bank ID maps back to the correct host menu slot");
    char ignored[64]{};
    check(!effect->dispatcher(effect,effGetProgramNameIndexed,-1,0,ignored,0) &&
          !effect->dispatcher(effect,effGetProgramNameIndexed,count,0,ignored,0),"out-of-range host names are rejected");
    effect->dispatcher(effect,effSetProgram,0,-1,nullptr,0);
    effect->dispatcher(effect,effSetProgram,0,count,nullptr,0);
    check(plugin.currentProgram()==canonical,"invalid menu selections leave the current patch intact");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: native slot zero loads Init; all 256 EDM presets sort and load, and Init saves and recalls\n";
}

void testSettingsView() {
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect,"Settings uses a valid published MPC parameter map");
    auto& plugin=*static_cast<Virion*>(effect->object);
    effect->user=&host;plugin.host_=&CachedHost::callback;
    const auto physical=[&](int canonical) {
        const int index=plugin.hostParameter(canonical);
        check(index>=0 && plugin.canonicalHostParameter(index)==canonical,"Settings control resolves through the MPC map");
        return index;
    };
    const auto write=[&](int canonical,int value) {
        effect->setParameter(effect,physical(canonical),plugin.param(canonical).toNormalised(float(value)));
    };
    const int view=physical(kSettingsViewIndex);
    check(!effect->dispatcher(effect,effCanBeAutomated,view,0,nullptr,0),
          "the Settings page view is an output, excluded from automation");
    const auto wait=[](auto condition) {
        for(int tick=0;tick<1500;++tick) {
            if(condition())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto expectView=[&](int state,const char* message) {
        const float normal=plugin.param(kSettingsViewIndex).toNormalised(float(state));
        check(wait([&]{return effect->getParameter(effect,view)==normal &&
                             host.values[kSettingsViewIndex].load()==normal;}),message);
    };
    const auto staleReadouts=[&] {
        write(kSettingsViewIndex,7);
        write(kSoftKnobNameDraftIndex,1048575);
        // Some compact maps omit the old modal readouts once no skin uses them.
        for(const auto index:{kSoftDestinationPickerMode,kPresetCategoryEditorMode})
            if(plugin.hostParameter(index)>=0)write(index,index==kSoftDestinationPickerMode?2:4);
    };
    const auto rename=[&](int key){write(kSoftKnobNameCommandIndex,key);};
    const auto destinations=[&](int key){write(kSoftDestinationPickerCommand,key);};

    staleReadouts();
    rename(1);destinations(2);destinations(4);
    write(kPresetCategoryEditorCommand,3);
    const auto coldTick=plugin.visualWorkerTick();
    check(wait([&]{return plugin.visualWorkerTick()>=coldTick+3;}) &&
          effect->getParameter(effect,view)==0.f,
          "cold host setter traffic cannot open a Settings editor before prepare");
    plugin.internalSetSampleRate(48000);plugin.internalSetBlockSize(32);plugin.internalResume();
    expectView(0,"first Settings starts with its control surface visible");
    staleReadouts();
    expectView(0,"stale readout writes cannot open a Settings editor");

    host.checkRenameDraftOnShow.store(true);
    plugin.deferHostUpdatesForTest(true);
    rename(1);
    const auto open=plugin.visualWorkerTick();
    check(wait([&]{return plugin.visualWorkerTick()>=open+2 && effect->getParameter(effect,view)>0.f;}),
          "the rename draft and view are queued together");
    plugin.deferHostUpdatesForTest(false,kSettingsViewIndex);
    expectView(1,"tapping a Soft Knob name opens just the rename keyboard");
    host.checkRenameDraftOnShow.store(false);
    const int draft=physical(kSoftKnobNameDraftIndex);
    char shownName[32]{},draftName[32]{};
    effect->dispatcher(effect,effGetParamDisplay,physical(kSoftKnobNameEditors[0]),0,shownName,0);
    effect->dispatcher(effect,effGetParamDisplay,draft,0,draftName,0);
    check(*shownName && std::strcmp(draftName,shownName)==0,
          "the compact Settings rename textbox starts with the visible Soft Knob caption");
    const float before=effect->getParameter(effect,draft);
    check(before>0,"the rename keyboard owns a live draft");
    write(kSoftKnobNameDraftIndex,0);
    check(effect->getParameter(effect,draft)==before,"host writes cannot change the active rename draft");
    rename(27);expectView(0,"Cancel restores the Settings controls");
    rename(2);expectView(1,"the rename keyboard can open again");
    rename(127);rename('Q');rename(13);expectView(0,"Save closes the rename keyboard");

    destinations(1);expectView(2,"destination search opens on the results list");
    destinations(4);expectView(3,"tapping search opens only the destination keyboard");
    destinations(13);expectView(2,"Done returns to the destination results");
    destinations(5);expectView(0,"closing the destination list restores the Settings controls");
    write(kPresetCategoryEditorCommand,3);
    expectView(0,"the retired category manager command leaves Settings visible");

    destinations(3);expectView(2,"prepare the open-list reset case");
    plugin.reset();expectView(0,"reset closes the Settings editor");
    // An old ID-keyed chunk can contain command presses and renderer readouts.
    auto saved=parameterPrefixState(plugin,kParamCount);
    const auto staleRecord=[&](int canonical,int value) {
        const auto& id=plugin.param(canonical).id;
        const auto field=std::search(saved.begin(),saved.end(),id.begin(),id.end());
        const std::array<float,2> values{{float(value),plugin.param(canonical).toNormalised(float(value))}};
        check(field!=saved.end() && saved.end()-field>=std::ptrdiff_t(id.size()+sizeof(values)),
              "the legacy project fixture contains each stale Settings field");
        const auto offset=field+std::ptrdiff_t(id.size());
        std::memcpy(&*offset,values.data(),sizeof(values));
    };
    staleRecord(kSoftKnobNameCommandIndex,3);staleRecord(kSoftKnobNameDraftIndex,1048575);
    staleRecord(kSoftDestinationPickerCommand,2);staleRecord(kSoftDestinationPickerMode,2);
    staleRecord(kPresetCategoryEditorCommand,3);
    staleRecord(kPresetCategoryEditorMode,4);staleRecord(kSettingsViewIndex,7);
    rename(3);expectView(1,"prepare the open-keyboard project recall case");
    check(effect->dispatcher(effect,effSetChunk,0,VstIntPtr(saved.size()),saved.data(),0)==1,
          "the MPC restores a legacy project with stale Settings fields");
    expectView(0,"project recall closes the current keyboard and ignores saved editor state");
    const auto restoredTick=plugin.visualWorkerTick();
    check(wait([&]{return plugin.visualWorkerTick()>=restoredTick+3;}) &&
          effect->getParameter(effect,view)==0.f && host.values[kSettingsViewIndex].load()==0.f,
          "restored command fields cannot reopen a Settings editor on later worker ticks");
    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: MPC Settings body, editor views, cold setters, reset and project recall\n";
}

void testFilterResponseSlope() {
    using namespace virion;
    CachedHost host;
    auto* effect=createVirionEffect(nullptr);
    check(effect && effect->numParams<kParamCount,"filter slopes use the compact MPC host profile");
    auto& plugin=*static_cast<Virion*>(effect->object);
    effect->user=&host;plugin.host_=&CachedHost::callback;

    constexpr double cutoff=750,rate=48000;
    Patch patch;
    patch.ti2ClassicFilters=false;
    patch.filter1Mode=patch.filter2Mode=FilterMode::lowpass12;
    patch.cutoffHz=patch.cutoff2Hz=cutoff;
    patch.resonanceQ=patch.resonance2Q=std::sqrt(.5);
    loadPatchFixture(plugin,valuesForPatch(patch));
    const auto physical=[&](int canonical) {
        const int slot=plugin.hostParameter(canonical);
        check(slot>=0 && plugin.canonicalHostParameter(slot)==canonical,
              "filter response controls resolve through their advertised host indices");
        return slot;
    };
    const auto write=[&](int canonical,float value) {
        effect->setParameter(effect,physical(canonical),plugin.param(canonical).toNormalised(value));
    };
    write(kEngineThreadIndex,0);
    const int slope=kFilterResponseParameters[0];
    const int slopeHost=physical(slope);
    check(!effect->dispatcher(effect,effCanBeAutomated,slopeHost,0,nullptr,0),
          "the filter slope is a readout rather than an automation target");
    plugin.internalSetSampleRate(rate);plugin.internalSetBlockSize(32);plugin.internalResume();

    constexpr std::array points{0,48,144,192,216,240,276,288};
    const auto sample=[&](unsigned filter,int point) {
        const int index=virion_native_graph::parameter(3+int(filter),point);
        physical(index);
        return host.values[size_t(index)].load();
    };
    const auto cachedSlope=[&](int index) {
        return int(plugin.param(index).toPlain(host.values[size_t(index)].load()));
    };
    const auto expect=[&](FilterMode shape,unsigned sections,const char* label) {
        bool ready=false;
        for(unsigned tick=0;tick<3000;++tick) {
            if(plugin.visualsReady() && host.values[kNativeFilterFrameIndex].load()==0.f &&
               cachedSlope(slope)==int(shape) &&
               host.parameterCallbacks[virion_native_graph::parameter(3,points.front())].load()) {
                ready=true;break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        check(ready,"the native host receives the slope and a settled detail frame");
        char name[32]{};
        effect->dispatcher(effect,effGetParamDisplay,slopeHost,0,name,0);
        check(std::string_view(name)==label && cachedSlope(kFilterResponseParameters[1])==int(FilterMode::lowpass12),
              "the MPC label follows Filter 1's active slope while Filter 2 stays at 12 dB/oct");
        const bool highpass=shape==FilterMode::highpass12 || shape==FilterMode::highpass24;
        const double currentCutoff=plugin.get(kFilterBaseCutoffParameters[0]);
        for(const int point:points) {
            const double hz=virion_visual::filterResponseFrequency(point,virion_visual::filterPoints,rate);
            const double warpedRatio=std::tan(pi*hz/rate)/std::tan(pi*currentCutoff/rate);
            const double ratio=highpass?1./warpedRatio:warpedRatio;
            // A Butterworth section has power gain 1/(1+r^4). Serial 6
            // doubles its dB attenuation without changing the graph scale.
            const double db=-10.*sections*std::log10(1.+std::pow(ratio,4.));
            const double expected=std::clamp((db-virion_visual::filterDbMin)/
                (virion_visual::filterDbMax-virion_visual::filterDbMin),0.,1.);
            const float published=sample(0,point);
            if(std::abs(published-expected)>=1./(virion_native_graph::levels-1)) {
                std::cerr<<"Filter mode "<<int(shape)<<" at "<<hz<<" Hz: plotted "<<published
                         <<", expected "<<expected<<'\n';
                check(false,"the compact host's plotted points match the active filter shape and section count");
            }
        }
    };

    expect(FilterMode::lowpass12,1,"12 dB/oct");
    const float lowpass12=sample(0,192);
    const float second=sample(1,192);
    write(kFilterRoutingIndex,float(FilterRouting::serial6));
    expect(FilterMode::lowpass24,2,"24 dB/oct");
    check(lowpass12-sample(0,192)>.1f && sample(1,192)==second,
          "Serial 6 steepens Filter 1's stopband while the portable Filter 2 response stays fixed");

    write(kFilterModeParameters[0],float(FilterMode::highpass12));
    expect(FilterMode::highpass12,1,"12 dB/oct");
    write(kFilterRoutingIndex,float(FilterRouting::serial));
    expect(FilterMode::highpass12,1,"12 dB/oct");
    write(slope,float(FilterMode::lowpass24));
    expect(FilterMode::highpass12,1,"12 dB/oct");

    write(kFilterModeParameters[0],float(FilterMode::lowpass24));
    expect(FilterMode::lowpass24,2,"24 dB/oct");
    check(lowpass12-sample(0,192)>.1f && sample(1,192)==second,
          "selecting LP24 changes only Filter 1's curve in Serial 4");

    write(kFilterModeParameters[0],float(FilterMode::lowpass12));
    write(kFilterBaseCutoffParameters[0],20);
    expect(FilterMode::lowpass12,1,"12 dB/oct");
    check(sample(0,0)-sample(0,48)>.04f,"minimum cutoff retains its passband and roll-off on the compact plot");
    write(kFilterBaseCutoffParameters[0],18000);
    expect(FilterMode::lowpass12,1,"12 dB/oct");
    check(sample(0,240)-sample(0,276)>.1f && sample(0,276)>0.f,
          "maximum cutoff has a visible roll-off inside the compact plot's high end");

    const auto priorSecond=sample(1,192);
    const int cutoff2=physical(kTIMainFilter2QLinkIndex);
    const float farCutoff=plugin.param(kFilterBaseCutoffParameters[1]).toNormalised(4200);
    effect->setParameter(effect,cutoff2,farCutoff);
    expect(FilterMode::lowpass12,1,"12 dB/oct");
    check(sample(1,192)-priorSecond>.1f,"the Filter 2 cutoff Q-Link moves its visible response");
    const auto priorPeak=sample(1,192);
    write(kFilterBaseQParameters[1],8.5f);
    expect(FilterMode::lowpass12,1,"12 dB/oct");
    check(sample(1,192)-priorPeak>.05f,"Filter 2 resonance moves the peak on the published curve");

    effect->dispatcher(effect,effClose,0,0,nullptr,0);
    std::cout<<"PASS: compact MPC plots follow explicit LP/HP slopes, imported routing, and both cutoff extremes\n";
}

void testNativeDistortionCoordinates() {
    namespace dp=virion::ti2::distortion_parameters;
    auto plugin=std::make_unique<Virion>(true,false);
    resetEditableParameterFixture(*plugin);plugin->prepare(48000,64);
    std::array<float,64> left{},right{};float* outputs[]{left.data(),right.data()};
    mpc::ProcessContext context;context.outputs=outputs;context.numOutputs=2;
    context.numFrames=64;context.sampleRate=48000;
    plugin->set(kTIOriginalCharacterPresentIndex,1);
    plugin->set(indexOf(*plugin,"ti2OriginalRaw0"),12);
    plugin->set(kDistortionTypeIndex,0);
    unsigned processCalls=0;
    const auto process=[&]{
        plugin->process(context);
        check(plugin->ready(),"native distortion Off fixture admitted");
        if(plugin->getInt(kDistortionTypeIndex)!=0 || plugin->getInt(kTIOriginalDistortionTypeIndex)!=0)
            std::cerr<<"Off mismatch call="<<processCalls<<" selector="<<plugin->get(kDistortionTypeIndex)
                     <<" original="<<plugin->get(kTIOriginalDistortionTypeIndex)<<'\n';
        check(plugin->getInt(kDistortionTypeIndex)==0 && plugin->getInt(kTIOriginalDistortionTypeIndex)==0,
              "native Distortion Off remains the original selector through edits and recall");
        ++processCalls;
    };
    process();
    unsigned checks=0;
    for(unsigned axis=0;axis<6;++axis)for(unsigned raw=0;raw<128;++raw) {
        const int editor=kDistortionParameters[axis],alias=kRawDistortionParameters[axis];
        check(plugin->param(editor).min==0 && plugin->param(editor).max==127,"distortion native seven-bit editor range");
        plugin->setNormalised(editor,float(raw)/127.f);
        check(plugin->getInt(editor)==int(raw) && plugin->getInt(alias)==int(raw) &&
              plugin->getInt(kTIOriginalDistortionParameters[axis])==int(raw),"distortion aliases/original byte update before audio");
        process();
        check(dp::parameter(plugin->audiblePatch(),dp::Axis(axis))==raw,"each distortion byte reaches the admitted Patch");
        if(raw==0 || raw==127) {
            const auto state=plugin->internalSaveState();
            plugin->set(editor,float(127-raw));
            check(plugin->internalLoadState(state.data(),state.size()),"distortion endpoint state restores");
            process();
            check(plugin->getInt(editor)==int(raw) && plugin->getInt(alias)==int(raw) &&
                  dp::parameter(plugin->audiblePatch(),dp::Axis(axis))==raw,"distortion endpoint recall cannot snap back");
        }
        ++checks;
    }
    const auto active=plugin->audiblePatch();
    plugin->set(kTIOriginalDistortionTypeIndex,127);plugin->process(context);
    check(!plugin->ready() && plugin->getInt(kTIOriginalDistortionTypeIndex)==127 &&
          virion::samePatch(plugin->audiblePatch(),active),"unsupported original Distortion selector rejects without replacing the active Patch");
    const auto unsupported=plugin->internalSaveState();
    check(plugin->internalLoadState(unsupported.data(),unsupported.size()),"unsupported Distortion byte survives decoding");
    plugin->process(context);
    check(plugin->getInt(kTIOriginalDistortionTypeIndex)==127,"bulk replay cannot normalize an unsupported original selector");
    plugin->set(kDistortionTypeIndex,0);process();
    check(plugin->getInt(kTIOriginalDistortionTypeIndex)==0,"actual supported selector gesture replaces the unsupported original byte");
    plugin->set(kDistortionTypeIndex,2);
    const auto& selector=kChoicePanelBindings[size_t(kChoicePanelForControl[size_t(kChoiceOpenForParameter[kDistortionTypeIndex])])];
    check(selector.count==26 && selector.menuValues && selector.menuValues[0]==0,
          "the native Distortion menu exposes the original Off coordinate");
    plugin->set(selector.open,1);plugin->set(selector.cursor,0);plugin->set(selector.confirm,1);
    const auto queuedOff=plugin->internalSaveState();
    check(plugin->internalLoadState(queuedOff.data(),queuedOff.size()),"queued native Off selection saves before audio");
    process();
    AEffect effect{};effect.object=plugin.get();effect.setParameter=&virionSetParameter;
    plugin->set(kTISoftDestinationParameters[0],87);
    for(unsigned raw=0;raw<128;++raw) {
        effect.setParameter(&effect,plugin->hostParameter(virion_ti_soft::knob(0)),float(raw)/127.f);process();
        check(plugin->getInt(kDistortionParameters[0])==int(raw) &&
              plugin->getInt(kTIOriginalDistortionParameters[0])==int(raw),"assigned Distortion Drive preserves all native bytes");
    }
    const std::array<unsigned,6> authored{{17,29,43,61,79,101}};
    for(int edited=-2;edited<6;++edited) {
        {
            Virion::ChoiceRestoreScope restore(*plugin);
            for(size_t axis=0;axis<authored.size();++axis) {
                plugin->set(kTIOriginalDistortionParameters[axis],float(authored[axis]));
                plugin->set(kDistortionParameters[axis],0);
            }
            plugin->set(kRawDistortionParameters[5],float(authored[5]));
            plugin->set(kDistortionTypeIndex,edited==-2?2.f:0.f);
            plugin->set(kTIOriginalDistortionTypeIndex,edited==-2?2.f:0.f);
            plugin->set(kTI2DistortionQualityValidIndex,1);plugin->set(kTI2DistortionRawValidIndex,0);
        }
        if(edited==-2) {
            plugin->set(selector.open,1);plugin->set(selector.cursor,0);plugin->set(selector.confirm,1);
            const auto pending=plugin->internalSaveState();
            check(plugin->internalLoadState(pending.data(),pending.size()),"a first queued selector gesture migrates old coordinates before audio");
        } else plugin->set(edited<0?kDistortionTypeIndex:kDistortionParameters[size_t(edited)],edited<0?0.f:93.f);
        for(size_t axis=0;axis<authored.size();++axis) {
            const auto expected=edited==int(axis)?93u:authored[axis];
            check(plugin->getInt(kDistortionParameters[axis])==int(expected) &&
                  plugin->getInt(kRawDistortionParameters[axis])==int(expected),
                  "a first native gesture preserves all other authored distortion coordinates before audio");
        }
        process();
    }
    {
        Virion::ChoiceRestoreScope restore(*plugin);
        plugin->set(kTI2DistortionRawValidIndex,0);plugin->set(kTI2DistortionQualityValidIndex,1);
        plugin->set(kRawDistortionParameters[5],87);plugin->set(kTIOriginalDistortionParameters[5],101);
    }
    plugin->reset();process();
    check(plugin->getInt(kDistortionParameters[5])==87 &&
          dp::parameter(plugin->audiblePatch(),dp::Axis::quality)==87,
          "historical lossless Quality metadata wins over its stale original/display mirrors on first callback");
    std::cout<<"PASS: "<<checks<<" MPC native distortion coordinates, immediate original/alias state, endpoint recall, unsupported selector preservation and128 assigned Drive positions\n";
}

void testNativePitchCoordinates() {
    namespace pp=virion::ti2::pitch_parameters;
    auto plugin=std::make_unique<Virion>(true,false);
    resetEditableParameterFixture(*plugin);
    plugin->prepare(48000,64);
    std::array<float,64> left{},right{};float* outputs[]{left.data(),right.data()};
    mpc::ProcessContext context;context.outputs=outputs;context.numOutputs=2;
    context.numFrames=64;context.sampleRate=48000;
    plugin->set(kTIOriginalCharacterPresentIndex,1);
    plugin->set(indexOf(*plugin,"ti2OriginalRaw0"),12);
    const auto process=[&]{plugin->process(context);check(plugin->ready(),"native pitch fixture admitted");};
    process();
    unsigned checks=0;
    for(unsigned transpose:{0u,64u,127u}) {
        plugin->set(kTISoftTransposeIndex,float(transpose));process();
        for(const auto& binding:kTIPitchBindings)for(unsigned raw=0;raw<128;++raw) {
            const auto axis=pp::Axis(binding.axis);
            check(plugin->param(binding.editor).min==0 && plugin->param(binding.editor).max==127,
                  "native pitch editors declare the full seven-bit domain");
            plugin->setNormalised(binding.editor,float(raw)/127.f);
            check(plugin->getInt(binding.editor)==int(raw) && plugin->getInt(binding.raw)==int(raw) &&
                  plugin->getInt(binding.original)==int(raw),"live pitch gesture synchronizes editor, alias and original before audio");
            process();
            check(pp::parameter(plugin->audiblePatch(),axis)==raw,"every pitch coordinate reaches the admitted renderer input");
            if(raw==0 || raw==127) {
                const auto state=plugin->internalSaveState();
                plugin->set(binding.editor,float(127-raw));
                check(plugin->internalLoadState(state.data(),state.size()),"native pitch endpoint state restores");
                process();
                check(plugin->getInt(binding.editor)==int(raw) && plugin->getInt(binding.raw)==int(raw) &&
                      plugin->getInt(binding.original)==int(raw) && pp::parameter(plugin->audiblePatch(),axis)==raw,
                      "endpoint recall retains the exact native byte without snapping back");
            }
            ++checks;
        }
    }
    // Actual MPC/VST Soft Knob ingress, at former limiting coarse endpoints.
    AEffect effect{};effect.object=plugin.get();effect.setParameter=&virionSetParameter;
    plugin->set(kTISoftDestinationParameters[0],17);
    for(unsigned coarse:{0u,127u}) {
        for(const auto& binding:kTIPitchBindings)if(binding.axis==0 || binding.axis==1 || binding.axis==7)
            plugin->set(binding.editor,float(coarse));
        for(unsigned raw=0;raw<128;++raw) {
            effect.setParameter(&effect,plugin->hostParameter(virion_ti_soft::knob(0)),float(raw)/127.f);
            process();
            check(plugin->getInt(kTISoftTransposeIndex)==int(raw),"assigned Transpose reaches all128 positions at coarse extremes");
            for(const auto& binding:kTIPitchBindings)if(binding.axis==0 || binding.axis==1 || binding.axis==7)
                check(plugin->getInt(binding.editor)==int(coarse),"Transpose never rewrites an oscillator's coarse coordinate");
        }
    }
    std::cout<<"PASS: "<<checks<<" MPC pitch edits, immediate aliases/original bytes, endpoint recall and all128 assigned Transpose positions at both coarse extremes\n";
}

int main(int argc,char** argv) {
    if(argc==2 && std::string(argv[1])=="--oscillator-output-admission-ready"){testOscillatorOutputAdmission(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--oscillator-output-admission-unready"){testOscillatorOutputAdmission(false);return 0;}
    if(argc==2 && std::string(argv[1])=="--native-matrix-state-test"){testNativeMatrixOriginalState();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-distortion-coordinate-test"){testNativeDistortionCoordinates();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-pitch-coordinate-test"){testNativePitchCoordinates();return 0;}
    if(argc==2 && std::string(argv[1])=="--wavetable-control-state-test"){testWavetableControls();return 0;}
    if(argc==2 && std::string(argv[1])=="--patch-volume-state-test"){testPatchVolumeProvenance();return 0;}
    if(argc==2 && std::string(argv[1])=="--oscillator-type-state-test"){testOscillatorTypes();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-eq-response-test"){testNativeEQResponse();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-distortion-bypass-test"){testNativeDistortionBypassState();return 0;}
    if(argc==2 && std::string(argv[1])=="--preset-menu-order-test"){testPresetMenuOrder();return 0;}
    if(argc==2 && std::string(argv[1])=="--legacy-osc3-state-test"){testLegacyOscillator3StateRecall();return 0;}
    if(argc==2 && std::string(argv[1])=="--matrix-destination-search-test"){testMatrixDestinationSearchDelivery();return 0;}
    if(argc==2 && std::string(argv[1])=="--picker-undo-test"){testHostedPickerUndo();return 0;}
    if(argc==2 && std::string(argv[1])=="--matrix-row-clear-test"){testMatrixRowClear();return 0;}
    if(argc==2 && std::string(argv[1])=="--cold-oscillator-plots-test"){testColdOscillatorPlotEdits();return 0;}
    if(argc==2 && std::string(argv[1])=="--compact-host-surface-test"){testCompactHostParameters();return 0;}
    if(argc==2 && std::string(argv[1])=="--compact-host-parameter-test"){testLegacyOscillator3StateRecall();testColdSoftKnobPresetSteppers();testCompactHostParameters();testCompactPresetCategories();testSoftKnobBrowserRecall();testArpVelocityKnobEcho();testFilterEnvelopeAmountKnobs();testModEnvelopeSlopeState();testMatrixMenuRestore();testEngineProjectSettings();testMatrixDestinationSearchDelivery();testSoftKnobControllerProjectRecall();testSettingsView();testFilterResponseSlope();return 0;}
    if(argc==2 && std::string(argv[1])=="--filter-envelope-amount-test"){testFilterEnvelopeAmountKnobs();return 0;}
    if(argc==2 && std::string(argv[1])=="--mod-envelope-slope-test"){testModEnvelopeSlopeState();return 0;}
    if(argc==2 && std::string(argv[1])=="--filter-response-slope-test"){testFilterResponseSlope();return 0;}
    if(argc==2 && std::string(argv[1])=="--settings-view-test"){testSettingsView();return 0;}
    if(argc==2 && std::string(argv[1])=="--cold-soft-knob-preset-stepper-test"){testColdSoftKnobPresetSteppers();return 0;}
    if(argc==2 && std::string(argv[1])=="--compact-soft-knob-controller-project-test"){testSoftKnobControllerProjectRecall();return 0;}
    if(argc==2 && std::string(argv[1])=="--compact-preset-category-test"){testCompactPresetCategories();return 0;}
    if(argc==2 && std::string(argv[1])=="--compact-user-preset-badge-test"){testCompactPresetCategories(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--soft-knob-browser-recall-test"){testSoftKnobBrowserRecall();return 0;}
    if(argc==2 && std::string(argv[1])=="--mixed-preset-bank-test") {
        auto plugin=std::make_unique<Virion>();
        constexpr int firstUser=int(VirionPresetLibrary::factoryCount);
        constexpr int firstNative=firstUser+128;
        check(plugin->numPrograms()==firstNative+2,"factory, user MIDI, sparse native and legacy native programs coexist");
        check(std::string(plugin->programName(firstNative))=="Other / Compact" && std::string(plugin->programName(firstNative+1))=="Other / Legacy",
              "native presets use the file names in the browser");
        plugin->setProgram(firstNative);
        check(std::abs(plugin->get(0)-31)<1e-4,
              "sparse native program applies its saved gain");
        plugin->setProgram(firstNative+1);
        check(std::abs(plugin->get(0)-47)<1e-4,"legacy native program still applies its saved gain");
        VirionPresetLibrary library;library.load();
        check(library.entries[firstUser].name.rfind("USER User bank: ",0)==0,"native preset files follow user MIDI program slots");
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
    if(argc==2 && std::string(argv[1])=="--transient-plot-state-test"){testTransientPlotState();return 0;}
    if(argc==2 && std::string(argv[1])=="--held-note-live-edit-test"){testHeldNoteLiveEdits(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--held-wavetable-position-test"){testHeldWavetablePosition(true);return 0;}
    if(argc==2 && (std::string(argv[1])=="--runtime-graph-test" || std::string(argv[1])=="--native-graph-test")){testNativeGraphScalars();testGraphInputDirtyGating();testCachedHostRefresh();return 0;}
    if(argc==2 && std::string(argv[1])=="--choice-restore-test"){testChoiceRestoreDuringAudio();testMatrixMenuRestore();return 0;}
    if(argc==2 && std::string(argv[1])=="--matrix-menu-restore-test"){testMatrixMenuRestore();return 0;}
    if(argc==2 && std::string(argv[1])=="--matrix-menu-restore-test"){testMatrixMenuRestore();return 0;}
    if(argc==2 && std::string(argv[1])=="--choice-wheel-test"){testChoiceWheel();return 0;}
    if(argc==2 && std::string(argv[1])=="--page-proxy-test"){testLazyGraphPages();testPageQLinkProxies();return 0;}
    if(argc==2 && (std::string(argv[1])=="--native-tab-graphs-test" || std::string(argv[1])=="--native-graph-demand-test")){testNativeGraphDemand();return 0;}
    if(argc==2 && (std::string(argv[1])=="--native-filter-latest-frame-test" || std::string(argv[1])=="--native-filter-frame-test")){testNativeFilterLatestFrame();return 0;}
    if(argc==2 && std::string(argv[1])=="--shared-visual-cache-test"){testSharedVisualCurveCache();return 0;}
    if(argc==2 && std::string(argv[1])=="--stored-plots-test"){testStoredPlots();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-wavetable-surface-test"){testAutomaticNativeOscillatorPlots(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--native-wavetable-path-test"){testAutomaticNativeOscillatorPlots(true,true);return 0;}
    if(argc==2 && std::string(argv[1])=="--patch-complexity-test"){testPatchComplexityReadbacks();return 0;}
    if(argc==2 && std::string(argv[1])=="--page-proxy-echo-test"){testImportedQLinkMirrorEcho();return 0;}
    if(argc==2 && std::string(argv[1])=="--master-volume-test"){testMasterVolume();return 0;}
    if(argc==2 && std::string(argv[1])=="--engine-project-settings-test"){testEngineProjectSettings();return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-preset-test"){testFactoryArpRestore();testFactoryPresetApply();testPresetNotificationCoalescing();return 0;}
    if(argc==2 && std::string(argv[1])=="--fx-switch-modes-test"){testSwitchedEffectModes();return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-preset-resources-test"){
        testRecoveredFilterReadouts();testFactoryPresetApply(false,true);return 0;
    }
    if(argc==2 && std::string(argv[1])=="--factory-arp-test"){testFactoryArpRestore(true);return 0;}
    if(argc==2 && std::string(argv[1])=="--factory-xpl-test"){testFactoryPresetFiles();testFactoryPresetApply(true);testNativePresetHeaderRefresh();return 0;}
    if(argc==2 && std::string(argv[1])=="--init-legacy-osc3-state-test"){testInitLegacyOscillator3State();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-preset-header-test"){testNativePresetHeaderRefresh();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-parameter-alias-test"){testNativeParameterAliases();return 0;}
    if(argc==2 && std::string(argv[1])=="--soft-knob-settings-test"){testSoftKnobSettings();return 0;}
    if(argc==2 && std::string(argv[1])=="--soft-destination-picker-test"){testSoftKnobDestinationPicker();return 0;}
    if(argc==2 && std::string(argv[1])=="--patch-category-readouts-test"){testPatchCategoryReadouts();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-soft-knob-test"){testNativeSoftKnobs();return 0;}
    if(argc==2 && std::string(argv[1])=="--shared-knob-test"){testSharedKnobs();return 0;}
    if(argc==2 && std::string(argv[1])=="--filter-balance-display-test"){testFilterBalanceDisplay();return 0;}
    if(argc==2 && std::string(argv[1])=="--native-page-qlink-test"){testNativePageQLinks();return 0;}
    if(argc==2 && std::string(argv[1])=="--amp-envelope-live-edit-test"){testHeldAmpEnvelopeEdits();return 0;}
    if(argc==2 && std::string(argv[1])=="--amp-envelope-live-edit-probe")return testHeldAmpEnvelopeEdits(true)?0:1;
    if(argc==2 && std::string(argv[1])=="--choice-echo-probe")return probeChoiceWheelEcho()?0:1;
    if(argc==2 && std::string(argv[1])=="--choice-ui-test"){testChoicePanelClose();testChoiceWheel();testChoiceRestoreDuringAudio();return 0;}
    if(argc==2 && std::string(argv[1])=="--idle-save-probe")return probeIdleSaveEdits()?0:1;
    if(argc==2 && std::string(argv[1])=="--canonical-ui-state-test"){testCanonicalUIExtras();return 0;}
    if(argc==2 && std::string(argv[1])=="--ti-common-oscillator-fm-test"){testTICommonOscillatorFM();return 0;}
    if(argc==2 && std::string(argv[1])=="--ti-oscillator-drive-test"){testTIOscillatorDrive();return 0;}
    if(argc==2 && std::string(argv[1])=="--preset-feature-state-test"){testPresetFeatureState();return 0;}
    if(argc==2 && std::string(argv[1])=="--filter-pitch-state-test"){testFixedOsc2PitchState();testFilterReadoutsAndOffset();testRecoveredFilterReadouts();return 0;}
    if(argc==2 && std::string(argv[1])=="--missing-native-wave"){testPartialNativeSelection();return 0;}
    auto plugin=std::make_unique<Virion>();
    check(plugin->numParams()==kParamCount && size_t(plugin->numPrograms())==VirionPresetLibrary::factoryCount,
          "stable parameters, Init, and all 256 EDM programs");
    const auto init=[](Virion& p){resetEditableParameterFixture(p);for(const int i:kSourceTypeParameters)p.set(i,0);p.reset();};
    check(plugin->param(0).id=="gain","parameter 0 is the existing Patch gain");
    // All native fields survive direct bindings; float host storage has float precision.
    auto native=virion::presets::make("motion");native.arpeggiator.pattern=0;
    native.ti2PitchControls=true;native.ti2CoarseRaw={63,71};native.ti2KeyfollowRaw={96,127};
    native.tiModulation.filterOsc2PitchDepth=-48;
    native.ti2FineRaw=17;native.ti2OscInitPhase=64;native.ti2WavePhase=true;
    native.ti2GrainMode[1]=7;native.hyperDensity[0]=96;native.wavetableSharpness[2]=127;
    native.arpeggiator.steps[31]={17,81,false};
    native.modulationMatrix.back().source=virion::ModSource::aftertouch;
    native.modulationMatrix.back().targets.back()={virion::ModDestination::classicShape2,2.125};
    // This roundtrip starts in native envelope coordinates. Portable-state
    // migration and its quantization have separate exhaustive helper coverage.
    for(bool amplitude:{false,true})for(unsigned stage=0;stage<5;++stage)
        virion::ti2::setEnvelopeParameter(native,amplitude,stage,virion::ti2::envelopeParameter(native,amplitude,stage));
    virion::ti2::setAmplitudeVelocityParameter(native,virion::ti2::amplitudeVelocityParameter(native));
    for(unsigned axis=0;axis<7;++axis)
        virion::ti2_phaser::setParameter(native,axis,virion::ti2_phaser::parameter(native.effects,axis));
    for(unsigned axis=0;axis<7;++axis)
        virion::ti2::equalizer::setParameter(native,axis,virion::ti2::equalizer::parameter(native,axis));
    for(unsigned axis=0;axis<2;++axis)
        virion::ti2::character::setParameter(native,axis,virion::ti2::character::parameter(native.effects,axis));
    for(unsigned axis=0;axis<virion::ti2::pitch_parameters::ordinals.size();++axis)
        virion::ti2::pitch_parameters::setParameter(native,virion::ti2::pitch_parameters::Axis(axis),
            virion::ti2::pitch_parameters::parameter(native,virion::ti2::pitch_parameters::Axis(axis)));
    for(unsigned axis=0;axis<6;++axis)
        virion::ti2::distortion_parameters::setParameter(native,virion::ti2::distortion_parameters::Axis(axis),
            virion::ti2::distortion_parameters::parameter(native,virion::ti2::distortion_parameters::Axis(axis)));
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
    testFixedOsc2PitchState();
    check(!plugin->param(indexOf(*plugin,"ti2PitchControls")).automatable&&
        !plugin->param(indexOf(*plugin,"grain1.mode")).automatable,
        "internal source metadata survives state binding without exposing automation controls");
    std::array<float,kParamCount> macroValues{};std::copy(values.begin(),values.end(),macroValues.begin());
    const auto unmodifiedPatch=Virion::makePatch(macroValues);
    for(unsigned slot=1;slot<=8;++slot)for(float value:{0.f,100.f}) {
        macroValues[slot]=value;
        check(virion::samePatch(Virion::makePatch(macroValues),unmodifiedPatch),
              "all legacy macro coordinates are inert and cannot override native sound controls");
    }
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
    for(bool filter:{false,true})for(size_t stage=0;stage<4;++stage) {
        const int normal=filter?kFilterEnvParameters[stage]:kAmpParameters[stage];
        const int raw=filter?kRawFilterEnvParameters[stage]:kRawAmpParameters[stage];
        check(plugin->get(normal)==plugin->param(normal).def && plugin->get(raw)==plugin->get(normal),
              "initial native envelope defaults and retained raw aliases start in the same coordinate");
    }
    check(plugin->getInt(kAmplitudeVelocityParameter)==127 && plugin->getInt(kRawAmplitudeVelocityParameter)==127,
          "native amplitude velocity defaults and retained aliases agree on startup");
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
    init(*plugin);
    // This fixture only installs the TI2 envelope resources. Remove any
    // oscillator settings inherited from the factory patch and selector sweep.
    plugin->set(kOscillator3RoutingIndex,float(virion::Oscillator3Routing::off));
    plugin->set(indexOf(*plugin,"ti2OscillatorMix"),0);
    plugin->set(indexOf(*plugin,"ti2OutputHighpass"),0);
    plugin->process(ctx);plugin->set(kTI2FilterEnvelopeIndex,1);plugin->process(ctx);
    plugin->set(kFilterEnvParameters[0],90);plugin->process(ctx);
    check(plugin->getInt(kRawFilterEnvParameters[0])==90,"filter envelope knob edits original attack coordinate directly");
    plugin->set(kRawFilterEnvParameters[2],77);plugin->process(ctx);
    check(plugin->getInt(kFilterEnvParameters[2])==77,"recovered filter sustain control updates the ordinary envelope editor without unit conversion");
    plugin->set(kTI2AmplitudeIndex,1);plugin->process(ctx);
    plugin->set(indexOf(*plugin,"ti2OriginalPresent"),1);
    plugin->set(indexOf(*plugin,"ti2OriginalRaw0"),12);plugin->process(ctx);
    check(plugin->ready(),"isolated native envelope fixture reaches the renderer");
    for(const bool filter:{false,true})for(size_t stage=0;stage<4;++stage) {
        const int normal=filter?kFilterEnvParameters[stage]:kAmpParameters[stage];
        const int raw=filter?kRawFilterEnvParameters[stage]:kRawAmpParameters[stage];
        plugin->set(normal,float(25+stage));plugin->set(raw,100);plugin->process(ctx);
        const double displayed=100;
        check(plugin->getInt(raw)==100 && std::abs(plugin->get(normal)-displayed)<.02,"simultaneous ADSR edits display the raw program already used by DSP");
        plugin->process(ctx);
        check(std::abs(plugin->get(normal)-displayed)<.02,"simultaneous ADSR reconciliation remains stable on the next callback");
        for(int endpoint:{0,127}) {
            plugin->setNormalised(normal,endpoint?1.f:0.f);plugin->process(ctx);
            constexpr std::array<unsigned,4> offsets{{0,1,2,4}};
            const int original=kTIOriginalEnvelopeParameters[(filter?0:5)+offsets[stage]];
            check(plugin->getInt(normal)==endpoint && plugin->getInt(raw)==endpoint &&
                  plugin->getNormalised(normal)==(endpoint?1.f:0.f),"native envelope control reaches each endpoint without snapping back");
            check(plugin->getInt(original)==endpoint,"native envelope edits synchronize original-byte state");
        }
    }
    for(unsigned raw=0;raw<128;++raw) {
        plugin->set(kAmplitudeVelocityParameter,float(raw));plugin->process(ctx);
        check(plugin->getInt(kAmplitudeVelocityParameter)==int(raw) && plugin->getInt(kRawAmplitudeVelocityParameter)==int(raw) &&
              plugin->getInt(kTIOriginalAmplitudeVelocityParameter)==int(raw),
              "each amplitude velocity coordinate reaches the native input, alias and retained raw188 byte");
        if(!plugin->audiblePatch().ti2AmplitudeVelocity || plugin->audiblePatch().ti2AmplitudeVelocityDepth!=raw)
            std::cerr<<"amplitude velocity: requested="<<raw<<" actual="
                     <<unsigned(plugin->audiblePatch().ti2AmplitudeVelocityDepth)
                     <<" enabled="<<plugin->audiblePatch().ti2AmplitudeVelocity<<" ready="<<plugin->ready()<<'\n';
        check(plugin->audiblePatch().ti2AmplitudeVelocity && plugin->audiblePatch().ti2AmplitudeVelocityDepth==raw,
              "amplitude velocity edits reach the actual native renderer input");
    }
    for(size_t axis=0;axis<kPhaserParameters.size();++axis)for(unsigned raw=0;raw<=(axis==6?5u:127u);++raw) {
        plugin->set(kPhaserParameters[axis],float(raw));plugin->process(ctx);
        check(plugin->getInt(kPhaserParameters[axis])==int(raw) && plugin->getInt(kRawPhaserParameters[axis])==int(raw) &&
              plugin->getInt(kTIOriginalPhaserParameters[axis])==int(raw),
              "every native Phaser coordinate reaches visible editor, raw alias and original byte");
        check(virion::ti2_phaser::parameter(plugin->audiblePatch().effects,unsigned(axis))==raw,
              "every native Phaser coordinate reaches the actual processor input");
    }
    for(size_t axis=0;axis<kEqualizerParameters.size();++axis)for(unsigned raw=0;raw<128;++raw) {
        plugin->set(kEqualizerParameters[axis],float(raw));plugin->process(ctx);
        check(plugin->getInt(kEqualizerParameters[axis])==int(raw) && plugin->getInt(kRawEqualizerParameters[axis])==int(raw) &&
              plugin->getInt(kTIOriginalEqualizerParameters[axis])==int(raw),
              "every EQ coordinate reaches the editor, hidden state and original byte");
        check(virion::ti2::equalizer::parameter(plugin->audiblePatch(),unsigned(axis))==raw,
              "every EQ coordinate reaches the actual native processor input");
    }
    for(size_t axis=0;axis<kCharacterParameters.size();++axis)for(unsigned raw=0;raw<128;++raw) {
        plugin->set(kCharacterParameters[axis],float(raw));plugin->process(ctx);
        check(plugin->getInt(kCharacterParameters[axis])==int(raw) && plugin->getInt(kRawCharacterParameters[axis])==int(raw) &&
              plugin->getInt(kTIOriginalCharacterParameters[axis])==int(raw),
              "every Character coordinate reaches the editor, hidden state and original byte");
        check(virion::ti2::character::parameter(plugin->audiblePatch().effects,unsigned(axis))==raw,
              "every Character coordinate reaches the actual processor input");
    }
    for(unsigned selector=0;selector<9;++selector) {
        plugin->set(kCharacterTypeIndex,float(selector));plugin->process(ctx);
        check(plugin->getInt(kTIOriginalCharacterTypeIndex)==int(selector),
              "live Character selector edits synchronize original byte282");
        check(plugin->audiblePatch().effects.characterType==selector &&
              plugin->audiblePatch().ti2OriginalParameters.values[282]==selector,
              "all9 Character selectors reach the active native patch");
    }
    plugin->set(kTIOriginalCharacterTypeIndex,127);plugin->process(ctx);
    const auto unsupportedCharacterState=plugin->internalSaveState();
    check(plugin->internalLoadState(unsupportedCharacterState.data(),unsupportedCharacterState.size()),
          "unsupported original Character byte survives state decoding");
    plugin->process(ctx);
    check(plugin->getInt(kTIOriginalCharacterTypeIndex)==127,
          "bulk recall never silently replaces unsupported original Character with Cabinet");
    plugin->set(kCharacterTypeIndex,4);plugin->process(ctx);
    check(plugin->getInt(kTIOriginalCharacterTypeIndex)==4 && plugin->audiblePatch().effects.characterType==4,
          "an actual valid selector gesture replaces unsupported original Character state");
    const auto nativeEnvelopeState=plugin->internalSaveState();
    plugin->set(kFilterEnvParameters[0],1);plugin->set(kAmplitudeVelocityParameter,1);plugin->process(ctx);
    check(plugin->internalLoadState(nativeEnvelopeState.data(),nativeEnvelopeState.size()),"native envelope state reloads");
    plugin->process(ctx);
    check(plugin->getInt(kFilterEnvParameters[0])==127 && plugin->getInt(kRawFilterEnvParameters[0])==127 &&
          plugin->getInt(kTIOriginalEnvelopeParameters[0])==127,"native control, retained alias and original byte recall the same endpoint");
    check(plugin->getInt(kAmplitudeVelocityParameter)==127 && plugin->getInt(kRawAmplitudeVelocityParameter)==127 &&
          plugin->getInt(kTIOriginalAmplitudeVelocityParameter)==127,"native velocity coordinate and raw188 recall the same endpoint");
    testFilterReadoutsAndOffset();testRecoveredFilterReadouts();testTIOscillatorDrive();testTICommonOscillatorFM();testPresetFeatureState();testPatchVolumeProvenance();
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
    testTransientPlotState();testCanonicalUIExtras();
    check(probeIdleSaveEdits(),"all thirteen idle-save control families retain their processed semantics");
    testChoicePanelClose();
    testChoiceWheel();
    check(probeChoiceWheelEcho(),"same-value cursor/page host echoes quiesce after their initial notifications");
    testModEnvelopeSlopeState();
    testChoiceRestoreDuringAudio();
    testMatrixMenuRestore();
    testMatrixRowClear();
    testIdleClassicDisplayProjection();
    testSourceLayoutAliases();
    testNativeGraphScalars();testGraphInputDirtyGating();
    testCachedHostRefresh();
    testFilterBalanceDisplay();testMasterVolume();testEngineProjectSettings();testPatchComplexityReadbacks();testFactoryArpRestore();testFactoryPresetApply();testSwitchedEffectModes();testPresetNotificationCoalescing();testNativePresetHeaderRefresh();testNativeParameterAliases();testNativeSoftKnobs();testSoftKnobSettings();testSharedKnobs();testHeldAmpEnvelopeEdits();
    testSoftKnobBrowserRecall();
    testLazyGraphPages();testNativeGraphDemand();testNativeFilterLatestFrame();testSharedVisualCurveCache();testPageQLinkProxies();testImportedQLinkMirrorEcho();
    testAutomaticNativeOscillatorPlots();
    testPresetMenuOrder();
    testLegacyOscillator3StateRecall();
    testNativeDistortionBypassState();
    testNativeMatrixOriginalState();
    testPatchComplexityReadbacks();
    std::cout<<"PASS: cached-host graphic refresh and notifications, all "<<offset<<" bindings, "<<kEditableParameters.size()<<" editable parameters, full ranges, macros, sample offsets, host blocks and resource failure/recovery\n";
}
