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
 const auto setup=[&](int drive){writes->clear();reads=fail=0;r={};r.m.fill(0xffffff);r.r[3]=0x3100;stack={};x[0x3000]=drive;x[0x3100]=0x3000;x[0x3101]=0x3200;x[0x3102]=0xe85;x[0x3200]=0x5bed4;x[0x3201]=128;x[0x3202]=0x10000;x[0x1fa8]=0xc0000;y[0x17]=0x7fffff;for(unsigned i=0;i<65;++i)x[0x5ba8a+i]=0x400000+int(i)*65535;};
 unsigned cases=0;
 for(int drive:{-0x800000,0,0x400000,0x7fffff}){
  setup(drive);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto status=c::process(c::Entry::saturation5BD0E,0x300,r,read,*writes,&stack);allocation_probe::trackAllocations=false;
  assert(status==c::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85&&writes->size()==4);const auto count=reads;
  const auto expected=r;const auto expectedWrites=*writes;
  for(unsigned copied=0;copied<2;++copied){
   setup(drive);const unsigned source=0x5bd0e;virion::ti2::canonical_fx_code::Bindings bindings;const auto* spec=virion::ti2::canonical_fx_code::spec(source);assert(spec&&graph::supports(source)&&bindings.add(source,0x12000,spec->words));
   allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
   const auto joined=graph::processGraph(copied?0x12000:source,0xe85,0x300,r,read,*writes,&stack,0x12345,1,copied?&bindings:nullptr);allocation_probe::trackAllocations=false;
   assert(joined&&joined.nodes==1&&same(r,expected)&&!allocation_probe::allocations&&writes->size()==expectedWrites.size());
   for(unsigned key:{0x70000u,0x70001u,0x70002u,0x70003u,0x3101u,0x3102u,0x3103u,0x1000034u,0x1000035u,0x1000036u,0x1000037u})assert(writes->latest(key)==expectedWrites.latest(key));
   setup(drive);x[0x3100+2]=0x123456;const auto prior=r;const auto late=graph::processGraph(source,0xe85,0x300,r,read,*writes,&stack,0x12345,2);
   assert(!late&&late.status==graph::Status::unsupportedGraph&&same(r,prior)&&!writes->size());
  }
  for(unsigned missing=1;missing<=count;++missing){setup(drive);fail=missing;const auto prior=r;assert(writes->stage(0x71000,19));const auto actual=c::process(c::Entry::saturation5BD0E,0x300,r,read,*writes,&stack);if(actual!=c::Status::missingWord)std::cerr<<"saturation missing read="<<missing<<" status="<<unsigned(actual)<<'\n';assert(actual==c::Status::missingWord&&same(r,prior)&&writes->size()==1&&writes->latest(0x71000)==19);++cases;}
  setup(drive);const auto before=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> one;dsp_lab::runtime::FixedWriteJournal<int,unsigned,3> three;
  assert(c::process(c::Entry::saturation5BD0E,0x300,r,read,one,&stack)==c::Status::capacity&&same(r,before)&&!one.size());assert(c::process(c::Entry::saturation5BD0E,0x300,r,read,three,&stack)==c::Status::capacity&&same(r,before)&&!three.size());
  for(unsigned mode:{0x400u,0x800u,0x2000u,0x4000u,0x20000u,0x100000u,0x200000u,0x1000000u}){setup(drive);const auto prior=r;assert(c::process(c::Entry::saturation5BD0E,mode,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,prior)&&!reads&&!writes->size());}
 }
 setup(0x400000);const auto before=r;assert(c::process(c::Entry::saturation5BD0E,0x300,r,read,*writes)==c::Status::invalidInput&&same(r,before)&&!reads&&!writes->size());
 stack.size=63;for(unsigned i=0;i<63;++i)stack.top[i]=0x12345;assert(c::process(c::Entry::saturation5BD0E,0x300,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,before)&&!reads&&!writes->size());
 setup(0x400000);x[0x3100]=0xc0000;const auto invalid=r;assert(c::process(c::Entry::saturation5BD0E,0x300,r,read,*writes,&stack)==c::Status::invalidAddress&&same(r,invalid)&&!writes->size());
 const auto advance=[](unsigned address,int delta,unsigned modifier)noexcept{return dsp_lab::runtime::advanceDsp56300Address24(address,unsigned(delta<0?-delta:delta),modifier,delta<0?dsp_lab::runtime::AddressDirection::subtract:dsp_lab::runtime::AddressDirection::add);};
 namespace exp=virion::ti2::canonical_exponential;
 setup(0x400000);r.a=c::I(0x200000)*0x1000000;
 assert(exp::process(r,read,*writes,advance)==exp::Status::applied&&r.a>0&&!writes->size());
 setup(0x400000);r.a=c::I(0x200000)*0x1000000;for(unsigned i=0;i<65;++i)assert(writes->stage(0x5ba8a+i,0));
 assert(exp::process(r,read,*writes,advance)==exp::Status::applied&&r.a==0&&writes->size()==65);
 setup(0x400000);r.a=c::I(0x200000)*0x1000000;const auto exponentBefore=r;fail=1;assert(writes->stage(0x71000,19));
 assert(exp::process(r,read,*writes,advance)==exp::Status::missingWord&&same(r,exponentBefore)&&writes->size()==1&&writes->latest(0x71000)==19);
 std::cout<<"PASS native Tape saturation-control contracts all late reads="<<cases<<" current P143 helper, mode/address/stack and last-store capacity rollback, zero allocations\n";
}
