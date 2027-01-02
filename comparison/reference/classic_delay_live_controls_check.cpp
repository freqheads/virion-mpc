#include "virion/ti2_classic_delay_static.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <string_view>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::classic_delay;
#ifdef DSP56K_FORCE_INTERPRETER
static_assert(!g_useJIT,"Use matching FORCE_INTERPRETER libraries");
#endif
int main(int argc,char** argv) {
 if(argc!=4&&argc!=5)return 2;
 const bool moving=argc==5;
 if(moving&&std::string_view(argv[4])!="moving")return 2;
 DefaultMemoryValidator validator;PeripheralsNop px,py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 std::ifstream seed(argv[1]);unsigned area,address,value;
 while(seed>>std::hex>>area>>address>>value)memory.set(EMemArea(area),address,value);
 if(!seed.eof())return 2;
 std::ifstream file(argv[3],std::ios::binary);std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file),{}};
 const auto controls=c::Resources::parse(bytes.data(),bytes.size());if(!controls)return 2;
 const auto put=[&](EMemArea a,unsigned at,c::I v){memory.set(a,at,unsigned(v)&0xffffffu);};
 const auto get=[&](EMemArea a,unsigned at){return c::raw(memory.get(a,at));};
 const auto wr=[&](EReg reg,unsigned v){dsp.writeReg(reg,TReg24(v&0xffffffu));};
 const auto run=[&](unsigned entry){
  wr(Reg_SR,0);wr(Reg_SP,0);dsp.writeReg(Reg_SC,TReg5(0));wr(Reg_LA,0x13579);wr(Reg_LC,0x17);
  for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
  dsp.memWriteP(0x1ef0,0xbf080);dsp.memWriteP(0x1ef1,entry);dsp.setPC(0x1ef0);
  unsigned count=0;while(unsigned(dsp.getPC().var)!=0x1ef2&&count++<20000)dsp.execInterpreter();
  if(unsigned(dsp.getPC().var)!=0x1ef2){std::cerr<<"watchdog PC="<<std::hex<<dsp.getPC().var<<'\n';return false;}return true;
 };
 const auto setRaw=[&](int q){wr(Reg_R1,0x1000);wr(Reg_R4,0x1000);wr(Reg_Y0,unsigned(q));wr(Reg_A1,unsigned(q));wr(Reg_A0,0);dsp.writeReg(Reg_A2,TReg8(0));};
 dsp.memWriteP(0x1ff10,0x0d01bd);dsp.memWriteP(0x1ff11,0x0af080);dsp.memWriteP(0x1ff12,0x50de5);
 std::mt19937 random(680071);std::uint64_t checks=0,visits=0,zeroSendTail=0,rails=0,timeChanges=0;
 constexpr int mixRaw[]{95,0,127,31,64,1,126,100};
 constexpr int feedbackRaw[]{64,127,0,1,100,32,126,95};
 constexpr int colorRaw[]{64,0,127,31,96,1,126,80};
 constexpr int ratios[]{0x7fffff,0x400000,-0x400000,0x2aaaab,-0x555555,0x200000};
 for(unsigned test=0;test<12;++test) {
  c::Ring ring;ring.cursor=test%2;
  for(auto& w:ring.words)w=test%2?int(random()&0x3ffffu)-0x20000:0;
  for(unsigned i=0;i<c::Ring::count;++i)put(MemArea_Y,0x80000+i,ring.words[i]);
  for(unsigned i=0;i<0x90;++i){put(MemArea_X,0x1000+i,0);put(MemArea_Y,0x1000+i,0);}
  c::State state;state.modeX64=0x10000;state.stampY6F=1;state.maximumY65=0x7f0000;
  state.timeX65=state.targetX66=state.currentY66=0x180000+int(test)*0x20000;
  state.rightY6B=ratios[test%6];state.oscillator.waveform=0x334;
  for(auto p:std::array<std::pair<unsigned,int>,10>{{{0x64,state.modeX64},{0x65,state.timeX65},{0x66,state.targetX66},{0x69,0},{0x6a,0},{0x6b,0},{0x60,0},{0x61,0x334},{0x62,0},{0x5d,0}}})put(MemArea_X,0x1000+p.first,p.second);
  for(auto p:std::array<std::pair<unsigned,int>,8>{{{0x65,state.maximumY65},{0x66,state.currentY66},{0x69,0},{0x6a,0},{0x6b,state.rightY6B},{0x6f,1},{0x60,0},{0x61,0}}})put(MemArea_Y,0x1000+p.first,p.second);
  put(MemArea_Y,0x1064,0x80000+ring.cursor);
  put(MemArea_X,0x1f00,0x72000);put(MemArea_X,0x1f01,0x74000);put(MemArea_X,1,0x1000);put(MemArea_Y,1,0x1000);
  put(MemArea_X,0x46d91,1);put(MemArea_X,0x484b5,0x400000);put(MemArea_X,0x1f75,0);put(MemArea_X,0x46d93,0);put(MemArea_X,0x46d94,0);put(MemArea_X,0x1f48,0);put(MemArea_Y,0xb48,1024);put(MemArea_Y,0x4856b,4);
  const int colorRate=test%3==0?-0x200000:test%3==1?-0x100000:0;
  put(MemArea_X,0x484b7,colorRate);
  auto stream=std::make_unique<c::StaticStream>();if(!stream->restore(ring,state))return 2;
  for(unsigned vector=0;vector<128;++vector) {
   const unsigned ordinal=(vector+test)%8;const int mix=mixRaw[ordinal]*65536,feedback=feedbackRaw[ordinal]*65536,color=colorRaw[ordinal]*65536;
   auto nativeControls=stream->state();
   if(!c::mix(nativeControls,*controls,mix)||!c::feedback(nativeControls,feedback)||!c::color(nativeControls,*controls,color,colorRate)||
      (!moving&&!stream->setControls(nativeControls.wetX63,nativeControls.dryY63,nativeControls.feedbackY6A,nativeControls.filter)))return 2;
   if(moving) {
    constexpr int rates[]{0x3e8000,0x400000,0x4406f7},clocks[]{0,512,1024};
    const c::StaticStream::TimeClock clock{0,rates[(test+vector/16)%3],vector%64==0?1:0,
                                          vector%17==0?1:0,clocks[(test+vector/8)%3]};
    nativeControls.timeX65=0x180000+int((vector+test)%32)*0x18000;
    nativeControls.rightY6B=ratios[(test+vector/32)%6];
    if(!stream->setTimeControls(nativeControls,clock)){std::cerr<<"moving admission test="<<test<<" vector="<<vector<<'\n';return 2;}
    put(MemArea_X,0x1065,nativeControls.timeX65);put(MemArea_Y,0x106b,nativeControls.rightY6B);
    put(MemArea_X,0x484b5,clock.rate484B5);put(MemArea_X,0x46d93,clock.initial46D93);
    put(MemArea_X,0x46d94,clock.event46D94);put(MemArea_Y,0xb48,clock.rampYB48);
   }
   setRaw(mix);if(!run(0x1ff10))return 2;
   setRaw(feedback);if(!run(0x50ea4))return 2;
   setRaw(color);if(!run(0x50ecb))return 2;
   const auto& prepared=stream->state();
   const std::array<int,6> want{{prepared.wetX63,prepared.dryY63,prepared.feedbackY6A,prepared.filter.b0,prepared.filter.b1,prepared.filter.feedback}};
   const std::array<int,6> actual{{get(MemArea_X,0x1063),get(MemArea_Y,0x1063),get(MemArea_Y,0x106a),get(MemArea_Y,0x106c),get(MemArea_Y,0x106d),get(MemArea_Y,0x106e)}};
   for(unsigned i=0;i<want.size();++i){++checks;if(want[i]!=actual[i]){std::cerr<<"control test="<<test<<" vector="<<vector<<" field="<<i<<'\n';return 1;}}
   c::Stereo input{};for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<64;++i){input[ch][i]=vector<16?int(random()&0x3ffffu)-0x20000:0;put(MemArea_X,(ch?0x74000:0x72000)+i,input[ch][i]);}
   wr(Reg_R1,0x1000);wr(Reg_R4,0x1000);if(!run(0x50c93))return 2;
   const auto previousTime=stream->state().currentY66;
   for(unsigned i=0;i<64;++i) {
    const auto out=stream->step({input[0][i],input[1][i]});if(!out)return 2;
    for(unsigned ch=0;ch<2;++ch){++checks;const auto original=get(MemArea_X,(ch?0x74000:0x72000)+i);if((*out)[ch]!=original){std::cerr<<"audio test="<<test<<" vector="<<vector<<" channel="<<ch<<" sample="<<i<<" native="<<(*out)[ch]<<" original="<<original<<'\n';return 1;}if(vector>=16&&!mix)zeroSendTail+=original!=0;rails+=original==0x7fffff||original==-0x800000;}
   }
   if(moving) {
    const auto& s=stream->state();timeChanges+=s.currentY66!=previousTime;
    const std::array<int,4> wanted{{s.targetX66,s.currentY66,s.depthY69,s.stampY6F}},
      observed{{get(MemArea_X,0x1066),get(MemArea_Y,0x1066),get(MemArea_Y,0x1069),get(MemArea_Y,0x106f)}};
    for(unsigned k=0;k<wanted.size();++k){++checks;if(wanted[k]!=observed[k]){std::cerr<<"moving time test="<<test<<" vector="<<vector<<" field="<<k<<'\n';return 1;}}
   }
   for(unsigned i=0;i<c::Ring::count;++i){++checks;if(stream->ring().words[i]!=get(MemArea_Y,0x80000+i)){std::cerr<<"ring test="<<test<<" vector="<<vector<<" at="<<i<<'\n';return 1;}}
   ++checks;if(0x80000+stream->ring().cursor!=unsigned(memory.get(MemArea_Y,0x1064)))return 1;
   for(unsigned ch=0;ch<2;++ch){const auto& h=stream->state().history[ch];const std::array<int,4> wanted{{h.delayHigh,int(h.delayLow),h.input,h.output}},observed{{get(MemArea_X,0x1067+ch),int(memory.get(MemArea_Y,0x1067+ch)),get(MemArea_X,0x106c+2*ch),get(MemArea_X,0x106d+2*ch)}};for(unsigned k=0;k<4;++k){++checks;if(wanted[k]!=observed[k]){std::cerr<<"history test="<<test<<" vector="<<vector<<" channel="<<ch<<" field="<<k<<'\n';return 1;}}}
   ++visits;
  }
 }
 if(!zeroSendTail){std::cerr<<"No zero-Send positive tail\n";return 1;}
 if(moving&&!timeChanges)return 1;
 std::cout<<(moving?"PASS original moving Classic time/ramp and live receiver sample stream":"PASS original live Classic Send/feedback/Color receivers and retained native sample stream")
          <<" visits="<<visits<<" checks="<<checks<<" zero_send_tail_words="<<zeroSendTail<<" output_rails="<<rails;
 if(moving)std::cout<<" moving_time_visits="<<timeChanges;
 std::cout<<" max_error=0\n";
}
