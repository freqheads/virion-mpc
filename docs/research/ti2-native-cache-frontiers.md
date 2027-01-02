# Native cache workspace and metadata frontiers

`ti2_canonical_cache_workspace.hpp` adds the full canonical register carrier
to the original workspace-save P5FDFB, packed-spectrum decode P5FDB1 and
metadata-construction P5FC4F processing. These native C++ bodies preserve the
actual low/checked-high allocations, memory transfers, packed-word lookahead,
unwritten padding and returned R/N/M, data and accumulator values.

The joined `prepare()` path starts at P5FC2A, scans the actual pending table
through its inclusive last row, reads the selected packed header using the
caller's modifiers, and runs save, decode and metadata on the same forwarded
canonical memory and register state. An empty table reaches the actual shared
RTS at101. Missing input or journal exhaustion in any joined body rolls back
the entire prefix and its result. No table row is supplied by a fallback.

`restorePrefix()` implements P5FE2E up to its tail jump to P53BDC, retaining
read-before-write behavior and the actual source/destination modifiers. Its
3584 workspace stores and returned release arguments are a prefix: the
executing resource owner must still admit the release and peripheral phase.
It does not report that workspace reclamation has finished.

`budget()` reconstructs the original entry and per-frame budget prefixes at
P5FBAC/P5FBBD using P55267 and the actual executing R7. The 0x700000 threshold
is inclusive. The result identifies the actual shared RTS, pending preparation,
saved-work resume, next frame or pause-restore instruction. Host elapsed time,
callback length and guessed processing cost are not inputs.

`age()` preserves the countdown, one original row visit, or the post-release
continuation. Retained and expired cache ages keep their original bit-zero
handling, increments, decrements and cap. Expiration stops before the genuine
resource JSR at5FC01 with its real release arguments; it does not claim a
successful reclamation. Rows are separate publication boundaries so the
executing owner can admit actual DMA events between them.

Metadata construction returns its real continuation. A successful allocation
reaches budget entry5FBBD; the original checked-null result reaches cleanup
entry5FBC5 with its preceding stores preserved. Neither continuation completes
the cache service. Missing/malformed inputs or journal capacity errors roll
back the prefix, registers and returned continuation together.

These are declared ordinary56 entry fixtures with caller-owned canonical RAM
and modifiers. The save/decode helpers return through the original RTS. The
metadata comparison stops at the complete prefix's natural continuation and
checks the retained caller stack depth, LA/LC and physical RAM. Nonlinear
modifier fixtures check address composition; they do not establish that those
modifiers belong to a real cache-service invocation.

`ti2_canonical_cache_service.hpp` now composes the canonical CPU frontiers,
native FFT and resource release into a staged P5FBAB service. Each call uses
the actual R7 observed at that publication boundary and returns the complete
register carrier, memory/resource plan and literal peripheral commands. The
caller serializes publication and genuine events through the existing event
adapters. CPU return leaves queued blocks pending until their actual completion
event is admitted. Idle, budget pause and checked allocation failure remain
distinct outcomes. Allocation failure executes its original restore/free return
without adding a clear-active store.

Selection, save, decode and metadata remain separate publication stages. The
first joined candidate exhausted the control journal at source47. Separating
those stages exposed source56's spectrum payload exceeding that control
journal too. Decode now uses the existing wave-cache producer's dedicated
whole-spectrum journal and its unchanged bound. The supervisor journal and
existing capacity checks were not enlarged. Both rejected candidates remain
in private receipts.

The existing `wave_cache::service` remains available with its established
word/resource API. Its non-FFT prefixes do not promise a full canonical
register return. The new API explicitly requires coherent canonical allocator
and queue RAM; existing callers providing only a valid resource manager are
not silently reinterpreted as canonical callers.

This composition is not connected to ordinary Engine playback or a complete
executing supervisor owner. The retained-program tail after the cache and buffer
calls now has a [native CPU implementation](ti2-native-retained-tail.md).
No original DMA event, service epoch, register default or
successful external callback is manufactured to bridge those remaining gaps.

Run the focused original comparison using the pinned DSP Lab headers and
matching provenance-verified interpreter archives:

```sh
python research/check_canonical_program_supervisor.py --cache-workspace \
  --force-interpreter --ubsan --firmware /private/Access-Virus-TI.bin \
  --original-source /private/gearmulator \
  --original-build /private/provenance-verified-interpreter-build \
  --output /private/fresh-cache-frontier-receipt.json
```

The standalone native contract is included in `ti2-completion-test`. It checks
late missing-word and capacity rollback, zero allocations, unwritten spectrum
padding, required lookahead, signed-byte magnitude symmetry, zero-count DO and
metadata success/null-allocation continuations. The separate original cohort
checks all physical P/X/Y words and every field of the register carrier.

The expanded UBSan reference cohort passes 1280 declared entry scenarios and
1342215680 exact memory/register checks, with zero differences. It includes
joined pending preparation, first/middle/last and absent pending rows, genuine
checked-allocation failure, aliased workspace restoration, the exact budget
threshold, zero-age expiration and retained/capped ages. Original SP/SC,
LA/LC and absence of pending interrupts are checked at these CPU boundaries.
These synthetic entry fixtures do not establish the missing complete-service
ownership or scheduling contract.

The separate raw-release comparison now checks all returned R/N/M, data and
accumulator values from `canonical_release` against original P53BDC execution,
and checks its RAM stores against the maintained resource-manager composition.
All 32 startup/allocation fixtures pass under UBSan, including CPU fill/free,
coalescing and large queued releases. DMA registers and a genuine pending
vector18 event are checked separately from CPU return. This does not admit a
completion event into the native cache automatically.

`ti2_canonical_cache_resources.hpp` composes those two release contracts. It
requires the actual queue busy word to agree with the supplied manager's DMA
identity, forwards preceding allocations, and returns both the resource plan
and complete ordered CPU trace. A newly armed DMA must agree with the four
literal peripheral commands. The caller publishes those complementary views
as one resource/peripheral action; publishing the CPU RAM trace a second time
would be incorrect. Missing source words discovered after the CPU prefix,
insufficient journal capacity and detached queue ownership reject atomically.
The separate native contract checks these cases and zero allocations. The
32-case original comparison runs through this composed API.

Run the staged service cohort with `--cache-service` in place of
`--cache-workspace`. The service's native contract checks late prefix rejection,
mode/done admission, allocation-free service and publication that retains the
real queued DMA owner.

The service reference cohort checks all physical P/X/Y RAM and full R/N/M,
data and accumulator values at its publication boundaries. It includes 1024
budget fixtures, 100 declared source identities, 1014 frames, 373 invocations,
273 pauses and 727 genuine DMA interrupts. The final UBSan run additionally
checks original SP/SC and preserved LA/LC at every compared CPU boundary and
a complete checked-null metadata-allocation invocation. It passes
21398916282 exact checks with zero differences. This is a declared ordinary-mode
component cohort, not full-preset audio, original hardware timing or ordinary
Engine activation.

The final run tracks all18237 native service-prefix calls, including every FFT
frame and resource release, and observes zero processing allocations. Reference
interpreter execution remains outside those native allocation checks.

## Sampling a paused, partially produced table

A separate component comparison queues the original packed wavetable identity
1. After the first P5FCA2 frame, an authored producer-ring distance makes the
actual P5FBBD budget check take its pause path. At the return, the allocated
definition remains published and refers to one written frame followed by
eleven unwritten frames. The native and original selector and sampler visit
that same retained RAM. Three fixed positions select the first frame, blend
the first and second frames, or read only later frames. They use the same
64-word phase sweep before and after resuming.

A controlled write to one untouched later-frame sample changes the original
and native later-frame output while the two other selections agree with their
controls. Restoring the word restores the paused samples before the original
cache call resumes. No cache row or decoded state reload occurs. The
completed payload and all three sampled vectors are identical to an
independently run uninterrupted decode.

Optimized and UBSan runs each match 224,401,205 comparisons with genuine MMU
mapping, zero reference faults, one authored budget pause, 24 decoded frames
across both runs and five DMA completions at the published waits. Each paused
selection yields 64, 64 and 0 nonzero output words respectively. The single
later-word write yields 64, 64 and 1. Restoring the old word restores all
paused samples exactly. After resume all three selections yield 64 nonzero
words each, and the 3,528-word payload matches the uninterrupted run.

```sh
python research/check_canonical_program_supervisor.py --cache-service \
  --partial-cache-reads --force-interpreter \
  --firmware /private/Access-Virus-TI.bin --original-source /private/gearmulator \
  --original-build /private/provenance-verified-interpreter-build \
  --output /private/fresh-partial-cache-receipt.json
```

Repeat with `--ubsan` and a fresh receipt. The published full-cache cohort is
still available without `--partial-cache-reads`. The focused comparison checks
RAM, cache registers, and signed samples from original P590D3 and P59121.
The sampler visits preserve the service caller's registers, and the next
isolated service call receives the original entry register values.

## Scheduled ESAI interrupt during P5FCA2

The actual cache service reaches P5FCE9 after publishing the first 65 words
of frame one. From that boundary a declared restart arms the original 48 kHz
transmitter clock, unmasks the core, and enables only the last-slot request. The observer
compares each rescheduled peripheral deadline with the existing native board
model. It lets the original core admit the request at the next eligible
instruction and observes entry to the unmodified P52012 handler and return
to P5FD55 inside the same FFT.

| Observation | Result |
|---|---:|
| Scheduled peripheral checks during the active FFT | 110 |
| First peripheral check, in instructions after restart | 231 |
| X-sync request publication and admission, in instructions after restart | 2,332 and 2,333 |
| Instructions and model cycles from vector admission to return | 6 and 16 |
| Handler reads and writes of DSP RAM | 0 reads, 1 write to X:17 |
| Handler accesses inside the cache allocation | 0 |
| Subsequent waveform writes before the frame completes | 164 |

The scheduled handler also causes the real per-frame budget check to pause.
The fixture leaves the handler's R7 untouched through P5FBBD. The shared reader
is at 0x4A000 in both arms. With the clock disabled, R7 stays at 0x4A800, peak
occupancy is zero, and the caller continues at P5FCA2. With the scheduled
interrupt, R7 is reset to 0x4A000, peak occupancy reaches 0x7FFFFF, and the
caller goes to the pause path at P5FBC2. After the original reader advances
and the service resumes, all 3,528 payload words and the three sample vectors
agree with the independently decoded clock-disabled arm.

Optimized and UBSan runs each pass 224,401,206 comparisons with genuine MMU
mapping and zero emulator faults. The data transmitter is intentionally
undriven and reports two slot underruns on the first frame. This verifies
component interrupt ordering, budget response and cache integrity under a
scoped clock restart. The uninterrupted production ring-to-cache timeline
and hardware deadline behavior remain open.

```sh
python research/check_canonical_program_supervisor.py --cache-service \
  --active-fft-esai --force-interpreter \
  --firmware /private/Access-Virus-TI.bin --original-source /private/gearmulator \
  --original-build /private/provenance-verified-debugger-interpreter-build \
  --output /private/fresh-active-fft-esai-receipt.json
```

Repeat with `--ubsan` and a fresh receipt. The active observer requires the
debugger-enabled interpreter archive. The paused-read-only option continues
to use the ordinary interpreter archive.

## Quiet first-band timing

The same native cache arithmetic now exposes two separate transaction
boundaries. P5FCA2 prepares the complex spectrum and stops before the P5FCCC
transform call. P5FCCC starts from that published state and stops at P5FCE9,
after the first band's sample stores and the Y:5FBA1 output-cursor store. The
ordinary whole-frame routine shares both bodies. A caller passes the actual
registers and canonical RAM at each boundary, including any intervening R7
update from the peripheral owner.

| First-band FFT exponent | P5FCA2 → P5FCCC instructions / model cycles | P5FCCC → P5FCE9 instructions / model cycles |
|---:|---:|---:|
| 6 | 184 / 236 | 1,919 / 2,355 |
| 7 | 344 / 428 | 4,293 / 5,075 |
| 8 | 664 / 812 | 9,595 / 11,059 |
| 9 | 1,304 / 1,580 | 21,329 / 24,147 |

The timing bridge requires the real board owner to certify the quiet interval
before the next prelude. Incomplete interrupt observations, pending requests,
and a prelude due inside the span return before publishing any writes. A
prelude due exactly at the returned boundary is handled by the board before
the next phase. The fixed timing covers the four authored first-band shapes.
Smaller synthetic FFT geometries still use the unchanged untimed arithmetic.

The original comparison covers 64 contexts across these four geometries,
including 16 aliases between the decoded spectrum and output. It checks
each store in publication order, both retirement counts, R/N/M, X/Y, full
accumulators and retained stack/loop registers before continuing through the
full original frame. It also checks admission at the exact boundary and
rejection one instruction short, with a pending request, or with incomplete
request history. The original timing fixture disables the audio clock and
uses inactive resource DMA with empty IRQ history.

```sh
python research/check_canonical_program_supervisor.py --cache-service \
  --cache-first-band --force-interpreter \
  --firmware /private/Access-Virus-TI.bin --original-source /private/gearmulator \
  --original-build /private/provenance-verified-debugger-interpreter-build \
  --output /private/fresh-cache-first-band-receipt.json
```

An earlier peripheral deadline still requires a finer cache execution cursor
inside the frequency construction or nested FFT loops. That path needs exact
retirement and store boundaries, live loop/return-stack and processor status,
and the actual board prelude and IRQ writer. The quiet bridge covers spans
whose caller can certify these event boundaries.

## First live prelude inside spectrum construction

The separate entry-clock comparison uses packed table ID 9, whose actual
first-band exponent is seven. With the same declared 48 kHz clock restart
at P5FCA2, the first real board prelude occurs at P5FCBE. The quiet native
prefix reaches this boundary after 231 instructions and 296 model cycles,
matching all 107 ordered original stores, the physical data and address
registers, and the retained DO and return stack. The prefix uses the same
frequency construction as the whole-frame renderer and leaves no effects
when the interval is too short or the owner's interrupt history is incomplete
or has a pending request.

At this first deadline, 52 full spectrum groups and the first multiply of
group 53 have retired. The loop has LA=P5FCC0, LC=11, SSH=P5FCBD, and saved
SSL=0x54. SR=0x8054 and R7=0x4A800. The waveform pointer still marks the
unwritten payload. The first prelude queues no X-sync IRQ in this fixture.
The genuine sync IRQ is admitted later, at instruction 2,276 relative to the
restart, inside the first FFT at P5FD79. The existing board/IRQ comparison
matches the six-instruction, 16-cycle return. R7 then drives the real budget
check into the pause path. The 3,384-word payload and all three selections
match the independent clock-disabled decode after resume.

```sh
python research/check_canonical_program_supervisor.py --cache-service \
  --entry-fft-esai --force-interpreter \
  --firmware /private/Access-Virus-TI.bin --original-source /private/gearmulator \
  --original-build /private/provenance-verified-debugger-interpreter-build \
  --output /private/fresh-cache-entry-esai-receipt.json
```

### Spectrum continuation after the live preludes

The first board prelude admits the next ordinary operation and schedules
its next deadline at instruction 314. The native continuation finishes the
interrupted multiply and the rest of its DO, then enters the zero-fill DO.
At P5FCC7 the second real prelude sees 28 iterations remaining. It publishes
no X-sync request and schedules the next deadline at instruction 348.
The native continuation finishes the clear and publishes Y:5FBA2 and
Y:5FB9F before the transform call at P5FCCC. Both continuations require
explicit ordinary admission and a certified quiet interval. If the
admission is absent or the next deadline intervenes, they publish nothing.

| Reached boundary | Retired instructions | Model cycles | Ordered RAM stores |
|---|---:|---:|---:|
| First prelude, P5FCBE | 231 | 296 | 107 |
| Second prelude, P5FCC7 | 314 | 394 | 200 |
| Transform call boundary, P5FCCC | 344 | 428 | 258 |

The relative counts start at the authenticated P5FCA2 frame entry. Both
builds match all 258 stores in order with the original and independent
quiet preparation. The original caller's stack, inherited LA/LC and SR
are restored at P5FCCC.

### Transform call through the next live prelude

From P5FCCC, the original JSR and the first three arithmetic operations
retire in four instructions and seven model cycles. The next real board
prelude occurs at P5FD10, at instruction 348 and model cycle 435 relative
to P5FCA2. At that boundary A and B contain the shifted transform size and
the exponent bias, and SR is 0x50. The live JSR frame holds P5FCCE and the
caller's prior SR of 0x54. The older return frame and inherited loop
registers agree with the original, and no RAM store retires in this span.

The native entry shares accumulator setup with the whole FFT. It refuses
an intervening deadline or incomplete interrupt history without changing
its output.

### Transform work words through the modifier setup boundary

The board admits P5FD10 and schedules the next prelude at instruction 361
relative to frame entry. The native continuation retires 13 instructions
and 29 model cycles to P5FD25. It publishes the five Y work words in the
same order as the original and the uninterrupted native transform, and
matches the original registers, SR, return frame, and inherited loop
registers. P5FD25 begins the modifier setup before the first FFT copy DO.
No counted loop has opened within this span.

### Complete first FFT copy with a live prelude between its two MOVEs

From P5FD25, the original width-seven path sets the FFT modifiers and
opens the first counted copy DO. The native copy reuses the full-frame
pair load and store operations and retains their separate retirement
boundaries. At the real prelude at P5FD33, the 111th input pair is held
in X1/X0 and its store has yet to retire. The explicit native state
matches the original, including LC=17, LA=P5FD33 and the retained two
DO stack frames above the unchanged JSR frame.

| Boundary | Instructions from frame entry | Model cycles | Copy RAM stores |
|---|---:|---:|---:|
| P5FD25, before setup | 361 | 464 | 0 |
| P5FD33, live prelude | 591 | 704 | 220 |
| P5FD36, first copy complete | 626 | 739 | 256 |

The board admits P5FD33 without a pending request and next schedules
a prelude at instruction 701. The native tail reaches P5FD36 before
that deadline and restores the inherited stack, LA, LC, and SR. The
256 ordered stores match the original, a quiet single-span copy, and
the uninterrupted native frame. Denied admission or missing backing
RAM during a copy leaves the previous output untouched. P5FD36 begins
the next transform phase.

### First radix-4 groups through the next live prelude

Starting from P5FD36, the native prefix prepares the original first
radix-4 DO, completes two groups, and executes through P5FD46 in group
three. It reaches the next actual board prelude at P5FD48 after 75 more
instructions and 107 model cycles. The relative frame counts are 701
instructions and 846 cycles. The active loop holds LA=P5FD56, LC=30 and
SSH=P5FD3A. The original transform and service callers remain on the
stack beneath that loop.

Both builds match the 19 ordered writes, registers, CCR and live loop
stack against the original. The uninterrupted native transform shares
the same radix arithmetic. The bounded status calculation uses the
authenticated sticky limiter flag on entry, the sign transition from the
last SUBL, and the shared ordinary accumulator classification. The
prefix rejects an incomplete interval or missing backing state before
publishing anything. The next original deadline is at instruction 740.

### First radix-4 loop through its live exit

The same radix operations now resume from the retained PC after each
board prelude. The board supplies the actual next deadline and ordinary
instruction admission. A deadline at the current counter still permits
the instruction already admitted by that prelude. A missing admission,
incomplete request history, pending IRQ, empty execution interval, or
missing backing RAM leaves the prior native output untouched.

| Boundary | Instructions from frame entry | Model cycles | Radix RAM stores |
|---|---:|---:|---:|
| P5FD48, initial radix prelude | 701 | 846 | 19 |
| P5FD52, next live prelude | 740 | 901 | 30 |
| P5FD57, first radix loop retired | 1557 | 2028 | 256 |

The width-seven table 9 fixture compares all 19 intervening board
boundaries and the loop exit with the original. All 256 ordered writes
match both the original and the uninterrupted native transform. The live
registers, CCR, LA/LC, SP/SC, both DO frames, and preserved callers also
match. At exit the original outer stack and inherited LC=7 are restored.
This continuation stops before the subsequent transform stages and the
later P5FD79 X-sync interrupt.

### Twiddle passes, X-sync, and first-band publication

From P5FD57, the native path carries the nested counted-loop state
through the twiddle passes and final bit-reversed write. The uninterrupted
FFT and timed continuation share the same data operations. On X-sync
publication at P5FD78, the ordinary instruction already admitted by
the board retires first. The native board then takes the real pending
interrupt at P5FD79 using the native transform registers. Its RTI result
feeds the next native interval.

| Boundary | Instructions from frame entry | Model cycles |
|---|---:|---:|
| P5FD78, X-sync queued | 2275 | 2798 |
| P5FD79, interrupt admitted | 2276 | 2799 |
| P5FCCE, transform returned | 4373 | 5225 |
| P5FCE9, first band published | 4643 | 5519 |

The 48 intervals from P5FD57 through first publication match the original
registers, status, loop and saved caller frames, and both clocks. They
produce 1,153 ordered transform writes, then 129 waveform words and the
output cursor. Pending requests, denied admission, empty intervals, and
missing backing RAM leave the previous output unchanged. O2 and UBSan
each pass 207,626,136 comparisons on the width-seven table 9 fixture
with the original interpreter's genuine MMU mapping and no faults. The
quiet first-band geometry, independently restarted IRQ, and authored
partial-read regressions also pass.

### Next-band clear and 64-point transform admission

The first band leaves a descriptor for a 64-point FFT. It skips 32 input
positions and clears 32 pairs. At the original board prelude in P5FCF5,
21 pairs have cleared and the saved DO holds 11 remaining. Native
processing resumes that loop, publishes the next width and descriptor
cursor, and reaches the next transform without resetting the board clock.

| Boundary | Instructions from first publication | Model cycles | Ordered RAM stores |
|---|---:|---:|---:|
| P5FCF5, next-band clear prelude | 31 | 40 | 42 |
| P5FCCC, second-band transform call | 48 | 64 | 66 |
| P5FD10, initial accumulators prepared | 52 | 71 | 66 |
| P5FD25, work words published | 65 | 100 | 71 |
| P5FD36, first copy done | 202 | 247 | 199 |
| P5FD3A, first radix DO opened | 205 | 256 | 199 |
| P5FD4E, first 64-point radix deadline | 254 | 323 | 212 |

The two transform sizes share JSR entry, work-word, copy and radix
operations. In the second band, R4 initially holds the previous
output address. P5FD3C replaces it before the first radix operation
uses it. At P5FD4E the active radix holds LA=P5FD56, LC=15,
N0=N4=16 and M0=63. There is no pending interrupt. Both timed and
uninterrupted native paths match the 212 ordered stores observed in
the original. The native comparison also checks full registers, CCR,
saved caller SR, DO state and clock counters at every listed boundary.

### Second-band publication

The same retained radix, twiddle and publication kernels continue the
64-point transform from P5FD4E. The 64-point path uses the 63-word modifier
and two 32-word half-band copies. Board service admits 27 further
preludes without a new interrupt. The transform stays on the clock
started at the first-band entry.

| Boundary | Instructions from first publication | Model cycles | Ordered RAM stores |
|---|---:|---:|---:|
| P5FD4E, first 64-point radix prelude | 254 | 323 | 212 |
| P5FD57, first radix DO retired | 669 | 896 | 327 |
| P5FCCE, second transform returned | 1825 | 2253 | 776 |
| P5FCE9, second band published | 1967 | 2419 | 842 |

All 630 additional ordered writes match the original and uninterrupted
native frame. The 30 compared intervals retain the live register state,
including CCR, all active DO frames, the caller stack, and both counters.
The cache cursor advances by 65 at publication, after the 64 samples
and repeated endpoint.

### Third-band entry

The third band retains the 64-point geometry and uses a descriptor
with a 16-position skip and 16-pair clear. The shared entry, copy and
radix operations run from second-band publication to the first original
third-band prelude. This deadline falls later in the first radix DO
than the second band's first deadline.

| Boundary | Instructions from second publication | Model cycles | Ordered RAM stores |
|---|---:|---:|---:|
| P5FCCC, third-band transform call | 32 | 48 | 34 |
| P5FD10, initial accumulators prepared | 36 | 55 | 34 |
| P5FD25, work words published | 49 | 84 | 39 |
| P5FD36, first copy done | 186 | 231 | 167 |
| P5FD3A, first radix DO opened | 189 | 240 | 167 |
| P5FD55, first third-band prelude | 390 | 518 | 222 |

The original board reaches P5FD55 with LA=P5FD56, LC=10, N0=16,
M0=63, SR=0x8054 and no pending IRQ. It schedules the next deadline
at instruction 551 relative to second-band publication. The six
retained boundaries and 222 ordered writes match native execution.
The cache cursor still points to the end of the second band.

### Third-band publication and fourth-band decision

The third 64-point transform reuses the same staged radix, twiddle and
publication kernels. The original and native clocks match across 31
intervals after P5FD55, including 28 further board preludes. No new IRQ
is pending at those preludes.

| Boundary | Instructions from second publication | Model cycles | Ordered RAM stores |
|---|---:|---:|---:|
| P5FD55, first third-band prelude | 390 | 518 | 222 |
| P5FD57, first radix DO retired | 653 | 880 | 295 |
| P5FCCE, third transform returned | 1809 | 2237 | 744 |
| P5FCE9, third band published | 1951 | 2403 | 810 |

The third band writes 588 further words after its first prelude, with
the same order and values as the original and uninterrupted native
frame. At publication the cache cursor advances by 65 cells. The
original tests the next descriptor at P5FCEA and branches from P5FCEC.
It reaches the nonterminal P5FCED three instructions and eight model
cycles after publication. The fourth band again has 64 points, with an
8-position skip and an 8-pair clear.

### Descriptor loop through the final contiguous 64-point band

The checker now walks the native descriptor stream after third-band
publication with one retained transform state and one ordered write
journal. At each original deadline it resumes whichever existing stage
owns that PC. The fourth band exercises two deadlines in the first copy,
including one with a loaded pair awaiting its store. It publishes the
same 65 cache cells as the other 64-point bands.

| Boundary | Instructions from third publication | Model cycles | State |
|---|---:|---:|---|
| P5FD33, copy store pending | 81 | 126 | LA=P5FD33, LC=48 |
| P5FD32, next copy load pending | 160 | 205 | LA=P5FD33, LC=8 |
| P5FCE9, fourth band published | 1943 | 2395 | 794 ordered writes |

The checker matches 31 retained intervals and 23 original board preludes
for the fourth band. The following descriptor selects a 32-point FFT
with a 4-position skip and a 4-pair clear. The native cursor stays at
P5FCE9 before executing that geometry. The original takes its nonterminal
P5FCED branch and reaches the next live prelude at P5FCF1.

The live native schedule is qualified from the declared P5FCA2 restart
through fourth-band publication. The 32-point continuation, frame
retirement, arbitrary retained geometry and ordinary Engine admission
have separate gates.

Complete native control mapping is still unfinished; the
[supervisor activation contract](ti2-native-supervisor-activation.md) and
[frontend coverage audit](ti2-native-control-mapping.md) retain those limits.
