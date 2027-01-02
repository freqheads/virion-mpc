#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
namespace c=virion::ti2::canonical_tape_saturation_audio;
namespace graph=virion::ti2::canonical_threaded_fx_graph;
static bool same(const c::Registers&a,const c::Registers&b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}
int main(){
 std::vector<int>x(0xc0000),y(0x20000);unsigned reads=0,fail=0;
 const auto read=[&](c::Space ar,unsigned at)->std::optional<int>{++reads;if(fail&&reads==fail)return {};if(at>=x.size())return {};return ar==c::Space::x||at>=0x20000?x[at]:y[at];};
 auto writes=std::make_unique<c::Journal>();auto expectedWrites=std::make_unique<c::Journal>();c::Registers r;virion::ti2::canonical_registers::ReturnStack stack;
 const auto setup=[&](int drive,unsigned frames){
  writes->clear();reads=fail=0;r={};r.m.fill(0xffffff);r.r[3]=0x3100;stack={};
  x[0x3100]=0x74000;x[0x3101]=0x75000;x[0x3102]=0xe85;
  y[0x25]=int(frames/2);y[0x26]=int(frames/2-1);y[0x27]=0;y[0x34]=drive;y[0x35]=0x400000;y[0x36]=0x100;y[0x37]=0x5000;
  for(unsigned i=0;i<frames+8;++i){x[0x74000+i]=int(i%7)*10000-30000;x[0x75000+i]=77;}
  for(unsigned i=0x4d00;i<0x5300;++i)x[i]=int(i)-0x5000;
 };
 unsigned cases=0;
 for(int drive:{0,65535,65536,-65537,0x7fffff,-0x800000})for(unsigned frames:{4u,16u}){
  setup(drive,frames);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  const auto status=c::process(0x300,r,read,*writes,&stack);allocation_probe::trackAllocations=false;
  assert(status==c::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85&&writes->latest(0x75000+frames-1));const auto count=reads;
  const auto expected=r;*expectedWrites=*writes;
  for(unsigned copied=0;copied<2;++copied){
   setup(drive,frames);virion::ti2::canonical_fx_code::Bindings bindings;const auto* spec=virion::ti2::canonical_fx_code::spec(0x5bd34);
   assert(spec&&spec->constructor==0x5bd28&&spec->words==68&&bindings.add(spec->source,0x12000,spec->words));
   allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
   const auto joined=graph::processGraph(copied?0x12000:0x5bd34,0xe85,0x300,r,read,*writes,&stack,0x12345,1,copied?&bindings:nullptr);
   allocation_probe::trackAllocations=false;
   assert(joined&&joined.nodes==1&&same(r,expected)&&!allocation_probe::allocations&&writes->size()==expectedWrites->size());
   for(unsigned i=0;i<writes->size();++i)assert(writes->at(i)->address==expectedWrites->at(i)->address&&writes->at(i)->value==expectedWrites->at(i)->value);
   setup(drive,frames);x[0x3102]=0x123456;const auto prior=r;assert(writes->stage(0x71000,19));
   const auto late=graph::processGraph(copied?0x12000:0x5bd34,0xe85,0x300,r,read,*writes,&stack,0x12345,2,copied?&bindings:nullptr);
   assert(!late&&late.status==graph::Status::unsupportedGraph&&same(r,prior)&&writes->size()==1&&writes->latest(0x71000)==19);
  }
  for(unsigned missing=1;missing<=count;++missing){
   setup(drive,frames);fail=missing;const auto before=r;assert(writes->stage(0x71000,19));
   const auto actual=c::process(0x300,r,read,*writes,&stack);
   if(actual!=c::Status::missingWord)std::cerr<<"missing read="<<missing<<" drive="<<drive<<" status="<<unsigned(actual)<<'\n';
   assert(actual==c::Status::missingWord&&same(r,before)&&writes->size()==1&&writes->latest(0x71000)==19);++cases;
  }
  setup(drive,frames);const auto before=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,5> limited;
  assert(c::process(0x300,r,read,limited,&stack)==c::Status::capacity&&same(r,before)&&!limited.size());
 }
 for(unsigned size:{60u,61u,62u})for(int drive:{65535,65536}){
  setup(drive,4);stack.size=size;for(unsigned i=0;i<size;++i)stack.top[i]=0x12345;const auto prior=r;
  const auto result=c::process(0x300,r,read,*writes,&stack);
  if(size==60||(size==61&&drive==65535))assert(result==c::Status::applied);
  else assert(result==c::Status::invalidInput&&same(r,prior)&&!writes->size());
 }
 setup(0,4);const auto before=r;assert(c::process(0x300,r,read,*writes)==c::Status::invalidInput&&same(r,before)&&!reads);
 for(unsigned mode:{0x400u,0x800u,0x2000u,0x4000u,0x20000u,0x100000u,0x200000u,0x1000000u}){
  setup(0,4);const auto prior=r;assert(c::process(mode,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,prior)&&!reads&&!writes->size());
 }
 for(unsigned cell:{0x25u,0x26u})for(int count:{-1,0,cell==0x25?257:256}){
  setup(65536,4);y[cell]=count;const auto prior=r;assert(c::process(0x300,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,prior)&&!writes->size());
 }
 // Pending curve/global/source words are observed, and stores never escape the journal.
 setup(0,4);const auto zero=r;assert(writes->stage(0x1000034,65536));
 assert(c::process(0x300,r,read,*writes,&stack)==c::Status::applied&&r.x1==512&&y[0x34]==0&&x[0x75000]==77&&!same(r,zero));
 setup(65536,4);x[0x3100]=0xc0000;const auto invalid=r;assert(c::process(0x300,r,read,*writes,&stack)==c::Status::invalidAddress&&same(r,invalid)&&!writes->size());
 std::cout<<"PASS native Tape saturation audio registry/prescale/loop/stack/geometry contracts, all missing reads="<<cases<<", ordered-store and late-graph rollback, pending forwarding and zero allocations\n";
}
