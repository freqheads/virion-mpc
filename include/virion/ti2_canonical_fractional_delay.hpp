#pragma once
#include "ti2_canonical_delay_construction.hpp"
#include "ti2_classic_delay.hpp"

namespace virion::ti2::canonical_fractional_delay {
using namespace canonical_delay_construction;
namespace detail {
template<class Read,class Writes>class Machine:public canonical_retirement::detail::Visit<Read,Writes> {
 using Base=canonical_retirement::detail::Visit<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::get;using Base::x;
 using Base::put;using Base::store;using Base::at;using Base::take;using Base::give;
 using Base::step;using Base::bits;using Base::word;using Base::transfer;
 Machine(const Read& read,Writes& writes,Registers& registers)noexcept:Base{read,writes,registers}{}
 static I wrap(I v)noexcept{return dsp_lab::sign_extend(std::uint64_t(v)&0xffffffffffffffULL,56);}
 static I half(I v)noexcept{return dsp_lab::runtime::detail::floorShiftI64<1>(v);}
 static Word high(I v)noexcept{return word(unsigned(std::uint64_t(v)>>24));}
 static Word low(I v)noexcept{return word(unsigned(std::uint64_t(v)));}
 static I left(I v)noexcept{return wrap(v*2);}
 static I logical(I v,bool right=false)noexcept{return classic_delay::high(v,right?bits(high(v))>>1:bits(high(v))<<1);}
 static I round(I v)noexcept{return I(dsp_lab::runtime::roundShiftEvenClampI64x2<24,32>({wrap(v),0})[0])*q;}
 Word y(unsigned address)noexcept{return get(Space::y,address);}
 void sy(unsigned address,Word v)noexcept{store(Space::y,address,v);}
 void fraction(int delta)noexcept{sy(r.r[2],low(r.b));step(2,delta);}
 bool pairs()noexcept{if(status!=Status::applied)return false;if(r.n[2]>255){status=Status::invalidInput;return false;}return true;}
 void run()noexcept {
  r.r[4]=bits(take(3));r.r[0]=bits(take(3));r.b=I(x(r.r[3]))*q;r.a=I(x(0x1f48))*q;
  r.b=dsp_lab::runtime::detail::floorShiftI64<7>(r.b)+I(0x89d)*q;
  r.a=std::max(r.a,r.b);r.n[2]=bits(y(0x27));r.b=I(x(r.r[4]))*q;put(0x1f48,transfer(r.a));
  if(status!=Status::applied)return;if(!r.b){empty();return;}
  r.b=I(x(r.r[3]))*q;r.a=I(x(r.r[0]))*q;if(!r.b)r.b=r.a;
  r.r[4]=bits(x(r.r[4]));const auto current=transfer(r.a);r.a=wrap(r.a-r.b);give(3,current);
  r.x0=0x3f8000;r.n[4]=4;
  if(r.b>=I(r.x0)*q){
   r.y0=transfer(r.a);r.a=I(x(at(4,int(r.n[4]))))*q;r.x0=0x3f0000;
   if(r.a){r.b=wrap(r.b-I(r.x0)*q);step(4,int(r.n[4]));r.a=I(r.y0)*q;}
  }
  r.y1=transfer(r.b);if(status!=Status::applied)return;
  if(r.a)varying();else constant();
 }
 void empty()noexcept {
  r.x0=x(r.r[0]);give(3,r.x0);r.r[2]=bits(take(3));step(3,1);r.r[5]=bits(take(3));
  r.a=0;r.y0=y(0x22);step(2,word(r.n[2]));
  if(status!=Status::applied)return;if(r.y0<1||r.y0>512){status=Status::invalidInput;return;}
  for(int i=0;i<r.y0&&status==Status::applied;++i)give(2,0);
 }
 void constant()noexcept {
  r.r[6]=bits(x(at(4,0)));r.m[6]=bits(x(at(4,1)));r.b=I(x(at(4,3)))*q;
  r.b=wrap(r.b-2*I(r.y1)*65536);if(r.b<0)r.b=0;r.r[0]=bits(take(3));
  r.n[6]=bits(transfer(r.b));r.b=half(logical(r.b));r.n[0]=bits(y(0x27));r.n[2]=bits(y(0x26));r.y1=low(r.b);
  step(6,word(r.n[6]));r.x1=take(6);r.a=I(r.x1)*q;r.x0=take(6);
  r.a=wrap(r.a+2*I(r.x0)*r.y1);r.y0=x(r.r[3]);r.a=round(r.a-2*I(r.y1)*r.y0);step(0,word(r.n[0]));
  if(!pairs())return;
  for(unsigned i=0;i<r.n[2]&&status==Status::applied;++i){
   r.b=I(r.x0)*q;r.x1=take(6);r.b=wrap(r.b+2*I(r.y1)*r.x1);r.y0=transfer(r.a);r.b=round(r.b-2*I(r.y1)*r.y0);give(0,transfer(r.a));
   r.a=I(r.x1)*q;r.x0=take(6);r.a=wrap(r.a+2*I(r.x0)*r.y1);r.y0=transfer(r.b);r.a=round(r.a-2*I(r.y1)*r.y0);give(0,transfer(r.b));
  }
  r.b=I(r.x0)*q;r.x1=take(6);r.b=wrap(r.b+2*I(r.y1)*r.x1);r.y0=transfer(r.a);r.b=round(r.b-2*I(r.y1)*r.y0);give(0,transfer(r.a));
  give(3,transfer(r.b));r.r[5]=bits(take(3));give(0,transfer(r.b));r.m[6]=r.m[0];
 }
 void varying()noexcept {
  r.r[1]=0xe;r.b=I(0x400000)*q;r.y0=y(0x21);r.b=left(r.b);
  for(unsigned i=0;i<(bits(r.y0)&63u);++i)r.b=half(r.b);
  r.r[0]=bits(take(3));put(r.r[1],transfer(r.b));r.r[5]=bits(x(at(4,0)));r.m[5]=bits(x(at(4,1)));r.b=I(x(at(4,3)))*q;r.m[6]=r.m[5];
  r.b=wrap(r.b-2*I(r.y1)*65536);if(r.b<0)r.a=r.b=0;
  r.x1=transfer(r.a);r.x0=x(r.r[1]);r.b=wrap(r.b-2*I(r.x1)*r.x0);r.n[0]=bits(y(0x27));r.r[2]=0x34;
  r.n[5]=bits(transfer(r.b));r.b=half(logical(r.b));r.r[6]=r.r[5];step(0,word(r.n[0]));
  fraction(1);r.b=logical(left(r.b),true);r.b=wrap(r.b-2*I(r.x1)*r.x0);r.n[2]=bits(y(0x26));step(6,1);
  r.n[6]=bits(transfer(r.b));r.b=half(logical(r.b));step(5,word(r.n[5]));r.y0=x(r.r[3]);
  fraction(-1);r.b=logical(left(r.b),true);r.a=I(take(5))*q;
  r.b=wrap(r.b-2*I(r.x1)*r.x0);r.x0=take(5);r.y1=y(r.r[2]);r.a=wrap(r.a+2*I(r.x0)*r.y1);step(5,-word(r.n[5]));
  if(!pairs())return;
  for(unsigned i=0;i<r.n[2]&&status==Status::applied;++i){
   r.n[5]=bits(transfer(r.b));r.b=half(logical(r.b));step(6,word(r.n[6]));
   r.a=round(r.a-2*I(r.y1)*r.y0);r.x0=x(r.r[1]);fraction(1);r.b=logical(left(r.b),true);
   r.y0=transfer(r.a);r.a=I(take(6))*q;r.b=wrap(r.b-2*I(r.x1)*r.x0);r.x0=take(6);r.y1=y(r.r[2]);r.a=wrap(r.a+2*I(r.x0)*r.y1);step(6,-word(r.n[6]));give(0,r.y0);
   r.n[6]=bits(transfer(r.b));r.b=half(logical(r.b));step(5,word(r.n[5]));
   r.a=round(r.a-2*I(r.y1)*r.y0);r.x0=x(r.r[1]);fraction(-1);r.b=logical(left(r.b),true);
   r.y0=transfer(r.a);r.a=I(take(5))*q;r.b=wrap(r.b-2*I(r.x1)*r.x0);r.x0=take(5);r.y1=y(r.r[2]);r.a=wrap(r.a+2*I(r.x0)*r.y1);step(5,-word(r.n[5]));give(0,r.y0);
  }
  r.a=round(r.a-2*I(r.y1)*r.y0);step(2,1);step(6,word(r.n[6]));
  r.y0=transfer(r.a);r.a=I(take(6))*q;r.y1=y(r.r[2]);r.x0=take(6);r.a=wrap(r.a+2*I(r.x0)*r.y1);give(0,r.y0);
  r.a=round(r.a-2*I(r.y1)*r.y0);give(3,transfer(r.a));r.r[5]=bits(take(3));r.m[5]=r.m[6]=r.m[0];give(0,transfer(r.a));
 }
};
}
// Native P5C1D3, including physical descriptor aliases, previous delay/output
// words, prefetched neighbors and real Y34/35/X0E scratch. Outputs and complete
// data/address state publish atomically; no processing allocation or firmware.
template<class Read,class Writes=Journal>
Status process(unsigned actualArithmeticModeWord,Registers& registers,const Read& read,Writes& writes)noexcept {
 if(actualArithmeticModeWord>0xffffffu||(actualArithmeticModeWord&0x326c00u))return Status::invalidInput;
 auto next=registers;auto pending=writes;detail::Machine<Read,Writes> visit{read,pending,next};
 if(!visit.valid())return visit.status;visit.run();if(visit.status!=Status::applied)return visit.status;
 registers=next;writes=pending;return Status::applied;
}
}
