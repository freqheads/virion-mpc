#pragma once

#include "ti2_canonical_program_registry.hpp"
#include "ti2_canonical_supervisor_schedule.hpp"

namespace virion::ti2::canonical_retained_schedule {
namespace schedule=canonical_supervisor_schedule;
namespace registry=canonical_program_registry;
namespace startup=canonical_startup;
enum class Status {applied,scheduleRejected,registryRejected,bankRejected};
struct Result {
    Status status=Status::applied;
    schedule::Result visit{};
    registry::Result allocation{};
    startup::Status bankStatus=startup::Status::applied;
    explicit operator bool()const noexcept{return status==Status::applied;}
};
struct Scratch {schedule::Journal writes;};

// One original supervisor boundary, including its RAM/I/O and retained-plan
// publication. The executing thread serializes actual events between calls.
// Voice/work/code policies must only read external captures: their provisional
// results belong in the supplied cursor/registers/journal, never a captured
// mutable Engine or allocation owner. This call does not advance a DSP clock,
// generate an IRQ, complete DMA, or reclaim any allocation.
template<std::size_t Capacity,class Code,class Original,class Voice,class Work>
Result step(registry::Registry<Capacity>& programs,startup::Owner& bank,
            canonical_bus::Peripherals& peripherals,schedule::Cursor& cursor,
            schedule::Registers& registers,Scratch& scratch,const Code& code,
            const Original& authentic,const Voice& voice,const Work& work,
            const schedule::ReturnStack& stack,unsigned loopAddress,unsigned arithmeticMode,
            unsigned visitBudget=32768)noexcept {
    auto next=cursor;
    auto returned=registers;
    scratch.writes.clear();
    const auto read=[&](wave_cache::Space area,unsigned at) {
        return at>=canonical_bus::peripheralBegin?peripherals.read(area,at):
            bank.readDsp(canonical_memory::Area(unsigned(area)),at);
    };
    const auto find=[&](unsigned program,schedule::Word identity) {
        return programs.find(bank,program,identity);
    };
    auto visit=schedule::step(next,returned,read,code,authentic,scratch.writes,find,
                              voice,work,stack,loopAddress,arithmeticMode,visitBudget);
    if(!visit)return {Status::scheduleRejected,visit};
    if(visit.retiredProgram) {
        const auto retired=*visit.retiredProgram;
        const auto key=programs.currentKey(bank,retired.program,retired.identity);
        if(!key) {
            visit.retiredProgram.reset();
            return {Status::registryRejected,visit,{registry::Status::missingAllocation}};
        }
        const auto published=programs.publishRetirement(bank,peripherals,*key,retired,scratch.writes);
        if(!published) {
            visit.retiredProgram.reset();
            return {Status::registryRejected,visit,published};
        }
    } else {
        const auto published=bank.publishRuntimeStores(peripherals,scratch.writes);
        if(published!=startup::Status::applied)return {Status::bankRejected,visit,{},published};
    }
    // No remaining failure after the matching RAM/I/O and registry commit.
    cursor=next;registers=returned;
    return {Status::applied,visit};
}
} // namespace virion::ti2::canonical_retained_schedule
