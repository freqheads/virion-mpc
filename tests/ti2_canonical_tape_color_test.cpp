#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
namespace c=virion::ti2::canonical_tape_color;
namespace g=virion::ti2::canonical_threaded_fx_graph;
template<class Read,class Writes>static c::Status process(unsigned entry,unsigned mode,c::Registers&r,const Read&read,Writes&w,const virion::ti2::canonical_registers::ReturnStack*stack){
 if(entry==0x54df3)return virion::ti2::canonical_tape_branch::process(mode,r,read,w);
 if(entry==0x5abda)return c::process(mode,r,read,w);
 if(entry==0x595bd)return virion::ti2::canonical_tape_color_coefficients::process(mode,r,read,w);
 return virion::ti2::canonical_tape_color_filter::process(mode,r,read,w,stack);
}
static bool same(const c::Registers&a,const c::Registers&b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}
int main(){
 std::vector<int>x(0xc0000),y(0x20000);unsigned reads=0,fail=0;
 const auto read=[&](c::Space ar,unsigned at)->std::optional<int>{++reads;if(fail&&reads==fail)return {};if(at>=x.size())return {};return ar==c::Space::x||at>=0x20000?x[at]:y[at];};
 auto writes=std::make_unique<c::Journal>();auto expectedWrites=std::make_unique<c::Journal>();c::Registers r;virion::ti2::canonical_registers::ReturnStack stack;
 const auto setup=[&](unsigned entry){
  writes->clear();reads=fail=0;r={};r.m.fill(0xffffff);r.r[3]=0x3100;stack={};
  x[0x3000]=0x600000;x[0x3001]=0x300000;x[0x3002]=0x400000;y[0x43]=0;
  for(unsigned at=0x59990;at<0x5a800;++at)x[at]=int(at%8192)*1024;
  for(unsigned i=0;i<40;++i)x[0x74000+i]=int(i%11)*10000-50000;
  for(unsigned i=0;i<5;++i)y[0x38+i]=int(i+1)*65536;
  y[0x26]=7;y[0x27]=-1;
  x[0x3180]=0xe85;
  const std::vector<int>record=entry==0x54df3?std::vector<int>{0x80}:entry==0x5abda?std::vector<int>{0x3000,0x3001,0x3002,0x70000,0xe85}:
   entry==0x595bd?std::vector<int>{0x3000,0x3001,0x3002,0x45960e,0xe85}:
   std::vector<int>{0x74008,0x75000,12345,-54321,65432,-23456,0xe85};
  for(unsigned i=0;i<record.size();++i)x[0x3100+i]=record[i];
 };
 unsigned cases=0;
 for(unsigned entry:{0x54df3u,0x5abdau,0x595bdu,0x596a1u}){
  setup(entry);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  const auto status=process(entry,0x300,r,read,*writes,&stack);allocation_probe::trackAllocations=false;
  assert(status==c::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85);const auto count=reads;const auto expected=r;*expectedWrites=*writes;
  for(unsigned copied=0;copied<2;++copied){
   setup(entry);virion::ti2::canonical_fx_code::Bindings bindings;const auto*spec=virion::ti2::canonical_fx_code::spec(entry);assert(spec&&bindings.add(entry,0x12000,spec->words));
   allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
   const auto joined=g::processGraph(copied?0x12000:entry,0xe85,0x300,r,read,*writes,&stack,0x12345,1,copied?&bindings:nullptr);allocation_probe::trackAllocations=false;
   assert(joined&&joined.nodes==1&&same(r,expected)&&!allocation_probe::allocations&&writes->size()==expectedWrites->size());
   for(unsigned i=0;i<writes->size();++i)assert(writes->at(i)->address==expectedWrites->at(i)->address&&writes->at(i)->value==expectedWrites->at(i)->value);
   setup(entry);x[entry==0x54df3?0x3180:0x3100+(entry==0x596a1?6:4)]=0x123456;const auto prior=r;assert(writes->stage(0x71000,19));
   const auto late=g::processGraph(copied?0x12000:entry,0xe85,0x300,r,read,*writes,&stack,0x12345,2,copied?&bindings:nullptr);
   assert(!late&&late.status==g::Status::unsupportedGraph&&same(r,prior)&&writes->size()==1&&writes->latest(0x71000)==19);
  }
  for(unsigned missing=1;missing<=count;++missing){
   setup(entry);fail=missing;const auto before=r;assert(writes->stage(0x71000,19));const auto actual=process(entry,0x300,r,read,*writes,&stack);
   if(actual!=c::Status::missingWord)std::cerr<<"missing-read entry="<<std::hex<<entry<<std::dec<<" read="<<missing<<" status="<<unsigned(actual)<<'\n';
   assert(actual==c::Status::missingWord&&same(r,before)&&writes->size()==1&&writes->latest(0x71000)==19);++cases;
  }
  setup(entry);const auto before=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> limited;assert(limited.stage(0x71000,19));
  const auto full=process(entry,0x300,r,read,limited,&stack);
  if(entry==0x54df3)assert(full==c::Status::applied&&limited.size()==1&&limited.latest(0x71000)==19);
  else assert(full==c::Status::capacity&&same(r,before)&&limited.size()==1&&limited.latest(0x71000)==19);
  if(entry!=0x5abda&&entry!=0x54df3){setup(entry);const auto prior=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,4> partial;assert(process(entry,0x300,r,read,partial,&stack)==c::Status::capacity&&same(r,prior)&&!partial.size());}
  for(unsigned mode:{0x400u,0x800u,0x2000u,0x4000u,0x20000u,0x100000u,0x200000u,0x1000000u}){setup(entry);const auto prior=r;assert(process(entry,mode,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,prior)&&!reads&&!writes->size());}
  setup(entry);x[0x3100]=0xc0000;const auto bad=r;assert(process(entry,0x300,r,read,*writes,&stack)==c::Status::invalidAddress&&same(r,bad)&&!writes->size());
 }
 setup(0x595bd);x[0x3103]=0x123456;
 assert(process(0x595bd,0x300,r,read,*writes,&stack)==c::Status::applied&&r.r[4]==0xe85);
 setup(0x595bd);x[0x3103]=0x523456;const auto unsupported=r;assert(writes->stage(0x71000,19));
 assert(process(0x595bd,0x300,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,unsupported)&&writes->size()==1&&writes->latest(0x71000)==19);
 setup(0x595bd);assert(writes->stage(0x3000,0x100000));assert(process(0x595bd,0x300,r,read,*writes,&stack)==c::Status::applied&&r.r[2]==0x5a6bb&&x[0x3000]==0x600000);
 setup(0x596a1);const auto before=r;
 assert(process(0x596a1,0x300,r,read,*writes,nullptr)==c::Status::invalidInput&&same(r,before)&&!reads);
 for(unsigned size:{61u,62u}){setup(0x596a1);stack.size=size;for(unsigned i=0;i<size;++i)stack.top[i]=0x12345;const auto prior=r;
  const auto actual=process(0x596a1,0x300,r,read,*writes,&stack);if(size==61)assert(actual==c::Status::applied);else assert(actual==c::Status::invalidInput&&same(r,prior)&&!reads&&!writes->size());}
 for(int count:{-1,0,256}){setup(0x596a1);y[0x26]=count;const auto prior=r;assert(process(0x596a1,0x300,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,prior)&&!writes->size());}
 setup(0x596a1);y[0x26]=255;r.m[0]=0x12ffff;
 assert(process(0x596a1,0x300,r,read,*writes,&stack)==c::Status::applied&&r.r[2]==0x751ff&&r.r[3]==0x3107&&r.m[6]==0x12ffff);
 std::cout<<"PASS native Tape branch/resonance/bandpass/filter copied registry contracts, all missing reads="<<cases<<", callback/mode/address/DO-stack/geometry/partial-capacity/late-graph rollback, pending forwarding and zero allocations\n";
}
