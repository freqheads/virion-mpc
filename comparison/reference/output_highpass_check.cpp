#include "virion/ti2_output_highpass.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
#include <array>
#include <algorithm>
using namespace dsp56k;
int main(int argc,char**argv){
 if(argc!=3){std::cerr<<"Usage: ti2-output-highpass-check PRIVATE_OSCILLATORS_V7.tables SNAPSHOT_PREFIX\n";return 2;}
 virion::ti2::OscillatorTables tables;std::ifstream resource(argv[1]);if(!virion::ti2::loadOscillatorTables(resource,tables)||!tables.hasOutputHighpass)return 2;
 const auto nativeCoefficients=virion::ti2::outputHighpassCoefficients(tables);
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream p(std::string(argv[2])+"-p.bin",std::ios::binary),y(std::string(argv[2])+"-y.bin",std::ios::binary);
 for(unsigned a=0;a<0x100000;++a){uint32_t v=0;p.read((char*)&v,4);memory.set(MemArea_P,a,v&0xffffff);}if(!p)return 2;
 auto put=[&](EMemArea area,unsigned a,int32_t v){memory.set(area,a,unsigned(v)&0xffffff);};auto get=[&](EMemArea area,unsigned a){auto v=memory.get(area,a);return v&0x800000?int32_t(v)-0x1000000:int32_t(v);};
 auto loadY=[&](unsigned a){y.seekg(a*4);uint32_t v=0;y.read((char*)&v,4);return int32_t(v);};
 int32_t head=loadY(0x5988e),tail=loadY(0x5990f);auto floor=[](int64_t v,int64_t d){auto q=v/d;return q-(v%d<0);};
 const int32_t b0=floor(int64_t(head)*8388607,8388608),b1=floor(-int64_t(head)*8388607,8388608),fb=head-tail;
 put(MemArea_Y,0x38,b0);put(MemArea_Y,0x39,b1);put(MemArea_Y,0x3a,fb);
 std::mt19937 rng(199);unsigned ties=0,saturated=0,samples=0;
 for(unsigned test=0;test<8192;++test){
  auto word=[&](){return int32_t(rng()&0xffffff)-0x800000;};
  unsigned frames=test%3==0?2:test%3==1?16:64,offset=test%7;
  int32_t xp=word(),yp=word();std::array<int32_t,64> in{},expected{};
  for(unsigned j=0;j<frames;++j)in[j]=word();
  if(test<8){xp=(test&1)?2097152:-2097152;yp=0;in.fill(0);}
  if(test>=8&&test<72){xp=(test&1)?8388607:-8388608;yp=(test&2)?8388607:-8388608;in.fill((test&4)?8388607:-8388608);}
  auto ex=xp,ey=yp;virion::ti2::OutputHighpass native;native.input=xp;native.output=yp;
  for(unsigned j=0;j<frames;++j){int64_t sum=int64_t(b0)*in[j]+int64_t(b1)*ex+int64_t(fb)*ey;auto q=floor(sum,4194304),r=sum-q*4194304;ties+=r==2097152;q+=r>2097152||(r==2097152&&(q&1));saturated+=q>8388607||q< -8388608;expected[j]=native.sample(nativeCoefficients,in[j]);ex=in[j];ey=expected[j];}
  dsp.writeReg(Reg_SR,TReg24(0));for(unsigned j=0;j<8;++j)dsp.writeReg(EReg(Reg_M0+j),TReg24(0xffffff));dsp.writeReg(Reg_R3,TReg24(0x70000));
  put(MemArea_Y,0x22,frames);put(MemArea_Y,0x26,frames/2-1);put(MemArea_Y,0x27,offset);
  const int32_t args[]={0x71000,0x72000,xp,yp,0x1f00};for(unsigned j=0;j<5;++j)put(MemArea_X,0x70000+j,args[j]);for(unsigned j=0;j<frames;++j)put(MemArea_X,0x71000+offset+j,in[j]);
  dsp.setPC(0x1442);unsigned steps=0;while(dsp.getPC().var!=0x1f00&&steps++<10000)dsp.execInterpreter();if(dsp.getPC().var!=0x1f00)return 2;
  for(unsigned j=0;j<frames;++j)if(get(MemArea_X,0x72000+offset+j)!=expected[j]){std::cerr<<"MISMATCH test="<<test<<" sample="<<j<<" expected="<<expected[j]<<" actual="<<get(MemArea_X,0x72000+offset+j)<<"\n";return 1;}
  if(get(MemArea_X,0x70002)!=ex||get(MemArea_X,0x70003)!=ey){std::cerr<<"STATE MISMATCH\n";return 1;}samples+=frames;
 }
 std::cout<<"PASS blocks=8192 samples="<<samples<<" directed_and_incidental_ties="<<ties<<" saturated_outputs="<<saturated<<" max_word_error=0 state_mismatches=0\n";
}
