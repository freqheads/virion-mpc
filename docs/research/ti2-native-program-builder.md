# Native staged program builder

`ti2_canonical_program_builder.hpp` composes P550AA's actual countdown/budget
selection, program scan and context loading, P551CC workspace initialization,
both graph constructors, all four census/storage phases, final activation and
the five staged workspace releases. Each step ends at a real published CPU
boundary. Only `Phase::done` denotes the actual caller return.

The caller supplies the executing RAM/resource owner, actual R7 observations,
code cache and selected retained program's compiler manifest. No absent program
owner is constructed by this service. Output RAM, resource manager, peripheral
commands, code and changed compiler metadata are complementary publications
and must be committed together. The caller serializes genuine events between
steps. CPU return never completes a queued DMA transfer.

The sanitized comparison through `Engine::stepTI2CanonicalProgramBuilder`
passes 48 scenarios, including
24 complete builder visits, 672 published boundaries, all eight actual source
templates, 11,438 real code stores and 24 DMA issues. All 704,665,920 exact
physical P/X/Y and register/stack/loop checks pass with zero differences and
zero native processing allocations. IRQs are held for this cohort; actual
release IRQ admission/reclamation is qualified separately in
[the workspace contract](ti2-native-builder-workspace.md).

The initial source fixture declared incoming source buffers without their graph
producers. Its first missing definition also reaches the original DEBUGLE
boundary with B equal to the census base. The corrected fixture supplies
explicit input addresses and an actual declared output, following the existing
independently qualified compiler cohort. Both failures and the original-boundary
diagnostic are retained privately. Production code and thresholds were unchanged.

Native contracts cover unknown-phase and missing-owner rejection, late-word
rollback, context/phase updates, inactive and countdown returns, rearm and idle
release. They are part of `ti2-completion-test`. Use
`research/check_canonical_program_supervisor.py --program-builder` with the
firmware/interpreter arguments in [the budget contract](ti2-native-builder-budget.md).
See [the validation report](../validation/ti2-native-program-builder.json).

This is builder composition in declared caller/control fixtures. Full authored
program construction, active event/voice ownership, main-loop clocks and
ordinary Engine streaming remain separate requirements. Frontend qualification
and the overall native-mapping gate remain incomplete.

## Retained manifest publication

The publication owner pairs a physical bank and program descriptor with the
caller's allocation generation. It executes the seven graph construction,
census, storage, and activation phases and commits their ordered P/X/Y stores
before making a manifest visible to the scheduler. A stopped activation
finishes the builder visit with the manifest unavailable. The caller retains
the predecessor's slot through the real retirement event and supplies the
intervening timing and peripheral events.

The native test drives all seven phases on a prepared canonical heap. It
covers ordered code relocation, distinct predecessor and successor plans,
and nine rejections that preserve the physical and metadata state. Optimized
and address/undefined-behavior-sanitized builds pass with zero measured
allocations in the scoped publication calls. The
[retained program registry](ti2-native-retained-program-registry.md) now
resolves active physical program identities to their allocation generations
and publishes supervisor retirement with its RAM/I/O boundary. Ordinary MIDI
playback still needs continuous real construction, event scheduling and
signed-word output from the selected voice chain.

The staged supervisor now reports the logical retirement from the full
P542B8 cleanup. The result names the physical descriptor and identity loaded
before cleanup changes the current part. Consumers can remove that generation
from their lookup once the returned journal commits. The physical allocator
may reclaim its blocks later, after the deferred RAM and DMA publications.

The original CPU comparison verifies 64 retirement identities across the
768 cleanup scenarios. The focused native test also covers both DE0 cleanup
branches, a late failure, and the following visit. This preserves the
distinction between a committed unlink and the later reuse of physical
memory.
