// Native synth -> official MPC / Open MPC VST2 host adapter.
// Voice oscillators -> filters -> envelopes -> effects -> stereo width.
// All serializable native fields are directly bound by Parameters.hpp.
#include "mpc_plugin.h"
#include <dsp_lab/runtime_smoothing.hpp>
#include <dsp_lab/rt_spsc_queue.hpp>
#include "../../../include/virion/engine.hpp"
#include "../../../include/virion/native_output_rate.hpp"
#include "../../../include/virion/presets.hpp"
#include "../../../include/virion/virus_import.hpp"
#include "Parameters.hpp"
#include "Visuals.hpp"
#include "ClassicWidth.hpp"
#include "NativeGraph.hpp"
#include "Navigation.hpp"
#include "FilterControls.hpp"
#include "TIMatrixControls.hpp"
#include "PatchComplexity.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>
#include <thread>
#include <chrono>
#include "PresetLibrary.hpp"
#include "TISoftControls.hpp"
#include "VoiceWorkers.hpp"

class Virion final : public mpc::Plugin {
public:
    inline static constexpr bool sharedUnisonFilterPolicy=true;
    static mpc::PluginInfo makeInfo() {
        mpc::PluginInfo i;
        i.name="Virion";i.vendor="FreqHeads";
        i.uniqueId=MPC_FOURCC('F','h','V','r');i.version=123;
        i.isInstrument=true;i.numInputs=0;i.numOutputs=2;
        return i;
    }
    explicit Virion(bool nativeTabs=kUISkinUsesNativeTabs,bool automaticGraphs=true):
        mpc::Plugin(makeInfo()),nativeTabs_(nativeTabs),automaticGraphs_(nativeTabs && automaticGraphs) {
        engine_.setNeonVoiceBatching(virion::Engine::supportsNeonVoiceBatching());
        engine_.setSharedUnisonFilter(sharedUnisonFilterPolicy);
        for(auto& pending:pendingHostUpdates_)pending.store(false);
        for(auto& selected:pendingWavetableSelection_)selected.store(false);
        for(auto& requested:pendingOscillatorType_)requested.store(-1);
        declareParameters(*this);
        if(nativeTabs_)loadHostProjection();
        for(int index=0;index<kParamCount;++index)visualObserved_[size_t(index)].store(getNormalised(index));
        // File I/O and wavetable preparation happen only at construction.
        loadResources();
        presetLibrary_.load([this](size_t index,const VirionPresetEntry& entry,const virion::Patch& patch) {
            auto values=valuesForPatch(patch);
            values[kBrowserCurrentIndex]=float(index);
            CompactProgram program{};
            program.firstOverride=programOverrides_.size();
            for(size_t slot=0;slot<kFactoryProgramParameters.size();++slot) {
                const int parameter=kFactoryProgramParameters[slot];
                const float normal=param(parameter).toNormalised(values[size_t(parameter)]);
                if(index==0)programDefaults_[slot]=normal;
                else if(!sameNormal(normal,programDefaults_[slot])) {
                    program.mask[slot/64]|=uint64_t(1)<<(slot%64);
                    programOverrides_.push_back(normal);
                }
            }
            compactPrograms_.push_back(program);
            // The file catalogue uses the same compact records internally.
            // Register titles with the VST host only for the program menu.
            if(!factoryPresetFiles_) {
                const auto name=VirionPresetLibrary::hostName(entry);
                addProgram(name.c_str(),{});
            }
        });
        compactPrograms_.shrink_to_fit();programOverrides_.shrink_to_fit();
        loadingBrowser_=true;setProgram(0);loadingBrowser_=false;
        reset();
        syncSharedKnobs(false);
        visualThread_=std::thread([this]{visualWorker();});
    }
    ~Virion() override {
        stopEngineThread();
        stopVisuals_.store(true);
        if(visualThread_.joinable())visualThread_.join();
    }
    // The MPC skin sees a bounded parameter index space. Borrow retired
    // display slots at that boundary and keep all internal IDs canonical.
    int canonicalHostParameter(int index) const {
        if(!canonicalHostParameters_.empty())
            return index>=0 && size_t(index)<canonicalHostParameters_.size()?canonicalHostParameters_[size_t(index)]:-1;
        if(!nativeTabs_ || index<0 || index>=kNativeMpcParameterLimit)return index;
        return kCanonicalNativeMpcParameters[size_t(index)];
    }
    int hostParameter(int index) const {
        if(!projectedHostParameters_.empty())
            return index>=0 && index<kParamCount?projectedHostParameters_[size_t(index)]:-1;
        return legacyHostParameter(index);
    }
    int publishedParameterCount() const {
        if(!hostProjectionValid_)return -1;
        return canonicalHostParameters_.empty()?kParamCount:int(canonicalHostParameters_.size());
    }
private:
    int legacyHostParameter(int index) const {
        if(!nativeTabs_ || index<kNativeMpcParameterLimit || index>=kParamCount)return index;
        const int alias=kNativeMpcParameterAliases[size_t(index-kNativeMpcParameterLimit)];
        return alias>=0?alias:index;
    }
    void loadHostProjection() {
        std::ifstream profile(mpc::contentPath("virion-mpc-parameters.profile"));
        if(!profile.is_open())return;
        hostProjectionValid_=false;
        std::string version;
        int internalCount=0,hostCount=0;
        if(!(profile>>version>>internalCount>>hostCount) || version!="VIRION_MPC_PARAMETERS_1" ||
           internalCount!=kParamCount || hostCount<=0 || hostCount>kNativeMpcParameterLimit)return;
        std::vector<int> canonical(hostCount,-1),projected(kParamCount,-1);
        for(int hostIndex=0;hostIndex<hostCount;++hostIndex) {
            int index=0;
            if(!(profile>>index) || index < -1 || index>=kParamCount)return;
            if(index<0)continue;
            if(projected[size_t(index)]>=0)return;
            canonical[size_t(hostIndex)]=index;
            projected[size_t(index)]=hostIndex;
        }
        for(int index=0;index<kParamCount;++index) {
            const auto& parameter=param(index);
            if(parameter.automatable && parameter.id.rfind("browser.",0)!=0 &&
               parameter.id.rfind("ui.",0)!=0 && parameter.id.rfind("visual.",0)!=0 &&
               projected[size_t(index)]!=legacyHostParameter(index))return;
        }
        if(canonical.front()!=0 || (profile>>version))return;
        canonicalHostParameters_=std::move(canonical);
        projectedHostParameters_=std::move(projected);
        for(size_t group=0;group<kMatrixChoiceControls.size();++group) {
            const auto& controls=kMatrixChoiceControls[group];
            sharedMatrixChoices_[group]=hostParameter(controls.cursor)>=0 && hostParameter(controls.page)>=0;
        }
        hostProjectionValid_=true;
    }
public:
    bool handleNativeGraphParameter(int index,float normal) {
        if(index==kSettingsHealthIndex)return true;
        if(!nativeTabs_ || index<0 || index>=kParamCount)return false;
        if(index==kPatchComplexityIndex || index==kPatchCapacityIndex || index==kPatchFxIndex || index==kPatchNoteLimitIndex)return true;
        if(index==kNativeFilterFrameIndex)return true;
        // Native plot scalars are outputs while a plot is armed. A delayed
        // host echo must not overwrite the worker's current frame.
        if(automaticGraphs_ && kNativeTableVisualParameters[size_t(index)])return true;
        if(kWorkerVisualParameters[size_t(index)])
            return automaticGraphs_ || nativeGraphDemand_.load(std::memory_order_acquire)!=0;
        const auto request=std::find(kUIGraphRequestParameters.begin(),kUIGraphRequestParameters.end(),index);
        if(request==kUIGraphRequestParameters.end())return false;
        // The native Toggle Switch action writes an exact 0 or 1. Chunk
        // setters bypass this entry point and restore only the stored bit.
        if((normal!=0.f && normal!=1.f) || !hostReady_.load(std::memory_order_acquire) ||
            choiceRestoreInProgress() || stateLoadPending_.load(std::memory_order_acquire) ||
            choiceCommandGate_.test_and_set(std::memory_order_acquire))return true;
        if(!choiceRestoreInProgress() && !stateLoadPending_.load(std::memory_order_acquire) &&
            getBool(index)!=(normal==1.f)) {
            setNormalised(index,normal);
            nativeGraphDemand_.store(kUIGraphRequestMasks[size_t(request-kUIGraphRequestParameters.begin())],
                                     std::memory_order_release);
            visualEpoch_.fetch_add(1,std::memory_order_acq_rel);
            visualDirty_.store(true,std::memory_order_release);
        }
        choiceCommandGate_.clear(std::memory_order_release);
        return true;
    }
    void syncMonoSwitch() {
        const int mode=getInt(kKeyModeIndex);
        const bool mono=mode>=1 && mode<=4;
        if(mono)publishParameter(kLastMonoModeIndex,float(mode));
        publishParameter(kMonoSwitchIndex,mono?1.f:0.f);
    }
    void parameterChanged(int index,float plain) override {
        if(index==kSettingsHealthIndex) {
            // The live status is published separately from the SDK chunk.
            values_[size_t(index)]->store(0.f,std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(index==kPatchComplexityIndex || index==kPatchCapacityIndex || index==kPatchFxIndex || index==kPatchNoteLimitIndex) {
            // Restore only the saved display cache; canonical patch inputs
            // recompute it on the display worker. Live edits cannot change it.
            if(choiceRestoreInProgress())
                visualObserved_[size_t(index)].store(getNormalised(index),std::memory_order_release);
            else values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(index==kMonoSwitchIndex) {
            // This convenience switch edits the canonical TI key mode. During
            // chunk restoration only keyMode is authoritative; reset derives
            // the switch again after every saved field has arrived.
            if(!loadingBrowser_ && !choiceRestoreInProgress() && index!=publishingParameter_.load()) {
                const int mode=getInt(kKeyModeIndex);
                const bool mono=mode>=1 && mode<=4;
                if((plain>=.5f)!=mono)publishParameter(kKeyModeIndex,plain>=.5f?
                    float(std::clamp(getInt(kLastMonoModeIndex),1,4)):0.f);
                syncMonoSwitch();
            }
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(index==kKeyModeIndex && !loadingBrowser_ && !choiceRestoreInProgress())syncMonoSwitch();
        if(changeSharedChoice(index,plain) || changeMatrixViewOrLink(index,plain)) {
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if (index == kTIMatrixOptionPick) {
            values_[size_t(index)]->store(0.f,std::memory_order_relaxed);
            if (plain>=1 && plain<=kChoicePanelPageSize && !choiceRestoreInProgress()) {
                pickTIMatrixOption(int(plain)-1);
                queueHostUpdate(index);
            }
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if (isTIMatrixOptionRow(index)) {
            values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        const bool lfoWaveMirror=isLfoWaveParameter(index) &&
            publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
            publishingProxyIndex_.load(std::memory_order_relaxed)==index;
        if(lfoWaveMirror) {
            values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
            return;
        }
        if(virion_ti_matrix::addresses[size_t(index)].field!=virion_ti_matrix::Field::none) {
            changeTIMatrixControl(index,plain);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(arpVelocityKnobStep(index)>=0) {
            // The SDK can restore these editor handles from a chunk. Their
            // live positions come from the canonical Enable/Velocity pair.
            values_[size_t(index)]->store(param(index).toNormalised(0),std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        const int panel=kChoicePanelForControl[size_t(index)];
        const int matrixGroup=matrixChoiceGroup(panel);
        const bool matrixOpen=matrixGroup>=0 && index==kChoicePanelBindings[size_t(panel)].open;
        const int sharedGroup=matrixControlGroup(index);
        if(sharedGroup>=0 || matrixOpen) {
            const bool restoring=choiceRestoreInProgress();
            const bool echo=!restoring && publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
                publishingProxyIndex_.load(std::memory_order_relaxed)==index;
            if(echo)values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
            else if(matrixOpen && restoring) {
                if(getBool(index))openMatrixChoice(panel);
                else {
                    releaseMatrixChoice(panel);
                    writeChoiceUI(index,0);
                }
            }
            else if(sharedGroup>=0)updateMatrixChoice(sharedGroup,index,plain);
            if(echo || sharedGroup>=0 || restoring) {
#ifdef VIRION_ADAPTER_TEST
                if(parameterObserver_)parameterObserver_(index);
#endif
                return;
            }
        }
        if(index==kBrowserCommandIndex) {
            const int command=std::isfinite(plain)?int(std::lround(plain)):0;
            values_[size_t(index)]->store(0,std::memory_order_relaxed);
            if(command>0 && !loadingBrowser_ && !choiceRestoreInProgress()) {
                const int rows=int(kBrowserRows.size());
                if(command<=rows)pendingBrowserRow_.store(command-1);
                else if(command==rows+1)pendingBrowserDelta_.fetch_sub(1);
                else if(command==rows+2)pendingBrowserDelta_.fetch_add(1);
                // Reset the host's radio group so the same button can be used again.
                queueHostUpdate(index);
            }
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        const bool graphReadback=nativeTabs_ && (index==kNativeFilterFrameIndex ||
            (automaticGraphs_ && (kWorkerVisualParameters[size_t(index)] || kNativeTableVisualParameters[size_t(index)])));
        if(graphReadback || std::find(kUIGraphRequestParameters.begin(),kUIGraphRequestParameters.end(),index)!=kUIGraphRequestParameters.end()) {
            // A saved chunk can contain older geometry. The display worker
            // keeps its current output until it can publish a coherent frame.
            if(graphReadback)
                values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        // State loading stores scalar mirrors through the SDK. Only canonical
        // controls are allowed to schedule knob refreshes or sound changes.
        if(sharedKnobSlot(index)>=0) {
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(std::find(kUIQLinkParameters.begin(),kUIQLinkParameters.end(),index)!=kUIQLinkParameters.end()) {
            if(nativeTabs_ && virion_ti_soft::forHandle(index)>=0) {
                // Chunks can carry older dial/label values. Keep the display
                // worker's mirror so it can refresh the host after restoring
                // the canonical destination and selected program.
                values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                              std::memory_order_relaxed);
            } else if(!nativeTabs_ && !loadingBrowser_ && !choiceRestoreInProgress() && index!=publishingParameter_.load()) {
                const size_t slot=size_t(std::find(kUIQLinkParameters.begin(),kUIQLinkParameters.end(),index)-kUIQLinkParameters.begin());
                const int target=uiQLinkTarget(index);
                const float incoming=param(index).toNormalised(plain);
                // Readback is not an explicit same-value source selection.
                // Direct target controls retain those existing semantics.
                const bool ownEcho=publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() && publishingProxyIndex_.load(std::memory_order_relaxed)==index;
                const bool current=proxyMirrorGeneration_[slot].load(std::memory_order_acquire)==uiBindingGeneration_.load(std::memory_order_acquire) && proxyMirrorTarget_[slot].load(std::memory_order_relaxed)==target;
                if(!ownEcho && !getBool(kUINavigationOpenIndex) && current && std::isfinite(incoming) && incoming!=visualObserved_[size_t(index)].load(std::memory_order_acquire) && target>=0) {
                    const auto& binding=param(target);
                    float normal=param(index).toNormalised(plain);
                    if(binding.kind!=mpc::Param::Kind::Float)normal=binding.toNormalised(binding.toPlain(normal));
                    const float before=getNormalised(target);
                    setNormalised(target,normal);
                    if(getNormalised(target)!=before)queueHostUpdate(target);
                }
                syncQLinkProxies();
            } else visualObserved_[size_t(index)].store(getNormalised(index),std::memory_order_release);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        const bool pageEdit=index==kUIPageIndex && !loadingBrowser_ && !choiceRestoreInProgress() && index!=publishingParameter_.load();
        const bool navigationEdit=index==kUINavigationOpenIndex && !loadingBrowser_ && !choiceRestoreInProgress() && index!=publishingParameter_.load();
        if(pageEdit){uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);writeChoiceUI(kUINavigationOpenIndex,0);}
        bool displayEdit=false,choicePreviewEdit=false;
        for(size_t osc=0;osc<3;++osc)if(index==kOscillatorTypeParameters[osc] && !loadingBrowser_ &&
            oscillatorTypePublishingThread_.load(std::memory_order_acquire)!=std::this_thread::get_id()) {
            // Store the gesture itself. The SDK value can be mirrored while
            // this request waits for the next callback.
            pendingOscillatorType_[osc].store(int(std::lround(plain)),std::memory_order_release);
            displayEdit=true;
        }
        if(!loadingBrowser_ && index!=publishingParameter_.load()) {
            if(panel>=0 && !choiceRestoreInProgress()) {
                const auto& binding=kChoicePanelBindings[size_t(panel)];
                if(index==binding.confirm) {
                    if(matrixGroup>=0 && (matrixChoiceOwner_.load(std::memory_order_acquire)!=panel || !getBool(binding.open))) {
                        openMatrixChoice(panel);
                    } else if(getBool(binding.open)) {
                        const int cursor=matrixGroup>=0?kMatrixChoiceControls[size_t(matrixGroup)].cursor:binding.cursor;
                        pendingChoiceCommands_[size_t(panel)].store(uint32_t(std::clamp(getInt(cursor),0,binding.count-1)+2),std::memory_order_release);
                        pendingChoiceCommandsAny_.store(true,std::memory_order_release);
                        choicePreviewEdit=kGraphInputParameters[size_t(binding.target)];
                    }
                    else {
                        // An open request never replaces an already confirmed
                        // selection, even if the panel was reopened meanwhile.
                        uint32_t empty=0;pendingChoiceCommands_[size_t(panel)].compare_exchange_strong(empty,1,std::memory_order_acq_rel);
                        pendingChoiceCommandsAny_.store(true,std::memory_order_release);
                    }
                } else if(index==binding.open) {
                    if(getBool(binding.open)) {
                        if(matrixGroup>=0)openMatrixChoice(panel);
                        else seedChoiceCursor(binding,{binding.cursor,binding.page});
                    }
                    else if(matrixGroup<0 || releaseMatrixChoice(panel)) {
                        // A delayed close echo from an earlier route must
                        // leave its already-confirmed choice queued.
                        const auto cancelled=pendingChoiceCommands_[size_t(panel)].exchange(0,std::memory_order_acq_rel);
                        choicePreviewEdit=cancelled>=2 && kGraphInputParameters[size_t(binding.target)];
                    }
                } else if(index==binding.cursor) {
                    const int cursor=std::clamp(getInt(binding.cursor),0,binding.count-1);
                    writeChoiceUI(binding.cursor,float(cursor));writeChoiceUI(binding.page,float(cursor/kChoicePanelPageSize));
                } else if(index==binding.page) {
                    const int page=std::clamp(getInt(binding.page),0,(binding.count-1)/kChoicePanelPageSize);
                    const int cursor=std::min(binding.count-1,page*kChoicePanelPageSize+std::clamp(getInt(binding.cursor),0,binding.count-1)%kChoicePanelPageSize);
                    writeChoiceUI(binding.page,float(page));writeChoiceUI(binding.cursor,float(cursor));
                }
            }
            const int open=kChoiceOpenForParameter[size_t(index)];
            if(open>=0 && !(applyingChoiceThread_.load(std::memory_order_acquire)==std::this_thread::get_id() && applyingChoiceTarget_.load(std::memory_order_relaxed)==index)) {
                const auto cancelled=pendingChoiceCommands_[size_t(kChoicePanelForControl[size_t(open)])].exchange(0,std::memory_order_acq_rel);
                choicePreviewEdit=choicePreviewEdit || (cancelled>=2 && kGraphInputParameters[size_t(index)]);
            }
            if(open>=0 && getBool(open)) {
                // Close immediately, including a reselected value. A later
                // SDK state-restore write to this flag wins; the queued host
                // notification always reads its current value, never a stale 0.
                visualObserved_[size_t(open)].store(0,std::memory_order_release);
                values_[size_t(open)]->store(0,std::memory_order_relaxed);
                queueHostUpdate(open);
                releaseMatrixChoice(kChoicePanelForControl[size_t(open)]);
            }
            if(index==kFilterGraphOffsetIndex)pendingFilterOffset_.store(true);
            for(size_t osc=0;osc<2;++osc)if(index==kClassicKeyFollowParameters[osc])pendingClassicFollow_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kSourceTypeParameters[osc]){pendingSourceType_[osc].store(true);displayEdit=true;}
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableSharpnessParameters[osc])pendingNativeWavetableControl_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableNativeOptInParameters[osc])pendingWavetableOptInState_[osc].store(true);
            if(index==kTI2WaveFMAmountIndex)pendingNativeWavetableControl_[1].store(true);
            if(index==kWavetableFMModeUIIndex){pendingWavetableFMMode_.store(true);pendingNativeWavetableControl_[1].store(true);displayEdit=true;}
            for(size_t osc=0;osc<3 && !syncingClassic_.load();++osc) {
                if(index==kClassicUIShapeParameters[osc]){pendingClassicShape_[osc].store(true);displayEdit=true;}
                if(index==kClassicUIWidthParameters[osc]){pendingClassicWidth_[osc].store(true);displayEdit=true;}
                if(index==kClassicDualParameters[osc]){pendingClassicDual_[osc].store(true);displayEdit=true;}
            }
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableIdParameters[osc] || index==kWavetablePositionParameters[osc] || index==kWavetableInterpolateParameters[osc] || (index==kWavetableOpenParameters[osc] && getBool(index))) {
                if(index==kWavetableIdParameters[osc]) {
                    pendingWavetableSelection_[osc].store(true);
                    if(!choiceRestoreInProgress())pendingWavetableChoice_[osc].store(true);
                }
                if(index==kWavetableOpenParameters[osc])choicePreviewEdit=true;else displayEdit=true;
            }
            for(const int row:kBrowserRows)if(index==row)browserRowsDirty_.store(true,std::memory_order_release);
            if(index==kBrowserCountIndex || index==kBrowserStatusIndex || index==kBrowserPageIndex || index==kBrowserCategoryIndex)
                browserRowsDirty_.store(true,std::memory_order_release);
            for(size_t row=0;row<kBrowserLoads.size();++row)if(index==kBrowserLoads[row])pendingBrowserRow_.store(int(row));
            if(index==kBrowserNextIndex)pendingBrowserDelta_.fetch_add(1);
            if(index==kBrowserPreviousIndex)pendingBrowserDelta_.fetch_sub(1);
            if(!choiceRestoreInProgress())displayEdit=editLfoWaveform(index,plain) || displayEdit;
        }
        const float normal=matrixOpen?getNormalised(index):param(index).toNormalised(plain);
        const bool changed=visualObserved_[size_t(index)].exchange(normal,std::memory_order_acq_rel)!=normal;
        if(changed && virion_ti_matrix::nativeInputs[size_t(index)] &&
           !(tiMatrixEditSequence_.load(std::memory_order_relaxed)&1u))tiMatrixReadbacksDirty_.store(true,std::memory_order_release);
        if(changed && kArpKnobForParameter[size_t(index)]>=0 && !loadingBrowser_ && !choiceRestoreInProgress())
            queueHostUpdate(kArpKnobForParameter[size_t(index)]);
        if(changed && kSharedKnobInputs[size_t(index)] && !loadingBrowser_ && !choiceRestoreInProgress())syncSharedKnobs(!nativeTabs_);
        const bool browserChanged=nativeTabs_ && index==kUIBrowserOpenIndex && changed;
        const bool browserOpened=browserChanged && getBool(index);
        if(browserOpened)nativeGraphDemand_.store(0,std::memory_order_release);
        const bool graphBindingChanged=(automaticGraphs_?browserChanged:browserOpened) || (!nativeTabs_ &&
            (pageEdit || (navigationEdit && changed) || (changed && kWorkerVisualParameters[size_t(index)])));
        if(graphBindingChanged || ((changed || displayEdit) && kGraphInputParameters[size_t(index)]) || choicePreviewEdit) {
            // Bulk loads also restore derived display values. Cancel any frame
            // still being delivered, then rebuild after the load has settled.
            if(graphBindingChanged)visualEpoch_.fetch_add(1,std::memory_order_acq_rel);
            visualRevision_.fetch_add(1,std::memory_order_acq_rel);
            visualDirty_.store(true,std::memory_order_release);
        }
#ifdef VIRION_ADAPTER_TEST
        if(parameterObserver_)parameterObserver_(index);
#endif
    }
    // Only called by the host dispatcher while processing is stopped. The SDK
    // can also call prepare() lazily from process(), so it must never start a thread.
    void resumeAudio() {
        stopEngineThread();
        const bool adaptivePolyphony = getBool(kAdaptivePolyphonyIndex);
        if(adaptivePolyphony_!=adaptivePolyphony) {
            adaptivePolyphony_=adaptivePolyphony;
            internalSetBlockSize(maxBlockSize());
        }
        // The SDK's offline correctness test runs callbacks without pacing.
        const bool offlineHostTest = std::getenv("VIRION_SYNC_HOST_TEST") != nullptr;
        if(engineThreadRequested() && !offlineHostTest && maxBlockSize()<=maxThreadedBlockFrames) {
            try {
                threadedAudio_=std::make_unique<ThreadedAudio>();
                internalSetBlockSize(maxBlockSize());
            } catch(const std::bad_alloc&) {
                // A failed optional allocation leaves the normal render path active.
            }
        }
        internalResume();
        if(!threadedAudio_)return;
        try {
            auto& audio=*threadedAudio_;
            const auto requested=engineWorkerCountRequested();
            if(requested>1) {
                try {
                    audio.voices=std::make_unique<VirionVoiceWorkers>(engine_,requested);
                    audio.voices->start();
                } catch(const std::bad_alloc&) {
                    audio.voices.reset();
                } catch(const std::system_error&) {
                    audio.voices.reset();
                }
            }
            audio.worker=std::thread([this,&audio]{runEngineThread(audio);});
        } catch(const std::system_error&) {
            stopEngineThread();
            internalResume();
        }
    }
    void stopEngineThread() {
        if(!threadedAudio_)return;
        threadedAudio_->stop.store(true,std::memory_order_release);
        if(threadedAudio_->worker.joinable())threadedAudio_->worker.join();
        threadedAudio_.reset();
        voiceBanksActive_.store(1,std::memory_order_release);
        // Recalculate latency if the host processes again without a resume.
        internalSetBlockSize(maxBlockSize());
    }
#ifdef VIRION_ADAPTER_TEST
    // Observational counters for the real wrapper's delivery tests. Startup
    // latency is excluded from expected output; these are not audio levels.
    // Voice counts sample request boundaries. Read after worker quiescence for
    // a coherent per-case partition; live multi-counter reads are best-effort.
    struct EngineThreadDiagnostics {
        uint64_t submitted=0,completed=0,expectedFrames=0,deliveredFrames=0;
        uint64_t missingFrames=0,missingCallbacks=0,staleFrames=0;
        uint64_t rejectedRequests=0,rejectedFrames=0,droppedResponseFrames=0;
        uint64_t peakActiveNotes=0,finalActiveNotes=0,peakSynthesisVoices=0,finalSynthesisVoices=0;
        uint64_t requestsWithVoiceSteals=0,renderNanoseconds=0,renderOverPeriod=0;
        uint64_t expiredRequestsCoalesced=0,expiredFramesSkipped=0;
        uint32_t playbackDelay=0;
    };
    EngineThreadDiagnostics engineThreadDiagnosticsForTest() const {
        if(!threadedAudio_)return {};
        const auto& audio=*threadedAudio_;
        return {audio.submitted.load(std::memory_order_relaxed),audio.completed.load(std::memory_order_relaxed),
            audio.expectedFrames.load(std::memory_order_relaxed),audio.deliveredFrames.load(std::memory_order_relaxed),
            audio.missingFrames.load(std::memory_order_relaxed),audio.missingCallbacks.load(std::memory_order_relaxed),
            audio.staleFrames.load(std::memory_order_relaxed),audio.rejectedRequests.load(std::memory_order_relaxed),
            audio.rejectedFrames.load(std::memory_order_relaxed),audio.droppedResponseFrames.load(std::memory_order_relaxed),
            audio.peakActiveNotes.load(std::memory_order_relaxed),audio.finalActiveNotes.load(std::memory_order_relaxed),
            audio.peakSynthesisVoices.load(std::memory_order_relaxed),audio.finalSynthesisVoices.load(std::memory_order_relaxed),
            audio.requestsWithVoiceSteals.load(std::memory_order_relaxed),audio.renderNanoseconds.load(std::memory_order_relaxed),
            audio.renderOverPeriod.load(std::memory_order_relaxed),
            audio.expiredRequestsCoalesced.load(std::memory_order_relaxed),
            audio.expiredFramesSkipped.load(std::memory_order_relaxed),
            audio.adaptiveDelay?audio.playbackDelay:uint32_t(audio.latency)};
    }
    static inline int fixedEngineDelayForTest=0;
    static inline bool disableCallbackRescueForTest=false;
    uint64_t rescuedBlocksForTest() const {
        return threadedAudio_?threadedAudio_->rescuedBlocks:0;
    }
    size_t noteLimitPerBankForTest() const {return engine_.polyphonicNoteLimit();}
    size_t activeVoiceBanksForTest() const {return voiceBanksActive_.load(std::memory_order_acquire);}
    size_t inlineVoiceSpansForTest() const {
        const auto* voices=threadedAudio_?threadedAudio_->voices.get():nullptr;
        return voices?voices->inlineSpansForTest():0;
    }
    bool engineWorkerIdleForTest() const {
        return !threadedAudio_ || threadedAudio_->submitted.load(std::memory_order_acquire)==threadedAudio_->completed.load(std::memory_order_acquire);
    }
    void pauseEngineWorkerForTest(bool paused) {
        if(threadedAudio_)threadedAudio_->pauseRequested.store(paused,std::memory_order_release);
    }
    bool engineWorkerPausedForTest() const {
        return threadedAudio_ && threadedAudio_->paused.load(std::memory_order_acquire);
    }
#endif
    void prepare(double rate,int maxFrames) override {
        hostRate_=rate;
        // A host can start the synchronous renderer without an explicit resume.
        // Honor its initial project value before applying the normal resume policy.
        if(!hostReady_.load(std::memory_order_acquire))adaptivePolyphony_=getBool(kAdaptivePolyphonyIndex);
        const double engineRate=oscillatorsReady_?48000:rate;
        engine_.prepare(engineRate);
        engine_.setAdaptivePolyphony(adaptivePolyphony_);
        adaptivePolicyActive_.store(adaptivePolyphony_,std::memory_order_release);
        outputRate_.prepare(rate,oscillatorsReady_);
        if(threadedAudio_) {
            auto& audio=*threadedAudio_;
            audio.adaptiveDelay=maxFrames>0 && maxFrames<=maxAdaptiveHostBlock;
            // A third block at 32 frames gives the worker more scheduling
            // headroom for less than one millisecond of extra startup delay.
            const int adaptiveBlocks=maxFrames==32?3:2;
            audio.latency=audio.adaptiveDelay?adaptiveBlocks*maxFrames:
                std::clamp(maxFrames,audioJobFrames,maxThreadedBlockFrames);
#ifdef VIRION_ADAPTER_TEST
            if(fixedEngineDelayForTest>0) {
                audio.adaptiveDelay=false;
                audio.latency=fixedEngineDelayForTest;
            }
#endif
            audio.prefill=audio.latency;
            audio.callbackRescue=audio.adaptiveDelay && maxFrames==32 && engineWorkerCountRequested()==1;
#ifdef VIRION_ADAPTER_TEST
            if(disableCallbackRescueForTest)audio.callbackRescue=false;
#endif
#ifdef VIRION_ADAPTER_TEST
            audio.playbackDelay=unsigned(audio.latency);
#endif
        }
        setLatency(outputRate_.latency()+(threadedAudio_?threadedAudio_->latency:0));
        visualRate_.store(engineRate);visualDirty_.store(true);
        widthDecay_=std::exp(-1.0/(.01*rate));
        masterSetting_=getInt(kMasterVolumeIndex);
        masterGain_=masterTarget_=masterOutputGain(masterSetting_);
        reset();
        hostReady_.store(true,std::memory_order_release);
    }
    void reset() override {
        nativeGraphDemand_.store(0,std::memory_order_release);
        // The host can process a click on a restored picker before the first
        // audio callback consumes its pending state reset.
        const int openPicker=sharedChoiceOwner_.load(std::memory_order_acquire);
        pendingChoiceCommandsAny_.store(false,std::memory_order_release);
        for(size_t panel=0;panel<pendingChoiceCommands_.size();++panel)
            if(int(panel)!=openPicker)pendingChoiceCommands_[panel].store(0,std::memory_order_release);
        if(openPicker>=0 && pendingChoiceCommands_[size_t(openPicker)].load(std::memory_order_acquire))
            pendingChoiceCommandsAny_.store(true,std::memory_order_release);
        for(auto& normal:processedArpNormals_)normal.store(std::numeric_limits<float>::quiet_NaN(),std::memory_order_release);
        for (auto& pending : softControllerPending_) pending.store(-1,std::memory_order_release);
        for (auto& value : softControllers_) value.store(0,std::memory_order_release);
        softControllers_.back().store(127,std::memory_order_release);
        resetWidth_=get(8)*.01;
        audioPatchKnown_=audioPatchPending_=false;
        if(threadedAudio_)audioResetPending_=true;
        else {
            audioResetPending_=false;
            resetRenderState(resetWidth_);
        }
        visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
        for(auto& selected:pendingWavetableSelection_)selected.store(false);
        for(auto& chosen:pendingWavetableChoice_)chosen.store(false);
        for(size_t osc=0;osc<3;++osc) {
            // Older chunks contain source.type but no new algorithm/provenance
            // IDs. Do not inherit a previous explicit native selection.
            if(pendingSourceType_[osc].load() && pendingOscillatorType_[osc].load()<0) {
                publishParameter(kOscillatorNativeRequiredParameters[osc],0);
                publishParameter(kWavetableNativeOptInParameters[osc],0);
            } else if(pendingSourceType_[osc].load() && !pendingWavetableOptInState_[osc].load()) {
                // The 4363/4366 schemas stored current native routing but no
                // inactive wavetable history. Recover an explicit WT opt-in;
                // other old source modes cannot supply that missing history.
                publishParameter(kWavetableNativeOptInParameters[osc],nativeOscillatorType(osc)==2 && getBool(kOscillatorNativeRequiredParameters[osc])?1.f:0.f);
            }
            const int mode=getInt(kOscillatorModeParameters[osc]);
            const int type=getInt(kSourceTypeParameters[osc]),shape=mode==5?4:mode;
            // A valid choice can retain a host-normalized value between its
            // quantization boundaries. Preserve those exact saved bits when
            // its semantic value already agrees with the native source.
            if(type<2 && type!=(mode==4?1:0))publishParameter(kSourceTypeParameters[osc],mode==4?1.f:0.f);
            if(mode!=4 && getInt(kSourceShapeParameters[osc])!=shape)publishParameter(kSourceShapeParameters[osc],float(shape));
            sourceTypes_[osc]=getInt(kSourceTypeParameters[osc]);sourceShapes_[osc]=getInt(kSourceShapeParameters[osc]);sourceModes_[osc]=mode;
            publishSourceCache(osc);
        }
        for(size_t osc=0;osc<3;++osc){pendingWavetableOptInState_[osc].store(false);pendingNativeWavetableControl_[osc].store(false);pendingOscillatorType_[osc].store(-1);pendingSourceType_[osc].store(false);pendingClassicShape_[osc].store(false);pendingClassicWidth_[osc].store(false);pendingClassicDual_[osc].store(false);}
        pendingWavetableFMMode_.store(false);
        for(auto& pending:pendingClassicFollow_)pending.store(false);
        pendingFilterOffset_.store(false);
        syncOscillatorTypes(false);
        syncClassicControls(false);
        syncMonoSwitch();
        syncWavetableControls(false);
        syncSourceLayouts(false);
        syncLfoWaveforms();
        last_.fill(std::numeric_limits<float>::quiet_NaN());
        lastTempo_=-1;
        pendingBrowserRow_.store(-1);pendingBrowserDelta_.store(0);
        committedProgram_.store(std::clamp(getInt(kBrowserCurrentIndex),0,presetCount()-1),std::memory_order_release);
        browserCategory_=getInt(kBrowserCategoryIndex);browserPage_=getInt(kBrowserPageIndex);
        browserRowsDirty_.exchange(false,std::memory_order_acq_rel);refreshBrowser();
    }
    void process(mpc::ProcessContext& ctx) override {
        if(ctx.numOutputs<2)return;
        processChoiceCommands();
        processBrowser();
        refreshTIMatrixReadbacks();
        for(size_t osc=0;osc<3;++osc)if(pendingWavetableChoice_[osc].exchange(false))rememberWavetableChoice(osc);
        const unsigned explicitTypeEdits=syncOscillatorTypes(true);
        const bool sourceChanged=syncSourceModes() || explicitTypeEdits!=0;
        syncClassicControls(true);
        for(size_t osc=0;osc<2;++osc)if(pendingClassicFollow_[osc].exchange(false)) {
            if(std::abs(get(kClassicKeyFollowParameters[osc])-32)<=1.00005f)publishParameter(kClassicKeyFollowParameters[osc],32);
            publishParameter(kClassicKeyFollowOverrideParameters[osc],1);
        }
        std::array<bool,3> selectedTables{};bool changed=syncFilterOffset() || sourceChanged;
        for(size_t osc=0;osc<3;++osc) {
            selectedTables[osc]=pendingWavetableSelection_[osc].exchange(false);changed=changed || selectedTables[osc];
            if(selectedTables[osc] && !(explicitTypeEdits&(1u<<osc)) &&
                sourceTypes_[osc]<2 && nativeOscillatorType(osc)<2)activateOscillatorType(osc,2);
        }
        syncOscillatorTypes(false);
        changed=syncWavetableControls(true) || changed;
        const auto arpEdit=arpStepEditSequence_.load(std::memory_order_acquire);
        const auto matrixEdit=tiMatrixEditSequence_.load(std::memory_order_acquire);
        for(const int i:kPatchParameters) {
            normalized_[size_t(i)]=getNormalised(i);
            changed=changed || normalized_[size_t(i)]!=last_[size_t(i)];
        }
        if(changed)std::atomic_thread_fence(std::memory_order_acquire);
        if(changed && !(arpEdit&1u) && arpEdit==arpStepEditSequence_.load(std::memory_order_relaxed) &&
           !(matrixEdit&1u) && matrixEdit==tiMatrixEditSequence_.load(std::memory_order_relaxed)) {
            visualDirty_.store(true,std::memory_order_release);
            for(const int i:kPatchParameters)snapshot_[size_t(i)]=param(i).toPlain(normalized_[size_t(i)]);
            for(const int i:kArpStepParameters)if(std::isfinite(last_[size_t(i)]) && normalized_[size_t(i)]!=last_[size_t(i)]) {
                publishParameter(kArpPatternIndex,0);snapshot_[kArpPatternIndex]=0;normalized_[kArpPatternIndex]=getNormalised(kArpPatternIndex);break;
            }
            // Keep the ordinary AMP editor linked to imported TI2 raw controls.
            // Display times use the importer's approximate scale; audible TI2
            // stages continue to use their retained raw control bytes.
            if(snapshot_[kTI2AmplitudeIndex]>=.5f)for(size_t stage=0;stage<4;++stage) {
                const int normal=kAmpParameters[stage],raw=kRawAmpParameters[stage];
                const bool n=std::isfinite(last_[size_t(normal)]) && normalized_[size_t(normal)]!=last_[size_t(normal)];
                const bool r=std::isfinite(last_[size_t(raw)]) && normalized_[size_t(raw)]!=last_[size_t(raw)];
                // The active DSP already uses raw bytes when both views change.
                if(n||r) {
                    const double byte=(n&&!r)?envelopeByte(snapshot_[size_t(normal)],stage):
                        std::clamp(std::round(double(snapshot_[size_t(raw)])),0.0,127.0);
                    const double displayed=stage==2?byte/1.27:std::exp2(14*byte/127)-1;
                    publishParameter(raw,float(byte));publishParameter(normal,float(displayed));
                    normalized_[size_t(raw)]=getNormalised(raw);normalized_[size_t(normal)]=getNormalised(normal);
                    snapshot_[size_t(raw)]=get(raw);snapshot_[size_t(normal)]=get(normal);
                }
            }
            if(snapshot_[kTI2FilterEnvelopeIndex]>=.5f)for(size_t stage=0;stage<4;++stage) {
                const int normal=kFilterEnvParameters[stage],raw=kRawFilterEnvParameters[stage];
                const bool n=std::isfinite(last_[size_t(normal)])&&normalized_[size_t(normal)]!=last_[size_t(normal)];
                const bool r=std::isfinite(last_[size_t(raw)])&&normalized_[size_t(raw)]!=last_[size_t(raw)];
                if(n||r) {
                    const double byte=(n&&!r)?envelopeByte(snapshot_[size_t(normal)],stage):
                        std::clamp(std::round(double(snapshot_[size_t(raw)])),0.,127.);
                    const double displayed=stage==2?byte/1.27:std::exp2(14*byte/127)-1;
                    publishParameter(raw,float(byte));publishParameter(normal,float(displayed));
                    for(const int parameter:{normal,raw}) {normalized_[size_t(parameter)]=getNormalised(parameter);snapshot_[size_t(parameter)]=get(parameter);}
                }
            }
            const auto patch=makePatch(snapshot_,envelopeReady_);
            const auto displayPatch=virion_filter_ui::settled(patch,visualRate_.load(),filtersReady_);
            for(size_t f=0;f<2;++f) {
                publishParameter(kFilterAvailableParameters[f],(virion::analogFilterMode(f?displayPatch.filter2Mode:displayPatch.filter1Mode)&&!filtersReady_)?0.f:1.f);
                publishParameter(kFilterCutoffParameters[f],float(f?displayPatch.cutoff2Hz:displayPatch.cutoffHz));
                publishParameter(kFilterQParameters[f],float(f?displayPatch.resonance2Q:displayPatch.resonanceQ));
            }
            publishParameter(kFilterGraphOffsetIndex,float(displayPatch.filter2OffsetSemitones));
            int status=0;
            bool missingNative=false;
            for(size_t osc=0;osc<3;++osc)if((osc<2 || patch.oscillator3Level>0) && getBool(kOscillatorNativeRequiredParameters[osc])) {
                const int type=nativeOscillatorType(osc);
                if(type>=1) {
                    missingNative=missingNative || !oscillatorsReady_ ||
                        (type>=2 && !nativeWaveAvailable_[patch.wavetableIds[osc]]) ||
                        (type>=4 && (!oscillatorVisualTables_ || !oscillatorVisualTables_->hasGrain)) ||
                        (type==1 && patch.hyperSync[osc] && (!oscillatorVisualTables_ || !oscillatorVisualTables_->hasPitchWarp));
                }
            }
            nativeResourcesMissing_.store(missingNative,std::memory_order_relaxed);
            unsigned sourceMask=0;
            for(size_t osc=0;osc<3;++osc)if(getBool(kOscillatorNativeRequiredParameters[osc]) && nativeOscillatorType(osc)>=2)sourceMask|=1u<<osc;
            const auto uses=[&](virion::Waveform wave){return patch.oscillator1==wave || patch.oscillator2==wave || (patch.oscillator3Level>0 && patch.oscillator3==wave);};
            if((patch.ti2Amplitude || patch.ti2FilterEnvelope) && !envelopeReady_)status=1;
            else if(uses(virion::Waveform::wavetable) && !wavesReady_ && !oscillatorsReady_)status=2;
            else if(!classicReady_ && !oscillatorsReady_ &&
                ((patch.oscillator1==virion::Waveform::classic&&patch.classicWaveIds[0]>=2)||
                 (patch.oscillator2==virion::Waveform::classic&&patch.classicWaveIds[1]>=2)||
                 (patch.oscillator3Level>0&&patch.oscillator3==virion::Waveform::classic&&patch.classicWaveIds[2]>=2)))status=3;
            else if(patch.arpeggiator.mode!=virion::ArpMode::off && patch.arpeggiator.pattern && !arpReady_)status=4;
            else if(missingNative)status=5;
            audioPatch_=patch;
            audioSettings_.patchStatus=status;
            audioSettings_.sourceMask=sourceMask;
            audioPatchKnown_=audioPatchPending_=true;
            last_=normalized_;
            for(size_t step=0;step<kArpStepParameters.size();++step)processedArpNormals_[step].store(normalized_[size_t(kArpStepParameters[step])],std::memory_order_release);
        }
        for(size_t i=0;i<softControllerPending_.size();++i) {
            audioSettings_.controllers[i]=softControllers_[i].load(std::memory_order_acquire);
            const int pending=softControllerPending_[i].exchange(-1,std::memory_order_acq_rel);
            audioSettings_.pendingControllers[i]=pending;
            if(pending>=0)softControllers_[i].store(pending,std::memory_order_release);
        }
        audioSettings_.bpm=ctx.transport.tempoValid?ctx.transport.bpm:120;
        audioSettings_.playing=ctx.transport.playing;
        audioSettings_.width=snapshot_[8]*.01;
        audioSettings_.master=getInt(kMasterVolumeIndex);
        if(audioSettings_.bpm!=lastTempo_) {
            lastTempo_=audioSettings_.bpm;
            visualTempo_.store(lastTempo_);
            visualRevision_.fetch_add(1,std::memory_order_acq_rel);
            visualDirty_.store(true,std::memory_order_release);
        }
        if(threadedAudio_)processThreadedAudio(ctx,*threadedAudio_);
        else {
            applyRenderSettings(audioSettings_,audioPatchPending_?&audioPatch_:nullptr,false,0);
            audioPatchPending_=false;
            renderAudio(ctx.outputs[0],ctx.outputs[1],ctx.numFrames,ctx.midi,ctx.numMidiEvents,audioSettings_,true);
        }
        const int status=resourceStatus_.load(std::memory_order_acquire);
        if(status!=getInt(kResourceStatusIndex))publishParameter(kResourceStatusIndex,float(status));
        for(auto& pending:pendingWavetableOptInState_)pending.store(false);
    }
    bool nativeOscillatorsReady() const {return oscillatorsReady_;}
    bool choiceRestoreInProgress()const {return choiceRestoreDepth_.load(std::memory_order_acquire)!=0;}
    class ChoiceRestoreScope {
    public:
        explicit ChoiceRestoreScope(Virion& plugin):plugin_(plugin){plugin_.beginChoiceRestore();}
        ~ChoiceRestoreScope(){plugin_.endChoiceRestore();}
        ChoiceRestoreScope(const ChoiceRestoreScope&)=delete;
        ChoiceRestoreScope& operator=(const ChoiceRestoreScope&)=delete;
    private:
        Virion& plugin_;
    };
    int uiPage()const {
        // SDK setters write values_ before invoking parameterChanged. Use the
        // committed shadow so bindings do not see a new page before its epoch.
        const float normal=visualObserved_[size_t(kUIPageIndex)].load(std::memory_order_acquire);
        return std::isfinite(normal)?std::clamp(int(std::lround(std::clamp(normal,0.f,1.f)*float(kUIPageGraphMasks.size()-1))),0,int(kUIPageGraphMasks.size()-1)):0;
    }
    int uiQLinkTarget(int index)const {
        if(nativeTabs_)return -1;
        const auto found=std::find(kUIQLinkParameters.begin(),kUIQLinkParameters.end(),index);
        if(found==kUIQLinkParameters.end())return -1;
        return qLinkTargetAt(uiPage(),size_t(found-kUIQLinkParameters.begin()));
    }
    static int arpVelocityKnobStep(int index) {
        const int first=kArpVelocityKnobParameters.front();
        return index>=first && index<=kArpVelocityKnobParameters.back()?index-first:-1;
    }
    static int matrixQLinkSlot(int index) {
        const int first=kMatrixQLinks.front();
        return index>=first && index<=kMatrixQLinks.back()?index-first:-1;
    }
    int matrixQLinkTarget(size_t slot) const {
        return kMatrixQLinkTargets[getBool(kMatrixNativeView)?1:0][slot];
    }
    bool setMatrixQLink(int index,float normal) {
        const int slot=matrixQLinkSlot(index);
        if(slot<0)return false;
        if(!std::isfinite(normal) || choiceRestoreInProgress() || hostProxyEcho(index))return true;
        const int target=matrixQLinkTarget(size_t(slot));
        if(getNormalised(target)!=normal) {
            setNormalised(target,normal);
            queueHostUpdate(target);
        }
        return true;
    }
    float hostParameterValue(int index) const {
        if(index==kSettingsHealthIndex)return visualObserved_[size_t(index)].load(std::memory_order_acquire);
        const int matrix=matrixQLinkSlot(index);
        if(matrix>=0)return getNormalised(matrixQLinkTarget(size_t(matrix)));
        const int step=arpVelocityKnobStep(index);
        if(step>=0)return param(index).toNormalised(float(arpVelocityKnobValue(size_t(step))));
        return index>=0 && index<kParamCount?getNormalised(index):0.f;
    }
    bool setArpVelocityKnob(int index,float normal) {
        const int step=arpVelocityKnobStep(index);
        if(step<0)return false;
        if(!std::isfinite(normal) || choiceRestoreInProgress() ||
           (publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
            publishingProxyIndex_.load(std::memory_order_relaxed)==index) ||
           choiceCommandGate_.test_and_set(std::memory_order_acquire))return true;
        const size_t offset=3*size_t(step);
        const int velocity=kArpStepParameters[offset+1],enabled=kArpStepParameters[offset+2];
        const int detent=int(param(index).toPlain(std::clamp(normal,0.f,1.f)));
        const bool clearOffVelocity=detent<0 && getInt(velocity)!=0;
        if(!choiceRestoreInProgress() && (detent!=arpVelocityKnobValue(size_t(step)) || clearOffVelocity)) {
            // Guard the patch snapshot while sending the two canonical edits.
            // Disable first when going to OFF, enable last when leaving OFF.
            arpStepEditSequence_.fetch_add(1,std::memory_order_acq_rel);
            std::atomic_thread_fence(std::memory_order_release);
            if(detent<0)publishParameter(enabled,0);
            publishParameter(velocity,float(std::max(0,detent)));
            if(detent>=0)publishParameter(enabled,1);
            arpStepEditSequence_.fetch_add(1,std::memory_order_release);
        }
        choiceCommandGate_.clear(std::memory_order_release);
        return true;
    }
    VstIntPtr setArpVelocityKnobText(int index,const char* text) {
        if(arpVelocityKnobStep(index)<0)return -1;
        if(!text)return 0;
        if(std::strcmp(text,"OFF")==0)return setArpVelocityKnob(index,0.f);
        char* end=nullptr;
        const float value=std::strtof(text,&end);
        if(end==text || *end || !std::isfinite(value) || value<0 || value>127)return 0;
        return setArpVelocityKnob(index,param(index).toNormalised(value));
    }
    bool setSharedKnob(int index,float normal) {
        const int slot=sharedKnobSlot(index);
        if(slot<0)return false;
        // Display-only handles and synchronous readback echoes never enter
        // the SDK setter. In particular an old echo cannot edit the new mode.
        if(!std::isfinite(normal) ||
           (publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
            publishingProxyIndex_.load(std::memory_order_relaxed)==index))return true;
        const int target=sharedKnobInputTarget(index);
        if(target<0)return true;
        const auto& parameter=param(target);
        normal=std::clamp(normal,0.f,1.f);
        const float next=parameter.kind==mpc::Param::Kind::Float?normal:parameter.toNormalised(parameter.toPlain(normal));
        if(next!=getNormalised(target) && target==sharedKnobInputTarget(index)) {
            setNormalised(target,next);
            queueHostUpdate(target);
        }
        return true;
    }
    bool setSoftKnob(int index,float normal,uint64_t expectedGeneration=0,int expectedTarget=-1) {
        using namespace virion_ti_soft;
        const int slot=nativeTabs_?forHandle(index):-1;
        if(slot<0)return false;
        if(index!=knob(slot) || !std::isfinite(normal) || choiceRestoreInProgress() ||
           getBool(kUIBrowserOpenIndex) || stateLoadPending_.load(std::memory_order_acquire) ||
           (publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
            publishingProxyIndex_.load(std::memory_order_relaxed)==index) ||
           choiceCommandGate_.test_and_set(std::memory_order_acquire))return true;
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        const int target=softSoundTarget(slot);
        const auto& edit=softArmed_[slot];
        if(!choiceRestoreInProgress() && (!expectedGeneration ||
           (expectedGeneration==generation && expectedTarget==target)) &&
           edit.generation.load(std::memory_order_acquire)==generation && edit.target.load(std::memory_order_relaxed)==target) {
            normal=std::clamp(normal,0.f,1.f);
            if (target <= modWheel) {
                const auto controller = size_t(modWheel - target);
                softControllerPending_[controller].store(int(std::lround(normal*127)),std::memory_order_release);
            }
            else if(target>=0) {
                const auto& parameter=param(target);
                // Original Classic Wave Select has 64 discrete single-cycle
                // indices. The regular Classic editor can still morph them.
                if(target==kClassicDualParameters[0] || target==kClassicDualParameters[1])
                    normal=std::round(normal*63.f)/63.f;
                const auto next = parameter.toNormalised(parameter.toPlain(normal));
                if (next != getNormalised(target)) {
                    if (target == kTISoftTransposeIndex) setSoftTranspose(parameter.toPlain(next));
                    else {
                        setNormalised(target,next);
                        queueHostUpdate(target);
                    }
                }
            }
        }
        choiceCommandGate_.clear(std::memory_order_release);
        return true;
    }
    VstIntPtr setSoftKnobText(int index,const char* text) {
        using namespace virion_ti_soft;
        const int slot=nativeTabs_?forHandle(index):-1;
        if(slot<0)return -1;
        if(index!=knob(slot) || !text)return 0;
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        const int target=softSoundTarget(slot);
        if(target==unavailable)return 0;
        char* end=nullptr;
        const float plain=std::strtof(text,&end);
        if(end==text || !std::isfinite(plain))return 0;
        const float normal=target<=modWheel?plain/127.f:
            target==kTISoftTransposeIndex?param(target).toNormalised(plain+64):
            (target==kClassicDualParameters[0] || target==kClassicDualParameters[1])?
                (plain-1.f)/63.f:param(target).toNormalised(plain);
        setSoftKnob(index,normal,generation,target);
        return 1;
    }
    bool softKnobName(int index,std::string& out)const {
        using namespace virion_ti_soft;
        const int slot=nativeTabs_?forHandle(index):-1;
        if(slot<0 || index!=knob(slot))return false;
        formatSoftKnobCaption(slot,out);
        return true;
    }
    VstIntPtr setMasterVolumeText(const char* text) {
        if(!text)return 0;
        char* end=nullptr;
        const double db=std::strtod(text,&end);
        if(end==text || std::isnan(db) || db==std::numeric_limits<double>::infinity())return 0;
        int setting=0;
        if(db>=kMasterVolumeMinimumDb) {
            const double position=db<=0 ?
                kMasterVolumeUnity-(kMasterVolumeUnity-1)*db/kMasterVolumeMinimumDb :
                kMasterVolumeUnity+(kMasterVolumeMaximum-kMasterVolumeUnity)*std::min(db,kMasterVolumeMaximumDb)/kMasterVolumeMaximumDb;
            setting=int(std::lround(position));
        }
        set(kMasterVolumeIndex,float(setting));
        return 1;
    }
    VstIntPtr setSharedKnobText(int index,const char* text) {
        if(sharedKnobSlot(index)<0)return -1;
        const int target=sharedKnobInputTarget(index);
        if(target<0 || !text)return 0;
        char* end=nullptr;
        const float plain=std::strtof(text,&end);
        if(end==text || !std::isfinite(plain))return 0;
        float normal=param(target).toNormalised(plain);
        const auto& binding=kSharedKnobs[size_t(sharedKnobSlot(index))];
        if(target==binding.wave) {
            if(sharedKnobMode(binding)%2) {
                if(plain>=50 && plain<=100)normal=(plain-50)*.02f;
            } else if(plain>=1 && plain<=64)normal=(plain-1)/63;
        }
        if(target!=sharedKnobInputTarget(index))return 0;
        setSharedKnob(index,normal);
        return 1;
    }
    bool sharedKnobName(int index,std::string& name)const {
        const int slot=sharedKnobSlot(index);
        if(slot<0)return false;
        const auto& binding=kSharedKnobs[size_t(slot)];
        if(index!=binding.knob)return false;
        const int mode=sharedKnobMode(binding);
        const int caption=sharedKnobCaption(binding,mode);
        name=param(binding.caption).choices[size_t(caption)];
        if(name.empty())name=caption?"SHAPE":param(index).name;
        return true;
    }
    void setProgram(int program) {applyFactoryProgram(program,false);}
    int currentProgram()const {return committedProgram_.load(std::memory_order_acquire);}
    bool usesFactoryPresetFiles()const {return factoryPresetFiles_;}
    bool engineThreadRequested()const {return getBool(kEngineThreadIndex);}
    size_t engineWorkerCountRequested()const {
        return size_t(1u<<std::clamp(getInt(kEngineWorkerCountIndex),0,2));
    }
    int presetCount()const {return int(presetLibrary_.entries.size());}
    std::string presetName(int program)const {
        return factoryPresetFiles_?VirionPresetLibrary::hostName(presetLibrary_.entries[size_t(program)]):programName(program);
    }
    std::string filePresetTitle(int program)const {
        if(size_t(program)>=VirionPresetLibrary::factoryCount)return presetName(program);
        // Match the name stored in the portable factory preset's <preset> field.
        const auto& name=presetLibrary_.entries[size_t(program)].name;
        const auto start=name.find_first_not_of(' ',6);
        return start==std::string::npos?std::string{}:name.substr(start);
    }
    const std::vector<uint8_t>& savePresetState() {
        const auto& chunk=internalSaveState();
        const auto settings=projectStateRecords(chunk.data(),chunk.size());
        if(!settings || !hasProjectRecords(*settings))return chunk;
        omitProjectRecords(chunk.data(),chunk.size(),*settings,presetState_);
        return presetState_;
    }
    bool internalLoadState(const uint8_t* data,size_t size,bool project=true) {
        // Portable factory files point to an immutable slot in the two EDM
        // banks. Project chunks continue to contain the user's full state.
        if(data && size>=16 && std::memcmp(data,"MPCP",4)==0 &&
           ((stateWord(data+8)==0 && stateWord(data+12)==12) || (size>=20 && std::memcmp(data+16,"VRFP",4)==0))) {
            if(size!=28 || stateWord(data+4)!=2 || stateWord(data+8)!=0 || stateWord(data+12)!=12 ||
               std::memcmp(data+16,"VRFP",4)!=0 || stateWord(data+20)!=1)return false;
            const uint32_t program=stateWord(data+24);
            if(program>=VirionPresetLibrary::factoryCount)return false;
            return applyFactoryProgram(int(program),false);
        }
        const auto settings=projectStateRecords(data,size);
        if(!settings)return false;
        std::vector<uint8_t> preset;
        if(!project && hasProjectRecords(*settings)) {
            // Strip project settings before the SDK writes any live values.
            omitProjectRecords(data,size,*settings,preset);
            data=preset.data();
            size=preset.size();
        }
        ChoiceRestoreScope scope(*this);
        const int browserCategory=getInt(kBrowserCategoryIndex),browserPage=getInt(kBrowserPageIndex);
        const float priorKeyMode=getNormalised(kKeyModeIndex);
        setNormalised(kKeyModeIndex,0);
        // Chunks from before the selection markers leave those IDs absent.
        std::array<float,3> priorChoices{};
        for(size_t osc=0;osc<3;++osc) {
            const int index=kWavetableChosenParameters[osc];
            priorChoices[osc]=getNormalised(index);
            setNormalised(index,0);
        }
        // Older project chunks contain none of the grouped matrix controls.
        // Defaults here also prevent an old preset from inheriting live routes.
        std::array<float,kModulationMatrixParameters.size()> priorMatrix{};
        for(size_t i=0;i<priorMatrix.size();++i) {
            const int index=kModulationMatrixParameters[i];
            const auto& control=param(index);
            priorMatrix[i]=getNormalised(index);
            const float initial=control.toNormalised(control.def);
            if(!sameNormal(priorMatrix[i],initial))setNormalised(index,initial);
        }
        std::array<float,kLfoWaveBindings.size()> priorLfoExtras{};
        for(size_t lfo=0;lfo<kLfoWaveBindings.size();++lfo) {
            const int extra=kLfoWaveBindings[lfo].extra;
            priorLfoExtras[lfo]=getNormalised(extra);
            setNormalised(extra,0);
        }
        const float previousTIMatrixEnabled = getNormalised(kTIRawMatrixEnabledIndex);
        setNormalised(kTIRawMatrixEnabledIndex,0);
        tiMatrixInputsRestored_=false;
        savedSharedChoiceOpen_=false;
        savedSharedChoiceOwner_=-1;
        savedSharedChoiceCursor_=0;
        tiMatrixRestoreThread_.store(std::this_thread::get_id(),std::memory_order_release);
        const bool restored=mpc::Plugin::internalLoadState(data,size);
        if(restored && project) {
            for(size_t i=0;i<kProjectSettings.size();++i)
                if(!(*settings)[i].begin)publishParameter(kProjectSettings[i],param(kProjectSettings[i]).def);
        } else if(restored) {
            // An older preset can also carry a pending category choice in its UI extension.
            publishParameter(kBrowserCategoryIndex,float(browserCategory));
            publishParameter(kBrowserPageIndex,float(browserPage));
        }
        tiMatrixRestoreThread_.store(std::thread::id{},std::memory_order_release);
        if(restored)refreshTIMatrix(std::clamp(getInt(kBrowserCurrentIndex),0,presetCount()-1),tiMatrixInputsRestored_);
        else setNormalised(kTIRawMatrixEnabledIndex,previousTIMatrixEnabled);
        for(size_t osc=0;osc<3;++osc)
            if(restored)pendingWavetableChoice_[osc].store(false);
            else setNormalised(kWavetableChosenParameters[osc],priorChoices[osc]);
        for(size_t i=0;i<priorMatrix.size();++i) {
            const int index=kModulationMatrixParameters[i];
            if(sameNormal(getNormalised(index),priorMatrix[i]))continue;
            if(restored)queueHostUpdate(index);
            else setNormalised(index,priorMatrix[i]);
        }
        if(!restored)for(size_t lfo=0;lfo<kLfoWaveBindings.size();++lfo)
            setNormalised(kLfoWaveBindings[lfo].extra,priorLfoExtras[lfo]);
        if(!restored)setNormalised(kKeyModeIndex,priorKeyMode);
        syncMonoSwitch();
        syncLfoWaveforms();
        if(restored && savedSharedChoiceOpen_ && savedSharedChoiceOwner_>=0 &&
           savedSharedChoiceOwner_<int(kChoicePanelBindings.size()))
            openSharedChoice(savedSharedChoiceOwner_,savedSharedChoiceCursor_);
        return restored;
    }
    void saveExtraState(std::vector<uint8_t>& out) override {
        out.clear();const auto edits=displaySourceEdits();if(!edits.any())return;
        // The SDK serializes ordinary parameters before this hook. Preserve
        // pending UI intent as optional canonical diffs, without applying it to
        // live audio. Old/empty extras retain their existing meaning. As with
        // the SDK itself, an old bulk load must reach its normal reset before
        // an immediate re-save can distinguish restored aliases from new edits.
        std::array<float,kParamCount> original{},projected{},projectedNormals{};
        std::array<bool,kParamCount> touched{};
        for(int index=0;index<kParamCount;++index){original[size_t(index)]=getNormalised(index);projected[size_t(index)]=param(index).toPlain(original[size_t(index)]);}
        projectDisplayEdits(projected,edits,&touched,&projectedNormals);
        std::vector<std::pair<int,float>> differences;
        for(int index=0;index<kParamCount;++index)if(touched[size_t(index)] && canonicalExtraTarget(index)) {
            const float normal=projectedNormals[size_t(index)];
            if(std::isfinite(normal) && normal>=0 && normal<=1 && normal!=original[size_t(index)])differences.emplace_back(index,normal);
        }
        if(differences.empty())return;
        const auto put32=[&](uint32_t value){for(unsigned shift=0;shift<32;shift+=8)out.push_back(uint8_t(value>>shift));};
        out.insert(out.end(),{'V','U','I','D'});put32(1);put32(uint32_t(differences.size()));
        for(const auto& change:differences) {
            const auto& id=param(change.first).id;
            out.push_back(uint8_t(id.size()));out.push_back(uint8_t(id.size()>>8));
            out.insert(out.end(),id.begin(),id.end());uint32_t bits;std::memcpy(&bits,&change.second,sizeof(bits));put32(bits);
        }
    }
    void loadExtraState(const uint8_t* data,size_t size) override {
        if(!data || size<12 || std::memcmp(data,"VUID",4)!=0)return;
        size_t position=4;
        const auto read32=[&](uint32_t& value) {
            if(position+4>size)return false;value=0;
            for(unsigned shift=0;shift<32;shift+=8)value|=uint32_t(data[position++])<<shift;
            return true;
        };
        uint32_t version,count;if(!read32(version) || version!=1 || !read32(count) || count>uint32_t(kParamCount))return;
        std::array<bool,kParamCount> seen{};
        std::vector<std::pair<int,float>> changes;changes.reserve(count);
        for(uint32_t entry=0;entry<count;++entry) {
            if(position+2>size)return;
            const size_t length=size_t(data[position])|(size_t(data[position+1])<<8);position+=2;
            if(!length || length>255 || position+length+4>size)return;
            const std::string id(reinterpret_cast<const char*>(data+position),length);position+=length;
            int index=-1;for(int candidate=0;candidate<kParamCount;++candidate)if(param(candidate).id==id){index=candidate;break;}
            uint32_t bits;if(!read32(bits))return;float normal;std::memcpy(&normal,&bits,sizeof(normal));
            if(index<0 || !canonicalExtraTarget(index) || seen[size_t(index)] || !std::isfinite(normal) || normal<0 || normal>1)return;
            seen[size_t(index)]=true;changes.emplace_back(index,normal);
        }
        if(position!=size)return;
        // Validate the entire extension before applying any input atomics.
        // Standard SDK reset later reconciles caches and audio; retain no
        // restore flags or deferred payload that could contaminate old chunks.
        for(const auto& change:changes) {
            visualObserved_[size_t(change.first)].store(change.second,std::memory_order_release);
            values_[size_t(change.first)]->store(change.second,std::memory_order_relaxed);
            const int panel=kChoicePanelForControl[size_t(change.first)];
            if(panel>=0 && change.first==kChoicePanelBindings[size_t(panel)].open && change.second<.5f)
                releaseMatrixChoice(panel);
            queueHostUpdate(change.first);
        }
        if(!changes.empty()) {
            visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualRevision_.fetch_add(1,std::memory_order_acq_rel);
            visualDirty_.store(true,std::memory_order_release);
        }
    }
#ifdef VIRION_ADAPTER_TEST
    const virion::Patch& audiblePatch() const {return engine_.patch();}
    unsigned audiblePatchComplexity() const {return engine_.patchComplexity();}
    float previewSoftKnobNormal(int slot)const {return softKnobNormal(softSoundTarget(slot));}
    bool previewSoftKnobEnabled(int slot)const {return softSoundTarget(slot)!=virion_ti_soft::unavailable;}
    virion_native_graph::TableSource previewTableReference(unsigned id) const {return tableSource(id,false);}
    size_t activeVoices() const {return activeRenderNotes();}
    unsigned sourcePhaseRoutingMask() const {return engine_.sourcePhaseRoutingMask();}
    void setParameterObserver(void (*observer)(int)) {parameterObserver_=observer;}
    bool choiceCommandsPending()const {return pendingChoiceCommandsAny_.load(std::memory_order_acquire);}
#endif
    bool formatValue(int index,float plain,std::string& out) override {
        if(index==kSettingsHealthIndex) {
            constexpr std::array<const char*,4> labels{{"Ready","Engine late","Engine late / Voice stolen","Voice stolen"}};
            out=labels[size_t(param(index).toPlain(hostParameterValue(index)))];
            return true;
        }
        if(index==kPatchComplexityIndex) {char text[32];std::snprintf(text,sizeof(text),"x%.2f",double(plain));out=text;return true;}
        if(index==kPatchCapacityIndex) {char text[40];std::snprintf(text,sizeof(text),"%.1f%% reference capacity",double(plain));out=text;return true;}
        if(index==kPatchFxIndex) {out="Global FX: "+std::to_string(int(std::lround(plain)))+" enabled";return true;}
        if(index==kPatchNoteLimitIndex) {out="Note limit: "+std::to_string(int(std::lround(plain)))+" / "+
            std::to_string(virion::Engine::maxPolyphonicNotes*voiceBanksActive_.load(std::memory_order_acquire));return true;}
        if(index==kMasterVolumeIndex) {
            const int setting=int(std::lround(plain));
            if(setting==0)out="-inf";
            else if(setting==kMasterVolumeUnity)out="0";
            else {
                char text[16];
                std::snprintf(text,sizeof(text),"%+.1f",masterVolumeDb(setting));
                out=text;
            }
            return true;
        }
        if(index==kSharedChoiceTitle) {
            const int panel=std::isfinite(plain)?int(std::clamp(plain,0.f,255.f))-1:-1;
            out=panel>=0 && panel<int(kChoicePanelBindings.size())?
                param(kChoicePanelBindings[size_t(panel)].target).name:"";
            return true;
        }
        if(isSharedChoiceRow(index)) {
            out.clear();
            if(!std::isfinite(plain) || plain<1.f || plain>65535.f)return true;
            const int token=int(plain)-1;
            const auto panel=size_t(token/256);
            if(panel>=kChoicePanelBindings.size())return true;
            const auto option=size_t((token%256)/2);
            const auto& labels=param(kChoicePanelBindings[panel].cursor).choices;
            if(option<labels.size()) {
                if(token%2)out="> ";
                out+=labels[option];
            }
            return true;
        }
        if(index==kSharedChoicePage) {
            out=plain>0?"Page "+std::to_string(int(plain)):"";
            return true;
        }
        const int matrix=matrixQLinkSlot(index);
        if(matrix>=0) {
            const int target=matrixQLinkTarget(size_t(matrix));
            const float value=get(target);
            if(!formatValue(target,value,out))out=param(target).display(value);
            return true;
        }
        if(nativeTabs_ && softKnobDisplay(index,out))return true;
        if (isTIMatrixOptionRow(index)) {
            out.clear();
            const auto& sources=param(kMatrixChoiceControls[kTIFirstMatrixChoiceGroup].cursor).choices;
            const auto& destinations=param(kMatrixChoiceControls[kTIFirstMatrixChoiceGroup+1].cursor).choices;
            if (!(plain>=1 && plain<=2*(sources.size()+destinations.size()))) return true;
            const int token=int(plain)-1;
            const size_t ordinal=size_t(token/2);
            if (token%2) out="> ";
            out+=ordinal<sources.size()?sources[ordinal]:destinations[ordinal-sources.size()];
            return true;
        }
        const auto matrixField=virion_ti_matrix::addresses[size_t(index)].field;
        if(matrixField==virion_ti_matrix::Field::sourceLabel || matrixField==virion_ti_matrix::Field::destinationLabel) {
            const auto code=unsigned(std::clamp(int(std::lround(plain)),0,255));
            const bool source=matrixField==virion_ti_matrix::Field::sourceLabel;
            if(code>=virion_ti_matrix::nativeLabelBase) {
                const auto route=kTIMatrixNativeRoutes.front();
                const auto& names=param(source?route.source:route.destination).choices;
                const auto native=code-virion_ti_matrix::nativeLabelBase;
                if(native<names.size()){out=names[native];return true;}
            }
            out=source?virion::virusMatrixSourceLabel(code):virion::virusMatrixDestinationLabel(code);
            return true;
        }
        const int arpStep=arpVelocityKnobStep(index);
        if(arpStep>=0) {
            const int detent=arpVelocityKnobValue(size_t(arpStep));
            out=detent<0?"OFF":std::to_string(detent);
            return true;
        }
        const int shared=sharedKnobSlot(index);
        if(shared>=0) {
            const auto& binding=kSharedKnobs[size_t(shared)];
            if(index==binding.caption)return false;
            const int target=binding.modes[size_t(sharedKnobMode(binding)/2)].target;
            out.clear();
            if(target>=0) {
                out=displayText(target);
                if(!param(target).unit.empty())out+=' '+param(target).unit;
            }
            return true;
        }
        if(index==kVisualFrameIndex){out="0.1.23";return true;}
        const auto& id=param(index).id;
        for(const int follow:kClassicKeyFollowParameters)if(index==follow) {
            const double displayed=plain;
            out=std::abs(displayed-32)<=1.00005?"Norm":std::to_string(int(std::lround(displayed)));
            return true;
        }
        for(size_t osc=0;osc<3;++osc)if(index==kClassicDualParameters[osc]) {
            if(get(kClassicUIShapeParameters[osc])<50) {
                const double position=std::clamp(double(plain)*63,0.0,63.0);const int wave=int(position);
                const int blend=int(std::lround((position-wave)*100));
                out=blend>0&&blend<100?std::to_string(wave+1)+" / "+std::to_string(std::min(wave+2,64))+" "+std::to_string(blend)+"%":
                    std::to_string(wave+1+(blend==100))+(wave+(blend==100)==0?" Sine":wave+(blend==100)==1?" Triangle":" Spectral");
            } else {
                char text[32];std::snprintf(text,sizeof(text),"%.1f%%",50+plain*50);out=text;
            }
            return true;
        }
        if(index==kBrowserCurrentIndex){out=presetName(std::clamp(int(std::lround(plain)),0,presetCount()-1));return true;}
        if(index==kBrowserCountIndex){out=std::to_string(filteredPrograms().size())+" matches / page "+std::to_string(getInt(kBrowserPageIndex)+1);return true;}
        if(index==kBrowserStatusIndex){out="256 EDM / "+std::to_string(presetLibrary_.userCount)+" user / drive: Virion/";if(presetLibrary_.rejectedFiles)out+=" / rejected files: "+std::to_string(presetLibrary_.rejectedFiles);return true;}
        for(const int row:kBrowserRows)if(index==row){const int program=int(std::lround(plain))-1;out=program>=0 && program<presetCount()?presetName(program):"";return true;}
        if(id=="resource.status") {
            if(resourceStatus_.load(std::memory_order_relaxed)==5 && nativeResourcesMissing_.load(std::memory_order_relaxed)){out="MISSING NATIVE OSCILLATOR TABLES";return true;}
            static constexpr const char* names[]{"READY","MISSING ENVELOPE TABLES","MISSING WAVETABLE LIBRARY","MISSING CLASSIC WAVE LIBRARY","MISSING ARP PATTERN LIBRARY","PATCH RESOURCE ERROR"};
            out=names[resourceStatus_.load(std::memory_order_relaxed)];return true;
        }
        if((id=="oscillator1" || id=="oscillator2" || id=="oscillator3") &&
           ((std::lround(plain)==4 && !wavesReady_ && !oscillatorsReady_) || (std::lround(plain)==5 && !classicReady_ && !oscillatorsReady_))) {
            out=std::lround(plain)==4?"WT: load library":"Classic: load library";return true;
        }
        if(id=="arpeggiator.pattern" && plain>=.5f && !arpReady_) {
            out="Load pattern library";return true;
        }
        if(id=="ti2Amplitude" && plain>=.5f && !envelopeReady_) {
            out="Load envelope tables";return true;
        }
        return false;
    }
    static uint8_t envelopeByte(double displayValue,size_t stage) {
        const double value=std::max(0.,displayValue);
        const double raw=stage==2?value*1.27:std::log2(value+1)*127/14;
        return uint8_t(std::clamp(std::round(raw),0.,127.));
    }
    static virion::Patch makePatch(const std::array<float,kParamCount>& values,bool envelopeTablesReady=false) {
        const auto read=[&](int i){return double(values[size_t(i)]);};
        virion::Patch patch;applyNative(patch,read);
        if(envelopeTablesReady) {
            // Patches that stored the recovered mode already carry the active
            // bytes. Convert the regular ADSR values for older portable patches
            // without changing their stored fields or public parameter IDs.
            constexpr std::array<size_t,4> offsets{{0,1,2,4}};
            for(size_t stage=0;stage<offsets.size();++stage) {
                const size_t raw=offsets[stage];
                if(!patch.ti2Amplitude)patch.ti2AmplitudeControls[raw]=envelopeByte(read(kAmpParameters[stage]),stage);
                if(!patch.ti2FilterEnvelope)patch.ti2FilterEnvelopeControls[raw]=envelopeByte(read(kFilterEnvParameters[stage]),stage);
            }
            patch.ti2Amplitude=patch.ti2FilterEnvelope=true;
        }
        patch.cutoffHz*=std::exp2((read(1)-50)*.08);
        patch.cutoff2Hz*=std::exp2((read(1)-50)*.08);
        patch.resonanceQ+=(read(2)-50)*.10;
        patch.resonance2Q+=(read(2)-50)*.10;
        const double movement=std::exp2((read(3)-50)*.04);
        for(auto& lfo:patch.lfos){lfo.rateHz*=movement;lfo.beatsPerCycle/=movement;}
        patch.effects.drive+=read(4)*.12;
        patch.effects.distortionMix=std::max(patch.effects.distortionMix,read(4)*.007);
        patch.amplitude.attack*=std::exp2((read(5)-50)*.10);
        patch.amplitude.release*=std::exp2((read(6)-50)*.10);
        if(patch.ti2Amplitude) {
            patch.ti2AmplitudeControls[0]=uint8_t(std::clamp(std::round(patch.ti2AmplitudeControls[0]+(read(5)-50)*1.27),0.0,127.0));
            patch.ti2AmplitudeControls[4]=uint8_t(std::clamp(std::round(patch.ti2AmplitudeControls[4]+(read(6)-50)*1.27),0.0,127.0));
        }
        patch.effects.delayMix=std::max(patch.effects.delayMix,read(7)*.0035);
        patch.effects.reverbMix=std::max(patch.effects.reverbMix,read(7)*.005);
        if(patch.filterCutoffLink)patch.cutoff2Hz=patch.cutoffHz*std::exp2(patch.filter2OffsetSemitones/12);
        return patch;
    }
    bool ready()const{return ready_.load(std::memory_order_acquire);}
    bool visualsReady()const{return !visualDirty_.load(std::memory_order_acquire) && visualTransferState_.load(std::memory_order_acquire)==0 && visualFrameEpoch_.load(std::memory_order_acquire)==visualEpoch_.load(std::memory_order_acquire) && visualPublishedRevision_.load(std::memory_order_acquire)==visualRevision_.load(std::memory_order_acquire);}
    static constexpr size_t visualHostUpdateBudget=64;
    static constexpr bool visualPointNeedsHostNotification(size_t point) {
        return point<virion_native_graph::pointCount;
    }
#ifdef VIRION_ADAPTER_TEST
    uint64_t hostUpdateScanCount()const{return hostUpdateScanCount_.load(std::memory_order_acquire);}
    uint64_t browserRefreshCount()const{return browserRefreshCount_.load(std::memory_order_acquire);}
    size_t presetValueStorage()const {
        return sizeof(programDefaults_)+compactPrograms_.capacity()*sizeof(CompactProgram)+programOverrides_.capacity()*sizeof(float);
    }
    size_t presetLibraryStorageEstimate()const {
        size_t bytes=presetValueStorage()+programs_.capacity()*sizeof(mpc::Program)+
            presetLibrary_.entries.capacity()*sizeof(VirionPresetEntry)+presetLibrary_.userDirectory.capacity()+1;
        for(const auto& group:presetLibrary_.categories)bytes+=group.capacity()*sizeof(int);
        for(const auto& entry:presetLibrary_.entries)bytes+=entry.name.capacity()+1;
        for(const auto& program:programs_)bytes+=program.name.capacity()+1+program.plainValues.capacity()*sizeof(float);
        return bytes;
    }
    void queueTestHostUpdate(int index){queueHostUpdate(index);}
    bool uiProxyMirrorsReady()const {
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        for(size_t slot=0;slot<kUIQLinkParameters.size();++slot)
            if(proxyMirrorGeneration_[slot].load(std::memory_order_acquire)!=generation || proxyMirrorTarget_[slot].load(std::memory_order_relaxed)!=uiQLinkTarget(kUIQLinkParameters[slot]))return false;
        return true;
    }
    uint64_t visualWorkerTick()const{return visualWorkerTicks_.load(std::memory_order_acquire);}
    uint64_t visualComputeCount()const{return visualComputeCount_.load(std::memory_order_acquire);}
    uint64_t visualFilterEvaluations(size_t filter)const{return visualFilterEvaluations_.at(filter).load(std::memory_order_acquire);}
    uint64_t visualFilterConfigurations(size_t filter)const{return visualFilterConfigurations_.at(filter).load(std::memory_order_acquire);}
    bool visualFramePending()const{return visualTransferState_.load(std::memory_order_acquire)==1;}
#endif
private:
    static_assert([] {
        std::array<bool,kNativeMpcParameterLimit> assigned{};
        for(const int alias:kNativeMpcParameterAliases) {
            if(alias<0)continue;
            if(alias>=kNativeMpcParameterLimit || assigned[size_t(alias)])return false;
            assigned[size_t(alias)]=true;
        }
        return true;
    }(),"native MPC parameter aliases must be distinct host indices");
    inline static constexpr auto kCanonicalNativeMpcParameters=[] {
        std::array<int,kNativeMpcParameterLimit> result{};
        for(int index=0;index<kNativeMpcParameterLimit;++index)result[size_t(index)]=index;
        for(size_t offset=0;offset<kNativeMpcParameterAliases.size();++offset) {
            const int alias=kNativeMpcParameterAliases[offset];
            if(alias>=0)result[size_t(alias)]=kNativeMpcParameterLimit+int(offset);
        }
        return result;
    }();
    struct StateRecord { size_t begin=0,end=0; };
    // Keep the retired NEON and shared-filter values in existing project records.
    inline static constexpr std::array<int,8> kProjectSettings{
        kMasterVolumeIndex,kEngineThreadIndex,kNeonVoiceBatchingIndex,kSharedUnisonFilterIndex,kAdaptivePolyphonyIndex,
        kBrowserCategoryIndex,kBrowserPageIndex,kEngineWorkerCountIndex};
    using ProjectStateRecords=std::array<StateRecord,kProjectSettings.size()>;
    static uint32_t stateWord(const uint8_t* bytes) {
        return uint32_t(bytes[0]) | uint32_t(bytes[1])<<8 | uint32_t(bytes[2])<<16 | uint32_t(bytes[3])<<24;
    }
    std::optional<ProjectStateRecords> projectStateRecords(const uint8_t* data,size_t size) const {
        if(!data || size<12 || std::memcmp(data,"MPCP",4)!=0)return std::nullopt;
        const size_t valueBytes=stateWord(data+4)>=2?8:4;
        std::array<std::string_view,kProjectSettings.size()> ids;
        for(size_t i=0;i<ids.size();++i)ids[i]=param(kProjectSettings[i]).id;
        ProjectStateRecords settings{};
        size_t offset=12;
        for(uint32_t n=stateWord(data+8);n>0;--n) {
            if(offset>=size)return std::nullopt;
            const size_t start=offset;
            const size_t length=data[offset++];
            if(length+valueBytes>size-offset)return std::nullopt;
            const std::string_view id(reinterpret_cast<const char*>(data+offset),length);
            offset+=length+valueBytes;
            const auto match=std::find(ids.begin(),ids.end(),id);
            if(match==ids.end())continue;
            auto& record=settings[size_t(match-ids.begin())];
            if(record.begin)return std::nullopt;
            record={start,offset};
        }
        return settings;
    }
    static bool hasProjectRecords(const ProjectStateRecords& records) {
        return std::any_of(records.begin(),records.end(),[](StateRecord record){return record.begin!=0;});
    }
    static void omitProjectRecords(const uint8_t* data,size_t size,ProjectStateRecords records,std::vector<uint8_t>& out) {
        std::sort(records.begin(),records.end(),[](StateRecord a,StateRecord b){return a.begin<b.begin;});
        out.clear();
        size_t begin=0;
        uint32_t remaining=stateWord(data+8);
        for(const auto record:records) {
            if(!record.begin)continue;
            out.insert(out.end(),data+begin,data+record.begin);
            begin=record.end;
            --remaining;
        }
        out.insert(out.end(),data+begin,data+size);
        for(size_t i=0;i<4;++i)out[8+i]=uint8_t(remaining>>(8*i));
    }
    static bool sameNormal(float left,float right) {
        // Preserve the stored float exactly, including the sign of zero.
        return std::memcmp(&left,&right,sizeof(left))==0;
    }
    void beginChoiceRestore() {
        uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
        choiceRestoreDepth_.fetch_add(1,std::memory_order_acq_rel);
        // Only the SDK's UI-thread bulk entry waits. The audio path below
        // attempts this gate once and keeps rendering if restoration owns it.
        while(choiceCommandGate_.test_and_set(std::memory_order_acquire))std::this_thread::yield();
        closeSharedChoice();
        closeMatrixChoice();
        nativeGraphDemand_.store(0,std::memory_order_release);
        pendingPresetHeader_.store(-1,std::memory_order_release);
        visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
    }
    void endChoiceRestore() {
        uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
        for(auto& command:pendingChoiceCommands_)command.store(0,std::memory_order_release);
        pendingChoiceCommandsAny_.store(false,std::memory_order_release);
        visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
        choiceCommandGate_.clear(std::memory_order_release);
        if(choiceRestoreDepth_.fetch_sub(1,std::memory_order_acq_rel)==1) {
            refreshTIMatrixOptionRows();
            syncSharedKnobs(!nativeTabs_);
        }
    }
    bool applyFactoryProgram(int program,bool fromAudio) {
        if(program<0 || program>=int(compactPrograms_.size()))return false;
        if(fromAudio) {
            if(choiceRestoreInProgress() || choiceCommandGate_.test_and_set(std::memory_order_acquire))return false;
            if(choiceRestoreInProgress()){choiceCommandGate_.clear(std::memory_order_release);return false;}
            choiceRestoreDepth_.fetch_add(1,std::memory_order_acq_rel);
            uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
            closeSharedChoice();
            closeMatrixChoice();
            nativeGraphDemand_.store(0,std::memory_order_release);
            visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
        } else beginChoiceRestore();
        const bool loading=loadingBrowser_.exchange(true,std::memory_order_acq_rel);
        // Publish the skin's preset and visible controls immediately. The
        // native host's own preset header is notified separately after browsing.
        const bool localRefresh=fromAudio && (nativeTabs_ || uiPage()==0);
        const bool programChanged=currentProgram()!=program;
        const auto& values=compactPrograms_[size_t(program)];
        size_t overrideIndex=values.firstOverride;
        for(size_t slot=0;slot<kFactoryProgramParameters.size();++slot) {
            const int index=kFactoryProgramParameters[slot];
            const bool overridden=(values.mask[slot/64]>>(slot%64))&1u;
            const float normal=overridden?programOverrides_[overrideIndex++]:programDefaults_[slot];
            // A preset default still clears a prior edit or a different preset's value.
            if(!sameNormal(getNormalised(index),normal)) {
                setNormalised(index,normal);
                if(localRefresh && (nativeTabs_?kMainOverviewReadbacks:kMainPresetReadbacks)[size_t(index)])
                    queueHostUpdate(index);
            }
        }
        if(fromAudio) {
            stateLoadPending_.store(false,std::memory_order_release);
            reset();
            // Preserve the display update for programmatic browser requests
            // from a different page, where different controls may be visible.
            if(!localRefresh)browserDisplayDirty_.store(true,std::memory_order_release);
        } else {
            syncLfoWaveforms();
            syncMonoSwitch();
            stateLoadPending_.store(true,std::memory_order_release);
        }
        committedProgram_.store(program,std::memory_order_release);
        refreshTIMatrix(program,false);
        presetVisualRevision_.fetch_add(1,std::memory_order_acq_rel);
        if(fromAudio && nativeTabs_ && programChanged)pendingPresetHeader_.store(program,std::memory_order_release);
        loadingBrowser_.store(loading,std::memory_order_release);
        endChoiceRestore();return true;
    }
    inline static constexpr auto kMatrixQLinkForTarget=[] {
        std::array<int,kParamCount> result{};
        for(auto& link:result)link=-1;
        for(const auto& targets:kMatrixQLinkTargets)
            for(size_t slot=0;slot<targets.size();++slot)result[size_t(targets[slot])]=int(slot);
        return result;
    }();
    void queueHostUpdate(int index) {
        if(index<0 || index>=kParamCount)return;
        const int slot=kMatrixQLinkForTarget[size_t(index)];
        if(slot>=0 && index==matrixQLinkTarget(size_t(slot))) {
            const int link=kMatrixQLinks[size_t(slot)];
            if(hostParameter(link)>=0) {
                pendingHostUpdates_[size_t(link)].store(true,std::memory_order_release);
                pendingHostUpdatesAny_.store(true,std::memory_order_release);
            }
        }
        if(hostParameter(index)<0)return;
        pendingHostUpdates_[size_t(index)].store(true,std::memory_order_release);
        pendingHostUpdatesAny_.store(true,std::memory_order_release);
    }
    int arpVelocityKnobValue(size_t step) const {
        const size_t offset=3*step;
        return getBool(kArpStepParameters[offset+2])?getInt(kArpStepParameters[offset+1]):-1;
    }
    int qLinkTargetAt(int page,size_t slot)const {
        const int target=kUIPageQLinkTargets[size_t(page)][slot];
        return target>=0 && target<kParamCount && kQLinkSafeParameters[size_t(target)]?target:-1;
    }
    void syncQLinkProxies() {
        // Native tabs already assign their hardware Q-Links directly.
        if(nativeTabs_)return;
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        const int page=uiPage();
        for(size_t slot=0;slot<kUIQLinkParameters.size();++slot) {
            const int index=kUIQLinkParameters[slot];
            const int target=qLinkTargetAt(page,slot);
            const float value=target>=0?getNormalised(target):0;
            const float normal=std::isfinite(value)?std::clamp(value,0.f,1.f):0;
            if(generation!=uiBindingGeneration_.load(std::memory_order_acquire) || choiceRestoreInProgress())return;
            const float stored=getNormalised(index);
            const float observed=visualObserved_[size_t(index)].exchange(normal,std::memory_order_acq_rel);
            values_[size_t(index)]->store(normal,std::memory_order_relaxed);
            proxyMirrorTarget_[slot].store(target,std::memory_order_relaxed);
            proxyMirrorGeneration_[slot].store(generation,std::memory_order_release);
            if(stored!=normal || observed!=normal)queueHostUpdate(index);
        }
    }
    const virion::VirusPerformance& softPerformance()const {
        static const virion::VirusPerformance empty{};
        const auto index=size_t(currentProgram());
        return index<presetLibrary_.entries.size()?presetLibrary_.entries[index].performance:empty;
    }
    virion::VirusSoftKnob softAssignment(int slot) const {
        if (getBool(kTIRawMatrixEnabledIndex)) return {
            std::uint8_t(getInt(kTISoftNameParameters[size_t(slot)])),
            std::uint8_t(getInt(kTISoftDestinationParameters[size_t(slot)]))};
        return softPerformance().softKnobs[size_t(slot)];
    }
    // Zero means no matrix destination. A negative result means the
    // controller has several distinct active destinations.
    int softKnobMatrixDestination(unsigned destination)const {
        using namespace virion_ti_soft;
        const auto& performance=softPerformance();
        const bool rawMatrix=getBool(kTIRawMatrixEnabledIndex);
        const auto sourceAt=[&](size_t row) {
            return rawMatrix?getInt(kTIRawMatrixSlots[row].source):int(performance.matrix[row].source);
        };
        const auto destinationAt=[&](size_t row,size_t leg) {
            return rawMatrix?getInt(kTIRawMatrixSlots[row].destinations[leg]):int(performance.matrix[row].legs[leg].destination);
        };
        const int amountLeg=matrixAmountLeg(destination);
        if(amountLeg>=0) {
            const size_t row=size_t(amountLeg/3),leg=size_t(amountLeg%3);
            return sourceAt(row)?destinationAt(row,leg):0;
        }
        const int source=int(matrixControllerSource(destination));
        if(!source)return 0;
        int selected=0;
        for(size_t row=0;row<performance.matrix.size();++row) {
            if(sourceAt(row)!=source)continue;
            for(size_t leg=0;leg<performance.matrix[row].legs.size();++leg) {
                const int amount=rawMatrix?getInt(kTIRawMatrixSlots[row].amounts[leg]):
                    int(performance.matrix[row].legs[leg].amount)-64;
                const int target=destinationAt(row,leg);
                if(!amount || !target)continue;
                if(selected && selected!=target)return -1;
                selected=target;
            }
        }
        return selected;
    }
    virion_ti_soft::Caption softEffectCaption(virion_ti_soft::MixEffect effect)const {
        using namespace virion_ti_soft;
        const unsigned base=32*unsigned(effect);
        switch(effect) {
        case MixEffect::chorus: {
            const unsigned type=unsigned(getInt(kTISoftChorusTypeIndex));
            return {type?kTISoftChorusTypeNames[type]:"Chorus",type==1 || type==2?" Chorus":"",base+type};
        }
        case MixEffect::delay: {
            const unsigned type=unsigned(getInt(kTISoftDelayTypeIndex));
            if(type)return {kTISoftDelayTypeNames[type]," Delay",base+24+type};
            const unsigned mode=unsigned(getInt(kTIDelayModeIndex));
            return {mode?kTISoftDelayModeNames[mode]:"Delay",mode>1?" Delay":"",base+mode};
        }
        case MixEffect::reverb: {
            const unsigned type=unsigned(getInt(kTISoftReverbTypeIndex));
            return {kTISoftReverbTypeNames[type]," Reverb",base+type};
        }
        case MixEffect::phaser: return {"Phaser","",base};
        case MixEffect::filterBank: {
            const unsigned type=unsigned(getInt(kTISoftFilterBankTypeIndex));
            return {type?kTISoftFilterBankTypeNames[type]:"Filter Bank","",base+type};
        }
        case MixEffect::distortion: {
            const unsigned type=unsigned(getInt(kTISoftDistortionTypeIndex));
            return {type?kTISoftDistortionTypeNames[type]:"Distortion",type?" Distortion":"",base+type};
        }
        case MixEffect::none: return {};
        }
        return {};
    }
    virion_ti_soft::Caption resolveSoftKnobCaption(virion::VirusSoftKnob assignment)const {
        using namespace virion_ti_soft;
        const auto& names=virion::virus_performance_detail::softKnobNames;
        if(!assignment.destination)return {"Off"};
        const auto* fallback=virion::virusSoftKnobLabel(assignment);
        const std::string_view name=assignment.name<names.size()?names[assignment.name]:"";
        const bool contextual=!assignment.name || name.empty();
        if(!contextual && name!="Chorus" && name!="Delay" && name!="Reverb" && name!="Phaser")
            return {fallback};
        const auto direct=directMixEffect(assignment.destination);
        const int route=direct==MixEffect::none?softKnobMatrixDestination(assignment.destination):0;
        const auto effect=route>0?matrixMixEffect(unsigned(route)):direct;
        // Common effect-family captions still follow the selected effect type.
        const bool effectFamily=(name=="Chorus" && effect==MixEffect::chorus) ||
            (name=="Delay" && effect==MixEffect::delay) || (name=="Reverb" && effect==MixEffect::reverb) ||
            (name=="Phaser" && effect==MixEffect::phaser);
        if((contextual || effectFamily) && effect!=MixEffect::none)return softEffectCaption(effect);
        if(!contextual)return {fallback};
        if(route>0)return {virion::virusMatrixDestinationLabel(unsigned(route)),"",256+unsigned(route)};
        if(route<0)return {"Multiple Routes","",384};
        return {virion::virusSoftKnobDestinationLabel(assignment.destination)};
    }
    void formatSoftKnobCaption(int slot,std::string& out)const {
        const auto label=resolveSoftKnobCaption(softAssignment(slot));
        out=label.name;
        out+=label.suffix;
    }
    int softSoundTarget(int slot)const {
        using namespace virion_ti_soft;
        const unsigned code=softAssignment(slot).destination;
        if(!code || code>=kTISoftSoundTargets.size())return unavailable;
        if(code==15)return modWheel-14;
        // A controller assignment is valid even when the current preset
        // has no matrix destination for it. The value still follows MIDI.
        if (matrixControllerSource(code)) return modWheel - (code == 64 ? 13 : int(code) - 1);
        if(code==32 || code==36) {
            const size_t oscillator=code==32?0:1;
            const int algorithm=nativeOscillatorType(oscillator);
            if(algorithm>=2)return kWavetableIdParameters[oscillator];
            if(algorithm==0)return get(kClassicUIShapeParameters[oscillator])<50?
                kClassicDualParameters[oscillator]:kClassicWaveParameters[oscillator];
            return unavailable;
        }
        if(code==33 || code==37) {
            const size_t oscillator=code==33?0:1;
            const int algorithm=nativeOscillatorType(oscillator);
            return algorithm<int(kTISoftPulseWidthTargets[oscillator].size())?
                kTISoftPulseWidthTargets[oscillator][size_t(algorithm)]:unavailable;
        }
        if(code==35 || code==40) {
            const size_t oscillator=code==35?0:1;
            return nativeOscillatorType(oscillator)==0?kClassicKeyFollowParameters[oscillator]:unavailable;
        }
        if((code==39 || code==65) &&
           (nativeOscillatorType(1)!=0 || getInt(kTISoftClassicFMModeIndex)>3))return unavailable;
        const bool expanded=getBool(kTIExpandedFXIndex);
        const bool hasSelectedModule=getBool(kTIRawMatrixEnabledIndex) &&
            virion::Effects::tiLegacyModuleForSoftDestination(code);
        if(expandedOnly(code) && !expanded && !hasSelectedModule)return unavailable;
        const int delayType=getInt(kTISoftDelayTypeIndex);
        const int reverbMode=getInt(kTIReverbModeIndex);
        if(code==28 && (getBool(kTIDelaySyncIndex) || (expanded && delayType==1)))return unavailable;
        const bool delay=(code>=27 && code<=31) || code==84;
        const bool reverb=(code>=100 && code<=103) || code==118;
        if(expanded && ((delay && delayType==0 && getInt(kTIDelayModeIndex)==0) ||
                        (reverb && reverbMode==0) || (code==103 && reverbMode<2) ||
                        (code>=22 && code<=26 && getInt(kTISoftChorusTypeIndex)==0) ||
                        (code==127 && getInt(kTISoftFilterBankTypeIndex)==0)))return unavailable;
        if(code==26 && getInt(kTISoftChorusTypeIndex)==4)return kTISoftChorusBalanceIndex;
        if((code==88 || code==127) && getInt(kTISoftFilterBankTypeIndex)==0)return unavailable;
        if(code==88) {
            if(!expanded && !hasSelectedModule)return unavailable;
            const int type=getInt(kTISoftFilterBankTypeIndex);
            return kTISoftFilterBankFrequencyTargets[size_t(type>=5?1:type)];
        }
        const int route=matrixAmountLeg(code);
        if(route>=0 && getBool(kTIRawMatrixEnabledIndex))
            return kTIRawMatrixSlots[size_t(route/3)].amounts[size_t(route%3)];
        if(code>=121 && code<=126) {
            const size_t oscillator=(code-121)%2;
            const int algorithm=nativeOscillatorType(oscillator);
            if((code<123 && algorithm<4) ||
               (code>=123 && code<125 && algorithm!=5 && algorithm!=7) ||
               (code>=125 && algorithm<2))return unavailable;
        }
        return kTISoftSoundTargets[code];
    }
    void setSoftTranspose(float raw) {
        const float current = get(kTISoftTransposeIndex);
        float minimum = -current, maximum = 127 - current;
        for (const auto index : kTISoftTransposeParameters) {
            const auto& parameter = param(index);
            minimum = std::max(minimum,std::ceil(parameter.toPlain(0)-get(index)));
            maximum = std::min(maximum,std::floor(parameter.toPlain(1)-get(index)));
        }
        const float delta = std::clamp(raw-current,minimum,maximum);
        if (delta == 0) return;
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_acq_rel);
        for (const auto index : kTISoftTransposeParameters) {
            set(index,get(index)+delta);
            queueHostUpdate(index);
        }
        set(kTISoftTransposeIndex,current+delta);
        queueHostUpdate(kTISoftTransposeIndex);
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_release);
    }
    void applySoftController(size_t index, int value) {
        forEachRenderBank([&](virion::Engine& bank) {
            if(index==13)bank.aftertouch(value/127.0);
            else if(index==14)bank.midiController(7,value/127.0);
            else bank.midiController(virion::tiMatrixControllers[index],value/127.0);
        });
    }
    float softKnobNormal(int target)const {
        if (target <= virion_ti_soft::modWheel)
            return softControllers_[size_t(virion_ti_soft::modWheel-target)].load(std::memory_order_acquire)/127.f;
        return target>=0?getNormalised(target):0.f;
    }
    float softReadoutToken(int slot,int target,float normal)const {
        const unsigned code=softAssignment(slot).destination;
        if(target==virion_ti_soft::unavailable)return code?1.f/1024.f:0.f;
        unsigned label=code+2;
        if(code==32 || code==36) {
            const size_t osc=code==32?0:1;
            if(target==kWavetableIdParameters[osc])label+=128;
            else if(target==kClassicWaveParameters[osc])label+=256;
        } else if(code==33 || code==37) {
            const auto& targets=kTISoftPulseWidthTargets[code==33?0:1];
            if(target==targets[1])label+=128;
            else if(target==targets[3])label+=256;
        } else if(code==26 && target==kTISoftChorusBalanceIndex) {
            label+=128;
        } else if(code==88) {
            for(size_t type=2;type<kTISoftFilterBankFrequencyTargets.size();++type)
                if(target==kTISoftFilterBankFrequencyTargets[type])label+=128*unsigned(type-1);
        }
        // Disjoint normalized ranges force a new display string when the
        // target's units or availability change at an equal dial position.
        return (float(2*label)+normal)/1024.f;
    }
    bool softKnobDisplay(int index,std::string& out) {
        using namespace virion_ti_soft;
        const int slot=forHandle(index);
        if(slot<0 || index==enabled(slot))return false;
        const auto assignment=softAssignment(slot);
        if(index==caption(slot)) {
            formatSoftKnobCaption(slot,out);
            return true;
        }
        const int target=softSoundTarget(slot);
        if(target<=modWheel)out=std::to_string(softControllers_[size_t(modWheel-target)].load(std::memory_order_acquire));
        else if(target==kTISoftTransposeIndex)out=std::to_string(getInt(target)-64)+" st";
        else if(target<0)out=assignment.destination?"Unavailable":"";
        else {
            out=displayText(target);
            if(!param(target).unit.empty())out+=' '+param(target).unit;
        }
        return true;
    }
    void syncSoftKnobs() {
        using namespace virion_ti_soft;
        if(!nativeTabs_ || choiceRestoreInProgress())return;
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        for(int slot=0;slot<count;++slot) {
            const int target=softSoundTarget(slot);
            const float normal=softKnobNormal(target);
            if(choiceRestoreInProgress() || generation!=uiBindingGeneration_.load(std::memory_order_acquire))return;
            writeChoiceUI(knob(slot),normal);
            const auto assignment=softAssignment(slot);
            const unsigned label=assignment.destination?unsigned(assignment.destination)*128+assignment.name:0;
            // The native UI caches display strings at each normalized value.
            // Include the effect type or matrix route so an assignment-only
            // edit refreshes the caption at the same dial position.
            writeChoiceUI(caption(slot),float(label*512+resolveSoftKnobCaption(assignment).variant)/8388608.f);
            writeChoiceUI(readout(slot),softReadoutToken(slot,target,normal));
            writeChoiceUI(enabled(slot),target==unavailable?0.f:1.f);
            // A target can change availability without a preset change.
            const auto& edit=softArmed_[slot];
            if(edit.generation.load(std::memory_order_acquire)!=generation ||
               edit.target.load(std::memory_order_relaxed)!=target)queueHostUpdate(readout(slot));
        }
    }
    void armSoftKnob(int index,float delivered,uint64_t generation) {
        using namespace virion_ti_soft;
        if(!nativeTabs_ || choiceRestoreInProgress() || generation!=uiBindingGeneration_.load(std::memory_order_acquire))return;
        const int slot=forHandle(index);
        if(slot<0 || index!=readout(slot))return;
        const int target=softSoundTarget(slot);
        if(delivered!=softReadoutToken(slot,target,softKnobNormal(target)))return;
        auto& edit=softArmed_[slot];
        edit.target.store(target,std::memory_order_relaxed);
        edit.generation.store(generation,std::memory_order_release);
    }
    static int sharedKnobSlot(int index) {
        return index>=0 && index<kParamCount?kSharedKnobSlots[size_t(index)]:-1;
    }
    int sharedKnobInputTarget(int index)const {
        const size_t slot=size_t(sharedKnobSlot(index));
        const auto& binding=kSharedKnobs[slot];
        if(index!=binding.knob || choiceRestoreInProgress())return -1;
        const int mode=sharedKnobMode(binding);
        return sharedKnobMirrors_[slot].load(std::memory_order_acquire)==mode?binding.modes[size_t(mode/2)].target:-1;
    }
    int sharedKnobMode(const SharedKnobBinding& binding)const {
        const int selection=getInt(binding.selector);
        const bool pulse=binding.modes[size_t(selection)].target==binding.wave && binding.shape>=0 && get(binding.shape)>=50;
        return 2*selection+int(pulse);
    }
    static int sharedKnobCaption(const SharedKnobBinding& binding,int mode) {
        return mode%2?binding.pulseCaption:binding.modes[size_t(mode/2)].caption;
    }
    static float sharedKnobReadout(int mode,int target,float normal) {
        // Distinct ranges force the host to refresh the text when a new mode
        // has the same dial position and a different value or unit.
        return target>=0?(1.f+2*mode+normal)/32.f:0.f;
    }
    void syncSharedKnob(size_t slot,uint64_t generation,bool notify) {
        const auto& binding=kSharedKnobs[slot];
        const int mode=sharedKnobMode(binding);
        const int target=binding.modes[size_t(mode/2)].target;
        const float normal=target>=0?getNormalised(target):0;
        if(choiceRestoreInProgress() || generation!=uiBindingGeneration_.load(std::memory_order_acquire) ||
           mode!=sharedKnobMode(binding))return;
        const auto mirror=[&](int index,float value) {
            // Bulk state can overwrite the SDK value without changing what
            // the host last saw. Keep the projected value in a separate shadow.
            const float stored=getNormalised(index);
            const float previous=visualObserved_[size_t(index)].exchange(value,std::memory_order_acq_rel);
            values_[size_t(index)]->store(value,std::memory_order_relaxed);
            if(notify && (stored!=value || previous!=value))queueHostUpdate(index);
        };
        mirror(binding.knob,normal);
        mirror(binding.caption,param(binding.caption).toNormalised(float(sharedKnobCaption(binding,mode))));
        mirror(binding.readout,sharedKnobReadout(mode,target,normal));
        if(!notify)sharedKnobMirrors_[slot].store(mode,std::memory_order_release);
        else if(sharedKnobMirrors_[slot].load(std::memory_order_acquire)!=mode)queueHostUpdate(binding.readout);
    }
    void syncSharedKnobs(bool notify) {
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        for(size_t slot=0;slot<kSharedKnobs.size();++slot)
            syncSharedKnob(slot,generation,notify || (nativeTabs_ && kSharedKnobs[slot].knob==kTIMainFilter2QLinkIndex));
    }
    void armSharedKnob(int slot,int index,float delivered) {
        if(slot<0)return;
        const auto& binding=kSharedKnobs[size_t(slot)];
        if(index!=binding.readout || choiceRestoreInProgress())return;
        const int mode=sharedKnobMode(binding);
        const int target=binding.modes[size_t(mode/2)].target;
        const float normal=target>=0?getNormalised(target):0;
        if(delivered==sharedKnobReadout(mode,target,normal))sharedKnobMirrors_[size_t(slot)].store(mode,std::memory_order_release);
    }
    void writeChoiceUI(int index,float plain) {
        const float normal=param(index).toNormalised(plain);
        const float previous=visualObserved_[size_t(index)].exchange(normal,std::memory_order_acq_rel);
        values_[size_t(index)]->store(normal,std::memory_order_relaxed);
        // SDK setters store the input before parameterChanged runs. Compare
        // its observed shadow so real cursor/page edits publish once, while
        // same-value host echoes leave an existing queued update intact.
        if(previous!=normal)queueHostUpdate(index);
    }
    static bool isLfoWaveParameter(int index) {
        for(const auto& binding:kLfoWaveBindings)
            if(index==binding.basic || index==binding.extra || index==binding.editor)return true;
        return false;
    }
    template<class Write> static void setLfoWaveChoice(const LfoWaveBinding& binding,int wave,Write write) {
        if(wave<=int(virion::LfoWave::sampleHold))write(binding.basic,float(wave));
        write(binding.extra,float(std::max(0,wave-int(virion::LfoWave::sampleHold))));
    }
    void syncLfoWaveform(const LfoWaveBinding& binding) {
        const int extra=getInt(binding.extra);
        writeChoiceUI(binding.editor,float(extra?extra+int(virion::LfoWave::sampleHold):getInt(binding.basic)));
    }
    void syncLfoWaveforms() {
        for(const auto& binding:kLfoWaveBindings)syncLfoWaveform(binding);
    }
    bool editLfoWaveform(int index,float plain) {
        for(const auto& binding:kLfoWaveBindings) {
            if(index==binding.editor) {
                setLfoWaveChoice(binding,int(plain),[this](int target,float value){writeChoiceUI(target,value);});
                return true;
            }
            if(index==binding.basic || index==binding.extra) {
                const bool overrideCleared=index==binding.basic && getInt(binding.extra)!=0;
                if(overrideCleared)writeChoiceUI(binding.extra,0);
                syncLfoWaveform(binding);
                return overrideCleared;
            }
        }
        return false;
    }
    void refreshTIMatrix(int program,bool fromSavedEditor) {
        using namespace virion_ti_matrix;
        if(!fromSavedEditor) {
            const bool canonical=getBool(kTIRawMatrixEnabledIndex);
            const bool convertsLegacy=presetLibrary_.entries[size_t(program)].performance.present;
            writeChoiceUI(kMatrixNativeView,!canonical && !convertsLegacy?1.f:0.f);
            for(const int link:kMatrixQLinks)queueHostUpdate(link);
        }
        tiMatrixReadbacksDirty_.store(false,std::memory_order_release);
        if (getBool(kTIRawMatrixEnabledIndex)) {
            for (size_t row = 0; row < kTIMatrixSlots.size(); ++row) {
                const auto& controls = kTIMatrixSlots[row];
                const auto& raw = kTIRawMatrixSlots[row];
                const auto source = unsigned(getInt(raw.source));
                writeChoiceUI(controls.source.available, 1);
                writeChoiceUI(controls.source.label, float(source));
                writeChoiceUI(controls.source.input, float(originalOption(kTIMatrixSourceCodes, source)));
                for (size_t leg = 0; leg < controls.destinations.size(); ++leg) {
                    const auto destination = unsigned(getInt(raw.destinations[leg]));
                    const auto& control = controls.destinations[leg];
                    writeChoiceUI(control.available, 1);
                    writeChoiceUI(control.label, float(destination));
                    writeChoiceUI(control.input, float(originalOption(kTIMatrixDestinationCodes, destination)));
                    writeChoiceUI(controls.amounts[leg], get(raw.amounts[leg]));
                }
            }
            return;
        }
        const auto& original=presetLibrary_.entries[size_t(program)].performance;
        const auto assignments=routeAssignments(original);
        for(size_t slot=0;slot<kTIMatrixSlots.size();++slot) {
            const auto& controls=kTIMatrixSlots[slot];
            const auto& source=original.matrix[slot];
            int selectedSource=originalOption(kTIMatrixSourceCodes,source.source);
            int sourceLabel=source.source;
            if(selectedSource>=0) {
                if(fromSavedEditor)selectedSource=getInt(controls.source.input);
                else if(std::any_of(source.legs.begin(),source.legs.end(),[](const auto& leg){return leg.nativeRoute>=0;}))
                    selectedSource=0;
                int native=int(virion::ModSource::none);
                for(size_t leg=0;leg<assignments[slot].size();++leg) {
                    const int route=assignments[slot][leg];
                    if(route<0)continue;
                    const int candidate=getInt(kTIMatrixNativeRoutes[size_t(route)].source);
                    if(candidate==int(virion::ModSource::none))continue;
                    if(native==int(virion::ModSource::none))native=candidate;
                    if(source.legs[leg].nativeRoute>=0){native=candidate;break;}
                }
                if(native!=int(virion::ModSource::none)) {
                    selectedSource=sourceOption(virion::ModSource(native));
                    if(selectedSource<0)sourceLabel=nativeLabelBase+native;
                }
            }
            writeChoiceUI(controls.source.available,selectedSource>=0?1.f:0.f);
            writeChoiceUI(controls.source.label,float(sourceLabel));
            writeChoiceUI(controls.source.input,float(std::max(0,selectedSource)));
            for(size_t leg=0;leg<controls.destinations.size();++leg) {
                const auto destination=controls.destinations[leg];
                const auto& originalLeg=source.legs[leg];
                const int route=assignments[slot][leg];
                int selectedDestination=originalOption(kTIMatrixDestinationCodes,originalLeg.destination);
                int destinationLabel=originalLeg.destination;
                float amount=float(originalLeg.amount)-64;
                bool sharesSource=true;
                if(route>=0 && selectedDestination>=0) {
                    const auto& native=kTIMatrixNativeRoutes[size_t(route)];
                    const int nativeSource=getInt(native.source),nativeDestination=getInt(native.destination);
                    const float nativeAmount=get(native.amount);
                    sharesSource=nativeSource==int(virion::ModSource::none) ||
                        sourceOption(virion::ModSource(nativeSource))==selectedSource;
                    const bool configured=originalLeg.nativeRoute>=0 || nativeSource!=int(virion::ModSource::none)
                        || nativeDestination!=int(virion::ModDestination::cutoff1) || nativeAmount!=0;
                    const bool savedOff=fromSavedEditor && getInt(destination.input)==0 && nativeAmount==0
                        && nativeSource==int(virion::ModSource::none);
                    if(configured && !savedOff) {
                        selectedDestination=destinationOption(virion::ModDestination(nativeDestination));
                        if(selectedDestination<0 || !sharesSource)destinationLabel=nativeLabelBase+nativeDestination;
                        const auto mapping=selectedDestination>0
                            ?virion::virusMatrixDestination(kTIMatrixDestinationCodes[size_t(selectedDestination)])
                            :std::nullopt;
                        amount=mapping?float(nativeAmount*64/mapping->scale):nativeAmount*64/48;
                    } else if(fromSavedEditor) {
                        selectedDestination=getInt(destination.input);
                        amount=get(controls.amounts[leg]);
                    }
                }
                const bool available=selectedSource>=0 && selectedDestination>=0 && route>=0 && sharesSource;
                writeChoiceUI(destination.available,available?1.f:0.f);
                writeChoiceUI(destination.label,float(destinationLabel));
                writeChoiceUI(destination.input,float(std::max(0,selectedDestination)));
                writeChoiceUI(controls.amounts[leg],std::round(amount));
            }
        }
    }
    void refreshTIMatrixReadbacks() {
        if(!tiMatrixReadbacksDirty_.load(std::memory_order_acquire) || choiceRestoreInProgress() ||
           choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
        if(!choiceRestoreInProgress() && tiMatrixReadbacksDirty_.exchange(false,std::memory_order_acq_rel))
            refreshTIMatrix(std::clamp(getInt(kBrowserCurrentIndex),0,presetCount()-1),true);
        choiceCommandGate_.clear(std::memory_order_release);
    }
    void changeTIMatrixControl(int index,float plain) {
        using namespace virion_ti_matrix;
        const auto target=addresses[size_t(index)];
        const bool input=target.field==Field::source || target.field==Field::destination || target.field==Field::amount;
        const auto thread=std::this_thread::get_id();
        if(input && tiMatrixRestoreThread_.load(std::memory_order_acquire)==thread) {
            visualObserved_[size_t(index)].store(getNormalised(index),std::memory_order_release);
            tiMatrixInputsRestored_=true;
            return;
        }
        const auto restoreMirror=[&] {
            values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
        };
        if(!input || !std::isfinite(plain) || choiceRestoreInProgress() ||
           (publishingProxyThread_.load(std::memory_order_acquire)==thread &&
            publishingProxyIndex_.load(std::memory_order_relaxed)==index)) {
            restoreMirror();
            return;
        }
        const auto& slot=kTIMatrixSlots[target.slot];
        const bool sourceEdit=target.field==Field::source;
        const auto& control=sourceEdit?slot.source:slot.destinations[target.leg];
        const bool fromChoice=applyingChoiceThread_.load(std::memory_order_acquire)==thread &&
            applyingChoiceTarget_.load(std::memory_order_relaxed)==index;
        const bool available=getBool(control.available);
        if(!fromChoice && (!available || choiceCommandGate_.test_and_set(std::memory_order_acquire))) {
            restoreMirror();
            return;
        }
        if(!choiceRestoreInProgress()) {
            if(available) {
                const bool changed=param(index).toNormalised(plain)!=visualObserved_[size_t(index)].load(std::memory_order_acquire);
                writeChoiceUI(index,plain);
                if(changed)writeTIMatrixNative(target);
            } else restoreMirror();
            const int open=kChoiceOpenForParameter[size_t(index)];
            if(open>=0) {
                const int panel=kChoicePanelForControl[size_t(open)];
                if(!fromChoice)pendingChoiceCommands_[size_t(panel)].store(0,std::memory_order_release);
                writeChoiceUI(open,0);
                releaseMatrixChoice(panel);
            }
        } else restoreMirror();
        if(!fromChoice)choiceCommandGate_.clear(std::memory_order_release);
    }
    void writeTIMatrixNative(virion_ti_matrix::Address target) {
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_acq_rel);
        std::atomic_thread_fence(std::memory_order_release);
        projectTIMatrixRouteEdit(target,getInt(kBrowserCurrentIndex),
            [this](int index){return get(index);},
            [this](int index,float plain){publishParameter(index,plain);});
        if (getBool(kTIRawMatrixEnabledIndex)) {
            const auto& controls = kTIMatrixSlots[target.slot];
            const auto& raw = kTIRawMatrixSlots[target.slot];
            if (target.field == virion_ti_matrix::Field::source)
                writeChoiceUI(controls.source.label,get(raw.source));
            else if (target.field == virion_ti_matrix::Field::destination)
                writeChoiceUI(controls.destinations[target.leg].label,get(raw.destinations[target.leg]));
        }
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_release);
    }
    template<class Read,class Write>
    void projectTIMatrixRouteEdit(virion_ti_matrix::Address target,int program,Read read,Write write)const {
        using namespace virion_ti_matrix;
        const auto& slot=kTIMatrixSlots[target.slot];
        const bool sourceEdit=target.field==Field::source;
        const auto integer=[&](int index){return int(std::lround(read(index)));};
        if (read(kTIRawMatrixEnabledIndex) >= .5f) {
            const auto& raw = kTIRawMatrixSlots[target.slot];
            if (sourceEdit) write(raw.source, float(kTIMatrixSourceCodes[size_t(integer(slot.source.input))]));
            else {
                const auto leg = target.leg;
                write(raw.destinations[leg], float(kTIMatrixDestinationCodes[size_t(integer(slot.destinations[leg].input))]));
                write(raw.amounts[leg], read(slot.amounts[leg]));
            }
            return;
        }
        const auto programIndex=size_t(std::clamp(program,0,presetCount()-1));
        const auto assignments=routeAssignments(presetLibrary_.entries[programIndex].performance);
        const auto source=virion::virusMatrixSource(kTIMatrixSourceCodes[size_t(integer(slot.source.input))]);
        for(size_t leg=0;leg<slot.destinations.size();++leg) {
            const int route=assignments[target.slot][leg];
            const auto& destination=slot.destinations[leg];
            if(route<0 || read(destination.available)<.5f || (!sourceEdit && leg!=target.leg))continue;
            const auto& native=kTIMatrixNativeRoutes[size_t(route)];
            const auto mapping=virion::virusMatrixDestination(kTIMatrixDestinationCodes[size_t(integer(destination.input))]);
            if(mapping) {
                const bool keepAmount=sourceEdit && integer(native.destination)==int(mapping->destination)
                    && (integer(native.source)!=int(virion::ModSource::none) || read(native.amount)!=0);
                if(!keepAmount) {
                    write(native.destination,float(mapping->destination));
                    write(native.amount,float(read(slot.amounts[leg])*mapping->scale/64));
                }
                write(native.source,float(source));
            } else {
                write(native.source,float(virion::ModSource::none));
                write(native.amount,0);
            }
        }
    }
    static_assert(kChoicePanelBindings.size()<256,"shared picker row tokens must fit in sixteen bits");
    static bool isSharedChoiceRow(int index) {
        return index>=kSharedChoiceRows.front() && index<=kSharedChoiceRows.back();
    }
    static bool sharedChoiceHandle(int index) {
        return index==kSharedChoiceOpen || index==kSharedChoiceTitle || index==kSharedChoicePage || index==kSharedChoiceCount ||
               index==kSharedChoiceCursor || index==kSharedChoiceCommand || index==kSharedChoiceConfirm ||
               isSharedChoiceRow(index);
    }
    bool hostProxyEcho(int index) const {
        return publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
               publishingProxyIndex_.load(std::memory_order_relaxed)==index;
    }
    bool changeMatrixViewOrLink(int index,float plain) {
        if(index==kMatrixNativeView) {
            const auto prior=visualObserved_[size_t(index)].load(std::memory_order_acquire);
            if(hostProxyEcho(index)) {
                values_[size_t(index)]->store(prior,std::memory_order_relaxed);
                return true;
            }
            writeChoiceUI(index,plain);
            if(prior!=getNormalised(index)) {
                // This view can be serialized after its menu-open flags.
                // Bulk restore already closed the old owners at entry; a
                // saved view is not a new gesture that cancels saved menus.
                if(!choiceRestoreInProgress()) {
                    closeSharedChoice();
                    closeMatrixChoice();
                }
                for(const int link:kMatrixQLinks)queueHostUpdate(link);
            }
            return true;
        }
        if(matrixQLinkSlot(index)<0)return false;
        values_[size_t(index)]->store(0.f,std::memory_order_relaxed);
        return true;
    }
    void closeSharedChoice() {
        const int panel=sharedChoiceOwner_.exchange(-1,std::memory_order_acq_rel);
        if(panel<0)return;
        writeChoiceUI(kChoicePanelBindings[size_t(panel)].open,0);
        writeChoiceUI(kSharedChoiceOpen,0);
        for(const int index:{kSharedChoiceCursor,kSharedChoiceTitle,kSharedChoicePage,kSharedChoiceCount})
            writeChoiceUI(index,0);
        for(const int row:kSharedChoiceRows)writeChoiceUI(row,0);
    }
    void showSharedChoice(int panel,int selected) {
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const int cursor=std::clamp(selected,0,binding.count-1);
        const int page=cursor/kChoicePanelPageSize;
        writeChoiceUI(binding.cursor,float(cursor));
        writeChoiceUI(binding.page,float(page));
        writeChoiceUI(kSharedChoiceCursor,float(cursor));
        writeChoiceUI(kSharedChoicePage,float(page+1));
        writeChoiceUI(kSharedChoiceTitle,float(panel+1));
        writeChoiceUI(kSharedChoiceCount,float(std::min(kChoicePanelPageSize,binding.count-page*kChoicePanelPageSize)));
        for(int row=0;row<kChoicePanelPageSize;++row) {
            const int option=page*kChoicePanelPageSize+row;
            // Include the owner and selected bit because the MPC caches the
            // displayed label for each parameter/value pair.
            const int token=option<binding.count?1+256*panel+2*option+(option==cursor):0;
            writeChoiceUI(kSharedChoiceRows[size_t(row)],float(token));
        }
        writeChoiceUI(kSharedChoiceOpen,1);
    }
    void openSharedChoice(int panel,int restoredCursor=-1) {
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const auto address=virion_ti_matrix::addresses[size_t(binding.target)];
        if(address.field==virion_ti_matrix::Field::source ||
           address.field==virion_ti_matrix::Field::destination) {
            const auto& slot=kTIMatrixSlots[address.slot];
            const auto& control=address.field==virion_ti_matrix::Field::source?slot.source:slot.destinations[address.leg];
            if(!getBool(control.available)) {
                writeChoiceUI(binding.open,0);
                return;
            }
        }
        const int previous=sharedChoiceOwner_.exchange(panel,std::memory_order_acq_rel);
        if(previous>=0 && previous!=panel)writeChoiceUI(kChoicePanelBindings[size_t(previous)].open,0);
        const int selected=int(std::lround(getNormalised(binding.target)*(binding.valueCount-1)));
        writeChoiceUI(binding.open,1);
        showSharedChoice(panel,restoredCursor>=0?restoredCursor:(selected<binding.count?selected:0));
    }
    void applySharedChoice(int panel,int option) {
        if(option<0 || option>=kChoicePanelBindings[size_t(panel)].count)return;
        pendingChoiceCommands_[size_t(panel)].store(uint32_t(option+2),std::memory_order_release);
        pendingChoiceCommandsAny_.store(true,std::memory_order_release);
    }
    bool changeSharedChoice(int index,float plain) {
        // A full-host build retains its original per-control popups.
        if(projectedHostParameters_.empty() || hostParameter(kSharedChoiceOpen)<0)return false;
        const int panel=kChoicePanelForControl[size_t(index)];
        const int owner=sharedChoiceOwner_.load(std::memory_order_acquire);
        if(sharedChoiceHandle(index)) {
            if(tiMatrixRestoreThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
                std::isfinite(plain)) {
                if(index==kSharedChoiceOpen)savedSharedChoiceOpen_=plain>=.5f;
                else if(index==kSharedChoiceTitle)savedSharedChoiceOwner_=int(plain)-1;
                else if(index==kSharedChoiceCursor)savedSharedChoiceCursor_=int(plain);
            }
            if(hostProxyEcho(index) || choiceRestoreInProgress() || owner<0 || !std::isfinite(plain)) {
                values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                              std::memory_order_relaxed);
                return true;
            }
            const int cursor=getInt(kChoicePanelBindings[size_t(owner)].cursor);
            if(index==kSharedChoiceCursor)showSharedChoice(owner,int(plain));
            else if(index==kSharedChoiceCommand || index==kSharedChoiceConfirm) {
                values_[size_t(index)]->store(0.f,std::memory_order_relaxed);
                queueHostUpdate(index);
                if(index==kSharedChoiceConfirm)applySharedChoice(owner,cursor);
                else {
                    const int command=int(plain);
                    if(command>=1 && command<=kChoicePanelPageSize)
                        applySharedChoice(owner,cursor/kChoicePanelPageSize*kChoicePanelPageSize+command-1);
                    else if(command==11 || command==12)
                        showSharedChoice(owner,cursor+(command==11?-kChoicePanelPageSize:kChoicePanelPageSize));
                    else if(command==13) {
                        pendingChoiceCommands_[size_t(owner)].store(0,std::memory_order_release);
                        closeSharedChoice();
                    }
                }
            } else values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                                 std::memory_order_relaxed);
            return true;
        }
        if(panel>=0) {
            const auto& binding=kChoicePanelBindings[size_t(panel)];
            if(index==binding.open || index==binding.confirm) {
                if(hostProxyEcho(index)) {
                    values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                                  std::memory_order_relaxed);
                } else if(index==binding.confirm && choiceRestoreInProgress()) {
                    // Restore the toggle position without replaying its gesture.
                    visualObserved_[size_t(index)].store(getNormalised(index),std::memory_order_release);
                } else if(choiceRestoreInProgress() || loadingBrowser_)writeChoiceUI(index,0);
                else if(index==binding.confirm && panel==owner)applySharedChoice(panel,getInt(binding.cursor));
                else if(index==binding.confirm || getBool(index))openSharedChoice(panel);
                else if(panel==owner)closeSharedChoice();
                return true;
            }
            if(index==binding.cursor && panel==owner && !hostProxyEcho(index) && !choiceRestoreInProgress()) {
                showSharedChoice(panel,int(plain));
                return true;
            }
        }
        if(owner>=0 && index==kChoicePanelBindings[size_t(owner)].target && !hostProxyEcho(index))
            closeSharedChoice();
        return false;
    }
    int matrixChoiceGroup(int panel) const {
        if(panel<0)return -1;
        const int group=kMatrixChoiceGroup[size_t(panel)];
        return group>=0 && sharedMatrixChoices_[size_t(group)]?group:-1;
    }
    int matrixControlGroup(int index) const {
        for(size_t group=0;group<kMatrixChoiceControls.size();++group) {
            if(!sharedMatrixChoices_[group])continue;
            const auto& controls=kMatrixChoiceControls[group];
            if(index==controls.cursor || index==controls.page)return int(group);
        }
        return -1;
    }
    bool matrixChoiceHostMirror(int index) const {
        const int panel=kChoicePanelForControl[size_t(index)];
        return matrixControlGroup(index)>=0 || (matrixChoiceGroup(panel)>=0 && index==kChoicePanelBindings[size_t(panel)].open);
    }
    static bool isTIMatrixOptionRow(int index) {
        return index>=kTIMatrixOptionRows.front() && index<=kTIMatrixOptionRows.back();
    }
    void refreshTIMatrixOptionRows() {
        if (hostParameter(kTIMatrixOptionPick)<0) return;
        const int panel=matrixChoiceOwner_.load(std::memory_order_acquire);
        const int group=matrixChoiceGroup(panel);
        if (group<kTIFirstMatrixChoiceGroup || !getBool(kChoicePanelBindings[size_t(panel)].open)) {
            for (const int index:kTIMatrixOptionRows) writeChoiceUI(index,0);
            return;
        }
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const auto& controls=kMatrixChoiceControls[size_t(group)];
        const int start=getInt(controls.page)*kChoicePanelPageSize;
        const int cursor=getInt(controls.cursor);
        const int offset=group==kTIFirstMatrixChoiceGroup?0:int(kTIMatrixSourceCodes.size());
        for (int row=0; row<kChoicePanelPageSize; ++row) {
            const int option=start+row;
            const int token=option<binding.count?1+2*(offset+option)+(option==cursor):0;
            writeChoiceUI(kTIMatrixOptionRows[size_t(row)],float(token));
        }
    }
    void pickTIMatrixOption(int row) {
        const int panel=matrixChoiceOwner_.load(std::memory_order_acquire);
        const int group=matrixChoiceGroup(panel);
        if (group<kTIFirstMatrixChoiceGroup) return;
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        if (!getBool(binding.open)) return;
        const int option=getInt(kMatrixChoiceControls[size_t(group)].page)*kChoicePanelPageSize+row;
        if (option>=binding.count) return;
        pendingChoiceCommands_[size_t(panel)].store(uint32_t(option+2),std::memory_order_release);
        pendingChoiceCommandsAny_.store(true,std::memory_order_release);
    }
    void seedChoiceCursor(const ChoicePanelBinding& binding,ChoiceControls controls) {
        const int saved=int(std::lround(getNormalised(binding.target)*(binding.valueCount-1)));
        // Reserved TI label ordinals display as Auto and browse from Auto.
        const int cursor=saved>=0 && saved<binding.count?saved:0;
        writeChoiceUI(controls.cursor,float(cursor));writeChoiceUI(controls.page,float(cursor/kChoicePanelPageSize));
    }
    void openMatrixChoice(int panel) {
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const int previous=matrixChoiceOwner_.exchange(panel,std::memory_order_acq_rel);
        if(previous!=panel) {
            if(previous>=0)writeChoiceUI(kChoicePanelBindings[size_t(previous)].open,0);
            seedChoiceCursor(binding,kMatrixChoiceControls[size_t(matrixChoiceGroup(panel))]);
        }
        writeChoiceUI(binding.open,1);
        refreshTIMatrixOptionRows();
    }
    bool releaseMatrixChoice(int panel) {
        if (!matrixChoiceOwner_.compare_exchange_strong(panel,-1,std::memory_order_acq_rel)) return false;
        refreshTIMatrixOptionRows();
        return true;
    }
    void closeMatrixChoice() {
        const int panel=matrixChoiceOwner_.exchange(-1,std::memory_order_acq_rel);
        if(panel>=0) {
            writeChoiceUI(kChoicePanelBindings[size_t(panel)].open,0);
            refreshTIMatrixOptionRows();
        }
        if(sharedMatrixChoices_[kTIFirstMatrixChoiceGroup] && sharedMatrixChoices_[kTIFirstMatrixChoiceGroup+1])return;
        for(size_t i=0;i<kChoicePanelBindings.size();++i) {
            const int group=kMatrixChoiceGroup[i];
            const int open=kChoicePanelBindings[i].open;
            if(group>=kTIFirstMatrixChoiceGroup && !sharedMatrixChoices_[size_t(group)] && getBool(open))writeChoiceUI(open,0);
        }
    }
    void updateMatrixChoice(int group,int index,float plain) {
        const int panel=matrixChoiceOwner_.load(std::memory_order_acquire);
        if(choiceRestoreInProgress() || matrixChoiceGroup(panel)!=group || !getBool(kChoicePanelBindings[size_t(panel)].open)) {
            writeChoiceUI(index,plain);
            return;
        }
        const auto& controls=kMatrixChoiceControls[size_t(group)];
        const int count=kChoicePanelBindings[size_t(panel)].count;
        const int cursor=std::clamp(getInt(controls.cursor),0,count-1);
        if(index==controls.cursor) {
            writeChoiceUI(controls.cursor,float(cursor));
            writeChoiceUI(controls.page,float(cursor/kChoicePanelPageSize));
        } else {
            const int page=std::clamp(getInt(controls.page),0,(count-1)/kChoicePanelPageSize);
            writeChoiceUI(controls.page,float(page));
            writeChoiceUI(controls.cursor,float(std::min(count-1,page*kChoicePanelPageSize+cursor%kChoicePanelPageSize)));
        }
        refreshTIMatrixOptionRows();
    }
    void processChoiceCommands() {
        if(!pendingChoiceCommandsAny_.load(std::memory_order_acquire) || choiceRestoreInProgress() || choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
        if(!choiceRestoreInProgress() && pendingChoiceCommandsAny_.exchange(false,std::memory_order_acq_rel))for(size_t panel=0;panel<kChoicePanelBindings.size();++panel) {
            const uint32_t command=pendingChoiceCommands_[panel].exchange(0,std::memory_order_acq_rel);
            const auto& binding=kChoicePanelBindings[panel];
            if(command==1) {seedChoiceCursor(binding,{binding.cursor,binding.page});writeChoiceUI(binding.open,1);}
            else if(command>=2) {
                const int selected=std::clamp(int(command-2),0,binding.count-1);
                // Use the normal external setter so every existing alias map
                // and same-value close runs before this block's patch snapshot.
                // Only this synchronous audio-thread setter skips cancelling
                // newer queued intent. A concurrent UI touch still cancels it.
                applyingChoiceTarget_.store(binding.target,std::memory_order_relaxed);
                applyingChoiceThread_.store(std::this_thread::get_id(),std::memory_order_release);
                setNormalised(binding.target,float(selected)/float(binding.valueCount-1));
                applyingChoiceThread_.store(std::thread::id{},std::memory_order_release);
                queueHostUpdate(binding.target);
            }
        }
        choiceCommandGate_.clear(std::memory_order_release);
    }
    void publishSourceCache(size_t osc) {
        // A coherent read-only mirror for UI/state projection; the original
        // audio-owned caches and their update sites retain their semantics.
        sourceCache_[osc].store(uint32_t(sourceTypes_[osc])|(uint32_t(sourceShapes_[osc])<<8)|(uint32_t(sourceModes_[osc])<<16),std::memory_order_release);
    }
    static bool canonicalExtraTarget(int index) {
        if(isLfoWaveParameter(index))return true;
        if(virion_ti_matrix::nativeInputs[size_t(index)])return true;
        for(const auto& binding:kChoicePanelBindings)if(index==binding.target || index==binding.open)return true;
        for(const auto* group:{&kOscillatorModeParameters,&kClassicShapeParameters,&kClassicWaveParameters,&kClassicBlendParameters,
            &kClassicWidthParameters,&kHyperEnabledParameters,&kWavePWMEnabledParameters,&kGrainModeParameters,&kWavetableChosenParameters,
            &kOscillatorNativeRequiredParameters,&kOscillatorTypeParameters,&kSourceTypeParameters,&kSourceShapeParameters,&kWavetableNativeOptInParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        for(const auto* group:{&kClassicKeyFollowParameters,&kClassicKeyFollowOverrideParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        return index==kClassicNarrowWidthIndex || index==kFilterOffsetIndex || index==kTI2WaveFMModeIndex || index==kWavetableFMModeUIIndex || index==kArpPatternIndex;
    }
    void syncSourceLayouts(bool fromWorker) {
        if(nativeTabs_)return; // Native source pages have fixed viewports.
        for(size_t osc=0;osc<3;++osc) {
            const int index=kSourceLayoutParameters[osc];
            const float layout=float(virion_native_graph::sourceLayout(int(osc),getInt(kOscillatorTypeParameters[osc])));
            if(!fromWorker){publishParameter(index,layout);continue;}
            const float normal=param(index).toNormalised(layout);
            if(getNormalised(index)==normal)continue;
            // This is display-only metadata. The worker never reconciles the
            // audible oscillator controls or native patch aliases itself.
            visualObserved_[size_t(index)].store(normal,std::memory_order_release);
            values_[size_t(index)]->store(normal,std::memory_order_relaxed);
            queueHostUpdate(index);
        }
    }
    bool syncFilterOffset() {
        if(!pendingFilterOffset_.exchange(false))return false;
        publishParameter(kFilterOffsetIndex,get(kFilterGraphOffsetIndex));
        return true;
    }
    // Audio/engine writes update atomics only. Host callbacks are coalesced and
    // delivered by the UI worker after prepare() has attached the host.
    // Aliases preserve stored raw 0..127 shape values while putting pure saw
    // exactly at the middle of the visible control. Width aliases share the
    // existing OSC1/3 duty parameter and retain the inactive spectral choice.
    void rememberWavetableChoice(size_t osc) {
        const int index=kWavetableChosenParameters[osc];
        if(!getBool(index))set(index,1);
    }
    int firstScanningWavetable(bool nativeOnly) const {
        const auto* decoded=engine_.ti2WaveLibrary();
        for(unsigned id=0;id<waves_.tables.size();++id) {
            if(decoded && decoded->has(id)) {
                if(decoded->waves[id].frames>1)return int(id);
            } else if(!nativeOnly && waves_.tables[id].frameCount()>1)return int(id);
        }
        return -1;
    }
    void publishOscillatorType(size_t osc,int type) {
        if(pendingOscillatorType_[osc].load(std::memory_order_acquire)>=0)return;
        const int index=kOscillatorTypeParameters[osc];
        if(getNormalised(index)==param(index).toNormalised(float(type)))return;
        const auto previous=oscillatorTypePublishingThread_.exchange(std::this_thread::get_id(),std::memory_order_acq_rel);
        publishParameter(index,float(type));
        oscillatorTypePublishingThread_.store(previous,std::memory_order_release);
    }
    void activateClassic(size_t osc) {
        if(nativeOscillatorType(osc)>=2)rememberWavetableChoice(osc);
        const int mode=getInt(kOscillatorModeParameters[osc]);
        if(mode>=0 && mode<4) {
            // Preserve the audible legacy endpoint before its first Classic
            // edit. Merely loading a legacy preset never rewrites its fields.
            const float raw=mode==1?64.f:mode==2?127.f:0.f;
            publishParameter(kClassicShapeParameters[osc],raw*100/127);
            if(mode==0 || mode==3) {
                publishParameter(kClassicWaveParameters[osc],mode==3?1.f:0.f);
                publishParameter(kClassicBlendParameters[osc],0);
            }
        }
        // An explicit Classic selection leaves HyperSaw. Keep its retained
        // density/spread controls, but do not leave the source enabled as both.
        publishParameter(kHyperEnabledParameters[osc],0);
        publishParameter(kWavePWMEnabledParameters[osc],0);
        publishParameter(kGrainModeParameters[osc],0);
        publishParameter(kOscillatorNativeRequiredParameters[osc],0);
        publishOscillatorType(osc,0);
        publishParameter(kSourceTypeParameters[osc],0);
        publishParameter(kOscillatorModeParameters[osc],5);
        publishParameter(kSourceShapeParameters[osc],4);
        sourceTypes_[osc]=getInt(kSourceTypeParameters[osc]);sourceShapes_[osc]=4;sourceModes_[osc]=5;
        publishSourceCache(osc);
    }
    int nativeOscillatorType(size_t osc) const {
        const int mode=getInt(kOscillatorModeParameters[osc]);
        if(mode==4) {
            const int grain=getInt(kGrainModeParameters[osc]);
            return grain>=4 && grain<=7?grain:getBool(kWavePWMEnabledParameters[osc])?3:2;
        }
        return mode==1 && getBool(kHyperEnabledParameters[osc])?1:0;
    }
    void activateOscillatorType(size_t osc,int type,bool explicitType=false) {
        if(type==0){activateClassic(osc);return;}
        const int previous=nativeOscillatorType(osc);
        const bool retainedNative=type==2 && (getBool(kWavetableNativeOptInParameters[osc]) ||
            (previous==2 && getBool(kOscillatorNativeRequiredParameters[osc])));
        if(previous>=2 && type==1)rememberWavetableChoice(osc);
        if(explicitType && previous<2 && type==2 && getInt(kWavetableIdParameters[osc])==0 &&
            !getBool(kWavetableChosenParameters[osc]) && !pendingWavetableChoice_[osc].load()) {
            // A single-frame factory default cannot respond to Position.
            const int scanning=firstScanningWavetable(retainedNative);
            if(scanning>=0)publishParameter(kWavetableIdParameters[osc],float(scanning));
        }
        publishParameter(kHyperEnabledParameters[osc],type==1?1.f:0.f);
        publishParameter(kWavePWMEnabledParameters[osc],type==3?1.f:0.f);
        publishParameter(kGrainModeParameters[osc],type>=4?float(type):0.f);
        publishParameter(kOscillatorModeParameters[osc],type==1?1.f:4.f);
        publishParameter(kOscillatorNativeRequiredParameters[osc],type==2 && !retainedNative?0.f:1.f);
        publishOscillatorType(osc,type);
        const int legacy=type==1?0:type>=4?(type%2?3:2):1;
        publishParameter(kSourceTypeParameters[osc],float(legacy));
        if(type==1)publishParameter(kSourceShapeParameters[osc],1);
        // Per-source native phase routing is derived from nativeRequired at
        // patch application. Global phase/bootstrap retain stored semantics.
        sourceTypes_[osc]=legacy;sourceShapes_[osc]=getInt(kSourceShapeParameters[osc]);sourceModes_[osc]=getInt(kOscillatorModeParameters[osc]);
        publishSourceCache(osc);
    }
    unsigned syncOscillatorTypes(bool applyEdits) {
        unsigned changed=0;
        for(size_t osc=0;osc<3;++osc) {
            const int requested=applyEdits?pendingOscillatorType_[osc].exchange(-1,std::memory_order_acq_rel):-1;
            if(requested>=0) {
                activateOscillatorType(osc,requested,true);
                pendingSourceType_[osc].store(false);
                changed|=1u<<osc;
            }
            publishOscillatorType(osc,nativeOscillatorType(osc));
        }
        return changed;
    }
    bool syncWavetableControls(bool applyEdits) {
        bool changed=false;
        if(applyEdits && pendingWavetableFMMode_.exchange(false)) {
            publishParameter(kTI2WaveFMModeIndex,float(getInt(kWavetableFMModeUIIndex)));
            changed=true;
        }
        for(size_t osc=0;osc<3;++osc)if(applyEdits && pendingNativeWavetableControl_[osc].exchange(false) && nativeOscillatorType(osc)>=2) {
            // Interpolation and native FM are consumed by the source's native
            // phase path. A real edit opts in only that source; state loads and
            // internal alias publications clear/suppress these pending flags.
            publishParameter(kWavetableNativeOptInParameters[osc],1);
            if(nativeOscillatorType(osc)==2)publishParameter(kOscillatorNativeRequiredParameters[osc],1);
            changed=true;
        }
        const int mode=std::min(getInt(kTI2WaveFMModeIndex),1);
        if(getInt(kWavetableFMModeUIIndex)!=mode)publishParameter(kWavetableFMModeUIIndex,float(mode));
        return changed;
    }
    bool syncSourceModes() {
        bool changed=false;
        for(size_t osc=0;osc<3;++osc) {
            const bool selected=pendingSourceType_[osc].exchange(false);
            const int type=getInt(kSourceTypeParameters[osc]),shape=getInt(kSourceShapeParameters[osc]);
            int mode=getInt(kOscillatorModeParameters[osc]);
            if((selected || type!=sourceTypes_[osc]) && type==0) {
                activateClassic(osc);mode=5;changed=true;
            } else if((selected && type==1) || type!=sourceTypes_[osc] || shape!=sourceShapes_[osc]) {
                if(selected)publishParameter(kOscillatorNativeRequiredParameters[osc],0);
                // Retain the hidden waveform mapping for older projects and
                // direct parameter clients. Grain keeps its existing state.
                if(type<2) {mode=type==1?4:(shape==4?5:shape);publishParameter(kOscillatorModeParameters[osc],float(mode));changed=true;}
            } else if(mode!=sourceModes_[osc]) {
                publishParameter(kSourceTypeParameters[osc],mode==4?1.f:0.f);
                if(mode!=4)publishParameter(kSourceShapeParameters[osc],float(mode==5?4:mode));
            }
            sourceTypes_[osc]=getInt(kSourceTypeParameters[osc]);sourceShapes_[osc]=getInt(kSourceShapeParameters[osc]);sourceModes_[osc]=mode;
            publishSourceCache(osc);
        }
        return changed;
    }
    void syncClassicControls(bool applyEdits) {
        syncingClassic_.store(true);
        for(size_t osc=0;osc<3;++osc) {
            const bool shapeEdit=applyEdits && pendingClassicShape_[osc].exchange(false);
            const bool dualEdit=applyEdits && pendingClassicDual_[osc].exchange(false);
            const bool widthEdit=applyEdits && pendingClassicWidth_[osc].exchange(false);
            // Capture the actual first edit before seeding the old endpoint.
            const int mode=getInt(kOscillatorModeParameters[osc]);
            const double raw=mode==0 || mode==3?0:mode==1?64:mode==2?127:get(kClassicShapeParameters[osc])*127/100;
            const double shape=shapeEdit?get(kClassicUIShapeParameters[osc]):raw<=64?raw*50/64:50+(raw-64)*50/63;
            const float dual=get(kClassicDualParameters[osc]),width=get(kClassicUIWidthParameters[osc]);
            if((shapeEdit || dualEdit || widthEdit) && getInt(kSourceTypeParameters[osc])==0)activateClassic(osc);
            if(shapeEdit) {
                const double raw=shape<=50?shape*64/50:64+(shape-50)*63/50;
                publishParameter(kClassicShapeParameters[osc],float(raw*100/127));
            }
            if(dualEdit) {
                if(shapeEdit?shape<50:raw<64-1e-5) {
                    double position=std::clamp(double(dual)*63,0.0,63.0);
                    // Recover exact integer selections after the host's float
                    // normalization, avoiding a phantom blend into a third wave.
                    if(std::abs(position-std::round(position))<1e-6)position=std::round(position);
                    const int wave=int(position);
                    publishParameter(kClassicWaveParameters[osc],float(wave));
                    publishParameter(kClassicBlendParameters[osc],float((position-wave)*100));
                } else {
                    publishParameter(classicWidthParameter(osc,[this](int id){return get(id);},true),50*(1-dual));
                    publishParameter(kClassicNarrowWidthIndex,1);
                }
            }
            if(widthEdit) {
                publishParameter(classicWidthParameter(osc,[this](int id){return get(id);},true),100-width);
                publishParameter(kClassicNarrowWidthIndex,1);
            }
        }
        for(size_t osc=0;osc<3;++osc) {
            const int mode=getInt(kOscillatorModeParameters[osc]);
            const double raw=mode==0 || mode==3?0:mode==1?64:mode==2?127:get(kClassicShapeParameters[osc])*127/100;
            const double position=mode==0?0:mode==3?1:get(kClassicWaveParameters[osc])+get(kClassicBlendParameters[osc])*.01;
            publishParameter(kClassicUIShapeParameters[osc],float(raw<=64?raw*50/64:50+(raw-64)*50/63));
            publishParameter(kClassicPulseRegionParameters[osc],raw>=64-1e-5?1.f:0.f);
            const double duty=get(classicWidthParameter(osc,[this](int id){return get(id);}));
            const double width=100-std::min(duty,100-duty);
            publishParameter(kClassicUIWidthParameters[osc],float(width));
            publishParameter(kClassicDualParameters[osc],raw<64-1e-5?float(position/63):float((width-50)/50));
        }
        syncingClassic_.store(false);
    }
    void publishParameter(int index,float plain) {
        const float normal=param(index).toNormalised(plain);
        if(getNormalised(index)==normal)return;
        const int previous=publishingParameter_.exchange(index);
        setNormalised(index,normal);
        publishingParameter_.store(previous);
        queueHostUpdate(index);
    }
    size_t flushHostUpdates(size_t budget) {
        if(!hostReady_.load(std::memory_order_acquire) || !host_ || !effect_ || choiceRestoreInProgress() ||
           (arpStepEditSequence_.load(std::memory_order_acquire)&1u))return 0;
        if(!pendingHostUpdatesAny_.exchange(false,std::memory_order_acq_rel))return 0;
#ifdef VIRION_ADAPTER_TEST
        hostUpdateScanCount_.fetch_add(1,std::memory_order_release);
#endif
        size_t sent=0;int scanned=0;
        for(;scanned<kParamCount && sent<budget;++scanned) {
            const int index=hostUpdateCursor_;hostUpdateCursor_=(hostUpdateCursor_+1)%kParamCount;
            if(!kWorkerVisualParameters[size_t(index)] && pendingHostUpdates_[size_t(index)].exchange(false,std::memory_order_acq_rel)) {
                const int shared=sharedKnobSlot(index);
                const bool picker=sharedChoiceHandle(index) ||
                    (kChoicePanelForControl[size_t(index)]>=0 && hostParameter(kSharedChoiceOpen)>=0);
                const bool proxy=picker || matrixQLinkSlot(index)>=0 || index==kMatrixNativeView ||
                    shared>=0 || arpVelocityKnobStep(index)>=0 || matrixChoiceHostMirror(index) || isLfoWaveParameter(index) ||
                    virion_ti_matrix::addresses[size_t(index)].field!=virion_ti_matrix::Field::none ||
                    std::find(kUIQLinkParameters.begin(),kUIQLinkParameters.end(),index)!=kUIQLinkParameters.end();
                if(proxy){publishingProxyIndex_.store(index,std::memory_order_relaxed);publishingProxyThread_.store(std::this_thread::get_id(),std::memory_order_release);}
                const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
                const float delivered=hostParameterValue(index);
                if(proxy)armSoftKnob(index,delivered,generation);
                host_(effect_,audioMasterAutomate,hostParameter(index),0,nullptr,delivered);++sent;
                if(proxy)publishingProxyThread_.store(std::thread::id{},std::memory_order_release);
                armSharedKnob(shared,index,delivered);
            }
        }
        if(scanned<kParamCount)pendingHostUpdatesAny_.store(true,std::memory_order_release);
        return sent;
    }
    const std::vector<int>& filteredPrograms()const{return presetLibrary_.categories[size_t(std::clamp(getInt(kBrowserCategoryIndex),0,24))];}
    void refreshBrowser() {
#ifdef VIRION_ADAPTER_TEST
        browserRefreshCount_.fetch_add(1,std::memory_order_release);
#endif
        const auto& entries=filteredPrograms();
        const int page=std::clamp(getInt(kBrowserPageIndex),0,int(entries.empty()?0:(entries.size()-1)/21));
        publishParameter(kBrowserPageIndex,float(page));publishParameter(kBrowserCountIndex,float(getInt(kBrowserCategoryIndex)*1171+page));
        publishParameter(kBrowserStatusIndex,float(presetLibrary_.userCount));
        for(size_t row=0;row<21;++row){const size_t index=size_t(page)*21+row;publishParameter(kBrowserRows[row],index<entries.size()?float(entries[index]+1):0);}
        browserCategory_=getInt(kBrowserCategoryIndex);browserPage_=page;
    }
    void processBrowser() {
        bool refresh=browserRowsDirty_.exchange(false,std::memory_order_acq_rel);
        if(getInt(kBrowserCategoryIndex)!=browserCategory_){set(kBrowserPageIndex,0);refresh=true;}
        const int delta=pendingBrowserDelta_.exchange(0);
        if(delta){set(kBrowserPageIndex,float(getInt(kBrowserPageIndex)+delta));refresh=true;}
        if(getInt(kBrowserPageIndex)!=browserPage_)refresh=true;
        if(refresh){browserRowsDirty_.exchange(false,std::memory_order_acq_rel);refreshBrowser();}
        const int row=pendingBrowserRow_.exchange(-1);
        const auto& entries=filteredPrograms();const int offset=browserPage_*21+row;
        if(row>=0 && row<21 && offset>=0 && size_t(offset)<entries.size()) {
            if(!applyFactoryProgram(entries[size_t(offset)],true)) {
                // Do not wait on a UI/state writer from the process thread.
                // Preserve a newer user selection if one arrived meanwhile.
                int empty=-1;pendingBrowserRow_.compare_exchange_strong(empty,row,std::memory_order_acq_rel);
            }
        }
    }
    struct DisplaySourceEdit {
        bool algorithmPending=false,shapePending=false,dualPending=false,widthPending=false;
        bool legacyPending=false,tablePending=false,wavetableChoice=false,nativePending=false;
        bool legacyChanged=false;
        uint32_t cache=0;
        int algorithm=0;
        float shape=0,dual=0,width=50;
    };
    struct PendingUIEdits {
        std::array<DisplaySourceEdit,3> sources{};
        std::array<bool,2> follow{};
        std::array<uint32_t,kChoicePanelBindings.size()> choices{};
        bool offset=false,fm=false;
        bool any()const {
            if(offset || fm || follow[0] || follow[1])return true;
            for(const auto command:choices)if(command>=2)return true;
            for(const auto& e:sources)if(e.algorithmPending || e.shapePending || e.dualPending || e.widthPending || e.legacyPending || e.legacyChanged || e.tablePending || e.wavetableChoice || e.nativePending)return true;
            return false;
        }
    };
    PendingUIEdits displaySourceEdits()const {
        PendingUIEdits result;
        for(size_t osc=0;osc<3;++osc) {
            auto& edit=result.sources[osc];
            edit.algorithm=pendingOscillatorType_[osc].load(std::memory_order_acquire);
            edit.algorithmPending=edit.algorithm>=0;
            edit.shapePending=pendingClassicShape_[osc].load(std::memory_order_acquire);
            edit.dualPending=pendingClassicDual_[osc].load(std::memory_order_acquire);
            edit.widthPending=pendingClassicWidth_[osc].load(std::memory_order_acquire);
            edit.legacyPending=pendingSourceType_[osc].load(std::memory_order_acquire);
            edit.tablePending=pendingWavetableSelection_[osc].load(std::memory_order_acquire);
            edit.wavetableChoice=pendingWavetableChoice_[osc].load(std::memory_order_acquire);
            edit.nativePending=pendingNativeWavetableControl_[osc].load(std::memory_order_acquire);
            edit.cache=sourceCache_[osc].load(std::memory_order_acquire);
            edit.legacyChanged=uint32_t(getInt(kSourceTypeParameters[osc]))!=(edit.cache&255) ||
                uint32_t(getInt(kSourceShapeParameters[osc]))!=((edit.cache>>8)&255) ||
                uint32_t(getInt(kOscillatorModeParameters[osc]))!=((edit.cache>>16)&255);
            edit.shape=get(kClassicUIShapeParameters[osc]);edit.dual=get(kClassicDualParameters[osc]);edit.width=get(kClassicUIWidthParameters[osc]);
        }
        for(size_t osc=0;osc<2;++osc)result.follow[osc]=pendingClassicFollow_[osc].load(std::memory_order_acquire);
        result.offset=pendingFilterOffset_.load(std::memory_order_acquire);
        result.fm=pendingWavetableFMMode_.load(std::memory_order_acquire);
        if(pendingChoiceCommandsAny_.load(std::memory_order_acquire))for(size_t panel=0;panel<result.choices.size();++panel)
            result.choices[panel]=pendingChoiceCommands_[panel].load(std::memory_order_acquire);
        return result;
    }
    void projectDisplayEdits(std::array<float,kParamCount>& values,PendingUIEdits edits,std::array<bool,kParamCount>* touched=nullptr,std::array<float,kParamCount>* normals=nullptr)const {
        if(!edits.any())return;
        // Plugin-specific canonical counterpart of process()'s pending UI maps:
        // type/legacy -> Classic -> Key Follow -> offset -> table -> native FM.
        // Keep this order cross-tested against a real processed reference.
        // Nothing here consumes flags, writes SDK inputs, or touches Engine.
        const auto assign=[&](int index,float plain){const float normal=param(index).toNormalised(plain);values[size_t(index)]=param(index).toPlain(normal);if(touched)(*touched)[size_t(index)]=true;if(normals)(*normals)[size_t(index)]=normal;};
        const auto integer=[&](int index){return int(std::lround(values[size_t(index)]));};
        bool arpChoiceChanged=false;
        for(size_t panel=0;panel<edits.choices.size();++panel)if(edits.choices[panel]>=2) {
            const auto& binding=kChoicePanelBindings[panel];const int target=binding.target;
            const float normal=float(std::clamp(int(edits.choices[panel]-2),0,binding.count-1))/float(binding.valueCount-1);
            const auto matrix=virion_ti_matrix::addresses[size_t(target)];
            if(matrix.field==virion_ti_matrix::Field::source || matrix.field==virion_ti_matrix::Field::destination) {
                const auto& slot=kTIMatrixSlots[matrix.slot];
                const auto& control=matrix.field==virion_ti_matrix::Field::source?slot.source:slot.destinations[matrix.leg];
                const float selected=param(target).toPlain(normal);
                const bool changed=selected!=values[size_t(target)];
                assign(binding.open,0);
                if(values[size_t(control.available)]<.5f)continue;
                assign(target,selected);
                if(changed)projectTIMatrixRouteEdit(matrix,integer(kBrowserCurrentIndex),
                    [&](int index){return values[size_t(index)];},assign);
                continue;
            }
            values[size_t(target)]=param(target).toPlain(normal);
            if(touched)(*touched)[size_t(target)]=true;if(normals)(*normals)[size_t(target)]=normal;
            assign(binding.open,0);
            for(const auto& lfo:kLfoWaveBindings) {
                if(target==lfo.editor)setLfoWaveChoice(lfo,integer(target),assign);
                if(target==lfo.basic)assign(lfo.extra,0);
            }
            for(size_t osc=0;osc<3;++osc) {
                auto& edit=edits.sources[osc];
                if(target==kOscillatorTypeParameters[osc]) {
                    edit.algorithmPending=true;
                    edit.algorithm=integer(target);
                }
                if(target==kSourceTypeParameters[osc])edit.legacyPending=true;
                if(target==kClassicUIShapeParameters[osc])edit.shapePending=true;
                if(target==kClassicDualParameters[osc])edit.dualPending=true;
                if(target==kClassicUIWidthParameters[osc])edit.widthPending=true;
                if(target==kWavetableIdParameters[osc]){edit.tablePending=true;edit.wavetableChoice=true;}
                if(target==kWavetableSharpnessParameters[osc])edit.nativePending=true;
            }
            for(size_t osc=0;osc<2;++osc)if(target==kClassicKeyFollowParameters[osc])edits.follow[osc]=true;
            if(target==kFilterGraphOffsetIndex)edits.offset=true;
            if(target==kWavetableFMModeUIIndex){edits.fm=true;edits.sources[1].nativePending=true;}
            if(target==kTI2WaveFMAmountIndex)edits.sources[1].nativePending=true;
            for(size_t step=0;step<kArpStepParameters.size();++step)if(target==kArpStepParameters[step]) {
                const float previous=processedArpNormals_[step].load(std::memory_order_acquire);
                arpChoiceChanged=arpChoiceChanged || (std::isfinite(previous) && normal!=previous);
            }
        }
        for(size_t osc=0;osc<3;++osc) {
            auto& edit=edits.sources[osc];
            edit.shape=values[size_t(kClassicUIShapeParameters[osc])];edit.dual=values[size_t(kClassicDualParameters[osc])];edit.width=values[size_t(kClassicUIWidthParameters[osc])];
            if(edit.wavetableChoice)assign(kWavetableChosenParameters[osc],1);
        }
        std::array<uint32_t,3> cache{};for(size_t osc=0;osc<3;++osc)cache[osc]=edits.sources[osc].cache;
        const auto remember=[&](size_t osc){cache[osc]=uint32_t(integer(kSourceTypeParameters[osc]))|(uint32_t(integer(kSourceShapeParameters[osc]))<<8)|(uint32_t(integer(kOscillatorModeParameters[osc]))<<16);};
        const auto native=[&](size_t osc) {
            const int mode=integer(kOscillatorModeParameters[osc]);
            if(mode==4){const int grain=integer(kGrainModeParameters[osc]);return grain>=4 && grain<=7?grain:values[size_t(kWavePWMEnabledParameters[osc])]>=.5f?3:2;}
            return mode==1 && values[size_t(kHyperEnabledParameters[osc])]>=.5f?1:0;
        };
        const auto classic=[&](size_t osc) {
            if(native(osc)>=2)assign(kWavetableChosenParameters[osc],1);
            const int mode=integer(kOscillatorModeParameters[osc]);
            if(mode>=0 && mode<4) {
                const float raw=mode==1?64.f:mode==2?127.f:0.f;
                assign(kClassicShapeParameters[osc],raw*100/127);
                if(mode==0 || mode==3){assign(kClassicWaveParameters[osc],mode==3?1.f:0.f);assign(kClassicBlendParameters[osc],0);}
            }
            assign(kHyperEnabledParameters[osc],0);assign(kWavePWMEnabledParameters[osc],0);assign(kGrainModeParameters[osc],0);
            assign(kOscillatorNativeRequiredParameters[osc],0);assign(kOscillatorTypeParameters[osc],0);
            assign(kSourceTypeParameters[osc],0);assign(kOscillatorModeParameters[osc],5);assign(kSourceShapeParameters[osc],4);
            remember(osc);
        };
        const auto activate=[&](size_t osc,int type,bool explicitType) {
            if(type==0){classic(osc);return;}
            const int previous=native(osc);
            const bool retained=type==2 && (values[size_t(kWavetableNativeOptInParameters[osc])]>=.5f ||
                (previous==2 && values[size_t(kOscillatorNativeRequiredParameters[osc])]>=.5f));
            if(previous>=2 && type==1)assign(kWavetableChosenParameters[osc],1);
            if(explicitType && previous<2 && type==2 && integer(kWavetableIdParameters[osc])==0 &&
                values[size_t(kWavetableChosenParameters[osc])]<.5f) {
                const int scanning=firstScanningWavetable(retained);
                if(scanning>=0)assign(kWavetableIdParameters[osc],float(scanning));
            }
            assign(kHyperEnabledParameters[osc],type==1?1.f:0.f);assign(kWavePWMEnabledParameters[osc],type==3?1.f:0.f);
            assign(kGrainModeParameters[osc],type>=4?float(type):0.f);assign(kOscillatorModeParameters[osc],type==1?1.f:4.f);
            assign(kOscillatorNativeRequiredParameters[osc],type==2 && !retained?0.f:1.f);assign(kOscillatorTypeParameters[osc],float(type));
            assign(kSourceTypeParameters[osc],float(type==1?0:type>=4?(type%2?3:2):1));
            if(type==1)assign(kSourceShapeParameters[osc],1);
            remember(osc);
        };
        for(size_t osc=0;osc<3;++osc) {
            const auto& edit=edits.sources[osc];
            if(edit.algorithmPending)activate(osc,edit.algorithm,true);
            assign(kOscillatorTypeParameters[osc],float(native(osc)));
        }
        for(size_t osc=0;osc<3;++osc) {
            const bool selected=edits.sources[osc].legacyPending && !edits.sources[osc].algorithmPending;
            const int type=integer(kSourceTypeParameters[osc]),shape=integer(kSourceShapeParameters[osc]),mode=integer(kOscillatorModeParameters[osc]);
            const int cachedType=int(cache[osc]&255),cachedShape=int((cache[osc]>>8)&255),cachedMode=int((cache[osc]>>16)&255);
            if((selected || type!=cachedType) && type==0)classic(osc);
            else if((selected && type==1) || type!=cachedType || shape!=cachedShape) {
                if(selected)assign(kOscillatorNativeRequiredParameters[osc],0);
                if(type<2)assign(kOscillatorModeParameters[osc],float(type==1?4:shape==4?5:shape));
            } else if(mode!=cachedMode) {
                assign(kSourceTypeParameters[osc],mode==4?1.f:0.f);
                if(mode!=4)assign(kSourceShapeParameters[osc],float(mode==5?4:mode));
            }
            remember(osc);
        }
        for(size_t osc=0;osc<3;++osc) {
            const auto& edit=edits.sources[osc];
            if(!(edit.shapePending || edit.dualPending || edit.widthPending))continue;
            const int mode=integer(kOscillatorModeParameters[osc]);
            const double raw=mode==0 || mode==3?0:mode==1?64:mode==2?127:values[size_t(kClassicShapeParameters[osc])]*127.0/100;
            const double shape=edit.shapePending?edit.shape:raw<=64?raw*50/64:50+(raw-64)*50/63;
            if(integer(kSourceTypeParameters[osc])==0)classic(osc);
            if(edit.shapePending)assign(kClassicShapeParameters[osc],float((shape<=50?shape*64/50:64+(shape-50)*63/50)*100/127));
            if(edit.dualPending) {
                if(edit.shapePending?shape<50:raw<64-1e-5) {
                    double position=std::clamp(double(edit.dual)*63,0.0,63.0);
                    if(std::abs(position-std::round(position))<1e-6)position=std::round(position);
                    const int wave=int(position);
                    assign(kClassicWaveParameters[osc],float(wave));assign(kClassicBlendParameters[osc],float((position-wave)*100));
                } else {assign(classicWidthParameter(osc,[&](int id){return values[size_t(id)];},true),50*(1-edit.dual));assign(kClassicNarrowWidthIndex,1);}
            }
            if(edit.widthPending){assign(classicWidthParameter(osc,[&](int id){return values[size_t(id)];},true),100-edit.width);assign(kClassicNarrowWidthIndex,1);}
        }
        for(size_t osc=0;osc<2;++osc)if(edits.follow[osc]) {
            if(std::abs(values[size_t(kClassicKeyFollowParameters[osc])]-32)<=1.00005f)assign(kClassicKeyFollowParameters[osc],32);
            assign(kClassicKeyFollowOverrideParameters[osc],1);
        }
        if(edits.offset)assign(kFilterOffsetIndex,values[kFilterGraphOffsetIndex]);
        for(size_t osc=0;osc<3;++osc)if(edits.sources[osc].tablePending && !edits.sources[osc].algorithmPending &&
            integer(kSourceTypeParameters[osc])<2 && native(osc)<2)activate(osc,2,false);
        for(size_t osc=0;osc<3;++osc)assign(kOscillatorTypeParameters[osc],float(native(osc)));
        if(edits.fm)assign(kTI2WaveFMModeIndex,float(integer(kWavetableFMModeUIIndex)));
        for(size_t osc=0;osc<3;++osc)if(edits.sources[osc].nativePending && native(osc)>=2) {
            assign(kWavetableNativeOptInParameters[osc],1);
            if(native(osc)==2)assign(kOscillatorNativeRequiredParameters[osc],1);
        }
        assign(kWavetableFMModeUIIndex,float(std::min(integer(kTI2WaveFMModeIndex),1)));
        if(arpChoiceChanged)assign(kArpPatternIndex,0);
    }
    virion_native_graph::TableSource tableSource(unsigned id,bool nativeOnly) const {
        const auto* decoded=engine_.ti2WaveLibrary();
        const bool hasDecoded=decoded && decoded->has(id);
        const auto* sampled=(!nativeOnly && waves_.tables[id].ready())?&waves_.tables[id]:nullptr;
        return {hasDecoded && (!nativeOnly || oscillatorsReady_)?decoded:nullptr,sampled,id};
    }
    void computeVisualFrame(const virion::Patch& patch,unsigned graphs,double rate,double tempo,unsigned nativeRequired,bool previewFilter) {
#ifdef VIRION_ADAPTER_TEST
        visualComputeCount_.fetch_add(1,std::memory_order_release);
#endif
        for(int osc=0;osc<3;++osc)if(graphs&(1u<<osc)) {
            constexpr int cycles=virion_native_graph::scopePeriods;
            visualWindows_[size_t(osc)]=float(cycles*1000/261.625565);
            const auto source=osc==0?patch.oscillator1:osc==1?patch.oscillator2:patch.oscillator3;
            const unsigned id=patch.wavetableIds[size_t(osc)];
            const bool nativeOnly=(nativeRequired&(1u<<osc))!=0;
            const auto table=tableSource(id,nativeOnly);
            const bool tableMode=source==virion::Waveform::wavetable;
            const double position=patch.wavetablePositions[size_t(osc)];
            if(automaticGraphs_) {
                auto& surface=visualTables_[size_t(osc)];
                surface.available=tableMode && table.frames()>0;
                surface.single=surface.available && table.frames()==1;
                if(surface.available) {
                    const bool newReference=id!=surface.identity || table.decoded!=surface.decoded;
                    if(!denseTablePaths_ && !surface.single && newReference) {
                        for(int layer=0;layer<kNativeTableReferenceLayers;++layer) {
                            const double depth=double(layer)/(kNativeTableReferenceLayers-1);
                            auto* row=surface.points.data()+size_t(layer)*kNativeTableReferencePoints;
                            virion_native_graph::curve(row,kNativeTableReferencePoints-1,[&](int point,int count){
                                return virion_native_graph::tableProjection(
                                    table.sample(patch,size_t(osc),double(point)/count,depth,true),depth);
                            },false);
                        }
                    }
                    auto* active=surface.points.data()+virion_native_graph::tableActiveStart;
                    virion_native_graph::curve(active,kNativeTablePoints-1,[&](int point,int count){
                        return virion_native_graph::tableProjection(
                            table.sample(patch,size_t(osc),double(point)/count,position),surface.single?.5:position);
                    },false);
                    constexpr int focusIntervals=kNativeTableFocusLayouts-1;
                    surface.points[virion_native_graph::tableFocusDepth]=surface.single?.5f:
                        float(std::round(position*focusIntervals)/focusIntervals);
                    surface.identity=id;
                    surface.decoded=table.decoded;
                    // Both native oscillator views use the surface for table
                    // modes. The Classic/HyperSaw scope is hidden there.
                    continue;
                }
            }
            auto* output=visualBuffer_.data()+virion_native_graph::offset(osc);
            if(source==virion::Waveform::saw && patch.ti2HyperSaw[size_t(osc)] && oscillatorVisualTables_) {
                virion_native_graph::hyperSawScope(output,*oscillatorVisualTables_,patch.hyperDensity[size_t(osc)],
                    patch.hyperSpread[size_t(osc)],patch.hyperSync[size_t(osc)]);
                continue;
            }
            virion_native_graph::curve(output,96,[&](int point,int count){
                const double phase=std::fmod(double(point)/count*cycles,1.0);
                if(automaticGraphs_ && tableMode)return table.sample(patch,size_t(osc),phase,position);
                return virion_visual::wave(patch,osc,phase,waves_,classic_,oscillatorVisualTables_.get());
            },true,true);
        }
        for(int filter=0;filter<2;++filter)if(graphs&(1u<<(filter+3))) {
            const auto mode=filter?patch.filter2Mode:patch.filter1Mode;
            const auto cutoff=filter?patch.cutoff2Hz:patch.cutoffHz;
            const auto resonance=filter?patch.resonance2Q:patch.resonanceQ;
            const bool cascade=filter==0 && (patch.ti2Serial6 || patch.filterRouting==virion::FilterRouting::serial6);
            // Main, preview and detail all address this same normalized grid.
            // Keep its pure display model across page requests and reuse the
            // preview's already-solved bins when detail is requested later.
            auto& cache=filterVisualCache_[size_t(filter)];
            const auto key=virion_native_graph::inputs(patch,filter+3,rate,tempo);
            if(!cache.valid || cache.key!=key) {
                virion::Filter measuredFilter;
                cache.measured=engine_.configureStaticFilter(measuredFilter,patch,filter,rate);
                cache.configured.emplace(measuredFilter,mode,rate);
                cache.key=key;cache.present.fill(false);cache.valid=true;
#ifdef VIRION_ADAPTER_TEST
                visualFilterConfigurations_[size_t(filter)].fetch_add(1,std::memory_order_release);
#endif
            }
            const auto response=[&](int point,int count){
                const bool reusable=count==virion_visual::filterPoints && point>=0 && point<=count;
                if(reusable && cache.present[size_t(point)])return cache.values[size_t(point)];
                const double frequency=20*std::pow(900.0,double(point)/count);
                const double magnitude=cache.measured?(*cache.configured)(frequency):
                    virion_visual::response(mode,cutoff,resonance,frequency,rate,cascade);
                const double result=std::clamp((20*std::log10(std::max(1e-6,magnitude))-virion_visual::filterDbMin)/(virion_visual::filterDbMax-virion_visual::filterDbMin),0.0,1.0);
                if(reusable){cache.values[size_t(point)]=result;cache.present[size_t(point)]=true;}
#ifdef VIRION_ADAPTER_TEST
                visualFilterEvaluations_[size_t(filter)].fetch_add(1,std::memory_order_release);
#endif
                return result;
            };
            float* output=visualBuffer_.data()+virion_native_graph::offset(filter+3);
            if(previewFilter) {
                constexpr auto& points=virion_native_graph::nativeFilterPreviewPoints;
                virion_native_graph::curve(filterPreviewValues_[size_t(filter)].data(),int(points.size()-1),
                    [&](int point,int){return response(points[size_t(point)],virion_visual::filterPoints);},false);
            } else if(nativeTabs_) {
                constexpr auto& points=virion_native_graph::nativeFilterPoints;
                std::array<float,points.size()> samples{};
                virion_native_graph::curve(samples.data(),virion_native_graph::nativeFilterSegments,
                    [&](int point,int){return response(points[size_t(point)],virion_visual::filterPoints);},false);
                for(size_t i=0;i<points.size();++i)output[points[i]]=samples[i];
            } else virion_native_graph::curve(output,virion_visual::filterPoints,response,false);
        }
        for(int lfo=0;lfo<2;++lfo)if(graphs&(1u<<(lfo+5)))
            virion_native_graph::lfoScope(visualBuffer_.data()+virion_native_graph::offset(lfo+5),
                virion_native_graph::lfoWave(patch,size_t(lfo)),
                virion_native_graph::lfoFrequency(patch.lfos[size_t(lfo)],tempo),oscillatorVisualTables_.get());
    }
    void visualWorker() {
        using Clock=std::chrono::steady_clock;
        constexpr size_t pointCount=virion_native_graph::pointCount;
        constexpr size_t curveTimeValue=pointCount+3;
        constexpr size_t firstPreviewValue=curveTimeValue+1;
        constexpr size_t previewBankSize=2*virion_native_graph::nativeFilterPreviewPoints.size();
        constexpr size_t filterFrameValue=firstPreviewValue+2*previewBankSize;
        constexpr size_t firstTableValue=filterFrameValue+1;
        constexpr size_t tableSize=(kNativeTableLayers+1)*kNativeTablePoints;
        constexpr size_t tableStride=tableSize+4;
        constexpr size_t firstComplexityValue=firstTableValue+3*tableStride;
        constexpr size_t valueCount=firstComplexityValue+4;
        std::array<float,valueCount> notified{};notified.fill(std::numeric_limits<float>::quiet_NaN());
        std::array<int,valueCount> queue{};
        std::array<virion_native_graph::Inputs,virion_native_graph::graphCount> cachedInputs{};
        unsigned cachedGraphs=0,cachedNativeRequired=0,workGraphs=0,nextSourceGraph=0;
        size_t cursor=0,count=0;
        uint64_t observedEpoch=visualEpoch_.load(std::memory_order_acquire),frameEpoch=observedEpoch,frameRevision=0;
        uint64_t observedFilterRevision=~uint64_t(0);
        auto nextFrame=Clock::now()+std::chrono::milliseconds(50);
        auto filterDetailDue=Clock::time_point{};
        auto presetHeaderDue=Clock::time_point{};
        auto automaticPlotsDue=Clock::time_point{};
        constexpr auto healthHold=std::chrono::milliseconds(750);
        auto engineLateUntil=Clock::time_point{},voiceStolenUntil=Clock::time_point{};
        unsigned displayedHealth=0;
        int observedPresetHeader=-1,filterLayer=0;
        int observedProgram=currentProgram();
        uint64_t observedPresetRevision=presetVisualRevision_.load(std::memory_order_acquire);
        unsigned observedNativeDemand=0;
        bool pending=false,filterFrame=false,previewFrame=false,preferFilter=true;
        const auto parameterFor=[](size_t value) {
            if(value<pointCount)return virion_native_graph::parameters()[value];
            if(value<pointCount+3)return kScopeWindowParameters[value-pointCount];
            if(value==curveTimeValue)return kNativeCurveTimeIndex;
            if(value==filterFrameValue)return kNativeFilterFrameIndex;
            if(value==firstComplexityValue)return kPatchComplexityIndex;
            if(value==firstComplexityValue+1)return kPatchCapacityIndex;
            if(value==firstComplexityValue+2)return kPatchFxIndex;
            if(value==firstComplexityValue+3)return kPatchNoteLimitIndex;
            if(value>=firstTableValue) {
                const size_t source=(value-firstTableValue)/tableStride,point=(value-firstTableValue)%tableStride;
                if(point==tableSize)return kNativeTableSingleParameters[source];
                if(point==tableSize+1)return kNativeTableAvailableParameters[source];
                if(point>=tableSize+2)return kNativeTablePathParameters[source][point-tableSize-2];
                return kNativeTableParameters[source][point];
            }
            const size_t preview=value-firstPreviewValue;
            return kNativeFilterPreviewParameters[preview/previewBankSize][preview%previewBankSize];
        };
        // Keep native geometry on the display worker. For filters, publish a
        // complete hidden layer before switching the visible frame.
        const auto writeVisual=[&](int index,float normal) {
            visualObserved_[size_t(index)].store(normal,std::memory_order_release);
            values_[size_t(index)]->store(normal,std::memory_order_relaxed);
        };
        const auto visibleFilterLayer=[&] {
            const float normal=visualObserved_[kNativeFilterFrameIndex].load(std::memory_order_acquire);
            return int(param(kNativeFilterFrameIndex).toPlain(normal));
        };
        while(!stopVisuals_.load(std::memory_order_relaxed)) {
#ifdef VIRION_ADAPTER_TEST
            visualWorkerTicks_.fetch_add(1,std::memory_order_release);
#endif
            const auto now=Clock::now();
            const auto epoch=visualEpoch_.load(std::memory_order_acquire);
            const int program=currentProgram();
            const auto presetRevision=presetVisualRevision_.load(std::memory_order_acquire);
            if(automaticGraphs_ && (program!=observedProgram || presetRevision!=observedPresetRevision)) {
                observedProgram=program;
                observedPresetRevision=presetRevision;
                // Leave the host's own preset browser a quiet interval.
                automaticPlotsDue=now+std::chrono::milliseconds(120);
            }
            const unsigned manualDemand=nativeTabs_?nativeGraphDemand_.load(std::memory_order_acquire):0;
            const unsigned nativeDemand=automaticGraphs_?
                (getBool(kUIBrowserOpenIndex) || now<automaticPlotsDue?0:virion_native_graph::nativeAutomaticMask|manualDemand):manualDemand;
            if(automaticGraphs_ && nativeDemand!=observedNativeDemand) {
                observedNativeDemand=nativeDemand;
                if(pending)cachedGraphs&=~workGraphs;
                pending=false;cursor=count=0;
                visualDirty_.store(true,std::memory_order_release);
                visualTransferState_.store(0,std::memory_order_release);
            }
            const bool filterRequested=(nativeDemand&virion_native_graph::nativeFilterMask)==virion_native_graph::nativeFilterMask;
            if(epoch!=observedEpoch) {
                if(automaticGraphs_ && pending)cachedGraphs&=~workGraphs;
                observedEpoch=epoch;pending=false;cursor=count=0;
                observedFilterRevision=~uint64_t(0);
                if(nativeTabs_ && !automaticGraphs_)notified.fill(std::numeric_limits<float>::quiet_NaN());
                nextFrame=now+std::chrono::milliseconds(filterRequested?0:50);
                visualDirty_.store(true,std::memory_order_release);
                visualTransferState_.store(0,std::memory_order_release);
            }
            if(!choiceRestoreInProgress()) {
                syncSourceLayouts(true);syncQLinkProxies();syncSoftKnobs();
                if(nativeTabs_)
                    syncSharedKnob(size_t(sharedKnobSlot(kTIMainFilter2QLinkIndex)),
                                   uiBindingGeneration_.load(std::memory_order_acquire),true);
            }
            const size_t updateBudget=nativeTabs_?16:visualHostUpdateBudget;
            size_t budget=updateBudget-flushHostUpdates(updateBudget);
            if(nativeTabs_) {
                if(audioHealthEvents_.load(std::memory_order_relaxed)) {
                    const unsigned events=audioHealthEvents_.exchange(0,std::memory_order_relaxed);
                    if(events&engineLateHealth)engineLateUntil=now+healthHold;
                    if(events&voiceStealHealth)voiceStolenUntil=now+healthHold;
                }
                const unsigned health=(now<engineLateUntil?engineLateHealth:0u) |
                    (now<voiceStolenUntil?voiceStealHealth:0u);
                if(health!=displayedHealth && budget && hostReady_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                    displayedHealth=health;
                    // Contiguous red ranges for the two native light overlays.
                    const unsigned state=health^(health>>1);
                    const float normal=param(kSettingsHealthIndex).toNormalised(float(state));
                    visualObserved_[size_t(kSettingsHealthIndex)].store(normal,std::memory_order_release);
                    const int published=hostParameter(kSettingsHealthIndex);
                    if(host_ && effect_ && published>=0) {
                        host_(effect_,audioMasterAutomate,published,0,nullptr,normal);
                        --budget;
                    }
                }
            }
            if(browserDisplayDirty_.exchange(false) && hostReady_.load(std::memory_order_acquire))requestDisplayUpdate();
            const int presetHeader=pendingPresetHeader_.load(std::memory_order_acquire);
            if(presetHeader!=observedPresetHeader) {
                observedPresetHeader=presetHeader;
                presetHeaderDue=now+std::chrono::milliseconds(120);
            }
            if(presetHeader>=0 && now>=presetHeaderDue && hostReady_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                int expected=presetHeader;
                if(pendingPresetHeader_.compare_exchange_strong(expected,-1,std::memory_order_acq_rel) &&
                    currentProgram()==presetHeader && !choiceRestoreInProgress())requestDisplayUpdate();
            }
            const auto revision=visualRevision_.load(std::memory_order_acquire);
            if(filterRequested && observedFilterRevision!=revision) {
                observedFilterRevision=revision;
                filterDetailDue=now+std::chrono::milliseconds(120);
            }
            const bool showDetail=filterRequested && !pending && visibleFilterLayer()!=0 && now>=filterDetailDue;
            const bool changed=visualDirty_.load(std::memory_order_acquire) ||
                (filterRequested && !automaticGraphs_?frameRevision!=revision:visualPublishedRevision_.load(std::memory_order_acquire)!=revision);
            // Finish preview snapshots even when input is continuous. Detail
            // refinement can be superseded while it is still hidden.
            const bool replaceFilterFrame=pending && filterFrame && !previewFrame && frameRevision!=revision;
            if(hostReady_.load(std::memory_order_acquire) && !choiceRestoreInProgress() &&
                (!pending || replaceFilterFrame) && now>=nextFrame && (changed || showDetail)) {
                visualTransferState_.store(5,std::memory_order_release);
                pending=false;cursor=count=0;
                frameEpoch=visualEpoch_.load(std::memory_order_acquire);
                frameRevision=visualRevision_.load(std::memory_order_acquire);
                visualDirty_.exchange(false,std::memory_order_acq_rel);
                // The host creates native pages on demand and keeps their
                // scalars cached. Select graph work by changed inputs.
                unsigned graphs=nativeTabs_?nativeDemand:
                    (getBool(kUINavigationOpenIndex)?0:kUIPageGraphMasks[size_t(uiPage())]);
                auto frameInputs=cachedInputs;
                // Settings needs a coherent capacity snapshot even when no
                // plot is requested. This runs on dirty input, not idle ticks.
                std::array<float,kParamCount> values{};
                const auto edits=displaySourceEdits();
                if(edits.any()) {
                    for(int index=0;index<kParamCount;++index)values[size_t(index)]=get(index);
                    projectDisplayEdits(values,edits);
                } else {
                    for(const int index:kPatchParameters)values[size_t(index)]=get(index);
                    for(const int index:kOscillatorNativeRequiredParameters)values[size_t(index)]=get(index);
                }
                const double rate=visualRate_.load(),tempo=visualTempo_.load();
                const auto patch=virion_filter_ui::settled(makePatch(values,envelopeReady_),rate,filtersReady_);
                const auto complexity=virion_patch_complexity::estimate(patch,
                    adaptivePolicyActive_.load(std::memory_order_acquire),false,
                    envelopeReady_?&envelopeVisualTables_:nullptr,rate);
                if(graphs) {
                    unsigned recalculate=graphs;
                    unsigned nativeRequired=0;
                    for(size_t osc=0;osc<3;++osc)
                        if(values[size_t(kOscillatorNativeRequiredParameters[osc])]!=0)nativeRequired|=1u<<osc;
                    if(nativeTabs_) {
                        for(int graph=0;graph<virion_native_graph::graphCount;++graph)if(graphs&(1u<<graph)) {
                            frameInputs[size_t(graph)]=virion_native_graph::inputs(patch,graph,rate,tempo);
                            if((cachedGraphs&(1u<<graph)) && ((nativeRequired^cachedNativeRequired)&(1u<<graph))==0 &&
                                frameInputs[size_t(graph)]==cachedInputs[size_t(graph)])recalculate&=~(1u<<graph);
                        }
                        if(automaticGraphs_) {
                            const unsigned other=recalculate&~virion_native_graph::nativeFilterMask;
                            const bool filterChanged=(recalculate&virion_native_graph::nativeFilterMask)!=0;
                            // Publish the responsive filter preview and other plots
                            // before the longer transfer of the settled filter layer.
                            const bool selectFilter=filterChanged?(!other || preferFilter):showDetail && !other;
                            graphs=selectFilter?virion_native_graph::nativeFilterMask:0;
                            if(!selectFilter && other) {
                                for(unsigned step=0;step<virion_native_graph::graphCount;++step) {
                                    const unsigned graph=(nextSourceGraph+step)%virion_native_graph::graphCount;
                                    if(!(other&(1u<<graph)))continue;
                                    graphs=1u<<graph;
                                    nextSourceGraph=(graph+1)%virion_native_graph::graphCount;
                                    break;
                                }
                            }
                            if(filterChanged && other)preferFilter=!selectFilter;
                            if((other&~graphs) || (filterChanged && !selectFilter))visualDirty_.store(true,std::memory_order_release);
                            recalculate&=graphs;
                        }
                    }
                    const bool preview=nativeTabs_ && graphs==virion_native_graph::nativeFilterMask &&
                        (!showDetail || frameRevision!=observedFilterRevision);
                    // Solve the motion view first and refine when movement stops.
                    if(nativeTabs_ && graphs==virion_native_graph::nativeFilterMask && !preview)recalculate=graphs;
                    if(recalculate)computeVisualFrame(patch,recalculate,rate,tempo,nativeRequired,preview);
                    // A restore may interrupt the frame after it wrote to
                    // visualBuffer_. Discard affected cache keys on that path.
                    if(frameEpoch!=visualEpoch_.load(std::memory_order_acquire) || choiceRestoreInProgress())cachedGraphs&=~recalculate;
                    else if(nativeTabs_) {
                        for(size_t graph=0;graph<cachedInputs.size();++graph)
                            if(graphs&(1u<<graph))cachedInputs[graph]=frameInputs[graph];
                        cachedGraphs|=graphs;
                        cachedNativeRequired=(cachedNativeRequired&~graphs)|(nativeRequired&graphs);
                    }
                }
                filterFrame=nativeTabs_ && graphs==virion_native_graph::nativeFilterMask;
                previewFrame=filterFrame && (!showDetail || frameRevision!=observedFilterRevision);
                filterLayer=previewFrame?(visibleFilterLayer()==1?2:1):0;
                workGraphs=graphs;
                if(frameEpoch==visualEpoch_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                    const auto stage=[&](size_t value,float plain) {
                        const int index=parameterFor(value);
                        const float normal=param(index).toNormalised(plain);
                        const bool changed=getNormalised(index)!=normal;
                        writeVisual(index,normal);
                        if(host_ && effect_ && hostParameter(index)>=0 &&
                           ((!filterFrame && changed) || notified[value]!=normal))queue[count++]=int(value);
                    };
                    stage(firstComplexityValue,float(complexity.relativeCost));
                    stage(firstComplexityValue+1,float(complexity.capacityPercent));
                    stage(firstComplexityValue+2,float(complexity.globalEffects));
                    stage(firstComplexityValue+3,float(complexity.noteLimit*voiceBanksActive_.load(std::memory_order_acquire)));
                    if(filterFrame) {
                        const auto& preview=virion_native_graph::nativeFilterPreviewPoints;
                        const auto& detail=virion_native_graph::nativeFilterPoints;
                        const int* points=previewFrame?preview.data():detail.data();
                        const size_t sampleCount=2*(previewFrame?preview.size():detail.size());
                        for(size_t sample=0;sample<sampleCount && frameEpoch==visualEpoch_.load(std::memory_order_acquire);++sample) {
                            const int graph=3+int(sample%2);
                            const size_t position=size_t(virion_native_graph::offset(graph)+points[sample/2]);
                            const size_t value=previewFrame?firstPreviewValue+size_t(filterLayer-1)*previewBankSize+sample:position;
                            stage(value,previewFrame?filterPreviewValues_[sample%2][sample/2]:visualBuffer_[position]);
                        }
                        if(visibleFilterLayer()!=filterLayer)queue[count++]=filterFrameValue;
                    } else {
                        if(automaticGraphs_)for(size_t osc=0;osc<3;++osc)if(graphs&(1u<<osc)) {
                            const auto& table=visualTables_[osc];
                            const size_t base=firstTableValue+osc*tableStride;
                            if(table.available) {
                                for(size_t point=virion_native_graph::tableActiveStart;point<table.points.size();++point)
                                    stage(base+point,table.points[point]);
                                if(!table.single) {
                                    if(denseTablePaths_)for(size_t view=0;view<2;++view)
                                        stage(base+tableSize+2+view,float(table.identity));
                                    else for(size_t point=0;point<virion_native_graph::tableReferenceSize;++point)
                                        stage(base+point,table.points[point]);
                                }
                                stage(base+virion_native_graph::tableFocusDepth,table.points[virion_native_graph::tableFocusDepth]);
                            }
                            stage(base+tableSize,table.single?1.f:0.f);
                            stage(base+tableSize+1,table.available?1.f:0.f);
                        }
                        for(int graph=0;graph<virion_native_graph::graphCount;++graph)if(graphs&(1u<<graph)) {
                            if(automaticGraphs_ && graph<3 && visualTables_[size_t(graph)].available)continue;
                            for(int point=0;point<=virion_native_graph::segments(graph) && frameEpoch==visualEpoch_.load(std::memory_order_acquire);++point) {
                                const size_t position=size_t(virion_native_graph::offset(graph)+point);
                                stage(position,visualBuffer_[position]);
                            }
                        }
                    }
                    if(frameEpoch==visualEpoch_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                        for(size_t osc=0;osc<3;++osc)if(graphs&(1u<<osc))stage(pointCount+osc,visualWindows_[osc]);
                        if(!nativeTabs_)stage(curveTimeValue,1);
                        pending=true;visualTransferState_.store(1,std::memory_order_release);
                        nextFrame=now+std::chrono::milliseconds(filterFrame?16:40);
                    } else {
                        cursor=count=0;visualDirty_.store(true,std::memory_order_release);
                        visualTransferState_.store(0,std::memory_order_release);
                    }
                } else {
                    visualDirty_.store(true,std::memory_order_release);
                    visualTransferState_.store(0,std::memory_order_release);
                }
            }
            if(pending && frameEpoch==visualEpoch_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                while(cursor<count && budget) {
                    const size_t value=size_t(queue[cursor]);
                    const bool frameSwitch=value==filterFrameValue;
                    if(frameSwitch && !previewFrame && visualRevision_.load(std::memory_order_acquire)!=frameRevision)break;
                    ++cursor;
                    const int index=parameterFor(value);
                    const float sent=frameSwitch?param(index).toNormalised(float(filterLayer)):getNormalised(index);
                    if(frameSwitch)writeVisual(index,sent);
                    const int published=hostParameter(index);
                    if(published>=0) {
                        if(host_ && effect_)host_(effect_,audioMasterAutomate,published,0,nullptr,sent);
                        --budget;
                    }
                    notified[value]=sent;
                    if(frameEpoch!=visualEpoch_.load(std::memory_order_acquire) || choiceRestoreInProgress())break;
                }
                if(cursor==count && frameEpoch==visualEpoch_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                    if(!previewFrame) {
                        visualFrameEpoch_.store(frameEpoch,std::memory_order_release);
                        visualPublishedRevision_.store(frameRevision,std::memory_order_release);
                    }
                    pending=false;
                    if(frameEpoch!=visualEpoch_.load(std::memory_order_acquire) || frameRevision!=visualRevision_.load(std::memory_order_acquire))visualDirty_.store(true,std::memory_order_release);
                    visualTransferState_.store(0,std::memory_order_release);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    }
    void loadResources() {
        {
            std::ifstream input(mpc::contentPath("virion-wavetable-paths.profile"));
            std::string profile;
            denseTablePaths_=std::getline(input,profile) && profile=="VIRION_WAVETABLE_PATHS_1";
        }
        {
            std::ifstream input(mpc::contentPath("virion-factory-xpl.profile"));
            std::string profile;
            factoryPresetFiles_=std::getline(input,profile) && profile=="VIRION_FACTORY_XPL_1";
        }
        {
            std::ifstream input(mpc::contentPath("ti2-effect-presets.tables"));
            virion::ti2::EffectPresets presets;
            if(input && virion::ti2::loadEffectPresets(input,presets))engine_.setTI2EffectPresets(presets);
        }
        {
            std::ifstream input(mpc::contentPath("ti2-filter.tables"));virion::ti2::FilterTables tables;
            filtersReady_=input && virion::ti2::loadFilterTables(input,tables) && tables.hasAnalog && engine_.setTI2FilterTables(tables);
        }
        {
            std::ifstream input(mpc::contentPath("ti-wavetables.vwt"),std::ios::binary);
            wavesReady_=input && virion::loadWavetables(input,waves_) && engine_.setWavetables(&waves_);
        }
        {
            std::ifstream input(mpc::contentPath("classic-waveforms.vcw"),std::ios::binary);
            classicReady_=input && virion::loadClassicWaveforms(input,classic_) && engine_.setClassicWaveforms(&classic_);
        }
        {
            std::ifstream input(mpc::contentPath("ti2-arpeggiator.patterns"));
            arpReady_=input && virion::loadArpPatterns(input,arp_) && engine_.setArpPatterns(&arp_);
        }
        {
            std::ifstream input(mpc::contentPath("ti2-envelope.tables"));
            envelopeReady_=input && virion::ti2::loadEnvelopeTables(input,envelopeVisualTables_) &&
                engine_.setTI2EnvelopeTables(envelopeVisualTables_);
        }
        // Private, optional pair. Setup happens at the engine's initial 48 kHz;
        // prepare() retains that backend rate and converts only its output.
        std::ifstream waveInput(mpc::contentPath("ti2-waves.t2w"));
        std::ifstream oscillatorInput(mpc::contentPath("ti2-oscillators.tables"));
        if(waveInput && oscillatorInput) {
            auto waves=std::make_unique<virion::ti2::WaveLibrary>();
            auto tables=std::make_unique<virion::ti2::OscillatorTables>();
            if(virion::ti2::loadWaveLibrary(waveInput,*waves) &&
               virion::ti2::loadOscillatorTables(oscillatorInput,*tables))
                {
                oscillatorsReady_=engine_.setTI2Waves(*waves) && engine_.setTI2OscillatorTables(*tables);
                if(oscillatorsReady_) {
                    for(unsigned identity=0;identity<nativeWaveAvailable_.size();++identity)nativeWaveAvailable_[identity]=waves->has(identity);
                    oscillatorVisualTables_=std::move(tables);
                }
            }
        }
    }
    static double masterVolumeDb(int setting) {
        if(setting<=kMasterVolumeUnity)
            return kMasterVolumeMinimumDb*(kMasterVolumeUnity-setting)/(kMasterVolumeUnity-1);
        return kMasterVolumeMaximumDb*(setting-kMasterVolumeUnity)/(kMasterVolumeMaximum-kMasterVolumeUnity);
    }
    static double masterOutputGain(int setting) {
        return setting==0?0.0:std::pow(10.0,masterVolumeDb(setting)/20.0);
    }
    static constexpr int audioJobFrames=256,maxThreadedBlockFrames=8192;
    static constexpr unsigned engineLateHealth=1u,voiceStealHealth=2u;
    using ControllerValues=std::array<int,15>;
    struct AudioSettings {
        ControllerValues controllers{},pendingControllers{};
        double bpm=120,width=1;
        int master=kMasterVolumeUnity,patchStatus=0;
        unsigned sourceMask=0;
        bool playing=false;
    };
    struct AudioRequest {
        uint64_t start=0;
        int frames=0,eventCount=0;
        bool applySettings=false,updatePatch=false,reset=false;
        double resetWidth=1;
        AudioSettings settings{};
        virion::Patch patch{};
        std::array<mpc::MidiEvent,kMaxMidiEvents> midi{};
    };
    struct RenderedFrame {
        uint64_t frame=0;
        float left=0,right=0;
    };
    static constexpr int maxAdaptiveHostBlock=128;
    static constexpr uint64_t maxAdaptiveDelay=256;
    struct ThreadedAudio {
        static constexpr size_t requestCapacity=64;
        static_assert(std::atomic<uint32_t>::is_always_lock_free,"audio retirement must remain lock-free");
        // Callback publishes the first source sample it has yet to read.
        alignas(64) std::atomic<uint32_t> retiredOutputBefore{0};
        std::atomic<uint32_t> renderedFrames{0};
        dsp_lab::rt::SpscQueue<AudioRequest,requestCapacity> requests;
        // Store stereo frames so tiny host blocks cost exactly the same
        // response space as a larger block containing the same samples.
        dsp_lab::rt::SpscQueue<RenderedFrame,2*maxThreadedBlockFrames> responses;
        std::atomic<bool> stop{false};
        std::thread worker;
        std::unique_ptr<VirionVoiceWorkers> voices;
        struct RoutedKey {uint32_t held=0;size_t bank=0;};
        std::array<RoutedKey,128> keys{};
        size_t nextBank=0;
        bool parallel=false;
        uint64_t nextFrame=0; // Callback only, in host-rate frames.
        uint32_t consumedFrames=0;
        int latency=0,prefill=0;
        bool adaptiveDelay=false,callbackRescue=false;
        std::atomic_flag renderOwned=ATOMIC_FLAG_INIT;
        std::atomic<bool> rescuePatch{false};
#ifdef VIRION_ADAPTER_TEST
        uint32_t playbackDelay=0;
        uint64_t rescuedBlocks=0;
        std::atomic<size_t> submitted{0};
        std::atomic<size_t> completed{0};
        std::atomic<uint64_t> expectedFrames{0},deliveredFrames{0},missingFrames{0},missingCallbacks{0};
        std::atomic<uint64_t> staleFrames{0},rejectedRequests{0},rejectedFrames{0},droppedResponseFrames{0};
        std::atomic<uint64_t> peakActiveNotes{0},finalActiveNotes{0},peakSynthesisVoices{0},finalSynthesisVoices{0};
        std::atomic<uint64_t> requestsWithVoiceSteals{0},renderNanoseconds{0},renderOverPeriod{0};
        std::atomic<uint64_t> expiredRequestsCoalesced{0},expiredFramesSkipped{0};
        std::atomic<bool> pauseRequested{false},paused{false};
#endif
    };
    template<class Apply>
    void forEachRenderBank(Apply&& apply) {
        apply(engine_);
        if(auto* voices=threadedAudio_?threadedAudio_->voices.get():nullptr)
            for(size_t i=1;i<voices->count();++i)apply(voices->bank(i));
    }
    size_t activeRenderNotes() const {
        size_t active=engine_.activePolyphonicNotes();
        if(threadedAudio_ && threadedAudio_->parallel)
            for(size_t i=1;i<threadedAudio_->voices->count();++i)
                active+=threadedAudio_->voices->bank(i).activePolyphonicNotes();
        return active;
    }
    void clearRoutedNotes() {
        if(threadedAudio_) {
            threadedAudio_->keys={};
            threadedAudio_->nextBank=0;
        }
    }
    void panicRenderBanks() {
        forEachRenderBank([](virion::Engine& bank){bank.panic();});
        clearRoutedNotes();
    }
    void releaseRenderBanks() {
        forEachRenderBank([](virion::Engine& bank){bank.allNotesOff();});
        clearRoutedNotes();
    }
    void noteOnRender(int note,int velocity) {
        if(note<0 || note>127)return;
        auto* audio=threadedAudio_.get();
        if(!audio || !audio->parallel) {engine_.noteOn(note,velocity);return;}
        auto& key=audio->keys[size_t(note)];
        if(!key.held) {
            const auto count=audio->voices->count();
            size_t best=virion::Engine::maxPolyphonicNotes+1;
            for(size_t offset=0;offset<count;++offset) {
                const size_t i=(audio->nextBank+offset)%count;
                auto& bank=audio->voices->bank(i);
                const auto active=bank.activePolyphonicNotes();
                if(active<best && active<bank.polyphonicNoteLimit()) {
                    best=active;
                    key.bank=i;
                }
            }
            if(best>virion::Engine::maxPolyphonicNotes)key.bank=audio->nextBank;
            audio->nextBank=(key.bank+1)%count;
        }
        if(key.held!=std::numeric_limits<uint32_t>::max())++key.held;
        audio->voices->bank(key.bank).noteOn(note,velocity);
    }
    void noteOffRender(int note,int velocity) {
        if(note<0 || note>127)return;
        auto* audio=threadedAudio_.get();
        if(!audio || !audio->parallel) {engine_.noteOff(note,velocity);return;}
        auto& key=audio->keys[size_t(note)];
        if(!key.held)return;
        --key.held;
        audio->voices->bank(key.bank).noteOff(note,velocity);
    }
    void resetRenderState(double width) {
        panicRenderBanks();
        forEachRenderBank([](virion::Engine& bank){bank.setSourcePhaseRoutingMask(0);});
        outputRate_.reset();
        width_=width;
        renderTempo_=-1;
        ready_.store(false,std::memory_order_release);
    }
    void applyRenderSettings(const AudioSettings& settings,const virion::Patch* patch,bool reset,double resetWidth) {
        if(reset)resetRenderState(resetWidth);
        if(patch) {
            int status=settings.patchStatus;
            bool nextReady=status==0;
            forEachRenderBank([&](virion::Engine& bank) {
                bank.setSourcePhaseRoutingMask(settings.sourceMask);
                if(status==0 && !bank.setPatch(*patch))nextReady=false;
            });
            if(!nextReady && status==0)status=5;
            resourceStatus_.store(status,std::memory_order_release);
            if(threadedAudio_ && threadedAudio_->voices) {
                auto& audio=*threadedAudio_;
                const bool parallel=nextReady && engine_.supportsParallelVoiceBanks();
                if(parallel!=audio.parallel) {
                    // A coupled patch must own one note history. Clear held
                    // routing on transitions and keep the main effects tail.
                    releaseRenderBanks();
                    for(size_t i=1;i<audio.voices->count();++i)audio.voices->bank(i).resetVoiceAssignment();
                    audio.parallel=parallel;
                    voiceBanksActive_.store(parallel?unsigned(audio.voices->count()):1u,std::memory_order_release);
                    visualDirty_.store(true,std::memory_order_release);
                }
            }
            if(!nextReady || !ready_.load(std::memory_order_relaxed)) {
                panicRenderBanks();
                for(size_t i=0;i<settings.controllers.size();++i)applySoftController(i,settings.controllers[i]);
                outputRate_.reset();
            }
            ready_.store(nextReady,std::memory_order_release);
        }
        for(size_t i=0;i<settings.pendingControllers.size();++i)
            if(settings.pendingControllers[i]>=0)applySoftController(i,settings.pendingControllers[i]);
        if(settings.bpm!=renderTempo_) {
            forEachRenderBank([&](virion::Engine& bank){bank.setTempo(settings.bpm);});
            renderTempo_=settings.bpm;
        }
        if(wasPlaying_ && !settings.playing)releaseRenderBanks();
        wasPlaying_=settings.playing;
    }
    static int softMidiIndex(const mpc::MidiEvent& event) {
        if(event.isAftertouch())return 13;
        if(!event.isController())return -1;
        if(event.controller()==7)return 14;
        const auto it=std::find(virion::tiMatrixControllers.begin(),virion::tiMatrixControllers.end(),
                                unsigned(event.controller()));
        return it<virion::tiMatrixControllers.begin()+13?int(it-virion::tiMatrixControllers.begin()):-1;
    }
    void observeSoftMidi(const mpc::MidiEvent& event,int controller) {
        if(event.isAllNotesOff() && event.controller()==120) {
            for(auto& value:softControllers_)value.store(0,std::memory_order_release);
            softControllers_.back().store(127,std::memory_order_release);
        } else if(controller>=0) {
            softControllers_[size_t(controller)].store(event.isAftertouch()?event.data[1]:event.controllerValue(),
                                                       std::memory_order_release);
        }
    }
    void renderAudio(float* left,float* right,int frames,const mpc::MidiEvent* midi,int events,
                     const AudioSettings& settings,bool direct) {
        // The worker has no host-facing calls or borrowed host buffers.
        const auto span=[&](int begin,int end) {
            renderAudioSpan(left,right,begin,end,settings.width,direct?getInt(kMasterVolumeIndex):settings.master);
        };
        int position=0;
        for(int i=0;i<events;++i) {
            const auto& event=midi[i];
            const int end=std::clamp(event.sampleOffset,position,frames);
            span(position,end);
            position=end;
            const int controller=softMidiIndex(event);
            if(direct)observeSoftMidi(event,controller);
            if(event.isNoteOn()) {
                if(ready_.load(std::memory_order_relaxed))noteOnRender(event.note(),event.velocity());
            } else if(event.isNoteOff())noteOffRender(event.note(),event.velocity());
            else if(event.isPitchBend())
                forEachRenderBank([&](virion::Engine& bank){bank.midiPitchBend(event.pitchBend()/8192.0);});
            else if(event.isAllNotesOff()) {
                if(event.controller()==120) {
                    panicRenderBanks();
                    outputRate_.clearHistory();
                } else releaseRenderBanks();
            } else if(controller>=0)applySoftController(size_t(controller),event.isAftertouch()?event.data[1]:event.controllerValue());
            else if(event.isController())
                forEachRenderBank([&](virion::Engine& bank){bank.midiController(event.controller(),event.controllerValue()/127.0);});
        }
        span(position,frames);
        bool stole=false;
        forEachRenderBank([&](virion::Engine& bank){stole=bank.consumeVoiceSteal() || stole;});
#ifdef VIRION_ADAPTER_TEST
        if(stole && !direct)threadedAudio_->requestsWithVoiceSteals.fetch_add(1,std::memory_order_relaxed);
#endif
        if(stole && nativeTabs_)
            audioHealthEvents_.fetch_or(voiceStealHealth,std::memory_order_relaxed);
    }
    static size_t expiredOutputPrefix(const ThreadedAudio& audio,uint64_t start,size_t frames) noexcept {
        // Use a 32-bit cursor on the callback. A playable request is within
        // the bounded queue/latency window, so a backward distance is outside
        // the forward half-range even when the cursor wraps.
        const uint32_t distance=audio.retiredOutputBefore.load(std::memory_order_acquire)-uint32_t(start);
        return distance<=uint32_t(std::numeric_limits<int32_t>::max())?std::min(frames,size_t(distance)):0;
    }
    static bool canCoalesceExpired(const AudioRequest& first,const AudioRequest& next) noexcept {
        if(next.frames<=0 || next.eventCount || next.reset || next.updatePatch)return false;
        if(first.settings.width!=next.settings.width || first.settings.master!=next.settings.master)return false;
        if(!next.applySettings)return true;
        if(first.settings.bpm!=next.settings.bpm || first.settings.playing!=next.settings.playing)return false;
        return std::all_of(next.settings.pendingControllers.begin(),next.settings.pendingControllers.end(),
            [](int value){return value<0;});
    }
    void renderThreadedRequest(ThreadedAudio& audio,const AudioRequest* request,size_t queued,
                               float* left,float* right) {
        // Coalesce a snapshot of expired work. A playable block keeps
        // its own publish point and never waits to fill a larger batch.
        const auto expired=expiredOutputPrefix(audio,request->start,audioJobFrames);
        size_t frames=unsigned(request->frames),requestCount=1;
        while(requestCount<queued && frames<expired) {
            const auto& next=request[requestCount];
            if(next.start!=request->start+frames || unsigned(next.frames)>expired-frames ||
               !canCoalesceExpired(*request,next))break;
            frames+=unsigned(next.frames);
            ++requestCount;
        }
#ifdef VIRION_ADAPTER_TEST
        const auto renderStart=std::chrono::steady_clock::now();
#endif
        if(request->applySettings) {
            applyRenderSettings(request->settings,request->updatePatch?&request->patch:nullptr,request->reset,request->resetWidth);
            if(audio.callbackRescue && (request->updatePatch || request->reset)) {
                const auto& patch=engine_.patch();
                audio.rescuePatch.store(ready_.load(std::memory_order_acquire) &&
                    patch.oscillator1==virion::Waveform::sine && patch.oscillator2==virion::Waveform::sine &&
                    patch.oscillator3Level==0 && !patch.tiModulation.enabled &&
                    patch.filter1Mode==virion::FilterMode::bypass && patch.filter2Mode==virion::FilterMode::bypass &&
                    engine_.unisonVoicesPerNote()==1 && engine_.supportsParallelVoiceBanks(),
                    std::memory_order_release);
            }
        }
        renderAudio(left,right,int(frames),request->midi.data(),
                    request->eventCount,request->settings,false);
#ifdef VIRION_ADAPTER_TEST
        const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now()-renderStart).count();
        audio.renderNanoseconds.fetch_add(uint64_t(elapsed),std::memory_order_relaxed);
        if(double(elapsed)*hostRate_>double(frames)*1e9)
            audio.renderOverPeriod.fetch_add(1,std::memory_order_relaxed);
#endif
        size_t done=expiredOutputPrefix(audio,request->start,frames);
        const size_t expiredFrames=done;
#ifdef VIRION_ADAPTER_TEST
        audio.expiredFramesSkipped.fetch_add(done,std::memory_order_relaxed);
        audio.staleFrames.fetch_add(done,std::memory_order_relaxed);
#endif
        while(done<frames) {
            size_t available=0;
            auto* result=audio.responses.tryReserve(available);
            if(!result) {
#ifdef VIRION_ADAPTER_TEST
                audio.droppedResponseFrames.fetch_add(frames-done,std::memory_order_relaxed);
#endif
                break;
            }
            const size_t count=std::min(available,frames-done);
            for(size_t i=0;i<count;++i)
                result[i]={request->start+done+i,left[done+i],right[done+i]};
            audio.responses.publish(count);
            done+=count;
        }
        audio.requests.consume(requestCount);
        if(audio.adaptiveDelay)
            audio.renderedFrames.fetch_add(uint32_t(done-expiredFrames),std::memory_order_release);
#ifdef VIRION_ADAPTER_TEST
        audio.expiredRequestsCoalesced.fetch_add(requestCount-1,std::memory_order_relaxed);
        // Request-boundary samples, not an exhaustive within-request peak.
        const auto active=uint64_t(activeRenderNotes());
        const auto synthesis=active*engine_.unisonVoicesPerNote();
        audio.peakActiveNotes.store(std::max(active,audio.peakActiveNotes.load(std::memory_order_relaxed)),std::memory_order_relaxed);
        audio.finalActiveNotes.store(active,std::memory_order_relaxed);
        audio.peakSynthesisVoices.store(std::max(synthesis,audio.peakSynthesisVoices.load(std::memory_order_relaxed)),std::memory_order_relaxed);
        audio.finalSynthesisVoices.store(synthesis,std::memory_order_relaxed);
        audio.completed.fetch_add(requestCount,std::memory_order_release);
#endif
    }
    void runEngineThread(ThreadedAudio& audio) {
        mpc::ScopedDenormalsOff denormalsOff;
        std::array<float,audioJobFrames> left{},right{};
        while(!audio.stop.load(std::memory_order_acquire)) {
#ifdef VIRION_ADAPTER_TEST
            const bool paused=audio.pauseRequested.load(std::memory_order_acquire);
            audio.paused.store(paused,std::memory_order_release);
            if(paused) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                continue;
            }
#endif
            const bool ownsEngine=!audio.callbackRescue || !audio.renderOwned.test_and_set(std::memory_order_acquire);
            const AudioRequest* request=nullptr;
            if(ownsEngine) {
                size_t queued=0;
                request=audio.requests.tryPeek(queued);
                if(request)renderThreadedRequest(audio,request,queued,left.data(),right.data());
                if(audio.callbackRescue)audio.renderOwned.clear(std::memory_order_release);
            }
            if(!request)std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }
    void readThreadedAudio(mpc::ProcessContext& ctx,ThreadedAudio& audio) {
        std::fill_n(ctx.outputs[0],ctx.numFrames,0.f);
        std::fill_n(ctx.outputs[1],ctx.numFrames,0.f);
        const uint64_t delay=unsigned(audio.latency),end=audio.nextFrame+unsigned(ctx.numFrames);
        if(end<=delay)return;
        const uint64_t first=audio.nextFrame>delay?audio.nextFrame-delay:0,last=end-delay;
        uint64_t delivered=0;
        uint64_t stale=0;
        size_t available=0;
        while(const auto* result=audio.responses.tryPeek(available)) {
            if(result[0].frame>=last)break;
            // Response frame numbers are increasing even when a request or
            // response was dropped. Skip the stale prefix before copying.
            size_t count=0;
            while(count<available && result[count].frame<first)++count;
            const size_t firstDelivered=count;
            stale+=count;
            for(;count<available && result[count].frame<last;++count) {
                const auto& sample=result[count];
                const size_t index=size_t(sample.frame+delay-audio.nextFrame);
                ctx.outputs[0][index]=sample.left;
                ctx.outputs[1][index]=sample.right;
            }
            delivered+=count-firstDelivered;
            audio.responses.consume(count);
        }
        audio.retiredOutputBefore.store(uint32_t(last),std::memory_order_release);
        accountThreadedOutput(audio,last-first,delivered,stale);
    }
    void accountThreadedOutput(ThreadedAudio& audio,uint64_t expected,uint64_t delivered,uint64_t stale) {
        const auto missing=expected-delivered;
        if(missing && nativeTabs_)audioHealthEvents_.fetch_or(engineLateHealth,std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
        audio.expectedFrames.fetch_add(expected,std::memory_order_relaxed);
        audio.deliveredFrames.fetch_add(delivered,std::memory_order_relaxed);
        audio.missingFrames.fetch_add(missing,std::memory_order_relaxed);
        audio.missingCallbacks.fetch_add(missing!=0,std::memory_order_relaxed);
        audio.staleFrames.fetch_add(stale,std::memory_order_relaxed);
#else
        (void)audio;
        (void)stale;
#endif
    }
    using AudioClock=std::chrono::steady_clock;
    bool rescueAdaptiveBlock(ThreadedAudio& audio,uint64_t oldest,uint32_t previousPublication) {
        if(audio.voices || audio.renderOwned.test_and_set(std::memory_order_acquire))return false;
        bool rescued=false;
        if(audio.rescuePatch.load(std::memory_order_acquire) &&
           audio.renderedFrames.load(std::memory_order_acquire)==previousPublication) {
            const auto* request=audio.requests.tryPeek();
            if(request && request->start>=oldest && request->frames>0 && request->frames<=32 &&
               !request->reset && !request->updatePatch && engine_.polyphonicNoteLimit()<=16 &&
               // All Sound Off resets the effects bus and SRC history.
               std::none_of(request->midi.begin(),request->midi.begin()+request->eventCount,
                   [](const mpc::MidiEvent& event){return event.isAllNotesOff() && event.controller()==120;})) {
                std::array<float,32> left{},right{};
                renderThreadedRequest(audio,request,1,left.data(),right.data());
#ifdef VIRION_ADAPTER_TEST
                ++audio.rescuedBlocks;
#endif
                rescued=true;
            }
        }
        audio.renderOwned.clear(std::memory_order_release);
        return rescued;
    }
    void readAdaptiveAudio(mpc::ProcessContext& ctx,ThreadedAudio& audio,bool accepted,
                           AudioClock::time_point deadline) {
        const int prefill=std::min(audio.prefill,ctx.numFrames);
        audio.prefill-=prefill;
        const int needed=ctx.numFrames-prefill;
        std::fill_n(ctx.outputs[0],ctx.numFrames,0.f);
        std::fill_n(ctx.outputs[1],ctx.numFrames,0.f);
        const auto end=audio.nextFrame+unsigned(ctx.numFrames);
        const auto oldest=audio.nextFrame>maxAdaptiveDelay?audio.nextFrame-maxAdaptiveDelay:0;
        uint32_t stale=0;
        int position=prefill;
        if(accepted && needed) {
            bool rescueChecked=false;
            for(;;) {
                // Keep late samples in order, up to the playback-age limit.
                const auto published=audio.renderedFrames.load(std::memory_order_acquire);
                auto remaining=published-audio.consumedFrames;
                while(remaining) {
                    size_t contiguous=0;
                    const auto* result=audio.responses.tryPeek(contiguous);
                    const auto span=std::min<size_t>(remaining,contiguous);
                    size_t expired=0;
                    while(expired<span && result[expired].frame<oldest)++expired;
                    if(!expired)break;
                    audio.responses.consume(expired);
                    audio.consumedFrames+=uint32_t(expired);
                    stale+=uint32_t(expired);
                    remaining-=uint32_t(expired);
                    if(expired<span)break;
                }
                if(audio.callbackRescue && !rescueChecked && remaining<unsigned(needed) &&
                   audio.rescuePatch.load(std::memory_order_acquire) && AudioClock::now()<deadline) {
                    rescueChecked=true;
                    if(rescueAdaptiveBlock(audio,oldest,published))continue;
                }
                if(remaining>=unsigned(needed) || AudioClock::now()>=deadline) {
                    auto toCopy=std::min(remaining,unsigned(needed));
                    while(toCopy) {
                        size_t contiguous=0;
                        const auto* result=audio.responses.tryPeek(contiguous);
                        const auto count=std::min<size_t>(toCopy,contiguous);
#ifdef VIRION_ADAPTER_TEST
                        const auto outputFrame=audio.nextFrame+unsigned(position);
                        audio.playbackDelay=uint32_t(outputFrame>result[0].frame?outputFrame-result[0].frame:0);
#endif
                        for(size_t i=0;i<count;++i) {
                            ctx.outputs[0][position]=result[i].left;
                            ctx.outputs[1][position++]=result[i].right;
                        }
                        audio.responses.consume(count);
                        audio.consumedFrames+=uint32_t(count);
                        toCopy-=uint32_t(count);
                    }
                    break;
                }
                std::this_thread::yield();
            }
        }
        // Once a source frame is too old for the next callback, the worker
        // can advance synthesis without spending time publishing that sample.
        audio.retiredOutputBefore.store(uint32_t(end>maxAdaptiveDelay?end-maxAdaptiveDelay:0),
                                        std::memory_order_release);
        accountThreadedOutput(audio,unsigned(needed),unsigned(position-prefill),stale);
    }
    void processThreadedAudio(mpc::ProcessContext& ctx,ThreadedAudio& audio) {
        const auto deadline=audio.adaptiveDelay?AudioClock::now()+std::chrono::microseconds(
            int64_t(2.0e6*std::min(ctx.numFrames,maxAdaptiveHostBlock)/hostRate_)):AudioClock::time_point{};
        if(!audio.adaptiveDelay)readThreadedAudio(ctx,audio);
        bool accepted=true;
        int begin=0,event=0;
        const int eventCount=std::clamp(ctx.numMidiEvents,0,int(kMaxMidiEvents));
        do {
            const int end=begin+std::min(ctx.numFrames-begin,audioJobFrames);
            // Keep queued MIDI and DSP state even after the corresponding PCM
            // expires. The output age limit is independent of request capacity.
            auto* request=audio.requests.tryReserve();
            if(!request) {
                accepted=false;
#ifdef VIRION_ADAPTER_TEST
                audio.rejectedRequests.fetch_add(1,std::memory_order_relaxed);
                audio.rejectedFrames.fetch_add(unsigned(ctx.numFrames-begin),std::memory_order_relaxed);
#endif
                if(!audio.adaptiveDelay || event<eventCount) {
                    // MIDI lost at true saturation can leave stuck notes.
                    // Reset before the next admitted block.
                    audioResetPending_=true;
                    audioPatchPending_=audioPatchKnown_;
                    resetWidth_=audioSettings_.width;
                    for(;event<eventCount;++event)
                        observeSoftMidi(ctx.midi[event],softMidiIndex(ctx.midi[event]));
                } else if(begin==0) {
                    // Audio-only overflow leaves voices intact. Retry controller
                    // edits consumed for this callback unless a newer edit won.
                    for(size_t i=0;i<softControllerPending_.size();++i) {
                        const int value=audioSettings_.pendingControllers[i];
                        int empty=-1;
                        if(value>=0)
                            softControllerPending_[i].compare_exchange_strong(empty,value,std::memory_order_relaxed);
                    }
                }
                break;
            }
            request->start=audio.nextFrame+unsigned(begin);
            request->frames=end-begin;
            request->applySettings=begin==0;
            request->updatePatch=audioPatchPending_;
            request->reset=audioResetPending_;
            request->resetWidth=resetWidth_;
            request->settings=audioSettings_;
            if(audioPatchPending_)request->patch=audioPatch_;
            audioPatchPending_=false;
            audioResetPending_=false;
            request->eventCount=0;
            for(;event<eventCount;++event) {
                const auto& midi=ctx.midi[event];
                const int offset=std::clamp(midi.sampleOffset,begin,ctx.numFrames);
                if(offset>end)break;
                auto& copy=request->midi[size_t(request->eventCount++)];
                copy=midi;
                copy.sampleOffset=offset-begin;
                observeSoftMidi(midi,softMidiIndex(midi));
            }
            audio.requests.publish();
#ifdef VIRION_ADAPTER_TEST
            ++audio.submitted;
#endif
            begin=end;
        } while(begin<ctx.numFrames);
        if(audio.adaptiveDelay)readAdaptiveAudio(ctx,audio,accepted,deadline);
        audio.nextFrame+=unsigned(ctx.numFrames);
        if(ctx.numMidiEvents>eventCount) {
            audioResetPending_=true;
            audioPatchPending_=audioPatchKnown_;
            resetWidth_=audioSettings_.width;
        }
    }
    void renderAudioSpan(float* l,float* r,int begin,int end,double target,int masterSetting) {
        if(end<=begin)return;
        if(!ready_){std::fill(l+begin,l+end,0);std::fill(r+begin,r+end,0);return;}
        outputRate_.render(l+begin,r+begin,size_t(end-begin),[&](float* left,float* right,size_t count) {
            if(threadedAudio_ && threadedAudio_->parallel)threadedAudio_->voices->render(left,right,count);
            else engine_.render(left,right,count);
        });
        for(int i=begin;i<end;++i) {
            width_=target+(width_-target)*widthDecay_;
            const double mid=(l[i]+r[i])*.5,side=(l[i]-r[i])*.5*width_;
            l[i]=float(mid+side);r[i]=float(mid-side);
        }
        if(masterSetting!=masterSetting_) {
            masterSetting_=masterSetting;
            masterTarget_=masterOutputGain(masterSetting);
        }
        if(masterGain_==1.0 && masterTarget_==1.0)return;
        for(int i=begin;i<end;++i) {
            using namespace dsp_lab::runtime;
            masterGain_=smooth<double,SmoothingForm::decay,Settle::absoluteTolerance>(
                masterGain_,masterTarget_,widthDecay_,1e-7);
            l[i]=float(l[i]*masterGain_);
            r[i]=float(r[i]*masterGain_);
        }
    }
    // Resource libraries outlive the engine pointers installed above.
    VirionPresetLibrary presetLibrary_;
    std::vector<uint8_t> presetState_;
    std::array<int,3> sourceTypes_{},sourceShapes_{},sourceModes_{};
    std::array<std::atomic<uint32_t>,3> sourceCache_{};
    std::array<std::atomic<bool>,3> pendingWavetableSelection_{},pendingWavetableChoice_{},pendingNativeWavetableControl_{},pendingSourceType_{},pendingClassicShape_{},pendingClassicWidth_{},pendingClassicDual_{};
    std::array<std::atomic<int>,3> pendingOscillatorType_{};
    std::array<std::atomic<bool>,3> pendingWavetableOptInState_{};
    std::atomic<bool> pendingWavetableFMMode_{false};
    std::array<std::atomic<bool>,2> pendingClassicFollow_{};
    std::atomic<bool> pendingFilterOffset_{false};
    std::array<std::atomic<uint32_t>,kChoicePanelBindings.size()> pendingChoiceCommands_{};
    std::atomic<bool> pendingChoiceCommandsAny_{false};
    std::atomic<unsigned> choiceRestoreDepth_{0};
    std::atomic_flag choiceCommandGate_=ATOMIC_FLAG_INIT;
    static_assert(std::atomic<std::thread::id>::is_always_lock_free,"choice command ownership must remain lock-free");
    std::atomic<std::thread::id> oscillatorTypePublishingThread_{};
    std::atomic<std::thread::id> applyingChoiceThread_{};
    std::atomic<int> applyingChoiceTarget_{-1};
    std::array<std::atomic<float>,kArpStepParameters.size()> processedArpNormals_{};
    std::atomic<unsigned> arpStepEditSequence_{0};
    inline static constexpr auto kArpKnobForParameter=[] {
        std::array<int,kParamCount> result{};
        for(auto& index:result)index=-1;
        for(size_t step=0;step<kArpVelocityKnobParameters.size();++step) {
            result[size_t(kArpStepParameters[3*step+1])]=kArpVelocityKnobParameters[step];
            result[size_t(kArpStepParameters[3*step+2])]=kArpVelocityKnobParameters[step];
        }
        return result;
    }();
    std::atomic<bool> syncingClassic_{false};
    std::atomic<int> publishingParameter_{-1};
    std::atomic<bool> nativeResourcesMissing_{false};
    std::atomic<int> pendingBrowserRow_{-1},pendingBrowserDelta_{0};
    std::atomic<int> committedProgram_{0},pendingPresetHeader_{-1};
    std::atomic<bool> loadingBrowser_{false},browserDisplayDirty_{false};
    int browserCategory_=0,browserPage_=0;
    virion::WavetableLibrary waves_;
    virion::ClassicWaveLibrary classic_;
    std::unique_ptr<const virion::ti2::OscillatorTables> oscillatorVisualTables_;
    virion::ti2::EnvelopeTables envelopeVisualTables_{};
    virion::ArpPatternLibrary arp_;
    virion::Engine engine_;
    virion::NativeOutputRate outputRate_;
    bool oscillatorsReady_=false,denseTablePaths_=false,factoryPresetFiles_=false;
    std::array<bool,100> nativeWaveAvailable_{};
    std::array<float,kParamCount> last_{},snapshot_{},normalized_{};
    std::unique_ptr<ThreadedAudio> threadedAudio_;
    AudioSettings audioSettings_{};
    virion::Patch audioPatch_{};
    bool audioPatchPending_=false,audioPatchKnown_=false,audioResetPending_=false,adaptivePolyphony_=false;
    double resetWidth_=1,renderTempo_=-1,lastTempo_=-1,width_=1,widthDecay_=0,hostRate_=48000;
    double masterGain_=1,masterTarget_=1;
    int masterSetting_=kMasterVolumeUnity;
    std::atomic<bool> ready_{false};
    static_assert(std::atomic<unsigned>::is_always_lock_free,"audio health events must remain lock-free");
    std::atomic<unsigned> audioHealthEvents_{0},voiceBanksActive_{1};
    bool wasPlaying_=false;
    bool filtersReady_=false,wavesReady_=false,classicReady_=false,arpReady_=false,envelopeReady_=false;
    inline static constexpr auto kFactoryTransientParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:kVisualBank0)result[size_t(index)]=true;
        for(const int index:kVisualBank1)result[size_t(index)]=true;
        for(const int index:kScopeWindowParameters)result[size_t(index)]=true;
        for(const int index:kNativeCurveEndParameters)result[size_t(index)]=true;
        result[kVisualFrameIndex]=true;result[kNativeCurveTimeIndex]=true;
        result[kSettingsHealthIndex]=true;
        result[kNativeFilterPreviewIndex]=true;result[kNativeFilterFrameIndex]=true;
        for(const auto& bank:kAllNativeFilterPreviewParameters)for(const int index:bank)result[size_t(index)]=true;
        for(const auto& source:kNativeTableParameters)for(const int index:source)result[size_t(index)]=true;
        for(const int index:kNativeTableAvailableParameters)result[size_t(index)]=true;
        for(const int index:kNativeTableSingleParameters)result[size_t(index)]=true;
        for(const auto& source:kNativeTablePathParameters)for(const int index:source)result[size_t(index)]=true;
        for(int index:kProjectSettings)result[size_t(index)]=true;
        result[kUIPageIndex]=true;result[kUINavigationOpenIndex]=true;
        result[kMonoSwitchIndex]=true;result[kLastMonoModeIndex]=true;
        for(const int index:kUIQLinkParameters)result[size_t(index)]=true;
        for(const int index:kArpVelocityKnobParameters)result[size_t(index)]=true;
        for(const int index:kUIGraphRequestParameters)result[size_t(index)]=true;
        for(const auto& binding:kSharedKnobs)for(const int index:{binding.knob,binding.caption,binding.readout})result[size_t(index)]=true;
        for(const auto& binding:kLfoWaveBindings)result[size_t(binding.editor)]=true;
        // The browser derives these outputs from its current page and library.
        for(const int index:kBrowserRows)result[size_t(index)]=true;
        result[kBrowserCountIndex]=true;result[kBrowserStatusIndex]=true;
        result[kBrowserCommandIndex]=true;
        for(const int index:{kSharedChoiceOpen,kSharedChoiceCursor,kSharedChoiceCommand,
                             kSharedChoiceConfirm,kSharedChoicePage,kSharedChoiceTitle,kSharedChoiceCount,kMatrixNativeView})
            result[size_t(index)]=true;
        for(const int index:kSharedChoiceRows)result[size_t(index)]=true;
        for(const int index:kMatrixQLinks)result[size_t(index)]=true;
        result[kTIMatrixOptionPick]=true;
        for(const int index:kTIMatrixOptionRows)result[size_t(index)]=true;
        for(const auto& controls:kMatrixChoiceControls) {
            result[size_t(controls.cursor)]=true;result[size_t(controls.page)]=true;
        }
        for(int index=0;index<kParamCount;++index)
            if(virion_ti_matrix::addresses[size_t(index)].field!=virion_ti_matrix::Field::none)
                result[size_t(index)]=true;
        for(size_t panel=0;panel<kChoicePanelBindings.size();++panel)if(kMatrixChoiceGroup[panel]>=kTIFirstMatrixChoiceGroup) {
            const auto& choice=kChoicePanelBindings[panel];
            for(int index:{choice.open,choice.page,choice.cursor,choice.confirm})result[size_t(index)]=true;
        }
        return result;
    }();
    inline static constexpr auto kFactoryParameterCount=[] {
        size_t count=0;
        for(const bool transient:kFactoryTransientParameters)if(!transient)++count;
        return count;
    }();
    inline static constexpr auto kFactoryProgramParameters=[] {
        std::array<int,kFactoryParameterCount> indices{};
        size_t count=0;
        for(int index=0;index<kParamCount;++index)
            if(!kFactoryTransientParameters[size_t(index)])indices[count++]=index;
        return indices;
    }();
    inline static constexpr auto kMainPresetReadbacks=[] {
        std::array<bool,kParamCount> readbacks{};
        for(int index:kUIPageQLinkTargets[0])if(index>=0)readbacks[size_t(index)]=true;
        readbacks[0]=true; // Master is a direct control, outside the Q-Link grid.
        readbacks[kBrowserCurrentIndex]=true;
        readbacks[kUIBrowserOpenIndex]=true;
        return readbacks;
    }();
    inline static constexpr auto kMainOverviewReadbacks=[] {
        std::array<bool,kParamCount> readbacks{};
        for(int index:kMainOverviewParameters)readbacks[size_t(index)]=true;
        return readbacks;
    }();
    struct CompactProgram {
        std::array<uint64_t,(kFactoryParameterCount+63)/64> mask{};
        size_t firstOverride=0;
    };
    std::array<float,kFactoryParameterCount> programDefaults_{};
    std::vector<CompactProgram> compactPrograms_;
    std::vector<float> programOverrides_;
    inline static constexpr auto kQLinkSafeParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:kEditableParameters)result[size_t(index)]=true;
        for(const int index:kOscillatorTypeParameters)result[size_t(index)]=true;
        for(const auto& binding:kLfoWaveBindings)result[size_t(binding.editor)]=true;
        return result;
    }();
    std::array<std::atomic<bool>,kParamCount> pendingHostUpdates_{};
    std::atomic<bool> pendingHostUpdatesAny_{false},browserRowsDirty_{false};
    std::atomic<uint64_t> uiBindingGeneration_{1};
    struct SoftEditBinding {
        std::atomic<uint64_t> generation{0};
        std::atomic<int> target{virion_ti_soft::unavailable};
    };
    std::array<SoftEditBinding,virion_ti_soft::count> softArmed_{};
    std::array<std::atomic<int>,15> softControllers_{},softControllerPending_{};
    std::array<std::atomic<uint64_t>,16> proxyMirrorGeneration_{};
    std::array<std::atomic<int>,16> proxyMirrorTarget_{};
    inline static constexpr auto kSharedKnobSlots=[] {
        std::array<int,kParamCount> result{};
        for(auto& slot:result)slot=-1;
        for(size_t slot=0;slot<kSharedKnobs.size();++slot) {
            const auto& binding=kSharedKnobs[slot];
            for(const int index:{binding.knob,binding.caption,binding.readout})result[size_t(index)]=int(slot);
        }
        return result;
    }();
    inline static constexpr auto kSharedKnobInputs=[] {
        std::array<bool,kParamCount> result{};
        for(const auto& binding:kSharedKnobs) {
            result[size_t(binding.selector)]=true;
            if(binding.shape>=0)result[size_t(binding.shape)]=true;
            for(const auto& mode:binding.modes)if(mode.target>=0)result[size_t(mode.target)]=true;
        }
        return result;
    }();
    std::array<std::atomic<int>,kSharedKnobs.size()> sharedKnobMirrors_{};
    std::atomic<int> publishingProxyIndex_{-1};
    std::atomic<std::thread::id> publishingProxyThread_{};
    std::array<std::atomic<float>,kParamCount> visualObserved_{};
    inline static constexpr auto kGraphInputParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:kPatchParameters)result[size_t(index)]=true;
        for(const auto* group:{&kSourceTypeParameters,&kSourceShapeParameters,&kOscillatorTypeParameters,
            &kClassicUIShapeParameters,&kClassicUIWidthParameters,&kClassicDualParameters,
            &kOscillatorNativeRequiredParameters,&kWavetableNativeOptInParameters})
            for(const int index:*group)result[size_t(index)]=true;
        result[kFilterGraphOffsetIndex]=true;result[kWavetableFMModeUIIndex]=true;
        for(const auto& binding:kLfoWaveBindings)result[size_t(binding.editor)]=true;
        return result;
    }();
    inline static constexpr auto kWorkerVisualParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:virion_native_graph::parameters())result[size_t(index)]=true;
        for(const int index:kScopeWindowParameters)result[size_t(index)]=true;
        result[kNativeCurveTimeIndex]=true;result[kNativeFilterPreviewIndex]=true;result[kNativeFilterFrameIndex]=true;
        result[kPatchComplexityIndex]=true;result[kPatchCapacityIndex]=true;result[kPatchFxIndex]=true;result[kPatchNoteLimitIndex]=true;
        for(const auto& bank:kAllNativeFilterPreviewParameters)for(const int index:bank)result[size_t(index)]=true;
        return result;
    }();
    inline static constexpr auto kNativeTableVisualParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const auto& source:kNativeTableParameters)for(const int index:source)result[size_t(index)]=true;
        for(const int index:kNativeTableAvailableParameters)result[size_t(index)]=true;
        for(const int index:kNativeTableSingleParameters)result[size_t(index)]=true;
        for(const auto& source:kNativeTablePathParameters)for(const int index:source)result[size_t(index)]=true;
        return result;
    }();
    int hostUpdateCursor_=0;
    std::atomic<bool> hostReady_{false};
    std::atomic<double> visualTempo_{120};
    std::atomic<int> resourceStatus_{0};
    std::array<float,virion_native_graph::pointCount> visualBuffer_{};
    std::array<std::array<float,virion_native_graph::nativeFilterPreviewPoints.size()>,2> filterPreviewValues_{};
    struct FilterVisualCache {
        virion_native_graph::Inputs key{};
        std::array<double,virion_visual::filterPoints+1> values{};
        std::array<bool,virion_visual::filterPoints+1> present{};
        std::optional<virion_visual::ConfiguredFilterResponse> configured;
        bool valid=false,measured=false;
    };
    // Display-worker ownership only; no audio state or serialized data.
    std::array<FilterVisualCache,2> filterVisualCache_{};
    struct TableSurface {
        std::array<float,(kNativeTableLayers+1)*kNativeTablePoints> points{};
        const virion::ti2::WaveLibrary* decoded=nullptr;
        unsigned identity=virion::WavetableLibrary::tableCount;
        bool available=false,single=false;
    };
    std::array<TableSurface,3> visualTables_{};
    std::array<float,3> visualWindows_{};
    // Worker-owned transfer: 0 idle, 1 delivering notifications, 5 computing.
    std::atomic<uint64_t> visualEpoch_{0},visualFrameEpoch_{0};
    std::atomic<uint64_t> visualRevision_{0},visualPublishedRevision_{~uint64_t(0)};
    std::atomic<uint64_t> presetVisualRevision_{0};
    std::atomic<unsigned> nativeGraphDemand_{0};
    std::atomic<int> visualTransferState_{0};
#ifdef VIRION_ADAPTER_TEST
    std::atomic<uint64_t> hostUpdateScanCount_{0},browserRefreshCount_{0},visualWorkerTicks_{0};
    std::atomic<uint64_t> visualComputeCount_{0};
    std::array<std::atomic<uint64_t>,2> visualFilterEvaluations_{};
    std::array<std::atomic<uint64_t>,2> visualFilterConfigurations_{};
    void (*parameterObserver_)(int)=nullptr;
#endif
    std::atomic<bool> stopVisuals_{false},visualDirty_{true},adaptivePolicyActive_{false};
    std::atomic<double> visualRate_{48000};
    std::vector<int> canonicalHostParameters_,projectedHostParameters_;
    std::atomic<int> matrixChoiceOwner_{-1},sharedChoiceOwner_{-1};
    bool hostProjectionValid_=true;
    std::array<bool,kMatrixChoiceControls.size()> sharedMatrixChoices_{};
    std::atomic<unsigned> tiMatrixEditSequence_{0};
    std::atomic<bool> tiMatrixReadbacksDirty_{false};
    std::atomic<std::thread::id> tiMatrixRestoreThread_{};
    bool tiMatrixInputsRestored_=false;
    bool savedSharedChoiceOpen_=false;
    int savedSharedChoiceOwner_=-1,savedSharedChoiceCursor_=0;
    const bool nativeTabs_;
    const bool automaticGraphs_;
    std::thread visualThread_;
};

// Virion handles preset selection and scopes bulk restores while the SDK
// performs scalar state restoration. Program chunks omit project-only gain.
static VstIntPtr virionDispatcher(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr value,void* ptr,float opt) {
    // Chunk selectors, program numbers and pin indices belong to the SDK
    // dispatcher. Only the parameter-index operations cross the skin mapping.
    if(effect && effect->object) {
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        switch(opcode) {
            case effGetParamName: case effGetParamDisplay: case effGetParamLabel:
            case effGetParameterProperties: case effCanBeAutomated: case effString2Parameter:
                index=plugin.canonicalHostParameter(index);
                if(index<0) {
                    if(ptr && (opcode==effGetParamName || opcode==effGetParamDisplay || opcode==effGetParamLabel))
                        *static_cast<char*>(ptr)='\0';
                    return 0;
                }
                break;
            default:break;
        }
    }
    if(effect && effect->object && opcode==effString2Parameter) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        if(index==kMasterVolumeIndex)return plugin.setMasterVolumeText(static_cast<const char*>(ptr));
        const auto arp=plugin.setArpVelocityKnobText(index,static_cast<const char*>(ptr));
        if(arp>=0)return arp;
        const auto soft=plugin.setSoftKnobText(index,static_cast<const char*>(ptr));
        if(soft>=0)return soft;
        const auto handled=plugin.setSharedKnobText(index,static_cast<const char*>(ptr));
        if(handled>=0)return handled;
    }
    if(effect && effect->object && opcode==effGetParamName && ptr) {
        std::string name;
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        if(plugin.sharedKnobName(index,name) || plugin.softKnobName(index,name)) {
            mpc::copyString(static_cast<char*>(ptr),32,name.c_str());return 0;
        }
    }
    if(effect && effect->object && (opcode==effGetParamName || opcode==effGetParamDisplay || opcode==effGetParamLabel || opcode==effGetParameterProperties)) {
        const int target=static_cast<Virion*>(mpc::detail::self(effect))->uiQLinkTarget(int(index));
        if(target>=0)return mpc::detail::dispatcher(effect,opcode,target,value,ptr,opt);
    }
    if(effect && effect->object) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        if(opcode==effMainsChanged && value!=0) {
            plugin.resumeAudio();
            return 0;
        }
        if(opcode==effMainsChanged || opcode==effSetSampleRate || opcode==effSetBlockSize)plugin.stopEngineThread();
    }
    if(opcode==effSetProgram && effect && effect->object) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        // A host can select program zero when opening or restoring the
        // plug-in. In the file profile this is an ABI placeholder.
        if(!plugin.usesFactoryPresetFiles())plugin.setProgram(int(value));
        return 0;
    }
    if(opcode==effGetProgramNameIndexed && effect && effect->object) {
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        if(plugin.usesFactoryPresetFiles()) {
            // The file catalogue exposes one VST slot. Hosts can reread its
            // indexed title after the in-skin picker changes the active file.
            if(index!=0 || !ptr)return 0;
            mpc::copyString(static_cast<char*>(ptr),kVstMaxProgNameLen+1,plugin.filePresetTitle(plugin.currentProgram()).c_str());
            return 1;
        }
    }
    if((opcode==effGetProgram || opcode==effGetProgramName) && effect && effect->object) {
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        const int program=plugin.currentProgram();
        if(opcode==effGetProgram)return plugin.usesFactoryPresetFiles()?0:program;
        if(ptr) {
            if(plugin.usesFactoryPresetFiles())
                mpc::copyString(static_cast<char*>(ptr),kVstMaxProgNameLen+1,plugin.filePresetTitle(program).c_str());
            else mpc::copyString(static_cast<char*>(ptr),kVstMaxProgNameLen+1,plugin.programName(program));
        }
        return 0;
    }
    if(effect && effect->object && opcode==effGetChunk && index!=0 && ptr) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        const auto& chunk=plugin.savePresetState();
        *static_cast<void**>(ptr)=const_cast<uint8_t*>(chunk.data());
        return VstIntPtr(chunk.size());
    }
    if(opcode==effSetChunk && effect && effect->object) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        return plugin.internalLoadState(static_cast<const uint8_t*>(ptr),size_t(value),index==0)?1:0;
    }
    return mpc::detail::dispatcher(effect,opcode,index,value,ptr,opt);
}
static AEffect* createVirionSdkEffect(audioMasterCallback host) MPC_PLUGIN_ENTRY_BODY(Virion)
static void virionSetParameter(AEffect* effect,VstInt32 index,float value) {
    auto* plugin=effect?static_cast<Virion*>(mpc::detail::self(effect)):nullptr;
    if(!plugin)return;
    index=plugin->canonicalHostParameter(index);
    if(index<0)return;
    if(!plugin->handleNativeGraphParameter(index,value) && !plugin->setArpVelocityKnob(index,value) && !plugin->setMatrixQLink(index,value) && !plugin->setSoftKnob(index,value) && !plugin->setSharedKnob(index,value))
        mpc::detail::setParameter(effect,index,value);
}
static float virionGetParameter(AEffect* effect,VstInt32 index) {
    const auto* plugin=effect?static_cast<Virion*>(mpc::detail::self(effect)):nullptr;
    return plugin?plugin->hostParameterValue(plugin->canonicalHostParameter(index)):0.f;
}
[[maybe_unused]] static AEffect* createVirionEffect(audioMasterCallback host) {
    auto* effect=createVirionSdkEffect(host);
    if(!effect)return nullptr;
    const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
    const int count=plugin.publishedParameterCount();
    if(count<0){mpc::detail::dispatcher(effect,effClose,0,0,nullptr,0);return nullptr;}
    effect->numParams=count;
    effect->dispatcher=&virionDispatcher;effect->setParameter=&virionSetParameter;effect->getParameter=&virionGetParameter;
    return effect;
}
#ifndef VIRION_ADAPTER_TEST
extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host) {return createVirionEffect(host);}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) {return VSTPluginMain(host);}
#endif
#endif
