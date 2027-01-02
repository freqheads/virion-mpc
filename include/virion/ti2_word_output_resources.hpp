#pragma once
#include "ti2_character_runtime.hpp"
#include "ti2_classic_delay.hpp"
#include "ti2_classic_reverb.hpp"
#include "ti2_classic_chorus_word.hpp"
#include "ti2_modern_chorus_runtime.hpp"
#include "ti2_analog_boost_word.hpp"
#include "ti2_character_cabinet.hpp"
#include "ti2_character_widener.hpp"
#include "ti2_filterbank_xfade_processor.hpp"
#include "ti2_filterbank_vowel.hpp"
#include "ti2_filterbank_ring.hpp"
#include "ti2_filterbank_frequency_shift.hpp"
#include "ti2_filterbank_comb.hpp"
#include "ti2_filterbank_comb_memory.hpp"
#include "ti2_filterbank_varislope.hpp"
#include "ti2_postmix_single.hpp"
#include "ti2_distortion_classic_graph.hpp"
#include "ti2_distortion_rate_graph.hpp"
#include "ti2_distortion_spice_graph.hpp"
#include "ti2_raw511_late_delay.hpp"
#include "ti2_classic_eq_phaser_word.hpp"
#include "ti2_tape_delay_graph.hpp"
#include <optional>

namespace virion::ti2::word_output {
using Word=std::int32_t;
using Stereo=postmix::Stereo;
// Private resources are parsed by the existing typed loaders on the setup
// thread. This owner copies them; no firmware or file handle enters rendering.
struct FilterBankResources {
    ti2_filterbank::XFadeControlTables controls;
    ti2_filterbank::BiquadDenominatorTables denominator;
};
struct ClassicDistortionResources {
    distortion_classic_word::ControlResources controls;
    distortion_classic_word::Resources legacy;
    std::optional<distortion_classic_word::CommonResources> common{};
    std::optional<distortion_rate_word::Resources> rate{};
    std::optional<distortion_spice_word::Resources> spice{};
};
struct TapeDelayResources {tape_delay::Resources tables;distortion_classic_word::ControlResources controls;};
struct Resources {
    postmix::Resources postmix;
    EnvelopeTables volume;
    std::optional<character::FixedCoefficientBank> character;
    std::optional<FilterBankResources> filterbank;
    std::optional<analog_boost_word::Resources> analogBoost;
    std::optional<character::cabinet::Resources> characterCabinet;
    std::optional<character_widener::Resources> characterWidener;
    std::optional<ti2_filterbank::vowel::Resources> filterbankVowel;
    std::optional<ti2_filterbank::ring::Resources> filterbankRing;
    std::optional<ti2_filterbank::frequency_shift::Resources> filterbankFrequencyShift;
    std::optional<ti2_filterbank::comb::Resources> filterbankComb;
    std::optional<ti2_filterbank::varislope::Resources> filterbankVariSlope;
    std::optional<ClassicDistortionResources> classicDistortion;
    std::optional<TapeDelayResources> tapeDelay;
    std::optional<classic_chorus_word::Resources> classicChorus;
    std::optional<modern_chorus::Resources> modernChorus;
};
// These are concrete instantiated-graph decisions, NOT knob-enabled guesses.
// Absent means the selected template has no audio body, with its original
// alias ports retained. It does NOT mean the graph was never allocated.
// Unobserved never grants an implicit bypass.
enum class Branch { unobserved,absent,present };
struct Graph {
    Branch preHighpass=Branch::unobserved; // OTHER optional nodes56533..56556
    Branch commonGain=Branch::unobserved; // node pair56563/56567
    Branch filterbank=Branch::unobserved; //576DF, BEFORE insert highpass
    Branch postWatch=Branch::unobserved; //57323, a DIFFERENT effect family
    Branch character=Branch::unobserved;  //57C74
    Branch globalFx=Branch::unobserved;    //5EE7E after Character
    Branch raw511LateDelay=Branch::unobserved;//5658C..565A2
    unsigned characterSelector=0;
    unsigned postWatchSelector=0;
    Branch distortion=Branch::absent; // distinct56B39 before HP; legacy callers declared preHighpass absent
    unsigned distortionSelector=0;
    Branch chorus=Branch::absent; // legacy callers declared complete pre-HP prefix absent
    unsigned chorusSelector=0;
};
struct Setup {
    std::optional<modern_chorus::Snapshot> modernChorusSnapshot;
    std::optional<raw511_late_delay::State> raw511LateDelay;
    std::optional<tape_delay::Allocation> tapeDelayAllocation;
    std::optional<Stereo> tapeDelayOutput;
    unsigned sampleRate=0;
    std::uint64_t owner=0,generation=0; // explicit original program-graph identity
    Graph graph;
    character::FirstOrderCoefficients highpass{}; // original Y38..3A
    postmix::SingleSnapshot single{};
    ti2_filterbank::StoredControls filterbank{};
    Word rateWord=0;
    std::optional<analog_boost_word::Controls> analogBoost;
    std::optional<character::cabinet::ReceiverControls> characterCabinet;
    std::optional<character_widener::RawControls> characterWidener;
    std::optional<ti2_filterbank::vowel::Layout> filterbankVowelLayout;
    std::optional<ti2_filterbank::ring::Layout> filterbankRingLayout;
    std::optional<ti2_filterbank::frequency_shift::Layout> filterbankFrequencyShiftLayout;
    // Borrowed only during construct; native ownership copies the actual rings.
    const std::array<ti2_filterbank::comb::DelayOwner,2>* filterbankCombRings=nullptr;
    std::optional<Word> filterbankCombRateY45;
    std::optional<unsigned> filterbankCombMinimumShift;
    const ti2_filterbank::comb::canonical::Snapshot* filterbankCombMemory=nullptr;
    // Bind the ten published X words belonging to this original Tape graph.
    // A replacement program constructs its own Runtime and may use another bank.
    std::optional<unsigned> tapeDelayControlAddress;
};
enum class Status {
    uninitialized,applied,invalidInput,missingResource,unsupportedRate,
    unobservedGraph,unsupportedPreHighpass,unsupportedCharacter,
    unsupportedFilterBank,unsupportedPostWatch,unsupportedGlobalFx,unsupportedRaw511LateDelay,
    unsupportedHostRoute,missingCoefficient,sourceUnavailable,ownerMismatch,
    alreadyConstructed,unsupportedDistortion,missingMemory,unsupportedClassicSubchain,missingAllocation,
    unsupportedDelayReverb=unsupportedRaw511LateDelay // legacy enum alias; ordinal preserved
};
inline Status admit(const Resources& resources,const Setup& setup)noexcept {
    if(!setup.owner||!setup.generation)return Status::invalidInput;
    if(setup.sampleRate!=44100&&setup.sampleRate!=48000)return Status::unsupportedRate;
    const auto& g=setup.graph;
    for(auto b:{g.preHighpass,g.commonGain,g.filterbank,g.postWatch,g.character,g.globalFx,g.raw511LateDelay,g.distortion,g.chorus})
        if(b==Branch::unobserved)return Status::unobservedGraph;
    if(g.commonGain!=Branch::present)return Status::invalidInput;
    if(g.preHighpass!=Branch::absent)return Status::unsupportedPreHighpass;
    if(g.chorus==Branch::present){if(g.chorusSelector==1){if(!resources.classicChorus||!resources.classicChorus->valid())return Status::missingResource;}else if(g.chorusSelector>=2&&g.chorusSelector<=6){if(!resources.modernChorus||!resources.modernChorus->valid()||!setup.modernChorusSnapshot)return Status::missingResource;}else return Status::unsupportedPreHighpass;}
    if(g.distortion==Branch::present) {
        if(!distortion_classic_word::commonSelector(g.distortionSelector)&&!distortion_rate_word::selector(g.distortionSelector)&&!distortion_spice_word::selector(g.distortionSelector))return Status::unsupportedDistortion;
        if(!resources.classicDistortion||!resources.classicDistortion->legacy.valid()||
           !resources.classicDistortion->controls.valid())return Status::missingResource;
        if(distortion_classic_word::commonSelector(g.distortionSelector)&&g.distortionSelector>=5&&(!resources.classicDistortion->common||!resources.classicDistortion->common->valid()))return Status::missingResource;
        if(distortion_rate_word::selector(g.distortionSelector)&&(!resources.classicDistortion->rate||!resources.classicDistortion->rate->valid()))return Status::missingResource;
        if(distortion_spice_word::selector(g.distortionSelector)&&(!resources.classicDistortion->spice||!resources.classicDistortion->spice->valid()))return Status::missingResource;
        if(setup.rateWord!=resources.classicDistortion->controls.firstOrder.rateWords[setup.sampleRate==48000]||
           setup.rateWord!=resources.classicDistortion->controls.denominator.rateWords[setup.sampleRate==48000])return Status::invalidInput;
    }
    const bool tapeSelected=g.postWatch==Branch::present&&g.postWatchSelector!=0;
    if(setup.tapeDelayControlAddress &&
       (!tapeSelected||!tape_delay::validPublishedControlAddress(*setup.tapeDelayControlAddress)))return Status::invalidInput;
    if(tapeSelected){
        if(!tape_delay::selector(g.postWatchSelector))return Status::unsupportedPostWatch;
        if(!resources.tapeDelay||!resources.tapeDelay->tables.valid()||!resources.tapeDelay->controls.valid())return Status::missingResource;
        if(!setup.tapeDelayAllocation||!setup.tapeDelayOutput)return Status::invalidInput;
    }
    if(g.globalFx!=Branch::absent)return Status::unsupportedGlobalFx;
    if(g.raw511LateDelay==Branch::present&&(!setup.raw511LateDelay||!setup.raw511LateDelay->valid()))return Status::missingResource;
    if(g.character==Branch::present) {
        if(g.characterSelector==0) {
            if(!resources.analogBoost||!resources.analogBoost->valid())return Status::missingResource;
            if(!setup.analogBoost||!analog_boost_word::control(setup.analogBoost->amount)||
               !analog_boost_word::control(setup.analogBoost->tune)||
               setup.rateWord!=resources.analogBoost->filter.rateWords[setup.sampleRate==48000])return Status::invalidInput;
        } else if(g.characterSelector==7) {
            if(!resources.characterWidener)return Status::missingResource;
            if(!setup.characterWidener||setup.rateWord!=resources.characterWidener->denominator.rateWords[setup.sampleRate==48000]||
               !character_widener::controls(*resources.characterWidener,*setup.characterWidener,setup.rateWord))return Status::invalidInput;
        } else if(g.characterSelector==8) {
            if(!resources.characterCabinet)return Status::missingResource;
            if(!setup.characterCabinet||setup.rateWord!=resources.characterCabinet->denominator.rateWords[setup.sampleRate==48000]||
               !character::cabinet::controls(*resources.characterCabinet,setup.characterCabinet->amount,setup.characterCabinet->tune,setup.rateWord))return Status::invalidInput;
        } else {
        if(!character::fixedTopology(g.characterSelector))return Status::unsupportedCharacter;
        if(!resources.character||!resources.character->valid()||
           resources.character->sampleRate!=setup.sampleRate)return Status::missingResource;
        }
    }
    if(g.filterbank==Branch::present) {
        if(setup.filterbank.type%65536)return Status::unsupportedFilterBank;
        if(setup.filterbank.type==65536) {
            if(!resources.filterbankRing)return Status::missingResource;
            if(!setup.filterbankRingLayout||setup.rateWord!=resources.filterbankRing->rateWords[setup.sampleRate==48000]||
               !ti2_filterbank::ring::controls(*resources.filterbankRing,setup.filterbank,setup.rateWord))return Status::invalidInput;
        } else if(setup.filterbank.type==2*65536) {
            if(!resources.filterbankFrequencyShift)return Status::missingResource;
            if(!setup.filterbankFrequencyShiftLayout||setup.rateWord!=resources.filterbankFrequencyShift->oscillator.rateWords[setup.sampleRate==48000]||
               !ti2_filterbank::frequency_shift::controls(*resources.filterbankFrequencyShift,setup.filterbank,setup.rateWord))return Status::invalidInput;
        } else if(setup.filterbank.type==3*65536) {
            if(!resources.filterbankVowel)return Status::missingResource;
            if(!setup.filterbankVowelLayout||setup.rateWord!=resources.filterbankVowel->denominator.rateWords[setup.sampleRate==48000]||
               !ti2_filterbank::vowel::controls(*resources.filterbankVowel,setup.filterbank,setup.rateWord))return Status::invalidInput;
        } else if(setup.filterbank.type==4*65536) {
            if(!resources.filterbankComb)return Status::missingResource;
            if(setup.filterbankCombMemory){
                if(setup.filterbankCombRings||!resources.filterbankComb->valid()||setup.rateWord!=resources.filterbankComb->rateWords[setup.sampleRate==48000])return Status::invalidInput;
            }else if(!setup.filterbankCombRings||!setup.filterbankCombRateY45||!setup.filterbankCombMinimumShift||*setup.filterbankCombMinimumShift>6||
               setup.rateWord!=resources.filterbankComb->rateWords[setup.sampleRate==48000]||
               !ti2_filterbank::comb::controls(*resources.filterbankComb,setup.filterbank,{setup.rateWord,*setup.filterbankCombRateY45}))return Status::invalidInput;
        } else if(ti2_filterbank::varislope::selector(unsigned(setup.filterbank.type/65536))) {
            if(!resources.filterbankVariSlope||!resources.filterbankVariSlope->valid())return Status::missingResource;
            if(setup.rateWord!=resources.filterbankVariSlope->denominator.rateWords[setup.sampleRate==48000]||
               !ti2_filterbank::varislope::controls(setup.filterbank,*resources.filterbankVariSlope))return Status::invalidInput;
        } else {
            if(!ti2_filterbank::xfadeSections(unsigned(setup.filterbank.type/65536)))return Status::unsupportedFilterBank;
            if(!resources.filterbank)return Status::missingResource;
            const auto& r=*resources.filterbank;
            if(setup.rateWord!=r.denominator.rateWords[setup.sampleRate==48000])
                return Status::invalidInput;
            for(auto word:r.denominator.resonance)if(!character::sampleWord(word))return Status::invalidInput;
            for(auto word:r.denominator.frequency)if(!character::sampleWord(word))return Status::invalidInput;
            if(!ti2_filterbank::XFadeProcessor::generate(setup.filterbank,setup.rateWord,r.controls,r.denominator))return Status::invalidInput;
        }
    }
    // Host endpoint is proved for main stereo TX2 only. An otherwise valid
    // alternate route may be used by POSTMIX directly, but is not host0/1.
    if(setup.single.output!=0x451ec4||setup.single.mode!=0)return Status::unsupportedHostRoute;
    for(auto w:{setup.highpass.b0,setup.highpass.b1,setup.highpass.feedback})
        if(!character::sampleWord(w))return Status::invalidInput;
    postmix::SingleOwner single;
    if(!resources.volume.hasSustainSlope||!single.initialize(resources.postmix,resources.volume,setup.single))
        return Status::missingResource;
    const auto* route=postmix::findRoute(resources.postmix,setup.single.output);
    if(!route||resources.postmix.descriptor[route->left].lane!=12||
       resources.postmix.descriptor[route->right].lane!=28)return Status::unsupportedHostRoute;
    return Status::applied;
}
} // namespace virion::ti2::word_output
