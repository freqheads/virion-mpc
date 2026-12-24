#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <vector>

using allocation_probe::trackAllocations;
using allocation_probe::allocations;

namespace {
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
double filterPower(virion::FilterMode mode, double hz) {
    virion::Filter filter;
    filter.configure(500.0, 0.707, 48000.0);
    double sum = 0.0;
    for (int i = 0; i < 24000; ++i) {
        const double value = filter.process(std::sin(2.0 * virion::pi * hz * i / 48000.0), mode);
        check(std::isfinite(value), "raw filter remains finite");
        if (i >= 12000) sum += value * value;
    }
    return sum / 12000.0;
}
double power(const std::vector<float>& values, std::size_t first, std::size_t last) {
    double result = 0.0;
    for (std::size_t i = first; i < last; ++i) result += values[i] * values[i];
    return result / static_cast<double>(last - first);
}
struct Audio { std::vector<float> left, right; };
Audio render(virion::Engine& engine, std::size_t frames) {
    Audio audio{std::vector<float>(frames), std::vector<float>(frames)};
    engine.render(audio.left.data(), audio.right.data(), frames);
    for (std::size_t i = 0; i < frames; ++i) check(std::isfinite(audio.left[i]) &&
        std::isfinite(audio.right[i]) && std::abs(audio.left[i]) <= 1.0f && std::abs(audio.right[i]) <= 1.0f,
        "engine output finite and bounded");
    return audio;
}
virion::Patch fullPatch() {
    virion::Patch patch;
    patch.oscillator2 = virion::Waveform::pulse;
    patch.subLevel = 0.2; patch.noiseLevel = 0.08;
    patch.filter1Mode = virion::FilterMode::lowpass24;
    patch.filter2Mode = virion::FilterMode::highpass12;
    patch.cutoffHz = 1000; patch.cutoff2Hz = 100;
    patch.filterEnvelopeOctaves = 3.0; patch.keyTracking = 0.5;
    patch.lfos[0].rateHz = 2.3; patch.lfos[1] = {virion::LfoWave::triangle, 0.25, true, 4.0};
    patch.modulation[0] = {virion::ModSource::lfo1, virion::ModDestination::pulseWidth, 0.2};
    patch.modulation[1] = {virion::ModSource::lfo2, virion::ModDestination::pan, 0.7};
    patch.modulation[2] = {virion::ModSource::envelope1, virion::ModDestination::cutoff2, 0.6};
    patch.modulation[3] = {virion::ModSource::envelope2, virion::ModDestination::pitch, 0.1};
    patch.modulation[4] = {virion::ModSource::aftertouch, virion::ModDestination::cutoff1, 1.0};
    patch.modulation[5] = {virion::ModSource::modWheel, virion::ModDestination::oscillatorMix, 0.2};
    patch.effects.distortionMix = 0.15; patch.effects.drive = 3.0;
    patch.effects.chorusMix = 0.2; patch.effects.delayMix = 0.25; patch.effects.reverbMix = 0.2;
    return patch;
}
void panicResetDefaults() {
    using namespace virion;
    auto dirty=std::make_unique<Engine>(),fresh=std::make_unique<Engine>();
    auto patch=fullPatch();patch.unison=UnisonCount::eight;patch.gain=.15;
    patch.oscillator3=Waveform::triangle;patch.oscillator3Level=.3;
    patch.amplitude={0.0,0.0,1.0,.005};patch.effects.delaySeconds=.01;
    for(auto* engine:{dirty.get(),fresh.get()}) {
        check(engine->setPatch(patch),"panic lifecycle patch configures");
        // Panic preserves patch smoothers; start both with identical targets.
        engine->prepare(48000);
    }
    std::array<float,512> left{},right{},expectedLeft{},expectedRight{};
    allocations=0;trackAllocations=true;
    dirty->pitchBend(7);dirty->modWheel(.8);dirty->aftertouch(.7);dirty->sustain(true);
    for(int note=45;note<61;++note)dirty->noteOn(note,80+note%24);
    for(int block=0;block<8;++block)dirty->render(left.data(),right.data(),left.size());
    for(int note=45;note<61;++note)dirty->noteOff(note);
    check(dirty->activeVoices()==Engine::voiceCount,"panic starts with every voice sustained");
    dirty->panic();
    check(dirty->activeVoices()==0,"panic clears every voice and unison lane");
    dirty->render(left.data(),right.data(),left.size());
    fresh->render(expectedLeft.data(),expectedRight.data(),expectedLeft.size());
    for(std::size_t i=0;i<left.size();++i)
        check(left[i]==0 && right[i]==0 && expectedLeft[i]==0 && expectedRight[i]==0,
            "panic clears active voices and effect history immediately");
    for(int note=45;note<61;++note) {
        dirty->noteOn(note,80+note%24);fresh->noteOn(note,80+note%24);
    }
    bool audible=false;
    for(int block=0;block<40;++block) {
        if(block==8)for(int note=45;note<61;++note){dirty->noteOff(note);fresh->noteOff(note);}
        dirty->render(left.data(),right.data(),left.size());
        fresh->render(expectedLeft.data(),expectedRight.data(),expectedLeft.size());
        check(left==expectedLeft && right==expectedRight,"panic restores sample-exact fresh voice defaults and controller state");
        for(float sample:left)audible=audible || sample!=0;
    }
    check(audible && dirty->activeVoices()==0 && fresh->activeVoices()==0,
        "post-panic notes sound and release without a retained sustain pedal");
    trackAllocations=false;
    check(allocations==0,"full-polyphony panic and replay allocate nothing");
}
void fullMatrixCapacity() {
    using namespace virion;
    auto grouped=std::make_unique<Engine>(),reference=std::make_unique<Engine>();
    Patch full,combined;
    full.oscillator1=full.oscillator2=Waveform::sine;full.gain=.02;
    full.amplitude={0,0,1,.02};full.filter1Mode=full.filter2Mode=FilterMode::bypass;
    for(auto& route:full.modulation)route={ModSource::velocity,ModDestination::amplitude,1.0/128};
    for(auto& slot:full.modulationMatrix) {
        slot.source=ModSource::velocity;
        for(auto& target:slot.targets)target={ModDestination::amplitude,1.0/128};
    }
    combined=full;combined.modulation={};combined.modulationMatrix={};
    combined.modulation[0]={ModSource::velocity,ModDestination::amplitude,50.0/128};
    check(grouped->setPatch(full)&&reference->setPatch(combined),"all fifty legacy/matrix routes configure");
    for(auto* e:{grouped.get(),reference.get()}){e->prepare(48000);e->noteOn(69,127);}
    std::array<float,512> left{},right{},expectedLeft{},expectedRight{};
    allocations=0;trackAllocations=true;
    for(unsigned block=0;block<16;++block) {
        if(block==8) {
            full.modulationMatrix.back().targets.back()={ModDestination::none,20};
            combined.modulation[0].amount=49.0/128;
            check(grouped->setPatch(full)&&reference->setPatch(combined),"NONE destination removes a held matrix route");
        }
        grouped->render(left.data(),right.data(),left.size());
        reference->render(expectedLeft.data(),expectedRight.data(),left.size());
        check(left==expectedLeft&&right==expectedRight,"fifty prepared routes and live NONE edit preserve exact amplitude");
    }
    trackAllocations=false;
    check(allocations==0,"maximum matrix rendering and live update allocate nothing");
}
}

int main() {
    using namespace virion;
    fullMatrixCapacity();
    check(filterPower(FilterMode::lowpass12, 100) > 1000 * filterPower(FilterMode::lowpass12, 5000), "LP12 response");
    check(filterPower(FilterMode::lowpass12, 5000) > 100 * filterPower(FilterMode::lowpass24, 5000), "LP24 steeper slope");
    check(filterPower(FilterMode::highpass12, 5000) > 500 * filterPower(FilterMode::highpass12, 100), "HP12 response");
    check(filterPower(FilterMode::highpass12, 100) > 100 * filterPower(FilterMode::highpass24, 100), "HP24 steeper slope");
    check(filterPower(FilterMode::bandpass, 500) > 10 * filterPower(FilterMode::bandpass, 5000), "bandpass peak");
    check(filterPower(FilterMode::notch, 5000) > 1000 * filterPower(FilterMode::notch, 500), "notch rejection");
    check(std::abs(filterPower(FilterMode::bypass, 100) - 0.5) < 1e-10, "filter bypass");
    Filter moving;
    for (int i = 0; i < 192000; ++i) {
        if (i % 16 == 0) moving.configure(1000.0 * std::exp2(4 * std::sin(i * 0.005)), 10, 48000);
        const double value = moving.process(std::sin(i * 0.13) * 0.1, FilterMode::lowpass24);
        check(std::isfinite(value) && std::abs(value) < 100, "raw high-Q filter remains bounded under fast modulation");
    }

    Engine envelope;
    Patch patch; patch.cutoffHz = 120.0; patch.filterEnvelopeOctaves = 5;
    patch.filterEnvelope = {0.0, 0.25, 0.0, 0.1}; patch.amplitude = {0.0, 0.0, 1.0, 0.01};
    envelope.setPatch(patch); render(envelope, 12000); envelope.noteOn(60, 127);
    const auto sweep = render(envelope, 48000);
    check(power(sweep.left, 480, 4800) > 3 * power(sweep.left, 36000, 48000), "filter envelope opens then closes cutoff");

    Engine panned; patch = Patch{}; patch.modulation[0] = {ModSource::modWheel, ModDestination::pan, 1.0};
    panned.setPatch(patch); panned.modWheel(1.0); panned.noteOn(60, 100); render(panned, 16000);
    const auto pan = render(panned, 4096);
    check(power(pan.left, 0, 4096) < 1e-10 && power(pan.right, 0, 4096) > 0.001, "controller modulation pans voice");

    auto grouped=std::make_unique<Engine>(),flat=std::make_unique<Engine>();
    patch={};
    patch.modulationMatrix[5]={ModSource::modWheel,
        {{{ModDestination::pan,.6},{ModDestination::pitch,-4},{ModDestination::cutoff1,2}}}};
    check(grouped->setPatch(patch),"sixth modulation slot loads with all three targets");
    for(std::size_t i=0;i<3;++i) {
        const auto target=patch.modulationMatrix[5].targets[i];
        patch.modulation[i]={ModSource::modWheel,target.destination,target.amount};
    }
    patch.modulationMatrix={};
    check(flat->setPatch(patch),"reference loads the three independent routes");
    for(auto* engine:{grouped.get(),flat.get()}){engine->modWheel(.8);engine->noteOn(60,100);}
    const auto groupAudio=render(*grouped,4096),flatAudio=render(*flat,4096);
    check(groupAudio.left==flatAudio.left && groupAudio.right==flatAudio.right &&
          power(groupAudio.right,0,4096)>power(groupAudio.left,0,4096),
          "one source drives all three outputs exactly like three legacy routes");
    check(grouped->setPatch(Patch{}),"a held-note edit clears the grouped matrix");
    for(auto& route:patch.modulation)route={};
    check(flat->setPatch(patch),"the equivalent held-note edit clears the legacy routes");
    const auto clearedGroup=render(*grouped,1024),clearedFlat=render(*flat,1024);
    check(clearedGroup.left==clearedFlat.left && clearedGroup.right==clearedFlat.right,
          "reloading a patch with no matrix clears the live grouped route cache");

    Engine serial, parallel; patch = {}; patch.filter1Mode = FilterMode::lowpass24;
    patch.filter2Mode = FilterMode::highpass12; patch.cutoffHz = 1000; patch.cutoff2Hz = 800;
    serial.setPatch(patch); patch.filterRouting = FilterRouting::parallel; parallel.setPatch(patch);
    serial.noteOn(48, 100); parallel.noteOn(48, 100);
    const auto inSeries = render(serial, 12000); const auto inParallel = render(parallel, 12000);
    check(power(inParallel.left, 6000, 12000) > power(inSeries.left, 6000, 12000) * 2,
        "serial and parallel filter routing produce different responses");

    Engine events, manual;
    events.setPatch(fullPatch()); manual.setPatch(fullPatch());
    std::array<Event, 7> list{{{0, EventType::modWheel, 0, 0.7}, {0, EventType::aftertouch, 0, 0.6},
        {19, EventType::noteOn, 60, 100}, {511, EventType::pitchBend, 0, 3.0},
        {1000, EventType::sustain, 0, 1}, {2000, EventType::noteOff, 60, 0}, {4096, EventType::sustain, 0, 0}}};
    Audio timed{std::vector<float>(4096), std::vector<float>(4096)};
    check(events.renderEvents(timed.left.data(), timed.right.data(), 4096, list.data(), list.size()), "valid event block");
    manual.modWheel(0.7); manual.aftertouch(0.6);
    Audio reference{std::vector<float>(4096), std::vector<float>(4096)};
    manual.render(reference.left.data(), reference.right.data(), 19); manual.noteOn(60, 100);
    manual.render(reference.left.data()+19, reference.right.data()+19, 492); manual.pitchBend(3);
    manual.render(reference.left.data()+511, reference.right.data()+511, 489); manual.sustain(true);
    manual.render(reference.left.data()+1000, reference.right.data()+1000, 1000); manual.noteOff(60);
    manual.render(reference.left.data()+2000, reference.right.data()+2000, 2096); manual.sustain(false);
    check(timed.left == reference.left && timed.right == reference.right, "sample-accurate events and block independence with full chain");
    const std::array<Event, 2> bad{{{200, EventType::panic, 0, 0}, {100, EventType::noteOn, 60, 100}}};
    const auto saved = timed.left;
    check(!events.renderEvents(timed.left.data(), timed.right.data(), 4096, bad.data(), bad.size()) && timed.left == saved,
        "invalid event block rejected before mutation");
    check(!events.renderEvents(nullptr, nullptr, 0, nullptr, 1), "null event list rejected");
    const Event end{0, EventType::noteOn, 69, 100};
    check(events.renderEvents(nullptr, nullptr, 0, &end, 1), "zero-frame event block");

    Effects effect; effect.prepare(48000);
    EffectsSettings settings; settings.delaySeconds = 0.01; settings.delayFeedback = 0.5; settings.delayMix = 1.0;
    effect.setSettings(settings, 120, true);
    // The selected Stereo algorithm includes its bandwidth filter and keeps
    // feedback in its own channel. The former generic fallback was an
    // unfiltered ping-pong regardless of the selected mode.
    double early = 0.0,firstTap=0.0;
    for (int i = 0; i <= 960; ++i) {
        const auto value = effect.process({i == 0 ? 1.0 : 0.0, 0.0});
        if (i < 480) early += std::abs(value.left) + std::abs(value.right);
        if (i == 480) {firstTap=value.left;check(firstTap>0 && firstTap<1 && value.right==0,"Stereo delay has a bandlimited first tap at the exact time");}
        if (i == 960) check(value.left>0 && value.left<firstTap && value.right==0,"Stereo delay feedback decays in the selected channel");
    }
    check(early == 0.0, "delay silent before tap");
    effect.reset(); settings.delaySync = true; settings.delayBeats = 0.25; effect.setSettings(settings, 120, true);
    for (int i = 0; i <= 6000; ++i) {
        const auto value = effect.process({i == 0 ? 1.0 : 0.0, 0.0});
        if (i == 6000) check(std::abs(value.left-firstTap)<1e-10 && value.right==0,"tempo sync preserves the selected delay's first-tap response");
    }
    effect.reset(); settings = {}; effect.setSettings(settings, 120, true);
    for (int i = 0; i < 1000; ++i) {
        const Stereo input{std::sin(i * 0.1) * 0.1, std::cos(i * 0.11) * 0.1};
        const auto value = effect.process(input);
        check(value.left == input.left && value.right == input.right, "all-effects bypass is exact");
    }
    effect.reset(); settings.chorusMix = 1.0; effect.setSettings(settings, 120, true);
    double stereoDifference = 0;
    for (int i = 0; i < 48000; ++i) {
        const double input = std::sin(i * 0.1) * 0.1;
        const auto value = effect.process({input, input});
        stereoDifference += std::abs(value.left - value.right);
    }
    check(stereoDifference > 100, "chorus generates stereo modulation");
    effect.reset(); settings = {}; settings.reverbMix = 1; effect.setSettings(settings, 120, true);
    double tailEarly = 0, tailLate = 0;
    for (int i = 0; i < 480000; ++i) {
        const auto value = effect.process({i == 0 ? 1.0 : 0.0, i == 0 ? 1.0 : 0.0});
        check(std::isfinite(value.left) && std::isfinite(value.right), "reverb impulse finite");
        if (i >= 4800 && i < 48000) tailEarly += value.left * value.left;
        if (i >= 432000) tailLate += value.left * value.left;
    }
    check(tailEarly > 1e-5 && tailLate < tailEarly * 1e-8, "reverb tail exists and decays");
    effect.reset(); settings = {}; settings.drive = 10; settings.distortionMix = 1;
    effect.setSettings(settings, 120, true);
    double third = 0;
    for (int i = 0; i < 48000; ++i) {
        const auto value = effect.process({0.3 * std::sin(2.0 * pi * 1000 * i / 48000), 0.0});
        third += value.left * std::sin(2.0 * pi * 3000 * i / 48000);
    }
    check(std::abs(third / 48000) > 0.02, "distortion generates harmonics");

    Engine tails; patch = {}; patch.effects.delaySeconds = 0.1; patch.effects.delayMix = 0.5;
    patch.amplitude = {0.0, 0.0, 1.0, 0.001}; tails.setPatch(patch); render(tails, 12000);
    tails.noteOn(60, 100); render(tails, 2400); tails.allNotesOff(); render(tails, 100);
    check(tails.activeVoices() == 0, "voices finish before effect tail");
    const auto echoes = render(tails, 9600);
    check(power(echoes.left, 2400, 7200) > 1e-5, "effects continue without active voices");
    tails.panic(); check(power(render(tails, 256).left, 0, 256) == 0.0, "panic clears effect tails");
    panicResetDefaults();

    Engine realtime; realtime.setPatch(fullPatch());
    std::array<float, 512> left{}, right{};
    allocations = 0; trackAllocations = true;
    void* probe = ::operator new(32); ::operator delete(probe);
    trackAllocations = false;
    check(allocations > 0, "allocation instrumentation detects an actual allocation");
    allocations = 0; trackAllocations = true;
    for (int i = 0; i < 48; ++i) {
        realtime.noteOn(40 + i % 40, 100); realtime.pitchBend(1.0); realtime.aftertouch(0.4);
        realtime.modWheel(0.5); realtime.sustain(i % 2 == 0);
        realtime.render(left.data(), right.data(), left.size());
        realtime.noteOff(40 + i % 40);
    }
    auto expanded = fullPatch(); expanded.unison = virion::UnisonCount::eight;
    expanded.oscillator3Level = .3; expanded.oscillator3 = virion::Waveform::triangle;
    expanded.oscillatorSync = true; expanded.fmMode = virion::FmMode::linear; expanded.fmAmount = .5;
    expanded.arpeggiator.mode = virion::ArpMode::up; expanded.arpeggiator.pattern = 0;
    expanded.arpeggiator.userLength = 2;
    check(realtime.setPatch(expanded), "advanced user-arp patch configures");
    realtime.noteOn(60, 100); realtime.noteOn(64, 100);
    for (int i = 0; i < 128; ++i) realtime.render(left.data(), right.data(), left.size());
    realtime.setPatch(fullPatch()); realtime.allNotesOff(); realtime.panic();
    trackAllocations = false;
    check(allocations == 0, "render, events, patch edits and panic do not allocate");

    patch = fullPatch(); const double nan = std::numeric_limits<double>::quiet_NaN();
    patch.subLevel = patch.noiseLevel = patch.cutoff2Hz = patch.resonance2Q = nan;
    patch.filterBalance = patch.filterEnvelopeOctaves = patch.keyTracking = patch.velocityToCutoff = patch.pan = nan;
    patch.effects.drive = patch.effects.distortionMix = patch.effects.chorusMix = patch.effects.delayMix = nan;
    patch.effects.reverbMix = patch.effects.delaySeconds = patch.effects.delayFeedback = patch.effects.delayBeats = nan;
    patch.effects.chorusDepthMs = patch.effects.chorusRateHz = patch.effects.reverbSize = patch.effects.reverbDamping = nan;
    for (auto& slot : patch.modulation) slot.amount = nan;
    for (auto& lfo : patch.lfos) lfo.rateHz = lfo.beatsPerCycle = nan;
    for (auto& env : patch.modulationEnvelopes) env = {nan, nan, nan, nan};
    patch.filterEnvelope = {nan, nan, nan, nan};
    realtime.setPatch(patch); realtime.setTempo(nan); realtime.modWheel(nan); realtime.aftertouch(nan);
    realtime.noteOn(60, 100); render(realtime, 20000);

    for (double rate : {8000.0, 44100.0, 96000.0, 192000.0}) {
        realtime.prepare(rate); patch = fullPatch(); patch.resonanceQ = patch.resonance2Q = 10;
        patch.effects.delayFeedback = 0.95; patch.effects.reverbSize = 1;
        patch.effects.reverbDamping = 0.95; patch.filterEnvelopeOctaves = 8;
        for (const auto mode : {FilterMode::lowpass24, FilterMode::highpass24, FilterMode::bandpass, FilterMode::notch}) {
            patch.filter1Mode = mode; realtime.setPatch(patch);
            for (int note = 50; note < 66; ++note) realtime.noteOn(note, 127);
            render(realtime, 4096); realtime.allNotesOff(); render(realtime, 4096);
        }
    }
    std::cout << "PASS: filter modes, modulation, events, stereo effects, tails, realtime allocation, rates\n";
}
