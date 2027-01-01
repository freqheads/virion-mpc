#pragma once
#include "ti2_canonical_registers.hpp"
#include "ti2_program_context.hpp"
#include <dsp_lab/runtime_addressing.hpp>
#include <dsp_lab/runtime_division.hpp>

namespace virion::ti2::canonical_budget {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;
enum class Entry {interpolate1A8,ringMeter55267,ringAdvance55284,workLimit56268};
enum class Status {applied,invalidInput,missingWord,invalidAddress,unsupportedAddressing,capacity};
// Actual scheduler leaves. The ring meter consumes executing R7 and current
// firmware ring words; it never substitutes elapsed native CPU time.
template<class Read,class WriteJournal=Journal>
Status process(Entry entry,Registers& registers,const Read& read,WriteJournal& writes)noexcept {
 if(entry!=Entry::interpolate1A8&&entry!=Entry::ringMeter55267&&entry!=Entry::ringAdvance55284&&entry!=Entry::workLimit56268)return Status::invalidInput;
 for(unsigned i=0;i<8;++i)if(registers.r[i]>0xffffffu||registers.n[i]>0xffffffu||registers.m[i]>0xffffffu)return Status::invalidInput;
 if(!wave_cache::word(registers.x0)||!wave_cache::word(registers.x1)||!wave_cache::word(registers.y0)||!wave_cache::word(registers.y1)||registers.a<-(I(1)<<55)||registers.a>=(I(1)<<55)||registers.b<-(I(1)<<55)||registers.b>=(I(1)<<55))return Status::invalidInput;
 auto r=registers;auto pending=writes;Status status=Status::applied;constexpr I q=0x1000000;
 const auto wrap=[](I a){return dsp_lab::sign_extend(std::uint64_t(a)&0xffffffffffffffULL,56);};
 const auto bits=[](Word a){return unsigned(a)&0xffffffu;};
 const auto low=[](I a){return Word(dsp_lab::sign_extend(std::uint64_t(a)&0xffffffu,24));};
 const auto get=[&](Space area,unsigned at)->Word {
  if(status!=Status::applied)return 0;if(at>0xbffffu){status=Status::invalidAddress;return 0;}
  auto value=pending.latest(wave_cache::key(area,at));if(!value)value=read(area,at);
  if(!value||!wave_cache::word(*value)){status=Status::missingWord;return 0;}return *value;
 };
 const auto put=[&](Space area,unsigned at,Word value){if(status!=Status::applied)return;if(at>0xbffffu)status=Status::invalidAddress;else if(!pending.stage(wave_cache::key(area,at),value))status=Status::capacity;};
 if(entry==Entry::interpolate1A8){
  put(Space::y,0x4847a,Word(dsp_lab::sign_extend(r.r[4],24)));r.r[4]=bits(wave_cache::transfer(r.a));
  const auto hi=(std::uint64_t(r.a)>>24)&0xffffffu;
  r.a=wrap(I((std::uint64_t(r.a)&~(std::uint64_t(0xffffffu)<<24))|((hi<<1&0xffffffu)<<24)));
  r.a=dsp_lab::runtime::detail::floorShiftI64<1>(r.a);
  r.x0=get(Space::y,r.r[4]);
  const auto next=dsp_lab::runtime::advanceDsp56300Address24(r.r[4],1,r.m[4],dsp_lab::runtime::AddressDirection::add);
  if(!next)status=Status::unsupportedAddressing;else r.r[4]=*next;
  r.x1=low(r.a);r.a=I(r.x0)*q;
  r.a=wrap(r.a-2*I(r.x1)*r.x0);r.x0=get(Space::y,r.r[4]);
  r.a=wrap(r.a+2*I(r.x1)*r.x0);r.r[4]=bits(get(Space::y,0x4847a));
 }else if(entry==Entry::ringMeter55267){
  r.x0=get(Space::x,0x5524a);r.y0=0x20;r.b=wrap(2*I(r.y0)*r.x0);
  r.a=I(dsp_lab::sign_extend(r.r[7],24))*q;r.b=wrap(I(std::uint64_t(r.b)<<23));
  r.a=wrap(r.a-r.b);r.y1=0x800;r.b=I(get(Space::y,0x55247))*q;
  r.b=wrap(r.b+I(r.y1)*q);r.a=wrap(r.a-r.b);r.x1=0x2000;
  if(r.a<0)r.a=wrap(r.a+I(r.x1)*q);
  r.a=dsp_lab::runtime::detail::floorShiftI64<3>(r.a);
  const auto divided=dsp_lab::runtime::nonRestoringDivide56x24({std::uint64_t(r.a)&0xffffffffffffffULL,false,false,false},r.y1,12);
  if(!divided)return Status::invalidInput;r.a=wrap(I(divided->accumulator));
  r.a=wrap(I(std::uint64_t(r.a)<<11));r.x0=get(Space::x,0x55249);r.a=I(low(r.a))*q;r.a=wrap(I(std::uint64_t(r.a)<<3));
  if(r.a<I(r.x0)*q)r.a=I(r.x0)*q;r.b=-I(0x400000)*q;
  put(Space::x,0x55249,wave_cache::transfer(r.a));r.b=wrap(r.b+r.a);
 }else if(entry==Entry::ringAdvance55284){
  r.b=I(get(Space::y,0x55247))*q;r.y1=0x800;r.b=wrap(r.b+I(r.y1)*q);
  r.x0=0x4c000;const bool wrapped=r.b>=I(r.x0)*q;r.x0=0x2000;
  if(wrapped)r.b=wrap(r.b-I(r.x0)*q);r.x0=0;
  put(Space::x,0x55249,r.x0);put(Space::y,0x55247,wave_cache::transfer(r.b));
 }else{
  r.x0=wave_cache::transfer(r.a);r.y0=8;r.a=I(r.y0)*q;
  r.a=wrap(r.a-2*I(r.y0)*r.x0);r.x0=get(Space::y,0x16);
  r.a=I(dsp_lab::runtime::roundShiftEvenClampI64x2<24,24>({r.a,0})[0])*q;
  r.a=wrap(r.a+I(r.x0)*q);r.x1=2;if(r.a<I(r.x1)*q)r.a=I(r.x1)*q;
  put(Space::x,0x56267,wave_cache::transfer(r.a));
 }
 if(status!=Status::applied)return status;registers=r;writes=pending;return Status::applied;
}
} // namespace virion::ti2::canonical_budget
