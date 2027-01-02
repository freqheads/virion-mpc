#pragma once
#include "ti2_canonical_tape_scalars.hpp"
namespace virion::ti2::canonical_tape_saturation_audio {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
namespace detail {
template<class Read,class Writes>class Machine:public canonical_tape_scalars::detail::Machine<Read,Writes>{
 using Base=canonical_tape_scalars::detail::Machine<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::x;using Base::y;using Base::put;using Base::store;using Base::take;using Base::give;using Base::step;using Base::bits;using Base::word;using Base::transfer;using Base::wrap;using Base::extension;using Base::fraction;using Base::low;
 const canonical_registers::ReturnStack& stack;
 Machine(const Read&read,Writes&output,Registers&registers,const canonical_registers::ReturnStack&actual)noexcept:Base{read,output,registers,nullptr},stack(actual){}
 Word postX(unsigned index,int delta=1)noexcept{const auto value=x(r.r[index]);step(index,delta);return value;}
 Word postY(unsigned index,int delta=1)noexcept{const auto value=y(r.r[index]);step(index,delta);return value;}
 I scaled()noexcept{return canonical_clock::detail::shift(2*I(r.x1)*r.x0,15);}
 void phase(I value,int delta=0)noexcept{put(r.r[2],transfer(value));store(Space::y,r.r[2],extension(value)?(value<0?0:-1):low(value));step(2,delta);}
 void preScale()noexcept{
  r.r[2]=r.r[1];r.n[0]=bits(y(0x25));if(status!=Status::applied)return;if(!r.n[0]||r.n[0]>256){status=Status::invalidInput;return;}
  for(unsigned i=0;i<r.n[0]&&status==Status::applied;++i){r.a=I(take(0))*q;r.b=I(take(0))*q;r.a=canonical_clock::detail::shift(r.a,7);r.b=canonical_clock::detail::shift(r.b,7);give(1,transfer(r.a));give(1,transfer(r.b));}
  r.a=I(y(0x34))*q;r.a=dsp_lab::runtime::detail::floorShiftI64<7>(r.a);r.r[0]=r.r[2];r.r[1]=r.r[2];r.x1=transfer(r.a);
 }
 void run()noexcept{
  r.r[0]=bits(take(3));r.n[0]=bits(y(0x27));r.r[1]=bits(take(3));r.n[1]=r.n[0];r.x1=y(0x34);r.a=I(r.x1)*q;step(0,word(r.n[0]));r.a=canonical_clock::detail::shift(r.a,7);step(1,word(r.n[1]));
  if(status!=Status::applied)return;if(extension(r.a)){if(stack.size>60){status=Status::invalidInput;return;}preScale();if(status!=Status::applied)return;}
  r.r[2]=0xe;r.r[4]=0x36;r.x0=take(0);r.a=scaled();r.y0=postY(4);const auto first=transfer(r.a);r.a=I(postY(4,-1))*q;r.x0=first;r.a=wrap(r.a+2*I(r.y0)*r.x0);r.x0=take(0);
  r.b=2*I(r.x1)*r.x0;r.n[0]=bits(y(0x26));if(status!=Status::applied)return;if(!r.n[0]||r.n[0]>255){status=Status::invalidInput;return;}r.b=canonical_clock::detail::shift(r.b,15);
  r.a=fraction(r.a);r.y0=postY(4);r.x0=transfer(r.b);r.b=I(postY(4,-1))*q;r.b=wrap(r.b+2*I(r.y0)*r.x0);r.y1=y(0x35);
  r.b=fraction(r.b);phase(r.a);r.r[5]=bits(postX(2));r.x0=take(0);phase(r.b,-1);r.a=scaled();r.y0=postY(4);const auto third=transfer(r.a);r.a=I(postY(4,-1))*q;r.x0=third;r.a=wrap(r.a+2*I(r.y0)*r.x0);
  r.x0=take(5);r.y0=postY(2);r.a=fraction(r.a);r.b=I(r.x0)*q;r.r[6]=bits(postX(2,-1));r.b=wrap(r.b-2*I(r.y0)*r.x0);r.x0=x(r.r[5]);r.b=wrap(r.b+2*I(r.y0)*r.x0);r.x0=take(0);
  for(unsigned i=0;i<r.n[0]&&status==Status::applied;++i){
   phase(r.a,1);r.a=scaled();r.x0=transfer(r.b);r.y0=postY(4);const auto odd=transfer(r.a);r.b=2*I(r.x0)*r.y1;r.a=I(postY(4,-1))*q;r.x0=odd;r.a=wrap(r.a+2*I(r.y0)*r.x0);r.x0=take(6);r.y0=postY(2,-1);
   r.a=fraction(r.a);give(1,transfer(r.b));r.b=I(r.x0)*q;r.r[5]=bits(postX(2));r.b=wrap(r.b-2*I(r.y0)*r.x0);r.x0=x(r.r[6]);r.b=wrap(r.b+2*I(r.y0)*r.x0);r.x0=take(0);
   phase(r.a,-1);r.a=scaled();r.x0=transfer(r.b);r.y0=postY(4);const auto even=transfer(r.a);r.b=2*I(r.x0)*r.y1;r.a=I(postY(4,-1))*q;r.x0=even;r.a=wrap(r.a+2*I(r.y0)*r.x0);r.x0=take(5);r.y0=postY(2);
   r.a=fraction(r.a);give(1,transfer(r.b));r.b=I(r.x0)*q;r.r[6]=bits(postX(2,-1));r.b=wrap(r.b-2*I(r.y0)*r.x0);r.x0=x(r.r[5]);r.b=wrap(r.b+2*I(r.y0)*r.x0);r.x0=take(0);
  }
  step(2,1);r.x0=transfer(r.b);r.b=2*I(r.x0)*r.y1;r.x0=take(6);r.y0=y(r.r[2]);r.a=I(r.x0)*q;r.r[5]=bits(take(3));r.a=wrap(r.a-2*I(r.y0)*r.x0);r.x0=x(r.r[6]);r.a=wrap(r.a+2*I(r.y0)*r.x0);give(1,transfer(r.b));r.x0=transfer(r.a);r.b=2*I(r.x0)*r.y1;give(1,transfer(r.b));
 }
};
}
// P5BD34 consumes actual drive/gain/curve globals, Y25/Y26/Y27 geometry,
// the original long-word X/Y scratch at E/F, and the caller's descriptor.
// Its conditional P5BD77 prescale retains ordered overlap and requires a JSR
// plus a two-word DO frame. The main loop requires a two-word DO frame.
// Counts are admitted only within the explicit bounded contract below;
// no host block length, replacement table, gain or scratch state is inferred.
// Registers and pending stores publish together; full SR stays caller-owned.
template<class Read,class Writes=Journal>Status process(unsigned mode,Registers&r,const Read&read,Writes&writes,const canonical_registers::ReturnStack*stack=nullptr)noexcept{
 if(mode>0xffffffu||(mode&0x326c00u)||!stack||!stack->valid()||stack->size>61)return Status::invalidInput;
 auto next=r;auto pending=writes;detail::Machine<Read,Writes>visit{read,pending,next,*stack};if(!visit.valid())return visit.status;visit.run();if(visit.status!=Status::applied)return visit.status;r=next;writes=pending;return Status::applied;
}
}
