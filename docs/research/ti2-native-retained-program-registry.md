# Retained native program generations

`ti2_canonical_program_registry.hpp` connects retained compiler manifests to
the staged supervisor's physical program/identity lookup. Each slot belongs
to one executing bank and one caller-supplied allocation generation. The
generation must strictly increase across successful reservations, including
reuse of the same descriptor address and identity. Capacity is explicit;
processing never expands the table or allocates metadata on the heap.

Reservation requires a real 63-word descriptor interval outside the current
allocator free rows, matching descriptor identity and the original pending
construction state. A prepared identity written into free memory is rejected.
The registry delegates the seven construction/publication phases to the
existing publication owner. Unfinished and stopped builds have no active
scheduler plan. Selecting another program leaves the predecessor retained.

Logical retirement and physical reclamation remain separate. A cleanup ticket
names the exact allocation generation. Publication validates it, publishes the
whole RAM or mixed RAM/I/O journal, and then removes that generation from
lookup. A failed publication changes neither lookup nor memory. A stale
ticket cannot remove a successor at the same address. Releasing a retired
metadata slot additionally requires the actual allocator free rows to cover
all 63 descriptor words; coverage may span adjacent rows. The caller must
reclaim the metadata before reusing the interval.

`ti2_canonical_retained_schedule.hpp` stages one actual supervisor boundary
using this lookup. It publishes RAM/I/O, retirement, registers and the cursor
together. Missing allocation metadata after a staged cleanup rejects the
entire boundary. The wrapper never mutates a captured registry from a
provisional callback. Voice/work/code policies must only read external captures
and stage their changes through the supplied context and journal.

`Engine::stepTI2CanonicalRetainedSupervisorSchedule` binds this boundary to
the same native voice/work dispatch as the existing staged supervisor API.
The caller still owns the bank, actual code authentication, entry stack,
clock/peripheral events, reservation generations and physical reclamation.
No IRQ, DMA completion, clock observation or voice owner is synthesized.
The bank must not move, reset or reload while its registry exists. All use is
serialized on the executing DSP thread.

## Qualification scope

The native publication test uses explicitly allocated intervals on a prepared
canonical heap. It drives the existing seven-phase builder, retained lookup,
mixed RAM/I/O publication failures, retirement, partial/full free coverage and
same-address/identity generation reuse. Another case executes actual DE0
cleanup through the owned boundary, including a late missing peripheral word,
missing-registry rollback and the next published cache visit. The Engine
source-owner test binds the new API and reaches the cache frontier from an
explicitly empty caller program list.

These are authored native integration fixtures, not an original complete
program bootstrap or asynchronous DMA reclamation proof. The existing original
supervisor comparison separately checks the unchanged native signal/control
dispatch after its common Engine callback extraction. Validation results and
exact replay commands are recorded in the accompanying validation report.

Both focused native tests pass optimized and ASan/UBSan builds, with zero
allocations in the measured processing scopes. Six nearby native regressions
pass optimized builds. The optimized and UBSan original comparisons each
pass two program frames, four work returns, eight compiled-source visits and
90 staged boundaries. They compare the declared 8,388,608-word physical image
and retained register/state checks with zero differences and zero emulator
faults, using the qualified interpreter and one genuine MMU mapping per run.
That image size is not a count of independent audio samples or comparisons.

A real arm64 generic-editor VST3 passes all nine CTests, including Steinberg's
validator. It contains no TI2 Content. This run does not include a separate
Pedalboard host smoke or audible native Tape/Hard4 qualification. Temporary
test binaries, the VST3 bundle and reference workspaces were removed; original
resources and shared tools were preserved. See the
[scalar validation receipt](../validation/ti2-native-retained-program-registry.json).

Replay the native contracts with the existing Make targets
`build/ti2_canonical_program_publication-test` and
`build/ti2_canonical_source_voice_init-test`, using the pinned DSP Lab headers.
The original comparison recipe is:

```sh
python research/check_canonical_compiled_work.py --engine --voice-schedule program \
  --firmware /path/to/Access\ Virus\ TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-interpreter \
  --output /path/to/fresh-receipt.json
```

Add `--ubsan` for the sanitized reference. The driver verifies the immutable
DSP Lab pin, interpreter source/library provenance, `FORCE_INTERPRETER`,
genuine MMU diagnostics, source stability and temporary-workspace cleanup.

This closes the retained lookup/publication connection. Ordinary Tape wet and
Hard4 activation still require continuous real program construction, live
state, scheduling and signed-word output ownership. Their portable fallback
paths have not been removed by this registry change. Complete native TI2
parity remains unfinished.
