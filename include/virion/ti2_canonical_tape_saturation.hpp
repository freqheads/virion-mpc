#pragma once
#include "ti2_canonical_tape_scalars.hpp"

namespace virion::ti2::canonical_tape_saturation {
using namespace canonical_tape_scalars;
enum class Entry:unsigned {controls5BD0E=0x5bd0e,shape5BD34=0x5bd34};

namespace detail {
template<class Read,class Writes>class Machine:public canonical_tape_scalars::detail::Machine<Read,Writes> {
 using Base=canonical_tape_scalars::detail::Machine<Read,Writes>;
 using Base::r;using Base::q;using Base::stack;
 using Base::x;using Base::y;using Base::put;using Base::store;
 using Base::at;using Base::step;using Base::take;using Base::takeY;using Base::give;
 using Base::bits;using Base::word;using Base::transfer;using Base::high;using Base::low;
 using Base::wrap;using Base::half;using Base::extension;using Base::left;using Base::right;

 static I scale(I value,unsigned amount)noexcept{return canonical_clock::detail::shift(value,amount);}
 static I phaseLeft(I value)noexcept{return classic_delay::high(value,bits(high(value))<<1);}
 void writeLong(I value)noexcept {
  const auto limited=std::clamp(value,-(I{1}<<47),(I{1}<<47)-1);
  put(r.r[2],high(limited));store(Space::y,r.r[2],low(limited));
 }
 void exponent()noexcept {
  // P143 shares the fixed table interpolation used by the typed saturation
  // controls. Preserve its full accumulator and volatile-register results.
  r.x1=0x555555;r.x0=transfer(r.a);r.b=I(0x2aaaab)*q;
  r.b=dsp_lab::runtime::detail::floorShiftI64<18>(wrap(r.b+2*I(r.x1)*r.x0));
  r.x1=0x20;r.x0=low(r.b);
  r.a=wrap(I(0x5ba8a)*q+2*I(r.x1)*bits(r.x0));
  r.r[6]=bits(transfer(r.a));r.a=half(phaseLeft(r.a));
  r.b=I(31-I(high(r.b)))*q;
  r.x0=takeY(6);r.x1=low(r.a);
  r.a=wrap(I(r.x0)*q-2*I(r.x1)*r.x0);
  r.x0=y(r.r[6]);r.a=wrap(r.a+2*I(r.x1)*r.x0);
  r.x1=transfer(r.b);right(r.a,r.x1);
 }
 bool prepass()noexcept {
  // P5BD77 saturates into the actual destination, then reads that buffer as
  // the shaper's source. Its independent writer-pair count is Y25.
  if(stack->size>60){status=Status::invalidInput;return false;}
  r.r[2]=r.r[1];r.n[0]=bits(y(0x25));
  if(status!=Status::applied)return false;
  if(r.n[0]<1||r.n[0]>256){status=Status::invalidInput;return false;}
  for(unsigned i=0;i<r.n[0]&&status==Status::applied;++i){
   r.a=scale(I(take(0))*q,7);r.b=scale(I(take(0))*q,7);
   give(1,transfer(r.a));give(1,transfer(r.b));
  }
  r.a=I(y(0x34))*q;right(r.a,7);
  r.r[0]=r.r[1]=r.r[2];r.x1=transfer(r.a);
  return status==Status::applied;
 }
 void shapePhase(I& value)noexcept {
  value=scale(2*I(r.x1)*r.x0,15);
 }
 void tableAddress(I& value)noexcept {
  r.y0=takeY(4);r.x0=transfer(value);
  const auto base=y(r.r[4]);step(4,-1);
  value=wrap(I(base)*q+2*I(r.y0)*r.x0);
 }
 void advancePipeline(unsigned interpolating,unsigned next,int scratchStep)noexcept {
  const auto priorPhase=r.a;
  shapePhase(r.a);writeLong(priorPhase);step(2,scratchStep);
  const auto pendingOutput=transfer(r.b);
  tableAddress(r.a);r.b=2*I(pendingOutput)*r.y1;
  r.x0=take(interpolating);r.y0=y(r.r[2]);step(2,-scratchStep);
  r.a=half(phaseLeft(r.a));give(1,transfer(r.b));r.b=I(r.x0)*q;
  r.r[next]=bits(x(r.r[2]));step(2,scratchStep);
  r.b=wrap(r.b-2*I(r.y0)*r.x0);r.x0=x(r.r[interpolating]);
  r.b=wrap(r.b+2*I(r.y0)*r.x0);r.x0=take(0);
 }
public:
 using Base::Machine;using Base::status;
 void controls()noexcept {
  if(stack->size>=63){status=Status::invalidInput;return;}
  r.r[0]=bits(take(3));r.r[2]=bits(take(3));r.r[5]=bits(take(3));
  const auto drive=x(r.r[0]);const auto offset=x(0x1fa8);
  r.a=std::max<I>(0,(I(drive)-0x400000+offset)*q);
  r.x0=x(at(2,2));r.y1=transfer(r.a);
  r.a=wrap(r.a-I(r.x0)*q-I(0x5a0000)*q);
  r.x0=y(0x17);r.a=wrap(r.a+I(r.x0)*q);
  exponent();store(Space::y,0x34,transfer(r.a));
  r.a=(I(y(0x17))-r.y1)*q;
  exponent();store(Space::y,0x35,transfer(r.a));
  r.x0=x(r.r[2]);store(Space::y,0x37,r.x0);
  r.x0=x(at(2,1));store(Space::y,0x36,r.x0);
 }
 void shape()noexcept {
  if(stack->size>61){status=Status::invalidInput;return;}
  r.r[0]=bits(take(3));r.n[0]=bits(y(0x27));r.r[1]=bits(take(3));r.n[1]=r.n[0];
  r.x1=y(0x34);step(0,word(r.n[0]));step(1,word(r.n[1]));
  r.a=scale(I(r.x1)*q,7);
  if(extension(r.a)&&!prepass())return;

  // The two-slot interpolation pipeline terminates with two prefetched
  // source words and with the actual X/Y long-word scratch still published.
  r.r[2]=0xe;r.r[4]=0x36;r.x0=take(0);
  shapePhase(r.a);tableAddress(r.a);r.x0=take(0);
  shapePhase(r.b);r.n[0]=bits(y(0x26));
  if(status!=Status::applied)return;
  if(r.n[0]<1||r.n[0]>255){status=Status::invalidInput;return;}
  tableAddress(r.b);r.y1=y(0x35);
  r.a=half(phaseLeft(r.a));
  writeLong(r.a);r.b=half(phaseLeft(r.b));
  r.r[5]=bits(x(r.r[2]));step(2,1);r.x0=take(0);
  shapePhase(r.a);writeLong(r.b);step(2,-1);
  tableAddress(r.a);
  r.x0=take(5);r.y0=y(r.r[2]);step(2,1);
  r.a=half(phaseLeft(r.a));r.b=I(r.x0)*q;
  r.r[6]=bits(x(r.r[2]));step(2,-1);
  r.b=wrap(r.b-2*I(r.y0)*r.x0);r.x0=x(r.r[5]);
  r.b=wrap(r.b+2*I(r.y0)*r.x0);r.x0=take(0);
  for(unsigned pair=0;pair<r.n[0]&&status==Status::applied;++pair){
   advancePipeline(6,5,1);advancePipeline(5,6,-1);
  }
  step(2,1);r.x0=transfer(r.b);
  r.b=2*I(r.x0)*r.y1;r.x0=take(6);r.y0=y(r.r[2]);
  r.a=I(r.x0)*q;r.r[5]=bits(take(3));
  r.a=wrap(r.a-2*I(r.y0)*r.x0);r.x0=x(r.r[6]);
  r.a=wrap(r.a+2*I(r.y0)*r.x0);give(1,transfer(r.b));
  r.x0=transfer(r.a);r.b=2*I(r.x0)*r.y1;give(1,transfer(r.b));
 }
};
} // namespace detail

// Actual saturation records, Y34..37 coefficients and geometry, full
// address/data results and ordered pending physical writes. Reject missing
// state, unsupported mode and stack capacity without partial publication.
template<class Read,class Writes=Journal>
Status process(Entry entry,unsigned mode,Registers& registers,const Read& read,Writes& writes,
               const canonical_registers::ReturnStack* stack)noexcept {
 if((entry!=Entry::controls5BD0E&&entry!=Entry::shape5BD34)||mode>0xffffffu||
    (mode&0x326c00u)||!stack||!stack->valid())return Status::invalidInput;
 auto next=registers;auto pending=writes;
 detail::Machine<Read,Writes> visit{read,pending,next,stack};
 if(!visit.valid())return visit.status;
 if(entry==Entry::controls5BD0E)visit.controls();else visit.shape();
 if(visit.status!=Status::applied)return visit.status;
 registers=next;writes=pending;return Status::applied;
}
} // namespace virion::ti2::canonical_tape_saturation
