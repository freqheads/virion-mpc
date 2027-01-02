#pragma once
#include "ti2_canonical_filter_voice.hpp"

namespace virion::ti2::canonical_exponential {
using Registers=canonical_filter::Registers;using Journal=canonical_filter::Journal;using Status=canonical_filter::Status;
// P143 reads the caller's current A, Y5BA8A table and actual M6 policy. It
// publishes A/B/X0/X1/R6 on success and leaves the pending RAM journal alone.
// The caller owns arithmetic-mode admission and any actual JSR/RTS frame.
// Reuse the maintained filter helper; no second exponent or table is inferred.
template<class Read,class Advance,class Writes=Journal>
Status process(Registers& registers,const Read& read,Writes& writes,const Advance& advance)noexcept{
 auto next=registers;canonical_filter::detail::Visit<Read,Advance,Writes>visit{read,advance,writes,next};
 if(!visit.valid()||!visit.exponential())return visit.status;registers=next;return Status::applied;
}
}
