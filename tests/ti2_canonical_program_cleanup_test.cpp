#include "virion/ti2_canonical_program_cleanup.hpp"
#include "virion/ti2_canonical_supervisor_schedule.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
namespace p=virion::ti2::canonical_program_cleanup;
namespace schedule=virion::ti2::canonical_supervisor_schedule;
static bool same(const p::Registers&a,const p::Registers&b){return a.r==b.r&&a.n==b.n&&a.m==b.m&&a.x0==b.x0&&a.x1==b.x1&&a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;}

static void scheduledRetirement(p::Word state,bool alreadyLoaded) {
 constexpr unsigned program=0x70000,other=0x71000;
 constexpr p::Word identity=0x120001,previousIdentity=0x130002;
 std::vector<p::Word> x(0xc0000),y(0x20000);
 unsigned missing=0xffffffffu;
 const auto read=[&](p::Space area,unsigned at)->std::optional<p::Word> {
  if(at>=x.size()||virion::ti2::wave_cache::key(area,at)==missing)return {};
  return area==p::Space::y&&at<y.size()?y[at]:x[at];
 };
 x[0x54131]=program;
 x[0x54132]=other;
 x[0x54133]=alreadyLoaded?program:other;
 x[0x5412f]=2;
 x[0x54130]=1;
 x[0x1f3a]=alreadyLoaded?identity:previousIdentity;
 x[0x1f3b]=alreadyLoaded?state:0x50000;
 x[program+2]=identity;
 x[program+3]=state;
 y[0x16]=1;
 // For a physical part, the cleanup's part callback can select a different
 // program. The result must still name the descriptor loaded by P5430B.
 x[0x1f76]=other;
 x[program+0x3e]=other;
 x[other+0x126]=other;

 const auto code=[](unsigned)->std::optional<p::Word>{return {};};
 const auto plans=[](unsigned,p::Word)->const virion::ti2::canonical_graph_construction::Plan*{return nullptr;};
 const auto unexpected=[](auto&...){assert(false);return schedule::voices::Status::invalidInput;};
 const schedule::ReturnStack stack{};
 auto writes=std::make_unique<schedule::Journal>();
 p::Registers registers;
 registers.m.fill(0xffffff);
 schedule::Cursor cursor;
 const auto step=[&](){return schedule::step(cursor,registers,read,code,code,*writes,plans,
                                            unexpected,unexpected,stack,0x123,0);};
 const auto began=step();
 assert(began&&!began.retiredProgram&&cursor.stage==schedule::Stage::select);
 if(alreadyLoaded) {
  // No context copy is needed here. This read fails in the final chain, after
  // the unlink and the previous resource chain have already been staged.
  missing=0x1f4e;
  assert(writes->stage(7,9));
  const auto before=registers;
  const auto rejected=step();
  assert(!rejected&&rejected.status==schedule::Status::missingWord&&!rejected.retiredProgram);
  assert(same(registers,before)&&cursor.stage==schedule::Stage::select&&!cursor.visits);
  assert(writes->size()==1&&writes->latest(7)==9&&!writes->latest(0x54133));
  missing=0xffffffffu;
  writes->clear();
 }
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 const auto retired=step();
 allocation_probe::trackAllocations=false;
 assert(retired&&retired.retiredProgram&&retired.retiredProgram->program==program&&
        retired.retiredProgram->identity==identity&&cursor.stage==schedule::Stage::select&&
        !allocation_probe::allocations);
 assert(x[0x54131]==program&&writes->latest(0x54131)==0&&writes->latest(0x54133)==0);
 assert(writes->latest(0x54132)==other);

 for(std::size_t i=0;i<writes->size();++i) {
  const auto& store=*writes->at(i);
  auto& bank=store.address>>24==1?y:x;
  bank.at(store.address&0xffffffu)=store.value;
 }
 writes->clear();
 const auto advanced=step();
 assert(advanced&&!advanced.retiredProgram&&advanced.nextEntry==0x53859);
}

int main(){
 std::vector<int>x(0xc0000),y(0x20000);std::optional<int> control=-1;unsigned missing=0xffffffffu;
 const auto read=[&](p::Space area,unsigned at)->std::optional<int>{if(virion::ti2::wave_cache::key(area,at)==missing)return {};if(area==p::Space::x&&at==0xffffe0)return control;if(at>=x.size())return {};return area==p::Space::x||at>=y.size()?x[at]:y[at];};
 p::Registers input;input.m.fill(0xffffff);input.r[1]=0x70000;auto r=input;auto writes=std::make_unique<p::Journal>();
 for(unsigned row=0;row<16;++row)for(unsigned field=0;field<7;++field)x[0x49951+7*row+field]=field==2?(row%2?0x70000:0x71000):123;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;auto result=p::process(0x51acd,r,read,*writes);allocation_probe::trackAllocations=false;
 assert(result&&!allocation_probe::allocations&&writes->size()==56&&writes->latest(0x49951+7+2)==0&&!writes->latest(0x49951+2)&&r.r[5]==0x49951+16*7&&r.n[5]==2&&r.b==0);
 writes->clear();r=input;missing=0x49951+15*7+2;assert(p::process(0x51acd,r,read,*writes).status==p::Status::missingWord&&same(r,input)&&!writes->size());missing=0xffffffffu;
 x[0x5c69c]=1;x[0x5c69a]=x[0x54132]=0x70000;r=input;assert(p::process(0x5c85e,r,read,*writes)&&writes->latest(0x5c69c)==0&&writes->latest(0xffffe0)==0x7fffff);
 writes->clear();r=input;control.reset();assert(p::process(0x5c85e,r,read,*writes).status==p::Status::missingWord&&same(r,input)&&!writes->size());x[0x5c69c]=0;assert(p::process(0x5c85e,r,read,*writes));
 x[0x53b03]=0x53983;x[0x53b04]=0x53985;x[0x53b05]=0x53b03;x[0x53b06]=0x10000;x[0x53983]=0x90000;x[0x53984]=0x10000;y[0x4d]=-1234;
 x[0x7001b]=0x74000;x[0x74000]=0x74040;x[0x74040]=0;r=input;writes->clear();assert(p::process(0x548be,r,read,*writes)&&writes->latest(0x7001b)==0&&writes->latest(0x74000)==-1234&&writes->latest(0x53b06)==0x10006);
 x[0x1f62]=0x73000;x[0x73000]=0x74000;r=input;writes->clear();assert(p::process(0x55add,r,read,*writes)&&writes->latest(0x1f62)==0&&writes->latest(0x73000)==0&&writes->latest(0x53b06)==0x10012);
 x[0x1f62]=0;x[0x7001b]=0;x[0x54133]=0x70000;x[0x5412f]=5;x[0x54130]=3;x[0x1f3b]=0x20000;y[0x16]=1;x[0x1f38]=0x74000;x[0x1f39]=0x75000;x[0x54131]=0x74000;
 r=input;writes->clear();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;result=p::process(0x542b8,r,read,*writes);allocation_probe::trackAllocations=false;
 assert(result&&!allocation_probe::allocations&&writes->latest(0x5412f)==4&&writes->latest(0x54130)==2&&writes->latest(0x74001)==0x75000&&writes->latest(0x75000)==0x74000&&writes->latest(0x54133)==0);
 assert(result.retiredProgram&&result.retiredProgram->program==0x70000&&result.retiredProgram->identity==0);
 r=input;writes->clear();const auto unlinked=p::process(0x542eb,r,read,*writes);assert(unlinked&&!unlinked.retiredProgram&&writes->latest(0x54133)==0);
 r=input;writes->clear();assert(writes->stage(7,9));missing=0x1f4e;const auto rejected=p::process(0x542b8,r,read,*writes);assert(rejected.status==p::Status::missingWord&&!rejected.retiredProgram&&same(r,input)&&writes->size()==1&&writes->latest(7)==9);missing=0xffffffffu;
 dsp_lab::runtime::FixedWriteJournal<int,unsigned,2> tiny;r=input;assert(p::process(0x542b8,r,read,tiny).status==p::Status::capacity&&same(r,input)&&!tiny.size());
 writes->clear();r=input;assert(p::process(0xdead,r,read,*writes).status==p::Status::unsupportedEntry&&same(r,input)&&!writes->size());r.m[7]=0x1000000;assert(p::process(0x54bfc,r,read,*writes).status==p::Status::invalidInput&&!writes->size());
 scheduledRetirement(0x10000,true);
 scheduledRetirement(0x20000,false);
 std::cout<<"PASS native program cleanup and staged physical descriptor retirement in both DE0 branches; standalone unlink, late failure, and subsequent visit emit no retirement; zero allocations\n";
}
