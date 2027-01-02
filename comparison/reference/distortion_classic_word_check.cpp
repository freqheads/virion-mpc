#include "virion/ti2_distortion_classic_graph.hpp"
#include "virion/ti2_distortion_primary_stream.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>
using namespace dsp56k;
static_assert(!g_useJIT,"Reference requires matching FORCE_INTERPRETER headers/archives");
namespace c=virion::ti2::distortion_classic_word;
int main(int argc,char** argv) {
 try {
  if(argc!=4&&argc!=5)return 2;
  const bool primaryStream=argc==5&&std::string(argv[4])=="--primary-stream";
  const bool lightGraph=argc==5&&std::string(argv[4])=="--light-graph";
  const bool primaryDry=argc==5&&std::string(argv[4])=="--primary-dry";
  const bool hardLive=argc==5&&std::string(argv[4])=="--hard-live";
  if(argc==5&&!primaryStream&&!lightGraph&&!primaryDry&&!hardLive)return 2;
  DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
  std::ifstream f(argv[1]);unsigned area,at,w;while(f>>std::hex>>area>>at>>w)memory.set(EMemArea(area),at,w);if(!f.eof())return 2;
  const auto put=[&](EMemArea a,unsigned p,int x){memory.set(a,p,unsigned(x)&0xffffff);};
  const auto get=[&](EMemArea a,unsigned p){const auto x=memory.get(a,p);return x&0x800000?int(x)-0x1000000:int(x);};
  const auto wr=[&](EReg r,unsigned x){dsp.writeReg(r,TReg24(x));};
  const auto run=[&](unsigned entry){
   wr(Reg_SR,0);wr(Reg_SP,0);wr(Reg_SC,0);for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);wr(Reg_R1,0x1000);wr(Reg_R4,0x1000);
   memory.set(MemArea_P,0x1ef0,0x0bf080);memory.set(MemArea_P,0x1ef1,entry);dsp.setPC(0x1ef0);unsigned steps=0;
   while(unsigned(dsp.getPC().var)!=0x1ef2&&steps++<20000)dsp.execInterpreter();if(unsigned(dsp.getPC().var)!=0x1ef2)throw std::runtime_error("timeout");
  };
  std::ifstream r(argv[2],std::ios::binary);std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(r)),{});const auto resources=c::Resources::parse(bytes.data(),bytes.size());if(!resources)throw std::runtime_error("resource parse");
  std::ifstream cr(argv[3],std::ios::binary);std::vector<unsigned char> controlBytes((std::istreambuf_iterator<char>(cr)),{});const auto controlResources=c::ControlResources::parse(controlBytes.data(),controlBytes.size());if(!controlResources)throw std::runtime_error("control resource parse");
  constexpr std::array<unsigned,4> centers{{0x4555b,0x4575d,0x4595f,0x45b61}};
  for(unsigned row=0;row<4;++row)for(unsigned i=0;i<1026;++i)if(resources->initialized[row][i]) {
   const auto address=centers[row]-512+i;
   if(lightGraph||primaryDry) {
    // Independent original fresh MMU + ordered loader only. The new native
    // startup-owned cells must match it; never feed them back into the oracle.
    if(get(MemArea_X,address)!=resources->curve[row][i])throw std::runtime_error("independent original loader/Light allocation differs");
   } else put(MemArea_X,address,resources->curve[row][i]);
  }
  std::mt19937 rng(670067);const auto word=[&](){return int(rng()&0xffffff)-8388608;};
  const auto check=[&](const char* name,int actual,int expected,unsigned test,unsigned i){if(actual==expected)return;std::cerr<<"FAIL "<<name<<" test="<<test<<" i="<<i<<" actual="<<actual<<" expected="<<expected<<'\n';throw std::runtime_error(name);};
  if(hardLive){
   namespace cm=virion::ti2::canonical_memory;
   constexpr unsigned first=0x45b61-512,last=first+1025,mutableBegin=0x45c63;
   cm::Owner nativeMemory;
   std::array<cm::Seed,1026> seed{};
   for(unsigned i=0;i<seed.size();++i)seed[i]={cm::Area::x,first+i,get(MemArea_X,first+i)};
   if(nativeMemory.prepare(seed.data(),seed.size())!=cm::Status::applied)return 2;
   c::Graph graph;if(!graph.construct(4))return 2;
   c::GraphVisit v;v.mix=0x7fffff;v.unity=0x7fffff;v.legacySelector=4;v.hardCurveOwner=&nativeMemory;
   unsigned outerSamples=0,words=0;
   for(unsigned test=0;test<4096;++test){
    v.legacy={word(),test%2?0x7fffff:int(rng()&0x7fffff)};
    v.rate=controlResources->firstOrder.rateWords[(test/2)%2];
    const auto controls=c::controls(*resources,4,v.legacy);
    if(!controls)return 2;
    // Drive two independent owners with the same explicit changes to the
    // mutable neighbor region. The original sample stores never seed native.
    for(unsigned at=mutableBegin;at<=last;++at){
     const auto value=word();
     put(MemArea_X,at,value);
     if(nativeMemory.write(test%2?cm::Area::y:cm::Area::p,at,value)!=cm::Status::applied)return 2;
    }
    std::array<std::array<int,64>,2> audio{};
    for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<66;++i){
     const int value=i==0?0x7fffff:i==1?-0x800000:word();
     put(MemArea_X,0x72000+ch*512+i,value);
     if(i<64){
      audio[ch][i]=value;
      const auto index=c::rt::detail::floorShiftI64<24>(2*std::int64_t(controls->scale)*value);
      outerSamples+=0x45b61+index+1>=mutableBegin;
     }
    }
    put(MemArea_X,0,0x1000);put(MemArea_Y,0,0x1000);
    put(MemArea_X,0x1f00,0x72000);put(MemArea_X,0x1f01,0x72200);
    put(MemArea_X,0x1033,0x1453f0);put(MemArea_X,0x1034,v.legacy.x34);
    put(MemArea_Y,0x1034,v.legacy.y34);put(MemArea_Y,0x4856e,32);
    run(0x506de);
    if(!graph.processOriginal(*resources,*controlResources,v,audio))return 2;
    check("live Hard scale",get(MemArea_X,0xb31),controls->scale,test,0);
    check("live Hard gain",get(MemArea_X,0xb33),controls->gain,test,0);
    for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<64;++i){
     check("live Hard word",get(MemArea_X,0x72000+ch*512+i),audio[ch][i],test,i);
     ++words;
    }
   }
   if(!outerSamples)return 2;
   std::cout<<"PASS Hard physical lookup vectors=4096 audioWords="<<words<<" liveNeighborSamples="<<outerSamples<<" maxError=0\n";
   return 0;
  }
  unsigned audio=0,control=0,histories=0,unavailable=0,nullWords=0;
  for(unsigned test=0;test<16384;++test){
   const unsigned selector=test%4+1;
   c::RawControls raw{word(),int(rng()&0x7fffff)};
   if(test<512)raw={0x200000,int((test/4)*65536)};
   if(test%17==0)raw.x34=0;if(test%19==0)raw.y34=0x7fffff;
   const unsigned frames=std::array<unsigned,5>{{2,4,16,64,128}}[test%5];
   std::array<std::array<int,128>,2> expected{};
   for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<frames+2;++i){int v=test%23?word():0;if(i<frames)expected[ch][i]=v;put(MemArea_X,0x72000+ch*512+i,v);}
   const auto controls=c::controls(*resources,selector,raw);if(!controls)return 2;bool available=true;
   for(auto& channel:expected)for(unsigned i=0;i<frames;++i){const auto value=c::process(*resources,selector,*controls,channel[i]);if(!value)available=false;else channel[i]=*value;}if(!available)++unavailable;
   put(MemArea_X,0,0x1000);put(MemArea_Y,0,0x1000);put(MemArea_X,0x1f00,0x72000);put(MemArea_X,0x1f01,0x72200);
   put(MemArea_X,0x1033,0x1453e4+int(selector-1)*4);put(MemArea_X,0x1034,raw.x34);put(MemArea_Y,0x1034,raw.y34);put(MemArea_Y,0x4856e,int(frames/2));
   std::array<int,4> h{{word(),word(),word(),word()}};put(MemArea_X,0x1035,h[0]);put(MemArea_Y,0x1035,h[1]);put(MemArea_X,0x1036,h[2]);put(MemArea_Y,0x1036,h[3]);
   run(0x506de);
   check("scale",get(MemArea_X,0xb31),controls->scale,test,0);check("gain",get(MemArea_X,0xb33),controls->gain,test,0);control+=2;
   check("historyX35",get(MemArea_X,0x1035),h[0],test,0);check("historyY35",get(MemArea_Y,0x1035),h[1],test,0);check("historyX36",get(MemArea_X,0x1036),h[2],test,0);check("historyY36",get(MemArea_Y,0x1036),h[3],test,0);histories+=4;
   if(available)for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<frames;++i){check("audio",get(MemArea_X,0x72000+ch*512+i),expected[ch][i],test,i);++audio;}
  }
  for(unsigned test=0;test<1024;++test){
   std::array<int,128> source{};for(unsigned i=0;i<128;++i){source[i]=word();put(MemArea_X,0x72000+i,source[i]);}put(MemArea_X,0x1033,0);run(0x506de);
   for(unsigned i=0;i<128;++i){check("null",get(MemArea_X,0x72000+i),source[i],test,i);++nullWords;}
  }
  unsigned graphWords=0,graphStates=0,producerWords=0,fractional=0;
  bool complete=true;for(unsigned row=0;row<4;++row)if(primaryDry?row<3:lightGraph?row==0:(!primaryStream||row==1||row==2))for(auto w:resources->initialized[row])complete=complete&&w;
  if(complete){
   c::Graph graph;if(!graph.construct(primaryStream?2:1))return 2;
   c::PrimaryStream stream;if((primaryStream||lightGraph)&&!stream.construct(lightGraph?1:2))return 2;
   c::PrimaryStream dryStream;const c::Resources unused{};
   if(primaryDry&&!dryStream.construct(1))return 2;
   std::array<std::array<int,2>,2> trebleHistory{};
   std::array<std::array<int,4>,2> highcutHistory{};
   std::array<int,2> dryHistory{{-8388608,-8388608}},wetHistory=dryHistory;
   int trebleCountdown=0,highcutCountdown=0;
   const auto node=[&](unsigned entry,std::vector<unsigned> args){
    wr(Reg_SR,0);wr(Reg_SP,0);wr(Reg_SC,0);for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
    for(unsigned i=0;i<args.size();++i)put(MemArea_X,0x70000+i,int(args[i]));put(MemArea_X,0x70000+unsigned(args.size()),0x71000);
    wr(Reg_R3,0x70000);dsp.setPC(entry);unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x71000&&steps++<20000)dsp.execInterpreter();if(unsigned(dsp.getPC().var)!=0x71000)throw std::runtime_error("node timeout");
   };
   const auto gate=[&](int current,int& previous,int reload,unsigned test){
    put(MemArea_X,0x74000,current);put(MemArea_X,0x1fa7,reload);
    wr(Reg_SR,0);wr(Reg_SP,0);wr(Reg_SC,0);for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
    const std::array<int,7> args{{0x74000,previous,4,0x71000,0,0,0x71001}};for(unsigned i=0;i<args.size();++i)put(MemArea_X,0x70000+i,args[i]);wr(Reg_R3,0x70000);dsp.setPC(0x54e29);unsigned steps=0;while(dsp.getPC().var!=0x71000&&dsp.getPC().var!=0x71001&&steps++<100)dsp.execInterpreter();
    const int want=current?reload:std::max(0,previous-64);check("gate countdown",get(MemArea_X,0x70001),want,test,0);previous=want;
    const bool active=std::int64_t(current)+want!=0;if(dsp.getPC().var!=(active?0x71000u:0x71001u))throw std::runtime_error("gate route");return active;
   };
   const auto produce=[&](c::GraphVisit& visit,unsigned test){
     put(MemArea_Y,0x43,visit.rate);put(MemArea_X,0x1f04,visit.unity);
     const auto tc=c::trebleCoefficients(*controlResources,visit.treble,visit.rate);const auto hc=c::highcutCoefficients(*controlResources,visit.highcut,visit.unity,visit.rate);if(!tc||!hc)throw std::runtime_error("native coefficient producer");
     visit.trebleCoefficients=*tc;visit.highcutCoefficients=*hc;
     put(MemArea_X,0x75000,visit.treble);node(0x5b98e,{0x75000,0x1f05,0x75010});node(0x5b9c1,{0x75010,0x5ac78,0x1f15,0x75011});node(0x5b9c1,{0x75010,0x1f05,0x75011,0x75012});node(0x5b944,{0x75010,0x5ac77,0x75010});node(0x5bb19,{0x75011,0x75011});node(0x5bb19,{0x75012,0x75012});node(0x594a8,{0x75010,0x1f16,0});node(0x59509,{0x75011,0x75012});
     unsigned at=0x38;for(auto value:{tc->b0,tc->b1,tc->feedback}){check("treble producer",get(MemArea_Y,at),value,test,at);++at;++producerWords;}
     put(MemArea_X,0x75000,visit.highcut);node(0x5ba12,{0x75000,0x1e74,0x1e73,0x75010});node(0x595bd,{0x75010,0x1f10,0x1f04,0x4595f1});
     at=0x38;for(auto value:{hc->b0,hc->b1,hc->b2,hc->f1,hc->f2}){check("highcut producer",get(MemArea_Y,at),value,test,at);++at;++producerWords;}
   };
   for(unsigned test=0;test<8192;++test){
    c::GraphVisit visit;visit.mix=test%13==0?0x7fffff:test%17==0?0:word();visit.treble=test%7<3?int(rng()&0x7fffff):0;visit.highcut=test%11<5?int(rng()&0x7fffff):0;visit.unity=0x7fffff;visit.reload=test%19==0?0:128;visit.legacySelector=lightGraph?(test%17?1:0):primaryStream?(test%17?2+test%2:0):test%5;if(test%29==0)visit.reload=-visit.treble;if(test%31==0)visit.mix=0x7fffef;if(test%37==0)visit.mix=0x7ffff0;
    if(primaryDry){visit.mix=0;visit.legacySelector=1+test%3;}
    visit.legacy={word(),int(rng()&0x7fffff)};visit.trebleCoefficients=virion::ti2::character::FirstOrderCoefficients{word(),word(),word()};visit.highcutCoefficients=virion::ti2::character::BiquadCoefficients{word(),word(),word(),word(),word()};
    visit.rate=controlResources->firstOrder.rateWords[(test/2)%2];if(test%2)produce(visit,test);
    std::array<std::array<int,64>,2> expected{};for(unsigned ch=0;ch<2;++ch)for(unsigned i=0;i<66;++i){const int value=test%23?word():0;put(MemArea_X,0x72000+ch*512+i,value);if(i<64)expected[ch][i]=value;}
    const auto input=expected;
    if(!graph.process(*resources,visit,expected))throw std::runtime_error("native graph");
    if(primaryDry){
     auto eliminated=visit;eliminated.treble=eliminated.highcut=eliminated.reload=0;eliminated.legacySelector=0;
     if(!dryStream.begin(unused,eliminated))throw std::runtime_error("eliminated dry begin");
     for(unsigned i=0;i<64;++i){const auto actual=dryStream.step(unused,{input[0][i],input[1][i]});if(!actual)throw std::runtime_error("eliminated dry sample");for(unsigned ch=0;ch<2;++ch)check("eliminated dry audio",(*actual)[ch],expected[ch][i],test,i);}
     for(unsigned ch=0;ch<2;++ch){check("eliminated dry gain",dryStream.dryHistory()[ch].previousTarget,graph.dryHistory()[ch].previousTarget,test,ch);check("eliminated wet gain",dryStream.wetHistory()[ch].previousTarget,graph.wetHistory()[ch].previousTarget,test,ch);}
    }
    if(primaryStream||lightGraph){
     if(!stream.begin(*resources,visit))throw std::runtime_error("primary stream begin");
     for(unsigned i=0;i<64;++i){const auto actual=stream.step(*resources,{input[0][i],input[1][i]});if(!actual)throw std::runtime_error("primary stream sample");for(unsigned ch=0;ch<2;++ch)check("primary stream audio",(*actual)[ch],expected[ch][i],test,i);}
     check("primary stream treble countdown",stream.trebleCountdown(),graph.trebleCountdown(),test,0);
     check("primary stream highcut countdown",stream.highcutCountdown(),graph.highcutCountdown(),test,0);
     for(unsigned ch=0;ch<2;++ch){
      check("primary stream dry",stream.dryHistory()[ch].previousTarget,graph.dryHistory()[ch].previousTarget,test,ch);
      check("primary stream wet",stream.wetHistory()[ch].previousTarget,graph.wetHistory()[ch].previousTarget,test,ch);
      check("primary stream treble input",stream.trebleHistory()[ch].previousInput,graph.trebleHistory()[ch].previousInput,test,ch);
      check("primary stream treble output",stream.trebleHistory()[ch].previousOutput,graph.trebleHistory()[ch].previousOutput,test,ch);
      const auto a=stream.highcutHistory()[ch],b=graph.highcutHistory()[ch];
      check("primary stream highcut input1",a.input1,b.input1,test,ch);check("primary stream highcut input2",a.input2,b.input2,test,ch);
      check("primary stream highcut output1",a.output1,b.output1,test,ch);check("primary stream highcut output2",a.output2,b.output2,test,ch);
     }
    }
    put(MemArea_Y,0x22,64);put(MemArea_Y,0x26,31);put(MemArea_Y,0x27,0);put(MemArea_Y,0x24,63);put(MemArea_Y,0x20,6);
    const bool mix=visit.mix<0x7ffff0;
    if(mix){
     put(MemArea_X,0x74100,visit.mix);put(MemArea_X,0x74101,visit.unity);node(0x5bbcc,{0x74100,0x74101,0x73000,0x73001});
     for(unsigned ch=0;ch<2;++ch){node(0x5af5f,{0x73000,0x72000+ch*512,0x72400+ch*512,unsigned(dryHistory[ch])});dryHistory[ch]=get(MemArea_X,0x70003);}
    }
    if(gate(visit.treble,trebleCountdown,visit.reload,test)){
     const auto coeff=*visit.trebleCoefficients;put(MemArea_Y,0x38,coeff.b0);put(MemArea_Y,0x39,coeff.b1);put(MemArea_Y,0x3a,coeff.feedback);
     for(unsigned ch=0;ch<2;++ch){node(0x59554,{0x72000+ch*512,0x72000+ch*512,unsigned(trebleHistory[ch][0]),unsigned(trebleHistory[ch][1])});for(unsigned i=0;i<2;++i)trebleHistory[ch][i]=get(MemArea_X,0x70002+i);}
    }
    put(MemArea_X,0,0x1000);put(MemArea_Y,0,0x1000);put(MemArea_X,0x1f00,0x72000);put(MemArea_X,0x1f01,0x72200);put(MemArea_Y,0x4856e,32);
    put(MemArea_X,0x1033,visit.legacySelector?0x1453e4+int(visit.legacySelector-1)*4:0);put(MemArea_X,0x1034,visit.legacy.x34);put(MemArea_Y,0x1034,visit.legacy.y34);run(0x506de);
    if(gate(visit.highcut,highcutCountdown,visit.reload,test)){
     const auto coeff=*visit.highcutCoefficients;unsigned at=0x38;for(auto value:{coeff.b0,coeff.b1,coeff.b2,coeff.f1,coeff.f2})put(MemArea_Y,at++,value);
     for(unsigned ch=0;ch<2;++ch){node(0x596a1,{0x72000+ch*512,0x72000+ch*512,unsigned(highcutHistory[ch][0]),unsigned(highcutHistory[ch][1]),unsigned(highcutHistory[ch][2]),unsigned(highcutHistory[ch][3])});for(unsigned i=0;i<4;++i)highcutHistory[ch][i]=get(MemArea_X,0x70002+i);}
    }
    if(mix)for(unsigned ch=0;ch<2;++ch){node(0x5aff2,{0x73001,0x72000+ch*512,0x72400+ch*512,0x72000+ch*512,unsigned(wetHistory[ch])});wetHistory[ch]=get(MemArea_X,0x70004);}
    for(unsigned ch=0;ch<2;++ch){
     check("graph dry history",dryHistory[ch],graph.dryHistory()[ch].previousTarget,test,ch);check("graph wet history",wetHistory[ch],graph.wetHistory()[ch].previousTarget,test,ch);
     check("graph treble input",trebleHistory[ch][0],graph.trebleHistory()[ch].previousInput,test,ch);check("graph treble output",trebleHistory[ch][1],graph.trebleHistory()[ch].previousOutput,test,ch);
     const auto h=graph.highcutHistory()[ch];unsigned i=0;for(auto value:{h.input2,h.input1,h.output2,h.output1})check("graph highcut history",highcutHistory[ch][i++],value,test,ch);graphStates+=8;
     for(unsigned i=0;i<64;++i){check("graph audio",get(MemArea_X,0x72000+ch*512+i),expected[ch][i],test,i);++graphWords;}
    }
    check("graph treble countdown",trebleCountdown,graph.trebleCountdown(),test,0);check("graph highcut countdown",highcutCountdown,graph.highcutCountdown(),test,0);graphStates+=2;
   }
   for(unsigned axis=0;axis<2;++axis)for(unsigned rate=0;rate<2;++rate)for(unsigned value=0x7f0001;value<=0x7fffff;++value){
    c::GraphVisit visit;visit.treble=axis?0x5f1873:int(value);visit.highcut=axis?int(value):0x6c2381;visit.unity=0x7fffff;visit.rate=controlResources->firstOrder.rateWords[rate];produce(visit,value);++fractional;
   }

  }
  if(lightGraph)std::cout<<"PASS startup-owned Light graph/stream1 vectors=8192 graphAudioWords="<<graphWords<<" graphStateWords="<<graphStates<<" maxError=0; independently initialized original memory, no native curve feedback\n";
  if(primaryDry)std::cout<<"PASS never-wet primary dry endpoint vectors=8192 graphAudioWords="<<graphWords<<" maxError=0; no initialized lookup cells in eliminated stream, full original wet branch retained in independent oracle; wet histories intentionally not equivalent\n";
  if(primaryStream)std::cout<<"PASS scoped Soft/Medium stream2/3 vectors=8192 graphAudioWords="<<graphWords<<" graphStateWords="<<graphStates<<" maxError=0; no unavailable curve words consumed\n";
  std::cout<<"PASS original P506DE primary distortion contexts=16384 audioWords="<<audio<<" controlWords="<<control<<" retainedHistoryWords="<<histories<<" nullWords="<<nullWords<<" unavailableAudioVectors="<<unavailable<<" graphAudioWords="<<graphWords<<" graphStateWords="<<graphStates<<" producerWords="<<producerWords<<" highFractionContexts="<<fractional<<" maxError=0\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}return 0;
}
