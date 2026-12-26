// Virion-only deadline workload adapter. The SDK ABI/lifecycle/test counters
// are reused from the maintained fixture; DSP Lab owns clocks and cadence.
// Compile VIRION_DEADLINE_FIXTURE as the intended source tree's absolute test.
#ifndef VIRION_DEADLINE_FIXTURE
#error "Define VIRION_DEADLINE_FIXTURE to tests/mpc_engine_thread_test.cpp"
#endif
#define main virion_existing_engine_thread_test_main
#include VIRION_DEADLINE_FIXTURE
#undef main
#include <dsp_lab/callback_cadence.hpp>
#include <dsp_lab/runtime_profile.hpp>
#include <dsp_lab/capture_pcm.hpp>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace {
using DeadlineClock = dsp_lab::benchmark::CallbackCadence::Clock;
using DeadlineStats = Virion::EngineThreadDiagnostics;
struct DeadlineRow {
    uint64_t ordinal=0,frame=0,wall=0,cpu=0;
    int64_t scheduled=0,wake=0,entry=0,finish=0,deadline=0;
    uint64_t expected=0,delivered=0,missing=0,missingCallbacks=0,pending=0,rescuedBlocks=0;
    uint64_t activeNotes=0,activeSynthesisVoices=0;
    uint32_t playbackDelay=0;
    bool main=false,cpuValid=false,wallValid=false;
};
int64_t ticks(DeadlineClock::time_point t) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}
int canonical(Virion& plugin,const char* id) {
    for(int i=0;i<kParamCount;++i)if(plugin.param(i).id==id)return i;
    throw std::runtime_error(std::string("No canonical parameter: ")+id);
}
void sendDeadlineChord(Instance& instance,int notes,bool down) {
    std::array<VstMidiEvent,16> midi{};
    // VstEvents declares two trailing pointers. Use an ABI-compatible expanded
    // payload instead of indexing that declared array beyond its C++ bounds.
    struct Events16 {VstInt32 numEvents=0;VstIntPtr reserved=0;VstEvent* events[16]{};} events;
    static_assert(offsetof(Events16,events)==offsetof(VstEvents,events),"VST event pointer ABI");
    events.numEvents=notes;
    for(int i=0;i<notes;++i) {
        auto& m=midi[size_t(i)];m.type=kVstMidiType;m.byteSize=sizeof(m);
        m.deltaFrames=down?7:0;m.midiData[0]=down?char(0x90):char(0x80);
        m.midiData[1]=char(48+i);m.midiData[2]=down?100:0;
        events.events[i]=reinterpret_cast<VstEvent*>(&m);
    }
    instance.dispatch(effProcessEvents,0,0,&events);
}
void deadlinePatch(Instance& instance,const std::string& scenario,int unison) {
    auto& plugin=instance.virion();
    if(scenario.rfind("factory",0)==0) {
        const int program=std::stoi(scenario.substr(7));
        check(program>=0 && program<256,"factory index in original bank");
        instance.dispatch(effSetProgram,0,program);
        check(plugin.currentProgram()==program,"factory program selected through SDK dispatcher");
        plugin.set(canonical(plugin,"unison"),float(unison));
        return;
    }
    virion::Patch patch;
    patch.unison=virion::UnisonCount(unison);patch.gain=.025;
    patch.amplitude={.002,.02,.8,.08};patch.filterEnvelope={.003,.12,.2,.04};
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::lowpass24;
    patch.cutoffHz=3800;patch.cutoff2Hz=2400;patch.resonanceQ=patch.resonance2Q=.8;
    patch.ti2ClassicFilters=false;
    if(scenario=="classic" || scenario=="classic-sine") {
        patch.oscillator1=patch.oscillator2=virion::Waveform::classic;
        patch.classicWaveIds={{1,0,0}};
        patch.classicShapes=scenario=="classic-sine"?std::array<double,3>{0,0,0}:std::array<double,3>{.37,.81,0};
        if(scenario=="classic-sine")patch.classicWaveIds={{0,0,0}};
    } else if(scenario=="sine") {
        patch.oscillator1=patch.oscillator2=virion::Waveform::sine;
        patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;
    } else if(scenario=="hypersaw") {
        patch.oscillator1=patch.oscillator2=virion::Waveform::saw;
        patch.ti2HyperSaw={{true,true,false}};patch.hyperDensity={{127,127,0}};
        patch.hyperSpread={{70,70,0}};
    } else throw std::runtime_error("Unknown Virion scenario");
    const auto values=valuesForPatch(patch);
    const Virion::ChoiceRestoreScope scope(plugin);
    for(int i=0;i<kParamCount;++i)plugin.set(i,values[size_t(i)]);
}
void printDeadlineStats(const DeadlineStats& s) {
    std::cout<<"{\"submitted\":"<<s.submitted<<",\"completed\":"<<s.completed
      <<",\"expected_frames\":"<<s.expectedFrames<<",\"delivered_frames\":"<<s.deliveredFrames
      <<",\"missing_frames\":"<<s.missingFrames<<",\"missing_callbacks\":"<<s.missingCallbacks
      <<",\"stale_frames\":"<<s.staleFrames<<",\"rejected_requests\":"<<s.rejectedRequests
      <<",\"rejected_frames\":"<<s.rejectedFrames<<",\"dropped_response_frames\":"<<s.droppedResponseFrames
      <<",\"peak_active_notes\":"<<s.peakActiveNotes<<",\"final_active_notes\":"<<s.finalActiveNotes
      <<",\"peak_synthesis_voices\":"<<s.peakSynthesisVoices<<",\"final_synthesis_voices\":"<<s.finalSynthesisVoices
      <<",\"requests_with_voice_steals\":"<<s.requestsWithVoiceSteals
      <<",\"worker_render_ns\":"<<s.renderNanoseconds<<",\"worker_render_over_period\":"<<s.renderOverPeriod
      <<",\"expired_requests_coalesced\":"<<s.expiredRequestsCoalesced
      <<",\"expired_frames_skipped\":"<<s.expiredFramesSkipped<<",\"playback_delay\":"<<s.playbackDelay<<'}';
}
}

int main(int argc,char** argv)try {
    if(argc!=15)throw std::runtime_error("usage: probe scenario rate delivered configured unison notes callbacks warmup adaptive workers paced|qualify held|retrigger|live rows.csv audio.f32");
    const std::string scenario=argv[1],mode=argv[11],pattern=argv[12];
    const int rate=std::stoi(argv[2]),frames=std::stoi(argv[3]),configured=std::stoi(argv[4]);
    const int unison=std::stoi(argv[5]),notes=std::stoi(argv[6]),callbacks=std::stoi(argv[7]),warmup=std::stoi(argv[8]);
    const int adaptive=std::stoi(argv[9]),workers=std::stoi(argv[10]);
    check((rate==44100||rate==48000) && (frames==32||frames==128) &&
          (configured==32||configured==128) && frames<=configured,"declared geometry");
    check(unison>=1 && unison<=8 && notes>=1 && notes<=16 && callbacks>0 && callbacks<=50000 &&
          warmup>=0 && warmup<=5000 && (adaptive==0||adaptive==1) && (workers==1||workers==2||workers==4),"declared workload bounds");
    check(mode=="paced"||mode=="qualify","mode is paced or untimed lockstep qualification");
    check(pattern=="held"||pattern=="retrigger"||pattern=="live","declared MIDI/control pattern");
    check(std::getenv("VIRION_SYNC_HOST_TEST")==nullptr,"do not replace worker with SDK offline bypass");
    const bool paced=mode=="paced";
    Instance instance;auto& plugin=instance.virion();
    deadlinePatch(instance,scenario,pattern=="live"?1:unison);
    plugin.set(kAdaptivePolyphonyIndex,float(adaptive));
    plugin.set(kEngineWorkerCountIndex,workers==1?0.f:workers==2?1.f:2.f);
    instance.start(rate,configured,true);
    check(plugin.nativeOscillatorsReady(),"native resource tables loaded before callback stream");
    const int latency=instance.effect->initialDelay;
    const int count=callbacks+warmup;
    std::vector<DeadlineRow> rows(static_cast<size_t>(count));
    std::vector<float> pcmLeft(size_t(count)*frames),pcmRight(size_t(count)*frames);
    std::array<float,maxFrames> left{},right{};float* outputs[]{left.data(),right.data()};
    const auto period=std::chrono::duration_cast<DeadlineClock::duration>(
        std::chrono::duration<double>(double(frames)/rate));
    dsp_lab::benchmark::CallbackCadence cadence(period,DeadlineClock::now()+std::chrono::milliseconds(2));
    DeadlineStats beforeMain{};
    const auto processStart=dsp_lab::profile::ThreadClock::processNow();
    uint64_t executionOverruns=0,finishMisses=0,invalidWall=0,invalidCpu=0;
    for(int block=0;block<count;++block) {
        auto& row=rows[size_t(block)];row.ordinal=uint64_t(block);row.frame=uint64_t(block)*frames;row.main=block>=warmup;
        const int mainIndex=block-warmup;
        // Prepare MIDI/control outside processReplacing. The absolute deadline
        // still accounts for this work; the callback execution span does not.
        if(block==warmup){beforeMain=plugin.engineThreadDiagnosticsForTest();sendDeadlineChord(instance,notes,true);}
        if(pattern=="live" && mainIndex==callbacks/3)plugin.set(canonical(plugin,"unison"),float(unison));
        if(pattern=="retrigger" && mainIndex>0) {
            if(mainIndex%(rate/(4*frames))==0)sendDeadlineChord(instance,notes,false);
            if(mainIndex%(rate/(4*frames))==1)sendDeadlineChord(instance,notes,true);
        }
        dsp_lab::benchmark::CallbackRelease release{};
        if(paced)release=cadence.wait();
        const auto entry=DeadlineClock::now();
        const auto before=plugin.engineThreadDiagnosticsForTest();
        const auto rescuedBefore=plugin.rescuedBlocksForTest();
        const auto start=dsp_lab::profile::ThreadClock::now();
        instance.effect->processReplacing(instance.effect,nullptr,outputs,frames);
        const auto elapsed=dsp_lab::profile::between(start,dsp_lab::profile::ThreadClock::now());
        const auto finish=DeadlineClock::now();
        const auto after=plugin.engineThreadDiagnosticsForTest();
        row.wall=elapsed.wall;row.cpu=elapsed.cpu;row.wallValid=elapsed.wallValid;row.cpuValid=elapsed.cpuValid;
        row.entry=ticks(entry);row.finish=ticks(finish);
        if(paced){row.scheduled=ticks(release.scheduled);row.wake=ticks(release.actual);row.deadline=ticks(release.deadline);}
        row.expected=after.expectedFrames-before.expectedFrames;row.delivered=after.deliveredFrames-before.deliveredFrames;
        row.missing=after.missingFrames-before.missingFrames;row.missingCallbacks=after.missingCallbacks-before.missingCallbacks;
        row.pending=after.submitted>=after.completed?after.submitted-after.completed:0;row.playbackDelay=after.playbackDelay;
        row.rescuedBlocks=plugin.rescuedBlocksForTest()-rescuedBefore;
        row.activeNotes=after.finalActiveNotes;row.activeSynthesisVoices=after.finalSynthesisVoices;
        executionOverruns+=elapsed.wallValid && double(elapsed.wall)>double(frames)*1e9/rate;
        finishMisses+=paced && finish>release.deadline;invalidWall+=!elapsed.wallValid;invalidCpu+=!elapsed.cpuValid;
        std::copy_n(left.data(),frames,pcmLeft.data()+size_t(block)*frames);
        std::copy_n(right.data(),frames,pcmRight.data()+size_t(block)*frames);
        instance.clock.samplePos+=frames;
        if(!paced)instance.waitForWorker(); // correctness only, never a paced benchmark
    }
    const auto processElapsed=dsp_lab::profile::between(processStart,dsp_lab::profile::ThreadClock::processNow());
    instance.waitForWorker(); // coherent final partition, outside timed callback stream
    const auto final=plugin.engineThreadDiagnosticsForTest();
    check(final.expectedFrames==final.deliveredFrames+final.missingFrames,"complete delivery partition");
    check(final.submitted==final.completed,"all requests completed before final observation");
    check(plugin.ready(),"resource/patch readiness");
    bool finite=true;double peak=0;
    for(const auto* channel:{&pcmLeft,&pcmRight})for(float sample:*channel){finite=finite&&std::isfinite(sample);peak=std::max(peak,std::abs(double(sample)));}
    check(finite,"finite output");
    std::ofstream csv(argv[13]);
    csv<<"ordinal,frame,main,scheduled_ns,wake_ns,entry_ns,finish_ns,deadline_ns,wall_ns,cpu_ns,wall_valid,cpu_valid,expected,delivered,missing,missing_callbacks,pending_best_effort,playback_delay,rescued_blocks,active_notes_best_effort,synthesis_voices_best_effort\n";
    for(const auto& r:rows)csv<<r.ordinal<<','<<r.frame<<','<<r.main<<','<<r.scheduled<<','<<r.wake<<','<<r.entry<<','<<r.finish<<','<<r.deadline<<','<<r.wall<<','<<r.cpu<<','<<r.wallValid<<','<<r.cpuValid<<','<<r.expected<<','<<r.delivered<<','<<r.missing<<','<<r.missingCallbacks<<','<<r.pending<<','<<r.playbackDelay<<','<<r.rescuedBlocks<<','<<r.activeNotes<<','<<r.activeSynthesisVoices<<'\n';
    csv.close();check(bool(csv),"callback CSV write");
    std::FILE* pcm=std::fopen(argv[14],"wb");check(pcm,"PCM file open");
    const bool wrote=dsp_lab::capture::writePlanarFloat32(pcm,pcmLeft.data(),pcmRight.data(),pcmLeft.size());
    const int closed=std::fclose(pcm);check(wrote&&closed==0,"PCM file write");
    std::cout<<std::setprecision(17)<<"{\"scenario\":";dsp_lab::profile::jsonString(std::cout,scenario);
    std::cout<<",\"mode\":";dsp_lab::profile::jsonString(std::cout,mode);
    std::cout<<",\"pattern\":";dsp_lab::profile::jsonString(std::cout,pattern);
    std::cout<<",\"rate\":"<<rate<<",\"delivered_block\":"<<frames<<",\"configured_block\":"<<configured
      <<",\"period_ns\":"<<std::chrono::duration_cast<std::chrono::nanoseconds>(period).count()
      <<",\"unison_requested\":"<<unison<<",\"notes_requested\":"<<notes<<",\"workers\":"<<workers
      <<",\"adaptive\":"<<adaptive<<",\"callbacks\":"<<callbacks<<",\"warmup_callbacks\":"<<warmup
      <<",\"shared_unison_filter_policy\":"<<(Virion::sharedUnisonFilterPolicy?"true":"false")
      <<",\"native_neon_policy\":"<<(virion::Engine::supportsNeonVoiceBatching()?"true":"false")
      <<",\"audible_unison_final\":"<<int(plugin.audiblePatch().unison)
      <<",\"latency_reported\":"<<latency<<",\"canonical_parameters\":"<<kParamCount
      <<",\"advertised_parameters\":"<<instance.effect->numParams<<",\"native_resources_loaded\":"<<(plugin.nativeOscillatorsReady()?"true":"false")
      <<",\"note_limit_per_bank\":"<<plugin.noteLimitPerBankForTest()<<",\"active_banks\":"<<plugin.activeVoiceBanksForTest()
      <<",\"execution_overruns_including_warmup\":"<<executionOverruns<<",\"finish_deadline_misses_including_warmup\":"<<finishMisses
      <<",\"invalid_wall_clocks\":"<<invalidWall<<",\"invalid_cpu_clocks\":"<<invalidCpu
      <<",\"process_wall_ns\":"<<processElapsed.wall<<",\"process_cpu_ns\":"<<processElapsed.cpu
      <<",\"process_cpu_valid\":"<<(processElapsed.cpuValid?"true":"false")<<",\"peak\":"<<peak
      <<",\"callback_rescued_blocks\":"<<plugin.rescuedBlocksForTest()
      <<",\"worker_before_main\":";printDeadlineStats(beforeMain);std::cout<<",\"worker_final\":";printDeadlineStats(final);
    std::cout<<",\"limits\":\"Test-instrumented real SDK wrapper; live pending count is best effort, not queue wait latency; no hard realtime/hardware guarantee\"}\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<"Virion deadline probe: "<<error.what()<<'\n';return 1;
}
