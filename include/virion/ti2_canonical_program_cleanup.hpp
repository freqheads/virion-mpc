#pragma once
#include "ti2_canonical_retirement.hpp"
#include "ti2_canonical_buffer_owner.hpp"
#include "ti2_canonical_frame_service.hpp"

namespace virion::ti2::canonical_program_cleanup {
using Registers=canonical_registers::State;using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Journal=program_context::Journal;
enum class Status {applied,invalidInput,missingWord,invalidAddress,unsupportedAddressing,capacity,invalidChain,unsupportedEntry,unsupportedCall};
struct RetiredProgram {unsigned program=0;Word identity=0;};
struct Result {
 Status status=Status::applied;unsigned endpoint=0;
 std::optional<RetiredProgram> retiredProgram=std::nullopt;
 explicit operator bool()const noexcept{return status==Status::applied;}
};
namespace detail {
template<class Read,class Writes>struct Machine:canonical_retirement::detail::Visit<Read,Writes> {
 using Base=canonical_retirement::detail::Visit<Read,Writes>;using Base::r;using Base::q;using Base::x;using Base::get;using Base::put;using Base::store;using Base::at;using Base::step;using Base::bits;using Base::word;using Base::transfer;
 Result issue;
 Machine(const Read& read,Writes& writes,Registers& registers)noexcept:Base{read,writes,registers}{}
 static I wrap(I value)noexcept{return dsp_lab::sign_extend(std::uint64_t(value)&0xffffffffffffffULL,56);}
 Result result()const noexcept {
  using S=canonical_release::Status;
  if(this->status==S::applied)return issue;
  return {this->status==S::missingWord?Status::missingWord:this->status==S::invalidAddress?Status::invalidAddress:this->status==S::unsupportedAddressing?Status::unsupportedAddressing:this->status==S::capacity?Status::capacity:this->status==S::invalidChain?Status::invalidChain:Status::invalidInput};
 }
 bool good()const noexcept{return bool(result());}
 void clearPart()noexcept {
  r.r[5]=0x49951;r.n[5]=2;r.b=0;r.x1=word(r.r[1]);
  for(unsigned row=0;row<16&&good();++row){
   r.a=I(get(Space::y,at(5,int(r.n[5]))))*q;r.x0=0;
   if(r.a==I(r.x1)*q){for(unsigned field=0;field<7&&good();++field){store(Space::y,r.r[5],r.x0);step(5,1);}}
   else step(5,7);
  }
 }
 void physical()noexcept {
  r.r[1]=0x1f38;if(!this->part(canonical_part_context::Entry::part257))return;clearPart();if(good())this->part(canonical_part_context::Entry::select24C);
 }
 void recordsNine()noexcept {
  r.a=I(x(0x1f62))*q;r.b=0;r.r[4]=bits(transfer(r.a));if(!r.a||!good())return;
  r.x0=x(at(4,0));put(at(4,0),transfer(r.b));r.r[4]=bits(r.x0);put(0x1f62,transfer(r.b));
  for(unsigned row=0;row<4096&&good();++row){
   r.r[3]=bits(x(at(4,0)));r.y1=word(r.r[4]);r.y0=9;this->free();
   r.a=I(word(r.r[3]))*q;r.r[4]=r.r[3];if(!r.a)return;
  }
  if(good())this->status=canonical_release::Status::invalidChain;
 }
 void recordsThree()noexcept {
  r.r[2]=bits(x(at(1,0x1b)));
  for(unsigned row=0;row<4096&&good();++row){
   r.a=I(word(r.r[2]))*q;put(at(1,0x1b),word(r.r[2]));if(!r.a)return;
   r.y1=word(r.r[2]);r.r[2]=bits(x(at(2,0)));r.y0=3;this->free();
  }
  if(good())this->status=canonical_release::Status::invalidChain;
 }
 void extra()noexcept {
  r.a=I(x(0x545fb))*q;r.x1=x(0x54132);if(r.a==I(r.x1)*q)r.a=0;put(0x545fb,transfer(r.a));
  r.r[0]=bits(x(0x1f45));if(!this->loadWork(0)||!r.a||!good())return;r.r[6]=0x1f8a;this->chain();
 }
 void grainStop()noexcept {
  r.x0=0;put(0x5c69c,r.x0);const auto control=get(Space::x,0xffffe0);put(0xffffe0,word(bits(control)&~0x800000u));
 }
 void grain()noexcept {
  r.a=I(x(0x5c69c))*q;r.x0=x(0x5c69a);if(!r.a||!good())return;r.a=I(x(0x54132))*q;if(r.a==I(r.x0)*q&&good())grainStop();
 }
 void control()noexcept {
  r.a=I(x(0x54132))*q;r.x0=x(0x550a5);if(r.a!=I(r.x0)*q||!good())return;r.x0=0x550e4;put(0x550a4,r.x0);
 }
 void unlink()noexcept {
  r.a=I(x(0x1f38))*q;r.r[2]=bits(x(0x1f39));r.r[1]=bits(transfer(r.a));
  if(r.a)put(at(1,1),word(r.r[2]));else put(0x54131,word(r.r[2]));
  r.a=I(word(r.r[2]))*q;if(r.a)put(at(2,0),word(r.r[1]));r.x0=0;put(0x54133,r.x0);
 }
 void owner()noexcept {
  r.a=I(x(0x54ba0))*q;r.x0=x(0x54132);if(r.a==I(r.x0)*q)r.a=0;put(0x54ba0,transfer(r.a));
 }
 bool clearBuffer()noexcept {
  if(!good())return false;const auto status=canonical_buffer_owner::process(canonical_buffer_owner::Entry::clear5CC9F,r,this->original,this->writes);using S=canonical_buffer_owner::Status;
  if(status!=S::applied)this->status=status==S::missingWord?canonical_release::Status::missingWord:status==S::capacity?canonical_release::Status::capacity:status==S::invalidAddress?canonical_release::Status::invalidAddress:status==S::unsupportedAddressing?canonical_release::Status::unsupportedAddressing:canonical_release::Status::invalidInput;return good();
 }
 bool notify()noexcept {
  if(!good())return false;const auto status=canonical_frame_service::process(0x53dd1,r,this->original,this->writes);using S=canonical_frame_service::Status;
  if(status!=S::applied)issue={status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedCall?Status::unsupportedCall:Status::invalidInput,0x53dd1};return good();
 }
 void cleanup()noexcept {
  if(!this->context(canonical_program_context::Entry::load5430B))return;
  // The physical descriptor is now loaded even if R1 entered as X1F38.
  const auto program=bits(x(0x54133));
  r.b=wrap(I(x(0x5412f))*q-q);r.x1=get(Space::y,0x16);put(0x5412f,transfer(r.b));r.b=I(x(0x1f3b))*q;r.x0=0x20000;r.a=I(x(0x54130))*q;
  if(r.b==I(r.x0)*q)r.a=wrap(r.a-I(r.x1)*q);put(0x54130,transfer(r.a));const auto identity=x(0x1f3a);r.a=I(identity)*q;if(r.a>=I(0x100000)*q)physical();if(!good())return;
  recordsNine();if(!good())return;recordsThree();if(!good()||!this->retireAll())return;extra();if(!clearBuffer())return;grain();if(!good())return;control();if(!notify())return;
  // P54BFC is the authenticated literal RTS. P54BFD is a different body.
  unlink();if(!good())return;r.r[6]=0x1f4f;this->chain();if(!good())return;r.r[6]=0x1f4e;this->chain();
  // This records graph retirement alongside the staged unlink, not reuse of
  // the physical interval. The caller applies it only after publication.
  if(good()&&program)issue.retiredProgram=RetiredProgram{program,identity};
 }
 void run(unsigned entry)noexcept {
  switch(entry){case 0x51acd:clearPart();return;case 0x56261:physical();return;case 0x55add:recordsNine();return;case 0x548be:recordsThree();return;case 0x54691:extra();return;case 0x5c85e:grain();return;case 0x5c867:grainStop();return;case 0x55132:control();return;case 0x542eb:unlink();return;case 0x54bfc:return;case 0x54bfd:owner();return;case 0x542b8:cleanup();return;default:issue={Status::unsupportedEntry,entry};return;}
 }
};
}
// Ordinary-mode original CPU cleanup. Lists, retained context, allocator state
// and peripheral control words are caller-owned inputs. Resource-chain stores
// and DMA-control writes are literal commands, not completed peripheral events.
// Missing inputs or capacity failures publish no registers or stores.
template<class Read,class Writes>Result process(unsigned entry,Registers& registers,const Read& read,Writes& writes)noexcept {
 auto returned=registers;auto pending=writes;detail::Machine<Read,Writes> machine{read,pending,returned};if(!machine.valid())return machine.result();machine.run(entry);const auto result=machine.result();if(!result)return result;registers=returned;writes=pending;return result;
}
} // namespace virion::ti2::canonical_program_cleanup
