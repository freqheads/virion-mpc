#pragma once
#include "ti2_canonical_activation.hpp"
#include "ti2_canonical_clock.hpp"
#include "ti2_canonical_geometry.hpp"
#include "ti2_canonical_special_audio.hpp"
#include "ti2_canonical_retirement.hpp"
#include "ti2_canonical_frame_service.hpp"
#include "ti2_canonical_pending_activation.hpp"
#include "ti2_canonical_buffer_owner.hpp"
#include "ti2_canonical_quality.hpp"
#include "ti2_canonical_full_voice_initialization.hpp"
#include "ti2_canonical_receiver_services.hpp"
#include "ti2_canonical_program_lifecycle.hpp"
#include "ti2_canonical_program_cleanup.hpp"

namespace virion::ti2::canonical_program_supervisor {
using Word=wave_cache::Word;using I=wave_cache::I;using Registers=canonical_registers::State;using Space=wave_cache::Space;using Journal=program_context::Journal;
enum class Status {applied,invalidInput,missingWord,invalidAddress,unsupportedAddressing,capacity,unsupportedEntry,unsupportedCall,unsupportedGraph,invalidSequence,missingContext};
struct Result {Status status=Status::applied;unsigned endpoint=0,nextEntry=0;explicit operator bool()const noexcept{return status==Status::applied;}};
enum class VoiceVisit {retired,skipped,work};
struct VoiceLoop {bool active=false,alternate=false;unsigned remaining=0;};
enum class ProgramVisit {next,selected,cache};
// P53859 begins the asynchronous cache service. A main-loop owner must be
// able to publish supervisor stores before running that staged service.
enum class Boundary {complete,beforeCache53859};
struct Reject {
 template<class Read,class Writes>Status operator()(unsigned,Registers&,const Read&,Writes&)const noexcept{return Status::unsupportedCall;}
 template<class Read,class Writes>Status graph(unsigned,unsigned,Registers&,const Read&,Writes&)const noexcept{return Status::unsupportedGraph;}
 template<class Read,class Writes>Status segment(unsigned,unsigned,Registers&,const Read&,Writes&)const noexcept{return Status::unsupportedCall;}
};
namespace detail {
inline Result graphResult(Status status,unsigned entry)noexcept{return {status,entry};}
inline Result graphResult(Result result,unsigned entry)noexcept {
 if(!result.endpoint)result.endpoint=entry;
 return result;
}
template<class Calls,class Read,class Writes>
auto graph(Calls& calls,unsigned entry,unsigned stop,Registers& r,const Read& read,Writes& writes,const canonical_registers::ReturnStack* stack,std::optional<unsigned> la,int)noexcept
 ->decltype(calls.graph(entry,stop,r,read,writes,stack,la)){return calls.graph(entry,stop,r,read,writes,stack,la);}
template<class Calls,class Read,class Writes>
auto graph(Calls& calls,unsigned entry,unsigned stop,Registers& r,const Read& read,Writes& writes,const canonical_registers::ReturnStack*,std::optional<unsigned>,long)noexcept
 ->decltype(calls.graph(entry,stop,r,read,writes)){return calls.graph(entry,stop,r,read,writes);}
}
template<class Read,class Writes,class Calls>class Machine:public canonical_activation::Machine<Read,Writes> {
 using Base=canonical_activation::Machine<Read,Writes>;
public:
 using Base::r;using Base::get;using Base::put;using Base::y;using Base::sy;using Base::at;using Base::step;using Base::bits;using Base::stored;using Base::wrap;using Base::low;using Base::q;
 using ReturnStack=canonical_registers::ReturnStack;using LoopAddress=std::optional<unsigned>;
 Calls& calls;Boundary boundary=Boundary::complete;Result issue{};ReturnStack actualStack{};bool stackKnown=false;LoopAddress actualLoopAddress;
 std::optional<canonical_program_cleanup::RetiredProgram> retiredProgram=std::nullopt;
 Machine(const Read& read,Writes& writes,Registers& registers,Calls& dependencies):Base{read,writes,registers},calls(dependencies){}
 void setContext(const ReturnStack* stack,LoopAddress la)noexcept {
  if((stack&&!stack->valid())||(la&&*la>0xffffffu)){issue={Status::invalidInput};return;}if(stack){actualStack=*stack;stackKnown=true;}actualLoopAddress=la;
 }
 template<class Function>bool within(unsigned returned,Function&& function)noexcept {
  if(!good())return false;if(!stackKnown)return function();if(actualStack.size==63){issue={Status::invalidInput,returned};return false;}
  for(unsigned i=actualStack.size;i>0;--i)actualStack.top[i]=actualStack.top[i-1];actualStack.top[0]=returned;++actualStack.size;
  const bool accepted=function();--actualStack.size;for(unsigned i=0;i<actualStack.size;++i)actualStack.top[i]=actualStack.top[i+1];return accepted;
 }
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
  switch(entry){
   case 0x51acd:case 0x56261:case 0x55add:case 0x548be:case 0x54691:case 0x5c85e:case 0x5c867:case 0x55132:case 0x542eb:case 0x54bfc:case 0x54bfd:case 0x542b8:{
    const auto result=canonical_program_cleanup::process(entry,r,read,this->writes);using S=canonical_program_cleanup::Status;
    if(!result)issue={result.status==S::missingWord?Status::missingWord:result.status==S::capacity?Status::capacity:result.status==S::invalidAddress?Status::invalidAddress:result.status==S::unsupportedAddressing?Status::unsupportedAddressing:result.status==S::unsupportedCall?Status::unsupportedCall:result.status==S::invalidChain?Status::invalidSequence:Status::invalidInput,result.endpoint?result.endpoint:entry};
    if(result.retiredProgram)retiredProgram=result.retiredProgram;
    return good();
   }
   default:break;
  }
  if(entry==0x56006){
   if(!stackKnown||!actualLoopAddress){issue={Status::missingContext,entry};return false;}
   auto receivers=canonical_receiver_services::detail::VoiceCalls<decltype(read)>{{&read,0}};
   const auto result=canonical_full_voice_initialization::process(entry,r,read,this->writes,receivers,&actualStack,actualLoopAddress);using S=canonical_full_voice_initialization::Status;
   if(!result)issue={result.status==S::missingWord?Status::missingWord:result.status==S::capacity?Status::capacity:result.status==S::invalidAddress?Status::invalidAddress:result.status==S::unsupportedAddressing?Status::unsupportedAddressing:result.status==S::missingContext?Status::missingContext:result.status==S::unsupportedCall?Status::unsupportedCall:Status::invalidInput,result.endpoint?result.endpoint:entry};return good();
  }
  if(entry==0x541fe){
   const auto result=canonical_program_lifecycle::process(canonical_program_lifecycle::Entry::stop541FE,r,read,this->writes,canonical_receiver_services::ReceiverCalls{},stackKnown?&actualStack:nullptr,actualLoopAddress);using S=canonical_program_lifecycle::Status;
   if(!result)issue={result.status==S::missingWord?Status::missingWord:result.status==S::capacity?Status::capacity:result.status==S::invalidAddress?Status::invalidAddress:result.status==S::unsupportedAddressing?Status::unsupportedAddressing:result.status==S::missingStack?Status::missingContext:result.status==S::unsupportedCall?Status::unsupportedCall:Status::invalidInput,result.missingEntry?result.missingEntry:entry};return good();
  }
  switch(entry){
   case 0x54a35:case 0x54a39:case 0x54a59:case 0x54ab6:case 0x54adb:case 0x54ae2:case 0x54b0c:case 0x54b1e:case 0x56268:case 0x56274:case 0x4f8bb:case 0x4f8cb:case 0x4f8e2:case 0x4f8f4:case 0x4f90d:{
    const auto result=canonical_quality::process(entry,r,read,this->writes);using S=canonical_quality::Status;
    if(!result)issue={result.status==S::missingWord?Status::missingWord:result.status==S::capacity?Status::capacity:result.status==S::invalidAddress?Status::invalidAddress:result.status==S::unsupportedAddressing?Status::unsupportedAddressing:result.status==S::unsupportedHandler?Status::unsupportedCall:Status::invalidInput,result.missingEntry?result.missingEntry:entry};return good();
   }
   default:break;
  }
  if(entry==0x5cc42||entry==0x5cc9f){
   const auto status=canonical_buffer_owner::process(entry==0x5cc42?canonical_buffer_owner::Entry::service5CC42:canonical_buffer_owner::Entry::clear5CC9F,r,read,this->writes);using S=canonical_buffer_owner::Status;
   if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,entry};return good();
  }
  if(entry==0x54419||entry==0x5441b||entry==0x54426||entry==0x5457d){
   const auto target=entry==0x54419?canonical_retirement::Entry::load54419:entry==0x5441b?canonical_retirement::Entry::load5441B:entry==0x54426?canonical_retirement::Entry::save54426:canonical_retirement::Entry::retire5457D;
   const auto status=canonical_retirement::process(target,r,read,this->writes);using S=canonical_retirement::Status;
   if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,entry};return good();
  }
  if(entry==0x53dd1){
   const auto status=canonical_frame_service::process(entry,r,read,this->writes);using S=canonical_frame_service::Status;
   if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:Status::invalidInput,entry};return good();
  }
  const auto status=canonical_registers::callReceiver(calls,entry,r,read,this->writes,stackKnown?&actualStack:nullptr,actualLoopAddress);if(status!=Status::applied)issue={status,entry};return good();
 }
 bool graph(unsigned continuation)noexcept {
  if(!good())return false;
  const auto entry=r.r[5];
  if(entry==continuation)return true;
  const auto read=reader();
  const auto result=detail::graphResult(detail::graph(calls,entry,continuation,r,read,this->writes,
                                      stackKnown?&actualStack:nullptr,actualLoopAddress,0),entry);
  if(!result)issue=result;
  return good();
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
  if(entry==0x54714){const auto status=canonical_pending_activation::process(r,read,this->writes);using S=canonical_pending_activation::Status;if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:Status::invalidInput,entry};return good();}
  if(entry==0x53e14||entry==0x53e34){const auto status=canonical_special_audio::process(entry,r,read,this->writes);using S=canonical_special_audio::Status;if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:Status::invalidInput,entry};return good();}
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
  r.x0=get(0x55c5e);put(0x5ccaa,r.x0);r.y0=y(0x29);if(!geometry())return;r.y0=8;sy(0x2c,r.y0);r.a=I(get(0x53c5d))*q;r.x0=get(0x54132);if(r.a==I(r.x0)*q){leaf(0x53e14);return;}
  r.r[6]=0x1f56;beginCost();r.r[3]=bits(get(0x1f6a));r.x0=get(0x1f4f);put(0x1f02,r.x0);r.r[5]=bits(get(r.r[3]));step(3,1);if(!graph(0xe85))return;r.x0=get(0x1f02);put(0x1f4f,r.x0);r.r[6]=0x1f56;endCost(true);
 }
 void account()noexcept {
  r.a=I(get(0x548d4))*q;r.x0=0x300000;if(r.a<I(r.x0)*q){}else {r.x0=get(0x1f59);put(0x1f5b,r.x0);}r.x0=get(0x1f5b);r.y0=get(0x1f3d);r.b=wrap(2*I(r.y0)*r.x0);r.b=wrap(I(std::uint64_t(r.b)<<20));r.a=I(get(0x548d3))*q;r.a=wrap(r.a+r.b);r.x0=get(0x1f55);r.a=wrap(r.a+I(r.x0)*q);r.x1=get(0x1f57);r.a=wrap(r.a+I(r.x1)*q);put(0x548d3,wave_cache::transfer(r.a));r.a=I(get(0x548dd))*q;r.a=wrap(r.a+I(r.x0)*q);r.a=wrap(r.a+I(r.x1)*q);put(0x548dd,wave_cache::transfer(r.a));leaf(0x54a19);
 }
 void beginWork()noexcept {r.r[5]=bits(get(r.r[3]));step(3,1);r.x0=get(0x1f8a);put(0x1f02,r.x0);}
 void finishWork()noexcept {r.x0=get(0x1f02);put(0x1f8a,r.x0);leaf(0x55267);}
 void workBody()noexcept {beginWork();if(!good()||!graph(0xf60))return;finishWork();}
 bool beginWorkTransition()noexcept {
  // Actual P543D0. A and B are the current/previous mode words. In
  // particular the mode-one geometry uses MIN(6,Y2B), not a host rate.
  r.x0=0x10000;const bool first=r.a==I(r.x0)*q;r.x0=0x40000;
  if(first){
   r.y0=y(0x2b);put(0x543cf,r.y0);r.a=I(6)*q;if(r.a>I(r.y0)*q)r.a=I(r.y0)*q;
   r.b=I(0x20000)*q;r.y0=wave_cache::transfer(r.a);r.b=canonical_clock::detail::shift(r.b,bits(r.y0)&63u);
   r.a=I(get(0x1f86))*q;const bool less=r.a<r.b;r.a=wrap(r.a-r.b);if(less)r.a=0;put(0x1f86,wave_cache::transfer(r.a));
   if(!geometry())return false;r.x0=y(0x22);sy(0x2a,r.x0);return true;
  }
  if(r.b<=I(r.x0)*q){
   r.x0=0x20000;const bool second=r.a==I(r.x0)*q;put(0x1f7f,wave_cache::transfer(r.a));
   if(second){r.b=I(get(0x1f84))*q;r.b=wrap(r.b+q);put(0x1f84,wave_cache::transfer(r.b));}
   return false;
  }
  put(0x1f7f,r.x0);r.y0=get(0x1f68);r.r[6]=0x1f8a;
  if(!good())return false;const auto read=reader();
  const auto status=canonical_allocation::process(canonical_allocation::Entry::linked53B71,r,read,this->writes);
  using S=canonical_allocation::Status;
  if(status!=S::applied){issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,0x53b71};return false;}
  put(0x1f88,r.y1);r.r[2]=bits(r.y1);r.r[1]=bits(get(0x1f67));r.y0=get(0x1f68);
  const auto count=bits(r.y0);
  for(unsigned i=0;i<count&&good();++i){r.x0=get(r.r[1]);step(1,1);put(r.r[2],r.x0);step(2,1);}
  r.r[3]=bits(r.y1);return false;
 }
 void finishWorkTransition()noexcept {
  r.y0=get(0x543cf);sy(0x2b,r.y0);if(!geometry())return;r.x0=y(0x22);sy(0x2a,r.x0);
 }
 void workTransition()noexcept {
  const bool restoreGeometry=beginWorkTransition();
  if(good())workBody();
  if(restoreGeometry&&good())finishWorkTransition();
 }
 bool beginWorkGraph()noexcept {
  r.a=I(get(0x1f7e))*q;r.b=I(get(0x1f7f))*q;const bool same=r.a==r.b;r.r[3]=bits(get(0x1f88));
  return !same&&good()&&beginWorkTransition();
 }
 void workGraph()noexcept {
  const bool restoreGeometry=beginWorkGraph();if(good())workBody();
  if(restoreGeometry&&good())finishWorkTransition();
 }
 void voiceTail()noexcept {
  r.y0=get(0x1f52);r.a=I(y(0x28))*q;r.a=wrap(r.a+I(r.y0)*q);r.x1=0x600;if(r.a>=I(r.x1)*q)r.a=wrap(r.a-I(r.x1)*q);put(0x54139,r.y0);put(0x1f52,wave_cache::transfer(r.a));r.a=I(get(0x54b6f))*q;r.x0=get(0x54140);r.a=wrap(r.a+I(r.x0)*q);put(0x54b6f,wave_cache::transfer(r.a));
 }
 void finishAlternateVoice(VoiceLoop& loop)noexcept {
  loop.active=false;
  r.a=I(get(0x1f3e))*q;r.x0=get(0x1f7b);if(!r.a){voiceTail();return;}
  put(0x1f44,r.x0);r.y1=get(0x1f3e);r.r[6]=0x1f58;endCost(false);if(good())voiceTail();
 }
 void beginVoiceSchedule(VoiceLoop& loop,bool alternateEntry=false)noexcept {
  loop={};
  if(!alternateEntry){
   r.b=I(get(0x1f6f))*q;const bool disabled=r.b!=0;r.a=I(get(0x1f47))*q;
   if(disabled||!good())return;
   if(r.a&&!leaf(0x54714))return;
   r.a=I(get(0x1f70))*q;
   alternateEntry=r.a!=0;
  }
  if(alternateEntry){
   // P5443D's DO count is sampled once. A retired entry consumes a visit.
   loop.alternate=true;
   r.b=I(get(0x1f3e))*q;if(!r.b){voiceTail();return;}
   r.x0=get(0x1f44);put(0x1f7b,r.x0);r.r[6]=0x1f58;beginCost();r.y0=y(0x29);if(!geometry())return;
   r.x0=get(0x1f3e);loop.remaining=bits(r.x0);
   loop.active=loop.remaining!=0;
   if(!loop.active&&good())finishAlternateVoice(loop);
   return;
  }
  r.b=I(get(0x548d6))*q;r.x0=0x10000;r.a=dsp_lab::runtime::detail::floorShiftI64<6>(r.b);if(r.a>I(r.x0)*q)r.a=I(r.x0)*q;put(0x5413e,wave_cache::transfer(r.a));r.a=dsp_lab::runtime::detail::floorShiftI64<6>(r.b);if(r.a<I(r.x0)*q)r.a=I(r.x0)*q;put(0x5413f,wave_cache::transfer(r.a));
  r.x1=get(0x1f3f);r.b=I(get(0x5413d))*q;r.b=wrap(r.b-I(r.x1)*q);r.a=I(get(0x1f40))*q;if(r.b<0)r.b=0;r.b=wrap(r.b+r.a);r.y1=get(0x54ab3);rightA(bits(r.y1));r.b=wrap(r.b-r.a);r.a=I(get(0x5413c))*q;r.a=wrap(r.a-r.b);r.x0=0;put(0x1f40,r.x0);put(0x5413c,wave_cache::transfer(r.a));r.a=I(get(0x1f3e))*q;rightA(bits(r.y1));r.y0=get(0x54143);leftA(bits(r.y0));leftA(16);r.a=wrap(r.a+I(r.x1)*q);r.a=wrap(r.a+r.b);r.x0=0;put(0x54140,r.x0);put(0x1f3f,wave_cache::transfer(r.a));if(r.a<=0){voiceTail();return;}
  r.x0=get(0x1f44);put(0x1f7b,r.x0);r.r[6]=0x1f58;beginCost();r.y0=y(0x2b);
  loop.active=geometry();
 }
 VoiceVisit scheduleVoiceVisit(VoiceLoop& loop)noexcept {
  if(!external(0x54419))return VoiceVisit::skipped;
  r.a=I(get(0x1f87))*q;r.b=I(get(0x543ce))*q;
  if(r.a>=0&&r.b>r.a){
   bool retire=loop.alternate;
   if(!retire){r.a=I(get(0x1f7e))*q;r.x0=0x20000;retire=r.a<=I(r.x0)*q;}
   if(retire){
    if(!external(0x5457d))return VoiceVisit::retired;
    if(!loop.alternate){r.a=I(get(0x1f3e))*q;if(!r.a){voiceTail();loop.active=false;}}
    return VoiceVisit::retired;
   }
  }
  if(loop.alternate){
   r.y1=get(0x1f89);r.a=I(r.y1)*q;r.y0=y(0x22);r.a=wrap(r.a+I(r.y0)*q);r.x1=0x600;
   put(0x54139,r.y1);if(r.a>=I(r.x1)*q)r.a=wrap(r.a-I(r.x1)*q);put(0x1f89,wave_cache::transfer(r.a));
   return VoiceVisit::work;
  }
  r.a=I(get(0x1f89))*q;r.b=I(get(0x1f52))*q;r.x1=0x600;if(r.b>r.a)r.b=wrap(r.b-I(r.x1)*q);r.y0=y(0x22);r.y1=wave_cache::transfer(r.a);r.b=wrap(r.b+I(r.y0)*q);bool execute=r.a<r.b;
  if(!execute){r.b=wrap(r.b-I(r.y0)*q);r.x0=get(0x5413b);r.b=wrap(r.b+I(r.x0)*q);r.a=wrap(r.a+I(r.y0)*q);if(r.a<r.b){r.a=I(get(0x5413c))*q;execute=r.a>0;}}
  if(!execute)return VoiceVisit::skipped;
  r.a=I(get(0x5413c))*q;r.x0=get(0x5413f);r.a=wrap(r.a-I(r.x0)*q);put(0x5413c,wave_cache::transfer(r.a));r.a=I(r.y1)*q;r.a=wrap(r.a+I(r.y0)*q);if(r.a>=I(r.x1)*q)r.a=wrap(r.a-I(r.x1)*q);put(0x54139,r.y1);put(0x1f89,wave_cache::transfer(r.a));
  return VoiceVisit::work;
 }
 void finishVoiceVisit(VoiceLoop& loop,VoiceVisit visit)noexcept {
  if(visit==VoiceVisit::work){
   r.x0=get(0x5413a);r.y0=get(0x1f86);r.a=wrap(2*I(r.y0)*r.x0);r.x0=get(0x1f87);
   const auto magnitude=[](I value){return value<0?-value:value;};
   if(magnitude(r.a)>magnitude(I(r.x0)*q))r.a=wrap(-r.a);
   put(0x1f87,wave_cache::transfer(r.a));
   if(!loop.alternate){r.a=I(get(0x54140))*q;r.a=wrap(r.a+q);put(0x54140,wave_cache::transfer(r.a));}
   if(!external(0x54426))return;
  }
  if(loop.alternate){if(!--loop.remaining)finishAlternateVoice(loop);return;}
  if(visit==VoiceVisit::retired)return;
  r.a=I(get(0x5413c))*q;r.x0=0x10000;r.a=wrap(r.a+I(r.x0)*q);r.b=I(get(0x1f3f))*q;r.x1=get(0x5413e);r.b=wrap(r.b-I(r.x1)*q);put(0x5413c,wave_cache::transfer(r.a));put(0x1f3f,wave_cache::transfer(r.b));if(r.b>0)return;
  r.x0=get(0x1f7b);put(0x1f44,r.x0);r.x0=get(0x1f3f);put(0x5413d,r.x0);r.y1=get(0x54140);r.r[6]=0x1f58;endCost(false);voiceTail();loop.active=false;
 }
 void runVoiceSchedule(bool alternateEntry)noexcept {
  VoiceLoop loop;
  beginVoiceSchedule(loop,alternateEntry);
  for(unsigned visits=0;loop.active&&good();++visits){
   if(!loop.alternate&&visits==32768){issue={Status::invalidSequence,0xe8e};return;}
   const auto visit=scheduleVoiceVisit(loop);
   if(visit==VoiceVisit::work&&good())workGraph();
   if(good())finishVoiceVisit(loop,visit);
  }
 }
 void alternateVoice()noexcept {runVoiceSchedule(true);}
 void voice()noexcept {runVoiceSchedule(false);}
 bool allocateWork()noexcept {
  r.a=0;r.r[0]=0x1f77;
  for(unsigned i=0;i<0x15&&good();++i){put(r.r[0],wave_cache::transfer(r.a));step(0,1);}
  r.y0=0x15;r.r[6]=0x1f8a;if(!good())return false;const auto read=reader();
  const auto status=canonical_allocation::process(canonical_allocation::Entry::linked53B71,r,read,this->writes);using S=canonical_allocation::Status;
  if(status!=S::applied){issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,0x53b71};return false;}
  put(0x54135,r.y1);return good();
 }
 void initializeExtra()noexcept {
  if(!allocateWork())return;
  r.x0=get(0x54132);put(0x1f77,r.x0);r.y1=0x540000;put(0x1f80,r.y1);r.y0=0x7f0000;put(0x1f81,r.y0);
  r.x0=0x40000;put(0x1f7e,r.x0);r.x0=0x50000;put(0x1f7f,r.x0);r.a=I(get(0x1f83))*q;r.a=wrap(r.a+q);put(0x1f83,wave_cache::transfer(r.a));
  r.b=0;r.x0=-1;put(0x1f87,r.x0);put(0x1f86,wave_cache::transfer(r.b));r.x0=get(0x54135);put(0x1f45,r.x0);
  r.a=I(get(0x1f3a))*q;if(r.a>=I(0x100000)*q&&!within(0x5468f,[&](){return external(0x56006);}))return;external(0x54426);
 }
 bool beginRetainedAudio()noexcept {
  r.a=I(get(0x1f3b))*q;r.x0=0x60000;return good()&&r.a<I(r.x0)*q;
 }
 void retainedAudio()noexcept {
  const bool run=beginRetainedAudio();if(!good())return;
  if(run){if(!within(0x54620,[&](){audio();return good();}))return;within(0x54622,[&](){account();return good();});}
  if(good())issue.nextEntry=0x5385f;
 }
 bool beginExtraWork()noexcept {
  // Original P54624 uses the actual ring meter and retained work owner.
  r.b=I(get(0x5412e))*q;r.a=-I(0x800000)*q;if(r.b&&!leaf(0x55267))return false;
  r.x0=get(0x1f5b);r.a=wrap(r.a+I(r.x0)*q);r.x0=get(0x1f57);r.a=wrap(r.a+I(r.x0)*q);r.x0=0x400000;
  if(!good()||r.a>I(r.x0)*q)return false;
  r.a=I(get(0x54144))*q;if(!good()||r.a)return false;
  r.a=I(get(0x1f39))*q;r.x0=get(0x54131);if(!r.a)r.a=I(r.x0)*q;put(0x545fb,wave_cache::transfer(r.a));
  r.a=I(get(0x1f6f))*q;if(!good()||r.a)return false;
  r.a=I(get(0x1f45))*q;if(!r.a&&!within(0x54644,[&](){initializeExtra();return good();}))return false;
  r.a=I(0x400000)*q;put(0x545fd,wave_cache::transfer(r.a));if(!external(0x54a39))return false;
  r.r[6]=0x1f5a;beginCost();r.y0=y(0x2b);if(!geometry())return false;r.r[0]=bits(get(0x1f45));return external(0x5441b);
 }
 bool finishExtraWork()noexcept {
  if(!external(0x54426))return false;
  r.r[6]=0x1f5a;endCost(true);r.x0=get(0x1f5b);put(0x545fc,r.x0);r.a=I(get(0x548d4))*q;
  if(!external(0x54a35))return false;r.x0=0;put(0x545fd,r.x0);return good();
 }
 void extra()noexcept {
  const bool run=beginExtraWork();if(!good())return;
  if(run&&(!within(0x54655,[&](){workGraph();return good();})||!finishExtraWork()))return;
  retainedAudio();
 }
 bool selectRetainedProgram()noexcept {
  r.a=I(get(0x545fb))*q;r.x0=0;put(0x545fc,r.x0);if(!good())return false;
  if(r.a<0){issue.nextEntry=0x5385f;return false;}
  // TEQ changes A without replacing the preceding TST flags. The JEQ
  // therefore skips this frame even when the default pointer is nonzero.
  const bool empty=r.a==0;r.x0=get(0x54131);if(empty)r.a=I(r.x0)*q;put(0x545fb,wave_cache::transfer(r.a));if(!good())return false;
  if(empty){issue.nextEntry=0x5385f;return false;}
  r.r[1]=bits(wave_cache::transfer(r.a));if(!context())return false;r.b=I(get(0x1f3b))*q;r.x0=0x80000;if(!good())return false;
  if(r.b>=I(r.x0)*q){issue.nextEntry=0x5385f;return false;}
  return true;
 }
 void retained()noexcept {
  if(!selectRetainedProgram())return;
  if(!within(0x54617,[&](){control();return good();})||!within(0x54618,[&](){voice();return good();}))return;extra();
 }
 void tail()noexcept {if(!external(0x5fbab)||!external(0x5cc42))return;retained();}
 ProgramVisit scheduleProgramVisit(bool& fetch)noexcept {
  // The false case resumes DE2 after P54183 has already selected a row.
  if(fetch)this->next();
  fetch=true;
  if(!good())return ProgramVisit::next;
  if(!r.a)return ProgramVisit::cache;
  r.a=I(get(at(1,3)))*q;r.x0=0x70000;r.x1=0x50000;
  if(r.a>=I(r.x0)*q)return ProgramVisit::next;
  if(r.a!=I(r.x1)*q){
   r.a=I(get(at(1,3)))*q;r.x0=0x60000;const bool suspended=r.a==I(r.x0)*q;r.x0=0x40000;
   if(suspended){
    r.b=I(get(at(1,0x11)))*q;r.x0=0x40;r.b=wrap(r.b-I(r.x0)*q);if(r.b<=0)r.b=0;put(at(1,0x11),wave_cache::transfer(r.b));
    if(r.b>0)return ProgramVisit::next;
    r.x0=get(at(1,1));put(0x54138,r.x0);
    if(!within(0x54180,[&](){return external(0x541fe);}))return ProgramVisit::next;
    r.r[1]=bits(get(0x54138));this->select();fetch=false;return ProgramVisit::next;
   }
   if(r.a!=I(r.x0)*q){
    r.x0=0x30000;
    if(r.a==I(r.x0)*q){
     r.a=I(get(at(1,4)))*q;
     if(r.a<=0){r.a=I(get(0x54130))*q;r.a=wrap(r.a+q);r.x0=0x20000;put(at(1,3),r.x0);put(0x54130,wave_cache::transfer(r.a));r.x0=y(0x17);put(at(1,0x13),r.x0);r.x0=0x89d;put(at(1,0x11),r.x0);}
    }else {
     r.x0=0x10000;
     if(r.a==I(r.x0)*q){if(external(0x542b8))r.r[1]=0x1f38;return ProgramVisit::next;}
    }
   }
  }
  r.b=I(get(at(1,0x11)))*q;
  if(!r.b){
   r.a=I(get(at(1,3)))*q;r.x0=0x50000;const bool idle=r.a==I(r.x0)*q;r.x0=0x40000;
   if(idle){
    r.a=I(get(at(1,6)))*q;r.x0=get(at(1,4));r.a=wrap(r.a+I(r.x0)*q);
    if(r.a<=0){
     r.a=I(get(0x1fab))*q;
     if(!r.a){r.x0=0x60000;put(at(1,3),r.x0);r.x0=0x204cc;put(at(1,0x11),r.x0);external(0x53dd1);return ProgramVisit::next;}
    }
   }else {
    if(r.a<=I(r.x0)*q){if(external(0x542b8))r.r[1]=0x1f38;}
    else issue={Status::invalidSequence,0x54152};
    return ProgramVisit::next;
   }
  }
  r.x0=get(0x54132);r.a=I(get(0x545fb))*q;
  if(r.a==I(r.x0)*q||!context())return ProgramVisit::next;
  return ProgramVisit::selected;
 }
 void finishProgramVisit()noexcept {account();r.r[1]=0x1f38;}
 void supervisor()noexcept {
  r.r[1]=0;bool fetch=true;
  for(unsigned visits=0;visits<32768&&good();++visits){
   const auto visit=scheduleProgramVisit(fetch);
   if(!good())return;
   if(visit==ProgramVisit::cache){if(boundary==Boundary::beforeCache53859)issue.nextEntry=0x53859;else tail();return;}
   if(visit==ProgramVisit::next)continue;
   if(!within(0xdf9,[&](){control();return good();})||
      !within(0xdfb,[&](){voice();return good();})||
      !within(0xdfd,[&](){audio();return good();}))return;
   within(0xdff,[&](){finishProgramVisit();return good();});
  }
  if(good())issue={Status::invalidSequence,0xde0};
 }
 void execute(unsigned entry)noexcept {
  switch(entry){case 0xde0:supervisor();return;case 0xe04:control();return;case 0xe27:phase();return;case 0xe53:common();return;case 0xe65:audio();return;case 0xe8e:voice();return;case 0x5443d:alternateVoice();return;case 0xf31:voiceTail();return;case 0xf51:workGraph();return;case 0xf59:workBody();return;case 0x543d0:workTransition();return;case 0xf66:beginCost();return;case 0xf69:endCost(true);return;case 0xf6a:endCost(false);return;case 0x549f9:account();return;case 0x53859:tail();return;case 0x545fe:retained();return;case 0x54619:retainedAudio();return;case 0x54624:extra();return;case 0x54667:initializeExtra();return;case 0x5442f:allocateWork();return;case 0x51acd:case 0x56261:case 0x55add:case 0x548be:case 0x54691:case 0x5c85e:case 0x5c867:case 0x55132:case 0x542eb:case 0x54bfc:case 0x54bfd:case 0x542b8:case 0x541fe:case 0x56006:case 0x54a35:case 0x54a39:case 0x54a59:case 0x54ab6:case 0x54adb:case 0x54ae2:case 0x54b0c:case 0x54b1e:case 0x56268:case 0x56274:case 0x4f8bb:case 0x4f8cb:case 0x4f8e2:case 0x4f8f4:case 0x4f90d:case 0x5cc42:case 0x5cc9f:external(entry);return;case 0x53e14:case 0x53e34:case 0x54714:leaf(entry);return;default:issue={Status::unsupportedEntry,entry};return;}
 }
};
// Actual call bodies with whole-State/journal/dependency-state rollback. The
// graph policy executes real native nodes until the declared original return
// entry, and reports rejection when its node or context is unavailable.
template<class Read,class Calls,class Writes=Journal>Result process(unsigned entry,Registers& registers,const Read& read,Writes& writes,Calls& calls,const canonical_registers::ReturnStack* stack=nullptr,std::optional<unsigned> la=std::nullopt,Boundary boundary=Boundary::complete)noexcept {
 if((boundary!=Boundary::complete&&boundary!=Boundary::beforeCache53859)||(boundary==Boundary::beforeCache53859&&entry!=0xde0))return {Status::invalidInput};
 for(unsigned i=0;i<8;++i)if(registers.r[i]>0xffffffu||registers.n[i]>0xffffffu||registers.m[i]>0xffffffu)return {Status::invalidInput};
 if(!wave_cache::word(registers.x0)||!wave_cache::word(registers.x1)||!wave_cache::word(registers.y0)||!wave_cache::word(registers.y1)||registers.a<-(I(1)<<55)||registers.a>=(I(1)<<55)||registers.b<-(I(1)<<55)||registers.b>=(I(1)<<55))return {Status::invalidInput};
 auto returned=registers;auto pending=writes;auto dependencies=calls;Machine<Read,Writes,Calls> machine{read,pending,returned,dependencies};machine.boundary=boundary;machine.setContext(stack,la);if(machine.good())machine.execute(entry);const auto result=machine.result();if(!result)return result;registers=returned;writes=pending;calls=dependencies;return result;
}
} // namespace virion::ti2::canonical_program_supervisor
