#pragma once
#include "ti2_word_output_resources.hpp"
#include "ti2_program_owners.hpp"
#include "ti2_fx_global_owner.hpp"

namespace virion::ti2::word_output {
// P5CBCF is AFTER pre-FX/HP/common gain and BEFORE Character. Its fields X1F4C/4D are
// independent of the later P5CB83 descriptor deadline/activity X1F49/4A.
struct SilenceWatch { Word countdown=0,activity=0; };
inline bool silenceWatch(Stereo& vector,SilenceWatch& state,
                         Word voices,Word scheduled,Word commonEnabled,Word decrement)noexcept {
    for(auto w:{state.countdown,state.activity,voices,scheduled,commonEnabled,decrement})
        if(!character::sampleWord(w))return false;
    if(decrement<0)return false;
    for(auto& channel:vector)for(auto w:channel)if(!character::sampleWord(w))return false;
    if(std::int64_t(voices)+scheduled>0||commonEnabled)return true;
    if(!state.countdown){for(auto& channel:vector)channel.fill(0);return true;}
    const auto abs=[](Word w){return w<0?-std::int64_t(w):std::int64_t(w);};
    // The complete accumulator retains the sum of both magnitudes; only its
    // store to X1F4D limits. CMPM observes the complete difference.
    const auto level=abs(vector[0][0])+abs(vector[1][0]);
    const auto difference=level-state.activity;
    state.activity=owners::limit(level);
    state.countdown=difference>64||difference< -64?0x89d:std::max(0,state.countdown-decrement);
    return true;
}
struct Visit {
    std::uint64_t owner=0,generation=0;
    Word commonGain=0; // actual X1F6E, not voice fade X1F86
    SilenceWatch silence{};
    owners::State program{};
    Word decrement=0,releaseOwners=0,releaseRate=0;
    std::optional<classic_delay::Context> classicDelayContext;
    std::optional<classic_chorus_word::Context> classicChorusContext;
    std::optional<modern_chorus::Context> modernChorusContext;
    std::optional<classic_chorus_word::ImmediateNull> classicChorusNull;
    std::optional<classic_reverb::Context> classicReverbContext;
    std::optional<classic_reverb::ImmediateNull> classicReverbNull;
    std::optional<tape_delay::Context> tapeDelayContext;
    std::optional<tape_delay::Sources> tapeDelaySources;
    std::optional<classic_eq_phaser::Context> classicEqPhaserContext;
    std::optional<classic_eq_phaser::ImmediateNull> classicEqPhaserNull;
    std::optional<Word> postWatchX63,postWatchY64; // actual P50C93 part words
    std::optional<raw511_late_delay::Context> raw511LateDelayContext;
    Word raw511LateDelayGate=0; // separate raw511 X566B1, with retained54E05 previous word
    // Actual live original filterbank controls at the 64-word join. Ignored
    // only if its concrete graph branch is absent, not because Mix is zero.
    ti2_filterbank::StoredControls filterbank{};
    std::optional<Word> patchVolumeCoordinate;
    postmix::LiveCoefficients coefficients{};
    std::optional<character::cabinet::ReceiverControls> characterCabinet;
    std::optional<character_widener::RawControls> characterWidener;
    std::optional<analog_boost_word::Controls> analogBoost; // actual live X566A7/A8
    std::optional<ti2_filterbank::ring::Context> filterbankRingContext;
    // Actual preexisting output words when Ring's allocated output is not its
    // input. A skipped Mix0 graph retains this buffer; no bypass is invented.
    std::optional<Stereo> filterbankRingOutput;
    std::optional<ti2_filterbank::frequency_shift::Context> filterbankFrequencyShiftContext;
    std::optional<Stereo> filterbankFrequencyShiftOutput;
    std::optional<Word> filterbankCombRateY45;
    std::optional<unsigned> filterbankCombMinimumShift;
    std::optional<ti2_filterbank::varislope::Context> filterbankVariSlopeContext;
    // Actual original56B80 controls and legacy owner words for this visit.
    std::optional<distortion_classic_word::GraphVisit> classicDistortion;
    std::optional<distortion_rate_word::GraphVisit> rateDistortion;
    std::optional<distortion_spice_word::Visit> spiceDistortion;
    std::optional<distortion_spice_word::Resources> spiceDistortionResources;
    // Explicit current neighborhood replaces a setup snapshot when needed.
    std::optional<distortion_classic_word::Resources> classicDistortionResources;
    std::optional<distortion_classic_word::CommonResources> commonDistortionResources;
    std::optional<ti2_filterbank::comb::canonical::Context> filterbankCombMemoryContext;
    // Borrowed for this process call only. A bound Tape graph reads this
    // executing DSP's current program bank instead of a diagnostic snapshot.
    const canonical_memory::Owner* tapeDelayControlOwner=nullptr;
};
struct Result {
    Stereo words{};
    SilenceWatch silence{};
    owners::State program{};
    std::optional<ti2_filterbank::ring::Context> filterbankRingContext;
    std::optional<ti2_filterbank::frequency_shift::Context> filterbankFrequencyShiftContext;
    std::optional<classic_delay::Context> classicDelayContext;
    std::optional<classic_reverb::Context> classicReverbContext;
    std::optional<raw511_late_delay::Context> raw511LateDelayContext;
    std::optional<classic_chorus_word::Context> classicChorusContext;
    std::optional<classic_eq_phaser::Context> classicEqPhaserContext;
    std::optional<Word> classicEqGainXF;
    std::optional<ti2_filterbank::CoefficientWrites> filterbankCoefficientWrites;
    std::optional<tape_delay::Context> tapeDelayContext;
    std::optional<modern_chorus::Context> modernChorusContext;
    std::optional<ti2_filterbank::comb::canonical::Context> filterbankCombMemoryContext;
};
// One actual Single part/configuration owner, shared by every retained program
// graph targeting that partY. Output descriptors and epochs are shared, too.
class SingleOutputOwner final {
    friend class Runtime;
public:
    Status construct(const Resources& resources,postmix::SingleSnapshot snapshot,const Stereo& originalScratch) {
        if(initialized_)return Status::alreadyConstructed;
        if(snapshot.output!=0x451ec4||snapshot.mode!=0)return Status::unsupportedHostRoute;
        if(!resources.volume.hasSustainSlope)return Status::missingResource;
        for(auto w:resources.volume.sustain)if(!character::sampleWord(w))return Status::invalidInput;
        const auto* route=postmix::findRoute(resources.postmix,snapshot.output);
        if(!postmix::validResources(resources.postmix)||!route)return Status::missingResource;
        if(resources.postmix.descriptor[route->left].lane!=12||resources.postmix.descriptor[route->right].lane!=28)
            return Status::unsupportedHostRoute;
        for(const auto& lane:originalScratch)for(auto word:lane)if(!character::sampleWord(word))return Status::invalidInput;
        postmix::SingleOwner single;
        if(!single.initialize(resources.postmix,resources.volume,snapshot))return Status::missingResource;
        resources_=resources.postmix;tables_=resources.volume;single_=single;scratch_=originalScratch;
        originalPartY_=snapshot.partYAddress;initialized_=true;return Status::applied;
    }
    Status restoreClassicChorus(const lfo_words::Resources& resources,const std::array<classic_chorus_word::Ring,2>& rings,
                               const std::array<unsigned,2>& originalBases,const classic_chorus_word::State& actual){
        if(!initialized_)return Status::uninitialized;if(!classic_delay::validLfoResources(resources))return Status::missingResource;
        classic_chorus_word::Owner next;if(!next.restore(rings,originalBases,actual))return Status::invalidInput;
        classicChorusResources_=resources;classicChorus_=std::move(next);return Status::applied;
    }
    bool constructClassicChorusCells(part_control::PartSnapshot& actual)noexcept{
        const auto target=actual.originalR1+(actual.originalR1>=0x4000?0x169u:0u);
        if(!initialized_||target!=originalPartY_||!classic_chorus_word::construct(actual))return false;
        classicChorus_=classic_chorus_word::Owner{};return true;
    }
    bool publishClassicChorusState(const classic_chorus_word::State& actual)noexcept{return initialized_&&classicChorus_.publishActualState(actual);}
    const classic_chorus_word::Graph* classicChorus()const noexcept{return classicChorus_.graph();}
    // Setup restores the actual shared PART state and an already allocated,
    // DMA-populated ring. Ordinary graph/MIDI events never infer this reset.
    Status restoreClassicDelay(const lfo_words::Resources& resources,const classic_delay::Ring& ring,
                              unsigned originalBase,const classic_delay::State& actual) {
        if(!initialized_)return Status::uninitialized;
        if(!classic_delay::validLfoResources(resources))return Status::missingResource;
        classic_delay::Owner owner;if(!owner.restore(ring,originalBase,actual))return Status::invalidInput;
        classicDelayResources_=resources;classicDelay_=std::move(owner);return Status::applied;
    }
    bool publishClassicDelayState(const classic_delay::State& actual)noexcept{return initialized_&&classicDelay_.publishActualState(actual);}
    const classic_delay::Graph* classicDelay()const noexcept{return classicDelay_.graph();}
    // Actual setup constructor only. P50EF5 invalidates both allocation
    // descriptors; it does not free or clear the caller's original heap.
    bool constructClassicCells(part_control::PartSnapshot& actual)noexcept {
        const auto target=actual.originalR1+(actual.originalR1>=0x4000?0x169u:0u);
        if(!initialized_||target!=originalPartY_||!classic_reverb::construct(actual))return false;
        classicDelay_=classic_delay::Owner{};classicReverb_=classic_reverb::Owner{};return true;
    }
    // MAIN56576 invokes563A9/50C8F at the actual PART+1B cells. This
    // allocation/snapshot belongs to that subregion, independently of Delay.
    Status restoreClassicReverb(const classic_reverb::Resources& resources,const classic_reverb::Ring& ring,
                               unsigned originalBase,unsigned actualPartY,const classic_reverb::State& actual) {
        if(!initialized_)return Status::uninitialized;
        if(actualPartY!=originalPartY_+0x1b)return Status::ownerMismatch;
        if(!resources.valid())return Status::missingResource;
        classic_reverb::Owner owner;if(!owner.restore(ring,originalBase,actual))return Status::invalidInput;
        classicReverbResources_=resources;classicReverb_=std::move(owner);return Status::applied;
    }
    bool publishClassicReverbState(const classic_reverb::State& actual)noexcept{return initialized_&&classicReverb_.publishActualState(actual);}
    const classic_reverb::Graph* classicReverb()const noexcept{return classicReverb_.graph();}
    Status restoreClassicEqPhaser(const classic_eq_phaser::Resources& resources,const lfo_words::Resources& waves,
                                  unsigned actualPartY,const classic_eq_phaser::State& actual) {
        if(!initialized_)return Status::uninitialized;if(actualPartY!=originalPartY_)return Status::ownerMismatch;
        if(!resources.valid()||!classic_delay::validLfoResources(waves))return Status::missingResource;
        classic_eq_phaser::Owner next;if(!next.restore(actual))return Status::invalidInput;auto copiedWaves=waves;
        classicEqPhaserResources_=resources;classicEqPhaserWaves_=std::move(copiedWaves);classicEqPhaser_=next;return Status::applied;
    }
    bool constructClassicEqPhaserCells(part_control::PartSnapshot& actual)noexcept {
        const auto target=actual.originalR1+(actual.originalR1>=0x4000?0x169u:0u);
        if(!initialized_||target!=originalPartY_||!classic_eq_phaser::constructCells(actual))return false;
        classicEqPhaser_=classic_eq_phaser::Owner{};return true;
    }
    bool publishClassicEqPhaserState(const classic_eq_phaser::State& actual)noexcept{return initialized_&&classicEqPhaser_.publishActualState(actual);}
    const classic_eq_phaser::State* classicEqPhaserState()const noexcept{return classicEqPhaser_.state();}
    PerformanceReceiveResult receive(unsigned controller,Word rawQ16,PerformanceReceiverContext context)noexcept {
        return initialized_?single_.receive(tables_,controller,rawQ16,context):PerformanceReceiveResult{};
    }
    bool masterVolume(Word rawQ16)noexcept {return initialized_&&single_.masterVolume(resources_,rawQ16);}
    // One original P55293 epoch, after ALL retained graph POSTMIX visits. Silent
    // epochs also call this service to retain its delayed unused-lane clearing.
    Status finishEpoch(Stereo& words)noexcept {
        if(!initialized_)return Status::uninitialized;
        auto bus=output_;Stereo main;
        if(!postmix::mainStereoWords(bus,main)||postmix::retire(resources_,bus)!=postmix::Status::applied)
            return Status::invalidInput;
        words=main;output_=bus;return Status::applied;
    }
    // Actual PART X35/Y35/X36/Y36 after an explicitly serviced legacy
    // receiver/reset. Graph construction never resets this canonical owner.
    bool publishLegacyDistortionHistory(const distortion_classic_word::CommonLegacyState& actual)noexcept {
        if(!initialized_)return false;
        for(auto row:actual.history)for(auto w:row)if(!character::sampleWord(w))return false;
        legacyDistortionHistory_=actual;return true;
    }
    const auto& legacyDistortionHistory()const noexcept{return legacyDistortionHistory_;}
    bool initialized()const noexcept{return initialized_;}
    const postmix::SingleOwner& part()const noexcept{return single_;}
    const postmix::Output& bus()const noexcept{return output_;}
private:
    bool initialized_=false;
    postmix::Resources resources_{};EnvelopeTables tables_{};
    postmix::SingleOwner single_{};postmix::Output output_{};Stereo scratch_{};
    classic_delay::Owner classicDelay_{};lfo_words::Resources classicDelayResources_{};
    classic_chorus_word::Owner classicChorus_{};lfo_words::Resources classicChorusResources_{};
    unsigned originalPartY_=0;classic_reverb::Owner classicReverb_{};classic_reverb::Resources classicReverbResources_{};
    std::optional<distortion_classic_word::CommonLegacyState> legacyDistortionHistory_;
    classic_eq_phaser::Owner classicEqPhaser_{};classic_eq_phaser::Resources classicEqPhaserResources_{};lfo_words::Resources classicEqPhaserWaves_{};
};
// One concrete original graph owner. Keep old instances alive across received
// equal-selector/program events; constructing a successor does not touch them.
// Resource replacement/reconstruction is rejected. Destruction belongs to the
// recovered owner service, NOT MIDI note-off, silence, panic or a new program.
class Runtime final {
public:
    static constexpr unsigned vectorFrames=64;
    // This API consumes and emits a complete ORIGINAL vector at its existing
    // scheduler boundary. It introduces zero samples of buffering latency.
    // A streaming host collecting vectors must declare its additional latency.
    static constexpr unsigned addedLatencyFrames=0;
    Status construct(const Resources& resources,const Setup& setup) {
        if(initialized_)return Status::alreadyConstructed;
        const auto status=admit(resources,setup);if(status!=Status::applied)return status;
        postmix::SingleOwner single;
        if(!single.initialize(resources.postmix,resources.volume,setup.single))return Status::missingResource;
        character::FixedRuntime character;
        analog_boost_word::Owner analogBoost;character::cabinet::Graph cabinet;character_widener::Graph widener;
        if(setup.graph.character==Branch::present&&setup.graph.characterSelector==0) {
            if(!analogBoost.receive(225,setup.analogBoost->amount)||!analogBoost.receive(226,setup.analogBoost->tune))return Status::invalidInput;
        } else if(setup.graph.character==Branch::present&&setup.graph.characterSelector==7) {
            if(!widener.construct())return Status::invalidInput;
        } else if(setup.graph.character==Branch::present&&setup.graph.characterSelector==8) {
            if(!cabinet.construct())return Status::invalidInput;
        } else if(setup.graph.character==Branch::present) {
            if(!character.setResource(*resources.character))return Status::missingResource;
            character.prepare(setup.sampleRate);
            if(!character.construct(setup.graph.characterSelector))return Status::unsupportedCharacter;
        }
        ti2_filterbank::XFadeGraph filterbank;
        ti2_filterbank::varislope::Graph variSlope;
        ti2_filterbank::vowel::Graph vowel;
        ti2_filterbank::ring::Graph ring;
        ti2_filterbank::frequency_shift::Graph frequencyShift;
        ti2_filterbank::comb::Owner comb;ti2_filterbank::comb::canonical::Owner combMemory;
        tape_delay::Graph tape;
        distortion_classic_word::Graph distortion;
        distortion_rate_word::Graph rateDistortion;
        distortion_spice_word::Graph spice;modern_chorus::Owner modernChorus;
        if(setup.graph.chorus==Branch::present&&setup.graph.chorusSelector>=2&&!modernChorus.restore(resources.modernChorus->programs[setup.graph.chorusSelector-2],*setup.modernChorusSnapshot))return Status::invalidInput;
        if(setup.graph.distortion==Branch::present){if(distortion_spice_word::selector(setup.graph.distortionSelector)){if(!spice.construct(setup.graph.distortionSelector))return Status::unsupportedDistortion;}else if(distortion_rate_word::selector(setup.graph.distortionSelector)){if(!rateDistortion.construct(setup.graph.distortionSelector))return Status::unsupportedDistortion;}else if(!distortion.construct(setup.graph.distortionSelector))return Status::unsupportedDistortion;}
        if(setup.graph.filterbank==Branch::present&&setup.filterbank.type==65536) {
            if(!ring.construct())return Status::invalidInput;
        } else if(setup.graph.filterbank==Branch::present&&setup.filterbank.type==2*65536) {
            if(!frequencyShift.construct())return Status::invalidInput;
        } else if(setup.graph.filterbank==Branch::present&&setup.filterbank.type==3*65536) {
            if(!vowel.construct())return Status::invalidInput;
        } else if(setup.graph.filterbank==Branch::present&&setup.filterbank.type==4*65536) {
            if(setup.filterbankCombMemory){if(!combMemory.restore(*setup.filterbankCombMemory))return Status::invalidInput;}
            else if(!comb.construct(*setup.filterbankCombRings,{}))return Status::invalidInput;
        } else if(setup.graph.filterbank==Branch::present&&ti2_filterbank::varislope::selector(unsigned(setup.filterbank.type/65536))) {
            if(!variSlope.construct(unsigned(setup.filterbank.type/65536)))return Status::invalidInput;
        } else if(setup.graph.filterbank==Branch::present) {
            const auto& r=*resources.filterbank;
            const auto coefficients=ti2_filterbank::XFadeProcessor::generate(
                setup.filterbank,setup.rateWord,r.controls,r.denominator);
            if(!coefficients||!filterbank.construct(unsigned(setup.filterbank.type/65536),*coefficients))
                return Status::unsupportedFilterBank;
        }
        if(setup.graph.postWatch==Branch::present&&setup.graph.postWatchSelector>0&&!tape.construct(setup.graph.postWatchSelector,*setup.tapeDelayAllocation,*setup.tapeDelayOutput))return Status::invalidInput;
        if(setup.graph.raw511LateDelay==Branch::present&&!raw511LateDelay_.restore(*setup.raw511LateDelay))return Status::invalidInput;
        resources_=resources;setup_=setup;cabinet_=cabinet;widener_=widener;character_=character;filterbank_=filterbank;variSlope_=variSlope;analogBoost_=analogBoost;vowel_=vowel;ring_=ring;frequencyShift_=frequencyShift;distortion_=distortion;rateDistortion_=rateDistortion;spice_=spice;tape_=tape;comb_=std::move(comb);combMemory_=std::move(combMemory);setup_.filterbankCombMemory=nullptr;modernChorus_=std::move(modernChorus);setup_.modernChorusSnapshot.reset();setup_.filterbankCombRings=nullptr;
        initialized_=true;return Status::applied;
    }
    // P54E05 caches the preceding X1F4C and skips only if current+previous
    // is zero. This includes the real one-vector trailing visit at transition0.
    bool needsInsert(const Visit& visit)const noexcept {
        return std::int64_t(visit.silence.countdown)+earlyWatchPrevious_!=0;
    }
    Status process(const Stereo& input,const Visit& visit,SingleOutputOwner& output,Result& result)noexcept {
        return processImpl(input,visit,output,result,nullptr);
    }
    // Serialize all retained graph visits on ONE executing DSP with the same
    // canonical globals. Global service and random-vector visits remain explicit
    // original scheduler events; processing a vector does not imply either one.
    Status process(const Stereo& input,const Visit& visit,SingleOutputOwner& output,
                   Result& result,fx_global::Owner& globals)noexcept {
        const auto context=globals.snapshot();if(!context)return Status::uninitialized;
        auto actual=visit;
        actual.filterbankRingContext=*context;
        actual.filterbankFrequencyShiftContext=*context;
        return processImpl(input,actual,output,result,&globals);
    }
private:
    Status processImpl(const Stereo& input,const Visit& visit,SingleOutputOwner& output,
                       Result& result,fx_global::Owner* globals)noexcept {
        if(!initialized_||!output.initialized_)return Status::uninitialized;
        if(visit.owner!=setup_.owner||visit.generation!=setup_.generation)return Status::ownerMismatch;
        for(const auto& channel:input)for(auto x:channel)if(!character::sampleWord(x))return Status::invalidInput;
        if(!character::sampleWord(visit.commonGain)||!character::sampleWord(visit.silence.countdown)||
           !character::sampleWord(visit.raw511LateDelayGate))return Status::invalidInput;

        if(setup_.graph.raw511LateDelay!=Branch::present&&std::int64_t(visit.raw511LateDelayGate)+raw511LateDelayPrevious_!=0)return Status::unsupportedRaw511LateDelay;
        // Clone only mutable histories, not immutable table resources. Failed
        // admission leaves every history, descriptor epoch and caller word intact.
        auto cabinet=cabinet_;auto widener=widener_;auto hp=highpass_;auto gainHistory=gainHistory_;auto character=character_;auto analogBoost=analogBoost_;
        auto filterbank=filterbank_;auto variSlope=variSlope_;auto vowel=vowel_;auto ring=ring_;auto frequencyShift=frequencyShift_;auto distortion=distortion_;auto rateDistortion=rateDistortion_;auto spice=spice_;
        std::optional<ti2_filterbank::ring::Context> ringContext;
        std::optional<ti2_filterbank::frequency_shift::Context> frequencyShiftContext;auto single=output.single_;auto bus=output.output_;auto legacyDistortionHistory=output.legacyDistortionHistory_;
        bool combStaged=false;std::optional<ti2_filterbank::comb::canonical::Context> combMemoryContext;
        std::optional<ti2_filterbank::CoefficientWrites> filterbankCoefficientWrites;
        const bool prefix=needsInsert(visit);
        auto words=prefix?input:output.scratch_;auto silence=visit.silence;auto program=visit.program;
        if(!single.patchVolumeCoordinate(output.tables_,visit.patchVolumeCoordinate))return Status::invalidInput;
        // Original56540 selects table576DF here, before HP5655B/5655E.
        if(prefix&&setup_.graph.filterbank==Branch::present) {
            if(visit.filterbank.type!=setup_.filterbank.type)return Status::unsupportedFilterBank;
            if(visit.filterbank.type==65536) {
                if(!visit.filterbankRingContext)return Status::invalidInput;
                auto context=*visit.filterbankRingContext;const auto layout=*setup_.filterbankRingLayout;
                if((!layout.outputInPlace[0]||!layout.outputInPlace[1])&&!visit.filterbankRingOutput)return Status::invalidInput;
                if(!ring.begin(*resources_.filterbankRing,visit.filterbank,setup_.rateWord,64,6,context,layout))return Status::invalidInput;
                for(unsigned i=0;i<64;++i) {
                    const character::WordStereo source{words[0][i],words[1][i]};
                    const character::WordStereo existing=visit.filterbankRingOutput?
                        character::WordStereo{(*visit.filterbankRingOutput)[0][i],(*visit.filterbankRingOutput)[1][i]}:source;
                    const auto next=ring.step(*resources_.filterbankRing,source,existing);if(!next)return Status::invalidInput;
                    words[0][i]=(*next)[0];words[1][i]=(*next)[1];
                }
                ringContext=context;
            } else if(visit.filterbank.type==2*65536) {
                if(!visit.filterbankFrequencyShiftContext)return Status::invalidInput;
                auto context=*visit.filterbankFrequencyShiftContext;const auto layout=*setup_.filterbankFrequencyShiftLayout;
                if((!layout.outputInPlace[0]||!layout.outputInPlace[1])&&!visit.filterbankFrequencyShiftOutput)return Status::invalidInput;
                if(!frequencyShift.begin(*resources_.filterbankFrequencyShift,visit.filterbank,setup_.rateWord,64,6,context,layout))return Status::invalidInput;
                for(unsigned i=0;i<64;++i) {
                    const character::WordStereo source{words[0][i],words[1][i]};
                    const character::WordStereo existing=visit.filterbankFrequencyShiftOutput?
                        character::WordStereo{(*visit.filterbankFrequencyShiftOutput)[0][i],(*visit.filterbankFrequencyShiftOutput)[1][i]}:source;
                    const auto next=frequencyShift.step(*resources_.filterbankFrequencyShift,source,existing);if(!next)return Status::invalidInput;
                    words[0][i]=(*next)[0];words[1][i]=(*next)[1];
                }
                frequencyShiftContext=context;
            } else if(visit.filterbank.type==3*65536) {
                const auto c=ti2_filterbank::vowel::controls(*resources_.filterbankVowel,visit.filterbank,setup_.rateWord);
                if(!c||!vowel.begin(*c,64,6,*setup_.filterbankVowelLayout))return Status::invalidInput;
                for(unsigned i=0;i<64;++i) {
                    const auto next=vowel.step({words[0][i],words[1][i]});if(!next)return Status::invalidInput;
                    words[0][i]=(*next)[0];words[1][i]=(*next)[1];
                }
            } else if(visit.filterbank.type==4*65536) {
                if(combMemory_.graph()){
                    if(!visit.filterbankCombMemoryContext)return Status::invalidInput;auto context=*visit.filterbankCombMemoryContext;
                    if(!context.valid()||context.y[0x2e]!=64||context.y[0x2d]!=6||context.y[0x43]!=setup_.rateWord)return Status::invalidInput;
                    const auto overlay=[&](unsigned address,Word value){for(unsigned i=0;i<context.liveXCount;++i)if(context.liveX[i].address==address){context.liveX[i].value=value;return true;}return false;};
                    if(!overlay(0x1f48,program.reload)||!overlay(0x56699,visit.filterbank.mix)||!overlay(0x5669a,visit.filterbank.frequency)||!overlay(0x5669b,visit.filterbank.resonance)||!overlay(0x5669e,visit.filterbank.slope))return Status::missingMemory;
                    ti2_filterbank::comb::canonical::Audio source{},target{};for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<64;++i)source[ch][i]=words[ch][i];
                    const auto status=combMemory_.stage(*resources_.filterbankComb,context,source,target);
                    if(status==ti2_filterbank::comb::canonical::Status::missingWord)return Status::missingMemory;
                    if(status==ti2_filterbank::comb::canonical::Status::missingAllocation)return Status::missingAllocation;
                    if(status!=ti2_filterbank::comb::canonical::Status::applied)return Status::invalidInput;
                    for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<64;++i)words[ch][i]=target[ch][i];
                    for(unsigned i=0;i<context.liveXCount;++i)if(context.liveX[i].address==0x1f48)program.reload=context.liveX[i].value;combMemoryContext=context;
                }else{
                    if(visit.filterbankCombMemoryContext||!visit.filterbankCombRateY45||!visit.filterbankCombMinimumShift||*visit.filterbankCombMinimumShift>6)return Status::invalidInput;
                    std::array<character::WordStereo,64> source{},target{};
                    for(unsigned i=0;i<64;++i)source[i]={words[0][i],words[1][i]};
                    if(!comb_.stage(*resources_.filterbankComb,visit.filterbank,{setup_.rateWord,*visit.filterbankCombRateY45},source.data(),target.data(),64,6,*visit.filterbankCombMinimumShift))return Status::invalidInput;
                    for(unsigned i=0;i<64;++i){words[0][i]=target[i][0];words[1][i]=target[i][1];}combStaged=true;
                }
            } else if(ti2_filterbank::varislope::selector(unsigned(visit.filterbank.type/65536))) {
                if(!visit.filterbankVariSlopeContext||!variSlope.process(*resources_.filterbankVariSlope,*visit.filterbankVariSlopeContext,visit.filterbank,setup_.rateWord,words))return Status::invalidInput;
                filterbankCoefficientWrites=variSlope.producedScratch();if(!filterbankCoefficientWrites)return Status::invalidInput;
            } else {
                const auto& r=*resources_.filterbank;
                ti2_filterbank::CoefficientWrites produced;
                const auto c=ti2_filterbank::XFadeProcessor::generate(visit.filterbank,setup_.rateWord,r.controls,r.denominator,&produced);
                if(!c||!filterbank.coefficients(*c))return Status::invalidInput;
                for(unsigned i=0;i<64;++i) {
                    const auto next=filterbank.step({words[0][i],words[1][i]});if(!next)return Status::invalidInput;
                    words[0][i]=(*next)[0];words[1][i]=(*next)[1];
                }
                filterbankCoefficientWrites=produced;
            }
        }
        if(prefix&&setup_.graph.distortion==Branch::present&&distortion_spice_word::selector(setup_.graph.distortionSelector)) {
            if(!visit.spiceDistortion||visit.spiceDistortion->source.rate!=setup_.rateWord)return Status::invalidInput;
            const auto& resources=*resources_.classicDistortion;
            const auto& actual=visit.spiceDistortionResources?*visit.spiceDistortionResources:*resources.spice;
            if(!spice.processOriginal(actual,resources.controls,*visit.spiceDistortion,words))return Status::invalidInput;
        } else if(prefix&&setup_.graph.distortion==Branch::present&&distortion_rate_word::selector(setup_.graph.distortionSelector)) {
            if(!visit.rateDistortion||visit.rateDistortion->rate!=setup_.rateWord)return Status::invalidInput;
            const auto& resources=*resources_.classicDistortion;
            const auto& neighborhood=visit.classicDistortionResources?*visit.classicDistortionResources:resources.legacy;
            const auto* common=visit.commonDistortionResources?&*visit.commonDistortionResources:resources.common?&*resources.common:nullptr;
            auto actual=*visit.rateDistortion;
            if(actual.actualLegacyHistory)legacyDistortionHistory=actual.actualLegacyHistory;
            const bool stateful=setup_.graph.distortionSelector<18&&(actual.legacySelector==7||actual.legacySelector>=9);
            if(stateful){if(!legacyDistortionHistory)return Status::sourceUnavailable;actual.actualLegacyHistory=legacyDistortionHistory;}
            if(!rateDistortion.processOriginal(*resources.rate,resources.controls,neighborhood,common,actual,words))return Status::invalidInput;
            if(stateful)legacyDistortionHistory=rateDistortion.legacyHistory();
        } else if(prefix&&setup_.graph.distortion==Branch::present) {
            if(!visit.classicDistortion||visit.classicDistortion->rate!=setup_.rateWord)return Status::invalidInput;
            const auto& resources=*resources_.classicDistortion;
            const auto& neighborhood=visit.classicDistortionResources?*visit.classicDistortionResources:resources.legacy;
            const auto* common=visit.commonDistortionResources?&*visit.commonDistortionResources:resources.common?&*resources.common:nullptr;
            auto actual=*visit.classicDistortion;
            if(setup_.graph.distortionSelector<=7){
                if(actual.legacyHistory)legacyDistortionHistory=actual.legacyHistory;
                if(actual.legacySelector==7){if(!legacyDistortionHistory)return Status::sourceUnavailable;actual.legacyHistory=legacyDistortionHistory;}
            }
            if(!distortion.processOriginal(neighborhood,resources.controls,actual,words,common))return Status::invalidInput;
            if(setup_.graph.distortionSelector<=7&&actual.legacySelector==7)legacyDistortionHistory=distortion.legacyHistory();
        }
        const auto* combWrites=combMemoryContext?combMemory_.writes():nullptr;
        const auto sameCombAperture=[&](const std::optional<classic_delay::Memory>& memory){if(!combMemoryContext)return true;if(!memory)return false;const auto& a=*memory;const auto& b=combMemoryContext->memory;return a.data==b.data&&a.base==b.base&&a.count==b.count;};
        std::optional<classic_eq_phaser::Context> eqPhaserContext;std::optional<Word> eqGainXF;
        const classic_delay::WriteJournal* eqPhaserWrites=nullptr;
        if(prefix){
            if(output.classicEqPhaser_.state()){
                if(!visit.classicEqPhaserContext||visit.classicEqPhaserNull)return Status::invalidInput;
                auto context=*visit.classicEqPhaserContext;context.priorCombWrites=combWrites;
                if(context.memory&&!sameCombAperture(context.memory))return Status::missingMemory;
                const auto status=output.classicEqPhaser_.stage(output.classicEqPhaserResources_,output.classicEqPhaserWaves_,context,words);
                if(status==classic_eq_phaser::Status::missingMemory)return Status::missingMemory;
                if(status==classic_eq_phaser::Status::missingAllocation)return Status::missingAllocation;
                if(status==classic_eq_phaser::Status::unsupportedVocoder||status==classic_eq_phaser::Status::unsupportedStage)return Status::unsupportedClassicSubchain;
                if(status!=classic_eq_phaser::Status::applied)return Status::invalidInput;
                eqPhaserContext=context;eqGainXF=context.scratch.gainXF;eqPhaserWrites=&output.classicEqPhaser_.writes();
                if(combStaged&&eqPhaserWrites->size())return Status::missingMemory;
            }else{
                if(visit.classicEqPhaserContext)return Status::missingResource;
                if(!visit.classicEqPhaserNull)return Status::invalidInput;
                if(!visit.classicEqPhaserNull->valid())return Status::unsupportedClassicSubchain;
                eqGainXF=0x4000;
            }
        }
        const auto sameEqAperture=[&](const std::optional<classic_delay::Memory>& memory){
            if(!eqPhaserWrites||!eqPhaserWrites->size())return true;
            if(!memory||!eqPhaserContext->memory)return false;
            const auto& a=*memory;const auto& b=*eqPhaserContext->memory;
            return a.data==b.data&&a.base==b.base&&a.count==b.count;
        };
        // These borrowed journal readers describe this visit's ordered prefix.
        // Untouched addresses remain absent so canonical reads stay last.
        struct EarlierEffects {
            const tape_delay::MemoryVisit* tape=nullptr;const modern_chorus::Graph* modern=nullptr;
            const classic_delay::WriteJournal* chorus=nullptr;const classic_delay::WriteJournal* eq=nullptr;const classic_delay::CombWriteJournal* comb=nullptr;
            const void* owner=nullptr;std::optional<Word>(*wordAt)(const void*,unsigned)noexcept=nullptr;
            static std::optional<Word> read(const void* p,unsigned at)noexcept {
                const auto& v=*static_cast<const EarlierEffects*>(p);
                if(v.tape)if(const auto w=v.tape->staged(at))return w;
                if(v.modern)if(const auto w=v.modern->writes().latest(at))return w;
                if(v.chorus)if(const auto w=v.chorus->latest(at))return w;
                if(v.eq)if(const auto w=v.eq->latest(at))return w;
                if(v.comb)if(const auto w=v.comb->latest(at))return w;
                return v.wordAt?v.wordAt(v.owner,at):std::nullopt;
            }
        };
        EarlierEffects modernEarlier,delayEarlier,reverbEarlier;
        std::optional<classic_chorus_word::Context> chorusContext;
        std::optional<modern_chorus::Context> modernContext;
        if(prefix&&setup_.graph.chorus==Branch::present&&setup_.graph.chorusSelector>=2){
            if(!visit.modernChorusContext||visit.classicChorusContext||visit.classicChorusNull)return Status::invalidInput;
            if(combStaged)return Status::missingMemory;
            auto context=*visit.modernChorusContext;if(bool(context.precedingOwner)!=bool(context.precedingWord))return Status::invalidInput;if(context.y[0x43]!=setup_.rateWord)return Status::invalidInput;
            if(!sameEqAperture(context.memory)||!sameCombAperture(context.memory))return Status::missingMemory;
            modernEarlier.eq=eqPhaserWrites;modernEarlier.comb=combWrites;modernEarlier.owner=context.precedingOwner;modernEarlier.wordAt=context.precedingWord;
            context.precedingOwner=&modernEarlier;context.precedingWord=EarlierEffects::read;
            if(globals){const auto base=frequencyShiftContext?frequencyShiftContext:ringContext?ringContext:globals->snapshot();if(!base)return Status::uninitialized;context.y[0x4a]=base->randomY4A;context.y[0x4b]=base->randomY4B;}
            const auto status=modernChorus_.stage(*resources_.modernChorus,context,words);
            if(status==modern_chorus::Status::missingAllocation)return Status::missingAllocation;
            if(status==modern_chorus::Status::missingWord)return Status::missingMemory;
            if(status!=modern_chorus::Status::applied)return Status::invalidInput;modernContext=context;
        }
        if(prefix&&setup_.graph.chorus==Branch::present&&setup_.graph.chorusSelector==1){
            if(output.classicChorus_.graph()){
                if(!visit.classicChorusContext||visit.classicChorusNull)return Status::invalidInput;
                if(combStaged)return Status::missingMemory; // Comb canonical aperture coordination remains explicit
                auto context=*visit.classicChorusContext;context.priorEqPhaserWrites=eqPhaserWrites;context.priorCombWrites=combWrites;
                if(!sameCombAperture(context.memory))return Status::missingMemory;
                if(!sameEqAperture(context.memory))return Status::missingMemory;
                const auto status=output.classicChorus_.stage(output.classicChorusResources_,context,words);
                if(status==classic_chorus_word::Status::missingMemory)return Status::missingMemory;
                if(status!=classic_chorus_word::Status::applied)return Status::invalidInput;chorusContext=context;
            }else{if(visit.classicChorusContext)return Status::missingResource;if(!visit.classicChorusNull)return Status::invalidInput;if(!visit.classicChorusNull->valid())return Status::sourceUnavailable;}
        }
        const auto* chorusWrites=chorusContext?&output.classicChorus_.stagedGraph()->allWrites():nullptr;
        const auto sameChorusAperture=[&](const std::optional<classic_delay::Memory>& memory){if(modernContext){const auto& m=modernContext->memory;if(!memory||m.data!=memory->data||m.base!=memory->base||m.count!=memory->count)return false;}if(!chorusContext)return true;if(!chorusContext->memory||!memory)return false;const auto& c=*chorusContext->memory;const auto& later=*memory;return c.data==later.data&&c.base==later.base&&c.count==later.count;};
        for(unsigned channel=0;channel<2;++channel) {
            character::GainVector gain;
            if(setup_.graph.commonGain==Branch::present&&!gain.begin(visit.commonGain,gainHistory[channel],64,6,true))
                return Status::invalidInput;
            for(auto& word:words[channel]) {
                if(prefix)word=character::firstOrder(word,setup_.highpass,hp[channel]);
                if(setup_.graph.commonGain==Branch::present) {
                    const auto value=gain.step(word);if(!value)return Status::invalidInput;word=*value;
                }
            }
        }
        if(!silenceWatch(words,silence,program.voices,program.scheduled,program.commonEnabled,visit.decrement))
            return Status::invalidInput;
        // Selected0 executes the physical PART's shared Classic Delay owner.
        std::optional<classic_delay::Context> classicContext;
        std::optional<tape_delay::Context> tapeContext;tape_delay::Graph tapeNext;
        if(setup_.graph.postWatch==Branch::present&&setup_.graph.postWatchSelector>0) {
            if(combStaged)return Status::missingMemory; // bounded Comb has no canonical staged heap
            if(!visit.tapeDelayContext)return Status::invalidInput;
            auto context=*visit.tapeDelayContext;context.activity1F48=program.reload;
            if(!context.valid())return Status::invalidInput;
            auto sources=visit.tapeDelaySources;
            if(setup_.tapeDelayControlAddress) {
                if(sources)return Status::invalidInput;
                if(!visit.tapeDelayControlOwner)return Status::missingMemory;
                const auto& owner=*visit.tapeDelayControlOwner;
                const auto& heap=context.memory;
                // The original control bank and Tape history belong to the
                // same DSP. Check the base of the already initialized borrow.
                if(heap.base<canonical_memory::Owner::externalBegin || heap.base>=canonical_memory::Owner::end ||
                   !heap.count || heap.count>canonical_memory::Owner::end-heap.base ||
                   owner.initializedSpan(canonical_memory::Area::x,heap.base,1)!=heap.data)
                    return Status::ownerMismatch;
                const auto controls=tape_delay::readPublishedControls(owner,*setup_.tapeDelayControlAddress);
                if(!controls)return Status::missingMemory;
                if(controls->selector!=Word(setup_.graph.postWatchSelector*65536u))return Status::ownerMismatch;
                sources=controls->source;
            }
            if(!sources)return Status::invalidInput;
            const auto same=[&](const classic_delay::Memory& m){return m.data==context.memory.data&&m.base==context.memory.base&&m.count==context.memory.count;};
            if(output.classicReverb_.graph()&&(!visit.classicReverbContext||!visit.classicReverbContext->common.memory||!same(*visit.classicReverbContext->common.memory)))return Status::missingMemory;
            if(visit.raw511LateDelayContext&&!same(visit.raw511LateDelayContext->memory))return Status::missingMemory;
            if(globals){const auto base=frequencyShiftContext?frequencyShiftContext:ringContext?ringContext:globals->snapshot();if(!base)return Status::uninitialized;context.random=modernContext?tape_delay::Random{modernContext->y[0x4a],modernContext->y[0x4b]}:tape_delay::Random{base->randomY4A,base->randomY4B};}
            if(!sameCombAperture(context.memory)||!sameEqAperture(context.memory)||!sameChorusAperture(context.memory))return Status::missingMemory;
            const auto earlierTape=[&](unsigned at)->std::optional<Word>{if(modernContext)if(const auto w=modernChorus_.stagedGraph()->writes().latest(at))return w;if(chorusWrites)if(const auto w=chorusWrites->latest(at))return w;if(eqPhaserWrites)if(const auto w=eqPhaserWrites->latest(at))return w;if(combWrites)if(const auto w=combWrites->latest(at))return w;return context.priorWrites?context.priorWrites->latest(at):std::nullopt;};
            if(!tape_.process(tapeNext,resources_.tapeDelay->tables,resources_.tapeDelay->controls,*sources,context,words,words,earlierTape))return Status::invalidInput;
            program.reload=context.activity1F48;context.priorWrites=nullptr;tapeContext=context;
        } else if(setup_.graph.postWatch==Branch::present) {
            if(output.classicDelay_.graph()) {
                if(!visit.classicDelayContext)return Status::invalidInput;
                auto context=*visit.classicDelayContext;context.activity1F48=program.reload;context.priorEqPhaserWrites=eqPhaserWrites;context.priorCombWrites=combWrites;
                if(!sameCombAperture(context.memory))return Status::missingMemory;
                if(!sameEqAperture(context.memory))return Status::missingMemory;
                if(!sameChorusAperture(context.memory))return Status::missingMemory;context.priorWrites=chorusWrites;
                if(modernContext){delayEarlier={nullptr,modernChorus_.stagedGraph(),chorusWrites,eqPhaserWrites,combWrites,context.earlierOwner,context.earlierWord};context.earlierOwner=&delayEarlier;context.earlierWord=EarlierEffects::read;}
                const auto status=output.classicDelay_.stage(output.classicDelayResources_,context,words);
                if(status==classic_delay::Status::unsupportedReverb)return Status::unsupportedPostWatch;
                if(status==classic_delay::Status::missingMemory)return Status::missingMemory;
                if(status!=classic_delay::Status::applied)return Status::invalidInput;
                program.reload=context.activity1F48;classicContext=context;
            } else {
                if(!visit.postWatchX63||!visit.postWatchY64||
                   !character::sampleWord(*visit.postWatchX63)||!character::sampleWord(*visit.postWatchY64))return Status::invalidInput;
                if(std::int64_t(*visit.postWatchX63)+2*std::int64_t(*visit.postWatchY64)!=0)return Status::unsupportedPostWatch;
            }
        }
        std::optional<classic_reverb::Context> reverbContext;
        if(output.classicReverb_.graph()) {
            if(!visit.classicReverbContext||visit.classicReverbNull)return Status::invalidInput;
            auto context=*visit.classicReverbContext;context.common.activity1F48=program.reload;context.common.priorEqPhaserWrites=eqPhaserWrites;context.common.priorCombWrites=combWrites;
            if(!sameCombAperture(context.common.memory))return Status::missingMemory;
            if(!sameEqAperture(context.common.memory))return Status::missingMemory;
            if(!sameChorusAperture(context.common.memory))return Status::missingMemory;context.common.priorWrites=chorusWrites;
            const auto* earlier=classicContext?output.classicDelay_.stagedGraph():nullptr;
            if(earlier) {
                const auto* reverb=output.classicReverb_.graph();
                if(bool(classicContext->memory)!=bool(context.common.memory))return Status::missingMemory;
                if(classicContext->memory) {
                    const auto& d=*classicContext->memory;const auto& r=*context.common.memory;
                    if(d.data!=r.data||d.base!=r.base||d.count!=r.count||
                       !d.contains(earlier->base(),classic_delay::Ring::count)||
                       !d.contains(reverb->base(),classic_reverb::Ring::count))return Status::missingMemory;
                    for(unsigned i=0;i<classic_delay::Ring::count;++i)
                        if(!character::sampleWord(d.at(earlier->base()+i)))return Status::invalidInput;
                    for(unsigned i=0;i<classic_reverb::Ring::count;++i)
                        if(!character::sampleWord(d.at(reverb->base()+i)))return Status::invalidInput;
                }
                const auto lo=std::max(earlier->base(),reverb->base());
                const auto hi=std::min(earlier->base()+classic_delay::Ring::count,reverb->base()+classic_reverb::Ring::count);
                if(lo<hi) {
                    // Both aliases must publish to the same supplied physical
                    // aperture. Validate before either owner's commit.
                    if(!classicContext->memory||!context.common.memory||
                       !classicContext->memory->contains(earlier->base(),classic_delay::Ring::count)||
                       !context.common.memory->contains(reverb->base(),classic_reverb::Ring::count)||
                       !classicContext->memory->contains(lo,hi-lo)||!context.common.memory->contains(lo,hi-lo)||
                       &classicContext->memory->at(lo)!=&context.common.memory->at(lo))return Status::missingMemory;
                }
            }
            if(tapeContext||modernContext){
                reverbEarlier={tapeContext?&tapeNext.memory():nullptr,modernContext?modernChorus_.stagedGraph():nullptr,chorusWrites,eqPhaserWrites,combWrites,context.common.earlierOwner,context.common.earlierWord};
                context.common.earlierOwner=&reverbEarlier;context.common.earlierWord=EarlierEffects::read;
            }
            const auto status=output.classicReverb_.stage(output.classicReverbResources_,context,words,earlier?&earlier->allWrites():nullptr);
            if(status==classic_reverb::Status::missingMemory)return Status::missingMemory;
            if(status==classic_reverb::Status::unsupportedMode)return Status::unsupportedPostWatch;
            if(status!=classic_reverb::Status::applied)return Status::invalidInput;
            program.reload=context.common.activity1F48;context.common.earlierOwner=nullptr;context.common.earlierWord=nullptr;reverbContext=context;
        } else {
            if(visit.classicReverbContext)return Status::missingResource;
            if(!visit.classicReverbNull)return Status::invalidInput;
            if(!visit.classicReverbNull->valid())return Status::unsupportedPostWatch;
        }
        if(setup_.graph.character==Branch::present&&setup_.graph.characterSelector==0) {
            if(!visit.analogBoost||!analogBoost.receive(225,visit.analogBoost->amount)||
               !analogBoost.receive(226,visit.analogBoost->tune)||!analogBoost.visit(*resources_.analogBoost,setup_.rateWord))return Status::invalidInput;
        }
        if(setup_.graph.character==Branch::present&&setup_.graph.characterSelector==7) {
            if(!visit.characterWidener)return Status::invalidInput;
            const auto c=character_widener::controls(*resources_.characterWidener,*visit.characterWidener,setup_.rateWord);
            if(!c||!widener.begin(*c))return Status::invalidInput;
        }
        if(setup_.graph.character==Branch::present&&setup_.graph.characterSelector==8) {
            if(!visit.characterCabinet)return Status::invalidInput;
            const auto controls=character::cabinet::controls(*resources_.characterCabinet,visit.characterCabinet->amount,visit.characterCabinet->tune,setup_.rateWord);
            if(!controls||!cabinet.begin(*controls,64,6))return Status::invalidInput;
        }
        owners::Vector interleaved{};
        for(unsigned i=0;i<64;++i) {
            character::WordStereo next{words[0][i],words[1][i]};
            if(setup_.graph.character==Branch::present) {
                if(setup_.graph.characterSelector==0)next=analogBoost.process(next);
                else if(setup_.graph.characterSelector==7){const auto value=widener.step(next);if(!value)return Status::invalidInput;next=*value;}
                else if(setup_.graph.characterSelector==8){const auto value=cabinet.step(next);if(!value)return Status::invalidInput;next=*value;}
                else {const auto value=character.process(next);if(!value)return Status::invalidInput;next=*value;}
            }
            interleaved[i]=next;
        }
        // Global-FX branch has been explicitly admitted absent. Never substitute
        // native floating FX or skip an allocated unsupported processor here.
        if(!owners::tail(program,interleaved,visit.decrement,visit.releaseOwners,visit.releaseRate))return Status::invalidInput;
        for(unsigned i=0;i<64;++i){words[0][i]=interleaved[i][0];words[1][i]=interleaved[i][1];}
        std::optional<raw511_late_delay::Context> raw511Context;
        raw511_late_delay::Transaction raw511Next;
        if(std::int64_t(visit.raw511LateDelayGate)+raw511LateDelayPrevious_!=0) {
            if(setup_.graph.raw511LateDelay!=Branch::present)return Status::unsupportedRaw511LateDelay;
            if(!visit.raw511LateDelayContext)return Status::invalidInput;
            auto context=*visit.raw511LateDelayContext;context.activity1F48=program.reload;
            const auto same=[&](const classic_delay::Memory& m){return m.data==context.memory.data&&m.base==context.memory.base&&m.count==context.memory.count;};
            if(combMemoryContext&&!same(combMemoryContext->memory))return Status::missingMemory;
            if(eqPhaserWrites&&eqPhaserWrites->size()&&(!eqPhaserContext->memory||!same(*eqPhaserContext->memory)))return Status::missingMemory;
            if(modernContext&&!same(modernContext->memory))return Status::missingMemory;
            if(chorusContext&&(!chorusContext->memory||!same(*chorusContext->memory)))return Status::missingMemory;
            if(classicContext&&(!classicContext->memory||!same(*classicContext->memory)))return Status::missingMemory;
            if(reverbContext&&(!reverbContext->common.memory||!same(*reverbContext->common.memory)))return Status::missingMemory;
            const auto earlier=[&](unsigned address)->std::optional<Word>{
                if(reverbContext)if(const auto* g=output.classicReverb_.stagedGraph())if(const auto w=g->allWrites().latest(address))return w;
                if(classicContext)if(const auto* g=output.classicDelay_.stagedGraph())if(const auto w=g->allWrites().latest(address))return w;
                if(tapeContext)if(const auto w=tapeNext.memory().staged(address))return w;
                if(chorusWrites)if(const auto w=chorusWrites->latest(address))return w;
                if(modernContext)if(const auto w=modernChorus_.stagedGraph()->writes().latest(address))return w;
                if(eqPhaserWrites)if(const auto w=eqPhaserWrites->latest(address))return w;
                if(combWrites)if(const auto w=combWrites->latest(address))return w;
                return {};
            };
            const auto status=raw511LateDelay_.process(raw511Next,context,visit.raw511LateDelayGate,words,earlier);
            if(status==raw511_late_delay::Status::missingMemory)return Status::missingMemory;
            if(status!=raw511_late_delay::Status::applied)return Status::invalidInput;
            program.reload=context.activity1F48;raw511Context=context;
        }
        const auto processed=single.processOriginalPostFx(output.resources_,words,bus,visit.coefficients);
        if(processed==postmix::Status::missingCoefficient)return Status::missingCoefficient;
        if(processed!=postmix::Status::applied)return Status::invalidInput;
        Stereo main{};if(!postmix::mainStereoWords(bus,main))return Status::invalidInput;
        // Commit the actual shared pair in the SAME transaction as the graph,
        // part, output descriptors and caller result. A later POSTMIX failure
        // therefore cannot consume a first-use random phase. No selected node
        // means no pair advance; an absent prefix also preserves the pair.
        auto shared=globals?*globals:fx_global::Owner{};
        if(globals) {
            if(ringContext&&!shared.publish(*ringContext))return Status::invalidInput;
            if(frequencyShiftContext&&!shared.publish(*frequencyShiftContext))return Status::invalidInput;
            if(modernContext){auto next=shared.snapshot();if(!next)return Status::uninitialized;next->randomY4A=modernContext->y[0x4a];next->randomY4B=modernContext->y[0x4b];if(!shared.publish(*next))return Status::invalidInput;}
            if(tapeContext){auto next=shared.snapshot();if(!next)return Status::uninitialized;next->randomY4A=tapeContext->random.y4a;next->randomY4B=tapeContext->random.y4b;if(!shared.publish(*next))return Status::invalidInput;}
        }
        cabinet_=cabinet;widener_=widener;highpass_=hp;gainHistory_=gainHistory;character_=character;analogBoost_=analogBoost;
        filterbank_=filterbank;variSlope_=variSlope;vowel_=vowel;ring_=ring;frequencyShift_=frequencyShift;distortion_=distortion;rateDistortion_=rateDistortion;spice_=spice;output.single_=single;output.output_=bus;output.scratch_=words;output.legacyDistortionHistory_=legacyDistortionHistory;
        if(combStaged)comb_.commit();if(combMemoryContext)combMemory_.commit();
        earlyWatchPrevious_=visit.silence.countdown;raw511LateDelayPrevious_=visit.raw511LateDelayGate;
        if(globals)*globals=shared;
        if(eqPhaserContext)output.classicEqPhaser_.commit();
        if(modernContext)modernChorus_.commit();
        if(chorusContext)output.classicChorus_.commit();
        if(classicContext)output.classicDelay_.commit();
        if(tapeContext){tapeNext.commit();tape_=tapeNext;}
        if(reverbContext)output.classicReverb_.commit();
        if(raw511Context){raw511Next.commit();raw511LateDelay_=raw511Next;}
        if(classicContext&&classicContext->memory&&
           classicContext->memory->contains(output.classicDelay_.graph()->base(),classic_delay::Ring::count))
            (void)output.classicDelay_.refreshOwnedMemory(*classicContext->memory);
        if(reverbContext&&reverbContext->common.memory&&
           reverbContext->common.memory->contains(output.classicReverb_.graph()->base(),classic_reverb::Ring::count))
            (void)output.classicReverb_.refreshOwnedMemory(*reverbContext->common.memory);
        if(raw511Context) {
            const auto& memory=raw511Context->memory;
            if(output.classicDelay_.graph()&&memory.contains(output.classicDelay_.graph()->base(),classic_delay::Ring::count))
                (void)output.classicDelay_.refreshOwnedMemory(memory);
            if(output.classicReverb_.graph()&&memory.contains(output.classicReverb_.graph()->base(),classic_reverb::Ring::count))
                (void)output.classicReverb_.refreshOwnedMemory(memory);
        }
        if(chorusContext&&chorusContext->memory)(void)output.classicChorus_.refreshOwnedMemory(*chorusContext->memory);
        if(raw511Context&&output.classicChorus_.graph())(void)output.classicChorus_.refreshOwnedMemory(raw511Context->memory);
        if(classicContext){classicContext->priorCombWrites=nullptr;classicContext->earlierOwner=nullptr;classicContext->earlierWord=nullptr;classicContext->priorWrites=nullptr;classicContext->priorEqPhaserWrites=nullptr;}if(reverbContext){reverbContext->common.priorCombWrites=nullptr;reverbContext->common.priorWrites=nullptr;reverbContext->common.priorEqPhaserWrites=nullptr;}if(chorusContext){chorusContext->priorEqPhaserWrites=nullptr;chorusContext->priorCombWrites=nullptr;}
        if(modernContext){const auto& memory=raw511Context?raw511Context->memory:reverbContext&&reverbContext->common.memory?*reverbContext->common.memory:tapeContext?tapeContext->memory:classicContext&&classicContext->memory?*classicContext->memory:modernContext->memory;(void)modernChorus_.refreshOwnedMemory(memory);modernContext->precedingOwner=nullptr;modernContext->precedingWord=nullptr;}
        if(combMemoryContext){(void)combMemory_.refreshOwnedMemory(combMemoryContext->memory);combMemoryContext->precedingOwner=nullptr;combMemoryContext->precedingWord=nullptr;}
        if(eqPhaserContext)eqPhaserContext->priorCombWrites=nullptr;
        result={main,silence,program,ringContext,frequencyShiftContext,classicContext,reverbContext,raw511Context,chorusContext,eqPhaserContext,eqGainXF,filterbankCoefficientWrites,tapeContext,modernContext,combMemoryContext};return Status::applied;
    }
public:
    static void decode(const Stereo& words,float* left,float* right)noexcept {
        for(unsigned i=0;i<64;++i){left[i]=float(words[0][i])/8388608.f;right[i]=float(words[1][i])/8388608.f;}
    }
    bool initialized()const noexcept{return initialized_;}
    std::uint64_t owner()const noexcept{return setup_.owner;}
    std::uint64_t generation()const noexcept{return setup_.generation;}
    unsigned sampleRate()const noexcept{return setup_.sampleRate;}
    const auto* modernChorusGraph()const noexcept{return modernChorus_.graph();}
    const auto& tapeDelayGraph()const noexcept{return tape_;}
    const auto& raw511LateDelayState()const noexcept{return raw511LateDelay_.state();}
    const auto& highpassHistories()const noexcept{return highpass_;}
    const auto& gainHistories()const noexcept{return gainHistory_;}
    const auto& vowelGraph()const noexcept{return vowel_;}
    const auto& ringGraph()const noexcept{return ring_;}
    const auto& frequencyShiftGraph()const noexcept{return frequencyShift_;}
    const auto& characterWidenerGraph()const noexcept{return widener_;}
    const auto& variSlopeGraph()const noexcept{return variSlope_;}
    const auto* combGraph()const noexcept{return comb_.graph();}
    const auto* combMemoryGraph()const noexcept{return combMemory_.graph();}
    const auto& cabinetGraph()const noexcept{return cabinet_;}
    const auto& spiceDistortionGraph()const noexcept{return spice_;}
    const auto& rateDistortionGraph()const noexcept{return rateDistortion_;}
    const auto& classicDistortionGraph()const noexcept{return distortion_;}
    const auto& analogBoostOwner()const noexcept{return analogBoost_;}
private:
    bool initialized_=false;
    raw511_late_delay::Transaction raw511LateDelay_{};
    Word earlyWatchPrevious_=0,raw511LateDelayPrevious_=0; // P54DFE constructor words
    Resources resources_{};Setup setup_{};
    std::array<character::FirstOrderState,2> highpass_{};
    std::array<character::GainHistory,2> gainHistory_{};
    character::FixedRuntime character_{};
    analog_boost_word::Owner analogBoost_{};
    character::cabinet::Graph cabinet_{};
    character_widener::Graph widener_{};
    ti2_filterbank::XFadeGraph filterbank_{};
    ti2_filterbank::varislope::Graph variSlope_{};
    ti2_filterbank::vowel::Graph vowel_{};
    ti2_filterbank::ring::Graph ring_{};
    ti2_filterbank::frequency_shift::Graph frequencyShift_{};
    ti2_filterbank::comb::Owner comb_{};ti2_filterbank::comb::canonical::Owner combMemory_{};
    distortion_classic_word::Graph distortion_{};
    distortion_rate_word::Graph rateDistortion_{};
    distortion_spice_word::Graph spice_{};
    tape_delay::Graph tape_{};modern_chorus::Owner modernChorus_{};
};
} // namespace virion::ti2::word_output
