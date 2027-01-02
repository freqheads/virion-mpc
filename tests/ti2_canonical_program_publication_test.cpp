#include "virion/ti2_canonical_program_publication.hpp"
#include "allocation_probe.hpp"

#include <cassert>
#include <iostream>
#include <memory>

namespace virion::ti2::canonical_program_publication {
struct PublicationTestAccess {
    static Result publish(Owner& slot,startup::Owner& bank,Key key,builder::Cursor& cursor,
                          builder::Programs& programs,const builder::Output& pending) noexcept {
        return slot.publish(bank,key,cursor,programs,pending);
    }
};
}

namespace p=virion::ti2::canonical_program_publication;
namespace b=p::builder;
namespace s=p::startup;
namespace cm=p::cm;
namespace ti=virion::ti2;
using cm::Area;
using b::Phase;
using p::Status;

namespace {
constexpr p::Key first{0x6f800,0x110000,1};
constexpr p::Key successor{0x6f880,0x110000,2};
constexpr p::Key stopped{0x6fa00,0x130000,3};
constexpr std::array<unsigned,3> roots{{0x1f64,0x1f67,0x1f6a}};
constexpr std::array<unsigned,3> returns{{0xe1e,0xf60,0xe85}};
constexpr std::array<Phase,7> phases{{Phase::constructControl,Phase::constructAudio,
    Phase::censusControl,Phase::censusAudio,Phase::storageControl,Phase::storageAudio,
    Phase::finish5512B}};

// Same cold allocator header/startup cells as the canonical startup test.
void initialize(s::Owner& bank) {
    constexpr cm::Seed seeds[]={{Area::p,0xd0c,0x84},{Area::p,0x53c3b,0x60f400},
        {Area::x,0x53b03,0x53983},{Area::x,0x53b04,0x53983},{Area::x,0x53b05,0x53b03},
        {Area::p,0x53c40,0x6f8bd},{Area::p,0x53c43,0x50743},{Area::y,0x16,1},
        {Area::y,0x4d,-7},{Area::x,0x57d08,65536}};
    assert(bank.freshOsTirusAllocation()==s::Status::applied);
    assert(bank.load(seeds,std::size(seeds))==s::Status::applied);
    assert(bank.initializeHeap()==s::Status::applied);
}

void select(s::Owner& bank,p::Key key,unsigned loaded,unsigned builderProgram) {
    ti::source_bindings::Journal journal;
    assert(journal.stage(0x54132,p::Word(key.program)));
    assert(journal.stage(0x54133,p::Word(loaded)));
    assert(journal.stage(0x550a5,p::Word(builderProgram)));
    assert(journal.stage(0x1f3a,key.identity));
    assert(bank.publish(journal)==s::Status::applied);
}

void descriptor(s::Owner& bank,p::Key key) {
    ti::source_bindings::Journal journal;
    assert(journal.stage(key.program+2,key.identity));
    assert(journal.stage(key.program+3,0x80000));
    assert(bank.publish(journal)==s::Status::applied);
}

void schedulePhase(b::Cursor& cursor,Phase phase) {
    cursor.phase=phase;
    cursor.registers.m.fill(0xffffff);
    cursor.registers.r[7]=0x4a800;
}

void stageGraph(b::Output& pending,const p::Plan& previous,unsigned index,unsigned record) {
    if(!pending.graph)pending.graph=previous;
    auto& graph=pending.graph->graphs[index];
    graph.nodeCount=1;
    graph.nodes[0]={ti::descriptor_compiler::terminator,0x54c1b,record,record+1,1,
                    ti::descriptor_compiler::noSource,p::Word(returns[index]),true,true};
    pending.graph->emitted[index]=true;
    auto& writes=pending.plan.writes;
    assert(writes.stage(roots[index],p::Word(record)));
    assert(writes.stage(roots[index]+1,2));
    assert(writes.stage(record,p::Word(returns[index])));
    assert(writes.stage(record+1,ti::descriptor_compiler::terminator));
}

void stage(s::Owner& bank,p::Owner& slot,p::Key key,const b::Cursor& cursor,
           const b::Programs& programs,b::Output& pending,p::Word activation) {
    pending.cursor=cursor;
    pending.cursor.phase=cursor.phase==Phase::storageAudio?Phase::finish5512B:Phase::resume550C0;
    pending.cursor.registers.x1=12345;
    pending.plan.writes.clear();
    pending.plan.manager=*bank.resourceManager();
    pending.commands.clear();
    pending.graph.reset();
    pending.programs=programs;
    if(cursor.phase==Phase::constructControl) {
        const auto& plan=*slot.buildPlan(bank,key);
        stageGraph(pending,plan,0,key.program+0x40);
        stageGraph(pending,plan,1,key.program+0x42);
        assert(pending.plan.writes.stage(*cm::Owner::key(Area::p,0x1250),0x200));
        assert(pending.plan.writes.stage(0x72000,0x1251));
        assert(pending.plan.writes.stage(*cm::Owner::key(Area::p,0x1251),123));
        assert(pending.plan.writes.stage(*cm::Owner::key(Area::p,0x72001),456));
        assert(pending.plan.writes.stage(0x72001,789));
        pending.programs.stores+=3;
    } else if(cursor.phase==Phase::constructAudio) {
        stageGraph(pending,*slot.buildPlan(bank,key),2,key.program+0x44);
    } else if(cursor.phase==Phase::finish5512B) {
        assert(pending.plan.writes.stage(0x550a7,7));
        if(activation)assert(pending.plan.writes.stage(0x1f3b,activation));
    } else {
        assert(pending.plan.writes.stage(0x1f7a,p::Word(cursor.phase)));
    }
}

p::Result publish(p::Owner& slot,s::Owner& bank,p::Key key,b::Cursor& cursor,
                  b::Programs& programs,const b::Output& pending) {
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    const auto result=p::PublicationTestAccess::publish(slot,bank,key,cursor,programs,pending);
    allocation_probe::trackAllocations=false;
    assert(allocation_probe::allocations==0);
    return result;
}

void verifyRejected(p::Owner& slot,s::Owner& bank,p::Key correctKey,p::Key requestedKey,
                    b::Cursor& cursor,b::Programs& programs,const b::Output& pending,
                    Status expected,s::Owner* wrongBank=nullptr) {
    auto& target=wrongBank?*wrongBank:bank;
    const auto before=target;
    const auto cursorBefore=cursor;
    const auto storesBefore=programs.stores;
    const auto detachedBefore=programs.writes.size();
    const auto manifest=slot.buildPlan(bank,correctKey)->emitted;
    const auto result=publish(slot,target,requestedKey,cursor,programs,pending);
    assert(result.status==expected);
    if(expected==Status::bankRejected)assert(result.bankStatus==s::Status::invalidState);
    assert(cursor.phase==cursorBefore.phase&&cursor.release==cursorBefore.release);
    assert(cursor.registers.r==cursorBefore.registers.r&&cursor.registers.n==cursorBefore.registers.n&&
           cursor.registers.m==cursorBefore.registers.m&&cursor.registers.x1==cursorBefore.registers.x1);
    assert(programs.stores==storesBefore&&programs.writes.size()==detachedBefore);
    assert(!slot.activePlan(bank,correctKey)&&slot.buildPlan(bank,correctKey)->emitted==manifest);
    for(std::size_t i=0;i<pending.plan.writes.size();++i) {
        const auto store=*pending.plan.writes.at(i);
        const auto area=Area(store.address>>24);
        const auto address=store.address&0xffffffu;
        assert(before.read(area,address)==target.read(area,address));
    }
    const auto& previous=*before.resourceManager();
    const auto& current=*target.resourceManager();
    assert(previous.free.total==current.free.total&&previous.free.end==current.free.end&&
           previous.dma.issue==current.dma.issue);
}

void finish(p::Owner& slot,s::Owner& bank,p::Key key,b::Cursor& cursor,b::Programs& programs,
            b::Output& pending,std::size_t firstPhase,p::Word activation) {
    for(auto index=firstPhase;index<phases.size();++index) {
        assert(!slot.activePlan(bank,key));
        schedulePhase(cursor,phases[index]);
        stage(bank,slot,key,cursor,programs,pending,activation);
        assert(publish(slot,bank,key,cursor,programs,pending));
        assert(cursor.phase==pending.cursor.phase&&cursor.registers.x1==12345);
    }
    assert(!slot.buildPlan(bank,key));
    assert(bool(slot.activePlan(bank,key))==bool(activation));
}

// Same synthetic template resource and relocation descriptor as the existing
// canonical graph-construction test. The recipe emits no oscillator audio.
ti::source_bindings::Resources sourceTemplates() {
    using Resources=ti::source_bindings::Resources;
    constexpr std::array<unsigned,8> header{{0x42445356,1,8,13,0x567c9,7,0x57da5,0x57dc4}};
    constexpr std::array<unsigned,8> wrappers{{0x567d3,0x569f9,0x567ea,0x56814,
                                               0x5685f,0x568ed,0x568a2,0x56973}};
    constexpr std::array<unsigned,8> masks{{0x1000,0x1017,0x1f0b,0x1f8f,0x1f4b,0x1feb,0x1f4b,0x1feb}};
    std::array<unsigned char,Resources::byteSize> bytes{};
    std::size_t cursor=0;
    const auto emit=[&](unsigned value) {
        for(unsigned shift=0;shift<32;shift+=8)bytes[cursor++]=static_cast<unsigned char>(value>>shift);
    };
    for(const auto word:header)emit(word);
    for(unsigned model=0;model<wrappers.size();++model) {
        const auto body=wrappers[model]+5;
        emit(model);
        emit(wrappers[model]);
        emit(body);
        for(unsigned port=0;port<13;++port) {
            const auto tag=port==12?0xa80000u:port==10?0x980000u:0x900000u;
            emit(tag|((masks[model]&(1u<<port))?body+port:0u));
        }
    }
    const auto sources=Resources::parse(bytes.data(),bytes.size());
    assert(sources);
    return *sources;
}

void nativeBuilder() {
    constexpr p::Key key{0x6f700,0x110000,4};
    s::Owner bank;
    initialize(bank);
    assert(bank.bootstrapCompiler()==s::Status::applied);
    descriptor(bank,key);
    select(bank,key,key.program,key.program);
    constexpr std::array<std::pair<unsigned,p::Word>,17> fixture{{
        {0x1f63,0x6f100},{0x1f66,0x6f100},{0x1f69,0x6f100},{0x1f3b,0x80000},
        {0x6f100,0x6f140},{0x6f101,11},{0x6f102,22},{0x6f103,0x54c22},
        {0x6f140,0x6f160},{0x6f141,0x5678c},{0x6f143,2},
        {0x6f160,1},{0x6f161,2},{0x6f162,3},
        {0x54c23,0x54c1b},{0x57d05,0x57cfd},{0x57d06,0x57cff}}};
    ti::source_bindings::Journal words;
    for(const auto& cell:fixture)assert(words.stage(cell.first,cell.second));
    assert(words.stage(0x57cfd,0x124c)&&words.stage(0x57cfe,64));
    assert(bank.publish(words)==s::Status::applied);

    auto slot=std::make_unique<p::Owner>();
    auto pending=std::make_unique<b::Output>();
    auto scratch=std::make_unique<b::Scratch>();
    assert(slot->bind(bank,key));
    const auto sources=sourceTemplates();
    b::Cursor cursor;
    b::Programs programs;
    for(const auto phase:phases) {
        schedulePhase(cursor,phase);
        assert(!slot->activePlan(bank,key));
        allocation_probe::allocations=0;
        allocation_probe::trackAllocations=true;
        const auto result=slot->step(bank,key,cursor,programs,sources,*scratch,*pending);
        allocation_probe::trackAllocations=false;
        if(!result)std::cerr<<"builder phase="<<unsigned(phase)<<" publication="<<unsigned(result.status)
            <<" builder="<<unsigned(result.builderIssue.status)<<" entry="<<std::hex
            <<result.builderIssue.entry<<std::dec<<'\n';
        assert(result&&allocation_probe::allocations==0);
        if(phase==Phase::constructControl) {
            const auto& journal=pending->plan.writes;
            auto debug=journal.size(),patch=debug,body=debug;
            for(std::size_t i=0;i<journal.size();++i) {
                const auto& store=*journal.at(i);
                if(store.address==*cm::Owner::key(Area::p,0x124c))debug=i;
                if(store.address==0x6f140&&store.value==0x124d)patch=i;
                if(store.address==*cm::Owner::key(Area::p,0x124d))body=i;
            }
            assert(debug<patch&&patch<body);
            assert(bank.read(Area::p,0x124d)==1&&bank.read(Area::x,0x124d)==0);
            assert(bank.read(Area::x,0x6f140)==0x124d&&programs.stores==4);
        }
    }
    assert(slot->activePlan(bank,key)&&!slot->buildPlan(bank,key));
    assert(bank.read(Area::x,0x1f3b)==0x70000&&programs.stores==4);
    std::cout<<"PASS seven native builder phases on a real canonical heap, including combined code relocation\n";
}
}

int main() {
    s::Owner bank;
    initialize(bank);
    descriptor(bank,first);
    descriptor(bank,successor);
    descriptor(bank,stopped);
    select(bank,first,first.program,first.program);

    auto oldSlot=std::make_unique<p::Owner>();
    const p::Key wrongIdentity{first.program,first.identity+1,first.generation};
    const p::Key wrongGeneration{first.program,first.identity,first.generation+1};
    assert(oldSlot->bind(bank,wrongIdentity).status==Status::ownerMismatch);
    assert(oldSlot->bind(bank,first));
    auto pending=std::make_unique<b::Output>();
    b::Cursor cursor;
    b::Programs programs;
    schedulePhase(cursor,Phase::constructControl);
    stage(bank,*oldSlot,first,cursor,programs,*pending,0);
    unsigned rejections=0;
    const auto rejected=[&](Status status,p::Key key=first,s::Owner* wrongBank=nullptr) {
        verifyRejected(*oldSlot,bank,first,key,cursor,programs,*pending,status,wrongBank);
        ++rejections;
    };
    const auto alien=std::make_unique<s::Owner>(bank);
    rejected(Status::ownerMismatch,first,alien.get());
    rejected(Status::ownerMismatch,wrongGeneration);
    select(bank,first,successor.program,first.program);
    rejected(Status::ownerMismatch);
    select(bank,first,first.program,successor.program);
    rejected(Status::ownerMismatch);
    select(bank,first,first.program,first.program);
    schedulePhase(cursor,Phase::constructAudio);
    rejected(Status::invalidSequence);
    schedulePhase(cursor,Phase::constructControl);
    pending->graph->graphs[1].nodes[0].arguments+=1;
    rejected(Status::invalidManifest);
    stage(bank,*oldSlot,first,cursor,programs,*pending,0);
    assert(pending->programs.writes.stage(0x1251,12));
    rejected(Status::unsupportedPublication);
    pending->programs.writes.clear();
    assert(pending->commands.stage(0x10ffff,12));
    rejected(Status::unsupportedPublication);
    pending->commands.clear();

    // The journal keys are writable, but the forwarded end points outside
    // the free-table region. Nothing may commit if the real bank rejects it.
    assert(pending->plan.writes.stage(0x53b04,0xc0000));
    rejected(Status::bankRejected);
    stage(bank,*oldSlot,first,cursor,programs,*pending,0);
    assert(publish(*oldSlot,bank,first,cursor,programs,*pending));
    assert(programs.stores==3&&programs.writes.size()==0);
    assert(bank.read(Area::p,0x1251)==123&&bank.read(Area::x,0x1251)==0);
    assert(bank.read(Area::p,0x72001)==789&&bank.read(Area::x,0x72001)==789);
    finish(*oldSlot,bank,first,cursor,programs,*pending,1,0x70000);
    const auto* retained=oldSlot->activePlan(bank,first);
    assert(retained->emitted[0]&&retained->emitted[1]&&retained->emitted[2]);
    assert(!oldSlot->activePlan(bank,wrongGeneration));

    auto newSlot=std::make_unique<p::Owner>();
    assert(newSlot->bind(bank,successor));
    select(bank,successor,successor.program,successor.program);
    finish(*newSlot,bank,successor,cursor,programs,*pending,0,0x50000);
    const auto* replacement=newSlot->activePlan(bank,successor);
    assert(replacement&&retained!=replacement&&oldSlot->activePlan(bank,first)==retained);
    assert(!oldSlot->activePlan(bank,successor)&&!newSlot->activePlan(bank,first));
    for(unsigned index=0;index<roots.size();++index) {
        const auto oldRecord=retained->graphs[index].nodes[0].record;
        const auto newRecord=replacement->graphs[index].nodes[0].record;
        assert(oldRecord!=newRecord);
        assert(bank.read(Area::x,oldRecord)==p::Word(returns[index]));
        assert(bank.read(Area::x,newRecord)==p::Word(returns[index]));
    }

    auto stoppedSlot=std::make_unique<p::Owner>();
    assert(stoppedSlot->bind(bank,stopped));
    select(bank,stopped,stopped.program,stopped.program);
    ti::source_bindings::Journal stop;
    assert(stop.stage(0x1f3b,0x10000)&&bank.publish(stop)==s::Status::applied);
    finish(*stoppedSlot,bank,stopped,cursor,programs,*pending,0,0);
    assert(bank.read(Area::x,0x1f3b)==0x10000&&bank.read(Area::x,0x550a7)==7);

    assert(rejections==9);
    std::cout<<"PASS three program lifetimes, two independently retained manifests, stopped finish, "
                "ordered combined P/X writes and "<<rejections<<" atomic rejection cases with zero allocations\n";
    nativeBuilder();
}
