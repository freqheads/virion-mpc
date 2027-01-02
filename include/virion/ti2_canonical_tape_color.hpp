#pragma once
#include "ti2_canonical_tape_scalars.hpp"
namespace virion::ti2::canonical_tape_color {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
namespace detail {
template<class Read,class Writes>class Machine:public canonical_tape_scalars::detail::Machine<Read,Writes>{
 using Base=canonical_tape_scalars::detail::Machine<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::x;using Base::y;using Base::put;using Base::take;using Base::takeY;using Base::bits;using Base::transfer;using Base::wrap;using Base::fraction;using Base::low;
 Machine(const Read&read,Writes&output,Registers&registers)noexcept:Base{read,output,registers,nullptr}{}
 void run()noexcept{
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));r.y1=x(r.r[0]);r.y0=x(r.r[1]);r.x1=x(r.r[2]);
  r.a=I(r.y1)*q;r.x0=0x400000;r.a=wrap(r.a-I(r.x0)*q);r.a=wrap(r.a-2*I(r.y1)*r.x1);r.a=wrap(r.a+2*I(r.x1)*r.x0);r.x0=0x5a75f;r.a=dsp_lab::runtime::detail::floorShiftI64<16>(r.a);if(r.a<0)r.a=0;r.a=wrap(r.a+I(r.x0)*q);
  r.r[6]=bits(transfer(r.a));r.a=fraction(r.a);r.r[0]=bits(take(3));r.r[5]=bits(take(3));r.x0=takeY(6);r.x1=low(r.a);r.a=I(r.x0)*q;r.a=wrap(r.a-2*I(r.x1)*r.x0);r.x0=y(r.r[6]);r.a=wrap(r.a+2*I(r.x1)*r.x0);r.x0=transfer(r.a);r.a=2*I(r.y0)*r.x0;r.x0=0x4000;r.a=wrap(r.a+2*I(r.y0)*r.x0);put(r.r[0],transfer(r.a));
 }
};
}
// P5ABDA: actual resonance/gain/shape descriptor, current Y curve and full
// data/address outputs. Ordered stores and registers publish atomically.
template<class Read,class Writes=Journal>Status process(unsigned mode,Registers&r,const Read&read,Writes&writes)noexcept{
 if(mode>0xffffffu||(mode&0x326c00u))return Status::invalidInput;
 auto next=r;auto pending=writes;detail::Machine<Read,Writes>v{read,pending,next};if(!v.valid())return v.status;v.run();if(v.status!=Status::applied)return v.status;r=next;writes=pending;return Status::applied;
}
}
