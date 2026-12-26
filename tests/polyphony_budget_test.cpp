#include "virion/engine.hpp"
#include "../mpc/Virion/src/PatchComplexity.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>

using namespace virion;

static void check(bool condition,const char* message) {
    if(condition)return;
    std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);
}

static Patch simplePatch() {
    Patch patch;
    patch.oscillator1=patch.oscillator2=Waveform::sine;
    patch.oscillator3Level=0;
    patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
    patch.amplitude={0,0,1,.02};patch.gain=.05;
    return patch;
}

int main() {
    static_assert(Engine::maxPolyphonicNotes==16);
    static_assert(Engine::maxUnisonVoicesPerNote==8);
    static_assert(Engine::maxSynthesisVoices==128);
    static_assert(Engine::voiceCount==Engine::maxPolyphonicNotes);
    auto patch=simplePatch();
    for(const auto test:std::array<std::array<unsigned,2>,5>{{{{1,16}},{{2,8}},{{3,5}},{{4,4}},{{8,2}}}}) {
        patch.unison=UnisonCount(test[0]);
        const auto budget=estimatePolyphonyBudget(patch);
        check(budget.noteLimit(16)==test[1],"Unison divides the reference note budget");
        check(budget.relativeComplexity()==test[0],"complexity reciprocates unrounded capacity");
        check(std::abs(budget.relativeComplexity()*budget.remainingFraction()-1)<1e-12,
              "score and capacity describe the same estimate");
    }
    patch.unison=UnisonCount::one;patch.oscillator3Level=.5;
    check(estimatePolyphonyBudget(patch).noteLimit(16)==12,"OSC3 applies the documented quarter reduction");
    patch.unison=UnisonCount::three;
    check(estimatePolyphonyBudget(patch).noteLimit(16)==4,"combined fractions round down once, after all penalties");
    patch.oscillator3Level=0;patch.unison=UnisonCount::two;patch.filter1Mode=FilterMode::analog4;
    check(estimatePolyphonyBudget(patch).noteLimit(16)==4,"Analog halves the remaining reference capacity");
    patch.filter2Mode=FilterMode::analog2;
    check(estimatePolyphonyBudget(patch).noteLimit(16)==4,"the approximate Analog patch penalty is applied once");
    patch=simplePatch();patch.oscillator1=Waveform::wavetable;
    for(const auto mode:{4,6}) {
        patch.ti2GrainMode[0]=uint8_t(mode);
        check(estimatePolyphonyBudget(patch).noteLimit(16)==16,"Simple grain/formant does not receive the Complex penalty");
    }
    for(const auto mode:{5,7}) {
        patch.ti2GrainMode[0]=uint8_t(mode);
        check(estimatePolyphonyBudget(patch).noteLimit(16)==8,"Complex grain/formant halves reference capacity");
    }
    patch.oscillator1=Waveform::sine;
    check(estimatePolyphonyBudget(patch).noteLimit(16)==16,"inactive advanced-source metadata does not charge a selected basic oscillator");
    patch.oscillator1=Waveform::wavetable;patch.ti2GrainMode[0]=0;patch.ti2WavePWM[0]=true;
    check(estimatePolyphonyBudget(patch).noteLimit(16)==8,"WavePWM receives the documented resource penalty");
    patch.unison=UnisonCount::four;patch.oscillator3Level=.5;patch.filter1Mode=FilterMode::analog4;
    patch.amplitude.release=0.;
    const auto dense=estimatePolyphonyBudget(patch);
    check(dense.noteLimit(16)==1 && dense.remainingFraction()*16<1,
          "minimum one-note admission remains explicit when the estimate is below one");
    check(dense.noteLimit(0)==0,"an empty reference pool stays empty");
    const auto display=virion_patch_complexity::estimate(patch,true);
    check(display.noteLimit==dense.noteLimit(16) && display.relativeCost==dense.relativeComplexity() &&
          display.capacityPercent==100*dense.remainingFraction(),"display and allocator share one capacity model");
    check(virion_patch_complexity::estimate(patch,false).noteLimit==16,"disabled adaptive policy retains the sixteen-note hard maximum");
    auto releasePatch=simplePatch();
    releasePatch.amplitude.release=2.;
    const auto longRelease=virion_patch_complexity::estimate(releasePatch,true);
    check(longRelease.relativeCost==3. && longRelease.capacityPercent==100./3. && longRelease.noteLimit==16,
          "two seconds of release adds occupancy while retaining the sixteen-note allocation limit");
    releasePatch.filterEnvelope.release=30.;releasePatch.effects.reverbMix=.75;
    check(virion_patch_complexity::estimate(releasePatch,true).relativeCost==longRelease.relativeCost,
          "filter and shared reverb tails do not occupy a note slot");
    releasePatch.keyMode=KeyMode::mono2;
    const auto mono=virion_patch_complexity::estimate(releasePatch,true);
    check(mono.relativeCost==1. && mono.noteLimit==1,"mono reports one note and does not stack release voices");
    releasePatch.keyMode=KeyMode::poly;releasePatch.ti2Amplitude=true;
    releasePatch.ti2AmplitudeControls[4]=93;
    virion::ti2::EnvelopeTables releaseTables;
    // A 48 kHz falling coefficient of −571 matches the qualified note's release time.
    releaseTables.decay.fill(584);
    const auto recovered=virion_patch_complexity::estimate(releasePatch,true,false,&releaseTables,48000);
    check(std::abs(recovered.relativeCost-13.72)<.02 && recovered.noteLimit==16,
          "the score uses the recovered envelope time when tables are installed");
    auto equalized=simplePatch();
    const auto dryEffects=virion_patch_complexity::globalEffectCount(equalized);
    equalized.effects.eqLowGainDb=6;
    check(virion_patch_complexity::globalEffectCount(equalized)==dryEffects+1,
          "static nonflat EQ counts without an expanded or modulation assignment gate");
    equalized.effects.eqEnabled=false;
    check(virion_patch_complexity::globalEffectCount(equalized)==dryEffects,
          "disabled static EQ does not count as global wet processing");

    auto engine=std::make_unique<Engine>();
    patch=simplePatch();patch.unison=UnisonCount::four;
    check(engine->setAdaptivePolyphony(true)&&engine->setPatch(patch),"configure resource-based allocation");
    check(engine->polyphonicNoteLimit()==4,"allocator exposes its effective note limit");
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(int note=40;note<44;++note)engine->noteOn(note,100);
    check(!engine->consumeVoiceSteal(),"filling every allowed note slot does not steal a voice");
    for(int note=44;note<52;++note)engine->noteOn(note,100);
    check(engine->consumeVoiceSteal() && !engine->consumeVoiceSteal(),"capacity replacements coalesce until the owner reads them");
    check(engine->activePolyphonicNotes()==4 && engine->activeSynthesisVoices()==16,
          "four polyphonic notes contain sixteen Unison synthesis voices");
    check(engine->activeVoices()==engine->activePolyphonicNotes(),"legacy voice accessor keeps its documented note-count meaning");
    std::array<float,64> left{},right{};
    engine->render(left.data(),right.data(),left.size());
    engine->sustain(true);
    for(int note=40;note<52;++note)engine->noteOff(note);
    check(engine->activePolyphonicNotes()==4,"sustain continues occupying note slots");
    check(!engine->consumeVoiceSteal(),"note-off and sustain do not report capacity replacements");
    engine->noteOn(60,100);
    check(engine->activePolyphonicNotes()==4,"new sustained notes steal before exceeding the note budget");
    check(engine->consumeVoiceSteal(),"replacing a sustained note reports a capacity replacement");
    engine->render(left.data(),right.data(),left.size());
    engine->noteOff(60);engine->sustain(false);
    engine->render(left.data(),right.data(),left.size());
    check(engine->activePolyphonicNotes()==4 && !engine->consumeVoiceSteal(),"sounding releases continue to occupy capacity");
    engine->noteOn(61,100);
    check(engine->activePolyphonicNotes()==4 && engine->consumeVoiceSteal(),"replacing a sounding release reports a capacity replacement");
    engine->noteOff(61);
    for(int block=0;block<750;++block)engine->render(left.data(),right.data(),left.size());
    check(engine->activePolyphonicNotes()==0 && engine->activeSynthesisVoices()==0,
          "releases eventually free both note and synthesis-voice occupancy");
    check(engine->setAdaptivePolyphony(false),"disable adaptive penalties while idle");
    patch.unison=UnisonCount::eight;check(engine->setPatch(patch),"configure maximum Unison");
    for(int note=40;note<56;++note)engine->noteOn(note,100);
    check(engine->activePolyphonicNotes()==16 && engine->activeSynthesisVoices()==128,
          "the hard limit is sixteen notes, not sixteen Unison lanes");
    check(!engine->consumeVoiceSteal(),"filling the hard cap uses available slots");
    engine->noteOn(56,100);
    check(engine->consumeVoiceSteal(),"the hard note cap reports replacement with Voice Budget off");
    engine->panic();
    check(!engine->consumeVoiceSteal(),"panic does not create a capacity replacement");
    for(auto mode:{KeyMode::mono1,KeyMode::mono2,KeyMode::mono3,KeyMode::mono4}) {
        patch=simplePatch();patch.keyMode=mode;
        check(engine->setPatch(patch),"configure a monophonic retrigger or legato mode");
        engine->noteOn(60,100);engine->noteOn(61,100);engine->noteOn(61,100);
        check(engine->activePolyphonicNotes()==1 && !engine->consumeVoiceSteal(),
              "intentional monophonic note reuse does not report a capacity replacement");
        engine->panic();
    }
    patch=simplePatch();patch.unison=UnisonCount::eight;
    patch.arpeggiator.mode=ArpMode::chord;patch.arpeggiator.pattern=0;
    check(engine->setAdaptivePolyphony(true) && engine->setPatch(patch),"configure the two-note chord arpeggiator budget");
    for(int note:{60,64,67})engine->noteOn(note,100);
    check(engine->activePolyphonicNotes()==0 && !engine->consumeVoiceSteal(),"queued arpeggiator keys have not yet allocated voices");
    engine->render(left.data(),right.data(),left.size());
    check(engine->activePolyphonicNotes()==2 && engine->consumeVoiceSteal(),
          "arpeggiator render reports the generated chord exceeding polyphonic capacity");
    engine->panic();
    allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"budgeted note events, render and panic allocate no memory");
    std::cout<<"PASS: inverse-capacity score, note/Unison accounting and voice-steal events\n";
}
