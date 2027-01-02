#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <map>
#include <memory>
namespace g=virion::ti2::canonical_threaded_fx_graph;
namespace c=virion::ti2::canonical_fx_code;
static bool same(const g::Registers&a,const g::Registers&b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}
// Synthetic interface test; real nested DSP remains qualified separately.
struct ReturnTransport {
 std::array<unsigned,4> pc{};unsigned count=0;
 template<class Read,class Writes>virion::ti2::canonical_clock::Status operator()(unsigned entry,g::Registers&,const Read&,Writes&,const g::ReturnStack*stack,std::optional<unsigned>la)noexcept{
  assert((entry==0xc61||entry==0x37b)&&stack&&stack->size==2&&stack->top[1]==0x1ef2&&la==0x13579&&count<pc.size());pc[count++]=stack->top[0];return virion::ti2::canonical_clock::Status::applied;
 }
};
int main(){
 auto engine=std::make_unique<virion::Engine>();c::Bindings code;
 assert(!code.add(0x123456,0x12000,23)&&!code.size());
 assert(!code.add(0x5ee65,0x12000,24)&&!code.add(0x5ee65,0,23)&&!code.add(0x5ee65,0xbfff0,23));
 assert(code.add(0x5ee65,0x12000,23)&&code.add(0x5ee65,0x12000,23)&&code.size()==1);
 assert(code.add(0x5ee65,0x13000,23)&&!code.add(0x5634a,0x12010,34)&&code.size()==2);
 assert(!code.source(0x5ee65)&&code.source(0x5ee65,0x12000)&&code.source(0x5ee65,0x13000)&&!code.source(0x5634a,0x13000));
 assert(!code.add(0x56373,0x13000,20)&&!code.add(0x5ee65,0x13001,23)&&!code.add(0x5ee65,0x13000,24));
 assert(code.actual(0x12000)&&code.actual(0x12000)->source==0x5ee65&&!code.actual(0x5ee65));
 assert(code.add(0x5634a,0x12100,34)&&code.returnPC(0x5634a,0x5635e)==0x12114);
 assert(!code.returnPC(0x5634a,0x56349)&&!code.returnPC(0x5634a,0x5636b)&&!code.returnPC(0x5634a,0x5636c)&&!code.returnPC(0x56373,0x5637f));
 assert(code.add(0x5634a,0x12200,34)&&!code.source(0x5634a)&&!code.returnPC(0x5634a,0x5635e));
 assert(code.returnPC(0x5634a,0x5635e,0x12100)==0x12114&&code.returnPC(0x5634a,0x5635e,0x12200)==0x12214);
 assert(!code.returnPC(0x5634a,0x5635e,0x12000)&&!code.returnPC(0x5634a,0x5636b,0x12200));
 std::map<unsigned,int> ram{{0x70000,0x71000},{0x70001,0x71001},{0x70002,0x71002},{0x70003,0x13000},
  {0x70004,0x71003},{0x70005,0x71002},{0x70006,0x71004},{0x70007,0x1ef2},
  {0x71000,0},{0x71001,0x200000},{0x71002,77},{0x71003,0x400000},{0x71004,99}};
 const auto read=[&](g::Space area,unsigned at)->std::optional<int>{if(area!=g::Space::x)return {};const auto found=ram.find(at);return found==ram.end()?std::nullopt:std::optional<int>{found->second};};
 g::Registers initial;initial.m.fill(0xffffff);initial.r[3]=0x70000;g::ReturnStack stack;stack.size=1;stack.top[0]=0x1ef2;
 using Journal=dsp_lab::runtime::FixedWriteJournal<int,unsigned,8>;Journal writes;auto r=initial;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 const auto result=engine->processTI2CanonicalFXGraph(0x12000,0x1ef2,0,r,read,writes,&stack,0,2,&code);
 allocation_probe::trackAllocations=false;
 assert(result&&result.nodes==2&&r.r[3]==0x70008&&r.r[5]==0x1ef2&&!allocation_probe::allocations);
 // Original5EE65 polynomial: control0 gives gain17/512; input1/4 yields17/2048.
 assert(writes.latest(0x71002)==0x11000&&writes.latest(0x71004)==0);
 // A canonical PC is not an alternate dispatch when a copied-code epoch was
 // supplied. A late jump outside that epoch rolls the earlier gain back.
 ram[0x70003]=0x5ee65;r=initial;writes.clear();assert(writes.stage(0xbffff,17));
 const auto missing=engine->processTI2CanonicalFXGraph(0x12000,0x1ef2,0,r,read,writes,&stack,0,2,&code);
 assert(missing.status==g::Status::unsupportedGraph&&missing.nodes==1&&same(r,initial)&&writes.size()==1&&writes.latest(0xbffff)==17);
 ram[0x70003]=0x13000;r=initial;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> small;
 const auto capacity=engine->processTI2CanonicalFXGraph(0x12000,0x1ef2,0,r,read,small,&stack,0,2,&code);
 assert(capacity.status==g::Status::capacity&&capacity.nodes==1&&same(r,initial)&&!small.size());
 r=initial;writes.clear();const auto budget=engine->processTI2CanonicalFXGraph(0x12000,0x1ef2,0,r,read,writes,&stack,0,1,&code);
 assert(budget.status==g::Status::invalidSequence&&same(r,initial)&&!writes.size());
 // Same native wrapper at both sites must map its own nested returns.
 c::Bindings wrappers;assert(wrappers.add(0x56373,0x14000,20)&&wrappers.add(0x56373,0x15000,20));
 std::map<unsigned,int> wrapperRAM{{0x72000,0x15000},{0x72001,0x1ef2},{0,0x72100},{0x1000000,0x72200},{0x1000029,6},{0x1000028,64},{0x1000016,1}};
 const auto wrapperRead=[&](g::Space area,unsigned at)->std::optional<int>{auto i=wrapperRAM.find((area==g::Space::y?0x1000000u:0u)|at);return i==wrapperRAM.end()?std::nullopt:std::optional<int>{i->second};};
 g::Registers wrapperState;wrapperState.m.fill(0xffffff);wrapperState.r[3]=0x72000;dsp_lab::runtime::FixedWriteJournal<int,unsigned,32> wrapperWrites;ReturnTransport transport;
 const auto unbound=wrapperState;
 assert(!virion::ti2::canonical_default_graphs::process(0x56373,wrapperState,wrapperRead,wrapperWrites,transport,&stack,0x13579,&wrappers)&&same(wrapperState,unbound)&&!transport.count&&!wrapperWrites.size());
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 assert(virion::ti2::canonical_default_graphs::process(0x56373,wrapperState,wrapperRead,wrapperWrites,transport,&stack,0x13579,&wrappers,0x14000));
 assert(virion::ti2::canonical_default_graphs::process(0x56373,wrapperState,wrapperRead,wrapperWrites,transport,&stack,0x13579,&wrappers,0x15000));
 allocation_probe::trackAllocations=false;
 const std::array<unsigned,4> expectedPC{{0x1400c,0x1400d,0x1500c,0x1500d}};assert(!allocation_probe::allocations&&transport.count==4&&transport.pc==expectedPC&&wrapperState.r[3]==0x72002&&wrapperState.r[5]==0x1ef2);
 // Binding capacity covers the compiler manifest without processing allocations.
 auto many=std::make_unique<c::Bindings>();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 for(unsigned i=0;i<c::Bindings::maximumBindings;++i)assert(many->add(0x5ee65,0x20000+i*23,23));
 assert(!many->add(0x5ee65,0x20000+c::Bindings::maximumBindings*23,23)&&many->size()==c::Bindings::maximumBindings&&!many->source(0x5ee65));
 allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
 std::cout<<"PASS copied-code native scalar graph, real signal forwarding/null endpoint, noalloc, mapped return PCs, per-instance bindings/returns and1024-copy capacity, late epoch/capacity/budget rollback\n";
}
