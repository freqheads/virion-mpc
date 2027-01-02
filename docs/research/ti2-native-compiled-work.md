# Relocated oscillator records in the TI2 work graph

The original P5513D call emits the P565BA work template at X1F67. The
P54C2A census and P54C72 physical pass must run while this graph is still the
master. P54D3F initializes its allocated globals. P543D0 then copies the
X1F68 words to the actual linked allocation published at X1F88 and points R3
at the new work block. The original P0F59 reads the first runtime PC from
that block and advances R3 to the first argument. This order matters. The
first unbound execution reached its threaded successor but retained a
symbolic output operand, so it did not supply a valid audio-buffer witness.

Using a frozen, authenticated local TI2 loader and matching debugger-off
interpreter archives, the Classic-first and Wavetable-second control matches
the final values at addresses touched by 205 native physical-binding stores
and 98 original master-to-live copy words. The table shows the retained
invocations and the actual next dispatch after each significant boundary.
Addresses are for this allocation and code relocation only.

| Boundary | Offset from X1F88 | Relocated PC | R3 at entry |
| --- | ---: | ---: | ---: |
| Original work prefix P563DD | 0x00 | 0x13CD | 0x800A6 |
| Classic copy P56798 | 0x0B | 0x1434 | 0x800B1 |
| Classic successor, gate P54EAC | 0x0E | 0x141B | 0x800B4 |
| Wavetable first node P59234 | 0x14 | 0x1447 | 0x800BA |
| Wavetable successor, gain P5AF5F | 0x2D | 0x15E9 | 0x800D3 |
| Gain successor, gate P54E0B | 0x32 | 0x125D | 0x800D8 |
| Original second source prefix P56421 | 0x5F | 0x166C | 0x80105 |

The original code copied at the first and later voice entries begins with
the actual instructions at P563DD and P56421, respectively. The witness
compares seven and six copied words. The original threaded successor
addresses come from the live allocation. A sentinel or forced return never
replaces the actual successor.

## Controlled retained comparison

Four repeat visits exercise both source invocations independently of the
preceding voice-control nodes. The controlled cohort starts each invocation
with linear modifiers and SR0x300. The Classic port receives an explicit
64-word probe with two lookahead words. The Wavetable port uses identity zero
and the original loader's resident P5FB87 waveform. It has no synthetic
decoded table. Explicit working pitch changes between visits. The
Wavetable's real gain successor executes directly with retained history and
steady, zero, and reversed target values. Original and native memories
receive the same declared controls and evolve independently once initialized.

| Check | Result |
| --- | ---: |
| Classic and Wavetable source visits | 8 |
| Wavetable-to-gain continuations | 4 |
| Exact X/Y words compared per boundary | 917,504 |
| Total exact X/Y words | 11,010,048 |
| Nonzero Classic and Wavetable output words | 256 each |
| Nonzero gain output words | 255 |
| Wavetable phase and mixer-history changes | 4 and 3 |

Both sources reach their actual R3/R5 successors. The phase and gain stores
remain in the live allocation. The original master retains its initial phase
and gain-history words, including the gain constructor's minimum-word
initialization sentinel. The checked scope excludes full audio parity,
normal Note On scheduling, active decoded-cache generation, and whole-graph
native execution.

## Original-selected work path

The same live graph also runs from the original P0F59 through the relocated
P563DD body, with initial PART, physical voice, LFO callback and buffer
geometry provided by the fixture. The original prefix produces the actual
Classic buffer and Wavetable descriptor controls. This comparison copies
original memory once at the first threaded gate. The native gate, source and
mixer steps then run independently and must reach each real R3/R5 successor.

Ten boundaries match all 917,504 X/Y words each. They cover five gates, both
source invocations, and the gain, gain-add and X-to-Y mixer stages.
The Classic and Wavetable outputs contain 510 and 512 nonzero words,
respectively. The fixture uses the plain mixed route, which bypasses the gated
P5B075 multiply. M6 stays linear at the observed boundaries. The original
P56421 body and P0F60 completion unwind the original stack. The focused
native comparison ends at the beginning of the relocated P56421 body.
Separate original checks exercise P5B085 multiply and P567B7 copy with
active signals and aliasing. They pass 256 cases and 655,360 exact X/Y
comparisons per build at O2 and under UBSan.

## Complete Engine work call

The optional Engine comparison begins with the same prepared PART and live
graph immediately before P0F59. It initializes the Engine with the
authenticated primary, LFO, envelope, noise and matrix resources. The
single-transaction Engine call reaches the fixed journal limit at P0F60 and
returns capacity with the caller context and journal intact.

The staged Engine path completes all 16 steps with both compiled sources and
8,513 published journal entries. After the complete original call returns,
all 1,048,576 compared P/X/Y words match, including the final voice and ring
state. This passes at O2 and under UBSan for the prepared Classic and resident
Wavetable lane pair.

The high-mode transition cohort starts one step earlier at P543D0, with
current/previous modes three and five. Native and original allocate the same
new live block and copy the original master. The staged native path completes
17 steps and 8,619 stores. The complete P/X/Y image and final R3/R5 match.
The original master remains unchanged. The one-transaction call records the
same capacity failure with unchanged initial context. The staged comparison
passes at O2 and under UBSan.

## Dual Wavetable work call

The dual-Wavetable cohort changes both constructor selectors and the two
live PART model fields to model two. Both lanes use original resident wave
zero. They share the relocated executable PC but retain distinct cursor
positions and phase histories. The original call reaches P72F and P566C6
once each and bypasses P430. Both phase histories advance and all 512 words
in the source mix are nonzero.

The original P543D0 transition copies 120 work words. The Engine's
single-transaction P0F59 call publishes 5,953 stores and matches the complete
1,048,576-word P/X/Y image and final R3/R5 at O2 and under UBSan.

The separate constructor inventory verified 256 original graph shapes across
all 64 source pairs and four flag combinations. It matched 77,439 emitted
record and continuation checks and found native handlers for all ten
non-source work constructors. Runtime qualification across source pairs,
real-time note admission, host audio and hardware execution remain separate.

## Host playback boundary

Desktop and MPC still call the ordinary Engine renderer. The resident-zero
reference confirms that TI2 reads this waveform immediately. Enabling the
same readiness in ordinary Virion exposed a different first-vector phase for
both checked presets. TI2 uses the live shared Y4A/Y4B random state, while the
ordinary Engine starts from its fixed seed. The host default remains on its
existing path. A complete playback switch requires one retained owner across
startup, preset selection, MIDI, oscillator work, asynchronous cache service
and audio export. The resident readiness candidate and its two causal
comparisons remain local.

The focused Engine, supervisor, source and resource-backed oscillator tests
passed. The broader native `make all test` run reached its 600-second limit
during the OSC3 transition test, so it does not qualify the complete suite.

## Retained scheduler and output handoff

The staged E8E and P5443D paths use the same selection and retirement routines
as the atomic supervisor. A work record can publish successive bounded
journals to one retained RAM owner. The selected P545FE path runs the same
work graph after the cache. Separate fixtures cover two active voices on each
visit, with and without the additional P54624 work. When admitted, that work
adds one work return and two compiled source calls per visit.

The DE0 fixture executes actual E04 and E65 gain nodes at nonzero transfer,
then compares the original P53859 cache call and its P5385B return. Both
voices retain distinct work allocations and advance their Wavetable phases
on the second visit. The base comparison uses an idle request queue. The
active-cache variant starts with the selected nonresident wavetable absent.
The first voice visit queues its real definition, the native FFT publishes
12 decoded frames, two original DMA0 interrupts complete workspace releases,
and the second voice visit makes 2,048 nonzero reads of the decoded sample
payload. Both builds match the original register file and all 8,388,608
compared memory words through output. DMA admission in this fixture is at the
declared cache-return boundary with an explicit wait site. The larger cache
cohort exercises mid-service events separately. [Cache service qualification](ti2-native-cache-frontiers.md)

The joined DE0 comparison continues through the original input, idle builder,
resource poll and direct-output descriptor. The descriptor reads the actual
oscillator work mix. Both visits changed nonzero output words, with
8,388,608 exact P/X/Y comparisons at the declared boundaries. The output
comparison ends before ESAI scheduling at P55259. The descriptor writes into
the work mix it reads; it exercises the DSP transfer on real generated words.

| Reference entry | Work returns | Compiled source calls | Exact memory comparisons |
| --- | ---: | ---: | ---: |
| E8E | 4 | 8 | 2,097,152 |
| P5443D | 4 | 8 | 2,097,152 |
| DE0 through output | 4 | 8 | 8,388,608 |
| DE0 with original MAIN audio constructor | 4 | 8 | 8,388,608 |
| DE0 with an active wavetable cache request and subsequent payload reads | 4 | 8 | 8,388,608 |
| HyperSaw and Wavetable through DE0 and output | 4 | 8 | 8,388,608 |
| Each of source models 2–7 paired with Wavetable through DE0 and output | 4 | 8 | 8,388,608 |
| P545FE, budget suppresses extra work | 4 | 8 | 2,097,152 |
| P545FE with additional work | 6 | 12 | 2,097,152 |

The O2 and UBSan runs pass these cases with genuine MMU mapping and zero faults.
The preserved atomic controls pass 4,864 supervisor and 768 retained-tail
scenarios. The first DE0 gain fixture used the exact midpoint null; the
nonzero-gain fixture replaces that test input. The first extra-work fixture
lacked the program's PART pointer. A second attempt changed unrelated voice
inputs and rejected the ordinary voice. Both failures remain in the private
receipts; the final fixture supplies the missing pointer without those edits.

The MAIN constructor cohort uses the original audio graph, its actual PART
pointer, and a fresh P257 selection on every visit. An earlier fixture skipped
that selection and the original also faulted on the next visit. The final
fixture deliberately enters at DE0 with an authored control graph, and exercises
the idle builder and cache.

HyperSaw changes the relocated P58059 event branch according to whether its
periods match. The retained dispatcher publishes that write in the same
ordered journal as its source RAM. Its prepare node also returns N3, with
`0x21` for cold preparation and `0x10 − impulsePairs` for warm preparation.
The graph carries the last value actually written by that node. Other source
invocations leave N3 alone. The first comparison exposed the missing relocated
P store; the next exposed the N3 mismatch after the P/X/Y image already matched.
Correcting both passes the strict post-cache and output register comparisons.

The three conditional work gates load their live branch displacement into N4
on both branches. The unconditional gate preserves N4. The independent gate
comparison checks this with a nonzero incoming N4 across all 8,192 original
visits. The physical-output fixture exposed this return value because the
direct E65 route carries the gate state into the main tail.

## MAIN voice insertion and stereo postmix

The focused `main-insert-program` fixture uses the original two voice-ring
drain descriptors and the original stereo postmix descriptor. It constructs
their relocated records with the original MAIN compiler, builds the real
voice rings from a retained Classic/Wavetable pair, then runs the ring drains,
postmix and output shaping. It observes 256 nonzero insert words and 254
nonzero physical ring words across two visits, with signal independently
required on lanes 12 and 28. Optimized and UBSan each match 8,388,608 physical
memory words and the compared register boundaries. This fixture selects the
three audio descriptors without running the intervening full MAIN effects.
`main-tail-program` separately starts at the original stereo postmix
descriptor and takes its input directly from the held-note rings.

The graph also owns the original detector reset, scalar transfer, current and
previous history gate, voice-ring copy and clear, and both activity watches.
The `check_canonical_graph_nodes.py --main-prefix` cohort matches 201,332,352
memory and register values in each build. It covers both gate branches,
linear and wrapped ring reads, the inactivity clear and the forced-release
gain ramp. The voice-ring input-mix branch needs the separate original
P53E4B owner before it can be admitted.

The retained audio scheduler authenticates every compiled body and executes
only the native bodies its original branches reach. An authenticated but
unrecovered body causes atomic rejection if a branch reaches it. The explicit
`main-bus-program` comparison uses the complete original MAIN constructor
with neutral global effects and late-delay controls. The retained output runs
through both voice-ring drains, MAIN's high-pass, dry gain, Classic delay and
reverb dispatch, Analog Boost and activity watches to stereo postmix. Its
optimized and UBSan executions each match 8,388,608 memory words, with 256
nonzero insert words and 254 nonzero output-ring words. The first numerical
match used a runner that changed during the test. Both final frozen suites
passed 19 scheduler cases with genuine memory mapping, no emulator faults
and verified scratch cleanup. The authored nonneutral graph paths and the
continuous two-board peripheral scheduler still require qualification before
ordinary plugin rendering can use this path.

`main-primary-program` retains the generated and shaped Y ring through one
real P5200A wait. It uses the measured 48 kHz clock, the original two-slot X
and three-slot Y transmitters, and the original Y-frame interrupt that writes
X TX2. One nonzero oscillator word reaches the two-slot primary TX callback.
Both optimized and UBSan comparisons match all twelve TX slot/lane words,
the wait's instruction and model-cycle counts, peripheral deadlines, registers
and 9,437,184 physical memory words across the full fixture. The original
reference and native port start at the same deliberately selected first-slot
edge with no external input callback. This covers one board and one output
wait. The peer link, full two-DSP startup and continuous host output are
separate integration work.

An earlier primary diagnostic blocked in the emulator's default host-input
FIFO. The final fixture detaches that callback, matching the independent
no-external-input setup. A separate attempt manually reentered the wait with
a pending Y interrupt and diverged at the next call. The final comparison
retains the single original wait rather than bypassing its surrounding live
interrupt and budget decisions.

`cache-primary-program` uses the same output wait after a live cache miss.
The original request decodes 12 frames, completes two DMA transfers and
uses the resident payload for 2,048 reads on the next source visit. Both
optimized and UBSan runs match 9,437,184 physical memory words and all
compared serial lanes, with 248 nonzero shaped ring words and a nonzero
TX2 word. The separate `main-raw511-program` control retains the active
late-delay storage on both channels across both visits. That control matches
8,388,608 words and four delay owner visits after the fixture binds the
compiled MAIN graph before continuing. The three profiles share the final
private `retained-full-source-output-*-01.json` receipts.

`cache-primary-waits-program` starts the reader at the last shaped frame and
keeps the same port clocks, interrupt state, ring memory, and R7 after the
first P5200A return. The next three calls follow the original P5525F and
P55259 ring-budget branch through P5525D. The native comparison retains its
own next prelude deadline and verifies it against the original after every
poll step.

The O2 and UBSan runs each match four X frames, eight Y frames, eight
Y-frame master vectors, and two nonzero TX2 words. The wait sequence
retires 2,511 instructions in 11,125 model cycles. The full fixture matches
15,728,640 P/X/Y memory words with genuine MMU mapping and zero emulator
faults. The decoded-cache counts remain 12 frames, two DMA completions, and
2,048 live sample reads. This is continuous consumption within a single
producer epoch on the detached primary board. A second live producer epoch
and the full two-board path into Desktop and MPC remain to be integrated.

`canonical_wait_epoch::stepQuietBridge` runs the original post-poll and
ring-meter semantics as a guarded transaction. The physical R7 branch at
P5525F adds a call to P52011 and a return to the budget loop when R7 is above
`0x4bfe0`. The low and high paths retire 40 and 43 instructions in 73 and
84 model cycles, respectively, up to the next call or retirement. These
counts include the ring meter's repeated divide. The caller supplies the
earliest prelude across its active devices and complete interrupt facts.
The bridge leaves the journal and registers untouched when an event can
intervene.

The independent `--wait-epoch` check matches both sides of the pointer
threshold in eight original CPU cases, with seven retirements and one
return to the wait call. It also checks state preservation across 24
rejected event boundaries. Both builds pass with zero allocations in the
native bridge.
The private `retained-primary-waits-mmu-*-05.json` and
`retained-primary-quiet-bridge-mmu-*-05.json` receipts record the matched
source snapshot and verified workspace cleanup. The earlier O0 runs retain
the diagnostic retirement branch, the compile and Y-sink setup corrections,
and the run invalidated by the sandbox's shared-memory restriction.

`cache-primary-cycle-program` extends the same clocked setup until the
actual budget decision selects retirement. It returns through P55253 and
P55254, updates the producer's ring cursor, and reaches its next P53840
with the original clocks and IRQ history still live. The O0, O2, and UBSan
runs match 65 waits and budget decisions, 65 X and 130 Y transmit frames,
130 Y master vectors, two nonzero TX2 words, 41,061 retired instructions,
180,371 model cycles, and 145,752,064 physical RAM comparisons. The earlier
`cache-primary-retire-program` control starts on the first shaped frame and
reaches the same handoff through one wait. The final five-profile cohort
uses genuine MMU mapping and reports zero emulator faults. The private
`retained-primary-suite-mmu-*-09.json` receipts preserve both final runs.

The clocked retirement helper admits the original active-descriptor loop on
the event-free interval certified by its caller. The fixed retirement and
cursor-advance cost is 17 retired instructions and 50 model cycles, plus
seven instructions and 15 model cycles per active descriptor. The O2 and
UBSan `--wait-epoch` controls compare counts zero through three and four
actual cursor wraps, verify deadline rejection and inactive-descriptor
rollback, and record zero allocations. A deadline within the loop or an
inactive descriptor requiring separate timing preserves the original
boundary for finer-grained execution. The private
`retained-primary-clocked-retirement-control-mmu-*-08.json` receipts preserve
the independent controls. DSP Lab removed all comparison workspaces.

The guarded native `stepQuietInput` covers the first original call of the
next producer at P53840. The inactive-input route executes the P5F236
countdown, the literal callback RTS at P5F54D, and the shared P101 RTS back to
P53842. The interpreter confirms 13 instructions and 34 model cycles on both
sides of countdown zero. The independent O2 and UBSan controls match all 48
countdown, status and stack cases, including 50,331,648 exact image-word
comparisons in each build. The guard checks the live callback and input words
and certifies the complete quiet interval before committing any stores.

The `cache-primary-cycle-input-program` fixture reaches P53840 after the
same 65 waits and retirement. Its inactive input and literal callback match
the quiet route. The next board prelude is due after 12 instructions.
The first 12 instructions prepare the real P53842 frame and stop at P101.
The native audio prelude runs at the same deadline as the original, followed
by the one-instruction RTS. This tick leaves both pending FIFOs empty. The
fixture checks the next deadline, peripheral publication flags, registers,
stack and image at the continuation. It observes the incoming SR at P53840
because the preceding retirement check compares data and address registers.
The O0, O2, and UBSan runs match 41,074 instructions, 180,405 model cycles and
147,849,216 P/X/Y image words across the fixture. Native controls also verify
that an already queued interrupt retains its original admission and that the
split RTS can retire only once. The private
`clock-first-input-p101-{split,control}-mmu-*-06.json` receipts preserve both
final replay modes and verified workspace cleanup. The P53842 call to the
original clock service is the next live producer integration boundary.

The [source-frame boundary checks](ti2-native-source-frame-boundaries.md)
exercise the original shared random clock and the serial and cache handoffs.
The [pre-output checks](ti2-native-pre-output-frame.md) cover the input
mixer, builder dispatch and resource reclamation. The separate main output
tail comparison covers measured ring load, buffer clearing, telemetry and
accounting before the existing output/wait loop. Its 96 scenarios include
48 visits from the actual main-loop tail and 16 original clear paths.

## Replay

Use the exact DSP Lab pin in `requirements-dsp-lab.txt` and the matching
debugger-off original archives whose provenance identifies `FORCE_INTERPRETER`.
Fresh receipts are private. The recipe snapshots the compiled source and
headers in a DSP Lab workspace, validates firmware/library provenance, and
removes all temporary binary and loader products when the run exits.

```sh
python research/check_canonical_compiled_work.py \
  --firmware '/private/Access Virus TI.bin' \
  --original-source /private/gearmulator \
  --original-build /private/matching-interpreter-build \
  --output /private/fresh-compiled-work.json
```

The genuine local MMU mapping is required. A sandbox failure that causes the
interpreter to fall back to a different memory implementation invalidates the
run. No firmware, sample arrays, or extracted resources belong in the repo.
Add `--engine` for the complete Engine comparison or `--ubsan` for the
undefined-behavior-sanitized build. Use `--engine --transition` to start
before the high-mode work allocation and `--engine --dual-wavetable` to
exercise the two compiled sources. Use `--engine --voice-schedule program`
for DE0 through output. Use `--voice-schedule ordinary`, `alternate`,
`retained`, or `retained-extra` to select a scheduler entry explicitly.
`main-program` uses the short original MAIN template, `hypersaw-program` pairs
HyperSaw with Wavetable, and `advanced` repeats the joined test for models 2–7.
`cache-program` activates original decoded wavetable generation between visits.
Use `--engine --voice-schedule primary` to run all five physical-transmit
profiles through the complete wait and retirement cycle. The separate
`cache-primary-cycle-input-program` selector also checks the due P101
prelude on the next producer's opening call. Use
`research/check_canonical_program_supervisor.py --force-interpreter --wait-epoch`
for the independent bridge and cursor controls.

Use `--engine --voice-schedule main-live-fx-program` for the retained
48 kHz MAIN case with XFade 5 and Tape Free active. The case checks that both
Tape banks advance, the writer receives nonzero Classic/Wavetable audio,
the delayed return begins after the cold interval, and both stereo lanes
reach the final output. It also checks the scheduled cache-aging pass and
compares the full physical image and returned context throughout the eight
visits. The fixture uses separate on-chip X and Y buffers for the MAIN
drains and enough contiguous heap for the original stereo Tape allocation.
