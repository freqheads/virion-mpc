#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "allocation_probe.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <thread>
#include <vector>

namespace {

constexpr int maxFrames = 512;

void check(bool condition, const char* message) {
    if (condition)
        return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}

template <typename Predicate>
bool waitFor(Predicate ready) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do {
        if (ready())
            return true;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    } while (std::chrono::steady_clock::now() < deadline);
    return ready();
}

struct Block {
    std::array<float, maxFrames> left{}, right{};

    bool silent() const {
        const auto zero = [](float sample) { return sample == 0.f; };
        return std::all_of(left.begin(), left.end(), zero) &&
               std::all_of(right.begin(), right.end(), zero);
    }
};

struct Midi {
    int offset;
    unsigned char status, data1, data2;
};

struct Instance {
    AEffect* effect = createVirionEffect(&callback);
    VstTimeInfo clock{};
    std::atomic<unsigned> healthUpdates{0}, healthUpdatesFromAudio{0};
    inline static thread_local bool inAudioCallback = false;

    Instance() {
        check(effect && effect->dispatcher, "open Virion through the VST factory");
        effect->user = this;
        dispatch(effOpen);
    }

    ~Instance() { dispatch(effClose); }
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    Virion& virion() const { return *static_cast<Virion*>(effect->object); }

    static VstIntPtr callback(AEffect* effect, VstInt32 opcode, VstInt32 index,
                              VstIntPtr, void*, float) {
        if (opcode == audioMasterVersion)
            return 2400;
        if (opcode == audioMasterGetTime && effect && effect->user)
            return reinterpret_cast<VstIntPtr>(&static_cast<Instance*>(effect->user)->clock);
        if (opcode == audioMasterAutomate && effect && effect->user) {
            auto& instance = *static_cast<Instance*>(effect->user);
            if (instance.virion().canonicalHostParameter(index) == kSettingsHealthIndex) {
                if (inAudioCallback) instance.healthUpdatesFromAudio.fetch_add(1,std::memory_order_relaxed);
                instance.healthUpdates.fetch_add(1,std::memory_order_release);
            }
        }
        return 0;
    }

    int health() const {
        const int index = virion().hostParameter(kSettingsHealthIndex);
        check(index >= 0 && index < kNativeMpcParameterLimit && index < effect->numParams,
              "Settings health has an addressable native handle");
        return int(virion().param(kSettingsHealthIndex).toPlain(effect->getParameter(effect,index)));
    }

    void waitForDisplay() const {
        const auto tick = virion().visualWorkerTick();
        check(waitFor([&] { return virion().visualWorkerTick() >= tick+2; }),"display worker publishes its next edges");
    }

    VstIntPtr dispatch(VstInt32 opcode, int index = 0, VstIntPtr value = 0,
                       void* data = nullptr, float option = 0) const {
        return effect->dispatcher(effect, opcode, index, value, data, option);
    }

    void requestThread(bool enabled) const {
        const int index = virion().hostParameter(kEngineThreadIndex);
        check(index >= 0 && index < effect->numParams, "Engine Thread is on the host parameter surface");
        effect->setParameter(effect, index, enabled ? 1.f : 0.f);
        check(virion().engineThreadRequested() == enabled, "host option reaches the instance");
    }

    void start(double rate, int blockSize, bool threaded) {
        clock = {};
        clock.sampleRate = rate;
        clock.tempo = 123;
        clock.flags = kVstTransportPlaying | kVstTempoValid;
        requestThread(threaded);
        dispatch(effSetSampleRate, 0, 0, nullptr, float(rate));
        dispatch(effSetBlockSize, 0, blockSize);
        dispatch(effMainsChanged, 0, 1);
    }

    void loadTone() {
        virion::Patch tone;
        tone.oscillator1 = tone.oscillator2 = virion::Waveform::sine;
        tone.filter1Mode = tone.filter2Mode = virion::FilterMode::bypass;
        tone.amplitude = {.002, .051, .8, .076};
        tone.gain = .05;
        const auto values = valuesForPatch(tone);
        const Virion::ChoiceRestoreScope scope(virion());
        for (int index = 0; index < kParamCount; ++index)
            virion().set(index, values[size_t(index)]);
    }

    std::vector<uint8_t> savePreset() const {
        void* data = nullptr;
        const auto length = dispatch(effGetChunk, 1, 0, &data);
        check(length > 0 && data, "save an authored preset through the VST dispatcher");
        const auto* bytes = static_cast<const uint8_t*>(data);
        return {bytes, bytes + length};
    }

    Block process(int frames, std::initializer_list<Midi> midi = {}) {
        check(frames > 0 && frames <= maxFrames && midi.size() <= 2, "test block fits its host buffers");
        Block block;
        if (midi.size()) {
            std::array<VstMidiEvent, 2> bytes{};
            VstEvents events{};
            for (const auto& message : midi) {
                auto& event = bytes[size_t(events.numEvents)];
                event.type = kVstMidiType;
                event.byteSize = sizeof(event);
                event.deltaFrames = message.offset;
                event.midiData[0] = char(message.status);
                event.midiData[1] = char(message.data1);
                event.midiData[2] = char(message.data2);
                events.events[events.numEvents++] = reinterpret_cast<VstEvent*>(&event);
            }
            dispatch(effProcessEvents, 0, 0, &events);
        }
        float* outputs[]{block.left.data(), block.right.data()};
        allocation_probe::allocations = 0;
        allocation_probe::trackAllocations = true;
        inAudioCallback = true;
        effect->processReplacing(effect, nullptr, outputs, frames);
        inAudioCallback = false;
        allocation_probe::trackAllocations = false;
        check(allocation_probe::allocations == 0, "the VST callback does not allocate");
        clock.samplePos += frames;
        return block;
    }

    void waitForWorker() const {
        check(waitFor([&] { return virion().engineWorkerIdleForTest(); }),
              "worker finishes admitted audio within the test timeout");
    }
};

using Stream = std::array<std::vector<float>, 2>;

void append(Stream& stream, const Block& block, int frames) {
    stream[0].insert(stream[0].end(), block.left.begin(), block.left.begin() + frames);
    stream[1].insert(stream[1].end(), block.right.begin(), block.right.begin() + frames);
}

void testAlignedPlayback(double rate, bool requireNative) {
    Instance direct, threaded;
    check(threaded.virion().engineThreadRequested(), "the real factory defaults Engine Thread to On");
    direct.loadTone();
    threaded.loadTone();
    direct.start(rate, maxFrames, false);
    threaded.start(rate, maxFrames, true);
    if (requireNative) {
        check(direct.virion().nativeOscillatorsReady() && threaded.virion().nativeOscillatorsReady(),
              "the actual-resource cohort loads its 48 kHz engine tables");
        if (rate == 44100)
            check(direct.effect->initialDelay > 0, "44.1 kHz actual-resource cohort exercises output SRC");
    }
    const auto delay = threaded.effect->initialDelay - direct.effect->initialDelay;
    check(delay == maxFrames, "the host reports the configured render latency plus existing SRC latency");

    auto preset = direct.savePreset();
    Stream reference, candidate;
    const auto render = [&](int frames, std::initializer_list<Midi> midi = {}) {
        append(reference, direct.process(frames, midi), frames);
        append(candidate, threaded.process(frames, midi), frames);
        threaded.waitForWorker();
    };
    render(37, {{11, 0x90, 60, 104}, {5, 0xb0, 1, 127}});
    // Dispatched in both halves of a callback, including the exact split.
    render(512, {{256, 0x90, 67, 96}, {470, 0xe0, 0, 72}});
    render(1);
    for (const auto* instance : {&direct, &threaded}) {
        instance->virion().set(kAmpParameters[1], 25.f);
        instance->virion().set(kMasterVolumeIndex, kMasterVolumeUnity + 4.f);
    }
    render(64, {{13, 0x80, 60, 0}});
    render(251);
    for (auto* instance : {&direct, &threaded}) {
        instance->clock.tempo = 96;
        instance->clock.flags = kVstTempoValid;
    }
    render(91);
    for (auto* instance : {&direct, &threaded}) {
        check(instance->dispatch(effSetChunk, 1, VstIntPtr(preset.size()), preset.data()),
              "VST preset reload succeeds after held-note and transport edits");
        instance->clock.flags = kVstTransportPlaying | kVstTempoValid;
    }
    check(threaded.virion().engineThreadRequested(), "a preset does not replace the project Engine Thread option");
    render(19, {{3, 0x90, 64, 115}});
    render(333, {{273, 0xb0, 120, 0}});
    render(128, {{51, 0x90, 57, 116}});
    render(255, {{251, 0x80, 57, 0}});
    render(512);
    render(256);

    const size_t compared = reference[0].size() - size_t(delay);
    for (size_t channel = 0; channel < candidate.size(); ++channel) {
        const auto silent = [](float sample) { return sample == 0.f; };
        check(std::all_of(candidate[channel].begin(), candidate[channel].begin() + delay, silent),
              "worker emits silence during its advertised startup latency");
        check(std::any_of(reference[channel].begin(), reference[channel].begin() + compared,
                          [](float sample) { return std::abs(sample) > 1e-6f; }),
              "alignment oracle contains audible output");
        if (std::memcmp(reference[channel].data(), candidate[channel].data() + delay, compared * sizeof(float))) {
            for (size_t frame = 0; frame < compared; ++frame) {
                const float* expected = reference[channel].data() + frame;
                const float* actual = candidate[channel].data() + delay + frame;
                if (std::memcmp(expected, actual, sizeof(float))) {
                    std::cerr << "First shifted difference at " << rate << " Hz, channel " << channel
                              << ", frame " << frame << ": " << *expected << " vs " << *actual << '\n';
                    break;
                }
            }
            check(false, "threaded audio matches the direct path at the reported latency");
        }
    }
    threaded.requestThread(false);
    check(threaded.effect->initialDelay == direct.effect->initialDelay + delay,
          "live preference writes defer the thread change to host resume");
    threaded.dispatch(effMainsChanged);
    threaded.dispatch(effMainsChanged, 0, 1);
    check(threaded.effect->initialDelay == direct.effect->initialDelay,
          "suspend and resume with Engine Thread Off restores unthreaded latency");
    check(!threaded.process(128, {{0, 0x90, 62, 104}}).silent(),
          "direct path sounds during the first callback after deactivation");
}

void testStalledWorker() {
    Instance instance;
    instance.loadTone();
    instance.start(48000, 256, true);
    check(instance.process(256, {{0, 0x90, 60, 100}}).silent(),
          "first worker block is delayed");
    instance.waitForWorker();
    const auto startup=instance.virion().engineThreadDiagnosticsForTest();
    check(startup.submitted==1 && startup.completed==1 && startup.expectedFrames==0 &&
          startup.deliveredFrames==0 && startup.missingFrames==0,
          "declared startup latency is not reported as missing audio");
    instance.waitForDisplay();
    check(instance.health()==0 && instance.healthUpdates==0,"latency lead-in keeps both lights green");
    instance.virion().pauseEngineWorkerForTest(true);
    check(waitFor([&] { return instance.virion().engineWorkerPausedForTest(); }),
          "fault injection pauses the engine worker before consuming requests");

    std::atomic<bool> returned{false};
    bool consumedReadyBlock = false, silentWhenStarved = true;
    std::thread host([&] {
        constexpr int pending = 64;
        for (int block = 0; block < pending + 5; ++block) {
            const auto audio = block == pending ? instance.process(256, {{0, 0x80, 60, 0}})
                                                : instance.process(256);
            if (block == 0)
                consumedReadyBlock = !audio.silent();
            else
                silentWhenStarved &= audio.silent();
        }
        returned.store(true, std::memory_order_release);
    });
    const bool returnedWhilePaused = waitFor([&] { return returned.load(std::memory_order_acquire); });
    instance.virion().pauseEngineWorkerForTest(false);
    host.join();
    check(returnedWhilePaused, "the MPC callback returns with a stalled worker and a full request queue");
    check(consumedReadyBlock && silentWhenStarved, "starvation emits silence after the ready response is consumed");
    instance.waitForWorker();
    check(instance.process(256).silent(), "late queued audio is discarded instead of replayed");
    instance.waitForWorker();
    check(instance.virion().activeVoices() == 0, "overflow recovery clears the voice whose note-off was dropped");
    check(instance.process(256, {{0, 0x90, 55, 107}}).silent(), "new note preserves render latency after recovery");
    instance.waitForWorker();
    check(!instance.process(256).silent(), "the worker renders new notes after recovery");
    instance.waitForWorker();
    const auto delivery=instance.virion().engineThreadDiagnosticsForTest();
    check(delivery.expectedFrames==delivery.deliveredFrames+delivery.missingFrames,
          "delivery counters partition every post-latency frame");
    check(delivery.missingFrames>0 && delivery.missingCallbacks>0 && delivery.rejectedRequests>0 &&
          delivery.rejectedFrames>0 && delivery.staleFrames>0,
          "nonblocking starvation records missing output, rejected work and stale responses");
    check(delivery.peakActiveNotes>=1 && delivery.submitted==delivery.completed,
          "worker telemetry observes actual admitted voices and completed work");
    check(waitFor([&] { return instance.health()==1 && instance.healthUpdates==1; }),
          "missing post-latency output turns only the engine light red");
    check(waitFor([&] { return instance.health()==0 && instance.healthUpdates==2; }),
          "the engine warning expires and publishes its green edge");
    check(instance.healthUpdatesFromAudio==0,"worker starvation sends no health notification from audio");
}

void testSettingsVoiceHealth(bool threaded) {
    Instance instance;
    instance.loadTone();
    instance.virion().set(kAdaptivePolyphonyIndex,0);
    instance.start(48000,256,threaded);
    for(int block=0;block<3;++block) {
        check(instance.process(256).silent(),"idle output is intentionally silent");
        if(threaded)instance.waitForWorker();
    }
    instance.waitForDisplay();
    check(instance.health()==0 && instance.healthUpdates==0,"delivered silence raises no engine warning");

    for(unsigned char note=48; note<64; ++note) {
        instance.process(256,{{0,0x90,note,100}});
        if(threaded)instance.waitForWorker();
    }
    instance.waitForDisplay();
    check(instance.virion().activeVoices()==16 && instance.health()==0 && instance.healthUpdates==0,
          "reaching the note limit without stealing keeps both lights green");
    instance.process(256,{{0,0x90,64,100}});
    if(threaded)instance.waitForWorker();
    check(waitFor([&] { return instance.health()==3 && instance.healthUpdates==1; }),
          "replacing a note turns only the voice steal light red");
    const int index=instance.virion().hostParameter(kSettingsHealthIndex);
    instance.effect->setParameter(instance.effect,index,1.f);
    check(instance.health()==3 && instance.virion().getInt(kSettingsHealthIndex)==0 &&
          instance.dispatch(effCanBeAutomated,index)==0,
          "live status is read-only and separate from the SDK's saved value");
    check(waitFor([&] { return instance.health()==0 && instance.healthUpdates==2; }),
          "exactly one recovery notification clears the voice light");
    check(instance.healthUpdatesFromAudio==0,"voice stealing sends no health notification from audio");
}

void testOneFrameCallbacks() {
    Instance direct, threaded;
    direct.loadTone();
    threaded.loadTone();
    direct.start(48000, maxFrames, false);
    threaded.start(48000, maxFrames, true);
    constexpr int callbacks = 1200;
    const int delay = threaded.effect->initialDelay - direct.effect->initialDelay;
    check(delay == maxFrames, "short callbacks retain the configured maximum-block latency");
    Stream reference, candidate;
    for (int frame = 0; frame < callbacks; ++frame) {
        const auto run = [&](Instance& instance) {
            if (frame == 0)
                return instance.process(1, {{0, 0x90, 65, 108}});
            if (frame == 564)
                return instance.process(1, {{0, 0x80, 65, 0}});
            return instance.process(1);
        };
        append(reference, run(direct), 1);
        append(candidate, run(threaded), 1);
        threaded.waitForWorker();
    }
    for (size_t channel = 0; channel < candidate.size(); ++channel) {
        check(std::any_of(reference[channel].begin(), reference[channel].begin() + 400,
                          [](float sample) { return std::abs(sample) > 1e-6f; }),
              "one-frame control renders a sustained note");
        check(std::memcmp(reference[channel].data(), candidate[channel].data() + delay,
                          (callbacks - delay) * sizeof(float)) == 0,
              "the worker retains exact PCM through more than 256 pending one-frame responses");
    }
    const auto delivery=threaded.virion().engineThreadDiagnosticsForTest();
    check(delivery.expectedFrames==callbacks-unsigned(delay) &&
          delivery.deliveredFrames==delivery.expectedFrames && delivery.missingFrames==0 &&
          delivery.missingCallbacks==0 && delivery.staleFrames==0 && delivery.rejectedRequests==0 &&
          delivery.droppedResponseFrames==0,
          "sample-count telemetry treats delivered zero-valued samples as valid output");
    check(direct.virion().engineThreadDiagnosticsForTest().submitted==0,
          "the direct audio path has no fictitious worker delivery statistics");
}

void testUnpacedHost() {
    Instance instance;
    instance.loadTone();
    instance.start(44100, maxFrames, true);
    check(instance.virion().engineThreadRequested(), "the offline host keeps the project setting");
    check(instance.effect->initialDelay == 0, "the unpaced host uses synchronous playback");
    check(!instance.process(maxFrames, {{0, 0x90, 60, 100}}).silent(),
          "the unpaced host receives the rendered note in its first block");
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--unpaced-host") == 0) {
        testUnpacedHost();
        std::cout << "PASS: synchronous playback for the SDK's unpaced host test\n";
        return 0;
    }
    const bool requireNative = argc == 2 && std::strcmp(argv[1], "--actual-resources") == 0;
    check(argc == 1 || requireNative, "optional argument is --actual-resources");
    testAlignedPlayback(48000, requireNative);
    testAlignedPlayback(44100, requireNative);
    testOneFrameCallbacks();
    testStalledWorker();
    testSettingsVoiceHealth(false);
    testSettingsVoiceHealth(true);
    std::cout << "PASS: Settings health detects delivery misses and voice steals, then clears on the visual worker\n";
    std::cout << "PASS: MPC Engine Thread latency, exact stereo PCM, lifecycle and bounded overflow recovery\n";
}
