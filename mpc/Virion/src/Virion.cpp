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
#include <array>
#include <cstdio>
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
        i.uniqueId=MPC_FOURCC('F','h','V','r');i.version=106;
        i.isInstrument=true;i.numInputs=0;i.numOutputs=2;
        return i;
    }
    Virion():mpc::Plugin(makeInfo()) {
        for(auto& pending:pendingHostUpdates_)pending.store(false);
        for(auto& selected:pendingWavetableSelection_)selected.store(false);
        declareParameters(*this);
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
    void parameterChanged(int index,float) override {
        if(!loadingBrowser_ && index!=publishingParameter_.load()) {
            for(size_t osc=0;osc<2;++osc)if(index==kClassicKeyFollowParameters[osc])pendingClassicFollow_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kSourceTypeParameters[osc])pendingSourceType_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kOscillatorTypeParameters[osc])pendingOscillatorType_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableSharpnessParameters[osc])pendingNativeWavetableControl_[osc].store(true);
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableNativeOptInParameters[osc])pendingWavetableOptInState_[osc].store(true);
            if(index==kTI2WaveFMAmountIndex)pendingNativeWavetableControl_[1].store(true);
            if(index==kWavetableFMModeUIIndex){pendingWavetableFMMode_.store(true);pendingNativeWavetableControl_[1].store(true);}
            for(size_t osc=0;osc<3 && !syncingClassic_.load();++osc) {
                if(index==kClassicUIShapeParameters[osc])pendingClassicShape_[osc].store(true);
                if(index==kClassicUIWidthParameters[osc])pendingClassicWidth_[osc].store(true);
                if(index==kClassicDualParameters[osc])pendingClassicDual_[osc].store(true);
            }
            for(size_t osc=0;osc<3;++osc)if(index==kWavetableIdParameters[osc] || index==kWavetablePositionParameters[osc] || index==kWavetableInterpolateParameters[osc] || (index==kWavetableOpenParameters[osc] && getBool(index)))pendingWavetableSelection_[osc].store(true);
            for(size_t row=0;row<kBrowserLoads.size();++row)if(index==kBrowserLoads[row])pendingBrowserRow_.store(int(row));
            if(index==kBrowserNextIndex)pendingBrowserDelta_.fetch_add(1);
            if(index==kBrowserPreviousIndex)pendingBrowserDelta_.fetch_sub(1);
        }
        if(param(index).automatable)visualDirty_.store(true,std::memory_order_release);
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
        engine_.panic();engine_.setSourcePhaseRoutingMask(0);outputRate_.reset();
        visualEpoch_.fetch_add(1,std::memory_order_acq_rel);visualDirty_.store(true,std::memory_order_release);
        visualSettleSamples_=int(hostRate_*.05);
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
        }
        for(size_t osc=0;osc<3;++osc){pendingWavetableOptInState_[osc].store(false);pendingNativeWavetableControl_[osc].store(false);pendingOscillatorType_[osc].store(false);pendingSourceType_[osc].store(false);pendingClassicShape_[osc].store(false);pendingClassicWidth_[osc].store(false);pendingClassicDual_[osc].store(false);}
        pendingWavetableFMMode_.store(false);
        for(auto& pending:pendingClassicFollow_)pending.store(false);
        syncOscillatorTypes(false);
        syncClassicControls(false);
        syncWavetableControls(false);
        last_.fill(std::numeric_limits<float>::quiet_NaN());
        lastTempo_=-1;width_=get(8)*.01;ready_=false;
        pendingBrowserRow_.store(-1);pendingBrowserDelta_.store(0);
        currentProgram_=std::clamp(getInt(kBrowserCurrentIndex),0,numPrograms()-1);
        browserCategory_=getInt(kBrowserCategoryIndex);browserPage_=getInt(kBrowserPageIndex);
        refreshBrowser();
    }
    void process(mpc::ProcessContext& ctx) override {
        if(ctx.numOutputs<2)return;
        processBrowser();
        bool sourceChanged=syncOscillatorTypes(true);
        sourceChanged=syncSourceModes() || sourceChanged;
        syncClassicControls(true);
        for(size_t osc=0;osc<2;++osc)if(pendingClassicFollow_[osc].exchange(false)) {
            if(std::abs(get(kClassicKeyFollowParameters[osc])-32)<=1.00005f)publishParameter(kClassicKeyFollowParameters[osc],32);
            publishParameter(kClassicKeyFollowOverrideParameters[osc],1);
        }
        // The worker computes displays off the audio thread. Publishing its fixed
        // buffer here is allocation/lock free and cannot race host state saving.
        visualSettleSamples_=std::max(0,visualSettleSamples_-ctx.numFrames);
        const int transfer=visualTransferState_.load(std::memory_order_acquire);
        const bool current=visualFrameEpoch_.load(std::memory_order_acquire)==visualEpoch_.load(std::memory_order_acquire);
        if(visualSettleSamples_==0 && (transfer==1 || transfer==3) && !current){visualDirty_.store(true,std::memory_order_release);visualTransferState_.store(0,std::memory_order_release);}
        else if(visualSettleSamples_==0 && transfer==1) {
            const int bank=visualTransferBank_.load();
            const auto& parameters=bank?kVisualBank1:kVisualBank0;
            for(size_t point=0;point<parameters.size();++point)publishParameter(parameters[point],visualBuffers_[size_t(bank)][point]);
            for(size_t osc=0;osc<3;++osc)publishParameter(kScopeWindowParameters[osc],visualWindows_[size_t(bank)][osc]);
            visualTransferState_.store(2,std::memory_order_release);
        } else if(visualSettleSamples_==0 && transfer==3) {
            publishParameter(kVisualFrameIndex,float(visualTransferBank_.load()));
            pendingHostUpdates_[kVisualFrameIndex].store(true,std::memory_order_release);
            visualTransferState_.store(4,std::memory_order_release);
        }
        std::array<bool,3> selectedTables{};bool changed=sourceChanged;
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
            const auto displayPatch=virion::sanitized(patch,visualRate_.load());
            for(size_t f=0;f<2;++f) {
                publishParameter(kFilterAvailableParameters[f],(virion::analogFilterMode(f?displayPatch.filter2Mode:displayPatch.filter1Mode)&&!filtersReady_)?0.f:1.f);
                publishParameter(kFilterCutoffParameters[f],float(f?displayPatch.cutoff2Hz:displayPatch.cutoffHz));
                publishParameter(kFilterQParameters[f],float(f?displayPatch.resonance2Q:displayPatch.resonanceQ));
            }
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
        }
        const double bpm=ctx.transport.tempoValid?ctx.transport.bpm:120;
        if(bpm!=lastTempo_){engine_.setTempo(bpm);lastTempo_=bpm;visualTempo_.store(bpm);visualDirty_.store(true,std::memory_order_release);}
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
#ifdef VIRION_ADAPTER_TEST
    const virion::Patch& audiblePatch() const {return engine_.patch();}
    size_t activeVoices() const {return engine_.activeVoices();}
    unsigned sourcePhaseRoutingMask() const {return engine_.sourcePhaseRoutingMask();}
#endif
    bool formatValue(int index,float plain,std::string& out) override {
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
    bool visualsReady()const{return !visualDirty_.load(std::memory_order_acquire) && visualTransferState_.load(std::memory_order_acquire)==0;}
private:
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
    bool flushHostUpdates() {
        if(!hostReady_.load(std::memory_order_acquire))return false;
        for(int index=0;index<kParamCount;++index)if(index!=kVisualFrameIndex)
            if(pendingHostUpdates_[size_t(index)].exchange(false,std::memory_order_acq_rel) && host_ && effect_)notifyHostParameterChanged(index);
        return true;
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
    void visualWorker() {
        while(!stopVisuals_.load(std::memory_order_relaxed)) {
            const int transfer=visualTransferState_.load(std::memory_order_acquire);
            if(flushHostUpdates() && transfer==2)visualTransferState_.store(3,std::memory_order_release);
            if(transfer==4) {
                if(pendingHostUpdates_[kVisualFrameIndex].exchange(false,std::memory_order_acq_rel) && host_ && effect_)notifyHostParameterChanged(kVisualFrameIndex);
                visualTransferState_.store(0,std::memory_order_release);
            }
            if(browserDisplayDirty_.exchange(false) && hostReady_.load(std::memory_order_acquire))requestDisplayUpdate();
            if(visualTransferState_.load(std::memory_order_acquire)==0 && visualDirty_.load(std::memory_order_acquire)) {
                visualTransferState_.store(5,std::memory_order_release);
                const auto epoch=visualEpoch_.load(std::memory_order_acquire);
                visualDirty_.exchange(false,std::memory_order_acq_rel);
                const int slot=1-getInt(kVisualFrameIndex);
                std::array<float,kParamCount> values{};
                for(const int i:kPatchParameters)values[size_t(i)]=get(i);
                const auto patch=virion::sanitized(makePatch(values),visualRate_.load());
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
                    std::vector<std::complex<double>> spectrum;
                    constexpr double analysisLevel=1./64;
                    if(measured) {
                        spectrum.resize(32768);
                        for(size_t sample=0;sample<spectrum.size();++sample)spectrum[sample]=measuredFilter.process(sample==0?analysisLevel:0,filter?patch.filter2Mode:patch.filter1Mode)/analysisLevel;
                        virion::wave_detail::fft(spectrum,false);
                    }
                    std::array<float,virion_visual::filterPoints> points{};
                    virion_visual::curve(points.data(),virion_visual::filterPoints,[&](int p,int n){
                        const double frequency=20*std::pow(900.0,double(p)/n);
                        double magnitude=virion_visual::response(filter?patch.filter2Mode:patch.filter1Mode,
                            filter?patch.cutoff2Hz:patch.cutoffHz,filter?patch.resonance2Q:patch.resonanceQ,frequency,visualRate_.load(),filter==0 && (patch.ti2Serial6 || patch.filterRouting==virion::FilterRouting::serial6));
                        if(measured) {
                            const double bin=frequency*spectrum.size()/visualRate_.load();
                            const size_t first=std::min(size_t(bin),spectrum.size()/2-1);const double fraction=bin-first;
                            magnitude=std::abs(spectrum[first]*(1-fraction)+spectrum[first+1]*fraction);
                        }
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
                visualFrameEpoch_.store(epoch,std::memory_order_release);
                visualTransferBank_.store(slot);visualTransferState_.store(1,std::memory_order_release);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(24));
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
    std::array<std::atomic<bool>,3> pendingWavetableSelection_{},pendingNativeWavetableControl_{},pendingSourceType_{},pendingOscillatorType_{},pendingClassicShape_{},pendingClassicWidth_{},pendingClassicDual_{};
    std::array<std::atomic<bool>,3> pendingWavetableOptInState_{};
    std::atomic<bool> pendingWavetableFMMode_{false};
    std::array<std::atomic<bool>,2> pendingClassicFollow_{};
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
    std::atomic<bool> hostReady_{false};
    std::atomic<double> visualTempo_{120};
    std::atomic<int> resourceStatus_{0};
    std::array<std::array<float,virion_visual::visualCount>,2> visualBuffers_{};
    std::array<std::array<float,3>,2> visualWindows_{};
    // 0 idle, 1 computed, 2 audio published, 3 host data flushed, 4 selector published, 5 computing.
    std::atomic<uint64_t> visualEpoch_{0},visualFrameEpoch_{0};
    int visualSettleSamples_=0;
    std::atomic<int> visualTransferState_{0},visualTransferBank_{1};
    std::atomic<bool> stopVisuals_{false},visualDirty_{true};
    std::atomic<double> visualRate_{48000};
    std::thread visualThread_;
};

#ifndef VIRION_ADAPTER_TEST
MPC_PLUGIN_ENTRY(Virion)
#endif
