#pragma once
#include "ti2_canonical_delay_construction.hpp"
#include "ti2_canonical_clock.hpp"
#include "ti2_classic_delay.hpp"
#include <dsp_lab/runtime_accumulator_flags.hpp>

namespace virion::ti2::canonical_tape_scalars {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
enum class Entry:unsigned {lookup5BA4C=0x5ba4c,exponential59234=0x59234,smooth5B78B=0x5b78b,integrator5B75E=0x5b75e,oscillator5B836=0x5b836,rate5C54E=0x5c54e,delaySwitch5C4E2=0x5c4e2,resonance5ABDA=0x5abda,biquad5BD=0x595bd};
namespace detail {
template<class Read,class Writes>class Machine:public canonical_retirement::detail::Visit<Read,Writes> {
 using Base=canonical_retirement::detail::Visit<Read,Writes>;
public:
 using Base::r;using Base::q;using Base::status;using Base::get;using Base::x;using Base::put;
 using Base::at;using Base::step;using Base::take;using Base::bits;using Base::word;using Base::transfer;using Base::store;
 const canonical_registers::ReturnStack* stack;
 Machine(const Read& read,Writes& writes,Registers& r,const canonical_registers::ReturnStack* actual)noexcept:Base{read,writes,r},stack(actual){}
 static I wrap(I v)noexcept{return canonical_clock::detail::wrap(v);}
 static std::uint64_t raw(I v)noexcept{return std::uint64_t(v)&0xffffffffffffffULL;}
 static Word low(I v)noexcept{return word(unsigned(std::uint64_t(v)));}
 static Word high(I v)noexcept{return canonical_clock::detail::high(v);}
 static I half(I v)noexcept{return canonical_clock::detail::half(v);}
 static bool extension(I v)noexcept{return v< -I(0x800000)*q||v>=I(0x800000)*q;}
 static I fraction(I v)noexcept{return half(classic_delay::high(v,bits(high(v))<<1));}
 Word y(unsigned at)noexcept{return get(Space::y,at);}
 Word takeY(unsigned index)noexcept{const auto v=y(r.r[index]);step(index,1);return v;}
 void left(I& value,Word count)noexcept{const auto out=dsp_lab::runtime::shiftLeftDsp56300AccumulatorVariable56(raw(value),bits(count));if(!out){status=Status::invalidInput;return;}value=dsp_lab::sign_extend(out->accumulator,56);}
 void right(I& value,Word count)noexcept{const auto out=dsp_lab::runtime::shiftRightDsp56300AccumulatorVariable56(raw(value),bits(count));if(!out){status=Status::invalidInput;return;}value=dsp_lab::sign_extend(*out,56);}
 void lookup()noexcept {
  r.r[0]=bits(take(3));r.r[6]=bits(take(3));r.x0=y(0x16);r.a=I(word(r.r[6]))*q;
  r.a=wrap(r.a+I(r.x0)*q);r.x1=x(r.r[0]);r.x0=y(r.r[6]);r.b=r.a;r.a=wrap(r.a+2*I(r.x1)*r.x0);if(r.a<r.b)r.a=r.b;
  r.r[6]=bits(transfer(r.a));r.a=fraction(r.a);r.r[1]=bits(take(3));r.r[5]=bits(take(3));
  r.x0=takeY(6);r.x1=low(r.a);r.a=I(r.x0)*q;r.a=wrap(r.a-2*I(r.x1)*r.x0);r.x0=y(r.r[6]);r.a=wrap(r.a+2*I(r.x1)*r.x0);put(r.r[1],transfer(r.a));
 }
 void exponential()noexcept {
  r.r[0]=bits(take(3));r.y1=0x555555;r.b=I(0x2aaaab)*q;r.x0=x(r.r[0]);r.b=wrap(r.b+2*I(r.x0)*r.y1);r.y0=y(0x43);
  r.b=wrap(r.b+2*I(r.y1)*r.y0);r.x1=0x20;r.x0=y(0x17);if(extension(r.b))r.b=I(r.x0)*q;
  r.b=dsp_lab::runtime::detail::floorShiftI64<19>(r.b);r.a=I(0x5ba8a)*q;r.x0=low(r.b);r.a=wrap(r.a+2*I(r.x1)*bits(r.x0));r.y0=15;
  r.r[6]=bits(transfer(r.a));r.a=fraction(r.a);r.b=I(high(r.b))*q;r.b=wrap(-r.b);r.r[0]=bits(take(3));r.b=wrap(r.b+I(r.y0)*q);r.r[5]=bits(take(3));
  r.x0=takeY(6);r.x1=low(r.a);r.a=I(r.x0)*q;r.a=wrap(r.a-2*I(r.x1)*r.x0);r.x0=y(r.r[6]);r.a=wrap(r.a+2*I(r.x1)*r.x0);r.y0=transfer(r.b);right(r.a,r.y0);put(r.r[0],transfer(r.a));
 }
 void smooth()noexcept {
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));r.a=I(take(3))*q;r.a=wrap(I((raw(r.a)&0xffffffff000000ULL)|bits(take(3))));r.r[5]=bits(take(3));
  r.x1=x(r.r[0]);r.x0=0x6487ed;r.b=2*I(r.x1)*r.x0;r.y0=y(0x20);r.b=canonical_clock::detail::shift(r.b,2);left(r.b,r.y0);r.b=dsp_lab::runtime::detail::floorShiftI64<2>(r.b);
  r.a=wrap(-r.a);r.x0=x(r.r[1]);if(extension(r.a))r.a=I(r.x0)*q;else r.a=wrap(-r.a);
  r.y1=transfer(r.b);r.x1=transfer(r.a);r.a=wrap(r.a-2*I(r.y1)*r.x1);r.a=wrap(r.a+2*I(r.x0)*r.y1);
  put(r.r[2],transfer(r.a));put(at(3,-3),transfer(r.a));put(at(3,-2),low(r.a));
 }
 void oscillator()noexcept {
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.x0=0x200;r.y1=x(r.r[0]);r.b=I(x(r.r[1]))*q;r.b=wrap(r.b+I(r.y1)*q);r.a=I(0x5f986)*q;r.y1=high(r.b);
  r.a=wrap(r.a+2*I(r.x0)*r.y1);r.r[1]=bits(take(3));r.r[2]=bits(take(3));r.r[6]=bits(transfer(r.a));r.a=fraction(r.a);r.b=I(r.y1)*q;r.b=canonical_clock::detail::shift(r.b,1);if(extension(r.b))r.b=wrap(-r.b);
  r.x0=takeY(6);r.x1=low(r.a);r.a=I(r.x0)*q;r.a=wrap(r.a-2*I(r.x1)*r.x0);r.x0=y(r.r[6]);r.a=wrap(r.a+2*I(r.x1)*r.x0);r.r[5]=bits(take(3));r.a=canonical_clock::detail::shift(r.a,2);
  r.a=wrap(-r.a);r.y0=x(r.r[1]);r.x0=high(r.b);const auto before=transfer(r.a);r.a=wrap(r.a+2*I(r.y0)*r.x0);r.x0=before;r.a=wrap(r.a-2*I(r.y0)*r.x0);r.a=half(r.a);put(r.r[2],transfer(r.a));
 }
 void rate()noexcept {
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));r.r[6]=bits(take(3));r.y1=x(r.r[0]);r.x0=x(r.r[1]);r.a=2*I(r.x0)*r.y1;r.x0=x(0x5ccaa);r.y0=x(r.r[2]);r.y1=transfer(r.a);r.a=2*I(r.x0)*r.y1;r.b=I(r.y0)*q;r.b=canonical_clock::detail::shift(r.b,8);
  r.r[1]=bits(take(3));r.r[2]=bits(take(3));r.y1=transfer(r.b);
  auto divided=dsp_lab::runtime::nonRestoringDivide56x24({raw(r.a),false,false,false},r.y1,24);if(!divided){status=Status::invalidInput;return;}r.a=dsp_lab::sign_extend(divided->accumulator,56);r.b=0;r.r[5]=bits(take(3));r.b=I(std::uint64_t(r.a)&0xffffffu);r.b=canonical_clock::detail::shift(r.b,23);r.x1=x(r.r[6]);
  const bool rescale=r.b>I(r.x1)*q;r.a=I(transfer(r.b))*q;if(rescale)r.b=I(r.x1)*q;put(r.r[2],r.y0);put(r.r[1],transfer(r.b));if(!rescale)return;
  r.a=dsp_lab::runtime::detail::floorShiftI64<8>(r.a);divided=dsp_lab::runtime::nonRestoringDivide56x24({raw(r.a),false,false,false},r.x1,12);if(!divided){status=Status::invalidInput;return;}r.a=dsp_lab::sign_extend(divided->accumulator,56);r.x0=low(r.a);r.a=2*I(r.y0)*r.x0;r.a=canonical_clock::detail::shift(r.a,20);put(r.r[2],transfer(r.a));
 }

 // P5C4E2 compares the current target to the active endpoint. Histories
 // live in the compiled record and output ports may alias them. Read the
 // progress word again after the delay stores, as the original does.
 void delaySwitch()noexcept {
  r.r[0]=bits(take(3));r.b=I(take(3))*q;r.y1=take(3);r.y0=take(3);
  r.a=I(x(r.r[0]))*q;
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));
  r.r[4]=bits(take(3));r.r[5]=bits(take(3));
  const auto currentTarget=[&]()noexcept {
   put(r.r[0],transfer(r.a));put(r.r[1],transfer(r.a));
   put(at(3,-7),transfer(r.a));put(at(3,-6),transfer(r.a));
  };
  const auto firstOnly=[&]()noexcept {
   r.b=0;r.x0=y(0x17);
   put(r.r[2],r.x0);put(r.r[4],0);
  };
  if(r.b<0){
   r.b=I(r.y1)*q;
   put(r.r[0],r.y1);put(r.r[1],r.y0);
   if(r.b<0)currentTarget();
   firstOnly();put(at(3,-8),0);
   return;
  }
  const bool crossfading=r.b>0;
  const auto endpoint=crossfading?r.y0:r.y1;
  r.a=wrap(r.a-I(endpoint)*q);r.b=I(x(0x5c4ca))*q;
  r.x0=y(0x20);left(r.b,r.x0);
  const bool different=std::abs(r.a)>std::abs(r.b);
  if(!crossfading){
   r.a=wrap(r.a+I(r.y1)*q);
   if(!different){currentTarget();firstOnly();return;}
   put(r.r[0],r.y1);put(r.r[1],transfer(r.a));
   put(at(3,-7),r.y1);put(at(3,-6),transfer(r.a));
   r.b=I(y(0x16))*q;r.a=I(y(0x17))*q;
   put(r.r[4],transfer(r.b));put(at(3,-8),transfer(r.b));put(r.r[2],transfer(r.a));
   return;
  }
  if(different)r.a=0;
  r.a=wrap(r.a+I(r.y0)*q);
  put(r.r[0],r.y1);r.y0=transfer(r.a);put(r.r[1],r.y0);
  put(at(3,-6),transfer(r.a));r.b=I(x(at(3,-8)))*q;
  r.a=I(x(0x5c4c9))*q;r.x0=y(0x20);left(r.a,r.x0);
  r.b=wrap(r.b+r.a);r.a=I(y(0x17))*q;
  if(!extension(r.b)){
   r.a=wrap(r.a-r.b);
   put(r.r[4],transfer(r.b));put(at(3,-8),transfer(r.b));put(r.r[2],transfer(r.a));
   return;
  }
  put(r.r[0],r.y0);put(r.r[1],r.y0);
  put(at(3,-7),r.y0);put(at(3,-6),r.y0);
  r.b=0;r.x0=y(0x17);
  put(r.r[4],r.x0);put(r.r[2],0);
  r.x0=-65536;put(at(3,-8),r.x0);
 }
 // P5ABDA reads three actual control addresses. Keep the limiting
 // interpolation transfer before applying unity and the fixed bias.
 void resonance()noexcept {
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));
  r.y1=x(r.r[0]);r.y0=x(r.r[1]);r.x1=x(r.r[2]);
  r.a=wrap((I(r.y1)-0x400000)*q-2*I(r.y1)*r.x1+2*I(r.x1)*0x400000);
  r.x0=0x5a75f;
  r.a=std::max<I>(0,dsp_lab::runtime::detail::floorShiftI64<16>(r.a))+I(r.x0)*q;
  r.r[6]=bits(transfer(r.a));r.a=fraction(r.a);
  r.r[0]=bits(take(3));r.r[5]=bits(take(3));
  const auto first=takeY(6);r.x1=low(r.a);r.x0=y(r.r[6]);
  r.a=dsp_lab::runtime::interpolateSigned24Accumulator(first,r.x0,r.x1);
  r.x0=transfer(r.a);r.a=2*I(r.y0)*r.x0;
  r.x0=0x4000;r.a=wrap(r.a+2*I(r.y0)*r.x0);
  put(r.r[0],transfer(r.a));
 }
 // P595BD with the direct continuation or Tape's P5960E numerator.
 // Keep the original coefficient writes, upper-row prefetch and complete
 // register state, including values the denominator-only API does not own.
 void biquad()noexcept {
  const auto rounded=[&](I value)noexcept {
   return I(dsp_lab::runtime::roundShiftEvenClampI64x2<24,32>({wrap(value),0})[0])*q;
  };
  r.r[0]=bits(take(3));r.r[1]=bits(take(3));r.r[2]=bits(take(3));
  r.x0=y(0x43);r.a=(I(x(r.r[0]))+r.x0)*q;r.b=I(x(r.r[1]))*q;
  r.x1=0x59990;
  r.a=dsp_lab::runtime::detail::floorShiftI64<16>(I(std::max(Word(0),transfer(r.a)))*q);
  r.a=wrap(r.a+I(r.x1)*q);
  r.x0=0x640000;r.x1=0x81;r.n[6]=0x80;
  r.b=dsp_lab::runtime::detail::floorShiftI64<18>(std::clamp<I>(r.b-I(0x100000)*q,0,I(r.x0)*q));
  r.x0=x(r.r[2]);r.y0=transfer(r.b);r.b=fraction(r.b);
  store(Space::y,0x34,r.x0);
  r.r[4]=bits(take(3));
  const auto row=r.y0;r.y0=low(r.b);
  r.b=wrap(canonical_clock::detail::shift(2*I(r.x1)*row,23)+r.a);
  r.x1=0xd1a;r.a=wrap(r.a+I(r.x1)*q);
  r.r[5]=bits(take(3));r.r[6]=bits(transfer(r.b));r.b=fraction(r.b);
  r.r[2]=bits(transfer(r.a));
  r.r[4]=(r.r[4]&0x400000u)?r.r[4]&~0x400000u:r.r[5];
  if(status!=Status::applied)return;
  if(r.r[4]!=r.r[5]&&r.r[4]!=0x5960e){status=Status::invalidInput;return;}

  r.x0=takeY(6);r.a=I(r.x0)*q;r.y1=low(r.b);
  r.a=wrap(r.a-2*I(r.x0)*r.y1);r.x0=y(r.r[6]);step(6,word(r.n[6]));
  r.a=rounded(r.a+2*I(r.x0)*r.y1);r.x0=takeY(6);
  r.b=I(r.x0)*q;r.b=wrap(r.b-2*I(r.x0)*r.y1);r.x0=y(r.r[6]);
  r.b=rounded(r.b+2*I(r.x0)*r.y1);r.x0=transfer(r.a);
  r.a=wrap(r.a-2*I(r.y0)*r.x0);r.x1=takeY(2);
  r.x0=transfer(r.b);r.b=I(r.x1)*q;
  r.b=wrap(r.b-2*I(r.y1)*r.x1);r.x1=y(r.r[2]);
  r.b=rounded(r.b+2*I(r.y1)*r.x1);
  r.a=rounded(r.a+2*I(r.y0)*r.x0);r.y0=0x400000;
  r.x0=transfer(r.b);r.x1=transfer(r.a);
  r.a=rounded(2*I(r.y0)*r.x0-2*I(r.x1)*r.x0);
  store(Space::y,0x3c,r.x1);r.y1=y(0x34);
  store(Space::y,0x3b,transfer(r.a));
  if(r.r[4]==r.r[5])return;
  r.a=2*I(r.y1)*r.y0;r.x0=y(0x3c);
  r.a=half(canonical_clock::detail::shift(wrap(r.a+2*I(r.x0)*r.y1),9));
  r.b=0;const auto numerator=transfer(r.a);r.a=wrap(-r.a);
  store(Space::y,0x38,numerator);store(Space::y,0x39,0);store(Space::y,0x3a,transfer(r.a));
 }
 void integrator()noexcept {
  r.r[0]=bits(take(3));r.r[2]=bits(take(3));r.b=I(take(3))*q;r.a=I(take(3))*q;
  if(!r.b){
   if(!stack||stack->size>=63){status=Status::invalidInput;return;}
   r.a=I(y(0x4a))*q;r.b=I(y(0x4b))*q;r.a=wrap(r.a+r.b);r.b=wrap(r.a+half(r.b));r.x0=0x10000;
   store(Space::y,0x4a,high(r.a));store(Space::y,0x4b,high(r.b));put(at(3,-2),r.x0);
  }
  r.b=I(x(r.r[0]))*q;r.y0=y(0x20);left(r.b,r.y0);r.b=dsp_lab::runtime::detail::floorShiftI64<2>(r.b);r.a=wrap(r.a+r.b);r.r[5]=bits(take(3));put(r.r[2],high(r.a));put(at(3,-2),high(r.a));
 }
};
}
// Concrete threaded Tape scalar ABIs. Inputs are the actual descriptor words,
// current X/Y coefficient tables, rate/shift cells and retained histories.
// The integrator consumes real Y4A/Y4B only on first use, and requires capacity
// for its actual nested BSEQ. Ordered writes and full data/address registers
// publish atomically. No host coefficient/time conversion or seed is supplied.
// Arithmetic mode is a width24 projection; condition flags remain caller-owned.
template<class Read,class Writes=Journal>Status process(Entry entry,unsigned mode,Registers& registers,const Read& read,Writes& writes,const canonical_registers::ReturnStack* actualStack=nullptr)noexcept {
 if(entry!=Entry::lookup5BA4C&&entry!=Entry::exponential59234&&entry!=Entry::smooth5B78B&&entry!=Entry::integrator5B75E&&entry!=Entry::oscillator5B836&&entry!=Entry::rate5C54E&&entry!=Entry::delaySwitch5C4E2&&entry!=Entry::resonance5ABDA&&entry!=Entry::biquad5BD)return Status::invalidInput;
 if(mode>0xffffffu||(mode&0x326c00u)||(actualStack&&!actualStack->valid()))return Status::invalidInput;
 auto next=registers;auto pending=writes;detail::Machine<Read,Writes> v{read,pending,next,actualStack};if(!v.valid())return v.status;
 switch(entry){case Entry::lookup5BA4C:v.lookup();break;case Entry::exponential59234:v.exponential();break;case Entry::smooth5B78B:v.smooth();break;case Entry::integrator5B75E:v.integrator();break;case Entry::oscillator5B836:v.oscillator();break;case Entry::rate5C54E:v.rate();break;case Entry::delaySwitch5C4E2:v.delaySwitch();break;case Entry::resonance5ABDA:v.resonance();break;case Entry::biquad5BD:v.biquad();break;}
 if(v.status!=Status::applied)return v.status;registers=next;writes=pending;return Status::applied;
}
}
