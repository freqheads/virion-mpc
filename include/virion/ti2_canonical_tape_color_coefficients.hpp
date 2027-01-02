#pragma once
#include "ti2_canonical_tape_arithmetic.hpp"
namespace virion::ti2::canonical_tape_color_coefficients {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
namespace detail {
template<class Read,class Writes>class Machine:public canonical_tape_arithmetic::detail::Machine<Read,Writes>{
 using Base=canonical_tape_arithmetic::detail::Machine<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::x;using Base::y;using Base::put;using Base::store;using Base::take;using Base::takeY;using Base::step;using Base::bits;using Base::word;using Base::transfer;using Base::wrap;using Base::fraction;using Base::low;using Base::rounded;
 Machine(const Read&read,Writes&output,Registers&registers)noexcept:Base{read,output,registers}{}
 Word postY(unsigned index,int delta=1)noexcept{const auto v=y(r.r[index]);step(index,delta);return v;}
 void run()noexcept{
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));r.x0=y(0x43);r.a=I(x(r.r[0]))*q;r.a=wrap(r.a+I(r.x0)*q);r.b=I(x(r.r[1]))*q;r.x0=0;r.a=I(transfer(r.a))*q;r.x1=0x59990;if(r.a<0)r.a=0;
  r.a=dsp_lab::runtime::detail::floorShiftI64<16>(r.a);r.a=wrap(r.a+I(r.x1)*q);r.x0=0x100000;r.b=wrap(r.b-I(r.x0)*q);r.x0=0x640000;if(r.b<0)r.b=0;if(r.b>I(r.x0)*q)r.b=I(r.x0)*q;r.x1=0x81;r.b=dsp_lab::runtime::detail::floorShiftI64<18>(r.b);r.n[6]=0x80;
  r.y0=transfer(r.b);r.b=fraction(r.b);r.x0=x(r.r[2]);store(Space::y,0x34,r.x0);r.r[4]=bits(take(3));const auto fractionB=low(r.b);r.b=2*I(r.x1)*r.y0;r.y0=fractionB;r.b=canonical_clock::detail::shift(r.b,23);r.b=wrap(r.b+r.a);r.x1=0xd1a;r.a=wrap(r.a+I(r.x1)*q);r.r[5]=bits(take(3));r.r[6]=bits(transfer(r.b));r.b=fraction(r.b);r.r[2]=bits(transfer(r.a));
  const bool callback=(r.r[4]&0x400000u)!=0;r.r[4]&=~0x400000u;if(!callback)r.r[4]=r.r[5];
  r.x0=takeY(6);r.y1=low(r.b);r.a=I(r.x0)*q;auto next=postY(6,word(r.n[6]));r.a=wrap(r.a-2*I(r.x0)*r.y1);r.x0=next;next=takeY(6);r.a=rounded(r.a+2*I(r.x0)*r.y1);r.x0=next;r.b=I(r.x0)*q;
  next=y(r.r[6]);r.b=wrap(r.b-2*I(r.x0)*r.y1);r.x0=next;const auto lower=transfer(r.a);r.b=rounded(r.b+2*I(r.x0)*r.y1);r.x0=lower;
  r.a=wrap(r.a-2*I(r.y0)*r.x0);r.x1=takeY(2);r.x0=transfer(r.b);r.b=I(r.x1)*q;next=y(r.r[2]);r.b=wrap(r.b-2*I(r.y1)*r.x1);r.x1=next;r.b=rounded(r.b+2*I(r.y1)*r.x1);r.a=rounded(r.a+2*I(r.y0)*r.x0);r.y0=0x400000;
  r.x0=transfer(r.b);r.x1=transfer(r.a);r.a=2*I(r.y0)*r.x0;r.a=rounded(r.a-2*I(r.x1)*r.x0);store(Space::y,0x3c,r.x1);r.y1=y(0x34);store(Space::y,0x3b,transfer(r.a));
  if(status!=Status::applied||r.r[4]==r.r[5])return;if(r.r[4]!=0x5960e){status=Status::invalidInput;return;}
  r.a=2*I(r.y1)*r.y0;r.x0=y(0x3c);r.a=wrap(r.a+2*I(r.x0)*r.y1);r.a=canonical_clock::detail::shift(r.a,9);r.a=canonical_clock::detail::half(r.a);r.b=0;const auto b0=transfer(r.a);r.a=wrap(-r.a);store(Space::y,0x38,b0);store(Space::y,0x39,0);store(Space::y,0x3a,transfer(r.a));
 }
};
}
// P595BD: actual current coefficient surface and full register outputs. Only
// the original direct continuation and Tape bandpass callback5960E are admitted.
// Other callback identities reject atomically; no other filter is substituted.
template<class Read,class Writes=Journal>Status process(unsigned mode,Registers&r,const Read&read,Writes&writes)noexcept{
 if(mode>0xffffffu||(mode&0x326c00u))return Status::invalidInput;
 auto next=r;auto pending=writes;detail::Machine<Read,Writes>v{read,pending,next};if(!v.valid())return v.status;v.run();if(v.status!=Status::applied)return v.status;r=next;writes=pending;return Status::applied;
}
}
