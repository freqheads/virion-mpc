#pragma once
#include "ti2_tape_delay_word.hpp"
#include "ti2_raw511_late_delay.hpp"
namespace virion::ti2::tape_delay {
using Allocation=raw511_late_delay::Allocation;
using Memory=resource_completion::HeapWords;
using Journal=rt::FixedWriteJournal<Word,unsigned,512>;
struct Clear {unsigned first=0,count=0;};
struct Reader {Word previousDelay=0,previousOutput=0;};
enum class ReadEvent {activity,delay,outputHistory};
struct NoReadEvents {bool operator()(ReadEvent,Word)const noexcept{return true;}};
struct ReadEffects {bool retuned=false;Word x0E=0,y34=0,y35=0;};
// P5C1D3/P5C30D operate on the same original X/Y external aperture. Address
// corrections retain neighboring cells and all writes remain transaction-local.
class MemoryVisit final {
public:
 bool restore(const Allocation& actual,bool actualNonNull=false)noexcept{auto checked=actual;if(actualNonNull&&!checked.identity)checked.identity=1;if(!checked.valid())return false;allocation_=actual;present_=actual.identity||actualNonNull;return true;}
 template<class Earlier> bool begin(Memory actual,const Earlier& earlier)noexcept{memory_=actual;writes_.clear();clears_={};return refresh(earlier);}
 bool begin(Memory actual)noexcept{return begin(actual,[](unsigned)->std::optional<Word>{return {};});}
 const Allocation& allocation()const noexcept{return allocation_;}
 const Journal& writes()const noexcept{return writes_;}
 const auto& clears()const noexcept{return clears_;}
 std::optional<Word> staged(unsigned at)const noexcept {
  if(const auto w=writes_.latest(at))return w;
  for(auto range:clears_)if(range.count&&at>=range.first&&at-range.first<range.count)return 0;return {};
 }
 template<class Earlier> std::optional<Word> at(unsigned address,const Earlier& earlier)const noexcept {
  if(const auto w=staged(address))return w;if(const auto w=earlier(address))return w;
  if(!memory_.contains(address,1)||!word(memory_.at(address)))return {};return memory_.at(address);
 }
 static bool advance(unsigned& at,Word n,unsigned modulus,rt::AddressDirection direction=rt::AddressDirection::add)noexcept {
  unsigned mask=1;while(mask<=modulus)mask<<=1;--mask;
  const auto next=rt::advanceCircularAddress24(at,n,{modulus+1,mask},direction);if(!next)return false;at=*next;return true;
 }
 bool store(unsigned at,Word sample)noexcept{return word(sample)&&memory_.contains(at,1)&&writes_.stage(at,sample);}
 // P5C38D rising clear: no asynchronous allocation/DMA completion is inferred.
 bool clear(Word active,Word& previous,Word cpu55248,Word originalR1)noexcept {
  if(!word(active)||!word(previous)||!word(cpu55248)||!word(originalR1))return false;
  const auto old=previous;previous=active;if(old>=active||cpu55248>0x400000||!originalR1)return true;
  if(!present_)return false;
  const auto& d=allocation_.descriptor;
  for(unsigned bank=0;bank<2;++bank){const unsigned i=bank*4;if(bank&&!d[4])continue;const auto first=unsigned(d[i+2])&0xffffffu;const auto count=unsigned(d[i+3]);if(!memory_.contains(first,count))return false;clears_[bank]={first,count};}
  return true;
 }
 template<class Earlier,class Output,std::size_t Capacity,class Events=NoReadEvents> bool readTo(Reader& history,Word target,Word& activity,std::array<Word,Capacity>& output,const Earlier& earlier,unsigned frames,Word actualShiftY21,const Output& publish,ReadEffects* effects=nullptr,const Events& stateEvents={})const noexcept {
  if(frames<2||frames>128||frames>Capacity||(frames&1)||!word(actualShiftY21))return false;
  if(effects)*effects={};
  if(!allocation_.valid()||!word(history.previousDelay)||!word(history.previousOutput)||!word(target)||!word(activity))return false;
  activity=std::max(activity,transfer(floor(I(history.previousDelay)*unit,7)+I(0x89d)*unit));
  if(!stateEvents(ReadEvent::activity,activity))return false;
  if(!present_){history.previousDelay=target;if(!stateEvents(ReadEvent::delay,target))return false;for(unsigned i=0;i<frames;++i){output[i]=0;if(!publish(i,0))return false;}return true;}
  auto old=history.previousDelay?history.previousDelay:target;auto delta=I(target)-old;history.previousDelay=target;if(!stateEvents(ReadEvent::delay,target))return false;
  const auto& d=allocation_.descriptor;unsigned bank=0;
  if(old>=0x3f8000){
   if(d[4]){bank=4;old-=0x3f0000;}
   // P5C1EA loads the bank pointer into A, replacing the delay delta.
   // With no second bank its zero selects P5C234's constant reader.
   else delta=0;
  }
  const auto modulus=unsigned(d[bank+1]);auto phase=wrap(I(d[bank+3])*unit-2*I(old)*65536);I change=delta;
  if(phase<0){phase=0;change=0;}
  const auto coefficient=transfer(floor(shift(I(0x400000)*unit,1),unsigned(actualShiftY21)&63u));
  const auto increment=2*change*coefficient;
  auto last=history.previousOutput;
  if(delta==0){
   unsigned cursor=unsigned(d[bank])&0xffffffu;if(!advance(cursor,transfer(phase),modulus))return false;
   const auto fraction=Word((std::uint64_t(phase)&0xffffffu)>>1);auto a=at(cursor,earlier);if(!a||!advance(cursor,1,modulus))return false;
   auto b=at(cursor,earlier);if(!b||!advance(cursor,1,modulus))return false;
   for(unsigned i=0;i<frames;++i){last=rounded(I(*a)*unit+2*I(fraction)*(I(*b)-last));output[i]=last;a=b;if(i+1<frames){b=at(cursor,earlier);if(!b||!advance(cursor,1,modulus))return false;}if(i+1==frames){history.previousOutput=last;if(!stateEvents(ReadEvent::outputHistory,last))return false;}if(!publish(i,last))return false;}
  }else {
   if(effects){effects->retuned=true;effects->x0E=coefficient;}
   phase=wrap(phase-increment);std::array<unsigned,2> cursors{{unsigned(d[bank])&0xffffffu,unsigned(d[bank])&0xffffffu}};if(!advance(cursors[1],1,modulus))return false;
   struct Pair {Word first=0,second=0,fraction=0;};
   const auto prepare=[&](unsigned i,Pair& pair){
    const auto offset=transfer(phase);phase=classic_delay::high(phase,unsigned(raw(floor(phase,24)))<<1);phase=floor(phase,1);pair.fraction=raw(phase);if(effects){if(i%2)effects->y35=pair.fraction;else effects->y34=pair.fraction;}phase=shift(phase,1);phase=classic_delay::high(phase,(unsigned(raw(floor(phase,24)))&0xffffffu)>>1);auto& cursor=cursors[i%2];if(!advance(cursor,offset,modulus))return false;
    const auto a=at(cursor,earlier);if(!a||!advance(cursor,1,modulus))return false;const auto b=at(cursor,earlier);if(!b||!advance(cursor,1,modulus)||!advance(cursor,offset,modulus,rt::AddressDirection::subtract))return false;
    pair.first=*a;pair.second=*b;phase=wrap(phase-increment);return true;
   };
   Pair pair;if(!prepare(0,pair))return false;
   for(unsigned i=0;i<frames;++i){
    last=rounded(I(pair.first)*unit+2*I(pair.fraction)*(I(pair.second)-last));output[i]=last;
    // Original P5C219..224 prefetches the following pair before publishing
    // this output. The ordering matters when the destination aliases a ring.
    if(i+1<frames&&!prepare(i+1,pair))return false;
    if(i+1==frames){history.previousOutput=last;if(!stateEvents(ReadEvent::outputHistory,last))return false;}if(!publish(i,last))return false;
   }
  }
  history.previousOutput=last;return true;
 }
 template<class Earlier,std::size_t Capacity> bool read(Reader& history,Word target,Word& activity,std::array<Word,Capacity>& output,const Earlier& earlier,unsigned frames=64,Word actualShiftY21=13)const noexcept {
  return readTo(history,target,activity,output,earlier,frames,actualShiftY21,[](unsigned,Word){return true;});
 }
 // Logical numerical Tape input retains the existing64-word contract. Actual
 // buffer-address joins use writeFrom/writeSignalFrom and supply the two
 // observed pipeline-prefetch tail words rather than inventing neighbors.
 template<class Earlier,std::size_t Capacity> bool write(const std::array<Word,Capacity>& audio,const Earlier& earlier,unsigned frames=64)noexcept {
  return writeSource([&](unsigned i)->std::optional<Word>{if(i>=audio.size())return {};return audio[i];},earlier,frames,false,false);
 }
 template<class Input,class Earlier> bool writeFrom(const Input& input,const Earlier& earlier,unsigned frames)noexcept{return writeSource(input,earlier,frames,false,true);}
 template<class Input,class Earlier> bool writeSignalFrom(const Input& input,const Earlier& earlier,unsigned frames)noexcept{return writeSource(input,earlier,frames,true,true);}
 void commit()noexcept{for(auto range:clears_)for(unsigned i=0;i<range.count;++i)memory_.at(range.first+i)=0;for(std::size_t i=0;i<writes_.size();++i){const auto* e=writes_.at(i);memory_.at(e->address)=e->value;}writes_.clear();clears_={};memory_={};}
private:
 template<class Input,class Earlier> bool writeSource(const Input& input,const Earlier& earlier,unsigned frames,bool signal,bool requireTail)noexcept {
  if(frames<2||frames>128||(frames&1)||!refresh(earlier)||!allocation_.valid())return false;
  if(!present_)return true;
  auto& d=allocation_.descriptor;unsigned cursor=unsigned(d[0])&0xffffffu;
  auto modulus=unsigned(d[1]);std::array<Word,2> pending{};
  for(unsigned i=0;i<2;++i){const auto sample=input(i);if(!sample||!word(*sample))return false;pending[i]=*sample;}
  if(signal){if(!advance(cursor,Word(frames),modulus))return false;d[0]=Word(cursor);if(memory_.contains(allocation_.identity,8)&&!store(allocation_.identity,d[0]))return false;}
  for(unsigned i=0;i<frames;++i){if(!store(cursor,pending[i%2])||!advance(cursor,1,modulus))return false;std::optional<Word> following;if(requireTail||i+2<frames){following=input(i+2);if(!following||!word(*following))return false;}if(following)pending[i%2]=*following;}
  if(!signal){d[0]=Word(cursor);if(memory_.contains(allocation_.identity,8)&&!store(allocation_.identity,d[0]))return false;}
  if(!refresh(earlier))return false;
  if(d[4]){
   modulus=unsigned(d[1]);if(!advance(cursor,Word(32256+frames),modulus,rt::AddressDirection::subtract))return false;
   std::array<Word,2> first{};for(unsigned i=0;i<2;++i){const auto sample=at(cursor,earlier);if(!sample||!advance(cursor,1,modulus))return false;first[i]=*sample;}
   unsigned second=unsigned(d[4])&0xffffffu;
   if(signal){if(!advance(second,Word(frames),unsigned(d[5])))return false;d[4]=Word(second);if(memory_.contains(allocation_.identity,8)&&!store(allocation_.identity+4,d[4]))return false;}
   for(unsigned i=0;i<frames;++i){if(!store(second,first[i%2])||!advance(second,1,unsigned(d[5])))return false;const auto following=at(cursor,earlier);if(!following||!advance(cursor,1,modulus))return false;first[i%2]=*following;}
   if(!signal){d[4]=Word(second);if(memory_.contains(allocation_.identity,8)&&!store(allocation_.identity+4,d[4]))return false;}
  }
  return refresh(earlier);
 }
 template<class Earlier> bool refresh(const Earlier& earlier)noexcept {
  if(allocation_.identity&&!memory_.contains(allocation_.identity,8)&&std::uint64_t(allocation_.identity)<std::uint64_t(memory_.base)+memory_.count&&std::uint64_t(allocation_.identity)+8>memory_.base)return false;
  if(allocation_.identity&&memory_.contains(allocation_.identity,8)){for(unsigned i=0;i<8;++i){const auto w=at(allocation_.identity+i,earlier);if(!w)return false;allocation_.descriptor[i]=*w;}}
  auto checked=allocation_;if(present_&&!checked.identity)checked.identity=1;return checked.valid();
 }
 Allocation allocation_{};bool present_=false;Memory memory_{};Journal writes_{};std::array<Clear,2> clears_{};
};
} // namespace virion::ti2::tape_delay
