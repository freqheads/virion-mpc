#pragma once

#include "ti2_canonical_audio_peripherals.hpp"
#include "ti2_canonical_frame_service.hpp"
#include "ti2_canonical_frame_utilities.hpp"
#include "ti2_canonical_wait_epoch.hpp"
#include <dsp_lab/runtime_accumulator_flags.hpp>
#include <limits>

namespace virion::ti2::canonical_source_clock_frame {
using Registers=canonical_registers::State;
using Space=wave_cache::Space;
using Journal=program_context::Journal;

enum class Status {readyForGlobals,rejectedInput,rejectedService};
struct Result {
    Status status=Status::rejectedInput;
    unsigned endpoint=0;
    unsigned dependencyStatus=0;
    unsigned continuation=0;
    explicit operator bool()const noexcept{return status==Status::readyForGlobals;}
};

struct InputCaller {
    unsigned status=0,stackDepth=0;
    bool knownOriginalBody=false;
};
struct InputReturn {
    canonical_wait_epoch::BridgeResult timing;
    unsigned status=0;
    explicit operator bool()const noexcept{return bool(timing);}
};
struct InputTail {
    canonical_registers::ReturnStack returns;
    unsigned status=0;
    bool prepared=false;
};
namespace detail {
enum class InputEnd {beforeRts,returned};

template<class Read,class Writes=Journal>
InputReturn runInput(Registers& registers,const Read& read,Writes& writes,
                     const InputCaller& caller,const canonical_wait_epoch::BridgeInterval& interval,
                     InputEnd end)noexcept {
    using Timing=canonical_wait_epoch::BridgeStatus;
    const bool returnedToCaller=end==InputEnd::returned;
    const unsigned instructions=returnedToCaller?13u:12u;
    const unsigned cycles=returnedToCaller?34u:31u;
    if(!caller.knownOriginalBody||caller.stackDepth>13||caller.status>0xffffffu||(caller.status&0x326c00u))
        return {};
    if(!interval.interruptsComplete||interval.interruptPending||interval.instructionsBeforePrelude<instructions)
        return {{Timing::eventBoundary}};

    const auto get=[&](unsigned address){
        auto value=writes.latest(wave_cache::key(Space::x,address));
        return value?value:read(Space::x,address);
    };
    const auto callback=get(0x5f54d),input=get(0x5f158),countdown=get(0x5f22f);
    if(!callback||!input||!countdown||!wave_cache::word(*countdown))return {{Timing::body}};
    if(*callback!=0xc||*input!=0)return {{Timing::unknownTiming}};

    // The countdown SUB sets C. Its conditional clamp preserves CCR, as
    // does the nested RTS. The final TST of the zero input preserves C/L/S.
    constexpr std::int64_t unit=0x1000000;
    constexpr std::uint64_t mask=0xffffffffffffffULL;
    const auto sub=dsp_lab::runtime::subtractDsp56300Accumulator56(
        {std::uint64_t(std::int64_t(*countdown)*unit)&mask,caller.status},0x261*unit);
    if(!sub)return {};
    const auto returned=dsp_lab::runtime::testDsp56300Accumulator56({0,sub->status});
    if(!returned)return {};

    canonical_frame_utilities::Reject unsupported;
    if(!canonical_frame_utilities::process(0x5f236,registers,read,writes,unsupported))return {{Timing::body}};
    return {{Timing::applied,instructions,cycles,returnedToCaller?0x53842u:0x101u},returned->status};
}
}

// Clocked first producer call at P53840, through the P5F236 body and P101
// RTS to P53842. The caller establishes the original fixed code, the ordinary
// arithmetic mode and available stack slots. P5F54D is a live program cell
// in shared external RAM. This interval admits its literal RTS and zero input
// activation only. The caller retains CPU/board state for any due event.
template<class Read,class Writes=Journal>
InputReturn stepQuietInput(Registers& registers,const Read& read,Writes& writes,
                           const InputCaller& caller,
                           const canonical_wait_epoch::BridgeInterval& interval)noexcept {
    return detail::runInput(registers,read,writes,caller,interval,detail::InputEnd::returned);
}

// The alternate boundary keeps the real P53842 return frame at P101. It
// commits exactly the original work before a possible prelude at that RTS.
template<class Read,class Writes=Journal>
InputReturn stepInputToReturn(Registers& registers,const Read& read,Writes& writes,
                              const InputCaller& caller,const canonical_wait_epoch::BridgeInterval& interval,
                              const canonical_registers::ReturnStack& actualStack,InputTail& tail)noexcept {
    if(!actualStack.valid()||actualStack.size!=caller.stackDepth||tail.prepared)return {};
    const auto entered=detail::runInput(registers,read,writes,caller,interval,detail::InputEnd::beforeRts);
    if(!entered)return entered;
    auto stack=actualStack;
    for(auto i=stack.size;i>0;--i)stack.top[i]=stack.top[i-1];
    ++stack.size;
    stack.top[0]=0x53842;
    tail={stack,entered.status,true};
    return entered;
}

struct InputCompletion {
    InputReturn returned;
    canonical_audio_peripherals::Result prelude;
    unsigned blockingVector=0;
    bool servicedAudio=false;
    explicit operator bool()const noexcept{return bool(returned);}
};

// Resume the shared literal RTS with the retained audio prelude. The enclosing
// board must account for HDI, timers, DMA and any already-admitted handler.
// Requests raised by this prelude stay queued until after this instruction.
template<std::size_t Capacity>
InputCompletion stepInputReturn(InputTail& actual,canonical_audio_peripherals::State<Capacity>& board,
                                const canonical_esai_clock::Counters& counters,
                                const canonical_audio_peripherals::Input& input,
                                std::uint64_t audioPreludeAt,bool completeRequests)noexcept {
    using Timing=canonical_wait_epoch::BridgeStatus;
    namespace audio=canonical_audio_peripherals;
    namespace irq=canonical_irq_arbitration;
    constexpr auto lastCount=std::numeric_limits<std::uint64_t>::max();
    if(!actual.prepared||!actual.returns.valid()||!actual.returns.size||actual.returns.top[0]!=0x53842||
       actual.status>0xffffffu||(actual.status&0x326c00u)||!counters.prepared||
       counters.instructions==lastCount||counters.cycles>lastCount-3)return {};
    InputCompletion result;
    auto next=board;
    const irq::Context context{counters.instructions,{0,(actual.status>>8)&3u,irq::Processing::ordinary,false},
                               true,completeRequests};
    const auto decision=next.interrupts.before(context);
    if(!decision.executePeripherals){
        result.returned.timing.status=Timing::eventBoundary;
        result.blockingVector=decision.vector;
        return result;
    }
    if(counters.instructions>=audioPreludeAt){
        result.prelude=audio::service(next,counters,context,input);
        if(!result.prelude){result.returned.timing.status=Timing::body;return result;}
        result.servicedAudio=true;
    }
    const unsigned continuation=actual.returns.top[0];
    for(unsigned i=1;i<actual.returns.size;++i)actual.returns.top[i-1]=actual.returns.top[i];
    --actual.returns.size;
    actual.prepared=false;
    board=next;
    result.returned={{Timing::applied,1,3,continuation},actual.status};
    return result;
}

struct RingMarkerPrefix {
    canonical_wait_epoch::BridgeResult timing;
    canonical_registers::ReturnStack returns;
    unsigned status=0;
    std::optional<unsigned> savedStatus;
    explicit operator bool() const noexcept {return bool(timing);}
};

// P53844 enters the board-ring alignment call after the tempo owner returns.
// With an unaligned peer marker, publish the master marker and either return
// immediately or transfer the retained call frame to the live scan at P53E91.
// The scan's hardware loop, or the already-aligned peer path, has its own
// timed continuation. No RAM or stack changes cross a deferred board event.
template<class Read,class Writes=Journal>
RingMarkerPrefix stepQuietRingMarker(Registers& registers,const Read& read,Writes& writes,
                                     unsigned status,const canonical_registers::ReturnStack& outerStack,
                                     const canonical_wait_epoch::BridgeInterval& interval) noexcept {
    using Timing=canonical_wait_epoch::BridgeStatus;
    if(!outerStack.valid()||outerStack.size>=63||status>0xffffffu||(status&0x326c00u))return {};
    if(!interval.interruptsComplete||interval.interruptPending||!interval.instructionsBeforePrelude)
        return {{Timing::eventBoundary},{},0,{}};

    const auto get=[&](Space space,unsigned address){
        const auto key=canonical_bus::key(space,address);
        const auto staged=writes.latest(*key);
        return staged?staged:read(space,address);
    };
    const auto marker=canonical_clock::detail::raw(0xedc987);
    const auto peer=get(Space::y,0x4a00b);
    if(!peer||!wave_cache::word(*peer))return {{Timing::body},{},0,{}};
    if(*peer==marker)return {{Timing::unknownTiming},{},0,{}};
    const auto receive=get(Space::x,0x48293);
    if(!receive||!wave_cache::word(*receive))return {{Timing::body},{},0,{}};

    const bool scan=*receive!=0;
    const unsigned instructions=scan?13u:11u;
    const unsigned cycles=scan?35u:33u;
    if(interval.instructionsBeforePrelude<instructions)return {{Timing::eventBoundary},{},0,{}};
    namespace dsp=dsp_lab::runtime;
    constexpr std::int64_t unit=0x1000000;
    constexpr std::uint64_t mask=0xffffffffffffffULL;
    const auto fixed=[](auto sample){return std::uint64_t(std::int64_t(sample)*unit)&mask;};
    const auto compared=dsp::subtractDsp56300Accumulator56({fixed(*peer),status},fixed(marker));
    if(!compared)return {};
    const auto tested=dsp::testDsp56300Accumulator56({fixed(*receive),compared->status});
    if(!tested)return {};

    const auto key=canonical_bus::key(Space::y,0x4a005);
    if(!writes.stage(*key,marker))return {{Timing::body},{},0,{}};
    auto returns=outerStack;
    registers.x1=marker;
    registers.a=std::int64_t(*receive)*unit;
    if(scan){
        registers.r[0]=0x4a00b;
        registers.n[0]=16;
        registers.y1=0x4a00b;
        for(auto i=returns.size;i>0;--i)returns.top[i]=returns.top[i-1];
        ++returns.size;
        returns.top[0]=0x53846;
    }
    return {{Timing::applied,instructions,cycles,scan?0x53e91u:0x53846u},returns,
            tested->status,scan?std::optional<unsigned>(status):std::nullopt};
}

// Native frame prefix P53840 through the boundary before JSR P5630A at
// P5384B. P53842 invokes the actual P53105 clock service. Its last operation
// publishes the shared oscillator/FX random pair to Y4A/Y4B in this journal.
// The following services observe that same RAM, and the caller retains it
// through global controls, voices and FX. No host block size, sample cursor,
// externally guessed random seed or phase is accepted.
//
// The owned downstream policies may stage journal writes only. The optional
// input path is still subject to the existing supported-input boundary.
template<class Read,class Writes=Journal,
         class Input=canonical_frame_utilities::Reject,
         class Events=canonical_frame_service::RejectCalls>
Result prepare(Registers& registers,const Read& read,Writes& writes,
               const Input& input={},const Events& events={})noexcept {
    auto next=registers;
    auto pending=writes;
    auto provisional=input;
    const auto prepared=canonical_frame_utilities::process(0x5f236,next,read,pending,provisional);
    if(!prepared)return {Status::rejectedInput,prepared.endpoint?prepared.endpoint:0x5f236,
                         unsigned(prepared.status),0};

    canonical_clock::detail::IO<Read,Writes> io{read,pending};
    for(const unsigned entry:{0x53105u,0x53c6fu,0x5586eu,0x529fdu,0xd8fu}){
        if(!canonical_frame_service::detail::execute(entry,next,io,events)){
            const auto status=io.status==canonical_clock::Status::applied
                ?canonical_clock::Status::unsupportedCall:io.status;
            return {Status::rejectedService,entry,unsigned(status),0};
        }
    }
    registers=next;
    writes=pending;
    return {Status::readyForGlobals,0,0,0x5630a};
}
}
