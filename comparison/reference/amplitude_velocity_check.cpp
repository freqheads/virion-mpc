#include "virion/ti2_velocity.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
using namespace dsp56k;
int main(int argc,char** argv){
 if(argc!=3){std::cerr<<"Usage: ti2-amplitude-velocity-check PRIVATE_ENVELOPES_V3.tables SNAPSHOT-p.bin\n";return 2;}
 std::ifstream t(argv[1]);virion::ti2::EnvelopeTables table;if(!virion::ti2::loadEnvelopeTables(t,table)||!table.hasVelocityGuard)return 2;
 DefaultMemoryValidator v;Peripherals56362 px;Peripherals56367 py;Memory m(v,0x100000,0x100000,0x20000);DSP d(m,&px,&py);
 std::ifstream f(argv[2],std::ios::binary);for(unsigned i=0;i<0x100000;i++){unsigned w=0;if(!f.read((char*)&w,4))return 2;m.set(MemArea_P,i,w&0xffffff);}
 for(unsigned j=0;j<33;++j)m.set(MemArea_Y,0x46d05+j,table.sustain[j]);
 m.set(MemArea_Y,0x46d04,unsigned(table.velocityGuard)&0xffffff);
 const auto wr=[&](EReg r,unsigned x){d.writeReg(r,TReg24(x));};unsigned bad=0;
 for(unsigned depth=0;depth<128;++depth)for(unsigned vel=1;vel<128;++vel){
  wr(Reg_SR,0);wr(Reg_SP,0);for(unsigned j=0;j<8;++j)wr(EReg(Reg_M0+j),0xffffff);wr(Reg_R1,0x74000);wr(Reg_R4,0x74169);
  d.writeReg(Reg_A,TReg56(uint64_t(depth<<16)<<24));wr(Reg_Y0,depth<<16);d.setPC(0x504f7);unsigned steps=0;
  while(d.getPC().var!=0x504f9&&steps++<100)d.execInterpreter();if(d.getPC().var!=0x504f9){std::cerr<<"setterstop "<<std::hex<<d.getPC().var;return 2;}
  m.set(MemArea_Y,2,0x75000);wr(Reg_Y0,vel*66052u);d.setPC(0x5047a);steps=0;while(d.getPC().var!=0x50482&&steps++<1000)d.execInterpreter();if(d.getPC().var!=0x50482)return 2;
  const auto actual=m.get(MemArea_X,0x75023);const auto want=virion::ti2::amplitudeVelocityWord(table,depth,vel);
  if(actual!=(unsigned(want)&0xffffff)){if(bad<8)std::cerr<<depth<<' '<<vel<<" mismatch "<<actual<<' '<<want<<'\n';++bad;}
 }
 std::cout<<"16256 active MIDI velocity/depth controls; mismatches "<<bad<<'\n';return bad?1:0;
}
