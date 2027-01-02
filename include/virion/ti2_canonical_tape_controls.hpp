#pragma once
#include "ti2_canonical_tape_scalars.hpp"
#include "ti2_canonical_exponential.hpp"
namespace virion::ti2::canonical_tape_controls {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
enum class Entry:unsigned{switch5C4E2=0x5c4e2,saturation5BD0E=0x5bd0e};
namespace detail {
template<class Read,class Writes>class Machine:public canonical_tape_scalars::detail::Machine<Read,Writes>{
 using Base=canonical_tape_scalars::detail::Machine<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::x;using Base::y;using Base::put;using Base::store;using Base::take;using Base::bits;using Base::transfer;using Base::wrap;using Base::left;using Base::at;using Base::extension;using Base::original;using Base::writes;
 Machine(const Read&read,Writes&output,Registers&registers)noexcept:Base{read,output,registers,nullptr}{}
 static I magnitude(I value)noexcept{return value<0?-value:value;}
 void unity(bool clearStatus)noexcept{r.b=0;r.x0=y(0x17);put(r.r[2],r.x0);put(r.r[4],0);if(clearStatus)put(at(3,-8),0);}
 void switchDelay()noexcept{
  r.r[0]=bits(take(3));r.b=I(take(3))*q;r.y1=take(3);r.y0=take(3);r.a=I(x(r.r[0]))*q;
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));r.r[4]=bits(take(3));r.r[5]=bits(take(3));
  if(r.b<0){
   r.b=I(r.y1)*q;put(r.r[0],r.y1);put(r.r[1],r.y0);
   if(r.b<0){put(r.r[0],transfer(r.a));put(r.r[1],transfer(r.a));put(at(3,-7),transfer(r.a));put(at(3,-6),transfer(r.a));}
   unity(true);return;
  }
  if(!r.b){
   r.a=wrap(r.a-I(r.y1)*q);r.b=I(x(0x5c4ca))*q;r.x0=y(0x20);left(r.b,r.x0);const bool change=magnitude(r.a)>magnitude(r.b);r.a=wrap(r.a+I(r.y1)*q);
   if(!change){put(r.r[0],transfer(r.a));put(r.r[1],transfer(r.a));put(at(3,-7),transfer(r.a));put(at(3,-6),transfer(r.a));unity(false);return;}
   put(r.r[0],r.y1);put(r.r[1],transfer(r.a));put(at(3,-7),r.y1);put(at(3,-6),transfer(r.a));r.b=I(y(0x16))*q;r.a=I(y(0x17))*q;put(r.r[4],transfer(r.b));put(at(3,-8),transfer(r.b));put(r.r[2],transfer(r.a));return;
  }
  r.a=wrap(r.a-I(r.y0)*q);r.b=I(x(0x5c4ca))*q;r.x0=y(0x20);left(r.b,r.x0);if(magnitude(r.a)>magnitude(r.b))r.a=0;r.a=wrap(r.a+I(r.y0)*q);
  put(r.r[0],r.y1);put(r.r[1],transfer(r.a));r.y0=transfer(r.a);put(at(3,-6),transfer(r.a));r.b=I(x(at(3,-8)))*q;r.a=I(x(0x5c4c9))*q;r.x0=y(0x20);left(r.a,r.x0);r.b=wrap(r.b+r.a);const bool completed=extension(r.b);r.a=I(y(0x17))*q;
  if(!completed){r.a=wrap(r.a-r.b);put(r.r[4],transfer(r.b));put(at(3,-8),transfer(r.b));put(r.r[2],transfer(r.a));return;}
  put(r.r[0],r.y0);put(r.r[1],r.y0);put(at(3,-7),r.y0);put(at(3,-6),r.y0);r.b=0;r.x0=y(0x17);put(r.r[4],r.x0);put(r.r[2],0);r.x0=-0x10000;put(at(3,-8),r.x0);
 }
 bool exponential()noexcept{
  if(status!=Status::applied)return false;
  const auto advance=[](unsigned address,int delta,unsigned modifier)noexcept{return dsp_lab::runtime::advanceDsp56300Address24(address,unsigned(delta<0?-delta:delta),modifier,delta<0?dsp_lab::runtime::AddressDirection::subtract:dsp_lab::runtime::AddressDirection::add);};
  const auto result=canonical_exponential::process(r,original,writes,advance);using S=canonical_filter::Status;if(result==S::applied)return true;
  status=result==S::missingWord?Status::missingWord:result==S::capacity?Status::capacity:result==S::invalidAddress?Status::invalidAddress:Status::invalidInput;return false;
 }
 void saturationControls()noexcept{
  r.r[0]=bits(take(3));r.r[2]=bits(take(3));r.r[5]=bits(take(3));r.x0=0x400000;r.a=I(x(r.r[0]))*q;
  r.a=wrap(r.a-I(r.x0)*q);r.x0=x(0x1fa8);r.a=wrap(r.a+I(r.x0)*q);if(r.a<0)r.a=0;
  r.x0=x(at(2,2));r.y1=transfer(r.a);r.a=wrap(r.a-I(r.x0)*q);r.x0=0x5a0000;r.a=wrap(r.a-I(r.x0)*q);r.x0=y(0x17);r.a=wrap(r.a+I(r.x0)*q);
  if(!exponential())return;store(Space::y,0x34,transfer(r.a));r.a=I(y(0x17))*q;r.a=wrap(r.a-I(r.y1)*q);
  if(!exponential())return;store(Space::y,0x35,transfer(r.a));r.x0=x(at(2,0));store(Space::y,0x37,r.x0);r.x0=x(at(2,1));store(Space::y,0x36,r.x0);
 }
};
}
// Current switch histories, thresholds, progress and coefficient/saturation
// cells are canonical inputs. The saturation body requires a real stack with
// room for its actual P143 JSR; the switch body performs no nested call.
// All full data/address registers and ordered stores publish atomically.
template<class Read,class Writes=Journal>Status process(Entry entry,unsigned mode,Registers&r,const Read&read,Writes&writes,const canonical_registers::ReturnStack*stack=nullptr)noexcept{
 if(entry!=Entry::switch5C4E2&&entry!=Entry::saturation5BD0E)return Status::invalidInput;
 if(mode>0xffffffu||(mode&0x326c00u)||(entry==Entry::saturation5BD0E&&(!stack||!stack->valid()||stack->size>=63)))return Status::invalidInput;
 auto next=r;auto pending=writes;detail::Machine<Read,Writes>visit{read,pending,next};if(!visit.valid())return visit.status;
 if(entry==Entry::switch5C4E2)visit.switchDelay();else visit.saturationControls();
 if(visit.status!=Status::applied)return visit.status;r=next;writes=pending;return Status::applied;
}
}
