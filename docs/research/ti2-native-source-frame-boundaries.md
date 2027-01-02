# Native TI2 source-frame boundaries

`canonical_source_clock_frame::prepare` composes P53840 through the actual
P5384B call site. It advances the shared oscillator and effects random pair
once via P53105. Y4A and Y4B enter the same provisional RAM journal as the
following timing and MIDI services. The next call is P5630A. The caller owns
its return frame and the publication of the journal.

The original comparison stops before the P5384B JSR. Stopping at the P5630A
entry instead adds one real hardware stack frame. Two earlier attempts failed
the expected pre-call stack check for that reason. A subsequent sandboxed run
could not open shared memory for MMU mapping. The successful runs used genuine
MMU mapping.

The [MIDI-aware source-frame integration](ti2-native-source-midi-frame.md)
adds explicit native retained-queue ownership to this prefix and an Engine
endpoint through the pre-serial global frame. Its queue State carries actual
C2 alongside the registers; active note and controller cohorts remain separate
from the idle-queue global-frame cohort below.

`canonical_post_serial_frame::prepare` accepts a completed original P5206D
native serial session. It consumes that session's registers and ordered CPU
journal, then runs P5CE77, the actual return at P54BA5, smoothing P55A4D, the
P548EA load governor and P54149's P54AE2 graph-growth call. The bridge returns
the real DE0 voice-supervisor entry. Incomplete serial work, the wrong serial
entry or an unresolved fast instruction rejects without modifying output. The
caller owns the P56341/P5384D return stack and the serial peripheral state.

The standalone clock and post-serial comparisons use 96 supplied RAM contexts
with three consecutive visits each. They check all represented registers and
physical memory, including the original stack and loop boundaries. The
post-serial comparison executes both actual JSRs and both returns. It supplies
the canonical pre-serial context at P5633F, so the separately qualified P5630A
body is outside that comparison.

| Native boundary | Visits | Exact register/RAM/I-O checks | Largest local journal contribution |
| --- | ---: | ---: | ---: |
| P53840 to P5384B | 288 | 301,998,816 | 51 |
| P53840 to P5633F | 396 | 415,247,580 | 6,961 |
| P5384D to P0DE0 | 288 | 302,007,168 | 63 |
| P5385B to P5385F | 288 | 302,007,168 | 6,781 |

All 288 clock visits advance the phase pair. The comparison observes 32 MIDI
receive and 48 MIDI transmit visits. The post-serial comparison includes 96
serial count stores, 144 actual smoothing stores, 149 graph-growth stores
and 120 governor delay visits. The original interpreter returns no faults.
Optimized and ASan/UBSan checks agree. Native unit tests check journal order,
retention, missing/unknown inputs, atomic rejection and zero allocations.

Run `research/check_canonical_global_frame.py` with `--source-clock-prefix`,
`--joined-clock`, `--post-serial-bridge` or `--post-cache-bridge`, a fresh output
receipt, the authenticated local firmware, and the provenance-verified
interpreter archives. Add `--ubsan --asan` for the sanitized gate. DSP Lab
removes the compiled checkers and loaded seed image.

The serial cohort exercises the original MIDI and countdown returns. Full
serial recalibration and its 8192-word clear require their own publication and
capacity check when joining this bridge to the global frame. Hardware time,
live IRQ scheduling, the DE0 supervisor and desktop or MPC playback remain
outside the scope of these results.

## Joined clock and global controls

`canonical_pre_serial_frame::prepare` feeds the clock journal directly into
P5630A and runs until its pre-serial P5633F boundary. The transaction augments
the supplied caller stack with the original P5384D return from the P5384B JSR.
The serial owner receives that caller stack before the original P5633F JSR
would push its own P56341 return. If either native preparation rejects, the
original input registers, caller journal and dependency policies remain intact.

The opt-in original comparison uses a fixed subset of the existing global
frame fixtures. It independently reads the shared phase pair at the return
from P53105, then checks physical RAM, the supported peripherals, the complete
represented registers and both actual SSH words at P5633F. Across 132 scenes
with three retained visits each, all 396 original phase pairs match in both
optimized and ASan/UBSan checks. There are
44 MIDI receive visits, 82 transmit visits, 2,044 control callbacks, 99 selected
program visits, 99 arpeggiator visits, 33 pending releases, 3,168 reset messages,
and 86 visits with input-buffer writes. The first combined fixture inherited
random audio at the transport cue and faulted when the clock prefix interpreted
it as an event pointer. Follow-up fixtures put the idle cue at its actual
scene-specific ring offset. The standalone global-frame recipe continues to use
the original fixture allocation and entry point. Both recipes build original
and native test programs from a frozen source copy.

## Retained work after cache return

`canonical_post_cache_frame::prepare` consumes the staged P5FBAB cache owner's
completed cursor after the caller publishes its last plan. P5385B invokes the
existing P5CC42 buffer selector and transfers. P5385D jumps to the native P545FE
retained-program and extra-work scheduler. Both share the post-cache CPU
journal and original caller SSH/LA. A rejected retained visit rolls back the
preceding buffer changes. Successful completion hands P5385F to the output
preparation owner. A queued DMA keeps its original resource owner.

The independent comparison executes the actual P53859 JSR. Last jumps to the
shared original P101 return include 96 budget returns, 160 idle returns, and
32 empty pending scans. The bridge then matches 48 original buffer swaps,
157 retained-program visits, and 82 extra-work visits. The cache prefixes in
this cohort issue no DMA. Optimized and ASan/UBSan checks agree. Earlier
resource and cache tests qualify further eventful prefixes separately. The
ordinary VST3/MPC render path remains outside this comparison.

## Physical ESAI output during the wait

`canonical_wait_esai::Poll` continues the actual P5525D call through P5200A.
It uses the retained serial CPU session, the concrete ESAI/DAX prelude, and
the native vector dispatcher on a single set of peripheral owners. The
caller supplies the real instruction and model-cycle counters, P5525F
return stack, board deadline decision, and request completeness. A long
interrupt returns to the interrupted polling instruction. A fast pair
retires that instruction within its own prelude. Successful steps retain
the serial clock, TX/RX words and queued interrupt order. The CPU journal
remains provisional until the actual RTS. Published frames belong to the
caller and must be consumed once.

The original-interpreter check uses four separate MMU-mapped fixtures. It
compares the original instruction deadlines and both CPU counters at each
boundary, along with the register file, P5525F stack, TFS/status, R7/X17,
pending vectors and every slot/lane sent to the serial callback. An
unavailable TX sink causes no committed clock, slot, IRQ or RAM changes and
the same prelude succeeds once capacity is restored.

Both optimized and ASan/UBSan checks passed 89,628 comparisons at zero
error. They include 955 ordinary steps, five long returns, four fast
pairs, 13 peripheral preludes, seven serial output callbacks and one
nonzero output frame carrying a known word from the active P55440
descriptor. That fixture executes the original P55257 output and meter
branch to P5525D. All 64 shaped words in the physical Y ring match. The
fixture holds the clock through that prefix, then restarts the actual
clock at P5525D and retains the native output journal into the clocked
wait. No fixture adds a TFS edge or changes the peak word during the
poll. The native calls performed zero allocations.

The first compile failed because the test alias conflicted with the
system `wait` symbol. The earlier successful wait-only test checked
81,254 values without the active output prefix. The final
`wait-esai-ring-o2-01.json` and `wait-esai-ring-san-01.json` receipts
preserve the genuine firmware and archive provenance, original device
logs and scratch cleanup.

Use `--wait-esai` on the same reference command with a fresh receipt. The
sealed test uses bounded fixture RAM and an instruction-clock ESAI setup.
The original board provides every prelude deadline, with HDI, timers and
DMA inactive. The original hardware model can take the earliest deadline
from any of those peripherals or an external board callback. This check
does not qualify that shared scheduler for active sources.

This fixture validates transfer from the physical Y ring to X ESAI TX.
The reference's primary stereo also adds the second DSP's marker-aligned
ESAI1 contribution to the master TX2 two-slot stream. The [main stereo
decoder](ti2-native-stereo-output.md) independently matches that formatter
for supplied packets. The four-slot wait fixture does not generate the
matching two-DSP packet pair or connect the OSC work buffer to its physical
descriptor. Both plugin render paths still need that continuous handoff
and delivered PCM checks before the remaining audible generator fallbacks
can be retired.

## Linked wait and host PCM

`Poll::stepLinked` prepares the peer receive token and the primary queue
capacities from the retained transport, then runs the same CPU step as the
direct wait. It publishes the serial effects only after the ordinary or
interrupt step has succeeded. Rejecting a frame shape leaves the CPU,
port clock and transport at the original retry boundary.

The six-scene O2 and ASan/UBSan comparison passes 125,605 exact checks
with genuine MMU mapping and zero emulator faults. The fifth and sixth
scenes use the original two-slot master X output and an explicit synthetic
inactive slave input. They yield two stereo samples equal to the original
TX2 callbacks and test a one-slot frame rejection at the same CPU boundary.
The sixth scene also admits a real host receive interrupt while waiting.
The original and native handlers pop the same packet, advance the same
short-message pointer and return to the same waiting operation. Withdrawing
the host stability fact checks rollback of the pending request and packet
before the original interrupt is run. The clocked peer comparison separately
proves active slave audio and bidirectional Y control. The first expanded
wait receipt passed the numerical and rollback checks. Its MMU gate still
expected four mappings. The final strict gate requires six, one per
scene. Both completed comparisons removed their temporary builds.

## Shared board prelude

The stock native board prelude services ESAI and DAX before HDI, then
the timers and resource-clear DMA0. The deadline is the earliest of the
current device returns and the external callback hint. Use the actual
retired instruction count when admitting the prelude. When DMA0 fills the
IRQ queue or its completion store exceeds capacity, the same boundary can
be retried with the audio, host, timer and DMA states unchanged.

The `--board-prelude` original comparison runs the actual combined
peripheral call with ESAI transmit, host receive, timer overflow/compare
and a DMA0 completion due together. O2 and ASan/UBSan match all five
pending and delivered IRQs in order, the serial word, timer readback,
post-completion DMA control and the absolute deadline. A disabled-device
control checks the external callback as the earliest deadline. Both runs
use two genuine MMU mappings and leave no scratch artifacts. The native
test separately exercises DAX, all three timer counters and 13 requests
at one boundary, with late capacity rejection, exact retry and zero
processing allocations.

## Next producer timing

The retained P53842 return now enters native tempo processing through the
original P53105 and P53ED0 calls. The live selector reaches P53F00 and then
P53F1A. The first peripheral deadline is 78 retired instructions after
P53842. The P53F32 divide repeat has already started and retires as one group.
The board service runs at P53F34 after 83 instructions and 154 model cycles.
That visit emits no serial frame or IRQ in this scene. The native tempo
caller returns to P53107 after 86 retired instructions and 161 model cycles.

`canonical_tempo_frame::step` admits one ordinary retirement at a time,
including the full repeat group. It forwards staged Y-memory writes and
preserves the original return stack and condition codes. The board caller
retains peripheral deadlines and supplies ordinary admission. A rejected
admission leaves the clock, registers and write journal at the retry boundary.
The retained comparison validates every PC, register set, status, stack top,
retirement time and tempo write, then compares the full P/X/Y image.

P5311C publishes the tracked phase and rates in five ordered writes. Its
quiet continuation finishes at P53109, after another 21 instructions and
49 model cycles. The following P5319C pulse producer reaches its live
board prelude at P531B1, 124 instructions and 241 model cycles from P53842.
The original serial interrupt is serviced by the same native dispatcher used
for the output wait. The pulse service returns to P5310B after 25 ordinary
retirements and one interrupt.

The initial trace under the filesystem sandbox could not establish the
interpreter's shared-memory mapping. Its result served only as a diagnostic.
A separate selector comparison exposed a timing error in the untaken reset
branch. Both outcomes of that branch consume four model cycles. The first
joined pulse attempt also exposed the live interrupt at the next instruction.
The narrower quiet-board control does not exercise this interrupt.

The optimized retained run through P5310B compared 150,994,944 memory words,
65 waits, 195 serial frames and 2,048 cached source reads. The separate
`--tempo` O2 and UBSan controls each compared 1,260,896 values across 448
selector and pulse cases, including 224 nonzero pulses, 224 silent pulses,
and 33 directed limited transfers. The focused
native test checks missing RAM, a deferred board prelude, full-journal retry,
actual repeat arithmetic and zero allocations.

### Retained clock return

The live clock now continues past P5310B through secondary phase history,
the tempo indicator and MIDI clock gates, and the P53111 random-state
recurrence. It returns through the original outer frame at P53844. The
positive indicator sends three host queue words. Each P523C1 HCR write
wakes the full native board prelude, including the real disabled DMA0 and
HDI state. The output fixture keeps the host port disabled and has no HDI
interrupt. Its selected panel part points to the program already installed
in the two-voice fixture.

The retained comparison passes 124 tail instructions in 255 model cycles
and compares 152,043,520 memory words over the complete replay. The live
Y4A/Y4B pair changes from `0x200000/0xf00000` to `0x100000/0x080000`. The
separate reference control adds 448 secondary-clock histories and 448
P53111 random pairs, with 1,713,712 exact comparisons. The native
regression also checks that both words of the P53156 phase store retire
together when a peripheral boundary or short journal delays the operation.

The first original-only trace reached P53844 with three invalid reads in
P56189. The fixture lacked the selected-panel program linkage. A later
native retry exposed a disabled DMA0 register mismatch at the first HCR
wake. Reading the actual disabled registers from the original board
resolved that prelude admission. The live clock covers P56189 with the
selected program already loaded. The P56193 program-load branch has its
own pending timed continuation.

### Retained ring-marker entry

The same caller now continues into the ring-marker setup. The observed
unaligned-peer branch at P53C6F goes to P53E85, publishes Y4A005, and reaches
P53E91 with the actual P53846 return frame. The end-to-end check compares all
registers and physical RAM at the boundary, including retained Y4A/Y4B. The
13 ordinary instructions use 35 model cycles. At the boundary the existing
board deadline is 85 instructions away. A deliberately shorter boundary
rejects without publishing the marker or advancing registers.

The counted scan at P53E91 resumes with the same board and interrupt
owners. It restores the hardware loop and call frames at P53846. The
untouched fixture exhausts the 512 peer slots. A second fixture supplies
the peer marker at slot 23 and takes the original found branch through
ring-pointer adjustment. Neither fixture restarts the clocks or seeds
the oscillator/effects random state at the scan entry.

| Retained scan branch | Iterations | Board preludes | IRQs | TX frames | Instructions | Model cycles |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Authored marker at slot 23 | 24 | 1 | 2 | 1 | 152 | 268 |
| Untouched peer ring | 512 | 30 | 11 | 5 | 2,162 | 3,780 |

The genuine-MMU comparison records each original prelude inside the
interpreter's grouped DO, including LA, LC, PC, the loop stack and both
CPU counters. Fixed local buffers retain every transmitted frame in order.
Both branches match 154,140,672 physical memory words across each complete
replay. The authored branch initially returned five model cycles early.
The two interrupt-mask writes and the short X17 store accounted for the
difference. Run `research/check_canonical_compiled_work.py --engine
--voice-schedule ring-marker-scan` with authenticated local firmware and
interpreter inputs to reproduce both branches.

### Retained MIDI and panel callers

The untouched ring continues through P5586E with the live X5595E
receiver at the stock P101 return. The following P529FD and P0D8F calls
preserve that same timeline. P529FD takes its idle return, and P0D8F
uses the actual P522BE and P5226E empty receive paths. The authored marker
control still ends at P53846.

The original P5384B JSR publishes P5384D and enters P5630A after
65 counted instructions and 156 model cycles in the MIDI span. The
retained clock, ring, and MIDI fixtures preserve Y4A/Y4B through this boundary.

### Retained selected-program control

The uninterrupted global-control prefix publishes its bounds and state
words in their original order. The real P560D8 call reuses the timed
P24C/P113 part selector previously exercised by the clock path. The
untouched fixture returns to P5632E after 47 instructions and 115 model
cycles. It takes P560D8's part-status return, between the existing board
deadlines, with no new prelude or IRQ. The comparator checks each store
and the original registers, flags and call frames at every retirement.

### Retained arpeggiator program preparation

The P560A6 program walk takes the active preparation branch at P560B3
in the untouched fixture. The native replay follows the actual P102
walker and publishes the arpeggiator's three timing words before entering
P257. The genuine-MMU comparison reaches P257 with P560CE, P56330, and
P5384D on the retained stack. From P5630A this spans 94 instructions and
222 model cycles, between board preludes, with unchanged Y4A/Y4B.

### Retained arpeggiator part resolution

P257 resolves the part through P1D6 in the same board epoch. The timed
return uses 12 instructions and 25 model cycles. Its part registers and
two ordered scratch writes also match the existing native part resolver.
The untouched fixture reads a zero ARP-enable cell, so the original
conditional P5148C call falls through.

The remaining program walk reaches the original P53632 pending-release
entry after 19 instructions and 52 model cycles, including one matched
board prelude. It retains P56332 and P5384D on the stack and preserves the
shared phase pair. The complete replay matches 158,334,976 memory words.
The active P5148C path has a separate clockless native check.

### Retained pending release and MIDI dump

The live high-water is one physical slot, with a zero slot tag and zero
deferred-part pointer. The original P53632 run scans that slot without
emitting a release. The existing native pending-release helper agrees
on the resulting registers and empty journal. The counted group admits
only a board interval long enough for all five counted instructions.
The complete pending-release body consumes 16 instructions and 33 model
cycles.

The zero MIDI-dump cue takes the stock P523CD return. That call and the
next JSR use six instructions and 19 model cycles. The exact untouched
timeline reaches P530B6 with P56336 and P5384D on the stack, retaining
Y4A/Y4B and matching 160,432,128 replay memory words. No new board prelude
or IRQ occurs in this bounded segment. The timed P530B6 scratch producer
now continues on the same board epoch.

### Retained scratch and controller setup

The P530B6 scratch producer publishes the same six ordered X/Y writes
and accumulator value as the existing native global-input routine. The
original and native runs agree on eight instructions and 19 model cycles.
The P56336 caller and P51A80 setup then reach P0C1C with P56338 and P5384D
on the live stack. This segment includes four matched board preludes and
two admitted interrupts. It retains Y4A/Y4B and matches 163,577,856 replay
memory words. The untouched queue has no active descriptors in its 16
slots, and the next board prelude is 113 instructions away at P0C1C.

### Retained idle controller scan

P0C1C visits all 16 idle controller records and returns to P56338
in 82 instructions and 152 model cycles. A separate native aggregate
check agrees on the zero callbacks, empty journal and endpoint registers.
Both return frames and the enclosing hardware-loop registers are checked.
The board deadline stays fixed and is 31 instructions away at P56338.
The replay matches 164,626,432 memory words. An interval one instruction
short of the counted group rejects without changing its state. Active
records or interrupts inside the loop need the timed callback owner.

### Retained reset and seed setup

P52F9D takes the ordinary countdown branch with both inputs at 750.
The timed call clamps the count at 750 and decrements the hold to 749.
Its two ordered writes and endpoint accumulator match the existing
native reset service, with no reset callbacks. The call and return take
17 instructions and 38 model cycles. The following P922 setup takes
eight instructions and 12 model cycles, reaching P92A with the original
P5633B frame, ring address and accumulator inputs. Y4A/Y4B are unchanged.
The complete comparison matches 166,723,584 memory words. The board
prelude is now six instructions away, inside the 13-instruction seed
loop. The next owner must observe the board inside that loop.

### Retained seed loop and return

The original four-round P92A seed loop takes 13 instructions and 17
model cycles. The native run checks the actual mid-loop prelude, with no
new IRQ or transmitted frame in this interval. It preserves LA, LC and
the saved frame while advancing X4C000–X4C003. The eight-instruction
tail publishes the original seed to Y46AC3 and returns to P5633B. Its
seed cells, accumulator and addressing state agree with the existing
native seed routine. The complete replay matches 168,820,736 memory
words and preserves Y4A/Y4B. The next prelude is 72 instructions away.
The live incoming audio scratch, input filter flag and attenuation flag
are zero, and the selected-part LFO callback is P4F1DC.

### Retained input and LFO selection

With the actual zero input cues, the timed P50565 mixer and P0D84
conditioner agree with the existing native owners on both accumulators
and their empty journals. Those calls consume five and eight instructions,
respectively. The P25D call takes six instructions to load the live
selector and dispatch to P4F1DC. The original P5633F and P5384D frames
remain stacked, Y4A/Y4B are unchanged, and the next board prelude is
53 instructions away. The entire replay matches 171,966,464 memory words.

### Retained first selected LFO curve

P4F1DC runs the live selected-part resolution and first rate-curve setup
in 17 instructions and 38 model cycles. P1A8 returns after ten instructions
and 16 model cycles. It agrees with the native curve primitive on the
interpolated accumulator, table registers and original scratch word.
The timed return preserves the original frames and Y4A/Y4B. The replay
matches 174,063,616 memory words with 26 instructions until the board
prelude. The live role flag is one.

### Retained first LFO rate publication

The P4F13B call takes the normal first rate path. It writes the computed
rate to X0B10 and publishes the original stored vector word to P005A,
with the interrupt-mask transitions in their original places. Both writes
and the returned rate registers match the aggregate LFO owner. The call
returns to P4F1F3 after 16 instructions and 51 model cycles, with the
next board prelude ten instructions away. The full replay matches
175,112,192 memory words and preserves Y4A/Y4B.

### Retained second and third LFO curves

The next two lookups reuse the same timed interpolation and the actual
selected part. The second crosses a genuine board prelude and admits one
IRQ during P1A8. The IRQ accounts for two additional counted instructions
and four model cycles. The second rate publishes Y0B10 and P005E, with
both writes and the endpoint registers matching the native aggregate.
The third curve returns to P4F21A with the old call frame and Y4A/Y4B
intact. The exact replay matches 180,355,072 memory words. The next board
prelude is 105 instructions away, with the role-one transport branch next.

### Retained LFO transport and timer register

The third LFO takes the original role-one transport path. It reaches
P4F175 in 66 instructions and 94 model cycles, matching the aggregate
transport model on the original fixed-point accumulators and its scratch
and rate stores. Five further instructions write timer zero's control
register, install the original P0056 vector, restore the interrupt mask
and return to P5633F. The modeled timer register agrees with the reference
readback. The fixture disables timer ticks in both arms, so this check
covers register and vector publication. The full replay matches
182,452,224 memory words with 34 instructions until the next board
prelude. Both serial admission inputs and the serial countdown are zero.

### Retained serial idle return

The original P5206D call takes the negative-countdown return, with no
serial writes. The native serial session agrees on its resulting registers
under the same certified quiet interval. It takes eight instructions and
22 model cycles. The original P56341 return then reaches P5384D with the
older caller frame and Y4A/Y4B intact. The full replay matches 185,597,952
memory words. The next board prelude is 24 instructions away, and the
observed frame activity and pending program-service values are zero.

### Retained post-serial calls

The timed frame-counter call takes eight instructions and 23 model cycles,
matching the existing native counter and its X1FAE write. P54BA5 remains
the literal return from the original program image. The following P55A4D
service walks the live program list and returns after 34 instructions and
84 model cycles, with one matching board prelude. It matches the existing
native program owner at P53853 and preserves the caller frame and Y4A/Y4B.
The full replay matches 188,743,680 memory words. The next board prelude
is 23 instructions away. The live load and work cues are both zero, so
the next P548EA call takes its counted idle path.

### Retained load governor prefix

P548EA derives a 195-iteration idle loop from the live phase value.
The counted group consumes 198 instructions and 204 model cycles,
including four matched board preludes and one admitted IRQ. It preserves
the original hardware loop, pending vectors and serial deadline. The
following five instructions publish X548CE and reach P54902, matching
the existing governor prefix. The complete replay matches 191,889,408
memory words and preserves Y4A/Y4B. The ring meter is next, with 317
instructions until the board prelude.

### Retained ring-meter update

P55267 consumes the live R7 ring pointer. Its native fixed-point divide
and remaining operations match the existing ring-meter primitive on the
registers and X55249. The original call reaches P54904 after 34 instructions
and 59 model cycles, including the 12 divide repetitions. The unchanged
board deadline is 283 instructions away. The complete replay matches
192,937,984 memory words, with Y4A/Y4B intact. Both smoothed load cues
are zero, and the current quality state is −1 with no forced override.

### Retained low-load quality request

The timed load controller takes the original low-load branch, matching
every smoothing store and the original P54A35 call at 50 instructions
and 105 model cycles. The next six instructions read the override, store
the computed quality request of zero and compare it with the retained
value of −1. It reaches P54A3E with both original return frames and no
change to Y4A/Y4B. The complete replay matches 195,035,136 memory words.
The original quality selector tables are entered next, with 227
instructions before the next board prelude.

### Retained quality selectors and target

The three original selector walks read their live tables and each chooses
the P0101 literal return for this quality transition. The target calculation
matches the existing native quality owner, including 12 ordered writes
across the complete call. The request changes the retained quality value
to zero, with target 1024 and no pending quality-finish work. P5494E is
reached after 81 instructions and 183 model cycles from P54A3E. The replay
matches 196,083,712 memory words with Y4A/Y4B intact. The next board
prelude is 146 instructions away.

### Retained return to the voice scheduler

The governor tail agrees with the native continuation on all registers
and stores, including the shared P1A8 interpolation. It returns after
65 instructions and 131 model cycles. The original P54149 call takes
P54AE2's idle path. The subsequent jump takes the same board state back
to P0DE0 after eight more instructions and 26 model cycles. The earlier
caller frame and Y4A/Y4B remain intact. The replay matches 198,180,864
memory words. The original voice high-water remains one, with 73
instructions until the next board prelude. This comparison reaches the
next voice scheduler entry in the uninterrupted timeline.

### Retained next voice dispatch

The original P0DE0 program walk and type check reach P54153 in 22
instructions and 49 model cycles. The selected and cached program both
have identity X6F900. The live type is two, so the original dispatcher
takes the non-type-five branch. The complete replay matches 199,229,440
memory words and preserves the source phase pair, with 51 instructions
before the next board prelude.

The live type-two branch continues through P0DEB and the matching cached
program check to P53859. It takes 29 further instructions and 76 model
cycles and leaves the original return stack intact. The pending-cache flag
and generator selector are both zero. The untouched genuine-MMU arm matches
200,278,016 image words, with 22 instructions until the next board prelude.
Its optimized replay through the earlier P0DE0 boundary matches 198,180,864
image words. The separate authored-marker arm matches 154,140,672 words and
stops at P53846.

### Retained idle cache return

The actual P53859 call enters the cache supervisor at P5FBAB. The age
countdown takes its short path and matches the existing native cache workspace
owner. The shared meter crosses the first deadline inside its indivisible
divide group, then services the board after the group retires. The inherited
clock supplies two board preludes and three actual interrupts in total. The
unchanged pending and generator flags select the idle return to P5385B.

The untouched arm matches 204,472,320 image words. The idle cache call spans
85 instructions and 163 model cycles, with 215 instructions before the next
board prelude. The phase pair and original caller remain intact. This visit
does not exercise an active cache job.

### Retained buffer selection

The live P5385B call walks the selected program and returns through P5385D
to the retained-program entry at P545FE. The selected buffer remains current.
The timed path matches the existing native selector's registers and seven
ordered writes. The 64 instructions and 151 model cycles retire before the
next prelude. The untouched replay matches 205,520,896 image words and has
151 instructions until the prelude at this boundary.

### Retained program-context call

P545FE clears the prior work accumulator, keeps the selected program and
reaches the actual call into P5430B. The call pushes P54610 over the older
return address and preserves the oscillator phase pair. The span needs
11 instructions and 28 model cycles with no intervening board events. The
untouched replay matches 206,569,472 image words and reaches P5430B with
140 instructions until the next prelude. The existing program-context owner
covers separate fixtures. Its timed return and the following compiled work
still need to be joined to this retained clock.

This span advances the continuous source replay. Ordinary MPC and VST3 audio
still use the current oscillator paths listed in the [fallback inventory](ti2-native-source-pipeline.md#remaining-fallback-removal).
