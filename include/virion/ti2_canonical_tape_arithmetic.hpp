#pragma once
#include "ti2_canonical_tape_scalars.hpp"
namespace virion::ti2::canonical_tape_arithmetic {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
enum class Entry:unsigned{shift5B90E=0x5b90e,complement5B92C=0x5b92c,add5B944=0x5b944,multiply5B98E=0x5b98e,multiplyAdd5B9C1=0x5b9c1,floor5B9DC=0x5b9dc,clear5CEAC=0x5ceac,bypass5CEC1=0x5cec1};
namespace detail {
template<class Read,class Writes>class Machine:public canonical_tape_scalars::detail::Machine<Read,Writes>{
 using Base=canonical_tape_scalars::detail::Machine<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::get;using Base::x;using Base::y;using Base::put;using Base::take;using Base::bits;using Base::transfer;using Base::wrap;using Base::left;using Base::right;
 Machine(const Read&read,Writes&writes,Registers&registers)noexcept:Base{read,writes,registers,nullptr}{}
 static I rounded(I a)noexcept{return I(dsp_lab::runtime::roundShiftEvenClampI64x2<24,32>({wrap(a),0})[0])*Base::q;}
 void run(Entry entry)noexcept{
  r.r[0]=bits(take(3));
  if(entry==Entry::shift5B90E){
   r.b=I(take(3))*q;r.b=wrap(-r.b);r.r[1]=bits(take(3));r.r[5]=bits(take(3));r.x0=x(r.r[0]);r.a=I(r.x0)*q;r.y0=transfer(r.b);right(r.a,r.y0);r.b=wrap(-r.b);put(r.r[1],transfer(r.a));if(r.b<=0)return;r.a=I(r.x0)*q;r.y0=transfer(r.b);left(r.a,r.y0);put(r.r[1],transfer(r.a));return;
  }
  if(entry==Entry::clear5CEAC||entry==Entry::bypass5CEC1){
   r.r[5]=bits(take(3));r.a=0;r.b=I(x(0x1faf))*q;
   if(entry==Entry::clear5CEAC){r.x0=-0x20000;r.x1=0x10000;if(r.b==I(r.x0)*q)r.a=I(r.x1)*q;}
   else{r.y0=y(0x17);if(!r.b)r.a=I(r.y0)*q;r.x0=-0x10000;r.y0=x(0x1fac);if(r.b==I(r.x0)*q)r.a=I(r.y0)*q;}
   put(r.r[0],transfer(r.a));return;
  }
  r.r[1]=bits(take(3));
  if(entry==Entry::complement5B92C){r.a=I(take(3))*q;r.r[5]=bits(take(3));r.y1=x(r.r[0]);r.a=wrap(r.a*2);r.a=wrap(r.a-I(r.y1)*q);put(r.r[1],transfer(r.a));return;}
  r.r[2]=bits(take(3));if(entry==Entry::multiplyAdd5B9C1)r.r[6]=bits(take(3));r.r[5]=bits(take(3));r.x0=x(r.r[0]);
  if(entry==Entry::multiply5B98E||entry==Entry::multiplyAdd5B9C1){r.y0=x(r.r[1]);r.a=entry==Entry::multiplyAdd5B9C1?I(x(r.r[2]))*q:0;r.a=rounded(r.a+2*I(r.y0)*r.x0);put(entry==Entry::multiplyAdd5B9C1?r.r[6]:r.r[2],transfer(r.a));}
  else{r.a=I(x(r.r[1]))*q;if(entry==Entry::add5B944)r.a=wrap(r.a+I(r.x0)*q);else if(r.a<I(r.x0)*q)r.a=I(r.x0)*q;put(r.r[2],transfer(r.a));}
 }
};
}
// Concrete Tape arithmetic and lifecycle-mask ABIs. Counts, current bypass,
// fade/unity cells and all operands come from actual canonical memory. The
// positive shift retains both ordered stores; even a late capacity failure
// rolls back the first. Arithmetic mode is projected, not a full status word.
template<class Read,class Writes=Journal>Status process(Entry entry,unsigned mode,Registers&r,const Read&read,Writes&writes)noexcept{
 switch(entry){case Entry::shift5B90E:case Entry::complement5B92C:case Entry::add5B944:case Entry::multiply5B98E:case Entry::multiplyAdd5B9C1:case Entry::floor5B9DC:case Entry::clear5CEAC:case Entry::bypass5CEC1:break;default:return Status::invalidInput;}
 if(mode>0xffffffu||(mode&0x326c00u))return Status::invalidInput;
 auto next=r;auto pending=writes;detail::Machine<Read,Writes>v{read,pending,next};if(!v.valid())return v.status;v.run(entry);if(v.status!=Status::applied)return v.status;r=next;writes=pending;return Status::applied;
}
}
