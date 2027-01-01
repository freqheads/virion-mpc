# Native TI2 quality context and retained-program replay

The canonical supervisor now runs the native P545FE retained-program replay
through its actual P5385F continuation. The external segment callback is removed.
The join also supplies complete-context quality helpers, P5442F fresh work-bank
allocation and direct native work load/save/retirement at P54419/P5441B/P54426/
P5457D. These close specific scheduler dependencies. They do not activate the
complete scheduler in ordinary playback or finish the requested fallback removal.

## Native behavior

`ti2_canonical_quality.hpp` implements P54A35,54A39,54AB6,54B1E,56268,56274,
4F8E2 and4F8BB. It reads current physical profile rows and dispatches their
actual supported native callbacks, preserving raw56 arithmetic, rounding,
address stepping, register results and literal RAM stores. The source program
patch words come from actual external physical memory and are stored in the
separate on-chip P bank. No firmware instruction bytes are embedded or executed
by this code. The existing projected `quality_owner` API and resources remain
compatible; this new caller retains the complete canonical State needed by
subsequent native services.

Physical refresh uses the actual X49236 count, bounded by the hardware's55-slot
pool. Unsupported callbacks, unknown words, invalid addressing, table-visit
exhaustion and journal capacity reject the complete transaction. Processing
allocates nothing and does not publish implicitly. Caller pending stores remain
visible, including external X/Y aliases and prior-load changes. The contract
assumes ordinary arithmetic mode; full SR/flags, LA/LC and hardware stack are
not returned. The original comparison qualifies effective linear FFFFFF and
12FFFF modifiers, not every possible caller addressing mode.

P545FE preserves the saved-program state machine, context selection, actual
control/voice/audio calls, cost accounting, temporary quality changes and extra
work-bank load/save. A null saved pointer records the list head for a later
invocation. It does not execute that newly selected head immediately: the
original TST condition survives TEQ/MOVE. The first private candidate got that
condition wrong; its original failure and instruction-boundary diagnostic remain
retained, followed by the corrected native comparison.

P5442F clears the literal21-word copied work bank, obtains its linked backing
through the existing native allocator and publishes the actual resource address.
It does not substitute a native voice index or preset-defined backing block.
The supervisor directly binds the existing native work-bank/retirement bodies;
a reference-only callback shim is no longer required for those entries.

## Verification

Optimized and UBSan variants each pass the following exact, unfitted comparisons
against genuine MMU-backed original firmware execution:

- Quality:4096 scenarios across eight uncut entries,4,295,077,888 complete-State/
  physical-memory checks, with live tables, on-chip P patches, threshold and
  fractional-accumulator cases. Maximum676 journal writes; maximum error0.
- Replay/allocation:512 scenarios, comprising256 P545FE-to-P5385F replay visits
  and256 uncut fresh-work allocations. The replay fixture executes48 retained
  extra-work visits through actual empty control/audio/work graphs. All
  536,884,736 State/physical-memory checks pass; maximum233 writes and error0.
- Existing supervisor:3072 scenarios and3,221,317,632 exact checks, including
  its previously qualified executed/skipped/retired voice loops. The existing
  DE0 cohort still stops before P5FBAB.

The maintained replay comparison uses the supervisor's default rejecting policy:
qualified quality/work operations run their real native owners. Each native RAM
bank is independently retained; no original post-visit state repairs it. The
actual empty graphs make this caller/ownership evidence, not arbitrary voice
processing, full-preset audio or complete TI2 sonic parity.

Native bank/replay/quality contracts pass AddressSanitizer and UBSan with zero
processing allocations. They check late missing-word and capacity rollback,
explicit publication, actual on-chip P separation, pending aliases/prior-load
forwarding, unsupported callbacks, visit budgets, replay deferral and continuation.
The first promoted build retained a prototype namespace qualifier; the compiler
failure and corrected run are both retained. No threshold or fixture assertion
was relaxed.

A fresh combined native build compiles254 targets and passes the complete test
suite. The actual MPC SDK wrapper passes all19 host checks with0 warnings and
0 failures, restores2084 parameters from6516 internal values, and saves
byte-identical state. Its generated resource manifest is unchanged after the
host run, all DSP resource hashes match the prior cohort, and the binary hash
is recorded before cleanup. This does not qualify MPC hardware or CPU behavior.

Reproduce with the pinned DSP Lab environment and local firmware/reference build:

```sh
python research/check_canonical_quality.py \
  --firmware /path/to/Access-Virus-TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-reference-build \
  --force-interpreter --output /path/to/fresh-quality.json

python research/check_canonical_program_replay.py \
  --firmware /path/to/Access-Virus-TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-reference-build \
  --force-interpreter --output /path/to/fresh-replay.json
```

Add `--ubsan --asan` for the sanitized original/native runs. Drivers validate
the interpreter/debugger configuration and archive provenance. DSP Lab removes
completed seed images, binaries and workspaces. Private firmware/resources and
detailed receipts remain ignored. [Scalar evidence](../validation/ti2-canonical-quality-replay.json)
records source/receipt hashes, exact counts, failures and limitations.

## Remaining work

P5FBAB still needs full cache/heap/DMA and returned-context composition. P543D0
new-work graph rebuilding and P56006 physical-source creation still require
native constructor/resource ownership at these joins. They reject through the
explicit dependency interface when unavailable; they are not silently bypassed.
The actual startup, MIDI/note, compiler/cache, quality/Unison and retained graph
owners must then drive ordinary rendering continuously. Hard4 reads mutable
physical voice-template memory, and Tape Delay needs shared heap/RNG/clock
lifetime. Those approximations and other normal-playback substitutes remain.
