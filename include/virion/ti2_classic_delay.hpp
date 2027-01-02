#pragma once
#include "ti2_fx_oscillator.hpp"
#include "ti2_lfo_word_source.hpp"
#include "ti2_resource_completion.hpp"
#include <memory>
#include <dsp_lab/runtime_addressing.hpp>
#include <dsp_lab/runtime_memory.hpp>
namespace virion::ti2::classic_delay {
using Word=std::int32_t;using I=std::int64_t;namespace rt=dsp_lab::runtime;
constexpr I unit=I{1}<<24;
inline bool word(Word w)noexcept{return fx_oscillator::word(w);}
inline Word transfer(I a)noexcept{return rt::floorShiftClampI64x2<24,24>({a,0})[0];}
inline I wrap(I a)noexcept{return fx_oscillator::wrap56(a);}
inline Word raw(I a)noexcept{return fx_oscillator::raw(a);}
inline I shift(I a,unsigned n)noexcept{return dsp_lab::sign_extend((std::uint64_t(a)<<n)&0xffffffffffffffULL,56);}
inline I high(I a,unsigned v)noexcept{return dsp_lab::sign_extend((std::uint64_t(a)&0xff000000ffffffULL)|(std::uint64_t(v&0xffffffu)<<24),56);}
using Stereo=std::array<std::array<Word,64>,2>;
// This is an actual aligned P5C422 allocation after its DMA population event.
// The owner never synthesizes allocation success, zero memory or completion.
struct Ring {
 static constexpr unsigned count=32766;
 std::array<Word,count> words{};unsigned cursor=0;
 bool valid()const noexcept{if(cursor>=count)return false;for(auto w:words)if(!word(w))return false;return true;}
 unsigned index(I at)const noexcept{const auto i=at%I(count);return unsigned(i<0?i+count:i);}
 Word read(I at)const noexcept{return words[index(at)];}
 void write(I at,Word w)noexcept{words[index(at)]=w;}
};
// Actual executing-DSP heap words borrowed through the existing allocation
// owner aperture. Neighbor writes are staged until the entire output commits.
using Memory=resource_completion::HeapWords;
using WriteJournal=rt::FixedWriteJournal<Word,std::uint32_t,128>;
using CombWriteJournal=rt::FixedWriteJournal<Word,std::uint32_t,8192>;
struct NeighborWrites {
 WriteJournal writes{};Memory memory{};const WriteJournal* priorWrites=nullptr;const WriteJournal* priorEqPhaserWrites=nullptr;const CombWriteJournal* priorCombWrites=nullptr;
 const void* earlierOwner=nullptr;std::optional<Word> (*earlierWord)(const void*,unsigned)noexcept=nullptr;
 mutable std::optional<unsigned> missingAddress{};mutable unsigned reads=0;
 std::optional<Word> read(unsigned at)const noexcept{++reads;if(const auto w=writes.latest(at))return w;if(earlierWord)if(const auto w=earlierWord(earlierOwner,at))return w;if(priorWrites)if(const auto w=priorWrites->latest(at))return w;if(priorEqPhaserWrites)if(const auto w=priorEqPhaserWrites->latest(at))return w;if(priorCombWrites)if(const auto w=priorCombWrites->latest(at))return w;if(!memory.contains(at,1)||!word(memory.at(at))){missingAddress=at;return {};}return memory.at(at);}
 bool write(unsigned at,Word w)noexcept{if(!memory.contains(at,1)){missingAddress=at;return false;}return word(w)&&writes.stage(at,w);}
 void commit()noexcept{for(std::size_t i=0;i<writes.size();++i){const auto* e=writes.at(i);memory.at(e->address)=e->value;}writes.clear();memory={};priorWrites=nullptr;priorEqPhaserWrites=nullptr;priorCombWrites=nullptr;earlierOwner=nullptr;earlierWord=nullptr;}
};
struct ChannelHistory {Word delayHigh=0;std::uint32_t delayLow=0;Word input=0,output=0;};
struct Coefficients {Word b0=0,b1=0,feedback=0;};
struct Ramp {I phase=0;Word step=0;};
// P50DA5 loads Y6F into B before overwriting B1/B0. The continued case
// has Y6F==0, so its retained48-bit pair is ZERO-extended into B2, even
// when its high24 word is negative. Only initialization transfers full A.
inline Ramp ramp(const ChannelHistory& history,I timeAccumulator,Word phase,Word depth,Word clock,bool initialize)noexcept{
 I a=wrap(0x800000*unit-timeAccumulator+2*I(phase)*depth);
 a=rt::detail::floorShiftI64<8>(a)-2*unit;
 I b=I((std::uint64_t(unsigned(history.delayHigh)&0xffffffu)<<24)|history.delayLow);
 if(initialize)b=a;
 const auto step=transfer(shift(wrap(a-b),7));return {wrap(b+2*I(step)*clock),step};
}
// P50D9F, with the actual YB48 interpolation clock and YB49 feedback. The
// phase argument is P50D4F/P50D72's transferred word, not a host LFO phase.
inline bool channel(Ring& ring,ChannelHistory& history,I timeAccumulator,Word phase,Word depth,
 Word rampClock,Word feedback,const Coefficients& coefficients,bool initialize,
 const std::array<Word,64>& mono,std::array<Word,64>& destination,
 unsigned originalBase=0x80000,NeighborWrites* neighbors=nullptr,WriteJournal* allWrites=nullptr)noexcept {
 if(!ring.valid()||history.delayLow>0xffffffu)return false;
 for(auto w:{history.delayHigh,history.input,history.output,phase,depth,rampClock,feedback,coefficients.b0,coefficients.b1,coefficients.feedback})if(!word(w))return false;
 for(auto w:mono)if(!word(w))return false;for(auto w:destination)if(!word(w))return false;
 if(timeAccumulator< -(I{1}<<55)||timeAccumulator>=(I{1}<<55))return false;
 const auto initial=ramp(history,timeAccumulator,phase,depth,rampClock,initialize);
 I b=initial.phase;const I increment=2*I(initial.step)*rampClock;
 unsigned position=originalBase+ring.cursor;Word lastInput=history.input,lastOutput=history.output;
 const auto advance=[&](Word displacement,rt::AddressDirection direction){
  const auto next=rt::advanceCircularAddress24(position,displacement,{Ring::count,0x7fff},direction);
  if(!next)return false;position=*next;return true;
 };
 const auto read=[&](unsigned at)->std::optional<Word>{if(at>=originalBase&&at<originalBase+Ring::count)return ring.words[at-originalBase];return neighbors?neighbors->read(at):std::nullopt;};
 const auto write=[&](unsigned at,Word w){if(allWrites&&!allWrites->stage(at,w))return false;if(at>=originalBase&&at<originalBase+Ring::count){ring.words[at-originalBase]=w;return true;}return neighbors&&neighbors->write(at,w);};
 auto offset=raw(rt::detail::floorShiftI64<24>(b));
 if(!advance(offset,rt::AddressDirection::subtract))return false;
 for(unsigned i=0;i<64;++i) {
  b=high(b,(unsigned(raw(rt::detail::floorShiftI64<24>(b)))<<1)&0xffffffu);
  b=rt::detail::floorShiftI64<1>(b);const auto fraction=raw(b);
  b=shift(b,1);b=high(b,(unsigned(raw(rt::detail::floorShiftI64<24>(b)))&0xffffffu)>>1);
  const auto first=read(position);if(!first||!advance(1,rt::AddressDirection::subtract))return false;
  const auto second=read(position);if(!second||!advance(offset,rt::AddressDirection::add))return false;
  const auto interpolated=transfer(I(*first)*unit+2*I(fraction)*(I(*second)-*first));
  const auto filtered=transfer(2*(I(coefficients.feedback)*interpolated+I(coefficients.b1)*lastInput+I(coefficients.b0)*lastOutput));
  lastInput=interpolated;lastOutput=filtered;b=wrap(b+increment);
  if(!write(position,transfer(I(mono[i])*unit-2*I(filtered)*feedback)))return false;
  destination[i]=transfer((I(destination[i])+filtered)*unit);
  offset=raw(rt::detail::floorShiftI64<24>(b));if(i<63&&!advance(offset,rt::AddressDirection::subtract))return false;
 }
 history={raw(rt::detail::floorShiftI64<24>(b)),std::uint32_t(std::uint64_t(b)&0xffffffu),lastInput,lastOutput};return true;
}

inline bool validLfoResources(const lfo_words::Resources& r)noexcept{
 for(auto w:r.sine)if(!word(w))return false;for(auto w:r.exponential)if(!word(w))return false;
 if(r.extended){if(r.customWords.size()!=0x53be)return false;for(auto w:r.inverse)if(!word(w))return false;for(auto row:r.customRecords)for(auto w:row)if(!word(w))return false;for(auto w:r.customWords)if(!word(w))return false;}
 return true;
}
// Literal part words. A snapshot must come from the actual part lifecycle;
// value initialization is not a claim about firmware constructor completion.
struct State {
 Word wetX63=0,dryY63=0,modeX64=0;
 Word timeX65=0,maximumY65=0,targetX66=0,currentY66=0;
 Word depthX69=0,depthY69=0,syncX6A=0,feedbackY6A=0,leftX6B=0,rightY6B=0,stampY6F=0;
 Coefficients filter{};std::array<ChannelHistory,2> history{};
 lfo_words::State phase{};lfo_words::Descriptor oscillator{};Word rateRawX62=0;
 bool valid()const noexcept {
  for(auto w:{wetX63,dryY63,modeX64,timeX65,maximumY65,targetX66,currentY66,depthX69,depthY69,syncX6A,feedbackY6A,leftX6B,rightY6B,stampY6F,filter.b0,filter.b1,filter.feedback})if(!word(w))return false;
  for(const auto& h:history)if(!word(h.delayHigh)||h.delayLow>0xffffffu||!word(h.input)||!word(h.output))return false;
  for(auto w:{phase.rateBasis,phase.unusedY0,phase.phase,phase.phaseHistory,phase.waveHistory,phase.randomHistory,oscillator.rate,oscillator.offset,oscillator.contour,rateRawX62})if(!word(w))return false;
  return oscillator.flags<=0xffffffu&&oscillator.waveform<=0xfffffu;
 }
};
// Executing-DSP globals and exact P50C89 clock. No host clock conversion.
struct Context {
 Word enabled46D91=0,rate484B5=0,tempo1F75=0,initial46D93=0,event46D94=0;
 Word rampYB48=0,activity1F48=0;unsigned lfoShift4856B=0;
 std::optional<lfo_words::SourceContext> noise{};
 std::optional<Memory> memory{};
 const void* earlierOwner=nullptr;std::optional<Word> (*earlierWord)(const void*,unsigned)noexcept=nullptr;
 const WriteJournal* priorWrites=nullptr; // borrowed only for this synchronous visit; earlier Chorus stores
 const WriteJournal* priorEqPhaserWrites=nullptr;const CombWriteJournal* priorCombWrites=nullptr; // still earlier literal56388 stores
 bool valid()const noexcept{for(auto w:{enabled46D91,rate484B5,tempo1F75,initial46D93,event46D94,rampYB48,activity1F48})if(!word(w))return false;return bool(earlierOwner)==bool(earlierWord)&&lfoShift4856B<=7&&(!noise||word(noise->noise4C000))&&(!memory||memory->contains(memory->base,memory->count));}
};
enum class Status {applied,invalidInput,missingAllocation,unsupportedReverb,uninitialized,missingMemory};
// P50E47..P50E92. The synchronized-time producer retains its complete
// accumulator through ASR1/ASL23 and the repeated maximum-time halving.
inline bool updateTime(State& s,const Context& c)noexcept {
 if(!s.valid()||!c.valid())return false;
 if(!s.stampY6F)s.stampY6F=c.initial46D93;
 const auto selected=s.leftX6B?s.leftX6B:s.syncX6A;
 I a=shift(rt::detail::floorShiftI64<1>(2*I(c.tempo1F75)*selected),23);
 const I maximum=I(s.maximumY65)*unit;unsigned iterations=0;
 while(a>maximum){a=rt::detail::floorShiftI64<1>(a);if(++iterations>56)return false;}
 if(!a)a=I(s.timeX65)*unit;
 a=std::min(a,maximum);s.targetX66=transfer(a);
 if(I(s.stampY6F)+c.event46D94!=0)s.currentY66=s.targetX66;
 const auto amount=transfer(2*I(s.depthX69)*0x19999a);
 s.depthY69=transfer(2*I(s.targetX66)*amount);return true;
}

struct Resources {
 std::array<Word,33> mix{};std::array<Word,64> filter{};std::array<std::array<Word,2>,26> modes{};
 static constexpr unsigned count=149,byteSize=32+count*3;
 bool valid()const noexcept{for(auto w:mix)if(!word(w))return false;for(auto w:filter)if(!word(w))return false;for(auto row:modes)for(auto w:row)if(!word(w))return false;return true;}
 static std::optional<Resources> parse(const std::uint8_t* bytes,std::size_t size)noexcept{
  if(!bytes||size!=byteSize)return {};constexpr std::array<unsigned,8> header{{0x594c4456,1,0x50c93,33,64,26,2,149}};
  for(unsigned i=0;i<8;++i)if(dsp_lab::read_unsigned_word(bytes,32,i,{4,32,dsp_lab::ByteOrder::little})!=header[i])return {};
  unsigned i=0;const auto get=[&](){return Word(dsp_lab::read_signed_word(bytes+32,count*3,i++,{3,24,dsp_lab::ByteOrder::little}));};Resources r;
  for(auto& w:r.mix)w=get();for(auto& w:r.filter)w=get();for(auto& row:r.modes)for(auto& w:row)w=get();if(!r.valid())return {};return r;
 }
};
inline bool rawControl(Word w)noexcept{return w>=0&&w<=0x7fffff;}
inline Word expand(Word w)noexcept{return w>=0x7e0000?transfer((2*I(w)-0x7e0000)*unit):w;}
// Receiver113 ->57357 ->50DE5 ->P238. The three distinct limiting
// transfers (receiver expansion, Y0 and lookup B) remain separate.
inline bool mix(State& s,const Resources& r,Word rawQ16)noexcept{
 if(!r.valid()||!rawControl(rawQ16))return false;const auto q=expand(rawQ16);
 I a=I(q)*unit+I(q)*(unit>>2)+I(q)*(unit>>3);const auto y1=transfer(a);
 a+=I(y1)*(unit>>7)+I(y1)*(unit>>14);const auto expanded=transfer(a);
 const auto coordinate=64*I(expanded);const auto at=unsigned(coordinate>>24);if(at>=32)return false;
 const auto lookup=transfer(rt::interpolateSigned24Accumulator(r.mix[at],r.mix[at+1],Word((std::uint64_t(coordinate)&0xffffffu)>>1)));
 s.wetX63=transfer(rt::detail::floorShiftI64<2>(I(expanded)*unit)+rt::detail::floorShiftI64<1>(I(lookup)*unit)+rt::detail::floorShiftI64<2>(I(lookup)*unit));
 s.dryY63=transfer(4*(I(0x7f0000)-q)*unit);return true;
}
inline bool depth(State& s,Word rawQ16)noexcept{if(!rawControl(rawQ16))return false;s.depthX69=rawQ16;const auto y1=transfer(2*I(rawQ16)*0x19999a);s.depthY69=transfer(2*I(s.targetX66)*y1);return true;}
inline bool feedback(State& s,Word rawQ16)noexcept{if(!rawControl(rawQ16))return false;s.feedbackY6A=rawQ16;return true;}
// Receiver114's actual free-time producer. X484B6 is explicit executing-DSP
// state; raw time is never interpreted as milliseconds by this boundary.
inline bool time(State& s,Word rawQ16,Word rate484B6,const Context& context)noexcept{
 if(!rawControl(rawQ16)||!word(rate484B6)||!context.valid())return false;auto next=s;
 next.timeX65=transfer(shift(2*I(rawQ16)*rate484B6,2));if(!next.syncX6A&&!updateTime(next,context))return false;s=next;return true;
}
// P50E3D after the genuine P53217 musical-clock producer. Its time
// recomputation is deferred until P50E47 on the next explicit audio visit.
inline bool clock(State& s,Word actualClockWord,Word actualOwnerWord)noexcept{
 if(!word(actualClockWord)||!word(actualOwnerWord))return false;
 s.syncX6A=actualClockWord;s.stampY6F=actualOwnerWord;return true;
}
// P50EC9 -> P503B0, followed by the exact branch-specific doubled stores.
inline bool color(State& s,const Resources& r,Word rawQ16,Word rate484B7)noexcept{
 if(!r.valid()||!rawControl(rawQ16)||!word(rate484B7))return false;
 I a=4*I(rawQ16)*0x600000-2*I(0x300000)*unit;const bool highpass=a>0;if(!highpass)a+=0x800000*unit;
 const auto input=std::max(Word(0),transfer(a+I(rate484B7)*unit));const auto coordinate=rt::detail::floorShiftI64<8>(2*I(input)*0x1f00);
 const auto at=unsigned(coordinate>>24);if(at>=31)return false;const auto fraction=Word((std::uint64_t(coordinate)&0xffffffu)>>1);
 a=rt::interpolateSigned24Accumulator(r.filter[2*at],r.filter[2*at+2],fraction);
 I b=rt::interpolateSigned24Accumulator(r.filter[2*at+1],r.filter[2*at+3],fraction);a=shift(a,1);b=shift(b,1);
 s.filter=highpass?Coefficients{transfer(a-b),transfer(-a),transfer(a)}:Coefficients{transfer(a-b),transfer(b),transfer(b)};return true;
}
// Receiver112. Negative markers select the independently owned Reverb path;
// this positive-Classic producer refuses that transition before changing state.
inline Status mode(State& s,const Resources& r,Word rawQ16,Word& releaseYB4E)noexcept{
 if(!r.valid()||!rawControl(rawQ16)||!word(releaseYB4E))return Status::invalidInput;I value=rawQ16;if(value>=0x20000)value+=0x30000;if(value>0x190000)value=0x10000;
 if(!value){if(s.modeX64){releaseYB4E=0x177;s.rightY6B=0x7f0000;}s.modeX64=0;return Status::applied;}
 const auto at=std::min(unsigned(value>>15),50u);const auto left=r.modes[at/2][at%2],right=r.modes[(at+1)/2][(at+1)%2];if(left<0)return Status::unsupportedReverb;
 s.modeX64=Word(value);s.leftX6B=left;s.rightY6B=right;s.maximumY65=0x7f0000;return Status::applied;
}
// Delay half of original shared rate116/wave118 receivers. The caller first
// executes their reverb-side510DC/510EA producers and passes the actual Y0;
// these are not substitutes for those distinct canonical side effects.
inline bool lfoRateFromY0(State& s,const lfo_words::Resources& r,Word actualY0,Word rate484B5,Word& notification481AA,std::optional<Word> actualPredecessor4696C=std::nullopt)noexcept {
 if(!rawControl(actualY0)||!word(rate484B5)||!word(notification481AA))return false;
 Word value=0x7f0000-actualY0;const bool envelope=(s.oscillator.flags&0x20000u)!=0;
 if(!envelope)value=transfer(2*I(value)*0x780000+0x80000*unit);
 const I coordinate=72*I(value);const auto at=rt::detail::floorShiftI64<24>(coordinate);if(at< -1||at+1>=I(r.exponential.size())||(at==-1&&(!actualPredecessor4696C||!word(*actualPredecessor4696C))))return false;
 const auto first=at==-1?*actualPredecessor4696C:r.exponential[unsigned(at)];const auto second=r.exponential[unsigned(at+1)];
 const auto table=transfer(rt::interpolateSigned24Accumulator(first,second,Word((std::uint64_t(coordinate)&0xffffffu)>>1)));
 s.oscillator.rate=transfer(4*I(table)*rate484B5*(envelope?2:20));s.rateRawX62=actualY0;
 if(!envelope)notification481AA=table;return true;
}
inline bool lfoWaveFromY0(State& s,Word actualY0,const std::array<Word,6>& actualWaveCallbacks)noexcept {
 if(!rawControl(actualY0))return false;for(auto w:actualWaveCallbacks)if(w<=0||w>0xfffff)return false;
 if(actualY0<0x60000)s.oscillator.waveform=unsigned(actualWaveCallbacks[unsigned(actualY0)>>16]);
 else if(actualY0-0x40000<=0x400000){s.oscillator.flags=(s.oscillator.flags&0xff0000u)+unsigned(actualY0-0x40000)/65536;s.oscillator.waveform=0x4f579;}
 return true;
}
// Common P50CAB..P50D0B prefix, shared with the negative Reverb owner.
inline void smoothTime(State& s,Word rate484B5)noexcept {
 const auto coefficient=transfer(shift(2*I(rate484B5)*0x3800,4));
 const auto difference=transfer((I(s.targetX66)-s.currentY66)*unit);
 s.currentY66=transfer(I(s.currentY66)*unit+2*I(difference)*coefficient);
}
inline bool preamble(State& s,Context& context,Stereo& audio,std::array<Word,64>& mono)noexcept {
 if(!s.valid()||!context.valid())return false;
 for(const auto& lane:audio)for(auto w:lane)if(!word(w))return false;
 const auto gain=transfer(rt::detail::floorShiftI64<1>(I(s.wetX63)*unit));
  for(unsigned i=0;i<64;++i)mono[i]=transfer(2*I(gain)*(I(audio[0][i])+audio[1][i]));
  if(s.dryY63<=0x7ff000)for(auto& lane:audio)for(auto& sample:lane)sample=transfer(2*I(sample)*s.dryY63);
  if(!updateTime(s,context))return false;
  context.activity1F48=std::max(context.activity1F48,transfer(rt::detail::floorShiftI64<8>(I(s.currentY66)*unit)+0x89d*unit));
  smoothTime(s,context.rate484B5);
 return true;
}
class Graph final {
public:
 bool restore(const Ring& ring,unsigned originalBase,const State& actual)noexcept {
  if(!ring.valid()||originalBase<0x70000||originalBase>0xc0000-Ring::count||(originalBase&0x7fffu)||!actual.valid())return false;
  ring_=ring;base_=originalBase;state_=actual;ready_=true;return true;
 }
 Status process(Graph& scratch,const lfo_words::Resources& resources,Context& actual,Stereo& audio)const noexcept {
  if(!ready_)return Status::uninitialized;if(&scratch==this||!actual.valid()||!state_.valid())return Status::invalidInput;
  for(const auto& lane:audio)for(auto w:lane)if(!word(w))return Status::invalidInput;
  const auto address=I(base_+ring_.cursor);
  if(I(state_.wetX63)+2*address==0||!state_.modeX64){scratch=*this;scratch.neighbors_={};scratch.allWrites_.clear();return Status::applied;}
  if(state_.modeX64<0)return Status::unsupportedReverb;
  if(I(actual.enabled46D91)+address==0){scratch=*this;scratch.neighbors_={};scratch.allWrites_.clear();return Status::applied;}
  if(!validLfoResources(resources))return Status::invalidInput;
  scratch=*this;scratch.neighbors_={};scratch.neighbors_.earlierOwner=actual.earlierOwner;scratch.neighbors_.earlierWord=actual.earlierWord;scratch.allWrites_.clear();if(actual.memory)scratch.neighbors_.memory=*actual.memory;if(actual.memory&&actual.memory->contains(base_,Ring::count))for(unsigned i=0;i<Ring::count;++i){const auto w=actual.memory->at(base_+i);if(!word(w))return Status::invalidInput;scratch.ring_.words[i]=w;}
  scratch.neighbors_.priorCombWrites=actual.priorCombWrites;
  if(actual.priorCombWrites)for(std::size_t i=0;i<actual.priorCombWrites->size();++i){const auto* e=actual.priorCombWrites->at(i);if(e->address>=base_&&e->address<base_+Ring::count)scratch.ring_.words[e->address-base_]=e->value;}
  scratch.neighbors_.priorEqPhaserWrites=actual.priorEqPhaserWrites;
  if(actual.priorEqPhaserWrites)for(std::size_t i=0;i<actual.priorEqPhaserWrites->size();++i){const auto* e=actual.priorEqPhaserWrites->at(i);if(e->address>=base_&&e->address<base_+Ring::count)scratch.ring_.words[e->address-base_]=e->value;}
  scratch.neighbors_.priorWrites=actual.priorWrites;
  if(actual.priorWrites)for(std::size_t i=0;i<actual.priorWrites->size();++i){const auto* e=actual.priorWrites->at(i);if(e->address>=base_&&e->address<base_+Ring::count)scratch.ring_.words[e->address-base_]=e->value;}
  if(actual.earlierWord)for(unsigned i=0;i<Ring::count;++i)if(const auto w=actual.earlierWord(actual.earlierOwner,base_+i)){if(!word(*w))return Status::invalidInput;scratch.ring_.words[i]=*w;}
  auto& s=scratch.state_;auto context=actual;auto result=audio;
  std::array<Word,64> mono{};if(!preamble(s,context,result,mono))return Status::invalidInput;
  // This call is P00312 itself. Its descriptor's Y+3 aliases dryY63 and is
  // deliberately not the P00305 clock-branch dispatch predicate.
  auto descriptor=s.oscillator;descriptor.clock=0;
  const auto lfo=lfo_words::service(s.phase,descriptor,context.lfoShift4856B,&resources,context.noise?&*context.noise:nullptr);
  if(!lfo||!lfo->bipolarAccumulator)return Status::invalidInput;
  const I full=*lfo->bipolarAccumulator;
  const auto rightPhase=transfer(0x400000*unit-full),leftPhase=transfer((I(transfer(full))+0x400000)*unit);
  I right=2*I(s.currentY66)*s.rightY6B;if(right<0)right=I(s.currentY66)*unit;
  I left=2*I(s.currentY66)*s.rightY6B;if(left>0)left=I(s.currentY66)*unit;if(left<0)left=-left;
  if(!channel(scratch.ring_,s.history[0],right,rightPhase,s.depthY69,context.rampYB48,s.feedbackY6A,s.filter,s.stampY6F!=0,mono,result[1],base_,&scratch.neighbors_,&scratch.allWrites_)||
     !channel(scratch.ring_,s.history[1],left,leftPhase,s.depthY69,context.rampYB48,s.feedbackY6A,s.filter,s.stampY6F!=0,mono,result[0],base_,&scratch.neighbors_,&scratch.allWrites_))return Status::missingMemory;
  // Both channels write the SAME mono ring, in right-then-left order. They
  // retain independent interpolation/filter pairs and share the final cursor.
  scratch.ring_.cursor=scratch.ring_.index(I(scratch.ring_.cursor)-64);s.stampY6F=0;
  actual=context;audio=result;return Status::applied;
 }
 void commitMemory()noexcept{if(neighbors_.memory.contains(base_,Ring::count))for(unsigned i=0;i<Ring::count;++i)neighbors_.memory.at(base_+i)=ring_.words[i];neighbors_.commit();allWrites_.clear();}
 const WriteJournal& allWrites()const noexcept{return allWrites_;}
 const NeighborWrites& neighborWrites()const noexcept{return neighbors_;}
 bool refreshOwnedMemory(const Memory& actual)noexcept{
  if(!ready_||!actual.contains(base_,Ring::count))return false;for(unsigned i=0;i<Ring::count;++i)if(!word(actual.at(base_+i)))return false;
  for(unsigned i=0;i<Ring::count;++i)ring_.words[i]=actual.at(base_+i);return true;
 }
 bool publishActualState(const State& actual)noexcept{if(!ready_||!actual.valid())return false;state_=actual;return true;}
 const State& state()const noexcept{return state_;}const Ring& ring()const noexcept{return ring_;}unsigned base()const noexcept{return base_;}
private:
 bool ready_=false;unsigned base_=0;Ring ring_{};State state_{};NeighborWrites neighbors_{};WriteJournal allWrites_{};
};
// Setup owns two independent values. stage() overwrites the work copy without
// allocating; commit() is deferred until the caller's complete output succeeds.
class Owner final {
public:
 Owner()=default;Owner(const Owner& o){if(o.graph_){graph_=std::make_unique<Graph>(*o.graph_);scratch_=std::make_unique<Graph>(*o.graph_);}}
 Owner& operator=(const Owner& o){if(this!=&o){Owner n(o);swap(n);}return *this;}Owner(Owner&&)=default;Owner& operator=(Owner&&)=default;
 bool restore(const Ring& ring,unsigned base,const State& actual){auto g=std::make_unique<Graph>();if(!g->restore(ring,base,actual))return false;auto s=std::make_unique<Graph>();graph_=std::move(g);scratch_=std::move(s);staged_=false;return true;}
 bool refreshOwnedMemory(const Memory& actual)noexcept{return !staged_&&graph_&&graph_->refreshOwnedMemory(actual);}
 bool publishActualState(const State& actual)noexcept{staged_=false;return graph_&&graph_->publishActualState(actual);}
 Status stage(const lfo_words::Resources& resources,Context& context,Stereo& audio)noexcept{staged_=false;if(!graph_||!scratch_)return Status::uninitialized;const auto status=graph_->process(*scratch_,resources,context,audio);staged_=status==Status::applied;return status;}
 void commit()noexcept{if(staged_){scratch_->commitMemory();graph_.swap(scratch_);staged_=false;}}const Graph* graph()const noexcept{return graph_.get();}
 const Graph* stagedGraph()const noexcept{return staged_?scratch_.get():nullptr;}
 void swap(Owner& o)noexcept{graph_.swap(o.graph_);scratch_.swap(o.scratch_);std::swap(staged_,o.staged_);}
private:
 std::unique_ptr<Graph> graph_,scratch_;bool staged_=false;
};
} // namespace virion::ti2::classic_delay
