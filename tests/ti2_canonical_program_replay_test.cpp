#include "virion/ti2_canonical_program_supervisor.hpp"
#include "virion/ti2_canonical_memory.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
namespace p=virion::ti2::canonical_program_supervisor;
namespace cm=virion::ti2::canonical_memory;
static bool same(const p::Registers& a,const p::Registers& b) {
    return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.a==b.a&&a.b==b.b&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1;
}
int main() {
    cm::Owner memory;assert(memory.prepare(nullptr,0)==cm::Status::applied);
    const auto seed=[&](unsigned at,int word){assert(memory.write(cm::Area::x,at,word)==cm::Status::applied);};
    seed(0x545fb,0);seed(0x54131,0x70000);
    unsigned missing=0xffffffffu;std::optional<unsigned> observedMissing;
    const auto read=[&](p::Space area,unsigned at)->std::optional<int>{const auto key=cm::Owner::key(cm::Area(unsigned(area)),at);auto value=key&&*key==missing?std::nullopt:memory.read(area,at);if(!value)observedMissing=key;return value;};
    p::Registers initial;initial.m.fill(0xffffff);initial.r.fill(0x12345);initial.n.fill(17);
    initial.a=123;initial.b=-456;initial.x0=789;initial.x1=1011;initial.y0=1213;initial.y1=1415;
    auto q=initial;auto writes=std::make_unique<p::Journal>();p::Reject dependencies;
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    auto result=p::process(0x545fe,q,read,*writes,dependencies);
    allocation_probe::trackAllocations=false;
    assert(result&&result.nextEntry==0x5385f&&!allocation_probe::allocations&&!observedMissing);
    // Original TEQ/MOVE retain the earlier TST condition: selecting a nonnull
    // head records it for a later invocation, without loading/executing it now.
    assert(writes->latest(0x545fb)==0x70000&&writes->latest(0x545fc)==0);
    assert(q.r==initial.r&&q.a==p::I(0x70000)*0x1000000&&memory.read(cm::Area::x,0x545fb)==0);
    q=initial;writes->clear();assert(writes->stage(0x545fb,-1));observedMissing.reset();
    result=p::process(0x545fe,q,read,*writes,dependencies);
    assert(result&&result.nextEntry==0x5385f&&!observedMissing&&q.a==-p::I(0x1000000)&&q.x0==0&&q.r==initial.r);
    // A later missing program-list operand rolls back the already staged
    // clear of545FC, preserving the caller's independent pending write.
    q=initial;writes->clear();assert(writes->stage(7,9));missing=0x54131;
    assert(p::process(0x545fe,q,read,*writes,dependencies).status==p::Status::missingWord&&observedMissing==missing);
    assert(same(q,initial)&&writes->size()==1&&writes->latest(7)==9);
    missing=0xffffffffu;observedMissing.reset();seed(0x545fb,0x70000);seed(0x54133,0x70000);seed(0x1f3b,0x80000);
    q=initial;writes->clear();result=p::process(0x545fe,q,read,*writes,dependencies);
    assert(result&&result.nextEntry==0x5385f&&!observedMissing&&writes->latest(0x54132)==0x70000&&writes->latest(0x545fc)==0);
    // P5442F zeros the actual copied work bank and allocates its linked
    // header/data through the existing native allocator, rather than assigning
    // a synthetic native voice index or inventing a resource address.
    seed(0x53b03,0x53983);seed(0x53b04,0x53985);seed(0x53b06,64);
    seed(0x53983,0x88000);seed(0x53984,64);
    q=initial;writes->clear();assert(writes->stage(7,9));missing=0x53b06;
    assert(p::process(0x5442f,q,read,*writes,dependencies).status==p::Status::missingWord&&observedMissing==missing);
    assert(same(q,initial)&&writes->size()==1&&writes->latest(7)==9);
    missing=0xffffffffu;observedMissing.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    result=p::process(0x5442f,q,read,*writes,dependencies);
    allocation_probe::trackAllocations=false;
    assert(result&&!allocation_probe::allocations&&!observedMissing);
    assert(writes->latest(0x54135)==0x88002&&writes->latest(0x1f8a)==0x88000);
    assert(writes->latest(0x88000)==0x17&&writes->latest(0x88001)==0&&writes->latest(0x53b06)==41);
    for(unsigned at=0x1f77;at<=0x1f8b;++at)if(at!=0x1f8a)assert(writes->latest(at)==0);
    assert(!memory.read(cm::Area::x,0x54135));assert(memory.publish(*writes)==cm::Status::applied);
    assert(memory.read(cm::Area::x,0x54135)==0x88002&&memory.read(cm::Area::x,0x88000)==0x17);
    auto full=std::make_unique<p::Journal>();
    for(unsigned i=0;i<full->capacity()-20;++i)assert(full->stage(0x90000+i,0));
    q=initial;const auto size=full->size();
    assert(p::process(0x5442f,q,read,*full,dependencies).status==p::Status::capacity&&same(q,initial)&&full->size()==size);
    std::cout<<"PASS native replay null-head deferral, negative/loaded boundaries, pending reads, continuation, fresh linked-work allocation, explicit publication, complete missing/capacity rollback and zero allocations; synthetic contracts\n";
}
