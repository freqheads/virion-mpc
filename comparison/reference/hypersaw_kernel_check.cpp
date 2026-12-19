#include "virion/ti2_oscillators.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv) {
 if(argc!=3&&argc!=4)return 2;
 std::ifstream input(argv[1]);virion::ti2::OscillatorTables tables;if(!virion::ti2::loadOscillatorTables(input,tables))return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
 Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream program(std::string(argv[2])+"-p.bin",std::ios::binary);program.seekg(0x1000*4);
 for(unsigned a=0x1000;a<0x1f00;++a){unsigned v=0;for(unsigned b=0;b<4;++b){int c=program.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 const auto put=[&](EMemArea area,unsigned a,int32_t v){memory.set(area,a,unsigned(v)&0xffffff);};
 const auto get=[&](EMemArea area,unsigned a){const auto v=memory.get(area,a);return v&0x800000?int32_t(v)-0x1000000:int32_t(v);};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 const auto run=[&](unsigned pc){dsp.setPC(pc);unsigned steps=0;while(dsp.getPC().var!=0x1f00&&steps++<50000)dsp.execInterpreter();return dsp.getPC().var==0x1f00;};
 const auto reset=[&](){wr(Reg_SR,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);wr(Reg_R3,0x70000);};
 std::mt19937 random(3271);
 for(unsigned j=0;j<28;++j)put(MemArea_X,0x59377+j,tables.distribution[j]);put(MemArea_X,0x5ccaa,0x8000);
 for(unsigned test=0;test<4096;++test) {
  const int32_t density=random()&0x7fffff,spread=random()&0x7fffff,pitch=0x220f82,amplitude=random()&0x7fffff,increment=random()%0x733334;
  reset();
  const int32_t args[]={0x71000,0x71001,0x71002,0x71003,0x71004};for(unsigned j=0;j<5;++j)put(MemArea_X,0x70000+j,args[j]);
  for(unsigned j=0;j<18;++j)put(MemArea_X,0x70005+j,0x71100+j);put(MemArea_X,0x70017,0x1f00);
  put(MemArea_X,0x71000,density);put(MemArea_X,0x71001,spread);put(MemArea_X,0x71002,pitch);put(MemArea_X,0x71003,amplitude);put(MemArea_X,0x71004,increment);
  if(!run(0x1974))return 2;
  const auto expected=virion::ti2::hyperDistribution(tables,density,spread,pitch,amplitude,increment);
  for(unsigned j=0;j<9;++j)if(get(MemArea_X,0x71100+2*j)!=expected.pitches[j]||get(MemArea_X,0x71101+2*j)!=expected.gains[j]) {
   std::cerr<<"Distribution mismatch "<<test<<" lane "<<j<<" native pitch/gain "<<std::hex<<expected.pitches[j]<<' '<<expected.gains[j]<<" actual "<<get(MemArea_X,0x71100+2*j)<<' '<<get(MemArea_X,0x71101+2*j)<<'\n';return 1;
  }
  if(get(MemArea_X,0x71004)!=expected.dc){std::cerr<<"DC mismatch "<<test<<" native "<<expected.dc<<" actual "<<get(MemArea_X,0x71004)<<'\n';return 1;}
 }
 if(tables.hasPitchWarp) {
  for(unsigned j=0;j<13;++j)put(MemArea_Y,0x59280+j,tables.pitchWarp[j]);
  for(unsigned test=0;test<32768;++test) {
   reset();const auto pitch=virion::ti2::OscillatorRandom::wrap(random()),control=virion::ti2::OscillatorRandom::wrap(random());
   const int32_t bias=int32_t(random()%0x200001)-0x100000,coefficient=int32_t(random()&0x7fffff);
   const int32_t args[]={0x71000,0x71001,0x71002,bias,coefficient,0x1f00};for(unsigned j=0;j<6;++j)put(MemArea_X,0x70000+j,args[j]);
   put(MemArea_X,0x71000,control);put(MemArea_X,0x71001,pitch);if(!run(0x17a0))return 2;
   if(get(MemArea_X,0x71002)!=virion::ti2::oscillatorPitchControl(tables,pitch,control,bias,coefficient)){std::cerr<<"Sync pitch control mismatch "<<test<<'\n';return 1;}
  }
  std::cout<<"PASS: 32768 exact oscillator pitch wrapping/interpolation controls\n";
 }
 if(tables.hasSubMix) {
  for(unsigned j=0;j<33;++j)put(MemArea_Y,0x5bb36+j,tables.pairedGain[j]);
  for(unsigned test=0;test<8192;++test) {
   reset();const int32_t mix=int32_t(random()&0x7fffff),level=int32_t(random()&0x7fffff);
   const int32_t args[]={0x71000,0x71001,0x71002,0x71003,0x1f00};for(unsigned j=0;j<5;++j)put(MemArea_X,0x70000+j,args[j]);
   put(MemArea_X,0x71000,mix);put(MemArea_X,0x71001,level);if(!run(0x17c0))return 2;
   const auto expected=virion::ti2::hyperPairedAmplitude(tables,mix,level);
   if(expected[0]!=get(MemArea_X,0x71002)||expected[1]!=get(MemArea_X,0x71003)){std::cerr<<"Paired amplitude mismatch "<<test<<'\n';return 1;}
  }
  std::cout<<"PASS: 8192 exact HyperSaw paired amplitude controls\n";
 }
 if(argc==4) {
  std::ifstream image(argv[3]);unsigned address=0,word=0;while(image>>std::hex>>address>>word)memory.set(MemArea_P,address,word);if(!image.eof())return 2;
  put(MemArea_Y,0x20,6);
  for(unsigned test=0;test<32768;++test) {
   reset();const int32_t pitch=int32_t(random()%0xc00000)-0x400000,requested=int32_t(random()&0x7fffff);
   const int32_t args[]={0x71000,0x71001,0x71002,0x1f00};for(unsigned j=0;j<4;++j)put(MemArea_X,0x70000+j,args[j]);
   put(MemArea_X,0x71000,pitch);put(MemArea_X,0x71001,requested);if(!run(0x59405))return 2;
   if(get(MemArea_X,0x71002)!=virion::ti2::hyperDensityLimit(pitch,requested)){std::cerr<<"Density ceiling mismatch "<<test<<'\n';return 1;}
   const int32_t previous=test%8?int32_t(random()&0x7fffff):-8388608;
   reset();put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x71001);put(MemArea_X,0x70002,previous);put(MemArea_X,0x70003,0x1f00);put(MemArea_X,0x71000,requested);
   if(!run(0x59425))return 2;
   const auto expected=virion::ti2::hyperDensitySlew(requested,previous);
   if(get(MemArea_X,0x71001)!=expected||get(MemArea_X,0x70002)!=expected){std::cerr<<"Density slew mismatch "<<test<<'\n';return 1;}
  }
  std::cout<<"PASS: 32768 exact pitch-density ceilings and density slew transitions\n";
 }
 std::cout<<"PASS: 4096 exact HyperSaw distributions\n";
 for(unsigned j=0;j<1792;++j)put(MemArea_Y,0x583d4-127+j,tables.impulse[j]);
 put(MemArea_Y,0x18,128);put(MemArea_Y,0x1a,7);put(MemArea_Y,0x1b,1280);put(MemArea_Y,0x1c,0x583d4);put(MemArea_Y,0x23,8192);put(MemArea_Y,0x27,0);put(MemArea_Y,0x1e,0x3fffff);put(MemArea_X,0x54146,0x10000);
 for(unsigned test=0;test<4096;++test) {
  const int32_t period=256+int32_t(random()%0x40000),amplitude=int32_t(random()&0x7fffff);int32_t time=int32_t(random()%unsigned(period));
  std::array<int32_t,96> buffer{};for(unsigned j=0;j<96;++j){buffer[j]=int32_t(random()%0x400000)-0x200000;put(MemArea_X,0x72000+j,buffer[j]);}
  reset();const int32_t args[]={0x10000,0x72000,0x71000,0x71001,0x71002,0x71003,0,0,time,time,period,0x1f00};for(unsigned j=0;j<12;++j)put(MemArea_X,0x70000+j,args[j]);
  put(MemArea_X,0x71000,period);put(MemArea_X,0x71001,period);put(MemArea_X,0x71002,amplitude);put(MemArea_X,0x71003,0);
  if(!run(0x1701))return 2;
  virion::ti2::hyperSawImpulses(tables,buffer,period,amplitude,time);
  for(unsigned j=0;j<96;++j)if(get(MemArea_X,0x72000+j)!=buffer[j]){std::cerr<<"Impulse mismatch "<<test<<" sample "<<j<<" native "<<std::hex<<buffer[j]<<" actual "<<get(MemArea_X,0x72000+j)<<'\n';return 1;}
  if(get(MemArea_X,0x70008)!=time){std::cerr<<"Time mismatch\n";return 1;}
 }
 std::cout<<"PASS: 4096 exact fixed-period HyperSaw impulse buffers\n";

 for(unsigned test=0;test<16384;++test) {
  const int32_t period=256+int32_t(random()%0x40000),syncPeriod=test%3?period:256+int32_t(random()%0x40000);
  const int32_t amplitude=int32_t(random()&0x7fffff),otherAmplitude=test%2?int32_t(random()&0x7fffff):0;
  virion::ti2::HyperEventState state;
  state.previousPeriod=test%4?period:256+int32_t(random()%0x40000);
  state.time=int32_t(random()%unsigned(state.previousPeriod));state.syncTime=test%2?state.time:int32_t(random()%unsigned(syncPeriod));
  state.signedOther=int32_t(random()%0x400000);if(test%3)state.signedOther=-state.signedOther;
  state.nextOther=int32_t(random()%0x400000);if(test%4)state.nextOther=-state.nextOther;
  std::array<int32_t,96> buffer{};for(unsigned j=0;j<96;++j){buffer[j]=int32_t(random()%0x400000)-0x200000;put(MemArea_X,0x72000+j,buffer[j]);}
  reset();const int32_t args[]={0x10000,0x72000,0x71000,0x71001,0x71002,0x71003,state.signedOther,state.nextOther,state.time,state.syncTime,state.previousPeriod,0x1f00};
  for(unsigned j=0;j<12;++j)put(MemArea_X,0x70000+j,args[j]);
  put(MemArea_X,0x71000,period);put(MemArea_X,0x71001,syncPeriod);put(MemArea_X,0x71002,amplitude);put(MemArea_X,0x71003,otherAmplitude);
  if(!run(0x1701))return 2;
  virion::ti2::hyperEvents(tables,buffer,period,syncPeriod,amplitude,otherAmplitude,state);
  for(unsigned j=0;j<96;++j)if(get(MemArea_X,0x72000+j)!=buffer[j]){std::cerr<<"Dynamic impulse mismatch "<<test<<" sample "<<j<<" native "<<std::hex<<buffer[j]<<" actual "<<get(MemArea_X,0x72000+j)<<'\n';return 1;}
  const int32_t expected[]={state.signedOther,state.nextOther,state.time,state.syncTime,state.previousPeriod};
  for(unsigned j=0;j<5;++j)if(get(MemArea_X,0x70006+j)!=expected[j]){std::cerr<<"Dynamic state mismatch "<<test<<" word "<<j<<" native "<<std::hex<<expected[j]<<" actual "<<get(MemArea_X,0x70006+j)<<'\n';return 1;}
 }
 std::cout<<"PASS: 16384 exact dynamic/synchronized/alternate-stream HyperSaw buffers and states\n";

 for(unsigned test=0;test<8192;++test) {
  const int32_t period=256+int32_t(random()%0x40000),syncPeriod=test%3?period:256+int32_t(random()%0x40000);
  const int32_t amplitude=int32_t(random()&0x7fffff),otherAmplitude=int32_t(random()&0x7fffff);
  virion::ti2::HyperEventState state;virion::ti2::OscillatorRandom noise;
  noise.first=virion::ti2::OscillatorRandom::wrap(random());noise.second=virion::ti2::OscillatorRandom::wrap(random());
  std::array<int32_t,96> buffer{};for(unsigned j=0;j<96;++j){buffer[j]=int32_t(random()%0x400000)-0x200000;put(MemArea_X,0x72000+j,buffer[j]);}
  reset();const int32_t args[]={0,0x72000,0x71000,0x71001,0x71002,0x71003,0,0,0,0,0,0x1f00};for(unsigned j=0;j<12;++j)put(MemArea_X,0x70000+j,args[j]);
  put(MemArea_X,0x71000,period);put(MemArea_X,0x71001,syncPeriod);put(MemArea_X,0x71002,amplitude);put(MemArea_X,0x71003,otherAmplitude);put(MemArea_Y,0x4a,noise.first);put(MemArea_Y,0x4b,noise.second);
  if(!run(0x1701))return 2;
  virion::ti2::hyperInitialize(buffer,period,amplitude,otherAmplitude,state,noise);
  virion::ti2::hyperEvents(tables,buffer,period,syncPeriod,amplitude,otherAmplitude,state);
  for(unsigned j=0;j<96;++j)if(get(MemArea_X,0x72000+j)!=buffer[j]){std::cerr<<"Initialization mismatch "<<test<<" sample "<<j<<" native "<<std::hex<<buffer[j]<<" actual "<<get(MemArea_X,0x72000+j)<<'\n';return 1;}
  const int32_t expected[]={state.signedOther,state.nextOther,state.time,state.syncTime,state.previousPeriod};
  for(unsigned j=0;j<5;++j)if(get(MemArea_X,0x70006+j)!=expected[j]){std::cerr<<"Initialization state mismatch "<<test<<" word "<<j<<'\n';return 1;}
  if(noise.first!=get(MemArea_Y,0x4a)||noise.second!=get(MemArea_Y,0x4b)){std::cerr<<"Phase recurrence mismatch\n";return 1;}
 }
 std::cout<<"PASS: 8192 exact HyperSaw phase initializations and first impulse buffers\n";
 put(MemArea_Y,0x22,64);put(MemArea_Y,0x17,0x7fffff);
 for(unsigned test=0;test<4096;++test) {
  virion::ti2::HyperSawBlock block;block.initialized=test%2;block.previous=int32_t(random()%0x800000)-0x400000;
  const int32_t dc=int32_t(random()%0x100000),increment=int32_t(random()%0x733334);
  reset();put(MemArea_X,0x70000,block.initialized?16:0);put(MemArea_X,0x70001,0x71000);put(MemArea_X,0x70002,0x72000);put(MemArea_X,0x71000,dc);put(MemArea_X,0x70024,0x1f00);
  for(unsigned j=0;j<24;++j){block.pending[j]=int32_t(random()%0x800000)-0x400000;put(MemArea_X,0x70003+j,block.pending[j]);}
  for(unsigned j=0;j<96;++j){block.buffer[j]=int32_t(random()%0x800000)-0x400000;put(MemArea_X,0x72000+j,block.buffer[j]);}
  if(!run(0x164f))return 2;
  block.prepare(dc);
  for(unsigned j=0;j<96;++j)if(block.buffer[j]!=get(MemArea_X,0x72000+j)){std::cerr<<"Preparation mismatch "<<test<<" sample "<<j<<'\n';return 1;}
  wr(Reg_R3,0x70100);const int32_t args[]={0x71001,0x72000,0x72000,32,block.previous,0x1f00};for(unsigned j=0;j<6;++j)put(MemArea_X,0x70100+j,args[j]);put(MemArea_X,0x71001,increment);
  if(!run(0x168c))return 2;
  block.integrate(increment);
  for(unsigned j=0;j<64;++j)if(block.buffer[j]!=get(MemArea_X,0x72000+j)){std::cerr<<"Integrator mismatch "<<test<<" sample "<<j<<" native "<<std::hex<<block.buffer[j]<<" actual "<<get(MemArea_X,0x72000+j)<<'\n';return 1;}
  for(unsigned j=0;j<24;++j)if(block.pending[j]!=get(MemArea_X,0x70003+j)){std::cerr<<"Tail mismatch "<<test<<" word "<<j<<'\n';return 1;}
  if(block.previous!=get(MemArea_X,0x70104)){std::cerr<<"Integrator state mismatch\n";return 1;}
 }
 std::cout<<"PASS: 4096 exact HyperSaw preparation/integrator/tail blocks\n";

}
