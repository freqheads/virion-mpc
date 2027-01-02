#include <virion/ti2_canonical_delay_construction.hpp>
#include <virion/ti2_canonical_main_raw511.hpp>
#include <virion/ti2_tape_delay_memory.hpp>
#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
namespace c=virion::ti2::canonical_delay_construction;
static bool same(const c::Registers&a,const c::Registers&b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}
int main(){
 std::vector<int>x(0xc0000,17),y(0x20000,-27);std::optional<unsigned> missing;
 const auto read=[&](c::Space ar,unsigned at)->std::optional<int>{const auto key=virion::ti2::canonical_bus::key(ar,at);if(!key||missing==key||at>=x.size())return {};return ar==c::Space::x||at>=0x20000?x[at]:y[at];};
 auto writes=std::make_unique<c::Journal>();c::Registers r;
 const auto setup=[&](){writes->clear();missing.reset();r={};r.m.fill(0xffffff);r.r[1]=0x3000;r.r[3]=0x3102;x[0x3000]=0x100000;x[0x53983]=0x80000;x[0x53984]=0x30000;x[0x53b03]=0x53983;x[0x53b04]=0x53985;x[0x53b05]=0x53b03;x[0x53b06]=0x30000;x[0x1f02]=0;y[0x16]=1;};
 const auto run=[&](){return c::process(c::Entry::allocate5C3EA,0x300,r,read,*writes);};
 setup();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto done=run();allocation_probe::trackAllocations=false;
 assert(done==c::Status::applied&&!allocation_probe::allocations&&writes->latest(0x3100)==int(r.r[4]));
 const auto get=[&](unsigned at){if(const auto w=writes->latest(at))return *w;return x.at(at);};
 virion::ti2::tape_delay::Allocation allocation;allocation.identity=r.r[4];for(unsigned i=0;i<8;++i)allocation.descriptor[i]=get(r.r[4]+i);
 assert(allocation.valid()&&allocation.descriptor[4]==0&&allocation.descriptor[5]==17&&allocation.descriptor[6]==17&&allocation.descriptor[7]==17);
 allocation.descriptor[5]=-0x654321;allocation.descriptor[6]=0x765432;allocation.descriptor[7]=-123;
 virion::ti2::tape_delay::MemoryVisit tape;assert(tape.restore(allocation));
 allocation.descriptor[4]=0x90000;assert(!tape.restore(allocation));
 // Late missing graph words and journal exhaustion roll back after bank
 // allocation would otherwise have mutated the chain and free-table rows.
 setup();x[0x3100]=0;x[0x3101]=0x3000;r.r[3]=0x3100;missing=0x3102;const auto before=r;assert(writes->stage(0x7a000,31));
 assert(c::process(c::Entry::graph5C3DE,0x300,r,read,*writes)==c::Status::missingWord&&same(r,before)&&writes->size()==1&&writes->latest(0x7a000)==31);
 setup();dsp_lab::runtime::FixedWriteJournal<int,unsigned,4> limited;const auto initial=r;
 assert(c::process(c::Entry::allocate5C3EA,0x300,r,read,limited)==c::Status::capacity&&same(r,initial)&&!limited.size());
 setup();const auto actual=r;assert(c::process(c::Entry::allocate5C3EA,0x800,r,read,*writes)==c::Status::invalidInput&&same(r,actual)&&!writes->size());
 setup();x[0x53b06]=0;const auto priorR4=r.r[4];assert(run()==c::Status::applied&&r.a==0&&r.y1==0&&r.r[4]==priorR4&&!writes->latest(0x3100));
 // Existing threaded MAIN uses the same constructor, including its real
 // retained-pointer store. No second implementation or allocation policy.
 setup();x[0x3100]=0;x[0x3101]=0x3000;x[0x3102]=0x3200;x[0x3103]=0xe85;r.r[3]=0x3100;
 const auto main=virion::ti2::canonical_main_raw511::process(0x5c3de,0x300,r,read,*writes);assert(main&&main.nextEntry==0xe85&&writes->latest(0x3200)==int(r.r[4]));
 const auto clearSetup=[&](){setup();r.r[1]=0x70000;r.r[3]=0x3100;x[0x3100]=0x3000;x[0x3101]=0x3200;x[0x3102]=0;x[0x3103]=0xe85;x[0x3000]=0x10000;x[0x3200]=0x80000;x[0x55248]=0x400000;x[0x80002]=0x82000;x[0x80003]=4;x[0x80004]=0x84000;x[0x80006]=0x84000;x[0x80007]=2;};
 const auto clear=[&](){return c::process(c::Entry::clear5C38D,0x300,r,read,*writes);};
 clearSetup();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto cleared=clear();allocation_probe::trackAllocations=false;
 assert(cleared==c::Status::applied&&!allocation_probe::allocations&&writes->latest(0x3102)==0x10000&&writes->latest(0x82003)==0&&writes->latest(0x84001)==0&&!writes->latest(0x84002));
 clearSetup();missing=0x80007;const auto clearBefore=r;assert(clear()==c::Status::missingWord&&same(r,clearBefore)&&!writes->size());
 clearSetup();const auto limitedBefore=r;assert(c::process(c::Entry::clear5C38D,0x300,r,read,limited)==c::Status::capacity&&same(r,limitedBefore)&&!limited.size());
 clearSetup();x[0x55248]=0x400001;missing=0x80002;assert(clear()==c::Status::applied&&r.x0==-0x800000&&writes->latest(0x3102)==0x10000&&!writes->latest(0x82000));
 namespace graph=virion::ti2::canonical_threaded_fx_graph;
 const auto joinedSetup=[&](){clearSetup();x[0x3103]=0x5c30d;x[0x3104]=0x3200;x[0x3105]=0x70000;x[0x3106]=0xe85;x[0x80000]=0x82000;x[0x80001]=3;x[0x80004]=0;y[0x22]=2;y[0x25]=1;y[0x27]=0;};
 graph::ReturnStack stack;stack.size=1;stack.top[0]=0x1ef2;joinedSetup();
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto joined=graph::processGraph(0x5c38d,0xe85,0x300,r,read,*writes,&stack,0x12345,2);allocation_probe::trackAllocations=false;
 assert(joined&&joined.nodes==2&&!allocation_probe::allocations&&writes->latest(0x82000)==17&&writes->latest(0x82002)==0&&writes->latest(0x80000)==0x82002);
 joinedSetup();const auto joinedBefore=r;x[0x3106]=0x123456;const auto late=graph::processGraph(0x5c38d,0xe85,0x300,r,read,*writes,&stack,0x12345,3);assert(!late&&late.status==graph::Status::unsupportedGraph&&same(r,joinedBefore)&&!writes->size());
 const auto readerSetup=[&](){setup();r.r[3]=0x3100;x[0x3100]=0x3200;x[0x3101]=0x3000;x[0x3102]=256;x[0x3103]=0x70000;x[0x3104]=17;x[0x3105]=0xe85;x[0x3000]=256;x[0x3200]=0x80000;x[0x80000]=0x82000;x[0x80001]=3;x[0x80003]=4;x[0x80004]=0;y[0x21]=15;y[0x22]=16;y[0x26]=7;y[0x27]=0;};
 readerSetup();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto reader=graph::processGraph(0x5c1d3,0xe85,0x300,r,read,*writes,&stack,0x12345,1);allocation_probe::trackAllocations=false;
 assert(reader&&reader.nodes==1&&!allocation_probe::allocations&&writes->latest(0x7000f)==17&&writes->latest(0x3104)==17);
 readerSetup();missing=0x3105;const auto readerBefore=r;assert(!graph::processGraph(0x5c1d3,0xe85,0x300,r,read,*writes,&stack,0x12345,1)&&same(r,readerBefore)&&!writes->size());
 readerSetup();const auto readerLimited=r;assert(virion::ti2::canonical_fractional_delay::process(0x300,r,read,limited)==c::Status::capacity&&same(r,readerLimited)&&!limited.size());
 namespace controls=virion::ti2::canonical_delay_controls;
 setup();r.r[3]=0x3100;x[0x3100]=0x3000;x[0x3101]=0x70000;x[0x3102]=0xe85;y[0x45]=0x400000;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto capacity=controls::process(controls::Entry::capacity5C3C1,0x300,r,read,*writes);allocation_probe::trackAllocations=false;
 assert(capacity==c::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85&&writes->latest(0x70000));
 setup();r.r[3]=0x3100;x[0x3100]=0x3000;x[0x3101]=0x70000;x[0x3102]=0xe85;missing=virion::ti2::canonical_bus::key(c::Space::y,0x45);const auto missingRate=r;
 assert(controls::process(controls::Entry::capacity5C3C1,0x300,r,read,*writes)==c::Status::missingWord&&same(r,missingRate)&&!writes->size());
 setup();r.r[3]=0x3100;x[0x3100]=0x3000;x[0x3101]=0x2000;x[0x3102]=0x70000;x[0x3103]=0x70001;x[0x3104]=0xe85;x[0x3000]=0x10000;y[0x2000]=4;y[0x2003]=123;y[0x2004]=-456;
 const auto ratioBefore=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> one;
 assert(controls::process(controls::Entry::ratio5C4B3,0x300,r,read,one)==c::Status::capacity&&same(r,ratioBefore)&&!one.size());
 std::cout<<"PASS shared native delay constructor, clear/writer/reader registry, capacity/clock/ratio contracts, untouched single-bank words, real MAIN dispatch, checked null, late rollback, mode/capacity rejection and zero allocations\n";
}
