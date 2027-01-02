#pragma once
#include "ti2_canonical_aligned_allocation.hpp"
#include "ti2_canonical_allocation.hpp"

namespace virion::ti2::canonical_delay_construction {
using namespace canonical_aligned_allocation;
enum class Entry {graph5C3DE,allocate5C3EA,clear5C38D};
namespace detail {
template<class Read,class Writes>class Machine:public canonical_retirement::detail::Visit<Read,Writes> {
 using Base=canonical_retirement::detail::Visit<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::original;using Base::writes;
 using Base::x;using Base::get;using Base::put;using Base::store;using Base::at;
 using Base::take;using Base::bits;using Base::word;using Base::transfer;
 unsigned mode;
 Machine(unsigned actualMode,const Read& read,Writes& output,Registers& registers)noexcept:Base{read,output,registers},mode(actualMode){}
 bool aligned()noexcept {
  if(status!=Status::applied)return false;
  status=canonical_aligned_allocation::process(mode,r,original,writes);
  return status==Status::applied;
 }
 bool descriptor()noexcept {
  if(status!=Status::applied)return false;
  switch(canonical_allocation::process(canonical_allocation::Entry::linked53B71,r,original,writes)){
   case linked_shrink::Status::applied:return true;
   case linked_shrink::Status::missingWord:status=Status::missingWord;break;
   case linked_shrink::Status::invalidAddress:status=Status::invalidAddress;break;
   case linked_shrink::Status::unsupportedAddressing:status=Status::unsupportedAddressing;break;
   case linked_shrink::Status::capacity:status=Status::capacity;break;
   default:status=Status::invalidInput;break;
  }return false;
 }
 void allocate()noexcept {
  r.a=I(x(r.r[1]))*q;r.x0=0x3f8000;store(Space::y,0x34,transfer(r.a));
  if(r.a>I(r.x0)*q)r.a=I(r.x0)*q;
  r.x0=0x8000;r.a+=I(r.x0)*q;
  r.a=dsp_lab::runtime::detail::floorShiftI64<7>(r.a)-2*q;
  r.y0=transfer(r.a);store(Space::y,0x36,transfer(r.a));r.r[6]=0x1f02;
  if(!aligned())return;
  store(Space::y,0x35,transfer(r.a));if(!r.a)return;
  r.y0=8;r.r[6]=0x1f02;if(!descriptor())return;
  r.r[4]=bits(r.y1);put(at(3,-2),r.y1);
  r.a=0;r.y0=get(Space::y,0x36);r.b=I(r.y0)*q;r.y1=get(Space::y,0x35);r.b-=q;
  put(at(4,0),r.y1);put(at(4,1),transfer(r.b));put(at(4,2),r.y1);
  put(at(4,3),r.y0);put(at(4,4),0);
  r.a=I(get(Space::y,0x34))*q;r.x0=0x3f8000;
  const bool single=r.a<I(r.x0)*q;r.x0=0x3f0000;if(single)return;
  r.a-=I(r.x0)*q;r.x0=0x400000;
  r.a=dsp_lab::runtime::detail::floorShiftI64<7>(r.a)-2*q;
  r.y0=transfer(r.a);r.r[6]=0x1f02;if(!aligned())return;
  r.b=I(r.y0)*q-q;
  put(at(4,4),r.y1);put(at(4,5),transfer(r.b));put(at(4,6),r.y1);put(at(4,7),r.y0);
 }
 void run(Entry entry)noexcept {
  if(entry==Entry::allocate5C3EA){allocate();return;}
  if(entry==Entry::clear5C38D){clear();return;}
  r.a=I(take(3))*q;r.r[1]=bits(take(3));r.r[4]=bits(transfer(r.a));
  if(!r.a)allocate();
  r.r[1]=bits(take(3));r.r[2]=0;r.r[5]=bits(take(3));
  if(!r.a)r.r[4]=r.r[2];put(r.r[1],word(r.r[4]));
 }
 void clear()noexcept {
  r.r[0]=bits(take(3));r.r[4]=bits(take(3));r.b=I(take(3))*q;r.r[5]=bits(take(3));
  r.x1=x(r.r[0]);const bool unchanged=r.b>=I(r.x1)*q;r.r[4]=bits(x(r.r[4]));
  put(at(3,-2),r.x1);if(unchanged||status!=Status::applied)return;
  r.a=I(x(0x55248))*q;r.x0=0x400000;const bool busy=r.a>I(r.x0)*q;
  r.a=I(word(r.r[1]))*q;
  if(busy||!r.a){r.x0=-0x800000;put(at(3,-2),r.x1);return;}
  r.x1=x(r.r[0]);put(at(3,-2),r.x1);
  const auto bank=[&](unsigned offset){
   r.r[6]=bits(x(at(4,int(offset+2))));r.n[2]=bits(x(at(4,int(offset+3))));
   if(!offset)r.a=0;
   if(status!=Status::applied)return;
   if(!r.n[2]||r.n[2]>65536){status=Status::invalidInput;return;}
   for(unsigned i=0;i<r.n[2]&&status==Status::applied;++i)Base::give(6,transfer(r.a));
  };
  bank(0);r.b=I(x(at(4,4)))*q;if(!r.b||status!=Status::applied)return;bank(4);
 }
};
}
// Native P5C3EA, threaded P5C3DE and lifecycle P5C38D. The caller supplies real capacity,
// heap/free-table/chain state and graph words. The graph continuation is R5;
// this visit returns before executing it. Descriptor words 5..7 are untouched
// for one bank. A checked-null buffer allocation is an applied firmware result;
// unchecked descriptor exhaustion, missing state and invalid AGU modes reject
// atomically. No inferred heap, implicit successful allocation or firmware runs.
// Full two-bank clears need a caller journal large enough for both banks and
// the history stores; insufficient capacity rejects before publication.
template<class Read,class Writes=Journal>
Status process(Entry entry,unsigned actualArithmeticModeWord,Registers& registers,const Read& read,Writes& writes)noexcept {
 if(entry!=Entry::graph5C3DE&&entry!=Entry::allocate5C3EA&&entry!=Entry::clear5C38D)return Status::invalidInput;
 if(actualArithmeticModeWord>0xffffffu||(actualArithmeticModeWord&0x326c00u))return Status::invalidInput;
 auto next=registers;auto pending=writes;
 detail::Machine<Read,Writes> machine{actualArithmeticModeWord,read,pending,next};
 if(!machine.valid())return machine.status;machine.run(entry);
 if(machine.status!=Status::applied)return machine.status;
 registers=next;writes=pending;return Status::applied;
}
}
