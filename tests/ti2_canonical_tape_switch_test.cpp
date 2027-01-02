#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include <virion/ti2_canonical_tape_controls.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
namespace c=virion::ti2::canonical_tape_controls;
namespace graph=virion::ti2::canonical_threaded_fx_graph;
static bool same(const c::Registers&a,const c::Registers&b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}
int main(){
 std::vector<int>x(0xc0000),y(0x20000);unsigned reads=0,fail=0;
 const auto read=[&](c::Space ar,unsigned at)->std::optional<int>{++reads;if(fail&&reads==fail)return {};if(at>=x.size())return {};return ar==c::Space::x||at>=0x20000?x[at]:y[at];};
 auto writes=std::make_unique<c::Journal>();c::Registers r;virion::ti2::canonical_registers::ReturnStack stack;
 const auto setup=[&](unsigned scene){writes->clear();reads=fail=0;r={};r.m.fill(0xffffff);r.r[3]=0x3100;stack={};y[0x16]=1;y[0x17]=0x7fffff;y[0x20]=6;x[0x5c4c9]=0x1000;x[0x5c4ca]=0x100;
  constexpr int states[][4]{{-0x800000,-0x800000,-0x800000,0x200000},{-0x10000,0x100000,0x200000,0x300000},{0,0x100000,0x200000,0x100000},{0,0x100000,0x200000,0x700000},{1,0x100000,0x200000,0x200000},{0x7fffff,0x100000,0x200000,0x200000},{1,0x100000,0x200000,0x700000}};
  x[0x3000]=states[scene][3];const int record[]{0x3000,states[scene][0],states[scene][1],states[scene][2],0x70000,0x70001,0x70002,0x70003,0xe85};for(unsigned i=0;i<9;++i)x[0x3100+i]=record[i];
 };
 unsigned cases=0;
 for(unsigned scene=0;scene<7;++scene){
  setup(scene);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto status=c::process(c::Entry::switch5C4E2,0x300,r,read,*writes);allocation_probe::trackAllocations=false;
  assert(status==c::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85&&writes->latest(0x70000)&&writes->latest(0x70003));const auto count=reads;
  const auto expected=r;const auto expectedWrites=*writes;
  for(unsigned copied=0;copied<2;++copied){
   setup(scene);const unsigned source=0x5c4e2;virion::ti2::canonical_fx_code::Bindings bindings;const auto* spec=virion::ti2::canonical_fx_code::spec(source);assert(spec&&graph::supports(source)&&bindings.add(source,0x12000,spec->words));
   allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
   const auto joined=graph::processGraph(copied?0x12000:source,0xe85,0x300,r,read,*writes,&stack,0x12345,1,copied?&bindings:nullptr);allocation_probe::trackAllocations=false;
   assert(joined&&joined.nodes==1&&same(r,expected)&&!allocation_probe::allocations&&writes->size()==expectedWrites.size());
   for(unsigned key:{0x70000u,0x70001u,0x70002u,0x70003u,0x3101u,0x3102u,0x3103u,0x1000034u,0x1000035u,0x1000036u,0x1000037u})assert(writes->latest(key)==expectedWrites.latest(key));
   setup(scene);x[0x3100+8]=0x123456;const auto prior=r;const auto late=graph::processGraph(source,0xe85,0x300,r,read,*writes,&stack,0x12345,2);
   assert(!late&&late.status==graph::Status::unsupportedGraph&&same(r,prior)&&!writes->size());
  }
  for(unsigned missing=1;missing<=count;++missing){setup(scene);fail=missing;const auto before=r;assert(writes->stage(0x71000,19));const auto actual=c::process(c::Entry::switch5C4E2,0x300,r,read,*writes);if(actual!=c::Status::missingWord)std::cerr<<"switch missing scene="<<scene<<" read="<<missing<<" status="<<unsigned(actual)<<'\n';assert(actual==c::Status::missingWord&&same(r,before)&&writes->size()==1&&writes->latest(0x71000)==19);++cases;}
  setup(scene);const auto before=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> limited;
  assert(c::process(c::Entry::switch5C4E2,0x300,r,read,limited)==c::Status::capacity&&same(r,before)&&!limited.size());
  for(unsigned mode:{0x400u,0x800u,0x2000u,0x4000u,0x20000u,0x100000u,0x200000u,0x1000000u}){setup(scene);const auto prior=r;assert(c::process(c::Entry::switch5C4E2,mode,r,read,*writes)==c::Status::invalidInput&&same(r,prior)&&!reads&&!writes->size());}
 }
 setup(4);x[0x3100]=0xc0000;const auto before=r;assert(c::process(c::Entry::switch5C4E2,0x300,r,read,*writes)==c::Status::invalidAddress&&same(r,before)&&!writes->size());
 setup(4);x[0x3100]=-1;const auto peripheralBefore=r;assert(c::process(c::Entry::switch5C4E2,0x300,r,read,*writes)==c::Status::missingWord&&same(r,peripheralBefore)&&!writes->size());
 setup(4);const auto unknown=r;assert(c::process(static_cast<c::Entry>(0x123456),0x300,r,read,*writes)==c::Status::invalidInput&&same(r,unknown)&&!reads&&!writes->size());
 std::cout<<"PASS native Tape switch contracts all late reads="<<cases<<" sentinel/stable/retune/progress/completion, mode/address/capacity rollback and zero allocations\n";
}
