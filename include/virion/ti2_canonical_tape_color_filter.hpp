#pragma once
#include "ti2_canonical_tape_scalars.hpp"
#include "ti2_canonical_classic_filter.hpp"
namespace virion::ti2::canonical_tape_color_filter {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
namespace detail {
template<class Read,class Advance,class Writes>struct Machine:canonical_filter::detail::ClassicVisit<Read,Advance,Writes>{
 using Base=canonical_filter::detail::ClassicVisit<Read,Advance,Writes>;
 using Base::q;using Base::status;using Base::scaled;using Base::get;using Base::put;using Base::post;using Base::move;using Base::word;using Base::rounded;using Base::output;
 Machine(const Read&r,const Advance&a,Writes&w,Registers&state)noexcept:Base{r,a,w,state}{}
 static unsigned bits(Word v)noexcept{return unsigned(v)&0xffffffu;}
 void run()noexcept{
  q.r[1]=bits(post(Space::x,3,1));q.r[2]=bits(post(Space::x,3,1));q.n[1]=bits(get(Space::y,0x27));q.r[6]=0x3a;q.m[6]=4;q.n[6]=2;q.n[3]=4;scaled=true;q.n[2]=q.n[1];q.n[0]=bits(get(Space::y,0x26));
  if(status!=canonical_filter::Status::applied)return;if(!q.n[0]||q.n[0]>255){status=canonical_filter::Status::invalidCount;return;}
  q.x0=post(Space::x,3,1);q.y0=post(Space::y,6,-1);q.a=2*I(q.y0)*q.x0;q.x0=post(Space::x,3,1);
  q.b=2*I(q.y0)*q.x0;q.x1=post(Space::x,1,int(dsp_lab::sign_extend(std::uint64_t(q.n[1]),24)));q.y0=post(Space::y,6,-1);
  q.a+=2*I(q.y0)*q.x0;q.x0=post(Space::x,1,1);q.b+=2*I(q.y0)*q.x0;q.x1=post(Space::x,2,int(dsp_lab::sign_extend(std::uint64_t(q.n[2]),24)));q.y0=post(Space::y,6,-1);
  q.a+=2*I(q.y0)*q.x0;q.x0=post(Space::x,1,-1);q.b+=2*I(q.y0)*q.x0;q.x0=post(Space::x,3,1);q.y0=post(Space::y,6,-1);
  q.a+=2*I(q.y0)*q.x0;q.x1=get(Space::x,q.r[3]);q.y0=post(Space::y,6,1);q.a=rounded(q.a+2*I(q.x1)*q.y0);q.y0=post(Space::y,6,-1);
  for(unsigned i=0;i<q.n[0]&&status==canonical_filter::Status::applied;++i){
   const auto a=word(q.a);q.b+=2*I(q.x1)*q.y0;q.x1=a;q.y0=post(Space::y,6,-1);
   q.b=rounded(q.b+2*I(q.x1)*q.y0);q.x0=post(Space::x,1,1);q.y0=post(Space::y,6,int(q.n[6]));
   const auto oldA=word(q.a);q.a=2*I(q.y0)*q.x0;if(!put(Space::x,q.r[2],oldA)||!move(2,1))return;q.y0=post(Space::y,6,-1);
   const auto b=word(q.b);q.a+=2*I(q.x1)*q.y0;q.x1=b;q.y0=post(Space::y,6,-1);q.a+=2*I(q.x1)*q.y0;q.x0=post(Space::x,1,1);q.y0=post(Space::y,6,-1);
   const auto oldB=word(q.b);q.b=2*I(q.y0)*q.x0;if(!put(Space::x,q.r[2],oldB)||!move(2,1))return;q.y0=post(Space::y,6,-1);
   q.a+=2*I(q.y0)*q.x0;q.x0=post(Space::x,1,1);q.b+=2*I(q.y0)*q.x0;q.y0=post(Space::y,6,-1);q.a=rounded(q.a+2*I(q.y0)*q.x0);q.x0=post(Space::x,1,-1);q.b+=2*I(q.y0)*q.x0;q.y0=post(Space::y,6,-1);
  }
  const auto a=word(q.a);q.b+=2*I(q.x1)*q.y0;q.x1=a;q.y0=get(Space::y,q.r[6]);q.b=rounded(q.b+2*I(q.x1)*q.y0);q.y0=post(Space::x,1,1);
  if(!output(Space::x,2,q.a,1)||!output(Space::x,3,q.b,-1)||!put(Space::x,q.r[3],q.x1)||!move(3,-1))return;
  q.x0=get(Space::x,q.r[1]);if(!output(Space::x,2,q.b,1)||!put(Space::x,q.r[3],q.x0)||!move(3,-1)||!put(Space::x,q.r[3],q.y0)||!move(3,int(q.n[3])))return;
  q.r[5]=bits(post(Space::x,3,1));q.m[6]=q.m[0];scaled=false;
 }
};
}
// P596A1: actual paired biquad schedule with signed prefix, retained descriptor
// history, current Y38..3C, physical coefficient cycle and original scaled
// transfers/rounding from the maintained ClassicVisit. Requires a real stack
// with a two-word DO frame and Y26 in1..255. State and stores publish atomically.
template<class Read,class Writes=Journal>Status process(unsigned mode,Registers&r,const Read&read,Writes&writes,const canonical_registers::ReturnStack*stack=nullptr)noexcept{
 if(mode>0xffffffu||(mode&0x326c00u)||!stack||!stack->valid()||stack->size>61)return Status::invalidInput;
 auto next=r;auto pending=writes;canonical_retirement::detail::Visit<Read,Writes>checked{read,pending,next};if(!checked.valid())return checked.status;
 const auto advance=[](unsigned at,int delta,unsigned m)noexcept{return dsp_lab::runtime::advanceDsp56300Address24(at,unsigned(delta<0?-delta:delta),m,delta<0?dsp_lab::runtime::AddressDirection::subtract:dsp_lab::runtime::AddressDirection::add);};
 detail::Machine<Read,decltype(advance),Writes>v{read,advance,pending,next};v.run();using S=canonical_filter::Status;
 if(v.status!=S::applied)return v.status==S::missingWord?Status::missingWord:v.status==S::capacity?Status::capacity:v.status==S::invalidAddress?Status::invalidAddress:Status::invalidInput;
 r=next;writes=pending;return Status::applied;
}
}
