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
#include "EqPlot.hpp"
#include "ClassicWidth.hpp"
#include "NativeGraph.hpp"
#include "StoredWavePlots.hpp"
#include "StoredFilterPlot.hpp"
#include "ScopePaths.hpp"
#include "EditorPlotProjection.hpp"
#include "AdaptivePlotPaths.hpp"
#include "AllPlotPaths.hpp"
#include "EnvelopePlot.hpp"
#include "Navigation.hpp"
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
#include <mutex>
#include <optional>
#include <string_view>
#include <system_error>
#include <thread>
#include <chrono>
#include <utility>
#include "PresetLibrary.hpp"
#include "PresetFavorites.hpp"
#include "PresetSearch.hpp"
#include "../../../include/virion/ti2_phaser_resource.hpp"
#include "TISoftControls.hpp"
#include "SoftDestinationPicker.hpp"
#include "MatrixChoiceSearch.hpp"
#include "VoiceWorkers.hpp"

class Virion final : public mpc::Plugin {
public:
    inline static constexpr bool sharedUnisonFilterPolicy=true;
    static mpc::PluginInfo makeInfo() {
        mpc::PluginInfo i;
        i.name="Virion";i.vendor="FreqHeads";
        i.uniqueId=MPC_FOURCC('F','h','V','r');i.version=146;
        i.isInstrument=true;i.numInputs=0;i.numOutputs=2;
        return i;
    }
    explicit Virion(bool nativeTabs=kUISkinUsesNativeTabs,bool automaticGraphs=true):
        mpc::Plugin(makeInfo()),nativeTabs_(nativeTabs),automaticGraphs_(nativeTabs && automaticGraphs) {
        engine_.setNeonVoiceBatching(virion::Engine::supportsNeonVoiceBatching());
        engine_.setSharedUnisonFilter(sharedUnisonFilterPolicy);
        for(auto& path:allPlotPathData_)path.store(0,std::memory_order_relaxed);
        for(auto& path:adaptivePlotData_)path.store(0,std::memory_order_relaxed);
        for(auto& revision:envelopePlotRevisions_)revision.store(0,std::memory_order_relaxed);
        for(auto& source:editorPathData_)for(auto& chunk:source)chunk.store(0,std::memory_order_relaxed);
        for(auto& segment:eqPaths_)segment.store(0,std::memory_order_relaxed);
        for(auto& pending:pendingHostUpdates_)pending.store(false);
        for(auto& pending:pendingFavoriteToggles_)pending.store(0,std::memory_order_relaxed);
        clearSoftControllerGestures();
        for(auto& selected:pendingWavetableSelection_)selected.store(false);
        for(auto& requested:pendingOscillatorType_)requested.store(-1);
        declareParameters(*this);
        if(nativeTabs_)loadHostProjection();
        for(int index=0;index<kParamCount;++index)visualObserved_[size_t(index)].store(getNormalised(index));
        // File I/O and wavetable preparation happen only at construction.
        loadResources();
        presetLibrary_.load([this](size_t index,const VirionPresetEntry& entry,const virion::Patch& patch) {
            auto values=valuesForPatch(patch);
            normalizeLegacyEffectModes([&](int parameter){return values[size_t(parameter)];},
                                       [&](int parameter,float value){values[size_t(parameter)]=value;});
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
        presetSearch_.prepare(presetLibrary_);
        presetFavorites_=VirionPresetFavorites::open(mpc::pluginFolder());
        prepareBrowserCategoryPicker();
        setProgram(presetProgramAtHostSlot(0));
        reset();
        updatePresetFavorites();
        syncSharedKnobs(false);
        visualThread_=std::thread([this]{visualWorker();});
    }
    ~Virion() override {
        stopEngineThread();
        stopVisuals_.store(true);
        if(visualThread_.joinable())visualThread_.join();
    }
    // The standalone profile defines the actual host enumeration. Internal
    // patch IDs remain canonical; old alias profiles are still readable.
    int canonicalHostParameter(int index) const {
        if(index<0 || index>=kParamCount)return -1;
        if(!canonicalHostParameters_.empty())
            return size_t(index)<canonicalHostParameters_.size()?canonicalHostParameters_[size_t(index)]:-1;
        const int canonical=nativeTabs_ && index<kNativeMpcParameterLimit?kCanonicalNativeMpcParameters[size_t(index)]:index;
        return isUnpublishedHostParameter(canonical)?-1:canonical;
    }
    int hostParameter(int index) const {
        if(index<0 || index>=kParamCount || isUnpublishedHostParameter(index))return -1;
        if(!projectedHostParameters_.empty())
            return projectedHostParameters_[size_t(index)];
        const int host=legacyHostParameter(index);
        return canonicalHostParameter(host)<0?-1:host;
    }
    int publishedParameterCount() const {
        if(!hostProjectionValid_)return -1;
        return canonicalHostParameters_.empty()?kParamCount:int(canonicalHostParameters_.size());
    }
    bool sortedHostParameters()const {return !hostParameterNames_.empty();}
    const char* orderedHostParameterName(int host)const {
        return host>=0 && size_t(host)<hostParameterNames_.size()?hostParameterNames_[size_t(host)].c_str():nullptr;
    }
    bool groupedHostParameters() const noexcept {return groupedHostParameters_;}
private:
    static constexpr bool isUnpublishedHostParameter(int index) noexcept {
        return isRetiredLegacyModulationParameter(index) || isHostHiddenParameter(index);
    }
    int legacyHostParameter(int index) const {
        if(!nativeTabs_ || index<kNativeMpcParameterLimit || index>=kParamCount)return index;
        const int alias=kNativeMpcParameterAliases[size_t(index-kNativeMpcParameterLimit)];
        return alias;
    }
    void loadHostProjection() {
        std::ifstream profile(mpc::contentPath("virion-mpc-parameters.profile"));
        if(!profile.is_open())return;
        hostProjectionValid_=false;
        std::string version;
        int internalCount=0,hostCount=0;
        if(!(profile>>version>>internalCount>>hostCount) || internalCount!=kParamCount ||
           hostCount<=0 || hostCount>kNativeMpcParameterLimit)return;
        const bool sorted=version=="VIRION_MPC_PARAMETERS_2";
        const bool sparseGrouped=version=="VIRION_MPC_PARAMETERS_4";
        const bool grouped=version=="VIRION_MPC_PARAMETERS_3" || sparseGrouped;
        const bool reordered=sorted || grouped;
        if(!reordered && version!="VIRION_MPC_PARAMETERS_1")return;
        std::vector<int> canonical(hostCount,-1),projected(kParamCount,-1);
        for(int hostIndex=0;hostIndex<hostCount;++hostIndex) {
            int index=0;
            if(!(profile>>index) || index < -1 || index>=kParamCount)return;
            if(index<0 || isUnpublishedHostParameter(index)) {
                // Old native insert switch slots stay reserved in the published
                // permutation. They are holes in the live host surface,
                // while canonical preset/state decoding retains their bits.
                bool retainedInsert=false;
                for(const auto legacy:kRetainedInsertBypassParameters)if(index==legacy)retainedInsert=true;
                if(reordered && !retainedInsert && !(sparseGrouped && index==-1))return;
                if(retainedInsert) {
                    if(projected[size_t(index)]>=0)return;
                    projected[size_t(index)]=hostIndex;
                }
                continue;
            }
            if(projected[size_t(index)]>=0)return;
            canonical[size_t(hostIndex)]=index;
            projected[size_t(index)]=hostIndex;
        }
        for(int index=0;index<kParamCount;++index) {
            if(isUnpublishedHostParameter(index))continue;
            const auto& parameter=param(index);
            if(parameter.automatable && parameter.id.rfind("browser.",0)!=0 &&
               parameter.id.rfind("ui.",0)!=0 && parameter.id.rfind("visual.",0)!=0 &&
               (reordered?projected[size_t(index)]<0:projected[size_t(index)]!=legacyHostParameter(index)))return;
        }
        std::vector<std::string> names;
        if(sorted) {
            std::string line;
            if(!std::getline(profile,line) || line.find_first_not_of(" \t\r")!=std::string::npos)return;
            names.reserve(size_t(hostCount));
            for(int host=0;host<hostCount;++host) {
                if(!std::getline(profile,line))return;
                if(!line.empty() && line.back()=='\r')line.pop_back();
                if(line.empty() || line.size()>31 || line.front()==' ' || line.back()==' ' ||
                   std::any_of(line.begin(),line.end(),[](unsigned char c){return c<32 || c==127;}))return;
                names.push_back(line);
            }
        }
        if((!sorted && canonical.front()!=0) || (profile>>version))return;
        hostParameterNames_=std::move(names);
        canonicalHostParameters_=std::move(canonical);
        projectedHostParameters_=std::move(projected);
        groupedHostParameters_=grouped;
        for(size_t group=0;group<kMatrixChoiceControls.size();++group) {
            const auto& controls=kMatrixChoiceControls[group];
            sharedMatrixChoices_[group]=hostParameter(controls.cursor)>=0 && hostParameter(controls.page)>=0;
        }
        hostProjectionValid_=true;
    }
public:
    static_assert(kEQResponseParameterCount==virion_visual::eqResponsePoints);
    static_assert(kEQPathParameterCount==virion_visual::eqPathCount);
    static constexpr bool isEQResponse(int index) {
        return index>=kFirstEQResponseParameter && index<kFirstEQResponseParameter+kEQResponseParameterCount;
    }
    static constexpr bool isEQPath(int index) {
        return index>=kFirstEQPathParameter && index<kFirstEQPathParameter+kEQPathParameterCount;
    }
    static constexpr int envelopeFadeSlot(int index) {
        const int slot=index-kEnvelopeFadeBindings.front().level;
        return slot>=0 && size_t(slot)<kEnvelopeFadeBindings.size()?slot:-1;
    }
    static_assert(kEnvelopeFadeBindings.back().level-kEnvelopeFadeBindings.front().level+1==
                  int(kEnvelopeFadeBindings.size()));
    static constexpr int envelopePathSlot(int index) {
        constexpr int count=int(kEnvelopePlotBindings.size())*kEnvelopePathsPerView;
        const int slot=index-kEnvelopePlotBindings.front().first;
        return slot>=0 && slot<count?slot:-1;
    }
    static_assert(kEnvelopePlotBindings.back().first-kEnvelopePlotBindings.front().first==
                  (int(kEnvelopePlotBindings.size())-1)*kEnvelopePathsPerView);
    bool handleNativeGraphParameter(int index,float normal) {
        if(softNameWordSlot(index)>=0 || softNameEditorSlot(index)>=0)return true;
        if(index==kSoftKnobNameDraftIndex || retiredCategoryEditorParameter(index))return true;
        if(index==kBrowserCurrentCategoriesIndex || browserCategoryRow(index)>=0 || browserCategoryPickerReadout(index))return true;
        if(runtimeSettingsReadout(index))return true;
        if(isEQResponse(index) || isEQPath(index) || envelopeFadeSlot(index)>=0 || envelopePathSlot(index)>=0)return true;
        if(std::find(kFilterResponseParameters.begin(),kFilterResponseParameters.end(),index)!=
           kFilterResponseParameters.end())return true;
        if(!nativeTabs_ || index<0 || index>=kParamCount)return false;
        if(index==kPatchComplexityIndex || index==kPatchCapacityIndex || index==kPatchFxIndex || index==kPatchNoteLimitIndex)return true;
        if(index==kNativeFilterFrameIndex)return true;
        // These readouts are derived from the settled filter settings, even with plots closed.
        for(const auto* readouts:{&kFilterAvailableParameters,&kFilterCutoffParameters,&kFilterQParameters})
            if(std::find(readouts->begin(),readouts->end(),index)!=readouts->end())return true;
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
            const auto slot=size_t(request-kUIGraphRequestParameters.begin());
            unsigned mask=kUIGraphRequestMasks[slot];
            if(adaptivePlots_) {
                if(slot==0)mask|=virion_native_graph::nativeFilterMask;
                if(slot==1 || slot==2)mask=3;
                plotFocusUntil_.store(std::chrono::steady_clock::now()+std::chrono::milliseconds(900),
                                      std::memory_order_release);
            }
            nativeGraphDemand_.store(mask,std::memory_order_release);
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
    static bool isTIOscillatorDriveParameter(int index) {
        return index==kOscillatorSectionVolumeIndex || index==kFilterAnalogDriveIndex;
    }
    static bool isTIFilterCutoffParameter(int index) {
        return index==kFilterBaseCutoffParameters[0] || index==kTIFilter1CarrierIndex ||
            index==kFilterBaseCutoffParameters[1] || index==kFilterOffsetIndex || index==kFilterGraphOffsetIndex;
    }
    static bool isTIFMAmountParameter(int index) {
        return std::find(kTIFMAmountParameters.begin(),kTIFMAmountParameters.end(),index)!=kTIFMAmountParameters.end();
    }
    static bool isTIFMModeParameter(int index) {
        return index==kTIClassicFMModeIndex || index==kTI2WaveFMModeIndex || index==kWavetableFMModeUIIndex;
    }
    bool usesTIControlAliases() const {
        return getBool(kClassicOriginalMixIndex) && getBool(kTIRawMatrixEnabledIndex);
    }
    bool isMirroredTIControl(int index) const {
        return index==kOscillatorSectionVolumeIndex ||
               ((index==kFilterAnalogDriveIndex || isTIFilterCutoffParameter(index) ||
                 isTIFMAmountParameter(index) || isTIFMModeParameter(index)) && usesTIControlAliases());
    }
    bool ignoreTIControlEcho(int index) const {
        // Reject a stale readback before the SDK stores it. A linked
        // control may already carry a newer gesture.
        return isMirroredTIControl(index) && hostProxyEcho(index);
    }
    bool ignoreFilterEnvelopeEcho(int index) const {
        return filterEnvelopeAmountSource(index)>=0 && hostProxyEcho(index);
    }
    void syncTIOscillatorDrive(int source) {
        const int target=source==kOscillatorSectionVolumeIndex?kFilterAnalogDriveIndex:kOscillatorSectionVolumeIndex;
        const int value=getInt(source);
        if(getInt(target)!=value)publishParameter(target,float(value));
    }
    void syncTIFMAmount(int source) {
        const int raw=getInt(source);
        for(const int target:kTIFMAmountParameters)
            if(getInt(target)!=raw)publishParameter(target,float(raw));
    }
    void syncTIFMMode(int source) {
        const int raw=getInt(source);
        const int wave=std::min(raw,1);
        if(getInt(kTIClassicFMModeIndex)!=raw)publishParameter(kTIClassicFMModeIndex,float(raw));
        if(getInt(kTI2WaveFMModeIndex)!=wave)publishParameter(kTI2WaveFMModeIndex,float(wave));
        if(getInt(kWavetableFMModeUIIndex)!=wave)publishParameter(kWavetableFMModeUIIndex,float(wave));
    }
    void restoreTIFM() {
        const int type=nativeOscillatorType(1);
        syncTIFMAmount(kTIFMAmountParameters[size_t(std::min(type,2))]);
        // Older chunks could store independent mode edits. A Wave edit is
        // authoritative only if it disagrees with the Classic projection.
        const bool legacyWaveEdit=type>=2 && getInt(kTI2WaveFMModeIndex)!=std::min(getInt(kTIClassicFMModeIndex),1);
        syncTIFMMode(legacyWaveEdit?kTI2WaveFMModeIndex:kTIClassicFMModeIndex);
    }
    void syncTIFilterCutoff(int source) {
        if(source==kFilterBaseCutoffParameters[0] || source==kTIFilter1CarrierIndex) {
            const int knob=kFilterBaseCutoffParameters[0];
            if(source==knob) {
                const auto value=get(knob);
                publishParameter(kTIFilter1CarrierIndex,value>=param(knob).max?20480.f:value);
            } else if(get(kTIFilter1CarrierIndex)>0) {
                publishParameter(knob,get(kTIFilter1CarrierIndex));
            }
            return;
        }
        const int cutoff=kFilterBaseCutoffParameters[1];
        const auto value=get(source);
        if(!std::isfinite(value))return;
        const auto raw=source==cutoff?
            (value>=param(cutoff).max?127:int(std::lround(12.7*std::log2(value/20.)))):
            std::clamp(int(std::lround(value))+64,0,127);
        publishParameter(kFilterOffsetIndex,float(raw-64));
        writeChoiceUI(kFilterGraphOffsetIndex,float(raw-64));
        publishParameter(cutoff,float(virion::virusFilterCutoff(unsigned(raw))));
    }
    void restoreTIFilterCutoff() {
        const int cutoff=kFilterBaseCutoffParameters[1];
        const auto offset=unsigned(std::clamp(getInt(kFilterOffsetIndex)+64,0,127));
        const auto absolute=param(cutoff).toNormalised(float(virion::virusFilterCutoff(offset)));
        // Link-on legacy chunks stored the derived cutoff in the absolute
        // field. Link-off legacy chunks may contain an independent dial edit.
        const bool useOffset=getBool(kFilterCutoffLinkIndex) || sameNormal(absolute,getNormalised(cutoff));
        syncTIFilterCutoff(useOffset?kFilterOffsetIndex:cutoff);
    }
    static constexpr bool softDestinationPickerParameter(int index) {
        return (index>=kSoftDestinationPickerCommand && index<=kSoftDestinationPickerMode) ||
               (index>=kSoftDestinationPickerCursor && index<=kSoftDestinationPickerCount);
    }
    void parameterChanged(int index,float plain) override {
        // Legacy switched editors retain their first audible algorithm.
        // Distortion now exposes the original coordinate, including Off0.
        if(plain==0 && index!=kDistortionTypeIndex && !choiceRestoreInProgress() && isSwitchedEffectMode(index)) {
            plain=1;
            writeChoiceUI(index,plain);
            queueHostUpdate(index);
        }
        if(editSearchPickerRow(index,plain)) {
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(softDestinationPickerParameter(index)) {
            editSoftDestinationPicker(index,plain);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(retiredCategoryEditorParameter(index)) {
            // These handles keep their host positions but cannot edit patch metadata.
            values_[size_t(index)]->store(0.f,std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(index==kSoftKnobNameCommandIndex || index==kSoftKnobNameDraftIndex) {
            if(index==kSoftKnobNameCommandIndex)editSoftKnobName(plain);
            else values_[size_t(index)]->store(0,std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(index==kUIBrowserOpenIndex && plain>=.5f && !choiceRestoreInProgress()) {
            writeChoiceUI(kTIMatrixClearPending,0);
            if(matrixSearchActive())closeSharedChoice();
            closeSoftDestinationPicker();
        }
        if(editPresetBrowser(index,plain)) {
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        const bool tiControl=isMirroredTIControl(index);
        // Explicit native level edits replace original A91 provenance. Bulk
        // state/program replay and unchanged host echoes preserve authored raw
        // controls; the Engine snapshot API treats that metadata as authority.
        if(index==kPatchGainIndex && !loadingBrowser_ && !choiceRestoreInProgress() &&
           index!=publishingParameter_.load() &&
           getNormalised(index)!=visualObserved_[size_t(index)].load(std::memory_order_acquire))
            publishParameter(kTIPatchVolumeControlsIndex,0);
        if(isRetiredLegacyModulationParameter(index)) {
            values_[size_t(index)]->store(0,std::memory_order_relaxed);
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(const int slot=softNameWordSlot(index);slot>=0) {
            queueHostUpdate(kSoftKnobNameEditors[size_t(slot)]);
            queueHostUpdate(virion_ti_soft::caption(slot));
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(softNameEditorSlot(index)>=0) {
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        if(std::find(kTISoftDestinationParameters.begin(),kTISoftDestinationParameters.end(),index)!=kTISoftDestinationParameters.end() &&
           !loadingBrowser_ && !choiceRestoreInProgress() && index!=publishingParameter_.load()) {
            if(!getBool(kTIRawMatrixEnabledIndex))publishParameter(kTIRawMatrixEnabledIndex,1);
            uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
        }
        if(runtimeSettingsReadout(index)) {
            // The live status is published separately from the SDK chunk.
            const auto& parameter=param(index);
            values_[size_t(index)]->store(parameter.toNormalised(parameter.def),std::memory_order_relaxed);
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
        if(changeTIMatrixClear(index,plain) || changeSharedChoice(index,plain) || changeMatrixQLink(index)) {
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
                if(command<=rows)requestBrowserProgram(size_t(command-1));
                else if(command==rows+1)requestLegacyBrowserPage(-1);
                else if(command==rows+2)requestLegacyBrowserPage(1);
                // Reset the host's radio group so the same button can be used again.
                queueHostUpdate(index);
            }
#ifdef VIRION_ADAPTER_TEST
            if(parameterObserver_)parameterObserver_(index);
#endif
            return;
        }
        const bool graphReadback=isEQResponse(index) || isEQPath(index) || envelopeFadeSlot(index)>=0 ||
            envelopePathSlot(index)>=0 ||
            (nativeTabs_ && (index==kNativeFilterFrameIndex ||
            (automaticGraphs_ && (kWorkerVisualParameters[size_t(index)] || kNativeTableVisualParameters[size_t(index)]))));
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
        if(pageEdit){
            uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
            writeChoiceUI(kUINavigationOpenIndex,0);
            writeChoiceUI(kTIMatrixClearPending,0);
        }
        bool displayEdit=false,choicePreviewEdit=false,oscillatorGraphicEdit=false;
        for(size_t osc=0;osc<3;++osc)if(index==kOscillatorTypeParameters[osc] && !loadingBrowser_ &&
            oscillatorTypePublishingThread_.load(std::memory_order_acquire)!=std::this_thread::get_id()) {
            if(choiceRestoreInProgress())restoredOscillatorType_[osc].store(true,std::memory_order_release);
            else {
                // Keep a live edit separate from a stored editor alias.
                pendingOscillatorType_[osc].store(int(std::lround(plain)),std::memory_order_release);
                displayEdit=oscillatorGraphicEdit=true;
            }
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
            if(index==kOscillator3ModeIndex && !choiceRestoreInProgress() &&
               index!=publishingParameter_.load(std::memory_order_acquire)) {
                const auto mode=std::clamp(int(std::lround(plain)),0,2);
                const bool confirmed=applyingChoiceThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
                    applyingChoiceTarget_.load(std::memory_order_relaxed)==index;
                if(confirmed || getInt(kOscillator3RoutingIndex)!=0 ||
                    !sameNormal(visualObserved_[size_t(index)].load(std::memory_order_acquire),param(index).toNormalised(plain)))
                    publishParameter(kOscillator3RoutingIndex,float(mode+1));
            }
            if(index==kFilterGraphOffsetIndex && !tiControl)pendingFilterOffset_.store(true);
            for(size_t osc=0;osc<2;++osc)if(index==kClassicKeyFollowParameters[osc])pendingClassicFollow_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kSourceTypeParameters[osc]) {
                if(choiceRestoreInProgress())restoredSourceType_[osc].store(true,std::memory_order_release);
                else pendingSourceType_[osc].store(true,std::memory_order_release);
                displayEdit=true;
            }
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableSharpnessParameters[osc])pendingNativeWavetableControl_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableNativeOptInParameters[osc])pendingWavetableOptInState_[osc].store(true);
            if(index==kTI2WaveFMAmountIndex)pendingNativeWavetableControl_[1].store(true);
            if(index==kWavetableFMModeUIIndex){pendingWavetableFMMode_.store(true);pendingNativeWavetableControl_[1].store(true);displayEdit=true;}
            for(size_t osc=0;osc<3 && !syncingClassic_.load() && !choiceRestoreInProgress();++osc) {
                if(index==kClassicUIShapeParameters[osc]){pendingClassicShape_[osc].store(true);oscillatorGraphicEdit=true;}
                if(index==kClassicUIWidthParameters[osc]){pendingClassicWidth_[osc].store(true);oscillatorGraphicEdit=true;}
                if(index==kClassicDualParameters[osc]){pendingClassicDual_[osc].store(true);oscillatorGraphicEdit=true;}
            }
            displayEdit=displayEdit || oscillatorGraphicEdit;
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableIdParameters[osc] || index==kWavetableInterpolateParameters[osc] || (index==kWavetableOpenParameters[osc] && getBool(index))) {
                // Restoring an inactive table ID is not a table selection.
                // The display can run before the first audio reset.
                if(index==kWavetableIdParameters[osc] && !choiceRestoreInProgress()) {
                    pendingWavetableSelection_[osc].store(true);
                    pendingWavetableChoice_[osc].store(true);
                }
                if(index==kWavetableOpenParameters[osc])choicePreviewEdit=true;else displayEdit=true;
            }
            for(const int row:kBrowserRows)if(index==row)browserRowsDirty_.store(true,std::memory_order_release);
            if(index==kBrowserStatusIndex || index==kBrowserPageIndex || index==kBrowserCategoryIndex)
                browserRowsDirty_.store(true,std::memory_order_release);
            for(size_t row=0;row<kBrowserLoads.size();++row)if(index==kBrowserLoads[row] && plain>=.5f) {
                values_[size_t(index)]->store(0,std::memory_order_relaxed);
                queueHostUpdate(index);
                // A real tap can arrive during another writer's edit lock.
                // Only the thread replaying saved parameter records is silent.
                if(stateRestoreThread_.load(std::memory_order_acquire)!=std::this_thread::get_id() &&
                   (projectedHostParameters_.empty() || row>=VirionMatrixChoiceSearch::visibleRows ||
                    browserNavigationActive()))
                    requestBrowserProgram(row);
            }
            if(index==kBrowserNextIndex && plain>=.5f && !choiceRestoreInProgress())requestLegacyBrowserPage(1);
            if(index==kBrowserPreviousIndex && plain>=.5f && !choiceRestoreInProgress())requestLegacyBrowserPage(-1);
            if(!choiceRestoreInProgress())displayEdit=editLfoWaveform(index,plain) || displayEdit;
        }
        const float normal=matrixOpen?getNormalised(index):param(index).toNormalised(plain);
        const bool changed=visualObserved_[size_t(index)].exchange(normal,std::memory_order_acq_rel)!=normal;
        // Live editors mirror raw aliases immediately. Bulk replay owns its
        // saved metadata; queued choices have a separate save-time projection.
        if(numParams()==kParamCount && !loadingBrowser_ && !choiceRestoreInProgress()) {
            if(virion_ti_matrix::rawInputs[size_t(index)])
                projectOriginalTIMatrixInput(index,plain,
                    [this](int parameter){return get(parameter);},
                    [this](int parameter,float value){publishParameter(parameter,value);});
            if(index==kDistortionTypeIndex) {
                migrateDistortionEditors([this](int parameter){return get(parameter);},
                    [this](int parameter,float value){writeChoiceUI(parameter,value);},-1,true);
                publishParameter(kTI2DistortionRawValidIndex,1);publishParameter(kTI2DistortionQualityValidIndex,1);
                if(getBool(kTIOriginalCharacterPresentIndex))
                    publishParameter(kTIOriginalDistortionTypeIndex,float(std::round(plain)));
            }
            for(size_t axis=0;axis<kDistortionParameters.size();++axis)if(index==kDistortionParameters[axis]) {
                migrateDistortionEditors([this](int parameter){return get(parameter);},
                    [this](int parameter,float value){writeChoiceUI(parameter,value);},int(axis));
                publishParameter(kRawDistortionParameters[axis],float(std::round(plain)));
                if(getBool(kTIOriginalCharacterPresentIndex))
                    publishParameter(kTIOriginalDistortionParameters[axis],float(std::round(plain)));
                publishParameter(kTI2DistortionRawValidIndex,1);publishParameter(kTI2DistortionQualityValidIndex,1);
                break;
            }
            for(const auto& binding:kTIPitchBindings)if(index==binding.editor) {
                if(!getBool(kTI2PitchControlsIndex))
                    for(const auto& other:kTIPitchBindings)
                        if(other.editor!=other.raw)publishParameter(other.raw,get(other.editor));
                if(binding.editor!=binding.raw)publishParameter(binding.raw,float(std::round(plain)));
                if(getBool(kTIOriginalCharacterPresentIndex))
                    publishParameter(binding.original,float(std::round(plain)));
                publishParameter(kTI2PitchControlsIndex,1);
                if(binding.axis==5 || binding.axis==6)publishParameter(kTI2UnisonMixIndex,1);
                break;
            }
            if(index==kCharacterTypeIndex && getBool(kTIOriginalCharacterPresentIndex))
                publishParameter(kTIOriginalCharacterTypeIndex,float(std::round(plain)));
            if(getBool(kTIOriginalCharacterPresentIndex))
                for(const auto& [editor,original]:kTapeOriginalChoices)if(index==editor) {
                    // A host echo of the clipped editor must preserve the original byte.
                    const bool selected=applyingChoiceThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
                        applyingChoiceTarget_.load(std::memory_order_relaxed)==index;
                    if(changed || selected)publishParameter(original,float(std::round(plain)));
                    break;
                }
            for(size_t axis=0;axis<kCharacterParameters.size();++axis)if(index==kCharacterParameters[axis]) {
                if(!getBool(kTI2CharacterRawValidIndex)) {
                    for(size_t other=0;other<kCharacterParameters.size();++other)
                        publishParameter(kRawCharacterParameters[other],get(kCharacterParameters[other]));
                } else publishParameter(kRawCharacterParameters[axis],float(std::round(plain)));
                publishParameter(kTI2CharacterRawValidIndex,1);
                break;
            }
            for(size_t axis=0;axis<kEqualizerParameters.size();++axis)if(index==kEqualizerParameters[axis]) {
                if(!getBool(kTI2EqualizerRawValidIndex)) {
                    for(size_t other=0;other<kEqualizerParameters.size();++other)
                        publishParameter(kRawEqualizerParameters[other],get(kEqualizerParameters[other]));
                } else publishParameter(kRawEqualizerParameters[axis],float(std::round(plain)));
                publishParameter(kTI2EqualizerRawValidIndex,1);
                break;
            }
            for(size_t axis=0;axis<kPhaserParameters.size();++axis)if(index==kPhaserParameters[axis]) {
                if(!getBool(kTI2PhaserRawValidIndex)) {
                    for(size_t other=0;other<kPhaserParameters.size();++other)
                        publishParameter(kRawPhaserParameters[other],get(kPhaserParameters[other]));
                } else publishParameter(kRawPhaserParameters[axis],float(std::round(plain)));
                if(getBool(kPhaserFrequencyEditedIndex) && axis!=0)
                    publishParameter(kRawPhaserParameters[0],get(kPhaserParameters[0]));
                publishParameter(kTI2PhaserRawValidIndex,1);
                publishParameter(kPhaserFrequencyEditedIndex,0);
                break;
            }
        }
        const auto filterMode=std::find(kFilterModeParameters.begin(),kFilterModeParameters.end(),index);
        const bool filterEdit=(index==kFilterRoutingIndex || filterMode!=kFilterModeParameters.end()) &&
            !loadingBrowser_ && !choiceRestoreInProgress() && index!=publishingParameter_.load() &&
            (changed || (applyingChoiceThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
                         applyingChoiceTarget_.load(std::memory_order_relaxed)==index));
        if(index==kFilterRoutingIndex && filterEdit) {
            const bool serial6=getInt(index)==int(virion::FilterRouting::serial6);
            publishParameter(kLegacyFilterSerial6Index,serial6?1.f:0.f);
            const int mode=kFilterModeParameters[0];
            const auto shape=virion::ti2ClassicFilterShape(static_cast<virion::FilterMode>(getInt(mode)));
            if(!(getInt(kFilterSlopeOverridesIndex)&1) &&
               (shape==virion::FilterMode::lowpass12 || shape==virion::FilterMode::highpass12))
                publishParameter(mode,float(int(shape)+int(serial6)));
        }
        if(filterMode!=kFilterModeParameters.end()) {
            const size_t filter=size_t(filterMode-kFilterModeParameters.begin());
            if(filterEdit)
                publishParameter(kFilterSlopeOverridesIndex,float(updatedFilterSlopeOverrides(
                    unsigned(getInt(kFilterSlopeOverridesIndex)),filter,getInt(index))));
            if(changed)queueHostUpdate(kFilterModeCursors[filter]);
        }
        // A real OSC gesture can arrive after leaving MAIN with its browser
        // still open. Resume the automatic plots for the active controls.
        if(nativeTabs_ && changed && oscillatorGraphicEdit) {
            closeBrowserCategoryPicker();
            publishParameter(kUIBrowserOpenIndex,0);
        }
        if(changed && tiControl && !loadingBrowser_ && !choiceRestoreInProgress() && index!=publishingParameter_.load()) {
            if(isTIOscillatorDriveParameter(index))syncTIOscillatorDrive(index);
            else if(isTIFilterCutoffParameter(index))syncTIFilterCutoff(index);
            else if(isTIFMAmountParameter(index))syncTIFMAmount(index);
            else syncTIFMMode(index);
        }
        if(changed && virion_ti_matrix::rawInputs[size_t(index)] &&
           !(tiMatrixEditSequence_.load(std::memory_order_relaxed)&1u))tiMatrixReadbacksDirty_.store(true,std::memory_order_release);
        if(changed && kArpKnobForParameter[size_t(index)]>=0 && !loadingBrowser_ && !choiceRestoreInProgress())
            queueHostUpdate(kArpKnobForParameter[size_t(index)]);
        if(changed)for(const auto& binding:kEnvelopeFadeBindings)
            if(index==binding.sustain || index==binding.slope) {
                queueHostUpdate(binding.level);
                break;
            }
        if(changed && (allPlotPaths_ || adaptivePlots_))for(size_t view=0;view<kEnvelopePlotBindings.size();++view) {
            const auto& binding=kEnvelopePlotBindings[view];
            if(index!=binding.attack && index!=binding.decay && index!=binding.sustain && index!=binding.slope)continue;
            envelopePlotRevisions_[view].fetch_add(1,std::memory_order_release);
            for(int path=index==binding.attack?0:kEnvelopeAttackPathCount;path<kEnvelopePathsPerView;++path)
                queueHostUpdate(binding.first+path);
        }
        if(changed && !loadingBrowser_ && !choiceRestoreInProgress() &&
           !(pairedControlEditSequence_.load(std::memory_order_acquire)&1u))
            if(const int filter=filterEnvelopeAmountSource(index);filter>=0)
                syncFilterEnvelopeAmount(size_t(filter));
        if(changed && !loadingBrowser_ && !choiceRestoreInProgress() &&
           std::find(kOscillator3ModeInputs.begin(),kOscillator3ModeInputs.end(),index)!=kOscillator3ModeInputs.end()) {
            // Legacy OSC3 follows its level and possible original receivers.
            // Publish that derived mode before any Q-Link/state snapshot; an
            // internal mode publication must not become an explicit selection.
            const int mode=oscillator3ModeForControls([this](int parameter){return double(get(parameter));});
            if(getInt(kOscillator3ModeIndex)!=mode)publishParameter(kOscillator3ModeIndex,float(mode));
        }
        if(changed && kSharedKnobInputs[size_t(index)] && !loadingBrowser_ && !choiceRestoreInProgress())syncSharedKnobs(!nativeTabs_);
        const bool browserChanged=nativeTabs_ && index==kUIBrowserOpenIndex && changed;
        const bool browserOpened=browserChanged && getBool(index);
        if(index==kUIBrowserOpenIndex && !choiceRestoreInProgress() && !loadingBrowser_) {
            if(changed) {
                closeBrowserCategoryPicker();
                resetBrowserNavigation(browserNavigationActive());
                if(!getBool(index))writeBrowserValue(kBrowserSearchOpenIndex,0);
            }
            if(getBool(index))requestBrowserView();
        }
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
        if(changed && (index==kEngineWorkerCountIndex || index==kEngineThreadIndex || index==kAdaptivePolyphonyIndex))
            visualDirty_.store(true,std::memory_order_release);
#ifdef VIRION_ADAPTER_TEST
        if(parameterObserver_)parameterObserver_(index);
#endif
    }
    // Only called by the host dispatcher while processing is stopped. The SDK
    // can also call prepare() lazily from process(), so it must never start a thread.
    void resumeAudio() {
        preparingHostAudio_=true;
        stopEngineThread();
        const auto requested=engineWorkerCountRequested();
        const bool engineThread=engineThreadRequested();
        const bool adaptivePolyphony = getBool(kAdaptivePolyphonyIndex);
        if(adaptivePolyphony_!=adaptivePolyphony) {
            adaptivePolyphony_=adaptivePolyphony;
            internalSetBlockSize(maxBlockSize());
        }
        // The SDK's offline correctness test runs callbacks without pacing.
        const bool offlineHostTest = std::getenv("VIRION_SYNC_HOST_TEST") != nullptr;
        if(engineThread && !offlineHostTest && maxBlockSize()<=maxThreadedBlockFrames) {
            try {
                threadedAudio_=std::make_unique<ThreadedAudio>();
                internalSetBlockSize(maxBlockSize());
            } catch(const std::bad_alloc&) {
                // A failed optional allocation leaves the normal render path active.
            }
        }
        resumedBlockSize_=maxBlockSize();
        internalResume();
        hostAudioResumed_=true;
        resumedEngineThread_=engineThread;
        if(threadedAudio_) {
            try {
                auto& audio=*threadedAudio_;
                try {
                    audio.voices=std::make_unique<VirionVoiceWorkers>(engine_,hostRate_,oscillatorsReady_?48000:hostRate_);
                    while(audio.voices->preparedCount()<requested)
                        audio.voices->addBank(std::make_unique<virion::Engine>(engine_));
                    audio.voices->setCount(requested);
                } catch(const std::bad_alloc&) {
                    audio.voices.reset();
                } catch(const std::system_error&) {
                    audio.voices.reset();
                }
                audio.worker=std::thread([this,&audio]{runEngineThread(audio);});
                {
                    std::lock_guard<std::mutex> lock(voiceProvisionMutex_);
                    audio.provisionRate=oscillatorsReady_?48000:sampleRate();
                    audio.provisionAdaptive=adaptivePolyphony_;
                    voiceProvisionAudio_=&audio;
                }
            } catch(const std::system_error&) {
                stopEngineThread();
                internalResume();
            }
        }
        preparingHostAudio_=false;
        // The host may synchronously send a new block-size hint in response.
        // Notify only after the worker is owned by the finished configuration.
        publishHostLatency();
    }
    void startHostAudio() {
        // The MPC can restore project options between mains-on and start.
        // Repeated start messages leave the running engine and held notes alone.
        if(!hostAudioResumed_ || resumedEngineThread_!=engineThreadRequested() ||
           adaptivePolyphony_!=getBool(kAdaptivePolyphonyIndex))
            resumeAudio();
    }
    void suspendHostAudio() {
        hostAudioResumed_=false;
        stopEngineThread();
        renderVoiceOccupancy_.store(0,std::memory_order_release);
        internalSuspend();
    }
    void configureHostAudio(double rate,int blockSize) {
        // The SDK invalidates prepare even for an identical host hint.
        if(rate==sampleRate() && blockSize==maxBlockSize() &&
           (!hostAudioResumed_ || blockSize==resumedBlockSize_))return;
        stopEngineThread();
        internalSetSampleRate(rate);
        internalSetBlockSize(blockSize);
        if(hostAudioResumed_)resumeAudio();
    }
    void publishHostLatency() {
        const int latency=outputRate_.latency()+(threadedAudio_?threadedAudio_->latency:0);
        if(info().latencySamples!=latency)setLatency(latency);
    }
    void stopEngineThread() {
        if(!threadedAudio_)return;
        {
            std::lock_guard<std::mutex> lock(voiceProvisionMutex_);
            voiceProvisionAudio_=nullptr;
        }
        threadedAudio_->stop.store(true,std::memory_order_release);
        if(threadedAudio_->worker.joinable())threadedAudio_->worker.join();
        threadedAudio_.reset();
        publishRenderNoteBudget(renderNoteBudget_.load(std::memory_order_acquire).parallelEligible);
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
    void setHostCallbackDurationForTest(std::chrono::nanoseconds duration) {
        hostCallbackDurationForTest_=duration;
    }
    uint32_t missedCallbacksForTest()const {return missedCallbacks_.load(std::memory_order_relaxed);}
    void seedMissedCallbacksForTest(uint32_t count) {missedCallbacks_.store(count,std::memory_order_relaxed);}
    uint64_t rescuedBlocksForTest() const {
        return threadedAudio_?threadedAudio_->rescuedBlocks:0;
    }
    size_t noteLimitPerBankForTest() const {return engine_.polyphonicNoteLimit();}
    bool voiceBudgetActiveForTest() const {
        return renderNoteBudget_.load(std::memory_order_acquire).adaptive;
    }
    size_t activeVoiceBanksForTest() const {return renderNoteBudget_.load(std::memory_order_acquire).banks;}
    void setArpeggiatorObserverForTest(virion::Arpeggiator::EventObserver observer,void* context) noexcept {
        engine_.setArpeggiatorObserverForTest(observer,context);
    }
    double previousRenderNotePitchForTest() const {return previousRenderNotePitch();}
    auto prepareRenderReferenceForTest() const {
        auto reference=engine_.prepareVoiceBank(oscillatorsReady_?48000:hostRate_,adaptivePolyphony_,
            sharedUnisonFilterPolicy,virion::Engine::supportsNeonVoiceBatching());
        if(reference && !reference->syncIdleVoiceBankFrom(engine_))reference.reset();
        return reference;
    }
    void requestVoiceOccupancyForTest() {voiceOccupancyRequested_.store(true,std::memory_order_relaxed);}
    bool heldRenderNoteForTest(int note) const {
        if(!threadedAudio_ || !threadedAudio_->parallel)return engine_.oldestBankKeyOrder(note).has_value();
        auto& workers=*threadedAudio_->voices;
        for(size_t i=0;i<workers.count();++i)if(workers.bank(i).oldestBankKeyOrder(note))return true;
        return false;
    }
    size_t inlineVoiceSpansForTest() const {
        const auto* voices=threadedAudio_?threadedAudio_->voices.get():nullptr;
        return voices?voices->inlineSpansForTest():0;
    }
    auto helperVoiceSpansForTest() const {
        const auto* voices=threadedAudio_?threadedAudio_->voices.get():nullptr;
        return voices?voices->helperSpansForTest():std::array<size_t,VirionVoiceWorkers::maxBanks-1>{};
    }
#if defined(__linux__) && defined(__aarch64__) && defined(_GNU_SOURCE)
    bool renderWorkerAffinityForTest(size_t bank,cpu_set_t& mask) {
        auto* audio=threadedAudio_.get();
        if(!audio)return false;
        if(!bank)return audio->worker.joinable() &&
            ::pthread_getaffinity_np(audio->worker.native_handle(),sizeof(mask),&mask)==0;
        return audio->voices && audio->voices->helperAffinityForTest(bank,mask);
    }
#endif
    auto activeLanesPerBankForTest() const {
        std::array<size_t,VirionVoiceWorkers::maxBanks> lanes{};
        const auto* audio=threadedAudio_.get();
        if(audio && audio->parallel) {
            for(size_t i=0;i<audio->voices->count();++i)
                lanes[i]=audio->voices->bank(i).activeSynthesisVoices();
        } else lanes[0]=engine_.activeSynthesisVoices();
        return lanes;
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
        const bool nativeRate=oscillatorsReady_ || ti2EqualizerTables_.has_value() || analogBoostWordReady_ || characterReady_ || commonDistortionReady_ || primaryDistortionReady_ || legacyCommonDistortionReady_ || legacyReducersReady_ || modernReducersReady_ || spiceDistortionReady_;
        const double engineRate=nativeRate?48000:rate;
        engine_.prepare(engineRate);
        engine_.setAdaptivePolyphony(adaptivePolyphony_);
        publishRenderNoteBudget(renderNoteBudget_.load(std::memory_order_acquire).parallelEligible);
        voiceBankBlockSupported_.store(maxFrames>0 && maxFrames<=maxThreadedBlockFrames,std::memory_order_release);
        outputRate_.prepare(rate,nativeRate);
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
        if(!preparingHostAudio_)publishHostLatency();
        visualRate_.store(engineRate);visualDirty_.store(true);
        widthDecay_=std::exp(-1.0/(.01*rate));
        masterSetting_=getInt(kMasterVolumeIndex);
        masterGain_=masterTarget_=masterOutputGain(masterSetting_);
        reset();
        hostReady_.store(true,std::memory_order_release);
    }
    void reset() override {
        closeSettingsEditors();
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
        // A Q-Link turn after preset commit belongs to the new patch, even
        // if the host's deferred engine reset has yet to run.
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
            const bool typeRestored=restoredOscillatorType_[osc].exchange(false,std::memory_order_acq_rel);
            const bool sourceRestored=restoredSourceType_[osc].exchange(false,std::memory_order_acq_rel);
            const bool hasSourceType=sourceRestored || pendingSourceType_[osc].load();
            if(hasSourceType && !typeRestored && pendingOscillatorType_[osc].load()<0) {
                publishParameter(kOscillatorNativeRequiredParameters[osc],0);
                publishParameter(kWavetableNativeOptInParameters[osc],0);
            } else if(hasSourceType && !pendingWavetableOptInState_[osc].load()) {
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
        for(size_t osc=0;osc<3;++osc){pendingWavetableOptInState_[osc].store(false);pendingNativeWavetableControl_[osc].store(false);pendingSourceType_[osc].store(false);}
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
        if(!nativeTabs_ && !loadingBrowser_.load(std::memory_order_acquire)) {
            pendingBrowserRequest_.store(-1);
            pendingBrowserSteps_.store(0);
        }
        pendingBrowserDelta_.store(0);
        committedProgram_.store(std::clamp(getInt(kBrowserCurrentIndex),0,presetCount()-1),std::memory_order_release);
        browserCategory_=getInt(kBrowserCategoryIndex);browserPage_=getInt(kBrowserPageIndex);
        browserRowsDirty_.store(false,std::memory_order_release);
        if(!browserSearchActive_.load(std::memory_order_acquire))refreshBrowser();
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
        const auto pairedEdit=pairedControlEditSequence_.load(std::memory_order_acquire);
        const auto matrixEdit=tiMatrixEditSequence_.load(std::memory_order_acquire);
        for(const int i:kPatchParameters) {
            normalized_[size_t(i)]=getNormalised(i);
            changed=changed || normalized_[size_t(i)]!=last_[size_t(i)];
        }
        if(changed)std::atomic_thread_fence(std::memory_order_acquire);
        if(changed && !(pairedEdit&1u) && pairedEdit==pairedControlEditSequence_.load(std::memory_order_relaxed) &&
           !(matrixEdit&1u) && matrixEdit==tiMatrixEditSequence_.load(std::memory_order_relaxed)) {
            visualDirty_.store(true,std::memory_order_release);
            for(const int i:kPatchParameters)snapshot_[size_t(i)]=param(i).toPlain(normalized_[size_t(i)]);
            for(const int i:kArpStepParameters)if(std::isfinite(last_[size_t(i)]) && normalized_[size_t(i)]!=last_[size_t(i)]) {
                publishParameter(kArpPatternIndex,0);snapshot_[kArpPatternIndex]=0;normalized_[kArpPatternIndex]=getNormalised(kArpPatternIndex);break;
            }
            // The editor and retained controls now share original TI2 bytes.
            for(size_t stage=0;stage<4;++stage) {
                const int normal=kAmpParameters[stage],raw=kRawAmpParameters[stage];
                const bool n=std::isfinite(last_[size_t(normal)]) && normalized_[size_t(normal)]!=last_[size_t(normal)];
                const bool r=std::isfinite(last_[size_t(raw)]) && normalized_[size_t(raw)]!=last_[size_t(raw)];
                // An active native program gives explicit raw edits priority.
                // On migration, the native editor owns its initial values.
                if(n||r||snapshot_[size_t(normal)]!=snapshot_[size_t(raw)]) {
                    const bool useRaw=r && snapshot_[kTI2AmplitudeIndex]>=.5f;
                    const double byte=std::clamp(std::round(double(snapshot_[size_t(useRaw?raw:normal)])),0.0,127.0);
                    publishParameter(raw,float(byte));publishParameter(normal,float(byte));
                    normalized_[size_t(raw)]=getNormalised(raw);normalized_[size_t(normal)]=getNormalised(normal);
                    snapshot_[size_t(raw)]=get(raw);snapshot_[size_t(normal)]=get(normal);
                }
            }
            for(size_t stage=0;stage<4;++stage) {
                const int normal=kFilterEnvParameters[stage],raw=kRawFilterEnvParameters[stage];
                const bool n=std::isfinite(last_[size_t(normal)])&&normalized_[size_t(normal)]!=last_[size_t(normal)];
                const bool r=std::isfinite(last_[size_t(raw)])&&normalized_[size_t(raw)]!=last_[size_t(raw)];
                if(n||r||snapshot_[size_t(normal)]!=snapshot_[size_t(raw)]) {
                    const bool useRaw=r && snapshot_[kTI2FilterEnvelopeIndex]>=.5f;
                    const double byte=std::clamp(std::round(double(snapshot_[size_t(useRaw?raw:normal)])),0.,127.);
                    publishParameter(raw,float(byte));publishParameter(normal,float(byte));
                    for(const int parameter:{normal,raw}) {normalized_[size_t(parameter)]=getNormalised(parameter);snapshot_[size_t(parameter)]=get(parameter);}
                }
            }
            {
                const int normal=kAmplitudeVelocityParameter,raw=kRawAmplitudeVelocityParameter;
                const bool n=std::isfinite(last_[size_t(normal)])&&normalized_[size_t(normal)]!=last_[size_t(normal)];
                const bool r=std::isfinite(last_[size_t(raw)])&&normalized_[size_t(raw)]!=last_[size_t(raw)];
                if(n||r||snapshot_[size_t(normal)]!=snapshot_[size_t(raw)]) {
                    const bool useRaw=r&&snapshot_[kTI2AmplitudeVelocityIndex]>=.5f;
                    const double byte=std::clamp(std::round(double(snapshot_[size_t(useRaw?raw:normal)])),0.,127.);
                    publishParameter(normal,float(byte));publishParameter(raw,float(byte));
                    for(const int index:{normal,raw}) {snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);}
                }
            }
            for(size_t axis=0;axis<kPhaserParameters.size();++axis) {
                const int normal=kPhaserParameters[axis],raw=kRawPhaserParameters[axis];
                const bool r=std::isfinite(last_[size_t(raw)])&&normalized_[size_t(raw)]!=last_[size_t(raw)];
                const bool restored=!std::isfinite(last_[size_t(raw)]);
                const bool staleFrequency=axis==0 && snapshot_[kPhaserFrequencyEditedIndex]>=.5f;
                const bool useRaw=(r||restored)&&snapshot_[kTI2PhaserRawValidIndex]>=.5f&&!staleFrequency;
                const float byte=float(std::clamp(std::round(double(snapshot_[size_t(useRaw?raw:normal)])),0.,axis==6?5.:127.));
                for(const int index:{normal,raw})if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            for(size_t axis=0;axis<kEqualizerParameters.size();++axis) {
                const int normal=kEqualizerParameters[axis],raw=kRawEqualizerParameters[axis];
                const bool r=std::isfinite(last_[size_t(raw)])&&normalized_[size_t(raw)]!=last_[size_t(raw)];
                const bool restored=!std::isfinite(last_[size_t(raw)]);
                const bool useRaw=(r||restored)&&snapshot_[kTI2EqualizerRawValidIndex]>=.5f;
                const float byte=float(std::clamp(std::round(double(snapshot_[size_t(useRaw?raw:normal)])),0.,127.));
                for(const int index:{normal,raw})if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            for(size_t axis=0;axis<kCharacterParameters.size();++axis) {
                const int normal=kCharacterParameters[axis],raw=kRawCharacterParameters[axis];
                const bool r=std::isfinite(last_[size_t(raw)])&&normalized_[size_t(raw)]!=last_[size_t(raw)];
                const bool restored=!std::isfinite(last_[size_t(raw)]);
                const bool useRaw=(r||restored)&&snapshot_[kTI2CharacterRawValidIndex]>=.5f;
                const float byte=float(std::clamp(std::round(double(snapshot_[size_t(useRaw?raw:normal)])),0.,127.));
                for(const int index:{normal,raw})if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            for(const auto& binding:kTIPitchBindings) {
                const int normal=binding.editor,raw=binding.raw;
                const bool restored=!std::isfinite(last_[size_t(raw)]);
                const bool rawChanged=std::isfinite(last_[size_t(raw)]) && normalized_[size_t(raw)]!=last_[size_t(raw)];
                const int flag=binding.axis==5 || binding.axis==6 ? kTI2UnisonMixIndex : kTI2PitchControlsIndex;
                const bool useRaw=(restored || rawChanged) && snapshot_[size_t(flag)]>=.5f;
                const bool originalThird=restored && binding.axis==7 && snapshot_[size_t(kTIOriginalCharacterPresentIndex)]>=.5f;
                const int selected=originalThird ? binding.original : useRaw ? raw : normal;
                const float byte=float(std::clamp(std::round(double(snapshot_[size_t(selected)])),0.,127.));
                for(const int index:{normal,raw})if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            if(snapshot_[size_t(kTI2DistortionRawValidIndex)]<.5f)
                migrateDistortionEditors([this](int parameter){return snapshot_[size_t(parameter)];},
                    [this](int parameter,float value){
                        writeChoiceUI(parameter,value);
                        snapshot_[size_t(parameter)]=get(parameter);
                        normalized_[size_t(parameter)]=getNormalised(parameter);
                    });
            for(size_t axis=0;axis<kDistortionParameters.size();++axis) {
                const int normal=kDistortionParameters[axis],raw=kRawDistortionParameters[axis];
                const bool restored=!std::isfinite(last_[size_t(raw)]);
                const bool rawChanged=std::isfinite(last_[size_t(raw)]) && normalized_[size_t(raw)]!=last_[size_t(raw)];
                const bool native=snapshot_[size_t(kTI2DistortionRawValidIndex)]>=.5f;
                const bool originalLegacy=restored && !native && snapshot_[size_t(kTIOriginalCharacterPresentIndex)]>=.5f &&
                    !(axis==5 && snapshot_[size_t(kTI2DistortionQualityValidIndex)]>=.5f);
                const bool useRaw=(restored || rawChanged) && (native || (axis==5 && snapshot_[size_t(kTI2DistortionQualityValidIndex)]>=.5f));
                const int selected=originalLegacy ? kTIOriginalDistortionParameters[axis] : useRaw ? raw : normal;
                const float byte=float(std::clamp(std::round(double(snapshot_[size_t(selected)])),0.,127.));
                for(const int index:{normal,raw})if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            const auto patch=makePatch(snapshot_);
            if(patch.ti2OriginalParameters.present) {
                const auto update=[this,&patch](int index,unsigned ordinal) {
                    const float byte=patch.ti2OriginalParameters.values[ordinal];
                    if(snapshot_[size_t(index)]!=byte) {
                        publishParameter(index,byte);
                        snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                    }
                };
                for(size_t row=0;row<kTIOriginalMatrixSlots.size();++row) {
                    const auto& indices=kTIOriginalMatrixSlots[row];
                    const auto& ordinals=virion::ti2::matrix_parameters::slots[row];
                    update(indices.source,ordinals.source);
                    for(size_t leg=0;leg<3;++leg) {
                        update(indices.destinations[leg],ordinals.destinations[leg]);
                        update(indices.amounts[leg],ordinals.destinations[leg]+1);
                    }
                }
            }
            if(patch.oscillator3Routing==virion::Oscillator3Routing::legacy) {
                const int mode=oscillator3ModeForPatch(patch);
                if(getInt(kOscillator3ModeIndex)!=mode) {
                    // A legacy level or modulation edit can activate OSC3.
                    // Update its readout without making a new routing gesture.
                    writeChoiceUI(kOscillator3ModeIndex,float(mode));
                    snapshot_[kOscillator3ModeIndex]=float(mode);
                    normalized_[kOscillator3ModeIndex]=getNormalised(kOscillator3ModeIndex);
                    const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
                    const auto& visible=kUIPageQLinkTargets[size_t(uiPage())];
                    for(size_t slot=0;slot<kSharedKnobs.size();++slot) {
                        const auto& binding=kSharedKnobs[slot];
                        if(binding.selector!=kOscillator3ModeIndex)continue;
                        const bool notify=!nativeTabs_ || std::find(visible.begin(),visible.end(),binding.knob)!=visible.end();
                        syncSharedKnob(slot,generation,notify);
                    }
                }
            }
            for(const int index:{kTI2AmplitudeIndex,kTI2FilterEnvelopeIndex,kTI2AmplitudeVelocityIndex,kTI2PitchControlsIndex,kTI2UnisonMixIndex,kTI2DistortionRawValidIndex,kTI2DistortionQualityValidIndex})if(snapshot_[size_t(index)]<.5f) {
                publishParameter(index,1.f);
                snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
            }
            if(patch.ti2OriginalParameters.present)for(size_t i=0;i<kTIOriginalEnvelopeParameters.size();++i) {
                const int index=kTIOriginalEnvelopeParameters[i];
                const float byte=patch.ti2OriginalParameters.values[54+i];
                if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);
                    snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            if(patch.ti2OriginalParameters.present)for(const auto& binding:kModEnvelopeSlopeBindings) {
                if(snapshot_[size_t(binding.original)]!=snapshot_[size_t(binding.slope)]) {
                    publishParameter(binding.original,snapshot_[size_t(binding.slope)]);
                    snapshot_[size_t(binding.original)]=get(binding.original);
                    normalized_[size_t(binding.original)]=getNormalised(binding.original);
                }
            }
            if(patch.ti2OriginalParameters.present)for(const auto& binding:kTIPitchBindings) {
                const int index=binding.original;
                const float byte=patch.ti2OriginalParameters.values[virion::ti2::pitch_parameters::ordinals[binding.axis]];
                if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            if(patch.ti2OriginalParameters.present)for(size_t axis=0;axis<kTIOriginalDistortionParameters.size();++axis) {
                const int index=kTIOriginalDistortionParameters[axis];
                const float byte=patch.ti2OriginalParameters.values[virion::ti2::distortion_parameters::ordinals[axis]];
                if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            if(patch.ti2OriginalParameters.present) {
                const int index=kTIOriginalAmplitudeVelocityParameter;
                const float byte=patch.ti2OriginalParameters.values[188];
                if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);
                    snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            for(const auto setting:{std::pair<int,float>{kTI2CharacterRawValidIndex,1.f},
                                    std::pair<int,float>{kTI2EqualizerRawValidIndex,1.f},
                                    std::pair<int,float>{kTI2PhaserRawValidIndex,1.f},
                                    std::pair<int,float>{kPhaserFrequencyEditedIndex,0.f}}) {
                const int index=setting.first;
                if(snapshot_[size_t(index)]!=setting.second) {
                    publishParameter(index,setting.second);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            if(patch.ti2OriginalParameters.present)for(size_t axis=0;axis<kTIOriginalCharacterParameters.size();++axis) {
                const int index=kTIOriginalCharacterParameters[axis];
                const float byte=patch.ti2OriginalParameters.values[virion::ti2::character::parameterOrdinals[axis]];
                if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            if(patch.ti2OriginalParameters.present)for(size_t axis=0;axis<kTIOriginalEqualizerParameters.size();++axis) {
                const int index=kTIOriginalEqualizerParameters[axis];
                const float byte=patch.ti2OriginalParameters.values[virion::ti2::equalizer::parameterOrdinals[axis]];
                if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            if(patch.ti2OriginalParameters.present)for(size_t axis=0;axis<kTIOriginalPhaserParameters.size();++axis) {
                const int index=kTIOriginalPhaserParameters[axis];
                const float byte=patch.ti2OriginalParameters.values[virion::ti2_phaser::parameterOrdinals[axis]];
                if(snapshot_[size_t(index)]!=byte) {
                    publishParameter(index,byte);snapshot_[size_t(index)]=get(index);normalized_[size_t(index)]=getNormalised(index);
                }
            }
            const auto displayPatch=engine_.settledFilterDisplay(patch,visualRate_.load());
            for(size_t f=0;f<2;++f) {
                publishParameter(kFilterAvailableParameters[f],(virion::analogFilterMode(f?displayPatch.filter2Mode:displayPatch.filter1Mode)&&!filtersReady_)?0.f:1.f);
                publishParameter(kFilterCutoffParameters[f],float(f?displayPatch.cutoff2Hz:displayPatch.cutoffHz));
                publishParameter(kFilterQParameters[f],float(f?displayPatch.resonance2Q:displayPatch.resonanceQ));
            }
            publishParameter(kFilterGraphOffsetIndex,float(displayPatch.filter2OffsetSemitones));
            int status=0;
            const bool legacyThird=patch.oscillator3Routing==virion::Oscillator3Routing::legacy;
            unsigned sourceMask=0;
            for(size_t osc=0;osc<3;++osc)if((osc<2 || legacyThird) && getBool(kOscillatorNativeRequiredParameters[osc]) && nativeOscillatorType(osc)>=2)sourceMask|=1u<<osc;
            const bool independentThird=virion::independentOscillator3(patch);
            const auto missingTable=[&](virion::Waveform waveform,unsigned source) {
                return waveform==virion::Waveform::wavetable && tableSource(patch.wavetableIds[source],false).frames()==0;
            };
            using WaveResourceStatus=virion::ti2::WaveResourceStatus;
            const auto waveStatus=virion::ti2::waveResourceStatus(patch,oscillatorVisualTables_.get(),engine_.ti2WaveLibrary(),sourceMask);
            if(waveStatus==WaveResourceStatus::oscillatorTables || !virion::Engine::supportsTI2HyperSawResources(patch,oscillatorVisualTables_.get()))
                status=6;
            else if(waveStatus==WaveResourceStatus::waveIdentity)status=7;
            else if(waveStatus==WaveResourceStatus::grainKernel)status=8;
            else if(!virion::Engine::supportsTI2ClassicAtlas(patch,oscillatorVisualTables_.get()))status=9;
            else if(!virion::Engine::supportsTI2OscillatorOutputResources(patch,oscillatorVisualTables_.get()))status=6;
            else if(((patch.ti2Amplitude || patch.ti2FilterEnvelope) && !envelopeReady_) ||
                (patch.ti2AmplitudeVelocity && !engine_.hasTI2AmplitudeVelocityResource()))status=1;
            else if(!engine_.supportsTI2WaveShaperDistortion(patch) || !engine_.supportsTI2SpiceDistortion(patch) || !engine_.supportsTI2PrimaryDistortion(patch) || !engine_.supportsTI2LegacyCommonDistortion(patch) || !engine_.supportsTI2LegacyReducers(patch) || !engine_.supportsTI2ModernReducers(patch) || !engine_.supportsTI2CommonDistortion(patch) || !engine_.supportsTI2Phaser(patch) || !engine_.supportsTI2Equalizer(patch) || !engine_.supportsTI2AnalogBoost(patch) || !engine_.supportsTI2Character(patch))status=5;
            else if(missingTable(patch.oscillator1,0) || missingTable(patch.oscillator2,1) ||
                (independentThird && missingTable(patch.oscillator3,2)))status=2;
            else if(!classicReady_ && !oscillatorsReady_ &&
                ((patch.oscillator1==virion::Waveform::classic&&patch.classicWaveIds[0]>=2)||
                 (patch.oscillator2==virion::Waveform::classic&&patch.classicWaveIds[1]>=2)||
                 (independentThird&&patch.oscillator3==virion::Waveform::classic&&patch.classicWaveIds[2]>=2)))status=3;
            else if(patch.arpeggiator.mode!=virion::ArpMode::off && patch.arpeggiator.pattern && !arpReady_)status=4;
            audioPatch_=patch;
            audioSettings_.patchStatus=status;
            audioSettings_.sourceMask=sourceMask;
            audioPatchKnown_=audioPatchPending_=true;
            last_=normalized_;
            for(size_t step=0;step<kArpStepParameters.size();++step)processedArpNormals_[step].store(normalized_[size_t(kArpStepParameters[step])],std::memory_order_release);
        }
        const auto controllerGeneration=uiBindingGeneration_.load(std::memory_order_acquire);
        for(size_t i=0;i<softControllerPending_.size();++i) {
            audioSettings_.controllers[i]=softControllers_[i].load(std::memory_order_acquire);
            const int pending=softControllerPending_[i].exchange(-1,std::memory_order_acq_rel);
            audioSettings_.pendingControllers[i]=pending;
            if(pending>=0)softControllers_[i].store(pending,std::memory_order_release);
        }
        for(size_t row=0;row<tiMatrixSourceEvents_.size();++row)
            audioSettings_.matrixSourceEvents[row]=tiMatrixSourceEvents_[row].load(std::memory_order_acquire);
        audioSettings_.singleProgramLoadEvent=singleProgramLoadEvents_.load(std::memory_order_acquire);
        audioSettings_.bpm=ctx.transport.tempoValid?ctx.transport.bpm:120;
        audioSettings_.playing=ctx.transport.playing;
        audioSettings_.workers=uint8_t(engineWorkerCountRequested());
        audioSettings_.width=1.;
        audioSettings_.master=getInt(kMasterVolumeIndex);
        if(threadedAudio_)processThreadedAudio(ctx,*threadedAudio_,controllerGeneration);
        else {
            applyRenderSettings(audioSettings_,audioPatchPending_?&audioPatch_:nullptr,false,0);
            audioPatchPending_=false;
            renderAudio(ctx.outputs[0],ctx.outputs[1],ctx.numFrames,ctx.midi,ctx.numMidiEvents,audioSettings_,true);
        }
        const int status=resourceStatus_.load(std::memory_order_acquire);
        const bool missing=status!=0;
        if(missing!=getBool(kResourceStatusIndex))publishParameter(kResourceStatusIndex,missing?1.f:0.f);
        else if(status!=reportedResourceStatus_)queueHostUpdate(kResourceStatusIndex);
        reportedResourceStatus_=status;
        for(auto& pending:pendingWavetableOptInState_)pending.store(false);
    }
    void processHostAudio(float** inputs,float** outputs,int frames) {
        if(!nativeTabs_) {
            internalProcess(inputs,outputs,frames);
            return;
        }
        // The SDK gives us the delivered frame count and sample rate, but no
        // absolute hardware deadline. Measure the complete SDK callback span.
        const double rate=sampleRate();
        callbackMissingAudio_=false;
        const auto start=AudioClock::now();
        internalProcess(inputs,outputs,frames);
        double elapsed=std::chrono::duration<double>(AudioClock::now()-start).count();
#ifdef VIRION_ADAPTER_TEST
        if(hostCallbackDurationForTest_)elapsed=hostCallbackDurationForTest_->count();
#endif
        const bool late=elapsed*rate>frames;
        if(late)
            audioHealthEvents_.fetch_or(engineOverrunHealth,std::memory_order_relaxed);
        // One incident per host callback, even when both conditions occur or
        // the SDK divides a callback into several internal processing spans.
        if(late || callbackMissingAudio_) {
            const auto count=missedCallbacks_.load(std::memory_order_relaxed);
            if(count!=std::numeric_limits<uint32_t>::max())
                missedCallbacks_.store(count+1,std::memory_order_relaxed);
        }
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
        return kMatrixQLinkTargets[slot];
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
    int filterModeQLinkPanel(int index) const {
        if(!nativeTabs_ || (index!=kFilterModeCursors[0] && index!=kFilterModeCursors[1]))return -1;
        const int panel=kChoicePanelForControl[size_t(index)];
        return !getBool(kChoicePanelBindings[size_t(panel)].open)?panel:-1;
    }
    bool setFilterModeQLink(int index,float normal) {
        const int panel=filterModeQLinkPanel(index);
        if(panel<0)return false;
        if(!std::isfinite(normal) || choiceRestoreInProgress() || hostProxyEcho(index))return true;
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const int option=int(param(index).toPlain(std::clamp(normal,0.f,1.f)));
        if(option!=choiceCursorForTarget(binding)) {
            setNormalised(binding.target,choiceNormal(binding,option));
            queueHostUpdate(binding.target);
        }
        return true;
    }
    bool isNativeEnvelopeSlope(int index) const {
        return nativeTabs_ && std::find(kEnvelopeSlopeParameters.begin(),kEnvelopeSlopeParameters.end(),index)!=
                              kEnvelopeSlopeParameters.end();
    }
    static constexpr float envelopeSlopeHostValue(int raw) {
        // TI stores Hold at 64/127. Center the bipolar knob exactly on Hold
        // while keeping every detent and both endpoints.
        return raw<=64?float(raw)/128.f:.5f+float(raw-64)/126.f;
    }
    bool setEnvelopeSlopeFromHost(int index,float normal) {
        if(!isNativeEnvelopeSlope(index))return false;
        if(!std::isfinite(normal))return true;
        const float value=std::clamp(normal,0.f,1.f);
        const int raw=int(std::lround(value<=.5f?value*128.f:64.f+(value-.5f)*126.f));
        const bool changed=raw!=getInt(index);
        if(changed)set(index,float(raw));
        if(changed || value!=envelopeSlopeHostValue(raw))queueHostUpdate(index);
        return true;
    }
    float hostParameterValue(int index) const {
        if(const int slot=envelopePathSlot(index);slot>=0) {
            const auto revision=envelopePlotRevisions_[size_t(slot/kEnvelopePathsPerView)].load(std::memory_order_acquire);
            return float(static_cast<uint16_t>(revision))/65535.f;
        }
        if(const int fade=envelopeFadeSlot(index);fade>=0) {
            const auto& binding=kEnvelopeFadeBindings[size_t(fade)];
            const float sustain=getNormalised(binding.sustain);
            const int slope=getInt(binding.slope);
            return slope<64?sustain*(float(slope)/64.f):
                sustain+(1.f-sustain)*(float(slope-64)/63.f);
        }
        if(const int filter=filterEnvelopeKnobSlot(index);filter>=0)
            return filterEnvelopeAmountNormal(size_t(filter));
        if(isNativeEnvelopeSlope(index))return envelopeSlopeHostValue(getInt(index));
        if(const int panel=filterModeQLinkPanel(index);panel>=0)
            return param(index).toNormalised(float(choiceCursorForTarget(kChoicePanelBindings[size_t(panel)])));
        if(index==kSoftKnobNameDraftIndex)
            return param(index).toNormalised(float(softNameDraftRevision_.load(std::memory_order_acquire)));
        if(index==kSettingsViewIndex)
            return param(index).toNormalised(float(settingsView()));
        if(const int slot=presetCategorySlot(index);slot>=0)
            return float(currentPresetCategory(size_t(slot)))/32.f;
        // The native vertical scrollbar draws its maximum at the top.
        if(index==kBrowserScrollIndex || index==kBrowserCategoryScrollIndex)
            return 1.f-getNormalised(index);
        if(index==kSoftDestinationPickerScroll && !matrixSearchActive() &&
           getInt(kSoftDestinationPickerMode)==VirionSoftDestinationPicker::closed)return 1.f;
        if(const int row=browserCategoryRow(index);row>=0 || index==kBrowserCurrentCategoriesIndex) {
            const bool current=index==kBrowserCurrentCategoriesIndex;
            const int preset=current?kBrowserCurrentIndex:kBrowserRows[size_t(row)];
            const auto normal=getNormalised(preset);
            const int program=current?currentProgram():int(param(preset).toPlain(normal))-1;
            const float refresh=std::fmod(normal,1.f);
            const bool user=isUserPreset(program);
            if(current)return (user?.75f:0.f)+.25f*refresh;
            const bool favorite=program>=0 &&
                favoriteBrowserRows_[size_t(row)].load(std::memory_order_acquire)==program+1;
            // Four frames, grouped by origin. Keep the refresh offset inside
            // the same frame whether the host rounds or floors its index.
            constexpr std::array<float,4> frames{0.f,.3125f,.5625f,.875f};
            return frames[2*size_t(user)+size_t(favorite)]+.109375f*refresh;
        }
        if(runtimeSettingsReadout(index))
            return visualObserved_[size_t(index)].load(std::memory_order_acquire);
        if(const int slot=softKnobDialSlot(index);slot>=0 && !choiceRestoreInProgress()) {
            const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
            const float normal=softKnobNormal(softSoundTarget(slot));
            if(generation==uiBindingGeneration_.load(std::memory_order_acquire) && !choiceRestoreInProgress())
                return normal;
        }
        if(isNativePageQLink(index)) {
            const int target=nativePageQLinkTarget(index);
            return target>=0?getNormalised(target):0.f;
        }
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
            pairedControlEditSequence_.fetch_add(1,std::memory_order_acq_rel);
            std::atomic_thread_fence(std::memory_order_release);
            if(detent<0)publishParameter(enabled,0);
            publishParameter(velocity,float(std::max(0,detent)));
            if(detent>=0)publishParameter(enabled,1);
            pairedControlEditSequence_.fetch_add(1,std::memory_order_release);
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
    bool setFilterEnvelopeAmount(int index,float normal) {
        const int filter=filterEnvelopeKnobSlot(index);
        if(filter<0)return false;
        if(!std::isfinite(normal) || choiceRestoreInProgress() || hostProxyEcho(index) ||
           choiceCommandGate_.test_and_set(std::memory_order_acquire))return true;
        const auto& binding=kFilterEnvelopeAmountBindings[size_t(filter)];
        normal=std::clamp(normal,0.f,1.f);
        if(!choiceRestoreInProgress() && normal!=filterEnvelopeAmountNormal(size_t(filter))) {
            const float signedDepth=2.f*(normal-.5f);
            const float depth=std::abs(signedDepth);
            // At zero the saved polarity still determines the direction of
            // the envelope when matrix modulation adds depth.
            const bool changePolarity=signedDepth!=0 && (signedDepth>0)!=getBool(binding.positive);
            const bool changeDepth=depth!=getNormalised(binding.depth);
            pairedControlEditSequence_.fetch_add(1,std::memory_order_acq_rel);
            std::atomic_thread_fence(std::memory_order_release);
            if(changePolarity)setNormalised(binding.positive,signedDepth>0?1.f:0.f);
            if(changeDepth)setNormalised(binding.depth,depth);
            pairedControlEditSequence_.fetch_add(1,std::memory_order_release);
            if(changePolarity)queueHostUpdate(binding.positive);
            if(changeDepth)queueHostUpdate(binding.depth);
            syncFilterEnvelopeAmount(size_t(filter));
        }
        choiceCommandGate_.clear(std::memory_order_release);
        return true;
    }
    VstIntPtr setFilterEnvelopeAmountText(int index,const char* text) {
        if(filterEnvelopeKnobSlot(index)<0)return -1;
        if(!text)return 0;
        char* end=nullptr;
        const float value=std::strtof(text,&end);
        const auto& parameter=param(index);
        if(end==text || *end || !std::isfinite(value) || value<parameter.min || value>parameter.max)return 0;
        return setFilterEnvelopeAmount(index,parameter.toNormalised(value));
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
           browserOverlayOpen() ||
           (publishingProxyThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
            publishingProxyIndex_.load(std::memory_order_relaxed)==index) ||
           choiceCommandGate_.test_and_set(std::memory_order_acquire))return true;
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        const int target=softSoundTarget(slot);
        const auto& dial=softDialPublication_[size_t(slot)];
        normal=std::clamp(normal,0.f,1.f);
        // Q-Links can move as soon as the preset is committed. Until the
        // host gets this binding's dial value, ignore its old dial readback.
        const bool staleEcho=!expectedGeneration && !dial.matches(generation,target) &&
            normal==dial.normal.load(std::memory_order_acquire);
        if(!choiceRestoreInProgress() && (!expectedGeneration ||
           (expectedGeneration==generation && expectedTarget==target)) && !staleEcho) {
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
        out=hostNames[size_t(slot)];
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
    VstIntPtr setSoftKnobNameText(int index,const char* text) {
        const int slot=softNameEditorSlot(index);
        if(slot<0)return -1;
        if(!text || choiceRestoreInProgress())return 0;
        // Parameter display strings have a 31-byte ABI. Keep whole UTF-8
        // characters, reject controls, and never turn a name into a number.
        std::array<unsigned char,33> bytes{};
        size_t length=0;
        while(length<softKnobNameByteLimit && text[length]) {
            const auto first=static_cast<unsigned char>(text[length]);
            const size_t width=first<0x80?1:first>=0xc2 && first<=0xdf?2:
                first>=0xe0 && first<=0xef?3:first>=0xf0 && first<=0xf4?4:0;
            if(!width || first<32 || first==127)return 0;
            if(length+width>softKnobNameByteLimit)break;
            uint32_t code=width==1?first:first&((1u<<(7-width))-1u);
            for(size_t i=1;i<width;++i) {
                const auto next=static_cast<unsigned char>(text[length+i]);
                if((next&0xc0)!=0x80)return 0;
                code=(code<<6)|(next&0x3f);
            }
            if((width==2 && code<0x80) || (width==3 && code<0x800) ||
               (width==4 && code<0x10000) || (code>=0xd800 && code<=0xdfff) || code>0x10ffff)return 0;
            for(size_t i=0;i<width;++i)bytes[length+i]=static_cast<unsigned char>(text[length+i]);
            length+=width;
        }
        if(choiceCommandGate_.test_and_set(std::memory_order_acquire))return 0;
        if(choiceRestoreInProgress()){choiceCommandGate_.clear(std::memory_order_release);return 0;}
        closeSoftKnobNameDraft();
        storeSoftKnobName(slot,bytes);
        choiceCommandGate_.clear(std::memory_order_release);
        return 1;
    }
    bool sharedKnobName(int index,std::string& name)const {
        const int slot=sharedKnobSlot(index);
        if(slot<0)return false;
        const auto& binding=kSharedKnobs[size_t(slot)];
        if(index!=binding.knob || binding.caption<0)return false;
        const int mode=sharedKnobMode(binding);
        if(binding.selector==kFilterCutoffLinkIndex) {
            name=param(binding.modes[size_t(mode/2)].target).name;
            return true;
        }
        const int caption=sharedKnobCaption(binding,mode);
        name=param(binding.caption).choices[size_t(caption)];
        if(name.empty() && !caption) {
            name=param(index).name;
            return true;
        }
        if(name.empty())name="SHAPE";
        const auto oscillator=std::find(kOscillatorTypeParameters.begin(),kOscillatorTypeParameters.end(),binding.selector);
        if(oscillator!=kOscillatorTypeParameters.end())
            name="Osc "+std::to_string(oscillator-kOscillatorTypeParameters.begin()+1)+" "+name;
        return true;
    }
    bool isNativePageQLink(int index)const {
        const int slot=sharedKnobSlot(index);
        return nativeTabs_ && slot>=0 && index==kSharedKnobs[size_t(slot)].knob &&
               (kSharedKnobs[size_t(slot)].caption<0 || index==kTIMainFilter2QLinkIndex);
    }
    int nativePageQLinkTarget(int index)const {
        const auto& binding=kSharedKnobs[size_t(sharedKnobSlot(index))];
        return binding.modes[size_t(sharedKnobMode(binding)/2)].target;
    }
    const char* nativePageQLinkName(int index)const {
        const auto& binding=kSharedKnobs[size_t(sharedKnobSlot(index))];
        const int mode=sharedKnobMode(binding);
        const auto& route=binding.modes[size_t(mode/2)];
        if(route.target<0)return "Unassigned";
        if(index==kTIMainFilter2QLinkIndex)return param(route.target).name.c_str();
        return mode%2?"PULSE WIDTH":route.name;
    }
    void setProgram(int program) {applyFactoryProgram(program,ProgramLoad::host);}
    bool setBrowserProgramFromHost(int index,float normal) {
        if(!nativeTabs_ || index!=kBrowserCurrentIndex)return false;
        if(!std::isfinite(normal) || normal<0 || normal>1 || hostProxyEcho(index) || choiceRestoreInProgress())return true;
        const auto& parameter=param(index);
        const int program=int(std::lround(parameter.toPlain(normal)));
        if(program>=0 && program<presetCount() && program!=currentProgram() &&
           normal==parameter.toNormalised(float(program))) {
            pendingBrowserRequest_.store(-1,std::memory_order_release);
            pendingBrowserSteps_.store(0,std::memory_order_release);
            pendingBrowserReplay_.store(program,std::memory_order_release);
        }
        return true;
    }
    int currentProgram()const {return committedProgram_.load(std::memory_order_acquire);}
    bool usesFactoryPresetFiles()const {return factoryPresetFiles_;}
    bool engineThreadRequested()const {return getBool(kEngineThreadIndex);}
    size_t engineWorkerCountRequested()const {
        return size_t(std::clamp(getInt(kEngineWorkerCountIndex),1,int(VirionVoiceWorkers::maxBanks)));
    }
    // Host menu positions are a presentation order; chunks keep canonical bank IDs.
    int presetProgramAtHostSlot(int slot)const {
        const auto& order=presetLibrary_.categories[0];
        return slot>=0 && size_t(slot)<order.size()?order[size_t(slot)]:-1;
    }
    int presetHostSlot(int program)const {
        const auto& order=presetLibrary_.categories[0];
        const auto found=std::find(order.begin(),order.end(),program);
        return found==order.end()?-1:int(found-order.begin());
    }
#ifdef VIRION_PRESET_FEATURE_AUDIT
    virion::Engine& presetEngineForAudit(){return engine_;}
    std::array<bool,6> presetResourcesForAudit()const {
        return {{oscillatorsReady_,wavesReady_,filtersReady_,envelopeReady_,arpReady_,analogBoostReady_}};
    }
#endif
    int presetCount()const {return int(presetLibrary_.entries.size());}
    bool isUserPreset(int program)const {
        return program>=0 && program<presetCount() && presetLibrary_.entries[size_t(program)].user;
    }
    std::string browserCategoryText(int program) const {
        return program>=0 && program<presetCount()?VirionPresetLibrary::categoryText(presetLibrary_.entries[size_t(program)]):"";
    }
#ifdef VIRION_ADAPTER_TEST
    std::vector<bool> previewPresetFavorites() const {
        const auto keys=presetFavorites_->snapshot();
        std::vector<bool> result;
        result.reserve(presetLibrary_.entries.size());
        for(const auto& entry:presetLibrary_.entries)result.push_back(keys.count(entry.favoriteKey)!=0);
        return result;
    }
#endif
    std::string presetName(int program)const {
        return factoryPresetFiles_?VirionPresetLibrary::hostName(presetLibrary_.entries[size_t(program)]):programName(program);
    }
    std::string filePresetTitle(int program)const {
        if(size_t(program)>=VirionPresetLibrary::edmCount)return presetName(program);
        // Match the name stored in the portable factory preset's <preset> field.
        const auto& name=presetLibrary_.entries[size_t(program)].name;
        const auto start=name.find_first_not_of(' ',6);
        return start==std::string::npos?std::string{}:name.substr(start);
    }
    const std::vector<uint8_t>& internalSaveState() {
        const std::vector<uint8_t>* chunk;
        for(;;) {
            const auto edit=pairedControlEditSequence_.load(std::memory_order_acquire);
            const auto matrixEdit=tiMatrixEditSequence_.load(std::memory_order_acquire);
            if((edit|matrixEdit)&1u){std::this_thread::yield();continue;}
            chunk=&mpc::Plugin::internalSaveState();
            std::atomic_thread_fence(std::memory_order_acquire);
            if(edit==pairedControlEditSequence_.load(std::memory_order_relaxed) &&
               matrixEdit==tiMatrixEditSequence_.load(std::memory_order_relaxed))break;
        }
        const auto records=projectStateRecords(chunk->data(),chunk->size());
        if(!records || records->plots.empty())return *chunk;
        omitStateRecords(chunk->data(),chunk->size(),*records,false,projectState_);
        return projectState_;
    }
    const std::vector<uint8_t>& savePresetState() {
        const auto& chunk=internalSaveState();
        const auto settings=projectStateRecords(chunk.data(),chunk.size());
        if(!settings || !hasProjectRecords(*settings))return chunk;
        omitStateRecords(chunk.data(),chunk.size(),*settings,true,presetState_);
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
            if(program>=VirionPresetLibrary::edmCount)return false;
            return applyFactoryProgram(int(program),ProgramLoad::host);
        }
        const auto settings=projectStateRecords(data,size);
        if(!settings)return false;
        std::vector<uint8_t> preset;
        if(!settings->plots.empty() || (!project && hasProjectRecords(*settings))) {
            // Old chunks may contain display geometry. Ignore it before the
            // SDK writes live values; the normal restore epoch rebuilds plots
            // from canonical controls and resources. Presets also omit settings.
            omitStateRecords(data,size,*settings,!project,preset);
            data=preset.data();
            size=preset.size();
        }
        ChoiceRestoreScope scope(*this);
        std::array<float,kMainOverviewParameters.size()> priorMain{};
        if(nativeTabs_)for(size_t i=0;i<priorMain.size();++i)
            priorMain[i]=getNormalised(kMainOverviewParameters[i]);
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_acq_rel);
        std::atomic_thread_fence(std::memory_order_release);
        // The SDK restores only records present in a chunk. Use compatibility
        // defaults for playback fields added after older chunks were saved.
        std::array<float,kPatchCompatibilityParameters.size()> priorPlayback{};
        for(size_t i=0;i<priorPlayback.size();++i) {
            const int index=kPatchCompatibilityParameters[i];
            priorPlayback[i]=getNormalised(index);
            setNormalised(index,param(index).toNormalised(param(index).def));
        }
        std::array<std::array<float,11>,3> priorSoftNames{};
        for(size_t slot=0;slot<3;++slot)for(size_t byte=0;byte<11;++byte) {
            const int index=kSoftKnobNameWords[slot][byte];
            priorSoftNames[slot][byte]=getNormalised(index);
            values_[size_t(index)]->store(0,std::memory_order_relaxed);
        }
        const int browserCategory=getInt(kBrowserCategoryIndex),browserPage=getInt(kBrowserPageIndex);
        const float priorKeyMode=getNormalised(kKeyModeIndex);
        setNormalised(kKeyModeIndex,0);
        const float priorOscillator3Routing=getNormalised(kOscillator3RoutingIndex);
        // Old projects store only OSC3's independent source and its level.
        setNormalised(kOscillator3RoutingIndex,0);
        std::array<float,kPitchBendParameters.size()> priorBend{};
        for(size_t i=0;i<priorBend.size();++i) {
            const int index=kPitchBendParameters[i];
            priorBend[i]=getNormalised(index);
            const auto& parameter=param(index);
            setNormalised(index,parameter.toNormalised(parameter.def));
        }
        std::array<float,kOscillatorDepthParameters.size()> priorOscillatorDepths{};
        for(size_t i=0;i<priorOscillatorDepths.size();++i) {
            const int index=kOscillatorDepthParameters[i];
            priorOscillatorDepths[i]=getNormalised(index);
            setNormalised(index,param(index).toNormalised(param(index).def));
        }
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
        const float previousTIMatrixEnabled=getNormalised(kTIRawMatrixEnabledIndex);
        const float previousMatrixMode=getNormalised(kMatrixModeIndex);
        const float previousPortableFixedLfo=getNormalised(kPortableFixedLfoIndex);
        setNormalised(kTIRawMatrixEnabledIndex,0);
        setNormalised(kMatrixModeIndex,0);
        setNormalised(kPortableFixedLfoIndex,0);
        std::array<float,virion_ti_matrix::rawParameters.size()> priorRawMatrix{};
        for(size_t i=0;i<priorRawMatrix.size();++i) {
            const int index=virion_ti_matrix::rawParameters[i];
            const auto& control=param(index);
            priorRawMatrix[i]=getNormalised(index);
            setNormalised(index,control.toNormalised(control.def));
        }
        std::array<float,kSwitchedEffectModes.size()> priorEffectSwitches{};
        for(size_t i=0;i<kSwitchedEffectModes.size();++i) {
            const int enabled=kSwitchedEffectModes[i].enabled;
            priorEffectSwitches[i]=getNormalised(enabled);
            // Chunks written before the independent switches treated any
            // nonzero selector as enabled. Explicit saved switches win.
            if(settings->effectModes[i])setNormalised(enabled,1);
        }
        savedSharedChoiceOpen_=false;
        savedSharedChoiceOwner_=-1;
        savedSharedChoiceCursor_=0;
        savedSharedChoiceRow_=0;
        stateRestoreThread_.store(std::this_thread::get_id(),std::memory_order_release);
        const bool restored=mpc::Plugin::internalLoadState(data,size);
        if(restored) {
            if(get(kTIOriginalCharacterPresentIndex)>=.5f)
                for(size_t i=0;i<kModEnvelopeSlopeBindings.size();++i)
                    if(!settings->modEnvelopeSlopes[i]) {
                        const auto& binding=kModEnvelopeSlopeBindings[i];
                        publishParameter(binding.slope,get(binding.original));
                    }
            normalizeLegacyEffectModes([this](int index){return get(index);},
                                       [this](int index,float value){publishParameter(index,value);});
        } else for(size_t i=0;i<kSwitchedEffectModes.size();++i)
            setNormalised(kSwitchedEffectModes[i].enabled,priorEffectSwitches[i]);
        if(!restored)for(size_t i=0;i<priorPlayback.size();++i)
            setNormalised(kPatchCompatibilityParameters[i],priorPlayback[i]);
        if(!restored)for(size_t slot=0;slot<3;++slot)for(size_t byte=0;byte<11;++byte)
            values_[size_t(kSoftKnobNameWords[slot][byte])]->store(priorSoftNames[slot][byte],std::memory_order_relaxed);
        if(restored && project) {
            const auto legacy=std::find(kProjectSettings.begin(),kProjectSettings.end(),kLegacyEngineWorkerCountIndex);
            const bool hasLegacyWorkers=settings->settings[size_t(legacy-kProjectSettings.begin())].begin!=0;
            for(size_t i=0;i<kProjectSettings.size();++i) {
                if(settings->settings[i].begin)continue;
                const int index=kProjectSettings[i];
                const int oldCategory=std::clamp(getInt(kBrowserCategoryIndex),0,24);
                const float initial=index==kBrowserCategoriesIndex ? float(oldCategory?1u<<(oldCategory-1):0u) :
                    index==kEngineWorkerCountIndex && hasLegacyWorkers ?
                    float(1u<<std::clamp(getInt(kLegacyEngineWorkerCountIndex),0,2)) : param(index).def;
                publishParameter(index,initial);
            }
            closeBrowserSubpanels();
            preserveBrowserFilterOnOpen_.store(false,std::memory_order_release);
            storeBrowserValue(kBrowserCategoriesIndex,float(uint32_t(getInt(kBrowserCategoriesIndex))&categoryBuiltinMask_));
            storeBrowserValue(kBrowserFavoritesFilterIndex,get(kBrowserFavoritesFilterIndex));
            queueHostUpdate(kBrowserCategoriesIndex);
            queueHostUpdate(kBrowserFavoritesFilterIndex);
            writeBrowserValue(kBrowserCategorySummaryIndex,browserCategorySummaryValue());
            browserSearchReset_.store(true,std::memory_order_release);
            const auto scrollRecord=std::find(kProjectSettings.begin(),kProjectSettings.end(),kBrowserScrollIndex);
            if(settings->settings[size_t(scrollRecord-kProjectSettings.begin())].begin)requestBrowserView();
            else browserSearchActive_.store(false,std::memory_order_release);
        } else if(restored) {
            // An older preset can also carry a pending category choice in its UI extension.
            publishParameter(kBrowserCategoryIndex,float(browserCategory));
            publishParameter(kBrowserPageIndex,float(browserPage));
        }
        stateRestoreThread_.store(std::thread::id{},std::memory_order_release);
        if(restored) {
            committedProgram_.store(std::clamp(getInt(kBrowserCurrentIndex),0,presetCount()-1),std::memory_order_release);
            if(nativeTabs_)publishParameter(kUIBrowserOpenIndex,0);
            resetBrowserNavigation();
            // A preset recall leaves the project's browsing filters intact,
            // including when the recalled preset falls outside those filters.
            if(!project)preserveBrowserFilterOnOpen_.store(true,std::memory_order_release);
            if(getBool(kUIBrowserOpenIndex))requestBrowserView();
        }
        if(!restored) {
            setNormalised(kTIRawMatrixEnabledIndex,previousTIMatrixEnabled);
            setNormalised(kMatrixModeIndex,previousMatrixMode);
            setNormalised(kPortableFixedLfoIndex,previousPortableFixedLfo);
            for(size_t i=0;i<priorRawMatrix.size();++i)
                setNormalised(virion_ti_matrix::rawParameters[i],priorRawMatrix[i]);
        }
        tiMatrixReadbacksDirty_.store(false,std::memory_order_release);
        refreshTIMatrix();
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
        if(!restored) {
            setNormalised(kKeyModeIndex,priorKeyMode);
            setNormalised(kOscillator3RoutingIndex,priorOscillator3Routing);
        }
        const int oscillator3Mode=oscillator3ModeForControls([this](int index){return double(get(index));});
        if(getInt(kOscillator3ModeIndex)!=oscillator3Mode)
            publishParameter(kOscillator3ModeIndex,float(oscillator3Mode));
        if(!restored)for(size_t i=0;i<priorBend.size();++i)
            setNormalised(kPitchBendParameters[i],priorBend[i]);
        if(!restored)for(size_t i=0;i<priorOscillatorDepths.size();++i)
            setNormalised(kOscillatorDepthParameters[i],priorOscillatorDepths[i]);
        syncMonoSwitch();
        syncLfoWaveforms();
        if(restored && nativeTabs_)for(size_t i=0;i<priorMain.size();++i) {
            const int index=kMainOverviewParameters[i];
            if(!sameNormal(priorMain[i],getNormalised(index)))queueHostUpdate(index);
        }
        if(restored && savedSharedChoiceOpen_ && savedSharedChoiceOwner_>=0 &&
           savedSharedChoiceOwner_<int(kChoicePanelBindings.size())) {
            const auto& binding=kChoicePanelBindings[size_t(savedSharedChoiceOwner_)];
            // Matrix saves the chosen original ordinal in the field cursor.
            // Search text and the rank in its result list are temporary.
            const int cursor=matrixSearchPanel(savedSharedChoiceOwner_)?getInt(binding.cursor):savedSharedChoiceCursor_;
            openSharedChoice(savedSharedChoiceOwner_,cursor,savedSharedChoiceRow_);
        }
        if(restored)singleProgramLoadEvents_.fetch_add(1,std::memory_order_release);
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_release);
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
            if(!std::isfinite(normal) || normal<0 || normal>1)return;
            if((index>=0 && isRetiredLegacyModulationParameter(index)) || retiredMatrixExtraId(id))continue;
            if(index>=0 && isHostHiddenParameter(index) &&
               (id.rfind("matrix",0)==0 || id.rfind("ui.choice.matrix",0)==0))continue;
            if(index<0 || !canonicalExtraTarget(index) || seen[size_t(index)])return;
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
    double audibleSampleRate() const {return engine_.sampleRate();}
    auto audibleEqualizerBands() const {
        return virion::Effects::baseEqualizerCoefficients(engine_.patch(),engine_.sampleRate(),
            ti2EqualizerTables_?&*ti2EqualizerTables_:nullptr);
    }
    auto audibleCharacterStatus()const {return engine_.ti2CharacterStatus();}
    auto audibleMatrixControllerSlot(unsigned slot) const {return engine_.tiMatrixControllerSlot(slot);}
    unsigned audiblePatchComplexity() const {return engine_.patchComplexity();}
    float previewSoftKnobNormal(int slot)const {return softKnobNormal(softSoundTarget(slot));}
    bool previewSoftKnobEnabled(int slot)const {return softSoundTarget(slot)!=virion_ti_soft::unavailable;}
    virion_native_graph::TableSource previewTableReference(unsigned id) const {return tableSource(id,false);}
    const virion::ti2::OscillatorTables* previewOscillatorTables() const {return oscillatorVisualTables_.get();}
    const virion_native_graph::StoredWavePlots& previewStoredWavePlots() const {return storedWavePlots_;}
    double previewClassicSpectrum(unsigned id,double phase) const {
        return virion_visual::classicSpectrum(id,phase,classic_,oscillatorVisualTables_.get());
    }
    size_t activeVoices() const {return activeRenderNotes();}
    unsigned sourcePhaseRoutingMask() const {return engine_.sourcePhaseRoutingMask();}
    void setParameterObserver(void (*observer)(int)) {parameterObserver_=observer;}
    bool choiceCommandsPending()const {return pendingChoiceCommandsAny_.load(std::memory_order_acquire);}
#endif
    bool formatValue(int index,float plain,std::string& out) override {
        if(const int filter=filterEnvelopeKnobSlot(index);filter>=0) {
            out=param(index).display(param(index).toPlain(filterEnvelopeAmountNormal(size_t(filter))));
            return true;
        }
        if(const int panel=filterModeQLinkPanel(index);panel>=0) {
            const int target=kChoicePanelBindings[size_t(panel)].target;
            out=param(target).display(get(target));
            return true;
        }
        if(index==kSoftDestinationPickerSearchText) {
            const std::lock_guard<std::mutex> lock(softDestinationTextMutex_);
            out=softDestinationText_.data();
            if(out.empty())out=searchingMatrixSources_?"Search sources...":"Search destinations...";
            return true;
        }
        if(softDestinationPickerRow(index)>=0) {
            const auto token=unsigned(plain);
            out=token?virion::virusSoftKnobDestinationLabel((token-1)%128):"";
            return true;
        }
        if(const int slot=presetCategorySlot(index);slot>=0) {
            out=VirionPresetLibrary::categoryNames[currentPresetCategory(size_t(slot))];
            return true;
        }
        if(const int slot=softNameEditorSlot(index);slot>=0) {formatSoftKnobCaption(slot,out);return true;}
        if(index==kSoftKnobNameDraftIndex) {
            std::array<unsigned char,33> bytes;
            size_t length=0;
            {
                std::lock_guard<std::mutex> lock(softNameDraftMutex_);
                if(softNameDraftRevision_.load(std::memory_order_acquire)) {
                    bytes=softNameDraft_;
                    length=softNameDraftLength_;
                }
            }
            out.clear();
            if(length)out.assign(reinterpret_cast<const char*>(bytes.data()),length);
            return true;
        }
        if(isEQPath(index))return virion_visual::formatEqualizerPath(
            eqPaths_[size_t(index-kFirstEQPathParameter)].load(std::memory_order_acquire),out);
        if(const int slot=envelopePathSlot(index);slot>=0 && (allPlotPaths_ || adaptivePlots_)) {
            const auto& view=kEnvelopePlotBindings[size_t(slot/kEnvelopePathsPerView)];
            const int path=slot%kEnvelopePathsPerView;
            const float attack=getNormalised(view.attack);
            if(path<kEnvelopeAttackPathCount)
                return virion_envelope_plot::formatAttack(view.width,view.height,view.handleSize,view.lineWidth,
                    attack,path,out);
            const float slope=get(view.slope);
            if(!std::isfinite(slope)) {out.clear();return true;}
            return virion_envelope_plot::formatFade(view.width,view.height,view.handleSize,view.lineWidth,
                attack,getNormalised(view.decay),getNormalised(view.sustain),
                envelopeSlopeHostValue(int(std::lround(slope))),path-kEnvelopeAttackPathCount,out);
        }
        if(allPlotPaths_ || adaptiveOscillatorPaths_) {
            const int position=virion_plot_paths::positions[size_t(index)];
            if(position>=0 && (allPlotPaths_ || virion_plot_paths::oscillatorSlot(size_t(position))))
                return virion_plot_paths::format(
                    allPlotPathData_[size_t(position)].load(std::memory_order_acquire),out);
        }
        if(adaptivePlots_) {
            const int address=virion_adaptive_plot::addresses[size_t(index)];
            if(address>=0)return virion_adaptive_plot::format(
                adaptivePlotData_[size_t(address)].load(std::memory_order_acquire),out);
        }
        if(scopePaths_ && scopePathParameter(index))return virion_scope_paths::format(plain,out);
        if(editorPaths_) {
            const auto address=editorPathAddress(index);
            if(address.first>=0)
                return virion_editor_plot::format(editorPathData_[size_t(address.first)][address.second]
                    .load(std::memory_order_acquire),out);
        }
        if(index==kPitchBendParameters[0] || index==kPitchBendParameters[1]) {
            const int semitones=int(plain)-64;
            out=(semitones>0?"+":"")+std::to_string(semitones)+" st";
            return true;
        }
        if(index==kSettingsMissedCallbacksIndex) {
            const auto count=publishedMissedCallbacks_.load(std::memory_order_acquire);
            constexpr std::array<const char*,4> labels{{"Ready","Underrun","Late","Both"}};
            const auto reason=size_t(param(kSettingsAudioIssueIndex).toPlain(hostParameterValue(kSettingsAudioIssueIndex)));
            out=std::string(labels[reason])+" / "+std::to_string(count);
            if(count==std::numeric_limits<uint32_t>::max())out+='+';
            out+=" missed";
            return true;
        }
        if(index==kSettingsHealthIndex) {
            constexpr std::array<const char*,4> labels{{"Ready","Engine late","Engine late / Voice stolen","Voice stolen"}};
            out=labels[size_t(param(index).toPlain(hostParameterValue(index)))];
            return true;
        }
        if(index==kSettingsAudioIssueIndex) {
            constexpr std::array<const char*,4> labels{{"Ready","Buffer underrun","Late callback","Underrun + late"}};
            out=labels[size_t(param(index).toPlain(hostParameterValue(index)))];
            return true;
        }
        if(index==kSettingsVoiceStealIndex) {
            out=hostParameterValue(index)>0.5f?"Voice stolen":"Ready";
            return true;
        }
        if(index==kSettingsNoteAllocationIndex) {
            using Steal=virion::Engine::VoiceSteal;
            const auto kind=Steal(int(param(index).toPlain(hostParameterValue(index))));
            out=kind==Steal::heldOrSustained?"Note stolen":kind==Steal::releaseTail?"Release tail reused":"Ready";
            return true;
        }
        if(index==kSettingsActiveVoicesIndex) {
            const auto active=unsigned(param(index).toPlain(hostParameterValue(index)));
            const auto notes=active/voiceOccupancyStride,voices=active%voiceOccupancyStride;
            out="Active "+std::to_string(notes)+(notes==1?" note / ":" notes / ")+
                std::to_string(voices)+(voices==1?" voice":" voices");
            return true;
        }
        if(index==kPatchComplexityIndex) {char text[32];std::snprintf(text,sizeof(text),"x%.2f",double(plain));out=text;return true;}
        if(index==kPatchCapacityIndex) {char text[40];std::snprintf(text,sizeof(text),"%.1f%% reference capacity",double(plain));out=text;return true;}
        if(index==kPatchFxIndex) {out="Global FX: "+std::to_string(int(std::lround(plain)))+" enabled";return true;}
        if(index==kPatchNoteLimitIndex) {
            const auto limit=usableNoteReadout_.load(std::memory_order_acquire);
            const auto running=renderNoteBudget_.load(std::memory_order_acquire);
            const auto notes=running.notesPerBank*running.banks;
            const auto voices=virion::Engine::synthesisVoiceBudget*running.banks;
            out="Usable notes "+std::to_string(notes)+" / "+std::to_string(voices);
            if(limit.notes==notes && limit.voices==voices &&
               (limit.notes!=limit.nextNotes || limit.voices!=limit.nextVoices))
                out+=" -> "+std::to_string(limit.nextNotes)+"/"+std::to_string(limit.nextVoices);
            return true;
        }
        if(index==kVoiceLimitIndex) {
            const auto running=renderNoteBudget_.load(std::memory_order_acquire);
            const auto active=virion::Engine::synthesisVoiceBudget*running.banks;
            const auto selected=virion::Engine::synthesisVoiceBudget*engineWorkerCountRequested();
            out="Voice limit "+std::to_string(active);
            if(active!=selected)out+=" ("+std::to_string(selected)+" selected)";
            return true;
        }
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
            const int panel=sharedChoicePanelForTitle(plain);
            out=panel>=0?param(kChoicePanelBindings[size_t(panel)].target).name:"";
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
            const auto& sources=param(kMatrixChoiceControls[kTIMatrixSourceChoiceGroup].cursor).choices;
            const auto& destinations=param(kMatrixChoiceControls[kTIMatrixDestinationChoiceGroup].cursor).choices;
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
        if(index==kVisualFrameIndex){
            const int revision=info().version;
            char text[32];std::snprintf(text,sizeof(text),"%d.%d.%d",revision/10000,(revision/100)%100,revision%100);
            out=text;return true;
        }
        const auto& id=param(index).id;
        if(id=="filterBalance") {
            const int balance=int(std::lround(double(plain)*127.0/100.0))-64;
            out=(balance>0?"+":"")+std::to_string(balance);
            return true;
        }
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
        if(index==kBrowserCurrentIndex) {
            const int program=std::clamp(int(std::lround(plain)),0,presetCount()-1);
            out=VirionPresetLibrary::title(presetLibrary_.entries[size_t(program)]);
            return true;
        }
        if(index==kBrowserCurrentCategoriesIndex){out=browserCategoryText(currentProgram());return true;}
        if(index==kBrowserCursorIndex) {
            const int program=browserSelectedProgram_.load(std::memory_order_acquire);
            out=program<0?"":VirionPresetLibrary::title(presetLibrary_.entries[size_t(program)]);
            return true;
        }
        if(index==kBrowserCountIndex){const int count=std::clamp(int(std::lround(plain)),0,presetCount());out=std::to_string(count)+(count==presetCount()?" presets":" of "+std::to_string(presetCount())+" presets");return true;}
        if(index==kBrowserSearchTextIndex){out=presetSearch_.text();if(out.empty())out="Search presets...";return true;}
        if(browserCategoryPickerRow(index)>=0) {
            out=browserCategoryPickerName(unsigned(std::lround(plain))%browserCategoryTokenStride);
            return true;
        }
        if(index==kBrowserCategoriesIndex || index==kBrowserCategorySummaryIndex) {
            const auto mask=uint32_t(getInt(kBrowserCategoriesIndex));unsigned count=0;out.clear();
            for(unsigned category=1;category<=24;++category)if(mask&(1u<<(category-1))) {
                ++count;if(!out.empty())out+=" + ";out+=param(kBrowserCategoryIndex).choices[category];
            }
            if(!count)out="All categories";
            else if(index==kBrowserCategoriesIndex && count>1)out=std::to_string(count)+" selected";
            if(out.size()>60)out=out.substr(0,56)+"...";
            return true;
        }
        if(index==kBrowserStatusIndex){out="256 EDM / "+std::to_string(presetLibrary_.userCount)+" user / drives: Virion/Patches/";if(presetLibrary_.rejectedFiles)out+=" / rejected files: "+std::to_string(presetLibrary_.rejectedFiles);return true;}
        for(const int row:kBrowserRows)if(index==row){const int program=int(std::lround(plain))-1;out=program>=0 && program<presetCount()?VirionPresetLibrary::title(presetLibrary_.entries[size_t(program)]):"";return true;}
        if(const int row=browserCategoryRow(index);row>=0) {
            out=browserCategoryText(getInt(kBrowserRows[size_t(row)])-1);
            return true;
        }
        if(id=="resource.status") {
            static constexpr const char* names[]{"READY","MISSING ENVELOPE TABLES","MISSING WAVETABLE LIBRARY","MISSING CLASSIC WAVE LIBRARY",
                "MISSING ARP PATTERN LIBRARY","PATCH RESOURCE ERROR","MISSING NATIVE OSCILLATOR TABLES","MISSING NATIVE WAVETABLE",
                "MISSING NATIVE GRAIN TABLES","MISSING NATIVE CLASSIC ATLAS"};
            out=names[resourceStatus_.load(std::memory_order_relaxed)];return true;
        }
        if(id=="oscillator1" || id=="oscillator2" || id=="oscillator3") {
            const auto source=size_t(id.back()-'1');
            if(std::lround(plain)==4 && tableSource(unsigned(getInt(kWavetableIdParameters[source])),false).frames()==0) {
                out="WT: load library";
                return true;
            }
            if(std::lround(plain)==5 && !classicReady_ && !oscillatorsReady_) {
                out="Classic: load library";
                return true;
            }
        }
        if(id=="arpeggiator.pattern" && plain>=.5f && !arpReady_) {
            out="Load pattern library";return true;
        }
        return false;
    }
    static virion::Patch makePatch(const std::array<float,kParamCount>& values) {
        const auto read=[&](int i){return double(values[size_t(i)]);};
        virion::Patch patch;applyNative(patch,read);
        // Keep the old fields readable in chunks. The MPC editor and
        // renderer use the six TI slots exclusively.
        patch.matrixMode=mpcMatrixModeForPatch(patch);
        patch.modulationMatrix={};
        // Keep the chosen chorus type in the editor and chunk. A bypassed
        // chorus must not prepare a different algorithm for later playback.
        if(!patch.effects.chorusEnabled)patch.effects.chorusType=0;
        virion::restrictClassicOscillator3(patch);
        // The legacy 18 kHz host knob caps the displayed carrier at its
        // historical range. A41 still retains all 128 original steps.
        if(virion::hasTI2VoiceFilterProvenance(patch)) {
            const auto firstCarrier=patch.ti2Filter1CarrierHz;
            if(firstCarrier>0 && std::abs(patch.cutoffHz-std::min(firstCarrier,18000.))<.02)
                patch.cutoffHz=firstCarrier;
            const auto offset=virion::bounded(patch.filter2OffsetSemitones,-64.,63.,0.);
            patch.cutoff2Hz=virion::virusFilterCutoff(unsigned(std::lround(offset)+64));
        }
        // Legacy macro records remain readable as state, but cannot override
        // original TI2 coordinates or add Virion-specific sound processing.
        return patch;
    }
    bool ready()const{return ready_.load(std::memory_order_acquire);}
    bool visualsReady()const {
        return !visualDirty_.load(std::memory_order_acquire) &&
            visualTransferState_.load(std::memory_order_acquire)==0 &&
            visualFrameEpoch_.load(std::memory_order_acquire)==visualEpoch_.load(std::memory_order_acquire) &&
            visualPublishedRevision_.load(std::memory_order_acquire)==visualRevision_.load(std::memory_order_acquire);
    }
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
    void deferHostUpdatesForTest(bool defer,int nextIndex=-1) {
        nextHostUpdateIndexForTest_.store(nextIndex,std::memory_order_release);
        deferHostUpdatesForTest_.store(defer,std::memory_order_release);
    }
    uint64_t visualComputeCount()const{return visualComputeCount_.load(std::memory_order_acquire);}
    uint64_t visualFilterEvaluations(size_t filter)const{return visualFilterEvaluations_.at(filter).load(std::memory_order_acquire);}
    uint64_t visualFilterConfigurations(size_t filter)const{return visualFilterConfigurations_.at(filter).load(std::memory_order_acquire);}
    bool visualFramePending()const{return visualTransferState_.load(std::memory_order_acquire)==1;}
#endif
private:
    static constexpr int filterEnvelopeKnobSlot(int index) {
        for(size_t filter=0;filter<kFilterEnvelopeAmountBindings.size();++filter)
            if(index==kFilterEnvelopeAmountBindings[filter].knob)return int(filter);
        return -1;
    }
    static constexpr int filterEnvelopeAmountSource(int index) {
        for(size_t filter=0;filter<kFilterEnvelopeAmountBindings.size();++filter) {
            const auto& binding=kFilterEnvelopeAmountBindings[filter];
            if(index==binding.depth || index==binding.positive)return int(filter);
        }
        return -1;
    }
    float filterEnvelopeAmountNormal(size_t filter) const {
        const auto& binding=kFilterEnvelopeAmountBindings[filter];
        const float depth=getNormalised(binding.depth);
        return getBool(binding.positive)?.5f+.5f*depth:.5f-.5f*depth;
    }
    void syncFilterEnvelopeAmount(size_t filter) {
        const int knob=kFilterEnvelopeAmountBindings[filter].knob;
        const float normal=filterEnvelopeAmountNormal(filter);
        if(visualObserved_[size_t(knob)].exchange(normal,std::memory_order_acq_rel)!=normal)
            queueHostUpdate(knob);
    }
    static constexpr bool isSwitchedEffectMode(int index) {
        for(const auto& effect:kSwitchedEffectModes)if(effect.mode==index)return true;
        return false;
    }
    template<class Read,class Write>
    static void migrateDistortionEditors(Read read,Write write,int editedAxis=-1,bool selectorGesture=false) {
        if(read(kTI2DistortionRawValidIndex)>=.5f)return;
        // Old chunks can reach an editor before their first audio callback.
        // Read the retained coordinates before changing any aliases; a new
        // gesture owns only its axis, not the other legacy display carriers.
        std::array<float,6> coordinates{};
        const bool original=read(kTIOriginalCharacterPresentIndex)>=.5f;
        if(!selectorGesture && read(kLegacyDistortionEnabledIndex)<.5f) {
            write(kDistortionTypeIndex,0);
            if(original)write(kTIOriginalDistortionTypeIndex,0);
        }
        for(size_t axis=0;axis<coordinates.size();++axis) {
            const int source=int(axis)==editedAxis ? kDistortionParameters[axis] :
                axis==5 && read(kTI2DistortionQualityValidIndex)>=.5f ? kRawDistortionParameters[axis] :
                original ? kTIOriginalDistortionParameters[axis] : kDistortionParameters[axis];
            coordinates[axis]=float(std::clamp(std::round(double(read(source))),0.,127.));
        }
        for(size_t axis=0;axis<coordinates.size();++axis) {
            write(kRawDistortionParameters[axis],coordinates[axis]);
            if(int(axis)!=editedAxis)write(kDistortionParameters[axis],coordinates[axis]);
        }
        write(kTI2DistortionRawValidIndex,1);write(kTI2DistortionQualityValidIndex,1);
    }
    template<class Read,class Write>
    static void normalizeLegacyEffectModes(Read read,Write write) {
        for(const auto& effect:kSwitchedEffectModes) {
            // Original Distortion0 is Off. Native state must not turn it into
            // Light1 plus a Virion bypass flag during recall: later control
            // edits would then select a different original processor.
            if(effect.mode==kDistortionTypeIndex && read(kTI2DistortionRawValidIndex)>=.5f)continue;
            if(read(effect.mode)!=0)continue;
            // Tape algorithms use their own type and can have a latent
            // Classic mode of zero while the delay is already active.
            if(effect.mode!=kTIDelayModeIndex || read(kTISoftDelayTypeIndex)==0)
                write(effect.enabled,0);
            write(effect.mode,1);
        }
    }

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
    inline static constexpr std::array<int,12> kProjectSettings{
        kMasterVolumeIndex,kEngineThreadIndex,kNeonVoiceBatchingIndex,kSharedUnisonFilterIndex,kAdaptivePolyphonyIndex,
        kBrowserCategoryIndex,kBrowserPageIndex,kLegacyEngineWorkerCountIndex,kEngineWorkerCountIndex,
        kBrowserScrollIndex,kBrowserCategoriesIndex,kBrowserFavoritesFilterIndex};
    struct ProjectStateRecords {
        std::array<StateRecord,kProjectSettings.size()> settings{};
        std::array<bool,kSwitchedEffectModes.size()> effectModes{};
        std::array<bool,kModEnvelopeSlopeBindings.size()> modEnvelopeSlopes{};
        std::vector<StateRecord> plots;
    };
    static uint32_t stateWord(const uint8_t* bytes) {
        return uint32_t(bytes[0]) | uint32_t(bytes[1])<<8 | uint32_t(bytes[2])<<16 | uint32_t(bytes[3])<<24;
    }
    static bool retiredMatrixExtraId(std::string_view id) {
        // A pending picker edit from an old project can share its optional
        // state extension with surviving controls. Discard only its flat route.
        const bool picker=id.rfind("ui.choice.",0)==0;
        if(picker)id.remove_prefix(10);
        if(id.rfind("mod",0)!=0)return false;
        id.remove_prefix(3);
        const auto end=id.find('.');
        if(end<1 || end>2)return false;
        int route=0;
        for(const char digit:id.substr(0,end)) {
            if(digit<'0' || digit>'9')return false;
            route=10*route+digit-'0';
        }
        if(route>=32)return false;
        const auto field=id.substr(end+1);
        return picker?(field=="source.open" || field=="destination.open"):
            (field=="source" || field=="destination" || field=="amount");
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
            if(id.rfind("effects.",0)==0)
                for(size_t i=0;i<kSwitchedEffectModes.size();++i)
                    if(id==param(kSwitchedEffectModes[i].mode).id)settings.effectModes[i]=true;
            if(id.rfind("modEnvelope",0)==0)
                for(size_t i=0;i<kModEnvelopeSlopeBindings.size();++i)
                    if(id==param(kModEnvelopeSlopeBindings[i].slope).id)settings.modEnvelopeSlopes[i]=true;
            // The complete derived display namespace includes obsolete table
            // banks no longer bound by today's skin. Drop those records too,
            // without matching musical wavetable*/shape/width controls.
            // Preset Undo replays the patch without reopening the list that
            // happened to be visible when the host took its snapshot.
            const bool nativeBrowserOverlay=nativeTabs_ && id=="ui.presets.open";
            if(nativeBrowserOverlay || id.rfind("visual.",0)==0 || id=="browser.cursor" || id=="browser.drag" ||
               id=="browser.confirm" || id.rfind("browser.select.",0)==0 ||
               id.rfind("browser.row.",0)==0 || id==param(kBrowserCountIndex).id ||
               id==param(kBrowserSearchTextIndex).id ||
               id==param(kBrowserCategoryCursorIndex).id || id==param(kBrowserCategoryScrollIndex).id ||
               id==param(kBrowserCategoryConfirmIndex).id || id==param(kBrowserCategorySelectIndex).id ||
               id==param(kSoftKnobNameCommandIndex).id || id==param(kSoftKnobNameDraftIndex).id ||
               id.rfind("ui.presetCategories.",0)==0 || id.rfind("ui.softDestinationPicker.",0)==0 ||
               id==param(kTIMatrixClearCommand).id || id==param(kTIMatrixClearPending).id ||
               id.rfind("ui.filterCommon.link",0)==0 ||
               id==param(kLfoWaveBindings[0].editor).id || id==param(kLfoWaveBindings[1].editor).id ||
               id==param(kFilterEnvelopeAmountBindings[0].knob).id ||
               id==param(kFilterEnvelopeAmountBindings[1].knob).id) {
                settings.plots.push_back({start,offset});
                continue;
            }
            const auto match=std::find(ids.begin(),ids.end(),id);
            if(match==ids.end())continue;
            auto& record=settings.settings[size_t(match-ids.begin())];
            if(record.begin)return std::nullopt;
            record={start,offset};
        }
        return settings;
    }
    static bool hasProjectRecords(const ProjectStateRecords& records) {
        return std::any_of(records.settings.begin(),records.settings.end(),[](StateRecord record){return record.begin!=0;});
    }
    static void omitStateRecords(const uint8_t* data,size_t size,const ProjectStateRecords& parsed,bool omitSettings,std::vector<uint8_t>& out) {
        auto records=parsed.plots;
        if(omitSettings)for(const auto record:parsed.settings)if(record.begin)records.push_back(record);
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
    void discardPendingOscillatorEdits() {
        for(size_t osc=0;osc<3;++osc) {
            restoredOscillatorType_[osc].store(false,std::memory_order_release);
            restoredSourceType_[osc].store(false,std::memory_order_release);
            pendingSourceType_[osc].store(false,std::memory_order_release);
            pendingWavetableOptInState_[osc].store(false,std::memory_order_release);
            pendingOscillatorType_[osc].store(-1,std::memory_order_release);
            pendingClassicShape_[osc].store(false,std::memory_order_release);
            pendingClassicWidth_[osc].store(false,std::memory_order_release);
            pendingClassicDual_[osc].store(false,std::memory_order_release);
        }
    }
    void beginChoiceRestore() {
        uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
        choiceRestoreDepth_.fetch_add(1,std::memory_order_acq_rel);
        // Only the SDK's UI-thread bulk entry waits. The audio path below
        // attempts this gate once and keeps rendering if restoration owns it.
        while(choiceCommandGate_.test_and_set(std::memory_order_acquire))std::this_thread::yield();
        if(nativeTabs_) {
            // Cancel commands at the restore boundary. The first audio block
            // can reset later, after the user has already tapped Next.
            pendingBrowserRequest_.store(-1,std::memory_order_release);
            pendingBrowserReplay_.store(-1,std::memory_order_release);
            pendingBrowserSteps_.store(0,std::memory_order_release);
        }
        discardPendingOscillatorEdits();
        clearSoftControllerGestures();
        closeSettingsEditors();
        closeBrowserCategoryPicker();
        closeSharedChoice();
        closeMatrixChoice();
        writeChoiceUI(kTIMatrixClearPending,0);
        nativeGraphDemand_.store(0,std::memory_order_release);
        visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
    }
    void endChoiceRestore(bool publishOtherPageLinks=true) {
        uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
        for(auto& command:pendingChoiceCommands_)command.store(0,std::memory_order_release);
        pendingChoiceCommandsAny_.store(false,std::memory_order_release);
        visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
        choiceCommandGate_.clear(std::memory_order_release);
        if(choiceRestoreDepth_.fetch_sub(1,std::memory_order_acq_rel)==1) {
            // Historic chunks can store different values for these two IDs.
            // Restore every field first, then display the canonical A36 value.
            if(usesTIControlAliases()) {
                syncTIOscillatorDrive(kOscillatorSectionVolumeIndex);
                restoreTIFilterCutoff();
                restoreTIFM();
            }
            refreshTIMatrixOptionRows();
            syncSharedKnobs(!nativeTabs_,publishOtherPageLinks);
            for(size_t filter=0;filter<kFilterEnvelopeAmountBindings.size();++filter)
                syncFilterEnvelopeAmount(filter);
        }
    }
    bool usesCompactBuiltInPrograms() const noexcept {
        return nativeTabs_ && !projectedHostParameters_.empty() && !factoryPresetFiles_;
    }
    bool acquirePickerCommitGate(bool mayWait) {
        if(choiceRestoreInProgress())return false;
        while(choiceCommandGate_.test_and_set(std::memory_order_acquire)) {
            if(!mayWait || choiceRestoreInProgress())return false;
            std::this_thread::yield();
        }
        if(!choiceRestoreInProgress())return true;
        choiceCommandGate_.clear(std::memory_order_release);
        return false;
    }
    enum class ProgramLoad { host, audioPicker, editorPicker, editorReplay };
    bool applyFactoryProgram(int program,ProgramLoad origin) {
        if(program<0 || program>=int(compactPrograms_.size()))return false;
        const bool fromAudio=origin==ProgramLoad::audioPicker;
        const bool fromBrowser=origin!=ProgramLoad::host;
        if(fromBrowser) {
            if(!acquirePickerCommitGate(!fromAudio))return false;
            const auto& request=origin==ProgramLoad::editorReplay?pendingBrowserReplay_:pendingBrowserRequest_;
            if(choiceRestoreInProgress() || request.load(std::memory_order_acquire)!=program) {
                choiceCommandGate_.clear(std::memory_order_release);
                return false;
            }
            choiceRestoreDepth_.fetch_add(1,std::memory_order_acq_rel);
            discardPendingOscillatorEdits();
            uiBindingGeneration_.fetch_add(1,std::memory_order_acq_rel);
            closeSettingsEditors();
            closeSharedChoice();
            closeMatrixChoice();
            writeChoiceUI(kTIMatrixClearPending,0);
            nativeGraphDemand_.store(0,std::memory_order_release);
            visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
        } else beginChoiceRestore();
        const bool loading=loadingBrowser_.exchange(true,std::memory_order_acq_rel);
        // The skin receives the new preset and visible controls individually.
        // The MPC's next normal refresh reads the committed program. A
        // global display update can rebuild the current Screen Q-Link bank.
        const bool localRefresh=nativeTabs_ || (fromAudio && uiPage()==0);
        const auto& values=compactPrograms_[size_t(program)];
        size_t overrideIndex=values.firstOverride;
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_acq_rel);
        std::atomic_thread_fence(std::memory_order_release);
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
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_release);
        if(fromBrowser)clearSoftControllerGestures();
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
        singleProgramLoadEvents_.fetch_add(1,std::memory_order_release);
        committedProgram_.store(program,std::memory_order_release);
        tiMatrixReadbacksDirty_.store(false,std::memory_order_release);
        refreshTIMatrix();
        presetVisualRevision_.fetch_add(1,std::memory_order_acq_rel);
        loadingBrowser_.store(loading,std::memory_order_release);
        // An in-skin preset recall starts on MAIN. Keep the other editors'
        // mirrors current for host reads without advertising their banks
        // while restoring the MAIN controls.
        endChoiceRestore(!(fromBrowser && nativeTabs_));return true;
    }
    bool hostedPickerEdits() const {
        return nativeTabs_ && host_ && effect_ && hostReady_.load(std::memory_order_acquire);
    }
    template<class Apply> bool applyHostEdit(int index,Apply&& apply) {
        const int physical=hostParameter(index);
        if(physical<0)return apply();
        // Only the committed sound parameter is an edit. Cursor, menu and
        // readout callbacks continue to be display notifications.
        host_(effect_,audioMasterBeginEdit,physical,0,nullptr,0);
        const bool applied=apply();
        if(applied) {
            // The setter also queues a display notification for this value.
            // Deliver it here so the host receives only one write to the
            // edited parameter. Other controls still use the normal queue.
            pendingHostUpdates_[size_t(index)].exchange(false,std::memory_order_acq_rel);
            publishingProxyIndex_.store(index,std::memory_order_relaxed);
            publishingProxyThread_.store(std::this_thread::get_id(),std::memory_order_release);
            host_(effect_,audioMasterAutomate,physical,0,nullptr,hostParameterValue(index));
            publishingProxyThread_.store(std::thread::id{},std::memory_order_release);
            if(index==kBrowserCurrentIndex)queueHostUpdate(kBrowserCurrentCategoriesIndex);
        }
        host_(effect_,audioMasterEndEdit,physical,0,nullptr,0);
        return applied;
    }
    inline static constexpr auto kMatrixQLinkForTarget=[] {
        std::array<int,kParamCount> result{};
        for(auto& link:result)link=-1;
        for(size_t slot=0;slot<kMatrixQLinkTargets.size();++slot)
            result[size_t(kMatrixQLinkTargets[slot])]=int(slot);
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
        int target=kUIPageQLinkTargets[size_t(page)][slot];
        const int matrix=matrixQLinkSlot(target);
        if(matrix>=0)target=matrixQLinkTarget(size_t(matrix));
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
        const int amountLeg=matrixAmountLeg(destination);
        if(amountLeg>=0) {
            const auto& row=kTIRawMatrixSlots[size_t(amountLeg/3)];
            return getInt(row.source)?getInt(row.destinations[size_t(amountLeg%3)]):0;
        }
        const int source=int(matrixControllerSource(destination));
        if(!source)return 0;
        int selected=0;
        for(const auto& row:kTIRawMatrixSlots) {
            if(getInt(row.source)!=source)continue;
            for(size_t leg=0;leg<row.destinations.size();++leg) {
                const int amount=getInt(row.amounts[leg]);
                const int target=getInt(row.destinations[leg]);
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
    static constexpr size_t softKnobNameByteLimit=31;
    size_t loadSoftKnobName(int slot,std::array<unsigned char,33>& bytes) const {
        size_t length=0;
        for(const int index:kSoftKnobNameWords[size_t(slot)]) {
            const auto code=std::min(16777215u,unsigned(std::lround(getNormalised(index)*16777216.f)));
            for(const unsigned shift:{16u,8u,0u}) {
                const auto byte=static_cast<unsigned char>((code>>shift)&255u);
                if(!byte || length==softKnobNameByteLimit)return length;
                bytes[length++]=byte;
            }
        }
        return length;
    }
    size_t loadSoftKnobCaption(int slot,std::array<unsigned char,33>& bytes) const {
        size_t length=loadSoftKnobName(slot,bytes);
        if(length)return length;
        const auto label=resolveSoftKnobCaption(softAssignment(slot));
        for(const auto part:{std::string_view(label.name),std::string_view(label.suffix)}) {
            size_t count=std::min(part.size(),softKnobNameByteLimit-length);
            while(count && count<part.size() && (static_cast<unsigned char>(part[count])&0xc0)==0x80)--count;
            std::copy_n(part.begin(),count,bytes.begin()+length);
            length+=count;
            if(count<part.size())break;
        }
        return length;
    }
    void storeSoftKnobName(int slot,const std::array<unsigned char,33>& bytes) {
        for(size_t word=0;word<11;++word) {
            const unsigned code=(unsigned(bytes[3*word])<<16)|(unsigned(bytes[3*word+1])<<8)|bytes[3*word+2];
            setNormalised(kSoftKnobNameWords[size_t(slot)][word],float(code)/16777216.f);
        }
    }
    enum SettingsView {
        settingsControls, settingsRename, settingsDestinations, settingsDestinationSearch
    };
    int settingsView() const {
        if(choiceRestoreInProgress())return settingsControls;
        const int destination=int(param(kSoftDestinationPickerMode).toPlain(
            visualObserved_[kSoftDestinationPickerMode].load(std::memory_order_acquire)));
        if(destination==VirionSoftDestinationPicker::search)return settingsDestinationSearch;
        if(destination==VirionSoftDestinationPicker::list)return settingsDestinations;
        return softNameDraftRevision_.load(std::memory_order_acquire)?settingsRename:settingsControls;
    }
    void closeSettingsEditors() {
        closeSoftKnobNameDraft();
        closeSoftDestinationPicker();
    }
    void closeSoftDestinationPicker() {
        if(getInt(kSoftDestinationPickerMode)==VirionSoftDestinationPicker::closed)return;
        writeChoiceUI(kSoftDestinationPickerMode,VirionSoftDestinationPicker::closed);
        writeChoiceUI(kSoftDestinationPickerCursor,0);
        writeChoiceUI(kSoftDestinationPickerCount,0);
        for(auto& delivered:softDestinationRowsDelivered_)delivered.store(0,std::memory_order_release);
    }
    void publishDestinationSearchText(std::string_view query,bool matrixSources=false) {
        const std::lock_guard<std::mutex> lock(softDestinationTextMutex_);
        if(query==std::string_view(softDestinationText_.data()) && matrixSources==searchingMatrixSources_)return;
        searchingMatrixSources_=matrixSources;
        std::copy(query.begin(),query.end(),softDestinationText_.begin());
        softDestinationText_[query.size()]='\0';
        softDestinationTextRevision_=(softDestinationTextRevision_+648055u)%1048576u;
        writeChoiceUI(kSoftDestinationPickerSearchText,float(softDestinationTextRevision_));
    }
    void publishSoftDestinationPicker() {
        const auto rows=softDestinationPicker_.rows();
        publishDestinationSearchText(softDestinationPicker_.query());
        for(size_t row=0;row<rows.size();++row)
            writeChoiceUI(kSoftDestinationPickerRows[row],float(rows[row]));
        writeChoiceUI(kSoftDestinationPickerScroll,softDestinationPicker_.normalScroll());
        writeChoiceUI(kSoftDestinationPickerCursor,float(std::max(softDestinationPicker_.cursor(),0)));
        writeChoiceUI(kSoftDestinationPickerCount,float(softDestinationPicker_.count()));
        writeChoiceUI(kSoftDestinationPickerMode,float(softDestinationPicker_.mode()));
    }
    void confirmSoftDestination() {
        if(const auto chosen=softDestinationPicker_.confirm()) {
            const int target=kTISoftDestinationParameters[size_t(chosen->slot)];
            const int open=kChoiceOpenForParameter[size_t(target)];
            applySharedChoice(kChoicePanelForControl[size_t(open)],int(chosen->code));
        }
    }
    void editSoftDestinationPicker(int index,float plain) {
        const bool command=index==kSoftDestinationPickerCommand;
        const bool confirm=index==kSoftDestinationPickerConfirm;
        const bool cursor=index==kSoftDestinationPickerCursor,scroll=index==kSoftDestinationPickerScroll;
        const bool momentary=command || confirm;
        const float previous=visualObserved_[size_t(index)].load(std::memory_order_acquire);
        values_[size_t(index)]->store(momentary?0.f:previous,std::memory_order_relaxed);
        if(!nativeTabs_ || !hostReady_.load(std::memory_order_acquire) || !std::isfinite(plain))return;
        if(momentary && plain>0)queueHostUpdate(index);
        if(!momentary && !cursor && !scroll)return;
        if((momentary && plain<=0) || hostProxyEcho(index) || choiceRestoreInProgress() ||
           loadingBrowser_ || choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
        if(!choiceRestoreInProgress() && !loadingBrowser_) {
            const int key=command?int(std::lround(plain)):0;
            if(key>=1 && key<=3) {
                closeSharedChoice();
                closeBrowserCategoryPicker();
                if(getBool(kUIBrowserOpenIndex))publishParameter(kUIBrowserOpenIndex,0);
                closeSoftKnobNameDraft();
                for(auto& delivered:softDestinationRowsDelivered_)delivered.store(0,std::memory_order_release);
                const auto slot=size_t(key-1);
                softDestinationPicker_.open(int(slot),unsigned(getInt(kTISoftDestinationParameters[slot])));
                publishSoftDestinationPicker();
                for(const int row:kSoftDestinationPickerRows)queueHostUpdate(row);
            } else if(getInt(kSoftDestinationPickerMode)!=VirionSoftDestinationPicker::closed) {
                if(confirm && plain>=.5f)confirmSoftDestination();
                else if(cursor)softDestinationPicker_.move(int(std::lround(plain)));
                else if(scroll) {
                    if(plain!=previous)softDestinationPicker_.scroll(plain);
                } else if(command)softDestinationPicker_.key(unsigned(key));
                publishSoftDestinationPicker();
            } else if(matrixSearchActive()) {
                const int panel=sharedChoiceOwner_.load(std::memory_order_acquire);
                if(matrixSearchValid(panel)) {
                    if(command) {
                        if(key==5) {
                            pendingChoiceCommands_[size_t(panel)].store(0,std::memory_order_release);
                            closeSharedChoice();
                        }
                        else if(key==4 && sharedChoiceMode()==matrixList)writeChoiceUI(kSharedChoiceOpen,matrixKeyboard);
                        else if(key==13 && sharedChoiceMode()==matrixKeyboard)writeChoiceUI(kSharedChoiceOpen,matrixList);
                        else if(sharedChoiceMode()==matrixKeyboard) {
                            matrixChoiceSearch_.type(key,param(kChoicePanelBindings[size_t(panel)].cursor).choices);
                            publishDestinationSearchText(matrixChoiceSearch_.query(),
                                kMatrixChoiceGroup[size_t(panel)]==kTIMatrixSourceChoiceGroup);
                            publishMatrixSearch(panel);
                        }
                    } else if(scroll && sharedChoiceMode()==matrixList && plain!=previous) {
                        matrixChoiceSearch_.scroll(plain);
                        publishMatrixSearch(panel);
                    }
                }
            }
        }
        choiceCommandGate_.clear(std::memory_order_release);
    }
    void closeSoftKnobNameDraft() {
        if(softNameDraftRevision_.exchange(0,std::memory_order_acq_rel))
            queueHostUpdate(kSoftKnobNameDraftIndex);
    }
    void editSoftKnobName(float plain) {
        values_[size_t(kSoftKnobNameCommandIndex)]->store(0,std::memory_order_relaxed);
        if(!nativeTabs_ || !hostReady_.load(std::memory_order_acquire) || !std::isfinite(plain) ||
           plain<=0 || hostProxyEcho(kSoftKnobNameCommandIndex) || choiceRestoreInProgress())return;
        queueHostUpdate(kSoftKnobNameCommandIndex);
        if(choiceRestoreInProgress() || choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
        if(!choiceRestoreInProgress())applySoftKnobNameKey(int(std::lround(plain)));
        choiceCommandGate_.clear(std::memory_order_release);
    }
    void applySoftKnobNameKey(int key) {
        constexpr int backspace=8,save=13,cancel=27,clear=127;
        auto revision=softNameDraftRevision_.load(std::memory_order_acquire);
        if(key>=1 && key<=3) {
            std::lock_guard<std::mutex> lock(softNameDraftMutex_);
            softNameDraftSlot_=key-1;
            softNameDraft_.fill(0);
            softNameDraftLength_=loadSoftKnobCaption(softNameDraftSlot_,softNameDraft_);
            softNameDraftEdited_=false;
        } else if(!revision) {
            return;
        } else if(key==save || key==cancel) {
            if(softNameDraftRevision_.compare_exchange_strong(revision,0,std::memory_order_acq_rel)) {
                // Saving the visible caption without editing it leaves automatic names dynamic.
                if(key==save && softNameDraftEdited_)storeSoftKnobName(softNameDraftSlot_,softNameDraft_);
                queueHostUpdate(kSoftKnobNameDraftIndex);
            }
            return;
        } else {
            std::lock_guard<std::mutex> lock(softNameDraftMutex_);
            if(key==clear) {
                softNameDraft_.fill(0);
                softNameDraftLength_=0;
            } else if(key==backspace) {
                if(!softNameDraftLength_)return;
                do {
                    --softNameDraftLength_;
                } while(softNameDraftLength_ && (softNameDraft_[softNameDraftLength_]&0xc0)==0x80);
                std::fill(softNameDraft_.begin()+softNameDraftLength_,softNameDraft_.end(),0);
            } else if(key>=32 && key<clear && softNameDraftLength_<softKnobNameByteLimit) {
                softNameDraft_[softNameDraftLength_++]=static_cast<unsigned char>(key);
            } else return;
            softNameDraftEdited_=true;
        }
        // Keep active revisions in the upper half of the range so the skin
        // can use a two-state gate. Large steps also invalidate the live label.
        constexpr unsigned activeRevisions=1u<<19;
        softNameDraftSerial_=(softNameDraftSerial_+324027u)%activeRevisions;
        if(softNameDraftRevision_.compare_exchange_strong(revision,activeRevisions+softNameDraftSerial_,
                                                          std::memory_order_acq_rel))
            queueHostUpdate(kSoftKnobNameDraftIndex);
    }
    void formatSoftKnobCaption(int slot,std::string& out)const {
        std::array<unsigned char,33> bytes;
        const auto length=loadSoftKnobCaption(slot,bytes);
        out.assign(reinterpret_cast<const char*>(bytes.data()),length);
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
        if(code==39 || code==65) {
            const int osc2=nativeOscillatorType(1);
            const bool hyper1=getBool(kOscillatorSyncIndex) && nativeOscillatorType(0)==1;
            const bool classicFM=osc2==0 && !hyper1 && getInt(kTISoftClassicFMModeIndex)<=3;
            const auto* tables=oscillatorVisualTables_.get();
            // Synced OSC1 HyperSaw takes precedence over OSC2 Wavetable FM.
            const bool hyperSync=tables && tables->hasPitchWarp && (osc2==1 || hyper1);
            const bool waveFM=tables && !hyper1 && osc2>=2 &&
                (getBool(kTI2WavePhaseIndex) || getBool(kOscillatorNativeRequiredParameters[1])) &&
                nativeWaveAvailable_[size_t(getInt(kWavetableIdParameters[1]))] && (osc2<4 || tables->hasGrain);
            if(!classicFM && !hyperSync && !waveFM)return unavailable;
        }
        const bool expanded=getBool(kTIExpandedFXIndex);
        const bool hasSelectedModule=getBool(kTIRawMatrixEnabledIndex) &&
            virion::Effects::tiLegacyModuleForSoftDestination(code);
        if(expandedOnly(code) && !expanded && !hasSelectedModule)return unavailable;
        const int delayType=getInt(kTISoftDelayTypeIndex);
        const int reverbMode=getInt(kTIReverbModeIndex);
        const bool freeTape=!expanded && delayType>=2 && getBool(kTIRawMatrixEnabledIndex);
        if(code==28 && ((getBool(kTIDelaySyncIndex) && !freeTape) || (expanded && delayType==1)))return unavailable;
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
        if(route>=0)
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
        const float byte=std::clamp(std::round(raw),0.f,127.f);
        if(byte==get(kTISoftTransposeIndex))return;
        // Coarse1/2/3 now retain their own original coordinates. Transpose
        // cannot stop early at one of the former summed-semitone host ranges.
        set(kTISoftTransposeIndex,byte);
        queueHostUpdate(kTISoftTransposeIndex);
    }
    void clearSoftControllerGestures() {
        for(auto& pending:softControllerPending_)pending.store(-1,std::memory_order_release);
    }
    void applySoftController(size_t index, int value,bool notifyMatrix=true) {
        forEachRenderBank([&](virion::Engine& bank) {
            if(index==13)bank.aftertouch(value/127.0);
            else {
                const auto controller=index==14?7:virion::tiMatrixControllers[index];
                if(notifyMatrix)bank.midiControllerByte(controller,unsigned(value));
                else bank.restoreNativeControllerByte(controller,unsigned(value));
            }
        });
    }
    float softKnobNormal(int target)const {
        if(target<=virion_ti_soft::modWheel) {
            const auto controller=size_t(virion_ti_soft::modWheel-target);
            const int pending=softControllerPending_[controller].load(std::memory_order_acquire);
            if(pending>=0)return pending/127.f;
            if(stateLoadPending_.load(std::memory_order_acquire))
                return controller==softControllers_.size()-1?1.f:0.f;
            return softControllers_[controller].load(std::memory_order_acquire)/127.f;
        }
        return target>=0?getNormalised(target):0.f;
    }
    int softKnobDialSlot(int index)const {
        using namespace virion_ti_soft;
        if(nativeTabs_)
            for(int slot=0;slot<count;++slot)
                if(index==knob(slot))return slot;
        return -1;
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
        if(target<=modWheel)out=std::to_string(std::lround(127.f*softKnobNormal(target)));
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
            const unsigned base=label*512+resolveSoftKnobCaption(assignment).variant;
            std::string name;formatSoftKnobCaption(slot,name);
            auto& cached=softCaptionCache_[size_t(slot)];
            if(cached!=name || softCaptionBase_[size_t(slot)]!=base) {
                cached=name;softCaptionBase_[size_t(slot)]=base;
                auto& sequence=softCaptionSequence_[size_t(slot)];
                sequence=sequence>=16777215?1:sequence+1;
            }
            const float nameToken=float(softCaptionSequence_[size_t(slot)])/16777215.f;
            writeChoiceUI(caption(slot),nameToken);
            writeChoiceUI(kSoftKnobNameEditors[size_t(slot)],nameToken);
            writeChoiceUI(readout(slot),softReadoutToken(slot,target,normal));
            writeChoiceUI(enabled(slot),target==unavailable?0.f:1.f);
            // Refresh the dial on reassignment even at the same position.
            if(!softDialPublication_[size_t(slot)].matches(generation,target) && hostParameter(knob(slot))>=0) {
                queueHostUpdate(knob(slot));
                queueHostUpdate(readout(slot));
            }
        }
    }
    bool mainSoftKnobsDelivered() const {
        using namespace virion_ti_soft;
        const auto queued=[this](int index) {
            return pendingHostUpdates_[size_t(index)].load(std::memory_order_acquire);
        };
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        for(int slot=0;slot<count;++slot) {
            if(hostParameter(knob(slot))<0)continue;
            if(!softDialPublication_[size_t(slot)].matches(generation,softSoundTarget(slot)) ||
               queued(knob(slot)) || queued(caption(slot)) || queued(readout(slot)) || queued(enabled(slot)))return false;
        }
        return generation==uiBindingGeneration_.load(std::memory_order_acquire) && !choiceRestoreInProgress();
    }
    static int sharedKnobSlot(int index) {
        return index>=0 && index<kParamCount?kSharedKnobSlots[size_t(index)]:-1;
    }
    int sharedKnobInputTarget(int index)const {
        const size_t slot=size_t(sharedKnobSlot(index));
        const auto& binding=kSharedKnobs[slot];
        if(index!=binding.knob || choiceRestoreInProgress() || (!nativeTabs_ && binding.caption<0))return -1;
        const int mode=sharedKnobMode(binding);
        return sharedKnobMirrors_[slot].load(std::memory_order_acquire)==mode?binding.modes[size_t(mode/2)].target:-1;
    }
    int sharedKnobMode(const SharedKnobBinding& binding)const {
        const int selection=binding.requireZero>=0 && getInt(binding.requireZero)!=0
            ?binding.inactiveMode:getInt(binding.selector);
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
        if(binding.caption<0 && !nativeTabs_)return;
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
        if(binding.caption>=0)mirror(binding.caption,param(binding.caption).toNormalised(float(sharedKnobCaption(binding,mode))));
        if(binding.readout>=0)mirror(binding.readout,sharedKnobReadout(mode,target,normal));
        if(!notify)sharedKnobMirrors_[slot].store(mode,std::memory_order_release);
        else if(sharedKnobMirrors_[slot].load(std::memory_order_acquire)!=mode) {
            if(binding.readout>=0)queueHostUpdate(binding.readout);
            if(isNativePageQLink(binding.knob))queueHostUpdate(binding.knob);
        }
    }
    void syncSharedKnobs(bool notify,bool publishOtherPageLinks=true) {
        const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
        for(size_t slot=0;slot<kSharedKnobs.size();++slot) {
            const int knob=kSharedKnobs[slot].knob;
            const bool publishPageLink=isNativePageQLink(knob) &&
                (publishOtherPageLinks || knob==kTIMainFilter2QLinkIndex);
            syncSharedKnob(slot,generation,notify || publishPageLink);
        }
    }
    void armSharedKnob(int slot,int index,float delivered,int sentMode) {
        if(slot<0)return;
        const auto& binding=kSharedKnobs[size_t(slot)];
        if(index!=(binding.readout>=0?binding.readout:binding.knob) || choiceRestoreInProgress())return;
        const int mode=sharedKnobMode(binding);
        const int target=binding.modes[size_t(mode/2)].target;
        const float normal=target>=0?getNormalised(target):0;
        if(sentMode==mode && delivered==(binding.readout>=0?sharedKnobReadout(mode,target,normal):normal))
            sharedKnobMirrors_[size_t(slot)].store(mode,std::memory_order_release);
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
    int pendingTIMatrixClear() const {
        return int(param(kTIMatrixClearPending).toPlain(
            visualObserved_[size_t(kTIMatrixClearPending)].load(std::memory_order_acquire)));
    }
    bool changeTIMatrixClear(int index,float plain) {
        if(index==kTIMatrixClearPending) {
            const auto pending=visualObserved_[size_t(index)].load(std::memory_order_acquire);
            // The host may cache its attempted write to this readback.
            if(values_[size_t(index)]->exchange(pending,std::memory_order_relaxed)!=pending)
                queueHostUpdate(index);
            return true;
        }
        if(index!=kTIMatrixClearCommand)return false;
        values_[size_t(index)]->store(0.f,std::memory_order_relaxed);
        if(!std::isfinite(plain) || plain<1 || hostProxyEcho(index) || choiceRestoreInProgress())return true;
        queueHostUpdate(index);
        if(choiceCommandGate_.test_and_set(std::memory_order_acquire))return true;
        if(!choiceRestoreInProgress() && !loadingBrowser_) {
            const int command=int(plain);
            const int pending=pendingTIMatrixClear();
            const int rows=int(kTIMatrixSlots.size());
            if(command<=rows) {
                if(!pending && sharedChoiceOwner_.load(std::memory_order_acquire)<0 &&
                   matrixChoiceOwner_.load(std::memory_order_acquire)<0 && !getBool(kUIBrowserOpenIndex))
                    writeChoiceUI(kTIMatrixClearPending,plain);
            } else if(pending>0 && pending<=rows) {
                if(command==rows+2)clearTIMatrixRow(size_t(pending-1));
                writeChoiceUI(kTIMatrixClearPending,0);
            }
        }
        choiceCommandGate_.clear(std::memory_order_release);
        return true;
    }
    void clearTIMatrixRow(size_t index) {
        const auto& controls=kTIMatrixSlots[index];
        const auto cancelChoice=[this](int target) {
            const int open=kChoiceOpenForParameter[size_t(target)];
            const int panel=kChoicePanelForControl[size_t(open)];
            pendingChoiceCommands_[size_t(panel)].store(0,std::memory_order_release);
        };
        cancelChoice(controls.source.input);
        for(const auto& destination:controls.destinations)cancelChoice(destination.input);
        const auto& raw=kTIRawMatrixSlots[index];
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_acq_rel);
        std::atomic_thread_fence(std::memory_order_release);
        const auto write=[this](int parameter,float plain) {
            publishParameter(parameter,plain);
            // An explicit clear also replaces unsupported original source
            // state when its sanitized playback source is already Off.
            projectOriginalTIMatrixInput(parameter,plain,
                [this](int value){return get(value);},
                [this](int value,float byte){publishParameter(value,byte);});
        };
        if(getInt(raw.source)!=0 || (getBool(kTIOriginalCharacterPresentIndex) &&
                                     getInt(kTIOriginalMatrixSlots[index].source)!=0)) {
            write(raw.source,0);
            tiMatrixSourceEvents_[index].fetch_add(1,std::memory_order_release);
        }
        for(size_t leg=0;leg<raw.destinations.size();++leg) {
            write(raw.destinations[leg],0);
            write(raw.amounts[leg],0);
        }
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_release);
        refreshTIMatrix();
    }
    void refreshTIMatrix() {
        using namespace virion_ti_matrix;
        for(size_t row=0;row<kTIMatrixSlots.size();++row) {
            const auto& controls=kTIMatrixSlots[row];
            const auto& raw=kTIRawMatrixSlots[row];
            const auto source=unsigned(getInt(raw.source));
            const int sourceOption=originalOption(kTIMatrixSourceCodes,source);
            writeChoiceUI(controls.source.available,sourceOption>=0?1.f:0.f);
            writeChoiceUI(controls.source.label,float(source));
            writeChoiceUI(controls.source.input,float(std::max(0,sourceOption)));
            for(size_t leg=0;leg<controls.destinations.size();++leg) {
                const auto destination=unsigned(getInt(raw.destinations[leg]));
                const auto& control=controls.destinations[leg];
                // An undefined saved ordinal has no route. Display editable Off so
                // the user can replace it without losing the original raw byte on read.
                const int destinationOption=originalOption(kTIMatrixDestinationCodes,
                    virion::hasTIMatrixDestination(destination)?destination:0);
                writeChoiceUI(control.available,destinationOption>=0?1.f:0.f);
                writeChoiceUI(control.label,float(destination));
                writeChoiceUI(control.input,float(std::max(0,destinationOption)));
                writeChoiceUI(controls.amounts[leg],get(raw.amounts[leg]));
            }
        }
    }
    void refreshTIMatrixReadbacks() {
        if(!tiMatrixReadbacksDirty_.load(std::memory_order_acquire) || choiceRestoreInProgress() ||
           choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
        if(!choiceRestoreInProgress() && tiMatrixReadbacksDirty_.exchange(false,std::memory_order_acq_rel))
            refreshTIMatrix();
        choiceCommandGate_.clear(std::memory_order_release);
    }
    void changeTIMatrixControl(int index,float plain) {
        using namespace virion_ti_matrix;
        const auto target=addresses[size_t(index)];
        const bool input=target.field==Field::source || target.field==Field::destination || target.field==Field::amount;
        const auto thread=std::this_thread::get_id();
        const auto restoreMirror=[&] {
            values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
        };
        if(!input || !std::isfinite(plain) || choiceRestoreInProgress() || pendingTIMatrixClear() ||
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
                if(sourceEdit || changed || (!sourceEdit && fromChoice &&
                    !virion::hasTIMatrixDestination(unsigned(getInt(kTIRawMatrixSlots[target.slot].destinations[target.leg])))))
                    writeTIMatrixRaw(target);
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
    void writeTIMatrixRaw(virion_ti_matrix::Address target) {
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_acq_rel);
        std::atomic_thread_fence(std::memory_order_release);
        projectTIMatrixRouteEdit(target,
            [this](int index){return get(index);},
            [this](int index,float plain){publishParameter(index,plain);});
        const auto& controls=kTIMatrixSlots[target.slot];
        const auto& raw=kTIRawMatrixSlots[target.slot];
        if(target.field==virion_ti_matrix::Field::source) {
            writeChoiceUI(controls.source.label,get(raw.source));
            tiMatrixSourceEvents_[target.slot].fetch_add(1,std::memory_order_release);
        }
        else if(target.field==virion_ti_matrix::Field::destination)
            writeChoiceUI(controls.destinations[target.leg].label,get(raw.destinations[target.leg]));
        tiMatrixEditSequence_.fetch_add(1,std::memory_order_release);
    }
    template<class Read,class Write>
    static void projectOriginalTIMatrixInput(int index,float plain,Read read,Write write) {
        if(read(kTIOriginalCharacterPresentIndex)<.5f || !std::isfinite(plain) || plain!=std::round(plain))return;
        for(size_t row=0;row<kTIRawMatrixSlots.size();++row) {
            const auto& raw=kTIRawMatrixSlots[row];const auto& original=kTIOriginalMatrixSlots[row];
            if(index==raw.source) {
                if(plain>=0 && plain<=39)write(original.source,plain);
                return;
            }
            for(size_t leg=0;leg<3;++leg) {
                if(index==raw.destinations[leg]) {
                    if(plain>=0 && plain<=127)write(original.destinations[leg],plain);
                    return;
                }
                if(index==raw.amounts[leg]) {
                    if(plain>=-64 && plain<=63)write(original.amounts[leg],plain+64);
                    return;
                }
            }
        }
    }
    template<class Read,class Write>
    static void projectTIMatrixRouteEdit(virion_ti_matrix::Address target,Read read,Write write) {
        const auto& slot=kTIMatrixSlots[target.slot];
        const auto& raw=kTIRawMatrixSlots[target.slot];
        // The other receiver's UI mirror may still await publication.
        const auto writeRaw=[&](int index,float plain) {
            write(index,plain);
            projectOriginalTIMatrixInput(index,plain,read,write);
        };
        if(target.field==virion_ti_matrix::Field::source) {
            const auto selected=size_t(std::lround(read(slot.source.input)));
            writeRaw(raw.source,float(kTIMatrixSourceCodes[selected]));
        } else if(target.field==virion_ti_matrix::Field::destination) {
            const auto leg=target.leg;
            const auto selected=size_t(std::lround(read(slot.destinations[leg].input)));
            writeRaw(raw.destinations[leg],float(kTIMatrixDestinationCodes[selected]));
        } else if(target.field==virion_ti_matrix::Field::amount)
            writeRaw(raw.amounts[target.leg],read(slot.amounts[target.leg]));
    }
    static_assert(kChoicePanelBindings.size()<256,"shared picker row tokens must fit in sixteen bits");
    static_assert([] {
        for(size_t panel=0;panel<kChoicePanelBindings.size();++panel)
            if(kMatrixChoiceGroup[panel]>=0 && kChoicePanelBindings[panel].count>int(VirionMatrixChoiceSearch::maxOptions))
                return false;
        return true;
    }(),"matrix menus must fit the fixed-size search");
    enum SharedChoiceMode { sharedClosed=0, sharedList, matrixList, matrixKeyboard };
    int sharedChoiceMode()const {
        return int(param(kSharedChoiceOpen).toPlain(visualObserved_[size_t(kSharedChoiceOpen)].load(std::memory_order_acquire)));
    }
    bool matrixSearchActive()const {return sharedChoiceMode()>=matrixList;}
    bool matrixSearchPanel(int panel)const {
        return panel>=0 && hostParameter(kSoftDestinationPickerCommand)>=0 &&
            kMatrixChoiceGroup[size_t(panel)]>=0;
    }
    bool matrixSearchValid(int panel)const {
        if(!matrixSearchPanel(panel) || !matrixSearchActive() || getBool(kUIBrowserOpenIndex))return false;
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const auto address=virion_ti_matrix::addresses[size_t(binding.target)];
        const auto& slot=kTIMatrixSlots[address.slot];
        const auto& control=address.field==virion_ti_matrix::Field::source?slot.source:slot.destinations[address.leg];
        return getBool(control.available);
    }
    static unsigned matrixSearchToken(int panel,int option) {
        return option<0?0u:unsigned(1+256*panel+2*option);
    }
    void publishMatrixSearch(int panel) {
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const int selected=matrixChoiceSearch_.selected();
        if(selected>=0)writeChoiceUI(binding.cursor,float(selected));
        writeChoiceUI(kSharedChoiceCursor,float(matrixChoiceSearch_.cursor()));
        writeChoiceUI(kSharedChoicePage,float(matrixChoiceSearch_.rowForCursor()));
        writeChoiceUI(kSharedChoiceCount,float(std::min(matrixChoiceSearch_.count(),VirionMatrixChoiceSearch::visibleRows+1)));
        // The search shares the standard picker's rows. Clear the unused
        // tail so a compact host cannot save options from the previous menu.
        for(size_t row=0;row<kSharedChoiceRows.size();++row)
            writeChoiceUI(kSharedChoiceRows[row],float(matrixSearchToken(panel,matrixChoiceSearch_.option(int(row)))));
        writeChoiceUI(kSoftDestinationPickerScroll,matrixChoiceSearch_.scrollValue());
    }
    bool matrixSearchRowIsDisplayed(int panel,int row)const {
        const unsigned token=matrixSearchToken(panel,matrixChoiceSearch_.option(row));
        return token && (!host_ || !effect_ ||
            matrixSearchRowsDelivered_[size_t(row)].load(std::memory_order_acquire)==token);
    }
    void confirmMatrixSearch(int panel) {
        // The wheel and Select confirm the cursor, even while its scrolled
        // rows are being delivered. Coordinate taps still validate row identity.
        if(pendingChoiceCommands_[size_t(panel)].load(std::memory_order_acquire)<2)
            applySharedChoice(panel,matrixChoiceSearch_.selected());
    }
    bool editSearchPickerRow(int index,float plain) {
        const bool matrix=matrixSearchActive();
        const int softMode=getInt(kSoftDestinationPickerMode);
        if(!matrix && softMode==VirionSoftDestinationPicker::closed)return false;
        for(int row=0;row<VirionMatrixChoiceSearch::visibleRows;++row) {
            const bool confirm=index==kBrowserLoads[size_t(row)];
            if(!confirm && index!=kBrowserSelectRows[size_t(row)])continue;
            // Matrix and Settings borrow MAIN's native touch and double-tap
            // handles to operate on the visible rows of the open picker.
            values_[size_t(index)]->store(0.f,std::memory_order_relaxed);
            if(!(plain>=.5f) || hostProxyEcho(index) || choiceRestoreInProgress() ||
               loadingBrowser_ || choiceCommandGate_.test_and_set(std::memory_order_acquire))return true;
            const int panel=sharedChoiceOwner_.load(std::memory_order_acquire);
            if(matrix && matrixSearchValid(panel) && sharedChoiceMode()==matrixList && matrixSearchRowIsDisplayed(panel,row)) {
                matrixChoiceSearch_.selectRow(row);
                publishMatrixSearch(panel);
                if(confirm)confirmMatrixSearch(panel);
            } else if(!matrix && !getBool(kUIBrowserOpenIndex) &&
                      getInt(kSoftDestinationPickerMode)==VirionSoftDestinationPicker::list) {
                const auto token=softDestinationPicker_.rows()[size_t(row)];
                if(token && (!host_ || !effect_ || VirionSoftDestinationPicker::sameRow(
                        softDestinationRowsDelivered_[size_t(row)].load(std::memory_order_acquire),token))) {
                    softDestinationPicker_.selectRow(size_t(row));
                    if(confirm)confirmSoftDestination();
                    publishSoftDestinationPicker();
                }
            }
            choiceCommandGate_.clear(std::memory_order_release);
            queueHostUpdate(index);
            return true;
        }
        return false;
    }
    static bool isSharedChoiceRow(int index) {
        return index>=kSharedChoiceRows.front() && index<=kSharedChoiceRows.back();
    }
    static int sharedChoicePanelForTitle(float title) {
        if(!std::isfinite(title) || title<1 || title>=float(kChoicePanelsForStableTitle.size()))return -1;
        return kChoicePanelsForStableTitle[size_t(title)];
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
    bool changeMatrixQLink(int index) {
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
        writeChoiceUI(kSharedChoiceTitle,float(kChoicePanelStableTitles[size_t(panel)]));
        writeChoiceUI(kSharedChoiceCount,float(std::min(kChoicePanelPageSize,binding.count-page*kChoicePanelPageSize)));
        for(int row=0;row<kChoicePanelPageSize;++row) {
            const int option=page*kChoicePanelPageSize+row;
            // Include the owner and selected bit because the MPC caches the
            // displayed label for each parameter/value pair.
            const int token=option<binding.count?1+256*panel+2*option+(option==cursor):0;
            writeChoiceUI(kSharedChoiceRows[size_t(row)],float(token));
        }
        writeChoiceUI(kSharedChoiceOpen,sharedList);
    }
    void openSharedChoice(int panel,int restoredCursor=-1,int restoredRow=0) {
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const bool searchable=matrixSearchPanel(panel);
        const auto address=virion_ti_matrix::addresses[size_t(binding.target)];
        if(address.field==virion_ti_matrix::Field::source ||
           address.field==virion_ti_matrix::Field::destination) {
            const auto& slot=kTIMatrixSlots[address.slot];
            const auto& control=address.field==virion_ti_matrix::Field::source?slot.source:slot.destinations[address.leg];
            if(pendingTIMatrixClear() || !getBool(control.available)) {
                writeChoiceUI(binding.open,0);
                return;
            }
        }
        const int previous=sharedChoiceOwner_.exchange(panel,std::memory_order_acq_rel);
        if(previous>=0 && previous!=panel)writeChoiceUI(kChoicePanelBindings[size_t(previous)].open,0);
        writeChoiceUI(binding.open,1);
        const bool oscillatorType=std::find(kOscillatorTypeParameters.begin(),kOscillatorTypeParameters.end(),
                                             binding.target)!=kOscillatorTypeParameters.end() ||
            binding.target==kOscillator3ModeIndex;
        if(searchable || oscillatorType) {
            closeBrowserCategoryPicker();
            publishParameter(kUIBrowserOpenIndex,0);
        }
        if(searchable) {
            closeSoftDestinationPicker();
            matrixChoiceSearch_.open(param(binding.cursor).choices,
                                     restoredCursor>=0?restoredCursor:choiceCursorForTarget(binding),restoredRow);
            for(auto& delivered:matrixSearchRowsDelivered_)delivered.store(0,std::memory_order_release);
            writeChoiceUI(kSharedChoiceTitle,float(kChoicePanelStableTitles[size_t(panel)]));
            publishDestinationSearchText({},address.field==virion_ti_matrix::Field::source);
            publishMatrixSearch(panel);
            for(int row=0;row<VirionMatrixChoiceSearch::visibleRows;++row)
                queueHostUpdate(kSharedChoiceRows[size_t(row)]);
            writeChoiceUI(kSharedChoiceOpen,matrixList);
        } else showSharedChoice(panel,restoredCursor>=0?restoredCursor:choiceCursorForTarget(binding));
    }
    void applySharedChoice(int panel,int option) {
        if(option<0 || option>=kChoicePanelBindings[size_t(panel)].count)return;
        pendingChoiceCommands_[size_t(panel)].store(uint32_t(option+2),std::memory_order_release);
        pendingChoiceCommandsAny_.store(true,std::memory_order_release);
        if(kGraphInputParameters[size_t(kChoicePanelBindings[size_t(panel)].target)]) {
            visualRevision_.fetch_add(1,std::memory_order_acq_rel);
            visualDirty_.store(true,std::memory_order_release);
        }
    }
    bool changeSharedChoice(int index,float plain) {
        // A full-host build retains its original per-control popups.
        if(projectedHostParameters_.empty() || hostParameter(kSharedChoiceOpen)<0)return false;
        const int panel=kChoicePanelForControl[size_t(index)];
        const int owner=sharedChoiceOwner_.load(std::memory_order_acquire);
        if(sharedChoiceHandle(index)) {
            if(stateRestoreThread_.load(std::memory_order_acquire)==std::this_thread::get_id() &&
                std::isfinite(plain)) {
                if(index==kSharedChoiceOpen)savedSharedChoiceOpen_=plain>=.5f;
                else if(index==kSharedChoiceTitle)savedSharedChoiceOwner_=sharedChoicePanelForTitle(plain);
                else if(index==kSharedChoiceCursor)savedSharedChoiceCursor_=int(plain);
                else if(index==kSharedChoicePage)savedSharedChoiceRow_=int(plain);
            }
            if(hostProxyEcho(index) || choiceRestoreInProgress() || owner<0 || !std::isfinite(plain)) {
                values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                              std::memory_order_relaxed);
                return true;
            }
            if(matrixSearchActive()) {
                const bool confirm=index==kSharedChoiceConfirm;
                values_[size_t(index)]->store(confirm?0.f:visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                              std::memory_order_relaxed);
                if(confirm && plain>=.5f)queueHostUpdate(index);
                if((index==kSharedChoiceCursor || (confirm && plain>=.5f)) &&
                   !choiceCommandGate_.test_and_set(std::memory_order_acquire)) {
                    if(owner==sharedChoiceOwner_.load(std::memory_order_acquire) &&
                       matrixSearchValid(owner) && sharedChoiceMode()==matrixList) {
                        if(confirm)confirmMatrixSearch(owner);
                        else {
                            matrixChoiceSearch_.move(int(std::lround(plain)));
                            publishMatrixSearch(owner);
                        }
                    }
                    choiceCommandGate_.clear(std::memory_order_release);
                }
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
                else if(matrixSearchPanel(panel) && (index==binding.confirm || getBool(index))) {
                    if(!choiceCommandGate_.test_and_set(std::memory_order_acquire)) {
                        if(!choiceRestoreInProgress()) {
                            if(index==binding.confirm && panel==owner && matrixSearchActive()) {
                                if(matrixSearchValid(panel) && sharedChoiceMode()==matrixList)
                                    confirmMatrixSearch(panel);
                            } else openSharedChoice(panel);
                        }
                        choiceCommandGate_.clear(std::memory_order_release);
                    } else if(panel!=owner)writeChoiceUI(binding.open,0);
                }
                else if(index==binding.confirm && panel==owner)applySharedChoice(panel,getInt(binding.cursor));
                else if(index==binding.confirm || getBool(index))openSharedChoice(panel);
                else if(panel==owner)closeSharedChoice();
                else writeChoiceUI(index,0);
                return true;
            }
            if(index==binding.cursor && panel==owner && !hostProxyEcho(index) && !choiceRestoreInProgress()) {
                if(matrixSearchActive())values_[size_t(index)]->store(
                    visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
                else showSharedChoice(panel,int(plain));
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
        if (group<0 || !getBool(kChoicePanelBindings[size_t(panel)].open)) {
            for (const int index:kTIMatrixOptionRows) writeChoiceUI(index,0);
            return;
        }
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        const auto& controls=kMatrixChoiceControls[size_t(group)];
        const int start=getInt(controls.page)*kChoicePanelPageSize;
        const int cursor=getInt(controls.cursor);
        const int offset=group==kTIMatrixSourceChoiceGroup?0:int(kTIMatrixSourceCodes.size());
        for (int row=0; row<kChoicePanelPageSize; ++row) {
            const int option=start+row;
            const int token=option<binding.count?1+2*(offset+option)+(option==cursor):0;
            writeChoiceUI(kTIMatrixOptionRows[size_t(row)],float(token));
        }
    }
    void pickTIMatrixOption(int row) {
        const int panel=matrixChoiceOwner_.load(std::memory_order_acquire);
        const int group=matrixChoiceGroup(panel);
        if (group<0) return;
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        if (!getBool(binding.open)) return;
        const int option=getInt(kMatrixChoiceControls[size_t(group)].page)*kChoicePanelPageSize+row;
        if (option>=binding.count) return;
        pendingChoiceCommands_[size_t(panel)].store(uint32_t(option+2),std::memory_order_release);
        pendingChoiceCommandsAny_.store(true,std::memory_order_release);
    }
    int choiceCursorForTarget(const ChoicePanelBinding& binding) const {
        int saved=int(std::lround(getNormalised(binding.target)*(binding.valueCount-1)));
        if(binding.menuValues) {
            const auto end=binding.menuValues+binding.count;
            const auto option=std::find(binding.menuValues,end,saved);
            return option==end?(binding.missingCursor<0?binding.count-1:binding.missingCursor):
                int(option-binding.menuValues);
        }
        // Reserved TI label ordinals display as Auto and browse from Auto.
        return saved>=0 && saved<binding.count?saved:0;
    }
    static float choiceNormal(const ChoicePanelBinding& binding,int option) {
        const int value=binding.menuValues?binding.menuValues[option]:option;
        return float(value)/float(binding.valueCount-1);
    }
    static unsigned updatedFilterSlopeOverrides(unsigned overrides,size_t filter,int mode) {
        const unsigned bit=1u<<filter;
        return mode<=int(virion::FilterMode::highpass24)?overrides|bit:overrides&~bit;
    }
    void seedChoiceCursor(const ChoicePanelBinding& binding,ChoiceControls controls) {
        const int cursor=choiceCursorForTarget(binding);
        writeChoiceUI(controls.cursor,float(cursor));writeChoiceUI(controls.page,float(cursor/kChoicePanelPageSize));
    }
    void openMatrixChoice(int panel) {
        const auto& binding=kChoicePanelBindings[size_t(panel)];
        if(pendingTIMatrixClear()) {
            writeChoiceUI(binding.open,0);
            return;
        }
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
        if(sharedMatrixChoices_[kTIMatrixSourceChoiceGroup] && sharedMatrixChoices_[kTIMatrixDestinationChoiceGroup])return;
        for(size_t i=0;i<kChoicePanelBindings.size();++i) {
            const int group=kMatrixChoiceGroup[i];
            const int open=kChoicePanelBindings[i].open;
            if(group>=0 && !sharedMatrixChoices_[size_t(group)] && getBool(open))writeChoiceUI(open,0);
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
    void applyChoiceCommand(const ChoicePanelBinding& binding,uint32_t command) {
        if(command==1) {
            seedChoiceCursor(binding,{binding.cursor,binding.page});
            writeChoiceUI(binding.open,1);
        } else if(command>=2) {
            const int selected=std::clamp(int(command-2),0,binding.count-1);
            // A concurrent host touch can still cancel newer queued intent.
            applyingChoiceTarget_.store(binding.target,std::memory_order_relaxed);
            applyingChoiceThread_.store(std::this_thread::get_id(),std::memory_order_release);
            setNormalised(binding.target,choiceNormal(binding,selected));
            applyingChoiceThread_.store(std::thread::id{},std::memory_order_release);
            queueHostUpdate(binding.target);
        }
    }
    void processChoiceCommands() {
        if(!pendingChoiceCommandsAny_.load(std::memory_order_acquire) || choiceRestoreInProgress() || choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
        const bool hosted=hostedPickerEdits();
        if(!choiceRestoreInProgress() && pendingChoiceCommandsAny_.exchange(false,std::memory_order_acq_rel))for(size_t panel=0;panel<kChoicePanelBindings.size();++panel) {
            auto& pending=pendingChoiceCommands_[panel];
            if(hosted && kMatrixChoiceGroup[panel]>=0 && pending.load(std::memory_order_acquire)>=2) {
                pendingChoiceCommandsAny_.store(true,std::memory_order_release);
                continue;
            }
            applyChoiceCommand(kChoicePanelBindings[panel],pending.exchange(0,std::memory_order_acq_rel));
        }
        choiceCommandGate_.clear(std::memory_order_release);
    }
    void processHostedMatrixChoice() {
        if(!pendingChoiceCommandsAny_.load(std::memory_order_acquire) || choiceRestoreInProgress())return;
        for(size_t panel=0;panel<kChoicePanelBindings.size();++panel) {
            auto& pending=pendingChoiceCommands_[panel];
            if(kMatrixChoiceGroup[panel]<0 || pending.load(std::memory_order_acquire)<2)continue;
            if(choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
            const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
            uint32_t command=pending.load(std::memory_order_acquire);
            const bool taken=command>=2 && pending.compare_exchange_strong(command,0,std::memory_order_acq_rel);
            choiceCommandGate_.clear(std::memory_order_release);
            if(!taken)return;
            // Remove the pending intent before the host takes its old chunk.
            // Otherwise saveExtraState would project the edit into Undo.
            const auto& binding=kChoicePanelBindings[panel];
            const auto apply=[&] {
                if(!acquirePickerCommitGate(true))return false;
                const bool valid=!choiceRestoreInProgress() &&
                    generation==uiBindingGeneration_.load(std::memory_order_acquire) && !pending.load(std::memory_order_acquire);
                if(valid)applyChoiceCommand(binding,command);
                choiceCommandGate_.clear(std::memory_order_release);
                return valid;
            };
            const int option=std::clamp(int(command-2),0,binding.count-1);
            if(getNormalised(binding.target)==choiceNormal(binding,option))apply();
            else applyHostEdit(binding.target,apply);
            return;
        }
    }
    void publishSourceCache(size_t osc) {
        // A coherent read-only mirror for UI/state projection; the original
        // audio-owned caches and their update sites retain their semantics.
        sourceCache_[osc].store(uint32_t(sourceTypes_[osc])|(uint32_t(sourceShapes_[osc])<<8)|(uint32_t(sourceModes_[osc])<<16),std::memory_order_release);
    }
    static bool canonicalExtraTarget(int index) {
        if(isLfoWaveParameter(index) || index==kOscillator3RoutingIndex ||
           index==kFilterSlopeOverridesIndex || index==kLegacyFilterSerial6Index)return true;
        if(index==kTI2PhaserRawValidIndex || index==kPhaserFrequencyEditedIndex)return true;
        if(index==kTI2DistortionRawValidIndex || index==kTI2DistortionQualityValidIndex ||
           index==kTIOriginalDistortionTypeIndex)return true;
        for(const auto* group:{&kDistortionParameters,&kRawDistortionParameters,&kTIOriginalDistortionParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        for(const auto* group:{&kRawPhaserParameters,&kTIOriginalPhaserParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        if(index==kTI2CharacterRawValidIndex || index==kTIOriginalCharacterTypeIndex)return true;
        for(const auto* group:{&kRawCharacterParameters,&kTIOriginalCharacterParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        for(const auto& choice:kTapeOriginalChoices)if(index==choice[1])return true;
        if(index==kTI2EqualizerRawValidIndex)return true;
        for(const auto* group:{&kRawEqualizerParameters,&kTIOriginalEqualizerParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        if(virion_ti_matrix::rawInputs[size_t(index)])return true;
        for(const auto& slot:kTIOriginalMatrixSlots) {
            if(index==slot.source)return true;
            for(size_t leg=0;leg<3;++leg)
                if(index==slot.destinations[leg] || index==slot.amounts[leg])return true;
        }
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
        const bool nativeRequired=type!=2 || retainedNative || explicitType;
        if(previous>=2 && type==1)rememberWavetableChoice(osc);
        if(explicitType && previous<2 && type>=2 && getInt(kWavetableIdParameters[osc])==0 &&
            !getBool(kWavetableChosenParameters[osc]) && !pendingWavetableChoice_[osc].load()) {
            // A single-frame factory default cannot respond to Position.
            const int scanning=firstScanningWavetable(nativeRequired);
            if(scanning>=0)publishParameter(kWavetableIdParameters[osc],float(scanning));
        }
        publishParameter(kHyperEnabledParameters[osc],type==1?1.f:0.f);
        publishParameter(kWavePWMEnabledParameters[osc],type==3?1.f:0.f);
        publishParameter(kGrainModeParameters[osc],type>=4?float(type):0.f);
        publishParameter(kOscillatorModeParameters[osc],type==1?1.f:4.f);
        publishParameter(kOscillatorNativeRequiredParameters[osc],nativeRequired?1.f:0.f);
        if(type==2 && explicitType)publishParameter(kWavetableNativeOptInParameters[osc],1);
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
            // A preset loads before the SDK's first reset. Do not replace
            // the new control value while its live gesture is still queued.
            if(!pendingClassicShape_[osc].load(std::memory_order_acquire))
                publishParameter(kClassicUIShapeParameters[osc],float(raw<=64?raw*50/64:50+(raw-64)*50/63));
            publishParameter(kClassicPulseRegionParameters[osc],raw>=64-1e-5?1.f:0.f);
            const double duty=get(classicWidthParameter(osc,[this](int id){return get(id);}));
            const double width=100-std::min(duty,100-duty);
            if(!pendingClassicWidth_[osc].load(std::memory_order_acquire))
                publishParameter(kClassicUIWidthParameters[osc],float(width));
            if(!pendingClassicDual_[osc].load(std::memory_order_acquire))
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
#ifdef VIRION_ADAPTER_TEST
        if(deferHostUpdatesForTest_.load(std::memory_order_acquire))return 0;
#endif
        if(!hostReady_.load(std::memory_order_acquire) || !host_ || !effect_ || choiceRestoreInProgress() ||
           (pairedControlEditSequence_.load(std::memory_order_acquire)&1u))return 0;
        if(!pendingHostUpdatesAny_.exchange(false,std::memory_order_acq_rel))return 0;
#ifdef VIRION_ADAPTER_TEST
        if(const int next=nextHostUpdateIndexForTest_.exchange(-1);next>=0)hostUpdateCursor_=next;
        hostUpdateScanCount_.fetch_add(1,std::memory_order_release);
#endif
        size_t sent=0;int scanned=0;
        for(;scanned<kParamCount && sent<budget;++scanned) {
            const int index=hostUpdateCursor_;hostUpdateCursor_=(hostUpdateCursor_+1)%kParamCount;
            if(!kWorkerVisualParameters[size_t(index)] && pendingHostUpdates_[size_t(index)].exchange(false,std::memory_order_acq_rel)) {
                // Closing the list returns native focus to MAIN. Deliver the
                // new physical dials first, even when the scan encounters the close early.
                if(index==kUIBrowserOpenIndex && nativeTabs_ && !getBool(index) && !mainSoftKnobsDelivered()) {
                    queueHostUpdate(index);
                    continue;
                }
                const int row=index-kBrowserRows.front();
                const bool presetRow=row>=0 && size_t(row)<pendingBrowserRows_.size();
                const int categories=index==kBrowserCurrentIndex?kBrowserCurrentCategoriesIndex:
                    presetRow?kBrowserRowCategories[size_t(row)]:-1;
                const int categoryHost=categories>=0?hostParameter(categories):-1;
                if(categoryHost>=0 && sent+1==budget) {
                    // Deliver each preset title and its categories together.
                    pendingHostUpdates_[size_t(index)].store(true,std::memory_order_release);
                    hostUpdateCursor_=index;
                    break;
                }
                if(presetRow) {
                    const int value=std::exchange(pendingBrowserRows_[size_t(row)],-1);
                    if(value>=0 && browserSearchActive_.load(std::memory_order_acquire) &&
                       publishedBrowserRevision_==browserViewRevision_.load(std::memory_order_acquire))
                        storeBrowserValue(index,float(value));
                    favoriteBrowserRows_[size_t(row)].store(browserRowFavoriteProgram(size_t(row)),std::memory_order_release);
                }
                const int categoryRow=browserCategoryPickerRow(index);
                const int checked=categoryRow>=0?kBrowserCategoryCheckedRows[size_t(categoryRow)]:-1;
                const int checkedHost=checked>=0?hostParameter(checked):-1;
                if(checkedHost>=0 && sent+1==budget) {
                    // Keep a recycled row's label and selection indicator together.
                    pendingHostUpdates_[size_t(index)].store(true,std::memory_order_release);
                    hostUpdateCursor_=index;
                    break;
                }
                if(index==kSettingsViewIndex && settingsView()==settingsRename) {
                    // Deliver the draft before showing the rename keyboard.
                    const int textHost=hostParameter(kSoftKnobNameDraftIndex);
                    auto& pending=pendingHostUpdates_[kSoftKnobNameDraftIndex];
                    if(textHost>=0 && pending.load(std::memory_order_acquire)) {
                        if(sent+1==budget) {
                            pendingHostUpdates_[size_t(index)].store(true,std::memory_order_release);
                            hostUpdateCursor_=index;
                            break;
                        }
                        if(pending.exchange(false,std::memory_order_acq_rel)) {
                            host_(effect_,audioMasterAutomate,textHost,0,nullptr,hostParameterValue(kSoftKnobNameDraftIndex));
                            ++sent;
                        }
                    }
                }
                const int shared=sharedKnobSlot(index);
                const bool picker=sharedChoiceHandle(index) ||
                    (kChoicePanelForControl[size_t(index)]>=0 && hostParameter(kSharedChoiceOpen)>=0);
                const bool proxy=picker || matrixQLinkSlot(index)>=0 ||
                    shared>=0 || arpVelocityKnobStep(index)>=0 || matrixChoiceHostMirror(index) || isLfoWaveParameter(index) ||
                    filterEnvelopeKnobSlot(index)>=0 || filterEnvelopeAmountSource(index)>=0 ||
                    index==kBrowserCurrentIndex || index==kBrowserCursorIndex || index==kBrowserScrollIndex || softDestinationPickerParameter(index) ||
                    index==kBrowserCategoryCursorIndex || index==kBrowserCategoryScrollIndex ||
                    index==kBrowserCategoryConfirmIndex || index==kBrowserCategorySelectIndex || index==kBrowserCategoriesOpenIndex ||
                    isMirroredTIControl(index) ||
                    virion_ti_matrix::addresses[size_t(index)].field!=virion_ti_matrix::Field::none ||
                    std::find(kUIQLinkParameters.begin(),kUIQLinkParameters.end(),index)!=kUIQLinkParameters.end();
                if(proxy){publishingProxyIndex_.store(index,std::memory_order_relaxed);publishingProxyThread_.store(std::this_thread::get_id(),std::memory_order_release);}
                const auto generation=uiBindingGeneration_.load(std::memory_order_acquire);
                const int sharedMode=shared>=0?sharedKnobMode(kSharedKnobs[size_t(shared)]):-1;
                const int softSlot=softKnobDialSlot(index);
                const int softTarget=softSlot>=0?softSoundTarget(softSlot):virion_ti_soft::unavailable;
                const float delivered=softSlot>=0?softKnobNormal(softTarget):hostParameterValue(index);
                if(const int pickerRow=softDestinationPickerRow(index);pickerRow>=0)
                    softDestinationRowsDelivered_[size_t(pickerRow)].store(
                        unsigned(param(index).toPlain(delivered)),std::memory_order_release);
                if(index>=kSharedChoiceRows.front() && index<kSharedChoiceRows.front()+VirionMatrixChoiceSearch::visibleRows)
                    matrixSearchRowsDelivered_[size_t(index-kSharedChoiceRows.front())].store(
                        unsigned(param(index).toPlain(delivered)),std::memory_order_release);
                host_(effect_,audioMasterAutomate,hostParameter(index),0,nullptr,delivered);++sent;
                if(softSlot>=0) {
                    auto& dial=softDialPublication_[size_t(softSlot)];
                    dial.normal.store(delivered,std::memory_order_release);
                    dial.target.store(softTarget,std::memory_order_relaxed);
                    dial.generation.store(generation,std::memory_order_release);
                }
                if(categoryHost>=0) {
                    host_(effect_,audioMasterAutomate,categoryHost,0,nullptr,hostParameterValue(categories));
                    ++sent;
                }
                if(checkedHost>=0) {
                    host_(effect_,audioMasterAutomate,checkedHost,0,nullptr,hostParameterValue(checked));
                    ++sent;
                }
                if(categoryRow>=0)
                    deliveredCategoryRows_[size_t(categoryRow)].store(
                        unsigned(param(index).toPlain(delivered)),std::memory_order_release);
                if(proxy)publishingProxyThread_.store(std::thread::id{},std::memory_order_release);
                armSharedKnob(shared,index,delivered,sharedMode);
            }
        }
        if(scanned<kParamCount)pendingHostUpdatesAny_.store(true,std::memory_order_release);
        updateBrowserSelectionRow();
        return sent;
    }
    bool storeBrowserValue(int index,float plain) {
        const float normal=param(index).toNormalised(plain);
        visualObserved_[size_t(index)].store(normal,std::memory_order_release);
        return values_[size_t(index)]->exchange(normal,std::memory_order_acq_rel)!=normal;
    }
    void writeBrowserValue(int index,float plain) {
        if(storeBrowserValue(index,plain))queueHostUpdate(index);
    }
    void requestBrowserView() {
        browserSearchActive_.store(true,std::memory_order_release);
        browserViewRevision_.fetch_add(1,std::memory_order_acq_rel);
    }
    void closeBrowserSubpanels() {
        writeBrowserValue(kBrowserSearchOpenIndex,0);
        closeBrowserCategoryPicker();
    }
    void resetBrowserNavigation(bool revealActive=false) {
        pendingBrowserNavigation_.store(0,std::memory_order_release);
        pendingBrowserConfirmation_.store(false,std::memory_order_release);
        browserSelectionReset_.store(true,std::memory_order_release);
        revealActivePresetOnOpen_.store(revealActive,std::memory_order_release);
        browserSelectedProgram_.store(-1,std::memory_order_release);
    }
    bool browserOverlayOpen() const {
        return getBool(kUIBrowserOpenIndex) || getBool(kBrowserCategoriesOpenIndex);
    }
    bool browserNavigationActive() const {
        return getBool(kUIBrowserOpenIndex) && !getBool(kBrowserSearchOpenIndex) &&
            !getBool(kBrowserCategoriesOpenIndex);
    }
    void updateBrowserSelectionRow() {
        const int program=browserSelectedProgram_.load(std::memory_order_acquire);
        int highlight=0;
        if(program>=0 && browserNavigationActive())
            for(size_t row=0;row<VirionPresetSearch::visibleRows;++row)
                if(getInt(kBrowserRows[row])==program+1){highlight=int(row+1);break;}
        writeBrowserValue(kBrowserSelectionRowIndex,float(highlight));
    }
    void writeBrowserCategories(uint32_t mask,bool favoritesSelected) {
        mask&=categoryBuiltinMask_;
        int single=0;
        if(mask && !(mask&(mask-1)))
            for(int i=1;i<=24;++i)if(mask==(1u<<(i-1)))single=i;
        writeBrowserValue(kBrowserCategoryIndex,float(single));
        writeBrowserValue(kBrowserCategoriesIndex,float(mask));
        writeBrowserValue(kBrowserFavoritesFilterIndex,favoritesSelected?1.f:0.f);
        writeBrowserValue(kBrowserCategorySummaryIndex,browserCategorySummaryValue());
    }
    void setBrowserCategories(uint32_t mask,bool favoritesSelected) {
        writeBrowserCategories(mask,favoritesSelected);
        writeBrowserValue(kBrowserScrollIndex,0);
        requestBrowserView();
    }
    enum BrowserCategorySpecial : unsigned {categoryClear=1,categoryFavorites,categoryUser,categoryUncategorized};
    struct BrowserCategoryEvent {
        enum Kind {wheel,scroll,touch,confirm};
        Kind kind;
        float position;
        unsigned rowToken;
        unsigned epoch;
    };
    static constexpr size_t browserCategoryListRows=kBrowserCategoryRows.size();
    static constexpr unsigned browserCategoryTokenStride=64;
    // The upper quarter of the row value marks the User divider for the skin.
    static constexpr unsigned browserCategoryDisplayVersions=4096;
    static constexpr unsigned browserCategoryMaxItem=VirionPresetLibrary::categoryNames.size()-1+categoryUncategorized;
    static_assert(browserCategoryMaxItem<browserCategoryTokenStride);
    static_assert([] {
        if(kBrowserCategoryCheckedRows.size()!=browserCategoryListRows)return false;
        for(size_t row=0;row<browserCategoryListRows;++row)
            if(kBrowserCategoryRows[row]!=kBrowserCategoryRows.front()+int(row) ||
               kBrowserCategoryCheckedRows[row]!=kBrowserCategoryCheckedRows.front()+int(row))return false;
        for(size_t slot=0;slot<kLegacyBrowserCategorySelected.size();++slot)
            if(kLegacyBrowserCategorySelected[slot]!=kLegacyBrowserCategorySelected.front()+int(slot))return false;
        return true;
    }(),"Category picker rows must have contiguous canonical parameter IDs");
    static constexpr int browserCategoryPickerRow(int index) noexcept {
        return index>=kBrowserCategoryRows.front() && index<=kBrowserCategoryRows.back()?
            index-kBrowserCategoryRows.front():-1;
    }
    static constexpr bool browserCategoryPickerReadout(int index) noexcept {
        return index==kBrowserCategoryCursorRowIndex || browserCategoryPickerRow(index)>=0 ||
            (index>=kBrowserCategoryCheckedRows.front() && index<=kBrowserCategoryCheckedRows.back()) ||
            (index>=kLegacyBrowserCategorySelected.front() && index<=kLegacyBrowserCategorySelected.back());
    }
    bool browserCategoryPickerActive()const {
        return getBool(kBrowserCategoriesOpenIndex) && !getBool(kBrowserSearchOpenIndex);
    }
    void closeBrowserCategoryPicker() {
        if(getBool(kBrowserCategoriesOpenIndex)) {
            browserCategoryPickerEpoch_.fetch_add(1,std::memory_order_acq_rel);
            writeBrowserValue(kBrowserCategoriesOpenIndex,0);
        }
    }
    std::string browserCategoryPickerName(unsigned item)const {
        switch(item) {
            case 0:return "";
            case categoryClear:return "All / Clear";
            case categoryFavorites:return "Favorites";
            case categoryUser:return "User";
            case categoryUncategorized:return "Uncategorized";
            default:return item<=browserCategoryMaxItem?VirionPresetLibrary::categoryNames[item-categoryUncategorized]:"";
        }
    }
    static uint32_t browserCategoryBit(unsigned item) {
        // User and Uncategorized are the low two bits, followed by the TI category codes.
        return 1u<<(item-categoryUser);
    }
    bool browserCategoryChecked(unsigned item)const {
        const auto mask=uint32_t(getInt(kBrowserCategoriesIndex));
        const bool favorites=getBool(kBrowserFavoritesFilterIndex);
        if(item==categoryClear)return !mask && !favorites;
        if(item==categoryFavorites)return favorites;
        return item>=categoryUser && item<=browserCategoryMaxItem && (mask&browserCategoryBit(item));
    }
    void toggleBrowserCategory(unsigned item) {
        if(!item)return;
        if(!getBool(kUIBrowserOpenIndex))
            preserveBrowserFilterOnOpen_.store(true,std::memory_order_release);
        const auto mask=uint32_t(getInt(kBrowserCategoriesIndex));
        const bool favorites=getBool(kBrowserFavoritesFilterIndex);
        if(item==categoryClear) {
            setBrowserCategories(0,false);
        } else if(item==categoryFavorites) {
            setBrowserCategories(mask,!favorites);
        } else if(categoryBuiltinMask_&browserCategoryBit(item)) {
            setBrowserCategories(mask^browserCategoryBit(item),favorites);
        }
    }
    bool postBrowserCategoryEvent(BrowserCategoryEvent event) {
        if(browserCategoryPickerProducer_.test_and_set(std::memory_order_acquire))return false;
        auto* pending=browserCategoryPickerEvents_.tryReserve();
        if(pending) {
            *pending=event;
            browserCategoryPickerEvents_.publish();
        }
        browserCategoryPickerProducer_.clear(std::memory_order_release);
        return pending!=nullptr;
    }
    bool editBrowserCategoryPicker(int index,float plain) {
        const bool cursor=index==kBrowserCategoryCursorIndex,scroll=index==kBrowserCategoryScrollIndex;
        const bool confirm=index==kBrowserCategoryConfirmIndex,touch=index==kBrowserCategorySelectIndex;
        if(!cursor && !scroll && !confirm && !touch && !browserCategoryPickerReadout(index))return false;
        const float previous=visualObserved_[size_t(index)].load(std::memory_order_acquire);
        values_[size_t(index)]->store(confirm || touch?0.f:previous,std::memory_order_relaxed);
        if(!cursor && !scroll && !confirm && !touch)return true;
        if(!std::isfinite(plain) || hostProxyEcho(index) || choiceRestoreInProgress() || loadingBrowser_)return true;
        if(!browserCategoryPickerActive()) {
            // The persistent Categories field can be opened with Enter.
            // That action never toggles a row or takes over another editor.
            if(confirm && plain>=1.f && !getBool(kBrowserCategoriesOpenIndex) &&
               !getBool(kBrowserSearchOpenIndex))
                publishParameter(kBrowserCategoriesOpenIndex,1);
            return true;
        }
        const auto epoch=browserCategoryPickerEpoch_.load(std::memory_order_acquire);
        if(confirm || touch) {
            if(plain<1.f)return true;
            const auto row=size_t(std::lround(plain))-1;
            if(confirm || row<browserCategoryListRows) {
                const unsigned token=confirm?0:host_ && effect_?
                    deliveredCategoryRows_[row].load(std::memory_order_acquire):unsigned(getInt(kBrowserCategoryRows[row]));
                postBrowserCategoryEvent({confirm?BrowserCategoryEvent::confirm:BrowserCategoryEvent::touch,
                                          float(row),token,epoch});
            }
            queueHostUpdate(index);
        } else if(param(index).toNormalised(plain)!=previous &&
                  postBrowserCategoryEvent({cursor?BrowserCategoryEvent::wheel:BrowserCategoryEvent::scroll,plain,0,epoch})) {
            // The hardware may send a second detent before the display
            // thread receives the first. Expose the newest requested value.
            storeBrowserValue(index,plain);
        }
        return true;
    }
    void prepareBrowserCategoryPicker() {
        constexpr std::array special{categoryClear,categoryFavorites,categoryUser};
        std::copy(special.begin(),special.end(),browserCategoryItems_.begin());
        browserCategoryCount_=special.size();
        browserCategoryItems_[browserCategoryCount_++]=categoryUncategorized;
        for(unsigned code=1;code<VirionPresetLibrary::categoryNames.size();++code) {
            if(presetLibrary_.categories[code+2].empty())continue;
            const auto item=code+categoryUncategorized;
            categoryBuiltinMask_|=browserCategoryBit(item);
            browserCategoryItems_[browserCategoryCount_++]=item;
        }
        const auto fold=[](unsigned char c){return c>='A' && c<='Z'?c+('a'-'A'):c;};
        std::sort(browserCategoryItems_.begin()+special.size(),browserCategoryItems_.begin()+browserCategoryCount_,
            [&](unsigned a,unsigned b) {
                const std::string_view left=VirionPresetLibrary::categoryNames[a-categoryUncategorized];
                const std::string_view right=VirionPresetLibrary::categoryNames[b-categoryUncategorized];
                return std::lexicographical_compare(left.begin(),left.end(),right.begin(),right.end(),
                    [&](unsigned char x,unsigned char y){return fold(x)<fold(y);});
            });
    }
    unsigned browserCategoryPickerToken(unsigned item)const {
        // Keep the category ID in the low bits and space out numerical
        // changes so the MPC refreshes cached labels during small scrolls.
        const unsigned displayVersion=(browserCategoryLabelVersion_*1013+item*257)%browserCategoryDisplayVersions;
        const unsigned dividerBand=item==categoryUser?3*browserCategoryDisplayVersions:0;
        return item?browserCategoryTokenStride*(dividerBand+displayVersion)+item:0;
    }
    void updateBrowserCategoryPicker() {
        if(choiceRestoreInProgress())return;
        const bool active=browserCategoryPickerActive();
        const auto epoch=browserCategoryPickerEpoch_.load(std::memory_order_acquire);
        if(active && browserCategoryPickerSession_!=epoch) {
            browserCategoryPickerSession_=epoch;
            browserCategoryTop_=browserCategoryFocus_=0;
            browserCategoryLabelVersion_=(browserCategoryLabelVersion_+1)%browserCategoryDisplayVersions;
        }
        const size_t lastTop=browserCategoryCount_>browserCategoryListRows?browserCategoryCount_-browserCategoryListRows:0;
        if(active) {
            browserCategoryTop_=std::min(browserCategoryTop_,lastTop);
            browserCategoryFocus_=std::clamp(browserCategoryFocus_,browserCategoryTop_,
                std::min(browserCategoryTop_+browserCategoryListRows,browserCategoryCount_)-1);
        }
        while(const auto* pending=browserCategoryPickerEvents_.tryPeek()) {
            const auto event=*pending;
            browserCategoryPickerEvents_.consume();
            if(!active || event.epoch!=epoch || !browserCategoryPickerActive() ||
               epoch!=browserCategoryPickerEpoch_.load(std::memory_order_acquire) || choiceRestoreInProgress())continue;
            switch(event.kind) {
                case BrowserCategoryEvent::wheel:
                    browserCategoryFocus_=size_t(std::clamp(std::lround(event.position),0l,long(browserCategoryCount_-1)));
                    if(browserCategoryFocus_<browserCategoryTop_)browserCategoryTop_=browserCategoryFocus_;
                    else if(browserCategoryFocus_>=browserCategoryTop_+browserCategoryListRows)
                        browserCategoryTop_=browserCategoryFocus_+1-browserCategoryListRows;
                    break;
                case BrowserCategoryEvent::scroll:
                    browserCategoryTop_=size_t(std::lround(std::clamp(event.position,0.f,1.f)*lastTop));
                    browserCategoryFocus_=std::clamp(browserCategoryFocus_,browserCategoryTop_,
                        std::min(browserCategoryTop_+browserCategoryListRows,browserCategoryCount_)-1);
                    break;
                case BrowserCategoryEvent::touch: {
                    const auto position=browserCategoryTop_+size_t(event.position);
                    if(position<browserCategoryCount_ && event.rowToken==browserCategoryPickerToken(browserCategoryItems_[position])) {
                        browserCategoryFocus_=position;
                        toggleBrowserCategory(browserCategoryItems_[position]);
                    }
                    break;
                }
                case BrowserCategoryEvent::confirm:
                    toggleBrowserCategory(browserCategoryItems_[browserCategoryFocus_]);
                    break;
            }
        }
        if(!active || !browserCategoryPickerActive() ||
           epoch!=browserCategoryPickerEpoch_.load(std::memory_order_acquire) || choiceRestoreInProgress())return;
        for(size_t row=0;row<browserCategoryListRows;++row) {
            const auto position=browserCategoryTop_+row;
            const unsigned item=position<browserCategoryCount_?browserCategoryItems_[position]:0;
            const bool labelChanged=storeBrowserValue(kBrowserCategoryRows[row],float(browserCategoryPickerToken(item)));
            const bool checkedChanged=storeBrowserValue(kBrowserCategoryCheckedRows[row],browserCategoryChecked(item)?1.f:0.f);
            if(labelChanged || checkedChanged)queueHostUpdate(kBrowserCategoryRows[row]);
        }
        writeBrowserValue(kBrowserCategoryCursorRowIndex,float(browserCategoryFocus_-browserCategoryTop_+1));
        writeBrowserValue(kBrowserCategoryCursorIndex,float(browserCategoryFocus_));
        writeBrowserValue(kBrowserCategoryScrollIndex,lastTop?float(browserCategoryTop_)/float(lastTop):0.f);
    }
    float browserCategorySummaryValue() const {
        return float(getInt(kBrowserCategoriesIndex));
    }
    void requestFavoriteToggle() noexcept {
        const int program=currentProgram();
        if(program<0 || program>=presetCount())return;
        // Capture the active preset at the tap. No lock or file I/O is needed
        // in the host's parameter callback, including when it runs on audio.
        pendingFavoriteToggles_[size_t(program)/64].fetch_xor(uint64_t(1)<<(unsigned(program)%64),
                                                             std::memory_order_relaxed);
        favoriteTogglesPending_.store(true,std::memory_order_release);
    }
    int browserRowFavoriteProgram(size_t row) const {
        const int program=getInt(kBrowserRows[row])-1;
        return presetSearch_.isFavorite(program)?program+1:0;
    }
    void updatePresetFavorites() {
        if(favoriteTogglesPending_.exchange(false,std::memory_order_acq_rel)) {
            for(size_t block=0;block<pendingFavoriteToggles_.size();++block) {
                const auto toggles=pendingFavoriteToggles_[block].exchange(0,std::memory_order_acq_rel);
                if(!toggles)continue;
                for(unsigned bit=0;bit<64;++bit)
                    if(toggles&(uint64_t(1)<<bit))
                        presetFavorites_->toggle(presetLibrary_.entries[block*64+bit].favoriteKey);
            }
        }
        const auto revision=presetFavorites_->revision();
        if(revision!=favoritesRevision_) {
            favoritesRevision_=revision;
            if(presetSearch_.replaceFavorites(presetLibrary_,presetFavorites_->snapshot())) {
                for(size_t row=0;row<kBrowserRowCategories.size();++row)
                    if(browserRowFavoriteProgram(row)!=favoriteBrowserRows_[row].load(std::memory_order_acquire))
                        queueHostUpdate(kBrowserRows[row]);
                if(getBool(kBrowserFavoritesFilterIndex))requestBrowserView();
            }
        }
        const bool favorite=presetSearch_.isFavorite(currentProgram());
        if(getBool(kBrowserFavoriteIndex)!=favorite)writeBrowserValue(kBrowserFavoriteIndex,favorite?1.f:0.f);
    }
    bool editPresetBrowser(int index,float plain) {
        if(editBrowserCategoryPicker(index,plain))return true;
        const bool live=!choiceRestoreInProgress() && !loadingBrowser_;
        if(nativeTabs_ && (index==kBrowserPreviousIndex || index==kBrowserNextIndex)) {
            values_[size_t(index)]->store(0,std::memory_order_relaxed);
            if(plain>=.5f)requestBrowserStep(index,index==kBrowserPreviousIndex?-1:1);
            return true;
        }
        if(index==kBrowserConfirmIndex ||
           (index>=kBrowserSelectRows.front() && index<=kBrowserSelectRows.back())) {
            values_[size_t(index)]->store(0,std::memory_order_relaxed);
            if(!live || !(plain>=.5f))return true;
            queueHostUpdate(index);
            if(index==kBrowserConfirmIndex && !getBool(kUIBrowserOpenIndex)) {
                if(!getBool(kBrowserCategoriesOpenIndex))publishParameter(kUIBrowserOpenIndex,1);
                return true;
            }
            if(!browserNavigationActive() || pendingBrowserConfirmation_.load(std::memory_order_acquire))return true;
            if(index==kBrowserConfirmIndex)pendingBrowserConfirmation_.store(true,std::memory_order_release);
            else {
                const int program=getInt(kBrowserRows[size_t(index-kBrowserSelectRows.front())]);
                if(program<=0)return true;
                // Preserve the preset identity the host displayed at touch-down.
                pendingBrowserNavigation_.store(program,std::memory_order_release);
            }
            requestBrowserView();
            return true;
        }
        if(index==kBrowserCursorIndex) {
            const float observed=visualObserved_[size_t(index)].load(std::memory_order_acquire);
            if(live && browserNavigationActive() && !hostProxyEcho(index) && std::isfinite(plain) &&
               !pendingBrowserConfirmation_.load(std::memory_order_acquire)) {
                const int position=std::clamp(int(std::lround(plain)),0,int(VirionPresetLibrary::maxPresets)-1);
                int pending=pendingBrowserNavigation_.load(std::memory_order_acquire);
                // A row's focus refresh can echo the cursor. Keep a queued
                // touch selection and handle only a change in wheel position.
                if(param(index).toNormalised(float(position))!=observed && pending<=0 &&
                   pendingBrowserNavigation_.compare_exchange_strong(pending,-position-1,std::memory_order_acq_rel)) {
                    storeBrowserValue(index,float(position));
                    requestBrowserView();
                    return true;
                }
            }
            values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                         std::memory_order_relaxed);
            return true;
        }
        if(index==kBrowserDragIndex) {
            const auto& retired=param(index);
            values_[size_t(index)]->store(retired.toNormalised(retired.def),std::memory_order_relaxed);
            return true;
        }
        if(index==kBrowserSearchCommandIndex || index==kBrowserCategoryCommandIndex) {
            values_[size_t(index)]->store(0,std::memory_order_relaxed);
            if(!std::isfinite(plain) || plain<=0)return true;
            const int command=int(std::lround(plain));
            if(index==kBrowserSearchCommandIndex && command==VirionPresetSearch::toggleFavorite) {
                if(stateRestoreThread_.load(std::memory_order_acquire)!=std::this_thread::get_id())
                    requestFavoriteToggle();
                queueHostUpdate(index);
                return true;
            }
            if(index==kBrowserSearchCommandIndex &&
               (command==VirionPresetSearch::previousPreset || command==VirionPresetSearch::nextPreset)) {
                requestBrowserStep(index,command==VirionPresetSearch::previousPreset?-1:1);
                return true;
            }
            if(!live)return true;
            if(index==kBrowserSearchCommandIndex) {
                // A host can write the key handle even when the skin has no
                // preset keyboard open. Only the visible keyboard accepts text.
                if(!getBool(kUIBrowserOpenIndex) || !getBool(kBrowserSearchOpenIndex) ||
                   getBool(kBrowserCategoriesOpenIndex) || hostProxyEcho(index))return true;
                if(presetSearch_.type(unsigned(command))) {
                    writeBrowserValue(kBrowserScrollIndex,0);
                    requestBrowserView();
                }
            } else {
                const auto mask=uint32_t(getInt(kBrowserCategoriesIndex));
                const bool favoritesSelected=getBool(kBrowserFavoritesFilterIndex);
                if(command==VirionPresetSearch::favoritesCategoryCommand)
                    setBrowserCategories(mask,!favoritesSelected);
                else if(command==1)setBrowserCategories(0,false);
                else if(command>=2 && command<=25 && (categoryBuiltinMask_&(1u<<(command-2))))
                    setBrowserCategories(mask^(1u<<(command-2)),favoritesSelected);
            }
            queueHostUpdate(index);
            return true;
        }
        if(index==kBrowserCategoriesOpenIndex) {
            const auto previous=visualObserved_[size_t(index)].load(std::memory_order_acquire);
            if(!live || !std::isfinite(plain) || hostProxyEcho(index)) {
                values_[size_t(index)]->store(previous,std::memory_order_relaxed);
                return true;
            }
            const float open=plain>=.5f?1.f:0.f;
            if(open==previous)return true;
            if(open!=0) {
                pendingBrowserNavigation_.store(0,std::memory_order_release);
                pendingBrowserConfirmation_.store(false,std::memory_order_release);
                writeBrowserValue(kBrowserSearchOpenIndex,0);
                if(matrixSearchActive())closeSharedChoice();
            }
            browserCategoryPickerEpoch_.fetch_add(1,std::memory_order_acq_rel);
            storeBrowserValue(index,open);
            requestBrowserView();
            return true;
        }
        if(index==kBrowserSearchOpenIndex) {
            if(live && plain>=.5f) {
                pendingBrowserNavigation_.store(0,std::memory_order_release);
                pendingBrowserConfirmation_.store(false,std::memory_order_release);
                closeBrowserCategoryPicker();
                publishParameter(kUIBrowserOpenIndex,1);
                requestBrowserView();
            }
            return true;
        }
        if(index==kBrowserCategoriesIndex) {
            if(live && std::isfinite(plain) &&
               getNormalised(index)!=visualObserved_[size_t(index)].load(std::memory_order_acquire))
                setBrowserCategories(uint32_t(getInt(index)),getBool(kBrowserFavoritesFilterIndex));
            return true;
        }
        if(index==kBrowserScrollIndex) {
            if(hostProxyEcho(index) || !std::isfinite(plain)) {
                values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),
                                             std::memory_order_relaxed);
                return true;
            }
            const float normal=getNormalised(index);
            const float previous=visualObserved_[size_t(index)].exchange(normal,std::memory_order_acq_rel);
            if(live && normal!=previous && publishingParameter_.load()!=index)requestBrowserView();
            return true;
        }
        if(index==kBrowserFavoritesFilterIndex && choiceRestoreInProgress())return true;
        if(index==kBrowserFavoriteIndex || index==kBrowserFavoritesFilterIndex ||
           index==kBrowserSelectionRowIndex ||
           index==kBrowserSearchTextIndex || index==kBrowserCategorySummaryIndex || index==kBrowserCountIndex ||
           index==kBrowserCurrentCategoriesIndex ||
           (browserSearchActive_.load(std::memory_order_acquire) &&
            std::find(kBrowserRows.begin(),kBrowserRows.end(),index)!=kBrowserRows.end())) {
            values_[size_t(index)]->store(visualObserved_[size_t(index)].load(std::memory_order_acquire),std::memory_order_relaxed);
            return true;
        }
        if(index==kBrowserCategoryIndex && live && publishingParameter_.load()!=index) {
            const int category=std::clamp(getInt(index),0,24);
            const auto mask=category?1u<<(category-1):0u;
            writeBrowserValue(kBrowserCategoriesIndex,float(mask));
            writeBrowserValue(kBrowserFavoritesFilterIndex,0);
            writeBrowserValue(kBrowserCategorySummaryIndex,float(mask));
            browserSearchReset_.store(true,std::memory_order_release);
            browserSearchActive_.store(false,std::memory_order_release);
        }
        return false;
    }
    void requestBrowserProgram(size_t row) {
        // Capture the entry from this viewport at the click. A later scroll
        // or a retry after state load must never reinterpret the row number.
        const int program=getInt(kBrowserRows[row])-1;
        if(program>=0 && program<presetCount())pendingBrowserRequest_.store(program,std::memory_order_release);
    }
    void requestLegacyBrowserPage(int delta) {
        browserSearchActive_.store(false,std::memory_order_release);
        pendingBrowserDelta_.fetch_add(delta);
    }
    void requestBrowserStep(int index,int delta) {
        // Accept another tap during audio application, but never replay a
        // saved momentary command as a user action.
        if(stateRestoreThread_.load(std::memory_order_acquire)==std::this_thread::get_id())return;
        pendingBrowserSteps_.fetch_add(delta);
        requestBrowserView();
        queueHostUpdate(index);
    }
    const std::vector<int>& filteredPrograms()const{return presetLibrary_.categories[size_t(std::clamp(getInt(kBrowserCategoryIndex),0,24))];}
    void refreshBrowser() {
#ifdef VIRION_ADAPTER_TEST
        browserRefreshCount_.fetch_add(1,std::memory_order_release);
#endif
        const auto& entries=filteredPrograms();
        const int page=std::clamp(getInt(kBrowserPageIndex),0,int(entries.empty()?0:(entries.size()-1)/21));
        publishParameter(kBrowserPageIndex,float(page));writeBrowserValue(kBrowserCountIndex,float(entries.size()));
        publishParameter(kBrowserStatusIndex,float(presetLibrary_.userCount));
        for(size_t row=0;row<21;++row){const size_t index=size_t(page)*21+row;publishParameter(kBrowserRows[row],index<entries.size()?float(entries[index]+1):0);}
        browserCategory_=getInt(kBrowserCategoryIndex);browserPage_=page;
        const auto maximum=entries.size()>VirionPresetSearch::visibleRows?entries.size()-VirionPresetSearch::visibleRows:0;
        const auto top=std::min(size_t(page)*21,maximum);
        publishParameter(kBrowserScrollIndex,maximum?float(top)/float(maximum):0.f);
    }
    void processBrowser() {
        if(!browserSearchActive_.load(std::memory_order_acquire)) {
            bool refresh=browserRowsDirty_.exchange(false,std::memory_order_acq_rel);
            if(getInt(kBrowserCategoryIndex)!=browserCategory_){set(kBrowserPageIndex,0);refresh=true;}
            const int delta=pendingBrowserDelta_.exchange(0);
            if(delta){set(kBrowserPageIndex,float(getInt(kBrowserPageIndex)+delta));refresh=true;}
            if(getInt(kBrowserPageIndex)!=browserPage_)refresh=true;
            if(refresh) {
                browserRowsDirty_.exchange(false,std::memory_order_acq_rel);
                refreshBrowser();
            }
        }
        if(!hostedPickerEdits())commitBrowserRequest(pendingBrowserRequest_,ProgramLoad::audioPicker);
    }
    bool commitBrowserRequest(std::atomic<int>& pending,ProgramLoad origin) {
        int request=pending.load(std::memory_order_acquire);
        if(request>=0 && applyFactoryProgram(request,origin)) {
            // Publish the new current preset before releasing the request.
            // A newer direct row selection still wins over this completion.
            pending.compare_exchange_strong(request,-1,std::memory_order_acq_rel);
            closeBrowserSubpanels();
            publishParameter(kUIBrowserOpenIndex,0);
            return true;
        }
        return false;
    }
    void processHostedPickerEdits() {
        if(!hostedPickerEdits() || choiceRestoreInProgress())return;
        processHostedMatrixChoice();
        if(pendingBrowserReplay_.load(std::memory_order_acquire)>=0)
            commitBrowserRequest(pendingBrowserReplay_,ProgramLoad::editorReplay);
        else if(pendingBrowserRequest_.load(std::memory_order_acquire)>=0)
            applyHostEdit(kBrowserCurrentIndex,[this] {
                return commitBrowserRequest(pendingBrowserRequest_,ProgramLoad::editorPicker);
            });
    }
    void updatePresetBrowser() {
        if(choiceRestoreInProgress())return;
        if(!browserSearchActive_.load(std::memory_order_acquire)) {
            // The legacy category control updates its own page on audio.
            // Clear any pending keyboard text without replacing that page.
            if(browserSearchReset_.exchange(false,std::memory_order_acq_rel))
                if(const auto view=presetSearch_.update(0,0,true,true))
                    writeBrowserValue(kBrowserSearchTextIndex,float(view->textRevision));
            return;
        }
        const auto revision=browserViewRevision_.load(std::memory_order_acquire);
        const bool viewChanged=revision!=publishedBrowserRevision_;
        if(!viewChanged && (!pendingBrowserSteps_.load(std::memory_order_acquire) ||
                           pendingBrowserRequest_.load(std::memory_order_acquire)>=0))return;
        const float scroll=get(kBrowserScrollIndex);
        const auto updateView=[&](bool reset) {
            return presetSearch_.update(uint32_t(getInt(kBrowserCategoriesIndex)),scroll,true,reset,
                                        getBool(kBrowserFavoritesFilterIndex));
        };
        auto view=updateView(browserSearchReset_.exchange(false,std::memory_order_acq_rel));
        if(!browserSearchActive_.load(std::memory_order_acquire) || choiceRestoreInProgress() ||
           revision!=browserViewRevision_.load(std::memory_order_acquire))return;

        const bool reveal=viewChanged && revealActivePresetOnOpen_.exchange(false,std::memory_order_acq_rel) &&
            browserNavigationActive();
        const int active=reveal?currentProgram():-1;
        const bool preserveFilter=reveal && preserveBrowserFilterOnOpen_.exchange(false,std::memory_order_acq_rel);
        if(reveal && !preserveFilter && presetSearch_.positionOf(active)<0) {
            // Keep any constraints that already include the active preset.
            const bool clearQuery=!presetSearch_.includesTitle(active);
            if(!presetSearch_.includesCategory(active))writeBrowserCategories(0,false);
            view=updateView(clearQuery);
        }
        const auto showPosition=[&](int position) {
            if(position<0)return;
            const int top=std::clamp(view->top,position-int(VirionPresetSearch::visibleRows)+1,position);
            if(top!=view->top) {
                *view=presetSearch_.viewport(top);
                const int maximum=presetSearch_.lastTop();
                writeBrowserValue(kBrowserScrollIndex,maximum?float(view->top)/float(maximum):0.f);
            }
        };
        int idle=-1;
        if(pendingBrowserSteps_.load(std::memory_order_acquire) &&
           pendingBrowserRequest_.load(std::memory_order_acquire)==idle &&
           !choiceCommandGate_.test_and_set(std::memory_order_acquire)) {
            if(!choiceRestoreInProgress() && revision==browserViewRevision_.load(std::memory_order_acquire)) {
                const int delta=pendingBrowserSteps_.exchange(0,std::memory_order_acq_rel);
                const int current=currentProgram();
                const int program=presetSearch_.step(current,delta);
                if(program>=0 && program!=current)
                    pendingBrowserRequest_.compare_exchange_strong(idle,program,std::memory_order_acq_rel);
            }
            choiceCommandGate_.clear(std::memory_order_release);
        }
        if(!viewChanged)return;
        if(getBool(kUIBrowserOpenIndex)) {
            const bool reseed=browserSelectionReset_.exchange(false,std::memory_order_acq_rel);
            int program=browserSelectedProgram_.load(std::memory_order_acquire);
            int position=presetSearch_.positionOf(program);
            if(reveal) {
                position=presetSearch_.positionOf(active);
                if(position>=0)showPosition(position);
                else position=view->top; // An explicit category edit can exclude the active preset.
            } else if(reseed || position<0) {
                position=presetSearch_.positionOf(currentProgram());
                if(position<view->top || position>=view->top+int(VirionPresetSearch::visibleRows))
                    position=view->top;
            }
            if(browserNavigationActive()) {
                const int navigation=pendingBrowserNavigation_.exchange(0,std::memory_order_acq_rel);
                if(navigation>0) {
                    const int selected=presetSearch_.positionOf(navigation-1);
                    if(selected>=0)position=selected;
                } else if(navigation<0 && view->count>0) {
                    position=std::clamp(-navigation-1,0,view->count-1);
                    showPosition(position);
                } else if(!pendingBrowserConfirmation_.load(std::memory_order_acquire) && view->count>0) {
                    // Anchor hardware focus to a visible row after a touch scroll.
                    const int lastVisible=std::min(view->count-1,view->top+int(VirionPresetSearch::visibleRows)-1);
                    position=std::clamp(position,view->top,lastVisible);
                }
                program=presetSearch_.programAt(position);
                browserSelectedProgram_.store(program,std::memory_order_release);
                if(pendingBrowserConfirmation_.exchange(false,std::memory_order_acq_rel) && program>=0) {
                    int empty=-1;
                    pendingBrowserRequest_.compare_exchange_strong(empty,program,std::memory_order_acq_rel);
                }
            } else browserSelectedProgram_.store(presetSearch_.programAt(position),std::memory_order_release);
            writeBrowserValue(kBrowserCursorIndex,float(position));
        }
        for(size_t row=0;row<kBrowserRows.size();++row) {
            const int index=kBrowserRows[row],value=view->rows[row];
            if(row<pendingBrowserRows_.size() && host_ && effect_ && hostParameter(index)>=0) {
                // Until the host receives this row update, its label and the
                // row action must both refer to the last delivered preset.
                pendingBrowserRows_[row]=value;
                if(getInt(index)!=value)queueHostUpdate(index);
            } else {
                writeBrowserValue(index,float(value));
            }
        }
        writeBrowserValue(kBrowserCountIndex,float(view->count));
        writeBrowserValue(kBrowserSearchTextIndex,float(view->textRevision));
        writeBrowserValue(kBrowserCategorySummaryIndex,browserCategorySummaryValue());
        publishedBrowserRevision_=revision;
        updateBrowserSelectionRow();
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
        const bool loaded=stateLoadPending_.load(std::memory_order_acquire);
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
            const auto source=uint32_t(getInt(kSourceTypeParameters[osc])) |
                (uint32_t(getInt(kSourceShapeParameters[osc]))<<8) |
                (uint32_t(getInt(kOscillatorModeParameters[osc]))<<16);
            // A restored source can reach the graph before audio refreshes
            // its cache. It carries a complete waveform, not an editor move.
            edit.cache=loaded && !edit.legacyPending ? source : sourceCache_[osc].load(std::memory_order_acquire);
            edit.legacyChanged=source!=edit.cache;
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
            const float normal=choiceNormal(binding,std::clamp(int(edits.choices[panel]-2),0,binding.count-1));
            const auto matrix=virion_ti_matrix::addresses[size_t(target)];
            if(matrix.field==virion_ti_matrix::Field::source || matrix.field==virion_ti_matrix::Field::destination) {
                const auto& slot=kTIMatrixSlots[matrix.slot];
                const auto& control=matrix.field==virion_ti_matrix::Field::source?slot.source:slot.destinations[matrix.leg];
                const float selected=param(target).toPlain(normal);
                const bool changed=selected!=values[size_t(target)];
                assign(binding.open,0);
                if(values[size_t(control.available)]<.5f)continue;
                assign(target,selected);
                const int raw=matrix.field==virion_ti_matrix::Field::destination?
                    kTIRawMatrixSlots[matrix.slot].destinations[matrix.leg]:-1;
                if(matrix.field==virion_ti_matrix::Field::source || changed ||
                   (raw>=0 && !virion::hasTIMatrixDestination(unsigned(integer(raw)))))projectTIMatrixRouteEdit(matrix,
                    [&](int index){return values[size_t(index)];},assign);
                continue;
            }
            values[size_t(target)]=param(target).toPlain(normal);
            if(touched)(*touched)[size_t(target)]=true;if(normals)(*normals)[size_t(target)]=normal;
            assign(binding.open,0);
            if(target==kCharacterTypeIndex && values[size_t(kTIOriginalCharacterPresentIndex)]>=.5f)
                assign(kTIOriginalCharacterTypeIndex,float(integer(target)));
            if(values[size_t(kTIOriginalCharacterPresentIndex)]>=.5f)
                for(const auto& [editor,original]:kTapeOriginalChoices)
                    if(target==editor)assign(original,float(integer(target)));
            if(target==kDistortionTypeIndex) {
                migrateDistortionEditors([&](int parameter){return values[size_t(parameter)];},assign,-1,true);
                assign(kTI2DistortionRawValidIndex,1);assign(kTI2DistortionQualityValidIndex,1);
                if(values[size_t(kTIOriginalCharacterPresentIndex)]>=.5f)
                    assign(kTIOriginalDistortionTypeIndex,float(integer(target)));
            }
            if(target==kOscillator3ModeIndex)assign(kOscillator3RoutingIndex,float(integer(target)+1));
            if(std::find(kCharacterParameters.begin(),kCharacterParameters.end(),target)!=kCharacterParameters.end()) {
                const auto projected=makePatch(values);
                for(unsigned axis=0;axis<2;++axis) {
                    assign(kRawCharacterParameters[axis],float(virion::ti2::character::parameter(projected.effects,axis)));
                    if(projected.ti2OriginalParameters.present)
                        assign(kTIOriginalCharacterParameters[axis],float(projected.ti2OriginalParameters.values[virion::ti2::character::parameterOrdinals[axis]]));
                }
                assign(kTI2CharacterRawValidIndex,1);
            }
            if(std::find(kEqualizerParameters.begin(),kEqualizerParameters.end(),target)!=kEqualizerParameters.end()) {
                const auto projected=makePatch(values);
                for(unsigned axis=0;axis<7;++axis) {
                    assign(kRawEqualizerParameters[axis],float(virion::ti2::equalizer::parameter(projected,axis)));
                    if(projected.ti2OriginalParameters.present)
                        assign(kTIOriginalEqualizerParameters[axis],float(projected.ti2OriginalParameters.values[virion::ti2::equalizer::parameterOrdinals[axis]]));
                }
                assign(kTI2EqualizerRawValidIndex,1);
            }
            for(size_t filter=0;filter<kFilterModeParameters.size();++filter)if(target==kFilterModeParameters[filter])
                assign(kFilterSlopeOverridesIndex,float(updatedFilterSlopeOverrides(
                    unsigned(integer(kFilterSlopeOverridesIndex)),filter,integer(target))));
            if(target==kFilterRoutingIndex) {
                const bool serial6=integer(target)==int(virion::FilterRouting::serial6);
                assign(kLegacyFilterSerial6Index,serial6?1.f:0.f);
                const int mode=kFilterModeParameters[0];
                const auto shape=virion::ti2ClassicFilterShape(static_cast<virion::FilterMode>(integer(mode)));
                if(!(integer(kFilterSlopeOverridesIndex)&1) &&
                   (shape==virion::FilterMode::lowpass12 || shape==virion::FilterMode::highpass12))
                    assign(mode,float(int(shape)+int(serial6)));
            }
            if(std::find(kPhaserParameters.begin(),kPhaserParameters.end(),target)!=kPhaserParameters.end()) {
                const auto projected=makePatch(values);
                for(unsigned axis=0;axis<7;++axis) {
                    assign(kRawPhaserParameters[axis],float(virion::ti2_phaser::parameter(projected.effects,axis)));
                    if(projected.ti2OriginalParameters.present)
                        assign(kTIOriginalPhaserParameters[axis],float(projected.ti2OriginalParameters.values[virion::ti2_phaser::parameterOrdinals[axis]]));
                }
                assign(kTI2PhaserRawValidIndex,1);assign(kPhaserFrequencyEditedIndex,0);
            }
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
            const bool tiFM=values[size_t(kClassicOriginalMixIndex)]>=.5f &&
                            values[size_t(kTIRawMatrixEnabledIndex)]>=.5f;
            if(target==kWavetableFMModeUIIndex) {
                edits.fm=true;
                edits.sources[1].nativePending=true;
                if(tiFM)assign(kTIClassicFMModeIndex,values[size_t(target)]);
            }
            if(tiFM && target==kTIClassicFMModeIndex) {
                const auto wave=float(std::min(integer(target),1));
                assign(kTI2WaveFMModeIndex,wave);
                assign(kWavetableFMModeUIIndex,wave);
            }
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
            const bool nativeRequired=type!=2 || retained || explicitType;
            if(previous>=2 && type==1)assign(kWavetableChosenParameters[osc],1);
            if(explicitType && previous<2 && type>=2 && integer(kWavetableIdParameters[osc])==0 &&
                values[size_t(kWavetableChosenParameters[osc])]<.5f) {
                const int scanning=firstScanningWavetable(nativeRequired);
                if(scanning>=0)assign(kWavetableIdParameters[osc],float(scanning));
            }
            assign(kHyperEnabledParameters[osc],type==1?1.f:0.f);assign(kWavePWMEnabledParameters[osc],type==3?1.f:0.f);
            assign(kGrainModeParameters[osc],type>=4?float(type):0.f);assign(kOscillatorModeParameters[osc],type==1?1.f:4.f);
            assign(kOscillatorNativeRequiredParameters[osc],nativeRequired?1.f:0.f);assign(kOscillatorTypeParameters[osc],float(type));
            if(type==2 && explicitType)assign(kWavetableNativeOptInParameters[osc],1);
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
        if(id>=waves_.tables.size())return {};
        const auto* decoded=engine_.ti2WaveLibrary();
        const bool hasDecoded=decoded && decoded->has(id);
        if(nativeOnly)return {hasDecoded && oscillatorsReady_?decoded:nullptr,nullptr,id};
        const auto* sampled=wavesReady_ && waves_.tables[id].ready()?&waves_.tables[id]:nullptr;
        return {hasDecoded && (oscillatorsReady_ || !sampled)?decoded:nullptr,sampled,id};
    }
    virion_native_graph::Inputs visualScopeInputs(const virion::Patch& patch,int graph,unsigned nativeRequired) const {
        auto key=virion_native_graph::scopeInputs(patch,graph);
        if(graph>=3 || (graph==2 && patch.oscillator3Routing==virion::Oscillator3Routing::off))return key;
        const unsigned source=unsigned(virion_visual::waveformSource(patch,graph));
        if(storedWavePlots_.hasHyperSaw() && key[0]==double(virion::Waveform::saw) && patch.ti2HyperSaw[source]) {
            using virion_native_graph::StoredWavePlots;
            key[2]=StoredWavePlots::hyperRow(patch.hyperDensity[source]);
            key[3]=StoredWavePlots::hyperRow(patch.hyperSpread[source]);
            key[4]=StoredWavePlots::hyperRow(patch.hyperSync[source]);
        }
        if(automaticGraphs_ && source==unsigned(graph) && key[0]==double(virion::Waveform::wavetable)) {
            const auto table=tableSource(patch.wavetableIds[source],(nativeRequired&(1u<<source))!=0);
            if(table.frames()>1) {
                // A 3D stack marks reference Position, independent of playback processing.
                key[4]=key[5]=key[6]=0;
            } else if(table.frames()==1) {
                // A lone frame can move with PWM, but never with Position or Index.
                key[3]=key[4]=key[5]=0;
            }
        }
        return key;
    }
    void computeVisualFrame(const virion::Patch& patch,unsigned graphs,double rate,unsigned nativeRequired,bool previewFilter) {
#ifdef VIRION_ADAPTER_TEST
        visualComputeCount_.fetch_add(1,std::memory_order_release);
#endif
        for(int osc=0;osc<3;++osc)if(graphs&(1u<<osc)) {
            constexpr int cycles=virion_native_graph::scopePeriods;
            visualWindows_[size_t(osc)]=float(cycles*1000/261.625565);
            const auto oscillator=virion_visual::waveformSource(patch,osc);
            const bool muted=osc==2 && patch.oscillator3Routing==virion::Oscillator3Routing::off;
            const auto source=oscillator==0?patch.oscillator1:oscillator==1?patch.oscillator2:patch.oscillator3;
            const unsigned id=patch.wavetableIds[size_t(oscillator)];
            const bool nativeOnly=(nativeRequired&(1u<<oscillator))!=0;
            const auto table=tableSource(id,nativeOnly);
            const bool tableMode=source==virion::Waveform::wavetable;
            const double position=patch.wavetablePositions[size_t(oscillator)];
            const bool storedTable=tableMode && storedWavePlots_.hasTable(table);
            const auto projectTable=[&](float* output,int segments,double depth,double center,bool reference) {
                const auto trace=storedTable?storedWavePlots_.table(table,patch,size_t(oscillator),depth,reference):
                    virion_native_graph::StoredWavePlots::TableTrace{};
                virion_native_graph::curve(output,segments,[&](int point,int count) {
                    const double phase=double(point)/count;
                    const double sample=storedTable?trace.sample(phase):
                        table.sample(patch,size_t(oscillator),phase,depth,reference);
                    return virion_native_graph::tableProjection(sample,center);
                },false);
            };
            if(automaticGraphs_) {
                auto& surface=visualTables_[size_t(osc)];
                surface.available=!muted && oscillator==osc && tableMode && table.frames()>0;
                surface.single=surface.available && table.frames()==1;
                if(surface.available) {
                    const bool newReference=id!=surface.identity || table.decoded!=surface.decoded;
                    if(!denseTablePaths_ && !surface.single && newReference) {
                        for(int layer=0;layer<kNativeTableReferenceLayers;++layer) {
                            const double depth=double(layer)/(kNativeTableReferenceLayers-1);
                            auto* row=surface.points.data()+size_t(layer)*kNativeTableReferencePoints;
                            projectTable(row,kNativeTableReferencePoints-1,depth,depth,true);
                        }
                    }
                    auto* active=surface.points.data()+virion_native_graph::tableActiveStart;
                    // The highlight marks a position in the reference stack.
                    // Keep the processed waveform preview for lone frames only.
                    const bool reference=!surface.single;
                    projectTable(active,kNativeTablePoints-1,position,surface.single?.5:position,reference);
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
            const bool missingAtlas=virion::Engine::requiresTI2ClassicAtlas(patch,unsigned(oscillator)) &&
                (!oscillatorVisualTables_ || !oscillatorVisualTables_->hasClassic);
            if(muted || missingAtlas) {
                virion_native_graph::curve(output,96,[](int,int){return 0.;},true,true);
                continue;
            }
            if(source==virion::Waveform::saw && patch.ti2HyperSaw[size_t(oscillator)] && oscillatorVisualTables_) {
                const auto density=patch.hyperDensity[size_t(oscillator)];
                const auto spread=patch.hyperSpread[size_t(oscillator)];
                const auto sync=patch.hyperSync[size_t(oscillator)];
                if(storedWavePlots_.hasHyperSaw())storedWavePlots_.hyperScope(output,density,spread,sync);
                else virion_native_graph::hyperSawScope(output,*oscillatorVisualTables_,density,spread,sync);
                continue;
            }
            const bool storedClassic=!tableMode && storedWavePlots_.hasClassic(oscillatorVisualTables_.get());
            const bool audibleWeights=oscillatorVisualTables_ && oscillatorVisualTables_->hasClassic;
            const auto trace=storedTable?storedWavePlots_.table(table,patch,size_t(oscillator),position,false):
                virion_native_graph::StoredWavePlots::TableTrace{};
            virion_native_graph::curve(output,virion_visual::wavePoints,[&](int point,int count){
                if(storedClassic)return virion_native_graph::storedClassicWave(storedWavePlots_,patch,
                    unsigned(oscillator),unsigned(point),audibleWeights);
                const double phase=std::fmod(double(point)/count*cycles,1.0);
                if(storedTable)return trace.sample(phase);
                if(tableMode)return table.sample(patch,size_t(oscillator),phase,position);
                return virion_visual::wave(patch,oscillator,phase,waves_,classic_,oscillatorVisualTables_.get());
            },true,true);
        }
        if(graphs&virion_native_graph::nativeFilterMask)filterPlotAxis_.updateRate(rate);
        for(int filter=0;filter<2;++filter)if(graphs&(1u<<(filter+3))) {
            const auto model=engine_.staticFilterDisplay(patch,unsigned(filter),rate);
            // Main, preview and detail all address this same normalized grid.
            // Keep its pure display model across page requests and reuse the
            // preview's already-solved bins when detail is requested later.
            auto& cache=filterVisualCache_[size_t(filter)];
            const auto key=model.key();
            if(!cache.valid || cache.key!=key) {
                virion::Filter measuredFilter;
                cache.measured=engine_.configureStaticFilter(measuredFilter,model);
                cache.response.emplace(measuredFilter,model.mode,model.cutoff,model.resonance,
                    rate,model.cascade,cache.measured);
                cache.responseIndex=virion_visual::filterResponseIndex(model.mode,model.cascade,cache.measured);
                cache.key=key;cache.present.fill(false);cache.previewReady=false;cache.valid=true;
#ifdef VIRION_ADAPTER_TEST
                visualFilterConfigurations_[size_t(filter)].fetch_add(1,std::memory_order_release);
#endif
            }
            const auto responseAt=[&](const virion_visual::filter_plot::Basis& basis) {
                return virion_visual::filterResponseLevel((*cache.response)(basis));
            };
            const auto response=[&](int point,int count) {
                const bool reusable=count==virion_visual::filterPoints && point>=0 && point<=count;
                if(reusable && cache.present[size_t(point)])return cache.values[size_t(point)];
                const double result=responseAt(reusable?filterPlotAxis_.atBin(point):filterPlotAxis_.at(double(point)/count));
                if(reusable){cache.values[size_t(point)]=result;cache.present[size_t(point)]=true;}
#ifdef VIRION_ADAPTER_TEST
                visualFilterEvaluations_[size_t(filter)].fetch_add(1,std::memory_order_release);
#endif
                return result;
            };
            float* output=visualBuffer_.data()+virion_native_graph::offset(filter+3);
            if(previewFilter && !cache.previewReady) {
                constexpr auto& points=virion_native_graph::nativeFilterPreviewPoints;
                constexpr int count=virion_visual::filterPoints;
                std::array<double,points.size()> samples{};
                for(size_t i=0;i<points.size();++i)samples[i]=response(points[i],count);
                virion_visual::refineFilterMotion(samples,points,model.mode==virion::FilterMode::notch,
                    [&](double point) {return responseAt(filterPlotAxis_.at(point/count));});
                virion_native_graph::curve(filterPreviewValues_[size_t(filter)].data(),int(points.size()-1),
                    [&](int point,int){return samples[size_t(point)];},false);
                cache.previewReady=true;
            }
            if(previewFilter && !editorPaths_)continue;
            if(nativeTabs_) {
                constexpr auto& points=virion_native_graph::nativeFilterPoints;
                std::array<float,points.size()> samples{};
                virion_native_graph::curve(samples.data(),virion_native_graph::nativeFilterSegments,
                    [&](int point,int){return response(points[size_t(point)],virion_visual::filterPoints);},false);
                for(size_t i=0;i<points.size();++i)output[points[i]]=samples[i];
            } else virion_native_graph::curve(output,virion_visual::filterPoints,response,false);
        }
        for(int lfo=0;lfo<2;++lfo)if(!adaptivePlots_ && (graphs&(1u<<(lfo+5))))
            virion_native_graph::lfoScope(visualBuffer_.data()+virion_native_graph::offset(lfo+5),
                virion_native_graph::lfoWave(patch,size_t(lfo)),
                oscillatorVisualTables_.get());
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
        constexpr size_t editorBankValue=firstTableValue+virion_editor_plot::filterBankSelector;
        constexpr size_t firstComplexityValue=firstTableValue+3*tableStride;
        constexpr size_t voiceLimitValue=firstComplexityValue+4;
        constexpr size_t firstFilterResponseValue=voiceLimitValue+1;
        constexpr size_t valueCount=firstFilterResponseValue+kFilterResponseParameters.size();
        constexpr unsigned interactivePlots=((1u<<3)-1u)|virion_native_graph::nativeFilterMask;
        constexpr auto plotRefreshGap=std::chrono::milliseconds(80);
        std::array<float,valueCount> notified{};notified.fill(std::numeric_limits<float>::quiet_NaN());
        std::array<int,valueCount> queue{};
        std::array<virion_native_graph::Inputs,virion_native_graph::graphCount> cachedInputs{};
        std::array<double,22> cachedEQInputs{};
        virion_visual::EqualizerPlot equalizerPlot;
        unsigned cachedGraphs=0,cachedNativeRequired=0,workGraphs=0,nextSourceGraph=0;
        size_t cursor=0,count=0;
        uint64_t observedEpoch=visualEpoch_.load(std::memory_order_acquire),frameEpoch=observedEpoch,frameRevision=0;
        uint64_t observedFilterRevision=~uint64_t(0);
        uint64_t refreshRevision=visualRevision_.load(std::memory_order_acquire);
        auto nextFrame=Clock::now()+std::chrono::milliseconds(50);
        auto filterDetailDue=Clock::time_point{};
        auto automaticPlotsDue=Clock::time_point{};
        auto nextVoiceOccupancy=Clock::time_point{};
        auto nextCallbackCount=Clock::time_point{};
        constexpr auto healthHold=std::chrono::milliseconds(750);
        auto engineGapUntil=Clock::time_point{},engineOverrunUntil=Clock::time_point{};
        auto voiceStolenUntil=Clock::time_point{},releaseReusedUntil=Clock::time_point{};
        unsigned displayedHealth=0,displayedAudioIssue=0;
        uint32_t displayedCallbackCount=0;
        unsigned displayedCallbackReason=0;
        uint16_t callbackStatusRevision=0;
        using Steal=virion::Engine::VoiceSteal;
        Steal displayedAllocation=Steal::none;
        bool displayedVoiceSteal=false;
        unsigned displayedOccupancy=0;
        UsableNotesReadout notifiedUsableNotes{};
        int filterLayer=0,editorFilterLayer=0;
        int observedProgram=currentProgram();
        uint64_t observedPresetRevision=presetVisualRevision_.load(std::memory_order_acquire);
        unsigned observedNativeDemand=0;
        bool pending=false,filterFrame=false,previewFrame=false,preferFilter=true;
        bool interactivePlotFrame=false;
        bool visibleFilterPreview=false;
        size_t plotUpdates=0;
        const auto parameterFor=[](size_t value) {
            if(value<pointCount)return virion_native_graph::parameters()[value];
            if(value<pointCount+3)return kScopeWindowParameters[value-pointCount];
            if(value==curveTimeValue)return kNativeCurveTimeIndex;
            if(value==filterFrameValue)return kNativeFilterFrameIndex;
            if(value==firstComplexityValue)return kPatchComplexityIndex;
            if(value==firstComplexityValue+1)return kPatchCapacityIndex;
            if(value==firstComplexityValue+2)return kPatchFxIndex;
            if(value==firstComplexityValue+3)return kPatchNoteLimitIndex;
            if(value==voiceLimitValue)return kVoiceLimitIndex;
            if(value>=firstFilterResponseValue)return kFilterResponseParameters[value-firstFilterResponseValue];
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
            if(index!=kVoiceLimitIndex)values_[size_t(index)]->store(normal,std::memory_order_relaxed);
        };
        const auto visibleFilterLayer=[&] {
            const float normal=visualObserved_[kNativeFilterFrameIndex].load(std::memory_order_acquire);
            return int(param(kNativeFilterFrameIndex).toPlain(normal));
        };
        while(!stopVisuals_.load(std::memory_order_relaxed)) {
            provisionSelectedVoiceBanks();
            updatePresetFavorites();
            if(nativeTabs_) {
                const float view=param(kSettingsViewIndex).toNormalised(float(settingsView()));
                if(visualObserved_[kSettingsViewIndex].exchange(view,std::memory_order_acq_rel)!=view)
                    queueHostUpdate(kSettingsViewIndex);
                for(const int index:kPresetCategoryEditorSlots) {
                    const float category=hostParameterValue(index);
                    if(visualObserved_[size_t(index)].exchange(category,std::memory_order_acq_rel)!=category)
                        queueHostUpdate(index);
                }
            }
            updateBrowserCategoryPicker();
            updatePresetBrowser();
            processHostedPickerEdits();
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
            // A native tab switch can leave a MAIN browser flag on. Keep
            // filters live on their own tab while deferring the hidden scopes.
            unsigned nativeDemand=manualDemand;
            if(automaticGraphs_) {
                nativeDemand=browserOverlayOpen()?virion_native_graph::nativeFilterMask:
                    virion_native_graph::nativeAutomaticMask|manualDemand;
                // TabScoped actions only report positive interest. Expiry
                // resumes automatic refresh when the host sends no page event.
                if(adaptivePlots_ && manualDemand && !browserOverlayOpen() &&
                   now<plotFocusUntil_.load(std::memory_order_acquire))nativeDemand=manualDemand;
                if(now<automaticPlotsDue)nativeDemand=0;
            }
            if(automaticGraphs_ && nativeDemand!=observedNativeDemand) {
                observedNativeDemand=nativeDemand;
                refreshRevision=visualRevision_.load(std::memory_order_acquire);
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
                refreshRevision=visualRevision_.load(std::memory_order_acquire);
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
            size_t budget=updateBudget;
            if(nativeTabs_) {
                if(now>=nextVoiceOccupancy) {
                    voiceOccupancyRequested_.store(true,std::memory_order_relaxed);
                    nextVoiceOccupancy=now+std::chrono::milliseconds(200);
                }
                if(audioHealthEvents_.load(std::memory_order_relaxed)) {
                    const unsigned events=audioHealthEvents_.exchange(0,std::memory_order_relaxed);
                    if(events&engineGapHealth)engineGapUntil=now+healthHold;
                    if(events&engineOverrunHealth)engineOverrunUntil=now+healthHold;
                    if(events&voiceStealHealth)voiceStolenUntil=now+healthHold;
                    if(events&releaseReuseHealth)releaseReusedUntil=now+healthHold;
                }
                const unsigned audioIssue=unsigned(now<engineGapUntil) | (unsigned(now<engineOverrunUntil)<<1);
                const unsigned health=(audioIssue?engineGapHealth:0u) |
                    (now<voiceStolenUntil?voiceStealHealth:0u);
                if(hostReady_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                    const auto publishStatus=[&](int index,float normal) {
                        visualObserved_[size_t(index)].store(normal,std::memory_order_release);
                        const int published=hostParameter(index);
                        if(host_ && effect_ && published>=0) {
                            host_(effect_,audioMasterAutomate,published,0,nullptr,normal);
                            --budget;
                        }
                    };
                    const auto steal=(health&voiceStealHealth)?Steal::heldOrSustained:
                        now<releaseReusedUntil?Steal::releaseTail:Steal::none;
                    const bool voiceStolen=steal!=Steal::none;
                    if(voiceStolen!=displayedVoiceSteal && budget) {
                        displayedVoiceSteal=voiceStolen;
                        publishStatus(kSettingsVoiceStealIndex,voiceStolen?1.f:0.f);
                    }
                    if(steal!=displayedAllocation && budget) {
                        displayedAllocation=steal;
                        publishStatus(kSettingsNoteAllocationIndex,param(kSettingsNoteAllocationIndex).toNormalised(float(steal)));
                    }
                    if(health!=displayedHealth && budget) {
                        displayedHealth=health;
                        // Keep the original combined host status and its engine-late range.
                        const unsigned state=health^(health>>1);
                        publishStatus(kSettingsHealthIndex,param(kSettingsHealthIndex).toNormalised(float(state)));
                    }
                    if(audioIssue!=displayedAudioIssue && budget) {
                        displayedAudioIssue=audioIssue;
                        publishStatus(kSettingsAudioIssueIndex,param(kSettingsAudioIssueIndex).toNormalised(float(audioIssue)));
                    }
                    const auto callbackCount=missedCallbacks_.load(std::memory_order_relaxed);
                    if((callbackCount!=displayedCallbackCount || audioIssue!=displayedCallbackReason) &&
                       now>=nextCallbackCount && budget) {
                        displayedCallbackCount=callbackCount;
                        displayedCallbackReason=audioIssue;
                        publishedMissedCallbacks_.store(callbackCount,std::memory_order_release);
                        // The compact skin prints the exact stored count and
                        // reason. Give its cached label a new value on every
                        // publication so a reason change can refresh locally.
                        const bool localReadout=usesCompactBuiltInPrograms();
                        const float normal=localReadout ? float(++callbackStatusRevision)/65535.f :
                            param(kSettingsMissedCallbacksIndex).toNormalised(float(std::min(callbackCount,uint32_t(16777215))));
                        const bool sameNormal=visualObserved_[kSettingsMissedCallbacksIndex].load(std::memory_order_acquire)==normal;
                        publishStatus(kSettingsMissedCallbacksIndex,normal);
                        // Preserve exact decimal text beyond float's integer
                        // precision, even when the numeric handle is unchanged.
                        if(!localReadout && sameNormal)requestDisplayUpdate();
                        nextCallbackCount=now+std::chrono::milliseconds(200);
                    }
                    const auto active=renderVoiceOccupancy_.load(std::memory_order_acquire);
                    if(active!=displayedOccupancy && budget) {
                        displayedOccupancy=active;
                        publishStatus(kSettingsActiveVoicesIndex,param(kSettingsActiveVoicesIndex).toNormalised(float(active)));
                    }
                }
            }
            // Health edges must reach the host before an ordinary control
            // refresh can exhaust this tick's notification budget. Otherwise
            // an incident can expire without the host ever seeing its warning.
            budget-=flushHostUpdates(budget);
            if(browserDisplayDirty_.exchange(false) && hostReady_.load(std::memory_order_acquire))requestDisplayUpdate();
            const auto revision=visualRevision_.load(std::memory_order_acquire);
            if(filterRequested && observedFilterRevision!=revision) {
                observedFilterRevision=revision;
                filterDetailDue=now+std::chrono::milliseconds(120);
            }
            const bool showDetail=filterRequested && !pending &&
                (adaptivePlots_?visibleFilterPreview:visibleFilterLayer()!=0) && now>=filterDetailDue;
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
                const double rate=visualRate_.load();
                const auto patch=engine_.settledFilterDisplay(makePatch(values),rate);
                const auto renderBudget=renderNoteBudget_.load(std::memory_order_acquire);
                const bool voiceBudget=renderBudget.adaptive;
                const auto complexity=virion_patch_complexity::estimate(patch,voiceBudget,
                    envelopeReady_?&envelopeVisualTables_:nullptr,rate);
                unsigned recalculate=graphs,nativeRequired=0;
                if(graphs) {
                    for(unsigned osc=0;osc<3;++osc) {
                        const unsigned explicitMask=values[size_t(kOscillatorNativeRequiredParameters[osc])]!=0?1u<<osc:0;
                        if(virion::ti2WavetableOscillator(patch,osc,explicitMask))nativeRequired|=1u<<osc;
                    }
                    if(nativeTabs_) {
                        for(int graph=0;graph<virion_native_graph::graphCount;++graph)if(graphs&(1u<<graph)) {
                            frameInputs[size_t(graph)]=(virion_native_graph::nativeFilterMask&(1u<<graph))?
                                engine_.staticFilterDisplay(patch,unsigned(graph-3),rate).key():
                                visualScopeInputs(patch,graph,nativeRequired);
                            const unsigned sourceMask=graph<3?1u<<virion_visual::waveformSource(patch,graph):0;
                            if((cachedGraphs&(1u<<graph)) && ((nativeRequired^cachedNativeRequired)&sourceMask)==0 &&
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
                    if(recalculate)computeVisualFrame(patch,recalculate,rate,nativeRequired,preview);
                }
                filterFrame=nativeTabs_ && graphs==virion_native_graph::nativeFilterMask;
                previewFrame=filterFrame && (!showDetail || frameRevision!=observedFilterRevision);
                filterLayer=adaptivePlots_?(visibleFilterLayer()==0?1:0):
                    previewFrame?(visibleFilterLayer()==1?2:1):0;
                workGraphs=graphs;
                if(frameEpoch==visualEpoch_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                    if(nativeTabs_ && hostParameter(kFirstEQResponseParameter)>=0) {
                        const auto& eq=patch.effects;
                        const std::array eqInputs{rate,double(eq.eqEnabled),double(eq.expanded),
                            double(patch.tiModulation.enabled),double(eq.eqLowEnabled),double(eq.eqMidEnabled),
                            double(eq.eqHighEnabled),eq.eqLowGainDb,eq.eqLowFrequencyHz,
                            eq.eqMidGainDb,eq.eqMidFrequencyHz,eq.eqMidQ,eq.eqHighGainDb,eq.eqHighFrequencyHz,
                            double(eq.ti2EqualizerRawValid),
                            double(eq.ti2EqLowGainRaw),double(eq.ti2EqLowFrequencyRaw),
                            double(eq.ti2EqMidGainRaw),double(eq.ti2EqMidFrequencyRaw),double(eq.ti2EqMidQRaw),
                            double(eq.ti2EqHighGainRaw),double(eq.ti2EqHighFrequencyRaw)};
                        if(eqInputs!=cachedEQInputs) {
                            const auto bands=virion::Effects::baseEqualizerCoefficients(patch,rate,
                                ti2EqualizerTables_?&*ti2EqualizerTables_:nullptr);
                            const auto response=virion_visual::equalizerResponse(bands,rate);
                            for(size_t point=0;point<response.size();++point) {
                                const int index=kFirstEQResponseParameter+int(point);
                                if(response[point]==getNormalised(index))continue;
                                writeVisual(index,response[point]);
                                queueHostUpdate(index);
                            }
                            if(hostParameter(kFirstEQPathParameter)>=0) {
                                const auto paths=equalizerPlot.response(bands,rate);
                                for(size_t segment=0;segment<paths.size();++segment) {
                                    if(eqPaths_[segment].exchange(paths[segment],std::memory_order_acq_rel)==paths[segment])
                                        continue;
                                    const int index=kFirstEQPathParameter+int(segment);
                                    const float previous=getNormalised(index);
                                    // Changing the value makes MPC request the new display string.
                                    constexpr float increment=1.f/32768.f;
                                    writeVisual(index,previous>=1.f?0.f:previous+increment);
                                    queueHostUpdate(index);
                                }
                            }
                            cachedEQInputs=eqInputs;
                        }
                    }
                    const auto stage=[&](size_t value,float plain,bool refreshText=false) {
                        const int index=parameterFor(value);
                        const float normal=param(index).toNormalised(plain);
                        const bool changed=(value==voiceLimitValue?hostParameterValue(index):getNormalised(index))!=normal;
                        writeVisual(index,normal);
                        if(host_ && effect_ && hostParameter(index)>=0 &&
                           (refreshText || (!filterFrame && changed) || notified[value]!=normal))queue[count++]=int(value);
                    };
                    const auto stagePath=[&](size_t value,std::atomic<uint64_t>& path,uint64_t chunk) {
                        const float previous=getNormalised(parameterFor(value));
                        const auto old=path.exchange(chunk,std::memory_order_acq_rel);
                        // The numeric value invalidates the host's display cache.
                        // A version counter also handles coalesced hidden frames.
                        constexpr float increment=1.f/32768.f;
                        const float next=old==chunk?previous:previous>=1.f?0.f:previous+increment;
                        stage(value,next);
                    };
                    const auto stageEditorPath=[&](size_t source,size_t slot,uint64_t chunk) {
                        stagePath(firstTableValue+source*tableStride+slot,editorPathData_[source][slot],chunk);
                    };
                    const auto stagePlotPath=[&](size_t position,uint64_t chunk) {
                        using namespace virion_plot_paths;
                        size_t value=position;
                        if(position>=pointCount) {
                            const size_t slot=position-pointCount;
                            value=firstTableValue+(slot/scopeChunks)*tableStride+slot%scopeChunks;
                        }
                        stagePath(value,allPlotPathData_[position],chunk);
                    };
                    const auto stageAdaptivePath=[&](size_t value,uint64_t chunk) {
                        const size_t address=size_t(virion_adaptive_plot::addresses[size_t(parameterFor(value))]);
                        stagePath(value,adaptivePlotData_[address],chunk);
                    };
                    stage(firstComplexityValue,float(complexity.relativeCost));
                    stage(firstComplexityValue+1,float(complexity.capacityPercent));
                    stage(firstComplexityValue+2,float(complexity.globalEffects));
                    const auto banks=renderBudget.banks;
                    const auto selectedWorkers=engineWorkerCountRequested();
                    const auto nextBanks=engineThreadRequested() &&
                        voiceBankBlockSupported_.load(std::memory_order_acquire) &&
                        renderBudget.parallelEligible ? selectedWorkers : 1;
                    const bool nextBudget=getBool(kAdaptivePolyphonyIndex);
                    const auto nextLimit=nextBudget==voiceBudget?complexity.noteLimit:
                        virion_patch_complexity::noteLimit(patch.keyMode,virion::estimatePolyphonyBudget(patch),nextBudget);
                    const UsableNotesReadout usable{uint8_t(renderBudget.notesPerBank*banks),
                        uint8_t(virion::Engine::synthesisVoiceBudget*banks),uint8_t(nextLimit*nextBanks),
                        uint8_t(virion::Engine::synthesisVoiceBudget*nextBanks)};
                    usableNoteReadout_.store(usable,std::memory_order_release);
                    stage(firstComplexityValue+3,float(usable.notes),notifiedUsableNotes!=usable);
                    // Encode active and selected worker counts so either change
                    // refreshes the label. The hard limit applies in both modes.
                    stage(voiceLimitValue,float(VirionVoiceWorkers::maxBanks*(banks-1)+selectedWorkers));
                    const size_t firstPlotUpdate=count;
                    if(filterFrame) {
                        if(adaptivePlots_) {
                            using namespace virion_adaptive_plot;
                            for(int channel=0;channel<2;++channel) {
                                const size_t graph=virion_native_graph::offset(3+channel);
                                const float* motion=previewFrame?filterPreviewValues_[size_t(channel)].data():nullptr;
                                const auto stageView=[&](auto& chunks,bool main,int offset) {
                                    filter(visualBuffer_.data()+graph,motion,main,chunks);
                                    for(size_t i=0;i<chunks.size();++i)
                                        stageAdaptivePath(graph+size_t(virion_native_graph::nativeFilterPoints[
                                            size_t(filterLayer*filterStride+offset)+i]),chunks[i]);
                                };
                                std::array<uint64_t,mainFilterChunks> overview{};
                                std::array<uint64_t,detailFilterChunks> detailView{};
                                stageView(overview,true,0);
                                stageView(detailView,false,mainFilterChunks);
                            }
                        } else if(allPlotPaths_) {
                            using namespace virion_plot_paths;
                            for(int graph=3;graph<=4;++graph)for(bool main:{false,true}) {
                                std::array<uint64_t,detailFilterChunks> chunks{};
                                const size_t size=main?mainFilterChunks:detailFilterChunks;
                                const float* detail=visualBuffer_.data()+virion_native_graph::offset(graph);
                                const float* preview=previewFrame?filterPreviewValues_[size_t(graph-3)].data():nullptr;
                                filter(detail,preview,main,chunks.data(),size);
                                for(size_t slot=0;slot<size;++slot)
                                    stagePlotPath(filterSlot(graph,main,size_t(filterLayer),slot),chunks[slot]);
                            }
                        } else {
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
                        }
                        for(size_t filter=0;filter<filterVisualCache_.size();++filter)
                            stage(firstFilterResponseValue+filter,float(filterVisualCache_[filter].responseIndex));
                        if(editorPaths_) {
                            using namespace virion_editor_plot;
                            const size_t active=visualObserved_[size_t(parameterFor(editorBankValue))]
                                .load(std::memory_order_acquire)>=.5f?1u:0u;
                            std::array<std::array<uint64_t,filterChunks>,2> chunks{};
                            if(filter(visualBuffer_.data()+virion_native_graph::offset(3),chunks[0]) &&
                               filter(visualBuffer_.data()+virion_native_graph::offset(4),chunks[1])) {
                                bool changedPaths=false;
                                for(size_t f=0;f<chunks.size();++f)
                                    for(size_t slot=0;slot<filterChunks;++slot)
                                        changedPaths|=editorPathData_[f][firstFilterChunk+active*filterChunks+slot]
                                            .load(std::memory_order_relaxed)!=chunks[f][slot];
                                if(changedPaths) {
                                    editorFilterLayer=int(1-active);
                                    for(size_t f=0;f<chunks.size();++f)
                                        for(size_t slot=0;slot<filterChunks;++slot)
                                            stageEditorPath(f,firstFilterChunk+size_t(editorFilterLayer)*filterChunks+slot,chunks[f][slot]);
                                    queue[count++]=int(editorBankValue);
                                }
                            }
                        }
                        if(visibleFilterLayer()!=filterLayer)queue[count++]=filterFrameValue;
                    } else {
                        if(automaticGraphs_)for(size_t osc=0;osc<3;++osc)if(graphs&(1u<<osc)) {
                            const auto& table=visualTables_[osc];
                            const size_t base=firstTableValue+osc*tableStride;
                            if(table.available) {
                                if(!allPlotPaths_ && !adaptiveOscillatorPaths_) {
                                    const size_t stride=adaptivePlots_?virion_native_graph::tableActiveStride:1;
                                    for(size_t point=virion_native_graph::tableActiveStart;point<table.points.size();point+=stride)
                                        stage(base+point,table.points[point]);
                                }
                                if(!table.single) {
                                    if(denseTablePaths_)for(size_t view=0;view<2;++view)
                                        stage(base+tableSize+2+view,float(table.identity));
                                    else for(size_t point=0;point<virion_native_graph::tableReferenceSize;++point)
                                        stage(base+point,table.points[point]);
                                }
                                if(!adaptiveOscillatorPaths_)
                                    stage(base+virion_native_graph::tableFocusDepth,table.points[virion_native_graph::tableFocusDepth]);
                            }
                            stage(base+tableSize,table.single?1.f:0.f);
                            stage(base+tableSize+1,table.available?1.f:0.f);
                            if(editorPaths_ && osc<2) {
                                using namespace virion_editor_plot;
                                std::array<uint64_t,oscillatorChunks> chunks{};
                                if(table.available)
                                    virion_editor_plot::table(table.points.data()+virion_native_graph::tableActiveStart,
                                        table.points[virion_native_graph::tableFocusDepth],chunks);
                                else if((osc==0?patch.oscillator1:patch.oscillator2)!=virion::Waveform::wavetable)
                                    waveform(visualBuffer_.data()+virion_native_graph::offset(int(osc)),chunks);
                                for(size_t slot=0;slot<chunks.size();++slot)stageEditorPath(osc,slot,chunks[slot]);
                            }
                        }
                        for(int graph=0;graph<virion_native_graph::graphCount;++graph)if(graphs&(1u<<graph)) {
                            if((allPlotPaths_ && (graph<3 || graph>=5)) ||
                               (adaptiveOscillatorPaths_ && graph<3)) {
                                using namespace virion_plot_paths;
                                const auto* samples=visualBuffer_.data()+virion_native_graph::offset(graph);
                                const bool wavetable=graph<2 && visualTables_[size_t(graph)].available;
                                for(bool main:{false,true}) {
                                    if(main && graph>=5)break;
                                    std::array<uint64_t,scopeChunks> chunks{};
                                    if(wavetable) {
                                        const auto& points=visualTables_[size_t(graph)].points;
                                        table(points.data()+virion_native_graph::tableActiveStart,
                                              points[virion_native_graph::tableFocusDepth],main,chunks);
                                    } else scope(samples,graph,main,chunks);
                                    // The remaining scope tiles are hidden in wavetable mode.
                                    // Publish both viewport sizes from the same sample frame.
                                    const size_t count=adaptiveOscillatorPaths_ && wavetable?tableChunks:scopeChunks;
                                    for(size_t slot=0;slot<count;++slot)
                                        stagePlotPath(scopeSlot(graph,main,slot),chunks[slot]);
                                }
                                continue;
                            }
                            if(automaticGraphs_ && graph<3 && visualTables_[size_t(graph)].available)continue;
                            if(adaptivePlots_ && graph>=5) {
                                const int wave=int(virion_native_graph::lfoWave(patch,size_t(graph-5)));
                                stage(size_t(virion_native_graph::offset(graph)),
                                      float(wave)/float(virion_adaptive_plot::lfoChoices-1));
                                continue;
                            }
                            for(int point=0;point<=virion_native_graph::segments(graph) && frameEpoch==visualEpoch_.load(std::memory_order_acquire);++point) {
                                const size_t position=size_t(virion_native_graph::offset(graph)+point);
                                stage(position,visualBuffer_[position]);
                            }
                            if(graph==3 || graph==4)
                                stage(firstFilterResponseValue+size_t(graph-3),
                                      float(filterVisualCache_[size_t(graph-3)].responseIndex));
                            if(scopePaths_ && graph<3) {
                                const size_t base=firstTableValue+size_t(graph)*tableStride;
                                const size_t offset=size_t(virion_native_graph::offset(graph));
                                for(int point=0;point<virion_scope_paths::intervals;++point)
                                    stage(base+size_t(point),virion_scope_paths::pack(
                                        visualBuffer_[offset+size_t(point)],visualBuffer_[offset+size_t(point)+1]));
                            }
                        }
                    }
                    if(frameEpoch==visualEpoch_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                        for(size_t osc=0;osc<3;++osc)if(graphs&(1u<<osc))stage(pointCount+osc,visualWindows_[osc]);
                        if(!nativeTabs_)stage(curveTimeValue,1);
                        if(nativeTabs_) {
                            for(size_t graph=0;graph<cachedInputs.size();++graph)
                                if(graphs&(1u<<graph))cachedInputs[graph]=frameInputs[graph];
                            cachedGraphs|=graphs;
                            cachedNativeRequired=(cachedNativeRequired&~graphs)|(nativeRequired&graphs);
                        }
                        // Cold start, preset refresh and tab activation populate
                        // the existing graph set before applying the edit cadence.
                        interactivePlotFrame=nativeTabs_ && frameRevision!=refreshRevision &&
                            (workGraphs&interactivePlots) && count>firstPlotUpdate;
                        plotUpdates=count-firstPlotUpdate;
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
                // A restore can invalidate geometry after computation but
                // before its callbacks are queued. Rebuild that frame later.
                if(!pending)cachedGraphs&=~recalculate;
            }
            if(pending && frameEpoch==visualEpoch_.load(std::memory_order_acquire) && !choiceRestoreInProgress()) {
                while(cursor<count && budget) {
                    const size_t value=size_t(queue[cursor]);
                    const bool frameSwitch=value==filterFrameValue;
                    const bool editorBankSwitch=editorPaths_ && value==editorBankValue;
                    if((frameSwitch || editorBankSwitch) && !previewFrame &&
                       visualRevision_.load(std::memory_order_acquire)!=frameRevision)break;
                    ++cursor;
                    const int index=parameterFor(value);
                    float sent=value==voiceLimitValue?hostParameterValue(index):getNormalised(index);
                    if(frameSwitch)sent=param(index).toNormalised(float(filterLayer));
                    if(editorBankSwitch)sent=float(editorFilterLayer);
                    if(frameSwitch || editorBankSwitch)writeVisual(index,sent);
                    if(frameSwitch)visibleFilterPreview=previewFrame;
                    const int published=hostParameter(index);
                    if(published>=0) {
                        if(host_ && effect_) {
                            if(index==kPatchNoteLimitIndex)
                                notifiedUsableNotes=usableNoteReadout_.load(std::memory_order_relaxed);
                            host_(effect_,audioMasterAutomate,published,0,nullptr,sent);
                        }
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
                    // A plot can use several worker ticks. Leave time for ordinary
                    // knob updates after its last callback, then sample the latest
                    // edit instead of delivering each intermediate knob position.
                    if(interactivePlotFrame)nextFrame=Clock::now()+(adaptivePlots_?
                        std::chrono::milliseconds(std::clamp<size_t>(48+2*plotUpdates,48,112)):plotRefreshGap);
                    if(frameEpoch!=visualEpoch_.load(std::memory_order_acquire) || frameRevision!=visualRevision_.load(std::memory_order_acquire))visualDirty_.store(true,std::memory_order_release);
                    visualTransferState_.store(0,std::memory_order_release);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        updatePresetFavorites();
    }
    void loadResources() {
        {
            std::ifstream input(mpc::contentPath("virion-wavetable-paths.profile"));
            std::string profile;
            denseTablePaths_=std::getline(input,profile) && profile=="VIRION_WAVETABLE_PATHS_1";
        }
        {
            std::ifstream input(mpc::contentPath("virion-adaptive-plot-paths.profile"));
            std::string profile;
            if(nativeTabs_ && automaticGraphs_ && denseTablePaths_ && std::getline(input,profile)) {
                adaptiveOscillatorPaths_=profile=="VIRION_ADAPTIVE_PLOT_PATHS_4";
                adaptivePlots_=adaptiveOscillatorPaths_ || profile=="VIRION_ADAPTIVE_PLOT_PATHS_3";
            }
        }
        {
            std::ifstream input(mpc::contentPath("virion-all-plot-paths.profile"));
            std::string profile;
            allPlotPaths_=nativeTabs_ && automaticGraphs_ && denseTablePaths_ && !adaptivePlots_ &&
                std::getline(input,profile) && profile=="VIRION_ALL_PLOT_PATHS_2";
        }
        {
            std::ifstream input(mpc::contentPath("virion-editor-paths.profile"));
            std::string profile;
            editorPaths_=nativeTabs_ && automaticGraphs_ && denseTablePaths_ && !allPlotPaths_ && !adaptivePlots_ &&
                std::getline(input,profile) && profile=="VIRION_EDITOR_PATHS_1";
        }
        {
            std::ifstream input(mpc::contentPath("virion-scope-paths.profile"));
            std::string profile;
            scopePaths_=nativeTabs_ && automaticGraphs_ && denseTablePaths_ && !editorPaths_ && !allPlotPaths_ && !adaptivePlots_ &&
                std::getline(input,profile) && profile=="VIRION_SCOPE_PATHS_1";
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
            std::ifstream input(mpc::contentPath("ti2-analog-boost.bin"),std::ios::binary);
            if(input) {
                auto tables=std::make_shared<virion::ti2::AnalogBoostTables>();
                analogBoostReady_=tables->load(input) && engine_.setTI2AnalogBoostResource(std::move(tables));
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-analog-boost-word.bin"),std::ios::binary);
            if(input) {
                const auto resource=virion::ti2::analog_boost_word::loadResources(input);
                analogBoostWordReady_=resource && engine_.setTI2AnalogBoostWordResource(&*resource);
                analogBoostReady_|=analogBoostWordReady_;
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-distortion-common.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2::distortion_classic_word::loadCommonTables(input);
                commonDistortionReady_=tables && engine_.setTI2CommonDistortionTables(&*tables);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-distortion-rate.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2::distortion_rate_word::loadModernTables(input);
                modernReducersReady_=tables && engine_.setTI2ModernReducerTables(&*tables);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-distortion-legacy-rate.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2::distortion_rate_word::loadLegacyTables(input);
                legacyReducersReady_=tables && engine_.setTI2LegacyReducerTables(&*tables);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-distortion-legacy-common.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2::distortion_classic_word::loadLegacyCommonTables(input);
                legacyCommonDistortionReady_=tables && engine_.setTI2LegacyCommonDistortionTables(&*tables);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-distortion-primary.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2::distortion_classic_word::loadPrimaryTables(input);
                primaryDistortionReady_=tables && engine_.setTI2PrimaryDistortionTables(&*tables);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-distortion-spice.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2::distortion_spice_word::loadTables(input);
                spiceDistortionReady_=tables && engine_.setTI2SpiceDistortionTables(&*tables);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-character.bin"),std::ios::binary);
            if(input) {
                const auto resource=virion::ti2::character::loadResources(input);
                characterReady_=resource && resource->bind(engine_);
                analogBoostReady_|=characterReady_ && bool(resource->complete);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-phaser.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2_phaser::loadTables(input);
                if(tables)engine_.setTI2PhaserTables(&*tables);
            }
        }
        {
            std::ifstream input(mpc::contentPath("ti2-equalizer.bin"),std::ios::binary);
            if(input) {
                const auto tables=virion::ti2::equalizer::loadTables(input);
                if(tables && engine_.setTI2EqualizerTables(&*tables))ti2EqualizerTables_=*tables;
            }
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
        // Setup happens at the engine's initial 48 kHz. A Classic or
        // HyperSaw patch can use its tables without the decoded wavetable library.
        if(std::ifstream input(mpc::contentPath("ti2-oscillators.tables"));input) {
            auto tables=std::make_unique<virion::ti2::OscillatorTables>();
            oscillatorsReady_=virion::ti2::loadOscillatorTables(input,*tables) && engine_.setTI2OscillatorTables(*tables);
            if(oscillatorsReady_)oscillatorVisualTables_=std::move(tables);
        }
        if(std::ifstream input(mpc::contentPath("ti2-waves.t2w"));input) {
            auto waves=std::make_unique<virion::ti2::WaveLibrary>();
            if(virion::ti2::loadWaveLibrary(input,*waves) && engine_.setTI2Waves(*waves)) {
                for(unsigned identity=0;identity<nativeWaveAvailable_.size();++identity)
                    nativeWaveAvailable_[identity]=waves->has(identity);
            }
        }
        if(std::ifstream input(mpc::contentPath(virion_native_graph::StoredWavePlots::filename),std::ios::binary);input)
            storedWavePlots_.load(input);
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
    static constexpr unsigned engineGapHealth=1u,voiceStealHealth=2u,releaseReuseHealth=4u,engineOverrunHealth=8u;
    // Both counts drive repaint even when only one of them changes.
    static constexpr unsigned voiceOccupancyStride=1+VirionVoiceWorkers::maxBanks*virion::Engine::maxSynthesisVoices;
    static constexpr bool runtimeSettingsReadout(int index) noexcept {
        return index==kSettingsHealthIndex || index==kSettingsVoiceStealIndex || index==kVoiceLimitIndex ||
            index==kSettingsActiveVoicesIndex || index==kSettingsNoteAllocationIndex || index==kSettingsAudioIssueIndex ||
            index==kSettingsMissedCallbacksIndex || index==kSettingsViewIndex;
    }
    using ControllerValues=std::array<int,15>;
    struct AudioSettings {
        ControllerValues controllers{},pendingControllers{};
        std::array<uint64_t,6> matrixSourceEvents{};
        uint64_t singleProgramLoadEvent=0;
        double bpm=120,width=1;
        int master=kMasterVolumeUnity,patchStatus=0;
        unsigned sourceMask=0;
        uint8_t workers=2;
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
        double provisionRate=48000;
        size_t provisionAttempt=0;
        bool provisionAdaptive=false;
        struct RoutedKey {uint32_t held=0;uint8_t bank=0,banks=0;};
        std::array<RoutedKey,128> keys{};
        uint64_t noteOrder=0;
        size_t nextBank=0,previousNoteBank=0;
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
    void provisionSelectedVoiceBanks() {
        // The dispatcher and this worker own the provisioning source. The
        // render and host callback paths never acquire voiceProvisionMutex_.
        std::lock_guard<std::mutex> lock(voiceProvisionMutex_);
        auto* audio=voiceProvisionAudio_;
        if(!audio || !audio->voices)return;
        auto& pool=*audio->voices;
        const auto requested=renderNoteBudget_.load(std::memory_order_acquire).parallelEligible?
            engineWorkerCountRequested():1;
        if(requested==pool.preparedCount()) {
            audio->provisionAttempt=0;
            return;
        }
        auto configuration=pool.configureBanks();
        pool.retireBanks(requested);
        if(requested<=pool.preparedCount()) {
            audio->provisionAttempt=0;
            return;
        }
        if(requested==audio->provisionAttempt)return;
        audio->provisionAttempt=requested;
        try {
            while(pool.preparedCount()<requested) {
                auto bank=engine_.prepareVoiceBank(audio->provisionRate,audio->provisionAdaptive,
                    sharedUnisonFilterPolicy,virion::Engine::supportsNeonVoiceBatching());
                if(!bank)return;
                pool.addBank(std::move(bank));
            }
        } catch(const std::bad_alloc&) {
            // Keep the active count and all sounding notes if provisioning fails.
        } catch(const std::system_error&) {
            // The host can continue rendering with the existing workers.
        }
    }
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
        if(threadedAudio_) {
            threadedAudio_->noteOrder=0;
            threadedAudio_->previousNoteBank=0;
        }
    }
    void releaseRenderBanks() {
        forEachRenderBank([](virion::Engine& bank){bank.allNotesOff();});
        clearRoutedNotes();
    }
    void noteOnRender(int note,int velocity) {
        if(note<0 || note>127)return;
        if(!threadedAudio_ || !threadedAudio_->parallel) {engine_.noteOn(note,velocity);return;}
        const auto arpMode=engine_.patch().arpeggiator.mode;
        if(arpMode!=virion::ArpMode::off) {
            engine_.holdArpeggiatorKey(note,velocity);
            if(arpMode!=virion::ArpMode::matrix)return;
        }
        noteOnVoiceBank(note,velocity);
    }
    double previousRenderNotePitch() const noexcept {
        const auto* audio=threadedAudio_.get();
        return audio && audio->parallel ?
            audio->voices->bank(audio->previousNoteBank).previousNotePitch() : engine_.previousNotePitch();
    }
    void noteOnVoiceBank(int note,int velocity) {
        auto* audio=threadedAudio_.get();
        auto& key=audio->keys[size_t(note)];
        auto& workers=*audio->voices;
        const auto count=workers.count();
        size_t selected=key.bank;
        // Preserve the preferred bank for retriggers while it has room.
        if(!key.held || workers.bank(selected).activePolyphonicNotes()>=workers.bank(selected).polyphonicNoteLimit()) {
            size_t best=virion::Engine::maxPolyphonicNotes+1;
            selected=count;
            for(size_t offset=0;offset<count;++offset) {
                const size_t i=(audio->nextBank+offset)%count;
                auto& bank=workers.bank(i);
                const auto active=bank.activePolyphonicNotes();
                if(active<best && active<bank.polyphonicNoteLimit()) {
                    best=active;
                    selected=i;
                }
            }
            if(selected==count) {
                std::optional<virion::Engine::BankVoicePriority> victim;
                for(size_t i=0;i<count;++i) {
                    const auto candidate=workers.bank(i).bankVoiceStealPriority();
                    if(candidate && (!victim || candidate->precedes(*victim))) {
                        victim=candidate;
                        selected=i;
                    }
                }
                if(selected==count)return;
            }
            audio->nextBank=(selected+1)%count;
        }
        if(key.held!=std::numeric_limits<uint32_t>::max())++key.held;
        key.bank=uint8_t(selected);
        key.banks|=uint8_t(1u<<selected);
        // All helpers have completed the preceding span. Read the globally
        // newest voice before the target slot can be reused, including a
        // second note at this exact MIDI offset and a partly completed glide.
        const double previousPitch=previousRenderNotePitch();
        workers.bank(selected).noteOnInVoiceBank(note,velocity,++audio->noteOrder,previousPitch);
        audio->previousNoteBank=selected;
    }
    void noteOffRender(int note,int velocity) {
        if(note<0 || note>127)return;
        if(!threadedAudio_ || !threadedAudio_->parallel) {engine_.noteOff(note,velocity);return;}
        const auto arpMode=engine_.patch().arpeggiator.mode;
        if(arpMode!=virion::ArpMode::off) {
            engine_.releaseArpeggiatorKey(note);
            if(arpMode!=virion::ArpMode::matrix)return;
        }
        noteOffVoiceBank(note,velocity);
    }
    void noteOffVoiceBank(int note,int velocity) {
        auto* audio=threadedAudio_.get();
        auto& key=audio->keys[size_t(note)];
        if(!key.held)return;
        auto& workers=*audio->voices;
        size_t selected=key.bank;
        if(key.banks!=(1u<<selected)) {
            std::optional<uint64_t> oldest;
            selected=workers.count();
            for(size_t i=0;i<workers.count();++i)if(key.banks&(1u<<i)) {
                const auto order=workers.bank(i).oldestBankKeyOrder(note);
                if(order && (!oldest || *order<*oldest)) {oldest=order;selected=i;}
            }
        }
        --key.held;
        if(!key.held)key.banks=0;
        if(selected<workers.count())workers.bank(selected).noteOffInVoiceBank(note,velocity);
    }
    void resetRenderState(double width) {
        panicRenderBanks();
        outputRate_.reset();
        width_=width;
        renderTempo_=-1;
        ready_.store(false,std::memory_order_release);
    }
    void publishRenderNoteBudget(bool parallelEligible) {
        const auto* audio=threadedAudio_.get();
        const auto banks=audio && audio->parallel?audio->voices->count():1;
        const auto notes=virion::monophonic(engine_.patch().keyMode)?1:engine_.polyphonicNoteLimit();
        const RenderNoteBudget budget{uint8_t(notes),uint8_t(banks),parallelEligible,adaptivePolyphony_};
        if(renderNoteBudget_.load(std::memory_order_relaxed)!=budget) {
            renderNoteBudget_.store(budget,std::memory_order_release);
            visualDirty_.store(true,std::memory_order_release);
        }
    }
    void applySelectedVoiceBanks(ThreadedAudio& audio,VirionVoiceWorkers::Placement& placement,size_t selected) {
        auto& pool=*audio.voices;
        const bool eligible=ready_.load(std::memory_order_relaxed) && engine_.supportsParallelVoiceBanksWithSharedArpeggiator(true);
        if(!eligible)selected=1;
        std::unique_lock<std::mutex> configuration;
        if(selected!=pool.count())configuration=pool.tryConfigureBanks();
        if(configuration) {
            if(eligible)resizeParallelVoiceBanks(audio,selected);
            else {
                pool.setCount(1);
                audio.parallel=false;
                publishRenderNoteBudget(false);
            }
        }
        placement.update(eligible && audio.parallel ? pool.count() : 1);
    }
    void resizeParallelVoiceBanks(ThreadedAudio& audio,size_t selected) {
        auto& pool=*audio.voices;
        const auto active=pool.count();
        if(selected>pool.preparedCount() || !engine_.arpeggiatorIdle())return;
        // Keep direct-mode held-key bookkeeping and bank note routing intact
        // until every occupied slot and steal fade has finished.
        for(size_t bank=0;bank<active;++bank)
            if(!pool.bank(bank).voiceBankIdle())return;
        const double previousPitch=previousRenderNotePitch();
        for(size_t bank=active;bank<selected;++bank)
            if(!pool.bank(bank).syncIdleVoiceBankFrom(engine_))return;
        engine_.resetVoiceAssignment();
        engine_.seedPreviousNotePitch(previousPitch);
        audio.previousNoteBank=0;
        clearRoutedNotes();
        pool.setCount(selected);
        audio.parallel=selected>1;
        publishRenderNoteBudget(true);
    }
    void applyRenderSettings(const AudioSettings& settings,const virion::Patch* patch,bool reset,double resetWidth) {
        if(reset)resetRenderState(resetWidth);
        if(patch) {
            const bool arpModeChanged=patch->arpeggiator.mode!=engine_.patch().arpeggiator.mode;
            int status=settings.patchStatus;
            bool nextReady=status==0;
            forEachRenderBank([&](virion::Engine& bank) {
                if(status==0 && !(settings.singleProgramLoadEvent!=renderSingleProgramLoadEvent_?
                    bank.loadSingleProgram(*patch,settings.sourceMask):bank.setPatch(*patch,settings.sourceMask)))nextReady=false;
            });
            if(nextReady)renderSingleProgramLoadEvent_=settings.singleProgramLoadEvent;
            if(!nextReady && status==0)status=5;
            resourceStatus_.store(status,std::memory_order_release);
            const bool eligible=nextReady && engine_.supportsParallelVoiceBanksWithSharedArpeggiator(true);
            if(threadedAudio_ && threadedAudio_->voices) {
                auto& audio=*threadedAudio_;
                if(arpModeChanged)clearRoutedNotes();
                const bool parallel=eligible && audio.voices->count()>1;
                if(parallel!=audio.parallel) {
                    // A coupled patch must own one note history. Clear held
                    // routing on transitions and keep the main effects tail.
                    const double previousPitch=previousRenderNotePitch();
                    const bool retiringGlideOwner=audio.parallel && audio.previousNoteBank!=0;
                    releaseRenderBanks();
                    for(size_t i=1;i<audio.voices->count();++i)audio.voices->bank(i).resetVoiceAssignment();
                    if(retiringGlideOwner)engine_.seedPreviousNotePitch(previousPitch);
                    audio.previousNoteBank=0;
                    audio.parallel=parallel;
                }
            }
            if(!nextReady || !ready_.load(std::memory_order_relaxed)) {
                panicRenderBanks();
                for(size_t i=0;i<settings.controllers.size();++i)applySoftController(i,settings.controllers[i],false);
                outputRate_.reset();
            }
            ready_.store(nextReady,std::memory_order_release);
            publishRenderNoteBudget(eligible);
        }
        // A source editor receiver is an event even when its source ID is
        // unchanged. Consume it once on the render owner, after the snapshot
        // and before MIDI, and fan out to the same banks as controller bytes.
        for(size_t row=0;row<settings.matrixSourceEvents.size();++row)
            if(renderMatrixSourceEvents_[row]!=settings.matrixSourceEvents[row]) {
                forEachRenderBank([&](virion::Engine& bank) {
                    bank.assignTIMatrixSource(unsigned(row),bank.patch().tiModulation.slots[row].source);
                });
                renderMatrixSourceEvents_[row]=settings.matrixSourceEvents[row];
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
        if(controller>=0) {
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
            else if(event.isPitchBend()) {
                const int bend=event.pitchBend();
                forEachRenderBank([&](virion::Engine& bank){bank.midiPitchBend(bend/(bend<0?8192.0:8191.0));});
            }
            else if(event.isAllNotesOff()) {
                if(event.controller()==120) {
                    forEachRenderBank([](virion::Engine& bank){bank.allSoundOff();});
                    clearRoutedNotes();
                } else {
                    forEachRenderBank([&](virion::Engine& bank){bank.midiAllNotesOff(event.controllerValue());});
                    clearRoutedNotes();
                }
            } else if(controller>=0)applySoftController(size_t(controller),event.isAftertouch()?event.data[1]:event.controllerValue());
            else if(event.isController())
                forEachRenderBank([&](virion::Engine& bank){bank.midiControllerByte(event.controller(),event.controllerValue());});
        }
        span(position,frames);
        // Sample only at display cadence, on the owner of the synthesis banks.
        if(voiceOccupancyRequested_.load(std::memory_order_relaxed) &&
           voiceOccupancyRequested_.exchange(false,std::memory_order_relaxed)) {
            const auto notes=activeRenderNotes();
            renderVoiceOccupancy_.store(unsigned(notes*(voiceOccupancyStride+engine_.unisonVoicesPerNote())),
                                        std::memory_order_release);
        }
        using Steal=virion::Engine::VoiceSteal;
        auto steal=Steal::none;
        forEachRenderBank([&](virion::Engine& bank){steal=std::max(steal,bank.consumeVoiceStealKind());});
#ifdef VIRION_ADAPTER_TEST
        if(steal!=Steal::none && !direct)threadedAudio_->requestsWithVoiceSteals.fetch_add(1,std::memory_order_relaxed);
#endif
        if(steal!=Steal::none && nativeTabs_)
            audioHealthEvents_.fetch_or(steal==Steal::heldOrSustained?voiceStealHealth:releaseReuseHealth,
                                        std::memory_order_relaxed);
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
        if(first.settings.bpm!=next.settings.bpm || first.settings.playing!=next.settings.playing ||
           first.settings.workers!=next.settings.workers)return false;
        return std::all_of(next.settings.pendingControllers.begin(),next.settings.pendingControllers.end(),
            [](int value){return value<0;});
    }
    void renderThreadedRequest(ThreadedAudio& audio,const AudioRequest* request,size_t queued,
                               float* left,float* right,VirionVoiceWorkers::Placement* placement=nullptr) {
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
            if(placement)applySelectedVoiceBanks(audio,*placement,request->settings.workers);
            if(audio.callbackRescue && (request->updatePatch || request->reset)) {
                const auto& patch=engine_.patch();
                audio.rescuePatch.store(ready_.load(std::memory_order_acquire) &&
                    patch.oscillator1==virion::Waveform::sine && patch.oscillator2==virion::Waveform::sine &&
                    patch.oscillator3Level==0 && !patch.tiModulation.enabled && !virion::usesTIMatrix(patch) &&
                    patch.filter1Mode==virion::FilterMode::bypass && patch.filter2Mode==virion::FilterMode::bypass &&
                    patch.arpeggiator.mode==virion::ArpMode::off &&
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
        std::optional<VirionVoiceWorkers::Placement> placement;
        if(audio.voices)placement.emplace(*audio.voices);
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
                if(request)renderThreadedRequest(audio,request,queued,left.data(),right.data(),
                                                 placement ? &*placement : nullptr);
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
        callbackMissingAudio_|=missing!=0;
        if(missing && nativeTabs_)audioHealthEvents_.fetch_or(engineGapHealth,std::memory_order_relaxed);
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
        if(audio.renderOwned.test_and_set(std::memory_order_acquire))return false;
        bool rescued=false;
        if(!audio.parallel && audio.rescuePatch.load(std::memory_order_acquire) &&
           audio.renderedFrames.load(std::memory_order_acquire)==previousPublication) {
            const auto* request=audio.requests.tryPeek();
            if(request && request->start>=oldest && request->frames>0 && request->frames<=32 &&
               !request->reset && !request->updatePatch && engine_.polyphonicNoteLimit()<=16 &&
               // Keep channel-mode note cleanup on the ordinary request path.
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
    void processThreadedAudio(mpc::ProcessContext& ctx,ThreadedAudio& audio,uint64_t controllerGeneration) {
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
                } else if(begin==0 && !choiceCommandGate_.test_and_set(std::memory_order_acquire)) {
                    // Audio-only overflow leaves voices intact. Retry controller
                    // edits unless a newer edit or preset replacement won.
                    if(!choiceRestoreInProgress() && controllerGeneration==uiBindingGeneration_.load(std::memory_order_acquire)) {
                        for(size_t i=0;i<softControllerPending_.size();++i) {
                            const int value=audioSettings_.pendingControllers[i];
                            int empty=-1;
                            if(value>=0)
                                softControllerPending_[i].compare_exchange_strong(empty,value,std::memory_order_relaxed);
                        }
                    }
                    choiceCommandGate_.clear(std::memory_order_release);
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
    void renderBanksWithArp(VirionVoiceWorkers& pool,float* left,float* right,size_t frames) {
        // Read the same Arp value in every bank from the sample it changes.
        const bool trackMatrix=engine_.patch().arpeggiator.mode==virion::ArpMode::matrix ||
            engine_.usesArpeggiatorSource();
        const bool feedback=engine_.hasArpeggiatorFeedback();
        double arpMatrix=trackMatrix?engine_.arpeggiatorMatrixValue():0.0;
        size_t position=0;
        bool phaseAdvanced=false;
        const auto renderBefore=[&](size_t frame) {
            if(frame==position)return;
            pool.render(left+position,right+position,frame-position,true,phaseAdvanced,arpMatrix);
            position=frame;
            phaseAdvanced=false;
        };
        for(size_t frame=0;frame<frames;++frame) {
            engine_.tickBankArpeggiator([&](bool on,int note,int velocity) {
                renderBefore(frame);
                if(!phaseAdvanced) {
                    pool.advanceFreePhaseForArpEvent();
                    phaseAdvanced=true;
                }
                if(on)noteOnVoiceBank(note,velocity);
                else noteOffVoiceBank(note,velocity);
            },[&] {
                // The clock is about to read its targets. Finish earlier
                // samples so their latest voice offsets are available now.
                if(feedback)renderBefore(frame);
            });
            if(trackMatrix) {
                const double next=engine_.arpeggiatorMatrixValue();
                if(next!=arpMatrix) {
                    renderBefore(frame);
                    arpMatrix=next;
                }
            }
        }
        renderBefore(frames);
    }
    void renderAudioSpan(float* l,float* r,int begin,int end,double target,int masterSetting) {
        if(end<=begin)return;
        if(!ready_){std::fill(l+begin,l+end,0);std::fill(r+begin,r+end,0);return;}
        outputRate_.render(l+begin,r+begin,size_t(end-begin),[&](float* left,float* right,size_t count) {
            if(threadedAudio_ && threadedAudio_->parallel) {
                auto& pool=*threadedAudio_->voices;
                if(engine_.patch().arpeggiator.mode!=virion::ArpMode::off)
                    renderBanksWithArp(pool,left,right,count);
                else pool.render(left,right,count);
            }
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
    std::optional<virion::ti2::equalizer::Tables> ti2EqualizerTables_;
    VirionPresetLibrary presetLibrary_;
    std::vector<uint8_t> presetState_,projectState_;
    std::array<int,3> sourceTypes_{},sourceShapes_{},sourceModes_{};
    std::array<std::atomic<uint32_t>,3> sourceCache_{};
    std::array<std::atomic<bool>,3> pendingWavetableSelection_{},pendingWavetableChoice_{},pendingNativeWavetableControl_{},pendingSourceType_{},pendingClassicShape_{},pendingClassicWidth_{},pendingClassicDual_{};
    std::array<std::atomic<int>,3> pendingOscillatorType_{};
    std::array<std::atomic<bool>,3> restoredOscillatorType_{},restoredSourceType_{};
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
    std::atomic<unsigned> pairedControlEditSequence_{0};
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
    std::atomic<int> pendingBrowserRequest_{-1},pendingBrowserReplay_{-1},pendingBrowserDelta_{0},pendingBrowserSteps_{0};
    std::atomic<int> committedProgram_{0};
    std::atomic<bool> loadingBrowser_{false},browserDisplayDirty_{false};
    int browserCategory_=0,browserPage_=0;
    VirionPresetSearch presetSearch_;
    std::shared_ptr<VirionPresetFavorites> presetFavorites_;
    uint32_t categoryBuiltinMask_=3u;
    std::array<std::atomic<uint64_t>,(VirionPresetLibrary::maxPresets+63)/64> pendingFavoriteToggles_{};
    std::atomic<bool> favoriteTogglesPending_{false};
    // Store the displayed program plus one, or zero for an empty/unstarred row.
    std::array<std::atomic<int>,kBrowserRowCategories.size()> favoriteBrowserRows_{};
    uint64_t favoritesRevision_=~uint64_t(0);
    std::atomic<bool> browserSearchActive_{false},browserSearchReset_{false};
    std::atomic<unsigned> browserViewRevision_{0};
    unsigned publishedBrowserRevision_=0;
    std::array<unsigned,browserCategoryMaxItem> browserCategoryItems_{};
    size_t browserCategoryCount_=0,browserCategoryTop_=0,browserCategoryFocus_=0;
    unsigned browserCategoryPickerSession_=0,browserCategoryLabelVersion_=0;
    std::atomic<unsigned> browserCategoryPickerEpoch_{1};
    std::atomic_flag browserCategoryPickerProducer_=ATOMIC_FLAG_INIT;
    dsp_lab::rt::SpscQueue<BrowserCategoryEvent,64> browserCategoryPickerEvents_;
    std::array<std::atomic<unsigned>,browserCategoryListRows> deliveredCategoryRows_{};
    // Touch sends a positive preset ID plus one; the wheel sends a negative
    // result position minus one. Zero means no pending navigation.
    std::atomic<int> pendingBrowserNavigation_{0},browserSelectedProgram_{-1};
    std::atomic<bool> pendingBrowserConfirmation_{false},browserSelectionReset_{true},revealActivePresetOnOpen_{false};
    std::atomic<bool> preserveBrowserFilterOnOpen_{false};
    static constexpr int presetCategorySlot(int index) {
        for(size_t slot=0;slot<kPresetCategoryEditorSlots.size();++slot)
            if(index==kPresetCategoryEditorSlots[slot])return int(slot);
        return -1;
    }
    unsigned currentPresetCategory(size_t slot) const {
        const int program=currentProgram();
        if(program<0 || program>=presetCount())return 0;
        const unsigned code=presetLibrary_.entries[size_t(program)].categories[slot];
        return code<VirionPresetLibrary::categoryNames.size()?code:0;
    }
    static constexpr bool retiredCategoryEditorParameter(int index) {
        return (index>=kPresetCategoryEditorCommand && index<=kPresetCategoryEditorRows.back()) ||
               (index>=kPresetCategoryEditorCursor && index<=kPresetCategoryEditorCount);
    }
    static int browserCategoryRow(int index) noexcept {
        return index>=kBrowserRowCategories.front() && index<=kBrowserRowCategories.back()?
            index-kBrowserRowCategories.front():-1;
    }
    static_assert([] {
        if(kBrowserRowCategories.size()!=VirionPresetSearch::visibleRows)return false;
        for(size_t row=0;row<VirionPresetSearch::visibleRows;++row)
            if(kBrowserRows[row]!=kBrowserRows.front()+int(row) ||
               kBrowserRowCategories[row]!=kBrowserRowCategories.front()+int(row))return false;
        return true;
    }(),"Visible browser rows must have contiguous canonical parameter IDs");
    std::array<int,VirionPresetSearch::visibleRows> pendingBrowserRows_{{-1,-1,-1,-1,-1,-1,-1}};
    virion::WavetableLibrary waves_;
    virion::ClassicWaveLibrary classic_;
    virion_native_graph::StoredWavePlots storedWavePlots_;
    std::unique_ptr<const virion::ti2::OscillatorTables> oscillatorVisualTables_;
    virion::ti2::EnvelopeTables envelopeVisualTables_{};
    virion::ArpPatternLibrary arp_;
    virion::Engine engine_{48000,virion::Engine::VoiceLimit::perBank};
    virion::NativeOutputRate outputRate_;
    bool oscillatorsReady_=false,denseTablePaths_=false,factoryPresetFiles_=false,scopePaths_=false,editorPaths_=false;
    static int softNameEditorSlot(int index) {
        for(int slot=0;slot<3;++slot)if(kSoftKnobNameEditors[size_t(slot)]==index)return slot;
        return -1;
    }
    static int softNameWordSlot(int index) {
        for(int slot=0;slot<3;++slot) {
            const auto& bytes=kSoftKnobNameWords[size_t(slot)];
            if(index>=bytes.front() && index<=bytes.back())return slot;
        }
        return -1;
    }
    std::array<std::string,3> softCaptionCache_{};
    std::array<unsigned,3> softCaptionBase_{},softCaptionSequence_{};
    std::mutex softNameDraftMutex_;
    std::array<unsigned char,33> softNameDraft_{};
    size_t softNameDraftLength_=0;
    int softNameDraftSlot_=0;
    bool softNameDraftEdited_=false;
    unsigned softNameDraftSerial_=0;
    std::atomic<unsigned> softNameDraftRevision_{0};
    VirionSoftDestinationPicker softDestinationPicker_;
    VirionMatrixChoiceSearch matrixChoiceSearch_;
    std::array<std::atomic<unsigned>,VirionMatrixChoiceSearch::visibleRows> matrixSearchRowsDelivered_{};
    std::array<std::atomic<unsigned>,VirionSoftDestinationPicker::rowCount> softDestinationRowsDelivered_{};
    std::mutex softDestinationTextMutex_;
    std::array<char,VirionSoftDestinationPicker::maxQuery+1> softDestinationText_{};
    bool searchingMatrixSources_=false;
    unsigned softDestinationTextRevision_=0;
    static constexpr int softDestinationPickerRow(int index) {
        return index>=kSoftDestinationPickerRows.front() && index<=kSoftDestinationPickerRows.back()?
            index-kSoftDestinationPickerRows.front():-1;
    }
    static bool scopePathParameter(int index) {
        // The first 96 reference slots are idle only in the dense-table
        // profile. They never overlap its focus-depth or live surface data.
        for(const auto& source:kNativeTableParameters)
            if(index>=source[0] && index<source[0]+virion_scope_paths::intervals)return true;
        return false;
    }
    static std::pair<int,size_t> editorPathAddress(int index) {
        for(int osc=0;osc<2;++osc) {
            const int offset=index-kNativeTableParameters[size_t(osc)][0];
            if(offset>=0 && size_t(offset)<virion_editor_plot::filterBankSelector)return {osc,size_t(offset)};
        }
        return {-1,0};
    }
    bool allPlotPaths_=false;
    std::array<std::atomic<uint32_t>,kEnvelopePlotBindings.size()> envelopePlotRevisions_{};
    std::array<std::atomic<uint64_t>,virion_plot_paths::storageCount> allPlotPathData_{};
    std::array<std::array<std::atomic<uint64_t>,virion_editor_plot::filterBankSelector>,2> editorPathData_{};
    std::array<std::atomic<uint64_t>,virion_adaptive_plot::carrierCount> adaptivePlotData_{};
    bool adaptivePlots_=false;
    bool adaptiveOscillatorPaths_=false;
    static_assert(virion_scope_paths::levels==virion_native_graph::levels);
    static_assert(virion_scope_paths::intervals<=virion_native_graph::tableFocusDepth);
    static_assert([] {
        for(const auto& source:kNativeTableParameters)
            for(int point=0;point<virion_scope_paths::intervals;++point)
                if(source[size_t(point)]!=source[0]+point)return false;
        return true;
    }(),"OSC Path transport requires contiguous idle reference slots");
    std::array<bool,100> nativeWaveAvailable_{};
    std::array<float,kParamCount> last_{},snapshot_{},normalized_{};
    std::unique_ptr<ThreadedAudio> threadedAudio_;
    std::mutex voiceProvisionMutex_;
    ThreadedAudio* voiceProvisionAudio_=nullptr;
    AudioSettings audioSettings_{};
    std::array<std::atomic<uint64_t>,6> tiMatrixSourceEvents_{};
    std::array<uint64_t,6> renderMatrixSourceEvents_{};
    std::atomic<uint64_t> singleProgramLoadEvents_{0};
    uint64_t renderSingleProgramLoadEvent_=0;
    virion::Patch audioPatch_{};
    bool audioPatchPending_=false,audioPatchKnown_=false,audioResetPending_=false,adaptivePolyphony_=false;
    bool hostAudioResumed_=false,resumedEngineThread_=false,preparingHostAudio_=false;
    int resumedBlockSize_=0;
    double resetWidth_=1,renderTempo_=-1,width_=1,widthDecay_=0,hostRate_=48000;
    double masterGain_=1,masterTarget_=1;
    int masterSetting_=kMasterVolumeUnity;
    std::atomic<bool> ready_{false};
    static_assert(std::atomic<unsigned>::is_always_lock_free,"audio health events must remain lock-free");
    std::atomic<unsigned> audioHealthEvents_{0};
    // The serialized host audio callback is the only writer. Presets, audio
    // restarts and project restores do not reset this per-instance counter.
    std::atomic<uint32_t> missedCallbacks_{0},publishedMissedCallbacks_{0};
    static_assert(std::atomic<uint32_t>::is_always_lock_free,"callback counter must remain lock-free");
    bool callbackMissingAudio_=false;
#ifdef VIRION_ADAPTER_TEST
    std::optional<std::chrono::duration<double>> hostCallbackDurationForTest_;
#endif
    std::atomic<unsigned> renderVoiceOccupancy_{0};
    std::atomic<bool> voiceOccupancyRequested_{false};
    struct RenderNoteBudget {
        uint8_t notesPerBank=virion::Engine::maxPolyphonicNotes,banks=1;
        bool parallelEligible=false,adaptive=true;
        bool operator!=(const RenderNoteBudget& other) const noexcept {
            return notesPerBank!=other.notesPerBank || banks!=other.banks ||
                parallelEligible!=other.parallelEligible || adaptive!=other.adaptive;
        }
    };
    static_assert(std::atomic<RenderNoteBudget>::is_always_lock_free,"voice budget must remain lock-free");
    std::atomic<RenderNoteBudget> renderNoteBudget_{RenderNoteBudget{}};
    struct UsableNotesReadout {
        uint8_t notes=virion::Engine::maxPolyphonicNotes,voices=virion::Engine::synthesisVoiceBudget;
        uint8_t nextNotes=virion::Engine::maxPolyphonicNotes,nextVoices=virion::Engine::synthesisVoiceBudget;
        bool operator!=(const UsableNotesReadout& other) const noexcept {
            return notes!=other.notes || voices!=other.voices || nextNotes!=other.nextNotes || nextVoices!=other.nextVoices;
        }
    };
    static_assert(std::atomic<UsableNotesReadout>::is_always_lock_free,"Settings readout must remain lock-free");
    std::atomic<UsableNotesReadout> usableNoteReadout_{UsableNotesReadout{}};
    std::atomic<bool> voiceBankBlockSupported_{false};
    bool wasPlaying_=false;
    bool analogBoostWordReady_=false;
    bool characterReady_=false;
    bool commonDistortionReady_=false;
    bool modernReducersReady_=false;
    bool legacyReducersReady_=false;
    bool legacyCommonDistortionReady_=false;
    bool primaryDistortionReady_=false;
    bool spiceDistortionReady_=false;
    bool filtersReady_=false,wavesReady_=false,classicReady_=false,arpReady_=false,envelopeReady_=false,analogBoostReady_=false;
    inline static constexpr auto kFactoryTransientParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:kVisualBank0)result[size_t(index)]=true;
        for(const int index:kVisualBank1)result[size_t(index)]=true;
        for(const int index:kScopeWindowParameters)result[size_t(index)]=true;
        for(const int index:kNativeCurveEndParameters)result[size_t(index)]=true;
        for(int point=0;point<kEQResponseParameterCount;++point)
            result[size_t(kFirstEQResponseParameter+point)]=true;
        for(int segment=0;segment<kEQPathParameterCount;++segment)
            result[size_t(kFirstEQPathParameter+segment)]=true;
        for(const auto& binding:kEnvelopeFadeBindings)result[size_t(binding.level)]=true;
        for(const auto& binding:kEnvelopePlotBindings)
            for(int path=0;path<kEnvelopePathsPerView;++path)result[size_t(binding.first+path)]=true;
        result[kVisualFrameIndex]=true;result[kNativeCurveTimeIndex]=true;
        result[kSettingsHealthIndex]=true;
        result[kSettingsAudioIssueIndex]=true;
        result[kSettingsMissedCallbacksIndex]=true;
        result[kSettingsVoiceStealIndex]=true;
        result[kSettingsActiveVoicesIndex]=true;
        result[kSettingsNoteAllocationIndex]=true;
        result[kSettingsViewIndex]=true;
        for(const int index:kFilterResponseParameters)result[size_t(index)]=true;
        result[kVoiceLimitIndex]=true;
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
        for(const auto& binding:kFilterEnvelopeAmountBindings)result[size_t(binding.knob)]=true;
        for(const int index:kUIGraphRequestParameters)result[size_t(index)]=true;
        for(const auto& binding:kSharedKnobs)for(const int index:{binding.knob,binding.caption,binding.readout})
            if(index>=0)result[size_t(index)]=true;
        for(const auto& binding:kLfoWaveBindings)result[size_t(binding.editor)]=true;
        // The browser derives these outputs from its current page and library.
        for(const int index:kBrowserRows)result[size_t(index)]=true;
        for(const int index:kBrowserRowCategories)result[size_t(index)]=true;
        result[kBrowserCurrentCategoriesIndex]=true;
        for(const int index:kBrowserCategoryRows)result[size_t(index)]=true;
        for(const int index:kBrowserCategoryCheckedRows)result[size_t(index)]=true;
        for(const int index:kLegacyBrowserCategorySelected)result[size_t(index)]=true;
        for(const int index:{kBrowserCategoryCursorIndex,kBrowserCategoryScrollIndex,kBrowserCategoryConfirmIndex,
                             kBrowserCategorySelectIndex,kBrowserCategoryCursorRowIndex})result[size_t(index)]=true;
        for(const int index:kBrowserSelectRows)result[size_t(index)]=true;
        for(const int index:{kBrowserCursorIndex,kBrowserConfirmIndex,kBrowserDragIndex,kBrowserSelectionRowIndex})
            result[size_t(index)]=true;
        result[kBrowserFavoriteIndex]=true;
        result[kBrowserCountIndex]=true;result[kBrowserStatusIndex]=true;
        result[kBrowserCommandIndex]=true;
        result[kBrowserSearchCommandIndex]=true;result[kBrowserSearchTextIndex]=true;
        result[kSoftKnobNameCommandIndex]=true;result[kSoftKnobNameDraftIndex]=true;
        for(int index=kSoftDestinationPickerCommand;index<=kSoftDestinationPickerMode;++index)
            result[size_t(index)]=true;
        for(int index=kSoftDestinationPickerCursor;index<=kSoftDestinationPickerCount;++index)
            result[size_t(index)]=true;
        for(int index=kPresetCategoryEditorCommand;index<=kPresetCategoryEditorRows.back();++index)
            result[size_t(index)]=true;
        for(int index=kPresetCategoryEditorCursor;index<=kPresetCategoryEditorCount;++index)
            result[size_t(index)]=true;
        result[kBrowserSearchOpenIndex]=true;
        result[kBrowserCategoryCommandIndex]=true;result[kBrowserCategorySummaryIndex]=true;
        result[kBrowserCategoriesOpenIndex]=true;
        for(const int index:{kSharedChoiceOpen,kSharedChoiceCursor,kSharedChoiceCommand,
                             kSharedChoiceConfirm,kSharedChoicePage,kSharedChoiceTitle,kSharedChoiceCount,kMatrixNativeView})
            result[size_t(index)]=true;
        for(const int index:kSharedChoiceRows)result[size_t(index)]=true;
        for(const int index:kMatrixQLinks)result[size_t(index)]=true;
        result[kTIMatrixOptionPick]=true;
        result[kTIMatrixClearCommand]=result[kTIMatrixClearPending]=true;
        for(const int index:kTIMatrixOptionRows)result[size_t(index)]=true;
        for(const auto& controls:kMatrixChoiceControls) {
            result[size_t(controls.cursor)]=true;result[size_t(controls.page)]=true;
        }
        for(int index=0;index<kParamCount;++index)
            if(isRetiredLegacyModulationParameter(index) ||
               virion_ti_matrix::addresses[size_t(index)].field!=virion_ti_matrix::Field::none)
                result[size_t(index)]=true;
        for(size_t panel=0;panel<kChoicePanelBindings.size();++panel)if(kMatrixChoiceGroup[panel]>=0) {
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
        result[kOscillator3ModeIndex]=true;
        for(const int index:kOscillatorCommonEditorParameters)result[size_t(index)]=true;
        for(const auto& binding:kLfoWaveBindings)result[size_t(binding.editor)]=true;
        for(const int index:kMatrixQLinkTargets)result[size_t(index)]=true;
        return result;
    }();
    std::array<std::atomic<bool>,kParamCount> pendingHostUpdates_{};
    std::atomic<bool> pendingHostUpdatesAny_{false},browserRowsDirty_{false};
    std::atomic<uint64_t> uiBindingGeneration_{1};
    struct SoftDialPublication {
        bool matches(uint64_t currentGeneration,int currentTarget)const {
            return generation.load(std::memory_order_acquire)==currentGeneration &&
                   target.load(std::memory_order_relaxed)==currentTarget;
        }
        std::atomic<uint64_t> generation{0};
        std::atomic<int> target{virion_ti_soft::unavailable};
        std::atomic<float> normal{std::numeric_limits<float>::quiet_NaN()};
    };
    std::array<SoftDialPublication,virion_ti_soft::count> softDialPublication_{};
    std::array<std::atomic<int>,15> softControllers_{},softControllerPending_{};
    std::array<std::atomic<uint64_t>,16> proxyMirrorGeneration_{};
    std::array<std::atomic<int>,16> proxyMirrorTarget_{};
    inline static constexpr auto kSharedKnobSlots=[] {
        std::array<int,kParamCount> result{};
        for(auto& slot:result)slot=-1;
        for(size_t slot=0;slot<kSharedKnobs.size();++slot) {
            const auto& binding=kSharedKnobs[slot];
            for(const int index:{binding.knob,binding.caption,binding.readout})if(index>=0)result[size_t(index)]=int(slot);
        }
        return result;
    }();
    inline static constexpr auto kSharedKnobInputs=[] {
        std::array<bool,kParamCount> result{};
        for(const auto& binding:kSharedKnobs) {
            result[size_t(binding.selector)]=true;
            if(binding.requireZero>=0)result[size_t(binding.requireZero)]=true;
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
        result[kOscillator3ModeIndex]=true;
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
    std::atomic<int> resourceStatus_{0};
    int reportedResourceStatus_=0;
    std::array<float,virion_native_graph::pointCount> visualBuffer_{};
    std::array<std::array<float,virion_native_graph::nativeFilterPreviewPoints.size()>,2> filterPreviewValues_{};
    struct FilterVisualCache {
        virion_native_graph::Inputs key{};
        std::array<double,virion_visual::filterPoints+1> values{};
        std::array<bool,virion_visual::filterPoints+1> present{};
        std::optional<virion_visual::filter_plot::Response> response;
        int responseIndex=0;
        bool valid=false,measured=false,previewReady=false;
    };
    // Display-worker ownership only; no audio state or serialized data.
    std::array<FilterVisualCache,2> filterVisualCache_{};
    virion_visual::filter_plot::Axis filterPlotAxis_;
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
    std::atomic<std::chrono::steady_clock::time_point> plotFocusUntil_{std::chrono::steady_clock::time_point{}};
    std::atomic<int> visualTransferState_{0};
#ifdef VIRION_ADAPTER_TEST
    std::atomic<uint64_t> hostUpdateScanCount_{0},browserRefreshCount_{0},visualWorkerTicks_{0};
    std::atomic<bool> deferHostUpdatesForTest_{false};
    std::atomic<int> nextHostUpdateIndexForTest_{-1};
    std::atomic<uint64_t> visualComputeCount_{0};
    std::array<std::atomic<uint64_t>,2> visualFilterEvaluations_{};
    std::array<std::atomic<uint64_t>,2> visualFilterConfigurations_{};
    void (*parameterObserver_)(int)=nullptr;
#endif
    std::atomic<bool> stopVisuals_{false},visualDirty_{true};
    std::atomic<double> visualRate_{48000};
    std::array<std::atomic<uint64_t>,virion_visual::eqPathCount> eqPaths_{};
    std::vector<int> canonicalHostParameters_,projectedHostParameters_;
    std::vector<std::string> hostParameterNames_;
    std::atomic<int> matrixChoiceOwner_{-1},sharedChoiceOwner_{-1};
    bool hostProjectionValid_=true;
    bool groupedHostParameters_=false;
    std::array<bool,kMatrixChoiceControls.size()> sharedMatrixChoices_{};
    std::atomic<unsigned> tiMatrixEditSequence_{0};
    std::atomic<bool> tiMatrixReadbacksDirty_{false};
    std::atomic<std::thread::id> stateRestoreThread_{};
    bool savedSharedChoiceOpen_=false;
    int savedSharedChoiceOwner_=-1,savedSharedChoiceCursor_=0,savedSharedChoiceRow_=0;
    const bool nativeTabs_;
    const bool automaticGraphs_;
    std::thread visualThread_;
};

// Virion handles preset selection and scopes bulk restores while the SDK
// performs scalar state restoration. Program chunks omit project-only gain.
static VstIntPtr virionDispatcher(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr value,void* ptr,float opt) {
    const int hostIndex=index;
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
        if(Virion::envelopePathSlot(index)>=0)return 0;
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        if(plugin.param(index).id=="filterBalance") {
            const auto* text=static_cast<const char*>(ptr);
            if(!text)return 0;
            char* end=nullptr;
            const double balance=std::strtod(text,&end);
            if(end==text || !std::isfinite(balance))return 0;
            if(std::strcmp(end,"%")==0 && balance>=0 && balance<=100) {
                plugin.set(index,float(balance));
                return 1;
            }
            if(*end || balance< -64 || balance>63 || std::trunc(balance)!=balance)return 0;
            plugin.setNormalised(index,float((balance+64)/127.0));
            return 1;
        }
        const auto name=plugin.setSoftKnobNameText(index,static_cast<const char*>(ptr));
        if(name>=0)return name;
        if(index==kSoftKnobNameCommandIndex || index==kSoftKnobNameDraftIndex ||
           Virion::softDestinationPickerParameter(index))return 0;
        if(index==kMasterVolumeIndex)return plugin.setMasterVolumeText(static_cast<const char*>(ptr));
        const auto arp=plugin.setArpVelocityKnobText(index,static_cast<const char*>(ptr));
        if(arp>=0)return arp;
        const auto envelope=plugin.setFilterEnvelopeAmountText(index,static_cast<const char*>(ptr));
        if(envelope>=0)return envelope;
        const auto soft=plugin.setSoftKnobText(index,static_cast<const char*>(ptr));
        if(soft>=0)return soft;
        const auto handled=plugin.setSharedKnobText(index,static_cast<const char*>(ptr));
        if(handled>=0)return handled;
    }
    if(effect && effect->object && opcode==effGetParamName && ptr) {
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        if(plugin.isNativePageQLink(index)) {
            mpc::copyString(static_cast<char*>(ptr),32,plugin.nativePageQLinkName(index));return 0;
        }
        if(const char* name=plugin.orderedHostParameterName(hostIndex)) {
            mpc::copyString(static_cast<char*>(ptr),32,name);return 0;
        }
        std::string name;
        if(plugin.sharedKnobName(index,name) || plugin.softKnobName(index,name)) {
            mpc::copyString(static_cast<char*>(ptr),32,name.c_str());return 0;
        }
    }
    if(effect && effect->object && opcode==effGetParameterProperties) {
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        const bool pageLink=plugin.isNativePageQLink(index);
        const int target=pageLink?plugin.nativePageQLinkTarget(index):plugin.uiQLinkTarget(int(index));
        const int parameter=target>=0?target:index;
        const auto result=mpc::detail::dispatcher(effect,opcode,parameter,value,ptr,opt);
        if(result && ptr) {
            auto& properties=*static_cast<VstParameterProperties*>(ptr);
            if(pageLink) {
                const char* name=plugin.nativePageQLinkName(index);
                mpc::copyString(properties.label,sizeof(properties.label),name);
                mpc::copyString(properties.shortLabel,sizeof(properties.shortLabel),name);
                return result;
            }
            const int soft=virion_ti_soft::forHandle(index);
            std::string name;
            const bool softKnob=plugin.softKnobName(index,name);
            if(softKnob) {
                mpc::copyString(properties.label,sizeof(properties.label),name.c_str());
                mpc::copyString(properties.shortLabel,sizeof(properties.shortLabel),virion_ti_soft::hostShortNames[size_t(soft)]);
            }
            if(const char* ordered=plugin.orderedHostParameterName(hostIndex)) {
                mpc::copyString(properties.label,sizeof(properties.label),ordered);
                const char* separator=std::strstr(ordered," / ");
                const char* shortName=separator?separator+3:ordered;
                if(softKnob)shortName=virion_ti_soft::hostShortNames[size_t(soft)];
                mpc::copyString(properties.shortLabel,sizeof(properties.shortLabel),shortName);
            } else if(const char* hostName=softKnob?nullptr:mpcParameterNameOverride(parameter)) {
                mpc::copyString(properties.label,sizeof(properties.label),hostName);
                mpc::copyString(properties.shortLabel,sizeof(properties.shortLabel),hostName);
            }
        }
        return result;
    }
    if(effect && effect->object && (opcode==effGetParamName || opcode==effGetParamDisplay || opcode==effGetParamLabel)) {
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        if(plugin.isNativePageQLink(index)) {
            const int target=plugin.nativePageQLinkTarget(index);
            if(target>=0)return mpc::detail::dispatcher(effect,opcode,target,value,ptr,opt);
            if(ptr)*static_cast<char*>(ptr)='\0';
            return 0;
        }
        const int target=plugin.uiQLinkTarget(int(index));
        if(ptr && opcode==effGetParamName) {
            if(const char* name=mpcParameterNameOverride(target>=0?target:index)) {
                mpc::copyString(static_cast<char*>(ptr),32,name);
                return 0;
            }
        }
        if(target>=0)return mpc::detail::dispatcher(effect,opcode,target,value,ptr,opt);
    }
    if(effect && effect->object) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        switch(opcode) {
            case effMainsChanged:
                if(value)plugin.resumeAudio();
                else plugin.suspendHostAudio();
                return 0;
            case effStartProcess:
                plugin.startHostAudio();
                return 0;
            case effSetSampleRate:
                plugin.configureHostAudio(double(opt),plugin.maxBlockSize());
                return 0;
            case effSetBlockSize:
                plugin.configureHostAudio(plugin.sampleRate(),int(value));
                return 0;
            default:break;
        }
    }
    if(opcode==effSetProgram && effect && effect->object) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        // A host can select program zero when opening or restoring the
        // plug-in. In the file profile this is an ABI placeholder.
        if(!plugin.usesFactoryPresetFiles())plugin.setProgram(plugin.presetProgramAtHostSlot(int(value)));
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
        const int program=plugin.presetProgramAtHostSlot(index);
        if(program<0 || !ptr)return 0;
        mpc::copyString(static_cast<char*>(ptr),kVstMaxProgNameLen+1,plugin.programName(program));
        return 1;
    }
    if((opcode==effGetProgram || opcode==effGetProgramName) && effect && effect->object) {
        const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        const int program=plugin.currentProgram();
        if(opcode==effGetProgram)return plugin.usesFactoryPresetFiles()?0:plugin.presetHostSlot(program);
        if(ptr) {
            if(plugin.usesFactoryPresetFiles())
                mpc::copyString(static_cast<char*>(ptr),kVstMaxProgNameLen+1,plugin.filePresetTitle(program).c_str());
            else mpc::copyString(static_cast<char*>(ptr),kVstMaxProgNameLen+1,plugin.programName(program));
        }
        return 0;
    }
    if(effect && effect->object && opcode==effGetChunk && ptr) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        const auto& chunk=index!=0?plugin.savePresetState():plugin.internalSaveState();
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
    if(index<0 || plugin->ignoreTIControlEcho(index) || plugin->ignoreFilterEnvelopeEcho(index))return;
    if(index==kBrowserScrollIndex || index==kBrowserCategoryScrollIndex)
        value=1.f-value;
    if(!plugin->setBrowserProgramFromHost(index,value) &&
       !plugin->handleNativeGraphParameter(index,value) && !plugin->setArpVelocityKnob(index,value) &&
       !plugin->setMatrixQLink(index,value) && !plugin->setFilterModeQLink(index,value) &&
       !plugin->setFilterEnvelopeAmount(index,value) && !plugin->setEnvelopeSlopeFromHost(index,value) &&
       !plugin->setSoftKnob(index,value) && !plugin->setSharedKnob(index,value))
        mpc::detail::setParameter(effect,index,value);
}
static float virionGetParameter(AEffect* effect,VstInt32 index) {
    const auto* plugin=effect?static_cast<Virion*>(mpc::detail::self(effect)):nullptr;
    return plugin?plugin->hostParameterValue(plugin->canonicalHostParameter(index)):0.f;
}
static void virionProcessReplacing(AEffect* effect,float** inputs,float** outputs,VstInt32 frames) {
    auto* plugin=effect?static_cast<Virion*>(mpc::detail::self(effect)):nullptr;
    if(plugin && frames>0)plugin->processHostAudio(inputs,outputs,int(frames));
}
[[maybe_unused]] static AEffect* createVirionEffect(audioMasterCallback host) {
    auto* effect=createVirionSdkEffect(host);
    if(!effect)return nullptr;
    const auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
    const int count=plugin.publishedParameterCount();
    if(count<0){mpc::detail::dispatcher(effect,effClose,0,0,nullptr,0);return nullptr;}
    effect->numParams=count;
    effect->dispatcher=&virionDispatcher;effect->setParameter=&virionSetParameter;effect->getParameter=&virionGetParameter;
    effect->processReplacing=&virionProcessReplacing;
    return effect;
}
#ifndef VIRION_ADAPTER_TEST
extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host) {return createVirionEffect(host);}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) {return VSTPluginMain(host);}
#endif
#endif
