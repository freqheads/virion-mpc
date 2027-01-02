#pragma once
#include "ti2_canonical_clock.hpp"
#include "ti2_canonical_retirement.hpp"
#include "ti2_chorus_filter_buffer.hpp"
namespace virion::ti2::canonical_fixed_filter_nodes {
using Word=wave_cache::Word;using Space=wave_cache::Space;using Journal=program_context::Journal;
enum class Entry:unsigned {firstOrder=0x59525,firstOrderAdd=0x59587,biquad=0x596a1,scaledBiquad=0x59725};
enum class Status {applied,invalidInput,missingWord,invalidAddress,capacity,unsupportedAddressing,unsupportedOverlap};
struct Context {unsigned r3=0;std::array<unsigned,4> modifiers{};};
using BiquadTerminal=modern_chorus::filter_buffer::BiquadTerminal;
struct Result {unsigned r3=0,nextEntry=0,frames=0,source=0,destination=0;std::array<Word,2> firstOrderTerminal{};};
namespace detail {
inline Status convert(canonical_clock::Status s)noexcept{using S=canonical_clock::Status;return s==S::applied?Status::applied:s==S::missingWord?Status::missingWord:s==S::invalidAddress?Status::invalidAddress:s==S::capacity?Status::capacity:Status::invalidInput;}
inline bool overlap(unsigned a,unsigned n,unsigned b,unsigned m)noexcept{return a<b+m&&b<a+n;}
}
// Actual first-order/ordinary/scaled audio nodes. Arguments and retained state
// come from their canonical constructor records, coefficients from current
// Y38..3C, and geometry from Y26/Y27. Output contract is RAM and continuation,
// not the original firmware's complete volatile registers or condition flags.
// Linear M0..3, ordinary arithmetic, and buffers disjoint from the record
// are explicit preconditions. Partial buffer overlap uses the maintained
// original prefetch/re-read schedule, including first-order wet-add nodes.
// Audio final images may coalesce here; outer control journals retain order.
template<class Read,class Writes=Journal>Status process(Entry entry,const Context& context,const Read& read,Writes& writes,Result& result,BiquadTerminal* terminal=nullptr)noexcept{
 if(entry!=Entry::firstOrder&&entry!=Entry::firstOrderAdd&&entry!=Entry::biquad&&entry!=Entry::scaledBiquad)return Status::invalidInput;
 for(auto m:context.modifiers){if(m>0xffffffu)return Status::invalidInput;if((m&0xffffu)!=0xffffu)return Status::unsupportedAddressing;}
 const bool first=entry==Entry::firstOrder||entry==Entry::firstOrderAdd;
 const unsigned histories=first?2:entry==Entry::biquad?4:6,total=histories+3;
 if(context.r3>0xbffffu||total>0xc0000u-context.r3)return Status::invalidAddress;
 const auto backing=[&](Space s,unsigned at)->std::optional<Word>{const auto key=canonical_bus::key(s,at);if(!key)return {};if(auto v=writes.latest(*key))return v;return read(s,at);};
 dsp_lab::runtime::LatestWriteJournal<Word,unsigned,1024> image;canonical_clock::detail::IO<decltype(backing),decltype(image)> io{backing,image};
 const auto get=[&](Space s,unsigned at){return io.get(s,at);};const auto bits=[](Word w){return unsigned(w)&0xffffffu;};
 const auto count=get(Space::y,0x26),offset=get(Space::y,0x27);
 if(io.status!=canonical_clock::Status::applied)return detail::convert(io.status);
 if(count<0||count>255)return Status::invalidInput;const unsigned frames=2*(unsigned(count)+1);
 const unsigned baseSource=bits(get(Space::x,context.r3)),baseDestination=bits(get(Space::x,context.r3+1));
 const auto source64=std::int64_t(baseSource)+offset,destination64=std::int64_t(baseDestination)+offset;
 if(io.status!=canonical_clock::Status::applied)return detail::convert(io.status);
 if(source64<0||destination64<0||source64>0xc0000-frames||destination64>0xc0000-frames)return Status::invalidAddress;
 const unsigned source=unsigned(source64),destination=unsigned(destination64);
 if(detail::overlap(destination,frames,context.r3,total)||detail::overlap(source,frames,context.r3,total))return Status::unsupportedOverlap;
 std::array<Word,5> coefficients{};
 for(unsigned i=0;i<(first?3u:5u);++i)coefficients[i]=get(Space::y,0x38+i);
 // First-order kernels never read Y3B/Y3C; unused local slots remain neutral.
 const auto readX=[&](unsigned at){return io.read(Space::x,at);};
 const auto storeX=[&](unsigned at,Word value){io.put(Space::x,at,value);return io.status==canonical_clock::Status::applied;};
 modern_chorus::filter_buffer::Result node;BiquadTerminal nextTerminal;
 const unsigned descriptor=entry==Entry::firstOrder?0x5951f:entry==Entry::firstOrderAdd?0x59581:entry==Entry::biquad?0x5969b:0x5971f;
 const bool applied=modern_chorus::filter_buffer::run(descriptor,context.r3,frames,offset,coefficients,readX,storeX,node,terminal?&nextTerminal:nullptr);
 if(io.status!=canonical_clock::Status::applied)return detail::convert(io.status);
 if(!applied)return Status::invalidInput;
 auto pending=writes;for(unsigned i=0;i<image.size();++i){const auto&e=*image.at(i);if(!pending.stage(e.address,e.value))return Status::capacity;}
 writes=pending;result={node.recordEnd,node.continuation,frames,source,destination,node.firstOrderTerminal};
 if(terminal)*terminal=nextTerminal;return Status::applied;
}

// Full represented P596A1 state for a real threaded visit. Reuse the same
// paired audio, prefetch and overlap semantics as the register-free API.
template<class Read,class Writes=Journal>
Status processBiquad(unsigned mode,canonical_registers::State& registers,const Read& read,Writes& writes,
                     const canonical_registers::ReturnStack* stack)noexcept {
 if(mode>0xffffffu||(mode&0x326c00u)||!stack||!stack->valid()||stack->size>61)return Status::invalidInput;
 canonical_retirement::detail::Visit<Read,Writes> entry{read,writes,registers};
 if(!entry.valid())return Status::invalidInput;
 const Context context{registers.r[3],{registers.m[0],registers.m[1],registers.m[2],registers.m[3]}};
 Result result;BiquadTerminal terminal;
 const auto status=process(Entry::biquad,context,read,writes,result,&terminal);
 if(status!=Status::applied)return status;

 registers.r[1]=result.source+result.frames-1;registers.r[2]=result.destination+result.frames;
 registers.r[3]=result.r3;registers.r[5]=result.nextEntry;registers.r[6]=0x3b;
 registers.n[0]=result.frames/2-1;registers.n[1]=registers.n[2]=unsigned(terminal.prefix)&0xffffffu;
 registers.n[3]=4;registers.n[6]=2;registers.m[6]=registers.m[0];
 registers.x0=terminal.lastSource;registers.x1=terminal.previousOutput;registers.y0=terminal.previousSource;
 registers.a=terminal.a;registers.b=terminal.b;
 return Status::applied;
}
}
