#include "virion/ti2_canonical_quality.hpp"
#include <virion/ti2_canonical_memory.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
namespace c=virion::ti2::canonical_quality;
namespace cm=virion::ti2::canonical_memory;
static bool same(const c::Registers& a,const c::Registers& b) {
    return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.a==b.a&&a.b==b.b&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1;
}
int main() {
    cm::Owner memory;assert(memory.prepare(nullptr,0)==cm::Status::applied);
    const auto seed=[&](cm::Area area,unsigned address,int value){assert(memory.write(area,address,value)==cm::Status::applied);};
    seed(cm::Area::y,0x46a5d,1);seed(cm::Area::y,0x545fd,1);seed(cm::Area::x,0x49236,1);
    seed(cm::Area::x,0x50+0x26,7);seed(cm::Area::x,0x50+0x18,123);
    seed(cm::Area::x,0x4f926,0x123);seed(cm::Area::x,0x4f929,0x456);seed(cm::Area::x,0x4f92a,0x789);
    seed(cm::Area::x,0x54a2c,0);seed(cm::Area::x,0x54a2d,0);seed(cm::Area::x,0x54a2f,0);
    c::Registers initial;initial.m.fill(0xffffff);initial.r.fill(0x12345);initial.n.fill(17);
    initial.a=c::I(0x10000)*0x1000000;initial.b=-456;initial.x0=123;initial.x1=456;initial.y0=789;initial.y1=1011;
    unsigned missing=0xffffffffu;std::optional<unsigned> observedMissing;
    const auto read=[&](c::Space area,unsigned at)->std::optional<int>{const auto key=cm::Owner::key(cm::Area(unsigned(area)),at);auto value=key&&*key==missing?std::nullopt:memory.read(area,at);if(!value)observedMissing=key;return value;};
    auto writes=std::make_unique<c::Journal>();assert(writes->stage(0x545fd,0)); // X/Y external alias.
    auto q=initial;const auto count=writes->size();
    missing=0x4f92a;assert(c::process(0x4f8e2,q,read,*writes)==c::Status::missingWord&&observedMissing==missing);
    assert(same(q,initial)&&writes->size()==count&&!writes->latest(0x20004a3));
    missing=0xffffffffu;observedMissing.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(0x4f8e2,q,read,*writes)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&!observedMissing);
    assert(writes->latest(0x20004a3)==0x123&&writes->latest(0x20004a9)==0x456&&writes->latest(0x20004aa)==0x789);
    assert(writes->latest(0x50+0x26)==0x400007&&writes->latest(0x50+0x15)==123&&writes->latest(0x1000000u|(0x50+0x15))==123);
    assert(!memory.read(cm::Area::p,0x4a3));assert(memory.publish(*writes)==cm::Status::applied);
    assert(memory.read(cm::Area::p,0x4a3)==0x123&&!memory.read(cm::Area::x,0x4a3));
    // The real current==prior early return still publishes current load and
    // forwards a caller's pending prior word without requiring profile data.
    writes->clear();q=initial;assert(writes->stage(0x54a2d,0x10000));
    assert(c::process(0x54a39,q,read,*writes)==c::Status::applied&&writes->latest(0x54a2c)==0x10000);
    // Synthetic live tables may name unsupported callbacks; reject them as
    // actual missing native work, without replacing them with a no-op.
    writes->clear();q=initial;seed(cm::Area::x,0x54a7b,-1);seed(cm::Area::x,0x54a7c,0);
    seed(cm::Area::x,0x54a7d,0xdead);seed(cm::Area::x,0x54a7e,0x7fffff);
    assert(writes->stage(7,9));
    assert(c::process(0x54a39,q,read,*writes)==c::Status::unsupportedCall&&same(q,initial)&&writes->size()==1&&writes->latest(7)==9);
    // A descriptor that never encloses the coordinate reaches the explicit
    // table-visit bound. No source word, ordinate or callback is invented.
    const auto cyclic=[&](c::Space area,unsigned at)->std::optional<int>{
        if(area==c::Space::x&&at>=0x54a7b&&at<=0x54a7b+3*32768+1)return -1;
        return read(area,at);
    };
    assert(c::process(0x54a39,q,cyclic,*writes)==c::Status::budgetExceeded&&same(q,initial)&&writes->size()==1);
    auto full=std::make_unique<c::Journal>();
    for(unsigned i=0;i<full->capacity()-2;++i)assert(full->stage(0x90000+i%0x10000,0));
    seed(cm::Area::y,0x46a5d,1);q=initial;const auto size=full->size();
    assert(c::process(0x4f8e2,q,read,*full)==c::Status::capacity&&same(q,initial)&&full->size()==size);
    q=initial;assert(c::process(0xdead,q,read,*writes)==c::Status::unsupportedEntry&&same(q,initial));
    q.r[0]=0x1000000;const auto invalid=q;assert(c::process(0x54a39,q,read,*writes)==c::Status::invalidInput&&same(q,invalid));
    std::cout<<"PASS native quality full-State/journal rollback, actual missing P-source read, external aliases, separate on-chip P patches, pending prior-load forwarding, publication, unsupported callback, visit budget, capacity and zero allocations; synthetic contracts\n";
}
