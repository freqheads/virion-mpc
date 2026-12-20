#include "virion/ti2_waves.hpp"
#include "virion/ti2_oscillator_controls.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv) {
 if(argc!=3)return 2;
 std::ifstream input(argv[1]);virion::ti2::WaveLibrary library;
 if(!virion::ti2::loadWaveLibrary(input,library))return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
 Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream program(std::string(argv[2])+"-p.bin",std::ios::binary);program.seekg(0x1000*4);
 for(unsigned a=0x1000;a<0x1f00;++a){unsigned v=0;for(unsigned b=0;b<4;++b){int c=program.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 const auto put=[&](EMemArea area,unsigned a,int32_t v){memory.set(area,a,unsigned(v)&0xffffff);};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 std::mt19937 random(8831);unsigned checked=0,selectors=0;
 for(unsigned id=0;id<100;++id) {
  if(!library.has(id))continue;
  const auto& wave=library.waves[id];constexpr unsigned data=0x80000,header=0x70000,args=0x71000;
  for(unsigned j=0;j<wave.samples.size();++j)put(MemArea_X,data+j,wave.samples[j]);
  put(MemArea_X,header,0x241);put(MemArea_X,header+1,0);put(MemArea_X,header+2,int32_t(wave.frames-1));
  put(MemArea_X,header+3,wave.resample);put(MemArea_X,header+4,wave.stride);
  for(unsigned j=0;j<wave.bands.size();++j){const auto& b=wave.bands[j];put(MemArea_X,header+5+4*j,data+b.center);put(MemArea_X,header+6+4*j,b.scale);put(MemArea_X,header+7+4*j,b.resample);put(MemArea_X,header+8+4*j,b.ceiling);}
  for(unsigned test=0;test<128;++test) {
   const auto increment=int32_t(test<2?(test?1:0):(random()%0x733334));
   const auto position=virion::ti2::expandOscillatorControl(random()%128),sharp=virion::ti2::waveIndexSharpness(library,random()%128);
   wr(Reg_SR,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
   wr(Reg_R0,header);wr(Reg_R3,args);put(MemArea_X,args,0x72000);put(MemArea_X,args+1,0x72001);put(MemArea_X,args+2,0x72002);put(MemArea_X,args+3,0x1f00);
   put(MemArea_X,0x72000,position);put(MemArea_X,0x72001,increment);put(MemArea_X,0x72002,sharp);
   put(MemArea_Y,0x59219,65536);put(MemArea_Y,0x545fd,1);put(MemArea_Y,0x17,0x7fffff);
   dsp.setPC(0x1862);unsigned steps=0;while(dsp.getPC().var!=0x1f00&&steps++<400)dsp.execInterpreter();
   if(dsp.getPC().var!=0x1f00)return 2;
   const auto c=virion::ti2::waveControls(wave,increment,position,sharp);
   if(memory.get(MemArea_Y,0x34)!=unsigned(c.scale)||memory.get(MemArea_Y,0x35)!=data+c.center||memory.get(MemArea_Y,0x37)!=unsigned(c.blend)||memory.get(MemArea_Y,0x38)!=(unsigned(c.ratio)&0xffffff)) {
    std::cerr<<"Selector mismatch id="<<id<<" test="<<test<<" inc="<<std::hex<<increment<<" native ratio="<<c.ratio<<" actual="<<memory.get(MemArea_Y,0x38)<<'\n';return 1;
   }
   ++selectors;
   wr(Reg_R3,args);put(MemArea_X,args,0x72000);put(MemArea_X,args+1,0x72100);put(MemArea_X,args+2,0x1f00);
   put(MemArea_Y,0x27,0);put(MemArea_Y,0x26,31);put(MemArea_Y,0x25,32);
   std::array<int32_t,64> phases{};
   for(unsigned j=0;j<64;++j){const auto bits=random()&0xffffff;phases[j]=bits&0x800000?int32_t(bits)-0x1000000:int32_t(bits);put(MemArea_X,0x72000+j,phases[j]);}
   dsp.setPC(0x18a1);steps=0;while(dsp.getPC().var!=0x1f00&&steps++<4000)dsp.execInterpreter();
   if(dsp.getPC().var!=0x1f00)return 2;
   for(unsigned j=0;j<64;++j) {
    const auto native=virion::ti2::waveSample(wave,phases[j],c),actual=int32_t(memory.get(MemArea_X,0x72100+j));
    if((unsigned(native)&0xffffff)!=unsigned(actual)){std::cerr<<"Sample mismatch id="<<id<<" test="<<test<<" sample="<<j<<" native="<<std::hex<<native<<" actual="<<actual<<'\n';return 1;}
    ++checked;
   }
  }
 }
 std::cout<<"PASS: "<<checked<<" exact randomized TI2 table samples and "<<selectors<<" selector blocks\n";
}
