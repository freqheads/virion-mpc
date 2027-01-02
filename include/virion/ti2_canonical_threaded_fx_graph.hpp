#pragma once
#include "ti2_canonical_shared_lfo_frame.hpp"
#include "ti2_canonical_eq_phaser_frame.hpp"
#include "ti2_canonical_reverb_frame.hpp"
#include "ti2_canonical_postmix.hpp"
#include "ti2_canonical_main_output_nodes.hpp"
#include "ti2_canonical_main_raw511.hpp"
#include "ti2_canonical_fractional_delay.hpp"
#include "ti2_canonical_delay_controls.hpp"
#include "ti2_canonical_tape_scalars.hpp"
#include "ti2_canonical_tape_arithmetic.hpp"
#include "ti2_canonical_tape_gates.hpp"
#include "ti2_canonical_tape_saturation.hpp"
#include "ti2_canonical_fixed_filter_nodes.hpp"
#include "ti2_canonical_filterbank_nodes.hpp"
#include "ti2_canonical_tape_controls.hpp"
#include "ti2_canonical_tape_saturation_audio.hpp"
#include "ti2_canonical_tape_color.hpp"
#include "ti2_canonical_tape_color_coefficients.hpp"
#include "ti2_canonical_tape_color_filter.hpp"
#include "ti2_canonical_tape_branch.hpp"
#include "ti2_canonical_default_graphs.hpp"
#include "ti2_canonical_matrix_frame.hpp"
#include "ti2_canonical_receiver_services.hpp"
namespace virion::ti2::canonical_threaded_fx_graph {
using namespace canonical_program_supervisor;
using ReturnStack=canonical_registers::ReturnStack;
struct Result:canonical_program_supervisor::Result {
 unsigned nodes=0;bool excludedExternalInput=false;
 Result(Status s=Status::applied,unsigned endpoint=0,unsigned next=0,unsigned count=0,bool excluded=false)noexcept:canonical_program_supervisor::Result{s,endpoint,next},nodes(count),excludedExternalInput(excluded){}
};
inline constexpr bool supports(unsigned entry)noexcept {
 for(const auto& spec:canonical_fx_code::specs)if(spec.source==entry)return true;
 return false;
}
namespace detail {
inline Status convert(canonical_clock::Status s)noexcept{using S=canonical_clock::Status;return s==S::applied?Status::applied:s==S::missingWord?Status::missingWord:s==S::capacity?Status::capacity:s==S::invalidAddress?Status::invalidAddress:s==S::unsupportedCall||s==S::unsupportedEntry?Status::unsupportedCall:Status::invalidInput;}
inline canonical_clock::Status clockStatus(Status s)noexcept{return s==Status::applied?canonical_clock::Status::applied:s==Status::missingWord?canonical_clock::Status::missingWord:s==Status::capacity?canonical_clock::Status::capacity:s==Status::invalidAddress||s==Status::unsupportedAddressing?canonical_clock::Status::invalidAddress:s==Status::unsupportedCall||s==Status::unsupportedEntry||s==Status::unsupportedGraph?canonical_clock::Status::unsupportedCall:canonical_clock::Status::invalidInput;}
template<class Calls>struct ReceiverCalls {
 Calls* actual;Status* failure=nullptr;
 template<class Read,class Writes>bool operator()(unsigned entry,Registers&r,const Read&read,Writes&w,const ReturnStack*stack=nullptr,std::optional<unsigned>la=std::nullopt)const noexcept{const auto status=canonical_registers::callReceiver(*actual,entry,r,read,w,stack,la);if(failure&&status!=Status::applied)*failure=status;return status==Status::applied;}
};
template<class Calls>struct FlushCalls {
 Calls* actual;Status* failure=nullptr;
 template<class Read,class Writes>bool operator()(unsigned entry,Registers&r,const Read&read,Writes&w,const ReturnStack*stack)const noexcept{
  // Actual CB4 is reached inside the original51AAC DO, whose LA is51AC8.
  if(entry!=0xcb4||!stack)return false;const auto status=canonical_registers::callReceiver(*actual,entry,r,read,w,stack,0x51ac8);if(failure&&status!=Status::applied)*failure=status;return status==Status::applied;
 }
};
template<class Calls>struct MatrixCalls {
 Calls* actual;Status* failure=nullptr;
 template<class Read,class Writes>canonical_clock::Status operator()(unsigned entry,Registers&r,const Read&read,Writes&w,const ReturnStack*stack,std::optional<unsigned>la)const noexcept{
  if(!canonical_matrix_frame::supports(entry)||!stack||!la)return canonical_clock::Status::unsupportedCall;
  const auto status=canonical_matrix_frame::process(entry,r,read,w,ReceiverCalls<Calls>{actual,failure},stack,la);using S=canonical_matrix_frame::Status;using C=canonical_clock::Status;return status==S::applied?C::applied:status==S::missingWord?C::missingWord:status==S::capacity?C::capacity:status==S::invalidAddress||status==S::unsupportedAddressing?C::invalidAddress:status==S::unsupportedCall?C::unsupportedCall:C::invalidInput;
 }
};
// The qualified POSTMIX owner handles actual55440/55452 descriptors internally.
// Its legacy external callback has no reached SSH/LA. The opt-in descriptor
// policy admits only these actual ABIs, and unrelated function PCs reject.
struct RejectPostmix {
 template<class Read,class Writes>Status operator()(unsigned,Registers&,const Read&,Writes&)const noexcept{return Status::unsupportedCall;}
};
}
// Thin concrete registry adapter. CB4 preserves its typed public status. The
// maintained receiver-family API returns bool, so a known-family failure is
// explicitly unsupportedCall; it is not advertised as a precise nested error.
// Custom six-argument callers keep their own typed status through graph dispatch.
struct NativeReceiverCalls {
 template<class Read,class Writes>Status operator()(unsigned entry,Registers&r,const Read&read,Writes&w,const ReturnStack*stack,std::optional<unsigned>la)const noexcept{
  if(!stack||!stack->valid()||!la||*la>0xffffffu)return Status::invalidSequence;
  if(entry==0xcb4){const auto status=canonical_receiver_services::receiveFromEntry(r,read,w,stack,la);using S=canonical_cb4::Status;return status==S::applied?Status::applied:status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:status==S::unsupportedCall?Status::unsupportedCall:Status::invalidInput;}
  return canonical_receiver_services::supports(entry)&&canonical_receiver_services::ReceiverCalls{stack,la}(entry,r,read,w)?Status::applied:Status::unsupportedCall;
 }
};
// Threaded JMP(R5) nodes do not add/pop a caller frame between visits. The
// actual graph-entry SSH stack and LA are mandatory and remain the same at each
// node; each frozen owner constructs only its real nested JSR/DO context.
// The authenticated mode projection has width24 and mask326C00 clear. Other
// bits are ignored; this API never reconstructs or publishes a complete SR.
// State, callbacks and pending RAM publish together only at the continuation.
// Unknown nodes, missing late words and bounded cycles leave all three unchanged.
template<class Read,class Writes,class Calls>Result processGraph(unsigned entry,unsigned continuation,unsigned actualArithmeticModeWord,Registers&r,const Read&read,Writes&w,Calls&calls,const ReturnStack*actualEntryStack,std::optional<unsigned>actualEntryLoopAddress,unsigned maximumNodes=1024,const canonical_fx_code::Bindings*actualCode=nullptr)noexcept{
 if(!maximumNodes||entry>0xffffffu||continuation>0xffffffu||actualArithmeticModeWord>0xffffffu||(actualArithmeticModeWord&0x326c00u)||!actualEntryStack||!actualEntryStack->valid()||!actualEntryLoopAddress||*actualEntryLoopAddress>0xffffffu)return {Status::invalidInput};
 auto returned=r;auto pending=w;auto actual=calls;const auto admitted=canonical_clock::process(0x101,returned,read,pending);if(admitted!=canonical_clock::Status::applied)return {detail::convert(admitted)};
 unsigned next=entry,count=0;
 for(;;){
  if(next==continuation){r=returned;w=pending;calls=actual;return {Status::applied,next,next,count};}
  if(count==maximumNodes)return {Status::invalidSequence,next,0,count};
  unsigned node=next;if(actualCode){const auto* binding=actualCode->actual(next);if(!binding)return {Status::unsupportedGraph,next,0,count};node=binding->source;}
  if(!supports(node))return {Status::unsupportedGraph,next,0,count};
  //563C6 always nests two JSR frames and a two-word DO frame; its
  // legacy owner has no stack carrier. Reject real stack exhaustion before it.
  if(node==0x563c6&&actualEntryStack->size>59)return {Status::invalidInput,next,0,count};
  if((node==0x5cc0e||node==0x5cbd5||node==0x5cb83||node==0x59525||node==0x5af5f||
      node==0x5c34a||node==0x5c273||node==0x5c30d||node==0x5c38d||node==0x5c1d3)&&actualEntryStack->size>61)
   return {Status::invalidInput,next,0,count};
  if(node==0x5c3de&&actualEntryStack->size>60)return {Status::invalidInput,next,0,count};
  if((node==0x5634a||node==0x56373||node==0x5638e||node==0x563af||node==0x57330||
      node==0x594a8||node==0x57c8d)&&actualEntryStack->size>=63)return {Status::invalidInput,next,0,count};
  Status receiverFailure=Status::applied;
  if(node==0x5634a){const auto flushReturn=actualCode?actualCode->returnPC(node,0x5635e,next):std::optional<unsigned>{0x5635e};if(!flushReturn)return {Status::invalidInput,next,0,count};const auto result=canonical_shared_lfo_frame::process(actualArithmeticModeWord,returned,read,pending,detail::FlushCalls<Calls>{&actual,&receiverFailure},actualEntryStack,actualEntryLoopAddress,*flushReturn);if(!result)return {receiverFailure!=Status::applied?receiverFailure:detail::convert(result.status),result.endpoint?result.endpoint:next,0,count,result.excludedExternalInput};next=result.nextEntry;}
  else if(node==0x5638e){const auto result=canonical_eq_phaser_frame::process(node,actualArithmeticModeWord,returned,read,pending,actualEntryStack,actualEntryLoopAddress);if(!result)return {detail::convert(result.status),result.endpoint?result.endpoint:next,0,count,result.excludedExternalInput};next=result.nextEntry;}
  else if(node==0x563af||node==0x57330){const auto result=canonical_reverb_frame::process(node,actualArithmeticModeWord,returned,read,pending,actualEntryStack,actualEntryLoopAddress);if(!result)return {detail::convert(result.status),result.endpoint?result.endpoint:next,0,count};next=result.nextEntry;}
  else if(node==0x56373){detail::MatrixCalls<Calls> matrix{&actual,&receiverFailure};const auto result=canonical_default_graphs::process(node,returned,read,pending,matrix,actualEntryStack,actualEntryLoopAddress,actualCode,next);if(!result)return {receiverFailure!=Status::applied?receiverFailure:detail::convert(result.status),result.missingEntry?result.missingEntry:next,0,count};next=result.nextEntry;}
  else if(node==0x563c6){detail::RejectPostmix reject;const auto result=canonical_postmix::process(node,returned,read,pending,reject,true);if(!result)return {result.status,result.endpoint?result.endpoint:next,0,count};next=returned.r[5];}
  else if(node==0x594a8||node==0x59525||node==0x5af5f||node==0x5ba12||node==0x57c8d){
   const auto result=canonical_main_output_nodes::process(node,returned,read,pending);
   if(!result)return {result.status,result.endpoint?result.endpoint:next,0,count};
   next=result.nextEntry;
  }
  else if(node==0x5c38d){
   const auto status=canonical_delay_construction::process(canonical_delay_construction::Entry::clear5C38D,actualArithmeticModeWord,returned,read,pending);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x5c1d3){
   const auto status=canonical_fractional_delay::process(actualArithmeticModeWord,returned,read,pending);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x5c3c1||node==0x5c48d||node==0x5c4b3){
   const auto status=canonical_delay_controls::process(static_cast<canonical_delay_controls::Entry>(node),actualArithmeticModeWord,returned,read,pending);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x54df3){
   const auto status=canonical_tape_branch::process(actualArithmeticModeWord,returned,read,pending);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(canonical_filterbank_nodes::supports(node)){
   const auto status=canonical_filterbank_nodes::process(static_cast<canonical_filterbank_nodes::Entry>(node),actualArithmeticModeWord,returned,read,pending);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x596a1){
   const auto status=canonical_fixed_filter_nodes::processBiquad(actualArithmeticModeWord,returned,read,pending,actualEntryStack);
   using S=canonical_fixed_filter_nodes::Status;
   if(status!=S::applied)return {status==S::missingWord?Status::missingWord:status==S::invalidAddress?Status::invalidAddress:status==S::capacity?Status::capacity:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput,next,0,count};
   next=returned.r[5];
  }
  else if(node==0x5bd0e||node==0x5bd34){
   const auto status=canonical_tape_saturation::process(static_cast<canonical_tape_saturation::Entry>(node),actualArithmeticModeWord,returned,read,pending,actualEntryStack);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x54e29||node==0x54eac||node==0x54e8a||node==0x5c662){
   const auto status=canonical_tape_gates::process(static_cast<canonical_tape_gates::Entry>(node),actualArithmeticModeWord,returned,read,pending,actualEntryStack);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x5b90e||node==0x5b92c||node==0x5b944||node==0x5b98e||node==0x5b9c1||node==0x5b9dc||node==0x5ceac||node==0x5cec1){
   const auto status=canonical_tape_arithmetic::process(static_cast<canonical_tape_arithmetic::Entry>(node),actualArithmeticModeWord,returned,read,pending);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x5ba4c||node==0x59234||node==0x5b78b||node==0x5b75e||node==0x5b836||node==0x5c54e||node==0x5c4e2||node==0x5abda||node==0x595bd){
   const auto status=canonical_tape_scalars::process(static_cast<canonical_tape_scalars::Entry>(node),actualArithmeticModeWord,returned,read,pending,actualEntryStack);
   if(status!=canonical_release::Status::applied)return {canonical_main_raw511::detail::convert(status),next,0,count};
   next=returned.r[5];
  }
  else if(node==0x5c3de||node==0x5c34a||node==0x5c273||node==0x5c30d){
   const auto result=canonical_main_raw511::process(node,actualArithmeticModeWord,returned,read,pending);
   if(!result)return {result.status,result.endpoint?result.endpoint:next,0,count};
   next=result.nextEntry;
  }
  else {canonical_graph_nodes::Machine<Read,Writes>machine{read,pending,returned};if(!machine.node(node)){const auto result=machine.result();return {result.status,result.endpoint?result.endpoint:next,0,count};}next=returned.r[5];}
  ++count;
 }
}
template<class Read,class Writes>Result processGraph(unsigned entry,unsigned continuation,unsigned actualArithmeticModeWord,Registers&r,const Read&read,Writes&w,const ReturnStack*actualEntryStack,std::optional<unsigned>actualEntryLoopAddress,unsigned maximumNodes=1024,const canonical_fx_code::Bindings*actualCode=nullptr)noexcept{NativeReceiverCalls calls;return processGraph(entry,continuation,actualArithmeticModeWord,r,read,w,calls,actualEntryStack,actualEntryLoopAddress,maximumNodes,actualCode);}

}
