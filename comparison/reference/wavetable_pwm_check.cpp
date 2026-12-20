#include "virion/ti2_wavetable_pwm.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
using namespace dsp56k;
int main(int argc,char** argv) {
 if(argc<3||argc>5)return 2;
 std::ifstream resource(argv[1]);virion::ti2::OscillatorTables tables;
 if(!virion::ti2::loadOscillatorTables(resource,tables))return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
 Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream program(std::string(argv[2])+"-p.bin",std::ios::binary);
 for(const auto range:{std::pair<unsigned,unsigned>{0x12d,0x143},{0x124d,0x1263},{0x12a4,0x12ed},{0x13f5,0x1403},{0x59029,0x590a0}}) {
  program.seekg(range.first*4);
  for(unsigned a=range.first;a<range.second;++a){unsigned v=0;for(unsigned b=0;b<4;++b){const int c=program.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 }
 const auto put=[&](EMemArea m,unsigned a,int32_t v){memory.set(m,a,unsigned(v)&0xffffff);};
 const auto get=[&](EMemArea m,unsigned a){return virion::ti2::OscillatorRandom::wrap(memory.get(m,a));};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 const auto reset=[&](){wr(Reg_SR,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);wr(Reg_R3,0x70000);};
 const auto run=[&](unsigned pc){dsp.setPC(pc);unsigned steps=0;while(dsp.getPC().var!=0x1f00&&steps++<10000)dsp.execInterpreter();return dsp.getPC().var==0x1f00;};
 for(unsigned j=0;j<65;++j)put(MemArea_Y,0x5ba8a+j,tables.exponential[j]);
 put(MemArea_Y,0x16,1);put(MemArea_Y,0x5bc41,32);
 for(unsigned j=0;j<33;++j)put(MemArea_Y,0x5bc42+j,tables.spread[j]);
 for(unsigned raw=0;raw<128;++raw) {
  reset();put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x5bc41);put(MemArea_X,0x70002,0x71001);put(MemArea_X,0x70003,0x1f00);put(MemArea_X,0x71000,raw*65536u);
  if(!run(0x124d))return 2;
  if(virion::ti2::wavePWMDetuneControl(tables,raw)!=get(MemArea_X,0x71001)){std::cerr<<"Detune lookup mismatch "<<raw<<'\n';return 1;}
 }
 std::cout<<"PASS: 128 exact internal-detune spread controls\n";
 put(MemArea_X,0x54146,0x10000);put(MemArea_X,0x5ccaa,32768);put(MemArea_Y,0x27,0);
 std::mt19937 random(25903);const auto word=[&](){return virion::ti2::OscillatorRandom::wrap(random());};
 unsigned samples=0;
 for(unsigned test=0;test<32768;++test) {
  const unsigned frames=16u<<(test%6);put(MemArea_Y,0x20,4+test%6);put(MemArea_Y,0x24,frames-1);
  reset();virion::ti2::WavePWMShift shift;shift.previous=test%7?word():-8388608;
  const auto offset=word();put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x72000);put(MemArea_X,0x70002,0x73000);put(MemArea_X,0x70003,shift.previous);put(MemArea_X,0x70004,0x1f00);put(MemArea_X,0x71000,offset);
  std::array<int32_t,512> input{};for(unsigned j=0;j<frames;++j){input[j]=word();put(MemArea_X,0x72000+j,input[j]);}
  if(!run(0x59029))return 2;shift.begin(offset,frames);
  for(unsigned j=0;j<frames;++j){const auto value=shift.sample(input[j]);if(value!=get(MemArea_X,0x73000+j)){std::cerr<<"Shift mismatch "<<test<<" sample "<<j<<" expected "<<std::hex<<value<<" actual "<<get(MemArea_X,0x73000+j)<<'\n';return 1;}++samples;}
  if(shift.previous!=get(MemArea_X,0x70003))return 1;
  reset();const auto pitch=word(),pitchDetune=word();
  put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x71001);put(MemArea_X,0x70002,0x71002);put(MemArea_X,0x70003,0x71003);put(MemArea_X,0x70004,0x1f00);
  put(MemArea_X,0x71000,pitchDetune);put(MemArea_X,0x71001,32768);put(MemArea_X,0x71002,pitch);
  if(!run(0x13f5))return 2;
  if(virion::ti2::wavePWMPitch(pitch,pitchDetune)!=get(MemArea_X,0x71003)){std::cerr<<"PWM pitch mismatch\n";return 1;}
  reset();virion::ti2::WavePWMDrift drift;drift.initialized=test%3;drift.phase=word();const auto detune=test%5?int32_t(random()&0x7fffff):0,increment=int32_t(random()&0x7fffff);
  virion::ti2::OscillatorRandom noise;noise.first=word();noise.second=word();
  put(MemArea_Y,0x4a,noise.first);put(MemArea_Y,0x4b,noise.second);
  put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x71001);put(MemArea_X,0x70002,0x71002);put(MemArea_X,0x70003,drift.initialized?0x10000:0);put(MemArea_X,0x70004,drift.phase);put(MemArea_X,0x70005,0x1f00);
  put(MemArea_X,0x71000,detune);put(MemArea_X,0x71001,increment);
  const auto result=drift.advance(tables,detune,increment,noise,frames);
  if(!run(0x59058))return 2;
  if(result!=get(MemArea_X,0x71002)||drift.phase!=get(MemArea_X,0x70004)||noise.first!=get(MemArea_Y,0x4a)||noise.second!=get(MemArea_Y,0x4b)){std::cerr<<"Drift mismatch "<<test<<" detune "<<std::hex<<detune<<" increment "<<increment<<" expected "<<result<<" actual "<<get(MemArea_X,0x71002)<<'\n';return 1;}
  reset();const auto width=word(),phase=word();
  put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x71001);put(MemArea_X,0x70002,0x71002);put(MemArea_X,0x70003,0x1f00);put(MemArea_X,0x71000,width);put(MemArea_X,0x71001,phase);
  if(!run(0x59094))return 2;if(virion::ti2::wavePWMWidth(width,phase)!=get(MemArea_X,0x71002)){std::cerr<<"Width mismatch\n";return 1;}
 }
 std::cout<<"PASS: "<<samples<<" exact Wave PWM phase-shift samples, 32768 pitch offsets, 32768 drift/RNG states and 32768 width controls\n";
 put(MemArea_Y,0x20,6);put(MemArea_Y,0x24,63);
 for(unsigned test=0;test<4096;++test) {
  std::array<int32_t,64> first{},second{};
  for(unsigned j=0;j<64;++j){first[j]=word();second[j]=word();put(MemArea_X,0x72000+j,first[j]);put(MemArea_X,0x73000+j,second[j]);}
  reset();put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x73000);put(MemArea_X,0x70002,0x72000);put(MemArea_X,0x70003,0x72000);put(MemArea_X,0x70004,-8388608);put(MemArea_X,0x70005,0x1f00);put(MemArea_X,0x71000,-8388608);
  if(!run(0x12c9))return 2;
  reset();put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x72000);put(MemArea_X,0x70002,0x72000);put(MemArea_X,0x70003,0x5a827a);put(MemArea_X,0x70004,0x1f00);put(MemArea_X,0x71000,0x5a827a);
  if(!run(0x12a4))return 2;
  for(unsigned j=0;j<64;++j)if(virion::ti2::wavePWMMix(first[j],second[j])!=get(MemArea_X,0x72000+j)){std::cerr<<"Mix mismatch "<<test<<" sample "<<j<<" expected "<<std::hex<<virion::ti2::wavePWMMix(first[j],second[j])<<" actual "<<get(MemArea_X,0x72000+j)<<'\n';return 1;}
 }
 std::cout<<"PASS: 262144 exact Wave PWM two-stage mixer samples\n";
 if(argc==5) {
  std::ifstream capture(argv[4]);std::string line;unsigned samples=0;
  while(std::getline(capture,line)) {
   if(line.empty()||line[0]=='#')continue;std::istringstream row(line);row>>std::hex;unsigned frames=0;row>>frames;if(!frames||frames>512)return 2;
   std::array<int32_t,512> first{},second{};uint32_t word=0;
   for(unsigned j=0;j<frames;++j){row>>word;first[j]=virion::ti2::OscillatorRandom::wrap(word);}
   for(unsigned j=0;j<frames;++j){row>>word;second[j]=virion::ti2::OscillatorRandom::wrap(word);}
   for(unsigned j=0;j<frames;++j){row>>word;if(!row)return 2;if(virion::ti2::wavePWMMix(first[j],second[j])!=virion::ti2::OscillatorRandom::wrap(word)){std::cerr<<"Live PWM mixer mismatch\n";return 1;}++samples;}
  }
  if(!samples)return 2;std::cout<<"PASS: "<<samples<<" exact live Wave PWM mixed output samples\n";
 }
 if(argc>=4) {
  std::ifstream live(argv[3]);std::string line;unsigned blocks=0,shiftSamples=0;
  while(std::getline(live,line)) {
   if(line.empty()||line[0]=='#')continue;
   std::istringstream row(line);char kind=0;row>>kind>>std::hex;std::vector<uint32_t> values;uint32_t v=0;while(row>>v)values.push_back(v);if(!row.eof())return 2;
   const auto wordAt=[&](unsigned j){return virion::ti2::OscillatorRandom::wrap(values.at(j));};
   if(kind=='D') {
    if(values.size()!=11)return 2;
    virion::ti2::WavePWMDrift drift;drift.initialized=values[3]!=0;drift.phase=wordAt(4);
    virion::ti2::OscillatorRandom noise;noise.first=wordAt(5);noise.second=wordAt(6);
    const auto phase=drift.advance(tables,wordAt(1),wordAt(2),noise,values[0]);
    if(phase!=wordAt(7)||drift.phase!=wordAt(8)||noise.first!=wordAt(9)||noise.second!=wordAt(10)){std::cerr<<"Live drift mismatch\n";return 1;}
   } else if(kind=='W') {
    if(values.size()!=3)return 2;
    if(virion::ti2::wavePWMWidth(wordAt(0),wordAt(1))!=wordAt(2)){std::cerr<<"Live width mismatch\n";return 1;}
   } else if(kind=='S') {
    const auto frames=values.at(0);if(!frames||frames>512||(frames&(frames-1))||values.size()!=4+2*frames)return 2;
    virion::ti2::WavePWMShift shift;shift.previous=wordAt(2);shift.begin(wordAt(1),frames);
    for(unsigned j=0;j<frames;++j)if(shift.sample(wordAt(3+j))!=wordAt(3+frames+j)){std::cerr<<"Live shift mismatch\n";return 1;}
    if(shift.previous!=wordAt(3+2*frames))return 1;shiftSamples+=frames;
   } else return 2;
   ++blocks;
  }
  if(!blocks)return 2;std::cout<<"PASS: "<<blocks<<" live Wave PWM nodes, including "<<shiftSamples<<" exact shifted phase samples\n";
 }

}
