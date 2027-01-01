#pragma once
#include "ti2_canonical_activation.hpp"
#include "ti2_canonical_buffer_cache.hpp"
#include "ti2_canonical_quality.hpp"
#include "ti2_canonical_retirement.hpp"
#include "ti2_canonical_clock.hpp"
#include "ti2_canonical_geometry.hpp"

namespace virion::ti2::canonical_program_supervisor {
using Word=wave_cache::Word;using I=wave_cache::I;using Registers=canonical_registers::State;using Space=wave_cache::Space;using Journal=program_context::Journal;
enum class Status {applied,invalidInput,missingWord,invalidAddress,unsupportedAddressing,capacity,unsupportedEntry,unsupportedCall,unsupportedGraph,invalidSequence,budgetExceeded};
struct Result {Status status=Status::applied;unsigned endpoint=0,nextEntry=0;explicit operator bool()const noexcept{return status==Status::applied;}};
struct Reject {
 template<class Read,class Writes>Status operator()(unsigned,Registers&,const Read&,Writes&)const noexcept{return Status::unsupportedCall;}
 template<class Read,class Writes>Status graph(unsigned,unsigned,Registers&,const Read&,Writes&)const noexcept{return Status::unsupportedGraph;}
};
template<class Read,class Writes,class Calls>class Machine:public canonical_activation::Machine<Read,Writes> {
 using Base=canonical_activation::Machine<Read,Writes>;
public:
 using Base::r;using Base::get;using Base::put;using Base::y;using Base::sy;using Base::at;using Base::step;using Base::bits;using Base::stored;using Base::wrap;using Base::low;using Base::q;
 Calls& calls;Result issue{};
 Machine(const Read& read,Writes& writes,Registers& registers,Calls& dependencies):Base{read,writes,registers},calls(dependencies){}
 Result result()const noexcept {
  using S=linked_shrink::Status;const auto s=this->status;
  if(s==S::applied)return issue;return {s==S::missingWord?Status::missingWord:s==S::invalidAddress?Status::invalidAddress:s==S::capacity?Status::capacity:s==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput};
 }
 auto reader()noexcept {return [&](Space area,unsigned address)->std::optional<Word>{const auto key=canonical_bus::key(area,address);if(!key){this->status=linked_shrink::Status::invalidAddress;return {};}auto value=this->writes.latest(*key);if(!value)value=this->original(area,address);if(!value||!wave_cache::word(*value)){this->status=linked_shrink::Status::missingWord;return {};}return value;};}
 bool good()const noexcept{return bool(result());}
 void rightA(unsigned count)noexcept {for(unsigned i=0;i<(count&63u);++i)r.a=dsp_lab::runtime::detail::floorShiftI64<1>(r.a);}
 void leftA(unsigned count)noexcept {r.a=wrap(I(std::uint64_t(r.a)<<(count&63u)));}
 bool external(unsigned entry)noexcept {
  if(!good())return false;const auto read=reader();
  if(entry==0x54419||entry==0x5441b||entry==0x54426||entry==0x5457d){
   const auto status=canonical_retirement::process(static_cast<canonical_retirement::Entry>(entry),r,read,this->writes);
   using S=canonical_retirement::Status;
   if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:
    status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:
    status==S::capacity?Status::capacity:status==S::invalidChain?Status::invalidSequence:Status::invalidInput,entry};
  }else {const auto status=calls(entry,r,read,this->writes);if(status!=Status::applied)issue={status,entry};}
  return good();
 }
 bool graph(unsigned continuation)noexcept {
  if(!good())return false;if(r.r[5]==continuation)return true;const auto read=reader();const auto status=calls.graph(r.r[5],continuation,r,read,this->writes);if(status!=Status::applied)issue={status,r.r[5]};return good();
 }
 bool context()noexcept {
  if(!good())return false;const auto status=canonical_program_context::process(canonical_program_context::Entry::load5430B,r,this->original,this->writes);using S=canonical_program_context::Status;
  if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,0x5430b};return good();
 }
 bool geometry()noexcept {
  if(!good())return false;const auto status=canonical_geometry::process(canonical_geometry::Entry::initialize181,r,this->original,this->writes);using S=canonical_geometry::Status;
  if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,0x181};return good();
 }
 bool leaf(unsigned entry)noexcept {
  if(!good())return false;const auto read=reader();
  if(entry==0x55267){const auto status=canonical_budget::process(canonical_budget::Entry::ringMeter55267,r,read,this->writes);using S=canonical_budget::Status;if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,entry};return good();}
  const auto status=canonical_clock::process(entry,r,read,this->writes);using S=canonical_clock::Status;
  if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:Status::invalidInput,entry};return good();
 }
 void beginCost()noexcept {put(at(6,0),stored(r.r[7]));}
 void endCost(bool unity)noexcept {
  if(unity)r.y1=y(0x16);r.a=I(stored(r.r[7]))*q;r.x0=get(at(6,0));r.a=wrap(r.a-I(r.x0)*q);r.x0=0x2000;if(r.a<0)r.a=wrap(r.a+I(r.x0)*q);r.y0=0x800;r.b=wrap(2*I(r.y1)*r.y0);if(!r.b||!good())return;
  r.y1=low(r.b);const auto divided=dsp_lab::runtime::nonRestoringDivide56x24({std::uint64_t(r.a)&0xffffffffffffffULL,false,false,false},r.y1,12);if(!divided){issue={Status::invalidInput,0xf6a};return;}r.a=wrap(I(divided->accumulator));leftA(12);r.y0=get(at(6,1));r.x0=low(r.a);r.a=I(r.y0)*q;r.x1=get(0x548de);
  if(!r.a)r.a=I(r.x0)*q;else {r.a=wrap(r.a-2*I(r.x1)*r.y0);r.a=wrap(r.a+2*I(r.x1)*r.x0);}put(at(6,1),wave_cache::transfer(r.a));
 }
 void phase()noexcept {
  r.a=I(get(0x54147))*q;bool advance=r.a!=0;
  if(!advance){r.a=I(get(0x1f3b))*q;r.x0=0x40000;if(r.a>I(r.x0)*q)advance=false;else {r.a=I(y(0x53eba))*q;advance=!r.a;}}
  if(advance){r.a=I(get(0x1f72))*q;r.a=wrap(I((std::uint64_t(r.a)&~std::uint64_t(0xffffffu))|bits(get(0x1f73))));r.b=I(get(0x1f74))*q;r.b=dsp_lab::runtime::detail::floorShiftI64<24>(r.b);r.a=wrap(r.a+r.b);put(0x1f72,wave_cache::transfer(r.a));put(0x1f73,low(r.a));}
  else {r.x0=y(0x53eb7);put(0x1f72,r.x0);r.x0=y(0x53eb8);put(0x1f73,r.x0);r.x0=y(0x53ec0);put(0x1f74,r.x0);r.x0=y(0x53ec4);put(0x1f75,r.x0);}
 }
 void common()noexcept {
  r.b=I(get(0x1f3b))*q;r.x0=0x40000;r.y1=get(0x5412d);const bool increase=r.b>I(r.x0)*q;r.a=I(get(0x1f6e))*q;r.a=wrap(r.a+(increase?I(r.y1):-I(r.y1))*q);if(!increase&&r.a<0)r.a=0;const auto value=wave_cache::transfer(r.a);put(0x1f6e,value);put(0x1f6d,value);put(0x1f4c,value);
 }
 void control()noexcept {
  phase();r.a=I(get(0x1f6d))*q;if(r.a)common();r.r[6]=0x1f54;beginCost();r.y0=y(0x29);if(!geometry())return;r.y0=9;sy(0x2c,r.y0);r.r[3]=bits(get(0x1f64));r.x0=get(0x1f4f);put(0x1f02,r.x0);r.r[5]=bits(get(r.r[3]));step(3,1);if(!graph(0xe1e))return;r.x0=get(0x1f02);put(0x1f4f,r.x0);r.r[6]=0x1f54;endCost(true);
 }
 void audio()noexcept {
  r.x0=get(0x55c5e);put(0x5ccaa,r.x0);r.y0=y(0x29);if(!geometry())return;r.y0=8;sy(0x2c,r.y0);r.a=I(get(0x53c5d))*q;r.x0=get(0x54132);if(r.a==I(r.x0)*q){external(0x53e14);return;}
  r.r[6]=0x1f56;beginCost();r.r[3]=bits(get(0x1f6a));r.x0=get(0x1f4f);put(0x1f02,r.x0);r.r[5]=bits(get(r.r[3]));step(3,1);if(!graph(0xe85))return;r.x0=get(0x1f02);put(0x1f4f,r.x0);r.r[6]=0x1f56;endCost(true);
 }
 void account()noexcept {
  r.a=I(get(0x548d4))*q;r.x0=0x300000;if(r.a<I(r.x0)*q){}else {r.x0=get(0x1f59);put(0x1f5b,r.x0);}r.x0=get(0x1f5b);r.y0=get(0x1f3d);r.b=wrap(2*I(r.y0)*r.x0);r.b=wrap(I(std::uint64_t(r.b)<<20));r.a=I(get(0x548d3))*q;r.a=wrap(r.a+r.b);r.x0=get(0x1f55);r.a=wrap(r.a+I(r.x0)*q);r.x1=get(0x1f57);r.a=wrap(r.a+I(r.x1)*q);put(0x548d3,wave_cache::transfer(r.a));r.a=I(get(0x548dd))*q;r.a=wrap(r.a+I(r.x0)*q);r.a=wrap(r.a+I(r.x1)*q);put(0x548dd,wave_cache::transfer(r.a));leaf(0x54a19);
 }
 void beginWork()noexcept {r.r[5]=bits(get(r.r[3]));step(3,1);r.x0=get(0x1f8a);put(0x1f02,r.x0);}
 void finishWork()noexcept {r.x0=get(0x1f02);put(0x1f8a,r.x0);leaf(0x55267);}
 void workBody()noexcept {beginWork();if(!good()||!graph(0xf60))return;finishWork();}
 void workGraph()noexcept {
  r.a=I(get(0x1f7e))*q;r.b=I(get(0x1f7f))*q;const bool same=r.a==r.b;r.r[3]=bits(get(0x1f88));if(!same){external(0x543d0);return;}workBody();
 }
 void voiceTail()noexcept {
  r.y0=get(0x1f52);r.a=I(y(0x28))*q;r.a=wrap(r.a+I(r.y0)*q);r.x1=0x600;if(r.a>=I(r.x1)*q)r.a=wrap(r.a-I(r.x1)*q);put(0x54139,r.y0);put(0x1f52,wave_cache::transfer(r.a));r.a=I(get(0x54b6f))*q;r.x0=get(0x54140);r.a=wrap(r.a+I(r.x0)*q);put(0x54b6f,wave_cache::transfer(r.a));
 }
 void voice()noexcept {
  r.b=I(get(0x1f6f))*q;const bool disabled=r.b!=0;r.a=I(get(0x1f47))*q;if(disabled||!good())return;if(r.a&&!external(0x54714))return;r.a=I(get(0x1f70))*q;if(r.a){external(0x5443d);return;}
  r.b=I(get(0x548d6))*q;r.x0=0x10000;r.a=dsp_lab::runtime::detail::floorShiftI64<6>(r.b);if(r.a>I(r.x0)*q)r.a=I(r.x0)*q;put(0x5413e,wave_cache::transfer(r.a));r.a=dsp_lab::runtime::detail::floorShiftI64<6>(r.b);if(r.a<I(r.x0)*q)r.a=I(r.x0)*q;put(0x5413f,wave_cache::transfer(r.a));
  r.x1=get(0x1f3f);r.b=I(get(0x5413d))*q;r.b=wrap(r.b-I(r.x1)*q);r.a=I(get(0x1f40))*q;if(r.b<0)r.b=0;r.b=wrap(r.b+r.a);r.y1=get(0x54ab3);rightA(bits(r.y1));r.b=wrap(r.b-r.a);r.a=I(get(0x5413c))*q;r.a=wrap(r.a-r.b);r.x0=0;put(0x1f40,r.x0);put(0x5413c,wave_cache::transfer(r.a));r.a=I(get(0x1f3e))*q;rightA(bits(r.y1));r.y0=get(0x54143);leftA(bits(r.y0));leftA(16);r.a=wrap(r.a+I(r.x1)*q);r.a=wrap(r.a+r.b);r.x0=0;put(0x54140,r.x0);put(0x1f3f,wave_cache::transfer(r.a));if(r.a<=0){voiceTail();return;}
  r.x0=get(0x1f44);put(0x1f7b,r.x0);r.r[6]=0x1f58;beginCost();r.y0=y(0x2b);if(!geometry())return;
  for(unsigned visits=0;visits<32768&&good();++visits){
   if(!external(0x54419))return;r.a=I(get(0x1f87))*q;r.b=I(get(0x543ce))*q;
   if(r.a>=0&&r.b>r.a){r.a=I(get(0x1f7e))*q;r.x0=0x20000;if(r.a<=I(r.x0)*q){if(!external(0x5457d))return;r.a=I(get(0x1f3e))*q;if(!r.a){voiceTail();return;}continue;}}
   r.a=I(get(0x1f89))*q;r.b=I(get(0x1f52))*q;r.x1=0x600;if(r.b>r.a)r.b=wrap(r.b-I(r.x1)*q);r.y0=y(0x22);r.y1=wave_cache::transfer(r.a);r.b=wrap(r.b+I(r.y0)*q);bool execute=r.a<r.b;
   if(!execute){r.b=wrap(r.b-I(r.y0)*q);r.x0=get(0x5413b);r.b=wrap(r.b+I(r.x0)*q);r.a=wrap(r.a+I(r.y0)*q);if(r.a<r.b){r.a=I(get(0x5413c))*q;execute=r.a>0;}}
   if(execute){
    r.a=I(get(0x5413c))*q;r.x0=get(0x5413f);r.a=wrap(r.a-I(r.x0)*q);put(0x5413c,wave_cache::transfer(r.a));r.a=I(r.y1)*q;r.a=wrap(r.a+I(r.y0)*q);if(r.a>=I(r.x1)*q)r.a=wrap(r.a-I(r.x1)*q);put(0x54139,r.y1);put(0x1f89,wave_cache::transfer(r.a));workGraph();if(!good())return;
    r.x0=get(0x5413a);r.y0=get(0x1f86);r.a=wrap(2*I(r.y0)*r.x0);r.x0=get(0x1f87);const auto magnitude=[](I value){return value<0?-value:value;};if(magnitude(r.a)>magnitude(I(r.x0)*q))r.a=wrap(-r.a);put(0x1f87,wave_cache::transfer(r.a));r.a=I(get(0x54140))*q;r.a=wrap(r.a+q);put(0x54140,wave_cache::transfer(r.a));if(!external(0x54426))return;
   }
   r.a=I(get(0x5413c))*q;r.x0=0x10000;r.a=wrap(r.a+I(r.x0)*q);r.b=I(get(0x1f3f))*q;r.x1=get(0x5413e);r.b=wrap(r.b-I(r.x1)*q);put(0x5413c,wave_cache::transfer(r.a));put(0x1f3f,wave_cache::transfer(r.b));if(r.b>0)continue;
   r.x0=get(0x1f7b);put(0x1f44,r.x0);r.x0=get(0x1f3f);put(0x5413d,r.x0);r.y1=get(0x54140);r.r[6]=0x1f58;endCost(false);voiceTail();return;
  }
  if(good())issue={Status::invalidSequence,0xe8e};
 }
 bool bufferCache()noexcept {
  if(!good())return false;
  const auto status=canonical_buffer_cache::process(r,this->original,this->writes);
  using S=canonical_buffer_cache::Status;
  if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:
   status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:
   status==S::unsupportedAddressing?Status::unsupportedAddressing:
   status==S::budgetExceeded?Status::budgetExceeded:Status::invalidInput,0x5cc42};
  return good();
 }
 // Actual retained-program/extra-work tail. Remaining indirect graph and
 // physical-source constructors are explicit native dependencies.
    bool quality(unsigned entry)noexcept {
        if(!good())return false;
        const auto status=canonical_quality::process(entry,r,this->original,this->writes);
        using S=canonical_quality::Status;
        if(status!=S::applied)this->issue={status==S::missingWord?Status::missingWord:
            status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:
            status==S::unsupportedAddressing?Status::unsupportedAddressing:
            status==S::unsupportedCall?Status::unsupportedCall:
            status==S::budgetExceeded?Status::budgetExceeded:Status::invalidInput,entry};
        return good();
    }
    void allocateExtra()noexcept {
        r.a=0;r.r[0]=0x1f77;
        for(unsigned i=0;i<0x15&&good();++i){put(r.r[0],wave_cache::transfer(r.a));step(0,1);}
        r.y0=0x15;r.r[6]=0x1f8a;this->allocate();put(0x54135,r.y1);
    }
    void initializeExtra()noexcept {
        allocateExtra();if(!good())return;
        r.x0=get(0x54132);put(0x1f77,r.x0);
        r.y1=0x540000;put(0x1f80,r.y1);r.y0=0x7f0000;put(0x1f81,r.y0);
        r.x0=0x40000;put(0x1f7e,r.x0);r.x0=0x50000;put(0x1f7f,r.x0);
        r.a=wrap(I(get(0x1f83))*q+q);put(0x1f83,wave_cache::transfer(r.a));
        r.b=0;r.x0=-1;put(0x1f87,r.x0);put(0x1f86,0);
        r.x0=get(0x54135);put(0x1f45,r.x0);r.a=I(get(0x1f3a))*q;
        if(r.a>=I(0x100000)*q&&!external(0x56006))return;
        external(0x54426);
    }
    void extra()noexcept {
        r.b=I(get(0x5412e))*q;r.a=I(-8388608)*q;
        if(r.b&&!leaf(0x55267))return;
        r.x0=get(0x1f5b);r.a=wrap(r.a+I(r.x0)*q);
        r.x0=get(0x1f57);r.a=wrap(r.a+I(r.x0)*q);r.x0=0x400000;
        if(!good()||r.a>I(r.x0)*q)return;
        r.a=I(get(0x54144))*q;if(r.a||!good())return;
        r.a=I(get(0x1f39))*q;r.x0=get(0x54131);
        if(!r.a)r.a=I(r.x0)*q;put(0x545fb,wave_cache::transfer(r.a));
        r.a=I(get(0x1f6f))*q;if(r.a||!good())return;
        r.a=I(get(0x1f45))*q;
        if(!r.a)initializeExtra();if(!good())return;
        r.a=I(0x400000)*q;put(0x545fd,wave_cache::transfer(r.a));
        if(!quality(0x54a39))return;
        r.r[6]=0x1f5a;this->beginCost();r.y0=y(0x2b);if(!this->geometry())return;
        r.r[0]=bits(get(0x1f45));if(!external(0x5441b))return;
        this->workGraph();if(!good()||!external(0x54426))return;
        r.r[6]=0x1f5a;this->endCost(true);r.x0=get(0x1f5b);put(0x545fc,r.x0);
        r.a=I(get(0x548d4))*q;if(!quality(0x54a35))return;
        r.x0=0;put(0x545fd,r.x0);
    }
    void replay()noexcept {
        r.a=I(get(0x545fb))*q;r.x0=0;put(0x545fc,r.x0);
        if(r.a<0||!good())return;
        const bool deferred=r.a==0;r.x0=get(0x54131);if(deferred)r.a=I(r.x0)*q;
        // TEQ and MOVE retain the earlier TST condition. A null saved slot
        // records the list head but defers execution until a later invocation.
        put(0x545fb,wave_cache::transfer(r.a));if(deferred||!good())return;
        r.r[1]=bits(wave_cache::transfer(r.a));if(!this->context())return;
        r.b=I(get(0x1f3b))*q;r.x0=0x80000;
        if(r.b>=I(r.x0)*q||!good())return;
        this->control();if(!good())return;this->voice();if(!good())return;
        extra();if(!good())return;
        r.a=I(get(0x1f3b))*q;r.x0=0x60000;
        if(r.a>=I(r.x0)*q||!good())return;
        this->audio();if(!good())return;this->account();
    }
 void tail()noexcept {if(!external(0x5fbab)||!bufferCache())return;replay();if(good())issue.nextEntry=0x5385f;}
 void supervisor()noexcept {
  r.r[1]=0;bool fetch=true;
  for(unsigned visits=0;visits<32768&&good();++visits){
   if(fetch)this->next();fetch=true;if(!good())return;if(!r.a){tail();return;}r.a=I(get(at(1,3)))*q;r.x0=0x70000;r.x1=0x50000;if(r.a>=I(r.x0)*q)continue;bool deadline=r.a==I(r.x1)*q;
   if(!deadline){
    r.a=I(get(at(1,3)))*q;r.x0=0x60000;const bool suspended=r.a==I(r.x0)*q;r.x0=0x40000;
    if(suspended){r.b=I(get(at(1,0x11)))*q;r.x0=0x40;r.b=wrap(r.b-I(r.x0)*q);if(r.b<=0)r.b=0;put(at(1,0x11),wave_cache::transfer(r.b));if(r.b>0)continue;r.x0=get(at(1,1));put(0x54138,r.x0);if(!external(0x541fe))return;r.r[1]=bits(get(0x54138));this->select();fetch=false;continue;}
    if(r.a==I(r.x0)*q)deadline=true;
    else {r.x0=0x30000;if(r.a==I(r.x0)*q){r.a=I(get(at(1,4)))*q;if(r.a<=0){r.a=I(get(0x54130))*q;r.a=wrap(r.a+q);r.x0=0x20000;put(at(1,3),r.x0);put(0x54130,wave_cache::transfer(r.a));r.x0=y(0x17);put(at(1,0x13),r.x0);r.x0=0x89d;put(at(1,0x11),r.x0);}}else {r.x0=0x10000;if(r.a==I(r.x0)*q){if(!external(0x542b8))return;r.r[1]=0x1f38;continue;}}deadline=true;}
   }
   if(deadline){r.b=I(get(at(1,0x11)))*q;if(!r.b){r.a=I(get(at(1,3)))*q;r.x0=0x50000;const bool idle=r.a==I(r.x0)*q;r.x0=0x40000;
    if(idle){r.a=I(get(at(1,6)))*q;r.x0=get(at(1,4));r.a=wrap(r.a+I(r.x0)*q);if(r.a<=0){r.a=I(get(0x1fab))*q;if(!r.a){r.x0=0x60000;put(at(1,3),r.x0);r.x0=0x204cc;put(at(1,0x11),r.x0);if(!external(0x53dd1))return;continue;}}}
    else if(r.a<=I(r.x0)*q){if(!external(0x542b8))return;r.r[1]=0x1f38;continue;}else {issue={Status::invalidSequence,0x54152};return;}
   }}
   r.x0=get(0x54132);r.a=I(get(0x545fb))*q;if(r.a==I(r.x0)*q)continue;if(!context())return;control();if(!good())return;voice();if(!good())return;audio();if(!good())return;account();r.r[1]=0x1f38;
  }
  if(good())issue={Status::invalidSequence,0xde0};
 }
 void execute(unsigned entry)noexcept {
  switch(entry){case 0x5442f:allocateExtra();return;case 0x545fe:replay();if(good())issue.nextEntry=0x5385f;return;case 0x5cc42:bufferCache();return;case 0xde0:supervisor();return;case 0xe04:control();return;case 0xe27:phase();return;case 0xe53:common();return;case 0xe65:audio();return;case 0xe8e:voice();return;case 0xf31:voiceTail();return;case 0xf51:workGraph();return;case 0xf59:workBody();return;case 0xf66:beginCost();return;case 0xf69:endCost(true);return;case 0xf6a:endCost(false);return;case 0x549f9:account();return;case 0x53859:tail();return;default:issue={Status::unsupportedEntry,entry};return;}
 }
};
// Actual call bodies with whole-State/journal/dependency-state rollback. The
// graph policy executes real native nodes until the declared original return
// entry, and reports rejection when its node or context is unavailable.
template<class Read,class Calls,class Writes=Journal>Result process(unsigned entry,Registers& registers,const Read& read,Writes& writes,Calls& calls)noexcept {
 for(unsigned i=0;i<8;++i)if(registers.r[i]>0xffffffu||registers.n[i]>0xffffffu||registers.m[i]>0xffffffu)return {Status::invalidInput};
 if(!wave_cache::word(registers.x0)||!wave_cache::word(registers.x1)||!wave_cache::word(registers.y0)||!wave_cache::word(registers.y1)||registers.a<-(I(1)<<55)||registers.a>=(I(1)<<55)||registers.b<-(I(1)<<55)||registers.b>=(I(1)<<55))return {Status::invalidInput};
 auto returned=registers;auto pending=writes;auto dependencies=calls;Machine<Read,Writes,Calls> machine{read,pending,returned,dependencies};machine.execute(entry);const auto result=machine.result();if(!result)return result;registers=returned;writes=pending;calls=dependencies;return result;
}
} // namespace virion::ti2::canonical_program_supervisor
