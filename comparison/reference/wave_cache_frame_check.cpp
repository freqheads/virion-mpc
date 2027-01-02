#include "virion/ti2_wave_cache_fft.hpp"
#include "dsp56kEmu/dsp.h"
#if DSP56300_DEBUGGER
#include "virion/ti2_canonical_cache_frame_timing.hpp"
#include "dsp56kEmu/debuggerinterface.h"
#endif
#include <fstream>
#include <iostream>
#include <random>
#include <memory>
#include <vector>
using namespace dsp56k;namespace f=virion::ti2::wave_cache::fft;namespace wc=virion::ti2::wave_cache;
static int sw(unsigned w){return int(dsp_lab::sign_extend(w&0xffffffu,24));}
#if DSP56300_DEBUGGER
namespace timing=virion::ti2::canonical_cache_frame_timing;
struct BandTrace final : DebuggerInterface {
 explicit BandTrace(DSP& cpu):DebuggerInterface(cpu){cpu.setDebugger(this);}
 ~BandTrace() override {dsp().setDebugger(nullptr);}
 void onMemoryWrite(EMemArea area,TWord address,TWord value) override {
  if(area==MemArea_P){unexpected=true;return;}
  if(!writes.stage(wc::key(area==MemArea_Y?wc::Space::y:wc::Space::x,address),sw(value)))unexpected=true;
 }
 f::Journal writes;
 bool unexpected=false;
};
#endif
int main(int argc,char** argv){try{if(argc!=2)return 2;DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);std::ifstream seed(argv[1]);unsigned area,at,bits;while(seed>>std::hex>>area>>at>>bits)memory.set(EMemArea(area),at,bits);if(!seed.eof())return 2;std::mt19937 rng(870088);std::uint64_t checks=0,stores=0;unsigned maximum=0;const auto get=[&](EMemArea s,unsigned a){return sw(memory.get(s,a));};const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 const auto check=[&](const char* label,std::int64_t a,std::int64_t b,unsigned trial,unsigned pos){if(a!=b){std::cerr<<"FAIL "<<label<<" trial="<<trial<<" at="<<std::hex<<pos<<std::dec<<" native="<<a<<" actual="<<b<<'\n';throw std::runtime_error("comparison");}++checks;};
 auto scratch=std::make_unique<f::Scratch>();auto native=std::make_unique<f::Plan>();std::vector<int> x(0xc0000),y(0x20000);for(unsigned i=0;i<x.size();++i)x[i]=get(MemArea_X,i);for(unsigned i=0;i<y.size();++i)y[i]=get(MemArea_Y,i);
 const auto put=[&](wc::Space s,unsigned a,int value){memory.set(s==wc::Space::x?MemArea_X:MemArea_Y,a,unsigned(value)&0xffffffu);(s==wc::Space::y&&a<0x20000?y:x)[a]=value;};
 const auto read=[&](wc::Space s,unsigned a)->std::optional<int>{if(a>=x.size())return {};return (s==wc::Space::y&&a<0x20000?y:x)[a];};
#if DSP56300_DEBUGGER
 auto prefix=std::make_unique<f::Plan>(),firstBand=std::make_unique<f::Plan>();
 px.disableTimers(true);px.getEsaiClock().setEnabled(false);
 const auto reg=[&](EReg r){TReg24 v;dsp.readReg(r,v);return unsigned(v.var);};
#endif
 for(unsigned trial=0;trial<64;++trial){const unsigned row=unsigned(x[0x5fe51+trial%4])&0xffffffu,bands=unsigned(x[row+1]),recipe=row+2+4*bands,outputAt=trial%4==3?0x76000:0x80000;
  for(unsigned i=0x200;i<0xa00;++i){put(wc::Space::x,i,sw(rng()));put(wc::Space::y,i,sw(rng()));}for(unsigned i=0;i<512;++i){put(wc::Space::x,0x800+i,wc::transfer(4*f::unit*x[0x5f886+i]));put(wc::Space::y,0x800+i,wc::transfer(4*f::unit*x[0x5f786+i]));}
  for(unsigned i=0;i<1024;++i)put(wc::Space::x,0x76000+i,sw(rng()));for(unsigned i=0;i<4096;++i)if(outputAt!=0x76000)put(wc::Space::x,outputAt+i,sw(rng()));
  put(wc::Space::y,0x16,1);put(wc::Space::y,0x5fba0,int(recipe));put(wc::Space::y,0x5fba1,int(outputAt));put(wc::Space::y,0x5fba2,0x76000);put(wc::Space::y,0x5fba5,1+int(trial%3));
  f::Registers actual;actual.r[3]=recipe;actual.m.fill(0xffffff);actual.r[7]=rng()&0xffffffu;actual.n[7]=rng()&0xffffffu;actual.m[7]=31;
  f::FrameResult result;const auto status=f::produceFrame(read,actual,0,*scratch,*native,result);check("status",unsigned(status),unsigned(wc::Status::applied),trial,0);maximum=std::max(maximum,unsigned(native->writes.size()));stores+=native->writes.size();
  for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),actual.r[i]);wr(EReg(Reg_N0+i),actual.n[i]);wr(EReg(Reg_M0+i),actual.m[i]);}wr(Reg_SR,0);wr(Reg_SP,0);wr(Reg_SC,0);dsp.setPC(0x5fca2);unsigned steps=0;
#if DSP56300_DEBUGGER
  {
   check("quiet reference has no queued IRQ",0,dsp.hasPendingInterrupts(),trial,0);
   for(unsigned channel=0;channel<6;++channel)check("quiet DMA inactive",0,px.getDMA().getDCR(channel)&0x800000u,trial,channel);
   wr(Reg_LA,0x12345);wr(Reg_LC,7);
   auto trace=std::make_unique<BandTrace>(dsp);
   const auto stage=[&](f::Plan& plan,const timing::Caller& caller,const auto& backing,unsigned to){
    f::FrameResult frontier;
    const auto valid=timing::stepQuiet(caller,backing,{UINT64_MAX,true,false},*scratch,plan,frontier);
    check("timed prefix status",unsigned(timing::BridgeStatus::applied),unsigned(valid.status),trial,0);
    check("timed prefix boundary",to,valid.continuation,trial,0);
    const auto stores=plan.writes.size();
    const auto heldR7=plan.registers.r[7];
    for(const auto unavailable:std::array<timing::BridgeInterval,3>{{
      {valid.instructions-1,true,false},{valid.instructions,false,false},{valid.instructions,true,true}}}){
     const auto result=timing::stepQuiet(caller,backing,unavailable,*scratch,plan,frontier);
     check("blocked prefix",unsigned(timing::BridgeStatus::eventBoundary),unsigned(result.status),trial,0);
     check("blocked stores",stores,plan.writes.size(),trial,0);
     check("blocked R7",heldR7,plan.registers.r[7],trial,0);
     check("blocked continuation",to,frontier.nextEntry,trial,0);
    }
    const auto atEdge=timing::stepQuiet(caller,backing,{valid.instructions,true,false},*scratch,plan,frontier);
    check("prefix ends at next prelude",unsigned(timing::BridgeStatus::applied),unsigned(atEdge.status),trial,0);
    const auto entrance=dsp.getInstructionCounter(),initialCycle=dsp.getCycles();
    trace->writes.clear();
    while(unsigned(dsp.getPC().var)!=to&&steps++<2000000)dsp.execInterpreter();
    check("prefix PC",to,unsigned(dsp.getPC().var),trial,steps);
    check("prefix instruction count",atEdge.instructions,dsp.getInstructionCounter()-entrance,trial,steps);
    check("prefix cycle count",atEdge.cycles,dsp.getCycles()-initialCycle,trial,steps);
    check("prefix unsupported store",0,trace->unexpected,trial,0);
    check("prefix store count",plan.writes.size(),trace->writes.size(),trial,0);
    for(unsigned i=0;i<plan.writes.size();++i){
     const auto* n=plan.writes.at(i);const auto* o=trace->writes.at(i);
     check("prefix store address",n->address,o->address,trial,i);
     check("prefix store value",n->value,o->value,trial,i);
    }
    const auto& n=plan.registers;
    for(unsigned i=0;i<8;++i){
     check("prefix R",n.r[i],reg(EReg(Reg_R0+i)),trial,i);
     check("prefix N",n.n[i],reg(EReg(Reg_N0+i)),trial,i);
     check("prefix M",n.m[i],reg(EReg(Reg_M0+i)),trial,i);
    }
    check("prefix X0",n.x0,sw(reg(Reg_X0)),trial,0);check("prefix X1",n.x1,sw(reg(Reg_X1)),trial,0);
    check("prefix Y0",n.y0,sw(reg(Reg_Y0)),trial,0);check("prefix Y1",n.y1,sw(reg(Reg_Y1)),trial,0);
    TReg56 a,b;dsp.readReg(Reg_A,a);dsp.readReg(Reg_B,b);
    check("prefix A56",n.a,dsp_lab::sign_extend(a.var,56),trial,0);
    check("prefix B56",n.b,dsp_lab::sign_extend(b.var,56),trial,0);
    TReg5 sc;dsp.readReg(Reg_SC,sc);
    check("prefix SP",0,reg(Reg_SP),trial,0);check("prefix SC",0,unsigned(sc.var),trial,0);
    check("prefix LA",0x12345,reg(Reg_LA),trial,0);check("prefix LC",7,reg(Reg_LC),trial,0);
    if(trial<4)std::cout<<"first_band exponent="<<x[recipe]<<" pc="<<std::hex<<frontier.nextEntry<<std::dec
       <<" instructions="<<atEdge.instructions<<" cycles="<<atEdge.cycles
       <<" writes="<<plan.writes.size()<<'\n';
   };
   stage(*prefix,{actual,0,timing::Phase::entry,true},read,unsigned(timing::Phase::firstTransform));
   const auto forwarded=[&](wc::Space space,unsigned address)->std::optional<int>{
    if(const auto value=f::staged(*prefix,space,address))return value;
    return read(space,address);
   };
   stage(*firstBand,{prefix->registers,0,timing::Phase::firstTransform,true},forwarded,
         unsigned(timing::Phase::firstPublished));
  }
#endif
  while(unsigned(dsp.getPC().var)!=0x5fca1&&unsigned(dsp.getPC().var)!=0x5fd06&&steps++<2000000)dsp.execInterpreter();check("next",result.nextEntry,unsigned(dsp.getPC().var),trial,steps);
  for(unsigned i=0;i<native->writes.size();++i){const auto* e=native->writes.at(i);const unsigned a=e->address&0xffffffu;(e->address&0x1000000u?y:x)[a]=e->value;}
  for(unsigned i=0;i<x.size();++i)check("X",x[i],get(MemArea_X,i),trial,i);for(unsigned i=0x200;i<0xa00;++i)check("Y",y[i],get(MemArea_Y,i),trial,i);
  for(unsigned i=0;i<8;++i){TReg24 r,n,m;dsp.readReg(EReg(Reg_R0+i),r);dsp.readReg(EReg(Reg_N0+i),n);dsp.readReg(EReg(Reg_M0+i),m);check("R",native->registers.r[i],unsigned(r.var),trial,i);check("N",native->registers.n[i],unsigned(n.var),trial,i);check("M",native->registers.m[i],unsigned(m.var),trial,i);}
 }
 std::cout<<"PASS cache frame exactChecks="<<checks<<" contexts=64 actualGeometry=4 decodedOutputAliases=16 stores="<<stores<<" maxStores="<<maximum<<'\n';return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
