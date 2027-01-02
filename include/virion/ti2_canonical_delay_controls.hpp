#pragma once
#include "ti2_canonical_delay_construction.hpp"
#include "ti2_canonical_clock.hpp"

namespace virion::ti2::canonical_delay_controls {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
enum class Entry:unsigned {capacity5C3C1=0x5c3c1,clock5C48D=0x5c48d,ratio5C4B3=0x5c4b3};
namespace detail {
template<class Read,class Writes>class Machine:public canonical_retirement::detail::Visit<Read,Writes> {
 using Base=canonical_retirement::detail::Visit<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::get;using Base::x;using Base::put;
 using Base::at;using Base::step;using Base::take;using Base::bits;using Base::word;using Base::transfer;
 Machine(const Read& read,Writes& writes,Registers& registers)noexcept:Base{read,writes,registers}{}
 Word takeY(unsigned index)noexcept{const auto v=get(Space::y,r.r[index]);step(index,1);return v;}
 void run(Entry entry)noexcept {
  r.r[0]=bits(take(3));
  if(entry==Entry::capacity5C3C1){
   r.r[1]=bits(take(3));r.x0=0x42aaab;r.y0=x(r.r[0]);r.a=2*I(r.y0)*r.x0;
   r.x0=get(Space::y,0x45);r.y0=transfer(r.a);r.a=2*I(r.y0)*r.x0;r.r[5]=bits(take(3));
   r.a=canonical_clock::detail::shift(r.a,10);put(r.r[1],transfer(r.a));return;
  }
  r.r[2]=bits(take(3));r.r[1]=bits(take(3));r.x0=0x10000;r.a=I(x(r.r[0]))*q;
  r.b=dsp_lab::runtime::detail::floorShiftI64<16>(r.a);
  const bool integer=r.a>=I(r.x0)*q;r.y0=takeY(2);if(integer)r.a=r.b;
  if(entry==Entry::ratio5C4B3)r.a=canonical_clock::detail::shift(r.a,1);
  const bool upper=r.a>I(r.y0)*q;
  if(entry==Entry::ratio5C4B3)r.r[0]=bits(take(3));
  if(upper)r.a=I(r.y0)*q;r.r[5]=bits(take(3));r.n[2]=bits(transfer(r.a));
  if(entry==Entry::ratio5C4B3){
   step(2,word(r.n[2]));r.x1=takeY(2);r.x0=get(Space::y,r.r[2]);put(r.r[1],r.x1);put(r.r[0],r.x0);
  }else{
   r.y0=x(0x1f75);r.x0=get(Space::y,at(2,word(r.n[2])));r.a=2*I(r.y0)*r.x0;
   r.a=canonical_clock::detail::shift(r.a,22);put(r.r[1],transfer(r.a));
  }
 }
};
}
// Native delay capacity, tempo-clock and ratio nodes. The caller supplies real
// Y45/X1F75 and current Y tables through canonical memory. No host-time inverse
// or guessed clock table is substituted. Full data/address results and ordered
// stores publish atomically; caller flags/stack remain separately owned.
template<class Read,class Writes=Journal>
Status process(Entry entry,unsigned actualArithmeticModeWord,Registers& registers,const Read& read,Writes& writes)noexcept {
 if(entry!=Entry::capacity5C3C1&&entry!=Entry::clock5C48D&&entry!=Entry::ratio5C4B3)return Status::invalidInput;
 if(actualArithmeticModeWord>0xffffffu||(actualArithmeticModeWord&0x326c00u))return Status::invalidInput;
 auto next=registers;auto pending=writes;detail::Machine<Read,Writes> visit{read,pending,next};
 if(!visit.valid())return visit.status;visit.run(entry);if(visit.status!=Status::applied)return visit.status;
 registers=next;writes=pending;return Status::applied;
}
}
