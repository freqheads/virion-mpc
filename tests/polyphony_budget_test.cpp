#include "virion/engine.hpp"
#include "../mpc/Virion/src/PatchComplexity.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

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

static void testSharedEffectModulation() {
    auto patch=simplePatch();
    patch.tiModulation.enabled=true;
    patch.tiModulation.slots[0].source=3;
    patch.tiModulation.slots[0].destinations[0]=102;
    patch.tiModulation.slots[0].amounts[0]=48;
    auto direct=std::make_unique<Engine>();
    auto bus=std::make_unique<Engine>();
    auto secondary=std::make_unique<Engine>();
    auto unmodulated=std::make_unique<Engine>();
    for (auto* engine:{direct.get(),bus.get(),secondary.get(),unmodulated.get()}) {
        check(engine->setPatch(patch) && engine->supportsParallelVoiceBanks() && engine->hasSharedEffectModulation(),
              "admit a polyphonic patch with a shared phaser modulation route");
    }
    direct->noteOn(60,100);
    secondary->noteOnInVoiceBank(60,100,1);
    unmodulated->noteOn(60,100);
    constexpr std::size_t frames=73;
    using Output=std::array<std::array<float,frames>,2>;
    Output reference{},candidate{},noWheel{};
    std::array<Stereo,frames> dry{},silent{};
    std::array<double,frames> postGains{};
    std::array<Engine::BankEffectFrame,frames> inactive{},trace{};
    const Engine::BankEffectFrame* traces[]{inactive.data(),trace.data()};
    bool changed=false;
    for (const auto wheel:{0.,.8,.25,0.}) {
        for (auto* engine:{direct.get(),bus.get(),secondary.get()})engine->modWheel(wheel);
        for (int span=0;span<8;++span) {
            direct->render(reference[0].data(),reference[1].data(),frames);
            unmodulated->render(noWheel[0].data(),noWheel[1].data(),frames);
            // Match the actual worker coordinator: native Light Mix0 owns a
            // real insert before Patch Volume, including resource-free dry.
            const bool defer=bus->effectsUseDeferredPatchVolume();
            secondary->renderVoiceBank(dry.data(),frames,trace.data(),false,false,defer);
            bus->renderVoiceBank(silent.data(),frames,inactive.data(),false,false,defer,postGains.data());
            bus->renderEffectsBus(dry.data(),candidate[0].data(),candidate[1].data(),frames,traces,2,defer?postGains.data():nullptr);
            check(candidate==reference,"a note in the secondary bank drives the shared phaser at the original sample offsets");
            changed|=reference!=noWheel;
        }
    }
    check(changed,"the modulation control measurably changes audio");

    check(bus->setPatch(patch) && direct->setPatch(patch),"retain the phaser route for the ownership control");
    bus->panic();direct->panic();
    std::array<Engine::BankEffectFrame,frames> newer{},oracle{};
    std::array<double,128> offsets{};
    for (std::size_t i=0;i<frames;++i) {
        dry[i]={.12*std::sin(i*.16),.09*std::sin(i*.13)};
        trace[i].order=1;
        trace[i].active=true;
        trace[i].update=true;
        offsets[102]=.9;
        Effects::copyTIMatrixValues(offsets,trace[i].values);
        newer[i].order=2;
        newer[i].active=i<frames/2;
        newer[i].update=i==0;
        offsets[102]=.2;
        Effects::copyTIMatrixValues(offsets,newer[i].values);
        oracle[i]=i<frames/2?newer[i]:trace[i];
    }
    const Engine::BankEffectFrame* ownership[]{trace.data(),newer.data()};
    const Engine::BankEffectFrame* expected[]{oracle.data()};
    bus->renderEffectsBus(dry.data(),candidate[0].data(),candidate[1].data(),frames,ownership,2);
    direct->renderEffectsBus(dry.data(),reference[0].data(),reference[1].data(),frames,expected,1);
    check(candidate==reference,"an older bank waits for the newer note to release before updating shared effects");
}

static void testExternalArpeggiatorPCM() {
    struct Input {std::size_t frame;int note,velocity;bool on;};
    constexpr std::array<Input,10> input{{
        {13,60,87,true},{19,64,103,true},{37,67,118,true},{4201,64,0,false},
        {7013,72,95,true},{13001,60,0,false},{17009,67,0,false},
        {20003,60,109,true},{23013,72,0,false},{26021,60,0,false}}};
    constexpr std::size_t totalFrames=48000,maxSpan=511;
    bool phaseControlDiffers=false;
    for(const auto block:{std::size_t{1},std::size_t{37},maxSpan})
        for(const bool classic:{false,true}) {
            auto patch=simplePatch();
            patch.oscillator1=patch.oscillator2=classic?Waveform::classic:Waveform::sine;
            patch.classicShapes={{.5,.72,.5}};
            patch.ti2PitchControls=false;patch.ti2OscInitPhase=0;
            patch.amplitude={.001,.002,.75,.007};
            patch.arpeggiator.mode=ArpMode::chord;patch.arpeggiator.pattern=0;
            patch.arpeggiator.userLength=4;patch.arpeggiator.clock=2;
            patch.arpeggiator.noteLength=70;patch.arpeggiator.swing=17;
            patch.arpeggiator.steps[0].enabled=classic;
            patch.arpeggiator.steps[1].velocity=83;
            patch.arpeggiator.steps[2].length=41;
            patch.effects.delayMix=.12;patch.effects.delaySeconds=.011;patch.effects.delayFeedback=.2;
            auto direct=std::make_unique<Engine>();
            auto external=std::make_unique<Engine>();
            auto unprimed=classic && block==37?std::make_unique<Engine>():nullptr;
            for(auto* engine:{direct.get(),external.get(),unprimed.get()})if(engine)
                check(engine->setAdaptivePolyphony(false) && engine->setPatch(patch) &&
                      engine->supportsParallelVoiceBanks(),"configure an externally schedulable one-bank Chord patch");
            std::array<std::vector<float>,2> reference,candidate,negative;
            for(auto* stream:{&reference,&candidate,&negative})
                for(auto& channel:*stream)channel.resize(totalFrames);
            std::array<Stereo,maxSpan> dry{};
            std::array<double,maxSpan> postGains{};
            std::uint64_t order=0,negativeOrder=0;
            const auto renderExternal=[&](Engine& engine,float* left,float* right,std::size_t frames,
                                          std::uint64_t& nextOrder,bool primePhase) {
                std::size_t begin=0;bool phaseAdvanced=false;
                const auto span=[&](std::size_t first,std::size_t count) {
                    if(!count)return;
                    const bool defer=engine.effectsUseDeferredPatchVolume();
                    engine.renderVoiceBank(dry.data(),count,nullptr,true,phaseAdvanced,defer,postGains.data());
                    engine.renderEffectsBus(dry.data(),left+first,right+first,count,nullptr,0,defer?postGains.data():nullptr);
                };
                for(std::size_t frame=0;frame<frames;++frame)
                    engine.tickBankArpeggiator([&](bool on,int note,int velocity) {
                        if(frame!=begin) {
                            span(begin,frame-begin);begin=frame;phaseAdvanced=false;
                        }
                        if(primePhase && !phaseAdvanced) {
                            engine.advanceBankFreePhase();phaseAdvanced=true;
                        }
                        if(on)engine.noteOnInVoiceBank(note,velocity,++nextOrder);
                        else engine.noteOffInVoiceBank(note,velocity);
                    });
                span(begin,frames-begin);
            };
            std::size_t position=0,event=0;
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            while(position<totalFrames) {
                while(event<input.size() && input[event].frame==position) {
                    const auto& message=input[event++];
                    if(message.on)direct->noteOn(message.note,message.velocity);
                    else direct->noteOff(message.note);
                    for(auto* engine:{external.get(),unprimed.get()})if(engine) {
                        if(message.on)engine->holdArpeggiatorKey(message.note,message.velocity);
                        else engine->releaseArpeggiatorKey(message.note);
                    }
                }
                auto frames=std::min(block,totalFrames-position);
                if(event<input.size())frames=std::min(frames,input[event].frame-position);
                direct->render(reference[0].data()+position,reference[1].data()+position,frames);
                renderExternal(*external,candidate[0].data()+position,candidate[1].data()+position,
                               frames,order,true);
                if(unprimed)renderExternal(*unprimed,negative[0].data()+position,negative[1].data()+position,
                                           frames,negativeOrder,false);
                position+=frames;
            }
            allocation_probe::trackAllocations=false;
            check(allocation_probe::allocations==0,"one-bank external scheduling and all source events allocate no memory");
            if(reference!=candidate) {
                for(std::size_t frame=0;frame<totalFrames;++frame)
                    if(reference[0][frame]!=candidate[0][frame] || reference[1][frame]!=candidate[1][frame]) {
                        std::cerr<<"External ARP first difference: block="<<block<<" classic="<<classic
                                 <<" frame="<<frame<<'\n';break;
                    }
                check(false,"external one-bank Chord scheduling preserves exact unfitted stereo PCM");
            }
            check(order>3 && !direct->consumeVoiceSteal() && !external->consumeVoiceSteal(),
                  "the one-bank oracle covers repeated generated hits without capacity or RNG-order differences");
            check(direct->activeVoices()==0 && external->activeVoices()==0 &&
                  direct->arpeggiatorIdle() && external->arpeggiatorIdle(),
                  "source releases finish the generated notes and scheduler under every block split");
            if(unprimed)phaseControlDiffers=reference!=negative;
        }
    check(phaseControlDiffers,"the Classic negative control detects advancing free phase after generated onset");
    std::cout<<"PASS: six exact one-bank external Chord PCM cases, source offsets, releases and phase-order control\n";
}

static void testNativeInsertActivity() {
    {
        auto native=simplePatch();
        check(ti2_phaser::setParameter(native,4,64) && ti2::equalizer::setParameter(native,0,88) &&
              ti2::character::setParameter(native,0,64) &&
              ti2::distortion_parameters::setParameter(native,ti2::distortion_parameters::Axis::selector,2) &&
              ti2::distortion_parameters::setParameter(native,ti2::distortion_parameters::Axis::mix,64),
              "author four native insert activity controls");
        for(unsigned mask=0;mask<16;++mask) {
            auto& fx=native.effects;
            fx.phaserEnabled=(mask&1)!=0;fx.eqEnabled=(mask&2)!=0;
            fx.characterEnabled=(mask&4)!=0;fx.distortionEnabled=(mask&8)!=0;
            check(virion_patch_complexity::estimate(native,true).globalEffects==9,
                  "all four native inserts ignore every retained software bypass mask");
            auto neutral=native;
            check(ti2::distortion_parameters::setParameter(neutral,ti2::distortion_parameters::Axis::mix,0) &&
                  virion_patch_complexity::estimate(neutral,true).globalEffects==8,
                  "original Mix0 makes the base distortion meter neutral");
            check(ti2::distortion_parameters::setParameter(neutral,ti2::distortion_parameters::Axis::mix,64) &&
                  ti2::distortion_parameters::setParameter(neutral,ti2::distortion_parameters::Axis::selector,0) &&
                  virion_patch_complexity::estimate(neutral,true).globalEffects==8,
                  "original selector Off is neutral even with positive Mix");
        }
    }
}

static void testArpeggiatorBankEligibility() {
    auto engine=std::make_unique<Engine>();
    auto patch=simplePatch();
    patch.arpeggiator.pattern=0;
    patch.arpeggiator.mode=ArpMode::matrix;
    patch.modulationMatrix[0]={ModSource::arpeggiator, {{{ModDestination::pitch,.2}}}};
    check(engine->setPatch(patch) && engine->supportsParallelVoiceBanks(),
          "the Matrix arp can share its output with multiple banks");
    patch.tiModulation.enabled=true;
    patch.tiModulation.slots[0].source=28;
    patch.tiModulation.slots[0].destinations[0]=114;
    patch.tiModulation.slots[0].amounts[0]=32;
    check(engine->setPatch(patch) && !engine->supportsParallelVoiceBanks(),
          "Matrix arp timing feedback requires a single bank");
    patch.tiModulation={};
    patch.arpeggiator.mode=ArpMode::chord;
    check(engine->setPatch(patch) && !engine->supportsParallelVoiceBanks(),
          "a portable arp modulation source stays on one bank");
    patch.modulationMatrix[0]={};
    patch.tiModulation.enabled=true;
    patch.tiModulation.slots[0].source=28;
    patch.tiModulation.slots[0].destinations[0]=20;
    check(engine->setPatch(patch) && !engine->supportsParallelVoiceBanks(),
          "a TI arp modulation source stays on one bank");
    patch.tiModulation.slots[0].source=24;
    patch.tiModulation.slots[0].destinations[0]=114;
    check(engine->setPatch(patch) && !engine->supportsParallelVoiceBanks(),
          "a TI route to arp length stays on one bank");
    patch.tiModulation.slots[0]={};
    check(engine->setPatch(patch) && engine->supportsParallelVoiceBanks(),
          "removing scheduler coupling restores banked Chord eligibility");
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
        check(Engine::hardSynthesisNoteLimit(test[0])==test[1],"the hard cap admits whole Unison notes");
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
    check(virion_patch_complexity::estimate(patch,false).noteLimit==4,"disabled adaptive policy retains the sixteen-lane hard limit");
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
    const auto recovered=virion_patch_complexity::estimate(releasePatch,true,&releaseTables,48000);
    check(std::abs(recovered.relativeCost-13.72)<.02 && recovered.noteLimit==16,
          "the score uses the recovered envelope time when tables are installed");
    auto switches=simplePatch();
    check(virion_patch_complexity::estimate(switches,true).globalEffects==9,
          "all nine enabled switches count with neutral effect controls");
    check(ti2_phaser::setParameter(switches,4,64),"fixture authors original Phaser Mix");
    check(ti2::equalizer::setParameter(switches,0,88) &&
          ti2::character::setParameter(switches,0,64),"fixture authors original EQ and Character controls");
    for(unsigned mask=0;mask<8;++mask) {
        auto& fx=switches.effects;
        fx.phaserEnabled=(mask&1)!=0;fx.eqEnabled=(mask&2)!=0;fx.characterEnabled=(mask&4)!=0;
        check(virion_patch_complexity::estimate(switches,true).globalEffects==9,
              "native EQ, Phaser and Character count independently of every retained bypass mask");
        auto neutral=switches;
        check(ti2::equalizer::setParameter(neutral,0,64) && ti2_phaser::setParameter(neutral,4,0) &&
              ti2::character::setParameter(neutral,0,0),"author the three native neutral controls");
        check(virion_patch_complexity::estimate(neutral,true).globalEffects==6,
              "native neutral insert controls leave only the six legacy modules");
        fx.ti2EqualizerRawValid=fx.ti2PhaserRawValid=fx.ti2CharacterRawValid=false;
        const unsigned selected=unsigned(bool(mask&1))+unsigned(bool(mask&2))+unsigned(bool(mask&4));
        check(virion_patch_complexity::estimate(switches,true).globalEffects==6+selected,
              "explicit legacy inserts still count their own bypass flags");
        fx.ti2EqualizerRawValid=fx.ti2PhaserRawValid=fx.ti2CharacterRawValid=true;
    }
    for(unsigned selector=0;selector<9;++selector) {
        check(ti2::character::setSelector(switches,selector),"select each original Character mode");
        check(virion_patch_complexity::estimate(switches,true).globalEffects==(selector==3?8u:9u),
              "Character's native wire-through selector is neutral in the base-effect meter");
    }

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
    check(engine->consumeVoiceStealKind()==Engine::VoiceSteal::heldOrSustained,
          "replacing a sustain-held note reports an interrupted note");
    engine->render(left.data(),right.data(),left.size());
    engine->noteOff(60);engine->sustain(false);
    engine->render(left.data(),right.data(),left.size());
    check(engine->activePolyphonicNotes()==4 && !engine->consumeVoiceSteal(),"sounding releases continue to occupy capacity");
    engine->noteOn(61,100);
    check(engine->activePolyphonicNotes()==4 && engine->consumeVoiceStealKind()==Engine::VoiceSteal::releaseTail,
          "replacing a sounding release reports release-tail reuse");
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
    auto primary=std::make_unique<Engine>(48000,Engine::VoiceLimit::perBank);
    auto eager=std::make_unique<Engine>(*primary);
    auto lazy=primary->prepareVoiceBank(48000,false,false,false);
    check(bool(lazy),"an idle bank can be provisioned with its parent's lane limit");
    for(auto* bank:{primary.get(),eager.get(),lazy.get()}) {
        auto triplets=simplePatch();
        triplets.unison=UnisonCount::three;
        check(bank->setPatch(triplets) && bank->polyphonicNoteLimit()==5,
              "each bank admits five whole Unison-3 notes with no adaptive penalties");
        for(int note=60;note<65;++note)bank->noteOn(note,100);
        check(bank->activeSynthesisVoices()==15 && !bank->consumeVoiceSteal(),
              "available slots fill without stealing across all construction paths");
        bank->noteOn(65,100);
        check(bank->activeSynthesisVoices()==15 && bank->consumeVoiceSteal(),
              "the sixth Unison-3 note replaces one note within the hard lane limit");
    }
    testSharedEffectModulation();
    testExternalArpeggiatorPCM();
    testNativeInsertActivity();
    testArpeggiatorBankEligibility();
    std::cout<<"PASS: inverse-capacity score, note/Unison accounting and voice-steal events\n";
}
