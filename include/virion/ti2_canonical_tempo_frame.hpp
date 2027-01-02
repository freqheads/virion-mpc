#pragma once

#include "ti2_canonical_clock.hpp"
#include "ti2_canonical_cold_x_tail.hpp"
#include "ti2_canonical_esai_clock.hpp"
#include <dsp_lab/runtime_accumulator_flags.hpp>
#include <algorithm>
#include <limits>
#include <utility>

namespace virion::ti2::canonical_tempo_frame {
using Registers = canonical_registers::State;
using ReturnStack = canonical_registers::ReturnStack;
using Counters = canonical_esai_clock::Counters;
using Space = wave_cache::Space;
using Word = wave_cache::Word;
using I = wave_cache::I;

inline constexpr unsigned entry = 0x53842;
inline constexpr unsigned terminal = 0x53107;
inline constexpr unsigned pulseEntry = 0x53109;
inline constexpr unsigned pulseTerminal = 0x5310b;
inline constexpr unsigned clockTerminal = 0x53844;
inline constexpr unsigned secondaryPhaseEntry = 0x53141, secondaryPhaseEnd = 0x5317a;
inline constexpr unsigned midiSystemReturn = 0x522e7;
inline constexpr unsigned midiByteReturn = 0x522d3, midiPanelReturn = 0x5384b;
inline constexpr unsigned globalControlEntry = 0x5630a, globalControlReturn = 0x5384d;
inline constexpr unsigned selectedProgramReturn = 0x5632e;
inline constexpr unsigned globalArpeggiatorEntry = 0x560a6, globalArpeggiatorReturn = 0x56330;
inline constexpr unsigned arpeggiatorPartEntry = 0x257, arpeggiatorPartReturn = 0x560ce;
inline constexpr unsigned arpeggiatorService = 0x5148c;
inline constexpr unsigned pendingReleaseEntry = 0x53632, pendingReleaseReturn = 0x56332;
inline constexpr unsigned pendingReleaseGroup = 0x53638, pendingReleaseGroupInstructions = 5;
inline constexpr unsigned midiDumpReturn = 0x56334;
inline constexpr unsigned globalScratchEntry = 0x530b6, globalScratchReturn = 0x56336;
inline constexpr unsigned globalControlService = 0x51a80, globalControlServiceReturn = 0x56338;
inline constexpr unsigned globalControllerLoop = 0xc1c, globalControllerReturn = 0xc4d;
inline constexpr unsigned globalControllerSlots = 16;
inline constexpr unsigned globalControllerIdleInstructions = 1 + 5 * globalControllerSlots;
inline constexpr unsigned globalResetEntry = 0x52f9d, globalResetReturn = 0x5633a;
inline constexpr unsigned seedEntry = 0x922, seedLoop = 0x92a, seedLoopHead = 0x92c;
inline constexpr unsigned seedLoopTail = 0x92e, seedLoopReturn = 0x92f, seedReturn = 0x5633b;
inline constexpr unsigned seedRounds = 4;
inline constexpr unsigned inputMixerEntry = 0x50565, inputMixerReturn = 0x5633d;
inline constexpr unsigned inputConditionerEntry = 0xd84, inputConditionerReturn = 0x5633e;
inline constexpr unsigned lfoSelectorEntry = 0x25d, selectedLfoEntry = 0x4f1dc, lfoSelectorReturn = 0x5633f;
inline constexpr unsigned firstLfoPartReturn = 0x4f1df, firstLfoCurveReturn = 0x4f1f2;
inline constexpr unsigned lfoCurveEntry = 0x1a8, firstLfoRateEntry = 0x4f13b, firstLfoRateReturn = 0x4f1f3;
inline constexpr unsigned secondLfoCurveReturn = 0x4f206, secondLfoRateEntry = 0x4f154, secondLfoRateReturn = 0x4f207;
inline constexpr unsigned thirdLfoCurveReturn = 0x4f21a, thirdLfoRateEntry = 0x4f165;
inline constexpr unsigned lfoTimerEnable = 0x4f175, lfoTimerControl = 0xffff8f;
inline constexpr unsigned serialEntry = 0x5206d, serialReturn = 0x56341;
inline constexpr unsigned frameCounterEntry = 0x5ce77, frameCounterReturn = 0x5384f;
inline constexpr unsigned frameRetiredGraph = 0x54ba5, frameRetiredReturn = 0x53851;
inline constexpr unsigned frameProgramService = 0x55a4d, frameProgramReturn = 0x53853;
inline constexpr unsigned governorEntry = 0x548ea, governorReturn = 0x53855;
inline constexpr unsigned governorDelay = 0x548f7, governorDelayBody = 0x548f9, governorDelayReturn = 0x548fa;
inline constexpr unsigned governorMeterCall = 0x54902, governorMeterReturn = 0x54904;
inline constexpr unsigned governorMeterEntry = 0x55267;
inline constexpr unsigned governorQualityCall = 0x5494c, governorQualityReturn = 0x5494e;
inline constexpr unsigned governorQualityEntry = 0x54a35, governorQualitySelectors = 0x54a3e;
inline constexpr unsigned governorQualityScan = 0x54a59, governorQualityTarget = 0x54b1e;
inline constexpr unsigned governorCurveReturn = 0x549ae;
inline constexpr unsigned frameQualityFinish = 0x54149, frameQualityFinishReturn = 0x53857;
inline constexpr unsigned frameVoiceEntry = 0xde0;
inline constexpr unsigned scheduleWorkEntry = 0x5430b, scheduleEmptyProgram = 0x5414c;
inline constexpr unsigned scheduleOtherProgram = 0x54153, scheduleCacheEntry = 0x53859;
inline constexpr unsigned cacheService = 0x5fbab, cacheReturn = 0x5385b;
inline constexpr unsigned cacheAge = 0x5fbd2, cacheAgeReturn = 0x5fbac;
inline constexpr unsigned cacheMeterReturn = 0x5fbae, cacheMeterExit = 0x55283;
inline constexpr unsigned bufferService = 0x5cc42, bufferReturn = 0x5385d;
inline constexpr unsigned bufferSelected = 0x5cc49, bufferScanned = 0x5cc55;
inline constexpr unsigned retainedProgramEntry = 0x545fe, retainedContextReturn = 0x54610;
inline constexpr unsigned outputPrepare = 0x5385f;

inline bool scheduleDispatch(unsigned pc)noexcept {
    return pc==scheduleWorkEntry||pc==scheduleEmptyProgram||pc==scheduleCacheEntry;
}

struct Cursor {
    Registers registers;
    ReturnStack returns;
    Counters counters;
    unsigned status = 0;
    unsigned pc = entry;
    // Status words pushed by the two calls owned by this span. The enclosing
    // frame retains the lower halves of its older return frames separately.
    std::optional<unsigned> outerStatus;
    std::optional<unsigned> tempoStatus;
    std::array<unsigned,3> nestedStatus{};
    unsigned nestedCount=0;
    canonical_cold_x_tail::Loop loop{};

    // Older callers outside the clock frame own their SSL words themselves.
    std::optional<unsigned> savedStatus() const noexcept {
        if(nestedCount>nestedStatus.size())return {};
        if(loop.saved)return loop.saved->status;
        if(nestedCount)return nestedStatus[nestedCount-1];
        return tempoStatus?tempoStatus:outerStatus;
    }
};

enum class Status { applied, complete, invalidContext, eventBoundary, missingWord,
                    unsupportedSelector, capacity, clockOverflow };
enum class End { pulse, clock, globalControl, postSerial, schedule, cacheIdle, postCache, retainedProgram,
                 midiTransport };

namespace detail {
using namespace canonical_clock::detail;
namespace dsp = dsp_lab::runtime;
inline constexpr auto mask = 0xffffffffffffffULL;

inline std::uint64_t raw56(I value) noexcept { return std::uint64_t(value) & mask; }
inline I aligned(Word value) noexcept { return I(value) * unit; }
inline I lowInto(I value, Word low) noexcept { return wrap((value & ~I(0xffffff)) + bits(low)); }
inline bool less(unsigned status) noexcept { return bool(status & 8u) != bool(status & 2u); }

inline void push(ReturnStack& returns, unsigned continuation) noexcept {
    auto first = returns.top.begin();
    std::move_backward(first, first + returns.size, first + returns.size + 1);
    ++returns.size;
    returns.top[0] = continuation;
}

inline void pop(ReturnStack& returns) noexcept {
    --returns.size;
    std::move(returns.top.begin() + 1, returns.top.begin() + returns.size + 1,
              returns.top.begin());
}
struct UnavailableProgram {
    std::optional<Word> operator()(unsigned) const noexcept {return {};}
};

inline constexpr unsigned transmitEntry=0x523b9, transmitReturn=0x523c2;

// The receive parser and tempo clock reach this same transmit-ring writer.
// Their callers supply per-step admission, stack/clock ownership and
// publication of the HCR write to the live HDI peripheral.
template<class ReadX,class StoreX,class Return>
Status retireTransmit(unsigned pc,Cursor& next,unsigned& cycles,const ReadX& x,
                      const StoreX& put,const Return& returnToCaller) noexcept {
    auto& r=next.registers;
    switch(pc){
    case transmitEntry: r.r[0]=bits(x(0x29));break;
    case 0x523ba: r.m[0]=0x27f;++next.pc;cycles=3;break;
    case 0x523bc: case 0x523bd: break;
    case 0x523be: {
        const auto address=dsp::advanceDsp56300Address24(r.r[0],1,r.m[0],dsp::AddressDirection::add);
        if(!address||!wave_cache::word(r.y0))return Status::invalidContext;
        put(r.r[0],r.y0);
        r.r[0]=*address;
        break;
    }
    case 0x523bf: put(0x29,raw(r.r[0]));cycles=2;break;
    case 0x523c0: r.m[0]=r.m[1];break;
    case 0x523c1: {
        const auto hcr=bits(x(0xffffc2));
        next.status=(next.status&~1u)|((hcr>>1)&1u);
        put(0xffffc2,raw(hcr|2u));
        cycles=2;
        break;
    }
    case transmitReturn: returnToCaller();break;
    default: return Status::invalidContext;
    }
    return Status::applied;
}
} // namespace detail

// Retire a single original tempo operation after the board/IRQ owner admits
// this boundary. The reciprocal's REP is one retirement group: a deadline
// inside it remains pending until the group finishes. This code accepts only
// the internal-clock selector bodies and the subsequent musical clock calls.
// Select End::clock to resume at P5310B after the verified pulse span.
// The retained global prefix also uses the verified part-selector steps.
// The original HDI writes, when selected, are journaled for the board owner.
// The LFO vector update reads one declared program word. It supplies no
// peripheral events and does not interpret program memory.
template<class Read, class Writes, class Program=detail::UnavailableProgram>
Status step(Cursor& current, const Read& read, Writes& writes, bool ordinaryAdmitted,
            End end = End::pulse, std::uint64_t instructionsBeforePrelude = 1,
            const Program& program={}) noexcept {
    using canonical_clock::detail::bits;
    using canonical_clock::detail::raw;
    using canonical_clock::detail::wrap;
    using namespace detail;

    if (!current.counters.prepared || current.status > 0xffffffu ||
        (current.status & 0x326c00u) || !current.returns.valid() ||
        current.outerStatus.value_or(0) > 0xffffffu || current.tempoStatus.value_or(0) > 0xffffffu ||
        current.nestedCount>current.nestedStatus.size() ||
        current.savedStatus().value_or(0)>0xffffffu)
        return Status::invalidContext;
    const auto complete = [end](unsigned pc) {
        if(end==End::midiTransport)return pc==midiSystemReturn;
        if(end==End::retainedProgram)return pc==scheduleWorkEntry||pc==outputPrepare;
        if(end==End::postCache)return pc==retainedProgramEntry;
        if(end==End::cacheIdle)return pc==cacheReturn;
        if(end==End::schedule)return scheduleDispatch(pc);
        if(end==End::postSerial)return pc==frameVoiceEntry;
        if(end==End::globalControl)return pc==globalControlReturn||pc==arpeggiatorService;
        return pc == terminal || pc == (end == End::clock ? clockTerminal : pulseTerminal);
    };
    if (complete(current.pc)) return Status::complete;
    if (!ordinaryAdmitted) return Status::eventBoundary;
    auto next = current;
    auto& r = next.registers;
    constexpr I accumulatorLimit = I(1) << 55;
    if (r.a < -accumulatorLimit || r.a >= accumulatorLimit ||
        r.b < -accumulatorLimit || r.b >= accumulatorLimit ||
        !wave_cache::word(r.x0) || !wave_cache::word(r.x1) ||
        !wave_cache::word(r.y0) || !wave_cache::word(r.y1)) return Status::invalidContext;
    auto& sr = next.status;
    auto& stack = next.returns;
    unsigned retired = 1;
    unsigned cycles = 1;
    Status result = Status::applied;
    std::array<std::pair<unsigned, Word>,2> stores{};
    unsigned storeCount=0;
    const auto get = [&](Space space, unsigned address) -> Word {
        const auto key = canonical_bus::key(space,address);
        if(!key){result=Status::invalidContext;return 0;}
        const auto staged = writes.latest(*key);
        const auto value = staged ? staged : read(space, address);
        if (!value || !wave_cache::word(*value)) { result = Status::missingWord; return 0; }
        return *value;
    };
    const auto getY = [&](unsigned address) { return get(Space::y,address); };
    const auto getX = [&](unsigned address) { return get(Space::x,address); };
    const auto getProgram=[&](unsigned address){
        const auto key=canonical_memory::Owner::key(canonical_memory::Area::p,address);
        if(!key){result=Status::invalidContext;return Word(0);}
        const auto staged=writes.latest(*key);
        const auto value=staged?staged:program(address);
        if(!value||!wave_cache::word(*value)){result=Status::missingWord;return Word(0);}
        return *value;
    };
    const auto put = [&](Space space, unsigned address, Word value) {
        const auto key=canonical_bus::key(space,address);
        if(!key||storeCount==stores.size()){result=Status::invalidContext;return;}
        stores[storeCount++]={*key,value};
    };
    const auto putY = [&](unsigned address, Word value) { put(Space::y, address, value); };
    const auto putProgram=[&](unsigned address,Word value){
        const auto key=canonical_memory::Owner::key(canonical_memory::Area::p,address);
        if(!key||storeCount==stores.size()){result=Status::invalidContext;return;}
        stores[storeCount++]={*key,value};
    };
    const auto transfer = [&](I accumulator) {
        const auto conditions = dsp::classifyDsp56300Accumulator56(raw56(accumulator),
                                                                    dsp::Dsp56300Scaling::none);
        if (conditions->extension) sr |= 0x40u;
        return wave_cache::transfer(accumulator);
    };
    const auto apply = [&](I& accumulator, std::optional<dsp::Dsp56300Accumulator56> change) {
        if (!change) { result = Status::invalidContext; return; }
        accumulator = wrap(I(change->accumulator));
        sr = change->status;
    };
    const auto add = [&](I& a, I value) {
        apply(a, dsp::addDsp56300Accumulator56({raw56(a), sr}, raw56(value)));
    };
    const auto subtract = [&](I& a, I value) {
        apply(a, dsp::subtractDsp56300Accumulator56({raw56(a), sr}, raw56(value)));
    };
    const auto compare = [&](I value, I operand) { subtract(value, operand); };
    const auto test = [&](I value) { apply(value,dsp::testDsp56300Accumulator56({raw56(value),sr})); };
    const auto shiftRight = [&](I& a, unsigned amount) {
        apply(a, dsp::shiftRightDsp56300Accumulator56({raw56(a), sr}, amount));
    };
    const auto shiftLeft = [&](I& a, unsigned amount) {
        apply(a, dsp::shiftLeftDsp56300Accumulator56({raw56(a), sr}, amount));
    };
    const auto multiplyAdd = [&](I& a, bool negative) {
        apply(a, dsp::multiplyDsp56300Fractional24({raw56(a), sr}, r.y0, r.x0, true, negative));
    };
    // These phase products mix signed high words with unsigned fractions.
    // The caller supplies the already widened operands. Every sum below fits
    // ordinary56, so MSB overflow can only arise in the later shift/add.
    const auto phaseProduct = [&](I first,I second,I carry) {
        const I sum=2*first*second+carry;
        if(sum< -accumulatorLimit||sum>=accumulatorLimit){result=Status::invalidContext;return;}
        r.a=sum;
        sr=dsp::detail::accumulator56Flags(sr,raw56(sum),false,false,false).status;
    };
    const auto setHigh = [&](I& accumulator, Word value) {
        accumulator=wrap(I((raw56(accumulator)&0xff000000ffffffULL)|(std::uint64_t(bits(value))<<24)));
    };
    const auto logicalFlags = [&](Word value) {
        sr=(sr&~0xeu)|(value==0?4u:0u)|(value<0?8u:0u);
    };
    const auto shiftLeftHigh=[&](I& accumulator){
        const auto previous=bits(high(accumulator));
        const auto shifted=raw(previous<<1);
        setHigh(accumulator,shifted);
        logicalFlags(shifted);
        sr=(sr&~1u)|(previous>>23);
    };
    const auto fractional=[&](I& accumulator,Word first,Word second,bool accumulate=false,bool negate=false){
        apply(accumulator,dsp::multiplyDsp56300Fractional24({raw56(accumulator),sr},first,second,accumulate,negate));
    };
    const auto absolute=[&](I& accumulator){
        const bool overflow=accumulator==-accumulatorLimit;
        if(accumulator<0&&!overflow)accumulator=-accumulator;
        sr=dsp::detail::accumulator56Flags(sr,raw56(accumulator),false,overflow,false).status;
    };
    const auto greater = [&]{return !less(sr)&&!(sr&4u);};

    const auto longWord = [&] { next.pc = current.pc + 2; cycles = 3; };
    const auto jumpConditional = [&](bool taken,unsigned target) {
        if(taken)next.pc=target;
        cycles=4;
    };
    const auto accumulatorReturn = [&] {
        next.pc = stack.top[0];
        cycles = 3;
        pop(stack);
        if(next.nestedCount)--next.nestedCount;
        else if(next.tempoStatus)next.tempoStatus.reset();
        else next.outerStatus.reset();
    };
    const auto pushClockCall = [&](unsigned target) {
        if (stack.size>=63||!stack.size||stack.top[0]!=clockTerminal||next.tempoStatus||next.nestedCount){
            result=Status::invalidContext;
            return;
        }
        next.tempoStatus=sr;
        push(stack,current.pc+2);
        next.pc=target;
        cycles=4;
    };
    const auto pushNested = [&](unsigned target,unsigned length,unsigned callCycles) {
        if(stack.size>=63||next.nestedCount==next.nestedStatus.size()||!next.tempoStatus){
            result=Status::invalidContext;return;
        }
        next.nestedStatus[next.nestedCount++]=sr;
        push(stack,current.pc+length);
        next.pc=target;
        cycles=callCycles;
    };
    const auto pushTransmit = [&] { pushNested(0x523b9,2,4); };
    const auto readProgramCell=[&](int offset){
        const auto address=dsp::advanceDsp56300Address24(r.r[1],offset,r.m[1],dsp::AddressDirection::add);
        if(!address){result=Status::invalidContext;return Word(0);}
        return getX(*address);
    };
    const auto moveQualityCursor=[&](int offset){
        const auto address=dsp::advanceDsp56300Address24(r.r[0],offset,r.m[0],dsp::AddressDirection::add);
        if(!address){result=Status::invalidContext;return;}
        r.r[0]=*address;
    };
    const auto takeQualityWord=[&](){
        const auto word=getX(r.r[0]);
        moveQualityCursor(1);
        return word;
    };
    const auto advanceSeedAddress=[&](){
        const auto address=dsp::advanceDsp56300Address24(r.r[2],1,r.m[2],dsp::AddressDirection::add);
        if(!address){result=Status::invalidContext;return;}
        r.r[2]=*address;
    };
    const auto beginCounted=[&](unsigned head,unsigned tail,unsigned count){
        if(stack.size>61||current.loop.address>0xffffff||current.loop.count>0xffffff){
            result=Status::invalidContext;
            return;
        }
        push(stack,current.loop.address);
        push(stack,head);
        next.loop={tail,count,canonical_cold_x_tail::SavedLoop{sr,current.loop.count}};
        sr=(sr&~canonical_cold_x_tail::detail::loopFlags)|canonical_cold_x_tail::detail::countedLoop;
        next.pc=head;
        cycles=5;
    };
    const auto finishCountedIteration=[&](unsigned head){
        if(next.loop.count>1){--next.loop.count;next.pc=head;return;}
        const auto saved=*next.loop.saved;
        sr=(sr&~canonical_cold_x_tail::detail::loopFlags)|(saved.status&canonical_cold_x_tail::detail::loopFlags);
        pop(stack);
        next.loop={stack.top[0],saved.count,{}};
        pop(stack);
    };
    const auto loadSecondaryPhase = [&] {
        r.a=aligned(getX(0xb57));
        r.b=aligned(getY(0xb57));
    };
    const auto storeSecondaryPhase = [&] {
        put(Space::x,0xb57,transfer(r.a));
        putY(0xb57,transfer(r.b));
    };

    const bool frameContinuation=end==End::postSerial||end==End::schedule||end==End::cacheIdle||
                                 end==End::postCache||end==End::retainedProgram;
    if(current.pc!=entry&&(!stack.size||(!frameContinuation&&!next.outerStatus)))
        return Status::invalidContext;
    const bool globalPrefix=(current.pc>=globalControlEntry&&current.pc<=selectedProgramReturn)||
                            current.pc==globalArpeggiatorReturn||current.pc==pendingReleaseReturn||
                            current.pc==midiDumpReturn||current.pc==globalScratchReturn||
                            current.pc==globalControlServiceReturn||current.pc==globalResetReturn||
                            current.pc==seedReturn||current.pc==inputMixerReturn||current.pc==inputConditionerReturn||
                            current.pc==lfoSelectorReturn||current.pc==serialReturn;
    const bool globalSelectedPart=current.pc>=0x560d8&&current.pc<=0x560ec;
    const bool globalArpeggiator=current.pc>=globalArpeggiatorEntry&&current.pc<=0x560d7;
    const bool programWalker=current.pc>=0x102&&current.pc<=0x112;
    const bool arpPartHelper=current.pc>=arpeggiatorPartEntry&&current.pc<=0x25c;
    const bool resolvePart=current.pc>=0x1d6&&current.pc<=0x1de;
    const bool pendingRelease=current.pc>=pendingReleaseEntry&&current.pc<=0x53657;
    const bool idleMidiDump=current.pc>=0x523cd&&current.pc<=0x523d2;
    const bool globalScratch=current.pc>=globalScratchEntry&&current.pc<=0x530c3;
    const bool controlService=(current.pc>=globalControlService&&current.pc<=0x51a89)||
                              current.pc==globalControllerLoop||current.pc==globalControllerReturn;
    const bool regularReset=(current.pc>=globalResetEntry&&current.pc<=0x52fb2)||current.pc==0x101;
    const bool seedService=current.pc>=seedEntry&&current.pc<=0x937;
    const bool inputMixer=(current.pc>=inputMixerEntry&&current.pc<=0x50568)||current.pc==0x5057f;
    const bool inputConditioner=current.pc>=inputConditionerEntry&&current.pc<=0xd8e;
    const bool lfoSelector=current.pc>=lfoSelectorEntry&&current.pc<=0x262;
    const bool selectedLfoCurve=current.pc>=selectedLfoEntry&&current.pc<=thirdLfoCurveReturn;
    const bool interpolateLfo=current.pc>=lfoCurveEntry&&current.pc<=0x1b3;
    const bool firstLfoRate=current.pc>=firstLfoRateEntry&&current.pc<=0x4f153;
    const bool secondLfoRate=current.pc>=secondLfoRateEntry&&current.pc<=0x4f164;
    const bool thirdLfoRate=current.pc>=thirdLfoRateEntry&&current.pc<=0x4f1b8;
    const bool serialGate=current.pc>=serialEntry&&current.pc<=0x52079;
    const bool insideSeedLoop=current.pc>=seedLoopHead&&current.pc<=seedLoopTail;
    const bool insideGovernorLoop=current.pc==governorDelayBody;
    if((insideSeedLoop||insideGovernorLoop)!=current.loop.saved.has_value())return Status::invalidContext;
    if(insideSeedLoop&&(current.loop.address!=seedLoopTail||!current.loop.count||
       current.loop.count>seedRounds||stack.size<4||stack.top[0]!=seedLoopHead||
       !(sr&canonical_cold_x_tail::detail::countedLoop)))return Status::invalidContext;
    if(insideGovernorLoop&&(current.loop.address!=governorDelayBody||!current.loop.count||
       current.loop.count>0x61a||stack.size<4||stack.top[0]!=governorDelayBody||
       !(sr&canonical_cold_x_tail::detail::countedLoop)))return Status::invalidContext;
    if(end==End::midiTransport){
        // Start and Continue tail-call the same phase routine as the frame
        // clock. Keep the MIDI receiver's return frame and both outer calls.
        if(current.pc<secondaryPhaseEntry||current.pc>secondaryPhaseEnd||
           !next.tempoStatus||next.nestedCount!=1||stack.size<3||
           stack.top[0]!=midiSystemReturn||stack.top[1]!=midiByteReturn||
           stack.top[2]!=midiPanelReturn)return Status::invalidContext;
    }else if(end==End::retainedProgram){
        if(current.pc<retainedProgramEntry||current.pc>0x5460e||next.tempoStatus||next.nestedCount)
            return Status::invalidContext;
    }else if(end==End::postCache){
        const auto at=current.pc;
        if(at==cacheReturn||at==bufferReturn){
            if(next.tempoStatus||next.nestedCount)return Status::invalidContext;
        }else{
            const auto depth=next.nestedCount;
            if(!next.tempoStatus||depth>1||stack.size<2+depth||stack.top[depth]!=bufferReturn)
                return Status::invalidContext;
            const bool buffer=!depth&&((at>=bufferService&&at<=0x5cc66)||at==0x101);
            const bool select=depth==1&&stack.top[0]==bufferSelected&&at>=0x113&&at<=0x120;
            const bool scan=depth==1&&stack.top[0]==bufferScanned&&(programWalker||at==0x101);
            if(!buffer&&!select&&!scan)return Status::invalidContext;
        }
    }else if(end==End::cacheIdle){
        const auto at=current.pc;
        if(at==scheduleCacheEntry){
            if(!stack.size||next.tempoStatus||next.nestedCount)return Status::invalidContext;
        }else{
            const auto depth=next.nestedCount;
            if(!next.tempoStatus||depth>1||stack.size<2+depth||stack.top[depth]!=cacheReturn)
                return Status::invalidContext;
            const bool supervisor=!depth&&((at>=cacheService&&at<=0x5fbb5)||at==0x101);
            const bool age=depth==1&&stack.top[0]==cacheAgeReturn&&((at>=cacheAge&&at<=0x5fbd9)||at==0x101);
            const bool meter=depth==1&&stack.top[0]==cacheMeterReturn&&at>=governorMeterEntry&&at<=cacheMeterExit;
            if(!supervisor&&!age&&!meter)return Status::invalidContext;
        }
    }else if(end==End::schedule){
        const auto at=current.pc;
        const bool scheduleCaller=(at>=frameVoiceEntry&&at<=0xdf5)||at==0xe02||
                                  (at>=scheduleOtherProgram&&at<=0x5415e);
        if(next.nestedCount||(!scheduleCaller&&!(stack.size>=2&&next.tempoStatus&&stack.top[0]==0xde2&&
                                                   (programWalker||at==0x101)))||
           (scheduleCaller&&next.tempoStatus))return Status::invalidContext;
    }else if(end==End::postSerial){
        const auto at=current.pc;
        const auto depth=next.nestedCount+(insideGovernorLoop?2u:0u);
        const bool frameCaller=at==globalControlReturn||at==frameCounterReturn||at==frameRetiredReturn||
                               at==frameProgramReturn||at==governorReturn||at==frameQualityFinishReturn;
        if(frameCaller){
            if(next.tempoStatus||depth)return Status::invalidContext;
        }else{
            if(!next.tempoStatus||stack.size<2+depth)return Status::invalidContext;
            const auto to=stack.top[depth];
            const bool counter=!depth&&to==frameCounterReturn&&
                ((at>=frameCounterEntry&&at<=0x5ce80)||at==0x101);
            const bool retired=!depth&&to==frameRetiredReturn&&at==frameRetiredGraph;
            const bool finish=to==frameQualityFinishReturn&&
                ((!depth&&(at==frameQualityFinish||at==0x5414b))||
                 (depth==1&&stack.top[0]==0x5414b&&((at>=0x54ae2&&at<=0x54ae5)||at==0x101)));
            const bool receiver=to==frameProgramReturn&&
                ((!depth&&((at>=frameProgramService&&at<=0x55a57)||at==0x101))||
                 (depth==1&&stack.top[0]==0x55a52&&(programWalker||at==0x101)));
            const bool scanReturn=stack.top[0]==0x54a41||stack.top[0]==0x54a49||stack.top[0]==0x54a50;
            const bool quality=depth>=1&&stack.top[depth-1]==governorQualityReturn&&
                ((depth==1&&((at>=governorQualityEntry&&at<=0x54a58)||at==0x101))||
                 (depth==2&&((scanReturn&&((at>=governorQualityScan&&at<=0x54a6b)||at==0x101))||
                             (stack.top[0]==0x54a46&&at>=governorQualityTarget&&at<=0x54b33))));
            const bool governor=to==governorReturn&&
                ((at>=governorEntry&&at<=0x549e6&&(!depth||(depth==2&&insideGovernorLoop)))||
                 (depth==1&&stack.top[0]==governorMeterReturn&&at>=governorMeterEntry&&at<=0x55283)||
                 (depth==1&&stack.top[0]==governorCurveReturn&&interpolateLfo)||
                 quality);
            if(!counter&&!retired&&!receiver&&!governor&&!finish)return Status::invalidContext;
        }
    }else if(end==End::globalControl){
        const auto at=current.pc;
        const bool sharedSelector=(at>=0x24c&&at<=0x256)||(at>=0x113&&at<=0x120);
        const auto depth=next.nestedCount+(insideSeedLoop?2u:0u);
        if(globalPrefix){
            if(stack.top[0]!=globalControlReturn||next.tempoStatus||depth)return Status::invalidContext;
        }else{
            if(!next.tempoStatus||stack.size<2+depth||stack.top[depth+1]!=globalControlReturn||
               ((globalArpeggiator||globalSelectedPart)&&depth)||((sharedSelector||programWalker)&&!depth)||
               (arpPartHelper&&(depth!=1||stack.top[0]!=arpeggiatorPartReturn))||
               (resolvePart&&!((depth==2&&stack.top[0]==0x25a&&stack.top[1]==arpeggiatorPartReturn)||
                               (depth==1&&stack.top[0]==firstLfoPartReturn))))
                return Status::invalidContext;
            if(stack.top[depth]==selectedProgramReturn){
                if(!(globalSelectedPart||sharedSelector||at==0x101))return Status::invalidContext;
            }else if(stack.top[depth]==globalArpeggiatorReturn){
                if(!(globalArpeggiator||programWalker||arpPartHelper||resolvePart||at==0x101))return Status::invalidContext;
            }else if(stack.top[depth]==pendingReleaseReturn){
                if(!pendingRelease||depth)return Status::invalidContext;
            }else if(stack.top[depth]==midiDumpReturn){
                if(!idleMidiDump||depth)return Status::invalidContext;
            }else if(stack.top[depth]==globalScratchReturn){
                if(!globalScratch||depth)return Status::invalidContext;
            }else if(stack.top[depth]==globalControlServiceReturn){
                if(!controlService||depth)return Status::invalidContext;
            }else if(stack.top[depth]==globalResetReturn){
                if(!regularReset||depth)return Status::invalidContext;
            }else if(stack.top[depth]==seedReturn){
                if(!seedService||next.nestedCount)return Status::invalidContext;
            }else if(stack.top[depth]==inputMixerReturn){
                if(!inputMixer||depth)return Status::invalidContext;
            }else if(stack.top[depth]==inputConditionerReturn){
                if(!inputConditioner||depth)return Status::invalidContext;
            }else if(stack.top[depth]==lfoSelectorReturn){
                const bool lfoCall=!depth&&(lfoSelector||selectedLfoCurve||thirdLfoRate);
                const auto continuation=stack.top[0];
                const bool lfoNested=depth==1&&((resolvePart&&stack.top[0]==firstLfoPartReturn)||
                    (interpolateLfo&&(continuation==firstLfoCurveReturn||continuation==secondLfoCurveReturn||
                                      continuation==thirdLfoCurveReturn))||
                    ((firstLfoRate||at==0x101)&&continuation==firstLfoRateReturn)||
                    ((secondLfoRate||at==0x101)&&continuation==secondLfoRateReturn));
                if(!lfoCall&&!lfoNested)return Status::invalidContext;
            }else if(stack.top[depth]==serialReturn){
                if((!serialGate&&at!=0x101)||depth)return Status::invalidContext;
            }else return Status::invalidContext;
        }
    }else{
        if(globalPrefix||globalSelectedPart||globalArpeggiator||programWalker||arpPartHelper||resolvePart||
           pendingRelease||idleMidiDump||globalScratch||controlService||seedService||
           inputMixer||inputConditioner||lfoSelector||selectedLfoCurve||interpolateLfo||firstLfoRate||
           secondLfoRate||thirdLfoRate||serialGate)
            return Status::invalidContext;
        const bool pulse = current.pc >= 0x5319c && current.pc <= 0x531ba;
        const bool tailCaller=current.pc==pulseTerminal||current.pc==0x5310d||current.pc==0x5310f||
                              (current.pc>=0x53111&&current.pc<=0x5311b);
        const bool tailBody=(current.pc>=0x53141&&current.pc<=0x5319a)||
                            (current.pc>=0x531bb&&current.pc<=0x531e8)||
                            (current.pc>=0x523b9&&current.pc<=0x523c2)||
                            (current.pc>=0x56189&&current.pc<=0x561a9)||
                            (current.pc>=0x24c&&current.pc<=0x256)||
                            (current.pc>=0x113&&current.pc<=0x120);
        const auto isClockHelper=[](auto address) {
            return address==0x5310d||address==0x5310f||address==0x53111;
        };
        const bool tailReturn=current.pc==0x101&&next.tempoStatus&&stack.size>next.nestedCount&&
                              isClockHelper(stack.top[next.nestedCount]);
        if((tailCaller||tailBody||tailReturn)&&end!=End::clock)return Status::invalidContext;
        if(tailCaller&&(!stack.size||stack.top[0]!=clockTerminal||next.tempoStatus||next.nestedCount))
            return Status::invalidContext;
        if(tailBody||tailReturn){
            const unsigned offset=next.nestedCount;
            if(!next.tempoStatus||stack.size<2+offset||stack.top[1+offset]!=clockTerminal||
               !isClockHelper(stack.top[offset]))
                return Status::invalidContext;
        }else if(!tailCaller&&current.pc != entry && current.pc != 0x53105 && current.pc != pulseEntry &&
            (!next.tempoStatus || next.nestedCount || stack.size < 2 ||
             stack.top[0] != (pulse ? pulseTerminal : terminal) || stack.top[1] != clockTerminal))
            return Status::invalidContext;
    }
    next.pc = current.pc + 1;
    switch (current.pc) {
    case globalControlEntry: r.x0=getX(0x55248);longWord();break;
    case 0x5630c: r.y0=0x200;longWord();break;
    case 0x5630e:
        apply(r.a,dsp::multiplyDsp56300Fractional24({raw56(r.a),sr},r.y0,r.x0,false));break;
    case 0x5630f: shiftLeft(r.a,1);break;
    case 0x56310: subtract(r.a,aligned(r.y0));break;
    case 0x56311: break;
    case 0x56312: putY(0x48294,transfer(r.a));longWord();break;
    case 0x56314: putY(0x48295,transfer(r.a));longWord();break;
    case 0x56316: r.x0=-0x800000;break;
    case 0x56317: putY(0x48294,r.x0);longWord();break;
    case 0x56319: r.x0=0;break;
    case 0x5631a: putY(0x46d93,r.x0);longWord();break;
    case 0x5631c:
    case 0x56322:
        r.a=0;sr=(sr&~0x2au)|0x14u;
        r.x0=getY(current.pc==0x5631c?0x46dca:0x46d77);longWord();break;
    case 0x5631e: putY(0x46dcb,r.x0);longWord();break;
    case 0x56320: putY(0x46dca,transfer(r.a));longWord();break;
    case 0x56324: putY(0x46d78,r.x0);longWord();break;
    case 0x56326: putY(0x46d77,transfer(r.a));longWord();break;
    case 0x56328: r.x0=4;longWord();break;
    case 0x5632a: putY(0x4856b,r.x0);longWord();break;
    case 0x5632c:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,selectedProgramReturn);
        next.pc=0x560d8;cycles=4;break;
    case selectedProgramReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,globalArpeggiatorReturn);
        next.pc=globalArpeggiatorEntry;cycles=4;break;
    case globalArpeggiatorReturn:
    case pendingReleaseReturn:
    case midiDumpReturn:
    case globalScratchReturn:
    case globalControlServiceReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,current.pc+2);
        next.pc=current.pc==globalArpeggiatorReturn?pendingReleaseEntry:
                current.pc==pendingReleaseReturn?0x523cdu:
                current.pc==midiDumpReturn?globalScratchEntry:
                current.pc==globalScratchReturn?globalControlService:globalResetEntry;
        cycles=4;break;
    case pendingReleaseEntry: r.r[0]=0x50;break;
    case 0x53633: r.n[0]=0x32;break;
    case 0x53634: r.y1=-0x10000;break;
    case 0x53635: r.y0=-0x20000;break;
    case 0x53636: r.a=aligned(getX(0x49236));longWord();break;
    case pendingReleaseGroup: {
        // One untouched physical slot, with no release marker. The original
        // interpreter returns from its DO as a group. It can be admitted here
        // only if the board owner certifies the entire group is quiet.
        if(r.a!=aligned(1)||r.r[0]!=0x50||r.n[0]!=0x32||r.y1!=-0x10000)
            return Status::unsupportedSelector;
        if(instructionsBeforePrelude<pendingReleaseGroupInstructions)return Status::eventBoundary;
        const auto address=dsp::advanceDsp56300Address24(r.r[0],0x2c,r.m[0],dsp::AddressDirection::add);
        const auto following=dsp::advanceDsp56300Address24(r.r[0],raw(r.n[0]),r.m[0],dsp::AddressDirection::add);
        if(!address||!following)return Status::invalidContext;
        const auto tag=getY(*address);
        if(tag==r.y1)return Status::unsupportedSelector;
        r.a=aligned(tag);
        compare(r.a,aligned(r.y1));
        r.r[0]=*following;
        next.pc=0x53648;retired=pendingReleaseGroupInstructions;cycles=13;
        break;
    }
    case 0x53648: r.r[0]=bits(getX(0x4923c));longWord();break;
    case 0x5364a: r.b=0;sr=(sr&~0x2au)|0x14u;break;
    case 0x5364b: r.a=aligned(raw(r.r[0]));break;
    case 0x5364c: test(r.a);r.x0=-0x10000;break;
    case 0x5364d: jumpConditional(sr&4u,0x53657);break;
    case 0x5364e: return Status::unsupportedSelector;
    case 0x53657: accumulatorReturn();break;
    case 0x523cd: r.a=aligned(getX(0x482e3));longWord();break;
    case 0x523cf: test(r.a);break;
    case 0x523d0: next.pc=(sr&4u)?0x523d2u:0x524d1u;cycles=4;break;
    case 0x523d2: accumulatorReturn();break;
    case globalScratchEntry: r.a=0;sr=(sr&~0x2au)|0x14u;break;
    case 0x530b7: r.a=lowInto(r.a,getX(0xb52));longWord();break;
    case 0x530bb: r.a=lowInto(r.a,getX(0xb51));longWord();break;
    case 0x530bf: r.a=lowInto(r.a,getX(0xb53));longWord();break;
    case 0x530b9:
    case 0x530bd:
    case 0x530c1: {
        const auto address=current.pc==0x530b9?0xb52u:current.pc==0x530bd?0xb51u:0xb53u;
        put(Space::x,address,high(r.a));
        putY(address,raw(r.a));
        r.a=0;sr=(sr&~0x2au)|0x14u;longWord();cycles=2;break;
    }
    case 0x530c3: accumulatorReturn();break;
    case globalControlService:
        r.b=0;sr=(sr&~0x2au)|0x14u;r.r[5]=0x49951;longWord();break;
    case 0x51a82: r.n[5]=2;break;
    case 0x51a83: putY(0x481a4,transfer(r.b));longWord();break;
    case 0x51a85: putY(0x481a8,transfer(r.b));longWord();break;
    case 0x51a87: putY(0x481a3,transfer(r.b));longWord();break;
    case 0x51a89: next.pc=globalControllerLoop;cycles=4;break;
    case globalControllerLoop: {
        // The DO and its inactive-record arms return as one interpreter group.
        // The caller admits this quiet span without stopping the board clock.
        if(stack.size>61||r.r[5]!=0x49951||r.n[5]!=2)return Status::invalidContext;
        if(instructionsBeforePrelude<globalControllerIdleInstructions)return Status::eventBoundary;
        const auto advance=[&](unsigned offset){
            const auto address=dsp::advanceDsp56300Address24(r.r[5],offset,r.m[5],dsp::AddressDirection::add);
            if(!address){result=Status::invalidContext;return;}
            r.r[5]=*address;
        };
        for(unsigned slot=0;slot<globalControllerSlots;++slot){
            r.a=aligned(getX(r.r[5]));
            advance(r.n[5]);
            test(r.a);
            r.x0=getX(r.r[5]);
            advance(1);
            if(result!=Status::applied)return result;
            if(r.a)return Status::unsupportedSelector;
            advance(r.n[5]);
            advance(r.n[5]);
            if(result!=Status::applied)return result;
        }
        next.pc=globalControllerReturn;
        retired=globalControllerIdleInstructions;
        cycles=5+9*globalControllerSlots;
        break;
    }
    case globalControllerReturn: accumulatorReturn();break;
    case globalResetEntry: r.a=aligned(getX(0x484a0));longWord();break;
    case 0x52f9f: r.x0=750;longWord();break;
    case 0x52fa1: add(r.a,aligned(1));break;
    case 0x52fa2:
        if(less(sr))return Status::unsupportedSelector;
        longWord();cycles=4;break;
    case 0x52fa4: compare(r.a,aligned(r.x0));break;
    case 0x52fa5: if(greater())r.a=aligned(r.x0);break;
    case 0x52fa6: break;
    case 0x52fa7: put(Space::x,0x484a0,transfer(r.a));longWord();break;
    case 0x52fa9: r.a=aligned(getX(0x484b3));longWord();break;
    case 0x52fab: test(r.a);break;
    case 0x52fac: jumpConditional(less(sr),0x101);break;
    case 0x52fad: subtract(r.a,aligned(1));break;
    case 0x52fae: if(less(sr))r.a=0;break;
    case 0x52faf: break;
    case 0x52fb0: put(Space::x,0x484b3,transfer(r.a));longWord();break;
    case 0x52fb2: accumulatorReturn();break;
    case globalResetReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,seedReturn);
        next.pc=seedEntry;cycles=3;break;
    case seedEntry: r.r[2]=0x4c000;longWord();break;
    case 0x924: r.m[2]=3;break;
    case 0x925: case 0x926: case 0x927: break;
    case 0x928: r.a=aligned(getX(r.r[2]));advanceSeedAddress();break;
    case 0x929: r.b=aligned(getX(r.r[2]));break;
    case seedLoop:
        if(r.r[2]!=0x4c001||r.m[2]!=3)return Status::invalidContext;
        beginCounted(seedLoopHead,seedLoopTail,seedRounds);break;
    case seedLoopHead:
        add(r.a,r.b);
        r.b=aligned(getX(r.r[2]));
        advanceSeedAddress();break;
    case 0x92d: break;
    case seedLoopTail: {
        const auto previous=high(r.a);
        put(Space::x,r.r[2],previous);
        const auto rotated=raw((bits(previous)<<1)|(sr&1u));
        setHigh(r.a,rotated);
        logicalFlags(rotated);
        sr=(sr&~1u)|(bits(previous)>>23);
        finishCountedIteration(seedLoopHead);
        break;
    }
    case seedLoopReturn: {
        const auto complemented=raw(bits(high(r.a))^0xffffffu);
        setHigh(r.a,complemented);
        logicalFlags(complemented);break;
    }
    case 0x930: case 0x932: break;
    case 0x931: {
        const auto previous=bits(high(r.a));
        setHigh(r.a,raw(previous^0x200u));
        sr=(sr&~1u)|((previous>>9)&1u);cycles=2;break;
    }
    case 0x933: put(Space::x,r.r[2],high(r.a));advanceSeedAddress();break;
    case 0x934: putY(0x46ac3,high(r.a));longWord();break;
    case 0x936: r.m[2]=r.m[1];break;
    case 0x937: accumulatorReturn();break;
    case seedReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,inputMixerReturn);
        next.pc=inputMixerEntry;cycles=4;break;
    case inputMixerEntry: r.a=aligned(getY(0xb52));longWord();break;
    case 0x50567: test(r.a);break;
    case 0x50568:
        if(!(sr&4u))return Status::unsupportedSelector;
        next.pc=0x5057f;cycles=4;break;
    case 0x5057f: accumulatorReturn();break;
    case inputMixerReturn:
    case inputConditionerReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,current.pc+1);
        next.pc=current.pc==inputMixerReturn?inputConditionerEntry:lfoSelectorEntry;
        cycles=3;break;
    case inputConditionerEntry: r.a=aligned(getX(0x48298));longWord();break;
    case 0xd86: test(r.a);break;
    case 0xd87:
        if(greater())return Status::unsupportedSelector;
        longWord();cycles=4;break;
    case 0xd89: r.a=aligned(getX(0x48297));longWord();break;
    case 0xd8b: test(r.a);break;
    case 0xd8c:
        if(!(sr&4u))return Status::unsupportedSelector;
        longWord();cycles=4;break;
    case 0xd8e: accumulatorReturn();break;
    case lfoSelectorEntry: r.r[2]=bits(getY(0xb11));longWord();break;
    case 0x25f: case 0x260: case 0x261: break;
    case 0x262:
        if(r.r[2]!=selectedLfoEntry)return Status::unsupportedSelector;
        next.pc=r.r[2];cycles=3;break;
    case selectedLfoEntry: r.r[1]=bits(getY(0x48468));longWord();break;
    case 0x4f1de: pushNested(0x1d6,1,3);break;
    case firstLfoPartReturn: r.a=aligned(getX(0xb0e));longWord();break;
    case firstLfoRateReturn: r.a=aligned(getY(0xb0e));longWord();break;
    case secondLfoRateReturn: r.a=aligned(getX(0xb0f));longWord();break;
    case 0x4f1e1:
    case 0x4f1e5:
    case 0x4f1f5:
    case 0x4f1f9:
    case 0x4f209:
    case 0x4f20d: {
        const bool y=current.pc==0x4f1e1||current.pc==0x4f1f5||current.pc==0x4f209;
        const int displacement=current.pc<=0x4f1e5?-0x26:current.pc<=0x4f1f9?-0x1e:-0x16;
        const unsigned reg=y?4:1;
        const auto address=dsp::advanceDsp56300Address24(r.r[reg],displacement,r.m[reg],dsp::AddressDirection::add);
        if(!address)return Status::invalidContext;
        if(y)r.x0=getY(*address);else r.b=aligned(getX(*address));
        longWord();break;
    }
    case 0x4f1e3: case 0x4f1f7: case 0x4f20b:
        longWord();if(!(bits(r.x0)&0x20000u))next.pc=current.pc+9;cycles=5;break;
    case 0x4f1e7: case 0x4f1fb: case 0x4f20f: r.x0=0x4f549;longWord();break;
    case 0x4f1e9: case 0x4f1fd: case 0x4f211: compare(r.b,aligned(r.x0));r.x0=0x400000;break;
    case 0x4f1ea: case 0x4f1fe: case 0x4f212: jumpConditional(!less(sr),current.pc+2);break;
    case 0x4f1eb: case 0x4f1ff: case 0x4f213: subtract(r.a,aligned(r.x0));break;
    case 0x4f1ec: case 0x4f200: case 0x4f214: shiftLeft(r.a,1);break;
    case 0x4f1ed: case 0x4f201: case 0x4f215: break;
    case 0x4f1ee: case 0x4f202: case 0x4f216: r.y0=transfer(r.a);r.a=aligned(0x46935);longWord();break;
    case 0x4f1f0: case 0x4f204: case 0x4f218: fractional(r.a,r.y0,8,true);break;
    case 0x4f1f1: case 0x4f205: case 0x4f219: pushNested(lfoCurveEntry,1,3);break;
    case lfoCurveEntry: putY(0x4847a,raw(r.r[4]));longWord();break;
    case 0x1aa: r.r[4]=bits(transfer(r.a));shiftLeftHigh(r.a);break;
    case 0x1ab: shiftRight(r.a,1);break;
    case 0x1ac: case 0x1ad: break;
    case 0x1ae: {
        r.x0=getY(r.r[4]);
        const auto address=dsp::advanceDsp56300Address24(r.r[4],1,r.m[4],dsp::AddressDirection::add);
        if(!address)return Status::invalidContext;
        r.r[4]=*address;break;
    }
    case 0x1af: r.x1=raw(r.a);r.a=aligned(r.x0);break;
    case 0x1b0: fractional(r.a,r.x1,r.x0,true,true);r.x0=getY(r.r[4]);break;
    case 0x1b1: fractional(r.a,r.x1,r.x0,true);r.r[4]=bits(getY(0x4847a));longWord();break;
    case 0x1b3: accumulatorReturn();break;
    case firstLfoCurveReturn: pushNested(firstLfoRateEntry,1,4);break;
    case secondLfoCurveReturn: pushNested(secondLfoRateEntry,1,4);break;
    case firstLfoRateEntry: r.b=aligned(getY(0x48293));longWord();break;
    case 0x4f13d: test(r.b);break;
    case 0x4f13e: jumpConditional(!(sr&4u),0x4f143);break;
    case 0x4f13f: r.b=aligned(getX(0x4806d));longWord();break;
    case 0x4f141: test(r.b);break;
    case 0x4f142:
        if(!(sr&4u))return Status::unsupportedSelector;
        cycles=4;break;
    case 0x4f143: case secondLfoRateEntry: case 0x4f16d: r.x0=getX(0x480b7);r.y0=transfer(r.a);longWord();break;
    case 0x4f145: case 0x4f156: case 0x4f16f: fractional(r.b,r.y0,r.x0,false,true);break;
    case 0x4f146: case 0x4f157: case 0x4f170: shiftRight(r.b,12);break;
    case 0x4f147: case 0x4f158: case 0x4f171: subtract(r.b,aligned(1));break;
    case 0x4f148: r.x0=getX(0xb10);longWord();break;
    case 0x4f159: r.x0=getY(0xb10);longWord();break;
    case 0x4f14a: compare(r.b,aligned(r.x0));put(Space::x,0xb10,transfer(r.b));longWord();break;
    case 0x4f15b: compare(r.b,aligned(r.x0));putY(0xb10,transfer(r.b));longWord();break;
    case 0x4f14c: case 0x4f15d: jumpConditional(sr&4u,0x101);break;
    case 0x4f14d: case 0x4f15e: case 0x4f172: sr|=0x300u;cycles=3;break;
    case 0x4f14e: case 0x4f15f: r.x0=getProgram(current.pc==0x4f14e?0x4f1bau:0x4f1bcu);longWord();cycles=7;break;
    case 0x4f150: case 0x4f161: putProgram(current.pc==0x4f150?0x5au:0x5eu,r.x0);longWord();cycles=7;break;
    case 0x4f152: case 0x4f163: sr&=~0x300u;cycles=3;break;
    case 0x4f153: case 0x4f164: accumulatorReturn();break;
    case thirdLfoCurveReturn: next.pc=thirdLfoRateEntry;cycles=4;break;
    case thirdLfoRateEntry: r.b=aligned(getY(0x48293));longWord();break;
    case 0x4f167: test(r.b);break;
    case 0x4f168:
        if(sr&4u)return Status::unsupportedSelector;
        next.pc=0x4f17c;cycles=4;break;
    case 0x4f173: put(Space::x,0xb11,transfer(r.b));longWord();break;
    case lfoTimerEnable: {
        const auto control=bits(getX(lfoTimerControl));
        sr=(sr&~1u)|((control>>1)&1u);
        put(Space::x,lfoTimerControl,raw(control|2u));cycles=2;break;
    }
    case 0x4f176: r.x0=getProgram(0x4f1bd);longWord();cycles=7;break;
    case 0x4f178: putProgram(0x56,r.x0);longWord();cycles=7;break;
    case 0x4f17a: sr&=~0x300u;cycles=3;break;
    case 0x4f17b: accumulatorReturn();break;
    case 0x4f17c: r.x1=getY(0x53eb7);longWord();break;
    case 0x4f17e: r.x0=0x55555;longWord();break;
    case 0x4f180: fractional(r.a,r.x1,r.x0);break;
    case 0x4f181: r.b=r.a;shiftRight(r.b,1);break;
    case 0x4f182: shiftLeftHigh(r.a);break;
    case 0x4f183: shiftRight(r.a,1);break;
    case 0x4f184: shiftLeftHigh(r.b);break;
    case 0x4f185: shiftRight(r.b,1);break;
    case 0x4f186: r.x0=raw(r.a);break;
    case 0x4f187: r.y0=raw(r.b);break;
    case 0x4f188: case 0x4f192: fractional(r.a,r.x0,r.x0);break;
    case 0x4f189: subtract(r.a,aligned(r.x0));break;
    case 0x4f18a: subtract(r.a,aligned(r.x0));r.x1=-0x800000;break;
    case 0x4f18b: subtract(r.a,aligned(r.x1));break;
    case 0x4f18c: fractional(r.b,r.y0,r.y0);break;
    case 0x4f18d: case 0x4f18e: subtract(r.b,aligned(r.y0));break;
    case 0x4f18f: subtract(r.b,aligned(r.x1));break;
    case 0x4f190: r.x0=transfer(r.a);break;
    case 0x4f191: case 0x4f19d: case 0x4f1a8: case 0x4f1ab: case 0x4f1b2: case 0x4f1b5:
        r.y0=transfer(r.b);break;
    case 0x4f193: fractional(r.b,r.y0,r.y0);r.y0=getX(0x480bb);longWord();break;
    case 0x4f195: r.x1=transfer(r.a);break;
    case 0x4f196: r.y1=transfer(r.b);break;
    case 0x4f197: r.b=aligned(getX(0x5f22f));longWord();break;
    case 0x4f199: compare(r.b,aligned(r.y0));break;
    case 0x4f19a: if(less(sr))r.b=aligned(r.y0);break;
    case 0x4f19b: r.x0=0xccccd;longWord();break;
    case 0x4f19e: r.a=aligned(r.x0);break;
    case 0x4f19f: case 0x4f1a0: fractional(r.a,r.y0,r.x0,true,true);break;
    case 0x4f1a1: if(less(sr))r.a=0;break;
    case 0x4f1a2: r.b=aligned(r.y0);break;
    case 0x4f1a3: shiftLeft(r.b,1);break;
    case 0x4f1a4: case 0x4f1a7: case 0x4f1aa: case 0x4f1b1: case 0x4f1b4: break;
    case 0x4f1a5: r.b=aligned(high(r.b));break;
    case 0x4f1a6: absolute(r.b);putY(0x34,r.y0);cycles=2;break;
    case 0x4f1a9: case 0x4f1b3: fractional(r.b,r.y0,r.x0);break;
    case 0x4f1ac: fractional(r.a,r.y1,r.y0,true);break;
    case 0x4f1ad: fractional(r.a,r.y1,r.y0,true);r.b=aligned(getY(0x34));break;
    case 0x4f1ae: shiftLeft(r.b,1);r.y1=-0x800000;break;
    case 0x4f1af: add(r.b,aligned(r.y1));break;
    case 0x4f1b0: if(less(sr))r.b=0;break;
    case 0x4f1b6: case 0x4f1b7: fractional(r.a,r.x1,r.y0,true);break;
    case 0x4f1b8: next.pc=0x4f16d;cycles=4;break;
    case lfoSelectorReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,serialReturn);
        next.pc=serialEntry;cycles=4;break;
    case serialEntry: r.a=aligned(getX(0x482be));longWord();break;
    case 0x5206f: r.x0=getX(0x482bf);longWord();break;
    case 0x52071: add(r.a,aligned(r.x0));break;
    case 0x52072: jumpConditional(greater(),0x101);break;
    case 0x52073: r.b=aligned(getY(0x52059));longWord();break;
    case 0x52075: subtract(r.b,aligned(1));break;
    case 0x52076: jumpConditional(less(sr),0x101);break;
    case 0x52077: putY(0x52059,transfer(r.b));longWord();break;
    case 0x52079:
        if(!greater())return Status::unsupportedSelector;
        next.pc=0x101;cycles=4;break;
    case serialReturn: accumulatorReturn();break;
    case globalControlReturn:
    case frameCounterReturn:
    case frameRetiredReturn:
    case frameProgramReturn:
    case governorReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,current.pc+2);
        next.pc=current.pc==globalControlReturn?frameCounterEntry:
                current.pc==frameCounterReturn?frameRetiredGraph:
                current.pc==frameRetiredReturn?frameProgramService:
                current.pc==frameProgramReturn?governorEntry:frameQualityFinish;
        cycles=4;break;
    case frameCounterEntry: r.a=aligned(getX(0x1fae));longWord();break;
    case 0x5ce79: subtract(r.a,aligned(0x40));longWord();cycles=2;break;
    case 0x5ce7b: if(less(sr))r.a=0;break;
    case 0x5ce7c: r.b=aligned(getX(0x1fab));longWord();break;
    case 0x5ce7e: test(r.b);put(Space::x,0x1fae,transfer(r.a));longWord();break;
    case 0x5ce80:
        if(!(sr&4u))return Status::unsupportedSelector;
        next.pc=0x101;cycles=4;break;
    case frameRetiredGraph:
        if(getProgram(frameRetiredGraph)!=0xc)return Status::unsupportedSelector;
        accumulatorReturn();break;
    case frameProgramService: r.a=aligned(getX(0x559fa));longWord();break;
    case 0x55a4f: test(r.a);r.r[1]=0;break;
    case 0x55a50:
        if(!(sr&4u))return Status::unsupportedSelector;
        cycles=4;break;
    case 0x55a51: pushNested(0x102,1,3);break;
    case 0x55a52: test(r.a);break;
    case 0x55a53: jumpConditional(sr&4u,0x101);break;
    case 0x55a54: r.a=aligned(readProgramCell(0x2a));cycles=2;break;
    case 0x55a55: break;
    case 0x55a56: test(r.a);r.r[4]=bits(transfer(r.a));break;
    case 0x55a57:
        if(!(sr&4u))return Status::unsupportedSelector;
        next.pc=0x55a51;cycles=4;break;
    case governorEntry: r.a=aligned(getX(0x55248));longWord();break;
    case 0x548ec: r.x0=0x300000;break;
    case 0x548ed: compare(r.a,aligned(r.x0));r.b=aligned(getX(0x548d8));longWord();break;
    case 0x548ef: if(!greater())test(r.b);break;
    case 0x548f0: jumpConditional(greater(),governorDelayReturn);break;
    case 0x548f1: r.y0=getY(0x4a);longWord();break;
    case 0x548f3: fractional(r.a,0x61a,r.y0);longWord();cycles=2;break;
    case 0x548f5: absolute(r.a);break;
    case 0x548f6: break;
    case governorDelay: {
        const auto count=bits(transfer(r.a));
        if(!count||count>0x61a)return Status::unsupportedSelector;
        beginCounted(governorDelayBody,governorDelayBody,count);break;
    }
    case governorDelayBody: finishCountedIteration(governorDelayBody);break;
    case governorDelayReturn: r.a=aligned(getX(0x55248));longWord();break;
    case 0x548fc: r.x0=getX(0x545fc);longWord();break;
    case 0x548fe: subtract(r.a,aligned(r.x0));break;
    case 0x548ff: break;
    case 0x54900: put(Space::x,0x548ce,transfer(r.a));longWord();break;
    case governorMeterCall: pushNested(governorMeterEntry,2,4);break;
    case governorMeterEntry: r.x0=getX(0x5524a);longWord();break;
    case 0x55269: r.y0=0x20;longWord();break;
    case 0x5526b: fractional(r.b,r.y0,r.x0);r.a=aligned(raw(r.r[7]));break;
    case 0x5526c: shiftLeft(r.b,23);break;
    case 0x5526d: subtract(r.a,r.b);r.y1=0x800;longWord();break;
    case 0x5526f: r.b=aligned(getY(0x55247));longWord();break;
    case 0x55271: add(r.b,aligned(r.y1));break;
    case 0x55272: subtract(r.a,r.b);r.x1=0x2000;longWord();break;
    case 0x55274: if(less(sr))r.a=wrap(r.a+aligned(r.x1));break;
    case 0x55275: shiftRight(r.a,3);break;
    case 0x55276: sr&=~1u;cycles=3;break;
    case 0x55277: {
        const auto divided=dsp::nonRestoringDivide56x24({raw56(r.a),bool(sr&1u),bool(sr&2u),bool(sr&0x40u)},r.y1,12);
        if(!divided)return Status::invalidContext;
        r.a=wrap(I(divided->accumulator));
        sr=(sr&~0x43u)|(divided->carry?1u:0u)|(divided->overflow?2u:0u)|(divided->stickyOverflow?0x40u:0u);
        next.pc=0x55279;retired=13;cycles=17;break;
    }
    case 0x55279: shiftLeft(r.a,11);break;
    case 0x5527a: r.x0=getX(0x55249);longWord();break;
    case 0x5527c: r.a=aligned(raw(r.a));break;
    case 0x5527d: shiftLeft(r.a,3);break;
    case 0x5527e: compare(r.a,aligned(r.x0));break;
    case 0x5527f: if(less(sr))r.a=aligned(r.x0);break;
    case 0x55280: r.b=aligned(-0x400000);break;
    case 0x55281: add(r.b,r.a);put(Space::x,0x55249,transfer(r.a));longWord();break;
    case cacheMeterExit: accumulatorReturn();break;
    case governorMeterReturn: r.b=aligned(getX(0x548ce));longWord();break;
    case 0x54906: r.x0=0x400000;break;
    case 0x54907: subtract(r.b,aligned(r.x0));break;
    case 0x54908: if(greater())r.a=wrap(r.a-r.b);break;
    case 0x54909: r.y0=getX(0x548d2);longWord();break;
    case 0x5490b: r.x0=transfer(r.a);break;
    case 0x5490c: r.a=aligned(r.y0);r.x1=getX(0x548e0);longWord();break;
    case 0x5490e: fractional(r.a,r.x1,r.y0,true,true);break;
    case 0x5490f: fractional(r.a,r.x1,r.x0,true);break;
    case 0x54910: case 0x54923: case 0x54935: case 0x54949: break;
    case 0x54911: put(Space::x,0x548d2,transfer(r.a));longWord();break;
    case 0x54913: put(Space::x,0x548d3,transfer(r.a));longWord();break;
    case 0x54915: r.a=aligned(getX(0x548d4));longWord();break;
    case 0x54917: r.x0=0x300000;break;
    case 0x54918: compare(r.a,aligned(r.x0));break;
    case 0x54919:
        if(!less(sr))return Status::unsupportedSelector;
        cycles=4;break;
    case 0x5491a: r.x0=0x100;longWord();break;
    case 0x5491c: put(Space::x,0x543ce,r.x0);longWord();break;
    case 0x5491e: r.a=aligned(getX(0x545fb));longWord();break;
    case 0x54920: test(r.a);r.x0=getX(0x54131);longWord();break;
    case 0x54922: if(less(sr))r.a=aligned(r.x0);break;
    case 0x54924: put(Space::x,0x545fb,transfer(r.a));longWord();break;
    case 0x54926: r.b=aligned(getX(0x548ce));longWord();break;
    case 0x54928: r.x0=0x400000;break;
    case 0x54929: compare(r.b,aligned(r.x0));r.y0=getX(0x548cf);longWord();break;
    case 0x5492b: if(greater())r.b=aligned(r.x0);break;
    case 0x5492c: r.a=aligned(r.y0);r.x1=getX(0x548df);longWord();break;
    case 0x5492e: fractional(r.a,r.x1,r.y0,true,true);r.x0=transfer(r.b);break;
    case 0x5492f: fractional(r.a,r.x1,r.x0,true);break;
    case 0x54930: case 0x5493a: r.x0=getX(0x548d8);longWord();break;
    case 0x54932: case 0x5493c: add(r.a,aligned(r.x0));r.x0=getX(0x548db);longWord();break;
    case 0x54934: add(r.a,aligned(r.x0));break;
    case 0x54936: put(Space::x,0x548cf,transfer(r.a));longWord();break;
    case 0x54938: r.a=aligned(getX(0x548d0));longWord();break;
    case 0x5493e: add(r.a,aligned(r.x0));r.x0=0x300000;break;
    case 0x5493f: compare(r.a,aligned(r.x0));break;
    case 0x54940:
        if(!less(sr))return Status::unsupportedSelector;
        cycles=4;break;
    case 0x54941: r.y0=getX(0x548d4);longWord();break;
    case 0x54943: r.b=aligned(r.y0);r.x1=getX(0x548e0);longWord();break;
    case 0x54945: fractional(r.b,r.x1,r.y0,true,true);r.x0=transfer(r.a);break;
    case 0x54946: fractional(r.b,r.x1,r.x0,true);break;
    case 0x54947: compare(r.a,r.b);break;
    case 0x54948: if(less(sr))r.a=r.b;break;
    case 0x5494a: put(Space::x,0x548d4,transfer(r.a));longWord();break;
    case governorQualityCall: pushNested(governorQualityEntry,2,4);break;
    case governorQualityEntry: r.b=aligned(getX(0x54a2f));longWord();break;
    case 0x54a37: test(r.b);break;
    case 0x54a38: if(!(sr&4u))r.a=r.b;break;
    case 0x54a39: r.x0=getX(0x54a2d);longWord();break;
    case 0x54a3b: compare(r.a,aligned(r.x0));put(Space::x,0x54a2c,transfer(r.a));longWord();break;
    case 0x54a3d: jumpConditional(sr&4u,0x101);break;
    case governorQualitySelectors: r.r[0]=0x54a7b;longWord();break;
    case 0x54a46: r.r[0]=0x54a8f;longWord();break;
    case 0x54a4d: r.r[0]=0x54aa6;longWord();break;
    case 0x54a40: case 0x54a48: case 0x54a4f: pushNested(governorQualityScan,1,4);break;
    case 0x54a41: case 0x54a49: case 0x54a50: r.x0=getX(0x54a2e);longWord();break;
    case 0x54a43: put(Space::x,0x54a7a,r.x0);longWord();break;
    case 0x54a4b: put(Space::x,0x54a8e,r.x0);longWord();break;
    case 0x54a52: put(Space::x,0x54aa5,r.x0);longWord();break;
    case 0x54a45: pushNested(governorQualityTarget,1,4);break;
    case 0x54a54: r.x0=getX(0x54a2c);longWord();break;
    case 0x54a56: put(Space::x,0x54a2d,r.x0);longWord();break;
    case 0x54a58: accumulatorReturn();break;
    case governorQualityScan: r.n[0]=3;break;
    case 0x54a5a: r.b=aligned(getX(0x54a2c));longWord();break;
    case 0x54a5c: r.x0=getX(0x54a2d);longWord();break;
    case 0x54a5e: compare(r.b,aligned(r.x0));put(Space::x,0x54a2e,raw(r.r[0]));longWord();break;
    case 0x54a60: r.x0=takeQualityWord();break;
    case 0x54a61: case 0x54a66: compare(r.b,aligned(r.x0));break;
    case 0x54a62: jumpConditional(!greater(),0x101);break;
    case 0x54a63: r.a=aligned(takeQualityWord());break;
    case 0x54a64: r.r[5]=bits(takeQualityWord());break;
    case 0x54a65: r.x0=takeQualityWord();break;
    case 0x54a67: jumpConditional(greater(),0x54a63);break;
    case 0x54a68: moveQualityCursor(-1);break;
    case 0x54a69: put(Space::x,0x54a2e,raw(r.r[0]));longWord();break;
    case 0x54a6b:
        if(r.r[5]!=0x101)return Status::unsupportedSelector;
        next.pc=r.r[5];cycles=3;break;
    case governorQualityTarget: r.a=aligned(getX(0x54a2c));longWord();break;
    case 0x54b20: r.x0=0x100000;break;
    case 0x54b21: subtract(r.a,aligned(r.x0));r.b=aligned(getY(0x2a));break;
    case 0x54b22: if(less(sr))r.a=0;break;
    case 0x54b23: shiftLeft(r.a,2);break;
    case 0x54b24: shiftLeft(r.b,1);break;
    case 0x54b25: r.x0=0xc0;longWord();break;
    case 0x54b27: r.y0=transfer(r.a);r.a=aligned(r.x0);break;
    case 0x54b28: fractional(r.a,r.y0,r.x0,true,true);r.x1=0x600;longWord();break;
    case 0x54b2a: {
        fractional(r.a,r.x1,r.y0,true);
        const auto rounded=dsp::roundShiftEvenClampI64x2<24,24>({r.a,0})[0];
        r.a=aligned(Word(rounded));
        sr=dsp::detail::accumulator56Flags(sr,raw56(r.a),false,false,false).status;
        r.x0=transfer(r.b);break;
    }
    case 0x54b2b: compare(r.a,aligned(r.x0));r.b=aligned(getX(0x54144));longWord();break;
    case 0x54b2d: if(less(sr))r.a=aligned(r.x0);break;
    case 0x54b2e: test(r.b);break;
    case 0x54b2f: if(!(sr&4u))r.a=aligned(r.x1);break;
    case 0x54b30: break;
    case 0x54b31: put(Space::x,0x5413b,transfer(r.a));longWord();break;
    case 0x54b33: accumulatorReturn();break;
    case governorQualityReturn: next.pc=0x549a6;cycles=4;break;
    case 0x549a6: r.y0=getX(0x548ce);longWord();break;
    case 0x549a8: r.x0=8;longWord();break;
    case 0x549aa: r.a=aligned(0x548e1);longWord();break;
    case 0x549ac: fractional(r.a,r.y0,r.x0,true);break;
    case 0x549ad: pushNested(lfoCurveEntry,1,3);break;
    case governorCurveReturn: put(Space::x,0x548d6,transfer(r.a));longWord();break;
    case 0x549b0: r.b=aligned(getX(0x548d8));longWord();break;
    case 0x549b2: test(r.b);r.a=aligned(getX(0x548d0));longWord();break;
    case 0x549b4:
        if(greater())return Status::unsupportedSelector;
        next.pc=0x549bf;cycles=4;break;
    case 0x549bf: r.b=aligned(getX(0x548cf));longWord();break;
    case 0x549c1: r.a=0;sr=(sr&~0x2au)|0x14u;r.x0=0x3c0000;break;
    case 0x549c2: compare(r.b,aligned(r.x0));break;
    case 0x549c3:
        if(!less(sr))return Status::unsupportedSelector;
        longWord();cycles=4;break;
    case 0x549c5: case 0x549ce: r.a=aligned(getX(0x5413c));longWord();break;
    case 0x549c7: r.x0=0x10000;break;
    case 0x549c8: compare(r.a<0?-r.a:r.a,aligned(r.x0));break;
    case 0x549c9: if(greater())r.a=dsp::detail::floorShiftI64<1>(r.a);break;
    case 0x549ca: jumpConditional(greater(),0x549c7);break;
    case 0x549cb: case 0x549d9: case 0x549e0: break;
    case 0x549cc: case 0x549da: put(Space::x,0x5413c,transfer(r.a));longWord();break;
    case 0x549d0: r.b=aligned(getX(0x548ce));longWord();break;
    case 0x549d2: r.x1=0x700000;break;
    case 0x549d3: compare(r.b,aligned(r.x1));r.x0=-0x800000;break;
    case 0x549d4: if(greater())r.a=aligned(r.x0);break;
    case 0x549d5: r.b=aligned(getX(0x54144));longWord();break;
    case 0x549d7: test(r.b);r.x0=-0x800000;break;
    case 0x549d8: if(!(sr&4u))r.a=aligned(r.x0);break;
    case 0x549dc: compare(r.a,aligned(r.x0));r.b=aligned(getX(0x548d6));longWord();break;
    case 0x549de: r.x1=0x400000;break;
    case 0x549df: if(sr&4u)r.b=aligned(r.x1);break;
    case 0x549e1: put(Space::x,0x548d6,transfer(r.b));longWord();break;
    case 0x549e3: r.x0=0;break;
    case 0x549e4: put(Space::x,0x548da,r.x0);longWord();break;
    case 0x549e6: accumulatorReturn();break;
    case frameQualityFinish: pushNested(0x54ae2,2,4);break;
    case 0x54ae2: r.a=aligned(getX(0x54144));longWord();break;
    case 0x54ae4: test(r.a);break;
    case 0x54ae5:
        if(!(sr&4u))return Status::unsupportedSelector;
        next.pc=0x101;cycles=4;break;
    case 0x5414b: accumulatorReturn();break;
    case frameQualityFinishReturn: next.pc=frameVoiceEntry;cycles=4;break;
    case frameVoiceEntry: r.r[1]=0;break;
    case 0xde1:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,0xde2);
        next.pc=0x102;cycles=3;break;
    case 0xde2: test(r.a);break;
    case 0xde3: jumpConditional(sr&4u,0xe02);break;
    case 0xde4: r.a=aligned(readProgramCell(3));cycles=2;break;
    case 0xde5: r.x0=0x70000;break;
    case 0xde6: compare(r.a,aligned(r.x0));r.x1=0x50000;break;
    case 0xde7: jumpConditional(!less(sr),0xde1);break;
    case 0xde8: compare(r.a,aligned(r.x1));break;
    case 0xde9: longWord();jumpConditional(!(sr&4u),scheduleOtherProgram);break;
    case 0xdeb: r.b=aligned(readProgramCell(0x11));cycles=2;break;
    case 0xdec: test(r.b);break;
    case 0xded: longWord();jumpConditional(sr&4u,scheduleEmptyProgram);break;
    case 0xdef: r.x0=getX(0x54132);longWord();break;
    case 0xdf1: r.a=aligned(getX(0x545fb));longWord();break;
    case 0xdf3: compare(r.a,aligned(r.x0));break;
    case 0xdf4: jumpConditional(sr&4u,0xde1);break;
    case 0xdf5:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,0xdf7);
        next.pc=scheduleWorkEntry;cycles=4;break;
    case 0xe02: next.pc=scheduleCacheEntry;cycles=4;break;
    case scheduleOtherProgram:
        r.a=aligned(readProgramCell(3));
        if(r.a!=aligned(0x20000))return Status::unsupportedSelector;
        cycles=2;break;
    case 0x54154: r.x0=0x60000;break;
    case 0x54155: compare(r.a,aligned(r.x0));r.x0=0x40000;break;
    case 0x54156: jumpConditional(sr&4u,0x54173);break;
    case 0x54157: compare(r.a,aligned(r.x0));r.x0=0x30000;break;
    case 0x54158: longWord();jumpConditional(sr&4u,0xdeb);cycles=5;break;
    case 0x5415a: compare(r.a,aligned(r.x0));r.x0=0x10000;break;
    case 0x5415b: jumpConditional(sr&4u,0x54185);break;
    case 0x5415c: compare(r.a,aligned(r.x0));break;
    case 0x5415d: jumpConditional(sr&4u,0x54198);break;
    case 0x5415e: next.pc=0xdeb;cycles=4;break;
    case scheduleCacheEntry:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,cacheReturn);
        next.pc=cacheService;cycles=4;break;
    case cacheService: pushNested(cacheAge,1,4);break;
    case cacheAge: r.a=aligned(getY(0x5fbd1));longWord();break;
    case 0x5fbd4: subtract(r.a,unit);break;
    case 0x5fbd5: r.x0=24;longWord();break;
    case 0x5fbd7: putY(0x5fbd1,transfer(r.a));longWord();break;
    case 0x5fbd9:
        if(!greater())return Status::unsupportedSelector;
        next.pc=0x101;cycles=4;break;
    case cacheAgeReturn: pushNested(governorMeterEntry,2,4);break;
    case cacheMeterReturn: r.x0=0x700000;break;
    case 0x5fbaf: compare(r.a,aligned(r.x0));break;
    case 0x5fbb0: jumpConditional(greater(),0x101);break;
    case 0x5fbb1: r.a=aligned(getY(0x5fba9));longWord();break;
    case 0x5fbb3: test(r.a);r.b=aligned(getY(0x5fba8));longWord();break;
    case 0x5fbb5:
        if(!(sr&4u))return Status::unsupportedSelector;
        next.pc=0x101;cycles=4;break;
    case cacheReturn:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,bufferReturn);
        next.pc=bufferService;cycles=4;break;
    case bufferService: r.a=aligned(getX(0x55248));longWord();break;
    case 0x5cc44: r.x0=0x400000;break;
    case 0x5cc45: compare(r.a,aligned(r.x0));r.r[1]=bits(getX(0x5cc3e));longWord();break;
    case 0x5cc47: jumpConditional(!less(sr),0x101);break;
    case 0x5cc48: pushNested(0x113,1,3);break;
    case bufferSelected: r.a=aligned(raw(r.r[1]));break;
    case 0x5cc4a: test(r.a);break;
    case 0x5cc4b: r.y1=readProgramCell(6);cycles=2;break;
    case 0x5cc4c: if(!(sr&4u))r.a=aligned(r.y1);break;
    case 0x5cc4d: break;
    case 0x5cc4e: put(Space::x,0x5cc3f,transfer(r.a));longWord();break;
    case 0x5cc50: r.x0=0;break;
    case 0x5cc51: putY(0x34,r.x0);cycles=2;break;
    case 0x5cc52: putY(0x35,r.x0);cycles=2;break;
    case 0x5cc53: r.r[1]=0;break;
    case 0x5cc54: pushNested(0x102,1,3);break;
    case bufferScanned: test(r.a);r.x1=getY(0x35);break;
    case 0x5cc56: jumpConditional(sr&4u,0x5cc5f);break;
    case 0x5cc57: r.b=aligned(readProgramCell(6));cycles=2;break;
    case 0x5cc58: compare(r.b,aligned(r.x1));break;
    case 0x5cc59: jumpConditional(!greater(),0x5cc54);break;
    case 0x5cc5a: putY(0x35,transfer(r.b));cycles=2;break;
    case 0x5cc5b: r.x0=getX(0x54132);longWord();break;
    case 0x5cc5d: putY(0x34,r.x0);cycles=2;break;
    case 0x5cc5e: next.pc=0x5cc54;cycles=4;break;
    case 0x5cc5f: r.a=aligned(getX(0x5cc3f));longWord();break;
    case 0x5cc61: test(r.a);r.x0=3;longWord();break;
    case 0x5cc63: add(r.a,aligned(r.x0));break;
    case 0x5cc64: r.x0=getY(0x35);break;
    case 0x5cc65: compare(r.a,aligned(r.x0));break;
    case 0x5cc66:
        if(less(sr))return Status::unsupportedSelector;
        next.pc=0x101;cycles=4;break;
    case bufferReturn: next.pc=retainedProgramEntry;cycles=4;break;
    case retainedProgramEntry: r.a=aligned(getX(0x545fb));longWord();break;
    case 0x54600: r.x0=0;break;
    case 0x54601: test(r.a);put(Space::x,0x545fc,r.x0);longWord();break;
    case 0x54603: longWord();jumpConditional(less(sr),outputPrepare);break;
    case 0x54605: test(r.a);r.x0=getX(0x54131);longWord();break;
    case 0x54607: if(sr&4u)r.a=aligned(r.x0);break;
    case 0x54608: break;
    case 0x54609: put(Space::x,0x545fb,transfer(r.a));longWord();break;
    case 0x5460b: longWord();jumpConditional(sr&4u,outputPrepare);break;
    case 0x5460d: r.r[1]=bits(transfer(r.a));break;
    case 0x5460e:
        if(stack.size>=63)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,retainedContextReturn);
        next.pc=scheduleWorkEntry;cycles=4;break;
    case globalArpeggiatorEntry: r.r[1]=0;break;
    case 0x560a7: pushNested(0x102,1,3);break;
    case 0x560a8: test(r.a);break;
    case 0x560a9: jumpConditional(sr&4u,0x101);break;
    case 0x560aa: r.a=aligned(readProgramCell(3));cycles=2;break;
    case 0x560ab: r.x0=0x50000;break;
    case 0x560ac: compare(r.a,aligned(r.x0));put(Space::x,0x54138,raw(r.r[1]));longWord();break;
    case 0x560ae: jumpConditional(greater(),0x560a7);break;
    case 0x560af: r.a=aligned(readProgramCell(2));cycles=2;break;
    case 0x560b0: compare(r.a,aligned(0x100000));longWord();cycles=2;break;
    case 0x560b2: jumpConditional(less(sr),0x560a7);break;
    case 0x560b3: r.y1=getY(0x53eb7);longWord();break;
    case 0x560b5: r.y0=getY(0x53eb8);longWord();break;
    case 0x560b7: r.x1=getY(0x53ec0);longWord();break;
    case 0x560b9: putY(0x35,r.y1);cycles=2;break;
    case 0x560ba: putY(0x36,r.y0);cycles=2;break;
    case 0x560bb: putY(0x37,r.x1);cycles=2;break;
    case 0x560bc: r.a=aligned(getY(0x53eba));longWord();break;
    case 0x560be: test(r.a);break;
    case 0x560bf: jumpConditional(!(sr&4u),0x560cd);break;
    case 0x560c0: r.a=aligned(readProgramCell(3));cycles=2;break;
    case 0x560c1: r.x0=0x40000;break;
    case 0x560c2: compare(r.a,aligned(r.x0));break;
    case 0x560c3: jumpConditional(greater(),0x560cd);break;
    case 0x560c4: r.b=aligned(readProgramCell(0x3c));cycles=2;break;
    case 0x560c5: r.a=aligned(readProgramCell(0x3a));cycles=2;break;
    case 0x560c6: r.a=lowInto(r.a,readProgramCell(0x3b));cycles=2;break;
    case 0x560c7: putY(0x37,transfer(r.b));cycles=2;break;
    case 0x560c8: shiftRight(r.b,24);break;
    case 0x560c9: add(r.a,r.b);break;
    case 0x560ca: break;
    case 0x560cb: putY(0x35,transfer(r.a));cycles=2;break;
    case 0x560cc: putY(0x36,raw(r.a));cycles=2;break;
    case 0x560cd: pushNested(arpeggiatorPartEntry,1,3);break;
    case arpeggiatorPartEntry: r.r[1]=bits(readProgramCell(0x3e));longWord();break;
    case 0x259: pushNested(0x1d6,1,3);break;
    case 0x25a: put(Space::x,0,raw(r.r[1]));cycles=2;break;
    case 0x25b: putY(0,raw(r.r[4]));cycles=2;break;
    case 0x25c: accumulatorReturn();break;
    case 0x1d6: r.n[4]=0x169;longWord();break;
    case 0x1d8: r.r[4]=r.r[1];break;
    case 0x1d9: r.b=aligned(raw(r.r[1]));break;
    case 0x1da: compare(r.b,aligned(0x4000));longWord();cycles=2;break;
    case 0x1dc: {
        const auto advanced=dsp::advanceDsp56300Address24(r.r[4],raw(r.n[4]),r.m[4],dsp::AddressDirection::add);
        if(!advanced)return Status::invalidContext;
        r.r[4]=*advanced;break;
    }
    case 0x1dd: if(less(sr))r.r[4]=r.r[1];break;
    case 0x1de: accumulatorReturn();break;
    case arpeggiatorPartReturn: r.a=aligned(readProgramCell(0x95));longWord();break;
    case 0x560d0: test(r.a);r.n[1]=0xa1;break;
    case 0x560d1: put(Space::x,0,raw(r.r[1]));cycles=2;break;
    case 0x560d2: putY(0,raw(r.r[4]));cycles=2;break;
    case 0x560d3:
        if(sr&4u){next.pc=0x560d5;cycles=4;}
        else pushNested(arpeggiatorService,2,4);
        break;
    case 0x560d5: r.r[1]=bits(getX(0x54138));longWord();break;
    case 0x560d7: next.pc=0x560a7;cycles=4;break;
    case 0x102: r.b=aligned(raw(r.r[1]));break;
    case 0x103: test(r.b);r.x0=getX(0x54131);longWord();break;
    case 0x105: r.a=aligned(readProgramCell(1));longWord();break;
    case 0x107: if(sr&4u)r.a=aligned(r.x0);break;
    case 0x108: test(r.a);r.x1=getX(0x54133);longWord();break;
    case 0x10a: jumpConditional(sr&4u,0x101);break;
    case 0x10b: put(Space::x,0x54132,transfer(r.a));longWord();break;
    case 0x10d: compare(r.a,aligned(r.x1));r.x0=0x1f38;longWord();break;
    case 0x10f: if(sr&4u)r.a=aligned(r.x0);break;
    case 0x110: break;
    case 0x111: r.r[1]=bits(transfer(r.a));break;
    case 0x112: accumulatorReturn();break;
    case 0x560d8: r.r[1]=bits(getY(0x48468));longWord();break;
    case 0x560da: pushNested(0x24c,1,3);break;
    case 0x560db: r.a=aligned(raw(r.r[1]));break;
    case 0x560dc: test(r.a);break;
    case 0x560dd: jumpConditional(sr&4u,0x101);break;
    case 0x560de: r.a=aligned(readProgramCell(3));cycles=2;break;
    case 0x560df: r.x0=0x60000;break;
    case 0x560e0: compare(r.a,aligned(r.x0));r.x0=0x80000;break;
    case 0x560e1: jumpConditional(less(sr),0x101);break;
    case 0x560e2: compare(r.a,aligned(r.x0));break;
    case 0x560e3: jumpConditional(!less(sr),0x101);break;
    case 0x560e4: r.x0=getX(0x54132);longWord();break;
    case 0x560e6: r.a=aligned(getX(0x545fb));longWord();break;
    case 0x560e8: compare(r.a,aligned(r.x0));break;
    case 0x560e9: jumpConditional(sr&4u,0x101);break;
    case 0x560ea: return Status::unsupportedSelector; // Timed P5430B graph selection still needs admission.
    case entry:
        if (stack.size > 61 || next.outerStatus || next.tempoStatus || next.nestedCount) return Status::invalidContext;
        next.outerStatus = sr;
        push(stack, clockTerminal);
        next.pc = 0x53105; cycles = 4;
        break;
    case 0x53105:
        if (stack.size >= 63 || stack.top[0] != 0x53844 || next.tempoStatus) return Status::invalidContext;
        next.tempoStatus = sr;
        push(stack, terminal);
        next.pc = 0x53ed0; cycles = 4;
        break;
    case pulseEntry:
        if (stack.size >= 63 || stack.top[0] != 0x53844 || next.tempoStatus) return Status::invalidContext;
        next.tempoStatus = sr;
        push(stack, pulseTerminal);
        next.pc = 0x5319c; cycles = 4;
        break;
    case 0x5319c: r.a = aligned(getY(0x53eb7)); longWord(); break;
    case 0x5319e: r.a = lowInto(r.a, getY(0x53eb8)); longWord(); break;
    case 0x531a0: r.y0 = getY(0x53ec0); longWord(); break;
    case 0x531a2: r.x0 = getY(0x5586b); longWord(); break;
    case 0x531a4:
        apply(r.b, dsp::multiplyDsp56300Fractional24({raw56(r.b), sr}, r.y0, r.x0, false));
        break;
    case 0x531a5: shiftRight(r.b, 7); break;
    case 0x531a6: add(r.a, r.b); break;
    case 0x531a7: r.b = aligned(getY(0x48574)); longWord(); break;
    case 0x531a9: {
        constexpr auto phaseBit = std::uint64_t{1} << 46;
        sr = (sr & ~1u) | unsigned(bool(raw56(r.a) & phaseBit));
        r.a = wrap(I(raw56(r.a) & ~phaseBit));
        cycles = 2;
        break;
    }
    case 0x531aa: shiftLeft(r.a, 1); break;
    case 0x531ab: r.x0 = getY(0x16); break;
    case 0x531ac: subtract(r.b, aligned(r.x0)); break;
    case 0x531ad: compare(r.a, r.b); break;
    case 0x531ae: if (less(sr)) r.b = r.a; break;
    case 0x531af:
    case 0x531b0: if (!less(sr)) r.b = wrap(r.b + aligned(r.x0)); break;
    case 0x531b1: compare(r.a, r.b); break;
    case 0x531b2: if (!less(sr)) r.b = r.a; break;
    case 0x531b3: r.a = aligned(r.x0); break;
    case 0x531b4: if (less(sr)) r.b = wrap(r.b - aligned(r.x0)); break;
    case 0x531b5: if (less(sr)) r.a = 0; break;
    case 0x531b6: putY(0x48574, transfer(r.b)); longWord(); break;
    case 0x531b8: put(Space::x, 0xb54, transfer(r.a)); longWord(); break;
    case 0x531ba: accumulatorReturn(); break;
    case pulseTerminal: pushClockCall(secondaryPhaseEntry); break;
    case 0x5310d: pushClockCall(0x531bb); break;
    case 0x5310f: pushClockCall(0x5317b); break;
    case 0x53111: r.a=aligned(getY(0x4a)); longWord(); break;
    case 0x53113: r.b=aligned(getY(0x4b)); longWord(); break;
    case 0x53115: add(r.a,r.b); break;
    case 0x53116: r.b=half(r.b); add(r.b,r.a); break;
    case 0x53117: putY(0x4a,high(r.a)); longWord(); break;
    case 0x53119: putY(0x4b,high(r.b)); longWord(); break;
    case 0x5311b: accumulatorReturn(); break;
    case secondaryPhaseEntry: loadSecondaryPhase(); longWord(); cycles=2; break;
    case 0x53143: add(r.b,r.a); r.a=aligned(getX(0x53eba)); longWord(); break;
    case 0x53145: jumpConditional(!(sr&4u),0x53148); break;
    case 0x53146: test(r.a); break;
    case 0x53147: jumpConditional(sr&4u,0x101); break;
    case 0x53148: test(r.a); r.x0=-0x10000; break;
    case 0x53149: loadSecondaryPhase(); longWord(); cycles=2; break;
    case 0x5314b: if(less(sr))r.b=aligned(r.x0); break;
    case 0x5314c: break;
    case 0x5314d: putY(0xb57,transfer(r.b)); longWord(); break;
    case 0x5314f: jumpConditional(less(sr),0x101); break;
    case 0x53150: test(r.b); break;
    case 0x53151: if(greater())r.b=0; break;
    case 0x53152: if(greater())r.a=0; break;
    case 0x53153: compare(r.b,aligned(r.x0)); r.x0=-0x20000; break;
    case 0x53154: if(sr&4u)r.b=aligned(r.x0); break;
    case 0x53155: break;
    case 0x53156: test(r.b); storeSecondaryPhase(); longWord(); cycles=2; break;
    case 0x53158: jumpConditional(sr&4u,0x101); break;
    case 0x53159: r.a=aligned(getY(0x53eb7)); longWord(); break;
    case 0x5315b: r.a=lowInto(r.a,getY(0x53eb8)); longWord(); break;
    case 0x5315d: r.y0=getY(0x53ec0); longWord(); break;
    case 0x5315f: r.x0=getY(0x5586b); longWord(); break;
    case 0x53161:
        apply(r.b,dsp::multiplyDsp56300Fractional24({raw56(r.b),sr},r.y0,r.x0,false));
        break;
    case 0x53162: shiftRight(r.b,7); break;
    case 0x53163: add(r.a,r.b); break;
    case 0x53164: r.x0=0xaaaab; longWord(); break;
    case 0x53166: r.y1=transfer(r.a); break;
    case 0x53167: phaseProduct(r.x0,r.y1,0); r.x1=7; longWord(); break;
    case 0x53169: break;
    case 0x5316a: r.y1=raw(r.a); break;
    case 0x5316b: r.a=lowInto(r.a,0); break;
    case 0x5316c: {
        const auto value=Word(bits(high(r.a))&bits(r.x1));
        setHigh(r.a,value); logicalFlags(value);
        break;
    }
    case 0x5316d: loadSecondaryPhase(); longWord(); cycles=2; break;
    case 0x5316f: if(sr&4u)r.b=wrap(-r.b); break;
    case 0x53170: if(sr&4u)r.a=r.b; break;
    case 0x53171: r.x0=12; longWord(); break;
    case 0x53173: storeSecondaryPhase(); longWord(); cycles=2; break;
    case 0x53175: phaseProduct(r.x0,bits(r.y1),0); break;
    case 0x53176: shiftLeft(r.a,0); break;
    case 0x53177: break;
    case 0x53178: putY(0x48573,transfer(r.a)); longWord(); break;
    case secondaryPhaseEnd: accumulatorReturn(); break;
    case 0x5317b: r.a=aligned(getY(0x53eb2)); longWord(); break;
    case 0x5317d: compare(r.a,aligned(0x20000)); longWord(); cycles=2; break;
    case 0x5317f: jumpConditional(!(sr&4u),0x101); break;
    case 0x53180: r.a=aligned(getX(0xb54)); longWord(); break;
    case 0x53182: test(r.a); break;
    case 0x53183: jumpConditional(sr&4u,0x101); break;
    case 0x53184: r.a=0; sr=(sr&~0x2au)|0x14u; break;
    case 0x53185: r.a=lowInto(r.a,getY(0xb56)); longWord(); break;
    case 0x53187: shiftLeft(r.a,1); break;
    case 0x53188: r.a=lowInto(r.a,0); break;
    case 0x53189: test(r.a); break;
    case 0x5318a: jumpConditional(!(sr&4u),0x101); break;
    case 0x5318b: r.a=aligned(getX(0x480c9)); longWord(); break;
    case 0x5318d: shiftLeft(r.a,4); break;
    case 0x5318e: add(r.a,aligned(0xf0000)); longWord(); break;
    case 0x53190: break;
    case 0x53191: r.y0=transfer(r.a); break;
    case 0x53192:
    case 0x53195:
    case 0x53198: pushTransmit(); break;
    case 0x53194: r.y0=-0x80000; break;
    case 0x53197: r.y0=0; break;
    case 0x5319a: next.pc=0x523b9; cycles=4; break;
    case 0x531bb: r.y1=getY(0x53eb7); longWord(); break;
    case 0x531bd: r.y0=getY(0x53eb8); longWord(); break;
    case 0x531bf: r.x1=0x55555; longWord(); break;
    case 0x531c1: r.x0=0x555555; longWord(); break;
    case 0x531c3: phaseProduct(bits(r.x0),bits(r.y0),0); break;
    case 0x531c4: phaseProduct(r.x1,bits(r.y0),dsp::detail::floorShiftI64<24>(r.a)); break;
    case 0x531c5: phaseProduct(r.y1,bits(r.x0),r.a); break;
    case 0x531c6: phaseProduct(r.x1,r.y1,dsp::detail::floorShiftI64<24>(r.a)); break;
    case 0x531c7: {
        const auto before=bits(high(r.a));
        const auto shifted=raw(2u*before);
        setHigh(r.a,shifted); logicalFlags(shifted);
        sr=(sr&~1u)|(before>>23);
        break;
    }
    case 0x531c8: shiftRight(r.a,1); break;
    case 0x531c9: r.b=aligned(0x140000); break;
    case 0x531ca: r.x0=0xc0000; break;
    case 0x531cb: sr=(sr&~1u)|(bits(high(r.a))&1u); cycles=2; break;
    case 0x531cc: if(sr&1u)r.b=aligned(r.x0); break;
    case 0x531cd: sr=(sr&~1u)|((bits(high(r.a))>>1)&1u); cycles=2; break;
    case 0x531ce: if(sr&1u)r.b=aligned(r.x0); break;
    case 0x531cf: r.a=aligned(raw(r.a)); break;
    case 0x531d0: compare(r.a,r.b); break;
    case 0x531d1: if(less(sr))r.a=r.b; break;
    case 0x531d2: if(!less(sr))r.a=0; break;
    case 0x531d3: r.b=aligned(getX(0x48572)); longWord(); break;
    case 0x531d5: put(Space::x,0x48572,transfer(r.a)); compare(r.a,r.b); longWord(); break;
    case 0x531d7: jumpConditional(sr&4u,0x101); break;
    case 0x531d8: r.a=aligned(0x10000); break;
    case 0x531d9: if(less(sr))r.a=0; break;
    case 0x531da: r.y0=-0xb0000; break;
    case 0x531db: r.y1=transfer(r.a); break;
    case 0x531dc:
    case 0x531df:
    case 0x531e6: pushTransmit(); break;
    case 0x531de: r.y0=r.y1; break;
    case 0x531e1: r.a=aligned(r.y1); break;
    case 0x531e2: test(r.a); r.y0=getY(0x56188); longWord(); break;
    case 0x531e4:
        if(sr&4u){next.pc=0x531e6;cycles=4;}
        else pushNested(0x56189,2,4);
        break;
    case 0x531e8: accumulatorReturn(); break;
    case 0x56189: r.r[1]=bits(getY(0x48468)); longWord(); break;
    case 0x5618b: pushNested(0x24c,1,3); break;
    case 0x5618c: r.a=aligned(raw(r.r[1])); break;
    case 0x5618d: test(r.a); break;
    case 0x5618e: jumpConditional(sr&4u,0x101); break;
    case 0x5618f: r.a=aligned(readProgramCell(3)); cycles=2; break;
    case 0x56190: r.x0=0x60000; break;
    case 0x56191: compare(r.a,aligned(r.x0)); break;
    case 0x56192: jumpConditional(less(sr),0x56197); break;
    case 0x56193: return Status::unsupportedSelector; // Live P5430B loader has a separate owner.
    case 0x56197: r.x0=readProgramCell(9); cycles=2; break;
    case 0x56198: r.b=aligned(r.x0); put(Space::x,0x56187,r.x0); longWord(); break;
    case 0x5619a: r.a=0; sr=(sr&~0x2au)|0x14u; r.x1=0x1c0000; break;
    case 0x5619b: compare(r.b,aligned(r.x1)); r.x0=0x10000; break;
    case 0x5619c:
    case 0x5619f:
    case 0x561a2:
    case 0x561a5: if(less(sr))r.a=aligned(r.x0); break;
    case 0x5619d: r.x1=0x170000; break;
    case 0x5619e: compare(r.b,aligned(r.x1)); r.x0=0x20000; break;
    case 0x561a0: r.x1=0x120000; break;
    case 0x561a1: compare(r.b,aligned(r.x1)); r.x0=0x30000; break;
    case 0x561a3: r.x1=0xe0000; break;
    case 0x561a4: compare(r.b,aligned(r.x1)); r.x0=0x40000; break;
    case 0x561a6: break;
    case 0x561a7: r.y0=transfer(r.a); put(Space::x,0x56188,r.y0); longWord(); break;
    case 0x561a9: accumulatorReturn(); break;
    case 0x24c: r.a=aligned(readProgramCell(0x126)); longWord(); break;
    case 0x24e: break;
    case 0x24f: test(r.a); r.r[1]=bits(transfer(r.a)); break;
    case 0x250: jumpConditional(sr&4u,0x101); break;
    case 0x251: pushNested(0x113,1,3); break;
    case 0x252: r.x0=readProgramCell(2); longWord(); break;
    case 0x254: put(Space::x,0x54136,r.x0); longWord(); break;
    case 0x256: accumulatorReturn(); break;
    case 0x113: r.a=aligned(raw(r.r[1])); break;
    case 0x114: r.x0=0x1f38; longWord(); break;
    case 0x116: compare(r.a,aligned(r.x0)); r.x1=getX(0x54133); longWord(); break;
    case 0x118: jumpConditional(sr&4u,0x11e); break;
    case 0x119: put(Space::x,0x54132,raw(r.r[1])); longWord(); break;
    case 0x11b: compare(r.a,aligned(r.x1)); r.r[2]=bits(r.x0); break;
    case 0x11c: if(sr&4u)r.r[1]=r.r[2]; break;
    case 0x11e: put(Space::x,0x54132,r.x1); longWord(); break;
    case 0x11d:
    case 0x120: accumulatorReturn(); break;
    case transmitEntry: case 0x523ba: case 0x523bc: case 0x523bd:
    case 0x523be: case 0x523bf: case 0x523c0: case 0x523c1: case transmitReturn: {
        const auto storeX=[&](unsigned address,Word word){put(Space::x,address,word);};
        const auto status=retireTransmit(current.pc,next,cycles,getX,storeX,accumulatorReturn);
        if(status!=Status::applied)return status;
        break;
    }
    case 0x53ed0: r.a = aligned(getY(0x53eb7)); longWord(); break;
    case 0x53ed2: r.a = lowInto(r.a, getY(0x53eb8)); longWord(); break;
    case 0x53ed4: r.b = aligned(getY(0x53eb5)); longWord(); break;
    case 0x53ed6: r.b = lowInto(r.b, getY(0x53eb6)); longWord(); break;
    case 0x53ed8: subtract(r.b, r.a); r.y1 = getY(0x53ebf); longWord(); break;
    case 0x53eda: shiftLeft(r.b, 21); break;
    case 0x53edb: compare(r.b, aligned(r.y1)); break;
    case 0x53edc: if (!less(sr) && !(sr & 4u)) r.b = aligned(r.y1); break;
    case 0x53edd: add(r.b, aligned(r.y1)); break;
    case 0x53ede: if (less(sr)) r.b = 0; break;
    case 0x53edf: break;
    case 0x53ee0: putY(0x53ec0, transfer(r.b)); longWord(); break;
    case 0x53ee2: shiftRight(r.b, 24); break;
    case 0x53ee3: add(r.a, r.b); break;
    case 0x53ee4: if (sr & 0x20u) r.a = 0; break;
    case 0x53ee5: break;
    case 0x53ee6: putY(0x53eb7, transfer(r.a)); longWord(); break;
    case 0x53ee8: putY(0x53eb8, raw(r.a)); longWord(); break;
    case 0x53eea: r.a = aligned(getY(0x53eb5)); longWord(); break;
    case 0x53eec: r.a = lowInto(r.a, getY(0x53eb6)); r.b = aligned(r.y1); longWord(); break;
    case 0x53eee: shiftRight(r.b, 24); break;
    case 0x53eef: add(r.a, r.b); break;
    case 0x53ef0: if (sr & 0x20u) r.a = 0; break;
    case 0x53ef1: r.x0 = 0x10000; break;
    case 0x53ef2: putY(0x53eb5, transfer(r.a)); longWord(); break;
    case 0x53ef4: putY(0x53eb6, raw(r.a)); longWord(); break;
    case 0x53ef6: r.a = aligned(getY(0x53ebb)); longWord(); break;
    case 0x53ef8: add(r.a, unit); break;
    case 0x53ef9: compare(r.a, aligned(r.x0)); r.r[5] = bits(getY(0x53ecc)); longWord(); break;
    case 0x53efb: if (!less(sr) && !(sr & 4u)) r.a = aligned(r.x0); break;
    case 0x53efc: break;
    case 0x53efd: putY(0x53ebb, transfer(r.a)); longWord(); break;
    case 0x53eff:
        if (r.r[5] != 0x101 && r.r[5] != 0x53f00 && r.r[5] != 0x53f1a) return Status::unsupportedSelector;
        next.pc = r.r[5]; cycles = 3;
        break;
    case 0x53f00: r.x0 = 0x53f1a; longWord(); break;
    case 0x53f02: putY(0x53ecc, r.x0); longWord(); break;
    case 0x53f04: r.a = aligned(getY(0x53ec1)); longWord(); break;
    case 0x53f06: r.x1 = getY(0x53ebf); longWord(); break;
    case 0x53f08: subtract(r.a, aligned(r.x1)); r.x0 = 0x20000; break;
    case 0x53f09:
        // This difference is between two sign-extended 24-bit values.
        compare(r.a < 0 ? -r.a : r.a, aligned(r.x0));
        break;
    case 0x53f0a:
        if (less(sr)) next.pc = 0x53f1a;
        cycles = 4;
        break;
    case 0x53f0b: r.a = 0; sr = (sr & ~0x2au) | 0x14u; r.x0 = getY(0x53ebf); longWord(); break;
    case 0x53f0d: putY(0x53ec1, r.x0); longWord(); break;
    case 0x53f0f: putY(0x53ec2, transfer(r.a)); longWord(); break;
    case 0x53f11: putY(0x53ec3, r.x0); longWord(); break;
    case 0x53f13: r.x0 = getY(0x53ebd); longWord(); break;
    case 0x53f15: putY(0x53ec4, r.x0); longWord(); break;
    case 0x53f17: putY(0x46d93, r.x0); longWord(); break;
    case 0x53f1a: r.y0 = 0x8000; longWord(); break;
    case 0x53f1c: r.x0 = getY(0x53ec3); longWord(); break;
    case 0x53f1e: r.b = aligned(r.x0); break;
    case 0x53f1f: multiplyAdd(r.b, true); r.x0 = getY(0x53ebf); longWord(); break;
    case 0x53f21: multiplyAdd(r.b, false); r.x0 = getY(0x53ec1); longWord(); break;
    case 0x53f23: r.a = aligned(r.x0); break;
    case 0x53f24: r.a = lowInto(r.a, getY(0x53ec2)); longWord(); break;
    case 0x53f26: multiplyAdd(r.a, true); r.x0 = transfer(r.b); break;
    case 0x53f27: multiplyAdd(r.a, false); putY(0x53ec3, transfer(r.b)); longWord(); break;
    case 0x53f29: break;
    case 0x53f2a: putY(0x53ec1, transfer(r.a)); longWord(); break;
    case 0x53f2c: putY(0x53ec2, raw(r.a)); longWord(); break;
    case 0x53f2e: r.y0 = transfer(r.a); break;
    case 0x53f2f: r.a = aligned(getY(0x16)); break;
    case 0x53f30: shiftLeft(r.a, 15); break;
    case 0x53f31: sr &= ~1u; cycles = 3; break;
    case 0x53f32: {
        const auto divided = dsp::nonRestoringDivide56x24({raw56(r.a), bool(sr & 1u),
                                                          bool(sr & 2u), bool(sr & 0x40u)}, r.y0, 24);
        if (!divided) return Status::invalidContext;
        r.a = wrap(I(divided->accumulator));
        sr = (sr & ~0x43u) | (divided->carry ? 1u : 0u) | (divided->overflow ? 2u : 0u) |
             (divided->stickyOverflow ? 0x40u : 0u);
        next.pc = 0x53f34; retired = 25; cycles = 29;
        break;
    }
    case 0x53f34: break;
    case 0x53f35: putY(0x53ec4, raw(r.a)); longWord(); break;
    case 0x101:
    case 0x53f19:
    case 0x53f37: accumulatorReturn(); break;
    default: return Status::invalidContext;
    }

    if (result != Status::applied) return result;
    constexpr auto limit = std::numeric_limits<std::uint64_t>::max();
    if (next.counters.instructions > limit - retired || next.counters.cycles > limit - cycles)
        return Status::clockOverflow;
    if(storeCount==1&&!writes.stage(stores[0].first,stores[0].second))return Status::capacity;
    if(storeCount==2){
        // The long Y:X phase publication is a single retirement, including
        // when the second journal slot is unavailable.
        auto staged=writes;
        for(const auto& cell:stores)if(!staged.stage(cell.first,cell.second))return Status::capacity;
        writes=staged;
    }
    next.counters.instructions += retired;
    next.counters.cycles += cycles;
    next.counters.actualReset = false;
    current = next;
    return complete(current.pc) ? Status::complete : Status::applied;
}
} // namespace virion::ti2::canonical_tempo_frame
