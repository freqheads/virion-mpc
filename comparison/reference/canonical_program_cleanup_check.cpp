#include "virion/ti2_canonical_program_cleanup.hpp"
#include "virion/ti2_canonical_program_supervisor.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <algorithm>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <vector>
using namespace dsp56k;namespace p=virion::ti2::canonical_program_cleanup;
int main(int argc,char**argv){try{
 if(argc!=2)return 2;DefaultMemoryValidator validator;Peripherals56367 py;Peripherals56362 px(&py);Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 {std::ifstream stream(argv[1]);unsigned area,address,value;while(stream>>std::hex>>area>>address>>value)memory.set(EMemArea(area),address,value);if(!stream.eof())return 2;}
 const auto put=[&](EMemArea area,unsigned at,int value){memory.set(area,at,unsigned(value)&0xffffffu);};
 const auto get=[&](EMemArea area,unsigned at){return int(dsp_lab::sign_extend(memory.get(area,at),24));};
 const auto wr=[&](EReg reg,unsigned value){if(!dsp.writeReg(reg,TReg24(value&0xffffffu)))throw std::runtime_error("register write");};
 const auto reg=[&](EReg reg){TReg24 value;if(!dsp.readReg(reg,value))throw std::runtime_error("register read");return unsigned(value.var);};
 std::mt19937 random(0x53e1401);const auto word=[&](){return int(dsp_lab::sign_extend(random()&0xffffffu,24));};
 std::vector<int> x(0xc0000),y(0x20000),code(0x20000),expectedX(x.size()),expectedY(y.size()),expectedCode(code.size());
 using Journal=dsp_lab::runtime::IndexedWriteJournal<int,unsigned,8192>;
 auto journal=std::make_unique<Journal>(), cleanupJournal=std::make_unique<Journal>();
 std::uint64_t checks=0,scenarios=0,retirements=0;
 for(unsigned test=0;test<768;++test){
  const unsigned entry=std::array<unsigned,12>{{0x51acd,0x56261,0x55add,0x548be,0x54691,0x5c85e,0x5c867,0x55132,0x542eb,0x54bfc,0x54bfd,0x542b8}}[(test/16)%12];
  p::Registers input;input.m.fill(test&128?0x12ffff:0xffffff);for(unsigned i=0;i<8;++i){input.r[i]=0x74000+(random()&255);input.n[i]=random()&0xffffffu;}
  if(entry==0x51acd||entry==0x56261||entry==0x542b8)input.m[5]=std::array<unsigned,4>{{0xffffff,0x7f,0x1ff,0xbff}}[test%4];
  input.r[1]=test&1?0x1f38:0x70000;input.x0=word();input.x1=word();input.y0=word();input.y1=word();input.a=p::I(word())*0x1000000+(random()&0xffffffu);input.b=p::I(word())*0x1000000+(random()&0xffffffu);
  for(unsigned at=0x1f38;at<0x1f8c;++at)put(MemArea_X,at,0);
  put(MemArea_X,0x54131,0x74000);put(MemArea_X,0x54132,0x70000);put(MemArea_X,0x54133,0x70000);
  put(MemArea_X,0x1f38,test&2?0:0x74000);put(MemArea_X,0x1f39,test&4?0:0x75000);put(MemArea_X,0x74001,0x70000);put(MemArea_X,0x75000,0x70000);
  put(MemArea_X,0x5412f,word());put(MemArea_X,0x54130,word());put(MemArea_X,0x1f3b,test&8?0x20000:0x50000);put(MemArea_X,0x1f3a,test&32?0x100000:0);
  const unsigned part=test&8?0x2000:0x82040;put(MemArea_X,0x1f76,int(part));put(MemArea_X,part+0x126,test&64?0:0x70000);
  const unsigned wanted=entry==0x56261||(entry==0x542b8&&(test&32))?part:input.r[1];
  for(unsigned row=0;row<16;++row)for(unsigned field=0;field<7;++field)put(MemArea_Y,0x49951+7*row+field,field==2?(test%3==0||row%3==test%3?int(wanted):0x71000):word());
  put(MemArea_X,0x53b03,0x53983);put(MemArea_X,0x53b04,0x53985);put(MemArea_X,0x53b05,0x53b03);put(MemArea_X,0x53b06,0x10000);put(MemArea_X,0x53983,0x90000);put(MemArea_X,0x53984,0x10000);
  for(unsigned at=0x53b07;at<=0x53b0d;++at)put(MemArea_X,at,0);
  put(MemArea_Y,0x4d,word());put(MemArea_Y,0x16,1);
  const unsigned nine=test%4,three=(test/4)%4;put(MemArea_X,0x1f62,nine?0x76000:0);put(MemArea_X,0x76000,0x77000);
  for(unsigned row=0;row<nine;++row)for(unsigned field=0;field<9;++field)put(MemArea_X,0x77000+32*row+field,field?word():row+1<nine?int(0x77000+32*(row+1)):0);
  put(MemArea_X,0x1f53,three?0x78000:0);
  for(unsigned row=0;row<three;++row)for(unsigned field=0;field<3;++field)put(MemArea_X,0x78000+32*row+field,field?word():row+1<three?int(0x78000+32*(row+1)):0);
  put(MemArea_X,0x545fb,test&16?0x70000:0x71000);put(MemArea_X,0x5cc3e,test&16?0x70000:0x71000);put(MemArea_X,0x5cc3f,word());
  put(MemArea_X,0x5c69c,test%3?1:0);put(MemArea_X,0x5c69a,test&16?0x70000:0x71000);put(MemArea_X,0x550a5,test&16?0x70000:0x71000);put(MemArea_X,0x550a4,word());put(MemArea_X,0x54ba0,test&16?0x70000:0x71000);
  put(MemArea_X,0x53c5c,test%3==1?0x70000:0);put(MemArea_X,0x53c5d,test%3==2?0x70000:0);put(MemArea_X,0x53c55,0x4a00b);put(MemArea_X,0x53c57,0x4c000);
  for(unsigned at=0;at<0x3f;++at)put(MemArea_X,0x70000+at,get(MemArea_X,0x1f38+at));
  if(!dsp.memWrite(MemArea_X,0xffffe0,0))throw std::runtime_error("DMA control setup");
  const int beforeControl=int(dsp_lab::sign_extend(px.getDMA().getDCR(3),24));int expectedControl=beforeControl;
  wr(Reg_SR,0x300);wr(Reg_LA,0x12345);wr(Reg_LC,7);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(char(0))))throw std::runtime_error("SC setup");
  for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),input.r[i]);wr(EReg(Reg_N0+i),input.n[i]);wr(EReg(Reg_M0+i),input.m[i]);}
  wr(Reg_X0,unsigned(input.x0));wr(Reg_X1,unsigned(input.x1));wr(Reg_Y0,unsigned(input.y0));wr(Reg_Y1,unsigned(input.y1));dsp.writeReg(Reg_A,TReg56(std::uint64_t(input.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(input.b)&0xffffffffffffffULL));
  dsp.memWriteP(0x1ef0,0xbf080);dsp.memWriteP(0x1ef1,entry);
  for(unsigned i=0;i<x.size();++i)x[i]=get(MemArea_X,i);for(unsigned i=0;i<y.size();++i){y[i]=get(MemArea_Y,i);code[i]=get(MemArea_P,i);}expectedX=x;expectedY=y;expectedCode=code;
  const auto read=[&](p::Space area,unsigned at)->std::optional<int>{if(area==p::Space::x&&at==0xffffe0)return beforeControl;if(at>=x.size())return {};return area==p::Space::x||at>=y.size()?x[at]:y[at];};
  auto native=input;journal->clear();virion::ti2::canonical_program_supervisor::Reject dependencies;const auto result=virion::ti2::canonical_program_supervisor::process(entry,native,read,*journal,dependencies);
  if(!result){std::cerr<<"rejected test="<<test<<" entry="<<std::hex<<entry<<" status="<<int(result.status)<<" endpoint="<<result.endpoint<<'\n';return 1;}
  const unsigned stop=0x1ef2;
  for(unsigned i=0;i<journal->size();++i){const auto e=*journal->at(i);const auto area=e.address>>24,at=e.address&0xffffffu;if(area==0&&at==0xffffe0)expectedControl=e.value;else (area==2?expectedCode:area==1?expectedY:expectedX).at(at)=e.value;}
  std::optional<p::RetiredProgram> nativeRetired,originalRetired;
  if(entry==0x542b8){
   auto cleanup=input;
   cleanupJournal->clear();
   const auto metadata=p::process(entry,cleanup,read,*cleanupJournal);
   if(!metadata||!metadata.retiredProgram||cleanupJournal->size()!=journal->size())
    throw std::runtime_error("native cleanup retirement witness missing");
   nativeRetired=metadata.retiredProgram;
  }
  dsp.setPC(0x1ef0);
  unsigned steps=0,contextReturn=0;
  while(unsigned(dsp.getPC().var)!=stop&&steps++<2000000){
   const auto pc=unsigned(dsp.getPC().var);
   if(entry==0x542b8&&!originalRetired){
    if(pc==0x5430b)contextReturn=reg(Reg_SSH);
    if(contextReturn&&pc==contextReturn)
     originalRetired=p::RetiredProgram{unsigned(get(MemArea_X,0x54133)),get(MemArea_X,0x1f3a)};
   }
   dsp.execInterpreter();
  }
  if(unsigned(dsp.getPC().var)!=stop)throw std::runtime_error("watchdog");
  if(entry==0x542b8){
   if(!originalRetired||nativeRetired->program!=originalRetired->program||
      nativeRetired->identity!=originalRetired->identity||get(MemArea_X,0x54133)!=0)
    throw std::runtime_error("retirement address or identity differs from the original cleanup");
   ++retirements;
  }
  const auto check=[&](EMemArea area,unsigned at,int predicted){++checks;const auto actual=get(area,at);if(actual!=predicted){std::cerr<<"memory test="<<test<<" entry="<<std::hex<<entry<<" area="<<unsigned(area)<<" address="<<at<<" native="<<predicted<<" original="<<actual<<'\n';throw std::runtime_error("memory mismatch");}};
  for(unsigned i=0;i<x.size();++i)check(MemArea_X,i,expectedX[i]);for(unsigned i=0;i<y.size();++i){check(MemArea_Y,i,expectedY[i]);check(MemArea_P,i,expectedCode[i]);}
  if(int(dsp_lab::sign_extend(px.getDMA().getDCR(3),24))!=expectedControl)throw std::runtime_error("DMA control mismatch");++checks;
  for(unsigned i=0;i<8;++i)for(unsigned bank=0;bank<3;++bank){++checks;const auto wanted=bank==0?native.r[i]:bank==1?native.n[i]:native.m[i];const auto actual=reg(EReg((bank==0?Reg_R0:bank==1?Reg_N0:Reg_M0)+i));if(actual!=wanted){std::cerr<<"register test="<<test<<" bank="<<bank<<" index="<<i<<" native="<<std::hex<<wanted<<" original="<<actual<<'\n';return 1;}}
  const std::array<int,4> data{{native.x0,native.x1,native.y0,native.y1}};for(unsigned i=0;i<4;++i){++checks;if(data[i]!=int(dsp_lab::sign_extend(reg(EReg(Reg_X0+i)),24)))throw std::runtime_error("data register mismatch");}
  for(unsigned i=0;i<2;++i){++checks;TReg56 value;dsp.readReg(i?Reg_B:Reg_A,value);const auto actual=dsp_lab::sign_extend(value.var,56),wanted=i?native.b:native.a;if(actual!=wanted){std::cerr<<"accumulator test="<<test<<" index="<<i<<" native="<<std::hex<<wanted<<" original="<<actual<<'\n';return 1;}}
  TReg5 sc;if(!dsp.readReg(Reg_SC,sc)||unsigned(sc.var)!=0||reg(Reg_SP)!=0||reg(Reg_LA)!=0x12345||reg(Reg_LC)!=7||dsp.hasPendingInterrupts())throw std::runtime_error("stack/loop return mismatch");++scenarios;
 }
 std::cout<<"PASS native cleanup CPU bodies, part matrix clear, small synchronous list frees, inactive DMA-control write, empty deferred chains and program unlink; full physical P/X/Y and R/N/M/data/accumulators scenarios="<<scenarios<<" retired_programs="<<retirements<<" checks="<<checks<<" max_error=0\n";
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
