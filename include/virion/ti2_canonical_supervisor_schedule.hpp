#pragma once

#include "ti2_canonical_program_fx.hpp"
#include "ti2_canonical_voice_schedule.hpp"

namespace virion::ti2::canonical_supervisor_schedule {
namespace supervisor=canonical_program_supervisor;
namespace voices=canonical_voice_schedule;
using supervisor::Registers;
using supervisor::Journal;
using supervisor::Status;
using supervisor::Word;
using ReturnStack=canonical_registers::ReturnStack;

enum class Stage {begin,select,control,voice,extraSelect,extraWork,extraFinish,
                  retainedAudioSelect,audio,account,complete};
struct Cursor {
 Stage stage=Stage::begin;
 bool fetch=true;
 unsigned entry=0xde0,visits=0,program=0;
 Word identity=0;
 voices::Cursor voice{};
 voices::work::Cursor extra{};
};
struct Result : supervisor::Result {
 unsigned compiledSources=0;
 bool workReturned=false;
 // Valid only after publishing this step's complete journal. The allocation's
 // RAM stays under the original deferred resource owner until reclamation.
 std::optional<canonical_program_cleanup::RetiredProgram> retiredProgram=std::nullopt;
};

// Original DE0 through its cache frontier at P53859, or P545FE from its
// post-cache entry back to P5385F. Each step publishes on the executing bank
// before the next. The caller supplies the actual plans, code and entry stack.
template<class Read,class Code,class Original,class Plans,class Voice,class Work>
Result step(Cursor& cursor,Registers& registers,const Read& read,const Code& code,
            const Original& authentic,Journal& writes,const Plans& findPlan,const Voice& voice,
            const Work& work,const ReturnStack& outerStack,unsigned loopAddress,unsigned arithmeticMode,
            unsigned visitBudget=32768)noexcept {
 if(!visitBudget||!voices::work::detail::valid(registers)||cursor.stage>=Stage::complete||
    (cursor.entry!=0xde0&&cursor.entry!=0x545fe)||
    !outerStack.valid()||outerStack.size>=63||loopAddress>0xffffffu||
    arithmeticMode>0xffffffu||(arithmeticMode&0x326c00u))return {{Status::invalidInput}};
 auto next=cursor;
 const bool retained=next.entry==0x545fe;
 if(!retained&&next.stage>=Stage::extraSelect&&next.stage<=Stage::retainedAudioSelect)
  return {{Status::invalidSequence}};
 Result result;
 const auto complete=[&](unsigned destination){
  next.stage=Stage::complete;result.nextEntry=destination;
 };
 const auto voiceStatus=[](voices::Status status,unsigned endpoint){
  using V=voices::Status;
  return Result{{status==V::missingWord?Status::missingWord:status==V::invalidAddress?Status::invalidAddress:
                 status==V::capacity?Status::capacity:Status::unsupportedGraph,endpoint}};
 };
 if(next.stage>Stage::select){
  const auto get=[&](unsigned at){
   const auto current=writes.latest(wave_cache::key(wave_cache::Space::x,at));
   return current?current:read(wave_cache::Space::x,at);
  };
  const auto active=get(0x54132),identity=get(0x1f3a);
  if(!active||!identity)return {{Status::missingWord}};
  if(!next.program||*active!=Word(next.program)||*identity!=next.identity)return {{Status::invalidSequence}};
 }
 if(next.stage==Stage::begin){
  if(next.visits||next.program||!next.fetch)return {{Status::invalidInput}};
  if(!retained)registers.r[1]=0;
  next.stage=Stage::select;
 }else if(next.stage==Stage::select||next.stage==Stage::account||next.stage==Stage::extraSelect||
          next.stage==Stage::extraFinish||next.stage==Stage::retainedAudioSelect){
  auto q=registers;
  auto pending=writes;
  supervisor::Reject dependencies;
  supervisor::Machine<Read,Journal,supervisor::Reject> machine{read,pending,q,dependencies};
  machine.setContext(&outerStack,loopAddress);
  if(next.stage==Stage::select){
   if(next.visits>=visitBudget)return {{Status::invalidSequence,next.entry}};
   ++next.visits;
   using Visit=supervisor::ProgramVisit;
   const auto selected=retained?(machine.selectRetainedProgram()?Visit::selected:Visit::cache):
      machine.scheduleProgramVisit(next.fetch);
   if(selected==Visit::selected){
    next.program=program_context::bits(machine.get(0x54132));
    next.identity=machine.get(0x1f3a);
    next.voice={};
    next.stage=Stage::control;
   }else if(selected==Visit::cache){
    complete(retained?0x5385f:0x53859);
   }
  }else if(next.stage==Stage::extraSelect){
   if(machine.beginExtraWork()){
    next.extra=voices::work::Cursor::forTransition();next.stage=Stage::extraWork;
   }else next.stage=Stage::retainedAudioSelect;
  }else if(next.stage==Stage::extraFinish){
   machine.finishExtraWork();next.stage=Stage::retainedAudioSelect;result.workReturned=true;
  }else if(next.stage==Stage::retainedAudioSelect){
   if(machine.beginRetainedAudio())next.stage=Stage::audio;
   else complete(0x5385f);
  }else if(retained){
   machine.within(0x54622,[&](){machine.account();return machine.good();});
   complete(0x5385f);
  }else{
   machine.within(0xdff,[&](){machine.finishProgramVisit();return machine.good();});
   next.program=0;
   next.stage=Stage::select;
  }
  const auto applied=machine.result();
  if(!applied)return {applied};
  if(cursor.stage==Stage::select)result.retiredProgram=machine.retiredProgram;
  registers=q;
  writes=pending;
 }else{
  const auto* plan=findPlan(next.program,next.identity);
  if(!plan||!plan->prepared||plan->program!=next.program||plan->identity!=next.identity)
   return {{Status::unsupportedGraph}};
  if(next.stage==Stage::voice){
   voices::Result current;
   const auto applied=voice(next.voice,*plan,registers,read,code,writes,current);
   if(applied!=voices::Status::applied)return voiceStatus(applied,0xe8e);
   result.compiledSources=current.compiledSources;
   result.workReturned=current.workReturned;
   if(current.complete)next.stage=retained?Stage::extraSelect:Stage::audio;
  }else if(next.stage==Stage::extraWork){
   voices::work::Result current;
   const auto applied=work(next.extra,*plan,registers,read,code,writes,current);
   if(applied!=voices::Status::applied)return voiceStatus(applied,0xf51);
   result.compiledSources=current.compiledSources;
   if(current.complete)next.stage=Stage::extraFinish;
  }else{
   const bool control=next.stage==Stage::control;
   auto stack=outerStack;
   for(unsigned i=stack.size;i>0;--i)stack.top[i]=stack.top[i-1];
   stack.top[0]=control?(retained?0x54617:0xdf9):(retained?0x54620:0xdfd);
   ++stack.size;
   using Entry=canonical_program_fx::Entry;
   using Scope=canonical_compiled_fx::DispatchScope;
   const auto applied=canonical_program_fx::process(control?Entry::controlE04:Entry::audioE65,
       *plan,arithmeticMode,registers,read,code,authentic,writes,&stack,loopAddress,1024,
       control?Scope::entireGraph:Scope::reachedNodes);
   if(!applied)return {applied};
   next.stage=control?Stage::voice:Stage::account;
  }
 }
 cursor=next;
 return result;
}
} // namespace virion::ti2::canonical_supervisor_schedule
