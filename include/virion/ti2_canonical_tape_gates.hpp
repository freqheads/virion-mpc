#pragma once
#include "ti2_canonical_tape_scalars.hpp"
namespace virion::ti2::canonical_tape_gates {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
enum class Entry:unsigned{activity54E29=0x54e29,activitySum54EAC=0x54eac,unitySkip54E8A=0x54e8a,quiet5C662=0x5c662};
namespace detail {
template<class Read,class Writes>class Machine:public canonical_tape_scalars::detail::Machine<Read,Writes>{
 using Base=canonical_tape_scalars::detail::Machine<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::x;using Base::y;using Base::put;using Base::take;using Base::bits;using Base::word;using Base::transfer;using Base::wrap;using Base::right;using Base::step;using Base::at;
 Machine(const Read&read,Writes&writes,Registers&registers)noexcept:Base{read,writes,registers,nullptr}{}
 void run(Entry entry)noexcept{
  r.r[0]=bits(take(3));
  if(entry==Entry::quiet5C662){
   r.r[5]=bits(take(3));r.r[6]=r.r[0];r.a=0;r.b=I(y(0x22))*q;if(status!=Status::applied)return;
   const auto frames=transfer(r.b);if(frames<8||frames>8192||frames%8){status=Status::invalidInput;return;}
   r.b=dsp_lab::runtime::detail::floorShiftI64<3>(r.b);r.n[0]=8;
   for(int i=0;i<frames/8;++i){r.b=I(x(r.r[0]))*q;step(0,8);if(r.b<0)r.b=wrap(-r.b);r.a=wrap(r.a+r.b);}
   r.x0=y(0x20);right(r.a,r.x0);r.a=canonical_clock::detail::shift(r.a,3);r.x1=x(0x5c656);
   if(r.a>I(r.x1)*q)return;
   r.a=0;r.r[0]=r.r[6];r.x0=y(0x22);
   for(int i=0;i<frames;++i){put(r.r[0],0);step(0,1);}return;
  }
  if(entry==Entry::unitySkip54E8A){
   r.r[4]=r.r[3];r.n[4]=bits(take(3));r.r[5]=bits(take(3));r.x0=0x7ffff0;r.a=I(x(r.r[0]))*q;step(4,word(r.n[4]));
   if(r.a<I(r.x0)*q)return;r.r[3]=r.r[4];r.r[5]=bits(take(3));return;
  }
  if(entry==Entry::activitySum54EAC){r.r[1]=bits(take(3));r.r[2]=bits(take(3));}
  r.b=I(take(3))*q;r.y0=y(0x22);r.b=wrap(r.b-I(r.y0)*q);r.r[4]=r.r[3];r.n[4]=bits(take(3));r.r[5]=bits(take(3));if(r.b<0)r.b=0;
  r.a=I(x(r.r[0]))*q;
  if(entry==Entry::activitySum54EAC){r.x0=x(r.r[1]);r.a=wrap(r.a+I(r.x0)*q);r.x0=x(r.r[2]);r.a=wrap(r.a+I(r.x0)*q);}
  r.x1=x(0x1fa7);if(r.a)r.b=I(r.x1)*q;r.a=wrap(r.a+r.b);step(4,word(r.n[4]));put(at(3,-3),transfer(r.b));
  if(r.a)return;r.r[3]=r.r[4];r.r[5]=bits(take(3));
 }
};
}
// Concrete activity/skip/quiet-vector bodies with actual counters, reload,
// frame/shift cells and descriptor skip offsets. Quiet processing admits
// positive frame counts divisible by8 through8192; callers provide the real
// stack with room for its two-word DO frame. All ordered stores and registers
// publish atomically. No host silence threshold or countdown is inferred.
template<class Read,class Writes=Journal>Status process(Entry entry,unsigned mode,Registers&r,const Read&read,Writes&writes,const canonical_registers::ReturnStack*stack=nullptr)noexcept{
 if(entry!=Entry::activity54E29&&entry!=Entry::activitySum54EAC&&entry!=Entry::unitySkip54E8A&&entry!=Entry::quiet5C662)return Status::invalidInput;
 if(mode>0xffffffu||(mode&0x326c00u)||(entry==Entry::quiet5C662&&(!stack||!stack->valid()||stack->size>61)))return Status::invalidInput;
 auto next=r;auto pending=writes;detail::Machine<Read,Writes>v{read,pending,next};if(!v.valid())return v.status;v.run(entry);if(v.status!=Status::applied)return v.status;r=next;writes=pending;return Status::applied;
}
}
