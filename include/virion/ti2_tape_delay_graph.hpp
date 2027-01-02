#pragma once
#include "ti2_tape_delay_memory.hpp"
#include "ti2_canonical_memory.hpp"
#include <dsp_lab/runtime_division.hpp>
namespace virion::ti2::tape_delay {
using Audio=std::array<std::array<Word,64>,2>;
struct Sources {Word mix=0,time=0,sync=0,leftClock=0,rightClock=0,feedback=0,color=0,tuning=0,wow=0;};
struct Receive {bool applied=false,rebuild=false;Word selector=0;};
struct PublishedControls {Word selector=0;Sources source;};
inline constexpr unsigned publishedControlCount=10;
inline bool validPublishedControlAddress(unsigned address)noexcept {
 return address>=canonical_memory::Owner::externalBegin &&
        address<=canonical_memory::Owner::end-publishedControlCount;
}
// The actual program's X control block has the X5668E..X56697 layout. The
// caller supplies its retained address for this graph, not an editor view.
inline std::optional<PublishedControls> readPublishedControls(
    const canonical_memory::Owner& memory,unsigned address)noexcept {
 if(!validPublishedControlAddress(address))return {};
 const auto* values=memory.initializedSpan(canonical_memory::Area::x,address,publishedControlCount);
 if(!values)return {};
 return PublishedControls{values[0],{values[1],values[2],values[3],values[4],values[5],values[6],values[7],values[8],values[9]}};
}
// Actual dispatched post-upgrade Y0 values. The existing frontend owns raw
// edit eligibility, smoothing and graph reconstruction timing.
inline Receive receive(Sources& s,unsigned rawParameter,Word y0,Word actualRateY45)noexcept {
 if(y0<0||y0>0x7fffff||!word(actualRateY45))return {};
 switch(rawParameter){
 case 266:return {true,true,y0};
 case 113:{I a=I(y0)-0x7e0000;if(a>=0)a*=2;s.mix=transfer((a+0x7e0000)*unit);break;}
 case 114:s.time=freeTimeWord(y0,actualRateY45);break;
 case 115:s.feedback=y0;break;
 case 117:s.wow=y0;break;
 case 119:s.color=y0;break;
 case 268:s.sync=y0;break;
 case 269:s.leftClock=y0;break;
 case 270:s.rightClock=y0;break;
 case 273:s.tuning=y0;break;
 default:return {};
 }return {true,false,0};
}
struct Context {
 Memory memory{};Random random{};
 const classic_delay::WriteJournal* priorWrites=nullptr;
 Word activity1F48=0,rateY43=0,rateY45=0,tempo1F75=0,offsetY16=0,unityY17=0;
 Word unity1F04=0,zero1F03=0,half1F05=0,reload1FA7=0,driveOffset1FA8=0;
 Word bypass1FAF=0,bypassFade1FAC=0,cpu55248=0,originalR1=0,colorBase1E71=0;
 bool valid()const noexcept {for(auto v:{activity1F48,rateY43,rateY45,tempo1F75,offsetY16,unityY17,unity1F04,zero1F03,half1F05,reload1FA7,driveOffset1FA8,bypass1FAF,bypassFade1FAC,cpu55248,originalR1,colorBase1E71,random.y4a,random.y4b})if(!word(v))return false;return memory.contains(memory.base,memory.count);}
};
struct Rate {Word increment=0,scale=0;bool rescaled=false;};
// P5C54E's two original nonrestoring DIV sequences retain raw56/carry; no
// mathematical quotient substitution or final remainder correction is used.
inline std::optional<Rate> rate(const Resources& r,Word speed,Word frequency,Word fixed,Word limit)noexcept {
 for(auto v:{speed,frequency,fixed,limit})if(!word(v))return {};
 const auto first=transfer(2*I(speed)*fixed);auto a=2*I(first)*r.constants[6];const auto divisor=transfer(shift(I(frequency)*unit,8));
 auto d=rt::nonRestoringDivide56x24({std::uint64_t(wrap(a))&0xffffffffffffffULL,false,false,false},divisor,24);if(!d)return {};
 a=shift(I(d->accumulator&0xffffffu),23);const auto value=transfer(a);Rate out{std::min(value,limit),frequency};
 if(a>I(limit)*unit){out.rescaled=true;a=floor(a,8);d=rt::nonRestoringDivide56x24({std::uint64_t(wrap(a))&0xffffffffffffffULL,false,false,false},limit,12);if(!d)return {};out.scale=transfer(shift(2*I(frequency)*raw(d->accumulator),20));}
 return out;
}
inline std::optional<Word> tempo(const Resources& r,Word coordinate,Word actualTempo)noexcept {
 if(!word(coordinate)||!word(actualTempo))return {};auto index=coordinate>=0x10000?Word(floor(coordinate,16)):coordinate;index=std::min(index,r.controls[0x5e692-0x5e64b]);
 const auto v=r.at(I(0x5e693)+index);if(!v)return {};return clockedTempoTarget(actualTempo,*v);
}
inline std::optional<std::array<Word,2>> ratios(const Resources& r,Word coordinate)noexcept {
 if(!word(coordinate))return {};auto index=coordinate>=0x10000?Word(floor(coordinate,16)):coordinate;index=std::min(Word(2*index),r.controls[0x5e6a0-0x5e64b]);
 const auto a=r.at(I(0x5e6a1)+index),b=r.at(I(0x5e6a2)+index);if(!a||!b)return {};return std::array<Word,2>{{*a,*b}};
}
class Graph final {
public:
 enum class Destination { separate, inPlace };

 class Vector final {
 public:
  Vector()=default;
  Vector(const Vector&)=delete;
  Vector& operator=(const Vector&)=delete;

  // A Tape vector reads its complete delayed return before consuming the
  // current input. Each output is therefore available at its input sample.
  // Results are provisional until finish() accepts the complete vector.
  std::optional<character::WordStereo> step(character::WordStereo input)noexcept {
   if(!pending_||index_==64||!word(input[0])||!word(input[1]))return {};
   const auto i=index_;
   if(skipped_) {
    if(destination_==Destination::inPlace) {
     pending_->output_[0][i]=input[0];
     pending_->output_[1][i]=input[1];
    }
    ++index_;
    return character::WordStereo{pending_->output_[0][i],pending_->output_[1][i]};
   }
   const auto feedback=feedback_.stepShifted(delayed_[0][i],1);
   if(!feedback)return {};
   const auto left=send_[0].stepAdd(input[0],*feedback);
   if(!left)return {};
   const auto mono=send_[1].stepAdd(input[1],*left);
   const auto outLeft=dry_[0].stepAdd(input[0],delayed_[0][i]);
   const auto outRight=dry_[1].stepAdd(input[1],delayed_[1][i]);
   if(!mono||!outLeft||!outRight)return {};
   mono_[i]=*mono;
   pending_->output_[0][i]=*outLeft;
   pending_->output_[1][i]=*outRight;
   ++index_;
   return character::WordStereo{*outLeft,*outRight};
  }

  // No history or word-memory store has been published by the vector.
  void discard()noexcept { pending_=nullptr; }
 private:
  friend class Graph;
  Vector& operator=(Vector&&)=default;
  Graph* pending_=nullptr;
  const Resources* resources_=nullptr;
  const distortion_classic_word::ControlResources* controls_=nullptr;
  Context context_{};
  Audio delayed_{};
  std::array<Word,64> mono_{};
  character::GainVector feedback_;
  std::array<character::GainVector,2> send_{},dry_{};
  Word saturation_=0,tuning_=0,color_=0;
  unsigned index_=0;
  Destination destination_=Destination::separate;
  bool skipped_=false;
 };

 bool construct(unsigned selected,const Allocation& originalAllocation,const Audio& originalOutput)noexcept {
  if(!selector(selected))return false;for(auto ch:originalOutput)for(auto v:ch)if(!word(v))return false;
  Graph next;next.selected_=selected;if(!next.memory_.restore(originalAllocation))return false;next.output_=originalOutput;*this=next;return true;
 }
 // pending, the tables and the physical memory view must stay alive until
 // finish or discard. Commit pending only after a successful finish.
 template<class Earlier> bool begin(Graph& pending,Vector& vector,const Resources& resource,
   const distortion_classic_word::ControlResources& controls,const Sources& source,
   const Context& actual,const Earlier& earlier,Destination destination=Destination::separate)const noexcept {
  if(vector.pending_||!selector(selected_)||&pending==this||!resource.valid()||!controls.valid()||!actual.valid())return false;
  for(auto v:{source.mix,source.time,source.sync,source.leftClock,source.rightClock,source.feedback,source.color,source.tuning,source.wow})if(!word(v))return false;
  Vector next;
  next.pending_=&pending;
  next.resources_=&resource;
  next.controls_=&controls;
  next.context_=actual;
  next.destination_=destination;
  auto& c=next.context_;
  pending=*this;
  auto& n=pending;
  n.finished_=false;
  if(!n.memory_.begin(c.memory,earlier))return false;
  const auto allocation=I(n.memory_.allocation().identity);const auto sum=I(source.mix)+allocation+c.zero1F03;
  n.activeCountdown_=sum?c.reload1FA7:std::max(Word(0),n.activeCountdown_-64);
  if(sum+n.activeCountdown_==0) {
   next.skipped_=true;
   vector=std::move(next);
   return true;
  }
  auto dry=lookup(resource,0x5e658,source.mix,c.offsetY16);auto wet=lookup(resource,0x5e652,source.mix,c.offsetY16);
  if(!dry||!wet)return false;wet=lookup(resource,0x5bbfd,*wet,c.offsetY16);if(!wet)return false;*wet=transfer(floor(I(*wet)*unit,1));
  std::array<Word,2> targets{};Word actualTime=0;
  if(selected_==1){const auto a=tempo(resource,source.leftClock,c.tempo1F75),b=tempo(resource,source.rightClock,c.tempo1F75);if(!a||!b)return false;targets={*a,*b};}
  else {const auto coef=exponential(resource,resource.controls[2],c.rateY43,c.unityY17);if(!coef)return false;const auto time=smooth(n.time_,*coef,source.time,6);const auto pair=ratios(resource,source.sync);if(!time||!pair)return false;actualTime=*time;targets=*pair;if(selected_==2)for(auto& t:targets)t=rounded(2*I(t)*actualTime);}
  auto feedback=lookup(resource,0x5e65e,source.feedback,c.offsetY16);const auto saturation=lookup(resource,0x5e680,source.feedback,c.offsetY16);auto speed=lookup(resource,0x5bc41,source.wow,c.offsetY16);if(!feedback||!saturation||!speed)return false;
  const auto coefficient=exponential(resource,resource.constants[1],c.rateY43,c.unityY17);if(!coefficient)return false;
  speed=smooth(n.speed_,*coefficient,*speed,6);if(!speed)return false;
  const auto morph=transfer(I(resource.constants[2])*unit+2*I(resource.constants[0])*(I(resource.constants[3])-resource.constants[2]));
  const auto shape=smooth(n.shape_,*coefficient,morph,6);if(!shape)return false;
  const auto frequency=exponential(resource,*shape,c.rateY43,c.unityY17);if(!frequency)return false;
  const auto modulation=rate(resource,*speed,*frequency,resource.controls[5],resource.controls[4]);if(!modulation)return false;
  const auto phase=integrate(n.phase_,modulation->scale,6,c.random);if(!phase)return false;
  const auto wave=oscillator(resource,*phase,c.zero1F03,c.half1F05);if(!wave)return false;
  auto& delay=next.delayed_;
  for(unsigned ch=0;ch<2;++ch){
   const auto sw=switchDelay(resource,n.switch_[ch],targets[ch],6,c.offsetY16,c.unityY17);if(!sw)return false;
   auto from=sw->from,to=sw->to;if(selected_==3){from=rounded(2*I(from)*actualTime);to=rounded(2*I(to)*actualTime);}
   if(selected_!=1){from=std::max(from,resource.controls[3]);to=std::max(to,resource.controls[3]);}
   const auto osc=ch?raw(-I(*wave)):*wave;
   from=rounded(I(from)*unit+2*I(modulation->increment)*osc);
   if(!n.memory_.read(n.reader_[ch][0],from,c.activity1F48,delay[ch],earlier))return false;
   const bool second=I(sw->second)+n.secondPrevious_[ch]!=0;n.secondPrevious_[ch]=sw->second;
   if(second){to=rounded(I(to)*unit+2*I(modulation->increment)*osc);std::array<Word,64> extra{};if(!n.memory_.read(n.reader_[ch][1],to,c.activity1F48,extra,earlier))return false;
    character::GainVector first,other;if(!first.begin(sw->first,n.blend_[ch][0],64,6,true)||!other.begin(sw->second,n.blend_[ch][1],64,6,true))return false;
    for(unsigned i=0;i<64;++i){const auto a=first.step(delay[ch][i]);if(!a)return false;const auto b=other.stepAdd(extra[i],*a);if(!b)return false;delay[ch][i]=*b;}}
  }
  const auto clear=c.bypass1FAF== -131072?0x10000:0;if(!n.memory_.clear(clear,n.clearPrevious_,c.cpu55248,c.originalR1))return false;
  const auto mask=c.bypass1FAF==0?c.unityY17:c.bypass1FAF== -65536?c.bypassFade1FAC:0;
  if(mask<0x7ffff0){*wet=rounded(2*I(mask)* *wet);*feedback=rounded(2*I(mask)* *feedback);}
  next.saturation_=*saturation;
  next.tuning_=source.tuning;
  next.color_=source.color;
  if(!next.feedback_.begin(*feedback,n.feedback_,64,6,true))return false;
  for(unsigned ch=0;ch<2;++ch)
   if(!next.send_[ch].begin(*wet,n.send_[ch],64,6,true)||
      !next.dry_[ch].begin(*dry,n.dry_[ch],64,6,true))return false;
  vector=std::move(next);
  return true;
 }

 template<class Earlier> static bool finish(Vector& vector,Context& actual,const Earlier& earlier)noexcept {
  if(!vector.pending_||vector.index_!=64)return false;
  auto& n=*vector.pending_;
  vector.discard();
  auto& c=vector.context_;
  if(vector.skipped_){actual=c;n.finished_=true;return true;}
  const auto& resource=*vector.resources_;
  const auto& controls=*vector.controls_;
  auto& mono=vector.mono_;
  const auto gate=[&](Word current,Word& countdown){countdown=current?c.reload1FA7:std::max(Word(0),countdown-64);return I(current)+countdown!=0;};
  if(gate(vector.saturation_,n.saturationCountdown_)){
   I level=0;for(unsigned i=0;i<64;i+=8)level+=std::abs(I(mono[i]))*unit;
   if(shift(floor(level,6),3)<=I(resource.constants[7])*unit)mono.fill(0);
   const auto sc=saturationControls(resource,controls,vector.saturation_,c.driveOffset1FA8,c.unityY17);if(!sc)return false;
   for(auto& v:mono){const auto out=saturate(resource,*sc,v);if(!out)return false;v=*out;}
  }
  if(gate(vector.tuning_,n.colorCountdown_)){
   const auto cutoff=transfer((I(vector.color_)+c.colorBase1E71)*unit);
   const auto q=transfer(I(resource.controls[0])*unit+2*I(vector.tuning_)*(I(resource.controls[1])-resource.controls[0]));
   const auto filter=colorFilter(resource,controls,cutoff,q,c.unity1F04,c.rateY43);if(!filter)return false;
   for(auto& v:mono)v=character::biquad(v,*filter,n.color_);
  }
  if(!n.memory_.write(mono,earlier))return false;
  n.finished_=true;
  actual=c;
  return true;
 }

 template<class Earlier> bool process(Graph& pending,const Resources& resource,
   const distortion_classic_word::ControlResources& controls,const Sources& source,
   Context& actual,const Audio& input,Audio& output,const Earlier& earlier)const noexcept {
  for(const auto& channel:input)for(auto value:channel)if(!word(value))return false;
  Vector vector;
  const auto destination=&input==&output?Destination::inPlace:Destination::separate;
  if(!begin(pending,vector,resource,controls,source,actual,earlier,destination))return false;
  for(unsigned i=0;i<64;++i)if(!vector.step({input[0][i],input[1][i]}))return false;
  if(!finish(vector,actual,earlier))return false;
  output=pending.output_;
  return true;
 }
 bool process(Graph& pending,const Resources& r,const distortion_classic_word::ControlResources& c,const Sources& s,Context& actual,const Audio& in,Audio& out)const noexcept{return process(pending,r,c,s,actual,in,out,[&](unsigned at)->std::optional<Word>{return actual.priorWrites?actual.priorWrites->latest(at):std::nullopt;});}
 void commit()noexcept{
  if(!finished_)return;
  memory_.commit();
  finished_=false;
 }
 unsigned selected()const noexcept{return selected_;}
 const MemoryVisit& memory()const noexcept{return memory_;}
 const auto& readers()const noexcept{return reader_;}
 const auto& switches()const noexcept{return switch_;}
 const auto& dryHistory()const noexcept{return dry_;}
 const auto& sendHistory()const noexcept{return send_;}
 const auto& blendHistory()const noexcept{return blend_;}
 const auto& feedbackHistory()const noexcept{return feedback_;}
 const auto& colorHistory()const noexcept{return color_;}
 const auto& timeHistory()const noexcept{return time_;}
 const auto& speedHistory()const noexcept{return speed_;}
 const auto& shapeHistory()const noexcept{return shape_;}
 const auto& phaseHistory()const noexcept{return phase_;}
 Word activeCountdown()const noexcept{return activeCountdown_;}
 Word saturationCountdown()const noexcept{return saturationCountdown_;}
 Word colorCountdown()const noexcept{return colorCountdown_;}
private:
 unsigned selected_=0;MemoryVisit memory_{};Audio output_{};
 Smooth time_{},speed_{},shape_{};Integrator phase_{};std::array<Switch,2> switch_{};
 std::array<std::array<Reader,2>,2> reader_{};
 std::array<std::array<character::GainHistory,2>,2> blend_{};
 std::array<Word,2> secondPrevious_{};
 std::array<character::GainHistory,2> send_{},dry_{};character::GainHistory feedback_{};
 character::BiquadState color_{};
 Word activeCountdown_=0,saturationCountdown_=0,colorCountdown_=0,clearPrevious_=0;
 bool finished_=false;
};
} // namespace virion::ti2::tape_delay
