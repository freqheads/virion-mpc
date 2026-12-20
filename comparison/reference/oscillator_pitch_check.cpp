#include "virion/ti2_oscillators.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv) {
 if(argc!=2)return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
 Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 const auto read=[&](const std::string& path,EMemArea area,unsigned start,unsigned end){std::ifstream in(path,std::ios::binary);in.seekg(start*4);for(unsigned a=start;a<end;++a){unsigned v=0;for(unsigned b=0;b<4;++b){int c=in.get();if(c<0)throw std::runtime_error("Truncated snapshot");v|=unsigned(c)<<(8*b);}memory.set(area,a,v&0xffffff);}};
 const std::string prefix(argv[1]);read(prefix+"-p.bin",MemArea_P,0x1000,0x1f00);read(prefix+"-y.bin",MemArea_Y,0x5ba8a,0x5bacb);
 virion::ti2::OscillatorTables t;for(unsigned j=0;j<65;++j)t.exponential[j]=int32_t(memory.get(MemArea_Y,0x5ba8a+j));
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 std::mt19937 random(4512);
 for(unsigned test=0;test<32768;++test) {
  const int32_t pitch=int32_t(random()%0x900000)-0x300000,rate=0x18b4ec;
  wr(Reg_SR,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
  wr(Reg_R3,0x70000);memory.set(MemArea_X,0x70000,0x70010);memory.set(MemArea_X,0x70001,0x70011);memory.set(MemArea_X,0x70002,0x1f00);
  memory.set(MemArea_X,0x70010,unsigned(pitch)&0xffffff);memory.set(MemArea_Y,0x43,rate);memory.set(MemArea_Y,0x17,0x7fffff);
  for(bool inverse:{false,true}) {
   wr(Reg_R3,0x70000);dsp.setPC(inverse?0x1283:0x1263);unsigned steps=0;
   while(dsp.getPC().var!=0x1f00&&steps++<100)dsp.execInterpreter();
   if(dsp.getPC().var!=0x1f00)return 2;
   const auto expected=virion::ti2::oscillatorPitch(t,pitch,rate,inverse);
   const auto actual=memory.get(MemArea_X,0x70011);
   if((unsigned(expected)&0xffffff)!=actual){std::cerr<<"Mismatch "<<test<<" inverse "<<inverse<<" pitch "<<std::hex<<pitch<<" native "<<expected<<" actual "<<actual<<'\n';return 1;}
  }
 }
 std::cout<<"PASS: 65536 exact oscillator phase increment/period words\n";
}
