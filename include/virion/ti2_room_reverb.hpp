#pragma once
#include "ti2_filter.hpp"
#include "ti2_effect_presets.hpp"
#include "ti2_effect_tempo.hpp"
#include "ti2_effect_send.hpp"
#include <dsp_lab/runtime_integer.hpp>
#include <vector>
#include <optional>
// TI2-specific room topology. All original profile/curve words remain private
// resource inputs. No preset-dependent correction or output normalization.
// Isolated TI2 room-kernel translation, NOT admitted to production.
// Geometry/control words are supplied separately from the user's firmware.
namespace virion::ti2::room {
struct RoomCore {
 static constexpr int size=16382;
 std::array<int32_t,size> words{};
 std::array<int32_t,43> geometry{};
 std::array<int32_t,9> coefficients{};
 int p2=0,p3=0,p4=0,p5=0;
 static int at(int p,int n){auto v=(p+n)%size;return v<0?v+size:v;}
 static int64_t data(int32_t v){return int64_t(v)*16777216;}
 static int32_t h(int64_t a){return filterWord(a);}
 static int64_t mul(int32_t a,int32_t b){return 2*int64_t(a)*b;}
 static int64_t rnd(int64_t a){return int64_t(dsp_lab::runtime::roundShiftEvenClampI64x2<24,32>({a,a})[0])*16777216;}
 template<bool ObserveIngress=false>
 std::array<int32_t,2> step(std::array<int,3> ingress={{-1,-1,-1}},bool* touched=nullptr){
  const auto cell=[&](int address)->int32_t& {
   if constexpr(ObserveIngress) {
    const auto behind=[&](int anchor){return at(anchor,-address);};
    if(behind(ingress[0])<32 || behind(ingress[1])<32 ||
       (ingress[2]>=0 && behind(ingress[2])<33))*touched=true;
   }
   return words[address];
  };
  unsigned gp=0,cp=0;
  const auto g=[&](){auto v=geometry[gp];gp=(gp+1)%38;return v;};
  const auto c=[&](){auto v=coefficients[cp];cp=(cp+1)%9;return v;};
  auto n2=g(),n3=g(),n4=g(),n5=g();
  int32_t x0=cell(p3),y1=c(),y0=cell(p4),x1=0;
  int64_t a=mul(x0,y1),b=mul(y1,y0);
  x1=c();auto old=h(a);a=mul(x1,x0);cell(p3)=old;p3=at(p3,n3);
  old=h(b);b=mul(x1,y0);cell(p4)=old;p4=at(p4,n4);
  n3=g();n4=g();x0=cell(p2);p2=at(p2,n2);y0=cell(p5);p5=at(p5,n5);
  a-=mul(x1,y0);n5=g();b-=mul(x1,x0);n2=g();
  x0=cell(p3);p3=at(p3,n3);y0=cell(p4);p4=at(p4,n4);
  a+=mul(x1,x0);n3=g();b+=mul(x1,y0);n4=g();
  x0=cell(p2);p2=at(p2,n2);y0=cell(p5);p5=at(p5,n5);
  a+=mul(x1,y0);n5=g();b+=mul(x1,x0);n2=g();
  x0=cell(p3);p3=at(p3,n3);y0=cell(p4);p4=at(p4,n4);
  a-=mul(x1,x0);n3=g();b-=mul(x1,y0);n4=g();
  x0=cell(p2);p2=at(p2,n2);y0=cell(p5);p5=at(p5,n5);
  a-=mul(x1,y0);n5=g();b-=mul(x1,x0);n2=g();
  x0=cell(p3);p3=at(p3,n3);y0=cell(p4);p4=at(p4,n4);
  a=rnd(a+mul(x1,x0));n3=g();b=rnd(b+mul(x1,y0));n4=g();
  std::array<int32_t,2> output{};output[0]=h(a);
  x1=cell(p2);y0=cell(p5);p5=at(p5,n5);a=data(x1);n5=g();
  a=rnd(a+mul(y1,y0));x0=cell(p3);old=h(b);b=data(x1);output[1]=old;
  old=h(a);b=rnd(b+mul(x0,y1));cell(p2)=old;p2=at(p2,n2);y0=c();
  n2=g();y1=c();cell(p3)=h(b);p3=at(p3,n3);
  x1=cell(p4);p4=at(p4,1);a=mul(x1,y0);x1=cell(p4);p4=at(p4,-1);
  a=rnd(a+mul(y1,x1));n3=g();
  x1=cell(p5);p5=at(p5,1);b=data(cell(p2));p2=at(p2,n2);old=h(a);a=mul(x1,y0);cell(p4)=old;p4=at(p4,n4);
  x1=cell(p5);p5=at(p5,-1);a=rnd(a+mul(y1,x1));n4=g();
  x1=cell(p3);y0=c();old=h(a);b=rnd(b-mul(x1,y0));cell(p5)=old;p5=at(p5,n5);
  n5=g();old=h(b);b=data(x1);x1=old;a=data(cell(p4));p4=at(p4,n4);
  b=rnd(b+mul(x1,y0));n2=g();old=h(b);a=rnd(a+mul(x1,y0));cell(p3)=old;p3=at(p3,n3);
  n3=g();old=h(a);a=data(x1);b=data(cell(p2));p2=at(p2,n2);y1=old;
  a=rnd(a-mul(y1,y0));n4=g();old=h(a);b=rnd(b-mul(y1,y0));cell(p5)=old;p5=at(p5,n5);
  n5=g();old=h(b);b=data(y1);x1=old;a=data(cell(p4));
  b=rnd(b+mul(x1,y0));n2=g();y0=c();old=h(b);a=rnd(a+mul(x1,y0));cell(p3)=old;p3=at(p3,n3);
  n3=g();old=h(a);a=data(x1);x1=old;cell(p4)=old;p4=at(p4,n4);
  a=rnd(a-mul(x1,y0));n4=g();b=data(cell(p2));x1=cell(p3);old=h(a);cell(p5)=old;p5=at(p5,n5);
  b=rnd(b-mul(x1,y0));n5=g();a=data(cell(p4));old=h(b);b=data(x1);cell(p2)=old;p2=at(p2,n2);y1=old;
  b=rnd(b+mul(y1,y0));n2=g();x1=cell(p5);old=h(b);a=rnd(a-mul(x1,y0));cell(p3)=old;p3=at(p3,n3);
  n3=g();old=h(a);a=data(x1);x1=old;cell(p4)=old;p4=at(p4,n4);
  a=rnd(a+mul(x1,y0));n4=g();b=data(cell(p2));y0=c();x1=cell(p3);old=h(a);cell(p5)=old;p5=at(p5,n5);
  b=rnd(b+mul(x1,y0));n5=g();x0=geometry[gp];a=data(c());a+=data(x0);
  old=h(b);b=data(x1);cell(p2)=old;p2=at(p2,n2);y1=old;
  geometry[gp]=dsp_lab::sign_extend((uint64_t(a)>>24)&0xffffffu,24);gp=(gp+1)%38;
  if(a<0)a=-a;
  x1=cell(p5);old=h(b);b=rnd(b-mul(y1,y0));x0=h(a);a=data(cell(p4));
  old=h(b);a=rnd(a+mul(x1,y0));cell(p3)=old;p3=at(p3,n3);y1=c();
  b=mul(x0,y1);old=h(a);a=data(x1);x1=old;cell(p4)=old;p4=at(p4,n4);
  auto fraction=(uint32_t(b)&0xffffffu)>>1;const auto interpolationSteps=h(b);
  a=rnd(a-mul(x1,y0));y0=interpolationSteps;n4=y0;
  cell(p5)=h(a);p5=at(p5,n5);n5=y0;
  p4=at(p4,-n4);a=data(cell(p4));p4=at(p4,1);y0=cell(p4);p4=at(p4,n4);
  a-=data(y0);p5=at(p5,-n5);b=data(cell(p5));p5=at(p5,1);
  old=h(a);a=data(y0);x1=old;y1=cell(p5);p5=at(p5,n5);b-=data(y1);n4=g();
  a=rnd(a+mul(x1,int32_t(fraction)));n5=g();old=h(b);b=data(y1);x1=old;
  n2=g();b=rnd(b+mul(x1,int32_t(fraction)));n3=g();cell(p4)=h(a);p4=at(p4,n4);
  n4=g();cell(p5)=h(b);p5=at(p5,n5);n5=g();
  return output;
 }
 // The original visit completes32 predelay words before32 network steps.
 // Keep the network out of the next32 cursor/head writes and the33-word
 // predelay read strip, so full-rate pair finalization and streamed visits cannot
 // observe reordered writes. Check its footprint and one-word ring stride at
 // setup. Audio does not affect addresses; the phase-dependent integer
 // displacement is exhaustively represented by the small coefficient range.
 static bool supportsDeferredIngress(const std::array<int32_t,43>& geometry,
                                     const std::array<int32_t,9>& coefficients,std::optional<int32_t> time={}) {
  if(time && (*time<0 || *time>8388607))return false;
  if(geometry[42]<0 || geometry[42]>=size || coefficients[8]<-64 || coefficients[8]>64)return false;
  RoomCore probe;const auto head=geometry[42];
  const int magnitude=std::abs(coefficients[8]);
  for(int k=0;k<=magnitude+1;++k) {
   const auto coordinate=k==magnitude+1?8388607:int32_t(int64_t(k)*8388608/(magnitude+1));
   const auto phase=int64_t(coordinate)-coefficients[7];
   if(phase< -8388608 || phase>8388607)return false;
   probe.geometry=geometry;probe.geometry[35]=int32_t(phase);probe.coefficients=coefficients;
   probe.p3=at(head,geometry[38]);probe.p4=at(head,geometry[39]);
   probe.p5=at(head,geometry[40]);probe.p2=at(head,geometry[41]);
   const std::array<int,4> before{{probe.p2,probe.p3,probe.p4,probe.p5}};
   const auto delayed=time?at(0,-int((8388608LL-*time)/512-2)):-1;
   bool touched=false;(void)probe.step<true>({{0,head,delayed}},&touched);
   if(touched || probe.p2!=at(before[0],-1) || probe.p3!=at(before[1],-1) ||
      probe.p4!=at(before[2],-1) || probe.p5!=at(before[3],-1))return false;
  }
  return true;
 }

};
}
namespace virion::ti2::room {
// TI2-specific setter/control design. Resource words are external inputs.
struct RoomControls {
 template<size_t N> static int32_t lookup(const std::array<int32_t,N>& curve,int32_t coordinate,unsigned shift){
  const auto unit=int64_t{1}<<shift;const auto input=std::clamp(int64_t(coordinate),int64_t{0},int64_t(N-1)*unit-1);
  const auto index=size_t(input>>shift);const auto fraction=input&(unit-1);
  return int32_t(filterFloor(int64_t(curve[index])*unit+fraction*(int64_t(curve[index+1])-curve[index]),unit));
 }
 static int32_t expanded(int64_t input){
  const auto endpoint=int64_t{126}*65536;
  if(input>=endpoint)input=2*input-endpoint;
  return int32_t(std::clamp(input,int64_t{-8388608},int64_t{8388607}));
 }
 static std::array<int32_t,9> design(const std::array<int32_t,9>& curve,
                                    const std::array<int32_t,5>& color,
                                    std::array<int32_t,9> seed,unsigned decay,unsigned damping){
  const auto c=lookup(curve,expanded(int64_t(decay)*65536),20);
  const auto squared=RoomCore::h(RoomCore::mul(c,c));
  const auto feedback=RoomCore::h(RoomCore::data(squared)+RoomCore::mul(squared,0x10000)+RoomCore::mul(squared,0x200));
  const auto normalized=lookup(color,expanded(8388608-int64_t(damping)*65536),21);
  const auto shaped=lookup(curve,normalized,20);
  const auto damp=RoomCore::h(RoomCore::mul(shaped,0x7f0000)+RoomCore::data(0x40000));
  seed[0]=feedback;seed[2]=RoomCore::h(RoomCore::mul(feedback,damp));seed[3]=8388608-damp;
  seed[5]=std::clamp(RoomCore::h(RoomCore::data(0x333333)+RoomCore::mul(feedback,0x600000)),0x39999a,0x4f5c29);
  seed[6]=std::clamp(RoomCore::h(RoomCore::data(0x200000)+RoomCore::mul(feedback,0x466666)),0x266666,0x3d70a4);
  return seed;
 }
};
}
namespace virion::ti2::room {
inline std::array<int32_t,3> roomColor(const std::array<int32_t,66>& table,unsigned raw,int32_t rate){
 using C=RoomCore;using I=int64_t;
 I a=C::mul(int32_t(raw*65536),0x600000)*2-C::data(0x300000)*2;
 const bool highpass=a>0;
 if(!highpass)a+=C::data(0x800000);
 a+=C::data(0xc0000)+C::data(rate);
 const auto input=std::max(0,C::h(a));
 const auto coordinate=filterFloor(C::mul(input,0x1f00),256);
 const auto index=size_t(coordinate>>24);const auto fraction=int32_t((uint64_t(coordinate)&0xffffffu)>>1);
 const auto interp=[&](unsigned column){return C::data(table[2*index+column])+C::mul(fraction,table[2*index+2+column]-table[2*index+column]);};
 const auto first=interp(0)*2,second=interp(1)*2;
 return highpass?std::array<int32_t,3>{C::h(first-second),C::h(-first),C::h(first)}:
                 std::array<int32_t,3>{C::h(first-second),C::h(second),C::h(second)};
}
}
namespace virion::ti2::room {
// Reverb and both Feedback modes share the retained predelay and room ring.
// The original-frame stream is qualified separately from whole-synth parity.
struct RoomStream {
 RoomCore core{};
 std::array<int32_t,3> color{};
 int cursor=0,inputHead=0;
 int32_t time=0,targetTime=0,controlRate=0;
 int64_t position=0,increment=0;
 unsigned halfFrame=0;bool positionInitialized=false;
 static int64_t wrap56(int64_t v){return dsp_lab::sign_extend(uint64_t(v)&0xffffffffffffffULL,56);}
 int32_t lastInput=0,lastOutput=0,feedbackWord=0;
 bool feedbackInside=false,pendingInside=false;
 int pendingHead=0;
 int32_t pendingDelayed=0,pendingInput=0,pendingOutput=0,pendingFeedback=0;
 std::array<int32_t,3> pendingColor{};
 void initialize(const std::array<int32_t,43>& geometry,const std::array<int32_t,9>& coefficients,
                 const std::array<int32_t,3>& filter){
  *this=RoomStream{};core.geometry=geometry;core.coefficients=coefficients;color=filter;
  inputHead=core.at(0,geometry[42]);
  core.p3=core.at(inputHead,geometry[38]);core.p4=core.at(inputHead,geometry[39]);
  core.p5=core.at(inputHead,geometry[40]);core.p2=core.at(inputHead,geometry[41]);
 }
 void ingress(int32_t mono){
  // P50F84 retains its original32-sample predelay ramp. Read-before-write
  // preserves the one-half-rate-sample history at zero Time.
  if(halfFrame==0) {
   const auto smoothing=core.h(core.mul(controlRate,0x3800)*16);
   time=core.h(core.data(time)+core.mul(core.h(core.data(targetTime-time)),smoothing));
   const auto destination=filterFloor(core.data(8388608-time),512)-core.data(2);
   // P50F84 zero-extends the retained48-bit pair on continued visits.
   auto initial=positionInitialized?int64_t(uint64_t(position)&0xffffffffffffULL):destination;
   const auto delta=wrap56(destination-initial);
   const auto step=core.h(wrap56(int64_t(uint64_t(delta)<<7)));
   increment=core.mul(step,1024); // P50C89's observed 48-kHz YB48 clock.
   position=wrap56(initial+increment);positionInitialized=true;
  }
  const auto displacement=int32_t(dsp_lab::sign_extend((uint64_t(position)>>24)&0xffffffu,24));
  const auto fraction=int32_t((uint64_t(position)&0xffffffu)>>1);
  const auto first=core.at(cursor,-displacement);
  const auto delayed=core.h(core.data(core.words[first])+core.mul(fraction,core.words[core.at(first,-1)]-core.words[first]));
  position=wrap56(position+increment);cursor=core.at(cursor,-1);halfFrame=(halfFrame+1)%32;
  pendingInside=feedbackInside;
  if(feedbackInside) {
   // P50F7E Mode -3 filters the current send minus its delayed feedback.
   // The full-rate adapter finalizes its stereo-pair average below. Retain
   // the old filter state so that finalization is one visit, not a second
   // filter advance, and publish both original ring writes consistently.
   pendingHead=inputHead;pendingDelayed=delayed;
   pendingInput=lastInput;pendingOutput=lastOutput;
   pendingFeedback=feedbackWord;pendingColor=color;
   finishIngress(mono);inputHead=core.at(inputHead,-1);return;
  }
  const auto filtered=core.h(core.mul(color[0],lastOutput)+core.mul(color[1],lastInput)+core.mul(color[2],delayed));
  lastInput=delayed;lastOutput=filtered;finishIngress(mono);
  core.words[inputHead]=filtered;inputHead=core.at(inputHead,-1);
 }
 void finishIngress(int32_t mono) noexcept {
  if(pendingInside) {
   const auto input=core.h(core.data(mono)-core.mul(pendingDelayed,pendingFeedback));
   const auto filtered=core.h(core.mul(pendingColor[0],pendingOutput)+core.mul(pendingColor[1],pendingInput)+core.mul(pendingColor[2],input));
   lastInput=input;lastOutput=filtered;
   core.words[cursor]=core.words[pendingHead]=filtered;
   return;
  }
  core.words[cursor]=feedbackWord ? core.h(core.data(mono)-core.mul(lastOutput,feedbackWord)) : mono;
 }
 std::array<int32_t,2> step(int32_t mono){ingress(mono);return core.step();}
};
}
namespace virion::ti2::room {
class Runtime {
public:
 void setPresets(const EffectPresets& resources) {
  resources_=resources;
  tempoControl_.reset();
  for(unsigned profile=0;profile<4;++profile)
   feedbackInsideReady_[profile]=resources.hasRoomRuntime && RoomCore::supportsDeferredIngress(resources.reverb[profile].geometry,resources.roomSeed);
  if(resources.hasRoomRuntime)stream_.resize(1);else stream_.clear();
  configured_=false;active_=false;odd_=false;firstMono_=0;lastWet_={};wet_={};feedbackInsideEditRejected_=false;
 }
 void setFilterTables(const FilterTables& tables)noexcept {
  colorRateValid_=tables.hasFullVoiceSaturation;
  colorRate_=tables.voiceSaturationRateCompensation[1];controlRate_=tables.voiceSaturationRateCompensation[0];configured_=false;active_=false;odd_=false;firstMono_=0;lastWet_={};wet_={};feedbackInsideEditRejected_=false;
 }
 bool available()const noexcept {return !stream_.empty()&&colorRateValid_;}
 bool running()const noexcept {return active_;}
 bool supportsFeedbackInside(unsigned profile)const noexcept {
  return profile<feedbackInsideReady_.size() && feedbackInsideReady_[profile];
 }
 std::optional<int32_t> target(unsigned selected,unsigned rawTime,bool sync,double beats,double tempo)const noexcept {
  const auto maximum=int64_t(resources_.reverb[std::min(selected,3u)].geometry[42])*512;
  int64_t a=0;
  if(sync) {
   if(!resources_.hasRoomClock ||
      !std::isfinite(beats) || beats<=0 || beats>4)return {};
   const auto control=effect_tempo::controlQ16(tempo);if(!control)return {};
   if(tempoControl_!=control) {
    const auto value=effect_tempo::word48k(resources_.roomTempo48k,*control);if(!value)return {};
    tempoControl_=control;tempoWord_=*value;
   }
   const auto clock=std::llround(beats*48.);
   a=int64_t(tempoWord_)*clock*(int64_t{1}<<23);
   while(a>maximum*(int64_t{1}<<24))a=filterFloor(a,2);
   a=filterFloor(a,int64_t{1}<<24);
  } else {
   if(rawTime && !resources_.hasRoomClock)return {};
   // The original free-time receiver uses a doubled multiply and ASL2,
   // then transfers the high word from the 24-bit fractional accumulator.
   a=filterFloor(int64_t(std::min(rawTime,127u))*65536*resources_.roomTimeRate48k[0],2097152);
  }
  return int32_t(std::clamp(a,int64_t{0},std::min(maximum,int64_t{8388607})));
 }
 bool configure(unsigned room,unsigned decay,unsigned damping,unsigned color,int32_t time=0,unsigned feedbackRaw=0,bool feedbackInside=false)noexcept {
  if(!available() || (feedbackInside && !supportsFeedbackInside(std::min(room,3u))))return false;
  // The zero-latency Feedback2 join is qualified at a fixed delay. A live
  // time/profile edit leaves that domain for the existing portable owner;
  // remain there until explicit reset or another mode, rather than toggling
  // algorithms on the next sample after a rejected edit.
  if(feedbackInside && configured_ && feedbackInside_ && active_ && (time_!=time || room_!=std::min(room,3u)))
   feedbackInsideEditRejected_=true;
  if(feedbackInside && feedbackInsideEditRejected_)return false;
  if(feedbackInside && (!configured_ || !feedbackInside_ || time_!=time || room_!=std::min(room,3u)) &&
     !RoomCore::supportsDeferredIngress(resources_.reverb[std::min(room,3u)].geometry,resources_.roomSeed,time))return false;
  if(!feedbackInside)feedbackInsideEditRejected_=false;
  room=std::min(room,3u);decay=std::min(decay,127u);damping=std::min(damping,127u);color=std::min(color,127u);
  const auto feedback=static_cast<int32_t>(std::min(feedbackRaw,127u)*65536u);
  if(configured_&&room_==room&&decay_==decay&&damping_==damping&&color_==color&&time_==time&&feedback_==feedback&&feedbackInside_==feedbackInside)return true;
  auto& s=stream_[0];
  const auto coefficients=RoomControls::design(resources_.reverb[room].decayCurve,
      resources_.roomDampingMap,resources_.roomSeed,decay,damping);
  const auto filter=roomColor(resources_.roomColorCurve,color,colorRate_);
  if(!configured_) {
   s.initialize(resources_.reverb[room].geometry,coefficients,filter);s.time=time;
  }
  else {
   s.core.coefficients=coefficients;s.color=filter;
   if(room_!=room) {
    const auto phase=s.core.geometry[35];s.core.geometry=resources_.reverb[room].geometry;s.core.geometry[35]=phase;
    s.inputHead=s.core.at(s.cursor,s.core.geometry[42]);
    s.core.p3=s.core.at(s.inputHead,s.core.geometry[38]);s.core.p4=s.core.at(s.inputHead,s.core.geometry[39]);
    s.core.p5=s.core.at(s.inputHead,s.core.geometry[40]);s.core.p2=s.core.at(s.inputHead,s.core.geometry[41]);
   }
  }
  s.targetTime=time;s.controlRate=controlRate_;s.feedbackWord=feedback;s.feedbackInside=feedbackInside;
  time_=time;feedback_=feedback;feedbackInside_=feedbackInside;configured_=true;room_=room;decay_=decay;damping_=damping;color_=color;return true;
 }
 void reset(bool clearRejectedEdit=true)noexcept {
  if(clearRejectedEdit)feedbackInsideEditRejected_=false;
  if(configured_)stream_[0].initialize(resources_.reverb[room_].geometry,
      RoomControls::design(resources_.reverb[room_].decayCurve,resources_.roomDampingMap,resources_.roomSeed,decay_,damping_),
      roomColor(resources_.roomColorCurve,color_,colorRate_));
  if(configured_){stream_[0].time=time_;stream_[0].targetTime=time_;stream_[0].controlRate=controlRate_;stream_[0].feedbackWord=feedback_;stream_[0].feedbackInside=feedbackInside_;}
  odd_=false;firstMono_=0;lastWet_={};wet_={};active_=false;
 }
 void deactivate()noexcept {if(active_)reset(false);}
 std::array<double,2> process(std::array<double,2> input,const std::array<double,2>& weights)noexcept {
  if(!configured_ || stream_.empty())return input;
  active_=true;const auto toWord=[](double v){return int32_t(std::llround(std::clamp(std::isfinite(v)?v:0.,-1.,8388607./8388608.)*8388608.));};
  const auto wetSend=toWord(weights[1])>>1,drySend=toWord(weights[0]);
  const auto left=toWord(input[0]),right=toWord(input[1]);
  const auto mono=RoomCore::h(RoomCore::mul(left,wetSend)+RoomCore::mul(right,wetSend));
  const auto dry=[&](int32_t v){return drySend>0x7ff000?v:RoomCore::h(RoomCore::mul(v,drySend));};
  std::array<int32_t,2> output{};
  if(!odd_) {
   firstMono_=mono;lastWet_=wet_;wet_=stream_[0].step(0);
   output={RoomCore::h(RoomCore::data(dry(left))+filterFloor(RoomCore::data(wet_[0])+RoomCore::data(lastWet_[0]),2)),
           RoomCore::h(RoomCore::data(dry(right))+filterFloor(RoomCore::data(wet_[1])+RoomCore::data(lastWet_[1]),2))};
  } else {
   stream_[0].finishIngress(int32_t(filterFloor(int64_t(firstMono_)+mono,2)));
   output={RoomCore::h(RoomCore::data(dry(left))+RoomCore::data(wet_[0])),
           RoomCore::h(RoomCore::data(dry(right))+RoomCore::data(wet_[1]))};
  }
  odd_=!odd_;return {output[0]/8388608.,output[1]/8388608.};
 }
private:
 EffectPresets resources_{};std::vector<RoomStream> stream_;
 mutable std::optional<unsigned> tempoControl_{};mutable int32_t tempoWord_=0;
 int32_t colorRate_=0,controlRate_=0,firstMono_=0,time_=0,feedback_=0;std::array<int32_t,2> lastWet_{},wet_{};
 unsigned room_=0,decay_=0,damping_=0,color_=64;
 std::array<bool,4> feedbackInsideReady_{};
 bool colorRateValid_=false,configured_=false,active_=false,odd_=false,feedbackInside_=false,feedbackInsideEditRejected_=false;
};
}
