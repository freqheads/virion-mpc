#pragma once
#include "ti2_canonical_frame_utilities.hpp"
#include "ti2_canonical_clock.hpp"
#include "ti2_canonical_fx_code.hpp"
#include <functional>
namespace virion::ti2::canonical_default_graphs {
using Registers=canonical_registers::State;using ReturnStack=canonical_registers::ReturnStack;
using Word=canonical_clock::Word;using I=canonical_clock::I;using Space=canonical_clock::Space;using Status=canonical_clock::Status;
struct Result{Status status=Status::applied;unsigned nextEntry=0,missingEntry=0;explicit operator bool()const noexcept{return status==Status::applied;}};
struct Reject{template<class Read,class Writes>Status operator()(unsigned,Registers&,const Read&,Writes&)const noexcept{return Status::unsupportedCall;}};
inline constexpr bool supports(unsigned entry)noexcept{return entry==0x5634a||entry==0x56373||entry==0x5638e||entry==0x563af;}
template<class Read,class Writes,class Calls>class Machine:public canonical_activation::Machine<Read,Writes>{
 using Base=canonical_activation::Machine<Read,Writes>;
public:
 using Base::r;using Base::get;using Base::put;using Base::y;using Base::sy;using Base::at;using Base::step;using Base::bits;using Base::stored;
 const canonical_fx_code::Bindings* code=nullptr;unsigned sourceEntry=0,actualEntry=0;Calls& calls;const ReturnStack* entryStack;std::optional<unsigned> entryLoopAddress;Result issue{};
 Machine(const Read&read,Writes&w,Registers&r,Calls&calls,const ReturnStack*stack,std::optional<unsigned>loopAddress):Base{read,w,r},calls(calls),entryStack(stack),entryLoopAddress(loopAddress){}
 Result result()const noexcept{using S=linked_shrink::Status;const auto s=this->status;return s==S::applied?issue:Result{s==S::missingWord?Status::missingWord:s==S::capacity?Status::capacity:s==S::unsupportedAddressing?Status::invalidAddress:s==S::invalidAddress?Status::invalidAddress:Status::invalidInput};}
 bool good()const noexcept{return bool(result());}
 bool call(unsigned entry,unsigned actualReturnPC)noexcept{
  if(!good())return false;
  const auto read=[&](Space s,unsigned a)->std::optional<Word>{const auto key=canonical_bus::key(s,a);if(!key){this->status=linked_shrink::Status::invalidAddress;return {};}auto v=this->writes.latest(*key);if(!v)v=this->original(s,a);if(!v||!wave_cache::word(*v)){this->status=linked_shrink::Status::missingWord;return {};}return v;};
  if(code){const auto mapped=code->returnPC(sourceEntry,actualReturnPC,actualEntry);if(!mapped){issue={Status::invalidInput,0,entry};return false;}actualReturnPC=*mapped;}
  ReturnStack reached;const ReturnStack* supplied=nullptr;if(entryStack){if(entryStack->size>=63){issue={Status::invalidInput,0,entry};return false;}reached=*entryStack;for(unsigned i=reached.size;i>0;--i)reached.top[i]=reached.top[i-1];reached.top[0]=actualReturnPC;++reached.size;supplied=&reached;}
  const auto s=canonical_registers::callReceiver(calls,entry,r,read,this->writes,supplied,entryLoopAddress);
  if(s!=Status::applied)issue={s,0,entry};return good();
 }
 bool utility(unsigned entry)noexcept{
  if(!good())return false;
  if(entry==0x257){const auto s=canonical_clock::process(entry,r,this->original,this->writes);if(s!=Status::applied)issue={s,0,entry};return good();}
  canonical_frame_utilities::Reject reject;const auto result=canonical_frame_utilities::process(entry,r,this->original,this->writes,reject);using S=canonical_frame_utilities::Status;
  if(!result)issue={result.status==S::missingWord?Status::missingWord:result.status==S::capacity?Status::capacity:result.status==S::invalidAddress||result.status==S::unsupportedAddressing?Status::invalidAddress:result.status==S::unsupportedCall||result.status==S::unsupportedEntry?Status::unsupportedCall:Status::invalidInput,0,result.endpoint?result.endpoint:entry};return good();
 }
 void part()noexcept{r.r[1]=bits(get(0));r.r[4]=bits(y(0));}
 void save()noexcept{sy(0x55fdd,stored(r.r[3]));sy(0x55fdc,stored(r.r[5]));}
 void restore(bool modifier)noexcept{r.r[5]=bits(y(0x55fdc));r.r[3]=bits(y(0x55fdd));if(modifier)r.m[6]=r.m[0];}
 void execute(unsigned entry)noexcept{
  r.r[5]=bits(get(r.r[3]));step(3,1);if(!good())return;
  switch(entry){
  case 0x5634a:r.r[1]=0x1f38;if(!utility(0x257))return;sy(0x55fdc,stored(r.r[5]));sy(0x55fdd,stored(r.r[3]));if(!utility(0x530f5))return;r.r[6]=0xc00;part();if(!call(0x4f701,0x5635a))return;part();if(!call(0x51a8b,0x5635e))return;r.x0=0;put(0x46eaf,r.x0);sy(0x46ac1,r.x0);sy(0x46ac2,r.x0);part();if(!call(0x52187,0x56366))return;restore(false);break;
  case 0x56373:save();r.m[6]=0x3f;r.n[6]=2;part();if(!utility(0x530f5)||!call(0xc61,0x5637f)||!call(0x37b,0x56380))return;restore(true);break;
  case 0x5638e:save();r.m[6]=0x3f;r.n[6]=2;part();if(!call(0x51161,0x56399))return;part();if(!call(0x50773,0x5639d))return;part();if(!call(0x509d6,0x563a1))return;restore(true);break;
  case 0x563af:save();part();if(!call(0x50c8f,0x563b8))return;restore(true);break;
  default:issue={Status::unsupportedCall,0,entry};return;
  }
  if(good())issue.nextEntry=r.r[5];
 }
};
// One actual threaded graph node. The result returns the actual JMP(R5) target;
// it never replaces a missing nested kernel with a successful callback. Calls,
// State and the caller's pending journal publish atomically. The optional SSH is
// the actual node entry stack; only authenticated JSR return frames are added.
// Optional LA is the actual node-entry loop address; these wrappers restore it
// across native nested bodies. Missing LA stays unknown, never defaults to zero.
template<class Read,class Writes,class Calls>Result process(unsigned entry,Registers&r,const Read&read,Writes&w,Calls&calls,const ReturnStack*actualEntryStack=nullptr,std::optional<unsigned>actualEntryLoopAddress=std::nullopt,const canonical_fx_code::Bindings*actualCode=nullptr,unsigned actualEntry=0)noexcept{
 if(!supports(entry))return {Status::unsupportedCall,0,entry};if(actualCode&&!actualCode->source(entry,actualEntry))return {Status::invalidInput};if((actualEntryStack&&!actualEntryStack->valid())||(actualEntryLoopAddress&&*actualEntryLoopAddress>0xffffffu))return {Status::invalidInput};
 auto returned=r;auto pending=w;const auto admitted=canonical_clock::process(0x101,returned,read,pending);if(admitted!=Status::applied)return {admitted};auto actual=calls;Machine<Read,Writes,Calls>machine{read,pending,returned,actual,actualEntryStack,actualEntryLoopAddress};machine.code=actualCode;machine.sourceEntry=entry;machine.actualEntry=actualEntry;machine.execute(entry);const auto result=machine.result();if(!result)return result;r=returned;w=pending;calls=actual;return result;
}
template<class Read,class Writes>Result process(unsigned entry,Registers&r,const Read&read,Writes&w,const ReturnStack*actualEntryStack=nullptr,std::optional<unsigned>actualEntryLoopAddress=std::nullopt,const canonical_fx_code::Bindings*actualCode=nullptr,unsigned actualEntry=0)noexcept{Reject calls;return process(entry,r,read,w,calls,actualEntryStack,actualEntryLoopAddress,actualCode,actualEntry);}
} // namespace virion::ti2::canonical_default_graphs
