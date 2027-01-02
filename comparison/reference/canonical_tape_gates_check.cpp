#include <virion/ti2_canonical_tape_gates.hpp>
#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include "dsp56kEmu/dsp.h"
#include "../../tests/allocation_probe.cpp"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_tape_gates;
namespace cm=virion::ti2::canonical_memory;
namespace s=virion::ti2::canonical_startup;
namespace bus=virion::ti2::canonical_bus;
static_assert(!g_useJIT,"Full interpreter reference required");
int main(int argc,char**argv){try{
 if(argc!=2)return 2;
 DefaultMemoryValidator validator;Peripherals56367 py;Peripherals56362 px(&py);Memory memory(validator,0x100000,0x100000,0x20000);auto cpu=std::make_unique<DSP>(memory,&px,&py);auto& dsp=*cpu;
 s::Owner startup;if(startup.freshOsTirusAllocation()!=s::Status::applied)return 2;
 std::vector<cm::Seed> seeds;std::ifstream input(argv[1]);unsigned area,address,value;
 while(input>>std::hex>>area>>address>>value){memory.set(EMemArea(area),address,value);seeds.push_back({area==0?cm::Area::p:area==1?cm::Area::x:cm::Area::y,address,s::rc::pointer(value)});}
 if(!input.eof()||startup.load(seeds.data(),seeds.size())!=s::Status::applied)return 2;
 auto native=startup.memory();bus::Peripherals peripherals;const bus::ReadView read{&native,&peripherals};
 const auto fixture=[&](cm::Area ar,unsigned at,int v){if(ar==cm::Area::p)dsp.memWriteP(at,unsigned(v)&0xffffffu);else memory.set(ar==cm::Area::x?MemArea_X:MemArea_Y,at,unsigned(v)&0xffffffu);if(native.write(ar,at,v)!=cm::Status::applied)throw std::runtime_error("fixture");};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v&0xffffffu));};const auto reg=[&](EReg r){TReg24 v;dsp.readReg(r,v);return unsigned(v.var);};const auto acc=[&](EReg r){TReg56 v;dsp.readReg(r,v);return dsp_lab::sign_extend(std::uint64_t(v.var)&0xffffffffffffffULL,56);};
 std::mt19937 random(0x5ba4c);const auto word=[&](){return s::rc::pointer(random()&0xffffffu);};auto writes=std::make_unique<c::Journal>();std::uint64_t checks=0;unsigned visits=0,firstUse=0,rescaled=0;virion::ti2::canonical_registers::ReturnStack stack;
 for(unsigned copied=0;copied<2;++copied)for(unsigned source:{0x54e29u,0x54eacu,0x54e8au,0x5c662u})for(unsigned scene=0;scene<128;++scene){
  const unsigned output=scene&16?0x3100:scene&8?0x3000:0x70000;
  const unsigned frames=8u<<(scene%4),shift=3+scene%4;
  fixture(cm::Area::y,0x22,int(frames));fixture(cm::Area::y,0x20,int(shift));fixture(cm::Area::x,0x1fa7,0x10000);fixture(cm::Area::x,0x5c656,1024);
  fixture(cm::Area::x,0x3000,scene%4==0?0:scene%4==1?0x7fffef:scene%4==2?0x7ffff0:word());fixture(cm::Area::x,0x3001,word());fixture(cm::Area::x,0x3002,word());
  if(source==0x54eac&&scene%4==0){fixture(cm::Area::x,0x3001,0);fixture(cm::Area::x,0x3002,0);}
  fixture(cm::Area::x,0x3180,0x1ef0);
  std::vector<int>record;
  if(source==0x54e8a)record={0x3000,0x7f};
  else if(source==0x54eac)record={0x3000,0x3001,0x3002,scene%3?0:int(frames),0x7c};
  else if(source==0x54e29)record={0x3000,scene%3?0:int(frames),0x7e};
  else {record={int(output)};constexpr int levels[]{0,1,1023,1024,1025,-1024,-1025,-0x800000};for(unsigned i=0;i<frames;++i)fixture(cm::Area::x,output+i,scene<64?levels[scene%8]:word());}
  record.push_back(0x1ef0);for(unsigned i=0;i<record.size();++i)fixture(cm::Area::x,0x3100+i,s::rc::pointer(unsigned(record[i])));
  c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&32?0x12ffff:0xffffff;}
  initial.r[3]=0x3100;initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();initial.a=123;initial.b=-456;
  wr(Reg_SR,0x300);wr(Reg_LA,0x12345);wr(Reg_LC,7);wr(Reg_SP,0);dsp.writeReg(Reg_SC,TReg5(0));
  for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_N0+i),initial.n[i]);wr(EReg(Reg_M0+i),initial.m[i]);}
  wr(Reg_X0,unsigned(initial.x0));wr(Reg_X1,unsigned(initial.x1));wr(Reg_Y0,unsigned(initial.y0));wr(Reg_Y1,unsigned(initial.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
  const unsigned copiedEntry=0x12000;
  const unsigned words=memory.get(MemArea_P,source-3)+1;
  const auto* spec=virion::ti2::canonical_fx_code::spec(source);
  if(!spec||spec->words!=words||spec->constructor!=memory.get(MemArea_P,source-5))throw std::runtime_error("original code identity");
  virion::ti2::canonical_fx_code::Bindings bindings;
  if(copied&&!bindings.add(source,copiedEntry,words))throw std::runtime_error("copied code binding");
  if(copied)for(unsigned i=0;i<words;++i)fixture(cm::Area::p,copiedEntry+i,s::rc::pointer(memory.get(MemArea_P,source+i)));
  dsp.setPC(copied?copiedEntry:source);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef0&&++steps<40000){firstUse+=unsigned(dsp.getPC().var)==(copied&&source==0x5b75e?copiedEntry+14:0x5b76c);rescaled+=unsigned(dsp.getPC().var)==(copied&&source==0x5c54e?copiedEntry+27:0x5c569);dsp.execInterpreter();}if(steps>=40000)throw std::runtime_error("watchdog");
  auto result=initial;writes->clear();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto status=c::process(static_cast<c::Entry>(source),0x300,result,read,*writes,&stack);allocation_probe::trackAllocations=false;
  if(copied){
   auto joined=initial;auto pending=std::make_unique<c::Journal>();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
   const auto graph=virion::ti2::canonical_threaded_fx_graph::processGraph(copiedEntry,0x1ef0,0x300,joined,read,*pending,&stack,0x12345,1,&bindings);
   allocation_probe::trackAllocations=false;
   if(!graph||graph.nodes!=1||allocation_probe::allocations)throw std::runtime_error("copied native graph dispatch");
   result=joined;*writes=*pending;
  }
  if(status!=c::Status::applied||allocation_probe::allocations){std::cerr<<"native source="<<std::hex<<source<<" scene="<<scene<<" status="<<unsigned(status)<<'\n';return 1;}
  if(bus::publish(native,peripherals,*writes)!=bus::Status::applied)throw std::runtime_error("publication");
  const auto equal=[&](auto expected,auto actual,const char*kind,unsigned index){++checks;if(expected!=actual){std::cerr<<kind<<" source="<<std::hex<<source<<" index="<<index<<" scene="<<scene<<" native="<<expected<<" original="<<actual<<'\n';throw std::runtime_error("mismatch");}};
  for(unsigned i=0;i<8;++i){equal(result.r[i],reg(EReg(Reg_R0+i)),"R",i);equal(result.n[i],reg(EReg(Reg_N0+i)),"N",i);equal(result.m[i],reg(EReg(Reg_M0+i)),"M",i);}
  for(unsigned i=0;i<4;++i)equal(std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],s::rc::pointer(reg(EReg(Reg_X0+i))),"data",i);equal(result.a,acc(Reg_A),"A",0);equal(result.b,acc(Reg_B),"B",0);
  for(auto ar:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(ar==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){const auto expected=native.read(ar,at);if(!expected)throw std::runtime_error("unknown word");equal(*expected,s::rc::pointer(memory.get(ar==cm::Area::x?MemArea_X:ar==cm::Area::y?MemArea_Y:MemArea_P,at)),"RAM",at);}
  equal(reg(Reg_SP),0u,"SP",0);equal(reg(Reg_LA),0x12345u,"LA",0);equal(reg(Reg_LC),7u,"LC",0);if(dsp.hasPendingInterrupts())throw std::runtime_error("pending IRQ");++visits;
 }
 std::cout<<"PASS native Tape gate nodes visits="<<visits<<" checks="<<checks<<" firstUse="<<firstUse<<" rescaled="<<rescaled<<" maxError=0; original/copy bodies, current memory, independent RAM/registers, activity/skip/quiet gates, aliases and no allocation; native copied registry dispatch; no ordinary playback qualification\n";
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}return 0;}
