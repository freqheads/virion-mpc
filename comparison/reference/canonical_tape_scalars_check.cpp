#include <virion/ti2_canonical_tape_scalars.hpp>
#include <virion/ti2_canonical_threaded_fx_graph.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include "dsp56kEmu/dsp.h"
#include "../../tests/allocation_probe.cpp"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <string_view>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_tape_scalars;
namespace cm=virion::ti2::canonical_memory;
namespace s=virion::ti2::canonical_startup;
namespace bus=virion::ti2::canonical_bus;
static_assert(!g_useJIT,"Full interpreter reference required");
int main(int argc,char**argv){try{
 if(argc!=2&&argc!=3)return 2;
 const bool saturation=argc==3&&std::string_view(argv[2])=="--saturation";
 const bool color=argc==3&&std::string_view(argv[2])=="--color";
 const bool coefficient=argc==3&&std::string_view(argv[2])=="--color-coefficients";
 const bool biquad=argc==3&&std::string_view(argv[2])=="--biquad";
 if(argc==3&&!saturation&&!color&&!coefficient&&!biquad)return 2;
 DefaultMemoryValidator validator;Peripherals56367 py;Peripherals56362 px(&py);Memory memory(validator,0x100000,0x100000,0x20000);auto cpu=std::make_unique<DSP>(memory,&px,&py);auto& dsp=*cpu;
 s::Owner startup;if(startup.freshOsTirusAllocation()!=s::Status::applied)return 2;
 std::vector<cm::Seed> seeds;std::ifstream input(argv[1]);unsigned area,address,value;
 while(input>>std::hex>>area>>address>>value){memory.set(EMemArea(area),address,value);seeds.push_back({area==0?cm::Area::p:area==1?cm::Area::x:cm::Area::y,address,s::rc::pointer(value)});}
 if(!input.eof()||startup.load(seeds.data(),seeds.size())!=s::Status::applied)return 2;
 auto native=startup.memory();bus::Peripherals peripherals;const bus::ReadView read{&native,&peripherals};
 const auto fixture=[&](cm::Area ar,unsigned at,int v){if(ar==cm::Area::p)dsp.memWriteP(at,unsigned(v)&0xffffffu);else memory.set(ar==cm::Area::x?MemArea_X:MemArea_Y,at,unsigned(v)&0xffffffu);if(native.write(ar,at,v)!=cm::Status::applied)throw std::runtime_error("fixture");};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v&0xffffffu));};const auto reg=[&](EReg r){TReg24 v;dsp.readReg(r,v);return unsigned(v.var);};const auto acc=[&](EReg r){TReg56 v;dsp.readReg(r,v);return dsp_lab::sign_extend(std::uint64_t(v.var)&0xffffffffffffffULL,56);};
 std::mt19937 random(0x5ba4c);const auto word=[&](){return s::rc::pointer(random()&0xffffffu);};auto writes=std::make_unique<c::Journal>();std::uint64_t checks=0;unsigned visits=0,firstUse=0,rescaled=0,overflows=0;std::array<unsigned,6> switchPaths{};virion::ti2::canonical_registers::ReturnStack stack;
 for(unsigned cohort=0;cohort<4;++cohort)for(unsigned source:{0x5ba4cu,0x59234u,0x5b78bu,0x5b75eu,0x5b836u,0x5c54eu,0x5c4e2u,0x5bd0eu,0x5bd34u,0x5abdau,0x595bdu,0x596a1u}){
  const unsigned copied=cohort&1;
  const bool saturationBody=source==0x5bd0e||source==0x5bd34;
  const bool colorBody=source==0x5abda;
  const bool coefficientBody=source==0x595bd;
  const bool biquadBody=source==0x596a1;
  if(saturation!=saturationBody||color!=colorBody||coefficient!=coefficientBody||biquad!=biquadBody)continue;
  if((saturationBody||colorBody||coefficientBody||biquadBody)?cohort>=2:(source==0x5c4e2)!=(cohort>=2))continue;
  for(unsigned scene=0;scene<128;++scene){
  const unsigned output=scene&16?0x3100:scene&8?0x3000:0x70000;
  fixture(cm::Area::x,0x3000,source==0x5ba4c?int(random()&0x7fffffu):word()/32);fixture(cm::Area::x,0x3001,word());if(source==0x5b836||source==0x5c54e){fixture(cm::Area::x,0x3002,int(random()&0x7fffffu));fixture(cm::Area::x,0x3003,word());}
  if(source==0x5c54e){fixture(cm::Area::x,0x3001,s::rc::pointer(memory.get(MemArea_X,0x5e650)));fixture(cm::Area::x,0x3003,s::rc::pointer(memory.get(MemArea_X,0x5e64f)));}
  fixture(cm::Area::y,0x16,1);fixture(cm::Area::y,0x17,0x7fffff);fixture(cm::Area::y,0x20,4+int(scene%5));fixture(cm::Area::y,0x43,s::rc::pointer(memory.get(MemArea_X,0x4f059+4*(scene%2))));fixture(cm::Area::y,0x4a,word());fixture(cm::Area::y,0x4b,word());
  std::vector<int> record{0x3000};
  if(source==0x5ba4c){constexpr int tables[]{0x5e652,0x5e658,0x5e65e,0x5bbfd,0x5bc41,0x5e680};record.push_back(tables[scene%6]);record.push_back(int(output));}
  else if(source==0x59234)record.push_back(int(output));
  else if(source==0x5b78b){record.push_back(0x3001);record.push_back(int(output));record.push_back(scene%7?word():-0x800000);record.push_back(scene%7?int(random()&0xffffffu):0);}
  else if(source==0x5c4e2){
   constexpr std::array<int,8> progress{{-0x800000,-0x10000,0,0,0x10000,0x500000,0x7fffff,0x7fffff}};
   constexpr std::array<int,8> from{{-0x800000,0x200000,0x180000,0x80000,0x60000,0x40000,0x80000,0x20000}};
   constexpr std::array<int,8> to{{-0x800000,0x200000,0x180000,0x80000,0x180000,0x80000,0x80000,0x60000}};
   const unsigned variant=scene%8;
   const int target=scene&64?word():0x180000;
   fixture(cm::Area::x,0x3000,target);
   const unsigned port=scene&32?0x3101u:scene&16?0x3000u:0x70000u;
   record.insert(record.end(),{progress[variant],from[variant],to[variant],int(port),int(port+1),int(port+2),int(scene&8?port:port+3)});
  }
  else if(source==0x596a1){
   constexpr unsigned base=0x74000;
   const unsigned frames=2u<<(scene%9);
   const int offset=int(scene%31)-15;
   const unsigned target=std::array<unsigned,4>{{base,base+1,base-1,0x76000}}[(scene/4)%4];
   fixture(cm::Area::y,0x26,int(frames/2-1));fixture(cm::Area::y,0x27,offset);
   for(unsigned i=0;i<5;++i)fixture(cm::Area::y,0x38+i,word());
   for(unsigned i=0;i<frames+32;++i){
    fixture(cm::Area::x,base-16+i,word());
    if(target==0x76000)fixture(cm::Area::x,target-16+i,word());
   }
   record={int(base),int(target),word(),word(),word(),word()};
  }
  else if(source==0x595bd){
   constexpr std::array<int,8> resonance{{-0x800000,0xfffff,0x100000,0x100001,0x37f000,0x740000,0x740001,0x7fffff}};
   fixture(cm::Area::x,0x3000,scene&32?word():scene&8?0x700000:-0x700000);
   fixture(cm::Area::x,0x3001,resonance[scene%8]);fixture(cm::Area::x,0x3002,word());
   const auto callback=std::array<int,3>{{0,0x45960e,0x401ef0}}[scene%3];
   record.insert(record.end(),{0x3001,0x3002,callback});
  }
  else if(source==0x5abda){
   fixture(cm::Area::x,0x3000,scene%8==0?0x400000:word());
   fixture(cm::Area::x,0x3001,scene%4==0?0x7fffff:word());
   fixture(cm::Area::x,0x3002,scene%4==0?0x10000:word());
   record.insert(record.end(),{0x3001,0x3002,int(output)});
  }
  else if(source==0x5bd0e){
   record.push_back(0x5bcaa);
   fixture(cm::Area::x,0x3000,word());fixture(cm::Area::x,0x1fa8,0xc0000+(word()>>5));
  }
  else if(source==0x5bd34){
   const unsigned pairs=std::array<unsigned,4>{{2,4,16,32}}[scene%4];
   const int offset=std::array<int,4>{{0,-2,1,3}}[(scene/4)%4];
   constexpr std::array<int,8> drives{{0,1,0xffff,0x10000,-0x10000,-0x10001,0x38ffff,-0x30000}};
   const unsigned start=0x72000;
   const unsigned target=std::array<unsigned,4>{{start,start+1,start-1,0x74000}}[(scene/8)%4];
   fixture(cm::Area::x,0x3000,start);record[0]=start;record.push_back(int(target));
   fixture(cm::Area::y,0x25,int(pairs));fixture(cm::Area::y,0x26,int(pairs-1));fixture(cm::Area::y,0x27,offset);
   fixture(cm::Area::y,0x34,drives[scene%8]);fixture(cm::Area::y,0x35,word());
   for(unsigned i=0;i<84;++i){fixture(cm::Area::x,start-4+i,word());fixture(cm::Area::x,0x74000-4+i,word());}
   fixture(cm::Area::y,0x36,s::rc::pointer(memory.get(MemArea_X,0x5bcab)));
   fixture(cm::Area::y,0x37,s::rc::pointer(memory.get(MemArea_X,0x5bcaa)));
  }
  else if(source==0x5b836){record.push_back(0x3001);record.push_back(0x3002);record.push_back(int(output));}
  else if(source==0x5c54e){record.push_back(0x3001);record.push_back(0x3002);record.push_back(0x3003);record.push_back(int(output));record.push_back(int(output+1));}
  else {record.push_back(int(output));record.push_back(scene%3?0x10000:0);record.push_back(word());}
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
  dsp.setPC(copied?copiedEntry:source);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef0&&++steps<40000){firstUse+=unsigned(dsp.getPC().var)==(copied&&source==0x5b75e?copiedEntry+14:0x5b76c);rescaled+=unsigned(dsp.getPC().var)==(copied&&source==0x5c54e?copiedEntry+27:0x5c569);if(source==0x5c4e2){
   constexpr std::array<unsigned,6> locations{{0x5c4f1,0x5c4fc,0x5c506,0x5c522,0x5c526,0x5c530}};
   const unsigned pc=unsigned(dsp.getPC().var)+(copied?source-copiedEntry:0);
   for(unsigned path=0;path<locations.size();++path)switchPaths[path]+=pc==locations[path];
  }overflows+=source==0x5bd34&&unsigned(dsp.getPC().var)==0x5bd77;dsp.execInterpreter();}if(steps>=40000)throw std::runtime_error("watchdog");
  auto result=initial;writes->clear();allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto status=biquadBody?(virion::ti2::canonical_fixed_filter_nodes::processBiquad(0x300,result,read,*writes,&stack)==
      virion::ti2::canonical_fixed_filter_nodes::Status::applied?c::Status::applied:c::Status::invalidInput):
      saturationBody?virion::ti2::canonical_tape_saturation::process(static_cast<virion::ti2::canonical_tape_saturation::Entry>(source),0x300,result,read,*writes,&stack):c::process(static_cast<c::Entry>(source),0x300,result,read,*writes,&stack);allocation_probe::trackAllocations=false;
  if(copied){
   auto joined=initial;auto pending=std::make_unique<c::Journal>();
   allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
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
 }
 if(saturation){if(!overflows)throw std::runtime_error("missing original saturation pre-pass");
  std::cout<<"PASS native Tape saturation visits="<<visits<<" checks="<<checks<<" prePass="<<overflows<<" maxError=0; original and copied RAM/register/audio and no allocations\n";return 0;}
 if(color){std::cout<<"PASS native Tape Color resonance visits="<<visits<<" checks="<<checks<<" maxError=0; original and copied RAM/registers, physical aliases and zero allocations\n";return 0;}
 if(coefficient){std::cout<<"PASS native Tape Color coefficients visits="<<visits<<" checks="<<checks<<" maxError=0; direct and flagged P5960E original/copy RAM/registers and zero allocations\n";return 0;}
 if(biquad){std::cout<<"PASS native full-State biquad visits="<<visits<<" checks="<<checks<<" maxError=0; original/copied registers, RAM, 2..512 words, signed prefixes, adjacent overlap and zero allocations\n";return 0;}
 for(auto path:switchPaths)if(!path)throw std::runtime_error("missing original delay switch branch");
 if(!firstUse||!rescaled)throw std::runtime_error("missing original RNG helper");std::cout<<"PASS native Tape scalar nodes visits="<<visits<<" checks="<<checks<<" firstUse="<<firstUse<<" rescaled="<<rescaled<<" switchPaths=6 maxError=0; original/copy bodies, current memory, independent RAM/registers, actual rate cells and RNG, raw48 smoothing, aliases and no allocation; native copied registry dispatch; no ordinary playback qualification\n";
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}return 0;}
