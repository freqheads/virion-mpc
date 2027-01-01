#include <virion/ti2_canonical_cache_service.hpp>
#include <virion/ti2_canonical_memory.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
namespace c=virion::ti2::canonical_cache_workspace;
namespace cm=virion::ti2::canonical_memory;
namespace rc=virion::ti2::resource_completion;
namespace bus=virion::ti2::canonical_bus;
static bool same(const c::Registers& a,const c::Registers& b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.a==b.a&&a.b==b.b&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1;}
static bool sameManager(const rc::State& a,const rc::State& b){
    if(a.configured!=b.configured||a.heap.data!=b.heap.data||a.heap.base!=b.heap.base||a.heap.count!=b.heap.count||
       a.sourceY4D!=b.sourceY4D||a.originalR3!=b.originalR3||a.savedR3_53B07!=b.savedR3_53B07||a.savedChain53B0D!=b.savedChain53B0D||
       a.free.base!=b.free.base||a.free.end!=b.free.end||a.free.limit!=b.free.limit||a.free.total!=b.free.total||a.free.sentinelStart!=b.free.sentinelStart||a.free.sentinelSize!=b.free.sentinelSize||
       a.dma.source!=b.dma.source||a.dma.destination!=b.dma.destination||a.dma.counter!=b.dma.counter||a.dma.control!=b.dma.control||a.dma.pendingBlock!=b.dma.pendingBlock||a.dma.issue!=b.dma.issue)return false;
    for(unsigned i=0;i<a.free.entries.size();++i)if(a.free.entries[i].first!=b.free.entries[i].first||a.free.entries[i].size!=b.free.entries[i].size)return false;
    return true;
}
int main(){
    cm::Owner memory;assert(memory.prepare(nullptr,0)==cm::Status::applied);
    const auto seed=[&](cm::Area area,unsigned at,int word){assert(memory.write(area,at,word)==cm::Status::applied);};
    seed(cm::Area::x,0x53b03,0x53983);seed(cm::Area::x,0x53b04,0x53985);seed(cm::Area::x,0x53b06,0x4000);
    seed(cm::Area::x,0x53983,0x88000);seed(cm::Area::x,0x53984,0x4000);
    for(unsigned at=0x200;at<0xa00;++at){seed(cm::Area::x,at,int(at));seed(cm::Area::y,at,-int(at));}
    for(unsigned i=0;i<0x300;++i)seed(cm::Area::y,0x5f786+i,i%2?200:-200);
    seed(cm::Area::y,0x5f786,-0x300000);seed(cm::Area::y,0x5f886,0x300000);
    unsigned missing=0xffffffffu;std::optional<unsigned> observedMissing;
    const auto read=[&](c::Space area,unsigned at)->std::optional<int>{const auto key=cm::Owner::key(cm::Area(unsigned(area)),at);auto value=key&&*key==missing?std::nullopt:memory.read(area,at);if(!value)observedMissing=key;return value;};
    c::Registers initial;initial.r.fill(0x12345);initial.n.fill(17);initial.m.fill(0xffffff);
    initial.a=123;initial.b=-456;initial.x0=789;initial.x1=1011;initial.y0=1213;initial.y1=1415;
    auto writes=std::make_unique<c::Journal>();
    assert(writes->stage(0x53b06,0x2000)&&writes->stage(0x53984,0x2000)&&writes->stage(0x200,17));
    const auto before=*writes;auto q=initial;
    missing=0x5fa85;assert(c::process(q,read,*writes)==c::Status::missingWord&&observedMissing==missing);
    assert(same(q,initial)&&writes->size()==before.size()&&writes->latest(0x200)==17&&!writes->latest(0x88000));
    assert(memory.read(cm::Area::x,0x53b06)==0x4000&&!memory.read(cm::Area::x,0x88000));
    missing=0xffffffffu;observedMissing.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(q,read,*writes)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&!observedMissing);
    assert(writes->latest(0x53b06)==0x1200&&writes->latest(0x5fbaa)==0x88000);
    assert(writes->latest(0x88000)==17&&writes->latest(0x88001)==-0x200);
    assert(writes->latest(0x800)==8388607&&writes->latest(0x1000800)==-8388608);
    assert(q.r[0]==0x5fa86&&q.r[1]==0x5f986&&q.r[2]==0xa00&&q.n[0]==1&&q.n[1]==1);
    assert(!memory.read(cm::Area::x,0x88000));assert(memory.publish(*writes)==cm::Status::applied);
    assert(memory.read(cm::Area::y,0x5fbaa)==0x88000&&memory.read(cm::Area::x,0x88000)==17);
    auto full=std::make_unique<c::Journal>();
    for(unsigned i=0;i<full->capacity()-4600;++i)assert(full->stage(0x90000+i,0));
    q=initial;const auto size=full->size();
    assert(c::process(q,read,*full)==c::Status::capacity&&same(q,initial)&&full->size()==size);
    // A full restore returns the real scratch bank and defers its actual
    // backing through the existing native resource/DMA owner. CPU-only callers
    // cannot invent a payload fill or mark that resource complete.
    writes->clear();q=initial;
    assert(c::process(q,read,*writes,0x5fe2e)==c::Status::requiresResourceOwner&&same(q,initial)&&!writes->size());
    for(unsigned i=0xe00;i<0x4000;++i)seed(cm::Area::x,0x88000+i,0); // Explicit synthetic heap fixture.
    seed(cm::Area::x,0x53981,0);seed(cm::Area::x,0x53982,0);seed(cm::Area::x,0x53b05,0x53b03);
    seed(cm::Area::x,0x53b07,0x75678);seed(cm::Area::x,0x53b08,0);seed(cm::Area::x,0x53b0d,0x7abcd);
    for(unsigned i=1;i<192;++i){seed(cm::Area::x,0x53983+2*i,0);seed(cm::Area::x,0x53984+2*i,0);}
    for(unsigned i=0;i<4;++i)seed(cm::Area::x,0x53b09+i,0);
    seed(cm::Area::y,0x4d,-123);
    rc::State manager;manager.configured=true;
    manager.heap={memory.initializedSpan(cm::Area::x,0x88000,0x4000),0x88000,0x4000};
    assert(virion::ti2::canonical_resources::gatherManager(read,manager)==virion::ti2::wave_cache::Status::applied);
    manager.dma={0,0,0,0,0,0}; // Explicit quiescent DMA fixture, not runtime inference.
    auto resources=std::make_unique<virion::ti2::wave_cache::Plan>();
    auto bad=manager;bad.configured=false;q=initial;
    assert(c::process(q,read,*writes,bad,*resources,0x5fe2e)==c::Status::invalidResource&&same(q,initial)&&!writes->size()&&!bad.configured);
    auto busy=std::make_unique<c::Journal>();
    for(unsigned i=0;i<busy->capacity()-4000;++i)assert(busy->stage(0x90000+i,0));
    q=initial;const auto beforeOwner=manager;const auto busySize=busy->size();
    assert(c::process(q,read,*busy,manager,*resources,0x5fe2e)==c::Status::capacity);
    assert(same(q,initial)&&sameManager(manager,beforeOwner)&&busy->size()==busySize&&memory.read(cm::Area::x,0x88002)==0x201);
    for(unsigned at=0x200;at<0xa00;++at){seed(cm::Area::x,at,7);seed(cm::Area::y,at,8);}
    q=initial;writes->clear();observedMissing.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(q,read,*writes,manager,*resources,0x5fe2e)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&!observedMissing);
    assert(manager.dma.pendingBlock==0x88000&&manager.dma.issue==1&&manager.dma.destination==0x88e00&&manager.dma.counter==0xdfd);
    assert(manager.free.total==0x1200&&manager.dma.control==0xd802c1); // No completion/IRQ inferred.
    assert(writes->latest(0x200)==17&&writes->latest(0x1000200)==-0x200&&writes->latest(0x800)==0x800&&writes->latest(0x1000800)==-0x800);
    assert(writes->latest(0x88000)==0xe00&&writes->latest(0x88001)==0&&writes->latest(0x88002)==-123&&writes->latest(0x88dff)==-123);
    assert(writes->latest(0xffffef)==0x4d&&writes->latest(0xffffee)==0x88002&&writes->latest(0xffffed)==0xdfd);
    assert(memory.read(cm::Area::x,0x88002)==0x201);
    bus::Peripherals ports;const std::array<bus::Seed,4> quiescent{{{c::Space::x,0xffffef,0},{c::Space::x,0xffffee,0},{c::Space::x,0xffffed,0},{c::Space::x,0xffffec,0}}};
    assert(ports.prepareActual(quiescent.data(),quiescent.size())==bus::Status::applied&&bus::publish(memory,ports,*writes)==bus::Status::applied);
    assert(memory.read(cm::Area::x,0x200)==17&&memory.read(cm::Area::x,0x88002)==-123);
    seed(cm::Area::y,0x5fbd1,2);writes->clear();q=initial;observedMissing.reset();
    assert(c::process(q,read,*writes,0x5fbd2)==c::Status::applied&&!observedMissing&&writes->latest(0x5fbd1)==1);
    assert(q.a==c::I(0x1000000)&&q.x0==24&&q.r==initial.r);
    seed(cm::Area::y,0x5fbd1,1);
    for(unsigned row=0;row<100;++row)seed(cm::Area::x,0x5ff2c+2*row,0);
    writes->clear();assert(writes->stage(7,9));q=initial;missing=0x5fff2;
    assert(c::process(q,read,*writes,0x5fbd2)==c::Status::missingWord&&observedMissing==missing&&same(q,initial)&&writes->size()==1);
    missing=0xffffffffu;observedMissing.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(q,read,*writes,0x5fbd2)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&!observedMissing);
    assert(writes->latest(0x5fbd1)==24&&q.r[2]==0x5fff4&&q.a==c::I(0x5fff4)*0x1000000);
    // Actual pending-header selection must preserve outputs on a late
    // missing read, and consume earlier stores without implicit publication.
    writes->clear();q=initial;unsigned continuation=0xabcdef;
    for(unsigned row=0;row<101;++row)seed(cm::Area::x,0x5ff2c+2*row,0);
    seed(cm::Area::x,0x5ff2c+2*100,0x5fb90);
    seed(cm::Area::x,0x5ff2b+2*100,0x71000);
    for(unsigned i=0;i<4;++i)seed(cm::Area::x,0x71000+i,int(i+2));
    missing=0x71003;observedMissing.reset();
    assert(c::process(q,read,*writes,0x5fc2a,&continuation)==c::Status::missingWord);
    assert(observedMissing==missing&&same(q,initial)&&!writes->size()&&continuation==0xabcdef);
    missing=0xffffffffu;observedMissing.reset();assert(writes->stage(0x71003,7));
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(q,read,*writes,0x5fc2a,&continuation)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
    assert(continuation==0x5fc4b&&writes->latest(0x5fba7)==7&&writes->latest(0x5fba2)==0x71004);
    assert(q.r[2]==0x5fff4&&q.r[0]==0x71004&&memory.read(cm::Area::x,0x71003)==5);
    // A packed group consumes all three bytes and performs the real final
    // discarded prefetch. Missing that last word rolls back allocation too.
    seed(cm::Area::y,0x5fb9e,0);seed(cm::Area::y,0x5fba4,3);seed(cm::Area::y,0x5fba7,0x400000);
    seed(cm::Area::y,0x5fba2,0x72000);
    seed(cm::Area::x,0x72000,0x007fff);seed(cm::Area::x,0x72001,0x123456);seed(cm::Area::x,0x72002,0x654321);
    writes->clear();q=initial;missing=0x72001;observedMissing.reset();continuation=0xabcdef;
    const auto freeBefore=memory.read(cm::Area::x,0x53b06);
    seed(cm::Area::x,unsigned(*memory.read(cm::Area::x,0x53983)),123);
    assert(c::process(q,read,*writes,0x5fdb1,&continuation)==c::Status::missingWord&&observedMissing==missing);
    assert(same(q,initial)&&!writes->size()&&continuation==0xabcdef&&memory.read(cm::Area::x,0x53b06)==freeBefore);
    missing=0xffffffffu;observedMissing.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(q,read,*writes,0x5fdb1,&continuation)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&!observedMissing);
    const auto spectrum=unsigned(*writes->latest(0x5fdaf));
    assert(continuation==0&&writes->latest(0x5fdb0)==6&&writes->latest(spectrum)==0&&q.r[1]==0x72002);
    assert(memory.read(cm::Area::x,spectrum)==123&&writes->latest(spectrum)==0);
    // Authored metadata recipe, independent of firmware-derived test data.
    seed(cm::Area::y,0x16,1);seed(cm::Area::y,0x5fb9e,5);seed(cm::Area::y,0x5fba4,2);
    seed(cm::Area::y,0x5fba3,0x5ff2d);seed(cm::Area::y,0x5fba6,1);
    seed(cm::Area::x,0x5fe51,0x73000);
    for(unsigned i=0;i<6;++i)seed(cm::Area::x,0x73000+i,std::array<int,6>{{4,1,45,2,0,0x7fffff}}[i]);
    writes->clear();q=initial;continuation=0xabcdef;missing=0x73005;observedMissing.reset();
    assert(c::process(q,read,*writes,0x5fc4f,&continuation)==c::Status::missingWord&&observedMissing==missing);
    assert(same(q,initial)&&!writes->size()&&continuation==0xabcdef&&memory.read(cm::Area::x,0x53b06)==freeBefore);
    missing=0xffffffffu;observedMissing.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(c::process(q,read,*writes,0x5fc4f,&continuation)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&!observedMissing);
    const auto definition=unsigned(*writes->latest(0x5fba8));
    assert(continuation==0x5fca1&&writes->latest(definition)==1&&writes->latest(definition+1)==53);
    assert(writes->latest(definition+5)==int(definition+45)&&q.r[3]==0x73006&&q.r[4]==definition+9);
    assert(writes->latest(0x5fba1)==int(definition+45)&&writes->latest(0x5ff2d)==int(definition));
    assert(memory.read(cm::Area::x,0x53b06)==freeBefore);
    // Full-context service rejects a late dependency without publishing or
    // moving the cursor, journal or actual resource owner.
    namespace service=virion::ti2::canonical_cache_service;
    auto scratch=std::make_unique<service::Scratch>();
    assert(virion::ti2::canonical_resources::gatherManager(read,manager)==virion::ti2::wave_cache::Status::applied);
    seed(cm::Area::y,0x55247,0x4a000);seed(cm::Area::x,0x5524a,0);seed(cm::Area::x,0x55249,0);
    seed(cm::Area::y,0x5fba9,0);seed(cm::Area::y,0x5fba8,0x123);
    auto state=initial;state.r[7]=0x4a800;auto cursor=*service::begin(state,0x300);
    cursor.phase=service::Phase::entryBudget;const auto ownerBefore=manager;
    writes->clear();assert(writes->stage(7,9));missing=0x5fba8;observedMissing.reset();
    assert(service::step(cursor,read,*writes,manager,*scratch)==c::Status::missingWord&&observedMissing==missing);
    assert(same(cursor.registers,state)&&cursor.phase==service::Phase::entryBudget&&sameManager(manager,ownerBefore)&&writes->size()==1&&!writes->latest(0x55249));
    missing=0xffffffffu;observedMissing.reset();assert(writes->stage(0x55249,0x700001));
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    assert(service::step(cursor,read,*writes,manager,*scratch)==c::Status::applied);
    allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations&&!observedMissing);
    assert(cursor.phase==service::Phase::done&&cursor.completion==service::Completion::budget&&cursor.registers.x0==0x700000);
    assert(memory.read(cm::Area::x,0x55249)==0); // Explicit publication remains with the caller.
    // A final age bounds visit returns the actual R2/X0 effects rather than
    // treating the last processed row as the complete aging return.
    cursor=*service::begin(state,0x300);cursor.phase=service::Phase::ageRow;cursor.registers.a=c::I(0x5fff4)*0x1000000;
    writes->clear();assert(service::step(cursor,read,*writes,manager,*scratch)==c::Status::applied);
    assert(cursor.phase==service::Phase::entryBudget&&cursor.registers.r[2]==0x5fff4&&cursor.registers.x0==0x5fff3&&!writes->size());
    // Frame address modes are qualified explicitly. Effective linear12FFFF
    // is accepted by the workspace leaves, but never coerced for FFT.
    cursor=*service::begin(state,0x300);cursor.phase=service::Phase::frame;cursor.registers.m[0]=0x12ffff;
    const auto frameBefore=cursor.registers;const auto frameOwner=manager;
    assert(service::step(cursor,read,*writes,manager,*scratch)==c::Status::invalidInput);
    assert(same(cursor.registers,frameBefore)&&sameManager(manager,frameOwner)&&!writes->size());
    auto narrow=std::make_unique<dsp_lab::runtime::FixedWriteJournal<int,unsigned,1>>();assert(narrow->stage(7,9));
    cursor=*service::begin(state,0x300);cursor.phase=service::Phase::entryBudget;
    assert(service::step(cursor,read,*narrow,manager,*scratch)==c::Status::capacity&&same(cursor.registers,state)&&narrow->size()==1);
    cursor.status=0x200000;assert(service::step(cursor,read,*writes,manager,*scratch)==c::Status::invalidInput);
    assert(!service::begin(state,0x202c00));
    q=initial;assert(c::process(q,read,*writes,0xdead)==c::Status::invalidInput&&same(q,initial));
    std::cout<<"PASS native cache save/restore/age resource-owner atomic publication, genuine issue/payload without inferred IRQ, and pending reads, late missing/capacity rollback, actual scratch order, signed twiddle clipping, publication, countdown/table boundaries, source selection, final spectrum prefetch, metadata recipe, complete service cursor/manager/capacity rollback and zero allocations; synthetic contract fixture\n";
}
