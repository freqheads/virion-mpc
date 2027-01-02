#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include <virion/ti2_canonical_tape_gates.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
namespace c=virion::ti2::canonical_tape_gates;
namespace graph=virion::ti2::canonical_threaded_fx_graph;
static bool same(const c::Registers&a,const c::Registers&b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}
int main(){
 std::vector<int>x(0xc0000),y(0x20000);unsigned reads=0,fail=0;
 const auto read=[&](c::Space ar,unsigned at)->std::optional<int>{++reads;if(fail&&reads==fail)return {};if(at>=x.size())return {};return ar==c::Space::x||at>=0x20000?x[at]:y[at];};
 auto writes=std::make_unique<c::Journal>();c::Registers r;virion::ti2::canonical_registers::ReturnStack stack;
 const auto setup=[&](unsigned entry){
  writes->clear();reads=fail=0;r={};r.m.fill(0xffffff);r.r[3]=0x3100;stack={};
  x[0x3000]=0x1000;x[0x3001]=0x200000;x[0x3002]=0x1000;x[0x3003]=0x2000;
  y[0x16]=1;y[0x17]=0x7fffff;y[0x20]=4;y[0x43]=0;y[0x4a]=0x123456;y[0x4b]=-0x34567;
  x[0x5000]=0x10000;y[0x5000]=0x200000;y[0x5001]=0x300000;y[0x5002]=0x400000;
  y[0x22]=64;y[0x20]=6;x[0x1fa7]=0x10000;x[0x5c656]=1024;x[0x3180]=0xe85;
  std::vector<int>record;
  if(entry==0x54e29)record={0x3000,0,0x7e};
  else if(entry==0x54eac)record={0x3000,0x3001,0x3002,0,0x7c};
  else if(entry==0x54e8a)record={0x3000,0x7f};
  else record={0x70000};
  record.push_back(0xe85);for(unsigned i=0;i<record.size();++i)x[0x3100+i]=record[i];
 };
 unsigned cases=0;
 for(unsigned entry:{0x54e29u,0x54eacu,0x54e8au,0x5c662u}){
  setup(entry);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  const auto status=c::process(static_cast<c::Entry>(entry),0x300,r,read,*writes,&stack);allocation_probe::trackAllocations=false;
  assert(status==c::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85);const auto count=reads;
  const auto expected=r;const auto expectedWrites=*writes;
  for(unsigned copied=0;copied<2;++copied){
   setup(entry);virion::ti2::canonical_fx_code::Bindings bindings;
   const auto* spec=virion::ti2::canonical_fx_code::spec(entry);assert(spec&&graph::supports(entry));
   assert(bindings.add(entry,0x12000,spec->words));
   allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
   const auto joined=graph::processGraph(copied?0x12000:entry,0xe85,0x300,r,read,*writes,&stack,0x12345,1,copied?&bindings:nullptr);
   allocation_probe::trackAllocations=false;
   assert(joined&&joined.nodes==1&&same(r,expected)&&!allocation_probe::allocations&&writes->size()==expectedWrites.size());
   for(unsigned key:{0x70000u,0x70001u,0x3102u,0x3103u,0x3104u,0x100004au,0x100004bu})assert(writes->latest(key)==expectedWrites.latest(key));
   setup(entry);x[0x3100+(entry==0x54e29?3:entry==0x54eac?5:entry==0x54e8a?2:1)]=0x123456;x[0x3180]=0x123456;
   const auto before=r;const auto late=graph::processGraph(entry,0xe85,0x300,r,read,*writes,&stack,0x12345,2);
   assert(!late&&late.status==graph::Status::unsupportedGraph&&same(r,before)&&!writes->size());
  }
  for(unsigned missing=1;missing<=count;++missing){setup(entry);fail=missing;const auto before=r;assert(writes->stage(0x71000,19));
   const auto actual=c::process(static_cast<c::Entry>(entry),0x300,r,read,*writes,&stack);
   if(actual!=c::Status::missingWord)std::cerr<<"missing-read witness entry="<<std::hex<<entry<<std::dec<<" read="<<missing<<" actualStatus="<<unsigned(actual)<<" expected="<<unsigned(c::Status::missingWord)<<'\n';
   assert(actual==c::Status::missingWord&&same(r,before)&&writes->size()==1&&writes->latest(0x71000)==19);++cases;
  }
  setup(entry);const auto before=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> limited;assert(limited.stage(0x71000,19));
  const auto capacity=c::process(static_cast<c::Entry>(entry),0x300,r,read,limited,&stack);
  if(entry==0x54e8a)assert(capacity==c::Status::applied&&limited.size()==1&&limited.latest(0x71000)==19);
  else assert(capacity==c::Status::capacity&&same(r,before)&&limited.size()==1&&limited.latest(0x71000)==19);
  setup(entry);const auto modeBefore=r;
  for(unsigned mode:{0x400u,0x800u,0x2000u,0x4000u,0x20000u,0x100000u,0x200000u,0x1000000u}){
   reads=0;assert(c::process(static_cast<c::Entry>(entry),mode,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,modeBefore)&&!reads&&!writes->size());
  }
 }
 for(unsigned entry:{0x54e29u,0x54eacu,0x54e8au}){
  setup(entry);x[0x3000]=entry==0x54e8a?0x7ffff0:0;x[0x3001]=x[0x3002]=0;
  assert(c::process(static_cast<c::Entry>(entry),0x300,r,read,*writes,&stack)==c::Status::applied&&r.r[3]==0x3181);
  const auto takenReads=reads;setup(entry);x[0x3000]=entry==0x54e8a?0x7ffff0:0;x[0x3001]=x[0x3002]=0;fail=takenReads;const auto prior=r;
  assert(c::process(static_cast<c::Entry>(entry),0x300,r,read,*writes,&stack)==c::Status::missingWord&&same(r,prior)&&!writes->size());
 }
 setup(0x5c662);const auto before=r;
 assert(c::process(c::Entry::quiet5C662,0x300,r,read,*writes)==c::Status::invalidInput&&same(r,before)&&!writes->size());
 stack.size=62;for(unsigned i=0;i<62;++i)stack.top[i]=0x12345;
 assert(c::process(c::Entry::quiet5C662,0x300,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,before)&&!writes->size());
 setup(0x5c662);const auto quietBefore=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> shortJournal;
 assert(c::process(c::Entry::quiet5C662,0x300,r,read,shortJournal,&stack)==c::Status::capacity&&same(r,quietBefore)&&!shortJournal.size());
 for(int frames:{0,7,9,8193}){setup(0x5c662);y[0x22]=frames;const auto prior=r;assert(c::process(c::Entry::quiet5C662,0x300,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,prior)&&!writes->size());}
 setup(0x54e29);reads=0;const auto unknown=r;assert(c::process(static_cast<c::Entry>(0x123456),0x300,r,read,*writes)==c::Status::invalidInput&&same(r,unknown)&&!reads);
 std::cout<<"PASS native Tape activity/skip/quiet registry/rollback contracts all late reads="<<cases<<" mode/entry/stack/capacity rollback and zero allocations\n";
}
