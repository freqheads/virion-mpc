#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include <virion/ti2_canonical_tape_scalars.hpp>
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
namespace c=virion::ti2::canonical_tape_scalars;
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
  for(unsigned i=0;i<65;++i)x[0x5ba8a+i]=0x400000;
  for(unsigned i=0;i<1025;++i)x[0x5f786+i]=int(i)*8191-0x400000;
  std::vector<int> record{0x3000};
  if(entry==0x5ba4c){record.push_back(0x5000);record.push_back(0x70000);}
  else if(entry==0x59234)record.push_back(0x70000);
  else if(entry==0x5b78b){record.insert(record.end(),{0x3001,0x70000,-0x800000,0});}
  else if(entry==0x5b75e){record.insert(record.end(),{0x70000,0,0x123456});}
  else if(entry==0x5c4e2){record.insert(record.end(),{0,0,0,0x70000,0x70001,0x70002,0x70003});}
  else if(entry==0x595bd){record.insert(record.end(),{0x3001,0x3002,0x45960e});}
  else if(entry==0x5abda){record.insert(record.end(),{0x3001,0x3002,0x70000});}
  else if(entry==0x5b836){record.insert(record.end(),{0x3001,0x3002,0x70000});}
  else {x[0x3001]=0xf38f8;x[0x5ccaa]=0x8000;record.insert(record.end(),{0x3001,0x3002,0x3003,0x70000,0x70001});}
  record.push_back(0xe85);for(unsigned i=0;i<record.size();++i)x[0x3100+i]=record[i];
 };
 unsigned cases=0;
 for(unsigned entry:{0x5ba4cu,0x59234u,0x5b78bu,0x5b75eu,0x5b836u,0x5c54eu,0x5c4e2u,0x5abdau,0x595bdu}){
  setup(entry);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  const auto status=c::process(static_cast<c::Entry>(entry),0x300,r,read,*writes,&stack);allocation_probe::trackAllocations=false;
  assert(status==c::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85&&writes->latest(entry==0x595bd?0x1000038:0x70000));const auto count=reads;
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
   setup(entry);x[0x3100+(entry==0x5ba4c?3:entry==0x59234?2:entry==0x5b78b?5:entry==0x5b75e?4:entry==0x5b836?4:entry==0x5c4e2?8:entry==0x5abda||entry==0x595bd?4:6)]=0x123456;
   const auto before=r;const auto late=graph::processGraph(entry,0xe85,0x300,r,read,*writes,&stack,0x12345,2);
   assert(!late&&late.status==graph::Status::unsupportedGraph&&same(r,before)&&!writes->size());
  }
  for(unsigned missing=1;missing<=count;++missing){setup(entry);fail=missing;const auto before=r;assert(writes->stage(0x71000,19));
   assert(c::process(static_cast<c::Entry>(entry),0x300,r,read,*writes,&stack)==c::Status::missingWord&&same(r,before)&&writes->size()==1&&writes->latest(0x71000)==19);++cases;
  }
  setup(entry);const auto before=r;dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> limited;assert(limited.stage(0x71000,19));
  assert(c::process(static_cast<c::Entry>(entry),0x300,r,read,limited,&stack)==c::Status::capacity&&same(r,before)&&limited.size()==1&&limited.latest(0x71000)==19);
  for(unsigned mode:{0x400u,0x800u,0x2000u,0x4000u,0x20000u,0x100000u,0x200000u,0x1000000u}){
   reads=0;assert(c::process(static_cast<c::Entry>(entry),mode,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,before)&&!reads&&!writes->size());
  }
 }
 setup(0x5b75e);const auto before=r;
 assert(c::process(c::Entry::integrator5B75E,0x300,r,read,*writes)==c::Status::invalidInput&&same(r,before)&&!writes->size());
 stack.size=63;for(unsigned i=0;i<63;++i)stack.top[i]=0x12345;
 assert(c::process(c::Entry::integrator5B75E,0x300,r,read,*writes,&stack)==c::Status::invalidInput&&same(r,before)&&!writes->size());
 x[0x3102]=0x10000;assert(c::process(c::Entry::integrator5B75E,0x300,r,read,*writes)==c::Status::applied);
 setup(0x5ba4c);reads=0;const auto unknown=r;assert(c::process(static_cast<c::Entry>(0x123456),0x300,r,read,*writes)==c::Status::invalidInput&&same(r,unknown)&&!reads);
 namespace saturation=virion::ti2::canonical_tape_saturation;
 for(auto entry:{saturation::Entry::controls5BD0E,saturation::Entry::shape5BD34}){
  const auto prepare=[&](){
   setup(0x5ba4c);
   x[0x1fa8]=0xc0000;x[0x5bcaa]=0x5bed3;x[0x5bcab]=64;x[0x5bcac]=0x240000;
   x[0x3100]=0x3000;x[0x3101]=0x5bcaa;x[0x3102]=0xe85;
   if(entry==saturation::Entry::shape5BD34){
    x[0x3100]=0x72000;x[0x3101]=0x72001;
    for(unsigned i=0;i<12;++i)x[0x72000+i]=i&1?-int(i)*0x8000:int(i)*0x8000;
    y[0x25]=4;y[0x26]=3;y[0x27]=0;y[0x34]=0x10000;y[0x35]=0x300000;
    y[0x36]=64;y[0x37]=0x5bed3;
    for(unsigned i=0;i<256;++i)x[0x5be53+i]=(int(i)-128)*0x8000;
   }
  };
  prepare();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  const auto status=saturation::process(entry,0x300,r,read,*writes,&stack);
  allocation_probe::trackAllocations=false;
  assert(status==saturation::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85);
  const auto readCount=reads;
  const auto expected=r;
  const auto pending=*writes;
  prepare();
  virion::ti2::canonical_fx_code::Bindings bindings;
  const auto pc=unsigned(entry);
  const auto* spec=virion::ti2::canonical_fx_code::spec(pc);
  assert(spec&&bindings.add(pc,0x12000,spec->words));
  const auto copied=graph::processGraph(0x12000,0xe85,0x300,r,read,*writes,&stack,0x12345,1,&bindings);
  assert(copied&&copied.nodes==1&&same(r,expected)&&writes->size()==pending.size());
  for(unsigned i=0;i<writes->size();++i)assert(writes->at(i)->address==pending.at(i)->address&&writes->at(i)->value==pending.at(i)->value);
  for(unsigned missing=1;missing<=readCount;++missing){
   prepare();fail=missing;
   const auto before=r;
   assert(writes->stage(0x71000,19));
   assert(saturation::process(entry,0x300,r,read,*writes,&stack)==saturation::Status::missingWord);
   assert(same(r,before)&&writes->size()==1&&writes->latest(0x71000)==19);
  }
  prepare();
  const auto before=r;
  dsp_lab::runtime::FixedWriteJournal<int,unsigned,4> limited;
  assert(limited.stage(0x71000,19));
  assert(saturation::process(entry,0x300,r,read,limited,&stack)==saturation::Status::capacity);
  assert(same(r,before)&&limited.size()==1&&limited.latest(0x71000)==19);
  stack.size=63;for(unsigned i=0;i<63;++i)stack.top[i]=0x12345;
  assert(saturation::process(entry,0x300,r,read,*writes,&stack)==saturation::Status::invalidInput);
  assert(same(r,before)&&!writes->size());
  prepare();
  x[0x3102]=0x123456;
  assert(!graph::processGraph(pc,0xe85,0x300,r,read,*writes,&stack,0x12345,2));
  assert(same(r,before)&&!writes->size());
  cases+=readCount;
 }
 namespace fixed=virion::ti2::canonical_fixed_filter_nodes;
 const auto prepareBiquad=[&](){
  setup(0x5ba4c);
  const std::array<int,7> arguments{{0x72000,0x72001,1,-2,3,-4,0xe85}};
  for(unsigned i=0;i<arguments.size();++i)x[0x3100+i]=arguments[i];
  y[0x26]=3;y[0x27]=0;y[0x38]=0x300000;y[0x39]=0x120000;
  y[0x3a]=0x100000;y[0x3b]=0x90000;y[0x3c]=-0x86000;
  for(unsigned i=0;i<9;++i)x[0x72000+i]=int(i)*12345-7000;
 };
 prepareBiquad();
 const auto initial=r;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 const auto biquadStatus=fixed::processBiquad(0x300,r,read,*writes,&stack);
 allocation_probe::trackAllocations=false;
 assert(biquadStatus==fixed::Status::applied&&!allocation_probe::allocations&&r.r[5]==0xe85);
 const auto readCount=reads;
 const auto expected=r;
 const auto image=*writes;
 fixed::Result registerFree;
 const fixed::Context context{initial.r[3],{initial.m[0],initial.m[1],initial.m[2],initial.m[3]}};
 prepareBiquad();
 assert(fixed::process(fixed::Entry::biquad,context,read,*writes,registerFree)==fixed::Status::applied);
 assert(reads==readCount&&same(r,initial)&&registerFree.nextEntry==0xe85&&writes->size()==image.size());
 for(unsigned i=0;i<writes->size();++i)assert(writes->at(i)->address==image.at(i)->address&&writes->at(i)->value==image.at(i)->value);
 prepareBiquad();
 virion::ti2::canonical_fx_code::Bindings bindings;
 const auto* spec=virion::ti2::canonical_fx_code::spec(0x596a1);
 assert(spec&&bindings.add(0x596a1,0x12000,spec->words));
 const auto joined=graph::processGraph(0x12000,0xe85,0x300,r,read,*writes,&stack,0x12345,1,&bindings);
 assert(joined&&joined.nodes==1&&same(r,expected));
 for(unsigned missing=1;missing<=readCount;++missing){
  prepareBiquad();fail=missing;
  assert(writes->stage(0x71000,19));
  assert(fixed::processBiquad(0x300,r,read,*writes,&stack)==fixed::Status::missingWord);
  assert(same(r,initial)&&writes->size()==1&&writes->latest(0x71000)==19);
 }
 prepareBiquad();
 dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> limited;
 assert(limited.stage(0x71000,19));
 assert(fixed::processBiquad(0x300,r,read,limited,&stack)==fixed::Status::capacity);
 assert(same(r,initial)&&limited.size()==1&&limited.latest(0x71000)==19);
 stack.size=62;for(unsigned i=0;i<62;++i)stack.top[i]=0x12345;
 assert(fixed::processBiquad(0x300,r,read,*writes,&stack)==fixed::Status::invalidInput);
 assert(same(r,initial)&&!writes->size());
 prepareBiquad();x[0x3106]=0x123456;
 assert(!graph::processGraph(0x596a1,0xe85,0x300,r,read,*writes,&stack,0x12345,2));
 assert(same(r,initial)&&!writes->size());
 cases+=readCount;
 std::cout<<"PASS native Tape scalar registry/rollback contracts all late reads="<<cases<<" mode/entry/stack/capacity rollback and zero allocations\n";
}
