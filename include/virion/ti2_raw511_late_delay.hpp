#pragma once
#include "ti2_resource_completion.hpp"
#include <dsp_lab/runtime_addressing.hpp>
#include <dsp_lab/runtime_memory.hpp>
namespace virion::ti2::raw511_late_delay {
using Word=std::int32_t;using I=std::int64_t;using Memory=resource_completion::HeapWords;
using Stereo=std::array<std::array<Word,64>,2>;
namespace rt=dsp_lab::runtime;
inline bool word(Word w)noexcept{return resource_completion::word(w);}
inline Word transfer(I a)noexcept{return rt::floorShiftClampI64x2<24,24>({a,0})[0];}
inline constexpr Word secondaryOrigin=0x3f0000,secondaryThreshold=0x3f8000;
inline constexpr I unit=0x1000000;
inline constexpr int mirrorDisplacement=secondaryOrigin>>7;
inline I activityAccumulator(Word delay)noexcept {
 return rt::detail::floorShiftI64<7>(I(delay)*unit)+I(0x89d)*unit;
}
inline I nearestAccumulator(Word count,Word delay)noexcept {
 return std::max(I{0},I(count)*unit-2*I(delay)*65536);
}
// P565AC: actual executing DSP Y45 and dispatched Y0; not host milliseconds.
struct Produced {Word capacity=0,delay=0;};
inline std::optional<Produced> produce(Word rateY45,Word receiverY0)noexcept {
 if(!word(rateY45)||!word(receiverY0))return {};
 const auto capacity=transfer(256*I(rateY45)*0x6400);
 return Produced{capacity,transfer(2*I(capacity)*receiverY0)};
}
// Eight actual P5C3EA allocation descriptor words. The pointer cell may be
// zero after genuine allocation failure. Construction does not manufacture
// payloads, DMA completion, descriptor identity, or allocator success.
struct Allocation {
 unsigned identity=0;std::array<Word,8> descriptor{};
 bool valid()const noexcept {
  if(identity>0xffffff)return false;for(auto w:descriptor)if(!word(w))return false;
  if(!identity)return true;
  if(descriptor[1]<1||descriptor[1]>32765||descriptor[3]!=descriptor[1]+1)return false;
  // Single-bank P5C3EA leaves words5..7 untouched in the actual heap.
  if(descriptor[4]&&(descriptor[1]!=32765||descriptor[5]<1||descriptor[5]>32765||descriptor[7]!=descriptor[5]+1))return false;
  return true;
 }
};
struct State {std::array<Allocation,2> channels{};bool valid()const noexcept{return channels[0].valid()&&channels[1].valid();}};
struct Context {
 Word activity1F48=0;
 Memory memory{};
 // Exact current vector geometry from Y22/25/26/27. MAIN's Single endpoint
 // has 64 words,32 writer pairs,31 reader pairs,zero prefix displacement.
 Word framesY22=64,writerPairsY25=32,readerPairsY26=31,prefixY27=0;
 bool valid()const noexcept{return word(activity1F48)&&framesY22==64&&writerPairsY25==32&&readerPairsY26==31&&prefixY27==0&&memory.contains(memory.base,memory.count);}
};
using Journal=rt::FixedWriteJournal<Word,unsigned,260>;
enum class Status {applied,invalidInput,missingMemory};
// Exact writer/readers visit one channel in MAIN order. All external stores
// are staged; shared ring aliases see the most recent earlier store.
class Transaction final {
public:
 bool restore(const State& actual)noexcept{if(!actual.valid())return false;state_=actual;ready_=true;return true;}
 const State& state()const noexcept{return state_;}
 const Journal& writes()const noexcept{return writes_;}
 template<class Earlier> Status process(Transaction& next,Context& actual,Word delay,Stereo& audio,const Earlier& earlier)const noexcept {
  auto context=actual;auto result=audio;
  if(&next==this||!ready_||!state_.valid()||!context.valid()||!word(delay))return Status::invalidInput;
  for(const auto& ch:result)for(auto w:ch)if(!word(w))return Status::invalidInput;
  next=*this;next.writes_.clear();next.memory_=context.memory;
  const auto read=[&](unsigned at)->std::optional<Word>{if(const auto w=next.writes_.latest(at))return w;if(const auto w=earlier(at))return w;if(!context.memory.contains(at,1)||!word(context.memory.at(at)))return {};return context.memory.at(at);};
  const auto store=[&](unsigned at,Word w){return context.memory.contains(at,1)&&next.writes_.stage(at,w);};
  // The AGU alignment mask is nextPow2(modulus+1)-1, not an arbitrary
  // repeated modulo. The firmware allocator provides this alignment.
  const auto move=[&](unsigned& at,Word n,unsigned modulus,rt::AddressDirection direction=rt::AddressDirection::add){
   unsigned mask=1;while(mask<=modulus)mask<<=1;--mask;
   const auto result=rt::advanceCircularAddress24(at,n,{modulus+1,mask},direction);
   if(!result)return false;at=*result;return true;
  };
  for(unsigned ch=0;ch<2;++ch){
   auto& allocation=next.state_.channels[ch];auto& d=allocation.descriptor;
   const auto identity=allocation.identity;
   const bool physicalDescriptor=identity&&context.memory.contains(identity,8);
   if(identity&&!physicalDescriptor&&std::uint64_t(identity)<std::uint64_t(context.memory.base)+context.memory.count&&std::uint64_t(identity)+8>context.memory.base)return Status::missingMemory;
   if(physicalDescriptor){for(unsigned i=0;i<8;++i){const auto w=read(identity+i);if(!w)return Status::missingMemory;d[i]=*w;}if(!allocation.valid())return Status::invalidInput;}
   const auto publishDescriptor=[&](unsigned index){return !physicalDescriptor||store(identity+index,d[index]);};
   if(allocation.identity){
    unsigned cursor=unsigned(d[0])&0xffffffu;const unsigned modulus=unsigned(d[1]);
    if(!move(cursor,64,modulus))return Status::invalidInput;d[0]=Word(cursor);if(!publishDescriptor(0))return Status::missingMemory;
    for(unsigned i=0;i<64;++i){if(!store(cursor,result[ch][i])||!move(cursor,1,modulus))return Status::missingMemory;}
    if(d[4]){
     if(!move(cursor,mirrorDisplacement+64,modulus,rt::AddressDirection::subtract))return Status::invalidInput;
     unsigned second=unsigned(d[4])&0xffffffu;
     if(!move(second,64,unsigned(d[5])))return Status::invalidInput;d[4]=Word(second);if(!publishDescriptor(4))return Status::missingMemory;
     for(unsigned i=0;i<64;++i){const auto sample=read(cursor);if(!sample||!store(second,*sample)||!move(cursor,1,modulus)||!move(second,1,unsigned(d[5])))return Status::missingMemory;}
    }
   }
   context.activity1F48=std::max(context.activity1F48,transfer(activityAccumulator(delay)));
   if(!allocation.identity){result[ch].fill(0);continue;}
   if(physicalDescriptor){for(unsigned i=0;i<8;++i){const auto w=read(identity+i);if(!w)return Status::missingMemory;d[i]=*w;}if(!allocation.valid())return Status::invalidInput;}
   unsigned selected=0;Word target=delay;if(delay>=secondaryThreshold&&d[4]){selected=4;target-=secondaryOrigin;}
   const auto accumulator=nearestAccumulator(d[selected+3],target);
   const auto offset=rt::roundShiftEvenClampI64x2<24,24,rt::IntegerTransferBackend::portable>({accumulator,0})[0];
   unsigned cursor=unsigned(d[selected])&0xffffffu;const unsigned modulus=unsigned(d[selected+1]);
   if(!move(cursor,offset,modulus))return Status::invalidInput;
   for(unsigned i=0;i<64;++i){const auto sample=read(cursor);if(!sample||!move(cursor,1,modulus))return Status::missingMemory;result[ch][i]=*sample;}
  }
  actual=context;audio=result;return Status::applied;
 }
 Status process(Transaction& next,Context& c,Word delay,Stereo& audio)const noexcept{return process(next,c,delay,audio,[](unsigned)->std::optional<Word>{return {};});}
 void commit()noexcept{for(std::size_t i=0;i<writes_.size();++i){const auto* e=writes_.at(i);memory_.at(e->address)=e->value;}writes_.clear();memory_={};}
private:State state_{};bool ready_=false;Journal writes_{};Memory memory_{};
};
} // namespace virion::ti2::raw511_late_delay
