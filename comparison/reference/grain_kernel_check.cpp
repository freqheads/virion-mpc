#include "virion/ti2_grain.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
using namespace dsp56k;
int main(int argc,char** argv) {
 if(argc==8&&std::string(argv[1])=="controls") {
  std::ifstream resource(argv[2]);virion::ti2::OscillatorTables t;if(!virion::ti2::loadOscillatorTables(resource,t)||!t.hasGrain)return 2;
  const auto c=virion::ti2::grainControls(t,unsigned(std::stoul(argv[3],nullptr,0)),int32_t(std::stol(argv[4],nullptr,0)),int32_t(std::stol(argv[5],nullptr,0)),unsigned(std::stoul(argv[6],nullptr,0)),unsigned(std::stoul(argv[7],nullptr,0)));
  std::cout<<"{\"ratio\":["<<c.ratio[0]<<','<<c.ratio[1]<<"],\"increment\":["<<c.increment[0]<<','<<c.increment[1]<<"],\"base_increment\":"<<c.baseIncrement<<"}\n";return 0;
 }
 if(argc!=3&&argc!=4)return 2;std::ifstream resource(argv[1]);virion::ti2::OscillatorTables t;
 if(!virion::ti2::loadOscillatorTables(resource,t)||!t.hasGrain)return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
 Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream program(std::string(argv[2])+"-p.bin",std::ios::binary);
 for(const auto range:{std::pair<unsigned,unsigned>{0x12d,0x143},{0x1947,0x1973},{0x58ff0,0x59018},{0x59058,0x59085},{0x591ec,0x59219}}) {
  program.seekg(range.first*4);
  for(unsigned a=range.first;a<range.second;++a){unsigned v=0;for(unsigned b=0;b<4;++b){const int c=program.get();if(c<0)return 2;v|=unsigned(c)<<(8*b);}memory.set(MemArea_P,a,v&0xffffff);}
 }
 const auto put=[&](EMemArea m,unsigned a,int32_t v){memory.set(m,a,unsigned(v)&0xffffff);};
 const auto get=[&](EMemArea m,unsigned a){return virion::ti2::OscillatorRandom::wrap(memory.get(m,a));};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v));};
 const auto reset=[&](){wr(Reg_SR,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);wr(Reg_R3,0x70000);};
 const auto run=[&](unsigned pc){dsp.setPC(pc);unsigned steps=0;while(dsp.getPC().var!=0x1f00&&steps++<20000)dsp.execInterpreter();return dsp.getPC().var==0x1f00;};
 for(unsigned j=0;j<65;++j)put(MemArea_Y,0x5ba8a+j,t.exponential[j]);
 for(unsigned j=0;j<129;++j)put(MemArea_Y,0x58e68+j,t.grainWindow[j]);
 put(MemArea_Y,0x27,0);std::mt19937 random(591961);const auto word=[&](){return virion::ti2::OscillatorRandom::wrap(random());};
 unsigned phaseSamples=0,windowSamples=0,halfSamples=0;
 for(unsigned test=0;test<32768;++test) {
  const auto pitch=word(),increment=int32_t(random()&0x7fffff);reset();
  put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x71001);put(MemArea_X,0x70002,0x71002);put(MemArea_X,0x70003,7);put(MemArea_X,0x70004,0x71003);put(MemArea_X,0x70005,0x1f00);
  put(MemArea_X,0x71000,pitch);put(MemArea_X,0x71001,increment);if(!run(0x1963))return 2;
  const auto expected=virion::ti2::grainRatio(t,pitch,increment);
  if(expected[0]!=get(MemArea_X,0x71002)||expected[1]!=get(MemArea_X,0x71003)){std::cerr<<"Ratio mismatch "<<test<<" pitch "<<std::hex<<pitch<<" expected "<<expected[0]<<','<<expected[1]<<" actual "<<get(MemArea_X,0x71002)<<','<<get(MemArea_X,0x71003)<<'\n';return 1;}
  const unsigned frames=16u<<(test%6);put(MemArea_Y,0x20,4+test%6);put(MemArea_Y,0x22,frames);put(MemArea_Y,0x24,frames-1);put(MemArea_Y,0x26,frames/2-1);
  std::array<int32_t,512> input{},first{},second{};
  for(unsigned j=0;j<frames;++j){input[j]=word();first[j]=word();second[j]=word();put(MemArea_X,0x72000+j,input[j]);put(MemArea_X,0x73000+j,first[j]);put(MemArea_X,0x74000+j,second[j]);}
  reset();virion::ti2::GrainScale scale;scale.previous=test%7?word():-8388608;const auto target=word();
  put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x72000);put(MemArea_X,0x70002,0x75000);put(MemArea_X,0x70003,scale.previous);put(MemArea_X,0x70004,7);put(MemArea_X,0x70005,0x1f00);put(MemArea_X,0x71000,target);
  if(!run(0x1947))return 2;scale.begin(target,frames);
  for(unsigned j=0;j<frames;++j){const auto actual=get(MemArea_X,0x75000+j),value=scale.sample(input[j]);if(value!=actual){std::cerr<<"Scale mismatch "<<test<<" sample "<<j<<" target "<<std::hex<<target<<" expected "<<value<<" actual "<<actual<<'\n';return 1;}++phaseSamples;}
  if(scale.previous!=get(MemArea_X,0x70003))return 1;
  reset();put(MemArea_X,0x70000,0x72000);put(MemArea_X,0x70001,0x73000);put(MemArea_X,0x70002,0x74000);put(MemArea_X,0x70003,0x75000);put(MemArea_X,0x70004,0x1f00);
  if(!run(0x591ec))return 2;
  for(unsigned j=0;j<frames;++j){const auto actual=get(MemArea_X,0x75000+j),value=virion::ti2::grainMix(t,input[j],first[j],second[j]);if(value!=actual){std::cerr<<"Window mismatch "<<test<<" sample "<<j<<" expected "<<std::hex<<value<<" actual "<<actual<<'\n';return 1;}++windowSamples;}
  reset();const auto offset=word(),amount=test%2?word():-1;
  put(MemArea_Y,0x58ee9,amount);put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x71001);put(MemArea_X,0x70002,0x72000);put(MemArea_X,0x70003,0x75000);put(MemArea_X,0x70004,0x1f00);put(MemArea_X,0x71000,increment);put(MemArea_X,0x71001,offset);
  if(!run(0x58ff0))return 2;virion::ti2::GrainHalfPhase half;half.begin();
  for(unsigned j=0;j<frames;++j){if(half.sample(input[j],increment,offset,amount)!=get(MemArea_X,0x75000+j)){std::cerr<<"Half phase mismatch "<<test<<" sample "<<j<<'\n';return 1;}++halfSamples;}
 }
 std::cout<<"PASS: 32768 exact grain ratio/frequency controls; "<<phaseSamples<<" scaled phases, "<<windowSamples<<" window mixes and "<<halfSamples<<" half phases\n";
 put(MemArea_X,0x54146,0x10000);put(MemArea_X,0x5ccaa,32768);
 for(unsigned test=0;test<16384;++test) {
  const unsigned frames=16u<<(test%6);put(MemArea_Y,0x20,4+test%6);reset();virion::ti2::WavePWMDrift drift;drift.initialized=test%3;drift.phase=word();
  const auto detune=word(),increment=int32_t(random()&0x7fffff);virion::ti2::OscillatorRandom noise;noise.first=word();noise.second=word();
  put(MemArea_Y,0x4a,noise.first);put(MemArea_Y,0x4b,noise.second);
  put(MemArea_X,0x70000,0x71000);put(MemArea_X,0x70001,0x71001);put(MemArea_X,0x70002,0x71002);put(MemArea_X,0x70003,drift.initialized?0x10000:0);put(MemArea_X,0x70004,drift.phase);put(MemArea_X,0x70005,0x1f00);put(MemArea_X,0x71000,detune);put(MemArea_X,0x71001,increment);
  const auto expected=drift.advance(t,detune,increment,noise,frames);if(!run(0x59058))return 2;
  if(expected!=get(MemArea_X,0x71002)||drift.phase!=get(MemArea_X,0x70004)||noise.first!=get(MemArea_Y,0x4a)||noise.second!=get(MemArea_Y,0x4b)){std::cerr<<"Signed detune drift mismatch "<<test<<'\n';return 1;}
 }
 std::cout<<"PASS: 16384 exact signed grain detune/RNG transitions\n";
 if(argc==4) {
  std::ifstream live(argv[3]);std::string line;unsigned nodes=0,samples=0;
  while(std::getline(live,line)) {
   if(line.empty()||line[0]=='#')continue;std::istringstream row(line);char kind=0;row>>kind>>std::hex;
   std::vector<uint32_t> values;uint32_t v=0;while(row>>v)values.push_back(v);if(!row.eof())return 2;
   const auto wordAt=[&](unsigned j){return virion::ti2::OscillatorRandom::wrap(values.at(j));};
   if(kind=='R') {
    if(values.size()!=5||values[2]!=7)return 2;const auto c=virion::ti2::grainRatio(t,wordAt(0),wordAt(1));
    if(c[0]!=wordAt(3)||c[1]!=wordAt(4)){std::cerr<<"Live grain ratio mismatch\n";return 1;}
   } else {
    const auto frames=values.at(0);if(!frames||frames>512||(frames&(frames-1)))return 2;
    if(kind=='S') {
     if(values.size()!=5+2*frames||values[3]!=7)return 2;virion::ti2::GrainScale scale;scale.previous=wordAt(2);scale.begin(wordAt(1),frames);
     for(unsigned j=0;j<frames;++j)if(scale.sample(wordAt(4+j))!=wordAt(4+frames+j)){std::cerr<<"Live grain scale mismatch\n";return 1;}
     if(scale.previous!=wordAt(4+2*frames))return 1;
    } else if(kind=='H') {
     if(values.size()!=4+2*frames)return 2;virion::ti2::GrainHalfPhase half;half.begin();
     for(unsigned j=0;j<frames;++j)if(half.sample(wordAt(4+j),wordAt(1),wordAt(2),wordAt(3))!=wordAt(4+frames+j)){std::cerr<<"Live half phase mismatch\n";return 1;}
    } else if(kind=='M') {
     if(values.size()!=1+4*frames)return 2;
     for(unsigned j=0;j<frames;++j)if(virion::ti2::grainMix(t,wordAt(1+j),wordAt(1+frames+j),wordAt(1+2*frames+j))!=wordAt(1+3*frames+j)){std::cerr<<"Live grain window mismatch\n";return 1;}
    } else if(kind=='F') {
     if(values.size()!=2+frames)return 2;
     for(unsigned j=0;j<frames;++j)if(wordAt(2+j)!=wordAt(1)){std::cerr<<"Live grain fill mismatch\n";return 1;}
    } else return 2;
    samples+=frames;
   }
   ++nodes;
  }
  if(!nodes)return 2;std::cout<<"PASS: "<<nodes<<" live grain nodes and "<<samples<<" output samples\n";
 }

}
