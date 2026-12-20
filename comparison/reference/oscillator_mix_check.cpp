#include "virion/ti2_oscillator_mix.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv) {
 if(argc!=3)return 2;std::ifstream input(argv[1]);virion::ti2::OscillatorTables t;
 if(!virion::ti2::loadOscillatorTables(input,t)||!t.hasMix)return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
 Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream program(std::string(argv[2])+"-p.bin",std::ios::binary);
 for(const auto range:{std::pair<unsigned,unsigned>{0x1b4,0x1c8},{0x4fca2,0x4fcb6}}) {
  program.seekg(range.first*4);
  for(unsigned a=range.first;a<range.second;++a){unsigned v=0;for(unsigned b=0;b<4;++b){const int c=program.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 }
 const auto put=[&](EMemArea m,unsigned a,int32_t v){memory.set(m,a,unsigned(v)&0xffffff);};
 const auto get=[&](EMemArea m,unsigned a){return virion::ti2::OscillatorRandom::wrap(memory.get(m,a));};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 for(unsigned j=0;j<3;++j){put(MemArea_X,0xb2a+j,t.mixProfile[2*j]);put(MemArea_Y,0xb2a+j,t.mixProfile[2*j+1]);}
 std::mt19937 random(330094);
 for(unsigned test=0;test<32896;++test) {
  const int32_t raw=test<128?int32_t(test*65536):int32_t(random()%0x7f0001);
  const int32_t level=test<128?0x1fffff:int32_t(random()&0x7fffff);
  wr(Reg_SR,0);wr(Reg_SP,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);wr(Reg_R1,0x74000);wr(Reg_R4,0x74169);
  put(MemArea_X,0x73fff,level);dsp.writeReg(Reg_A,TReg56(uint64_t(raw)*(uint64_t{1}<<24)));wr(Reg_Y0,unsigned(raw));dsp.setPC(0x4fca2);
  unsigned steps=0;while(dsp.getPC().var!=0x4fcb6&&steps++<100)dsp.execInterpreter();if(dsp.getPC().var!=0x4fcb6)return 2;
  const auto expected=virion::ti2::oscillatorMixAmplitudes(t,raw,level);
  if(expected[0]!=get(MemArea_X,0x74000)||expected[1]!=get(MemArea_Y,0x74169)||virion::ti2::oscillatorMixCoordinate(raw)!=get(MemArea_Y,0x74168)) {
   std::cerr<<"Oscillator balance mismatch case="<<test<<" raw="<<std::hex<<raw<<" expected="<<expected[0]<<','<<expected[1]<<" actual="<<get(MemArea_X,0x74000)<<','<<get(MemArea_Y,0x74169)<<'\n';return 1;
  }
 }
 std::cout<<"PASS: all128 raw oscillator balances and32768 fractional controls/levels,65792 exact gain words and32896 coordinates\n";
}
