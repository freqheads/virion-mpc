#include "virion/ti2_wavetable_phase.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream image(std::string(argv[1])+"-p.bin",std::ios::binary);image.seekg(0x7c9*4);
 for(unsigned a=0x7c9;a<0x7f3;++a){unsigned v=0;for(unsigned b=0;b<4;++b){int c=image.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};const auto put=[&](EMemArea m,unsigned a,int32_t v){memory.set(m,a,unsigned(v)&0xffffff);};
 std::mt19937 random(7135);
 for(unsigned test=0;test<16384;++test){
  const int32_t shape=int32_t(random()&0x7fffff),amplitude=int32_t(random()&0x7fffff),attenuation=int32_t(random()&0x7fffff);const bool quarter=test%2;
  wr(Reg_SR,0);wr(Reg_R1,0x71000);wr(Reg_R4,0x72000);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
  put(MemArea_X,0x71000,amplitude);put(MemArea_X,0x7100d,quarter?1:0);put(MemArea_X,0x71020,0);put(MemArea_Y,0x72127,0);put(MemArea_Y,0x46a55,attenuation);put(MemArea_Y,0x46a50,shape>=0x400000?0x54a:0x559);
  dsp.writeReg(Reg_A,TReg56(uint64_t(int64_t(shape-0x400000)*(int64_t{1}<<24))));wr(Reg_Y1,0x400000);dsp.setPC(0x7c9);unsigned steps=0;
  while(dsp.getPC().var!=0x7f3&&steps++<100)dsp.execInterpreter();if(dsp.getPC().var!=0x7f3)return 2;
  const auto expected=virion::ti2::classicSourceGains(shape,amplitude,attenuation,quarter);
  if((unsigned(expected[0])&0xffffff)!=memory.get(MemArea_Y,0x46a53)||(unsigned(expected[1])&0xffffff)!=memory.get(MemArea_X,0xb1f)){std::cerr<<"Source gain mismatch "<<test<<'\n';return 1;}
 }
 std::cout<<"PASS: 16384 exact classic oscillator spectral/saw gain pairs\n";
}
