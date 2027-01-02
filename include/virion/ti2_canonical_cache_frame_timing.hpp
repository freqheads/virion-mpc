#pragma once

#include "ti2_canonical_wait_epoch.hpp"
#include "ti2_canonical_cold_x_tail.hpp"
#include "ti2_wave_cache_fft.hpp"
#include <dsp_lab/runtime_accumulator_flags.hpp>

namespace virion::ti2::canonical_cache_frame_timing {

namespace fft=wave_cache::fft;
using canonical_wait_epoch::BridgeInterval;
using canonical_wait_epoch::BridgeResult;
using canonical_wait_epoch::BridgeStatus;

enum class Phase : unsigned {
    entry=0x5fca2,spectrumPrelude=0x5fcbe,spectrumClearPrelude=0x5fcc7,
    firstTransform=0x5fccc,transformPrelude=0x5fd10,transformWorkPrelude=0x5fd25,
    firstRadixPrelude=0x5fd48,firstPublished=0x5fce9
};

struct Caller {
    fft::Registers registers;
    unsigned arithmeticMode=0;
    Phase phase=Phase::entry;
    // The board has admitted the fixed body and sufficient original stack
    // space for the JSR and the nested counted loops.
    bool knownOriginalContext=false;
};

struct SpectrumLoop {
    canonical_registers::ReturnStack stack;
    canonical_cold_x_tail::Loop loop;
    unsigned status=0;
};

struct TransformEntry {
    fft::Registers registers;
    SpectrumLoop context;
    unsigned savedCallerStatus=0;
};

struct TransformWorkWords {
    TransformEntry cursor;
    dsp_lab::runtime::FixedWriteJournal<wave_cache::Word,unsigned,5> writes;
};

struct TransformCopyCursor {
    TransformEntry transform;
    unsigned pc=unsigned(Phase::transformWorkPrelude);
};

struct TransformCopySpan {
    TransformCopyCursor cursor;
    dsp_lab::runtime::FixedWriteJournal<wave_cache::Word,unsigned,256> writes;
};

struct TwiddleCursor {
    TransformCopyCursor body;
    std::array<canonical_cold_x_tail::Loop,3> outer{};
    unsigned depth=0;
};

namespace detail {
struct Duration {unsigned instructions,cycles;};

// Exact ordinary-retirement spans for the four original first-band recipes.
// The transform span includes its JSR/RTS and the two half-band copies,
// repeated endpoint, and final output cursor store. These are interpreter
// model cycles, independent of the live peripheral clock conversion.
inline constexpr std::array<Duration,4> preparation{{{184,236},{344,428},{664,812},{1304,1580}}};
inline constexpr std::array<Duration,4> publication{{{1919,2355},{4293,5075},{9595,11059},{21329,24147}}};

inline constexpr std::uint64_t rawAccumulator(wave_cache::I value)noexcept{
    return std::uint64_t(value)&0xffffffffffffffULL;
}

inline std::optional<dsp_lab::runtime::Dsp56300Accumulator56> radixDoubleSubtract(
    wave_cache::I target,wave_cache::I operand,unsigned status)noexcept{
    const auto value=fft::detail::subl(target,operand);
    auto flags=dsp_lab::runtime::testDsp56300Accumulator56({rawAccumulator(value),status});
    if(flags)flags->status=(flags->status&~3u)|(((value<0)!=(target<0))?3u:0u);
    return flags;
}
}

// The first live deadline in the qualified exponent-seven entry restart.
// This is a CPU-side stop immediately before the board's P5FCBE prelude.
// The board decides whether and how to run that prelude. No IRQ is assumed.
template<class Read>
BridgeResult stepToSpectrumPrelude(const Caller& actual,const SpectrumLoop& predecessor,
                                   const Read& read,const BridgeInterval& interval,fft::Scratch& scratch,
                                   fft::Plan& writes,SpectrumLoop& continuation) noexcept {
    namespace loop=canonical_cold_x_tail::detail;
    constexpr unsigned instructions=231,cycles=296;
    constexpr unsigned body=0x5fcbd,limit=0x5fcc0;
    constexpr std::uint64_t accumulatorMask=0xffffffffffffffULL;
    if(!actual.knownOriginalContext||actual.phase!=Phase::entry||
       !predecessor.stack.valid()||predecessor.stack.size>13||predecessor.loop.saved||
       predecessor.loop.address>0xffffffu||predecessor.loop.count>0xffffffu||
       predecessor.status!=actual.arithmeticMode||(predecessor.status&loop::loopFlags)||
       &writes==&scratch.plan)return {};
    if(!interval.interruptsComplete||interval.interruptPending||
       interval.instructionsBeforePrelude<instructions)return {BridgeStatus::eventBoundary};

    fft::FrameResult frame;
    if(fft::prepareSpectrumPrelude(read,actual.registers,actual.arithmeticMode,scratch,scratch.plan,frame)
       !=wave_cache::Status::applied)return {BridgeStatus::body};
    const auto& r=scratch.plan.registers;
    // The final fixed ASL before the loop has C=0. CLR sets U/Z and
    // clears N/E/V. The intervening MOVE instructions leave the CCR alone.
    const unsigned savedStatus=(predecessor.status&~0x3fu)|0x14u;
    const unsigned multiplyStatus=(savedStatus|loop::countedLoop)|(frame.spectrumLimited?0x40u:0u);
    const auto product=dsp_lab::runtime::multiplyDsp56300Fractional24({0,multiplyStatus},r.y0,r.x0,false);
    if(!product||product->accumulator!=(std::uint64_t(r.a)&accumulatorMask))return {BridgeStatus::body};

    auto next=predecessor;
    loop::push(next.stack,predecessor.loop.address);
    loop::push(next.stack,body);
    next.loop={limit,r.n[6]-fft::detail::firstSpectrumGroups,
               canonical_cold_x_tail::SavedLoop{savedStatus,predecessor.loop.count}};
    next.status=product->status;
    writes=scratch.plan;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,unsigned(Phase::spectrumPrelude)};
}

// The original board admits the pending ordinary operation after each live
// prelude. Continue only through the subsequent quiet interval. P5FCBE
// finishes the multiply DO and opens the clear DO. P5FCC7 finishes the clear
// DO and publishes the two spectrum cursors before the transform JSR.
template<class Read>
BridgeResult resumeSpectrum(const Caller& actual,const SpectrumLoop& predecessor,
                            const Read& read,bool ordinaryAdmitted,const BridgeInterval& interval,
                            fft::Scratch& scratch,fft::Plan& writes,SpectrumLoop& continuation) noexcept {
    namespace loop=canonical_cold_x_tail::detail;
    if(!actual.knownOriginalContext||
       (actual.phase!=Phase::spectrumPrelude&&actual.phase!=Phase::spectrumClearPrelude)||
       !predecessor.stack.valid()||predecessor.stack.size<2||predecessor.stack.size>15||
       !predecessor.loop.saved||predecessor.loop.saved->count>0xffffffu||
       predecessor.loop.saved->status>0xffffffu||predecessor.status!=actual.arithmeticMode||
       (predecessor.status&loop::loopFlags)!=loop::countedLoop||
       &writes==&scratch.plan)return {};
    constexpr unsigned multiplyStart=0x5fcbd,multiplyEnd=0x5fcc0,clear=0x5fcc7;
    const bool finishingMultiply=actual.phase==Phase::spectrumPrelude;
    const auto count=fft::detail::spectrumGroups-(finishingMultiply?fft::detail::firstSpectrumGroups:fft::detail::clearWordsAtPrelude);
    if(predecessor.stack.top[0]!=(finishingMultiply?multiplyStart:clear)||
       predecessor.loop.address!=(finishingMultiply?multiplyEnd:clear)||predecessor.loop.count!=count)return {};
    const unsigned instructions=finishingMultiply?83u:30u;
    const unsigned cycles=finishingMultiply?98u:34u;
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       interval.instructionsBeforePrelude<instructions)return {BridgeStatus::eventBoundary};

    fft::FrameResult frame;
    const auto status=finishingMultiply?
        fft::prepareSpectrumClearPrelude(read,actual.registers,actual.arithmeticMode,scratch,scratch.plan,frame):
        fft::finishSpectrumClear(read,actual.registers,actual.arithmeticMode,scratch,scratch.plan,frame);
    if(status!=wave_cache::Status::applied)return {BridgeStatus::body};

    auto next=predecessor;
    next.status=(next.status&~loop::loopFlags)|(predecessor.loop.saved->status&loop::loopFlags);
    next.loop={next.stack.top[1],predecessor.loop.saved->count,{}};
    loop::pop(next.stack);
    loop::pop(next.stack);
    if(finishingMultiply){
        // ASR of the aligned final spectrum word gives C=0. CLR sets U/Z
        // and preserves the limiter latch from the completed multiplies.
        const unsigned savedStatus=(next.status&~0x3fu)|0x14u|(frame.spectrumLimited?0x40u:0u);
        loop::push(next.stack,next.loop.address);
        loop::push(next.stack,clear);
        next.loop={clear,fft::detail::spectrumGroups-fft::detail::clearWordsAtPrelude,
                   canonical_cold_x_tail::SavedLoop{savedStatus,next.loop.count}};
        next.status=(savedStatus&~loop::loopFlags)|loop::countedLoop;
    }
    writes=scratch.plan;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,frame.nextEntry};
}

// Retire the authentic JSR at P5FCCC and the initial TFR/MOVE, SUB and
// ASL. The board may service its next prelude at P5FD10 before the first
// FFT work-word store. This span has no RAM publications.
template<class Read>
BridgeResult enterTransformForPrelude(const Caller& actual,const SpectrumLoop& predecessor,
                                      const Read& read,const BridgeInterval& interval,
                                      TransformEntry& continuation) noexcept {
    namespace flags=dsp_lab::runtime;
    namespace loop=canonical_cold_x_tail::detail;
    constexpr unsigned instructions=4,cycles=7;
    if(!actual.knownOriginalContext||actual.phase!=Phase::firstTransform||
       (actual.registers.y1!=6&&actual.registers.y1!=7)||
       !predecessor.stack.valid()||predecessor.stack.size>=15||predecessor.loop.saved||
       predecessor.loop.address>0xffffffu||predecessor.loop.count>0xffffffu||
       predecessor.status!=actual.arithmeticMode||(predecessor.status&(0x202c00u|loop::loopFlags)))return {};
    if(!interval.interruptsComplete||interval.interruptPending||interval.instructionsBeforePrelude<instructions)
        return {BridgeStatus::eventBoundary};
    const auto one=read(wave_cache::Space::y,0x16);
    if(!one||*one!=1)return {BridgeStatus::body};

    const unsigned exponent=unsigned(actual.registers.y1);
    const auto bias=flags::subtractDsp56300Accumulator56({std::uint64_t(exponent)*fft::unit,predecessor.status},3*fft::unit);
    if(!bias)return {BridgeStatus::body};
    const auto shift=flags::shiftLeftDsp56300Accumulator56({fft::unit,bias->status},exponent);
    if(!shift)return {BridgeStatus::body};

    TransformEntry next{actual.registers,predecessor,predecessor.status};
    fft::detail::prepareTransformAccumulators(next.registers,exponent);
    loop::push(next.context.stack,0x5fcce);
    next.context.status=shift->status;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,unsigned(Phase::transformPrelude)};
}

// With P5FD10 admitted by the board, publish the five work words and set
// R0/R1/N0. The next live prelude is before the modifier/DO setup at P5FD25.
template<class Read>
BridgeResult publishTransformWorkWords(const TransformEntry& actual,const Read& read,bool ordinaryAdmitted,
                                       const BridgeInterval& interval,TransformWorkWords& output) noexcept {
    namespace flags=dsp_lab::runtime;
    namespace loop=canonical_cold_x_tail::detail;
    constexpr unsigned instructions=13,cycles=29;
    const auto& context=actual.context;
    if(!context.stack.valid()||!context.stack.size||context.stack.size>15||context.stack.top[0]!=0x5fcce||
       context.loop.saved||(context.status&(0x202c00u|loop::loopFlags))||actual.savedCallerStatus>0xffffffu||
       (actual.registers.y1!=6&&actual.registers.y1!=7))return {};
    const auto exponent=unsigned(actual.registers.y1);
    const auto size=(std::uint64_t{1}<<exponent)*fft::unit;
    if(actual.registers.a!=wave_cache::I(size)||actual.registers.b!=wave_cache::I(exponent-3)*fft::unit)return {};
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       interval.instructionsBeforePrelude<instructions)return {BridgeStatus::eventBoundary};

    const auto half=flags::shiftRightDsp56300Accumulator56({size,context.status},1);
    if(!half)return {BridgeStatus::body};
    const auto last=flags::subtractDsp56300Accumulator56({size,half->status},fft::unit);
    if(!last)return {BridgeStatus::body};
    const auto quarter=flags::shiftRightDsp56300Accumulator56({half->accumulator,last->status},1);
    if(!quarter)return {BridgeStatus::body};
    const auto eighth=flags::shiftRightDsp56300Accumulator56(*quarter,1);
    if(!eighth)return {BridgeStatus::body};

    TransformWorkWords next;
    next.cursor=actual;
    bool available=true;
    fft::detail::prepareTransformWorkWords(next.cursor.registers,[&](unsigned address,wave_cache::Word value){
        const auto backing=read(wave_cache::Space::y,address);
        available=available&&backing&&wave_cache::word(*backing)&&
            next.writes.stage(wave_cache::key(wave_cache::Space::y,address),value);
    });
    if(!available)return {BridgeStatus::body};
    next.cursor.context.status=eighth->status;
    output=next;
    return {BridgeStatus::applied,instructions,cycles,unsigned(Phase::transformWorkPrelude)};
}

// Run the exponent-six/seven modifier setup and first counted copy through the
// next owner-certified deadline or the P5FD36 continuation. The two MOVE
// instructions retire separately so X1/X0 can hold a loaded pair through an
// interposed board prelude. Every successful write is staged in original
// X/Y order. No incomplete request history can advance the copy.
template<class Read>
BridgeResult advanceTransformCopy(const TransformCopyCursor& actual,const Read& read,bool ordinaryAdmitted,
                                  const BridgeInterval& interval,TransformCopySpan& output) noexcept {
    namespace loop=canonical_cold_x_tail::detail;
    constexpr unsigned from=0x400,to=0x200;
    constexpr unsigned copyLoad=0x5fd32,copyStore=0x5fd33,finalLoad=0x5fd34,finalStore=0x5fd35,done=0x5fd36;
    const auto& input=actual.transform.context;
    const auto& original=actual.transform.registers;
    if(!input.stack.valid()||!input.stack.size||input.stack.size>15||input.status>0xffffffu||
       (input.status&0x202c00u)||input.loop.address>0xffffffu||input.loop.count>0xffffffu||
       actual.transform.savedCallerStatus>0xffffffu||(original.y1!=6&&original.y1!=7)||
       actual.pc<unsigned(Phase::transformWorkPrelude)||actual.pc>=done)return {};
    const auto modifier=(1u<<unsigned(original.y1))-1u;

    const bool inLoop=actual.pc==copyLoad||actual.pc==copyStore;
    if(inLoop){
        if(input.stack.size<3||input.stack.top[0]!=copyLoad||input.stack.top[2]!=0x5fcce||
           (input.status&loop::loopFlags)!=loop::countedLoop||!input.loop.saved||
           input.loop.saved->status>0xffffffu||input.loop.saved->count>0xffffffu||
           input.loop.address!=copyStore||!input.loop.count||input.loop.count>modifier)return {};
        const auto copied=modifier-input.loop.count;
        if(original.r[0]!=to+copied||original.r[1]!=from+copied+unsigned(actual.pc==copyStore))return {};
    }else{
        if(input.stack.top[0]!=0x5fcce||(input.status&loop::loopFlags)||input.loop.saved)return {};
        const bool final=actual.pc>=finalLoad;
        const unsigned expectedSource=actual.pc==finalLoad?from+modifier:from;
        if(original.r[0]!=to+(final?modifier:0u)||original.r[1]!=expectedSource)return {};
    }
    if(actual.pc>=copyLoad&&(original.m[0]!=modifier||original.m[1]!=modifier||
       original.m[4]!=modifier||original.m[5]!=modifier))return {};
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       !interval.instructionsBeforePrelude)return {BridgeStatus::eventBoundary};

    TransformCopySpan next;
    next.cursor=actual;
    auto& r=next.cursor.transform.registers;
    auto& context=next.cursor.transform.context;
    auto& pc=next.cursor.pc;
    unsigned instructions=0,cycles=0;
    while(pc!=done&&instructions<interval.instructionsBeforePrelude){
        const auto at=pc++;
        unsigned cost=1;
        switch(at){
        case 0x5fd25:
        case 0x5fd2e: {
            const auto word=read(wave_cache::Space::y,0x5fb9a);
            if(!word||*word!=int(modifier))return {BridgeStatus::body};
            (at==0x5fd25?r.m[0]:r.n[2])=unsigned(*word);
            pc=at+2;cost=3;break;
        }
        case 0x5fd27:r.n[6]=0x100;pc=at+2;cost=3;break;
        case 0x5fd29:r.n[4]=r.n[0];break;
        case 0x5fd2a:r.m[1]=r.m[0];break;
        case 0x5fd2b:r.m[5]=r.m[0];break;
        case 0x5fd2c:r.m[4]=r.m[0];break;
        case 0x5fd2d:break;
        case 0x5fd30:
            if(context.stack.size>13||r.n[2]!=modifier||r.m[0]!=modifier||r.m[1]!=modifier||
               r.m[4]!=modifier||r.m[5]!=modifier)return {};
            loop::push(context.stack,context.loop.address);
            loop::push(context.stack,copyLoad);
            context.loop={copyStore,modifier,canonical_cold_x_tail::SavedLoop{context.status,context.loop.count}};
            context.status=(context.status&~loop::loopFlags)|loop::countedLoop;
            pc=copyLoad;cost=5;break;
        case copyLoad:
        case finalLoad: {
            const auto x=read(wave_cache::Space::x,r.r[1]),y=read(wave_cache::Space::y,r.r[1]);
            if(!x||!y||!wave_cache::word(*x)||!wave_cache::word(*y))return {BridgeStatus::body};
            fft::detail::loadTransformCopyPair(r,*x,*y);
            break;
        }
        case copyStore:
        case finalStore: {
            if(!wave_cache::word(r.x1)||!wave_cache::word(r.x0))return {BridgeStatus::body};
            bool staged=true;
            fft::detail::storeTransformCopyPair(r,[&](wave_cache::Space area,unsigned address,wave_cache::Word value){
                const auto backing=read(area,address);
                staged=staged&&backing&&wave_cache::word(*backing)&&next.writes.stage(wave_cache::key(area,address),value);
            });
            if(!staged)return {BridgeStatus::body};
            if(at==copyStore){
                if(--context.loop.count)pc=copyLoad;
                else{
                    context.status=(context.status&~loop::loopFlags)|(context.loop.saved->status&loop::loopFlags);
                    context.loop={context.stack.top[1],context.loop.saved->count,{}};
                    loop::pop(context.stack);
                    loop::pop(context.stack);
                }
            }
            break;
        }
        default:return {};
        }
        ++instructions;
        cycles+=cost;
    }
    output=next;
    return {BridgeStatus::applied,instructions,cycles,pc};
}

// P5FD36 through the observed first-radix prelude at P5FD48. The tested
// caller enters with L already set, which stays sticky across this prefix.
// P5FD46 is the last ALU operation before the stop and sets both C and V
// on the observed SUBL sign transition. Other CCR classifications use the
// shared ordinary accumulator model. No following half-group is retired.
template<class Read>
BridgeResult firstRadixToPrelude(const TransformCopyCursor& actual,const Read& read,bool ordinaryAdmitted,
                                 const BridgeInterval& interval,fft::Scratch& scratch,fft::Plan& writes,
                                 TransformEntry& continuation) noexcept {
    namespace loop=canonical_cold_x_tail::detail;
    namespace flags=dsp_lab::runtime;
    constexpr unsigned instructions=75,cycles=107;
    constexpr std::uint64_t accumulatorMask=0xffffffffffffffULL;
    const auto& input=actual.transform.context;
    if(actual.pc!=0x5fd36||!input.stack.valid()||!input.stack.size||input.stack.size>13||
       input.stack.top[0]!=0x5fcce||input.loop.saved||input.loop.address>0xffffffu||input.loop.count>0xffffffu||
       input.status>0xffffffu||(input.status&(0x202c00u|loop::loopFlags))||!(input.status&0x40u)||
       actual.transform.savedCallerStatus>0xffffffu||&writes==&scratch.plan)return {};
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       interval.instructionsBeforePrelude<instructions)return {BridgeStatus::eventBoundary};

    bool signChanged=false;
    if(fft::prepareFirstRadixPrelude(read,actual.transform.registers,scratch,scratch.plan,signChanged)
       !=wave_cache::Status::applied)return {BridgeStatus::body};
    const auto classified=flags::classifyDsp56300Accumulator56(
        std::uint64_t(scratch.plan.registers.a)&accumulatorMask,flags::Dsp56300Scaling::none);
    if(!classified)return {BridgeStatus::body};

    auto next=actual.transform;
    next.registers=scratch.plan.registers;
    loop::push(next.context.stack,input.loop.address);
    loop::push(next.context.stack,0x5fd3a);
    next.context.loop={0x5fd56,30,canonical_cold_x_tail::SavedLoop{input.status,input.loop.count}};
    next.context.status=(input.status&~0x3fu)|loop::countedLoop|
        (classified->extension?0x20u:0u)|(classified->unnormalized?0x10u:0u)|
        (classified->negative?8u:0u)|(classified->zero?4u:0u)|(signChanged?3u:0u);
    writes=scratch.plan;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,unsigned(Phase::firstRadixPrelude)};
}

// Open the first radix DO after the complete input copy. The input MOVE,
// parallel transfer and DO retire as a fixed three-instruction prefix.
template<class Read>
BridgeResult beginFirstRadix(const TransformCopyCursor& actual,const Read& read,bool ordinaryAdmitted,
                             const BridgeInterval& interval,fft::Scratch& scratch,
                             TransformCopyCursor& continuation)noexcept{
    namespace loop=canonical_cold_x_tail::detail;
    using Radix=fft::detail::FirstRadix<Read>;
    constexpr unsigned instructions=3,cycles=9;
    const auto& input=actual.transform.context;
    const auto& r=actual.transform.registers;
    if(actual.pc!=0x5fd36||!input.stack.valid()||!input.stack.size||input.stack.size>13||
       input.stack.top[0]!=0x5fcce||input.loop.saved||input.loop.address>0xffffffu||input.loop.count>0xffffffu||
       input.status>0xffffffu||(input.status&(0x202c00u|loop::loopFlags))||!(input.status&0x40u)||
       actual.transform.savedCallerStatus>0xffffffu||(r.y1!=6&&r.y1!=7))return {};
    const auto size=1u<<unsigned(r.y1);
    if(r.r[0]!=0x200||r.r[1]!=0x400||r.n[0]!=size/4||r.n[4]!=r.n[0]||
       r.m[0]!=size-1||r.m[4]!=r.m[0])return {};
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       interval.instructionsBeforePrelude<instructions)return {BridgeStatus::eventBoundary};
    const auto count=read(wave_cache::Space::y,0x5fb9c);
    if(!count||*count!=int(r.n[0]))return {BridgeStatus::body};

    auto next=actual;
    auto& context=next.transform.context;
    fft::detail::IO<Read> io(read,scratch);
    if(!io.load())return {BridgeStatus::body};
    Radix radix{io,next.transform.registers};
    radix.start();
    if(io.failed)return {BridgeStatus::body};
    loop::push(context.stack,input.loop.address);
    loop::push(context.stack,Radix::body);
    context.loop={Radix::end,unsigned(*count),canonical_cold_x_tail::SavedLoop{input.status,input.loop.count}};
    context.status=(input.status&~loop::loopFlags)|loop::countedLoop;
    next.pc=Radix::body;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,next.pc};
}

// Resume the original counted radix-4 body from its actual retained PC.
// Quiet execution ends at the next board deadline or at the DO return.
// The board retains ownership of IRQ admission and of the next interval.
template<class Read>
BridgeResult advanceFirstRadix(const TransformCopyCursor& actual,const Read& read,bool ordinaryAdmitted,
                             const BridgeInterval& interval,fft::Scratch& scratch,fft::Plan& writes,
                             TransformCopyCursor& continuation) noexcept {
    namespace loop=canonical_cold_x_tail::detail;
    namespace flags=dsp_lab::runtime;
    using Radix=fft::detail::FirstRadix<Read>;
    using Operation=fft::detail::RadixArithmetic;
    constexpr std::array<unsigned,Radix::count> opcodeCycles{{
        2,1,1,1,1,2,1,1,2,1,2,1,1,1,1,2,2,1,1,2,1,2,1,2,2,1,2,1,1
    }};
    const auto& input=actual.transform.context;
    const auto& r=actual.transform.registers;
    const auto size=r.n[0]*4u;
    // The first group's P5FD3C MOVE replaces the caller's inherited R4
    // with the low FFT address before any instruction uses it.
    const bool beforeR4=actual.pc<=0x5fd3c&&input.loop.count==r.n[0];
    if(actual.pc<Radix::body||actual.pc>Radix::end||!input.stack.valid()||input.stack.size<3||input.stack.size>15||
       input.stack.top[0]!=Radix::body||input.stack.top[2]!=0x5fcce||input.loop.address!=Radix::end||
       !input.loop.count||input.loop.count>r.n[0]||!input.loop.saved||input.loop.saved->count>0xffffffu||
       input.loop.saved->status>0xffffffu||actual.transform.savedCallerStatus>0xffffffu||
       input.status>0xffffffu||(input.status&0x202c00u)||!(input.status&0x40u)||
       (input.status&loop::loopFlags)!=loop::countedLoop||(r.n[0]!=16&&r.n[0]!=32)||r.n[4]!=r.n[0]||
       r.m[0]!=size-1||r.m[4]!=r.m[0]||r.r[0]<0x200||r.r[0]>=0x200+size||
       (beforeR4?r.r[4]>0xffffffu:r.r[4]<0x200||r.r[4]>=0x200+size)||
       r.a!=fft::detail::wrap(r.a)||r.b!=fft::detail::wrap(r.b)||
       !wave_cache::word(r.x0)||!wave_cache::word(r.x1)||!wave_cache::word(r.y0)||!wave_cache::word(r.y1)||
       &writes==&scratch.plan)return {};
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       !interval.instructionsBeforePrelude)return {BridgeStatus::eventBoundary};

    auto next=actual;
    auto& context=next.transform.context;
    fft::detail::IO<Read> io(read,scratch);
    if(!io.load())return {BridgeStatus::body};
    Radix radix{io,next.transform.registers};
    bool arithmeticValid=true;
    const auto alu=[&](wave_cache::I& target,wave_cache::I operand,Operation operation){
        std::optional<flags::Dsp56300Accumulator56> result;
        if(operation==Operation::doubleSubtract){
            // In the original ordinary SUBL body C and V report the
            // destination sign transition. It leaves sticky L unchanged.
            result=detail::radixDoubleSubtract(target,operand,context.status);
        }else{
            const flags::Dsp56300Accumulator56 before{detail::rawAccumulator(target),context.status};
            result=operation==Operation::add?flags::addDsp56300Accumulator56(before,detail::rawAccumulator(operand)):
                                             flags::subtractDsp56300Accumulator56(before,detail::rawAccumulator(operand));
        }
        if(!result){arithmeticValid=false;return;}
        target=dsp_lab::sign_extend(result->accumulator,56);
        context.status=result->status;
    };

    unsigned instructions=0,cycles=0;
    while(next.pc<=Radix::end&&instructions<interval.instructionsBeforePrelude){
        const unsigned pc=next.pc++;
        radix.stepAt(pc,alu);
        if(io.capacity||io.failed||!arithmeticValid)return {BridgeStatus::body};
        ++instructions;
        cycles+=opcodeCycles[pc-Radix::body];
        if(pc!=Radix::end)continue;
        if(--context.loop.count)next.pc=Radix::body;
        else{
            context.status=(context.status&~loop::loopFlags)|(context.loop.saved->status&loop::loopFlags);
            context.loop={context.stack.top[1],context.loop.saved->count,{}};
            loop::pop(context.stack);
            loop::pop(context.stack);
        }
    }
    scratch.plan.registers=next.transform.registers;
    writes=scratch.plan;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,next.pc};
}

// Original nested twiddle loops and final bit-reversed pass, relative to
// the retained P5FD57 state. A caller that has admitted exactly one
// ordinary instruction before a newly eligible request supplies one here.
// No request logic, IRQ state, counter repair or original firmware runs here.
template<class Read>
BridgeResult advanceTwiddle(const TwiddleCursor& actual,const Read& read,bool ordinaryAdmitted,
                            const BridgeInterval& interval,fft::Scratch& scratch,fft::Plan& writes,
                            TwiddleCursor& continuation) noexcept {
    namespace loop=canonical_cold_x_tail::detail;
    namespace flags=dsp_lab::runtime;
    using Twiddle=fft::detail::TwiddleRadix<Read>;
    constexpr unsigned rts=0x5fdae,caller=0x5fcce;
    constexpr std::array<unsigned,rts-Twiddle::first+1> costs{{
        3,0,1,1,3,0,5,0,3,0,1,1,1,1,1,1,3,0,3,1,1,1,1,1,1,1,5,0,5,0,1,1,
        1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,3,0,1,1,3,0,3,0,3,0,1,3,
        3,1,1,1,1,1,1,5,0,1,1,1,2,1,1,1,1,2,1,1,1,1,1,3
    }};
    const auto& input=actual.body.transform.context;
    const auto& r=actual.body.transform.registers;
    if(actual.body.pc<Twiddle::first||actual.body.pc>rts||!costs[actual.body.pc-Twiddle::first]||
       !input.stack.valid()||input.stack.size<1+actual.depth*2||input.stack.size>15||
       actual.depth>actual.outer.size()||input.stack.top[actual.depth*2]!=caller||
       input.status>0xffffffu||(input.status&0x202c00u)||!(input.status&0x40u)||
       (input.status&loop::loopFlags)!=(actual.depth?loop::countedLoop:0u)||
       bool(input.loop.saved)!=bool(actual.depth)||(actual.depth&&!input.loop.count)||
       r.m[2]!=0xffffffu||r.n[6]!=256||r.a!=fft::detail::wrap(r.a)||r.b!=fft::detail::wrap(r.b)||
       !wave_cache::word(r.x0)||!wave_cache::word(r.x1)||!wave_cache::word(r.y0)||!wave_cache::word(r.y1)||
       &writes==&scratch.plan)return {};
    for(unsigned depth=0;depth<actual.depth;++depth){
        const auto& saved=depth?actual.outer[actual.depth-depth]:input.loop;
        const auto start=input.stack.top[2*depth];
        const bool known=(start==0x5fd5f&&saved.address==0x5fd89)||
            (start==0x5fd73&&saved.address==0x5fd84)||(start==0x5fd75&&saved.address==0x5fd7d)||
            (start==0x5fda0&&saved.address==0x5fda6);
        if(!known||!saved.saved||!saved.count||saved.count>64||
           saved.saved->count>0xffffffu||saved.saved->status>0xffffffu)return {};
    }
    if(actual.outer[0].saved||actual.outer[0].address>0xffffffu||actual.outer[0].count>0xffffffu)return {};
    for(unsigned i=0;i<8;++i){
        if(r.r[i]>0xffffffu||r.n[i]>0xffffffu||r.m[i]>0xffffffu)return {};
    }
    for(const unsigned i:{0u,1u,4u,5u,6u}){
        if(r.m[i]!=0&&r.m[i]!=63&&r.m[i]!=127&&r.m[i]!=0xffffffu)return {};
    }
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       !interval.instructionsBeforePrelude)return {BridgeStatus::eventBoundary};

    auto next=actual;
    auto& context=next.body.transform.context;
    auto& registers=next.body.transform.registers;
    fft::detail::IO<Read> io(read,scratch);
    if(!io.load())return {BridgeStatus::body};
    Twiddle twiddle{io,registers};
    struct Alu {
        unsigned& status;
        mutable bool valid=true;

        void apply(wave_cache::I& target,const std::optional<flags::Dsp56300Accumulator56>& value)const noexcept{
            if(!value){valid=false;return;}
            target=dsp_lab::sign_extend(value->accumulator,56);
            status=value->status;
        }
        void subl(wave_cache::I& target,wave_cache::I operand)const noexcept{
            apply(target,detail::radixDoubleSubtract(target,operand,status));
        }
        void mac(wave_cache::I& target,wave_cache::Word a,wave_cache::Word b,bool negative,bool round)const noexcept{
            apply(target,flags::multiplyDsp56300Fractional24({detail::rawAccumulator(target),status},a,b,true,negative));
            if(round){
                const auto rounded=fft::detail::rounded(target);
                apply(target,flags::testDsp56300Accumulator56({detail::rawAccumulator(rounded),status}));
            }
        }
        wave_cache::Word shift(wave_cache::Word word,bool left)const noexcept{
            const auto raw=wave_cache::rc::address(word);
            const auto shifted=Twiddle::Ordinary::shift(word,left);
            const bool carry=left?(raw&0x800000u):(raw&1u);
            status=(status&~0xfu)|(shifted<0?8u:0u)|(shifted==0?4u:0u)|(carry?1u:0u);
            return shifted;
        }
    } alu{context.status};
    const auto startLoop=[&](unsigned address,unsigned count){
        if(!count||count>64||next.depth==next.outer.size()||context.stack.size>13)return false;
        next.outer[next.depth++]=context.loop;
        loop::push(context.stack,context.loop.address);
        loop::push(context.stack,next.body.pc);
        context.loop={address,count,canonical_cold_x_tail::SavedLoop{context.status,context.loop.count}};
        context.status=(context.status&~loop::loopFlags)|loop::countedLoop;
        return true;
    };
    unsigned instructions=0,cycles=0;
    while(next.body.pc!=caller&&instructions<interval.instructionsBeforePrelude){
        const auto pc=next.body.pc++;
        const auto cost=costs[pc-Twiddle::first];
        if(pc!=rts&&!costs[next.body.pc-Twiddle::first])++next.body.pc;
        switch(pc){
        case 0x5fd5d:if(!startLoop(0x5fd89,unsigned(registers.x0)))return {BridgeStatus::body};break;
        case 0x5fd71:if(!startLoop(0x5fd84,registers.n[2]))return {BridgeStatus::body};break;
        case 0x5fd73:if(!startLoop(0x5fd7d,registers.r[2]))return {BridgeStatus::body};break;
        case 0x5fd9e:if(!startLoop(0x5fda6,registers.n[2]))return {BridgeStatus::body};break;
        case rts:
            if(next.depth||context.stack.top[0]!=caller)return {BridgeStatus::body};
            next.body.pc=caller;
            loop::pop(context.stack);
            break;
        default:twiddle.stepAt(pc,alu);break;
        }
        if(io.capacity||io.failed||!alu.valid)return {BridgeStatus::body};
        ++instructions;
        cycles+=cost;
        if(!next.depth||pc!=context.loop.address)continue;
        if(--context.loop.count)next.body.pc=context.stack.top[0];
        else{
            context.status=(context.status&~loop::loopFlags)|(context.loop.saved->status&loop::loopFlags);
            context.loop=next.outer[--next.depth];
            loop::pop(context.stack);
            loop::pop(context.stack);
        }
    }
    scratch.plan.registers=registers;
    writes=scratch.plan;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,next.body.pc};
}

// Publish the first band using the original three counted copies. The
// cache output cursor advances only when its final Y store retires.
template<class Read>
BridgeResult advanceBandPublication(const TransformCopyCursor& actual,const Read& read,bool ordinaryAdmitted,
                                    const BridgeInterval& interval,fft::Scratch& scratch,fft::Plan& writes,
                                    TransformCopyCursor& continuation)noexcept{
    namespace loop=canonical_cold_x_tail::detail;
    constexpr unsigned first=0x5fcce,last=0x5fce7,done=0x5fce9;
    constexpr std::array<unsigned,last-first+2> costs{{
        3,0,3,0,3,0,3,0,1,1,1,5,0,1,1,3,0,5,0,1,1,5,0,1,1,3,0
    }};
    const auto& input=actual.transform.context;
    const auto& r=actual.transform.registers;
    if(actual.pc<first||actual.pc>last||!costs[actual.pc-first]||
       !input.stack.valid()||!input.stack.size||input.stack.size>15||
       input.status>0xffffffu||(input.status&0x202c00u)||
       (input.status&loop::loopFlags)!=(input.loop.saved?loop::countedLoop:0u)||
       (input.loop.saved&&(!input.loop.count||input.loop.count>64||input.stack.size<3))||
       (actual.pc>0x5fcd0&&r.n[1]!=32&&r.n[1]!=64)||
       r.m[1]!=0xffffffu||r.m[2]!=0xffffffu||r.m[4]!=0xffffffu||&writes==&scratch.plan)return {};
    if(input.loop.saved){
        const auto begin=input.stack.top[0];
        const auto end=input.loop.address;
        const bool known=(begin==0x5fcdb&&end==0x5fcdc)||(begin==0x5fce1&&end==0x5fce2)||
            (begin==0x5fce5&&end==0x5fce6);
        if(!known||actual.pc<begin||actual.pc>end||
           input.loop.saved->count>0xffffffu||input.loop.saved->status>0xffffffu)return {};
    }
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       !interval.instructionsBeforePrelude)return {BridgeStatus::eventBoundary};
    auto next=actual;
    auto& context=next.transform.context;
    auto& v=next.transform.registers;
    fft::detail::IO<Read> io(read,scratch);
    if(!io.load())return {BridgeStatus::body};
    fft::detail::BandPublication<Read> publish{io,v};
    const auto open=[&](unsigned end,unsigned count){
        if(!count||count>64||context.loop.saved||context.stack.size>13)return false;
        loop::push(context.stack,context.loop.address);
        loop::push(context.stack,next.pc);
        context.loop={end,count,canonical_cold_x_tail::SavedLoop{context.status,context.loop.count}};
        context.status=(context.status&~loop::loopFlags)|loop::countedLoop;
        return true;
    };
    unsigned instructions=0,cycles=0;
    while(next.pc!=done&&instructions<interval.instructionsBeforePrelude){
        const auto pc=next.pc++;
        const auto cost=costs[pc-first];
        if(!costs[next.pc-first])++next.pc;
        switch(pc){
        case 0x5fcce:publish.template operation<0x5fcce>();break;
        case 0x5fcd0:publish.template operation<0x5fcd0>();if(v.n[1]!=32&&v.n[1]!=64)return {BridgeStatus::body};break;
        case 0x5fcd2:
            publish.template operation<0x5fcd2>();
            if(v.r[4]<0x90000||v.r[4]>0xbffff-(v.n[1]*2+1))return {BridgeStatus::body};
            break;
        case 0x5fcd4:publish.template operation<0x5fcd4>();break;
        case 0x5fcd6:break;
        case 0x5fcd7:publish.template operation<0x5fcd7>();break;
        case 0x5fcd8:publish.template operation<0x5fcd8>();break;
        case 0x5fcd9:if(!open(0x5fcdc,v.n[1]))return {BridgeStatus::body};break;
        case 0x5fcdb:publish.template operation<0x5fcdb>();break;
        case 0x5fcdc:publish.template operation<0x5fcdc>();break;
        case 0x5fcdd:publish.template operation<0x5fcdd>();break;
        case 0x5fcdf:if(!open(0x5fce2,v.n[1]))return {BridgeStatus::body};break;
        case 0x5fce1:publish.template operation<0x5fce1>();break;
        case 0x5fce2:publish.template operation<0x5fce2>();break;
        case 0x5fce3:if(!open(0x5fce6,1))return {BridgeStatus::body};break;
        case 0x5fce5:publish.template operation<0x5fce5>();break;
        case 0x5fce6:publish.template operation<0x5fce6>();break;
        case 0x5fce7:publish.template operation<0x5fce7>();break;
        default:return {};
        }
        if(io.capacity||io.failed)return {BridgeStatus::body};
        ++instructions;
        cycles+=cost;
        if(!context.loop.saved||pc!=context.loop.address)continue;
        if(--context.loop.count)next.pc=context.stack.top[0];
        else{
            context.status=(context.status&~loop::loopFlags)|(context.loop.saved->status&loop::loopFlags);
            context.loop={context.stack.top[1],context.loop.saved->count,{}};
            loop::pop(context.stack);
            loop::pop(context.stack);
        }
    }
    scratch.plan.registers=v;
    writes=scratch.plan;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,next.pc};
}

// An authored nonterminal band consumes its descriptor, clears the
// declared input pairs and sets up the next transform. Hold the live
// zero-fill DO at the next certified prelude. The zero exponent belongs
// to frame retirement, a separate continuation.
template<class Read>
BridgeResult advanceBandPreparation(const TransformCopyCursor& actual,const Read& read,bool ordinaryAdmitted,
                                    const BridgeInterval& interval,fft::Scratch& scratch,fft::Plan& writes,
                                    TransformCopyCursor& continuation)noexcept{
    namespace loop=canonical_cold_x_tail::detail;
    namespace flags=dsp_lab::runtime;
    constexpr unsigned first=0x5fce9,last=0x5fcfd,clear=0x5fcf5,done=0x5fccc;
    constexpr std::array<unsigned,last-first+1> costs{{1,3,0,4,1,1,1,1,1,1,5,0,1,1,1,1,3,0,3,0,4}};
    const auto& input=actual.transform.context;
    const auto& r=actual.transform.registers;
    const bool inClear=actual.pc==clear;
    if(actual.pc<first||actual.pc>last||!costs[actual.pc-first]||
       !input.stack.valid()||!input.stack.size||input.stack.size>15||input.status>0xffffffu||
       (input.status&0x202c00u)||input.loop.address>0xffffffu||input.loop.count>0xffffffu||
       (input.status&loop::loopFlags)!=(inClear?loop::countedLoop:0u)||bool(input.loop.saved)!=inClear||
       r.m[1]!=0xffffffu||r.m[3]!=0xffffffu||r.r[1]>0xffffffu||r.r[3]>0xffffffu||
       r.a!=fft::detail::wrap(r.a)||r.b!=fft::detail::wrap(r.b)||&writes==&scratch.plan)return {};
    if(inClear&&(input.stack.size<3||input.stack.top[0]!=clear||input.loop.address!=clear||
       !input.loop.count||input.loop.count>512||input.loop.saved->count>0xffffffu||
       input.loop.saved->status>0xffffffu||r.a!=0||r.r[1]<0x400||r.r[1]+input.loop.count>0x600))return {};
    if(actual.pc>=0x5fcf0&&(r.y1<3||r.y1>9))return {};
    if(!ordinaryAdmitted||!interval.interruptsComplete||interval.interruptPending||
       !interval.instructionsBeforePrelude)return {BridgeStatus::eventBoundary};

    auto next=actual;
    auto& context=next.transform.context;
    auto& v=next.transform.registers;
    fft::detail::IO<Read> io(read,scratch);
    if(!io.load())return {BridgeStatus::body};
    fft::detail::BandPreparation<Read> prepare{io,v};
    const auto test=[&](wave_cache::I value){
        const auto classified=flags::testDsp56300Accumulator56({detail::rawAccumulator(value),context.status});
        if(!classified)return false;
        context.status=classified->status;
        return true;
    };
    unsigned instructions=0,cycles=0;
    while(next.pc!=done&&instructions<interval.instructionsBeforePrelude){
        const auto pc=next.pc++;
        const auto cost=costs[pc-first];
        switch(pc){
        case 0x5fce9:prepare.template operation<0x5fce9>();break;
        case 0x5fcea:
            prepare.template operation<0x5fcea>();
            if(!test(v.b))return {BridgeStatus::body};
            ++next.pc;break;
        case 0x5fcec:
            if(v.b<3*fft::unit||v.b>9*fft::unit)return {BridgeStatus::body};
            break;
        case 0x5fced:prepare.template operation<0x5fced>();break;
        case 0x5fcee:prepare.template operation<0x5fcee>();break;
        case 0x5fcef:
            prepare.template operation<0x5fcef>();
            if(!test(v.a))return {BridgeStatus::body};
            break;
        case 0x5fcf0:break;
        case 0x5fcf1:prepare.template operation<0x5fcf1>();break;
        case 0x5fcf2:prepare.template operation<0x5fcf2>();break;
        case 0x5fcf3:
            if(context.stack.size>13||v.a!=0||!v.n[6]||v.n[6]>512||
               v.r[1]<0x400||v.r[1]+v.n[6]>0x600)return {BridgeStatus::body};
            loop::push(context.stack,context.loop.address);
            loop::push(context.stack,clear);
            context.loop={clear,v.n[6],canonical_cold_x_tail::SavedLoop{context.status,context.loop.count}};
            context.status=(context.status&~loop::loopFlags)|loop::countedLoop;
            next.pc=clear;
            break;
        case clear:
            prepare.template operation<clear>();
            if(--context.loop.count)next.pc=clear;
            else{
                context.status=(context.status&~loop::loopFlags)|(context.loop.saved->status&loop::loopFlags);
                context.loop={context.stack.top[1],context.loop.saved->count,{}};
                loop::pop(context.stack);
                loop::pop(context.stack);
            }
            break;
        case 0x5fcf6:prepare.template operation<0x5fcf6>();break;
        case 0x5fcf7:{
            if(v.a!=fft::unit)return {BridgeStatus::body};
            const auto shifted=flags::shiftLeftDsp56300Accumulator56(
                {detail::rawAccumulator(v.a),context.status},unsigned(v.y1));
            if(!shifted)return {BridgeStatus::body};
            prepare.template operation<0x5fcf7>();
            context.status=shifted->status;
            break;
        }
        case 0x5fcf8:break;
        case 0x5fcf9:prepare.template operation<0x5fcf9>();++next.pc;break;
        case 0x5fcfb:prepare.template operation<0x5fcfb>();++next.pc;break;
        case 0x5fcfd:next.pc=done;break;
        default:return {};
        }
        if(io.capacity||io.failed)return {BridgeStatus::body};
        ++instructions;
        cycles+=cost;
    }
    scratch.plan.registers=v;
    writes=scratch.plan;
    continuation=next;
    return {BridgeStatus::applied,instructions,cycles,next.pc};
}

// Advance only across a quiet interval certified by the board owner. If a
// prelude is due strictly inside this span, the original caller remains at
// its current boundary and no RAM or register effects are published here.
// Actual R7 travels in the input/returned register state. The next caller
// uses the newly published RAM and the actual registers after any intervening
// board work. This bridge does not authorize the next phase or synthesize SR,
// stack, pending requests, or the global execution clock.
template<class Read>
BridgeResult stepQuiet(const Caller& actual,const Read& read,const BridgeInterval& interval,
                       fft::Scratch& scratch,fft::Plan& writes,fft::FrameResult& frame) noexcept {
    if(!actual.knownOriginalContext||
       (actual.phase!=Phase::entry&&actual.phase!=Phase::firstTransform))
        return {};

    const bool prepare=actual.phase==Phase::entry;
    const auto exponent=prepare?read(wave_cache::Space::x,actual.registers.r[3]):
        std::optional<wave_cache::Word>{actual.registers.y1};
    if(!exponent||*exponent<6||*exponent>9)return {BridgeStatus::unknownTiming};

    const unsigned geometry=unsigned(*exponent)-6;
    const auto duration=prepare?detail::preparation[geometry]:detail::publication[geometry];
    if(!interval.interruptsComplete||interval.interruptPending||
       interval.instructionsBeforePrelude<duration.instructions)
        return {BridgeStatus::eventBoundary};

    const auto status=prepare?fft::prepareFirstBand(read,actual.registers,actual.arithmeticMode,scratch,writes,frame):
        fft::finishFirstBand(read,actual.registers,actual.arithmeticMode,scratch,writes,frame);
    if(status!=wave_cache::Status::applied)return {BridgeStatus::body};
    return {BridgeStatus::applied,duration.instructions,duration.cycles,frame.nextEntry};
}

} // namespace virion::ti2::canonical_cache_frame_timing
