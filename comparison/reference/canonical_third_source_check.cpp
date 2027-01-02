#include "virion/ti2_canonical_third_source.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <string_view>
using namespace dsp56k;namespace t=virion::ti2::canonical_third;namespace pc=virion::ti2::program_context;
namespace physical_ram=virion::ti2::canonical_memory;

namespace {
template<class Visit>
void physicalWords(const Visit& visit) {
 for(const auto area:{t::Area::x,t::Area::y,t::Area::p}){
  const unsigned limit=area==t::Area::x?physical_ram::Owner::end:physical_ram::Owner::externalBegin;
  for(unsigned at=0;at<limit;++at)visit(area,at);
 }
}
}

int main(int argc,char**argv){try{
 const bool retained=argc==3&&std::string_view(argv[2])=="--retained-selector64";
 if(argc!=2&&!retained)return 2;DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
 {std::ifstream seed(argv[1]);unsigned bank,at,value;while(seed>>std::hex>>bank>>at>>value)memory.set(EMemArea(bank),at,value);if(!seed.eof())return 2;}
 const auto get=[&](t::Area area,unsigned at){return t::Word(dsp_lab::sign_extend(memory.get(area==t::Area::x?MemArea_X:area==t::Area::y?MemArea_Y:MemArea_P,at),24));};
 const auto put=[&](t::Area area,unsigned at,t::Word value){if(area==t::Area::p)dsp.memWriteP(at,unsigned(value)&0xffffffu);else memory.set(area==t::Area::x?MemArea_X:MemArea_Y,at,unsigned(value)&0xffffffu);};
 const auto wr=[&](EReg r,unsigned v){dsp.writeReg(r,TReg24(v&0xffffffu));};
 const auto key=[](t::Area area,unsigned at){return *virion::ti2::canonical_memory::Owner::key(area,at);};
 const auto areaForKey=[](unsigned key){return key>>24==2?t::Area::p:key>>24==1?t::Area::y:t::Area::x;};
 std::mt19937 rng(100021);const auto word=[&](){return t::Word(dsp_lab::sign_extend(rng()&0xffffffu,24));};
 std::uint64_t checks=0,visits=0,active=0,crossings=0,refreshes=0,changed=0;
 unsigned receiverVisits=0,aliasEdits=0,aliasOutputChanges=0;
 for(unsigned test=0;test<(retained?32u:2048u);++test){
  const unsigned physical=0x50+(test%55)*0x32,expanded=0x45c80+(test%55)*59,part=test%2?0x72040:0x2000,partY=pc::partY(part),exponent=6+test%4,frames=1u<<exponent;
  for(auto area:{t::Area::x,t::Area::y}){
   for(unsigned i=0;i<0x40;++i)put(area,i,word());
   for(unsigned i=0;i<0x170;++i)put(area,part-0x40+i,0);
   for(unsigned i=0;i<0x170;++i)put(area,partY-0x40+i,0);
   for(unsigned i=0;i<50;++i)put(area,physical+i,word());
   for(unsigned i=0;i<14;++i)put(area,0xb1c+i,word());
  }
  for(unsigned i=0;i<59;++i)put(t::Area::x,expanded+i,word());
  const auto x=[&](int offset,t::Word v){put(t::Area::x,unsigned(int(part)+offset),v);};const auto y=[&](int offset,t::Word v){put(t::Area::y,unsigned(int(partY)+offset),v);};
  x(0x111,retained||test%17?0:0x10000);const unsigned mode=retained?1:test%71;x(-0xf,int(mode*65536));
  y(0,0x200000);y(1,int((test*7)%128)*65536);y(-0xf,0x180000);x(-1,0x200000);
  for(int offset:{-3,-0xe,2,7})x(offset,word()/128);for(int offset:{-0xa,-0xe,-6,-5,2,-3,6,8})y(offset,word()/128);
  const unsigned wave=test%64,second=(test*17)%64;
  x(-0xd,get(t::Area::y,0x40002+2*wave)+0x400000);y(-0xd,get(t::Area::y,0x40003+2*wave));
  y(4,get(t::Area::y,0x40002+2*second)+0x400000);y(5,get(t::Area::y,0x40003+2*second));
  if(retained){
   const auto center=virion::ti2::wave_cache::transfer((t::I(get(t::Area::y,0x40082))+0x400000)*0x1000000);
   const auto scale=get(t::Area::y,0x40083);
   y(1,0);x(2,0);y(4,0);y(5,0);
   wr(Reg_SR,0);wr(Reg_SP,0);wr(Reg_SC,0);
   for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),0);wr(EReg(Reg_M0+i),0xffffff);wr(EReg(Reg_N0+i),0);}
   wr(Reg_R1,part);wr(Reg_R4,partY);wr(Reg_Y0,0x400000);
   if(!dsp.writeReg(Reg_A,TReg56(0x400000000000ULL)))throw std::runtime_error("receiver accumulator");
   dsp.memWriteP(0x1ef0,0xbf080);dsp.memWriteP(0x1ef1,0x4fd21);dsp.setPC(0x1ef0);
   unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef2&&steps++<1000)dsp.execInterpreter();
   if(unsigned(dsp.getPC().var)!=0x1ef2||get(t::Area::y,partY+4)!=center||
      get(t::Area::y,partY+5)!=scale||get(t::Area::y,partY+0x11)!=0x400000)
    throw std::runtime_error("original selector 64 receiver state");
   ++receiverVisits;
  }
  put(t::Area::x,0,int(part));put(t::Area::y,0,int(partY));put(t::Area::x,2,int(physical));put(t::Area::y,2,int(expanded));
  put(t::Area::x,physical+0x28,0xf0000);put(t::Area::y,physical+0x28,0x100000);put(t::Area::y,physical+0x29,0x100000);
  put(t::Area::x,physical+0x2e,0x3c0000);put(t::Area::y,physical+0x2c,test%3?0:0x20000);
  put(t::Area::y,0x55fd9,int(frames));put(t::Area::y,0x55fda,int(exponent));put(t::Area::y,0x46a6e,0x30000+int(rng()%0x60000));
  put(t::Area::y,0x46a4e,word()/128);put(t::Area::y,0x46a5a,0);put(t::Area::y,0x46a5b,test%3?0x10000:0);put(t::Area::y,0x46a70,test%2?0:1);put(t::Area::x,0x4815f,word()/128);
  for(unsigned i=0;i<frames;++i)put(t::Area::y,0xc00+i,word()/16);
  t::Result result;virion::ti2::canonical_primary::WordContext context;context.modifiers.fill(0xffffff);context.modifiers[6]=frames-1;context.alternateN6=2;
  physical_ram::Owner owner;
  if(retained){
   dsp.memWriteP(0x1ef0,0xbf080);dsp.memWriteP(0x1ef1,0x4f946);
   if(owner.prepare(nullptr,0)!=physical_ram::Status::applied)throw std::runtime_error("physical RAM setup");
   physicalWords([&](auto area,unsigned at){
    if(owner.write(area,at,get(area,at))!=physical_ram::Status::applied)
     throw std::runtime_error("first selector-64 fixture image");
   });
  }
  const auto readOwner=[&](t::Area area,unsigned at)->std::optional<t::Word>{
   if(retained)return owner.read(area,at);
   return at<physical_ram::Owner::end?std::optional<t::Word>{get(area,at)}:std::nullopt;
  };
  const auto read=[&](t::Space area,unsigned at){return readOwner(t::Area(unsigned(area)),at);};
  const auto code=[&](unsigned at){return readOwner(t::Area::p,at);};
  for(unsigned turn=0;turn<4;++turn){
   unsigned editedSample=0;t::Word oldValue=0;
   t::Journal clean;
   if(retained&&turn==1){
    t::Result probe;
    const auto inspect=[&](t::Space area,unsigned at){
     if(!editedSample&&area==t::Space::x&&at>=0x39b00&&at<0x40000)editedSample=at;
     return read(area,at);
    };
    if(t::process(context,inspect,code,clean,probe)!=t::Status::applied)
     throw std::runtime_error("could not select a current live alias read");
    if(editedSample){
     oldValue=owner.read(t::Area::x,editedSample).value();
     const auto changedValue=oldValue>=0?oldValue-0x400000:oldValue+0x400000;
     if(owner.write(t::Area::y,editedSample,changedValue)!=physical_ram::Status::applied||
        owner.read(t::Area::p,editedSample)!=changedValue)
      throw std::runtime_error("physical Y write did not reach aliased P");
     put(t::Area::y,editedSample,changedValue);
     ++aliasEdits;
    }
   }
   std::map<unsigned,t::Word> expected;
   const auto remember=[&](t::Area area,unsigned at){expected[key(area,at)]=readOwner(area,at).value();};
   for(auto area:{t::Area::x,t::Area::y}){for(unsigned i=0;i<0x40;++i)remember(area,i);for(unsigned i=0;i<50;++i)remember(area,physical+i);for(unsigned i=0;i<14;++i)remember(area,0xb1c+i);}
   for(unsigned i=0;i<59;++i)remember(t::Area::x,expanded+i);for(unsigned i=0;i<0x32;++i)remember(t::Area::y,0x46a45+i);
   for(unsigned i=0;i<frames;++i)remember(t::Area::y,0xc00+i);remember(t::Area::p,0x4fa2b);remember(t::Area::p,0x4fa50);
   const bool cold=get(t::Area::y,0x46a70)!=0;auto prefixExpected=expected;
   t::Journal journal;const auto status=t::process(context,read,code,journal,result);
   if(status!=t::Status::applied){std::cerr<<"native reject test="<<test<<" turn="<<turn<<" mode="<<mode<<" status="<<int(status)<<'\n';return 1;}
   unsigned prefix=0;while(prefix<journal.size()&&journal.at(prefix)->address!=key(t::Area::p,0x4fa2b)&&journal.at(prefix)->address!=key(t::Area::p,0x4fa50))++prefix;
   if(result.executed&&cold){if(prefix<2)throw std::runtime_error("missing cold prefix");prefix-=2;}
   for(unsigned i=0;i<prefix;++i){const auto&e=*journal.at(i);prefixExpected[e.address]=e.value;}
   for(unsigned i=0;i<journal.size();++i){const auto&e=*journal.at(i);expected[e.address]=e.value;}
   wr(Reg_SR,0);wr(Reg_SP,0);wr(Reg_SC,0);for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),0);wr(EReg(Reg_M0+i),context.modifiers[i]);wr(EReg(Reg_N0+i),0);}
   wr(Reg_R0,physical);wr(Reg_R1,part);wr(Reg_R4,partY);wr(Reg_R6,0xc00);wr(Reg_N6,2);
   dsp.memWriteP(0x1ef0,0xbf080);dsp.memWriteP(0x1ef1,0x4f946);dsp.setPC(0x1ef0);unsigned steps=0;
   if(result.executed){
    while(unsigned(dsp.getPC().var)!=0x4fa05&&steps++<200000)dsp.execInterpreter();
    if(unsigned(dsp.getPC().var)!=0x4fa05)throw std::runtime_error("frontend watchdog");
    for(auto e:prefixExpected){const auto actual=get(areaForKey(e.first),e.first&0xffffffu);++checks;
     if(actual!=e.second){std::cerr<<"frontend test="<<test<<" turn="<<turn<<" mode="<<mode<<" address="<<std::hex<<e.first<<" native="<<e.second<<" original="<<actual<<'\n';return 1;}}
   }
   while(unsigned(dsp.getPC().var)!=0x1ef2&&steps++<200000)dsp.execInterpreter();if(unsigned(dsp.getPC().var)!=0x1ef2)throw std::runtime_error("original watchdog");
   for(auto e:expected){const auto actual=get(areaForKey(e.first),e.first&0xffffffu);++checks;
    if(actual!=e.second){std::cerr<<"word test="<<test<<" turn="<<turn<<" mode="<<mode<<" address="<<std::hex<<e.first<<" native="<<e.second<<" original="<<actual<<'\n';return 1;}}
   if(retained){
    if(!result.executed||owner.publish(journal)!=physical_ram::Status::applied)
     throw std::runtime_error("physical Slave source journal");
    physicalWords([&](auto area,unsigned at){
     if(owner.read(area,at)!=get(area,at)){
      std::cerr<<"retained mismatch test="<<test<<" turn="<<turn
               <<" area="<<unsigned(area)<<" address="<<std::hex<<at<<std::dec<<'\n';
      throw std::runtime_error("retained selector 64 physical image");
     }
    });
    if(editedSample){
     bool changedOutput=false;
     for(unsigned frame=0;frame<frames;++frame){
      const auto address=key(t::Area::y,0xc00+frame);
      if(clean.latest(address)!=journal.latest(address))changedOutput=true;
     }
     aliasOutputChanges+=changedOutput;
     put(t::Area::x,editedSample,oldValue);
     if(owner.write(t::Area::p,editedSample,oldValue)!=physical_ram::Status::applied||
        owner.read(t::Area::y,editedSample)!=oldValue)
      throw std::runtime_error("physical P restore did not reach aliased Y");
    }
   }
   ++visits;active+=result.executed;crossings+=result.crossings;refreshes+=result.refreshes;for(unsigned i=0;i<frames;++i)if(journal.latest(key(t::Area::y,0xc00+i)))++changed;
  }
 }
 if(retained){
  if(receiverVisits!=32||visits!=4*receiverVisits||!aliasEdits||!aliasOutputChanges)
   throw std::runtime_error("retained selector-64 cohort was vacuous");
  std::cout<<"PASS retained physical selector 64: receiver_visits="<<receiverVisits
           <<" source_visits="<<visits<<" live_alias_edits="<<aliasEdits
           <<" changed_outputs="<<aliasOutputChanges
           <<" exact_image_words="<<visits*physical_ram::Owner::physicalWords<<'\n';
 }
 std::cout<<"PASS original4F946 third-source slave/saw/spectral source-add words visits="<<visits<<" active="<<active<<" checks="<<checks<<" crossings="<<crossings<<" refreshes="<<refreshes<<" stored_source_words="<<changed<<" max_error=0\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
