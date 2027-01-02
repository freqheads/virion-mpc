# Native TI2 Tape construction and program graph join

Original no-cache construction may emit multiple copies of the same native
body. `canonical_fx_code::Bindings` now identifies each copy by its actual
entry address. Source-only lookup succeeds only when that source has one
instance. Copied matrix and shared-LFO wrappers map nested return addresses
from the actual executing copy. Ambiguous lookup, overlapping ranges, changed
lengths and capacity exhaustion reject rather than choose a different copy.
The fixed capacity covers the compiler's 1,024-node manifest without allocating
during processing. Existing unique-instance calls retain their prior API.

The native contracts cover real gain forwarding through two copies, nested
return transport through two copied matrix wrappers, rejected ambiguous
lookup, the full binding capacity, late code-epoch failure, journal exhaustion
and node-budget rollback. The nested-return transport fixture is synthetic;
it qualifies caller context transport, not matrix DSP arithmetic.

The complete Tape reference fixture executes the actual workspace initializer,
control/audio construction, both census passes and both physical-storage
passes before entering the retained program control/audio graph. It authors
one of the three actual four-port Tape wrappers (573A9, 574A6, 575BF), explicit
stereo input/output buffers and declared supervisor inputs. Native and original
physical banks evolve independently; native results never repair original
memory. Firmware execution is confined to the reference process.

The initial optimized comparison passes six construction scenarios and 48
retained supervisor visits, with 56,624,724 exact physical P/X/Y and register
checks. Original execution reaches saturation 24 times and resonance,
coefficients and color filtering 48 times each. It produces 4,212 nonzero
output words with zero compared differences and zero reference faults. The
same grouped cohort also passes UBSan with genuine MMU mapping. Counts include
unchanged RAM and are not independent audio samples. These visits run four
controls followed by four audio calls per constructed graph.

A separate optimized cohort alternates four control/audio pairs on the same
retained banks. Its six construction scenarios, 48 calls and 56,624,724 exact
checks also pass with genuine MMU mapping and zero reference faults. Kernel
entry counts remain 24/48/48/48; it produces 4,221 nonzero output words. The
fixture explicitly authors supervisor inputs before each selected visit; it
does not generate a continuous outer-frame clock.

Optimized and ASan/UBSan native contracts pass, including all 1,024 copied
bindings and zero allocations. The complete `make -j6 all test` gate passes
with 355 compiler invocations, followed by successful `make comparison-test`.
Its frozen includes/tests/Makefile hashes remain unchanged, and its DSP Lab
workspace and temporary build link were removed.

Run the maintained comparison with `research/check_canonical_compiled_fx.py
--tape-program grouped --force-interpreter` and the authenticated firmware,
reference source/build and fresh output paths. Select `interleaved` for four
alternating control/audio pairs. Select `wet-tail` for the unchanged first six
cases plus six 32-pair silent-input tail cases. Add `--ubsan` for the sanitizer
build. These flags imply `--program-frame`; the original gain cohorts remain
available with their existing arguments.

The appended tail cases use only the earlier 64/128-word geometry. An exploratory
larger 256/512-word cohort reached P5C1D3 on control visit 21 of case 6, where the
original issued 174 invalid memory reads and native execution rejected before
publication. Changing only those appended cases' geometry to 64/128 made the
O0 diagnostic complete 432 calls with 465,581,064 exact checks and 32,720 nonzero
silent-input output words. This isolates a geometry-dependent boundary; its
storage/lifetime cause remains unresolved. The O0 diagnostic is distinct from
optimized/sanitizer qualification. The larger-domain failure remains visible
and is not a passing full-template or long-term lifetime claim.

## Retained failures and scope

Earlier construction-only admission found the real repeated-copy defect.
A later exploratory fixture omitted actual workspace/census/physical storage:
the original consequently made invalid memory reads. That run is invalid
reference evidence. The corrected fixture runs those real native and original
owners on independently retained banks and verifies the reference diagnostic
log. It does not fix invalid graphs by copying native output into the reference.
A separate admission-only fixture failed strict compilation because of an
unused output counter; it is not counted as a successful run. Two later
sandboxed comparisons matched data but failed the required genuine-MMU check
because `shm_open` was denied. They remain rejected reference attempts; the
successful reruns above used genuine mapping and kept the same DSP inputs.

Completed private color source copies were removed only after retained patches
reconstructed all six files byte for byte from maintained sources. The raw
static listing was replaced by its digest, source ranges and extraction recipe.
Scalar measurements and failed hypotheses remain retained; user resources and
other checkouts were left in place.

The complete ordinary Tape wet path is not activated by this change. The
retained graph still needs genuine live controls, shared globals, program/event
lifetime, code-cache epochs and continuous source/output scheduling. Full SR,
interrupt/DMA/serial timing, host/ARM/device behavior and full-preset sonic
parity remain separate qualification boundaries. Hard4 and the wider source
approximations remain. Complete fallback removal is unfinished.

## Current main integration

The unsigned source merge includes main `8b509640` and all 61 native registry
identities. The dispatcher preserves main's saturation, scalar Color/switch,
full-register biquad and XFade owners. The independently recovered component
APIs remain available; processing does not retry a second implementation after
an owner's rejection. The unique relative branch and per-instance return
mapping extend that dispatcher. The existing `--tape-color-coefficients` cohort
keeps its main behavior; `--tape-bandpass-coefficients` selects the separately
recovered component cohort.

On the combined source, all 18 focused native gates pass. The 1,024-instance
binding contract also passes fresh optimized and ASan/UBSan builds. The grouped
reference mode passes 48 calls and 56,624,724 exact checks. The extended
interleaved wet-tail mode passes optimized and UBSan comparisons, each with
12 construction scenarios, 432 calls, 465,581,064 exact checks and 32,720 nonzero
silent-input output words. Every reference uses genuine MMU mapping, reports
zero faults and retains independent original/native banks. These results do
not qualify the larger geometry failure above.

Ordinary render output matches main byte for byte across 15,360,480 bytes in
the existing same-platform probe. This is compatibility evidence. The earlier
complete native gate with 355 compiler invocations and comparison-test pass
belongs to the premerge source; it is not claimed as a complete postmerge run.
All final reference and native source hashes stayed fixed, and their temporary
workspaces were removed. [The scalar receipt](../validation/ti2-native-tape-program-join.json)
records the exact scopes, hashes, failed attempts and cleanup.

The first maintained-fixture builds caught a loop-variable scope error added
while combining grouped and interleaved modes. The fixture now uses its actual
outer frame index for the appended silence injection. No DSP code changed;
the failed builds and exact failed-source reconstruction patch remain retained.

## Subsequent control-state main merge

Concurrent main integration `1e1fcef8` already contains the native Tape code
above, along with the native distortion-coordinate and matrix-authority work.
The later unsigned merge `f19f19c3` preserves that production source exactly;
the delivery adds the corrected reference fixture and validation documentation.
Fresh optimized and UBSan wet-tail comparisons on this final combined source
each reproduce all 432 calls, 465,581,064 exact checks and 32,720 nonzero
silent-input output words with genuine MMU mapping and zero faults. Their
maintained native E04/E65 contracts also pass. Source hashes stay fixed and
all temporary workspaces are removed.

[The final-main receipt](../validation/ti2-native-tape-program-join-main.json)
keeps these two fresh comparisons separate from the earlier frozen 612-source
complete/focused/grouped/ASan checks. It does not recast those earlier gates as
new complete-suite or wrapper qualification. Ordinary Tape activation, Hard4,
remaining source/output approximations and the larger-geometry failure remain
unfinished.

The subsequent [larger-tail investigation](ti2-native-tape-large-tail.md)
identifies a caller-clock defect in that exploratory fixture, then a separate
8,192-entry journal limit. A new declared upstream-clock cohort with an explicit
larger caller journal passes 256/512-word tails. The old randomized-clock
failure remains rejected; this does not activate ordinary Tape processing.
