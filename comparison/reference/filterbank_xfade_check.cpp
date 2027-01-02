// Private original-word coefficient graph + audio checker; no firmware included.
#include "virion/ti2_filterbank_xfade_resources.hpp"
#include "virion/ti2_biquad_denominator_resources.hpp"
#include "virion/ti2_filterbank_xfade_processor.hpp"
#include "dsp56kEmu/dsp.h"
#ifdef VIRION_CHECK_CANONICAL_XFADE
#include "virion/ti2_canonical_threaded_fx_graph.hpp"
#include "../../tests/allocation_probe.cpp"
static_assert(!dsp56k::g_useJIT,"Full interpreter reference required");
#endif
#include <array>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace dsp56k;
namespace native=virion::ti2_filterbank;
#ifdef VIRION_CHECK_CANONICAL_XFADE
namespace ti=virion::ti2;
namespace graph=ti::canonical_threaded_fx_graph;
namespace cm=ti::canonical_memory;
namespace bus=ti::canonical_bus;

class CanonicalCheck {
public:
 explicit CanonicalCheck(Memory& original):original_(original) {}

 void prepare() {
  std::vector<cm::Seed> records;
  for (const auto area : {cm::Area::x,cm::Area::y,cm::Area::p}) {
   const unsigned end=area==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin;
   for (unsigned at=0;at<end;++at) records.push_back({area,at,word(original_.get(originalArea(area),at))});
  }
  if (memory_.prepare(records.data(),records.size())!=cm::Status::applied)
   throw std::runtime_error("canonical memory preparation failed");
 }

 void seed(EMemArea area,unsigned at,int32_t value) {
  const auto nativeArea=area==MemArea_X?cm::Area::x:area==MemArea_Y?cm::Area::y:cm::Area::p;
  if (memory_.write(nativeArea,at,value)!=cm::Status::applied)
   throw std::runtime_error("canonical fixture store failed");
 }

 void run(DSP& cpu,unsigned entry,unsigned context,unsigned continuation) {
  const auto* spec=ti::canonical_fx_code::spec(entry);
  if (!spec||original_.get(MemArea_P,entry-5)!=spec->constructor||
      original_.get(MemArea_P,entry-3)+1!=spec->words)
   throw std::runtime_error("unexpected original node identity");
  const bool relocate=context%2!=0;
  constexpr unsigned copied=0x12000;
  ti::canonical_fx_code::Bindings bindings;
  if (relocate) {
   if (!bindings.add(entry,copied,spec->words)) throw std::runtime_error("copied node binding failed");
   for (unsigned i=0;i<spec->words;++i) {
    const auto value=original_.get(MemArea_P,entry+i);
    cpu.memWriteP(copied+i,value);
    seed(MemArea_P,copied+i,word(value));
   }
  }
  const auto read=[&](EReg reg) {
   TReg24 value;
   cpu.readReg(reg,value);
   return unsigned(value.var);
  };
  const auto acc=[&](EReg reg) {
   TReg56 value;
   cpu.readReg(reg,value);
   return dsp_lab::sign_extend(std::uint64_t(value.var)&0xffffffffffffffULL,56);
  };
  const auto state=[&]() {
   ti::canonical_registers::State state;
   for (unsigned i=0;i<8;++i) {
    state.r[i]=read(EReg(Reg_R0+i));
    state.n[i]=read(EReg(Reg_N0+i));
    state.m[i]=read(EReg(Reg_M0+i));
   }
   state.x0=word(read(Reg_X0));state.x1=word(read(Reg_X1));
   state.y0=word(read(Reg_Y0));state.y1=word(read(Reg_Y1));
   state.a=acc(Reg_A);state.b=acc(Reg_B);
   return state;
  };
  auto actual=state();
  const unsigned mode=read(Reg_SR),loopAddress=read(Reg_LA),loopCount=read(Reg_LC);
  const unsigned actualEntry=relocate?copied:entry;
  bus::Peripherals peripherals;
  const bus::ReadView view{&memory_,&peripherals};
  ti::canonical_registers::ReturnStack stack;
  writes_.clear();
  allocation_probe::allocations=0;
  allocation_probe::trackAllocations=true;
  const auto result=graph::processGraph(actualEntry,continuation,mode,actual,view,writes_,
                                        &stack,loopAddress,1,relocate?&bindings:nullptr);
  allocation_probe::trackAllocations=false;
  if (!result||result.nodes!=1||allocation_probe::allocations) {
   std::cerr<<"canonical dispatch entry="<<std::hex<<entry<<" context="<<context
            <<" status="<<unsigned(result.status)<<" allocations="<<allocation_probe::allocations<<'\n';
   throw std::runtime_error("canonical allocation-free dispatch failed");
  }
  cpu.setPC(actualEntry);
  unsigned watchdog=0;
  while (unsigned(cpu.getPC().var)!=continuation && watchdog++<100000) cpu.execInterpreter();
  if (unsigned(cpu.getPC().var)!=continuation) throw std::runtime_error("original canonical node watchdog");
  const auto compare=[&](const char* label,unsigned index,auto candidate,auto reference) {
   ++checks;
   if (candidate==reference) return;
   std::cerr<<label<<" entry="<<std::hex<<entry<<" context="<<context<<" index="<<index
            <<" native="<<candidate<<" original="<<reference<<'\n';
   throw std::runtime_error("canonical node mismatch");
  };
  const auto expected=state();
  for (unsigned i=0;i<8;++i) {
   compare("R",i,actual.r[i],expected.r[i]);
   compare("N",i,actual.n[i],expected.n[i]);
   compare("M",i,actual.m[i],expected.m[i]);
  }
  compare("X",0,actual.x0,expected.x0);compare("X",1,actual.x1,expected.x1);
  compare("Y",0,actual.y0,expected.y0);compare("Y",1,actual.y1,expected.y1);
  compare("A",0,actual.a,expected.a);compare("B",0,actual.b,expected.b);
  compare("LA",0,loopAddress,read(Reg_LA));compare("LC",0,loopCount,read(Reg_LC));
  compare("SP",0,0u,read(Reg_SP));
  if (cpu.hasPendingInterrupts()) throw std::runtime_error("unexpected original interrupt");
  if (bus::publish(memory_,peripherals,writes_)!=bus::Status::applied)
   throw std::runtime_error("canonical stores failed publication");
  const auto ram=[&](cm::Area area,unsigned at) {
   const auto candidate=memory_.read(area,at);
   if (!candidate) throw std::runtime_error("missing canonical RAM");
   compare(area==cm::Area::y?"Y RAM":"X/P RAM",at,*candidate,word(original_.get(originalArea(area),at)));
  };
  for (std::size_t i=0;i<writes_.size();++i) {
   const auto address=writes_.at(i)->address;
   ram(cm::Area(address>>24),address&0xffffffu);
  }
  for (unsigned at=0x20;at<0x44;++at) ram(cm::Area::y,at);
  for (unsigned at=0x56698;at<=0x5669e;++at) ram(cm::Area::x,at);
  for (unsigned at=0x70000;at<0x70008;++at) ram(cm::Area::x,at);
  for (unsigned at=0x71fff;at<0x72081;++at) ram(cm::Area::x,at);
  for (unsigned at=0x72fff;at<0x73020;++at) ram(cm::Area::x,at);
  ++visits[relocate];
 }

 unsigned visits[2]{};
 std::uint64_t checks=0;
private:
 static EMemArea originalArea(cm::Area area) {
  return area==cm::Area::x?MemArea_X:area==cm::Area::y?MemArea_Y:MemArea_P;
 }
 static int32_t word(unsigned value) {
  return dsp_lab::sign_extend(value,24);
 }
 Memory& original_;
 cm::Owner memory_;
 ti::program_context::Journal writes_;
};
#endif
int main(int argc,char** argv) {
 try {
  if(argc!=7)throw std::runtime_error("usage: filterbank-xfade-check memory.words nodes.plan selector contexts control-tables.bin denominator-tables.bin");
  const unsigned selector=unsigned(std::stoul(argv[3]));
  if(!native::xfadeSections(selector))throw std::runtime_error("invalid selector");
  DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
  Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
  std::ifstream seeds(argv[1]);unsigned area=0,address=0,value=0;
  while(seeds>>std::hex>>area>>address>>value) {
   if(area>2||address>=0x100000||value>0xffffff)throw std::runtime_error("bad seed");
   memory.set(EMemArea(area),address,value);
  }
  if(!seeds.eof())throw std::runtime_error("invalid seed");
  if(memory.get(MemArea_P,0x59674)!=0x60db00||memory.get(MemArea_P,0x596a1)!=0x61db00)
   throw std::runtime_error("original processor anchors differ");
#ifdef VIRION_CHECK_CANONICAL_XFADE
  const auto canonical=std::make_unique<CanonicalCheck>(memory);
  canonical->prepare();
#endif
  const auto put=[&](EMemArea a,unsigned p,int32_t w){
   memory.set(a,p,unsigned(w)&0xffffff);
#ifdef VIRION_CHECK_CANONICAL_XFADE
   canonical->seed(a,p,dsp_lab::sign_extend(unsigned(w)&0xffffffu,24));
#endif
  };
  const auto get=[&](EMemArea a,unsigned p){const auto w=memory.get(a,p);return w&0x800000?int32_t(w)-0x1000000:int32_t(w);};
  const auto wr=[&](EReg r,unsigned w){dsp.writeReg(r,TReg24(w));};
  const auto run=[&](unsigned entry,const std::vector<unsigned>& args,unsigned context) {
   wr(Reg_SR,0);wr(Reg_SP,0);wr(Reg_SC,0);
   for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
   for(unsigned j=0;j<args.size();++j)put(MemArea_X,0x70000+j,int32_t(args[j]));
   put(MemArea_X,0x70000+unsigned(args.size()),0x71000);wr(Reg_R3,0x70000);
#ifdef VIRION_CHECK_CANONICAL_XFADE
   canonical->run(dsp,entry,context,0x71000);
#else
   (void)context;
   dsp.setPC(entry);unsigned steps=0;
   while(unsigned(dsp.getPC().var)!=0x71000 && steps++<100000)dsp.execInterpreter();
   if(unsigned(dsp.getPC().var)!=0x71000)throw std::runtime_error("original helper did not terminate");
#endif
  };
  struct Node {unsigned descriptor;std::vector<unsigned> args;};
  std::vector<Node> nodes;std::ifstream plan(argv[2]);std::string line;
  while(std::getline(plan,line)) {
   std::istringstream fields(line);Node node{};
   if(!(fields>>std::hex>>node.descriptor))throw std::runtime_error("bad plan");
   while(fields>>std::hex>>value)node.args.push_back(value);
   unsigned count=0;
   switch(node.descriptor) {
    case 0x5b8a5:count=2;break;
    case 0x5b93e:case 0x5b96f:case 0x5ba46:case 0x5966e:count=3;break;
    case 0x5b812:case 0x5ab49:case 0x5aba4:case 0x5abd4:case 0x595b7:count=4;break;
    case 0x5bb8f:count=5;break;
    default:throw std::runtime_error("unrecognized XFade node");
   }
   if(node.args.size()!=count)throw std::runtime_error("invalid node arity");
   nodes.push_back(node);
  }
  if(nodes.empty()||nodes.back().descriptor!=0x5966e)throw std::runtime_error("missing original numerator");
  std::ifstream resource(argv[5],std::ios::binary);
  const auto loaded=native::loadXFadeControlTables(resource);
  if(!loaded)throw std::runtime_error("invalid private control tables");
  const auto& tables=*loaded;
  std::ifstream denominatorResource(argv[6],std::ios::binary);
  const auto denominatorTables=native::loadBiquadDenominatorTables(denominatorResource);
  if(!denominatorTables)throw std::runtime_error("invalid private denominator tables");
  std::mt19937 rng(20057943);native::XFadeProcessor processor;
  std::array<std::array<native::XFadeHistory,2>,3> histories{};
  unsigned samples=0,transfers=0,contexts=0;std::uint32_t coefficientHash=2166136261u;
  const unsigned cases=unsigned(std::stoul(argv[4]));
  if(cases<128||cases>32768)throw std::runtime_error("invalid context count");
  for(unsigned test=0;test<cases;++test) {
   // Complete raw coordinates, distinct deterministic sweeps on every axis.
   put(MemArea_X,0x56698,int32_t(selector*65536));
   for(unsigned axis=0;axis<6;++axis)put(MemArea_X,0x56699+axis,int32_t(((test*(axis*2+1)+axis*17)%128)*65536));
   if(cases>128) {
    if(test<16384) {
     put(MemArea_X,0x5669c,int32_t(*native::expandedReceiverWord(int32_t((test%128)*65536))));
     put(MemArea_X,0x5669e,int32_t((test/128)*65536));
    }else {
     put(MemArea_X,0x5669c,int32_t(rng()&0x7fffff));
     put(MemArea_X,0x5669e,int32_t(rng()&0x7fffff));
     put(MemArea_X,0x5669a,int32_t(rng()&0x7fffff));
    }
   }
   const native::StoredControls stored{get(MemArea_X,0x56698),get(MemArea_X,0x56699),get(MemArea_X,0x5669a),get(MemArea_X,0x5669b),get(MemArea_X,0x5669c),get(MemArea_X,0x5669d),get(MemArea_X,0x5669e)};
   const auto control=native::xfadeControls(stored,tables);
   if(!control)throw std::runtime_error("native controls failed");
   const auto denominator=native::denominator(control->frequency,control->slope,control->denominatorShape,get(MemArea_Y,0x43),*denominatorTables);
   if(!denominator)throw std::runtime_error("native denominator failed");
   const auto nativeRow=native::xfadeNumerator(control->weights,denominator->f1,denominator->f2);
   if(!nativeRow)throw std::runtime_error("native numerator failed");
   native::CoefficientWrites produced{731,{}};
   const auto composed=native::XFadeProcessor::generate(stored,get(MemArea_Y,0x43),tables,*denominatorTables,&produced);
   if(!composed||composed->b0!=nativeRow->b0||composed->b1!=nativeRow->b1||composed->b2!=nativeRow->b2||composed->f1!=nativeRow->f1||composed->f2!=nativeRow->f2)throw std::runtime_error("composed coefficient generation differs");
   for(const auto& node:nodes) {
    std::optional<native::XFadeCoefficients> expected;
    if(node.descriptor==0x5966e) {
     for(unsigned j=0;j<3;++j)if(control->weights[j]!=get(MemArea_X,node.args[j])) {
      std::cerr<<"weight test="<<test<<" axis="<<j<<" expected="<<control->weights[j]<<" original="<<get(MemArea_X,node.args[j])<<'\n';
      throw std::runtime_error("upstream control weights differ");
     }
     expected=native::xfadeNumerator({get(MemArea_X,node.args[0]),get(MemArea_X,node.args[1]),get(MemArea_X,node.args[2])},get(MemArea_Y,0x3b),get(MemArea_Y,0x3c));
     if(!expected)throw std::runtime_error("generated basis outside native numerator precondition");
    }
    if(node.descriptor==0x595b7 && (control->frequency!=get(MemArea_X,node.args[0])||control->slope!=get(MemArea_X,node.args[1])||control->denominatorShape!=get(MemArea_X,node.args[2])))throw std::runtime_error("upstream denominator inputs differ");
    run(memory.get(MemArea_P,node.descriptor),node.args,test);
    if(node.descriptor==0x595b7 && (denominator->f1!=get(MemArea_Y,0x3b)||denominator->f2!=get(MemArea_Y,0x3c)))throw std::runtime_error("joined native denominator differs");
    if(expected) {
     const std::array<int32_t,5> row{{expected->b0,expected->b1,expected->b2,expected->f1,expected->f2}};
     for(unsigned j=0;j<5;++j) {
      if(row[j]!=get(MemArea_Y,0x38+j))throw std::runtime_error("numerator transfer differs");
      coefficientHash=(coefficientHash^unsigned(row[j]))*16777619u;++transfers;
     }
    }
   }
   const auto c=*nativeRow;
   if(c.b0!=get(MemArea_Y,0x38)||c.b1!=get(MemArea_Y,0x39)||c.b2!=get(MemArea_Y,0x3a)||c.f1!=get(MemArea_Y,0x3b)||c.f2!=get(MemArea_Y,0x3c))throw std::runtime_error("joined native coefficient row differs");
   if(produced.shapeY34!=get(MemArea_Y,0x34)||produced.row.b0!=c.b0||produced.row.b1!=c.b1||produced.row.b2!=c.b2||produced.row.f1!=c.f1||produced.row.f2!=c.f2)throw std::runtime_error("published coefficient scratch differs");
   ++contexts;
   if(test>=128)continue;
   if(test==0){if(!processor.construct(stored,get(MemArea_Y,0x43),tables,*denominatorTables))throw std::runtime_error("construct failed");}
   else if(!processor.controls(stored))throw std::runtime_error("update failed");
   const unsigned frames=std::array<unsigned,5>{{2,4,16,64,128}}[test%5];
   std::array<std::array<int32_t,128>,2> audio{},expected{};
   for(unsigned channel=0;channel<2;++channel)for(unsigned i=0;i<frames;++i) {
    audio[channel][i]=int32_t(rng()&0xffffff)-0x800000;
    if(test%11==0)audio[channel][i]=0;
   }
   for(unsigned i=0;i<frames;++i) {
    const auto out=processor.step({audio[0][i],audio[1][i]});
    if(!out)throw std::runtime_error("native graph stopped");
    expected[0][i]=(*out)[0];expected[1][i]=(*out)[1];
   }
   for(unsigned stage=0;stage<native::xfadeSections(selector);++stage)for(unsigned channel=0;channel<2;++channel) {
    const auto& h=histories[stage][channel];
    for(unsigned i=0;i<frames;++i)put(MemArea_X,0x72000+i,audio[channel][i]);
    put(MemArea_Y,0x26,int32_t(frames/2-1));put(MemArea_Y,0x27,0);
    run(0x596a1,{0x72000,0x72000,unsigned(h.input2)&0xffffff,unsigned(h.input1)&0xffffff,unsigned(h.output2)&0xffffff,unsigned(h.output1)&0xffffff},test);
    for(unsigned i=0;i<frames;++i)audio[channel][i]=get(MemArea_X,0x72000+i);
    histories[stage][channel]={get(MemArea_X,0x70003),get(MemArea_X,0x70002),get(MemArea_X,0x70005),get(MemArea_X,0x70004)};
    const auto& actual=processor.graph().histories()[stage][channel];const auto& original=histories[stage][channel];
    if(actual.input1!=original.input1||actual.input2!=original.input2||actual.output1!=original.output1||actual.output2!=original.output2)throw std::runtime_error("cascade history differs");
   }
   for(unsigned channel=0;channel<2;++channel)for(unsigned i=0;i<frames;++i) {
    if(audio[channel][i]!=expected[channel][i])throw std::runtime_error("instantiated graph output differs");
    ++samples;
   }
  }
  std::cout<<"PASS selector="<<selector<<" contexts="<<contexts<<" samples="<<samples<<" coefficient_words="<<transfers<<" coefficient_hash="<<coefficientHash<<" max_word_error=0\n";
#ifdef VIRION_CHECK_CANONICAL_XFADE
  std::cout<<"PASS canonical direct="<<canonical->visits[0]<<" copied="<<canonical->visits[1]
           <<" register_ram_checks="<<canonical->checks<<" max_word_error=0 allocations=0\n";
#endif
 }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
