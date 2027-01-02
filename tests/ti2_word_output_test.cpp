#include "virion/engine.hpp"
#include "virion/ti2_word_output_plan.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <fstream>
#include <memory>
namespace wo=virion::ti2::word_output;
namespace pm=virion::ti2::postmix;
static wo::Resources resources() {
    wo::Resources r;r.volume.hasSustainSlope=true;
    for(unsigned i=0;i<33;++i) {
        r.volume.sustain[i]=int(std::int64_t(i)*i*8388607/1024);
        r.postmix.master[i]=int(std::int64_t(i)*8388607/32);
    }
    r.postmix.descriptorCount=2;
    r.postmix.descriptor[0]={0x51ec4,0x55440,0x520b7,12};
    r.postmix.descriptor[1]={0x51ec9,0x55440,0x520b7,28};
    for(auto& route:r.postmix.route)route={0x451ec4,0,1};
    return r;
}
static wo::Setup setup() {
    wo::Setup s;s.sampleRate=48000;s.owner=32;s.generation=1;
    s.graph={wo::Branch::absent,wo::Branch::present,wo::Branch::absent,
             wo::Branch::absent,wo::Branch::absent,wo::Branch::absent,wo::Branch::absent,0};
    s.highpass={4194304,0,0};
    s.single={{0x7f0000,0x500000,0x400000,0x7f0000,true},
        {false,true,true},0x451ec4,0,8388607,0,0x7f0000,0x741e5};
    return s;
}
static wo::Visit visit() {
    wo::Visit v;v.classicEqPhaserNull=virion::ti2::classic_eq_phaser::ImmediateNull{0,0,0,0,0};v.classicReverbNull=virion::ti2::classic_reverb::ImmediateNull{0,0};v.owner=32;v.generation=1;v.commonGain=0x400000;
    v.silence.countdown=1;v.program.voices=1;v.program.deadline=0x33ae;v.program.reload=0x33ae;
    v.patchVolumeCoordinate=0x500000;v.decrement=64;
    v.coefficients.values[0]={0x520b7,0};return v;
}
static void activeGraph() {
    namespace ch=virion::ti2::character;namespace fb=virion::ti2_filterbank;
    auto r=resources();auto s=setup();s.highpass={0x600000,-0x200000,0x100000};
    r.filterbank.emplace();auto& f=*r.filterbank;
    f.controls.shapeGain=0x400000;f.controls.slopeScale=0x100000;
    f.controls.slopeGain.fill(0x100000);f.controls.weightScale=0x100000;
    f.controls.attenuation.fill(0x400000);f.controls.morph.fill(0x8000);
    for(auto& axis:f.controls.onePoleShape)axis.fill(0x8000);
    f.denominator.resonance.fill(-0x100000);f.denominator.frequency.fill(0x200000);
    f.denominator.rateWords={1,2};s.rateWord=2;
    r.character.emplace();auto& bank=*r.character;bank.sampleRate=48000;bank.rateWord=2;
    for(unsigned p=0;p<5;++p) {
        const auto topology=*ch::fixedTopology(ch::FixedCoefficientBank::selectors[p]);
        for(unsigned stage=0;stage<topology.sections;++stage)
            bank.profiles[p].sections[stage]=topology.chain[stage]==ch::Section::firstOrder?
                std::array<std::int32_t,5>{0x200000,0x80000,0x100000,0,0}:
                std::array<std::int32_t,5>{0x10000,0x8000,-0x4000,0x100000,-0x80000};
        if(topology.postGain)bank.profiles[p].gain=0x600000;
    }
    assert(bank.valid());bool orderingDiscriminated=false;
    for(unsigned model:{5u,6u,7u,8u})for(unsigned color:{1u,2u,4u,5u,6u}) {
        s.graph.filterbank=wo::Branch::present;s.graph.character=wo::Branch::present;s.graph.characterSelector=color;
        s.filterbank=*fb::storedControls({model,127,64,64,64,64,64});
        auto wrongRate=s;
        wrongRate.rateWord=f.denominator.rateWords[0];
        assert(wo::admit(r,wrongRate)==wo::Status::invalidInput);
        auto runtime=std::make_unique<wo::Runtime>();auto output=std::make_unique<wo::SingleOutputOwner>();
        assert(runtime->construct(r,s)==wo::Status::applied&&output->construct(r,s.single,{})==wo::Status::applied);
        auto coefficients=fb::XFadeProcessor::generate(s.filterbank,s.rateWord,f.controls,f.denominator);assert(coefficients);
        fb::XFadeGraph filter,wrongFilter;assert(filter.construct(model,*coefficients)&&wrongFilter.construct(model,*coefficients));
        ch::FixedRuntime character;assert(character.setResource(bank));character.prepare(48000);assert(character.construct(color));
        std::array<ch::FirstOrderState,2> hp{},wrongHp{};std::array<ch::GainHistory,2> gains{};
        pm::SingleOwner single;assert(single.initialize(r.postmix,r.volume,s.single));pm::Output bus;
        auto v=visit();v.filterbank=s.filterbank;
        for(unsigned vector=0;vector<5;++vector) {
            wo::Stereo words{},wrong{};
            for(unsigned i=0;i<64;++i) {
                ch::WordStereo input{int((i*1701781u+vector*41831u)&0xffffff)-8388608,
                    int((i*2171789u+vector*71931u)&0xffffff)-8388608};
                auto filtered=*filter.step(input);auto incorrect=input;
                for(unsigned ch=0;ch<2;++ch) {
                    words[ch][i]=ch::firstOrder(filtered[ch],s.highpass,hp[ch]);
                    incorrect[ch]=ch::firstOrder(incorrect[ch],s.highpass,wrongHp[ch]);
                }
                auto after=*wrongFilter.step(incorrect);for(unsigned ch=0;ch<2;++ch)wrong[ch][i]=after[ch];
            }
            orderingDiscriminated=orderingDiscriminated||words!=wrong;
            for(unsigned channel=0;channel<2;++channel) {
                ch::GainVector gain;assert(gain.begin(v.commonGain,gains[channel],64,6));
                for(auto& x:words[channel])x=*gain.step(x);
            }
            for(unsigned i=0;i<64;++i) {
                auto value=*character.process({words[0][i],words[1][i]});words[0][i]=value[0];words[1][i]=value[1];
            }
            assert(single.patchVolumeCoordinate(r.volume,v.patchVolumeCoordinate));
            assert(single.processOriginalPostFx(r.postmix,words,bus,v.coefficients)==pm::Status::applied);
            wo::Stereo expected;assert(pm::mainStereoWords(bus,expected));assert(pm::retire(r.postmix,bus)==pm::Status::applied);
            wo::Stereo input{};for(unsigned i=0;i<64;++i) {
                input[0][i]=int((i*1701781u+vector*41831u)&0xffffff)-8388608;
                input[1][i]=int((i*2171789u+vector*71931u)&0xffffff)-8388608;
            }
            wo::Result result;assert(runtime->process(input,v,*output,result)==wo::Status::applied&&result.words==expected);
            assert(output->finishEpoch(words)==wo::Status::applied&&words==expected);
        }
    }
    assert(orderingDiscriminated);
}
static void vowelGraph() {
    namespace fb=virion::ti2_filterbank;namespace vc=fb::vowel;namespace ch=virion::ti2::character;
    auto r=resources();auto s=setup();r.filterbankVowel.emplace();auto& t=*r.filterbankVowel;
    t.denominator.resonance.fill(-0x100000);t.denominator.frequency.fill(0x200000);t.denominator.rateWords={1,2};
    t.formant[0].fill(0x200000);t.formant[1].fill(0x400000);t.attenuation.fill(0x10000);
    for(unsigned i=0;i<34;++i)t.mix[i]=int(std::min(i,32u)*0x3ffffu);
    t.resonanceScale=0x20000;t.slopeGain=0x7fffff;t.slopeScale=0x200000;t.weightScale=0x100000;t.shapeGain=0x400000;t.mixGain=0x7fffff;
    s.graph.filterbank=wo::Branch::present;s.rateWord=2;s.filterbank=*fb::storedControls({3,64,64,64,64,64,64});
    assert(wo::admit(r,s)==wo::Status::invalidInput);s.filterbankVowelLayout=vc::Layout{{false,true}};
    const auto retained=r.filterbankVowel;r.filterbankVowel.reset();assert(wo::admit(r,s)==wo::Status::missingResource);r.filterbankVowel=retained;
    auto runtime=std::make_unique<wo::Runtime>();auto output=std::make_unique<wo::SingleOutputOwner>();
    assert(runtime->construct(r,s)==wo::Status::applied&&output->construct(r,s.single,{})==wo::Status::applied);
    vc::Graph reference;assert(reference.construct());std::array<ch::FirstOrderState,2> hp{};std::array<ch::GainHistory,2> gains{};
    pm::SingleOwner single;assert(single.initialize(r.postmix,r.volume,s.single));pm::Output bus;
    auto v=visit();v.filterbank=s.filterbank;wo::Result result;
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned vector=0;vector<32;++vector) {
        v.filterbank.mix=vector<4||vector>=20?0:0x7fffff;v.filterbank.frequency=int((vector*351391u)&0x7fffff);
        const auto controls=vc::controls(*r.filterbankVowel,v.filterbank,s.rateWord);assert(controls&&reference.begin(*controls,64,6,*s.filterbankVowelLayout));
        wo::Stereo input{},words{};
        for(unsigned i=0;i<64;++i) {
            input[0][i]=int((i*1701781u+vector*41831u)&0xffffff)-8388608;input[1][i]=-input[0][i]/2;
            const auto filtered=*reference.step({input[0][i],input[1][i]});
            for(unsigned channel=0;channel<2;++channel)words[channel][i]=ch::firstOrder(filtered[channel],s.highpass,hp[channel]);
        }
        for(unsigned channel=0;channel<2;++channel){ch::GainVector gain;assert(gain.begin(v.commonGain,gains[channel],64,6));for(auto& x:words[channel])x=*gain.step(x);}
        assert(single.patchVolumeCoordinate(r.volume,v.patchVolumeCoordinate));assert(single.processOriginalPostFx(r.postmix,words,bus,v.coefficients)==pm::Status::applied);
        wo::Stereo expected;assert(pm::mainStereoWords(bus,expected)&&pm::retire(r.postmix,bus)==pm::Status::applied);
        // A late postmix failure must roll back the already processed Vowel histories.
        auto bad=v;bad.coefficients={};const auto previous=result.words;
        assert(runtime->process(input,bad,*output,result)==wo::Status::missingCoefficient&&result.words==previous);
        assert(runtime->process(input,v,*output,result)==wo::Status::applied&&result.words==expected);
        assert(output->finishEpoch(words)==wo::Status::applied&&words==expected);
        assert(runtime->vowelGraph().secondHistory()[0].history.output1==reference.secondHistory()[0].history.output1);
    }
    allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
}
static void ringGraph() {
    namespace rc=virion::ti2_filterbank::ring;namespace ch=virion::ti2::character;
    auto r=resources();auto s=setup();r.filterbankRing.emplace();auto& t=*r.filterbankRing;
    t.limit=8388607;t.carrier=4194304;t.mixLow=4194304;t.mixHigh=5931642;t.zeroDecay=512;t.rateWords={1,2};
    for(unsigned i=0;i<33;++i)t.frequency[i]=int(i)*8192;
    for(unsigned i=0;i<65;++i)t.exponential[i]=4194304+int(i)*32768;
    for(unsigned i=0;i<34;++i)t.mix[i]=int(std::min(i,32u))*200000;
    for(unsigned i=0;i<1025;++i)t.wave[i]=i<512?int(i)*2048-524288:1572864-int(i)*2048;
    s.graph.filterbank=wo::Branch::present;s.rateWord=2;s.filterbank={65536,0,0x600000,0x400000,0,0,0};
    assert(wo::admit(r,s)==wo::Status::invalidInput);s.filterbankRingLayout=rc::Layout{{true,false}};
    const auto retained=r.filterbankRing;r.filterbankRing.reset();assert(wo::admit(r,s)==wo::Status::missingResource);r.filterbankRing=retained;
    auto runtime=std::make_unique<wo::Runtime>();auto output=std::make_unique<wo::SingleOutputOwner>();
    assert(runtime->construct(r,s)==wo::Status::applied&&output->construct(r,s.single,{})==wo::Status::applied);
    rc::Graph reference;assert(reference.construct());std::array<ch::FirstOrderState,2> hp{};std::array<ch::GainHistory,2> gains{};
    pm::SingleOwner single;assert(single.initialize(r.postmix,r.volume,s.single));pm::Output bus;
    auto v=visit();v.filterbank=s.filterbank;wo::Result result;rc::Context shared{1,12345,-34567};
    wo::Stereo input{},existing{};input[0].fill(100);input[1].fill(-200);existing[0].fill(17);existing[1].fill(-19);
    assert(runtime->process(input,v,*output,result)==wo::Status::invalidInput);
    v.filterbankRingContext=shared;assert(runtime->process(input,v,*output,result)==wo::Status::invalidInput);
    v.filterbankRingOutput=existing;
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned vector=0;vector<32;++vector) {
        v.filterbank.mix=vector<4||vector>=20?0:0x7fffff;v.filterbank.frequency=int((vector*351391u)&0x7fffff);
        v.filterbankRingContext=shared;auto context=shared;
        assert(reference.begin(*r.filterbankRing,v.filterbank,s.rateWord,64,6,context,*s.filterbankRingLayout));
        wo::Stereo words{};
        for(unsigned i=0;i<64;++i) {
            input[0][i]=int((i*1701781u+vector*41831u)&0xffffff)-8388608;input[1][i]=-input[0][i]/2;
            const auto filtered=*reference.step(*r.filterbankRing,{input[0][i],input[1][i]},{existing[0][i],existing[1][i]});
            for(unsigned channel=0;channel<2;++channel)words[channel][i]=ch::firstOrder(filtered[channel],s.highpass,hp[channel]);
        }
        for(unsigned channel=0;channel<2;++channel){ch::GainVector gain;assert(gain.begin(v.commonGain,gains[channel],64,6));for(auto& x:words[channel])x=*gain.step(x);}
        assert(single.patchVolumeCoordinate(r.volume,v.patchVolumeCoordinate));assert(single.processOriginalPostFx(r.postmix,words,bus,v.coefficients)==pm::Status::applied);
        wo::Stereo expected;assert(pm::mainStereoWords(bus,expected)&&pm::retire(r.postmix,bus)==pm::Status::applied);
        auto bad=v;bad.coefficients={};const auto previous=result.words;
        assert(runtime->process(input,bad,*output,result)==wo::Status::missingCoefficient&&result.words==previous);
        assert(runtime->process(input,v,*output,result)==wo::Status::applied&&result.words==expected&&result.filterbankRingContext);
        assert(result.filterbankRingContext->randomY4A==context.randomY4A&&result.filterbankRingContext->randomY4B==context.randomY4B);
        assert(output->finishEpoch(words)==wo::Status::applied&&words==expected);
        assert(runtime->ringGraph().phase()==reference.phase()&&runtime->ringGraph().offset()==reference.offset());shared=*result.filterbankRingContext;
    }
    allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
}
static void canonicalFxOwner(bool frequencyShift) {
    namespace fg=virion::ti2::fx_global;
    auto r=resources();auto s=setup();r.filterbankRing.emplace();auto& t=*r.filterbankRing;
    t.limit=8388607;t.carrier=4194304;t.mixLow=4194304;t.mixHigh=5931642;t.zeroDecay=512;t.rateWords={1,2};
    for(unsigned i=0;i<33;++i)t.frequency[i]=int(i)*8192;
    for(unsigned i=0;i<65;++i)t.exponential[i]=4194304+int(i)*32768;
    for(unsigned i=0;i<34;++i)t.mix[i]=int(std::min(i,32u))*200000;
    for(unsigned i=0;i<1025;++i)t.wave[i]=i<512?int(i)*2048-524288:1572864-int(i)*2048;
    s.graph.filterbank=wo::Branch::present;s.rateWord=2;s.filterbank={65536,0x600000,0x600000,0x400000,0,0,0};
    s.filterbankRingLayout=virion::ti2_filterbank::ring::Layout{{true,true}};
    if(frequencyShift) {
        r.filterbankFrequencyShift.emplace();auto& f=*r.filterbankFrequencyShift;f.oscillator=t;
        f.allpass.rateWords=t.rateWords;f.allpass.loaderUnity1F04=2097152;
        for(unsigned i=0;i<129;++i){f.allpass.curve[i]=4194304;f.allpass.curve[i+129]=2097152;}
        f.cutoff.fill(0);s.filterbank.type=2*65536;
        s.filterbankFrequencyShiftLayout=virion::ti2_filterbank::frequency_shift::Layout{{true,true}};
    }
    // Two retained programs share one actual per-DSP pair, while each graph
    // retains its own phase and each comparison has a separate output owner.
    auto a=std::make_unique<wo::Runtime>(),b=std::make_unique<wo::Runtime>();
    auto refA=std::make_unique<wo::Runtime>(),refB=std::make_unique<wo::Runtime>();
    assert(a->construct(r,s)==wo::Status::applied&&refA->construct(r,s)==wo::Status::applied);
    s.owner=33;assert(b->construct(r,s)==wo::Status::applied&&refB->construct(r,s)==wo::Status::applied);
    auto output=std::make_unique<wo::SingleOutputOwner>(),reference=std::make_unique<wo::SingleOutputOwner>();
    assert(output->construct(r,s.single,{})==wo::Status::applied&&reference->construct(r,s.single,{})==wo::Status::applied);
    fg::Owner globals,manual;wo::Stereo input{};wo::Result result,expected;auto v=visit();v.filterbank=s.filterbank;
    assert(a->process(input,v,*output,result,globals)==wo::Status::uninitialized);
    const fg::Resources boot{{65536,1,3},512};assert(globals.initialize(boot)&&manual.initialize(boot));
    fg::Vector random{},otherRandom{};
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned epoch=0;epoch<2048;++epoch) {
        // Explicit original services may occur between graph visits, including
        // while the graphs are skipped. No host-block cadence is assumed.
        if(epoch%3==0){assert(globals.serviceGlobal()&&manual.serviceGlobal());}
        if(epoch%7==0){assert(globals.randomVector(16,4,random)&&manual.randomVector(16,4,otherRandom));assert(random==otherRandom);}
        for(unsigned graph=0;graph<2;++graph) {
            auto& actual=graph?*b:*a;auto& direct=graph?*refB:*refA;v.owner=32+graph;
            v.filterbank.mix=epoch%13<3?0:0x600000;v.filterbank.frequency=epoch%5?0x600000:0x400000;
            for(unsigned i=0;i<64;++i){input[0][i]=int((epoch*83197u+i*157u)&0x3fffff);input[1][i]=-input[0][i];}
            auto explicitVisit=v;explicitVisit.filterbankRingContext=*manual.snapshot();explicitVisit.filterbankFrequencyShiftContext=*manual.snapshot();
            // Stale caller context is replaced by the canonical owner's words.
            v.filterbankRingContext=fg::Context{65537,8388607,-8388608};
            auto bad=v;bad.coefficients={};const auto before=*globals.snapshot();const auto previous=result.words;
            assert(actual.process(input,bad,*output,result,globals)==wo::Status::missingCoefficient);
            assert(globals.snapshot()->stamp54146==before.stamp54146&&globals.snapshot()->randomY4A==before.randomY4A&&
                   globals.snapshot()->randomY4B==before.randomY4B&&result.words==previous);
            assert(actual.process(input,v,*output,result,globals)==wo::Status::applied);
            assert(direct.process(input,explicitVisit,*reference,expected)==wo::Status::applied);
            const auto context=frequencyShift?expected.filterbankFrequencyShiftContext:expected.filterbankRingContext;
            assert(result.words==expected.words&&context);
            assert(manual.publish(*context));
            assert(globals.snapshot()->stamp54146==manual.snapshot()->stamp54146&&
                   globals.snapshot()->randomY4A==manual.snapshot()->randomY4A&&globals.snapshot()->randomY4B==manual.snapshot()->randomY4B);
            assert(frequencyShift?actual.frequencyShiftGraph().phase()==direct.frequencyShiftGraph().phase():actual.ringGraph().phase()==direct.ringGraph().phase());
        }
        wo::Stereo words{},expectedWords{};
        assert(output->finishEpoch(words)==wo::Status::applied&&reference->finishEpoch(expectedWords)==wo::Status::applied&&words==expectedWords);
    }
    allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
    // The Engine endpoint preserves the same canonical transaction while it
    // leases original ring words across a late output failure and retry.
    auto engineSetup=s;engineSetup.owner=32;
    auto engineRuntime=std::make_unique<wo::Runtime>();auto directRuntime=std::make_unique<wo::Runtime>();
    assert(engineRuntime->construct(r,engineSetup)==wo::Status::applied&&directRuntime->construct(r,engineSetup)==wo::Status::applied);
    auto engineOutput=std::make_unique<wo::SingleOutputOwner>();auto directOutput=std::make_unique<wo::SingleOutputOwner>();
    assert(engineOutput->construct(r,s.single,{})==wo::Status::applied&&directOutput->construct(r,s.single,{})==wo::Status::applied);
    auto engine=std::make_unique<virion::Engine>();virion::Engine::TI2WordBus::Rings rings{};
    for(unsigned ch=0;ch<2;++ch)std::copy(input[ch].begin(),input[ch].end(),rings[ch].begin());
    const virion::ti2::voice_gain::PanCoefficients pan{};assert(engine->setTI2WordBus(pan,rings));
    auto engineVisit=visit();engineVisit.filterbank=engineSetup.filterbank;fg::Owner uninitialized;
    assert(engine->processTI2WordOutput(*engineRuntime,0,engineVisit,*engineOutput,result,uninitialized)==wo::Status::uninitialized);
    wo::Stereo retained;assert(engine->takeTI2InsertWords(0,retained)&&retained==input);
    assert(engine->setTI2WordBus(pan,rings));auto directGlobals=globals;
    const auto initial=*globals.snapshot();auto invalid=engineVisit;invalid.coefficients={};
    const auto unchanged=result.words;std::array<float,64> left{},right{};
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(engine->processTI2WordOutput(*engineRuntime,0,invalid,*engineOutput,result,globals)==wo::Status::missingCoefficient);
    assert(result.words==unchanged&&globals.snapshot()->randomY4A==initial.randomY4A&&globals.snapshot()->randomY4B==initial.randomY4B);
    assert(directRuntime->process(input,engineVisit,*directOutput,expected,directGlobals)==wo::Status::applied);
    assert(engine->processTI2WordOutput(*engineRuntime,0,engineVisit,*engineOutput,result,globals)==wo::Status::applied);
    assert(result.words==expected.words&&globals.snapshot()->randomY4A==directGlobals.snapshot()->randomY4A&&globals.snapshot()->randomY4B==directGlobals.snapshot()->randomY4B);
    assert(virion::Engine::finishTI2WordOutput(*engineOutput,left.data(),right.data())==wo::Status::applied);
    allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
    for(unsigned i=0;i<64;++i)assert(left[i]==float(expected.words[0][i])/8388608.f&&right[i]==float(expected.words[1][i])/8388608.f);
    assert(engine->takeTI2InsertWords(0,retained));for(auto& ch:retained)for(auto x:ch)assert(x==0);
}
static void frequencyShiftGraph() {
    namespace rc=virion::ti2_filterbank::frequency_shift;namespace ch=virion::ti2::character;
    auto r=resources();auto s=setup();r.filterbankFrequencyShift.emplace();auto& t=r.filterbankFrequencyShift->oscillator;
    t.limit=8388607;t.carrier=4194304;t.mixLow=4194304;t.mixHigh=5931642;t.zeroDecay=512;t.rateWords={1,2};
    for(unsigned i=0;i<33;++i)t.frequency[i]=int(i)*8192;
    for(unsigned i=0;i<65;++i)t.exponential[i]=4194304+int(i)*32768;
    for(unsigned i=0;i<34;++i)t.mix[i]=int(std::min(i,32u))*200000;
    for(unsigned i=0;i<1025;++i)t.wave[i]=i<512?int(i)*2048-524288:1572864-int(i)*2048;
    auto& h=r.filterbankFrequencyShift->allpass;h.rateWords=t.rateWords;h.loaderUnity1F04=2097152;
    for(unsigned i=0;i<129;++i){h.curve[i]=4194304;h.curve[i+129]=2097152;}
    r.filterbankFrequencyShift->cutoff.fill(0);
    s.graph.filterbank=wo::Branch::present;s.rateWord=2;s.filterbank={2*65536,0,0x600000,0x400000,0,0,0};
    assert(wo::admit(r,s)==wo::Status::invalidInput);s.filterbankFrequencyShiftLayout=rc::Layout{{true,false}};
    const auto retained=r.filterbankFrequencyShift;r.filterbankFrequencyShift.reset();assert(wo::admit(r,s)==wo::Status::missingResource);r.filterbankFrequencyShift=retained;
    auto runtime=std::make_unique<wo::Runtime>();auto output=std::make_unique<wo::SingleOutputOwner>();
    assert(runtime->construct(r,s)==wo::Status::applied&&output->construct(r,s.single,{})==wo::Status::applied);
    rc::Graph reference;assert(reference.construct());std::array<ch::FirstOrderState,2> hp{};std::array<ch::GainHistory,2> gains{};
    pm::SingleOwner single;assert(single.initialize(r.postmix,r.volume,s.single));pm::Output bus;
    auto v=visit();v.filterbank=s.filterbank;wo::Result result;rc::Context shared{1,12345,-34567};
    wo::Stereo input{},existing{};input[0].fill(100);input[1].fill(-200);existing[0].fill(17);existing[1].fill(-19);
    assert(runtime->process(input,v,*output,result)==wo::Status::invalidInput);
    v.filterbankFrequencyShiftContext=shared;assert(runtime->process(input,v,*output,result)==wo::Status::invalidInput);
    v.filterbankFrequencyShiftOutput=existing;
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned vector=0;vector<32;++vector) {
        v.filterbank.mix=vector<4||vector>=20?0:0x7fffff;v.filterbank.frequency=int((vector*351391u)&0x7fffff);
        v.filterbankFrequencyShiftContext=shared;auto context=shared;
        assert(reference.begin(*r.filterbankFrequencyShift,v.filterbank,s.rateWord,64,6,context,*s.filterbankFrequencyShiftLayout));
        wo::Stereo words{};
        for(unsigned i=0;i<64;++i) {
            input[0][i]=int((i*1701781u+vector*41831u)&0xffffff)-8388608;input[1][i]=-input[0][i]/2;
            const auto filtered=*reference.step(*r.filterbankFrequencyShift,{input[0][i],input[1][i]},{existing[0][i],existing[1][i]});
            for(unsigned channel=0;channel<2;++channel)words[channel][i]=ch::firstOrder(filtered[channel],s.highpass,hp[channel]);
        }
        for(unsigned channel=0;channel<2;++channel){ch::GainVector gain;assert(gain.begin(v.commonGain,gains[channel],64,6));for(auto& x:words[channel])x=*gain.step(x);}
        assert(single.patchVolumeCoordinate(r.volume,v.patchVolumeCoordinate));assert(single.processOriginalPostFx(r.postmix,words,bus,v.coefficients)==pm::Status::applied);
        wo::Stereo expected;assert(pm::mainStereoWords(bus,expected)&&pm::retire(r.postmix,bus)==pm::Status::applied);
        auto bad=v;bad.coefficients={};const auto previous=result.words;
        assert(runtime->process(input,bad,*output,result)==wo::Status::missingCoefficient&&result.words==previous);
        assert(runtime->process(input,v,*output,result)==wo::Status::applied&&result.words==expected&&result.filterbankFrequencyShiftContext);
        assert(result.filterbankFrequencyShiftContext->randomY4A==context.randomY4A&&result.filterbankFrequencyShiftContext->randomY4B==context.randomY4B);
        assert(output->finishEpoch(words)==wo::Status::applied&&words==expected);
        assert(runtime->frequencyShiftGraph().phase()==reference.phase()&&runtime->frequencyShiftGraph().offsets()==reference.offsets());shared=*result.filterbankFrequencyShiftContext;
    }
    allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
}
static void combGraph() {
 namespace rc=virion::ti2_filterbank::comb;namespace ch=virion::ti2::character;
 auto r=resources();auto s=setup();r.filterbankComb.emplace();auto& t=*r.filterbankComb;
 t.exponential.fill(4194304);t.constants={-1000000,4000000,3000,7000000,32768};t.mix={0,8388607,6000000};t.rateWords={0,0};
 s.graph.filterbank=wo::Branch::present;s.filterbank={4*65536,0x400000,0x400000,0x400000,0,0,0x200000};s.rateWord=0;
 assert(wo::admit(r,s)==wo::Status::invalidInput);auto rings=std::make_unique<std::array<rc::DelayOwner,2>>();
 for(auto& ring:*rings){ring.first.count=8192;ring.first.position=7;for(unsigned i=0;i<ring.first.count;++i)ring.first.words[i]=int(i)*257-1000000;}
 s.filterbankCombRings=rings.get();s.filterbankCombRateY45=1840000;assert(wo::admit(r,s)==wo::Status::invalidInput);s.filterbankCombMinimumShift=1;assert(wo::admit(r,s)==wo::Status::applied);
 auto missing=r;missing.filterbankComb.reset();assert(wo::admit(missing,s)==wo::Status::missingResource);
 auto runtime=std::make_unique<wo::Runtime>();assert(runtime->construct(r,s)==wo::Status::applied);rc::Owner reference;assert(reference.construct(*rings,{}));
 auto output=std::make_unique<wo::SingleOutputOwner>();assert(output->construct(r,s.single,{})==wo::Status::applied);
 wo::Stereo input{};for(unsigned i=0;i<64;++i){input[0][i]=int(i)*10000-200000;input[1][i]=-input[0][i];}
 pm::SingleOwner single;assert(single.initialize(r.postmix,r.volume,s.single));pm::Output bus;
 std::array<ch::GainHistory,2> gains{};std::array<ch::FirstOrderState,2> hp{};auto v=visit();wo::Result result;
 v.filterbank=s.filterbank;assert(runtime->process(input,v,*output,result)==wo::Status::invalidInput);v.filterbankCombRateY45=s.filterbankCombRateY45;v.filterbankCombMinimumShift=s.filterbankCombMinimumShift;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 for(unsigned vector=0;vector<64;++vector){
  v.filterbank=s.filterbank;v.filterbank.mix=vector%7?int((vector*333331u)&0x7fffff):0;v.filterbank.frequency=int((vector*111113u)&0x7fffff);v.filterbank.slope=int((vector*777773u)&0x7fffff);
  std::array<ch::WordStereo,64> source{},target{};for(unsigned i=0;i<64;++i)source[i]={input[0][i],input[1][i]};
  assert(reference.stage(t,v.filterbank,{s.rateWord,*s.filterbankCombRateY45},source.data(),target.data(),64,6,*s.filterbankCombMinimumShift));reference.commit();
  wo::Stereo words{};for(unsigned ch=0;ch<2;++ch){ch::GainVector gain;assert(gain.begin(v.commonGain,gains[ch],64,6));for(unsigned i=0;i<64;++i)words[ch][i]=*gain.step(ch::firstOrder(target[i][ch],s.highpass,hp[ch]));}
  assert(single.patchVolumeCoordinate(r.volume,v.patchVolumeCoordinate));assert(single.processOriginalPostFx(r.postmix,words,bus,v.coefficients)==pm::Status::applied);wo::Stereo expected;assert(pm::mainStereoWords(bus,expected)&&pm::retire(r.postmix,bus)==pm::Status::applied);
  const auto old=result.words;const auto cursor=runtime->combGraph()->buffers()[0].first.position;auto bad=v;bad.coefficients={};assert(runtime->process(input,bad,*output,result)==wo::Status::missingCoefficient&&result.words==old&&runtime->combGraph()->buffers()[0].first.position==cursor);
  assert(runtime->process(input,v,*output,result)==wo::Status::applied&&result.words==expected);assert(runtime->combGraph()->buffers()[0].first.position==reference.graph()->buffers()[0].first.position);assert(output->finishEpoch(words)==wo::Status::applied&&words==expected);
 }
 allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
}
int main(int argc,char** argv) {
    if(argc==2) {
        namespace mg=virion::ti2::main_graph;
        std::ifstream file(argv[1],std::ios::binary);std::array<std::uint8_t,mg::Resources::byteSize> bytes{};
        assert(file.read(reinterpret_cast<char*>(bytes.data()),bytes.size())&&file.peek()==std::char_traits<char>::eof());
        const auto original=mg::Resources::parse(bytes.data(),bytes.size());assert(original);
        for(unsigned filter:{1u,2u,3u,4u,5u,6u,7u,8u})for(unsigned character:{1u,2u,4u,5u,6u}) {
            mg::Plan concrete;concrete.owner=32;concrete.generation=1;
            for(unsigned i=0;i<7;++i) {
                const auto module=mg::Module(i);unsigned selector=i==1?filter:i==5?character:0;
                concrete.selections[i]={module,selector,original->row(module).choices[selector]};
            }
            auto configuration=setup();configuration.filterbank.type=int(filter*65536);
            assert(wo::bindPlan(concrete,configuration)==wo::Status::applied);
        }
    }
    activeGraph();vowelGraph();ringGraph();frequencyShiftGraph();combGraph();canonicalFxOwner(false);canonicalFxOwner(true);
    virion::ti2::main_graph::Plan plan;plan.owner=32;plan.generation=1;
    for(unsigned i=0;i<7;++i) {
        auto& selection=plan.selections[i];selection.module=virion::ti2::main_graph::Module(i);
        const bool empty=i==0||i==2||i==3||i==6;
        selection.selector=i==1?5:i==5?1:0;
        auto& choice=selection.choice;choice.wrapper=0x51000+i*16;choice.body=i==1?0x57943:i==4?0x57346:i==5?0x5de2d:0x52000+i*16;choice.empty=empty;
        choice.portCount=i==0||i==6?6:i==2?2:4;
        for(unsigned p=0;p<choice.portCount;++p)choice.ports[p]=(p<2?0x980000u:0xa80000u)|(empty||i==4?0:choice.body+p);
    }
    auto planned=setup();planned.filterbank.type=5*65536;
    assert(wo::bindPlan(plan,planned)==wo::Status::applied&&planned.graph.filterbank==wo::Branch::present);
    plan.selections[1].selector=3;plan.selections[1].choice.body=0x57867;planned.filterbank.type=3*65536;
    for(unsigned p=0;p<4;++p)plan.selections[1].choice.ports[p]=(p<2?0x980000u:0xa80000u)|(0x57867+p);
    assert(wo::bindPlan(plan,planned)==wo::Status::applied);
    plan.selections[5].selector=0;plan.selections[5].choice.body=0x57cdf;
    for(unsigned p=0;p<4;++p)plan.selections[5].choice.ports[p]=(p<2?0x980000u:0xa80000u)|(0x57cdf+p);
    assert(wo::bindPlan(plan,planned)==wo::Status::applied&&planned.graph.characterSelector==0);
    plan.selections[5].selector=7;plan.selections[5].choice.body=0x5df3a;
    for(unsigned p=0;p<4;++p)plan.selections[5].choice.ports[p]=(p<2?0x980000u:0xa80000u)|(0x5df3a+p);
    assert(wo::bindPlan(plan,planned)==wo::Status::applied&&planned.graph.characterSelector==7);
    plan.selections[5].choice.body=0x57cdf;
    for(unsigned p=0;p<4;++p)plan.selections[5].choice.ports[p]=(p<2?0x980000u:0xa80000u)|(0x57cdf+p);
    assert(wo::bindPlan(plan,planned)==wo::Status::unsupportedCharacter);
    plan.selections[5].choice.body=0x5df3a;
    plan.selections[5].choice.empty=true;
    for(unsigned p=0;p<4;++p)plan.selections[5].choice.ports[p]=p<2?0x980000u:0xa80000u;
    assert(wo::bindPlan(plan,planned)==wo::Status::unsupportedCharacter);
    plan.selections[5].choice.ports[0]=1;assert(wo::bindPlan(plan,planned)==wo::Status::invalidInput);
    wo::PendingEngineVector pending;wo::PendingEngineVector::Value retained;
    retained.owner=32;retained.offset=64;retained.words[0][0]=123;pending=retained;
    wo::PendingEngineVector copied(pending);assert(!copied&&pending&&pending->words[0][0]==123);
    copied=retained;copied=pending;assert(!copied&&pending);
    auto* self=&pending;pending=*self;assert(pending);
    wo::PendingEngineVector moved(std::move(pending));assert(moved&&!pending);
    pending=std::move(moved);assert(pending&&!moved&&pending->owner==32);
    pending=std::move(*self);assert(pending);
    const auto r=resources();const auto s=setup();auto v=visit();
    auto runtime=std::make_unique<wo::Runtime>();assert(runtime->construct(r,s)==wo::Status::applied);
    assert(runtime->construct(r,s)==wo::Status::alreadyConstructed);
    auto invalid=s;invalid.graph.globalFx=wo::Branch::unobserved;
    assert(wo::admit(r,invalid)==wo::Status::unobservedGraph);
    invalid.graph.globalFx=wo::Branch::present;assert(wo::admit(r,invalid)==wo::Status::unsupportedGlobalFx);
    invalid=s;invalid.graph.character=wo::Branch::present;
    for(unsigned selector:{3u}) {
        invalid.graph.characterSelector=selector;assert(wo::admit(r,invalid)==wo::Status::unsupportedCharacter);
    }
    invalid.graph.characterSelector=7;assert(wo::admit(r,invalid)==wo::Status::missingResource);
    invalid.graph.characterSelector=8;assert(wo::admit(r,invalid)==wo::Status::missingResource);
    invalid.graph.characterSelector=0;assert(wo::admit(r,invalid)==wo::Status::missingResource);
    invalid.graph.characterSelector=1;assert(wo::admit(r,invalid)==wo::Status::missingResource);
    invalid=s;invalid.graph.filterbank=wo::Branch::present;invalid.filterbank.type=5*65536;
    assert(wo::admit(r,invalid)==wo::Status::missingResource);
    invalid=s;invalid.single.output=1;assert(wo::admit(r,invalid)==wo::Status::unsupportedHostRoute);
    wo::Stereo input{};for(unsigned i=0;i<64;++i){input[0][i]=int(i)*10000-200000;input[1][i]=-input[0][i];}
    // Independent explicit admitted-node composition. No fitting or float
    // conversion precedes POSTMIX. Compare all output/history words.
    pm::SingleOwner single;assert(single.initialize(r.postmix,r.volume,s.single));pm::Output bus;
    std::array<virion::ti2::character::GainHistory,2> gainHistory{};
    std::array<virion::ti2::character::FirstOrderState,2> highpass{};
    wo::Result result;auto output=std::make_unique<wo::SingleOutputOwner>();
    assert(output->construct(r,s.single,{})==wo::Status::applied);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned vector=0;vector<19;++vector) {
        if(vector==5)v.commonGain=0x600000;
        if(vector==12)v.commonGain=0x100000;
        auto words=input;
        for(unsigned ch=0;ch<2;++ch) {
            virion::ti2::character::GainVector gain;assert(gain.begin(v.commonGain,gainHistory[ch],64,6));
            for(auto& word:words[ch])word=*gain.step(virion::ti2::character::firstOrder(word,s.highpass,highpass[ch]));
        }
        assert(single.patchVolumeCoordinate(r.volume,v.patchVolumeCoordinate));
        assert(single.processOriginalPostFx(r.postmix,words,bus,v.coefficients)==pm::Status::applied);
        wo::Stereo expected{};assert(pm::mainStereoWords(bus,expected));
        assert(pm::retire(r.postmix,bus)==pm::Status::applied);
        assert(runtime->process(input,v,*output,result)==wo::Status::applied);
        assert(result.words==expected);
        wo::Stereo finalWords;assert(output->finishEpoch(finalWords)==wo::Status::applied&&finalWords==expected);
        for(unsigned ch=0;ch<2;++ch)assert(runtime->gainHistories()[ch].previousTarget==gainHistory[ch].previousTarget);
    }
    allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
    const auto old=result.words;auto bad=v;bad.patchVolumeCoordinate.reset();
    assert(runtime->process(input,bad,*output,result)==wo::Status::invalidInput&&result.words==old);
    bad=v;bad.owner=33;assert(runtime->process(input,bad,*output,result)==wo::Status::ownerMismatch);
    // A received successor has independent histories; the old owner remains
    // usable. No static/global histories or program-triggered destructive reset.
    auto successor=std::make_unique<wo::Runtime>();auto next=s;next.owner=33;
    assert(successor->construct(r,next)==wo::Status::applied);
    assert(runtime->gainHistories()[0].previousTarget==v.commonGain);
    assert(successor->gainHistories()[0].previousTarget==-8388608);
    // Actual Engine word ring is consumed, not its native floating Effects bus.
    auto engine=std::make_unique<virion::Engine>();virion::Engine::TI2WordBus::Rings rings{};
    for(unsigned ch=0;ch<2;++ch)std::copy(input[ch].begin(),input[ch].end(),rings[ch].begin());
    const virion::ti2::voice_gain::PanCoefficients pan{};assert(engine->setTI2WordBus(pan,rings));
    auto engineOwner=std::make_unique<wo::Runtime>();auto direct=std::make_unique<wo::Runtime>();
    assert(engineOwner->construct(r,s)==wo::Status::applied&&direct->construct(r,s)==wo::Status::applied);
    auto actualOutput=std::make_unique<wo::SingleOutputOwner>();auto directOutput=std::make_unique<wo::SingleOutputOwner>();
    assert(actualOutput->construct(r,s.single,{})==wo::Status::applied&&directOutput->construct(r,s.single,{})==wo::Status::applied);
    // Original rate admission is exact; fractional host rates sharing an
    // integer prefix must reject before taking any original ring words.
    for(unsigned rate:{44100u,48000u}) {
        auto rateSetup=s;rateSetup.sampleRate=rate;
        auto rateOwner=std::make_unique<wo::Runtime>();
        assert(rateOwner->construct(r,rateSetup)==wo::Status::applied);
        auto fractional=std::make_unique<virion::Engine>(double(rate)+.5);
        assert(fractional->setTI2WordBus(pan,rings));
        auto rateVisit=visit();
        assert(fractional->processTI2WordOutput(*rateOwner,0,rateVisit,*actualOutput,result)==wo::Status::unsupportedRate);
        wo::Stereo untouched;assert(fractional->takeTI2InsertWords(0,untouched)&&untouched==input);
    }
    wo::Result expected;v=visit();assert(direct->process(input,v,*directOutput,expected)==wo::Status::applied);
    std::array<float,64> left{},right{};left.fill(123);right.fill(456);bad=v;bad.patchVolumeCoordinate.reset();
    assert(engine->processTI2WordOutput(*engineOwner,0,bad,*actualOutput,result)==wo::Status::invalidInput);
    assert(left[0]==123&&right[0]==456);
    // Native workers cannot inherit original pending vectors or ring bindings.
    auto clone=std::make_unique<virion::Engine>(*engine);
    assert(clone->processTI2WordOutput(*engineOwner,0,v,*actualOutput,result)==wo::Status::sourceUnavailable);
    auto assigned=std::make_unique<virion::Engine>();*assigned=*engine;
    assert(assigned->processTI2WordOutput(*engineOwner,0,v,*actualOutput,result)==wo::Status::sourceUnavailable);
    auto* sourceEngine=engine.get();*engine=*sourceEngine; // self-copy preserves pending
    auto movedEngine=std::make_unique<virion::Engine>(std::move(*engine));engine=std::move(movedEngine);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(engine->processTI2WordOutput(*engineOwner,0,v,*actualOutput,result)==wo::Status::applied);
    assert(virion::Engine::finishTI2WordOutput(*actualOutput,left.data(),right.data())==wo::Status::applied);
    allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
    for(unsigned i=0;i<64;++i)assert(left[i]==float(expected.words[0][i])/8388608.f&&right[i]==float(expected.words[1][i])/8388608.f);
    assert(engine->takeTI2InsertWords(0,input));for(auto& channel:input)for(auto x:channel)assert(x==0);
    // Shared part histories and descriptor activity span old/new graph visits.
    auto cohortA=std::make_unique<wo::Runtime>();auto cohortB=std::make_unique<wo::Runtime>();
    auto shared=std::make_unique<wo::SingleOutputOwner>();
    assert(cohortA->construct(r,s)==wo::Status::applied&&cohortB->construct(r,next)==wo::Status::applied);
    assert(shared->construct(r,s.single,{})==wo::Status::applied);
    input[0].fill(100000);input[1].fill(-100000);v=visit();
    assert(cohortA->process(input,v,*shared,result)==wo::Status::applied);const auto first=result.words;
    v.owner=33;assert(cohortB->process(input,v,*shared,result)==wo::Status::applied);
    for(unsigned i=0;i<64;++i)assert(result.words[0][i]==2*first[0][i]&&result.words[1][i]==2*first[1][i]);
    assert(shared->bus().descriptor[0].active!=0);
    wo::Stereo epoch;assert(shared->finishEpoch(epoch)==wo::Status::applied&&epoch==result.words);
    assert(shared->bus().descriptor[0].active==0);
    // P54E05 does one trailing prefix visit when countdown falls to zero,
    // then skips HP and ring copy while preserving the same owner histories.
    v=visit();v.silence.countdown=0;
    assert(cohortA->needsInsert(v));assert(cohortA->process(input,v,*shared,result)==wo::Status::applied);
    const auto hpBefore=cohortA->highpassHistories();assert(!cohortA->needsInsert(v));
    assert(cohortA->process(input,v,*shared,result)==wo::Status::applied);
    for(unsigned ch=0;ch<2;++ch)assert(cohortA->highpassHistories()[ch].previousInput==hpBefore[ch].previousInput);
    auto actualPost=s;actualPost.graph.postWatch=wo::Branch::present;
    auto postOwner=std::make_unique<wo::Runtime>();assert(postOwner->construct(r,actualPost)==wo::Status::applied);
    v=visit();assert(postOwner->process(input,v,*shared,result)==wo::Status::invalidInput);
    v.postWatchX63=2;v.postWatchY64=-1;assert(postOwner->process(input,v,*shared,result)==wo::Status::applied);
    v.postWatchX63=1;assert(postOwner->process(input,v,*shared,result)==wo::Status::unsupportedPostWatch);
    // Watchdog zero-fill, threshold and countdown are separate from late tail.
    wo::SilenceWatch watch{64,0};input[0].fill(100);input[1].fill(-100);
    assert(wo::silenceWatch(input,watch,0,0,0,64)&&watch.countdown==0x89d&&watch.activity==200);
    assert(wo::silenceWatch(input,watch,0,0,0,64)&&watch.countdown==0x85d);
    watch.countdown=0;assert(wo::silenceWatch(input,watch,0,0,0,64));
    for(const auto& channel:input)for(auto x:channel)assert(x==0);
    assert(wo::Runtime::addedLatencyFrames==0);
    std::cout<<"PASS admitted original word graph/output composition; Engine ring consumer, retained failed vectors, exact final decode, independent owner histories, explicit graph/resource failures, zero allocation\n";
}
