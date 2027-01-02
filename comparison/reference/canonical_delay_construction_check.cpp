#include <virion/ti2_canonical_delay_construction.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include <virion/ti2_canonical_main_raw511.hpp>
#include <virion/ti2_canonical_fractional_delay.hpp>
#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include <virion/ti2_canonical_delay_controls.hpp>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_delay_construction;
namespace cm=virion::ti2::canonical_memory;
namespace s=virion::ti2::canonical_startup;
namespace bus=virion::ti2::canonical_bus;
namespace graph=virion::ti2::canonical_threaded_fx_graph;
static_assert(!g_useJIT,"Full interpreter reference required");
int main(int argc,char**argv){try{
 if(argc!=2)return 2;
 DefaultMemoryValidator validator;Peripherals56367 py;Peripherals56362 px(&py);
 Memory memory(validator,0x100000,0x100000,0x20000);
 auto cpu=std::make_unique<DSP>(memory,&px,&py);auto& dsp=*cpu;
 s::Owner startup;if(startup.freshOsTirusAllocation()!=s::Status::applied)return 2;
 std::vector<cm::Seed> seeds;std::ifstream input(argv[1]);unsigned area,address,value;
 while(input>>std::hex>>area>>address>>value){memory.set(EMemArea(area),address,value);seeds.push_back({area==0?cm::Area::p:area==1?cm::Area::x:cm::Area::y,address,s::rc::pointer(value)});}
 if(!input.eof()||startup.load(seeds.data(),seeds.size())!=s::Status::applied)return 2;
 auto native=startup.memory();bus::Peripherals peripherals;const bus::ReadView read{&native,&peripherals};
 const auto fixture=[&](cm::Area ar,unsigned at,int v){if(ar==cm::Area::p)dsp.memWriteP(at,unsigned(v)&0xffffffu);else memory.set(ar==cm::Area::x?MemArea_X:MemArea_Y,at,unsigned(v)&0xffffffu);if(native.write(ar,at,v)!=cm::Status::applied)throw std::runtime_error("fixture");};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v&0xffffffu));};
 const auto reg=[&](EReg r){TReg24 v;dsp.readReg(r,v);return unsigned(v.var);};
 const auto acc=[&](EReg r){TReg56 v;dsp.readReg(r,v);return dsp_lab::sign_extend(std::uint64_t(v.var)&0xffffffffffffffULL,56);};
 std::mt19937 random(0x5c3ea);const auto word=[&](){return s::rc::pointer(random()&0xffffffu);};
 auto writes=std::make_unique<virion::ti2::wave_cache::Writes>();std::uint64_t checks=0;unsigned visits=0,firstNull=0,secondNull=0,twoBanks=0,reused=0;
 constexpr unsigned capacities[]{0,1,0x7f,0x80,0x7fff,0x8000,0x8001,0x10000,0x100001,0x3effff,0x3f0000,0x3f7fff,0x3f8000,0x3f8001,0x3fffff,0x400000,0x7ffffe,0x7fffff};
 for(unsigned graph=0;graph<2;++graph)for(unsigned heap=0;heap<4;++heap)for(unsigned capacity:capacities){
  // Explicit controlled heap contexts, independent of constructor output.
  const unsigned heapSize=heap==0?0:heap==1?0x8200:heap==2?0x18000:0x30000;
  for(unsigned at=0x53983;at<0x53b03;++at)fixture(cm::Area::x,at,word());
  fixture(cm::Area::x,0x53983,0x80000);fixture(cm::Area::x,0x53984,int(heapSize));
  fixture(cm::Area::x,0x53b03,0x53983);fixture(cm::Area::x,0x53b04,0x53985);fixture(cm::Area::x,0x53b05,0x53b03);fixture(cm::Area::x,0x53b06,int(heapSize));
  fixture(cm::Area::x,0x53b07,word());fixture(cm::Area::x,0x1f02,0x7ff00);
  for(unsigned at=0x80000;at<0xb0000;++at)fixture(cm::Area::x,at,word());
  for(unsigned at=0x34;at<=0x36;++at)fixture(cm::Area::y,at,word());fixture(cm::Area::y,0x16,1);
  fixture(cm::Area::x,0x3000,int(capacity));
  for(unsigned at=0x3100;at<0x3108;++at)fixture(cm::Area::x,at,word());
  fixture(cm::Area::x,0x3100,0);fixture(cm::Area::x,0x3101,0x3000);fixture(cm::Area::x,0x3102,0x3200);fixture(cm::Area::x,0x3103,0x1ef0);
  c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=0xffffff;}
  initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();initial.a=123;initial.b=-456;
  initial.r[1]=0x3000;initial.r[3]=graph?0x3100:0x3102;
  // Second visit to graph consumes its actual retained descriptor, not a seed
  // copied from the other implementation. Direct entry allocates again.
  for(unsigned tick=0;tick<2;++tick){
   if(graph)initial.r[3]=0x3100;
   wr(Reg_SR,0x300);wr(Reg_LA,0x12345);wr(Reg_LC,7);wr(Reg_SP,0);dsp.writeReg(Reg_SC,TReg5(0));
   for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_N0+i),initial.n[i]);wr(EReg(Reg_M0+i),initial.m[i]);}
   wr(Reg_X0,unsigned(initial.x0));wr(Reg_X1,unsigned(initial.x1));wr(Reg_Y0,unsigned(initial.y0));wr(Reg_Y1,unsigned(initial.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
   // Real caller JSR; threaded graph returns at R5, direct entry uses RTS.
   memory.set(MemArea_P,0x1eec,0x0bf080);memory.set(MemArea_P,0x1eed,graph?0x5c3de:0x5c3ea);dsp.setPC(0x1eec);
   unsigned steps=0,bankCalls=0;bool firstFailed=false,secondFailed=false;
   do{const auto pc=unsigned(dsp.getPC().var);if(pc==0x5c422)++bankCalls;if(pc==0x5c3fa&&!acc(Reg_A))firstFailed=true;if(pc==0x5c41b&&!acc(Reg_A))secondFailed=true;dsp.execInterpreter();}while(unsigned(dsp.getPC().var)!=(graph?0x1ef0u:0x1eeeu)&&++steps<30000);
   if(steps>=30000)throw std::runtime_error("original watchdog");
   auto result=initial;writes->clear();
   const auto status=c::process(graph?c::Entry::graph5C3DE:c::Entry::allocate5C3EA,0x300,result,read,*writes);
   if(status!=c::Status::applied){std::cerr<<"native status="<<unsigned(status)<<" graph="<<graph<<" heap="<<heap<<" capacity="<<std::hex<<capacity<<" tick="<<tick<<'\n';return 1;}
   if(bus::publish(native,peripherals,*writes)!=bus::Status::applied)throw std::runtime_error("publication");
   const auto equal=[&](auto expected,auto actual,const char*kind,unsigned index){++checks;if(expected!=actual){std::cerr<<kind<<" index="<<index<<" graph="<<graph<<" heap="<<heap<<" capacity="<<std::hex<<capacity<<" tick="<<tick<<" native="<<expected<<" original="<<actual<<'\n';throw std::runtime_error("mismatch");}};
   for(unsigned i=0;i<8;++i){equal(result.r[i],reg(EReg(Reg_R0+i)),"R",i);equal(result.n[i],reg(EReg(Reg_N0+i)),"N",i);equal(result.m[i],reg(EReg(Reg_M0+i)),"M",i);}
   for(unsigned i=0;i<4;++i)equal(std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],s::rc::pointer(reg(EReg(Reg_X0+i))),"data",i);
   equal(result.a,acc(Reg_A),"A",0);equal(result.b,acc(Reg_B),"B",0);
   for(auto ar:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(ar==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){if(ar==cm::Area::p&&at>=0x1eec&&at<=0x1eed)continue;const auto expected=native.read(ar,at);if(!expected)throw std::runtime_error("unknown native word");equal(*expected,s::rc::pointer(memory.get(ar==cm::Area::x?MemArea_X:ar==cm::Area::y?MemArea_Y:MemArea_P,at)),"RAM",at);}
   equal(reg(Reg_SP),graph?1u:0u,"SP",0);equal(reg(Reg_LA),0x12345u,"LA",0);equal(reg(Reg_LC),7u,"LC",0);if(dsp.hasPendingInterrupts())throw std::runtime_error("pending IRQ");
   firstNull+=firstFailed;secondNull+=secondFailed;twoBanks+=bankCalls==2;reused+=bankCalls==0;initial=result;++visits;
  }
 }
 graph::ReturnStack entryStack;
 const auto loadedEntry=[&](unsigned source,unsigned scene,virion::ti2::canonical_fx_code::Bindings& bindings){
  const auto* spec=virion::ti2::canonical_fx_code::spec(source);if(!spec)throw std::runtime_error("missing native code identity");
  if(memory.get(MemArea_P,source-5)!=spec->constructor||memory.get(MemArea_P,source-3)+1!=spec->words)throw std::runtime_error("original code header mismatch");
  if(!(scene&64))return source;
  for(unsigned i=0;i<spec->words;++i)fixture(cm::Area::p,0x12000+i,s::rc::pointer(memory.get(MemArea_P,source+i)));
  if(!bindings.add(source,0x12000,spec->words))throw std::runtime_error("copied code binding");return 0x12000u;
 };
 unsigned clears=0;const auto constructorChecks=checks;
 for(unsigned scene=0;scene<192;++scene){
  constexpr unsigned descriptor=0x80000,first=0x82000,second=0x8a000;
  const unsigned count=scene%3==0?16:scene%3==1?512:32766;
  const bool pair=scene&1;const int active=scene&2?0x10000:0,previous=scene&4?-0x10000:0;
  for(unsigned at=first;at<first+count;++at)fixture(cm::Area::x,at,word());
  for(unsigned at=second;at<second+512;++at)fixture(cm::Area::x,at,word());
  const std::array<int,8> fields{{int(first),int(count-1),int(first),int(count),pair?int(second):0,511,int(second),512}};
  for(unsigned i=0;i<fields.size();++i)fixture(cm::Area::x,descriptor+i,fields[i]);
  fixture(cm::Area::x,0x3000,active);fixture(cm::Area::x,0x3200,descriptor);
  fixture(cm::Area::x,0x55248,scene%4==0?0x400001:scene%4==1?0x400000:scene%4==2?0:-1);
  const std::array<int,4> record{{0x3000,0x3200,previous,0x1ef0}};
  for(unsigned i=0;i<record.size();++i)fixture(cm::Area::x,0x3100+i,record[i]);
  c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=0xffffff;}
  initial.r[1]=scene&8?0:0x70000;initial.r[3]=0x3100;
  initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();initial.a=123;initial.b=-456;
  wr(Reg_SR,0x300);wr(Reg_LA,0x12345);wr(Reg_LC,7);wr(Reg_SP,0);dsp.writeReg(Reg_SC,TReg5(0));
  for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_N0+i),initial.n[i]);wr(EReg(Reg_M0+i),initial.m[i]);}
  wr(Reg_X0,unsigned(initial.x0));wr(Reg_X1,unsigned(initial.x1));wr(Reg_Y0,unsigned(initial.y0));wr(Reg_Y1,unsigned(initial.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
  virion::ti2::canonical_fx_code::Bindings code;const auto entry=loadedEntry(0x5c38d,scene,code);dsp.setPC(entry);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef0&&++steps<40000)dsp.execInterpreter();if(steps>=40000)throw std::runtime_error("clear watchdog");
  auto result=initial;writes->clear();
  const auto status=graph::processGraph(entry,0x1ef0,0x300,result,read,*writes,&entryStack,0x12345,1,scene&64?&code:nullptr);
  if(!status){std::cerr<<"clear native status="<<unsigned(status.status)<<" scene="<<scene<<'\n';return 1;}
  if(bus::publish(native,peripherals,*writes)!=bus::Status::applied)throw std::runtime_error("clear publication");
  const auto equal=[&](auto expected,auto actual,const char*kind,unsigned index){++checks;if(expected!=actual){std::cerr<<"clear "<<kind<<" index="<<index<<" scene="<<scene<<" native="<<std::hex<<expected<<" original="<<actual<<'\n';throw std::runtime_error("clear mismatch");}};
  for(unsigned i=0;i<8;++i){equal(result.r[i],reg(EReg(Reg_R0+i)),"R",i);equal(result.n[i],reg(EReg(Reg_N0+i)),"N",i);equal(result.m[i],reg(EReg(Reg_M0+i)),"M",i);}
  for(unsigned i=0;i<4;++i)equal(std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],s::rc::pointer(reg(EReg(Reg_X0+i))),"data",i);
  equal(result.a,acc(Reg_A),"A",0);equal(result.b,acc(Reg_B),"B",0);
  for(auto ar:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(ar==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){if(ar==cm::Area::p&&at>=0x1eec&&at<=0x1eed)continue;const auto expected=native.read(ar,at);if(!expected)throw std::runtime_error("unknown clear word");equal(*expected,s::rc::pointer(memory.get(ar==cm::Area::x?MemArea_X:ar==cm::Area::y?MemArea_Y:MemArea_P,at)),"RAM",at);}
  equal(reg(Reg_SP),0u,"SP",0);equal(reg(Reg_LA),0x12345u,"LA",0);equal(reg(Reg_LC),7u,"LC",0);if(dsp.hasPendingInterrupts())throw std::runtime_error("clear pending IRQ");++clears;
 }
 std::cout<<"PASS delay clear visits="<<clears<<" checks="<<checks-constructorChecks<<" maxError=0; actual caller/cpu/current-previous gates, one/two-bank full clears, complete RAM/register comparison\n";
 unsigned writers=0;const auto beforeWriter=checks;
 for(unsigned scene=0;scene<96;++scene){
  constexpr unsigned descriptor=0x80000,first=0x88000,second=0x90000;
  const bool pair=scene&1;const unsigned count=pair?32766:1022,frames=16u<<(scene%3),source=scene&16?first+64:0x70000;
  for(unsigned at=0x70000;at<0x70400;++at)fixture(cm::Area::x,at,word());
  for(unsigned at=first;at<first+count;++at)fixture(cm::Area::x,at,word());
  for(unsigned at=second;at<second+1022;++at)fixture(cm::Area::x,at,word());
  const std::array<int,8> fields{{int(first+count-16),int(count-1),int(first),int(count),pair?int(second+1000):0,1021,int(second),1022}};
  for(unsigned i=0;i<fields.size();++i)fixture(cm::Area::x,descriptor+i,fields[i]);
  fixture(cm::Area::x,0x3200,scene%4?int(descriptor):0);fixture(cm::Area::y,0x27,int(scene%3)*64);fixture(cm::Area::y,0x25,int(frames/2));fixture(cm::Area::y,0x22,int(frames));
  const std::array<int,3> record{{0x3200,int(source),0x1ef0}};for(unsigned i=0;i<record.size();++i)fixture(cm::Area::x,0x3100+i,record[i]);
  c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&32?0x12ffff:0xffffff;}
  initial.r[3]=0x3100;initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();initial.a=123;initial.b=-456;
  wr(Reg_SR,0x300);wr(Reg_LA,0x12345);wr(Reg_LC,7);wr(Reg_SP,0);dsp.writeReg(Reg_SC,TReg5(0));
  for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_N0+i),initial.n[i]);wr(EReg(Reg_M0+i),initial.m[i]);}
  wr(Reg_X0,unsigned(initial.x0));wr(Reg_X1,unsigned(initial.x1));wr(Reg_Y0,unsigned(initial.y0));wr(Reg_Y1,unsigned(initial.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
  virion::ti2::canonical_fx_code::Bindings code;const auto entry=loadedEntry(0x5c30d,scene,code);dsp.setPC(entry);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef0&&++steps<40000)dsp.execInterpreter();if(steps>=40000)throw std::runtime_error("writer watchdog");
  auto result=initial;writes->clear();
  const auto status=graph::processGraph(entry,0x1ef0,0x300,result,read,*writes,&entryStack,0x12345,1,scene&64?&code:nullptr);
  if(!status){std::cerr<<"writer native status="<<unsigned(status.status)<<" scene="<<scene<<'\n';return 1;}
  if(bus::publish(native,peripherals,*writes)!=bus::Status::applied)throw std::runtime_error("writer publication");
  const auto equal=[&](auto expected,auto actual,const char*kind,unsigned index){++checks;if(expected!=actual){std::cerr<<"writer "<<kind<<" index="<<index<<" scene="<<scene<<" native="<<std::hex<<expected<<" original="<<actual<<'\n';throw std::runtime_error("writer mismatch");}};
  for(unsigned i=0;i<8;++i){equal(result.r[i],reg(EReg(Reg_R0+i)),"R",i);equal(result.n[i],reg(EReg(Reg_N0+i)),"N",i);equal(result.m[i],reg(EReg(Reg_M0+i)),"M",i);}
  for(unsigned i=0;i<4;++i)equal(std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],s::rc::pointer(reg(EReg(Reg_X0+i))),"data",i);
  equal(result.a,acc(Reg_A),"A",0);equal(result.b,acc(Reg_B),"B",0);
  for(auto ar:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(ar==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){if(ar==cm::Area::p&&at>=0x1eec&&at<=0x1eed)continue;const auto expected=native.read(ar,at);if(!expected)throw std::runtime_error("unknown writer word");equal(*expected,s::rc::pointer(memory.get(ar==cm::Area::x?MemArea_X:ar==cm::Area::y?MemArea_Y:MemArea_P,at)),"RAM",at);}
  equal(reg(Reg_SP),0u,"SP",0);equal(reg(Reg_LA),0x12345u,"LA",0);equal(reg(Reg_LC),7u,"LC",0);if(dsp.hasPendingInterrupts())throw std::runtime_error("writer pending IRQ");++writers;
 }
 std::cout<<"PASS Tape writer visits="<<writers<<" checks="<<checks-beforeWriter<<" maxError=0; one/two banks, wrap, source aliases, prefix, live cursor and pipeline tail; full RAM/register comparison\n";
 unsigned readers=0;const auto beforeReader=checks;
 for(unsigned scene=0;scene<384;++scene){
  constexpr unsigned descriptor=0x80000,first=0x88000,second=0x90000;
  const bool pair=scene&1;const unsigned count=pair?32766:1022,frames=4u<<(scene%5),output=scene&16?first+64:0x70000;
  for(unsigned at=0x70000;at<0x70400;++at)fixture(cm::Area::x,at,word());
  for(unsigned at=first;at<first+count;++at)fixture(cm::Area::x,at,word());
  for(unsigned at=second;at<second+4096;++at)fixture(cm::Area::x,at,word());
  const std::array<int,8> fields{{int(first+count-16),int(count-1),int(first),int(count),pair?int(second+4000):0,4095,int(second),4096}};
  for(unsigned i=0;i<fields.size();++i)fixture(cm::Area::x,descriptor+i,fields[i]);
  constexpr int delays[]{0,0x10000,0x3f7fff,0x3f8000,0x450000,0x7fffff};const int previous=delays[scene/3%6],target=scene&2?previous:scene&128?std::max(0,previous-0x123):std::min(0x7fffff,previous+0x123);
  fixture(cm::Area::x,0x3200,scene%8?int(descriptor):0);fixture(cm::Area::x,0x3000,target);fixture(cm::Area::x,0x1f48,word());
  fixture(cm::Area::y,0x27,int(scene%3)*64);fixture(cm::Area::y,0x26,int(frames/2)-1);fixture(cm::Area::y,0x22,int(frames));fixture(cm::Area::y,0x21,9+int(scene%5));
  fixture(cm::Area::y,0x34,word());fixture(cm::Area::y,0x35,word());fixture(cm::Area::x,0xe,word());
  const std::array<int,6> record{{0x3200,0x3000,previous,int(output),word(),0x1ef0}};for(unsigned i=0;i<record.size();++i)fixture(cm::Area::x,0x3100+i,record[i]);
  c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&32?0x12ffff:0xffffff;}
  initial.r[3]=0x3100;initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();initial.a=123;initial.b=-456;
  wr(Reg_SR,0x300);wr(Reg_LA,0x12345);wr(Reg_LC,7);wr(Reg_SP,0);dsp.writeReg(Reg_SC,TReg5(0));
  for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_N0+i),initial.n[i]);wr(EReg(Reg_M0+i),initial.m[i]);}
  wr(Reg_X0,unsigned(initial.x0));wr(Reg_X1,unsigned(initial.x1));wr(Reg_Y0,unsigned(initial.y0));wr(Reg_Y1,unsigned(initial.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
  virion::ti2::canonical_fx_code::Bindings code;const auto entry=loadedEntry(0x5c1d3,scene,code);dsp.setPC(entry);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef0&&++steps<40000)dsp.execInterpreter();if(steps>=40000)throw std::runtime_error("reader watchdog");
  auto result=initial;writes->clear();
  const auto status=graph::processGraph(entry,0x1ef0,0x300,result,read,*writes,&entryStack,0x12345,1,scene&64?&code:nullptr);
  if(!status){std::cerr<<"reader native status="<<unsigned(status.status)<<" scene="<<scene<<'\n';return 1;}
  if(bus::publish(native,peripherals,*writes)!=bus::Status::applied)throw std::runtime_error("reader publication");
  const auto equal=[&](auto expected,auto actual,const char*kind,unsigned index){++checks;if(expected!=actual){std::cerr<<"reader "<<kind<<" index="<<index<<" scene="<<scene<<" native="<<std::hex<<expected<<" original="<<actual<<'\n';throw std::runtime_error("reader mismatch");}};
  for(unsigned i=0;i<8;++i){equal(result.r[i],reg(EReg(Reg_R0+i)),"R",i);equal(result.n[i],reg(EReg(Reg_N0+i)),"N",i);equal(result.m[i],reg(EReg(Reg_M0+i)),"M",i);}
  for(unsigned i=0;i<4;++i)equal(std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],s::rc::pointer(reg(EReg(Reg_X0+i))),"data",i);
  equal(result.a,acc(Reg_A),"A",0);equal(result.b,acc(Reg_B),"B",0);
  for(auto ar:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(ar==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){if(ar==cm::Area::p&&at>=0x1eec&&at<=0x1eed)continue;const auto expected=native.read(ar,at);if(!expected)throw std::runtime_error("unknown reader word");equal(*expected,s::rc::pointer(memory.get(ar==cm::Area::x?MemArea_X:ar==cm::Area::y?MemArea_Y:MemArea_P,at)),"RAM",at);}
  equal(reg(Reg_SP),0u,"SP",0);equal(reg(Reg_LA),0x12345u,"LA",0);equal(reg(Reg_LC),7u,"LC",0);if(dsp.hasPendingInterrupts())throw std::runtime_error("reader pending IRQ");++readers;
 }
 std::cout<<"PASS Tape fractional reader visits="<<readers<<" checks="<<checks-beforeReader<<" maxError=0; null/constant/retuned, one/two banks, wrap, aliases, prefix, retained histories and physical scratch; full RAM/register comparison\n";
 unsigned controls=0;const auto beforeControl=checks;
 for(unsigned source:{0x5c3c1u,0x5c48du,0x5c4b3u})for(unsigned scene=0;scene<128;++scene){
  constexpr int coordinates[]{0,1,0xffff,0x10000,0x7e0000,0x7f0000,0x7fffff};
  const int coordinate=scene<7?coordinates[scene]:int(random()&0x7fffffu);const unsigned output=scene&16?0x3000:0x70000;
  fixture(cm::Area::x,0x3000,coordinate);fixture(cm::Area::y,0x45,s::rc::pointer(memory.get(MemArea_X,0x4f05b+4*(scene%2))));fixture(cm::Area::x,0x1f75,std::array<int,4>{{0,8192,16384,0x7fffff}}[scene%4]);
  std::vector<int> record{0x3000};if(source!=0x5c3c1)record.push_back(source==0x5c48d?0x5e692:0x5e6a0);record.push_back(int(output));if(source==0x5c4b3)record.push_back(int(output+1));record.push_back(0x1ef0);
  for(unsigned i=0;i<record.size();++i)fixture(cm::Area::x,0x3100+i,record[i]);
  c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&32?0x12ffff:0xffffff;}
  initial.r[3]=0x3100;initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();initial.a=123;initial.b=-456;
  wr(Reg_SR,0x300);wr(Reg_LA,0x12345);wr(Reg_LC,7);wr(Reg_SP,0);dsp.writeReg(Reg_SC,TReg5(0));
  for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_N0+i),initial.n[i]);wr(EReg(Reg_M0+i),initial.m[i]);}
  wr(Reg_X0,unsigned(initial.x0));wr(Reg_X1,unsigned(initial.x1));wr(Reg_Y0,unsigned(initial.y0));wr(Reg_Y1,unsigned(initial.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
  virion::ti2::canonical_fx_code::Bindings code;const auto entry=loadedEntry(source,scene,code);dsp.setPC(entry);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef0&&++steps<40000)dsp.execInterpreter();if(steps>=40000)throw std::runtime_error("control watchdog");
  auto result=initial;writes->clear();
  const auto status=graph::processGraph(entry,0x1ef0,0x300,result,read,*writes,&entryStack,0x12345,1,scene&64?&code:nullptr);
  if(!status){std::cerr<<"control native status="<<unsigned(status.status)<<" scene="<<scene<<'\n';return 1;}
  if(bus::publish(native,peripherals,*writes)!=bus::Status::applied)throw std::runtime_error("control publication");
  const auto equal=[&](auto expected,auto actual,const char*kind,unsigned index){++checks;if(expected!=actual){std::cerr<<"control "<<kind<<" index="<<index<<" scene="<<scene<<" native="<<std::hex<<expected<<" original="<<actual<<'\n';throw std::runtime_error("control mismatch");}};
  for(unsigned i=0;i<8;++i){equal(result.r[i],reg(EReg(Reg_R0+i)),"R",i);equal(result.n[i],reg(EReg(Reg_N0+i)),"N",i);equal(result.m[i],reg(EReg(Reg_M0+i)),"M",i);}
  for(unsigned i=0;i<4;++i)equal(std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],s::rc::pointer(reg(EReg(Reg_X0+i))),"data",i);
  equal(result.a,acc(Reg_A),"A",0);equal(result.b,acc(Reg_B),"B",0);
  for(auto ar:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(ar==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){if(ar==cm::Area::p&&at>=0x1eec&&at<=0x1eed)continue;const auto expected=native.read(ar,at);if(!expected)throw std::runtime_error("unknown control word");equal(*expected,s::rc::pointer(memory.get(ar==cm::Area::x?MemArea_X:ar==cm::Area::y?MemArea_Y:MemArea_P,at)),"RAM",at);}
  equal(reg(Reg_SP),0u,"SP",0);equal(reg(Reg_LA),0x12345u,"LA",0);equal(reg(Reg_LC),7u,"LC",0);if(dsp.hasPendingInterrupts())throw std::runtime_error("control pending IRQ");++controls;
 }
 std::cout<<"PASS Tape capacity/clock/ratio controls visits="<<controls<<" checks="<<checks-beforeControl<<" maxError=0; original tables and rate cells, compact/Q16 boundaries, tempo extremes, copied bodies and source/output aliases; full RAM/register comparison\n";
 if(!firstNull||!secondNull||!twoBanks||!reused)throw std::runtime_error("missing directed coverage");
 std::cout<<"PASS delay construction visits="<<visits<<" checks="<<constructorChecks<<" firstNull="<<firstNull<<" secondNull="<<secondNull<<" twoBanks="<<twoBanks<<" reused="<<reused<<" maxError=0; controlled heaps, independent retained RAM/registers, untouched original bodies; no ordinary playback claim\n";
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}return 0;}
