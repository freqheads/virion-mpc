#include "virion/ti2_canonical_buffer_cache.hpp"
#include "virion/ti2_canonical_program_supervisor.hpp"
#include "allocation_probe.hpp"
#include <virion/ti2_canonical_memory.hpp>
#include <cassert>
#include <iostream>
#include <memory>
namespace c=virion::ti2::canonical_buffer_cache;
namespace cm=virion::ti2::canonical_memory;
namespace supervisor=virion::ti2::canonical_program_supervisor;
// Synthetic dependency contracts exercise composition and rollback only;
// these callbacks do not represent recovered P5FBAB or P545FE processing.
struct TailFixture:supervisor::Reject {
    bool reject=true;unsigned visits=0;
    template<class Read,class Writes>supervisor::Status operator()(unsigned entry,c::Registers&,const Read&,Writes& writes)noexcept {
        assert(entry==0x5fbab);++visits;
        return writes.stage(0x55248,0)?supervisor::Status::applied:supervisor::Status::capacity;
    }
    template<class Read,class Writes>supervisor::Status segment(unsigned entry,unsigned end,c::Registers& r,const Read&,Writes& writes)noexcept {
        assert(entry==0x545fe&&end==0x5385f&&r.r[0]==0x79602);
        assert(writes.latest(0x5cc3e)==0x70000&&writes.latest(0x1001000)==100);
        ++visits;return reject?supervisor::Status::unsupportedCall:supervisor::Status::applied;
    }
};
static bool same(const c::Registers& a,const c::Registers& b){return a.r==b.r&&a.m==b.m&&a.n==b.n&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}
int main(){
    cm::Owner memory;assert(memory.prepare(nullptr,0)==cm::Status::applied);
    const auto seed=[&](cm::Area area,unsigned address,int value){assert(memory.write(area,address,value)==cm::Status::applied);};
    for(auto pair:std::array<std::array<int,2>,11>{{{{1,0}},{{6,0}},{{0x54131,0x70000}},{{0x54133,0}},{{0x55248,0x400000}},{{0x5cc3e,0}},{{0x70001,0}},{{0x70006,20}},{{0x70018,0x78000}},{{0x70019,0x79000}},{{0x54132,0}}}})seed(cm::Area::x,unsigned(pair[0]),pair[1]);
    seed(cm::Area::x,0x1f3e,0); // Literal discarded weight read after select113 maps null to the loaded slot.
    for(unsigned i=0;i<0x602;++i){seed(cm::Area::x,0x78000+i,int(i+100));seed(cm::Area::x,0x79000+i,-int(i+200));}
    c::Registers initial;initial.m.fill(0xffffff);initial.r.fill(0x12345);initial.n.fill(17);
    initial.a=123;initial.b=-456;initial.x0=0x2468;initial.y0=0x1357;
    unsigned missing=0xffffffffu;std::optional<unsigned> observedMissing;
    const auto read=[&](c::Space space,unsigned address)->std::optional<int>{const auto key=cm::Owner::key(cm::Area(unsigned(space)),address);auto value=key&&*key==missing?std::nullopt:memory.read(space,address);if(!value)observedMissing=key;return value;};
    auto q=initial;auto writes=std::make_unique<c::Journal>();
    assert(writes->stage(0x55248,0)); // Pending caller CPU word overrides the base gate.
    const auto before=*writes;const auto beforeRegisters=q;
    missing=0x78601;assert(c::process(q,read,*writes)==c::Status::missingWord);
    assert(observedMissing==missing);
    assert(same(q,beforeRegisters)&&writes->size()==before.size()&&writes->latest(0x55248)==0);
    missing=0xffffffffu;observedMissing.reset();assert(c::process(q,read,*writes,1)==c::Status::budgetExceeded);
    assert(!observedMissing);
    assert(same(q,beforeRegisters)&&writes->size()==before.size());
    // A preceding native dependency can supply the gate through the caller's
    // pending transaction. A later rejected segment rolls back all three.
    TailFixture dependencies;auto tailRegisters=initial;auto tailWrites=std::make_unique<c::Journal>();
    assert(tailWrites->stage(7,9));
    auto tail=supervisor::process(0x53859,tailRegisters,read,*tailWrites,dependencies);
    assert(tail.status==supervisor::Status::unsupportedCall&&tail.endpoint==0x545fe);
    assert(same(tailRegisters,initial)&&tailWrites->size()==1&&tailWrites->latest(7)==9&&!dependencies.visits);
    missing=0x78601;observedMissing.reset();
    tail=supervisor::process(0x53859,tailRegisters,read,*tailWrites,dependencies);
    assert(tail.status==supervisor::Status::missingWord&&tail.endpoint==0x5cc42&&observedMissing==missing);
    assert(same(tailRegisters,initial)&&tailWrites->size()==1&&!dependencies.visits);
    missing=0xffffffffu;dependencies.reject=false;
    tail=supervisor::process(0x53859,tailRegisters,read,*tailWrites,dependencies);
    assert(tail&&tail.nextEntry==0x5385f&&dependencies.visits==2&&tailWrites->latest(7)==9);
    assert(tailWrites->latest(0x5cc3e)==0x70000&&tailWrites->latest(0x1001000)==100);
    assert(!memory.read(cm::Area::y,0x1000));
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(q,read,*writes)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
    assert(q.r[1]==0x70000&&q.r[6]==0x1c00&&q.r[0]==0x79602);
    assert(writes->latest(0x5cc3e)==0x70000&&writes->latest(0x70018)==0x1000&&writes->latest(0x70019)==0x1600);
    assert(writes->latest(0x1000000u|0x1000)==100&&writes->latest(0x1000000u|0x1600)==-200);
    assert(q.a==c::I(-int(0x600+200))*0x1000000&&q.b==c::I(-int(0x601+200))*0x1000000);
    assert(!memory.read(cm::Area::y,0x1000)); // Caller publishes explicitly.
    assert(memory.publish(*writes)==cm::Status::applied&&memory.read(cm::Area::y,0x1000)==100);
    seed(cm::Area::x,0x55248,0x400000);
    // Gated service still reads the cached-identity operand before returning.
    q=initial;writes->clear();missing=0x5cc3e;
    assert(c::process(q,read,*writes)==c::Status::missingWord&&same(q,initial)&&!writes->size());
    missing=0xffffffffu;
    auto full=std::make_unique<c::Journal>();assert(full->stage(0x55248,0));
    for(unsigned i=1;i<full->capacity()-10;++i)assert(full->stage(0x90000+i,0));
    // Restore an independently constructed cold descriptor; the real previous
    // publication intentionally changed its identity and on-chip addresses.
    seed(cm::Area::x,0x5cc3e,0);seed(cm::Area::x,0x70018,0x78000);seed(cm::Area::x,0x70019,0x79000);
    q=initial;const auto count=full->size();
    assert(c::process(q,read,*full)==c::Status::capacity&&same(q,initial)&&full->size()==count);
    writes->clear();q=initial;assert(c::process(q,read,*writes)==c::Status::applied&&!writes->size());
    assert(q.a==c::I(0x400000)*0x1000000&&q.x0==0x400000&&q.r[1]==0);
    q=initial;assert(c::process(q,read,*writes,0)==c::Status::invalidInput&&same(q,initial));
    std::cout<<"PASS native P5CC42 pending reads, actual discarded prefetch, explicit publication, CPU gate, budget/missing/capacity rollback and zero allocations; synthetic contract fixture\n";
}
