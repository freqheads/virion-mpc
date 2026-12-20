#include "virion/ti2_envelope_tables.hpp"
#include <stdexcept>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
using namespace dsp56k;
int main(int argc,char** argv){
 if(argc!=3){std::cerr<<"Usage: ti2-filter-envelope-controls-check private-tables private-program.words\n";return 2;}
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream program(argv[2]);unsigned address,word;
 while(program>>std::hex>>address>>word)memory.set(MemArea_P,address,word);
 virion::ti2::EnvelopeTables tables;std::ifstream f(argv[1]);
 if(!virion::ti2::loadEnvelopeTables(f,tables)||!tables.hasSustainSlope||!program.eof())return 2;
 for(unsigned i=0;i<37;++i)memory.set(MemArea_Y,0x4696d+i,unsigned(tables.decay[i]));
 auto wr=[&](EReg reg,unsigned v){if(!dsp.writeReg(reg,TReg24(v)))throw std::runtime_error("Register write failed");};
 for(unsigned rate:{0x3e8000u,0x4406f7u})for(unsigned raw=0;raw<128;++raw){
  for(unsigned kind=0;kind<5;++kind){
   wr(Reg_SR,0);for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
   wr(Reg_R1,0x74040);wr(Reg_R4,0x741a9);dsp.writeReg(Reg_A,TReg56(uint64_t(raw)<<40));wr(Reg_Y0,raw<<16);
   memory.set(MemArea_X,0x484b5,rate);unsigned start=0,stop=0,addr=0;
   if(kind==0){start=0x4f40c;stop=0x4f41c;addr=0x74006;}
   if(kind==1){start=0x4f4a5;stop=0x4f446;addr=0x74007;}
   if(kind==2){start=0x4f4a8;stop=0x4f4b0;addr=0x74007;}
   if(kind==3){start=0x4f4b4;stop=0x4f468;addr=0x74008;}
   if(kind==4){start=0x4f4b8;stop=0x4f4a4;addr=0x7400a;}
   dsp.setPC(start);unsigned steps=0;while(dsp.getPC().var!=stop && ++steps<300)dsp.execInterpreter();
   if(dsp.getPC().var!=stop){std::cerr<<"Path failed "<<kind<<' '<<raw<<' '<<std::hex<<dsp.getPC().var<<'\n';return 2;}
   auto actual=memory.get(kind==2?MemArea_Y:MemArea_X,addr+(kind==2?0x169:0));if(actual&0x800000)actual|=0xff000000;
   int32_t expected=0;
   if(kind==0)expected=virion::ti2::filterAttackCoefficient(tables,raw,rate);
   if(kind==1||kind==4)expected=virion::ti2::fallingCoefficient(tables,raw,rate);
   if(kind==2)expected=virion::ti2::filterSustainTarget(raw);
   if(kind==3)expected=virion::ti2::sustainSlopeCoefficient(tables,raw,rate);
   if(expected!=int32_t(actual)){std::cerr<<"Mismatch rate "<<std::hex<<rate<<std::dec<<" kind "<<kind<<" raw "<<raw<<" expected "<<expected<<" actual "<<int32_t(actual)<<'\n';return 1;}
  }
 }
 std::cout<<"PASS 1280 filter-envelope words across both sample rates\n";
}
