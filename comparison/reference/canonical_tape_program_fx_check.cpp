#include "virion/engine.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <type_traits>
#include <vector>
using namespace dsp56k;
#ifdef DSP56K_FORCE_INTERPRETER
static_assert(!g_useJIT,"Use matching FORCE_INTERPRETER archives");
#endif
namespace g=virion::ti2::canonical_graph_construction;namespace b=virion::ti2::source_bindings;
// Explicit caller fixtures on independent native/original physical banks.
// These comparisons do not own the continuous outer-frame clock or startup.
#ifdef VIRION_TAPE_INTERLEAVED
inline constexpr bool interleaved=true;
#else
inline constexpr bool interleaved=false;
#endif
#ifdef VIRION_TAPE_WET_TAIL
inline constexpr bool wetTail=true;
#else
inline constexpr bool wetTail=false;
#endif
#ifdef VIRION_TAPE_LARGE_TAIL
inline constexpr bool largeTail=true;
#else
inline constexpr bool largeTail=false;
#endif
// The 512-word cohort can publish more than 8,192 ordered stores in one
// transaction. The caller owns the journal; DSP arithmetic does not change.
using FrameJournal=std::conditional_t<largeTail,
 dsp_lab::runtime::IndexedWriteJournal<std::int32_t,unsigned,16384>,virion::ti2::program_context::Journal>;
int main(int argc,char**argv){auto engine=std::make_unique<virion::Engine>();try{
 if(argc!=3)return 2;std::ifstream resourceFile(argv[2],std::ios::binary);std::vector<unsigned char> resourceBytes{std::istreambuf_iterator<char>(resourceFile),{}};const auto sources=b::Resources::parse(resourceBytes.data(),resourceBytes.size());if(!sources)return 2;
 DefaultMemoryValidator validator;PeripheralsNop px,py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 {std::ifstream file(argv[1]);unsigned area,at,value;while(file>>std::hex>>area>>at>>value)memory.set(EMemArea(area),at,value);if(!file.eof())return 2;}
 const auto put=[&](EMemArea area,unsigned at,int value){if(area==MemArea_P)dsp.memWriteP(at,unsigned(value)&0xffffffu);else memory.set(area,at,unsigned(value)&0xffffffu);};
 const auto get=[&](EMemArea area,unsigned at){return int(dsp_lab::sign_extend(memory.get(area,at),24));};
 const auto wr=[&](EReg reg,unsigned value){dsp.writeReg(reg,TReg24(value&0xffffffu));};const auto reg=[&](EReg reg){TReg24 value;dsp.readReg(reg,value);return unsigned(value.var);};
 std::vector<int> initialX(0xc0000),initialP(0x20000),beforeX(0xc0000),beforeY(0x20000),beforeP(0x20000),expectedX(0xc0000),expectedY(0x20000),expectedP(0x20000);
 for(unsigned at=0;at<initialX.size();++at)initialX[at]=get(MemArea_X,at);for(unsigned at=0;at<initialP.size();++at)initialP[at]=get(MemArea_P,at);
 std::mt19937 random(985513);const auto word=[&](){return int(dsp_lab::sign_extend(random()&0xffffffu,24));};std::uint64_t checks=0,scenarios=0,hotStores=0,cacheMissCases=0,fxVisits=0;std::array<unsigned,3> preparedGraphs{};std::array<std::uint64_t,4> kernelVisits{};std::uint64_t nonzeroOutput=0,zeroInputTail=0,maximumFrameWrites=0;
 auto plan=std::make_unique<g::Plan>();auto journal=std::make_unique<virion::ti2::wave_cache::Writes>();
 const auto writable=[](unsigned at){return at<0xc0000;};
 for(unsigned test=0;test<(wetTail?12u:6u);++test){
  for(unsigned at=0x4f000;at<0x60000;++at)put(MemArea_X,at,initialX[at]);for(unsigned at=0x124c;at<0x1c02;++at)put(MemArea_P,at,initialP[at]);
  const unsigned rows=1+test%4;for(unsigned i=0;i<192;++i){put(MemArea_X,0x53983+2*i,int(0x80000+i*0x8000));put(MemArea_X,0x53984+2*i,i+1==rows?0x20000:64+int(random()%128));}
  put(MemArea_X,0x53981,0);put(MemArea_X,0x53982,0);put(MemArea_X,0x53b03,0x53983);put(MemArea_X,0x53b04,int(0x53983+2*rows));put(MemArea_X,0x53b05,0x53b03);put(MemArea_X,0x53b06,0x20000);
  put(MemArea_X,0x57d05,0x57cfd);put(MemArea_X,0x57d06,0x57cff);put(MemArea_X,0x57cfd,test%3==0?0x78000:0x124c);put(MemArea_X,0x57cfe,test%3==2?0:0x9b4);
  put(MemArea_X,0x54dba,0x74000);put(MemArea_X,0x54dbb,0x74000);put(MemArea_X,0x54dbc,0x74800);put(MemArea_X,0x57da3,0xc00);put(MemArea_X,0x1f4e,0);
  put(MemArea_X,0x1f04,0x7fffff);put(MemArea_X,0x1f03,0);put(MemArea_Y,0x16,1);put(MemArea_Y,0x2c,word());put(MemArea_Y,0x17,0x7fffff);
  const unsigned owner=0x6f900+(test%8)*0x40;const int identity=0x100000+int(test%64)*0x10000;put(MemArea_X,0x54132,int(owner));put(MemArea_X,0x1f3a,identity);
  for(unsigned at=0x56523;at<0x56634;++at){const auto token=unsigned(initialX[at])&0xffffffu;
   if(token==0x454d56||token==0x454d61){put(MemArea_X,unsigned(initialX[at+1])&0xffffffu,test&4?1:0);put(MemArea_X,unsigned(initialX[at+2])&0xffffffu,test&8?-1:0);}
   if(token==0x457dfb){const auto table=unsigned(initialX[at+3])&0xffffffu;const unsigned choice=table==0x567c9?(test/9)%8:table==0x57c74?test%9:test%2;put(MemArea_X,unsigned(initialX[at+1])&0xffffffu,int(choice<<16));put(MemArea_X,unsigned(initialX[at+2])&0xffffffu,0x10000);}
  }
  constexpr unsigned gainDescriptor=0x5ee5f;const auto* gainSpec=virion::ti2::canonical_fx_code::spec(gainDescriptor+6);if(!gainSpec)throw std::runtime_error("missing native gain ABI");
  const unsigned controlAddress=0x6c000,inputAddress=test%4==0?controlAddress:0x6c001,outputAddress=test%4==1?inputAddress:test%4==2?controlAddress:0x6c002;
  put(MemArea_X,controlAddress,std::array<int,8>{{0,0x400000,-0x800000,0x7fffff,0x100000,-0x100000,0x300000,-0x300000}}[(test/4)%8]);put(MemArea_X,inputAddress,word());put(MemArea_X,outputAddress,word());
  const unsigned wrapper=std::array<unsigned,3>{{0x573a9,0x574a6,0x575bf}}[test%3];
  const unsigned rootWords[]{0x400000u|wrapper,0x72000,0x72200,0x72c00,0x72e00,g::compiler::terminator};
  for(unsigned i=0;i<6;++i)put(MemArea_X,0x71000+i,int(rootWords[i]));
  const auto phase=g::Phase::control5513D;
  put(MemArea_X,0x1f63,0x71000);put(MemArea_X,0x1f66,0x71005);put(MemArea_X,0x1f69,0x71000);
  for(unsigned i=0;i<(test<6?128u:512u);++i){put(MemArea_X,0x72000+i,(int(i%11)-5)*8192);put(MemArea_X,0x72200+i,(int(i%13)-6)*4096);}
  const int controls[]{0x300000,0x180000,0x20000,0x30000,0x40000,0x380000,0x400000,0x300000,0x400000};
  for(unsigned i=0;i<9;++i)put(MemArea_X,0x5668f+i,controls[i]);
  if(!(test%2))put(MemArea_X,0x56694,0x7f0000);
  if(test>=6){put(MemArea_X,0x5668f,0x7f0000);put(MemArea_X,0x56690,0);put(MemArea_X,0x56691,0);put(MemArea_X,0x56692,0);}
  put(MemArea_X,0x1fa7,128);put(MemArea_X,0x1fa8,0xc0000);put(MemArea_X,0x1faf,0);put(MemArea_X,0x55248,0x200000);
  put(MemArea_X,0x550a9,0);
  for(unsigned i=0;i<8;++i){put(MemArea_X,0x1f8f+i,int(virion::ti2::descriptor_compiler::censusHandlers[i]));put(MemArea_X,0x1f9e +i,int(virion::ti2::descriptor_compiler::physicalHandlers[i]));}
  wr(Reg_SR,0);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(char(0))))throw std::runtime_error("SC write width");for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),random()&0xffffffu);wr(EReg(Reg_N0+i),random()&0xffffffu);wr(EReg(Reg_M0+i),0xffffff);}wr(Reg_M1,0xffffff);wr(Reg_X0,unsigned(word()));wr(Reg_X1,unsigned(word()));wr(Reg_Y0,unsigned(word()));wr(Reg_Y1,unsigned(word()));dsp.writeReg(Reg_A,TReg56((std::uint64_t(random())<<24)^random()));dsp.writeReg(Reg_B,TReg56((std::uint64_t(random())<<24)^random()));
  g::Registers input;for(unsigned i=0;i<8;++i){input.r[i]=reg(EReg(Reg_R0+i));input.n[i]=reg(EReg(Reg_N0+i));input.m[i]=reg(EReg(Reg_M0+i));}input.x0=b::stored(reg(Reg_X0));input.x1=b::stored(reg(Reg_X1));input.y0=b::stored(reg(Reg_Y0));input.y1=b::stored(reg(Reg_Y1));TReg56 wide;dsp.readReg(Reg_A,wide);input.a=dsp_lab::sign_extend(wide.var,56);dsp.readReg(Reg_B,wide);input.b=dsp_lab::sign_extend(wide.var,56);
  constexpr std::array<unsigned,7> constructorCalls{{0x551cc,0x5513d,0x55177,0x55196,0x551a2,0x551aa,0x551c2}};
  for(unsigned i=0;i<constructorCalls.size();++i){dsp.memWriteP(0x1ef0+2*i,0xbf080);dsp.memWriteP(0x1ef1+2*i,constructorCalls[i]);}
  for(unsigned address=0;address<beforeX.size();++address)beforeX[address]=get(MemArea_X,address);for(unsigned address=0;address<beforeY.size();++address){beforeY[address]=get(MemArea_Y,address);beforeP[address]=get(MemArea_P,address);}expectedX=beforeX;expectedY=beforeY;expectedP=beforeP;
  std::array<unsigned,32> readTrace{};unsigned traceCount=0;
  const auto read=[&](g::Space area,unsigned address)->std::optional<int>{if(area==g::Space::x)readTrace[traceCount++%readTrace.size()]=address;if(address>=0xc0000)return {};return area==g::Space::x||address>=0x20000?beforeX[address]:beforeY[address];};
  *plan={};if(!plan->initialize(owner,identity))throw std::runtime_error("plan init");journal->clear();auto native=input;virion::ti2::program_code::Programs programs;
  const auto initialized=virion::ti2::canonical_builder_workspace::process(virion::ti2::canonical_builder_workspace::Entry::initialize551CC,native,read,*journal);
  if(initialized!=virion::ti2::linked_shrink::Status::applied){std::cerr<<"workspace status="<<unsigned(initialized)<<'\n';return 1;}
  const auto result=engine->constructTI2CanonicalGraph(phase,*sources,*plan,native,programs,read,writable,writable,*journal);if(!result){std::cerr<<"native test="<<test<<" status="<<int(result.status)<<" compiler="<<int(result.compilerStatus)<<" code="<<int(result.codeStatus)<<'\n';for(unsigned i=0;i<readTrace.size();++i){const auto cell=readTrace[(traceCount+i)%readTrace.size()];std::cerr<<std::hex<<cell<<":"<<(cell<beforeX.size()?beforeX[cell]:0)<<" ";}std::cerr<<'\n';return 1;}
  const auto audioBuilt=engine->constructTI2CanonicalGraph(g::Phase::audio55177,*sources,*plan,native,programs,read,writable,writable,*journal);
  if(!audioBuilt){std::cerr<<"native audio constructor status="<<unsigned(audioBuilt.status)<<" compiler="<<unsigned(audioBuilt.compilerStatus)<<" code="<<unsigned(audioBuilt.codeStatus)<<'\n';return 1;}
  for(auto pass:{virion::ti2::canonical_graph_storage::Entry::controlCensus55196,virion::ti2::canonical_graph_storage::Entry::audioCensus551A2,virion::ti2::canonical_graph_storage::Entry::controlStorage551AA,virion::ti2::canonical_graph_storage::Entry::audioStorage551C2}){
   const auto bound=virion::ti2::canonical_graph_storage::process(pass,native,read,*journal);
   if(bound!=virion::ti2::linked_shrink::Status::applied){std::cerr<<"storage phase="<<unsigned(pass)<<" status="<<unsigned(bound)<<" test="<<test<<'\n';
    const auto current=[&](unsigned at){const auto v=journal->latest(at);return v?*v:beforeX.at(at);};
    for(unsigned at:{0x1f8cu,0x1f8du,0x1f8eu,0x1f97u,0x1f98u,0x1f9bu,0x54d08u})std::cerr<<std::hex<<"cell "<<at<<"="<<current(at)<<'\n';
    for(unsigned i=0;i<16;++i)std::cerr<<std::hex<<"rootword "<<plan->graphs[0].nodes[0].record+i<<"="<<current(plan->graphs[0].nodes[0].record+i)<<'\n';return 1;}
  }
  if(test%3==2)++cacheMissCases;hotStores+=programs.stores;


  for(std::size_t i=0;i<journal->size();++i){const auto e=*journal->at(i);const unsigned area=e.address>>24,address=e.address&0xffffffu;if(area==2)expectedP.at(address)=e.value;else if(area==1)expectedY.at(address)=e.value;else expectedX.at(address)=e.value;}
  dsp.setPC(0x1ef0);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1efe&&steps++<2000000)dsp.execInterpreter();if(unsigned(dsp.getPC().var)!=0x1efe){std::cerr<<"watchdog test="<<test<<" pc="<<std::hex<<dsp.getPC().var<<'\n';return 1;}
  const auto check=[&](EMemArea area,unsigned address,int predicted){++checks;const auto actual=get(area,address);if(actual!=predicted){std::cerr<<"memory test="<<test<<" area="<<unsigned(area)<<" at="<<std::hex<<address<<" native="<<predicted<<" original="<<actual<<'\n';throw std::runtime_error("memory mismatch");}};
  for(unsigned address=0;address<expectedX.size();++address)check(MemArea_X,address,expectedX[address]);for(unsigned address=0;address<expectedY.size();++address){check(MemArea_Y,address,expectedY[address]);check(MemArea_P,address,expectedP[address]);}
  for(unsigned i=0;i<8;++i){const std::array<unsigned,3> predicted{{native.r[i],native.n[i],native.m[i]}},actual{{reg(EReg(Reg_R0+i)),reg(EReg(Reg_N0+i)),reg(EReg(Reg_M0+i))}};for(unsigned j=0;j<3;++j){++checks;if(predicted[j]!=actual[j]){std::cerr<<"register test="<<test<<" kind="<<j<<" index="<<i<<" native="<<std::hex<<predicted[j]<<" original="<<actual[j]<<'\n';return 1;}}}
  const std::array<int,4> data{{native.x0,native.x1,native.y0,native.y1}};const std::array<EReg,4> ids{{Reg_X0,Reg_X1,Reg_Y0,Reg_Y1}};for(unsigned i=0;i<4;++i){++checks;const auto actual=b::stored(reg(ids[i]));if(data[i]!=actual){std::cerr<<"data test="<<test<<" index="<<i<<" native="<<std::hex<<data[i]<<" original="<<actual<<'\n';return 1;}}
  for(unsigned i=0;i<2;++i){++checks;dsp.readReg(i?Reg_B:Reg_A,wide);const auto actual=dsp_lab::sign_extend(wide.var,56),predicted=i?native.b:native.a;if(actual!=predicted){std::cerr<<"acc test="<<test<<" index="<<i<<" native="<<std::hex<<predicted<<" original="<<actual<<'\n';return 1;}}

  const auto readNative=[&](g::Space area,unsigned address)->std::optional<int>{if(address>=0xc0000)return {};return area==g::Space::x||address>=0x20000?expectedX[address]:expectedY[address];};
  const auto codeNative=[&](unsigned address)->std::optional<int>{if(address>=0xc0000)return {};return address>=0x20000?expectedX[address]:expectedP[address];};
  const auto authentic=[&](unsigned address)->std::optional<int>{if(address>=initialX.size())return {};return initialX[address];};
  for(unsigned frameGroup=0;frameGroup<(interleaved?(test<6?4u:32u):1u);++frameGroup)for(unsigned graph=0;graph<3;++graph){
#ifdef VIRION_COMPILED_FX_PROGRAM_FRAME
   if(graph==1)continue;
   // Author the actual supervisor inputs on both independent banks. Native
   // results never repair the original retained constructor/graph state.
   const auto author=[&](g::Space area,unsigned at,int value){if(area==g::Space::x||at>=0x20000)expectedX.at(at)=value;else expectedY.at(at)=value;put(area==g::Space::x?MemArea_X:MemArea_Y,at,value);};
   const auto x=[&](unsigned at,int value){author(g::Space::x,at,value);};
   const auto y=[&](unsigned at,int value){author(g::Space::y,at,value);};
   x(0x54147,test&8?1:0);x(0x1f3b,std::array<int,4>{{0x10000,0x40000,0x50000,-1}}[test%4]);y(0x53eba,test&2?1:0);
   for(unsigned at=0x1f72;at<=0x1f75;++at)x(at,word());for(unsigned at:std::array<unsigned,4>{{0x53eb7,0x53eb8,0x53ec0,0x53ec4}})y(at,word());
   x(0x1f6e,word());x(0x1f6d,test&4?1:0);x(0x5412d,int(test*77));y(0x16,1);y(0x29,int(6+(largeTail?test:test%6)/3));y(0x48,6);
   // E04's phase prefix can replace X1F75 from Y53EC4. The larger cohort
   // authors that actual upstream clock, preserving every prior RNG draw.
   if(test>=6){x(0x1f75,0x1000);if(largeTail)y(0x53ec4,0x1000);if(frameGroup)for(unsigned i=0;i<512;++i){x(0x72000+i,0);x(0x72200+i,0);}}
   x(0x1f4f,word());x(0x55c5e,0x10000);x(0x53c5d,0);x(0x1f55,word());x(0x1f57,word());x(0x548de,int(test*43));
   for(unsigned frameVisit=0;frameVisit<(interleaved?1u:4u);++frameVisit){
   const unsigned retainedFrame=interleaved?frameGroup:frameVisit;
#endif
   constexpr std::array<unsigned,3> continuations{{0xe1e,0xf60,0xe85}};const unsigned continuation=continuations[graph];
   virion::ti2::canonical_fx_code::Bindings bindings;unsigned fxEntry=0;FrameJournal frame;
   const auto admitted=engine->prepareTI2CanonicalFXBindings(*plan,graph,continuation,readNative,codeNative,authentic,frame,bindings,fxEntry);
   if(!admitted||!bindings.size()){std::cerr<<"admission test="<<test<<" graph="<<graph<<" status="<<unsigned(admitted.status)<<" endpoint="<<std::hex<<admitted.endpoint<<" entry="<<fxEntry<<" owner="<<expectedX[0x54132]<<" identity="<<expectedX[0x1f3a]<<" nodes="<<std::dec<<plan->graphs[graph].nodeCount<<"\n";for(unsigned j=0;j<plan->graphs[graph].nodeCount;++j){const auto& n=plan->graphs[graph].nodes[j];std::cerr<<std::hex<<"node desc="<<n.descriptor<<" ctor="<<n.constructor<<" record="<<n.record<<" args="<<n.arguments<<" count="<<n.count<<" runtime="<<n.runtime<<" stop="<<n.stop<<"\n";}if(admitted.endpoint<0xc0000)std::cerr<<"actual code="<<codeNative(admitted.endpoint).value_or(0)<<" source first="<<authentic(gainSpec->source).value_or(0)<<"\n";throw std::runtime_error("compiled FX admission");}
#ifdef VIRION_TAPE_ADMISSION_ONLY
   for(unsigned i=0;i<plan->graphs[graph].nodeCount;++i){const auto& node=plan->graphs[graph].nodes[i];if(node.stop)continue;const auto* instance=bindings.actual(unsigned(node.runtime));if(!instance||instance->source!=node.descriptor+6||bindings.source(instance->source,instance->actual)!=instance)throw std::runtime_error("instance identity");}
   if(test%3==0&&bindings.source(0x5ba4c))throw std::runtime_error("missing original repeated lookup copies");
   ++preparedGraphs[graph];++fxVisits;continue;
#endif
   auto fx=native;fx.r[3]=plan->graphs[graph].nodes[0].arguments;fx.r[5]=fxEntry;
   virion::ti2::canonical_registers::ReturnStack stack;stack.size=1;stack.top[0]=0x1ef2;
#ifdef VIRION_COMPILED_FX_PROGRAM_FRAME
   fx.r[7]=0x4a800+test;
   const auto frameEntry=graph==0?virion::ti2::canonical_program_fx::Entry::controlE04:virion::ti2::canonical_program_fx::Entry::audioE65;
   const auto processed=engine->processTI2CanonicalProgramFX(frameEntry,*plan,0,fx,readNative,codeNative,authentic,frame,&stack,0x13579,1024);
   if(!processed){std::cerr<<"frame native test="<<test<<" graph="<<graph<<" frame="<<retainedFrame<<" status="<<unsigned(processed.status)<<" endpoint="<<std::hex<<processed.endpoint<<'\n';if(frame.size())throw std::runtime_error("failed native frame published stores");}
#else
   const auto processed=engine->processTI2CanonicalFXGraph(fxEntry,continuation,0,fx,readNative,frame,&stack,0x13579,1024,&bindings);
   if(!processed||!processed.nodes)throw std::runtime_error("compiled FX processing");
#endif
   maximumFrameWrites=std::max<std::uint64_t>(maximumFrameWrites,frame.size());
   for(std::size_t i=0;i<frame.size();++i){const auto& e=*frame.at(i);const unsigned area=e.address>>24,address=e.address&0xffffffu;if(area==2)expectedP.at(address)=e.value;else if(area==1)expectedY.at(address)=e.value;else expectedX.at(address)=e.value;}
   // Independent reference RAM retains the actual constructor output. Only
   // authored entry registers/trampoline are set; no native result is copied.
   auto actualEntry=native;actualEntry.r[3]=plan->graphs[graph].nodes[0].arguments;actualEntry.r[5]=fxEntry;
   wr(Reg_SR,0);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(0)))throw std::runtime_error("SC width");wr(Reg_LA,0x13579);wr(Reg_LC,0x17);
   for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),actualEntry.r[i]);wr(EReg(Reg_N0+i),actualEntry.n[i]);wr(EReg(Reg_M0+i),actualEntry.m[i]);}
   wr(Reg_X0,unsigned(actualEntry.x0));wr(Reg_X1,unsigned(actualEntry.x1));wr(Reg_Y0,unsigned(actualEntry.y0));wr(Reg_Y1,unsigned(actualEntry.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(actualEntry.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(actualEntry.b)&0xffffffffffffffULL));
#ifdef VIRION_COMPILED_FX_PROGRAM_FRAME
   actualEntry.r[7]=0x4a800+test;wr(Reg_R7,actualEntry.r[7]);
   const unsigned originalEntry=unsigned(frameEntry),originalStop=0x1ef2,originalDepth=0;
#else
   const unsigned originalEntry=fxEntry,originalStop=continuation,originalDepth=1;
#endif
   dsp.memWriteP(0x1ef0,0xbf080);dsp.memWriteP(0x1ef1,originalEntry);expectedP[0x1ef0]=0xbf080;expectedP[0x1ef1]=int(originalEntry);
   dsp.setPC(0x1ef0);unsigned fxSteps=0;while(unsigned(dsp.getPC().var)!=originalStop&&fxSteps++<10000){
    if(const auto* hit=bindings.actual(unsigned(dsp.getPC().var))){constexpr std::array<unsigned,4> tracked{{0x5bd34,0x5abda,0x595bd,0x596a1}};for(unsigned k=0;k<tracked.size();++k)kernelVisits[k]+=hit->source==tracked[k];}
    dsp.execInterpreter();
   }
   TReg5 sc;if(unsigned(dsp.getPC().var)!=originalStop||!dsp.readReg(Reg_SC,sc)||sc.var!=originalDepth||reg(Reg_LA)!=0x13579||reg(Reg_LC)!=0x17||dsp.hasPendingInterrupts())throw std::runtime_error("compiled FX reference boundary");
   if(!processed)throw std::runtime_error("native rejected original completed frame; inspect original diagnostics before qualifying fixture");
   for(unsigned address=0;address<expectedX.size();++address)check(MemArea_X,address,expectedX[address]);for(unsigned address=0;address<expectedY.size();++address){check(MemArea_Y,address,expectedY[address]);check(MemArea_P,address,expectedP[address]);}
   for(unsigned i=0;i<8;++i){const std::array<unsigned,3> predicted{{fx.r[i],fx.n[i],fx.m[i]}},actual{{reg(EReg(Reg_R0+i)),reg(EReg(Reg_N0+i)),reg(EReg(Reg_M0+i))}};for(unsigned j=0;j<3;++j){++checks;if(predicted[j]!=actual[j])throw std::runtime_error("compiled FX address register");}}
   const std::array<int,4> data{{fx.x0,fx.x1,fx.y0,fx.y1}};for(unsigned i=0;i<4;++i){++checks;if(data[i]!=b::stored(reg(EReg(Reg_X0+i))))throw std::runtime_error("compiled FX data register");}
   for(unsigned i=0;i<2;++i){++checks;dsp.readReg(i?Reg_B:Reg_A,wide);if(dsp_lab::sign_extend(wide.var,56)!=(i?fx.b:fx.a))throw std::runtime_error("compiled FX accumulator");}
   if(graph==2){const auto frames=unsigned(expectedY[0x22]);if(frames<4||frames>512)throw std::runtime_error("unexpected authored geometry");for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<frames;++i){const auto out=get(MemArea_X,(ch?0x72e00:0x72c00)+i);nonzeroOutput+=out!=0;if(test>=6&&retainedFrame)zeroInputTail+=out!=0;}}
   ++preparedGraphs[graph];++fxVisits;
#ifdef VIRION_COMPILED_FX_PROGRAM_FRAME
   }
#endif
  }
  ++scenarios;
 }
#ifndef VIRION_TAPE_ADMISSION_ONLY
 for(auto visits:kernelVisits)if(!visits)throw std::runtime_error("missing actual full-graph kernel entry");if(!nonzeroOutput)throw std::runtime_error("no original output signal");
 std::cout<<"TAPE_KERNEL_VISITS saturation="<<kernelVisits[0]<<" resonance="<<kernelVisits[1]<<" coefficients="<<kernelVisits[2]<<" filter="<<kernelVisits[3]<<" original_nonzero_output_words="<<nonzeroOutput<<'\n';
#endif
 if(largeTail)std::cout<<"TAPE_JOURNAL capacity=16384 max_frame_writes="<<maximumFrameWrites<<"\n";
 if(wetTail&&!zeroInputTail)throw std::runtime_error("no original zero-input Tape tail");
 if(wetTail)std::cout<<"TAPE_WET_WITNESS zero_input_tail_words="<<zeroInputTail<<"\n";
 if(!hotStores||!cacheMissCases||!fxVisits||!preparedGraphs[0]||!preparedGraphs[2])throw std::runtime_error("missing construction/FX controls");
#ifdef VIRION_COMPILED_FX_PROGRAM_FRAME
 std::cout<<"PROGRAM_FRAME E04/E65 prefix/geometry/compiled FX/cost/RTS, ordering="<<(interleaved?"interleaved":"grouped")<<" wet_tail="<<wetTail<<"; ";
#else
 if(!preparedGraphs[1])throw std::runtime_error("missing work graph role");
#endif
#ifdef VIRION_TAPE_ADMISSION_ONLY
 std::cout<<"ADMISSION_ONLY actual constructor output and every authenticated copied instance; no graph execution; ";
#endif
 std::cout<<"PASS Tape full workspace/construction/census/physical/native graphs fullP/X/Y/allregisters construction_calls="<<scenarios<<" fx_visits="<<fxVisits<<" checks="<<checks<<" code_stores="<<hotStores<<" no_cache_cases="<<cacheMissCases<<" prepared_graphs="<<preparedGraphs[0]<<","<<preparedGraphs[1]<<","<<preparedGraphs[2]<<" max_error=0\n";
}catch(const std::exception&error){std::cerr<<error.what()<<'\n';return 1;}}
