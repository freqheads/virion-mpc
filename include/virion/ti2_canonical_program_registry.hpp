#pragma once

#include "ti2_canonical_program_publication.hpp"
#include "ti2_canonical_program_cleanup.hpp"

namespace virion::ti2::canonical_program_registry {
namespace publication=canonical_program_publication;
namespace startup=canonical_startup;
using publication::Key;
using publication::Plan;
using publication::Word;
using Retirement=canonical_program_cleanup::RetiredProgram;

enum class Status {applied,ownerMismatch,staleGeneration,allocationRetained,capacity,
                   invalidAllocation,publicationRejected,missingAllocation,notReclaimed,bankRejected};
struct Result {
    Status status=Status::applied;
    publication::Result publication{};
    startup::Status bankStatus=startup::Status::applied;
    explicit operator bool()const noexcept{return status==Status::applied;}
};

// Metadata for actual retained descriptor allocations on one executing bank.
// Construct off the audio thread; capacity is explicit and never grows. Keys
// carry the caller's strictly increasing allocation generation, not a firmware
// clock or a value synthesized from a preset/part number. The bank must not be
// moved, replaced or reinitialized during this registry's lifetime.
template<std::size_t Capacity> class Registry final {
    static_assert(Capacity>0);
    struct Slot {
        std::optional<publication::Owner> owner;
        Key key{};
        bool retired=false;
    };
public:
    Registry()=default;
    Registry(const Registry&)=delete;
    Registry& operator=(const Registry&)=delete;

    Result reserve(const startup::Owner& bank,Key key)noexcept {
        if(bank_&&bank_!=&bank)return {Status::ownerMismatch};
        if(!key.generation||key.generation<=lastGeneration_)return {Status::staleGeneration};
        for(const auto& slot:slots_)
            if(slot.owner&&slot.key.program==key.program)return {Status::allocationRetained};
        // A descriptor has 63 payload words (P5432C). A prepared identity in
        // free RAM is not an allocation. The allocator, not this table, owns
        // both the interval and its eventual deferred reclamation.
        if(!allocated(bank,key.program))return {Status::invalidAllocation};
        for(auto& slot:slots_)if(!slot.owner) {
            auto& owner=slot.owner.emplace();
            const auto bound=owner.bind(bank,key);
            if(!bound){slot.owner.reset();return {Status::publicationRejected,bound};}
            slot.key=key;slot.retired=false;bank_=&bank;lastGeneration_=key.generation;
            return {};
        }
        return {Status::capacity};
    }

    const Plan* buildPlan(const startup::Owner& bank,Key key)const noexcept {
        const auto* slot=live(bank,key);
        return slot?slot->owner->buildPlan(bank,key):nullptr;
    }
    const Plan* activePlan(const startup::Owner& bank,Key key)const noexcept {
        const auto* slot=live(bank,key);
        return slot?slot->owner->activePlan(bank,key):nullptr;
    }
    std::optional<Key> currentKey(const startup::Owner& bank,unsigned program,Word identity)const noexcept {
        if(bank_!=&bank)return {};
        for(const auto& slot:slots_)
            if(slot.owner&&!slot.retired&&slot.key.program==program&&slot.key.identity==identity)
                return slot.key;
        return {};
    }
    // Direct adapter for the staged supervisor's findPlan(program,identity).
    const Plan* find(const startup::Owner& bank,unsigned program,Word identity)const noexcept {
        const auto key=currentKey(bank,program,identity);
        return key?activePlan(bank,*key):nullptr;
    }
    publication::Result step(startup::Owner& bank,Key key,publication::builder::Cursor& cursor,
                publication::builder::Programs& programs,const source_bindings::Resources& sources,
                publication::builder::Scratch& scratch,publication::builder::Output& pending)noexcept {
        auto* slot=live(bank,key);
        if(!slot)return {publication::Status::ownerMismatch};
        return slot->owner->step(bank,key,cursor,programs,sources,scratch,pending);
    }

    // Capture Key while staging the actual cleanup on this serialized bank.
    // No provisional callback mutates the registry. Validate that generation
    // again here; a late journal from a previous address lifetime cannot retire
    // its successor. Only committed CPU stores make the plan unavailable.
    template<class Journal>
    Result publishRetirement(startup::Owner& bank,Key key,Retirement retired,const Journal& writes)noexcept {
        auto* slot=retiring(bank,key,retired);
        if(!slot)return {Status::missingAllocation};
        const auto status=bank.publish(writes);
        if(status!=startup::Status::applied)return {Status::bankRejected,{},status};
        slot->retired=true;
        return {};
    }
    template<class Journal>
    Result publishRetirement(startup::Owner& bank,canonical_bus::Peripherals& peripherals,Key key,
                             Retirement retired,const Journal& writes)noexcept {
        auto* slot=retiring(bank,key,retired);
        if(!slot)return {Status::missingAllocation};
        const auto status=bank.publishRuntimeStores(peripherals,writes);
        if(status!=startup::Status::applied)return {Status::bankRejected,{},status};
        slot->retired=true;
        return {};
    }

    // Logical unlink alone does not free a slot. The actual allocator's free
    // table must cover the entire descriptor after resource/DMA reclamation.
    // Call before reallocation; retaining the old slot blocks address reuse.
    Result reclaim(const startup::Owner& bank,Key key)noexcept {
        if(bank_!=&bank)return {Status::ownerMismatch};
        for(auto& slot:slots_)if(slot.owner&&slot.key==key) {
            if(!slot.retired||!reclaimed(bank,key.program))return {Status::notReclaimed};
            slot.owner.reset();slot.key={};slot.retired=false;
            return {};
        }
        return {Status::missingAllocation};
    }

private:
    static bool allocated(const startup::Owner& bank,unsigned program)noexcept {
        const auto* manager=bank.resourceManager();
        if(!manager||!manager->valid()||!manager->heap.contains(program,63))return false;
        const auto& table=manager->free;
        for(unsigned i=0;i<(table.end-table.base)/2;++i) {
            const auto& range=table.entries[i];
            if(range.size&&program<range.first+unsigned(range.size)&&range.first<program+63)return false;
        }
        return true;
    }
    static bool reclaimed(const startup::Owner& bank,unsigned program)noexcept {
        const auto* manager=bank.resourceManager();
        if(!manager||!manager->valid()||!manager->heap.contains(program,63))return false;
        const auto& table=manager->free;
        unsigned covered=program;
        for(unsigned i=0;i<(table.end-table.base)/2;++i) {
            const auto& range=table.entries[i];
            if(!range.size)continue;
            if(range.first>covered)return false;
            const auto end=range.first+unsigned(range.size);
            if(end>covered)covered=end;
            if(covered>=program+63)return true;
        }
        return false;
    }
    Slot* live(const startup::Owner& bank,Key key)noexcept {
        if(bank_!=&bank)return nullptr;
        for(auto& slot:slots_)if(slot.owner&&!slot.retired&&slot.key==key)return &slot;
        return nullptr;
    }
    const Slot* live(const startup::Owner& bank,Key key)const noexcept {
        if(bank_!=&bank)return nullptr;
        for(const auto& slot:slots_)if(slot.owner&&!slot.retired&&slot.key==key)return &slot;
        return nullptr;
    }
    Slot* retiring(const startup::Owner& bank,Key key,Retirement retired)noexcept {
        return retired.program==key.program&&retired.identity==key.identity?live(bank,key):nullptr;
    }
    const startup::Owner* bank_=nullptr;
    std::uint64_t lastGeneration_=0;
    std::array<Slot,Capacity> slots_{};
};
} // namespace virion::ti2::canonical_program_registry
