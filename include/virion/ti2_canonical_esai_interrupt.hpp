#pragma once
#include "ti2_canonical_esai_interface.hpp"
#include "ti2_canonical_clock.hpp"
#include "ti2_canonical_dax.hpp"

namespace virion::ti2::canonical_esai_interrupt {
using Registers=canonical_registers::State;using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
namespace interface=canonical_esai_interface;
enum class Status {applied,invalidInput,masked,unknownCode,unsupportedSource,unsupportedMode,missingWord,address,capacity,budget,unknownDAX,unknownStack};
enum class Kind {xData,xException,xSync,yReceiveFast,yReceiveException,yTransmitFast,yTransmitException,yFrameMaster,yFrameSlave};
struct Admission {
 unsigned vector=0,savedStatus=0,callerPC=0;bool prepared=false,ordinary=false,prevented=false,knownFixedBodies=false,clockEnabled=false;std::uint64_t instructions=0;
};
struct Result {
 Status status=Status::invalidInput;Kind kind=Kind::xSync;std::uint64_t instructions=0,cycles=0;
 bool fast=false,returnedRTI=false,prevented=false,ordinaryInsideSamePreludeRequired=false;
 unsigned returnedStatus=0,returnedPC=0;
};
namespace detail {
inline std::optional<Kind> identify(unsigned vector,Word first,std::optional<Word>second)noexcept {
 const auto a=unsigned(first)&0xffffffu;const auto b=second?unsigned(*second)&0xffffffu:0xffffffffu;
 switch(vector){
 case 0x38:if(a==0x0d0d5e)return Kind::xData;break;
 case 0x3c:if(a==0x0bf080&&b==0x52019)return Kind::xException;break;
 case 0x3e:if(a==0x0bf080&&b==0x52012)return Kind::xSync;break;
 case 0x70:if(a==0x071fc8&&b==0x071fc9)return Kind::yReceiveFast;break;
 case 0x74:if(a==0x0bf080&&b==0x5201b)return Kind::yReceiveException;break;
 case 0x78:if(a==0x079fc0&&b==0x079fc1)return Kind::yTransmitFast;break;
 case 0x7c:if(a==0x0bf080&&b==0x52026)return Kind::yTransmitException;break;
 case 0x7e:if(a==0x0d0d1f)return Kind::yFrameMaster;if(a==0x0d0d3f)return Kind::yFrameSlave;break;
 default:break;
 }
 return {};
}
template<class ReadP>
Status readVector(unsigned vector,const ReadP& readP,Kind& kind)noexcept {
 const auto first=readP(vector);
 if(!first||!wave_cache::word(*first))return Status::missingWord;
 std::optional<Word> second;
 if(vector!=0x38&&vector!=0x7e){
  second=readP(vector+1);
  if(!second||!wave_cache::word(*second))return Status::missingWord;
 }
 const auto decoded=identify(vector,*first,second);
 if(!decoded)return Status::unknownCode;
 kind=*decoded;
 return Status::applied;
}
inline std::optional<unsigned> frameEnd(unsigned head,unsigned increment,unsigned modifier)noexcept {
 const auto displacement=dsp_lab::sign_extend(increment,24);
 return dsp_lab::runtime::advanceDsp56300Address24(head,displacement<0?-displacement:displacement,
     modifier,displacement<0?dsp_lab::runtime::AddressDirection::subtract:dsp_lab::runtime::AddressDirection::add);
}
inline Result trace(Kind kind)noexcept {
 Result result;result.status=Status::applied;result.kind=kind;result.prevented=true;
 switch(kind){case Kind::xData:result.instructions=19;result.cycles=32;break;case Kind::xException:result.instructions=34;result.cycles=58;break;case Kind::xSync:result.instructions=6;result.cycles=16;break;case Kind::yReceiveFast:case Kind::yTransmitFast:result.instructions=2;result.cycles=4;result.fast=result.ordinaryInsideSamePreludeRequired=true;break;case Kind::yReceiveException:result.instructions=10;result.cycles=19;break;case Kind::yTransmitException:result.instructions=11;result.cycles=20;break;case Kind::yFrameMaster:result.instructions=32;result.cycles=52;break;case Kind::yFrameSlave:result.instructions=31;result.cycles=51;break;}
 result.returnedRTI=!result.fast;return result;
}
template<class Read,class Writes>class Machine {
 const Read&original_;Writes&writes_;Registers&r_;interface::Interface&x_;interface::Interface&y_;canonical_dax::Transmitter&dax_;std::uint64_t epoch_=0;
 static constexpr I q=0x1000000;
 static unsigned bits(Word value)noexcept{return unsigned(value)&0xffffffu;}
 static Word raw(std::uint64_t value)noexcept{return Word(dsp_lab::sign_extend(value&0xffffffu,24));}
 Word memory(Space area,unsigned at)noexcept{if(status!=Status::applied)return 0;if(at>=canonical_bus::peripheralBegin){status=Status::address;return 0;}const auto key=canonical_bus::key(area,at);if(!key){status=Status::address;return 0;}auto value=writes_.latest(*key);if(!value)value=original_(area,at);if(!value||!wave_cache::word(*value)){status=Status::missingWord;return 0;}return *value;}
 void store(Space area,unsigned at,Word value,bool explicitIO=false)noexcept{if(status!=Status::applied)return;if(at>=canonical_bus::peripheralBegin&&!explicitIO){status=Status::address;return;}const auto key=canonical_bus::key(area,at);if(!key){status=Status::address;return;}if(!writes_.stage(*key,value))status=Status::capacity;}
 unsigned address(int offset)noexcept{const auto at=dsp_lab::runtime::advanceDsp56300Address24(r_.r[7],offset<0?-offset:offset,r_.m[7],offset<0?dsp_lab::runtime::AddressDirection::subtract:dsp_lab::runtime::AddressDirection::add);if(!at){status=Status::address;return 0;}return *at;}
 void step(int amount)noexcept{const auto at=address(amount);if(status==Status::applied)r_.r[7]=at;}
 Word receive(bool secondary,unsigned index)noexcept{if(status!=Status::applied)return 0;const auto value=(secondary?y_:x_).readRX(index);if(!value){status=Status::invalidInput;return 0;}return *value;}
 void transmit(bool secondary,unsigned index,Word value)noexcept{if(status!=Status::applied)return;if((secondary?y_:x_).writeTX(index,value)!=interface::Status::applied){status=Status::invalidInput;return;}store(secondary?Space::y:Space::x,(secondary?0xffff80u:0xffffa0u)+index,value,true);}
 void dax(Word value,unsigned offset)noexcept{if(status!=Status::applied)return;if(offset>std::uint64_t(-1)-epoch_){status=Status::invalidInput;return;}if(dax_.write(0xffffd2,value,epoch_+offset)!=canonical_dax::Status::applied){status=Status::unknownDAX;return;}store(Space::x,0xffffd2,value,true);}
 void giveY(Word value)noexcept{store(Space::y,r_.r[7],value);step(1);}
 Word takeY(bool advance=true)noexcept{const auto value=memory(Space::y,r_.r[7]);if(advance)step(1);return value;}
 void saveAudio()noexcept{store(Space::x,0x18,r_.x0);store(Space::x,0x19,Word(dsp_lab::sign_extend((std::uint64_t(r_.a)>>48)&255u,8)));store(Space::x,0x1a,raw(std::uint64_t(r_.a)>>24));store(Space::x,0x1b,raw(std::uint64_t(r_.a)));store(Space::x,0x1c,r_.y0);}
 void restoreAudio()noexcept{r_.x0=memory(Space::x,0x18);const auto hi=memory(Space::x,0x19),mid=memory(Space::x,0x1a),low=memory(Space::x,0x1b);r_.a=dsp_lab::sign_extend((std::uint64_t(unsigned(hi)&255u)<<48)|(std::uint64_t(bits(mid))<<24)|bits(low),56);r_.y0=memory(Space::x,0x1c);}
 void audio(bool slave,unsigned daxOffset=14)noexcept {
  r_.r[7]=bits(memory(Space::x,0x17));saveAudio();
  r_.x0=memory(Space::y,address(slave?15:12));r_.a=I(memory(Space::y,address(slave?3:6)))*q;
  r_.a=canonical_clock::detail::wrap(r_.a+I(r_.x0)*q);r_.y0=memory(Space::y,slave?0x520cb:0x520b8);
  r_.x0=memory(Space::y,address(slave?6:3));r_.a=canonical_clock::detail::wrap(r_.a+2*I(r_.y0)*r_.x0);
  r_.x0=memory(Space::y,address(13));transmit(false,slave?4:2,wave_cache::transfer(r_.a));if(!slave)dax(wave_cache::transfer(r_.a),daxOffset);
  r_.a=I(memory(Space::y,address(7)))*q;r_.a=canonical_clock::detail::wrap(r_.a+I(r_.x0)*q);r_.x0=memory(Space::y,address(14));transmit(false,slave?2:3,wave_cache::transfer(r_.a));
  r_.a=I(memory(Space::y,address(2)))*q;r_.a=canonical_clock::detail::wrap(r_.a+I(r_.x0)*q);r_.x0=receive(false,0);transmit(false,slave?3:4,wave_cache::transfer(r_.a));
  store(Space::y,address(slave?25:32),r_.x0);
  if(status!=Status::applied)return;
  const auto returned=frameEnd(r_.r[7],r_.n[7],r_.m[7]);
  if(!returned){status=Status::address;return;}
  r_.r[7]=*returned;store(Space::x,0x17,raw(r_.r[7]));restoreAudio();
 }
public:
 Status status=Status::applied;
 Machine(const Read&read,Writes&w,Registers&r,interface::Interface&x,interface::Interface&y,canonical_dax::Transmitter&dax,std::uint64_t actualInstructions=0):original_(read),writes_(w),r_(r),x_(x),y_(y),dax_(dax),epoch_(actualInstructions){}
 void execute(Kind kind,bool actualClockEnabled)noexcept {
  switch(kind){
  case Kind::yReceiveFast:giveY(receive(true,0));giveY(receive(true,1));return;
  case Kind::yTransmitFast:transmit(true,0,takeY());transmit(true,1,takeY());return;
  case Kind::yReceiveException:
   store(Space::x,0x18,r_.x0);r_.x0=y_.snapshot().status;r_.x0=receive(true,0);r_.x0=receive(true,1);r_.x0=0;giveY(r_.x0);giveY(r_.x0);r_.x0=memory(Space::x,0x18);return;
  case Kind::yTransmitException:
   store(Space::x,0x18,r_.x0);r_.x0=y_.snapshot().status;r_.x0=0;transmit(true,0,r_.x0);transmit(true,1,r_.x0);step(1);step(1);r_.x0=memory(Space::x,0x18);return;
  case Kind::xSync:{
   r_.r[7]=0x4a000;store(Space::x,0x17,raw(r_.r[7]));const auto value=raw(bits(x_.snapshot().tcr)&0x7fffffu);const auto result=x_.writeTCR(value,actualClockEnabled,{},{});if(result.status!=interface::Status::applied||result.effects.transmitFramePublished||result.effects.requestCount||result.effects.clockRestart){status=Status::invalidInput;return;}store(Space::x,0xffffb5,value,true);return;
  }
  case Kind::xException:{const auto value=raw(bits(x_.snapshot().status)&~0x4000u);if(x_.writeStatus(value)!=interface::Status::applied){status=Status::invalidInput;return;}store(Space::x,0xffffb3,value,true);audio(false,16);return;}
  case Kind::yFrameMaster:audio(false);return;
  case Kind::yFrameSlave:audio(true);return;
  case Kind::xData:
   r_.r[7]=bits(memory(Space::x,0x17));r_.r[7]=address(12);store(Space::x,0x18,r_.x0);transmit(false,2,takeY(false));dax(takeY(),10);transmit(false,3,takeY());transmit(false,4,takeY());r_.x0=receive(false,0);store(Space::y,address(17),r_.x0);step(1);store(Space::x,0x17,raw(r_.r[7]));r_.x0=memory(Space::x,0x18);return;
  }
 }
};
}
// Atomic concrete vector/handler owner. Caller supplies the real post-prelude
// admission and unchanged fixed-body code closure. Vector words are checked at
// this boundary. This does not pop a queue, run peripherals or invent a caller
// status/PC. Fast return is explicitly distinct from an RTI and requires the
// interrupted ordinary instruction in the same original CPU prelude.
namespace detail {
template<class Read,class ReadP,class Writes>Result executeAdmitted(Registers&r,interface::Interface&x,interface::Interface&y,canonical_dax::Transmitter&dax,unsigned vector,std::uint64_t instructions,bool knownFixedBodies,bool clockEnabled,bool unsupportedLongMode,const Read&read,const ReadP&readP,Writes&w,std::uint64_t maximumInstructions)noexcept {
 if(!knownFixedBodies)return {Status::unknownCode};
 switch(vector){case 0x38:case 0x3c:case 0x3e:case 0x70:case 0x74:case 0x78:case 0x7c:case 0x7e:break;default:return {Status::unsupportedSource};}
 auto kind=Kind::xSync;
 const auto vectorStatus=readVector(vector,readP,kind);
 if(vectorStatus!=Status::applied)return {vectorStatus};
 auto result=trace(kind);
 if(!result.fast&&unsupportedLongMode)return {Status::unsupportedMode};if(result.instructions>std::uint64_t(-1)-instructions)return {Status::invalidInput};if(result.instructions>maximumInstructions)return {Status::budget};
 for(unsigned i=0;i<8;++i)if(r.r[i]>0xffffffu||r.m[i]>0xffffffu||r.n[i]>0xffffffu)return {};
 if(!wave_cache::word(r.x0)||!wave_cache::word(r.x1)||!wave_cache::word(r.y0)||!wave_cache::word(r.y1)||r.a<-(I(1)<<55)||r.a>=(I(1)<<55)||r.b<-(I(1)<<55)||r.b>=(I(1)<<55))return {};
 auto next=r;auto pending=w;auto nextX=x;auto nextY=y;auto nextDax=dax;detail::Machine<Read,Writes>machine{read,pending,next,nextX,nextY,nextDax,instructions};machine.execute(kind,clockEnabled);
 if(machine.status!=Status::applied)return {machine.status};r=next;w=pending;x=nextX;y=nextY;dax=nextDax;return result;
}
}
template<class Read,class ReadP,class Writes>Result process(Registers&r,interface::Interface&x,interface::Interface&y,canonical_dax::Transmitter&dax,const Admission&actual,const Read&read,const ReadP&readP,Writes&w,std::uint64_t maximumInstructions)noexcept {
 if(!actual.prepared||!actual.ordinary||actual.prevented||actual.savedStatus>0xffffffu||actual.callerPC>0xffffffu||!x.snapshot().valid()||!y.snapshot().valid()||x.snapshot().bank!=interface::Bank::x||y.snapshot().bank!=interface::Bank::y)return {};
 if(((actual.savedStatus>>8)&3u)==3)return {Status::masked};auto result=detail::executeAdmitted(r,x,y,dax,actual.vector,actual.instructions,actual.knownFixedBodies,actual.clockEnabled,(actual.savedStatus&~0x038c00u)&0x326c00u,read,readP,w,maximumInstructions);if(result.status==Status::applied){result.returnedStatus=actual.savedStatus;result.returnedPC=actual.callerPC;}return result;
}
// Stock TI2 Y-ESAI ring coordinates at an already admitted note boundary.
// The caller snapshots R7, X17, N7 and M7 once. The same cursor carries
// both addresses across independently admitted serial interrupts.
struct YRingCursor {
 unsigned producer=0,frameHead=0,increment=0,modifier=0;
 bool valid()const noexcept {
  return producer>=0x4a000&&producer<0x4c000&&frameHead>=0x4a000&&frameHead<0x4c000&&
         !(frameHead&15u)&&increment==16&&modifier==0x1fff;
 }
};

// This is the address effect of an authenticated Y serial handler. The
// board still owns admission, port/ring transfers and their time. A frame
// restart uses the independently carried X17, even when R7 has advanced
// ahead of it. Missing code or an unsupported event leaves the cursor intact.
template<class ReadP>
Status advanceAdmittedYRing(YRingCursor& cursor,unsigned vector,bool knownFixedBodies,const ReadP& readP)noexcept {
 if(!cursor.valid())return Status::invalidInput;
 if(vector!=0x70&&vector!=0x78&&vector!=0x7e)return Status::unsupportedSource;
 if(!knownFixedBodies)return Status::unknownCode;
 auto kind=Kind::xSync;
 const auto vectorStatus=detail::readVector(vector,readP,kind);
 if(vectorStatus!=Status::applied)return vectorStatus;
 const bool frame=kind==Kind::yFrameMaster||kind==Kind::yFrameSlave;
 const auto advanced=frame?detail::frameEnd(cursor.frameHead,cursor.increment,cursor.modifier):
     dsp_lab::runtime::advanceDsp56300Address24(cursor.producer,2,cursor.modifier,
                                              dsp_lab::runtime::AddressDirection::add);
 if(!advanced)return Status::address;
 cursor.producer=*advanced;
 if(frame)cursor.frameHead=*advanced;
 return Status::applied;
}

struct OpaqueAdmission {unsigned vector=0,actualMask=3,actualArithmetic=0;std::uint64_t instructions=0;bool prepared=false,ordinary=false,prevented=false,safeStack=false,knownFixedBodies=false,clockEnabled=false;};
struct OpaqueResult {Status status=Status::invalidInput;Kind kind=Kind::xSync;std::uint64_t instructions=0,cycles=0;bool fast=false,returnedRTI=false,prevented=false,ordinaryInsideSamePreludeRequired=false,continuationPreserved=false,statusPreserved=false;};
// Actual safe caller stack and zero arithmetic projection are explicit. There
// are no numerical caller/returned PC or saved-status fields. Fast completion
// still requires the real interrupted ordinary operation in this same prelude.
template<class Read,class ReadP,class Writes>OpaqueResult processOpaque(Registers&r,interface::Interface&x,interface::Interface&y,canonical_dax::Transmitter&dax,const OpaqueAdmission&actual,const Read&read,const ReadP&readP,Writes&w,std::uint64_t maximumInstructions)noexcept {
 if(!actual.prepared||!actual.ordinary||actual.prevented||actual.actualMask>3||!x.snapshot().valid()||!y.snapshot().valid()||x.snapshot().bank!=interface::Bank::x||y.snapshot().bank!=interface::Bank::y)return {};if(actual.actualMask==3)return {Status::masked};if(actual.actualArithmetic)return {Status::unsupportedMode};if(!actual.safeStack)return {Status::unknownStack};const auto body=detail::executeAdmitted(r,x,y,dax,actual.vector,actual.instructions,actual.knownFixedBodies,actual.clockEnabled,false,read,readP,w,maximumInstructions);OpaqueResult result;result.status=body.status;if(body.status!=Status::applied)return result;result.kind=body.kind;result.instructions=body.instructions;result.cycles=body.cycles;result.fast=body.fast;result.returnedRTI=body.returnedRTI;result.prevented=body.prevented;result.ordinaryInsideSamePreludeRequired=body.ordinaryInsideSamePreludeRequired;result.continuationPreserved=result.statusPreserved=true;return result;
}
}
