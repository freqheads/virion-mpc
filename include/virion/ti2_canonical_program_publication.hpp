#pragma once

#include "ti2_canonical_program_builder.hpp"
#include "ti2_canonical_startup.hpp"

namespace virion::ti2::canonical_program_publication {
namespace builder=canonical_program_builder;
namespace startup=canonical_startup;
namespace cm=canonical_memory;
using Phase=builder::Phase;
using Plan=canonical_graph_construction::Plan;
using Word=cm::Word;

struct Key {
    unsigned program=0;
    Word identity=0;
    std::uint64_t generation=0; // caller's allocation lifetime, including address reuse
    bool operator==(const Key& other)const noexcept {
        return program==other.program&&identity==other.identity&&generation==other.generation;
    }
};
enum class Status {applied,invalidInput,ownerMismatch,missingWord,invalidSequence,invalidManifest,
                   unsupportedPublication,builderRejected,bankRejected};
struct Result {
    Status status=Status::applied;
    startup::Status bankStatus=startup::Status::applied;
    builder::Issue builderIssue{};
    explicit operator bool()const noexcept{return status==Status::applied;}
};

// One retained descriptor allocation. The caller lives on the executing DSP
// thread and owns this slot and its physical RAM for the entire allocation
// lifetime. Reserve the metadata slot before constructing the actual graphs.
// Destroy it after the actual removal/reclaim. Neither an editor preset change
// nor another program becoming active retires this slot.
class Owner final {
public:
    Owner()=default;
    Owner(const Owner&)=delete;
    Owner& operator=(const Owner&)=delete;

    Result bind(const startup::Owner& bank,Key key)noexcept {
        if(bank_||!bank.heapReady()||!key.generation||
           key.program<cm::Owner::externalBegin||key.program>cm::Owner::end-0x3f||
           !wave_cache::word(key.identity))return {Status::invalidInput};
        const auto identity=bank.read(cm::Area::x,key.program+2);
        const auto state=bank.read(cm::Area::x,key.program+3);
        if(!identity||!state)return {Status::missingWord};
        if(*identity!=key.identity)return {Status::ownerMismatch};
        if(*state!=0x80000||!plan_.initialize(key.program,key.identity))return {Status::invalidSequence};
        bank_=&bank;key_=key;return {};
    }

    // The existing builder uses this manifest while staging construction. It
    // is deliberately separate from the finished-plan scheduler lookup.
    const Plan* buildPlan(const startup::Owner& bank,Key key)const noexcept {
        return matches(bank,key)&&!complete_?&plan_:nullptr;
    }
    const Plan* activePlan(const startup::Owner& bank,Key key)const noexcept {
        return matches(bank,key)&&ready_?&plan_:nullptr;
    }

    // Commit only the graph-related builder steps. Other prefixes, timing,
    // DMA-backed workspace release and retirement belong to the scheduler.
    // Stage from the same bank immediately before publication on that bank's
    // owning thread. An older Output cannot be passed back to this entry.
    Result step(startup::Owner& bank,Key key,builder::Cursor& cursor,
                builder::Programs& programs,const source_bindings::Resources& sources,
                builder::Scratch& scratch,builder::Output& pending)noexcept {
        const auto check=context(bank,key,cursor.phase);
        if(!check)return check;
        const auto read=[&](builder::Space area,unsigned at){return bank.read(area,at);};
        const auto writable=[&](unsigned at){return bank.memory().writableKey(at);};
        const auto programWritable=[&](unsigned at){return bank.memory().writable(cm::Area::p,at);};
        const auto issue=builder::step(cursor,*bank.resourceManager(),sources,&plan_,programs,
                                      read,writable,programWritable,scratch,pending);
        if(!issue)return {Status::builderRejected,startup::Status::applied,issue};
        return publish(bank,key,cursor,programs,pending);
    }

private:
    friend struct PublicationTestAccess;

    Result context(const startup::Owner& bank,Key key,Phase phase)const noexcept {
        if(!matches(bank,key))return {Status::ownerMismatch};
        if(!bank.heapReady()||complete_||phase!=expected_)return {Status::invalidSequence};
        const auto current=bank.read(cm::Area::x,0x54132);
        const auto loaded=bank.read(cm::Area::x,0x54133);
        const auto builderProgram=bank.read(cm::Area::x,0x550a5);
        const auto identity=bank.read(cm::Area::x,0x1f3a);
        if(!current||!loaded||!builderProgram||!identity)return {Status::missingWord};
        if(*current!=Word(key.program)||*loaded!=Word(key.program)||
           *builderProgram!=Word(key.program)||*identity!=key.identity)
            return {Status::ownerMismatch};
        return {};
    }

    Result publish(startup::Owner& bank,Key key,builder::Cursor& cursor,
                   builder::Programs& programs,const builder::Output& pending)noexcept {
        const auto check=context(bank,key,cursor.phase);
        if(!check)return check;
        if(pending.commands.size()||pending.programs.writes.size()||programs.writes.size())
            return {Status::unsupportedPublication};
        const auto& writes=pending.plan.writes;
        for(std::size_t i=0;i<writes.size();++i) {
            const auto* store=writes.at(i);
            if(!store||!bank.memory().writableKey(store->address))return {Status::unsupportedPublication};
        }

        const bool building=expected_==Phase::constructControl||expected_==Phase::constructAudio;
        if(building!=pending.graph.has_value())return {Status::invalidManifest};
        if(pending.cursor.phase!=(expected_==Phase::storageAudio?Phase::finish5512B:Phase::resume550C0))
            return {Status::invalidSequence};
        if(building) {
            const auto& graph=*pending.graph;
            if(!graph.prepared||graph.program!=key.program||graph.identity!=key.identity)
                return {Status::invalidManifest};
            const bool control=expected_==Phase::constructControl;
            for(unsigned index=control?0u:2u;index<(control?2u:3u);++index)
                if(!validManifest(graph,index,writes))return {Status::invalidManifest};
        }
        bool activated=false;
        if(expected_==Phase::finish5512B) {
            const auto previous=bank.read(cm::Area::x,0x1f3b);
            if(!previous)return {Status::missingWord};
            const auto state=writes.latest(0x1f3b);
            if(*previous==0x10000) {
                // P54259 returns early for a stop during the paused build.
                if(state)return {Status::invalidSequence};
            } else {
                if(!state||(*state!=0x70000&&*state!=0x50000))return {Status::invalidSequence};
                activated=true;
            }
        }

        // These builder phases do not issue or consume DMA events. Keep the
        // retained DMA owner and forward the exact ordered CPU writes, with
        // on-chip P stores and external P/X aliases in the same journal.
        const auto published=bank.publish(writes);
        if(published!=startup::Status::applied)return {Status::bankRejected,published};
        // No admission, dependency calls or fallible operations after RAM
        // publication. The serialized caller observes the new metadata and
        // its corresponding RAM/code together at this boundary.
        switch(expected_) {
        case Phase::constructControl:
            install(*pending.graph,0);install(*pending.graph,1);expected_=Phase::constructAudio;break;
        case Phase::constructAudio:
            install(*pending.graph,2);expected_=Phase::censusControl;break;
        case Phase::censusControl:expected_=Phase::censusAudio;break;
        case Phase::censusAudio:expected_=Phase::storageControl;break;
        case Phase::storageControl:expected_=Phase::storageAudio;break;
        case Phase::storageAudio:expected_=Phase::finish5512B;break;
        case Phase::finish5512B:complete_=true;ready_=activated;break;
        default:break;
        }
        cursor=pending.cursor;
        programs=pending.programs;
        return {};
    }

    bool matches(const startup::Owner& bank,Key key)const noexcept {
        return bank_==&bank&&key_==key;
    }
    static bool validManifest(const Plan& plan,unsigned index,const wave_cache::Writes& writes)noexcept {
        // Same threaded-record subset as canonical_compiled_fx::prepare.
        // Construction with a direct token may emit a different record shape.
        constexpr std::array<unsigned,3> rootCells{{0x1f64,0x1f67,0x1f6a}};
        constexpr std::array<unsigned,3> continuations{{0xe1e,0xf60,0xe85}};
        const auto root=writes.latest(rootCells[index]),length=writes.latest(rootCells[index]+1);
        if(!root||!length||*root<0||unsigned(*root)>=cm::Owner::end||*length<1||
           unsigned(*length)>cm::Owner::end-unsigned(*root)||
           unsigned(*length)>descriptor_compiler::maximumWords)return false;
        const auto& emitted=plan.graphs[index];
        if(!plan.emitted[index]||!emitted.nodeCount||emitted.nodeCount>emitted.nodes.size()||
           emitted.sourceCount>emitted.sources.size()||emitted.wrapperCount>emitted.wrappers.size())
            return false;
        unsigned at=unsigned(*root),end=at+unsigned(*length);
        for(unsigned i=0;i<emitted.nodeCount;++i) {
            const auto& node=emitted.nodes[i];
            if(at>=end||!node.hasRuntime||node.record!=at||node.arguments!=at+1||
               node.count>end-node.arguments||writes.latest(at)!=node.runtime)return false;
            const bool last=i+1==emitted.nodeCount;
            if(node.stop!=last)return false;
            if(last&&(node.descriptor!=descriptor_compiler::terminator||node.constructor!=0x54c1b||node.count!=1||
               node.runtime!=Word(continuations[index])||
               writes.latest(node.arguments)!=Word(descriptor_compiler::terminator)))return false;
            at=node.arguments+node.count;
        }
        return at==end;
    }
    void install(const Plan& graph,unsigned index)noexcept {
        plan_.graphs[index]=graph.graphs[index];
        plan_.emitted[index]=true;
    }

    const startup::Owner* bank_=nullptr;
    Key key_{};
    Plan plan_;
    Phase expected_=Phase::constructControl;
    bool complete_=false,ready_=false;
};
} // namespace virion::ti2::canonical_program_publication
