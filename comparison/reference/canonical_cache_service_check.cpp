#include "virion/ti2_canonical_cache_service.hpp"
#include "virion/ti2_canonical_wave_source.hpp"
#include "dsp56kEmu/dsp.h"
#if DSP56300_DEBUGGER
#include "virion/ti2_canonical_audio_peripherals.hpp"
#include "virion/ti2_canonical_cache_frame_timing.hpp"
#include "dsp56kEmu/debuggerinterface.h"
#endif
#include "../../tests/allocation_probe.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <random>
#include <string_view>
#include <vector>
using namespace dsp56k;namespace c=virion::ti2::wave_cache;namespace s=virion::ti2::canonical_cache_service;namespace event=c::service;namespace r=virion::ti2::resource_completion;

#if DSP56300_DEBUGGER
using NextBandJournal=dsp_lab::runtime::FixedWriteJournal<c::Word,unsigned,4096>;

struct ActiveCacheObserver final : DebuggerInterface {
    explicit ActiveCacheObserver(DSP& cpu,unsigned definition,unsigned written,unsigned frameEnd,unsigned allocationEnd)
        : DebuggerInterface(cpu),definition(definition),written(written),frameEnd(frameEnd),allocationEnd(allocationEnd) {
        dsp().setDebugger(this);
    }
    ~ActiveCacheObserver() override { dsp().setDebugger(nullptr); }

    void onExec(TWord pc) override {
        if(deadlinePending){
            deadlineMismatch=deadlineMismatch||dueAfterPrelude!=deadline->getTargetClock();
            deadlinePending=false;
        }
        if(spectrumOpen&&pc==0x5fccc&&onSpectrumReady){
            spectrumOpen=false;
            onSpectrumReady();
        }
        if(pc==0x5fd36&&onCopyReady)onCopyReady();
        if(pc==0x5fd57&&onRadixDone)onRadixDone();
        if(pc>=0x5fd57&&pc<=0x5fdae&&onTransformExec)onTransformExec(pc);
        if(pc==0x3e) {
            ++vectorVisits;
            if(onVector)onVector();
        }else if(pc==0x52012) {
            ++interrupts;
            interruptActive=true;
            producedBeforeInterrupt=produced;
        }else if(interruptActive&&pc==returnPC){
            interruptActive=false;
            ++returns;
            returnInstruction=dsp().getInstructionCounter();
            returnCycles=dsp().getCycles();
            if(onResume)onResume();
        }
        if(pc==0x5fcce&&onTransformReturn)onTransformReturn();
        if(pc==0x5fce9&&onFirstPublished)onFirstPublished();
        if(pc>=0x5fcce&&pc<=0x5fce7&&onPublicationExec)onPublicationExec(pc);
        if(onBandBranchExec)onBandBranchExec(pc);
    }
    void onMemoryWrite(EMemArea area,TWord at,TWord value) override {
        if(transformEntryOpen)++transformEntryStores;
        if(workWordsOpen&&workWordsExpected){
            const auto* word=workWordsExpected->writes.at(workWordStores++);
            workWordMismatch|=area!=MemArea_Y||!word||word->address!=c::key(c::Space::y,at)||
                word->value!=dsp_lab::sign_extend(value,24);
        }
        if(copyOpen&&copyExpected){
            const auto* word=copyExpected->writes.at(copyStores++-copyStoreOffset);
            const auto space=area==MemArea_Y?c::Space::y:c::Space::x;
            copyMismatch|=area==MemArea_P||!word||word->address!=c::key(space,at)||
                word->value!=dsp_lab::sign_extend(value,24);
        }
        if(radixOpen&&radixExpected){
            const auto* word=radixExpected->writes.at(radixStores++-radixStoreOffset);
            const auto space=area==MemArea_Y?c::Space::y:c::Space::x;
            radixMismatch|=area==MemArea_P||!word||word->address!=c::key(space,at)||
                word->value!=dsp_lab::sign_extend(value,24);
        }
        if(tailOpen&&tailExpected){
            const auto* word=tailExpected->writes.at(tailStores++-tailStoreOffset);
            const auto space=area==MemArea_Y?c::Space::y:c::Space::x;
            tailMismatch|=area==MemArea_P||!word||word->address!=c::key(space,at)||
                word->value!=dsp_lab::sign_extend(value,24);
        }
        if(bandBranchOpen&&bandFrameExpected){
            const auto* word=bandFrameExpected->at(bandBranchOffset+bandBranchStores);
            const auto* native=nextBandExpected?nextBandExpected->at(bandBranchStores):nullptr;
            ++bandBranchStores;
            const auto space=area==MemArea_Y?c::Space::y:c::Space::x;
            bandBranchMismatch|=area==MemArea_P||!word||!native||word->address!=native->address||word->value!=native->value||
                word->address!=c::key(space,at)||
                word->value!=dsp_lab::sign_extend(value,24);
        }
        if(area==MemArea_P)return;
        if(spectrumExpected&&spectrumOpen){
            const auto* word=spectrumExpected->writes.at(spectrumStores++);
            const auto space=area==MemArea_Y?c::Space::y:c::Space::x;
            spectrumMismatch|=!word||word->address!=c::key(space,at)||
                word->value!=dsp_lab::sign_extend(value,24);
        }
        if(interruptActive){
            ++interruptWrites;
            if(at>=definition&&at<allocationEnd)++interruptOverlap;
        }else if(at>=written&&at<frameEnd){
            ++produced;
        }
    }
    void onMemoryRead(EMemArea area,TWord at) override {
        if(interruptActive&&area!=MemArea_P){
            ++interruptReads;
            if(at>=definition&&at<allocationEnd)++interruptOverlap;
        }
    }
    unsigned definition,written,frameEnd,allocationEnd;
    IPeripherals* deadline=nullptr;
    std::function<void()> onVector,onResume,onTransformReturn,onFirstPublished,onSpectrumReady,onCopyReady,onRadixDone;
    std::function<void(unsigned)> onTransformExec,onPublicationExec,onBandBranchExec;
    std::uint64_t dueAfterPrelude=0,returnInstruction=0,returnCycles=0;
    unsigned returnPC=0,vectorVisits=0,interrupts=0,returns=0,interruptOverlap=0,interruptReads=0,interruptWrites=0;
    unsigned produced=0,producedBeforeInterrupt=0;
    bool interruptActive=false,deadlinePending=false,deadlineMismatch=false;
    const c::fft::Plan* spectrumExpected=nullptr;
    unsigned spectrumStores=0;
    bool spectrumOpen=false,spectrumMismatch=false;
    unsigned transformEntryStores=0;
    bool transformEntryOpen=false;
    const virion::ti2::canonical_cache_frame_timing::TransformWorkWords* workWordsExpected=nullptr;
    unsigned workWordStores=0;
    bool workWordsOpen=false,workWordMismatch=false;
    const virion::ti2::canonical_cache_frame_timing::TransformCopySpan* copyExpected=nullptr;
    unsigned copyStores=0,copyStoreOffset=0;
    bool copyOpen=false,copyMismatch=false;
    const c::fft::Plan* radixExpected=nullptr;
    unsigned radixStores=0,radixStoreOffset=0;
    bool radixOpen=false,radixMismatch=false;
    const c::fft::Plan* tailExpected=nullptr;
    unsigned tailStores=0,tailStoreOffset=0;
    bool tailOpen=false,tailMismatch=false;
    const c::Writes* bandFrameExpected=nullptr;
    const NextBandJournal* nextBandExpected=nullptr;
    unsigned bandBranchOffset=0,bandBranchStores=0;
    bool bandBranchOpen=false,bandBranchMismatch=false;
};
#endif

int main(int argc,char** argv){try{
 const bool entryClock=argc==3&&std::string_view(argv[2])=="entry-fft-esai";
 const bool timed=entryClock||(argc==3&&std::string_view(argv[2])=="active-fft-esai");
 const bool partial=timed||(argc==3&&std::string_view(argv[2])=="partial-cache-reads");
#if !DSP56300_DEBUGGER
 if(timed)throw std::runtime_error("active FFT observation requires debugger-enabled interpreter archives");
#endif
 if(argc!=2&&!partial)return 2;DefaultMemoryValidator validator;Peripherals56367 py;Peripherals56362 px(timed?&py:nullptr);Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 if(timed){px.disableTimers(true);px.getEsaiClock().setEnabled(false);}
 {std::ifstream f(argv[1]);unsigned area,at,w;while(f>>std::hex>>area>>at>>w)memory.set(EMemArea(area),at,w);if(!f.eof())return 2;}
 const auto put=[&](EMemArea area,unsigned at,int value){memory.set(area,at,unsigned(value)&0xffffffu);};
 const auto get=[&](EMemArea area,unsigned at){return int(dsp_lab::sign_extend(memory.get(area,at),24));};
 const auto wr=[&](EReg reg,unsigned value){const bool ok=reg==Reg_SC?dsp.writeReg(reg,TReg5(char(value&31u))):dsp.writeReg(reg,TReg24(value&0xffffff));if(!ok)throw std::runtime_error("register write");};
 std::vector<int> expectedCode(0x20000);for(unsigned at=0;at<expectedCode.size();++at)expectedCode[at]=get(MemArea_P,at);
 const auto fixtureCode=[&](unsigned at,unsigned value){if(at>=expectedCode.size())throw std::runtime_error("fixture P address");dsp.memWriteP(at,value);expectedCode[at]=int(dsp_lab::sign_extend(value&0xffffffu,24));};
 const auto reg=[&](EReg rr){TReg24 value;dsp.readReg(rr,value);return unsigned(value.var);};
 const auto accumulator=[&](){TReg8 a2;dsp.readReg(Reg_A2,a2);return dsp_lab::sign_extend((std::uint64_t(a2.var)<<48)|(std::uint64_t(reg(Reg_A1))<<24)|reg(Reg_A0),56);};
 const auto setA=[&](std::int64_t a){wr(Reg_A0,unsigned(a));wr(Reg_A1,unsigned(std::uint64_t(a)>>24));dsp.writeReg(Reg_A2,TReg8(unsigned(std::uint64_t(a)>>48)&255));};
 const auto regs=[&](){virion::ti2::canonical_registers::State v;v.a=accumulator();TReg56 b;dsp.readReg(Reg_B,b);v.b=dsp_lab::sign_extend(b.var,56);for(unsigned i=0;i<8;++i){v.r[i]=reg(EReg(Reg_R0+i));v.n[i]=reg(EReg(Reg_N0+i));v.m[i]=reg(EReg(Reg_M0+i));}v.x0=c::Word(dsp_lab::sign_extend(reg(Reg_X0),24));v.x1=c::Word(dsp_lab::sign_extend(reg(Reg_X1),24));v.y0=c::Word(dsp_lab::sign_extend(reg(Reg_Y0),24));v.y1=c::Word(dsp_lab::sign_extend(reg(Reg_Y1),24));return v;};
 const auto run=[&](unsigned first,unsigned second=0,unsigned limit=4000000){for(unsigned n=0;n<limit;++n){const auto pc=unsigned(dsp.getPC().var);if(pc==first||(second&&pc==second))return pc;dsp.execInterpreter();}std::cerr<<"timeout pc="<<std::hex<<dsp.getPC().var<<" first="<<first<<" second="<<second<<'\n';throw std::runtime_error("original timeout");};
 const auto start=[&](unsigned entry){fixtureCode(0x1e00,0x0bf080);fixtureCode(0x1e01,entry);dsp.setPC(0x1e00);};
 auto scratch=std::make_unique<s::Scratch>();auto result=std::make_unique<s::Result>();auto action=std::make_unique<c::Plan>();
 std::vector<int> x(0xc0000),y(0x20000);const unsigned heapBase=0x90000,heapWords=0x20000;
 const auto snapshot=[&](){for(unsigned at=0;at<x.size();++at)x[at]=get(MemArea_X,at);for(unsigned at=0;at<y.size();++at)y[at]=get(MemArea_Y,at);};snapshot();
 const auto read=[&](c::Space space,unsigned at)->std::optional<int>{if(at>=x.size())return {};return (space==c::Space::y&&at<0x20000?y:x)[at];};
 std::uint64_t nativePrefixes=0;
 const auto nativeStep=[&](const r::State& manager,const s::Cursor& cursor){const unsigned observedR7=reg(Reg_R7);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const auto status=s::step(read,manager,cursor,observedR7,*scratch,*result);allocation_probe::trackAllocations=false;if(allocation_probe::allocations)throw std::runtime_error("native cache allocation");++nativePrefixes;return status;};
 const auto both=[&](c::Space space,unsigned at,int value){put(space==c::Space::x?MemArea_X:MemArea_Y,at,value);(space==c::Space::y&&at<0x20000?y:x)[at]=value;};
 const auto commit=[&](const auto& writes){for(unsigned i=0;i<writes.size();++i){const auto* w=writes.at(i);(w->address&0x1000000?y:x)[w->address&0xffffff]=w->value;}};
 const auto publish=[&](const r::State& m){const auto& f=m.free;x[0x53981]=f.sentinelStart;x[0x53982]=f.sentinelSize;x[0x53b03]=int(f.base);x[0x53b04]=int(f.end);x[0x53b05]=int(f.limit);x[0x53b06]=f.total;x[0x53b07]=int(m.savedR3_53B07);x[0x53b0d]=int(m.savedChain53B0D);for(unsigned i=0;i<192;++i){x[f.base+2*i]=int(f.entries[i].first);x[f.base+2*i+1]=f.entries[i].size;}};
 std::uint64_t checks=0;unsigned budgetCases=0,ageRows=0,irqs=0,cpuServices=0,frames=0,invocations=0,sources=0,pauses=0;
 const auto equal=[&](const char* stage,unsigned n,unsigned at,int wanted,int actual){++checks;if(wanted!=actual){std::cerr<<stage<<" case="<<n<<" at="<<std::hex<<at<<std::dec<<" native="<<wanted<<" original="<<actual<<'\n';throw std::runtime_error("mismatch");}};
 const auto compare=[&](const char* stage,unsigned n,bool heap){
  (void)heap;
  for(unsigned at=0;at<x.size();++at)equal(stage,n,at,x[at],get(MemArea_X,at));
  for(unsigned at=0;at<y.size();++at){equal(stage,n,0x1000000|at,y[at],get(MemArea_Y,at));equal(stage,n,0x2000000|at,expectedCode[at],get(MemArea_P,at));}
 };
 const auto compareRegisters=[&](const s::Registers& wanted,const char* stage,unsigned n){const auto actual=regs();for(unsigned i=0;i<8;++i){equal(stage,n,i,int(wanted.r[i]),int(actual.r[i]));equal(stage,n,8+i,int(wanted.n[i]),int(actual.n[i]));equal(stage,n,16+i,int(wanted.m[i]),int(actual.m[i]));}for(unsigned i=0;i<4;++i){const std::array<int,4> a{{wanted.x0,wanted.x1,wanted.y0,wanted.y1}},b{{actual.x0,actual.x1,actual.y0,actual.y1}};equal(stage,n,24+i,a[i],b[i]);}checks+=2;if(wanted.a!=actual.a||wanted.b!=actual.b){std::cerr<<stage<<" case="<<n<<" A="<<std::hex<<wanted.a<<"/"<<actual.a<<" B="<<wanted.b<<"/"<<actual.b<<'\n';throw std::runtime_error("full accumulator mismatch");}};
 const auto compareBoundary=[&](const s::Cursor& cursor,const char* stage,unsigned n){compareRegisters(cursor.registers,stage,n);const unsigned depth=cursor.phase==s::Phase::done?0u:cursor.phase==s::Phase::ageRow?2u:1u;TReg5 sc;if(!dsp.readReg(Reg_SC,sc))throw std::runtime_error("SC read");equal(stage,n,30,depth,reg(Reg_SP));equal(stage,n,31,depth,unsigned(sc.var));equal(stage,n,32,0x12345,reg(Reg_LA));equal(stage,n,33,7,reg(Reg_LC));};
 std::mt19937 rng(900090);const auto word=[&](){return int(dsp_lab::sign_extend(rng()&0xffffffu,24));};
 const auto reset=[&](){px.getDMA().setDCR(0,0);wr(Reg_SR,0x300);wr(Reg_SP,0);wr(Reg_SC,0);wr(Reg_LA,0x12345);wr(Reg_LC,7);for(unsigned i=0;i<8;++i){wr(EReg(Reg_M0+i),0xffffff);wr(EReg(Reg_N0+i),0);wr(EReg(Reg_R0+i),0);}wr(Reg_R3,0x71234);setA(0);};
 const auto cleanup=[&](){px.getDMA().setDCR(0,0);dsp.fastForward(0x10000,0x10000);px.getDMA().exec();const auto p=memory.get(MemArea_P,0x18),q=memory.get(MemArea_P,0x19);fixtureCode(0x18,0);fixtureCode(0x19,0);for(unsigned at=0x1e10;at<0x1e60;++at)fixtureCode(at,0);for(unsigned i=0;i<8&&dsp.hasPendingInterrupt(0x18);++i){reset();wr(Reg_SR,0);dsp.setPC(0x1e10);run(0x1e60);}fixtureCode(0x18,p);fixtureCode(0x19,q);if(dsp.hasPendingInterrupt(0x18))throw std::runtime_error("stale DMA");};
 const auto manager=[&](){r::State m;m.configured=true;m.heap={x.data()+heapBase,heapBase,heapWords};m.free.base=0x53983;m.free.end=0x53985;m.free.limit=0x53b03;m.free.total=0x10000;m.free.entries[0]={heapBase+0x10000,0x10000};m.originalR3=0x71234;m.savedR3_53B07=0x75678;m.savedChain53B0D=0x7abcd;return m;};
 const auto install=[&](r::State& m){cleanup();reset();publish(m);for(unsigned at=0x53981;at<=0x53b0d;++at)put(MemArea_X,at,x[at]);for(unsigned i=0;i<4;++i)both(c::Space::x,0x53b09+i,0);both(c::Space::y,0x4d,m.sourceY4D);both(c::Space::y,0x4c,-1);both(c::Space::y,0x16,1);for(unsigned i=0;i<heapWords;++i)both(c::Space::x,heapBase+i,word());for(unsigned at=0x200;at<0xa00;++at){both(c::Space::x,at,word());both(c::Space::y,at,word());}for(unsigned at=0x5fb99;at<=0x5fbaa;++at)both(c::Space::y,at,0);for(unsigned i=0;i<100;++i)both(c::Space::x,0x5ff2c+2*i,0);both(c::Space::y,0x5fbd1,1);both(c::Space::y,0x55247,0x4a000);both(c::Space::x,0x5524a,0);both(c::Space::x,0x55249,0);wr(Reg_R7,0x4a800);snapshot();};
 const auto compareDma=[&](const r::State& m,const char* stage,unsigned n){equal(stage,n,0xffffef,int(m.dma.source),int(px.getDMA().getDSR(0)));equal(stage,n,0xffffee,int(m.dma.destination),int(px.getDMA().getDDR(0)));equal(stage,n,0xffffed,m.dma.counter,int(px.getDMA().getDCO(0)));equal(stage,n,0xffffec,int(m.dma.control&0x7fffffu),int(px.getDMA().getDCR(0)&0x7fffffu));if(m.dma.pendingBlock&&!(px.getDMA().getDCR(0)&0x800000)&&!dsp.hasPendingInterrupt(0x18))throw std::runtime_error("cleared DMA without real pending event");};
 const auto complete=[&](r::State& m,event::Transfer transfer,unsigned n){
  const auto savedPC=unsigned(dsp.getPC().var);dsp.fastForward(0x10000,0x10000);px.getDMA().exec();if(!dsp.hasPendingInterrupt(0x18)||px.getDMA().getDCR(0)&0x800000)throw std::runtime_error("missing genuine event");
  // Idle at a controlled published prefix while the actual pending DMA IRQ
  // enters. No cache-loop instruction is speculatively run by this fixture.
  for(unsigned at=0x1e80;at<0x1ea0;++at)fixtureCode(at,0);dsp.setPC(0x1e80);wr(Reg_SR,reg(Reg_SR)&~0x300u);
  for(unsigned i=0;unsigned(dsp.getPC().var)!=0xdb5&&unsigned(dsp.getPC().var)!=0xdb7;++i){if(i==1000)throw std::runtime_error("IRQ entry timeout");dsp.execInterpreter();}
  event::DmaEvent event;event.token=transfer.token;event.vector=0x18;event.source=px.getDMA().getDSR(0);event.destination=px.getDMA().getDDR(0);event.counter=int(px.getDMA().getDCO(0));event.control=px.getDMA().getDCR(0);event.context={reg(Reg_R6),reg(Reg_M6),accumulator()};
  if(event::completeDma(read,m,transfer,event,*action)!=event::Status::applied)throw std::runtime_error("native IRQ admission");commit(action->writes);m=action->manager;publish(m);
  bool entered=false;for(unsigned i=0;i<1000;++i){const auto before=unsigned(dsp.getPC().var);dsp.execInterpreter();if(before==0xddd){entered=true;break;}if(i==999)throw std::runtime_error("IRQ timeout");}dsp.setPC(savedPC);
  if(!entered)throw std::runtime_error("IRQ missing");compare("IRQ",n,true);compareDma(m,"IRQdma",n);++irqs;
 };
 const auto cpuService=[&](r::State& m,unsigned n){const auto boundary=unsigned(dsp.getPC().var);if(event::serviceCompleted(read,m,*action)!=event::Status::applied)throw std::runtime_error("native CPU admission");commit(action->writes);m=action->manager;publish(m);fixtureCode(0x1e10,0x0bf080);fixtureCode(0x1e11,0x53c24);dsp.setPC(0x1e10);run(0x1e12);dsp.setPC(boundary);compare("CPU",n,true);++cpuServices;};
 if(!partial)for(unsigned n=0;n<1024;++n){auto m=manager();install(m);const unsigned distance=std::array<unsigned,8>{{0,7,8,3576,3583,3584,3592,8191}}[n%8];both(c::Space::x,0x55249,n%4==0?0x700001:n%4==1?-1:0);wr(Reg_R7,0x4a800+distance);both(c::Space::y,0x5fba9,0);both(c::Space::y,0x5fba8,word());auto cursor=*s::begin(regs(),0x300);cursor.phase=n%2?s::Phase::entryBudget:s::Phase::frameBudget;
  if(nativeStep(m,cursor)!=s::Status::applied)throw std::runtime_error("budget admission");commit(result->plan.writes);m=result->plan.manager;publish(m);start(n%2?0x5fbac:0x5fbbd);if(n%2)run(0x1e02);else run(result->cursor.phase==s::Phase::frame?0x5fca2:0x5fbc2);compare("budget",n,false);compareBoundary(result->cursor,"budgetRegisters",n);++budgetCases;
 }
 if(!partial)for(unsigned n=0;n<32;++n){auto m=manager();m.sourceY4D=word();install(m);for(unsigned i=0;i<8;++i){const unsigned at=heapBase+4096*i;both(c::Space::x,0x5ff2c+2*i,int(at));both(c::Space::x,at,2);both(c::Space::x,at+1,4096);}both(c::Space::y,0x5fba9,0);
  auto cursor=*s::begin(regs(),0x300);start(0x5fbab);unsigned steps=0;std::optional<event::Transfer> transfer;
  while(cursor.phase!=s::Phase::done){if(++steps>200)throw std::runtime_error("age steps");const auto before=cursor;const auto old=m;
   if(nativeStep(m,cursor)!=s::Status::applied)throw std::runtime_error("age native");commit(result->plan.writes);m=result->plan.manager;publish(m);cursor=result->cursor;
   if(before.phase==s::Phase::ageBegin)run(0x5fbde);
   else if(before.phase==s::Phase::ageRow){dsp.execInterpreter();run(cursor.phase==s::Phase::entryBudget?0x5fbac:0x5fbde);++ageRows;}
   else if(before.phase==s::Phase::entryBudget)run(0x1e02);
   else throw std::runtime_error("unexpected age phase");
   const auto issued=event::issued(old,m);if(issued)transfer=issued;compare("age",n,issued.has_value());compareBoundary(cursor,"ageRegisters",n);
   if(before.phase==s::Phase::ageRow&&unsigned(before.registers.a/0x1000000)<0x5ff2c+14&&((unsigned(before.registers.a/0x1000000)-0x5ff2c)/2)%(1+n%2)==n%2){
    while(m.dma.token()){if(!transfer)throw std::runtime_error("lost transfer");const auto previous=m;complete(m,*transfer,n);transfer=event::issued(previous,m);}compare("ageInterleave",n,true);
   }
  }
  setA(dsp_lab::sign_extend((std::uint64_t(rng())<<24)^rng(),56));wr(Reg_R6,rng()&0xffffff);wr(Reg_M6,std::array<unsigned,5>{{0xffffff,0,63,255,8191}}[n%5]);m.sourceY4D=word();both(c::Space::y,0x4d,m.sourceY4D);
  while(m.dma.token()){if(!transfer)throw std::runtime_error("last transfer");const auto previous=m;complete(m,*transfer,n);transfer=event::issued(previous,m);}cpuService(m,n);compare("ageDone",n,true);
 }

 const auto advanceOriginal=[&](const s::Cursor& before,const s::Cursor& cursor,unsigned& sourceFrames,unsigned& invocationFrames){
    switch(before.phase){
    case s::Phase::ageBegin:run(cursor.phase==s::Phase::ageRow?0x5fbde:0x5fbac);break;
    case s::Phase::ageRow:dsp.execInterpreter();run(cursor.phase==s::Phase::entryBudget?0x5fbac:0x5fbde);++ageRows;break;
    case s::Phase::entryBudget:run(cursor.phase==s::Phase::done?0x1e02:cursor.phase==s::Phase::selectPending?0x5fc2a:0x5fbb8);break;
    case s::Phase::selectPending:run(cursor.phase==s::Phase::done?0x1e02:0x5fc4b);break;
    case s::Phase::savePending:run(0x5fc4d);break;
    case s::Phase::decode:run(0x5fc4f);break;
    case s::Phase::metadata:run(cursor.phase==s::Phase::restoreFailure?0x5fbc5:0x5fbbd);break;
    case s::Phase::frameBudget:run(cursor.phase==s::Phase::frame?0x5fca2:0x5fbc2);break;
    case s::Phase::frame:run(cursor.phase==s::Phase::frameBudget?0x5fca1:0x5fd06);++frames;++sourceFrames;++invocationFrames;break;
    case s::Phase::saveResume:run(0x5fca2);break;
    case s::Phase::restorePause:run(0x1e02);++pauses;break;
    case s::Phase::restoreFinish:run(0x5fd08);break;
    case s::Phase::restoreFailure:run(0x5fbc7);break;
    case s::Phase::releaseFailedSpectrum:run(0x1e02);break;
    case s::Phase::releaseSpectrum:run(0x5fd09);break;
    case s::Phase::clearActive:run(0x5fc2a);break;
    case s::Phase::done:throw std::runtime_error("unreachable phase");
    }
 };
 if(partial){
    namespace wave=virion::ti2::canonical_wave;
    // The entry-clock arm uses an actual wider spectrum. The quiet prelude
    // is long enough that the initial deadline falls inside its first DO.
    const unsigned id=entryClock?9u:1u;
    const unsigned sourceRow=0x5ff2b+2*id;
    constexpr unsigned count=64;
    constexpr unsigned phase=0x1000,audio=0x1800;
    constexpr unsigned args=0x71010,parameters=0x71100,returnPc=0x1ff00;
    using Audio=std::array<std::array<int,count>,3>;
    auto journal=std::make_unique<wave::Journal>();
    const auto require=[](bool condition,const char* text){if(!condition)throw std::runtime_error(text);};
#if DSP56300_DEBUGGER
    namespace timing=virion::ti2::canonical_cache_frame_timing;
    auto spectrumPlan=std::make_unique<c::fft::Plan>();
    auto quietSpectrum=std::make_unique<c::fft::Plan>();
    timing::SpectrumLoop spectrumContinuation;
    timing::BridgeResult spectrumArrival;
    const auto planSpectrumArrival=[&](){
        const unsigned status=reg(Reg_SR)&~0x300u;
        const timing::Caller entry{s::frameRegisters(regs()),status,timing::Phase::entry,true};
        timing::SpectrumLoop prior;
        // This real service call owns one original return stack frame.
        require(reg(Reg_SP)==1,"entry clock requires the real cache caller stack");
        prior.stack.size=1;
        prior.stack.top[0]=reg(Reg_SSH);
        prior.loop={reg(Reg_LA),reg(Reg_LC),{}};
        prior.status=status;
        require(spectrumPlan->writes.stage(0x123,7),"entry prefix rollback fixture");
        for(const auto blocked:std::array<timing::BridgeInterval,3>{{
            {230,true,false},{231,false,false},{231,true,true}}}){
            const auto result=timing::stepToSpectrumPrelude(entry,prior,read,blocked,scratch->transform,
                                                             *spectrumPlan,spectrumContinuation);
            require(result.status==timing::BridgeStatus::eventBoundary&&spectrumPlan->writes.size()==1&&
                    spectrumPlan->writes.at(0)->address==0x123&&spectrumPlan->writes.at(0)->value==7&&
                    !spectrumContinuation.stack.size,"blocked spectrum prelude changed output");
        }
        spectrumArrival=timing::stepToSpectrumPrelude(entry,prior,read,{231,true,false},scratch->transform,
                                                      *spectrumPlan,spectrumContinuation);
        require(bool(spectrumArrival),"native spectrum deadline was not admitted");
        c::fft::FrameResult quiet;
        require(c::fft::prepareFirstBand(read,entry.registers,entry.arithmeticMode,scratch->transform,*quietSpectrum,quiet)==c::Status::applied,
                "unchanged quiet spectrum construction could not be prepared");
    };
    const auto clockedFrame=[&](s::Cursor& cursor,unsigned definition,unsigned frameEnd){
        namespace board=virion::ti2::canonical_audio_peripherals;
        constexpr unsigned pctl=0xb40081,externalHz=12288000,rate=144000;
        constexpr unsigned xTccr=0x040200,xTcr=0x800001;
        const unsigned payloadBegin=definition+45;
        const unsigned allocationEnd=definition+unsigned(x[definition+1]);
        // Start the clock at a real published band edge reached from the
        // original call. A counted DO can retire more than one instruction.
        require(dsp.getPC().var==0x5fca2&&frameEnd<allocationEnd,"active cache FFT entry");
        unsigned visits=0;
        while(!entryClock&&unsigned(get(MemArea_Y,0x5fba1))==payloadBegin){
            require(++visits<=10000&&dsp.getPC().var!=0x5fca1&&dsp.getPC().var!=0x5fd06,
                    "original FFT did not reach a published band edge");
            dsp.execInterpreter();
        }
        const unsigned written=unsigned(get(MemArea_Y,0x5fba1));
        const unsigned clockStartPC=unsigned(dsp.getPC().var);
        require((entryClock?written==payloadBegin:written>payloadBegin&&written<frameEnd)&&!dsp.hasPendingInterrupts(),
                "clock restart requires the declared frame frontier and an empty IRQ history");

        board::State<> native;
        board::Input input;
        input.serialInput.dma.prepared=true;
        input.serialInput.output={{{true,true},{true,true}}};
        input.digitalOutput={true,true};
        for(unsigned channel=0;channel<input.serialInput.dma.control.size();++channel){
            const auto control=px.getDMA().getDCR(channel);
            require(!(control&0x800000u),"FFT timing fixture requires inactive resource DMA");
            input.serialInput.dma.control[channel]=c::rc::pointer(control);
        }
        require(native.ports[0].prepareActualReset(board::port::Bank::x,false,true,true)==board::port::Status::applied&&
                native.ports[1].prepareActualReset(board::port::Bank::y,false,true,true)==board::port::Status::applied&&
                native.dax.prepareActualConstruction()==board::digital::Status::applied,"native clock component setup");
        auto& originalClock=px.getEsaiClock();
        auto& originalX=px.getEsai();
        unsigned txFrames=0;
        originalX.setReadRxCallback({});
        originalX.setWriteTxCallback([&](auto& index,const auto&){++txFrames;++index;});
        originalClock.setClockSource(EsaiClock::ClockSource::Cycles);
        originalClock.setExternalClockFrequency(externalHz);
        originalClock.setPCTL(pctl);
        originalClock.setSamplerate(rate);
        originalClock.setEsaiDivider(&originalX,2);
        originalClock.setEsaiDivider(&py.getEsai(),0);
        originalX.writeTransmitClockControlRegister(xTccr);
        originalX.writeTransmitControlRegister(xTcr);
        require(native.ports[0].writeTCCR(xTccr)==board::port::Status::applied&&
                native.ports[0].writeTCR(c::rc::pointer(xTcr),false,input.serialInput.dma,
                                         input.serialInput.output[0]).status==board::port::Status::applied,
                "native transmitter configuration");
        originalClock.setEnabled(true);
        const unsigned oldSr=reg(Reg_SR);
        wr(Reg_SR,oldSr&~0x300u);
        const auto counters=[&](){return board::clock::Counters{dsp.getInstructionCounter(),dsp.getCycles(),true,false};};
        const auto initial=counters();
        board::clock::Snapshot config;
        config.source=board::clock::Source::cycles;config.externalHz=externalHz;config.pctl=pctl;config.samplerate=rate;
        config.speedPercent=100;config.interfaceCount=2;config.interfaces[0].transmit=true;config.interfaces[0].tx.divider=2;
        config.enabled=config.prepared=config.phaseKnown=config.ratioKnown=true;config.instructionsPerCycle=32768;
        const auto context=[&](const auto& now,unsigned sr){
            return board::irq::Context{now.instructions,{sr&0x326c00u,(sr>>8)&3u,board::irq::Processing::ordinary,false},true,true};
        };
        require(native.serialClock.prepareActualRestart(config,initial)==board::clock::Status::ready&&
                native.interrupts.prepareActual(context(initial,reg(Reg_SR)),nullptr,0,true)==board::irq::Status::ready,
                "native FFT timing clock restart");
        const unsigned period=native.serialClock.snapshot().period;
        require(period==462&&period==originalClock.getCyclesPerSample(),"original 48 kHz period check");
        const auto firstDue=initial.instructions+period/2;
        px.resetDelayCycles(initial.instructions,period/2);

        ActiveCacheObserver observer(dsp,definition,written,frameEnd,allocationEnd);
        observer.deadline=&px;
        if(entryClock){observer.spectrumExpected=quietSpectrum.get();observer.spectrumOpen=true;}
        using Writes=dsp_lab::runtime::FixedWriteJournal<int,unsigned,32>;
        Writes irqWrites;
        board::dispatch::Result irq;
        s::Registers irqRegisters;
        unsigned preludes=0,events=0,nativeFrames=0,error=0;
        std::uint64_t eventAt=0,eligibleAt=0,admittedAt=0,admittedCycles=0;
        struct SpectrumBoundary {
            unsigned pc=0,status=0,la=0,lc=0,ssh=0,ssl=0,sp=0,sc=0,r7=0,output=0;
            std::uint64_t instructions=0,cycles=0,nextDue=0;
            std::array<std::uint64_t,8> stack{};
            s::Registers registers;
            unsigned stores=0,radixStores=0,tailStores=0,branchStores=0;
        } first,second,transform,transformPrelude,workWordPrelude,copyPrelude,copyDone,radixPrelude,radixDone,transformReturn,firstPublished;
        std::array<SpectrumBoundary,64> radixDeadlines{};
        unsigned radixDeadlineCount=0;
        unsigned transformStopPC=0;
        std::array<unsigned,0x58> transformCosts{};
        unsigned transformObservations=0;
        bool transformTraceDone=false;
        std::array<unsigned,26> publicationCosts{};
        std::array<unsigned,0x1d> branchVisits{},branchCosts{};
        unsigned branchPreludes=0;
        std::array<SpectrumBoundary,7> nextBandEdges{};
        auto& nextCall=nextBandEdges[1];
        auto& nextTransformPrelude=nextBandEdges[6];
        SpectrumBoundary nextTransform;
        bool nextTransformRequest=false;
        struct NextBandEdge {
            timing::TransformCopyCursor cursor;
            std::uint64_t instructions=0,cycles=0;
            std::size_t stores=0;
        };
        std::array<NextBandEdge,7> nativeBandEdges{};
        unsigned nativeBandCount=0;
        NextBandJournal nextBandWrites;
        struct BandTailSegment {
            timing::TwiddleCursor cursor;
            std::uint64_t instructions=0,cycles=0;
            std::size_t stores=0;
            SpectrumBoundary original;
        };
        std::array<BandTailSegment,96> secondBandSegments{},thirdBandSegments{};
        unsigned secondBandCount=0,secondBandObserved=0,secondBandPreludes=0;
        SpectrumBoundary secondRadixDone,secondTransformReturn,secondPublished;
        std::array<SpectrumBoundary,6> thirdBandEdges{};
        auto& thirdFirstPrelude=thirdBandEdges.back();
        std::array<NextBandEdge,6> nativeThirdBandEdges{};
        unsigned nativeThirdBandCount=0;
        unsigned thirdBandCount=0,thirdBandObserved=0,thirdBandPreludes=0;
        SpectrumBoundary thirdRadixDone,thirdTransformReturn,thirdPublished,nextBandDecision,nextBandTarget;
        std::array<BandTailSegment,128> sameGeometrySegments{};
        NextBandEdge sameGeometryStart;
        unsigned sameGeometryCount=0,sameGeometryObserved=0,sameGeometryPreludes=0,sameGeometryBands=0;
        SpectrumBoundary geometryStop,geometryDecision,geometryTarget,distinctFirstPrelude;
        std::array<c::Word,3> distinctDescriptor{};
        bool distinctRequest=false;
        std::array<c::Word,3> afterThirdDescriptor{};
        struct SpectrumSegment {
            std::unique_ptr<c::fft::Plan> plan;
            timing::SpectrumLoop loop;
            timing::BridgeResult timing;
        } toClear,toTransform,toTransformPrelude;
        unsigned transformSavedStatus=0;
        timing::TransformEntry nativeTransformEntry;
        timing::TransformWorkWords workWords;
        timing::BridgeResult workWordTiming;
        timing::TransformCopySpan copyFirst,copyTail,quietCopy;
        timing::BridgeResult firstCopyTiming,tailCopyTiming,quietCopyTiming;
        unsigned copyStoresAtPrelude=0;
        std::unique_ptr<c::fft::Plan> firstRadix;
        timing::TransformEntry radixContinuation;
        timing::BridgeResult radixTiming;
        struct RadixSegment {
            timing::TransformCopyCursor cursor;
            timing::BridgeResult timing;
            unsigned stores=0;
        };
        std::array<RadixSegment,65> radixPlans{};
        std::unique_ptr<c::fft::Plan> radixPlan;
        std::array<c::Word,128> radixX{},radixY{};
        std::array<c::Word,128> twiddleOutput{};
        struct TailSegment {
            SpectrumBoundary start,end;
            timing::TwiddleCursor cursor;
            timing::BridgeResult timing;
            unsigned stores=0;
        };
        std::array<TailSegment,64> tailPlans{};
        unsigned tailCount=0;
        bool twiddleReturned=false,bandPublished=false;
        const auto& fullFrameWrites=result->plan.writes;
        const auto physical=[&](c::Space space,unsigned address)->std::optional<int>{
            if(address>=x.size())return {};
            return get(space==c::Space::y?MemArea_Y:MemArea_X,address);
        };
        const auto radixRead=[&](c::Space space,unsigned address)->std::optional<int>{
            if(address>=0x200&&address<0x280)return (space==c::Space::x?radixX:radixY)[address-0x200];
            return physical(space,address);
        };
        const auto publishRadix=[&](const auto& writes){
            for(unsigned i=0;i<writes.size();++i){
                const auto* word=writes.at(i);
                const auto address=word->address&0xffffffu;
                if(address<0x200||address>=0x280)throw std::runtime_error("radix low window");
                (word->address&0x1000000u?radixY:radixX)[address-0x200]=word->value;
            }
        };
        const auto capture=[&](SpectrumBoundary& target,const auto& now,unsigned currentSR){
            TReg5 sc;dsp.readReg(Reg_SC,sc);
            target.pc=unsigned(dsp.getPC().var);target.status=currentSR;target.la=reg(Reg_LA);target.lc=reg(Reg_LC);
            target.ssh=reg(Reg_SSH);target.ssl=reg(Reg_SSL);target.sp=reg(Reg_SP);target.sc=unsigned(sc.var);
            target.r7=reg(Reg_R7);target.output=unsigned(get(MemArea_Y,0x5fba1));
            target.instructions=now.instructions;target.cycles=now.cycles;target.stores=observer.spectrumStores;
            target.radixStores=observer.radixStores;
            target.tailStores=observer.tailStores;
            target.branchStores=observer.bandBranchStores;
            target.registers=regs();
            if(target.sp<=target.stack.size()){
                for(unsigned i=0;i<target.sp;++i)
                    target.stack[i]=std::uint64_t(dsp.regs().ss[target.sp-i].var)&0xffffffffffffULL;
            }
        };
        const auto nextBandRead=[&](c::Space space,unsigned address)->std::optional<int>{
            if(const auto word=nextBandWrites.latest(c::key(space,address)))return *word;
            if(space==c::Space::x&&address>=0x600&&address<0x680)return twiddleOutput[address-0x600];
            return radixRead(space,address);
        };
        const auto publishNextBandWrites=[&](const auto& writes){
            for(unsigned i=0;i<writes.size();++i){
                const auto* live=writes.at(i);
                const auto* quiet=fullFrameWrites.at(observer.bandBranchOffset+nextBandWrites.size());
                if(!quiet||quiet->address!=live->address||quiet->value!=live->value||
                   !nextBandWrites.stage(live->address,live->value)){
                    std::cerr<<"next-band store mismatch at "<<std::hex<<live->address
                             <<" expected "<<(quiet?quiet->address:0)<<std::dec
                             <<" offset "<<nextBandWrites.size()<<'\n';
                    return false;
                }
            }
            return true;
        };
        const auto keepNextBand=[&](const timing::TransformCopyCursor& candidate,const timing::BridgeResult& span,
                                    const auto& writes){
            if(!span||nativeBandCount>=nativeBandEdges.size()){
                std::cerr<<"next-band advance declined stage="<<nativeBandCount
                         <<" code="<<unsigned(span.status)<<'\n';
                return false;
            }
            if(!publishNextBandWrites(writes))return false;
            const auto instructions=nativeBandCount?nativeBandEdges[nativeBandCount-1].instructions:0;
            const auto cycles=nativeBandCount?nativeBandEdges[nativeBandCount-1].cycles:0;
            nativeBandEdges[nativeBandCount++]={candidate,instructions+span.instructions,cycles+span.cycles,nextBandWrites.size()};
            return true;
        };
        const auto planNextBandClear=[&](const timing::TransformCopyCursor& incoming,std::uint64_t available){
            timing::TransformCopyCursor candidate;
            if(!nativeBandCount){
                const auto missing=[&](c::Space space,unsigned address)->std::optional<int>{
                    return space==c::Space::x&&address==incoming.transform.registers.r[3]?std::nullopt:nextBandRead(space,address);
                };
                const auto size=radixPlan->writes.size();
                candidate.pc=0x1e02;
                if(!radixPlan->writes.stage(0x123,7)||
                   timing::advanceBandPreparation(incoming,nextBandRead,false,{available,true,false},
                        scratch->transform,*radixPlan,candidate).status!=timing::BridgeStatus::eventBoundary||
                   timing::advanceBandPreparation(incoming,nextBandRead,true,{available,true,true},
                        scratch->transform,*radixPlan,candidate).status!=timing::BridgeStatus::eventBoundary||
                   timing::advanceBandPreparation(incoming,missing,true,{available,true,false},
                        scratch->transform,*radixPlan,candidate).status!=timing::BridgeStatus::body||
                   candidate.pc!=0x1e02||radixPlan->writes.size()!=size+1||radixPlan->writes.at(size)->value!=7)return false;
            }
            const auto span=timing::advanceBandPreparation(incoming,nextBandRead,true,{available,true,false},
                scratch->transform,*radixPlan,candidate);
            return span.instructions==available&&keepNextBand(candidate,span,radixPlan->writes);
        };
        const auto planThroughRadix=[&](const timing::TransformCopyCursor& incoming,std::uint64_t available,
                                        unsigned stop,const auto& keep){
            const auto append=[&](const auto& cursor,const auto& span,const auto& writes){
                if(!span||span.instructions>available||!keep(cursor,span,writes))return false;
                available-=span.instructions;
                return true;
            };
            timing::TransformCopyCursor candidate;
            auto span=timing::advanceBandPreparation(incoming,nextBandRead,true,{available,true,false},
                scratch->transform,*radixPlan,candidate);
            if(candidate.pc!=0x5fccc||!append(candidate,span,radixPlan->writes))return false;
            const auto call=candidate.transform;
            const timing::Caller caller{call.registers,call.context.status,timing::Phase::firstTransform,true};
            if(caller.registers.y1!=6)return false;
            const auto empty=NextBandJournal{};
            span=timing::enterTransformForPrelude(caller,call.context,nextBandRead,{available,true,false},candidate.transform);
            candidate.pc=span.continuation;
            if(!append(candidate,span,empty))return false;

            timing::TransformWorkWords setup;
            span=timing::publishTransformWorkWords(candidate.transform,nextBandRead,true,{available,true,false},setup);
            candidate={setup.cursor,span.continuation};
            if(!append(candidate,span,setup.writes))return false;

            timing::TransformCopySpan copy;
            span=timing::advanceTransformCopy(candidate,nextBandRead,true,{available,true,false},copy);
            if(!append(copy.cursor,span,copy.writes))return false;

            const auto rejected=timing::beginFirstRadix(copy.cursor,nextBandRead,true,{2,true,false},scratch->transform,candidate);
            if(rejected.status!=timing::BridgeStatus::eventBoundary||candidate.pc!=0x5fd25)return false;
            span=timing::beginFirstRadix(copy.cursor,nextBandRead,true,{available,true,false},scratch->transform,candidate);
            if(!append(candidate,span,empty))return false;

            timing::TransformCopyCursor radix;
            span=timing::advanceFirstRadix(candidate,nextBandRead,true,{available,true,false},scratch->transform,*radixPlan,radix);
            return append(radix,span,radixPlan->writes)&&!available&&radix.pc==stop;
        };
        const auto keepThirdBand=[&](const timing::TransformCopyCursor& candidate,const timing::BridgeResult& span,
                                     const auto& writes){
            if(nativeThirdBandCount>=nativeThirdBandEdges.size()||!publishNextBandWrites(writes))return false;
            const auto instructions=nativeThirdBandCount?nativeThirdBandEdges[nativeThirdBandCount-1].instructions:0;
            const auto cycles=nativeThirdBandCount?nativeThirdBandEdges[nativeThirdBandCount-1].cycles:0;
            nativeThirdBandEdges[nativeThirdBandCount++]={candidate,instructions+span.instructions,cycles+span.cycles,nextBandWrites.size()};
            return true;
        };
        const auto planBandTail=[&](auto& segments,unsigned& count,const NextBandEdge& first,std::uint64_t available,
                                    bool enterBand=false){
            auto incoming=count?segments[count-1].cursor:timing::TwiddleCursor{first.cursor};
            auto instructions=count?segments[count-1].instructions:first.instructions;
            auto cycles=count?segments[count-1].cycles:first.cycles;
            while(available&&(enterBand||incoming.body.pc!=0x5fce9)){
                enterBand=false;
                if(count==segments.size())return false;
                timing::TwiddleCursor candidate=incoming;
                timing::BridgeResult span;
                const timing::BridgeInterval interval{available,true,false};
                const auto pc=incoming.body.pc;
                const auto advance=[&](const auto& writes){
                    if(!span||!span.instructions||span.instructions>available){
                        const auto& state=incoming.body.transform.context;
                        std::cerr<<"continued band declined pc="<<std::hex<<pc<<" sr="<<state.status
                                 <<" la="<<state.loop.address<<std::dec<<" lc="<<state.loop.count
                                 <<" requested="<<available<<" code="<<unsigned(span.status)<<'\n';
                        return false;
                    }
                    if(!publishNextBandWrites(writes))return false;
                    instructions+=span.instructions;
                    cycles+=span.cycles;
                    segments[count++]={candidate,instructions,cycles,nextBandWrites.size(),{}};
                    available-=span.instructions;
                    incoming=candidate;
                    return true;
                };
                if(pc>=0x5fce9&&pc<=0x5fcfd){
                    span=timing::advanceBandPreparation(incoming.body,nextBandRead,true,interval,
                        scratch->transform,*radixPlan,candidate.body);
                }else if(pc==0x5fccc){
                    const auto& call=incoming.body.transform;
                    const timing::Caller caller{call.registers,call.context.status,timing::Phase::firstTransform,true};
                    span=timing::enterTransformForPrelude(caller,call.context,nextBandRead,interval,candidate.body.transform);
                    candidate.body.pc=span.continuation;
                    if(!advance(timing::TransformWorkWords{}.writes))return false;
                    continue;
                }else if(pc==0x5fd10){
                    timing::TransformWorkWords setup;
                    span=timing::publishTransformWorkWords(incoming.body.transform,nextBandRead,true,interval,setup);
                    candidate.body={setup.cursor,span.continuation};
                    if(!advance(setup.writes))return false;
                    continue;
                }else if(pc>=0x5fd25&&pc<0x5fd36){
                    timing::TransformCopySpan copy;
                    span=timing::advanceTransformCopy(incoming.body,nextBandRead,true,interval,copy);
                    candidate.body=copy.cursor;
                    if(!advance(copy.writes))return false;
                    continue;
                }else if(pc==0x5fd36){
                    span=timing::beginFirstRadix(incoming.body,nextBandRead,true,interval,scratch->transform,candidate.body);
                    if(!advance(timing::TransformWorkWords{}.writes))return false;
                    continue;
                }else if(pc>=0x5fd3a&&pc<=0x5fd56){
                    span=timing::advanceFirstRadix(incoming.body,nextBandRead,true,interval,
                        scratch->transform,*radixPlan,candidate.body);
                }else if(pc>=0x5fd57){
                    span=timing::advanceTwiddle(incoming,nextBandRead,true,interval,
                        scratch->transform,*radixPlan,candidate);
                }else{
                    span=timing::advanceBandPublication(incoming.body,nextBandRead,true,interval,
                        scratch->transform,*radixPlan,candidate.body);
                }
                if(!advance(radixPlan->writes))return false;
            }
            return true;
        };
        const auto captureBandTail=[&](auto& segments,unsigned count,unsigned& observed,const auto& now,unsigned status){
            if(observed&&segments[observed-1].original.instructions==now.instructions)return;
            if(observed>=count){error=53;return;}
            capture(segments[observed++].original,now,status);
        };
        const auto beginSameGeometry=[&](const SpectrumBoundary& publication){
            const auto& previous=sameGeometryCount?sameGeometrySegments[sameGeometryCount-1].cursor.body:sameGeometryStart.cursor;
            const auto descriptor=previous.transform.registers.r[3];
            if(previous.pc!=0x5fce9||descriptor!=publication.registers.r[3])return false;
            std::array<c::Word,3> words{};
            for(unsigned i=0;i<words.size();++i){
                const auto raw=nextBandRead(c::Space::x,descriptor+i);
                if(!raw||*raw!=get(MemArea_X,descriptor+i))return false;
                words[i]=*raw;
            }
            if(words[0]!=6){
                geometryStop=publication;
                geometryStop.nextDue=px.getTargetClock();
                distinctDescriptor=words;
                observer.bandBranchOpen=false;
                return true;
            }
            const auto due=px.getTargetClock();
            return due>publication.instructions&&!native.interrupts.pendingCount()&&!dsp.hasPendingInterrupts()&&
                planBandTail(sameGeometrySegments,sameGeometryCount,sameGeometryStart,due-publication.instructions,true);
        };
        const auto finishTail=[&](const auto& now,unsigned status){
            if(!observer.tailOpen)return;
            observer.tailOpen=false;
            capture(tailPlans[tailCount-1].end,now,status);
        };
        const auto planTail=[&](const auto& now,unsigned status,std::uint64_t available,bool resumed=false){
            if(error)return;
            if(tailCount==tailPlans.size()||observer.tailOpen){error=42;return;}
            auto& segment=tailPlans[tailCount];
            capture(segment.start,now,status);
            auto incoming=tailCount?tailPlans[tailCount-1].cursor:
                timing::TwiddleCursor{radixPlans[radixDeadlineCount].cursor};
            if(resumed){
                incoming.body.transform.registers=s::frameRegisters(irqRegisters);
                incoming.body.transform.context.status=irq.handler.returnedStatus;
            }
            const auto twiddleRead=[&](c::Space space,unsigned address)->std::optional<int>{
                if(space==c::Space::x&&address>=0x600&&address<0x680)return twiddleOutput[address-0x600];
                return radixRead(space,address);
            };
            const auto advance=[&](const auto& readTail,bool admitted,const timing::BridgeInterval& interval){
                if(twiddleReturned)
                    return timing::advanceBandPublication(incoming.body,readTail,admitted,interval,
                        scratch->transform,*radixPlan,segment.cursor.body);
                return timing::advanceTwiddle(incoming,readTail,admitted,interval,
                    scratch->transform,*radixPlan,segment.cursor);
            };
            if(!tailCount||incoming.body.pc==0x5fcce){
                const auto missing=[&](c::Space space,unsigned address)->std::optional<int>{
                    return space==c::Space::x&&address==0x202?std::nullopt:twiddleRead(space,address);
                };
                const auto rejected=timing::BridgeStatus::eventBoundary;
                const auto size=radixPlan->writes.size();
                segment.cursor.body.pc=0x1e02;
                if(!radixPlan->writes.stage(0x123,7)||
                   advance(twiddleRead,false,{available,true,false}).status!=rejected||
                   advance(twiddleRead,true,{available,false,false}).status!=rejected||
                   advance(twiddleRead,true,{available,true,true}).status!=rejected||
                   advance(twiddleRead,true,{0,true,false}).status!=rejected||
                   advance(missing,true,{available,true,false}).status!=timing::BridgeStatus::body||
                   radixPlan->writes.size()!=size+1||radixPlan->writes.at(size)->value!=7||
                   segment.cursor.body.pc!=0x1e02){error=50;return;}
            }
            segment.timing=advance(twiddleRead,true,{available,true,false});
            if(!segment.timing){
                std::cerr<<"FFT tail rejected pc="<<std::hex<<incoming.body.pc<<" SR="<<incoming.body.transform.context.status
                         <<" LA="<<incoming.body.transform.context.loop.address<<std::dec
                         <<" LC="<<incoming.body.transform.context.loop.count<<" depth="<<incoming.depth
                         <<" code="<<unsigned(segment.timing.status)<<'\n';
                error=43;return;
            }
            segment.stores=radixPlan->writes.size();
            for(unsigned i=0;i<segment.stores;++i){
                const auto* live=radixPlan->writes.at(i);
                const auto* quiet=fullFrameWrites.at(transform.stores+workWords.writes.size()+observer.copyStores+
                                                      observer.radixStores+observer.tailStores+i);
                if(!quiet||live->address!=quiet->address||live->value!=quiet->value){
                    std::cerr<<"FFT tail journal mismatch pc="<<std::hex<<incoming.body.pc<<" address="<<live->address
                             <<" quiet_address="<<(quiet?quiet->address:0)<<" actual="<<live->value
                             <<" expected="<<(quiet?quiet->value:0)<<std::dec<<" store="<<observer.tailStores+i<<'\n';
                    error=44;return;
                }
                const auto address=live->address&0xffffffu;
                if(twiddleReturned){
                    if(live->address!=c::key(c::Space::y,0x5fba1)&&
                       (live->address<payloadBegin||live->address>=payloadBegin+129)){error=45;return;}
                }else if(live->address>=0x600&&live->address<0x680)twiddleOutput[address-0x600]=live->value;
                else{
                    if(address<0x200||address>=0x280){error=45;return;}
                    (live->address&0x1000000u?radixY:radixX)[address-0x200]=live->value;
                }
            }
            ++tailCount;
            observer.tailExpected=radixPlan.get();
            observer.tailStoreOffset=observer.tailStores;
            observer.tailOpen=true;
        };
        if(entryClock){
            toClear.plan=std::make_unique<c::fft::Plan>();
            toTransform.plan=std::make_unique<c::fft::Plan>();
            toTransformPrelude.plan=std::make_unique<c::fft::Plan>();
            firstRadix=std::make_unique<c::fft::Plan>();
            radixPlan=std::make_unique<c::fft::Plan>();
            observer.onRadixDone=[&](){
                if(radixDone.pc)return;
                observer.radixOpen=false;
                capture(radixDone,counters(),reg(Reg_SR));
                for(unsigned i=0;i<twiddleOutput.size();++i)twiddleOutput[i]=get(MemArea_X,0x600+i);
                const auto now=counters();
                const auto due=px.getTargetClock();
                if(due<=now.instructions){error=46;return;}
                planTail(now,reg(Reg_SR),due-now.instructions);
            };
            observer.onTransformReturn=[&](){
                if(!radixDone.pc||twiddleReturned)return;
                const auto now=counters();
                const auto status=reg(Reg_SR);
                finishTail(now,status);
                capture(transformReturn,now,status);
                twiddleReturned=true;
                const auto due=px.getTargetClock();
                if(due<=now.instructions){error=49;return;}
                planTail(now,status,due-now.instructions);
            };
            observer.onFirstPublished=[&](){
                if(!twiddleReturned||bandPublished)return;
                const auto now=counters();
                const auto status=reg(Reg_SR);
                finishTail(now,status);
                capture(firstPublished,now,status);
                bandPublished=true;
                const auto descriptor=reg(Reg_R3);
                std::cout<<"next_band_descriptor at="<<std::hex<<descriptor<<std::dec
                         <<" exponent="<<get(MemArea_X,descriptor)<<" skip="<<get(MemArea_X,descriptor+1)
                         <<" clear="<<get(MemArea_X,descriptor+2)<<'\n';
                observer.bandFrameExpected=&fullFrameWrites;
                observer.nextBandExpected=&nextBandWrites;
                observer.bandBranchOffset=transform.stores+workWords.writes.size()+observer.copyStores+
                    observer.radixStores+observer.tailStores;
                observer.bandBranchOpen=true;
                const auto due=px.getTargetClock();
                const auto available=due>now.instructions?due-now.instructions:0;
                if(!planNextBandClear(tailPlans[tailCount-1].cursor.body,available))error=51;
                std::cout<<"publication_costs";
                for(unsigned i=0;i<publicationCosts.size();++i)if(publicationCosts[i])
                    std::cout<<' '<<std::hex<<(0x5fcce + i)<<':'<<std::dec<<publicationCosts[i];
                std::cout<<'\n';
            };
            observer.onPublicationExec=[&](unsigned pc){
                if(!bandPublished)publicationCosts[pc-0x5fcce]=unsigned(dsp.getOpcodeCycles(pc));
            };
            observer.onBandBranchExec=[&](unsigned pc){
                if(!bandPublished||error)return;
                if(thirdPublished.pc){
                    if(pc==0x5fcec&&!nextBandDecision.pc)capture(nextBandDecision,counters(),reg(Reg_SR));
                    else if(nextBandDecision.pc&&!nextBandTarget.pc)capture(nextBandTarget,counters(),reg(Reg_SR));
                    const auto now=counters();
                    const auto status=reg(Reg_SR);
                    if(geometryStop.pc){
                        if(pc==0x5fcec&&!geometryDecision.pc)capture(geometryDecision,now,status);
                        else if(geometryDecision.pc&&!geometryTarget.pc)capture(geometryTarget,now,status);
                        return;
                    }
                    if(sameGeometryObserved<sameGeometryCount&&
                       now.instructions-thirdPublished.instructions>=sameGeometrySegments[sameGeometryObserved].instructions)
                        captureBandTail(sameGeometrySegments,sameGeometryCount,sameGeometryObserved,now,status);
                    if(pc==0x5fce9){
                        if(error||!sameGeometryObserved||sameGeometrySegments[sameGeometryObserved-1].cursor.body.pc!=pc){
                            error=59;return;
                        }
                        SpectrumBoundary publication;
                        capture(publication,now,status);
                        ++sameGeometryBands;
                        if(!beginSameGeometry(publication))error=60;
                    }
                    return;
                }
                if(secondPublished.pc){
                    if(thirdFirstPrelude.pc){
                        auto* boundary=pc==0x5fd57?&thirdRadixDone:pc==0x5fcce?&thirdTransformReturn:
                            pc==0x5fce9?&thirdPublished:nullptr;
                        if(boundary){
                            const auto now=counters();
                            const auto status=reg(Reg_SR);
                            captureBandTail(thirdBandSegments,thirdBandCount,thirdBandObserved,now,status);
                            capture(*boundary,now,status);
                            if(pc==0x5fce9){
                                if(error||!thirdBandCount){error=61;return;}
                                sameGeometryStart={thirdBandSegments[thirdBandCount-1].cursor.body,0,0,nextBandWrites.size()};
                                const auto descriptor=reg(Reg_R3);
                                for(unsigned i=0;i<afterThirdDescriptor.size();++i)
                                    afterThirdDescriptor[i]=get(MemArea_X,descriptor+i);
                                if(!beginSameGeometry(thirdPublished))error=62;
                            }
                        }
                        return;
                    }
                    switch(pc){
                    case 0x5fccc:capture(thirdBandEdges[0],counters(),reg(Reg_SR));break;
                    case 0x5fd10:capture(thirdBandEdges[1],counters(),reg(Reg_SR));break;
                    case 0x5fd25:capture(thirdBandEdges[2],counters(),reg(Reg_SR));break;
                    case 0x5fd36:capture(thirdBandEdges[3],counters(),reg(Reg_SR));break;
                    case 0x5fd3a:if(!thirdBandEdges[4].pc)capture(thirdBandEdges[4],counters(),reg(Reg_SR));break;
                    default:break;
                    }
                    return;
                }
                if(nextTransformPrelude.pc){
                    auto* boundary=pc==0x5fd57?&secondRadixDone:pc==0x5fcce?&secondTransformReturn:
                        pc==0x5fce9?&secondPublished:nullptr;
                    if(boundary){
                        const auto now=counters();
                        const auto status=reg(Reg_SR);
                        captureBandTail(secondBandSegments,secondBandCount,secondBandObserved,now,status);
                        capture(*boundary,now,status);
                        if(pc==0x5fce9){
                            const auto descriptor=reg(Reg_R3);
                            std::cout<<"third_band_descriptor exponent="<<get(MemArea_X,descriptor)
                                     <<" skip="<<get(MemArea_X,descriptor+1)
                                     <<" clear="<<get(MemArea_X,descriptor+2)<<'\n';
                            const auto due=px.getTargetClock();
                            if(!secondBandCount||due<=now.instructions||
                               !planThroughRadix(secondBandSegments[secondBandCount-1].cursor.body,
                                    due-now.instructions,0x5fd55,keepThirdBand))error=56;
                        }
                    }
                    return;
                }
                if(pc>=0x5fce9&&pc<=0x5fd05){
                    ++branchVisits[pc-0x5fce9];
                    branchCosts[pc-0x5fce9]=unsigned(dsp.getOpcodeCycles(pc));
                }else if(pc==0x5fccc){
                    capture(nextCall,counters(),reg(Reg_SR));
                }else if(pc==0x5fd0d){
                    capture(nextTransform,counters(),reg(Reg_SR));
                }else if(pc==0x5fd10){
                    capture(nextBandEdges[2],counters(),reg(Reg_SR));
                }else if(pc==0x5fd25){
                    capture(nextBandEdges[3],counters(),reg(Reg_SR));
                }else if(pc==0x5fd36){
                    capture(nextBandEdges[4],counters(),reg(Reg_SR));
                }else if(pc==0x5fd3a&&!nextBandEdges[5].pc){
                    capture(nextBandEdges[5],counters(),reg(Reg_SR));
                }
            };
            observer.onResume=[&](){
                const auto now=counters();
                const auto due=px.getTargetClock();
                if(due<=now.instructions){error=47;return;}
                planTail(now,reg(Reg_SR),due-now.instructions,true);
            };
            observer.onTransformExec=[&](unsigned pc){
                if(transformTraceDone)return;
                transformCosts[pc-0x5fd57]=unsigned(dsp.getOpcodeCycles(pc));
                ++transformObservations;
                transformTraceDone=pc==0x5fdae;
            };
            observer.onCopyReady=[&](){
                if(copyDone.pc)return;
                observer.copyOpen=false;
                capture(copyDone,counters(),reg(Reg_SR));
                const auto physical=[&](c::Space space,unsigned address)->std::optional<int>{
                    if(address>=x.size())return {};
                    return get(space==c::Space::y?MemArea_Y:MemArea_X,address);
                };
                const auto missing=[&](c::Space space,unsigned address)->std::optional<int>{
                    if(space==c::Space::y&&address==0x202)return {};
                    return physical(space,address);
                };
                const auto available=copyPrelude.nextDue-copyDone.instructions;
                if(!firstRadix->writes.stage(0x123,7)||native.interrupts.pendingCount()||dsp.hasPendingInterrupts()){
                    error=33;return;
                }
                const auto shortInterval=timing::firstRadixToPrelude(copyTail.cursor,physical,true,{74,true,false},
                    scratch->transform,*firstRadix,radixContinuation);
                const auto absent=timing::firstRadixToPrelude(copyTail.cursor,missing,true,{available,true,false},
                    scratch->transform,*firstRadix,radixContinuation);
                if(shortInterval.status!=timing::BridgeStatus::eventBoundary||absent.status!=timing::BridgeStatus::body||
                   firstRadix->writes.size()!=1||firstRadix->writes.at(0)->value!=7||radixContinuation.context.stack.size){
                    error=34;return;
                }
                radixTiming=timing::firstRadixToPrelude(copyTail.cursor,physical,true,{available,true,false},
                    scratch->transform,*firstRadix,radixContinuation);
                if(!radixTiming){error=35;return;}
                publishRadix(copyFirst.writes);
                publishRadix(copyTail.writes);
                publishRadix(firstRadix->writes);
                observer.radixExpected=firstRadix.get();
                observer.radixOpen=true;
            };
            observer.onSpectrumReady=[&](){
                capture(transform,counters(),reg(Reg_SR));
                observer.transformEntryOpen=true;
                const timing::Caller caller{toTransform.plan->registers,toTransform.loop.status,timing::Phase::firstTransform,true};
                nativeTransformEntry.registers.r[7]=0x123;
                const auto available=second.nextDue-transform.instructions;
                const auto physical=[&](c::Space space,unsigned address)->std::optional<int>{
                    if(address>=x.size())return {};
                    return get(space==c::Space::y?MemArea_Y:MemArea_X,address);
                };
                const auto shortInterval=timing::enterTransformForPrelude(caller,toTransform.loop,physical,{3,true,false},nativeTransformEntry);
                const auto pending=timing::enterTransformForPrelude(caller,toTransform.loop,physical,{available,true,true},nativeTransformEntry);
                if(shortInterval.status!=timing::BridgeStatus::eventBoundary||pending.status!=timing::BridgeStatus::eventBoundary||
                   nativeTransformEntry.registers.r[7]!=0x123||nativeTransformEntry.context.stack.size){error=24;return;}
                toTransformPrelude.timing=timing::enterTransformForPrelude(caller,toTransform.loop,physical,
                    {available,true,false},nativeTransformEntry);
                if(!toTransformPrelude.timing){error=25;return;}
                toTransformPrelude.plan->registers=nativeTransformEntry.registers;
                toTransformPrelude.loop=nativeTransformEntry.context;
                transformSavedStatus=nativeTransformEntry.savedCallerStatus;
            };
        }
        const auto nextSpectrum=[&](const c::fft::Plan& previous,const timing::SpectrumLoop& loop,
                                    timing::Phase phase,const SpectrumBoundary& actual,SpectrumSegment& segment){
            const timing::Caller caller{previous.registers,loop.status,phase,true};
            const auto physical=[&](c::Space space,unsigned address)->std::optional<int>{
                if(address>=x.size())return {};
                return get(space==c::Space::y?MemArea_Y:MemArea_X,address);
            };
            const auto available=actual.nextDue-actual.instructions;
            if(available==0||!segment.plan->writes.stage(0x123,7))return false;
            const auto blocked=timing::resumeSpectrum(caller,loop,physical,false,{available,true,false},
                scratch->transform,*segment.plan,segment.loop);
            const auto shortInterval=timing::resumeSpectrum(caller,loop,physical,true,{1,true,false},
                scratch->transform,*segment.plan,segment.loop);
            if(blocked.status!=timing::BridgeStatus::eventBoundary||shortInterval.status!=timing::BridgeStatus::eventBoundary||
               segment.plan->writes.size()!=1||segment.plan->writes.at(0)->value!=7||segment.loop.stack.size)return false;
            segment.timing=timing::resumeSpectrum(caller,loop,physical,true,{available,true,false},
                scratch->transform,*segment.plan,segment.loop);
            return bool(segment.timing);
        };
        // The prelude publishes a request for the *next* eligible instruction.
        // Observe the actual admission before the vector executes rather than
        // dispatching native at the earlier audio prelude that queued it.
        observer.onVector=[&](){
            const auto now=counters();
            if(error)return;
            if(observer.vectorVisits!=1||!eligibleAt||now.instructions<eligibleAt){error=22;return;}
            admittedAt=now.instructions;
            admittedCycles=now.cycles;
            const unsigned status=reg(Reg_SR);
            irqRegisters=regs();
            observer.returnPC=unsigned(dsp.getPC().var);
            if(entryClock){
                finishTail(now,status);
                if(!tailCount||tailPlans[tailCount-1].cursor.body.pc!=observer.returnPC||
                   tailPlans[tailCount-1].cursor.body.transform.context.status!=status){
                    error=48;return;
                }
                irqRegisters=s::canonicalRegisters(tailPlans[tailCount-1].cursor.body.transform.registers);
            }
            irq=board::interrupt(native,irqRegisters,now,context(now,status),
                {observer.returnPC,status,true,true,true,true},
                read,[&](unsigned at)->std::optional<int>{return get(MemArea_P,at);},irqWrites,64);
            if(irq.status!=board::dispatch::Status::applied||irq.decision.vector!=0x3e||!irq.handler.returnedRTI){
                std::cerr<<"native ESAI during FFT status="<<unsigned(irq.status)<<" decision="
                         <<unsigned(irq.decision.status)<<" handler="<<unsigned(irq.handler.status)<<'\n';
                error=21;
            }
        };
        px.setExecCallback([&](){
            if(error)return IPeripherals::MaxDelayCycles;
            const auto now=counters();
            const unsigned currentSR=reg(Reg_SR);
            if(!preludes)capture(first,now,currentSR);
            if(entryClock&&preludes==1)capture(second,now,currentSR);
            if(entryClock&&preludes==2){
                observer.transformEntryOpen=false;
                capture(transformPrelude,now,currentSR);
            }
            if(entryClock&&preludes==3){
                observer.workWordsOpen=false;
                capture(workWordPrelude,now,currentSR);
            }
            if(entryClock&&preludes==4){
                observer.copyOpen=false;
                copyStoresAtPrelude=observer.copyStores;
                capture(copyPrelude,now,currentSR);
            }
            if(entryClock&&preludes==5){
                observer.radixOpen=false;
                capture(radixPrelude,now,currentSR);
            }
            const unsigned at=unsigned(dsp.getPC().var);
            const bool activeTwiddle=entryClock&&radixDone.pc&&!twiddleReturned&&at>=0x5fd57&&at<=0x5fdae;
            const bool activePublication=entryClock&&twiddleReturned&&!bandPublished&&at>=0x5fcce&&at<=0x5fce7;
            if(activeTwiddle||activePublication)finishTail(now,currentSR);
            if(entryClock&&radixDone.pc&&at>=0x5fd57&&at<=0x5fdae&&!transformTraceDone)
                std::cout<<"transform_live pc="<<std::hex<<at<<" sr="<<currentSR<<" la="<<reg(Reg_LA)<<std::dec
                         <<" lc="<<reg(Reg_LC)<<" ins="<<now.instructions-initial.instructions
                         <<" cycles="<<now.cycles-initial.cycles<<'\n';
            const bool retainedRadix=entryClock&&preludes>=6&&!radixDone.pc&&at>=0x5fd3a&&at<=0x5fd56;
            if(retainedRadix){
                observer.radixOpen=false;
                if(radixDeadlineCount==radixDeadlines.size()){error=36;return IPeripherals::MaxDelayCycles;}
                capture(radixDeadlines[radixDeadlineCount++],now,currentSR);
            }
            const auto active=context(now,currentSR);
            const auto result=board::service(native,now,active,input);
            if(!result){error=1+unsigned(result.status);return IPeripherals::MaxDelayCycles;}
            ++preludes;
            nativeFrames+=result.serialResult.tx[0].transmitFramePublished;
            observer.dueAfterPrelude=now.instructions+result.audioDelayInstructions;
            observer.deadlinePending=true;
            if(entryClock&&bandPublished&&!nextTransform.pc){
                ++branchPreludes;
                capture(nextBandEdges[0],now,currentSR);
                std::cout<<"next_band_prelude pc="<<std::hex<<at<<" sr="<<currentSR<<" la="<<reg(Reg_LA)<<std::dec
                         <<" lc="<<reg(Reg_LC)<<" instructions="<<now.instructions-firstPublished.instructions
                         <<" cycles="<<now.cycles-firstPublished.cycles<<" next_due="
                         <<observer.dueAfterPrelude-firstPublished.instructions<<" stored="<<observer.bandBranchStores<<'\n';
                if(native.interrupts.pendingCount()||dsp.hasPendingInterrupts()||nativeBandCount!=1||
                   !planThroughRadix(nativeBandEdges[0].cursor,std::max(1u,result.audioDelayInstructions),0x5fd4e,keepNextBand)){
                    error=52;return IPeripherals::MaxDelayCycles;
                }
            }
            if(entryClock&&nextTransform.pc&&!nextTransformPrelude.pc){
                capture(nextTransformPrelude,now,currentSR);
                nextTransformRequest=native.interrupts.pendingCount()!=0;
                if(nextTransformRequest||dsp.hasPendingInterrupts()||
                   !planBandTail(secondBandSegments,secondBandCount,nativeBandEdges.back(),
                                 std::max(1u,result.audioDelayInstructions))){
                    error=54;return IPeripherals::MaxDelayCycles;
                }
            }else if(entryClock&&nextTransformPrelude.pc&&!secondPublished.pc){
                ++secondBandPreludes;
                captureBandTail(secondBandSegments,secondBandCount,secondBandObserved,now,currentSR);
                if(error||native.interrupts.pendingCount()||dsp.hasPendingInterrupts()||
                   (at!=0x5fce9&&!planBandTail(secondBandSegments,secondBandCount,nativeBandEdges.back(),
                                             std::max(1u,result.audioDelayInstructions)))){
                    std::cerr<<"second band stopped at scheduled prelude pc="<<std::hex<<at<<" sr="<<currentSR
                             <<" la="<<reg(Reg_LA)<<std::dec<<" lc="<<reg(Reg_LC)
                             <<" instruction="<<now.instructions-firstPublished.instructions<<'\n';
                    error=55;return IPeripherals::MaxDelayCycles;
                }
            }
            if(entryClock&&secondPublished.pc&&!thirdFirstPrelude.pc){
                capture(thirdFirstPrelude,now,currentSR);
                std::cout<<"third_band_first_prelude pc="<<std::hex<<at<<" sr="<<currentSR<<" la="<<reg(Reg_LA)
                         <<std::dec<<" lc="<<reg(Reg_LC)<<" y1="<<thirdFirstPrelude.registers.y1
                         <<" n0="<<thirdFirstPrelude.registers.n[0]<<" m0="<<thirdFirstPrelude.registers.m[0]
                         <<" instructions="<<now.instructions-secondPublished.instructions
                         <<" cycles="<<now.cycles-secondPublished.cycles
                         <<" due="<<observer.dueAfterPrelude-secondPublished.instructions
                         <<" pending="<<native.interrupts.pendingCount()
                         <<" writes="<<observer.bandBranchStores-secondPublished.branchStores<<'\n';
                if(native.interrupts.pendingCount()||dsp.hasPendingInterrupts()||
                   !planBandTail(thirdBandSegments,thirdBandCount,nativeThirdBandEdges.back(),
                                 std::max(1u,result.audioDelayInstructions))){
                    error=57;return IPeripherals::MaxDelayCycles;
                }
            }else if(entryClock&&thirdFirstPrelude.pc&&!thirdPublished.pc){
                ++thirdBandPreludes;
                captureBandTail(thirdBandSegments,thirdBandCount,thirdBandObserved,now,currentSR);
                if(error||native.interrupts.pendingCount()||dsp.hasPendingInterrupts()||
                   (at!=0x5fce9&&!planBandTail(thirdBandSegments,thirdBandCount,nativeThirdBandEdges.back(),
                                             std::max(1u,result.audioDelayInstructions)))){
                    std::cerr<<"third band stopped at scheduled prelude pc="<<std::hex<<at<<" sr="<<currentSR
                             <<" la="<<reg(Reg_LA)<<std::dec<<" lc="<<reg(Reg_LC)
                             <<" instruction="<<now.instructions-secondPublished.instructions
                             <<" pending="<<native.interrupts.pendingCount()<<'\n';
                    error=58;return IPeripherals::MaxDelayCycles;
                }
            }
            if(entryClock&&thirdPublished.pc&&!geometryStop.pc){
                ++sameGeometryPreludes;
                captureBandTail(sameGeometrySegments,sameGeometryCount,sameGeometryObserved,now,currentSR);
                if(error||native.interrupts.pendingCount()||dsp.hasPendingInterrupts()||
                   (at!=0x5fce9&&!planBandTail(sameGeometrySegments,sameGeometryCount,sameGeometryStart,
                                             std::max(1u,result.audioDelayInstructions)))){
                    std::cerr<<"same-geometry loop stopped at prelude pc="<<std::hex<<at<<" sr="<<currentSR
                             <<" la="<<reg(Reg_LA)<<std::dec<<" lc="<<reg(Reg_LC)
                             <<" instruction="<<now.instructions-thirdPublished.instructions
                             <<" cycle="<<now.cycles-thirdPublished.cycles
                             <<" pending="<<native.interrupts.pendingCount()<<'\n';
                    error=63;return IPeripherals::MaxDelayCycles;
                }
            }
            if(entryClock&&geometryStop.pc&&!distinctFirstPrelude.pc){
                capture(distinctFirstPrelude,now,currentSR);
                distinctRequest=native.interrupts.pendingCount()!=0;
            }
            if(preludes==1)first.nextDue=observer.dueAfterPrelude;
            if(preludes==3)transformPrelude.nextDue=observer.dueAfterPrelude;
            if(preludes==4)workWordPrelude.nextDue=observer.dueAfterPrelude;
            if(preludes==5)copyPrelude.nextDue=observer.dueAfterPrelude;
            if(preludes==6)radixPrelude.nextDue=observer.dueAfterPrelude;
            if(entryClock&&(preludes==6||retainedRadix)){
                if(native.interrupts.pendingCount()||dsp.hasPendingInterrupts()){
                    error=37;return IPeripherals::MaxDelayCycles;
                }
                auto& segment=radixPlans[radixDeadlineCount];
                const auto incoming=radixDeadlineCount?radixPlans[radixDeadlineCount-1].cursor:
                    timing::TransformCopyCursor{radixContinuation,radixPrelude.pc};
                // The just-admitted prelude can schedule another prelude at
                // this clock. The original executes the admitted instruction
                // before the next prelude even in that case.
                const timing::BridgeInterval available{std::max(1u,result.audioDelayInstructions),true,false};
                if(!radixDeadlineCount){
                    const auto missing=[&](c::Space space,unsigned address)->std::optional<int>{
                        if(space==c::Space::y&&address==0x202)return {};
                        return radixRead(space,address);
                    };
                    segment.cursor.pc=0x1e02;
                    if(!radixPlan->writes.stage(0x123,7)){error=38;return IPeripherals::MaxDelayCycles;}
                    const auto denied=timing::advanceFirstRadix(incoming,radixRead,false,available,
                        scratch->transform,*radixPlan,segment.cursor);
                    const auto incomplete=timing::advanceFirstRadix(incoming,radixRead,true,
                        {available.instructionsBeforePrelude,false,false},scratch->transform,*radixPlan,segment.cursor);
                    const auto pending=timing::advanceFirstRadix(incoming,radixRead,true,
                        {available.instructionsBeforePrelude,true,true},scratch->transform,*radixPlan,segment.cursor);
                    const auto empty=timing::advanceFirstRadix(incoming,radixRead,true,{0,true,false},
                        scratch->transform,*radixPlan,segment.cursor);
                    const auto absent=timing::advanceFirstRadix(incoming,missing,true,available,
                        scratch->transform,*radixPlan,segment.cursor);
                    if(denied.status!=timing::BridgeStatus::eventBoundary||incomplete.status!=timing::BridgeStatus::eventBoundary||
                       pending.status!=timing::BridgeStatus::eventBoundary||empty.status!=timing::BridgeStatus::eventBoundary||
                       absent.status!=timing::BridgeStatus::body||segment.cursor.pc!=0x1e02||
                       radixPlan->writes.size()!=1||radixPlan->writes.at(0)->value!=7){
                        error=39;return IPeripherals::MaxDelayCycles;
                    }
                }
                segment.timing=timing::advanceFirstRadix(incoming,radixRead,true,available,
                    scratch->transform,*radixPlan,segment.cursor);
                if(!segment.timing){
                    std::cerr<<"first radix rejected pc="<<std::hex<<incoming.pc<<" status="<<incoming.transform.context.status
                             <<std::dec<<" LC="<<incoming.transform.context.loop.count<<" code="<<unsigned(segment.timing.status)<<'\n';
                    error=40;return IPeripherals::MaxDelayCycles;
                }
                segment.stores=radixPlan->writes.size();
                for(unsigned i=0;i<segment.stores;++i){
                    const auto* live=radixPlan->writes.at(i);
                    const auto* quiet=fullFrameWrites.at(transform.stores+workWords.writes.size()+observer.copyStores+
                                                          observer.radixStores+i);
                    if(!quiet||live->address!=quiet->address||live->value!=quiet->value){
                        std::cerr<<"first radix journal mismatch pc="<<std::hex<<incoming.pc<<" address="<<live->address
                                 <<" quiet_address="<<(quiet?quiet->address:0)<<std::dec<<" store="<<observer.radixStores+i<<'\n';
                        error=41;return IPeripherals::MaxDelayCycles;
                    }
                }
                publishRadix(radixPlan->writes);
                observer.radixExpected=radixPlan.get();
                observer.radixStoreOffset=observer.radixStores;
                observer.radixOpen=true;
            }
            if(entryClock&&(preludes==4||preludes==5)){
                if(native.interrupts.pendingCount()||dsp.hasPendingInterrupts()){
                    error=28;return IPeripherals::MaxDelayCycles;
                }
                const auto physical=[&](c::Space space,unsigned address)->std::optional<int>{
                    if(address>=x.size())return {};
                    return get(space==c::Space::y?MemArea_Y:MemArea_X,address);
                };
                const timing::BridgeInterval available{result.audioDelayInstructions,true,false};
                const bool firstCopy=preludes==4;
                const auto incoming=firstCopy?timing::TransformCopyCursor{workWords.cursor}:copyFirst.cursor;
                auto& planned=firstCopy?copyFirst:copyTail;
                auto& resultTiming=firstCopy?firstCopyTiming:tailCopyTiming;
                if(firstCopy){
                    const auto missing=[&](c::Space space,unsigned address)->std::optional<int>{
                        if(space==c::Space::x&&address==0x201)return {};
                        return physical(space,address);
                    };
                    planned.cursor.pc=0x1e02;
                    if(!planned.writes.stage(0x123,7)){error=29;return IPeripherals::MaxDelayCycles;}
                    const auto denied=timing::advanceTransformCopy(incoming,physical,false,available,planned);
                    const auto absent=timing::advanceTransformCopy(incoming,missing,true,available,planned);
                    if(denied.status!=timing::BridgeStatus::eventBoundary||absent.status!=timing::BridgeStatus::body||
                       planned.cursor.pc!=0x1e02||planned.writes.size()!=1||planned.writes.at(0)->value!=7){
                        error=30;return IPeripherals::MaxDelayCycles;
                    }
                    quietCopyTiming=timing::advanceTransformCopy(incoming,physical,true,{UINT64_MAX,true,false},quietCopy);
                    if(!quietCopyTiming){error=31;return IPeripherals::MaxDelayCycles;}
                }
                resultTiming=timing::advanceTransformCopy(incoming,physical,true,available,planned);
                if(!resultTiming){error=32;return IPeripherals::MaxDelayCycles;}
                observer.copyExpected=&planned;
                observer.copyStoreOffset=observer.copyStores;
                observer.copyOpen=true;
            }
            if(entryClock&&preludes==3){
                const auto physical=[&](c::Space space,unsigned address)->std::optional<int>{
                    if(address>=x.size())return {};
                    return get(space==c::Space::y?MemArea_Y:MemArea_X,address);
                };
                workWords.cursor.registers.r[7]=0x123;
                const auto shortInterval=timing::publishTransformWorkWords(nativeTransformEntry,physical,true,{12,true,false},workWords);
                const auto beforeAdmission=timing::publishTransformWorkWords(nativeTransformEntry,physical,false,
                    {result.audioDelayInstructions,true,false},workWords);
                if(shortInterval.status!=timing::BridgeStatus::eventBoundary||beforeAdmission.status!=timing::BridgeStatus::eventBoundary||
                   workWords.writes.size()||workWords.cursor.registers.r[7]!=0x123||
                   native.interrupts.pendingCount()||dsp.hasPendingInterrupts()){
                    error=26;return IPeripherals::MaxDelayCycles;
                }
                workWordTiming=timing::publishTransformWorkWords(nativeTransformEntry,physical,true,
                    {result.audioDelayInstructions,true,false},workWords);
                if(!workWordTiming){error=27;return IPeripherals::MaxDelayCycles;}
                observer.workWordsExpected=&workWords;
                observer.workWordsOpen=true;
            }
            if(entryClock&&preludes<=2){
                bool stepped=false;
                if(!native.interrupts.pendingCount()&&!dsp.hasPendingInterrupts()){
                    if(preludes==1)stepped=nextSpectrum(*spectrumPlan,spectrumContinuation,timing::Phase::spectrumPrelude,first,toClear);
                    else{
                        second.nextDue=observer.dueAfterPrelude;
                        stepped=nextSpectrum(*toClear.plan,toClear.loop,timing::Phase::spectrumClearPrelude,second,toTransform);
                    }
                }
                if(!stepped){error=23;return IPeripherals::MaxDelayCycles;}
            }
            if(const auto pending=native.interrupts.pendingAt(0)){
                if(events++||pending->vector!=0x3e||!dsp.hasPendingInterrupt(pending->vector)){
                    std::cerr<<"FFT clock pending vector="<<std::hex<<pending->vector<<std::dec
                             <<" native count="<<native.interrupts.pendingCount()
                             <<" original sync="<<dsp.hasPendingInterrupt(0x3e)
                             <<" original data="<<dsp.hasPendingInterrupt(0x38)<<'\n';
                    error=20;return IPeripherals::MaxDelayCycles;
                }
                eventAt=now.instructions;
                eligibleAt=pending->eligibleAt;
                transformStopPC=at;
            }
            if(activeTwiddle||activePublication){
                const auto ordinary=std::max(1u,result.audioDelayInstructions);
                const auto available=eligibleAt>now.instructions?std::min<std::uint64_t>(ordinary,eligibleAt-now.instructions):ordinary;
                planTail(now,currentSR,available);
            }
            return IPeripherals::MaxDelayCycles;
        });
        run(cursor.phase==s::Phase::frameBudget?0x5fca1:0x5fd06);
        px.setExecCallback({});
        originalClock.setEnabled(false);
        originalX.setWriteTxCallback({});
        wr(Reg_SR,(reg(Reg_SR)&~0x300u)|(oldSr&0x300u));
        if(error||!events||observer.deadlineMismatch||observer.returns!=1)
            std::cerr<<"FFT clock error="<<error<<" events="<<events<<" preludes="<<preludes
                     <<" deadlineMismatch="<<observer.deadlineMismatch<<" original_irq="<<observer.interrupts
                     <<" vectors="<<observer.vectorVisits<<" returns="<<observer.returns
                     <<" expected="<<firstDue<<" actual="<<eventAt<<" admitted="<<admittedAt<<'\n';
        require(!error&&events==1&&observer.vectorVisits==1&&observer.interrupts==1&&observer.returns==1&&
                !observer.deadlineMismatch&&eventAt>=firstDue&&eligibleAt==eventAt+1&&admittedAt>=eligibleAt&&
                !dsp.hasPendingInterrupts(),
                "actual scheduled ESAI deadline, handler and resume required");
        require(observer.returnPC==irq.handler.returnedPC&&observer.returnInstruction==irq.counters.instructions&&
                observer.returnCycles==irq.counters.cycles,
                "native and original FFT preemption handler clocks differ");
        require(observer.produced>observer.producedBeforeInterrupt&&observer.interruptWrites&&!observer.interruptOverlap,
                "one genuine IRQ followed by more nonoverlapping waveform publications required");
        require(nativeFrames==txFrames,"original and native transmitter publications differ");
        for(unsigned i=0;i<irqWrites.size();++i){
            const auto& entry=*irqWrites.at(i);
            if(entry.address==0x17)x[0x17]=entry.value;
            else if(entry.address==0xffffb5)
                equal("retained X TCR",0,entry.address,entry.value,c::rc::pointer(originalX.readTransmitControlRegister()));
            else throw std::runtime_error("unsupported FFT interrupt publication");
        }
        cursor.registers.r[7]=irqRegisters.r[7];
        if(entryClock){
            require(first.instructions==firstDue&&first.pc>=0x5fcbd&&first.pc<=0x5fcc0&&
                    first.output==payloadBegin&&first.r7==0x4a800&&first.la==0x5fcc0&&first.ssh==0x5fcbd,
                    "the first scheduled entry-clock prelude did not retain the spectrum DO boundary");
            require(first.nextDue==second.instructions&&second.output==payloadBegin&&transform.output==payloadBegin&&
                    transform.instructions<=second.nextDue&&
                    !observer.spectrumMismatch&&observer.spectrumStores==quietSpectrum->writes.size(),
                    "the original live boundaries or ordered quiet stores differed");
            const auto checkSpectrumState=[&](const SpectrumBoundary& actual,const c::fft::Registers& registers,
                                             const timing::SpectrumLoop& loop){
                const auto predicted=s::canonicalRegisters(registers);
                for(unsigned i=0;i<8;++i){
                    equal("spectrum boundary R",0,i,int(predicted.r[i]),int(actual.registers.r[i]));
                    equal("spectrum boundary N",0,i,int(predicted.n[i]),int(actual.registers.n[i]));
                    equal("spectrum boundary M",0,i,int(predicted.m[i]),int(actual.registers.m[i]));
                }
                equal("spectrum boundary X0",0,0,predicted.x0,actual.registers.x0);
                equal("spectrum boundary X1",0,0,predicted.x1,actual.registers.x1);
                equal("spectrum boundary Y0",0,0,predicted.y0,actual.registers.y0);
                equal("spectrum boundary Y1",0,0,predicted.y1,actual.registers.y1);
                require(predicted.a==actual.registers.a&&predicted.b==actual.registers.b&&
                        loop.status==actual.status&&loop.loop.address==actual.la&&loop.loop.count==actual.lc&&
                        loop.stack.size==actual.sp&&loop.stack.size==actual.sc&&actual.sp<=actual.stack.size(),
                        "native spectrum registers, CCR or retained DO state differed");
                for(unsigned i=0;i<actual.sp;++i)
                    equal("spectrum SSH chain",0,i,int(loop.stack.top[i]),int(actual.stack[i]>>24));
                if(loop.loop.saved){
                    equal("spectrum saved SR",0,0,int(loop.loop.saved->status),int(actual.ssl));
                    equal("spectrum saved LC",0,1,int(loop.loop.saved->count),int(actual.stack[1]&0xffffffu));
                }
            };
            const auto checkSpectrum=[&](const SpectrumBoundary& actual,const c::fft::Plan& plan,
                                         const timing::SpectrumLoop& loop,const timing::BridgeResult& span,
                                         std::uint64_t from,std::uint64_t cycles,unsigned previousStores){
                require(actual.instructions>=from&&actual.cycles>=cycles&&actual.stores>=previousStores&&
                        span.continuation==actual.pc&&span.instructions==actual.instructions-from&&
                        span.cycles==actual.cycles-cycles&&plan.writes.size()==actual.stores-previousStores,
                        "native spectrum continuation timing or store count differed");
                for(unsigned i=0;i<plan.writes.size();++i){
                    const auto* continued=plan.writes.at(i);
                    const auto* quiet=quietSpectrum->writes.at(previousStores+i);
                    require(quiet&&continued->address==quiet->address&&continued->value==quiet->value,
                            "native live spectrum words differ from quiet preparation");
                }
                checkSpectrumState(actual,plan.registers,loop);
            };
            checkSpectrum(first,*spectrumPlan,spectrumContinuation,spectrumArrival,initial.instructions,initial.cycles,0);
            checkSpectrum(second,*toClear.plan,toClear.loop,toClear.timing,first.instructions,first.cycles,first.stores);
            checkSpectrum(transform,*toTransform.plan,toTransform.loop,toTransform.timing,second.instructions,second.cycles,second.stores);
            require(second.nextDue==transformPrelude.instructions&&!observer.transformEntryStores&&
                    transformPrelude.ssl==transformSavedStatus&&transformPrelude.ssh==0x5fcce&&
                    transformPrelude.stack[1]==transform.stack[0]&&transformPrelude.output==payloadBegin,
                    "the transform call stack or store-free prelude differed");
            checkSpectrum(transformPrelude,*toTransformPrelude.plan,toTransformPrelude.loop,toTransformPrelude.timing,
                          transform.instructions,transform.cycles,transform.stores);
            require(workWordPrelude.instructions==transformPrelude.nextDue&&
                    workWordTiming.continuation==workWordPrelude.pc&&
                    workWordTiming.instructions==workWordPrelude.instructions-transformPrelude.instructions&&
                    workWordTiming.cycles==workWordPrelude.cycles-transformPrelude.cycles&&
                    workWordPrelude.output==payloadBegin&&workWordPrelude.ssl==transformSavedStatus&&
                    workWordPrelude.stack==transformPrelude.stack&&!observer.workWordMismatch&&
                    observer.workWordStores==workWords.writes.size()&&observer.workWordStores==5,
                    "the native work-word span timing, stack or publications differed");
            checkSpectrumState(workWordPrelude,workWords.cursor.registers,workWords.cursor.context);
            for(unsigned i=0;i<workWords.writes.size();++i){
                const auto* live=workWords.writes.at(i);
                const auto* quiet=result->plan.writes.at(transform.stores+i);
                require(quiet&&live->address==quiet->address&&live->value==quiet->value,
                        "the work-word span differs from uninterrupted native preparation");
            }
            require(copyPrelude.instructions==workWordPrelude.nextDue&&copyDone.instructions<=copyPrelude.nextDue&&
                    copyPrelude.output==payloadBegin&&copyDone.output==payloadBegin&&!observer.copyMismatch&&
                    observer.copyStores==256&&quietCopy.writes.size()==observer.copyStores&&
                    quietCopyTiming.instructions==copyDone.instructions-workWordPrelude.instructions&&
                    quietCopyTiming.cycles==copyDone.cycles-workWordPrelude.cycles,
                    "original copy deadline or quiet copy total differed");
            const auto checkCopy=[&](const SpectrumBoundary& actual,const SpectrumBoundary& starting,
                                      const timing::TransformCopySpan& planned,const timing::BridgeResult& span,
                                      unsigned previousStores,unsigned stores){
                require(actual.sp>=2&&span.continuation==actual.pc&&planned.cursor.pc==actual.pc&&
                        span.instructions==actual.instructions-starting.instructions&&
                        span.cycles==actual.cycles-starting.cycles&&planned.writes.size()==stores-previousStores,
                        "native first copy interval timing differed");
                checkSpectrumState(actual,planned.cursor.transform.registers,planned.cursor.transform.context);
                equal("FFT copy saved caller SR",0,0,int(planned.cursor.transform.savedCallerStatus),
                      int(actual.stack[actual.sp-2]&0xffffffu));
                for(unsigned i=0;i<planned.writes.size();++i){
                    const auto* data=planned.writes.at(i);
                    const auto* quiet=quietCopy.writes.at(previousStores+i);
                    const auto* complete=result->plan.writes.at(transform.stores+workWords.writes.size()+previousStores+i);
                    require(quiet&&complete&&data->address==quiet->address&&data->value==quiet->value&&
                            data->address==complete->address&&data->value==complete->value,
                            "the ordered live copy differed from the quiet and full-frame plans");
                }
            };
            checkCopy(copyPrelude,workWordPrelude,copyFirst,firstCopyTiming,0,copyStoresAtPrelude);
            checkCopy(copyDone,copyPrelude,copyTail,tailCopyTiming,copyStoresAtPrelude,observer.copyStores);
            checkSpectrumState(copyDone,quietCopy.cursor.transform.registers,quietCopy.cursor.transform.context);
            require(radixPrelude.instructions==copyPrelude.nextDue&&radixTiming.continuation==radixPrelude.pc&&
                    radixTiming.instructions==radixPrelude.instructions-copyDone.instructions&&
                    radixTiming.cycles==radixPrelude.cycles-copyDone.cycles&&radixPrelude.output==payloadBegin&&
                    !observer.radixMismatch&&radixPrelude.radixStores==firstRadix->writes.size()&&radixPrelude.radixStores==19&&
                    radixPrelude.sp==4&&radixPrelude.stack[2]==copyDone.stack[0]&&radixPrelude.stack[3]==copyDone.stack[1],
                    "native first radix deadline, stores, or retained transform caller differed");
            checkSpectrumState(radixPrelude,radixContinuation.registers,radixContinuation.context);
            for(unsigned i=0;i<firstRadix->writes.size();++i){
                const auto* live=firstRadix->writes.at(i);
                const auto* quiet=result->plan.writes.at(transform.stores+workWords.writes.size()+observer.copyStores+i);
                require(quiet&&live->address==quiet->address&&live->value==quiet->value,
                        "live radix prefix words differ from uninterrupted transform order");
            }
            const auto checkRadix=[&](const SpectrumBoundary& edge,const SpectrumBoundary& previous,
                                      const RadixSegment& planned){
                require(planned.cursor.pc==edge.pc&&planned.timing.continuation==edge.pc&&
                        planned.timing.instructions==edge.instructions-previous.instructions&&
                        planned.timing.cycles==edge.cycles-previous.cycles&&planned.stores==edge.radixStores-previous.radixStores&&
                        edge.output==payloadBegin,"native first radix continuation timing or ordered store count differed");
                checkSpectrumState(edge,planned.cursor.transform.registers,planned.cursor.transform.context);
                require(edge.stack[edge.sp-2]==previous.stack[previous.sp-2]&&
                        edge.stack[edge.sp-1]==previous.stack[previous.sp-1],"first radix modified the retained caller frame");
            };
            for(unsigned i=0;i<radixDeadlineCount;++i)
                checkRadix(radixDeadlines[i],i?radixDeadlines[i-1]:radixPrelude,radixPlans[i]);
            require(radixDeadlineCount==19&&radixDone.radixStores==256&&observer.radixStores==256,
                    "first radix loop did not reach all authored board edges and ordered stores");
            checkRadix(radixDone,radixDeadlines[radixDeadlineCount-1],radixPlans[radixDeadlineCount]);
            require(twiddleReturned&&bandPublished&&tailCount&&transformReturn.tailStores==1153&&
                    firstPublished.tailStores-transformReturn.tailStores==130&&
                    firstPublished.output==payloadBegin+129&&observer.tailStores==1283&&!observer.tailMismatch,
                    "FFT continuation did not publish all expected original writes");
            for(unsigned i=0;i<tailCount;++i){
                const auto& planned=tailPlans[i];
                const auto& edge=planned.end;
                const auto& start=planned.start;
                if(planned.cursor.body.pc!=edge.pc||planned.timing.instructions!=edge.instructions-start.instructions||
                   planned.timing.cycles!=edge.cycles-start.cycles||planned.stores!=edge.tailStores-start.tailStores||
                   planned.cursor.body.transform.context.status!=edge.status){
                    std::cerr<<"FFT tail boundary i="<<i<<" start="<<std::hex<<start.pc<<" pc="<<edge.pc
                             <<"/"<<planned.cursor.body.pc<<" status="<<edge.status<<"/"
                             <<planned.cursor.body.transform.context.status<<std::dec<<" instructions="
                             <<edge.instructions-start.instructions<<"/"<<planned.timing.instructions<<" cycles="
                             <<edge.cycles-start.cycles<<"/"<<planned.timing.cycles<<" stores="
                             <<edge.tailStores-start.tailStores<<"/"<<planned.stores<<'\n';
                    throw std::runtime_error("FFT tail boundary did not match");
                }
                checkSpectrumState(edge,planned.cursor.body.transform.registers,planned.cursor.body.transform.context);
                for(unsigned d=1;d<planned.cursor.depth;++d){
                    const auto& saved=planned.cursor.outer[planned.cursor.depth-d].saved;
                    require(saved&&saved->status==unsigned(edge.stack[2*d]&0xffffffu)&&
                            saved->count==unsigned(edge.stack[2*d+1]&0xffffffu),"twiddle nested DO stack mismatch");
                }
            }
            std::cout<<"entry_fft_first_prelude pc="<<std::hex<<first.pc<<" sr="<<first.status
                     <<" la="<<first.la<<" ssh="<<first.ssh<<" ssl="<<first.ssl<<" r7="<<first.r7<<std::dec
                     <<" lc="<<first.lc<<" sp="<<first.sp<<" sc="<<first.sc
                     <<" instructions="<<first.instructions-initial.instructions<<" cycles="<<first.cycles-initial.cycles
                     <<" next_due_delta="<<first.nextDue-initial.instructions
                     <<" waveform_words="<<first.output-payloadBegin<<" ordered_spectrum_stores="<<first.stores<<'\n';
            std::cout<<"entry_fft_second_prelude pc="<<std::hex<<second.pc<<" la="<<second.la<<" sr="<<second.status<<std::dec
                     <<" lc="<<second.lc<<" instructions="<<second.instructions-initial.instructions
                     <<" cycles="<<second.cycles-initial.cycles<<" next_due_delta="<<second.nextDue-initial.instructions
                     <<" ordered_spectrum_stores="<<second.stores<<'\n';
            std::cout<<"entry_fft_transform pc="<<std::hex<<transform.pc<<" sr="<<transform.status<<std::dec
                     <<" sp="<<transform.sp<<" instructions="<<transform.instructions-initial.instructions
                     <<" cycles="<<transform.cycles-initial.cycles<<" ordered_spectrum_stores="<<transform.stores<<'\n';
            std::cout<<"entry_fft_transform_prelude pc="<<std::hex<<transformPrelude.pc<<" sr="<<transformPrelude.status
                     <<" ssh="<<transformPrelude.ssh<<" ssl="<<transformPrelude.ssl<<std::dec
                     <<" sp="<<transformPrelude.sp<<" instructions="<<transformPrelude.instructions-initial.instructions
                     <<" cycles="<<transformPrelude.cycles-initial.cycles<<" stores_since_jsr="<<observer.transformEntryStores<<'\n';
            std::cout<<"entry_fft_work_word_prelude pc="<<std::hex<<workWordPrelude.pc<<" sr="<<workWordPrelude.status
                     <<" ssh="<<workWordPrelude.ssh<<" ssl="<<workWordPrelude.ssl<<std::dec
                     <<" sp="<<workWordPrelude.sp<<" instructions="<<workWordPrelude.instructions-initial.instructions
                     <<" cycles="<<workWordPrelude.cycles-initial.cycles<<" due="<<transformPrelude.nextDue-initial.instructions
                     <<" ordered_work_word_stores="<<observer.workWordStores<<'\n';
            std::cout<<"entry_fft_copy_prelude pc="<<std::hex<<copyPrelude.pc<<" sr="<<copyPrelude.status
                     <<" ssh="<<copyPrelude.ssh<<" ssl="<<copyPrelude.ssl<<" la="<<copyPrelude.la<<std::dec
                     <<" sp="<<copyPrelude.sp<<" lc="<<copyPrelude.lc<<" instructions="<<copyPrelude.instructions-initial.instructions
                     <<" cycles="<<copyPrelude.cycles-initial.cycles<<" due="<<workWordPrelude.nextDue-initial.instructions
                     <<" next_due="<<copyPrelude.nextDue-initial.instructions<<" copy_stores="<<copyStoresAtPrelude<<'\n';
            std::cout<<"entry_fft_copy_done pc="<<std::hex<<copyDone.pc<<" sr="<<copyDone.status
                     <<" ssh="<<copyDone.ssh<<" ssl="<<copyDone.ssl<<" la="<<copyDone.la<<std::dec
                     <<" sp="<<copyDone.sp<<" lc="<<copyDone.lc<<" instructions="<<copyDone.instructions-initial.instructions
                     <<" cycles="<<copyDone.cycles-initial.cycles<<" copy_stores="<<observer.copyStores<<'\n';
            std::cout<<"entry_fft_radix_prelude pc="<<std::hex<<radixPrelude.pc<<" sr="<<radixPrelude.status
                     <<" ssh="<<radixPrelude.ssh<<" ssl="<<radixPrelude.ssl<<" la="<<radixPrelude.la<<std::dec
                     <<" sp="<<radixPrelude.sp<<" lc="<<radixPrelude.lc<<" instructions="<<radixPrelude.instructions-initial.instructions
                     <<" cycles="<<radixPrelude.cycles-initial.cycles<<" next_due="<<radixPrelude.nextDue-initial.instructions
                     <<" ordered_radix_stores="<<radixPrelude.radixStores<<'\n';
            std::cout<<"radix_instruction_costs";
            for(unsigned at=0x5fd3a;at<=0x5fd56;++at)std::cout<<' '<<unsigned(dsp.getOpcodeCycles(at));
            std::cout<<'\n';
            for(unsigned i=0;i<radixDeadlineCount;++i){
                const auto& edge=radixDeadlines[i];
                std::cout<<"radix_live i="<<i<<" pc="<<std::hex<<edge.pc<<" sr="<<edge.status<<std::dec
                         <<" lc="<<edge.lc<<" ins="<<edge.instructions-initial.instructions
                         <<" cycles="<<edge.cycles-initial.cycles<<" stores="<<edge.radixStores<<'\n';
            }
            std::cout<<"radix_done pc="<<std::hex<<radixDone.pc<<" sr="<<radixDone.status<<std::dec
                     <<" lc="<<radixDone.lc<<" ins="<<radixDone.instructions-initial.instructions
                     <<" cycles="<<radixDone.cycles-initial.cycles<<" stores="<<radixDone.radixStores<<'\n';
            std::cout<<"transform_trace observed="<<transformObservations<<" request_pc="<<std::hex<<transformStopPC<<" costs";
            for(unsigned i=0;i<transformCosts.size();++i)if(transformCosts[i])
                std::cout<<' '<<0x5fd57+i<<':'<<std::dec<<transformCosts[i]<<std::hex;
            std::cout<<std::dec<<'\n';
            std::cout<<"first_band_published pc="<<std::hex<<firstPublished.pc<<" output="<<firstPublished.output<<std::dec
                     <<" instructions="<<firstPublished.instructions-initial.instructions
                     <<" cycles="<<firstPublished.cycles-initial.cycles
                     <<" fft_return_instructions="<<transformReturn.instructions-initial.instructions
                     <<" fft_return_cycles="<<transformReturn.cycles-initial.cycles
                     <<" fft_stores="<<transformReturn.tailStores<<" publication_stores="
                     <<firstPublished.tailStores-transformReturn.tailStores<<" tail_segments="<<tailCount<<'\n';
            require(nextCall.pc==0x5fccc&&nextTransform.pc==0x5fd0d&&nextCall.registers.y1==6&&nextCall.branchStores==66&&
                    branchPreludes==1&&nativeBandCount==nextBandEdges.size()&&nextTransformPrelude.pc==0x5fd4e&&
                    !nextTransformRequest&&!observer.bandBranchMismatch,
                    "next band did not match the uninterrupted native journal through its transform entry");
            for(unsigned i=0;i<nativeBandCount;++i){
                const auto& original=nextBandEdges[i];
                const auto& planned=nativeBandEdges[i];
                if(planned.cursor.pc!=original.pc||planned.instructions!=original.instructions-firstPublished.instructions||
                   planned.cycles!=original.cycles-firstPublished.cycles||planned.stores!=original.branchStores||
                   planned.cursor.transform.context.status!=original.status){
                    std::cerr<<"second band edge "<<i<<" PC "<<std::hex<<planned.cursor.pc<<"/"<<original.pc<<" SR "
                             <<planned.cursor.transform.context.status<<"/"<<original.status<<std::dec<<" instructions "
                             <<planned.instructions<<"/"<<original.instructions-firstPublished.instructions<<" cycles "
                             <<planned.cycles<<"/"<<original.cycles-firstPublished.cycles<<" stores "
                             <<planned.stores<<"/"<<original.branchStores<<'\n';
                    throw std::runtime_error("second band native boundary did not match");
                }
                checkSpectrumState(original,planned.cursor.transform.registers,planned.cursor.transform.context);
                if(i>=2)equal("second band transform saved SR",i,0,int(planned.cursor.transform.savedCallerStatus),
                              int(original.stack[original.sp-2]&0xffffffu));
            }
            require(secondPublished.pc==0x5fce9&&secondPublished.output==firstPublished.output+65&&
                    secondRadixDone.branchStores==327&&secondTransformReturn.branchStores==776&&
                    secondPublished.branchStores==842&&secondBandCount==30&&secondBandObserved==secondBandCount&&
                    secondBandPreludes==27&&!observer.bandBranchMismatch,
                    "second band did not publish the expected original data");
            const auto checkBandTail=[&](const auto& segments,unsigned count,const SpectrumBoundary& from){
                for(unsigned i=0;i<count;++i){
                    const auto& planned=segments[i];
                    const auto& original=planned.original;
                    if(planned.cursor.body.pc!=original.pc||planned.instructions!=original.instructions-from.instructions||
                       planned.cycles!=original.cycles-from.cycles||planned.stores!=original.branchStores||
                       planned.cursor.body.transform.context.status!=original.status){
                        std::cerr<<"continued band tail boundary "<<i<<" PC "<<std::hex<<planned.cursor.body.pc<<"/"<<original.pc<<" SR "
                                 <<planned.cursor.body.transform.context.status<<"/"<<original.status<<std::dec<<" instructions "
                                 <<planned.instructions<<"/"<<original.instructions-from.instructions<<" cycles "
                                 <<planned.cycles<<"/"<<original.cycles-from.cycles<<" stores "
                                 <<planned.stores<<"/"<<original.branchStores<<'\n';
                        throw std::runtime_error("continued band tail boundary did not match");
                    }
                    checkSpectrumState(original,planned.cursor.body.transform.registers,planned.cursor.body.transform.context);
                    if(original.pc>=0x5fd0d&&original.pc<=0x5fdae)
                        equal("continued band tail saved caller SR",i,0,int(planned.cursor.body.transform.savedCallerStatus),
                              int(original.stack[original.sp-2]&0xffffffu));
                    for(unsigned depth=1;depth<planned.cursor.depth;++depth){
                        const auto& saved=planned.cursor.outer[planned.cursor.depth-depth].saved;
                        require(saved&&saved->status==unsigned(original.stack[2*depth]&0xffffffu)&&
                                saved->count==unsigned(original.stack[2*depth+1]&0xffffffu),"continued band nested loop stack mismatch");
                    }
                }
            };
            checkBandTail(secondBandSegments,secondBandCount,firstPublished);
            require(thirdFirstPrelude.pc==0x5fd55&&thirdFirstPrelude.output==secondPublished.output&&
                    thirdBandEdges.front().registers.y1==6&&
                    thirdBandEdges.front().branchStores-secondPublished.branchStores==34&&
                    thirdFirstPrelude.branchStores-secondPublished.branchStores==222&&
                    nativeThirdBandCount==thirdBandEdges.size()&&observer.bandBranchStores==nextBandWrites.size()&&
                    !observer.bandBranchMismatch,"third-band staged entry differs at the first original deadline");
            for(unsigned i=0;i<nativeThirdBandCount;++i){
                const auto& original=thirdBandEdges[i];
                const auto& planned=nativeThirdBandEdges[i];
                require(planned.cursor.pc==original.pc&&planned.instructions==original.instructions-secondPublished.instructions&&
                        planned.cycles==original.cycles-secondPublished.cycles&&planned.stores==original.branchStores,
                        "third-band retained boundary timing or store count differed");
                checkSpectrumState(original,planned.cursor.transform.registers,planned.cursor.transform.context);
                if(i>0)equal("third band saved transform SR",i,0,int(planned.cursor.transform.savedCallerStatus),
                             int(original.stack[original.sp-2]&0xffffffu));
            }
            require(thirdPublished.pc==0x5fce9&&thirdPublished.output==secondPublished.output+65&&
                    thirdRadixDone.branchStores-secondPublished.branchStores==295&&
                    thirdTransformReturn.branchStores-secondPublished.branchStores==744&&
                    thirdPublished.branchStores-secondPublished.branchStores==810&&
                    thirdBandCount==31&&thirdBandObserved==thirdBandCount&&thirdBandPreludes==28&&
                    !observer.bandBranchMismatch,
                    "third band did not publish the expected original data");
            checkBandTail(thirdBandSegments,thirdBandCount,secondPublished);
            const auto nextTarget=afterThirdDescriptor[0]?0x5fcedu:0x5fcfeu;
            require(afterThirdDescriptor==std::array<c::Word,3>{{6,8,8}}&&
                    nextBandDecision.pc==0x5fcec&&nextBandTarget.pc==nextTarget&&
                    nextBandDecision.registers.b==c::I(afterThirdDescriptor[0])*c::fft::unit&&
                    nextBandTarget.registers.r[3]==thirdPublished.registers.r[3]+1&&
                    nextBandTarget.instructions-thirdPublished.instructions==3&&
                    nextBandTarget.cycles-thirdPublished.cycles==8,
                    "original decision after the third band did not consume its next descriptor");
            require(sameGeometryBands==1&&sameGeometryCount==31&&
                    sameGeometryObserved==sameGeometryCount&&sameGeometryPreludes==23&&
                    geometryStop.pc==0x5fce9&&geometryStop.output==thirdPublished.output+65&&
                    geometryStop.branchStores-thirdPublished.branchStores==794&&
                    observer.bandBranchStores==nextBandWrites.size()&&!observer.bandBranchMismatch,
                    "same-geometry descriptor loop did not publish the fourth band exactly");
            checkBandTail(sameGeometrySegments,sameGeometryCount,thirdPublished);
            const auto copyDeadline=[&](unsigned offset,unsigned pc,unsigned count,unsigned cycles){
                const auto end=sameGeometrySegments.begin()+sameGeometryCount;
                const auto found=std::find_if(sameGeometrySegments.begin(),end,[&](const auto& segment){
                    return segment.instructions==offset;
                });
                require(found!=end&&found->original.pc==pc&&found->original.lc==count&&
                        found->original.la==0x5fd33&&found->cycles==cycles,
                        "same-geometry copy did not retain its loaded pair and DO position");
            };
            copyDeadline(81,0x5fd33,48,126);
            copyDeadline(160,0x5fd32,8,205);
            require(distinctDescriptor==std::array<c::Word,3>{{5,4,4}}&&geometryDecision.pc==0x5fcec&&
                    geometryTarget.pc==0x5fced&&geometryDecision.registers.b==5*c::fft::unit&&
                    geometryTarget.registers.r[3]==geometryStop.registers.r[3]+1&&
                    distinctFirstPrelude.pc==0x5fcf1&&distinctFirstPrelude.instructions==geometryStop.nextDue&&
                    !distinctRequest,
                    "original branch after the same-geometry loop did not select the 32-point band");
            std::cout<<"next_band_branch visits";
            for(unsigned i=0;i<branchVisits.size();++i)if(branchVisits[i])
                std::cout<<' '<<std::hex<<(0x5fce9+i)<<':'<<std::dec<<branchVisits[i]<<'/'<<branchCosts[i];
            std::cout<<'\n';
            const auto printNext=[&](const char* stage,const SpectrumBoundary& boundary){
                std::cout<<stage<<" pc="<<std::hex<<boundary.pc<<" sr="<<boundary.status<<" la="<<boundary.la<<" output="
                         <<boundary.output<<" r1="<<boundary.registers.r[1]<<" r3="<<boundary.registers.r[3]
                         <<" ssh="<<boundary.ssh<<" ssl="<<boundary.ssl<<std::dec<<" lc="<<boundary.lc<<" sp="<<boundary.sp
                         <<" y1="<<boundary.registers.y1<<" instructions="<<boundary.instructions-firstPublished.instructions
                         <<" cycles="<<boundary.cycles-firstPublished.cycles<<" ordered_writes="<<boundary.branchStores
                         <<" preludes="<<branchPreludes<<'\n';
            };
            printNext("next_band_call",nextCall);
            printNext("next_band_transform",nextTransform);
            printNext("next_band_transform_prelude",nextTransformPrelude);
            printNext("second_band_radix_done",secondRadixDone);
            printNext("second_band_transform_return",secondTransformReturn);
            printNext("second_band_published",secondPublished);
            std::cout<<"second_band_tail_segments="<<secondBandCount<<" later_live_preludes="<<secondBandPreludes<<'\n';
            const auto printThird=[&](const char* stage,const SpectrumBoundary& boundary){
                std::cout<<stage<<" pc="<<std::hex<<boundary.pc<<" output="<<boundary.output<<" SR="<<boundary.status<<std::dec
                         <<" instructions="<<boundary.instructions-secondPublished.instructions
                         <<" cycles="<<boundary.cycles-secondPublished.cycles
                         <<" ordered_writes="<<boundary.branchStores-secondPublished.branchStores<<'\n';
            };
            printThird("third_band_radix_done",thirdRadixDone);
            printThird("third_band_transform_return",thirdTransformReturn);
            printThird("third_band_published",thirdPublished);
            std::cout<<"third_band_tail_segments="<<thirdBandCount<<" later_live_preludes="<<thirdBandPreludes<<'\n';
            std::cout<<"after_third_band decision_pc="<<std::hex<<nextBandDecision.pc<<" branch_target="<<nextBandTarget.pc<<std::dec
                     <<" exponent="<<afterThirdDescriptor[0]<<" skip="<<afterThirdDescriptor[1]
                     <<" clear="<<afterThirdDescriptor[2]
                     <<" decision_instructions="<<nextBandDecision.instructions-thirdPublished.instructions
                     <<" decision_cycles="<<nextBandDecision.cycles-thirdPublished.cycles
                     <<" branch_instructions="<<nextBandTarget.instructions-thirdPublished.instructions
                     <<" branch_cycles="<<nextBandTarget.cycles-thirdPublished.cycles<<'\n';
            std::cout<<"same_geometry_stop pc="<<std::hex<<geometryStop.pc<<" output="<<geometryStop.output
                     <<" sr="<<geometryStop.status<<" la="<<geometryStop.la<<" lc="<<geometryStop.lc
                     <<" decision_pc="<<geometryDecision.pc<<" branch_target="<<geometryTarget.pc<<std::dec
                     <<" bands="<<sameGeometryBands<<" scheduled_preludes="<<sameGeometryPreludes
                     <<" compared_segments="<<sameGeometryCount
                     <<" instructions="<<geometryStop.instructions-thirdPublished.instructions
                     <<" cycles="<<geometryStop.cycles-thirdPublished.cycles
                     <<" ordered_writes="<<geometryStop.branchStores-thirdPublished.branchStores
                     <<" next_exponent="<<distinctDescriptor[0]<<" next_skip="<<distinctDescriptor[1]
                     <<" next_clear="<<distinctDescriptor[2]
                     <<" decision_instructions="<<geometryDecision.instructions-geometryStop.instructions
                     <<" decision_cycles="<<geometryDecision.cycles-geometryStop.cycles
                     <<" branch_instructions="<<geometryTarget.instructions-geometryStop.instructions
                     <<" branch_cycles="<<geometryTarget.cycles-geometryStop.cycles<<'\n';
            std::cout<<"next_geometry_first_prelude pc="<<std::hex<<distinctFirstPrelude.pc
                     <<" sr="<<distinctFirstPrelude.status<<std::dec
                     <<" instructions="<<distinctFirstPrelude.instructions-geometryStop.instructions
                     <<" cycles="<<distinctFirstPrelude.cycles-geometryStop.cycles
                     <<" pending="<<distinctRequest<<'\n';
            std::cout<<"next_band_prelude_geometry n0="<<nextTransformPrelude.registers.n[0]
                     <<" n4="<<nextTransformPrelude.registers.n[4]<<" m0="<<nextTransformPrelude.registers.m[0]
                     <<" pending="<<nextTransformRequest<<'\n';
        }
        std::cout<<"active_fft_esai start_pc="<<std::hex<<clockStartPC<<" irq_return_pc="<<observer.returnPC<<std::dec
                 <<" first_due_delta="<<firstDue-initial.instructions<<" event_delta="<<eventAt-initial.instructions
                 <<" irq_eligible_delta="<<eligibleAt-initial.instructions<<" irq_admitted_delta="<<admittedAt-initial.instructions
                 <<" irq_instructions="<<observer.returnInstruction-admittedAt<<" irq_cycles="<<observer.returnCycles-admittedCycles
                 <<" prelude_count="<<preludes<<" real_irqs="<<observer.interrupts
                 <<" waveform_words_at_restart="<<written-payloadBegin<<" waveform_writes_before_irq="<<observer.producedBeforeInterrupt
                 <<" waveform_writes_after_irq="<<observer.produced-observer.producedBeforeInterrupt
                 <<" irq_ram_reads="<<observer.interruptReads<<" irq_ram_writes="<<observer.interruptWrites
                 <<" irq_waveform_overlaps="<<observer.interruptOverlap<<" tx_frames="<<txFrames<<'\n';
    };
#endif
    struct Probe {
        Audio output{};
        std::array<unsigned,3> firstFrameReads{},laterFrameReads{},nonzero{};
    };
    const auto probe=[&](unsigned definition,unsigned firstFrameEnd,const char* label){
        const auto saved=regs();
        const auto savedSr=reg(Reg_SR);
        const unsigned savedPc=unsigned(dsp.getPC().var);
        const unsigned first=definition+45;
        const unsigned end=definition+unsigned(x[definition+1]);
        const unsigned total=unsigned(x[definition+2])+1;
        require(total>2&&first<firstFrameEnd&&firstFrameEnd<end,"partial probe table geometry");
        Probe observed;
        const std::array<int,3> positions{{0,int(0x400000u/(total-1)),0x7fffff}};
        for(unsigned trial=0;trial<positions.size();++trial){
            const std::array<int,4> controls{{int(id*65536),positions[trial],0xa000,0x10000}};
            for(unsigned i=0;i<controls.size();++i){both(c::Space::x,args+i,parameters+i);both(c::Space::x,parameters+i,controls[i]);}
            both(c::Space::x,args+4,returnPc);
            journal->clear();
            wave::Selection selected;
            require(wave::select(read,*journal,controls[0],controls[1],controls[2],controls[3],selected)==wave::Status::applied,
                    "native retained wave selector rejected");
            require(selected.definition==definition,"retained source failed to use its allocated definition");
            commit(*journal);

            const auto call=[&](unsigned entry){
                wr(Reg_SR,0x300);wr(Reg_SP,0);wr(Reg_SC,0);wr(Reg_R3,args);
                for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
                dsp.setPC(entry);run(returnPc);
            };
            call(0x590d3);
            compare("retainedSelection",trial,true);
            equal("retainedCenter",trial,0x35,int(selected.controls.center),get(MemArea_Y,0x35));
            equal("retainedStride",trial,0x39,selected.controls.stride,get(MemArea_Y,0x39));

            both(c::Space::x,args,phase);both(c::Space::x,args+1,audio);both(c::Space::x,args+2,returnPc);
            journal->clear();
            const auto observe=[&](c::Space space,unsigned at){
                if(space==c::Space::x&&at>=first&&at<end){
                    if(at<firstFrameEnd)++observed.firstFrameReads[trial];
                    else ++observed.laterFrameReads[trial];
                }
                return read(space,at);
            };
            require(wave::render(observe,*journal,phase,audio)==wave::Status::applied,"native retained wave render rejected");
            commit(*journal);
            call(0x59121);
            compare("retainedSamples",trial,true);
            for(unsigned i=0;i<count;++i){
                observed.output[trial][i]=x[audio+i];
                if(x[audio+i]!=0)++observed.nonzero[trial];
            }
        }
        require(observed.firstFrameReads[0]&&!observed.laterFrameReads[0]&&
                observed.firstFrameReads[1]&&observed.laterFrameReads[1]&&
                !observed.firstFrameReads[2]&&observed.laterFrameReads[2],
                "selectors did not read the declared first, mixed and later frame ranges");
        // Return to the actual service caller for the next authored invocation.
        // Only the probe's processor inputs restore here. Its RAM stores stay live.
        require(reg(Reg_SP)==0,"sampler escaped its caller stack");
        for(unsigned i=0;i<8;++i){
            wr(EReg(Reg_R0+i),saved.r[i]);wr(EReg(Reg_N0+i),saved.n[i]);wr(EReg(Reg_M0+i),saved.m[i]);
        }
        wr(Reg_X0,unsigned(saved.x0));wr(Reg_X1,unsigned(saved.x1));
        wr(Reg_Y0,unsigned(saved.y0));wr(Reg_Y1,unsigned(saved.y1));
        setA(saved.a);dsp.writeReg(Reg_B,TReg56(std::uint64_t(saved.b)&0xffffffffffffffULL));
        wr(Reg_SR,savedSr);dsp.setPC(savedPc);
        std::cout<<label<<" definition="<<std::hex<<definition<<" first_frame_end="<<firstFrameEnd<<std::dec
                 <<" first_frame_reads="<<observed.firstFrameReads[0]<<','<<observed.firstFrameReads[1]<<','<<observed.firstFrameReads[2]
                 <<" later_frame_reads="<<observed.laterFrameReads[0]<<','<<observed.laterFrameReads[1]<<','<<observed.laterFrameReads[2]
                 <<" nonzero_samples="<<observed.nonzero[0]<<','<<observed.nonzero[1]<<','<<observed.nonzero[2]<<'\n';
        return observed;
    };

    Probe paused;
    std::vector<int> uninterruptedBank;
    Audio uninterruptedAudio{};
    unsigned uninterruptedDefinition=0,uninterruptedFrameEnd=0;
    for(unsigned arm=0;arm<2;++arm){
        const bool pause=arm==1;
        auto m=manager();
        m.free.total=heapWords;
        m.free.entries[0]={heapBase,int(heapWords)};
        install(m);
        for(unsigned i=0;i<heapWords;++i)both(c::Space::x,heapBase+i,0);
        both(c::Space::y,0x5fbd1,2);both(c::Space::y,0x545fd,0);
        both(c::Space::y,0x17,0x7fffff);both(c::Space::y,0x59219,65536);
        both(c::Space::y,0x22,count);both(c::Space::y,0x25,count/2);
        both(c::Space::y,0x26,count/2-1);both(c::Space::y,0x27,0);
        for(unsigned i=0;i<count+2;++i)both(c::Space::x,phase+i,int(i%count)*0x40000-0x800000);
        both(c::Space::x,args,id*65536);
        c::Lookup request;
        c::Writes requestWrites;
        require(c::lookup(id*65536,read,requestWrites,request)==c::Status::applied&&request.queued,
                "cold lookup did not queue the actual wavetable");
        commit(requestWrites);wr(Reg_R0,args);start(0x5fc06);run(0x1e02);
        equal("pending definition",arm,sourceRow+1,0x5fb90,int(reg(Reg_R0)));
        compare("cold request",arm,true);
        const unsigned total=unsigned(x[unsigned(x[sourceRow])+1]);
        require(total>2,"paused fixture needs multiple actual source frames");

        unsigned sourceFrames=0,firstFrameEnd=0,definition=0;
        for(unsigned invocation=0;invocation<1+unsigned(pause);++invocation){
            std::optional<event::Transfer> transfer;
            auto cursor=*s::begin(regs(),reg(Reg_SR));
            start(0x5fbab);
            unsigned invocationFrames=0,steps=0;
            while(cursor.phase!=s::Phase::done){
                // A resumed invocation can age all one hundred cache rows.
                require(++steps<=100+2*total+16,"retained partial cache exceeded stage bound");
                const auto before=cursor;
                const auto old=m;
                const bool firstFrameBudget=invocation==0&&invocationFrames==1&&before.phase==s::Phase::frameBudget;
                if(pause&&firstFrameBudget&&!timed){
                    // The clock-disabled partial-read cohort authors the
                    // producer distance; the clocked cohort uses actual R7.
                    wr(Reg_R7,0x4a000+((unsigned(x[0x55247])-0x4a000+0x800+3840)&0x1fff));
                }
#if DSP56300_DEBUGGER
                if(entryClock&&pause&&invocation==0&&sourceFrames==0&&before.phase==s::Phase::frame)
                    planSpectrumArrival();
#endif
                require(nativeStep(m,cursor)==s::Status::applied,"retained native cache prefix rejected");
                commit(result->plan.writes);m=result->plan.manager;publish(m);cursor=result->cursor;
#if DSP56300_DEBUGGER
                if(timed&&pause&&invocation==0&&sourceFrames==0&&before.phase==s::Phase::frame){
                    require(result->frame.has_value(),"missing first FFT plan");
                    clockedFrame(cursor,unsigned(x[sourceRow+1]),result->frame->outputCursor);
                    ++frames;++sourceFrames;++invocationFrames;
                }else
#endif
                    advanceOriginal(before,cursor,sourceFrames,invocationFrames);
                if(result->frame&&sourceFrames==1)firstFrameEnd=result->frame->outputCursor;
                if(auto issued=event::issued(old,m))transfer=issued;
                compare("retained budget prefix",arm,true);
                compareBoundary(cursor,"retained budget registers",arm);
                if(timed&&firstFrameBudget){
                    const auto expected=pause?s::Phase::restorePause:s::Phase::frame;
                    require(cursor.phase==expected&&reg(Reg_R7)==(pause?0x4a000u:0x4a800u),
                            "actual sync did not change the original next-frame budget decision");
                    std::cout<<"first_frame_budget clocked="<<pause<<" r7="<<std::hex<<reg(Reg_R7)
                             <<" reader="<<x[0x55247]<<" peak="<<x[0x55249]<<" original_next_pc="<<dsp.getPC().var
                             <<std::dec<<" paused="<<(cursor.phase==s::Phase::restorePause)<<'\n';
                }
            }
            while(m.dma.token()){
                require(transfer.has_value(),"lost retained cache DMA");
                const auto old=m;
                complete(m,*transfer,arm);
                transfer=event::issued(old,m);
            }
            cpuService(m,arm);
            const unsigned current=unsigned(x[sourceRow+1]);
            require(current>=heapBase&&current<heapBase+heapWords&&(!definition||current==definition),
                    "allocated definition did not survive cache resume");
            definition=current;
            equal("original retained definition",arm,sourceRow+1,int(definition),get(MemArea_X,sourceRow+1));
            if(pause&&invocation==0){
                require(cursor.completion==s::Completion::budget&&sourceFrames==1,"expected exactly one published source frame");
                equal("active paused definition",arm,0x5fba8,int(definition),x[0x5fba8]);
                equal("remaining paused frames",arm,0x5fba5,int(total-1),x[0x5fba5]);
                const unsigned payloadEnd=definition+unsigned(x[definition+1]);
                require(firstFrameEnd==definition+45+unsigned(x[definition+4])&&firstFrameEnd<payloadEnd,
                        "unexpected first-frame publication boundary");
                require(std::any_of(x.begin()+definition+45,x.begin()+firstFrameEnd,[](int w){return w!=0;})&&
                        std::all_of(x.begin()+firstFrameEnd,x.begin()+payloadEnd,[](int w){return w==0;}),
                        "paused data did not retain the authored unwritten heap contents");
                paused=probe(definition,firstFrameEnd,timed?"scheduled_esai_pause":"authored_pause");
                require(paused.nonzero[0]&&paused.nonzero[1]&&!paused.nonzero[2],"partial sampler did not expose first-frame availability");
                // At phase zero the last selection reads the center of its
                // late frame. Alter one unpublished word between otherwise
                // identical visits, then restore it before cache resume.
                const unsigned changed=unsigned(y[0x35]+(y[0x37]?y[0x39]:0));
                require(changed>=firstFrameEnd&&changed<payloadEnd&&x[changed]==0,
                        "causal intervention requires an unpublished sample");
                both(c::Space::x,changed,0x300000);
                const Probe intervention=probe(definition,firstFrameEnd,"unpublished_word_intervention");
                both(c::Space::x,changed,0);
                require(paused.output[0]==intervention.output[0]&&paused.output[1]==intervention.output[1]&&
                        paused.output[2]!=intervention.output[2],"original sampler did not consume the changed unpublished word");
                const Probe restored=probe(definition,firstFrameEnd,"unpublished_word_restored");
                require(paused.output==restored.output,"restoring the unpublished word did not restore sampling");
                virion::ti2::graph_budget::RingMeter meter;
                meter.peak55249=x[0x55249];
                auto reader=x[0x55247];
                require(meter.advance(reader),"original reader could not advance");
                x[0x55247]=reader;x[0x55249]=meter.peak55249;
                start(0x55284);run(0x1e02);
                wr(Reg_R7,0x4a000+((unsigned(reader)-0x4a000+0x800)&0x1fff));
                compare("retained reader before resume",arm,true);
            }else{
                require(cursor.completion==s::Completion::idle&&sourceFrames==total,"retained cache did not decode every actual source frame");
                equal("cleared active definition",arm,0x5fba8,0,x[0x5fba8]);
            }
        }
        const Probe full=probe(definition,firstFrameEnd,pause?"resumed":"uninterrupted");
        require(full.nonzero[0]&&full.nonzero[1]&&full.nonzero[2],"full sampler did not expose all positions");
        const auto payloadBegin=x.begin()+definition+45;
        const auto payloadEnd=x.begin()+definition+unsigned(x[definition+1]);
        if(!pause){
            uninterruptedDefinition=definition;
            uninterruptedFrameEnd=firstFrameEnd;
            uninterruptedBank.assign(payloadBegin,payloadEnd);
            uninterruptedAudio=full.output;
        }else{
            require(definition==uninterruptedDefinition&&firstFrameEnd==uninterruptedFrameEnd&&
                    std::equal(payloadBegin,payloadEnd,uninterruptedBank.begin(),uninterruptedBank.end()),
                    "resumed and uninterrupted packed-source decoding differ");
            require(full.output==uninterruptedAudio,"resumed and uninterrupted original sampling differ");
            require(paused.output[0]==full.output[0]&&paused.output[1]!=full.output[1]&&paused.output[2]!=full.output[2],
                    "partial publication did not isolate affected frame positions");
        }
    }
    std::cout<<"PASS retained partial cache "<<(timed?"scheduled_budget_pauses=":"authored_budget_pauses=")
             <<pauses<<" fft_frames="<<frames
             <<" genuine_irqs="<<irqs<<" exact_checks="<<checks<<" resumed_payload_words="<<uninterruptedBank.size()<<'\n';
    return 0;
 }
 for(unsigned id=0;id<100;++id){auto m=manager();m.free.total=heapWords;m.free.entries[0]={heapBase,int(heapWords)};install(m);for(unsigned i=0;i<heapWords;++i)both(c::Space::x,heapBase+i,0);both(c::Space::y,0x5fbd1,2);
  both(c::Space::x,0x71000,int(id*65536));c::Lookup request;c::Writes requested;if(c::lookup(int(id*65536),read,requested,request)!=c::Status::applied||request.queued!=(id!=0))throw std::runtime_error("request");commit(requested);wr(Reg_R0,0x71000);start(0x5fc06);run(0x1e02);compare("request",id,false);
  unsigned sourceFrames=0,loops=0;bool finished=false;std::optional<event::Transfer> transfer;
  while(!finished){if(++loops>256)throw std::runtime_error("invocation loop");++invocations;auto cursor=*s::begin(regs(),reg(Reg_SR));start(0x5fbab);unsigned invocationFrames=0;
   while(cursor.phase!=s::Phase::done){const auto before=cursor;const auto old=m;
    if(before.phase==s::Phase::frameBudget&&invocationFrames&&invocationFrames%3==0)wr(Reg_R7,0x4a000+((unsigned(x[0x55247])-0x4a000+0x800+3840)&0x1fff));
    const auto status=nativeStep(m,cursor);if(status!=s::Status::applied){std::cerr<<"service status="<<unsigned(status)<<" phase="<<unsigned(before.phase)<<" id="<<id<<'\n';throw std::runtime_error("full native admission");}
    bool touchedHeap=false;for(unsigned i=0;i<result->plan.writes.size();++i){const auto at=result->plan.writes.at(i)->address;if(at>=heapBase&&at<heapBase+heapWords)touchedHeap=true;}
    commit(result->plan.writes);m=result->plan.manager;publish(m);cursor=result->cursor;
    advanceOriginal(before,cursor,sourceFrames,invocationFrames);
    if(const auto issued=event::issued(old,m))transfer=issued;compare("fullPrefix",id,touchedHeap);compareBoundary(cursor,"fullPrefixRegisters",id);if(m.dma.token())compareDma(m,"fullPrefixDMA",id);
   }
   while(m.dma.token()){if(!transfer)throw std::runtime_error("frame lost DMA");const auto previous=m;complete(m,*transfer,id);transfer=event::issued(previous,m);}
   cpuService(m,id);compare("fullInvocation",id,true);
   if(cursor.completion==s::Completion::idle)finished=true;
   else {virion::ti2::graph_budget::RingMeter meter;meter.peak55249=x[0x55249];auto reader=x[0x55247];if(!meter.advance(reader))throw std::runtime_error("reader advance");x[0x55247]=reader;x[0x55249]=meter.peak55249;start(0x55284);run(0x1e02);wr(Reg_R7,0x4a000+((unsigned(reader)-0x4a000+0x800)&0x1fff));compare("reader",id,false);}
  }
  equal("frames",id,0,int(sourceFrames),id?get(MemArea_X,unsigned(x[0x5ff2b+2*id])+1):0);
  c::Lookup hit;if(c::lookup(int(id*65536),read,requested,hit)!=c::Status::applied||hit.queued||hit.definition!=(id?unsigned(x[0x5ff2c+2*id]):0x5fb87u))throw std::runtime_error("cache hit");commit(requested);wr(Reg_R0,0x71000);start(0x5fc06);run(0x1e02);equal("hitDefinition",id,0,int(hit.definition),int(reg(Reg_R0)));compare("cacheHit",id,true);++sources;
 }
 // Actual checked-null metadata allocation after both successful low
 // allocations. The service must restore/free and return, retaining pending DMA.
 {
  const unsigned id=1;const unsigned source=unsigned(x[0x5ff2b+2*id]);
  const auto exponent=unsigned(x[source]),sourceCount=unsigned(x[source+1]);
  if(exponent>16||!sourceCount)throw std::runtime_error("failure source header");
  const unsigned words=(sourceCount<<exponent)+3;
  auto m=manager();m.free.total=int(0xe00+words);m.free.entries[0]={heapBase,int(0xe00+words)};install(m);
  both(c::Space::y,0x5fbd1,2);both(c::Space::x,0x71000,int(id*65536));
  c::Lookup request;c::Writes requested;if(c::lookup(int(id*65536),read,requested,request)!=c::Status::applied||!request.queued)throw std::runtime_error("failure request");commit(requested);wr(Reg_R0,0x71000);start(0x5fc06);run(0x1e02);
  auto cursor=*s::begin(regs(),reg(Reg_SR));start(0x5fbab);unsigned sourceFrames=0,invocationFrames=0,steps=0;
  while(cursor.phase!=s::Phase::done){if(++steps>32)throw std::runtime_error("failure steps");const auto before=cursor;
   if(nativeStep(m,cursor)!=s::Status::applied)throw std::runtime_error("failure native admission");
   commit(result->plan.writes);m=result->plan.manager;publish(m);cursor=result->cursor;
   advanceOriginal(before,cursor,sourceFrames,invocationFrames);compare("allocationFailure",id,true);compareBoundary(cursor,"allocationFailureRegisters",id);if(m.dma.token())compareDma(m,"allocationFailureDMA",id);
  }
  if(cursor.completion!=s::Completion::allocationFailure||sourceFrames||!m.dma.token())throw std::runtime_error("failure completion");
 }
 std::cout<<"PASS canonical full-register cache service budget_cases="<<budgetCases<<" age_rows="<<ageRows<<" genuine_irqs="<<irqs<<" cpu_services="<<cpuServices<<" sources="<<sources<<" frames="<<frames<<" invocations="<<invocations<<" pauses="<<pauses<<" checked_allocation_failures=1 native_prefixes="<<nativePrefixes<<" native_allocations=0 exact_checks="<<checks<<" max_error=0\n";
 }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
