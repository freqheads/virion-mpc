#include "virion/ti2_oscillator_controls.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv) {
 if(argc!=2){std::cerr<<"Usage: ti2-oscillator-controls-check private-program.words\n";return 2;}
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream image(argv[1]);unsigned address,word;
 while(image>>std::hex>>address>>word)memory.set(MemArea_P,address,word);
 if(!image.eof())return 2;
 const auto wr=[&](EReg reg,unsigned v){if(!dsp.writeReg(reg,TReg24(v)))throw std::runtime_error("Register write failed");};
 const auto put=[&](EMemArea area,unsigned a,int32_t v){memory.set(area,a,unsigned(v)&0xffffff);};
 const auto run=[&](unsigned start,unsigned end){dsp.setPC(start);unsigned steps=0;while(dsp.getPC().var!=end&&++steps<80)dsp.execInterpreter();return dsp.getPC().var==end;};
 for(unsigned raw=0;raw<128;++raw){
  wr(Reg_SR,0);dsp.writeReg(Reg_A,TReg56(uint64_t(raw)<<40));wr(Reg_R1,0x74000);
  if(!run(0x4fc50,0x4fc52)||memory.get(MemArea_X,0x74001)!=unsigned(virion::ti2::expandOscillatorControl(raw)))return 1;
  dsp.writeReg(Reg_A,TReg56(uint64_t(raw)<<40));
  if(!run(0x4fc5f,0x4fc61)||memory.get(MemArea_X,0x74006)!=unsigned(virion::ti2::expandOscillatorControl(raw)))return 1;
 }
 std::mt19937 random(3661);
 const auto signedRandom=[&](){auto v=random()&0xffffffu;return v&0x800000u?int32_t(v)-0x1000000:int32_t(v);};
 for(unsigned i=0;i<32768;++i){
  int32_t dbase=signedRandom(),d0=signedRandom(),d1=signedRandom(),m0=signedRandom(),m1=signedRandom();
  int32_t sbase=signedRandom(),s0=signedRandom(),s1=signedRandom(),s2=signedRandom(),sm0=signedRandom(),sm2=signedRandom();
  wr(Reg_SR,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
  wr(Reg_R1,0x74000);wr(Reg_R4,0x75000);
  put(MemArea_X,0x74001,dbase);put(MemArea_X,0x74003,d0);put(MemArea_X,0x74002,d1);
  put(MemArea_X,0x1f81,m0);put(MemArea_Y,0xc,m1);
  put(MemArea_X,0x74006,sbase);put(MemArea_X,0x74007,s0);put(MemArea_Y,0x75007,s1);put(MemArea_X,0x74008,s2);
  put(MemArea_Y,0xb,sm0);put(MemArea_Y,0xd,sm2);
  if(!run(0x5671f,0x56737))return 1;
  const auto density=virion::ti2::oscillatorDensityControl(dbase,d0,d1,m0,m1);
  const auto spread=virion::ti2::oscillatorSpreadControl(sbase,s0,s1,s2,sm0,m0,sm2);
  if((unsigned(density)&0xffffff)!=memory.get(MemArea_X,0x566b3)||
     (unsigned(spread)&0xffffff)!=memory.get(MemArea_X,0x566b4)){
   std::cerr<<"Advanced oscillator control mismatch at case "<<i<<'\n';return 1;
  }
 }
 std::cout<<"PASS: 256 density/spread setter words and 32768 randomized control pairs (65536 exact words)\n";
}
