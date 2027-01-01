# Native TI2 program bank-cache service

P5CC42 now has a maintained native implementation in
`include/virion/ti2_canonical_buffer_cache.hpp`. The canonical supervisor calls
it directly after its P5FBAB dependency; P5CC42 no longer requires an external
callback. It is also exposed as a concrete supervisor entry. This closes that
specific missing owner. Normal playback still has approximations, and this
change does not activate a complete canonical renderer.

The service uses the original CPU gate, program list, live activity weights,
three-integer-unit hysteresis, loaded-program selection and two on-chip banks.
It saves the previous owner's banks before loading the selected owner's banks.
The original descriptor field order, external aliases, extra discarded prefetch
pairs, source cursors, data registers and accumulators remain explicit.
All reads see provisional caller writes. Unknown memory, invalid addressing,
capacity exhaustion and program-visit exhaustion preserve the caller's complete
State and journal. Processing allocates nothing; callers publish successful
transactions to the same retained canonical memory owner.

`maximumPrograms` bounds P102 visits, including the terminal null visit. The
implementation assumes ordinary DSP arithmetic mode. The qualified original
cohort uses effective linear modifiers FFFFFF and12FFFF. SR/flags, LA/LC and
hardware stack are outside the returned State contract. This implementation
does not supply program startup, asynchronous DMA timing or arbitrary caller
contexts.

## Verification

The uncut P5CC42 comparison uses genuine MMU-backed firmware execution and
independently retained native memory. Optimized and UBSan variants each pass
128 scenarios, 30 bank copies and134,221,184 exact State/physical-memory checks,
with at most6166 journal writes. It covers the CPU threshold, null/detached/
loaded contexts, weight ties/hysteresis, old/new buffer aliases and actual
prefetches. Each scenario additionally requires the supervisor dispatch to
produce the same complete State and ordered journal as the direct native owner.
No original post-visit state repairs the native owner.

The native contract passes AddressSanitizer and UBSan, including pending caller
reads, the actual discarded prefetch, visit-budget and capacity rollback,
explicit publication, CPU gating and zero processing allocations. A composed
tail test originally used explicitly synthetic P5FBAB/P545FE dependencies to
verify native P5CC42 dispatch and whole-State/journal/dependency-state rollback.
The later replay join uses actual native P545FE and a late missing operand for
that rollback check; only P5FBAB remains synthetic in this contract. Test
callbacks do not stand in for recovered firmware processing.

The first fixture attempts are retained: one lacked an explicit memory-owner
include; another omitted X1F3E, a literal discarded weight read when null
selection maps to the loaded slot. That omission caused the intended budget
assertion to fail and made an earlier missing-word assertion pass for the wrong
reason. The corrected fixture supplies X1F3E and explicitly checks that the
missing read is X78601. No assertion or threshold was relaxed.

The existing supervisor comparison also passes3072 scenarios and3,221,317,632
exact checks. Its existing DE0 boundary still stops before P5FBAB. A fresh
combined native build compiles252 targets and passes the full test suite. The
actual SDK native wrapper passes all19 host checks with0 warnings/failures,
2084 restored host parameters and byte-identical saved state. All DSP resource
hashes match the prior cohort. A subsequent reporting assertion incorrectly
compared the old ZIP's unregenerated6500/1838 host profile to the new6516/2084
profile; the original receipt and a separate evidence-based assessment preserve
that failure. The binary hash was not collected before SDK scratch cleanup, so
that run makes no binary-identity claim. These are host tests, not MPC hardware
or complete audio-parity qualification.

Reproduce the focused check with the pinned DSP Lab environment:

```sh
python research/check_canonical_buffer_cache.py \
  --firmware /path/to/Access-Virus-TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-reference-build \
  --force-interpreter --output /path/to/fresh-receipt.json
```

Add `--ubsan --asan` for the sanitized original/native contract run. The driver
requires matching interpreter/debugger CMake settings and authenticated archive
hashes. DSP Lab owns disposable workspaces; completed binaries and seed images
are removed. Firmware and detailed private receipts remain ignored. The
[scalar evidence](../validation/ti2-canonical-buffer-cache.json) records scope,
source/receipt hashes, exact counts and remaining limits.

## Remaining composition

P5FBAB still needs its shared cache/heap/DMA and returned-register composition.
P545FE's retained-program replay and retained extra-work path are now qualified
in the separate [quality/replay join](ti2-canonical-quality-replay.md). New-work
graph rebuilding and physical-source constructor composition remain open. The wider canonical
scheduler must then drive the actual source/control/filter/output and MAIN FX
owners continuously. Hard4 reads mutable physical voice templates and Tape
Delay depends on shared heap/RNG/clock lifetime. Neither can be replaced with
frozen lookup data or an independently invented owner.
