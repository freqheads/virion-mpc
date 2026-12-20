#include "virion/ti2_wavetable_phase.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
using namespace dsp56k;
int main(int argc,char** argv){
 if(argc!=2&&argc!=3)return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream image(std::string(argv[1])+"-p.bin",std::ios::binary);image.seekg(0x17db*4);
 for(unsigned a=0x17db;a<0x185e;++a){unsigned v=0;for(unsigned b=0;b<4;++b){int c=image.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 for(const auto range:{std::pair<unsigned,unsigned>{0x1bd,0x1c2},{0x566f1,0x566fb}}) {
  image.seekg(range.first*4);for(unsigned a=range.first;a<range.second;++a){unsigned v=0;for(unsigned b=0;b<4;++b){int c=image.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 }
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 const auto put=[&](EMemArea m,unsigned a,int32_t v){memory.set(m,a,unsigned(v)&0xffffff);};
 const auto get=[&](EMemArea m,unsigned a){return virion::ti2::OscillatorRandom::wrap(memory.get(m,a));};
 for(unsigned raw=0;raw<128;++raw) {
  wr(Reg_SR,0);wr(Reg_R1,0x71000);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
  put(MemArea_X,0x7100f,int32_t(raw<<16));put(MemArea_Y,0x16,1);dsp.setPC(0x566f1);unsigned steps=0;
  while(dsp.getPC().var!=0x566fb&&steps++<40)dsp.execInterpreter();
  if(dsp.getPC().var!=0x566fb||get(MemArea_X,0x566be)!=virion::ti2::wavetableInitialPhase(raw,1)||get(MemArea_X,0x566b7)!=virion::ti2::wavetableInitialPhase(raw)){std::cerr<<"Initial phase setter mismatch "<<raw<<'\n';return 1;}
  wr(Reg_SR,0);dsp.writeReg(Reg_A,TReg56(uint64_t(raw)<<40));dsp.setPC(0x1bd);steps=0;
  while(dsp.getPC().var!=0x1c1&&steps++<20)dsp.execInterpreter();TReg56 value;dsp.readReg(Reg_A,value);
  const auto bits=value.var&((uint64_t{1}<<56)-1);const auto actual=bits&(uint64_t{1}<<55)?int64_t(bits)-(int64_t{1}<<56):int64_t(bits);
  if(dsp.getPC().var!=0x1c1||virion::ti2::filterWord(actual)!=virion::ti2::wavetableFMAmount(raw)){std::cerr<<"FM endpoint setter mismatch "<<raw<<'\n';return 1;}
 }
 std::cout<<"PASS: 128 exact oscillator1/oscillator2 fixed-phase setters and 128 FM endpoint transfers\n";
 std::mt19937 random(1463);const auto word=[&](){return virion::ti2::OscillatorRandom::wrap(random());};unsigned samples=0;
 put(MemArea_Y,0x27,0);
 const int32_t modes[]={-1,0,1,2,65536,131072,3};
 for(unsigned test=0;test<32768;++test){
  const unsigned frames=16u<<(test%6);put(MemArea_Y,0x20,4+test%6);put(MemArea_Y,0x22,frames);put(MemArea_Y,0x24,frames-1);put(MemArea_Y,0x26,frames/2-1);
  virion::ti2::WavetablePhase state;state.phase=word();state.previousAmount=test%9?word():-8388608;state.needsInitialization=test%7==0;
  virion::ti2::OscillatorRandom noise;noise.first=word();noise.second=word();
  const auto increment=word(),amount=test%8?word():0,mode=modes[test%7],phaseControl=test%4?word():0;
  std::array<int32_t,512> input{},expected{};for(auto& v:input)v=word();
  wr(Reg_SR,0);wr(Reg_R3,0x70000);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);
  const int32_t args[]={state.needsInitialization?1:0,0x71000,0x71001,0x71002,0x71003,0x72000,0x73000,state.phase,state.previousAmount,0x1f00};
  for(unsigned j=0;j<10;++j)put(MemArea_X,0x70000+j,args[j]);
  put(MemArea_X,0x71000,phaseControl);put(MemArea_X,0x71001,amount);put(MemArea_X,0x71002,increment);put(MemArea_X,0x71003,mode);put(MemArea_Y,0x4a,noise.first);put(MemArea_Y,0x4b,noise.second);
  for(unsigned j=0;j<frames;++j)put(MemArea_X,0x72000+j,input[j]);
  dsp.setPC(0x17db);unsigned steps=0;while(dsp.getPC().var!=0x1f00&&steps++<16000)dsp.execInterpreter();if(dsp.getPC().var!=0x1f00)return 2;
  state.process(expected,input,increment,amount,mode,phaseControl,noise,frames);
  for(unsigned j=0;j<frames;++j){if(expected[j]!=get(MemArea_X,0x73000+j)){std::cerr<<"Phase mismatch case="<<test<<" mode="<<mode<<" sample="<<j<<" native="<<std::hex<<expected[j]<<" firmware="<<get(MemArea_X,0x73000+j)<<'\n';return 1;}++samples;}
  if(state.phase!=get(MemArea_X,0x70007)||state.previousAmount!=get(MemArea_X,0x70008)||state.needsInitialization!=(get(MemArea_X,0x70000)!=0)||noise.first!=get(MemArea_Y,0x4a)||noise.second!=get(MemArea_Y,0x4b)){std::cerr<<"Phase state mismatch "<<test<<'\n';return 1;}
 }
 std::cout<<"PASS: "<<samples<<" exact wavetable phase/FM samples and 32768 persistent-state transitions\n";
 if(argc==3) {
  std::ifstream capture(argv[2]);std::string line;std::getline(capture,line);unsigned live=0,blocks=0;
  const auto decode=[](uint32_t bits){return virion::ti2::OscillatorRandom::wrap(bits);};
  while(std::getline(capture,line)) {
   std::istringstream row(line);row>>std::hex;unsigned n=0;row>>n;if(!n||n>512)return 2;
   uint32_t c[9]{};for(auto& v:c)row>>v;std::array<int32_t,512> input{},expected{},output{};
   for(unsigned j=0;j<n;++j){uint32_t v=0;row>>v;input[j]=decode(v);}
   for(unsigned j=0;j<n;++j){uint32_t v=0;row>>v;expected[j]=decode(v);}
   uint32_t after[5]{};for(auto& v:after)row>>v;if(!row)return 2;
   virion::ti2::WavetablePhase state;state.needsInitialization=c[0]!=0;state.phase=decode(c[5]);state.previousAmount=decode(c[6]);
   virion::ti2::OscillatorRandom noise;noise.first=decode(c[7]);noise.second=decode(c[8]);
   state.process(output,input,decode(c[3]),decode(c[2]),decode(c[4]),decode(c[1]),noise,n);
   for(unsigned j=0;j<n;++j)if(output[j]!=expected[j]){std::cerr<<"Live phase mismatch block "<<blocks<<" sample "<<j<<'\n';return 1;}
   if(state.phase!=decode(after[0])||state.previousAmount!=decode(after[1])||state.needsInitialization!=(after[2]!=0)||noise.first!=decode(after[3])||noise.second!=decode(after[4]))return 1;
   live+=n;++blocks;
  }
  if(!blocks)return 2;
  std::cout<<"PASS: "<<live<<" exact live phase/FM samples and "<<blocks<<" state transitions\n";
 }

}
