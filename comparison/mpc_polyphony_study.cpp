// Virion-specific SDK study adapter. Build with the pinned audio headers first,
// then the separately recorded DSP Lab profiling/pacing study headers.
#define VIRION_ADAPTER_TEST
#include <Virion.cpp>
#include <dsp_lab/runtime_pacing.hpp>
#include <algorithm>
#include <array>
#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using Clock=dsp_lab::profile::ThreadClock;
using Session=dsp_lab::profile::Session<4,4,1024>;
constexpr unsigned rate=44100;
constexpr std::array<int,16> chord{{48,50,52,53,55,57,59,60,62,64,65,67,69,71,72,74}};

struct Instance {
    AEffect* effect=nullptr;
    VstTimeInfo time{};
    Instance() {
        effect=createVirionEffect(&callback);
        if(!effect)throw std::runtime_error("VST factory failed");
        effect->user=this;
        dispatch(effOpen);
    }
    ~Instance(){if(effect)dispatch(effClose);}
    Instance(const Instance&)=delete;
    Instance& operator=(const Instance&)=delete;
    static VstIntPtr callback(AEffect* effect,VstInt32 opcode,VstInt32,VstIntPtr,void*,float) {
        if(opcode==audioMasterVersion)return 2400;
        if(opcode==audioMasterGetTime && effect && effect->user)
            return reinterpret_cast<VstIntPtr>(&static_cast<Instance*>(effect->user)->time);
        return 0;
    }
    VstIntPtr dispatch(VstInt32 op,int index=0,VstIntPtr value=0,void* data=nullptr,float option=0) {
        return effect->dispatcher(effect,op,index,value,data,option);
    }
    Virion& plugin(){return *static_cast<Virion*>(effect->object);}
    void setting(int canonical,bool enabled) {
        const int host=plugin().hostParameter(canonical);
        if(host<0 || host>=effect->numParams)throw std::runtime_error("missing study setting");
        effect->setParameter(effect,host,enabled?1.f:0.f);
    }
    void notes(bool on,unsigned count,int offset) {
        // VST2 specifies a variable-length pointer tail, although its header
        // declares two entries. This is an aligned full-sized host allocation.
        struct Events {VstInt32 numEvents=0;VstIntPtr reserved=0;VstEvent* events[16]{};} events;
        static_assert(offsetof(Events,events)==offsetof(VstEvents,events));
        std::array<VstMidiEvent,16> midi{};
        events.numEvents=VstInt32(count);
        for(unsigned i=0;i<count;++i) {
            auto& event=midi[i];event.type=kVstMidiType;event.byteSize=sizeof(event);
            event.deltaFrames=offset;event.midiData[0]=char(on?0x90:0x80);
            event.midiData[1]=char(chord[i]);event.midiData[2]=char(on?100:0);
            events.events[i]=reinterpret_cast<VstEvent*>(&event);
        }
        dispatch(effProcessEvents,0,0,&events);
    }
};

int integer(const char* input,int low,int high) {
    const std::string text(input);std::size_t used=0;
    const int value=std::stoi(text,&used);
    if(used!=text.size() || value<low || value>high)throw std::runtime_error("invalid study argument");
    return value;
}
}

int runStudy(int argc,char** argv) {
  try {
    const bool pcm=argc==10 && std::string(argv[9])=="--pcm";
    if(argc!=9 && !pcm)throw std::runtime_error("program requested-notes block frames worker adaptive paced instrumented [--pcm]");
    const int program=integer(argv[1],0,255),requested=integer(argv[2],1,16);
    const int block=integer(argv[3],1,512),frames=integer(argv[4],4410,44100*60);
    const bool worker=integer(argv[5],0,1),adaptive=integer(argv[6],0,1);
    const bool paced=integer(argv[7],0,1),instrumented=integer(argv[8],0,1);
    if(pcm && (worker || paced || instrumented))throw std::runtime_error("PCM oracle is synchronous, unpaced and uninstrumented");
    if(std::getenv("VIRION_SYNC_HOST_TEST"))throw std::runtime_error("offline override would disable the worker study");
    auto instance=std::make_unique<Instance>();
    auto& plugin=instance->plugin();
    if(plugin.numPrograms()!=256)throw std::runtime_error("study requires the two original EDM banks only");
    instance->dispatch(effSetProgram,0,program);
    if(instance->dispatch(effGetProgram)!=program || plugin.currentProgram()!=program)
        throw std::runtime_error("factory program selection did not read back");
    instance->setting(kEngineThreadIndex,worker);instance->setting(kAdaptivePolyphonyIndex,adaptive);
    instance->time.sampleRate=rate;instance->time.tempo=120;
    instance->time.flags=kVstTempoValid|kVstTransportPlaying;
    instance->dispatch(effSetSampleRate,0,0,nullptr,float(rate));
    instance->dispatch(effSetBlockSize,0,block);
    instance->dispatch(effMainsChanged,0,1);
    const int latency=instance->effect->initialDelay;
    const int warmup=std::min(int(rate/10),frames/5);
    const int offFrame=frames*7/10;
    const int end=frames+latency+block; // Explicit final host-latency drain.
    std::array<float,512> left{},right{};
    float* outputs[]{left.data(),right.data()};
    auto session=std::make_unique<Session>();
    Session::Config config;config.directory=".";config.buildTag="virion-polyphony-screen";
    config.contextNames={{"warmup","keys-held","keys-released","latency-drain"}};
    config.settingNames={{"requested_keys","adaptive","worker","program"}};
    config.retainedWindows=0;
    session->configure(config); // Clock calibration and labels, outside pacing.
    dsp_lab::profile::AbsoluteFramePacer<> pacer;
    dsp_lab::profile::ScheduledSummary schedule;
    unsigned zeroBlocks=0,nonfinite=0;
    std::uint64_t directPeakNotes=0,directPeakSynthesis=0;
    bool readyObserved=false;
    const auto processBegin=Clock::processNow();
    if(paced && !pacer.reset(rate))throw std::runtime_error("pacer reset failed");
    for(int first=0;first<end;) {
        const auto count=std::min(block,end-first);
        const unsigned phase=first<warmup?0:first<offFrame?1:first<frames?2:3;
        dsp_lab::profile::ScheduledBlock scheduled;
        if(paced && !pacer.begin(unsigned(count),scheduled))throw std::runtime_error("pacer begin failed");
        if(first<=warmup && first+count>warmup)instance->notes(true,unsigned(requested),warmup-first);
        if(first<=offFrame && first+count>offFrame)instance->notes(false,unsigned(requested),offFrame-first);
        if(instrumented) {
            auto audio=session->audio(unsigned(count),rate);
            audio.context(phase,{{double(requested),double(adaptive),double(worker),double(program)}});
            instance->effect->processReplacing(instance->effect,nullptr,outputs,count);
        } else instance->effect->processReplacing(instance->effect,nullptr,outputs,count);
        if(paced) {
            dsp_lab::profile::ScheduledObservation observed;
            if(!pacer.finish(observed) || !schedule.add(observed))throw std::runtime_error("pacer observation rejected");
        }
        if(pcm) {
            if(std::fwrite(left.data(),sizeof(float),size_t(count),stdout)!=size_t(count) ||
               std::fwrite(right.data(),sizeof(float),size_t(count),stdout)!=size_t(count))
                throw std::runtime_error("PCM oracle output failed");
        }
        // Output validation/observer draining are host work after the measured
        // callback. They can still delay the next scheduled host callback.
        bool zero=true;
        for(int i=0;i<count;++i) {
            zero=zero && left[size_t(i)]==0.f && right[size_t(i)]==0.f;
            nonfinite+=!std::isfinite(left[size_t(i)]) || !std::isfinite(right[size_t(i)]);
        }
        zeroBlocks+=zero;
        readyObserved=readyObserved||plugin.ready();
        if(!worker) {
            const auto notes=std::uint64_t(plugin.activeVoices());
            directPeakNotes=std::max(directPeakNotes,notes);
            directPeakSynthesis=std::max(directPeakSynthesis,notes*unsigned(plugin.audiblePatch().unison));
        }
        session->drain();
        first+=count;instance->time.samplePos=first;
    }
    const auto processEnd=Clock::processNow();
    // Never wait between paced callbacks. Only the final readback waits for
    // outstanding work, outside the process interval and output-delivery test.
    const auto grace=Clock::now();
    if(!grace.wallValid)throw std::runtime_error("grace clock unavailable");
    while(!plugin.engineWorkerIdleForTest()) {
        auto now=Clock::now();
        if(!now.wallValid || now.wall-grace.wall>3000000000ull)throw std::runtime_error("worker did not quiesce");
        if(!dsp_lab::profile::MonotonicWait<>::until(now.wall+100000,now))throw std::runtime_error("grace wait failed");
    }
    const auto delivery=plugin.engineThreadDiagnosticsForTest();
    if((worker && delivery.submitted==0) || (!worker && delivery.submitted!=0) ||
       delivery.submitted!=delivery.completed)
        throw std::runtime_error("requested worker mode or quiescent completion was not observed");
    const auto patch=plugin.audiblePatch();
    const auto budget=virion::estimatePolyphonyBudget(patch);
    const auto process=dsp_lab::profile::between(processBegin,processEnd);
    readyObserved=readyObserved||plugin.ready();
    if(session->droppedRecords() || session->invalidRecords() || nonfinite || !readyObserved ||
       plugin.getInt(kResourceStatusIndex)!=0)
        throw std::runtime_error("invalid observer/resource/audio result: dropped="+std::to_string(session->droppedRecords())+
            " invalid="+std::to_string(session->invalidRecords())+" nonfinite="+std::to_string(nonfinite)+
            " ready="+std::to_string(readyObserved)+" resource="+std::to_string(plugin.getInt(kResourceStatusIndex)));
    if(pcm) {
        // Explicit causal scalars only; never object padding or clock values.
        const std::array<std::uint64_t,8> state{{unsigned(program),unsigned(requested),
            unsigned(patch.unison),unsigned(patch.keyMode),directPeakNotes,directPeakSynthesis,
            plugin.activeVoices(),plugin.activeVoices()*unsigned(patch.unison)}};
        if(std::fwrite(state.data(),sizeof(state[0]),state.size(),stdout)!=state.size())
            throw std::runtime_error("PCM oracle state output failed");
        return 0;
    }
    std::cout<<std::setprecision(17)<<"{\"program\":"<<program<<",\"name\":";
    dsp_lab::profile::jsonString(std::cout,plugin.programName(program));
    std::cout<<",\"readback_program\":"<<instance->dispatch(effGetProgram)
      <<",\"requested_notes\":"<<requested<<",\"unison_voices_per_note\":"<<int(patch.unison)
      <<",\"key_mode\":"<<int(patch.keyMode)<<",\"arp_mode\":"<<int(patch.arpeggiator.mode)
      <<",\"block\":"<<block<<",\"rate\":"<<rate<<",\"frames\":"<<frames
      <<",\"latency\":"<<latency<<",\"total_host_frames\":"<<end
      <<",\"worker\":"<<worker<<",\"adaptive\":"<<adaptive<<",\"paced\":"<<paced
      <<",\"instrumented\":"<<instrumented<<",\"relative_complexity\":"<<budget.relativeComplexity()
      <<",\"note_budget\":"<<(adaptive?budget.noteLimit(16):16)
      <<",\"zero_blocks\":"<<zeroBlocks<<",\"nonfinite_stereo_frames\":"<<nonfinite
      <<",\"sampled_peak_notes\":"<<(worker?delivery.peakActiveNotes:directPeakNotes)
      <<",\"sampled_final_notes\":"<<(worker?delivery.finalActiveNotes:plugin.activeVoices())
      <<",\"sampled_peak_synthesis_voices\":"<<(worker?delivery.peakSynthesisVoices:directPeakSynthesis)
      <<",\"sampled_final_synthesis_voices\":"<<(worker?delivery.finalSynthesisVoices:plugin.activeVoices()*unsigned(patch.unison))
      <<",\"submitted\":"<<delivery.submitted<<",\"completed\":"<<delivery.completed
      <<",\"expected_frames\":"<<delivery.expectedFrames<<",\"delivered_frames\":"<<delivery.deliveredFrames
      <<",\"missing_frames\":"<<delivery.missingFrames<<",\"missing_callbacks\":"<<delivery.missingCallbacks
      <<",\"stale_frames\":"<<delivery.staleFrames<<",\"rejected_requests\":"<<delivery.rejectedRequests
      <<",\"rejected_frames\":"<<delivery.rejectedFrames<<",\"dropped_response_frames\":"<<delivery.droppedResponseFrames
      <<",\"scheduled_callbacks\":"<<schedule.samples<<",\"scheduled_starts_late\":"<<schedule.startsLate
      <<",\"scheduled_exits_after_deadline\":"<<schedule.exitsAfterDeadline
      <<",\"scheduled_execution_overruns\":"<<schedule.executionOverruns
      <<",\"max_start_lateness_ns\":"<<schedule.maxStartLatenessNs
      <<",\"max_exit_lateness_ns\":"<<schedule.maxExitLatenessNs
      <<",\"interval_process_wall_ns\":";
    dsp_lab::profile::jsonNumber(std::cout,double(process.wall),process.wallValid);
    std::cout<<",\"interval_process_cpu_ns\":";
    dsp_lab::profile::jsonNumber(std::cout,double(process.cpu),process.cpuValid);
    std::cout<<",\"observer\":"<<session->json(false,true)<<"}\n";
    return 0;
  } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 2;}
}

int main(int argc,char** argv) {
    if(argc==2 && std::string(argv[1])=="--exact-bank") {
        for(unsigned program=0;program<256;++program) {
            const auto cell=[&](unsigned requested,unsigned block,unsigned frames) {
                std::array<std::string,10> arguments{{"virion-exact-bank",std::to_string(program),
                    std::to_string(requested),std::to_string(block),std::to_string(frames),"0","0","0","0","--pcm"}};
                std::array<char*,10> pointers{};
                for(size_t i=0;i<pointers.size();++i)pointers[i]=arguments[i].data();
                return runStudy(int(pointers.size()),pointers.data());
            };
            const int ordinary=cell(4,128,44100);
            if(ordinary)return ordinary;
            // Fixed prospective stride, independent of any measured outcome.
            if(program%16==0) {
                const int dense=cell(16,32,22050);
                if(dense)return dense;
            }
        }
        return 0;
    }
    return runStudy(argc,argv);
}
