# Native TI2 complete-context cache service

`ti2_canonical_cache_workspace.hpp` and `ti2_canonical_cache_service.hpp`
recover the P5FBAB cache service as bounded native publication stages. The new
composition returns the actual canonical R/M/N, data and raw56 accumulator
State at every declared boundary. It composes native allocation, resource
release, the existing TI2 FFT and genuine DMA-event ownership. No firmware
instruction payload is embedded or executed by the native processors.

This closes the complete-context cache-service dependency, including ordinary
ROM sources, scratch ownership, metadata allocation and authentic pressure
cleanup. It does not activate the complete canonical scheduler in ordinary
plugin playback. The existing monolithic supervisor callback at P53859 still
requires a bounded runtime join; the earlier data-only cache service remains a
compatible API, not the complete-register implementation used here. Hard4,
Tape Delay, work-graph rebuilding, physical-source construction and normal
streaming integration remain unfinished. This is not complete fallback removal
or a claim of full TI2 sonic parity.

This report describes the independent `codex/ti2-voice-graph-runtime` checkpoint
based on e4c23c6 and DSP Lab6250403. Public main51106617 was fetched after this
qualification and contains an overlapping, newer cache/resource/runtime
composition. Integration must preserve that newer implementation and explicitly
requalify any retained changes; these checkpoint results do not qualify main.

## Ownership and publication

The workspace processor implements P5FDFB save/twiddle preparation, P5FE2E
restore, P5FBD2 aging, P5FDB1 packed-spectrum decode, P5FDF5 spectrum release,
P5FC2A pending selection and the P5FC4F metadata segment. Selection returns
continuation5FC4B when found; metadata returns5FCA1 on success. Continuation0
means an actual return, including genuine allocation-failure restore/release.
The source decoder retains the final discarded packed-word prefetch.

`ageStep` returns at P5FBDE after its countdown prefix or one actual row visit.
A separate final bounds visit preserves the actual R2/X0/A effects before the
return to P5FBAC. A maximum-size expired definition can require52537 payload
words, so callers must provide enough journal capacity for an individual row.
No heap payload is truncated. Whole-invocation journaling is intentionally not
the cache-service contract.

`canonical_cache_service::begin(actualRegisters, actualStatus)` validates the
actual entry carrier. `step(cursor, read, writes, manager, scratch)` performs
one original prefix. The caller publishes before the next stage and supplies
the executing R7 producer observation; it is never elapsed host CPU time.
Resume saves scratch and loads the retained recipe, then reaches the first
frame without an extra budget check, matching P5FBB8. Budget pause restores
scratch; successful finish restores scratch, releases spectrum and resumes
pending selection. Actual metadata allocation failure performs restore and
spectrum release before returning.

The journal and memory owner are caller-owned. Pending writes are forwarded,
including external P/X/Y aliases. On rejection, authoritative registers,
cursor, continuation, resource manager and journal remain unchanged. Scratch
may change. Processing allocates no memory and never publishes implicitly.
Large releases require the actual resource owner; the bare CPU overload rejects
missing ownership instead of inventing resource state. The returned manager
retains issued transfer identity and controller state; completion remains a
separate genuine event. FFT writes are coalesced only as pure RAM at the
explicit frame boundary through DSP Lab's maintained `LatestWriteJournal`.
Receiver, queue and I/O command stores retain their order.

P55284 reader advance now has a complete-State native budget primitive,
separate from host callback length. The comparison executes its original body
between paused invocations, then explicitly authors matched producer R7
observations. It admits real pending original vector18 DMA interrupts through
the existing native completion owner, preserving the actual saved interrupt
context. It does not infer an interrupt from queue insertion or host time.

The contract assumes ordinary arithmetic mode; full SR/condition flags, LA/LC
and the hardware stack are outside the canonical State carrier. The joined
comparison retains the original stack between stages. Workspace leaves qualify
FFFFFF and effective-linear12FFFF addressing. FFT retains its stricter
FFFFFF M0/M1/M2 preconditions; no modifier is silently coerced.

## Reference evidence and retained failures

The final maintained optimized and UBSan comparisons use the identified local
TI2 firmware and a provenance-checked interpreter build with genuine MMU RAM.
Native RAM is independently retained, without original post-visit feedback.

- Workspace:512 visits, including128 save/perturb/restore sequences, CPU aging
  and actual resource-owner aging;536886272 exact State/physical-memory/DMA
  checks,201 aged releases,213 new DMA issues and maximum7181 journal writes.
- Source segments: all99 packed ROM sources,16 separately declared empty or
  fragmented allocation-pressure cleanups and13 no-pending scenes. Selection,
  save, decode and metadata are compared at their actual boundaries.
- Joined service:100 source-ID scenes,10812 published visits,1014 actual FFT
  frames,424 budget pauses and native reader advances,622 genuine DMA IRQs and
  11337538884 exact State/physical-memory/controller checks. Maximum11272
  journal writes; maximum error0.

Eight additional authored expired-resource scenes pass UBSan with836 visits,
12 genuine DMA IRQs,876635452 exact checks and maximum52553 journal writes.
They include the largest real definition size52537 and a second queued resource.
The final optimized combined108-scene run passes11648 visits,634 IRQs and
12214174336 exact checks. The largest DMA requires a bounded wait for its real
pending event; a fixed65536-clock reference wait was insufficient. Genuine
interrupts are admitted between aging prefixes because the original queue
append clears MR interrupt masking. Earlier failed scheduling attempts remain
retained; arbitrary mid-prefix interleavings are not qualified.

The independent checkpoint's full native gate compiles255 executables and passes
all tests. No fresh wrapper/device or hardware CPU claim is made.

Native ASan/UBSan contracts check pending reads, late missing-word and capacity
rollback, explicit publication, signed twiddle clipping, actual scratch order,
final spectrum prefetch, authored metadata, service cursor/manager rollback,
final aging bounds, rejected FFT modifier coercion and zero allocations.

The private prototype evidence retains the failed attempts and corrections:

- Fresh reference cores are required for independent scenes because peripheral
  reset does not reset the DMA channels. An equal DCR write can leave a prior
  transfer armed; this was a fixture failure, not native DMA evidence.
- The first new synthetic spectrum test expected two groups rather than the
  actual fixed-point result of one. A publication check also lacked a distinct
  initial sentinel. Both fixtures were corrected explicitly, without DSP edits.
- An off-by-one scene clear wrote a101st cache row at5FFF4, overwriting source1's
  ROM frame count12 with0. Earlier source receipts qualify that invalid fixture,
  not the real source1. Final maintained source and joined runs use100 rows.
- Joined pause/resume requires genuine DMA-event admission. Skipping that phase
  leaves native ownership stale. The initial IRQ probe also used an unsuitable
  interrupted boundary; the passing recipe uses the existing controlled NOP
  idle boundary and compares the preserved complete State and physical RAM.

Reproduce with the pinned DSP Lab environment, local firmware and qualified
interpreter archives:

```sh
python research/check_canonical_cache_workspace.py \
  --firmware /path/to/TI.bin --original-source /path/to/gearmulator \
  --original-build /path/to/interpreter-build --force-interpreter \
  --ubsan --asan --output /path/to/fresh-workspace.json
python research/check_canonical_cache_source.py \
  --firmware /path/to/TI.bin --original-source /path/to/gearmulator \
  --original-build /path/to/interpreter-build --force-interpreter \
  --ubsan --output /path/to/fresh-source.json
python research/check_canonical_cache_service.py \
  --firmware /path/to/TI.bin --original-source /path/to/gearmulator \
  --original-build /path/to/interpreter-build --force-interpreter \
  --ubsan --output /path/to/fresh-service.json
```

Firmware, extracted words and temporary reference executables remain private.
Drivers use DSP Lab-owned disposable workspaces and retain scalar provenance
receipts after cleanup. These checks do not qualify hardware CPU cost, arbitrary
interrupt interleavings or production streaming activation.
