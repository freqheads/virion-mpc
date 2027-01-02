#pragma once
#include "ti2_canonical_tape_scalars.hpp"
namespace virion::ti2::canonical_tape_branch {
using Registers=canonical_registers::State;using Journal=program_context::Journal;using Status=canonical_release::Status;
// P54DF3 consumes the constructor's actual relative displacement and the next
// threaded entry. It does not infer a destination from a host bypass state.
// No stores or calls occur; a full pending journal remains admissible.
template<class Read,class Writes=Journal>Status process(unsigned mode,Registers&r,const Read&read,Writes&writes)noexcept{
 if(mode>0xffffffu||(mode&0x326c00u))return Status::invalidInput;
 auto next=r;auto pending=writes;canonical_tape_scalars::detail::Machine<Read,Writes>v{read,pending,next,nullptr};if(!v.valid())return v.status;
 next.n[3]=v.bits(v.x(next.r[3]));v.step(3,v.word(next.n[3]));next.r[5]=v.bits(v.take(3));
 if(v.status!=Status::applied)return v.status;r=next;writes=pending;return Status::applied;
}
}
