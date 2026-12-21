// Native synth -> official MPC / Open MPC VST2 host adapter.
// Voice oscillators -> filters -> envelopes -> effects -> stereo width.
// All serializable native fields are directly bound by Parameters.hpp.
#include "mpc_plugin.h"
#include "../../../include/virion/engine.hpp"
#include "../../../include/virion/native_output_rate.hpp"
#include "../../../include/virion/presets.hpp"
#include "../../../include/virion/virus_import.hpp"
#include "Parameters.hpp"
#include "Visuals.hpp"
#include "RuntimeGraphPaths.hpp"
#include "FilterControls.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <fstream>
#include <limits>
#include <memory>
#include <thread>
#include <chrono>
#include "PresetLibrary.hpp"

class Virion final : public mpc::Plugin {
public:
    static mpc::PluginInfo makeInfo() {
        mpc::PluginInfo i;
        i.name="Virion";i.vendor="FreqHeads";
        i.uniqueId=MPC_FOURCC('F','h','V','r');i.version=110;
        i.isInstrument=true;i.numInputs=0;i.numOutputs=2;
        return i;
    }
    Virion():mpc::Plugin(makeInfo()) {
        for(auto& pending:pendingHostUpdates_)pending.store(false);
        for(auto& selected:pendingWavetableSelection_)selected.store(false);
        declareParameters(*this);
        for(int index=0;index<kParamCount;++index)visualObserved_[size_t(index)].store(getNormalised(index));
        // File I/O and wavetable preparation happen only at construction.
        loadResources();
        presetLibrary_.load();
        for(size_t i=0;i<presetLibrary_.entries.size();++i) {
            const auto& entry=presetLibrary_.entries[i];auto values=valuesForPatch(entry.patch);
            values[kBrowserCurrentIndex]=float(i);const auto name=VirionPresetLibrary::hostName(entry);addProgram(name.c_str(),std::move(values));
        }
        loadingBrowser_=true;setProgram(0);loadingBrowser_=false;
        reset();
        visualThread_=std::thread([this]{visualWorker();});
    }
    ~Virion() override {stopVisuals_.store(true);if(visualThread_.joinable())visualThread_.join();}
    void parameterChanged(int index,float plain) override {
        bool displayEdit=false;
        if(!loadingBrowser_ && index!=publishingParameter_.load()) {
            const int panel=kChoicePanelForControl[size_t(index)];
            if(panel>=0 && !choiceRestoreInProgress()) {
                const auto& binding=kChoicePanelBindings[size_t(panel)];
                if(index==binding.confirm) {
                    if(getBool(binding.open))pendingChoiceCommands_[size_t(panel)].store(uint32_t(std::clamp(getInt(binding.cursor),0,binding.count-1)+2),std::memory_order_release);
                    else {
                        // An open request never replaces an already confirmed
                        // selection, even if the panel was reopened meanwhile.
                        uint32_t empty=0;pendingChoiceCommands_[size_t(panel)].compare_exchange_strong(empty,1,std::memory_order_acq_rel);
                    }
                    pendingChoiceCommandsAny_.store(true,std::memory_order_release);
                } else if(index==binding.open) {
                    if(getBool(binding.open))seedChoiceCursor(binding);
                    else pendingChoiceCommands_[size_t(panel)].store(0,std::memory_order_release);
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
            if(open>=0 && !(applyingChoiceThread_.load(std::memory_order_acquire)==std::this_thread::get_id() && applyingChoiceTarget_.load(std::memory_order_relaxed)==index))
                pendingChoiceCommands_[size_t(kChoicePanelForControl[size_t(open)])].store(0,std::memory_order_release);
            if(open>=0 && getBool(open)) {
                // Close immediately, including a reselected value. A later
                // SDK state-restore write to this flag wins; the queued host
                // notification always reads its current value, never a stale 0.
                visualObserved_[size_t(open)].store(0,std::memory_order_release);
                values_[size_t(open)]->store(0,std::memory_order_relaxed);
                pendingHostUpdates_[size_t(open)].store(true,std::memory_order_release);
            }
            if(index==kFilterGraphOffsetIndex)pendingFilterOffset_.store(true);
            for(size_t osc=0;osc<2;++osc)if(index==kClassicKeyFollowParameters[osc])pendingClassicFollow_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kSourceTypeParameters[osc])pendingSourceType_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kOscillatorTypeParameters[osc]){pendingOscillatorType_[osc].store(true);displayEdit=true;}
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableSharpnessParameters[osc])pendingNativeWavetableControl_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableNativeOptInParameters[osc])pendingWavetableOptInState_[osc].store(true);
            if(index==kTI2WaveFMAmountIndex)pendingNativeWavetableControl_[1].store(true);
            if(index==kWavetableFMModeUIIndex){pendingWavetableFMMode_.store(true);pendingNativeWavetableControl_[1].store(true);}
            for(size_t osc=0;osc<3 && !syncingClassic_.load();++osc) {
                if(index==kClassicUIShapeParameters[osc]){pendingClassicShape_[osc].store(true);displayEdit=true;}
                if(index==kClassicUIWidthParameters[osc]){pendingClassicWidth_[osc].store(true);displayEdit=true;}
                if(index==kClassicDualParameters[osc]){pendingClassicDual_[osc].store(true);displayEdit=true;}
            }
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableIdParameters[osc] || index==kWavetablePositionParameters[osc] || index==kWavetableInterpolateParameters[osc] || (index==kWavetableOpenParameters[osc] && getBool(index)))pendingWavetableSelection_[osc].store(true);
            for(size_t row=0;row<kBrowserLoads.size();++row)if(index==kBrowserLoads[row])pendingBrowserRow_.store(int(row));
            if(index==kBrowserNextIndex)pendingBrowserDelta_.fetch_add(1);
            if(index==kBrowserPreviousIndex)pendingBrowserDelta_.fetch_sub(1);
        }
        const float normal=param(index).toNormalised(plain);
        if(visualObserved_[size_t(index)].exchange(normal,std::memory_order_acq_rel)!=normal || displayEdit) {
            // Bulk loads also restore derived display values. Cancel any frame
            // still being delivered, then rebuild after the load has settled.
            if(kWorkerVisualParameters[size_t(index)])visualEpoch_.fetch_add(1,std::memory_order_acq_rel);
            visualRevision_.fetch_add(1,std::memory_order_acq_rel);
            visualDirty_.store(true,std::memory_order_release);
        }
#ifdef VIRION_ADAPTER_TEST
        if(parameterObserver_)parameterObserver_(index);
#endif
    }
    void prepare(double rate,int) override {
        hostRate_=rate;
        const double engineRate=oscillatorsReady_?48000:rate;
        engine_.prepare(engineRate);
        outputRate_.prepare(rate,oscillatorsReady_);setLatency(outputRate_.latency());
        visualRate_.store(engineRate);visualDirty_.store(true);
        widthDecay_=std::exp(-1.0/(.01*rate));
        reset();
        hostReady_.store(true,std::memory_order_release);
    }
    void reset() override {
        pendingChoiceCommandsAny_.store(false,std::memory_order_release);
        for(auto& command:pendingChoiceCommands_)command.store(0,std::memory_order_release);
        for(auto& normal:processedArpNormals_)normal.store(std::numeric_limits<float>::quiet_NaN(),std::memory_order_release);
        engine_.panic();engine_.setSourcePhaseRoutingMask(0);outputRate_.reset();
        visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
        for(auto& selected:pendingWavetableSelection_)selected.store(false);
        for(size_t osc=0;osc<3;++osc) {
            // Older chunks contain source.type but no new algorithm/provenance
            // IDs. Do not inherit a previous explicit native selection.
            if(pendingSourceType_[osc].load() && !pendingOscillatorType_[osc].load()) {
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
        for(size_t osc=0;osc<3;++osc){pendingWavetableOptInState_[osc].store(false);pendingNativeWavetableControl_[osc].store(false);pendingOscillatorType_[osc].store(false);pendingSourceType_[osc].store(false);pendingClassicShape_[osc].store(false);pendingClassicWidth_[osc].store(false);pendingClassicDual_[osc].store(false);}
        pendingWavetableFMMode_.store(false);
        for(auto& pending:pendingClassicFollow_)pending.store(false);
        pendingFilterOffset_.store(false);
        syncOscillatorTypes(false);
        syncClassicControls(false);
        syncWavetableControls(false);
        syncSourceLayouts(false);
        last_.fill(std::numeric_limits<float>::quiet_NaN());
        lastTempo_=-1;width_=get(8)*.01;ready_=false;
        pendingBrowserRow_.store(-1);pendingBrowserDelta_.store(0);
        currentProgram_=std::clamp(getInt(kBrowserCurrentIndex),0,numPrograms()-1);
        browserCategory_=getInt(kBrowserCategoryIndex);browserPage_=getInt(kBrowserPageIndex);
        refreshBrowser();
    }
    void process(mpc::ProcessContext& ctx) override {
        if(ctx.numOutputs<2)return;
        processChoiceCommands();
        processBrowser();
        bool sourceChanged=syncOscillatorTypes(true);
        sourceChanged=syncSourceModes() || sourceChanged;
        syncClassicControls(true);
        for(size_t osc=0;osc<2;++osc)if(pendingClassicFollow_[osc].exchange(false)) {
            if(std::abs(get(kClassicKeyFollowParameters[osc])-32)<=1.00005f)publishParameter(kClassicKeyFollowParameters[osc],32);
            publishParameter(kClassicKeyFollowOverrideParameters[osc],1);
        }
        std::array<bool,3> selectedTables{};bool changed=syncFilterOffset() || sourceChanged;
        for(size_t osc=0;osc<3;++osc) {
            selectedTables[osc]=pendingWavetableSelection_[osc].exchange(false);changed=changed || selectedTables[osc];
            if(selectedTables[osc] && sourceTypes_[osc]<2 && nativeOscillatorType(osc)<2)activateOscillatorType(osc,2);
        }
        syncOscillatorTypes(false);
        changed=syncWavetableControls(true) || changed;
        for(const int i:kPatchParameters) {
            normalized_[size_t(i)]=getNormalised(i);
            changed=changed || normalized_[size_t(i)]!=last_[size_t(i)];
        }
        if(changed) {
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
                    const double v=(n&&!r)?(stage==2?snapshot_[size_t(normal)]*1.27:std::log2(std::max(0.0,double(snapshot_[size_t(normal)]))+1)*127/14):snapshot_[size_t(raw)];
                    const double byte=std::clamp(std::round(v),0.0,127.0);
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
                    const double value=(n&&!r)?(stage==2?snapshot_[size_t(normal)]*1.27:std::log2(std::max(0.,double(snapshot_[size_t(normal)]))+1)*127/14):snapshot_[size_t(raw)];
                    const double byte=std::clamp(std::round(value),0.,127.);
                    const double displayed=stage==2?byte/1.27:std::exp2(14*byte/127)-1;
                    publishParameter(raw,float(byte));publishParameter(normal,float(displayed));
                    for(const int parameter:{normal,raw}) {normalized_[size_t(parameter)]=getNormalised(parameter);snapshot_[size_t(parameter)]=get(parameter);}
                }
            }
            const auto patch=makePatch(snapshot_);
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
            engine_.setSourcePhaseRoutingMask(sourceMask);
            const auto uses=[&](virion::Waveform wave){return patch.oscillator1==wave || patch.oscillator2==wave || (patch.oscillator3Level>0 && patch.oscillator3==wave);};
            if((patch.ti2Amplitude || patch.ti2FilterEnvelope) && !envelopeReady_)status=1;
            else if(uses(virion::Waveform::wavetable) && !wavesReady_ && !oscillatorsReady_)status=2;
            else if(!classicReady_ && !oscillatorsReady_ &&
                ((patch.oscillator1==virion::Waveform::classic&&patch.classicWaveIds[0]>=2)||
                 (patch.oscillator2==virion::Waveform::classic&&patch.classicWaveIds[1]>=2)||
                 (patch.oscillator3Level>0&&patch.oscillator3==virion::Waveform::classic&&patch.classicWaveIds[2]>=2)))status=3;
            else if(patch.arpeggiator.mode!=virion::ArpMode::off && patch.arpeggiator.pattern && !arpReady_)status=4;
            else if(missingNative)status=5;
            const bool nextReady=status==0 && engine_.setPatch(patch);
            if(!nextReady && status==0)status=5;
            resourceStatus_.store(status,std::memory_order_relaxed);
            publishParameter(kResourceStatusIndex,float(status));
            if(!nextReady || !ready_){engine_.panic();outputRate_.reset();}
            ready_=nextReady;last_=normalized_;
            for(size_t step=0;step<kArpStepParameters.size();++step)processedArpNormals_[step].store(normalized_[size_t(kArpStepParameters[step])],std::memory_order_release);
        }
        const double bpm=ctx.transport.tempoValid?ctx.transport.bpm:120;
        if(bpm!=lastTempo_){engine_.setTempo(bpm);lastTempo_=bpm;visualTempo_.store(bpm);visualRevision_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);}
        if(wasPlaying_ && !ctx.transport.playing)engine_.allNotesOff();
        wasPlaying_=ctx.transport.playing;
        int pos=0;
        for(int n=0;n<ctx.numMidiEvents;++n) {
            const auto& e=ctx.midi[n];
            const int end=std::clamp(e.sampleOffset,pos,ctx.numFrames);
            render(ctx,pos,end);pos=end;
            if(e.isNoteOn()){if(ready_)engine_.noteOn(e.note(),e.velocity());}
            else if(e.isNoteOff())engine_.noteOff(e.note());
            else if(e.isPitchBend())engine_.pitchBend(e.pitchBend()/8192.0*2);
            else if(e.isAftertouch())engine_.aftertouch(e.data[1]/127.0);
            else if(e.isAllNotesOff()) {
                if(e.controller()==120){engine_.panic();outputRate_.clearHistory();}else engine_.allNotesOff();
            } else if(e.isController()) {
                if(e.controller()==1)engine_.modWheel(e.controllerValue()/127.0);
                if(e.controller()==64)engine_.sustain(e.controllerValue()>=64);
            }
        }
        render(ctx,pos,ctx.numFrames);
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
    bool internalLoadState(const uint8_t* data,size_t size) {
        ChoiceRestoreScope scope(*this);
        return mpc::Plugin::internalLoadState(data,size);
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
            pendingHostUpdates_[size_t(change.first)].store(true,std::memory_order_release);
        }
        if(!changes.empty()) {
            visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualRevision_.fetch_add(1,std::memory_order_acq_rel);
            visualDirty_.store(true,std::memory_order_release);
        }
    }
#ifdef VIRION_ADAPTER_TEST
    const virion::Patch& audiblePatch() const {return engine_.patch();}
    size_t activeVoices() const {return engine_.activeVoices();}
    unsigned sourcePhaseRoutingMask() const {return engine_.sourcePhaseRoutingMask();}
    void setParameterObserver(void (*observer)(int)) {parameterObserver_=observer;}
    bool choiceCommandsPending()const {return pendingChoiceCommandsAny_.load(std::memory_order_acquire);}
#endif
    bool formatValue(int index,float plain,std::string& out) override {
        const int visualPoint=kVisualPointOffsets[size_t(index)];
        if(visualPoint>=0) {
            const auto point=virion_runtime_graph::pointAt(size_t(visualPoint));
            const int type=point.channel<3?getInt(kOscillatorTypeParameters[size_t(point.channel)]):0;
            if(virion_runtime_graph::format(point,plain,type,out))return true;
        }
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
        if(index==kBrowserCurrentIndex){out=programName(std::clamp(int(std::lround(plain)),0,numPrograms()-1));return true;}
        if(index==kBrowserCountIndex){out=std::to_string(filteredPrograms().size())+" matches / page "+std::to_string(getInt(kBrowserPageIndex)+1);return true;}
        if(index==kBrowserStatusIndex){out="256 EDM / "+std::to_string(presetLibrary_.userCount)+" user / drive: Virion/";if(presetLibrary_.rejectedFiles)out+=" / rejected files: "+std::to_string(presetLibrary_.rejectedFiles);return true;}
        for(const int row:kBrowserRows)if(index==row){const int program=int(std::lround(plain))-1;out=program>=0 && program<numPrograms()?programName(program):"";return true;}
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
    static virion::Patch makePatch(const std::array<float,kParamCount>& values) {
        const auto read=[&](int i){return double(values[size_t(i)]);};
        virion::Patch patch;applyNative(patch,read);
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
    bool ready()const{return ready_;}
    bool visualsReady()const{return !visualDirty_.load(std::memory_order_acquire) && visualTransferState_.load(std::memory_order_acquire)==0 && visualFrameEpoch_.load(std::memory_order_acquire)==visualEpoch_.load(std::memory_order_acquire) && visualPublishedRevision_.load(std::memory_order_acquire)==visualRevision_.load(std::memory_order_acquire);}
    static constexpr size_t visualHostUpdateBudget=64;
    static constexpr bool visualPointNeedsHostNotification(size_t point) {
        const auto kind=virion_runtime_graph::pointAt(point).kind;
        return kind!=virion_runtime_graph::Kind::unused && kind!=virion_runtime_graph::Kind::tableFront;
    }
#ifdef VIRION_ADAPTER_TEST
    uint64_t visualWorkerTick()const{return visualWorkerTicks_.load(std::memory_order_acquire);}
    bool visualFramePending()const{return visualTransferState_.load(std::memory_order_acquire)==1;}
#endif
private:
    void beginChoiceRestore() {
        choiceRestoreDepth_.fetch_add(1,std::memory_order_acq_rel);
        // Only the SDK's UI-thread bulk entry waits. The audio path below
        // attempts this gate once and keeps rendering if restoration owns it.
        while(choiceCommandGate_.test_and_set(std::memory_order_acquire))std::this_thread::yield();
    }
    void endChoiceRestore() {
        for(auto& command:pendingChoiceCommands_)command.store(0,std::memory_order_release);
        pendingChoiceCommandsAny_.store(false,std::memory_order_release);
        choiceCommandGate_.clear(std::memory_order_release);
        choiceRestoreDepth_.fetch_sub(1,std::memory_order_release);
    }
    void writeChoiceUI(int index,float plain) {
        const float normal=param(index).toNormalised(plain);
        visualObserved_[size_t(index)].store(normal,std::memory_order_release);
        values_[size_t(index)]->store(normal,std::memory_order_relaxed);
        pendingHostUpdates_[size_t(index)].store(true,std::memory_order_release);
    }
    void seedChoiceCursor(const ChoicePanelBinding& binding) {
        const int cursor=std::clamp(int(std::lround(getNormalised(binding.target)*(binding.count-1))),0,binding.count-1);
        writeChoiceUI(binding.cursor,float(cursor));writeChoiceUI(binding.page,float(cursor/kChoicePanelPageSize));
    }
    void processChoiceCommands() {
        if(!pendingChoiceCommandsAny_.load(std::memory_order_acquire) || choiceRestoreInProgress() || choiceCommandGate_.test_and_set(std::memory_order_acquire))return;
        if(!choiceRestoreInProgress() && pendingChoiceCommandsAny_.exchange(false,std::memory_order_acq_rel))for(size_t panel=0;panel<kChoicePanelBindings.size();++panel) {
            const uint32_t command=pendingChoiceCommands_[panel].exchange(0,std::memory_order_acq_rel);
            const auto& binding=kChoicePanelBindings[panel];
            if(command==1) {seedChoiceCursor(binding);writeChoiceUI(binding.open,1);}
            else if(command>=2) {
                const int selected=std::clamp(int(command-2),0,binding.count-1);
                // Use the normal external setter so every existing alias map
                // and same-value close runs before this block's patch snapshot.
                // Only this synchronous audio-thread setter skips cancelling
                // newer queued intent. A concurrent UI touch still cancels it.
                applyingChoiceTarget_.store(binding.target,std::memory_order_relaxed);
                applyingChoiceThread_.store(std::this_thread::get_id(),std::memory_order_release);
                setNormalised(binding.target,float(selected)/float(binding.count-1));
                applyingChoiceThread_.store(std::thread::id{},std::memory_order_release);
                pendingHostUpdates_[size_t(binding.target)].store(true,std::memory_order_release);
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
        for(const auto& binding:kChoicePanelBindings)if(index==binding.target || index==binding.open)return true;
        for(const auto* group:{&kOscillatorModeParameters,&kClassicShapeParameters,&kClassicWaveParameters,&kClassicBlendParameters,
            &kClassicWidthParameters,&kHyperEnabledParameters,&kWavePWMEnabledParameters,&kGrainModeParameters,
            &kOscillatorNativeRequiredParameters,&kOscillatorTypeParameters,&kSourceTypeParameters,&kSourceShapeParameters,&kWavetableNativeOptInParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        for(const auto* group:{&kClassicKeyFollowParameters,&kClassicKeyFollowOverrideParameters})
            if(std::find(group->begin(),group->end(),index)!=group->end())return true;
        return index==kClassicNarrowWidthIndex || index==kFilterOffsetIndex || index==kTI2WaveFMModeIndex || index==kWavetableFMModeUIIndex || index==kArpPatternIndex;
    }
    void syncSourceLayouts(bool fromWorker) {
        for(size_t osc=0;osc<3;++osc) {
            const int index=kSourceLayoutParameters[osc];
            const float layout=float(virion_runtime_graph::sourceLayout(int(osc),getInt(kOscillatorTypeParameters[osc])));
            if(!fromWorker){publishParameter(index,layout);continue;}
            const float normal=param(index).toNormalised(layout);
            if(getNormalised(index)==normal)continue;
            // This is display-only metadata. The worker never reconciles the
            // audible oscillator controls or native patch aliases itself.
            visualObserved_[size_t(index)].store(normal,std::memory_order_release);
            values_[size_t(index)]->store(normal,std::memory_order_relaxed);
            pendingHostUpdates_[size_t(index)].store(true,std::memory_order_release);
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
    void activateClassic(size_t osc) {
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
        publishParameter(kOscillatorTypeParameters[osc],0);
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
    void activateOscillatorType(size_t osc,int type) {
        if(type==0){activateClassic(osc);return;}
        const bool retainedNative=type==2 && (getBool(kWavetableNativeOptInParameters[osc]) ||
            (nativeOscillatorType(osc)==2 && getBool(kOscillatorNativeRequiredParameters[osc])));
        publishParameter(kHyperEnabledParameters[osc],type==1?1.f:0.f);
        publishParameter(kWavePWMEnabledParameters[osc],type==3?1.f:0.f);
        publishParameter(kGrainModeParameters[osc],type>=4?float(type):0.f);
        publishParameter(kOscillatorModeParameters[osc],type==1?1.f:4.f);
        publishParameter(kOscillatorNativeRequiredParameters[osc],type==2 && !retainedNative?0.f:1.f);
        publishParameter(kOscillatorTypeParameters[osc],float(type));
        const int legacy=type==1?0:type>=4?(type%2?3:2):1;
        publishParameter(kSourceTypeParameters[osc],float(legacy));
        if(type==1)publishParameter(kSourceShapeParameters[osc],1);
        // Per-source native phase routing is derived from nativeRequired at
        // patch application. Global phase/bootstrap retain stored semantics.
        sourceTypes_[osc]=legacy;sourceShapes_[osc]=getInt(kSourceShapeParameters[osc]);sourceModes_[osc]=getInt(kOscillatorModeParameters[osc]);
        publishSourceCache(osc);
    }
    bool syncOscillatorTypes(bool applyEdits) {
        bool changed=false;
        for(size_t osc=0;osc<3;++osc) {
            if(applyEdits && pendingOscillatorType_[osc].exchange(false)) {
                activateOscillatorType(osc,getInt(kOscillatorTypeParameters[osc]));
                pendingSourceType_[osc].store(false);
                changed=true;
            }
            publishParameter(kOscillatorTypeParameters[osc],float(nativeOscillatorType(osc)));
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
                    publishParameter(kClassicWidthParameters[osc],50*(1-dual));
                    publishParameter(kClassicNarrowWidthIndex,1);
                }
            }
            if(widthEdit) {
                publishParameter(kClassicWidthParameters[osc],100-width);
                publishParameter(kClassicNarrowWidthIndex,1);
            }
        }
        for(size_t osc=0;osc<3;++osc) {
            const int mode=getInt(kOscillatorModeParameters[osc]);
            const double raw=mode==0 || mode==3?0:mode==1?64:mode==2?127:get(kClassicShapeParameters[osc])*127/100;
            const double position=mode==0?0:mode==3?1:get(kClassicWaveParameters[osc])+get(kClassicBlendParameters[osc])*.01;
            publishParameter(kClassicUIShapeParameters[osc],float(raw<=64?raw*50/64:50+(raw-64)*50/63));
            publishParameter(kClassicPulseRegionParameters[osc],raw>=64-1e-5?1.f:0.f);
            const double duty=get(kClassicWidthParameters[osc]);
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
        pendingHostUpdates_[size_t(index)].store(true,std::memory_order_release);
    }
    size_t flushHostUpdates(size_t budget) {
        if(!hostReady_.load(std::memory_order_acquire) || !host_ || !effect_)return 0;
        size_t sent=0;
        for(int scanned=0;scanned<kParamCount && sent<budget;++scanned) {
            const int index=hostUpdateCursor_;hostUpdateCursor_=(hostUpdateCursor_+1)%kParamCount;
            if(!kWorkerVisualParameters[size_t(index)] && pendingHostUpdates_[size_t(index)].exchange(false,std::memory_order_acq_rel)) {
                notifyHostParameterChanged(index);++sent;
            }
        }
        return sent;
    }
    const std::vector<int>& filteredPrograms()const{return presetLibrary_.categories[size_t(std::clamp(getInt(kBrowserCategoryIndex),0,24))];}
    void refreshBrowser() {
        const auto& entries=filteredPrograms();
        const int page=std::clamp(getInt(kBrowserPageIndex),0,int(entries.empty()?0:(entries.size()-1)/21));
        publishParameter(kBrowserPageIndex,float(page));publishParameter(kBrowserCountIndex,float(getInt(kBrowserCategoryIndex)*1171+page));
        publishParameter(kBrowserStatusIndex,float(presetLibrary_.userCount));
        for(size_t row=0;row<21;++row){const size_t index=size_t(page)*21+row;publishParameter(kBrowserRows[row],index<entries.size()?float(entries[index]+1):0);}
        browserCategory_=getInt(kBrowserCategoryIndex);browserPage_=page;
    }
    void processBrowser() {
        if(getInt(kBrowserCategoryIndex)!=browserCategory_){set(kBrowserPageIndex,0);refreshBrowser();}
        const int delta=pendingBrowserDelta_.exchange(0);
        if(delta){set(kBrowserPageIndex,float(getInt(kBrowserPageIndex)+delta));refreshBrowser();}
        if(getInt(kBrowserPageIndex)!=browserPage_)refreshBrowser();
        const int row=pendingBrowserRow_.exchange(-1);
        const auto& entries=filteredPrograms();const int offset=browserPage_*21+row;
        if(row>=0 && row<21 && offset>=0 && size_t(offset)<entries.size()) {
            const int category=browserCategory_,page=browserPage_,target=entries[size_t(offset)];
            loadingBrowser_=true;setProgram(target);stateLoadPending_.store(false);
            set(kBrowserCategoryIndex,float(category));set(kBrowserPageIndex,float(page));loadingBrowser_=false;
            reset();browserDisplayDirty_.store(true);
        }
        // These are derived UI values. Canonicalize them even if an external
        // host writes display-only parameters or restores an older UI snapshot.
        refreshBrowser();
    }
    struct DisplaySourceEdit {
        bool algorithmPending=false,shapePending=false,dualPending=false,widthPending=false;
        bool legacyPending=false,tablePending=false,nativePending=false;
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
            for(const auto& e:sources)if(e.algorithmPending || e.shapePending || e.dualPending || e.widthPending || e.legacyPending || e.legacyChanged || e.tablePending || e.nativePending)return true;
            return false;
        }
    };
    PendingUIEdits displaySourceEdits()const {
        PendingUIEdits result;
        for(size_t osc=0;osc<3;++osc) {
            auto& edit=result.sources[osc];
            edit.algorithmPending=pendingOscillatorType_[osc].load(std::memory_order_acquire);
            edit.shapePending=pendingClassicShape_[osc].load(std::memory_order_acquire);
            edit.dualPending=pendingClassicDual_[osc].load(std::memory_order_acquire);
            edit.widthPending=pendingClassicWidth_[osc].load(std::memory_order_acquire);
            edit.legacyPending=pendingSourceType_[osc].load(std::memory_order_acquire);
            edit.tablePending=pendingWavetableSelection_[osc].load(std::memory_order_acquire);
            edit.nativePending=pendingNativeWavetableControl_[osc].load(std::memory_order_acquire);
            edit.cache=sourceCache_[osc].load(std::memory_order_acquire);
            edit.legacyChanged=uint32_t(getInt(kSourceTypeParameters[osc]))!=(edit.cache&255) ||
                uint32_t(getInt(kSourceShapeParameters[osc]))!=((edit.cache>>8)&255) ||
                uint32_t(getInt(kOscillatorModeParameters[osc]))!=((edit.cache>>16)&255);
            edit.algorithm=getInt(kOscillatorTypeParameters[osc]);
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
            const float normal=float(std::clamp(int(edits.choices[panel]-2),0,binding.count-1))/float(binding.count-1);
            values[size_t(target)]=param(target).toPlain(normal);
            if(touched)(*touched)[size_t(target)]=true;if(normals)(*normals)[size_t(target)]=normal;
            assign(binding.open,0);
            for(size_t osc=0;osc<3;++osc) {
                auto& edit=edits.sources[osc];
                if(target==kOscillatorTypeParameters[osc])edit.algorithmPending=true;
                if(target==kSourceTypeParameters[osc])edit.legacyPending=true;
                if(target==kClassicUIShapeParameters[osc])edit.shapePending=true;
                if(target==kClassicDualParameters[osc])edit.dualPending=true;
                if(target==kClassicUIWidthParameters[osc])edit.widthPending=true;
                if(target==kWavetableIdParameters[osc] || target==kWavetablePositionParameters[osc] || target==kWavetableInterpolateParameters[osc])edit.tablePending=true;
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
            auto& edit=edits.sources[osc];edit.algorithm=integer(kOscillatorTypeParameters[osc]);
            edit.shape=values[size_t(kClassicUIShapeParameters[osc])];edit.dual=values[size_t(kClassicDualParameters[osc])];edit.width=values[size_t(kClassicUIWidthParameters[osc])];
        }
        std::array<uint32_t,3> cache{};for(size_t osc=0;osc<3;++osc)cache[osc]=edits.sources[osc].cache;
        const auto remember=[&](size_t osc){cache[osc]=uint32_t(integer(kSourceTypeParameters[osc]))|(uint32_t(integer(kSourceShapeParameters[osc]))<<8)|(uint32_t(integer(kOscillatorModeParameters[osc]))<<16);};
        const auto native=[&](size_t osc) {
            const int mode=integer(kOscillatorModeParameters[osc]);
            if(mode==4){const int grain=integer(kGrainModeParameters[osc]);return grain>=4 && grain<=7?grain:values[size_t(kWavePWMEnabledParameters[osc])]>=.5f?3:2;}
            return mode==1 && values[size_t(kHyperEnabledParameters[osc])]>=.5f?1:0;
        };
        const auto classic=[&](size_t osc) {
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
        const auto activate=[&](size_t osc,int type) {
            if(type==0){classic(osc);return;}
            const bool retained=type==2 && (values[size_t(kWavetableNativeOptInParameters[osc])]>=.5f ||
                (native(osc)==2 && values[size_t(kOscillatorNativeRequiredParameters[osc])]>=.5f));
            assign(kHyperEnabledParameters[osc],type==1?1.f:0.f);assign(kWavePWMEnabledParameters[osc],type==3?1.f:0.f);
            assign(kGrainModeParameters[osc],type>=4?float(type):0.f);assign(kOscillatorModeParameters[osc],type==1?1.f:4.f);
            assign(kOscillatorNativeRequiredParameters[osc],type==2 && !retained?0.f:1.f);assign(kOscillatorTypeParameters[osc],float(type));
            assign(kSourceTypeParameters[osc],float(type==1?0:type>=4?(type%2?3:2):1));
            if(type==1)assign(kSourceShapeParameters[osc],1);
            remember(osc);
        };
        for(size_t osc=0;osc<3;++osc) {
            const auto& edit=edits.sources[osc];
            if(edit.algorithmPending)activate(osc,edit.algorithm);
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
                } else {assign(kClassicWidthParameters[osc],50*(1-edit.dual));assign(kClassicNarrowWidthIndex,1);}
            }
            if(edit.widthPending){assign(kClassicWidthParameters[osc],100-edit.width);assign(kClassicNarrowWidthIndex,1);}
        }
        for(size_t osc=0;osc<2;++osc)if(edits.follow[osc]) {
            if(std::abs(values[size_t(kClassicKeyFollowParameters[osc])]-32)<=1.00005f)assign(kClassicKeyFollowParameters[osc],32);
            assign(kClassicKeyFollowOverrideParameters[osc],1);
        }
        if(edits.offset)assign(kFilterOffsetIndex,values[kFilterGraphOffsetIndex]);
        for(size_t osc=0;osc<3;++osc)if(edits.sources[osc].tablePending && integer(kSourceTypeParameters[osc])<2 && native(osc)<2)activate(osc,2);
        for(size_t osc=0;osc<3;++osc)assign(kOscillatorTypeParameters[osc],float(native(osc)));
        if(edits.fm)assign(kTI2WaveFMModeIndex,float(integer(kWavetableFMModeUIIndex)));
        for(size_t osc=0;osc<3;++osc)if(edits.sources[osc].nativePending && native(osc)>=2) {
            assign(kWavetableNativeOptInParameters[osc],1);
            if(native(osc)==2)assign(kOscillatorNativeRequiredParameters[osc],1);
        }
        assign(kWavetableFMModeUIIndex,float(std::min(integer(kTI2WaveFMModeIndex),1)));
        if(arpChoiceChanged)assign(kArpPatternIndex,0);
    }
    void computeVisualFrame(int slot,const std::array<float,kParamCount>& values) {
                const auto patch=virion_filter_ui::settled(makePatch(values),visualRate_.load(),filtersReady_);
                auto& buffer=visualBuffers_[size_t(slot)];size_t index=0;
                for(int osc=0;osc<3;++osc) {
                    const double semitones=osc==0?patch.oscillator1Semitones:osc==1?patch.oscillator2Semitones:patch.oscillator3Semitones;
                    const double cents=osc==1?patch.detuneCents:osc==2?patch.oscillator3DetuneCents:0;
                    const double frequency=261.625565*std::exp2(semitones/12+cents/1200);
                    const double window=std::min(.020,12/frequency),cycles=window*frequency;
                    visualWindows_[size_t(slot)][size_t(osc)]=float(window*1000);
                    virion_visual::curve(buffer.data()+index,96,[&](int p,int n){return virion_visual::wave(patch,osc,std::fmod(double(p)/n*cycles,1.0),waves_,classic_,oscillatorVisualTables_.get());},true,virion_visual::lineLevels,true);index+=96;
                }
                for(int filter=0;filter<2;++filter) {
                    virion::Filter measuredFilter;
                    const bool measured=engine_.configureStaticFilter(measuredFilter,patch,filter,visualRate_.load());
                    std::array<float,virion_visual::filterPoints> points{};
                    virion_visual::curve(points.data(),virion_visual::filterPoints,[&](int p,int n){
                        const double frequency=20*std::pow(900.0,double(p)/n);
                        double magnitude=virion_visual::response(filter?patch.filter2Mode:patch.filter1Mode,
                            filter?patch.cutoff2Hz:patch.cutoffHz,filter?patch.resonance2Q:patch.resonanceQ,frequency,visualRate_.load(),filter==0 && (patch.ti2Serial6 || patch.filterRouting==virion::FilterRouting::serial6));
                        if(measured)magnitude=virion_visual::configuredResponse(measuredFilter,filter?patch.filter2Mode:patch.filter1Mode,frequency,visualRate_.load());
                        return std::clamp((20*std::log10(std::max(1e-6,magnitude))-virion_visual::filterDbMin)/(virion_visual::filterDbMax-virion_visual::filterDbMin),0.0,1.0);
                    },false,128);
                    std::copy_n(points.data(),96,buffer.data()+index);index+=96;
                    std::copy(points.begin()+96,points.end(),buffer.begin()+virion_visual::legacyCount+filter*(virion_visual::filterPoints-96));
                }
                for(int lfo=0;lfo<2;++lfo) {
                    virion::Lfo generator;const auto& settings=patch.lfos[size_t(lfo)];
                    const double rate=settings.tempoSync?visualTempo_.load()/60/settings.beatsPerCycle:settings.rateHz;
                    virion_visual::curve(buffer.data()+index,96,[&](int,int n){return generator.process(settings.waveform,rate,n);},true);index+=96;
                }
                for(int osc=0;osc<3;++osc)for(int layer=0;layer<=virion_visual::tableLayers;++layer) {
                    const int segments=layer==virion_visual::tableLayers?virion_visual::tableFrontSegments:virion_visual::tableRearSegments;
                    const double position=layer==virion_visual::tableLayers?patch.wavetablePositions[size_t(osc)]:double(layer)/(virion_visual::tableLayers-1);
                    const auto& table=waves_.tables[patch.wavetableIds[size_t(osc)]];
                    virion_visual::curve(buffer.data()+index,segments,[&](int p,int n){
                        return table.ready()?table.sample(std::fmod(2.0*p/n,1.0),1e-6,position,patch.wavetableInterpolation[size_t(osc)]):0.0;
                    },true,virion_visual::lineLevels,layer==virion_visual::tableLayers);index+=size_t(segments);
                }
                // The unused rear layers 0..2 carry an independent overview
                // context, so source and mixer Paths can use different sizes.
                for(size_t osc=0;osc<3;++osc)
                    std::copy_n(buffer.begin()+osc*96,96,buffer.begin()+virion_visual::primaryCount+osc*virion_runtime_graph::tableStride);
    }
    void visualWorker() {
        using Clock=std::chrono::steady_clock;
        std::array<float,kParamCount> notified{};notified.fill(std::numeric_limits<float>::quiet_NaN());
        // Epoch cancellation invalidates the pending frame, while the native
        // host retains its last accepted value. Keep that separate history.
        std::array<float,kParamCount> delivered{};delivered.fill(std::numeric_limits<float>::quiet_NaN());
        std::array<unsigned,kParamCount> notifiedGeometry{};
        std::array<int,virion_visual::visualCount+3> queue{};
        std::array<unsigned,virion_visual::visualCount+3> queueGeometry{};
        size_t cursor=0,count=0;int slot=0;
        uint64_t observedEpoch=visualEpoch_.load(std::memory_order_acquire),frameEpoch=observedEpoch,frameRevision=0;
        auto nextFrame=Clock::now()+std::chrono::milliseconds(50);
        bool pending=false;
        // This worker owns only derived point/window/frame atomics. SDK bulk
        // state loads remain nontransactional: discard interrupted work and
        // settle to a complete current frame, without changing audio fields.
        const auto writeVisual=[&](int index,float normal) {
            visualObserved_[size_t(index)].store(normal,std::memory_order_release);
            values_[size_t(index)]->store(normal,std::memory_order_relaxed);
        };
        while(!stopVisuals_.load(std::memory_order_relaxed)) {
#ifdef VIRION_ADAPTER_TEST
            visualWorkerTicks_.fetch_add(1,std::memory_order_release);
#endif
            const auto now=Clock::now();
            const auto epoch=visualEpoch_.load(std::memory_order_acquire);
            if(epoch!=observedEpoch) {
                observedEpoch=epoch;pending=false;cursor=count=0;
                notified.fill(std::numeric_limits<float>::quiet_NaN());
                notifiedGeometry.fill(0);
                nextFrame=now+std::chrono::milliseconds(50);
                visualDirty_.store(true,std::memory_order_release);
                visualTransferState_.store(0,std::memory_order_release);
            }
            syncSourceLayouts(true);
            size_t budget=visualHostUpdateBudget-flushHostUpdates(visualHostUpdateBudget);
            if(browserDisplayDirty_.exchange(false) && hostReady_.load(std::memory_order_acquire))requestDisplayUpdate();
            if(hostReady_.load(std::memory_order_acquire) && !pending && now>=nextFrame &&
                (visualDirty_.load(std::memory_order_acquire) || visualPublishedRevision_.load(std::memory_order_acquire)!=visualRevision_.load(std::memory_order_acquire))) {
                visualTransferState_.store(5,std::memory_order_release);
                frameEpoch=visualEpoch_.load(std::memory_order_acquire);
                frameRevision=visualRevision_.load(std::memory_order_acquire);
                visualDirty_.exchange(false,std::memory_order_acq_rel);
                slot=1-getInt(kVisualFrameIndex);
                std::array<float,kParamCount> values{};
                for(int i=0;i<kParamCount;++i)values[size_t(i)]=get(i);
                const auto edits=displaySourceEdits();
                projectDisplayEdits(values,edits);
                computeVisualFrame(slot,values);
                if(frameEpoch==visualEpoch_.load(std::memory_order_acquire)) {
                    const auto& parameters=slot?kVisualBank1:kVisualBank0;
                    count=cursor=0;
                    const auto stage=[&](int index,float plain,bool notify,unsigned geometry,virion_runtime_graph::Point context=virion_runtime_graph::Point{},int type=0) {
                        float normal=param(index).toNormalised(plain);
                        if(notify && context.kind!=virion_runtime_graph::Kind::unused && notifiedGeometry[size_t(index)]!=geometry)
                            normal=virion_runtime_graph::contextRefreshValue(context,normal,type,getNormalised(index),delivered[size_t(index)]);
                        writeVisual(index,normal);
                        if(notify && host_ && effect_ && (notified[size_t(index)]!=normal || notifiedGeometry[size_t(index)]!=geometry)) {
                            queue[count]=index;queueGeometry[count++]=geometry;
                        }
                    };
                    for(size_t point=0;point<parameters.size();++point) {
                        const auto context=virion_runtime_graph::pointAt(point);
                        const int type=context.channel<3?getInt(kOscillatorTypeParameters[size_t(context.channel)]):0;
                        const unsigned key=virion_runtime_graph::contextKey(context,type);
                        stage(parameters[point],visualBuffers_[size_t(slot)][point],visualPointNeedsHostNotification(point),key,context,type);
                    }
                    for(size_t osc=0;osc<3;++osc)stage(kScopeWindowParameters[osc],visualWindows_[size_t(slot)][osc],true,0);
                    pending=true;visualTransferState_.store(1,std::memory_order_release);
                    nextFrame=now+std::chrono::milliseconds(80);
                } else {
                    visualDirty_.store(true,std::memory_order_release);
                    visualTransferState_.store(0,std::memory_order_release);
                }
            }
            if(pending && frameEpoch==visualEpoch_.load(std::memory_order_acquire)) {
                while(cursor<count && budget) {
                    const unsigned geometry=queueGeometry[cursor];
                    const int index=queue[cursor++];
                    const float sent=getNormalised(index);
                    // Retain the exact callback payload even if a concurrent
                    // restore changes the SDK input before this call returns.
                    if(host_ && effect_)host_(effect_,audioMasterAutomate,index,0,nullptr,sent);
                    delivered[size_t(index)]=sent;
                    notified[size_t(index)]=sent;notifiedGeometry[size_t(index)]=geometry;--budget;
                    if(frameEpoch!=visualEpoch_.load(std::memory_order_acquire))break;
                }
                if(cursor==count && budget && frameEpoch==visualEpoch_.load(std::memory_order_acquire)) {
                    // One worker sends all point notifications before the
                    // selector; no audio callback is needed to finish a frame.
                    writeVisual(kVisualFrameIndex,float(slot));
                    if(host_ && effect_)notifyHostParameterChanged(kVisualFrameIndex);
                    visualFrameEpoch_.store(frameEpoch,std::memory_order_release);
                    visualPublishedRevision_.store(frameRevision,std::memory_order_release);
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
            virion::ti2::EnvelopeTables tables;
            envelopeReady_=input && virion::ti2::loadEnvelopeTables(input,tables) && engine_.setTI2EnvelopeTables(tables);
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
    void render(mpc::ProcessContext& ctx,int begin,int end) {
        if(end<=begin)return;
        float* l=ctx.outputs[0];float* r=ctx.outputs[1];
        if(!ready_){std::fill(l+begin,l+end,0);std::fill(r+begin,r+end,0);return;}
        outputRate_.render(l+begin,r+begin,size_t(end-begin),[&](float* left,float* right,size_t count){engine_.render(left,right,count);});
        const double target=snapshot_[8]*.01;
        for(int i=begin;i<end;++i) {
            width_=target+(width_-target)*widthDecay_;
            const double mid=(l[i]+r[i])*.5,side=(l[i]-r[i])*.5*width_;
            l[i]=float(mid+side);r[i]=float(mid-side);
        }
    }
    // Resource libraries outlive the engine pointers installed above.
    VirionPresetLibrary presetLibrary_;
    std::array<int,3> sourceTypes_{},sourceShapes_{},sourceModes_{};
    std::array<std::atomic<uint32_t>,3> sourceCache_{};
    std::array<std::atomic<bool>,3> pendingWavetableSelection_{},pendingNativeWavetableControl_{},pendingSourceType_{},pendingOscillatorType_{},pendingClassicShape_{},pendingClassicWidth_{},pendingClassicDual_{};
    std::array<std::atomic<bool>,3> pendingWavetableOptInState_{};
    std::atomic<bool> pendingWavetableFMMode_{false};
    std::array<std::atomic<bool>,2> pendingClassicFollow_{};
    std::atomic<bool> pendingFilterOffset_{false};
    std::array<std::atomic<uint32_t>,kChoicePanelBindings.size()> pendingChoiceCommands_{};
    std::atomic<bool> pendingChoiceCommandsAny_{false};
    std::atomic<unsigned> choiceRestoreDepth_{0};
    std::atomic_flag choiceCommandGate_=ATOMIC_FLAG_INIT;
    static_assert(std::atomic<std::thread::id>::is_always_lock_free,"choice command ownership must remain lock-free");
    std::atomic<std::thread::id> applyingChoiceThread_{};
    std::atomic<int> applyingChoiceTarget_{-1};
    std::array<std::atomic<float>,kArpStepParameters.size()> processedArpNormals_{};
    std::atomic<bool> syncingClassic_{false};
    std::atomic<int> publishingParameter_{-1};
    std::atomic<bool> nativeResourcesMissing_{false};
    std::atomic<int> pendingBrowserRow_{-1},pendingBrowserDelta_{0};
    std::atomic<bool> loadingBrowser_{false},browserDisplayDirty_{false};
    int browserCategory_=0,browserPage_=0;
    virion::WavetableLibrary waves_;
    virion::ClassicWaveLibrary classic_;
    std::unique_ptr<const virion::ti2::OscillatorTables> oscillatorVisualTables_;
    virion::ArpPatternLibrary arp_;
    virion::Engine engine_;
    virion::NativeOutputRate outputRate_;
    bool oscillatorsReady_=false;
    std::array<bool,100> nativeWaveAvailable_{};
    std::array<float,kParamCount> last_{},snapshot_{},normalized_{};
    double lastTempo_=-1,width_=1,widthDecay_=0,hostRate_=48000;
    bool ready_=false,wasPlaying_=false;
    bool filtersReady_=false,wavesReady_=false,classicReady_=false,arpReady_=false,envelopeReady_=false;
    std::array<std::atomic<bool>,kParamCount> pendingHostUpdates_{};
    std::array<std::atomic<float>,kParamCount> visualObserved_{};
    inline static constexpr auto kVisualPointOffsets=[] {
        std::array<int,kParamCount> result{};
        for(auto& point:result)point=-1;
        for(size_t point=0;point<kVisualBank0.size();++point) {
            result[size_t(kVisualBank0[point])]=int(point);result[size_t(kVisualBank1[point])]=int(point);
        }
        return result;
    }();
    inline static constexpr auto kWorkerVisualParameters=[] {
        std::array<bool,kParamCount> result{};
        for(const int index:kVisualBank0)result[size_t(index)]=true;
        for(const int index:kVisualBank1)result[size_t(index)]=true;
        for(const int index:kScopeWindowParameters)result[size_t(index)]=true;
        result[kVisualFrameIndex]=true;return result;
    }();
    int hostUpdateCursor_=0;
    std::atomic<bool> hostReady_{false};
    std::atomic<double> visualTempo_{120};
    std::atomic<int> resourceStatus_{0};
    std::array<std::array<float,virion_visual::visualCount>,2> visualBuffers_{};
    std::array<std::array<float,3>,2> visualWindows_{};
    // Worker-owned transfer: 0 idle, 1 delivering notifications, 5 computing.
    std::atomic<uint64_t> visualEpoch_{0},visualFrameEpoch_{0};
    std::atomic<uint64_t> visualRevision_{0},visualPublishedRevision_{~uint64_t(0)};
    std::atomic<int> visualTransferState_{0};
#ifdef VIRION_ADAPTER_TEST
    std::atomic<uint64_t> visualWorkerTicks_{0};
    void (*parameterObserver_)(int)=nullptr;
#endif
    std::atomic<bool> stopVisuals_{false},visualDirty_{true};
    std::atomic<double> visualRate_{48000};
    std::thread visualThread_;
};

// Keep all SDK lifecycle behavior in its dispatcher. Only its two bulk input
// operations need a Virion scope so restored command controls stay inert while
// the SDK performs its ordinary, nontransactional scalar parameter restoration.
static VstIntPtr virionDispatcher(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr value,void* ptr,float opt) {
    if((opcode==effSetChunk || opcode==effSetProgram) && effect && effect->object) {
        auto& plugin=*static_cast<Virion*>(mpc::detail::self(effect));
        Virion::ChoiceRestoreScope scope(plugin);
        return mpc::detail::dispatcher(effect,opcode,index,value,ptr,opt);
    }
    return mpc::detail::dispatcher(effect,opcode,index,value,ptr,opt);
}
static AEffect* createVirionSdkEffect(audioMasterCallback host) MPC_PLUGIN_ENTRY_BODY(Virion)
[[maybe_unused]] static AEffect* createVirionEffect(audioMasterCallback host) {
    auto* effect=createVirionSdkEffect(host);
    if(effect)effect->dispatcher=&virionDispatcher;
    return effect;
}
#ifndef VIRION_ADAPTER_TEST
extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host) {return createVirionEffect(host);}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) {return VSTPluginMain(host);}
#endif
#endif
