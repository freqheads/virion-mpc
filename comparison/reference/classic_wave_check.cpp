#include "virion/ti2_oscillators.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv){
 if(argc!=3)return 2;std::ifstream input(argv[1]);virion::ti2::OscillatorTables t;
 if(!virion::ti2::loadOscillatorTables(input,t)||!t.hasClassic)return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream program(std::string(argv[2])+"-p.bin",std::ios::binary);program.seekg(0x430*4);
 for(unsigned a=0x430;a<0x600;++a){unsigned v=0;for(unsigned b=0;b<4;++b){const int c=program.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 program.seekg(0x4fd07*4);
 for(unsigned a=0x4fd07;a<0x4fd21;++a){unsigned v=0;for(unsigned b=0;b<4;++b){const int c=program.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 for(unsigned j=0;j<t.classicSamples.size();++j)memory.set(MemArea_X,0x40082+j,unsigned(t.classicSamples[j])&0xffffff);
 for(unsigned id=0;id<64;++id){memory.set(MemArea_Y,0x40002+2*id,unsigned(t.classic[id].center+0x820));memory.set(MemArea_Y,0x40003+2*id,unsigned(t.classic[id].scale));}
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};std::mt19937 random(4141);unsigned checked=0;
 constexpr int64_t unit=int64_t{1}<<24;
 for(unsigned id=0;id<64;++id){
  wr(Reg_SR,0);wr(Reg_R1,0x100);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
  wr(Reg_Y0,id<<16);dsp.writeReg(Reg_A,TReg56(uint64_t(id)<<40));dsp.setPC(0x4fd07);unsigned steps=0;
  while(dsp.getPC().var!=0x4fd20&&steps++<100)dsp.execInterpreter();
  if(dsp.getPC().var!=0x4fd20||memory.get(MemArea_X,0x104)!=unsigned(t.classic[id].center+0x400820)||memory.get(MemArea_X,0x105)!=unsigned(t.classic[id].scale)){std::cerr<<"Classic descriptor setter mismatch "<<id<<'\n';return 1;}
 }
 for(unsigned id=0;id<64;++id)for(unsigned test=0;test<4096;++test){
  const auto bits=test<2?(test?0x7fffffu:0x800000u):random()&0xffffffu;const auto phase=bits&0x800000u?int32_t(bits)-0x1000000:int32_t(bits);
  const auto& w=t.classic[id];
  wr(Reg_SR,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
  wr(Reg_R0,0x100);wr(Reg_R1,0x200);wr(Reg_R4,0x300);wr(Reg_R5,0x400);wr(Reg_N0,1);wr(Reg_N1,1);wr(Reg_N4,1);wr(Reg_N5,1);
  wr(Reg_X0,unsigned(w.scale));wr(Reg_X1,0);wr(Reg_Y0,bits);wr(Reg_Y1,0);dsp.writeReg(Reg_A,TReg56(0));
  dsp.writeReg(Reg_B,TReg56(uint64_t(w.center+0x400820)*unit));dsp.setPC(0x4be);unsigned steps=0;
  while(dsp.getPC().var!=0x4d7&&steps++<20)dsp.execInterpreter();if(dsp.getPC().var!=0x4d7)return 2;
  TReg24 actual;dsp.readReg(Reg_A1,actual);const auto expected=virion::ti2::classicSpectralSample(t,id,phase);
  if((unsigned(expected)&0xffffff)!=actual.var){std::cerr<<"Classic sample mismatch id="<<id<<" phase="<<std::hex<<bits<<" native="<<expected<<" firmware="<<actual.var<<'\n';return 1;}++checked;
 }
 std::cout<<"PASS: "<<checked<<" exact classic spectral samples and 64 descriptor setters\n";
}
