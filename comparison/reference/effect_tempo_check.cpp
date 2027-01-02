#include "virion/ti2_effect_tempo.hpp"
#include "virion/ti2_classic_delay_static_runtime.hpp"
#include "virion/ti2_room_reverb.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::classic_delay;
namespace t=virion::ti2::tape_delay;
namespace e=virion::ti2::effect_tempo;
#ifdef DSP56K_FORCE_INTERPRETER
static_assert(!g_useJIT,"Use matching qualified interpreter libraries");
#endif
int main(int argc,char** argv) {try {
 if(argc!=4)return 2;
 DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
 Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream seed(argv[1]);unsigned area,address,value;
 while(seed>>std::hex>>area>>address>>value)memory.set(EMemArea(area),address,value);
 if(!seed.eof())return 2;
 std::ifstream file(argv[3],std::ios::binary);
 std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file),{}};
 const auto resources=c::Resources::parse(bytes.data(),bytes.size());if(!resources)return 2;
 const auto put=[&](EMemArea a,unsigned at,c::I v){if(a==MemArea_P)dsp.memWriteP(at,unsigned(v)&0xffffffu);else memory.set(a,at,unsigned(v)&0xffffffu);};
 const auto get=[&](EMemArea a,unsigned at){return c::raw(memory.get(a,at));};
 const auto wr=[&](EReg reg,unsigned v){if(!dsp.writeReg(reg,TReg24(v&0xffffffu)))throw std::runtime_error("register width");};
 const auto run=[&](unsigned entry){
  wr(Reg_SR,0);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(0)))throw std::runtime_error("SC width");
  wr(Reg_LA,0x13579);wr(Reg_LC,0x17);for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
  put(MemArea_P,0x1ef0,0x0bf080);put(MemArea_P,0x1ef1,entry);dsp.setPC(0x1ef0);
  unsigned n=0;while(unsigned(dsp.getPC().var)!=0x1ef2&&n++<2000)dsp.execInterpreter();
  TReg5 sc;TReg24 la,lc;
  if(unsigned(dsp.getPC().var)!=0x1ef2||!dsp.readReg(Reg_SC,sc)||sc.var||
     !dsp.readReg(Reg_LA,la)||la.var!=0x13579||!dsp.readReg(Reg_LC,lc)||lc.var!=0x17||dsp.hasPendingInterrupts())
      throw std::runtime_error("original subroutine boundary");
 };
 const auto setRaw=[&](int raw){wr(Reg_Y0,unsigned(raw));wr(Reg_A1,unsigned(raw));wr(Reg_A0,0);if(!dsp.writeReg(Reg_A2,TReg8(0)))throw std::runtime_error("A2 width");};
 virion::ti2::EffectPresets presets;presets.hasRoomClock=true;
 presets.sharedDelayRecords=resources->modes;
 std::copy(resources->filter.begin(),resources->filter.end(),presets.roomColorCurve.begin());
 for(unsigned profile=0;profile<4;++profile){
  const unsigned pointer=unsigned(get(MemArea_X,0x46dd5+2*profile))&0xffffffu;
  for(unsigned i=0;i<43;++i)presets.reverb[profile].geometry[i]=get(MemArea_X,pointer+i);
 }
 virion::ti2::FilterTables filters;filters.hasFullVoiceSaturation=true;
 filters.voiceSaturationRateCompensation[1]=-0x100000; // explicit Color caller, not a boot inference
 auto fixed=std::make_unique<c::StaticRuntime>();auto room=std::make_unique<virion::ti2::room::Runtime>();
 std::mt19937 noise(0x53f50);std::uint64_t checks=0,whole=0,fractional=0,tape=0,capped=0,classic=0,rooms=0;
 const auto check=[&](c::I actual,c::I expected,const char* label){++checks;if(actual!=expected){std::cerr<<label<<" actual="<<actual<<" expected="<<expected<<'\n';throw std::runtime_error(label);}};
 for(unsigned rate:{44100u,48000u})for(unsigned i=0;i<1282;++i) {
  unsigned raw=i>=1025?noise()%0x7f0001u:i*0x1fc0u;
  if(i<128)raw=i*65536;
  else if(i<255)raw=(i-128)*65536+1;
  else if(i<382)raw=(i-255)*65536+65535;
  else if(i<509)raw=(i-382)*65536+32768;
  else if(i<=1024)raw=unsigned(std::uint64_t(i-509)*0x7f0000/515);
  if(i==1025)raw=0x7effff;if(i==1026)raw=0x398000;
  const double bpm=63.+double(raw)/65536.;
  const auto originalTempo=[&](){
   put(MemArea_Y,0x44,get(MemArea_X,rate==44100?0x4f05a:0x4f05e));
   put(MemArea_Y,0x16,1);put(MemArea_Y,0x53eba,0);put(MemArea_Y,0x53f82,0x400000);
   wr(Reg_Y0,raw);run(0x53f50);const auto result=get(MemArea_Y,0x53ec4);
   if(result<=0||result!=get(MemArea_Y,0x53ebd))throw std::runtime_error("unsettled original clock");return result;
  };
  const auto tempo=originalTempo();check(originalTempo(),tempo,"repeat clock");
  const auto native=t::settledTempoWord(bpm,rate);if(!native)throw std::runtime_error("native clock rejected");
  check(*native,tempo,"settled clock");if(raw%65536)++fractional;else ++whole;
  put(MemArea_X,0x1f75,tempo);
  for(unsigned selector=0;selector<9;++selector) {
   const auto coefficient=get(MemArea_Y,0x5e693+selector);
   check(t::clockedTempoCoefficients[selector],coefficient,"clock coefficient");
   const auto expected=t::clockedTempoTarget(tempo,coefficient);capped+=expected==0x7fffff;
   for(unsigned control:{selector,selector*65536}) {
    put(MemArea_X,0x75000,control);put(MemArea_X,0x70000,0x75000);put(MemArea_X,0x70001,0x5e692);put(MemArea_X,0x70002,0x75001);put(MemArea_X,0x70003,0x1ef2);
    wr(Reg_SR,0);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(0)))throw std::runtime_error("node SC width");
    for(unsigned m=0;m<8;++m)wr(EReg(Reg_M0+m),0xffffff);
    wr(Reg_R3,0x70000);dsp.setPC(0x5c48d);unsigned n=0;
    while(unsigned(dsp.getPC().var)!=0x1ef2&&n++<2000)dsp.execInterpreter();
    if(unsigned(dsp.getPC().var)!=0x1ef2)throw std::runtime_error("clock node timeout");
    check(get(MemArea_X,0x75001),expected,"Tape clock target");++tape;
   }
  }
  if(rate!=48000)continue;
  if(i<128)presets.roomTempo48k[i]=tempo; // actual original integer resource rows
  check(*e::controlQ16(bpm),raw,"effect Q16 input");
  const auto effectWord=e::word48k(presets.roomTempo48k,raw);if(!effectWord)throw std::runtime_error("effect clock rejected");
  check(*effectWord,tempo,"effect clock word");room->setPresets(presets);
  for(unsigned profile=0;profile<4;++profile)for(double beats:{.125,.5,1.,4.}) {
   put(MemArea_X,0x1065,0);put(MemArea_X,0x106a,std::llround(beats*48.));put(MemArea_X,0x106b,0);put(MemArea_X,0x1069,0);
   put(MemArea_Y,0x1065,presets.reverb[profile].geometry[42]*512);put(MemArea_Y,0x1066,0);put(MemArea_Y,0x106f,1);
   put(MemArea_X,0x46d93,0);put(MemArea_X,0x46d94,0);put(MemArea_X,0x1f75,tempo);
   wr(Reg_R1,0x1000);wr(Reg_R4,0x1000);run(0x50e47);
   const auto target=room->target(profile,0,true,beats,bpm);if(!target)throw std::runtime_error("Room target rejected");
   check(*target,get(MemArea_X,0x1066),"Room synchronized target");++rooms;
  }
  fixed->setPresets(presets);fixed->setFilterTables(filters);fixed->setSendCurve(&resources->mix);
  for(unsigned mode=6;mode<=22;++mode) {
   wr(Reg_R1,0x1000);wr(Reg_R4,0x1000);setRaw(int(mode*65536));run(0x50e06);
   put(MemArea_X,0x1069,0);put(MemArea_Y,0x106f,1);put(MemArea_Y,0x1066,0);put(MemArea_X,0x1f75,tempo);
   wr(Reg_R1,0x1000);wr(Reg_R4,0x1000);run(0x50e47);
   fixed->reset();if(!fixed->configure(mode,95,64,64,bpm))throw std::runtime_error("fixed Classic cold target rejected");
   const auto& state=fixed->stream()->state();check(state.targetX66,get(MemArea_X,0x1066),"Classic target");
   check(state.currentY66,get(MemArea_Y,0x1066),"Classic current");++classic;
  }
 }
 if(whole<256||fractional<2000||tape!=46152||!capped||classic!=21794||rooms!=20512)throw std::runtime_error("incomplete tempo cohort");
 std::cout<<"PASS original fractional effect tempo whole="<<whole<<" fractional="<<fractional<<" tape_words="<<tape<<" caps="<<capped<<" classic_targets="<<classic<<" room_targets="<<rooms<<" checks="<<checks<<" max_error=0\n";
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
