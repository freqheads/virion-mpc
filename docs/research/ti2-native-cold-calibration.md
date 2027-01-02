# Native TI2 cold calibration

## Cold port setup and DSP role

`canonical_cold_role` covers P51FA3 through P51FBD. The first stage
raises the CPU interrupt mask, then publishes eight ordered port writes
for interrupt priorities, X ESAI configuration, and HDI port control.
Each command carries its exact retirement offset. The final HPCR write
requests an immediate peripheral prelude at P51FB3. The board caller
services it before admitting the next stage. The setup takes nine
instructions and 26 model cycles.

The next stage reads the host-supplied role latch at X:FFFFC9 and writes
the actual role to Y:48293. The original wrapper supplies 0 for the
master and 0x8000 for the slave. The HDI latch read leaves an unrelated
waiting HORX MIDI word intact. The stage returns the role in A and the
original SR flags for the next branch. It retires seven instructions in
12 model cycles. Missing latch or port state, an uncertified interval,
counter overflow, or a full journal leaves the corresponding stage at
its incoming boundary.

`research/check_boot_ram.py --cold-role` passed O2 and UBSan. Each run
used 16 fresh original JIT instances with genuine MMU mappings and zero
emulator faults. Both roles, four initial HPCR values and two initial
SR values cover 128 ordered port writes and 16 waiting HORX controls.
The first fixture attempted to read the 8-bit accumulator extension
through the 24-bit accessor. The corrected fixture uses the original
8-bit accessor and matches the complete accumulator. The private
`cold-role-o2-02.json` and `cold-role-ubsan-02.json` receipts include the
commands and source hashes. The temporary binaries and loader outputs
were removed. The later role-specific port setup, active HDI/Timer0
service, and complete board scheduling remain separate boundaries.

## Role-specific X serial start

`canonical_cold_x_serial` takes the completed role stage at P51FBD. It
retains the actual branch and subroutine call, including the newly saved
SSH and SSL. On master it executes the four X ESAI operations and stops
at P51F4C with return address P51FC0. On slave it executes seven X ESAI
operations and stops before the P51F54 role-specific RAM/vector setup,
with return address P51FCF. Both complete with TX2, TX3, TX4 and RX0
enabled. Role selection and call admission each account for four model
cycles. Every X port instruction takes two model cycles.

The native X interface handles the synchronous first TX slot when the
board clock is running. The stage reports clock restarts with the actual
pre-retirement instruction and model-cycle counters. Output capacity,
real input state and the unsupported active TX DMA request remain
explicit. The board caller admits each subsequent prelude separately.

The expanded `--cold-role` comparison passes O2 and UBSan with 32 genuine
MMU fixtures and zero emulator faults per run. Each covers 256 early
port writes, 176 X writes, 128 exact clock restarts and 32 retained
HORX controls. It also compares the port state after the next separately
admitted transmit tick, from the original phase left by both clock states.
An earlier diagnostic expected the clock restart at retirement. The
original restarts it two model cycles earlier, at the port access, and
the final comparison checks that actual timestamp. The receipts are
`cold-role-x-serial-o2-02.json` and `cold-role-x-serial-ubsan-02.json`.
Temporary builds and loader outputs were removed.

## X-role continuation and common Y serial start

`canonical_cold_x_tail` carries the actual subroutine stack and role
registers forward. Master returns from P51F4C, sets up X GPIO and the
digital transmitter, and branches to P51FD3. Slave updates its selector
base and interrupt vector, then copies 18 live selector words through
the native memory owner. Its counted loop restores the incoming LA, LC
and caller stack. After returning to P51FCF, slave makes its two GPIO
writes and reaches the same Y entry. Its accumulator carries the result
of vector construction into the common Y role test.

`canonical_cold_y_serial` derives the receive and transmit clock words
from that live role test. The native Y interface publishes the first
enabled transmit slot and its IRQ at the register write. The GPIO and
other board register operations are returned with their original
instruction and cycle epochs. Both roles finish with two Y transmit
and receive lanes enabled, at P51FF6 with interrupts unmasked. The
caller still owns actual peripheral and IRQ admission before each
step. P51FF6 is the next boundary for the P52000 call and its live
frame sync, followed by the P4F0F9 dispatcher.

The continuous `--cold-role` fixture passed O2 and UBSan. Both runs
used 32 genuine MMU original instances and reported zero emulator
faults. Each verifies 128 tail GPIO/DAX writes, 320 slave memory writes,
544 Y writes, 128 Y clock restarts and 16 original pending Y transmit
IRQs, along with the original PC, counters, accumulators, SR and stack.
The fixture checks missing source data and the extension-word entry
rejection. Earlier tests retained the sandbox's shared-memory rejection
and the measured RTS, long MOVE, program-write and loop-setup timing
mismatches. The successful receipts are
`private/cold-role-x-y-tail-final-o2.json` and
`private/cold-role-x-y-tail-final-ubsan.json`. All temporary builds
and loader outputs were removed.

## First unmasked serial call

`canonical_cold_serial_call` joins the recovered caller to the existing
P52000 serial session. The caller admits the actual first unmasked
prelude, including the pending Y transmit exception, before issuing the
BSR. The native session places X transmit-control and DAX pin writes in
their live peripheral owners at the original instruction epoch. Those
writes feed the subsequent clock or IRQ processing. The real X TFS
level advances the wait, and the hardware call frame is popped only
when the serial RTS retires. The continuation clears SP, writes X:52033
and enters P4F0F9 with the P51FFE return frame.

The `--cold-serial` fixture starts at the separately verified P51FF6
boundary with matched cold ring registers and master/slave port
controls. It uses the stock interpreter, authenticated program/vector
words and actual X/Y clock callbacks. Timers and DMA are inactive in
this fixture. Explicit silent peer frames feed the original stock
receive queues and the native interfaces. The first diagnostic exposed
an empty original RX queue blocking its first due serial slot. After
the receive queues were supplied, the master serial path reached the
real RTS, including both ordinary and long IRQ activity. The original
P51FF7 SP reset takes one model cycle. Final O2 and UBSan qualification
passed both processor roles with genuine MMU mappings and zero original
faults. The master retires 245 ordinary instructions and the slave 246.
Each services three long interrupts, six fast interrupts, three serial
clock ticks and two ordered transmit callbacks. The test compares the
actual PC, CPU epochs, caller stack, live ESAI state and DAX pins after
each step, and verifies the X:52033 store at the actual P4F0F9 entry.
The private receipts are `cold-role-serial-call-live-o2-07.json` and
`cold-role-serial-call-live-ubsan-07.json`. The next section covers
the first dispatcher call, starting at the retained P4F0F9 entry.

## First HDI setup call

`canonical_cold_host_setup` follows the P4F0F9 call into P523C3 and
retains the outer P51FFE call frame. It configures HPCR and HCR at their
instruction epochs, then sets HPCR's host-enable bit from the retained
port state. Its three port writes carry actual wake times for the board
scheduler. The four RAM results share the existing boot RAM definitions.
The native step publishes each result at the original store, so an
interrupt can occur before the pointer and queue words are initialized.

The `--cold-host-setup` fixture extends the serial witness through the
P19B tail and real RTS to P4F0FB. It checks both processor roles with
an empty HDI queue and with one explicit queued word. Queued master
and slave inputs take the original short and long receive rings,
respectively. In both cases the original IRQ at P60 is admitted
before P523CA. The board's native deadline matches the reference
after every step. All cases compare exact register and stack state,
three wake epochs, four RAM stores and the retained HDI role latch.
Both O2 and UBSan passed all four cases with genuine MMU mappings
and zero emulator faults. The receipts are `cold-host-setup-o2-04.json`
and `cold-host-setup-ubsan-final.json`. The existing two-role serial
comparison also passed with the additional setup option disabled.
The first three O2 attempts exposed instruction timing differences at
the short X writes, jump to the shared tail and accumulator clear. The
remainder of the dispatcher starts at P4F0FB with P51B0B.

## First dispatcher control clear

`canonical_cold_control_clear` continues from P4F0FB into P51B0B.
It shares the existing control-clear address range, clears one Y word
per counted iteration, and preserves the caller's LA, LC, and stack.
The native prelude can run before any instruction, including inside
the loop. Interrupt return retains the active loop until the last
iteration restores its preceding context. The routine reaches
P4F0FD with the original outer P51FFE return address.

The `--cold-control-clear` fixture compares the original interpreter's
uncut DO against native per-instruction retirement with live X/Y
serial prelude and IRQ owners. Both roles clear all 224 sentinels and
preserve the adjacent nonzero words. Within the loop each role admits
seven actual IRQs and matches its reference prelude snapshots at all
observed boundaries. These contain the exact instruction count, R5,
LA, LC, and top hardware return word. The master records 56 such
preludes and the slave three. O2 and UBSan both passed on two
genuine-MMU original instances with zero emulator faults. The receipts
are `cold-control-clear-o2-01.json` and
`cold-control-clear-ubsan-final.json`.

## Single modulation matrix setup

The next cold dispatcher call at P4F0FD enters P51DC1 and returns to
P4F0FF. The native `canonical_cold_matrix_setup` step carries the existing
P51FFE caller and its LA/LC state through six counted loops and the
P1D6 Single-part address setup. Each store takes effect at its own admitted
instruction. The live board can service serial events and take interrupts
inside the counted loops. The bulk matrix-default initializer still
supplies the isolated startup fixture.

The `research/check_boot_ram.py --cold-matrix-setup` replay carries the
matched native and original master/slave states through the earlier
serial, HDI, and control-clear stages first. It then compares the matrix
call's return stack, register state, instruction and cycle counts, and
the board's next service time. It checks 215 destination and guard words
per role on return and at each of 102 observed in-loop board preludes,
including the partial writes visible before later iterations. The two
roles take 21 interrupts in the matrix loops. O2 and UBSan each pass
with genuine MMU mappings and zero reference faults. The first O2
and UBSan attempts inside the workspace sandbox matched the checked
state but were rejected because shared-memory creation was denied.
The private `cold-matrix-setup-o2-final.json` and
`cold-matrix-setup-ubsan-mmu-final.json` receipts record the successful
reruns with genuine mappings and verified scratch removal. The next
live dispatcher call at P4F0FF is P4F6F5.

## Cold control defaults

The next two live calls, P4F6F5 and P536FB, initialize ten control words
and leave the real dispatcher at P4F103. The staged and bulk paths use the
same value definitions. The native live caller admits the board before
each operation and makes each memory write visible at its original epoch.

`research/check_boot_ram.py --cold-control-defaults` checks all ten
addresses after each observed boundary, totaling 430 exact RAM comparisons
on the two retained processor roles, in addition to the prior matrix
checks. The master takes one long ESAI interrupt before the second call
and two fast ESAI interrupts within it. O2 and UBSan passed on genuine
MMU mappings with zero reference faults. The private
`cold-control-defaults-o2.json` and `cold-control-defaults-ubsan.json`
receipts record the input hashes and verified removal of their
workspaces.

## Cold Single-part records

P51983 publishes the three Single-part record fields in one counted
iteration. P1D6 sets the external placeholder pointers, and the following
zero-count loop leaves those addresses untouched. P50C89 computes
the signed fixed-point word at YB48 and returns to P4F107. The native
matrix and Single-part callers share the checked P1D6 address sequence
while retaining their own return frames.

`research/check_boot_ram.py --cold-part-defaults` extends the existing
live cold replay across both calls. It matches 480 intermediate RAM
words, terminal values and guard locations, the live board clocks,
and the carried address and data registers. Neither declared clock
phase admits an interrupt inside these two calls. O2 and UBSan both pass
with genuine MMU mappings and zero reference faults. The private
`cold-part-defaults-o2.json` and `cold-part-defaults-ubsan.json`
receipts retain provenance and verified workspace removal.

## Live catalog entry

P50BAC and P5147E publish the last seven cold control defaults before the
dispatcher reads Y55FD7. A zero pointer makes P4F10E call P52F34 with the
actual P4F110 return frame. A nonzero retained pointer advances directly
to P4F110 with the outer frame intact.

`research/check_boot_ram.py --cold-catalog-entry` checks both outcomes
on each processor role. O2 and UBSan both pass with four genuine MMU
instances and zero reference faults. The replay matches 448 intermediate
RAM words and admits eight fast ESAI interrupts in the new segment. The
private `cold-catalog-entry-o2.json` and `cold-catalog-entry-ubsan.json`
receipts retain provenance and verified scratch removal.

## Live prototype replication

The first P52F34 call to P52F46 reads the live voice and scalar prototype
banks and copies them into the other 54 voice contexts. It then links all
55 voice contexts to their scalar banks. The native step retains both
levels of the counted copy loops, the hardware return words and the
board's instruction and model-cycle epochs. A packed X/Y copy publishes
both words in one admitted operation.

`research/check_boot_ram.py --cold-prototype` reaches the actual P52F36
return under both board roles. Each role runs with its fresh loader
state and a separate control that fills only the copy destinations with
nonzero canaries. The comparison checks 31,027,260 RAM words at 3,544
live board preludes and the four terminal bank snapshots. It also checks
the live loop registers and hardware stack and admits 770 interrupts.
O2 and UBSan both pass with four genuine MMU mappings and zero reference
faults. The first native attempt exhausted the short fixture's 256-entry
IRQ journal. The longer replay publishes and retires each completed
IRQ's writes through the existing canonical bus owner. The private
`cold-prototype-o2.json` and `cold-prototype-ubsan.json` receipts retain
source and input hashes and verify scratch cleanup.

## Live receiver dispatch

The live P52F36 continuation initializes the two catalog addresses, reads
each current value and receiver from RAM, and preserves the calls through
P1D6, the receiver, and the sentinel. Supported receivers retain the exact
register state and ordered writes through each board admission. The initial
catalog rows exercise P519B5 part stores, P4FBB0 interpolation and P5049A
volume coefficients. Publication of the interpolation word preserves the
original two-cycle indexed move. The P1A8 shift preserves the low word
while doubling the middle word, including when the low word's high bit is
set.

`research/check_boot_ram.py --cold-receiver-dispatch` runs the untouched
catalog prefix and a directed shortened catalog on both processors. The
directed case exercises both table sentinels, the full final P52F46
prototype replication, and the real P4F110 return with the inherited
stack status. It also changes the volume coefficient's option bit and
supplies a fractional lookup value. The stock silent input FIFO holds
1,024 frames per bank. An earlier original-only attempt with 32 frames
exhausted its time bound while waiting for serial input.

Both O2 and UBSan reach the authentic P504ED entry on master and slave.
Each run compares 458 receiver operations per role and 25 combined
receiver interrupts. The selected P504ED is the eleventh dispatch, and
its caller frame is present when capture stops. Neither catalog table is
modified on that path.

The separate shortened-table controls use 10 rows in the first table and
12 in the second. They compare 781 receiver operations per role and 45
combined receiver interrupts. They exercise two sentinel returns per
role, the final copy, and the P4F110 handoff. Both configurations pass
with four genuine MMU mappings, zero reference faults and verified
scratch cleanup. The private receipts `receiver-dispatch-o2-mmu-dev6.json`
and `receiver-dispatch-ubsan-mmu-dev5.json` bind the same checked sources
and recipe.

The initial replay stops at the P504ED entry. The separate
`--cold-receiver-first-wave` comparison executes P504ED's bipolar update,
P504A5's expression coefficient update, P4FC50 and P4FC5F's parameter
normalization, and P4FD06's first oscillator wave selection before
stopping at the real P4FBEA pitch entry. Each processor compares 904
receiver operations across 21 dispatches, including 53 combined
receiver interrupts. It checks the original oscillator selector and
coefficient words at each live boundary with unchanged catalog data.
O2 and UBSan pass with two genuine MMU mappings per run, no reference
faults and verified scratch cleanup. An initial 95-second outer timeout
after both original roles passed interrupted receipt publication. Its
partial receipt and the successful `receiver-first-wave-o2.json` and
`receiver-first-wave-ubsan.json` remain private.

`--cold-receiver-oscillators` advances both untouched processor roles
through OSC1 and OSC2 wave and pitch selection, OSC1 detune, and the
interleaved part writes. It stops at the authentic P4FB9B mixer receiver
entry, the 27th dispatch. The exact comparison covers 1,159 operations
per processor. A separate directed case at the same boundary changes
only selected values and a pan control bit. Both pitch directions,
fractional wave selection, a flagged pan write and OSC1's upper bipolar
branch run in 1,192 operations per processor. The four runs cover 134
receiver IRQs. The private O2 and UBSan receipts record four genuine MMU mappings,
zero reference faults and scratch cleanup for each configuration. These are cold register and table checks. Playback still needs
a fully qualified owner and oscillator render comparison.

`--cold-receiver-source-mixer` extends this replay through source mixer
P4FB9B, both source curves and OSC2 detune. It executes the first 32
ordinary rows and stops at P4FCA2, the 34th dispatch. The unmodified
catalog compares 1,430 operations on each processor. Directed changes
to mixer and curve values compare 1,463 each. The four comparisons cover
165 receiver interrupts. Both O2 and UBSan use four genuine MMU mappings
and report zero reference faults and clean scratch. The previous
receiver-dispatch and first-wave modes also pass on the dual-oscillator
revision.

A separate original-only watchpoint probe reaches both authentic table
sentinels and the pre-calibration P4F120 entry after the exact P52F36
prefix. The observed catalog writes per-part and prototype words,
the watched X/Y:0xE–0xF scratch range and the audio ring. The probe counted
zero writes to the watched shared phase words, primary source workspace
and wavetable cache workspace. Reapplying its observed stores to each original
input reproduces the entire physical RAM aperture at all six endpoints.
The receipt and probe remain private. This audit describes a footprint
before calibration and leaves the first-MAIN projection to a separate
qualification.

The same original fixture supplies callback-entry registers and the live
read view to the existing native ordinary, ordinary-32 and controller-64
receiver owners. A separate comparison matches the order and value of
all 94 per-part stores across 48 oscillator and mixer calls. The capture
identifies each original writer and its offset from the current part.
The 126 original stores elsewhere remain outside this comparison.

| Measured receiver family | Per-part output offsets |
| --- | --- |
| OSC1 and OSC2 wave selectors | X or Y +0x11, +5, +4 |
| Coarse pitch and detune | X −4/−3 for pitch, Y −4/−3 for detune |
| Pulse controls | X or Y −6 |
| Source mixer P4FB9B | X +0x10, Y −0xA |
| Balance P4FCA2 | Y −1, X/Y +0 and +0xC |
| Section level P4FC9A | X −1, Y +0x26, X +0x26 and +0x27, X/Y +0 and +0xC |

This supports a candidate source-only data transaction using the existing
native receivers and an actual read view. It leaves the source-frame
clock, IRQ, per-voice loops, and the point at which the resulting
part state can be published to separate tests. The probe and its
receipt are `private/check-cold-receiver-words.py` and
`private/cold-receiver-words-o2.json`.

`--cold-receiver-amplitude --authored-balance 23` then checks the
P4FCA2 balance and P4FCC1 sub-level arithmetic up to the real hardware
loop at P4FCD8. The two untouched roles agree over 1,506 operations
each. Two additional controls replace only the balance byte with
A33 from BASSLINE9, verified in slot 51 (zero based) of the second EDM
bank. Each compares 1,505 operations and takes the original negative
balance branch. The shared clock admits 174 receiver interrupts across
the four cases. O2 and UBSan agree, with four genuine MMU mappings,
zero reference faults and scratch cleanup in each. The comparison
covers the authored balance input independently of the rest of
BASSLINE9.

`--cold-receiver-amplitude-return --authored-balance 23` admits the
P4FCD8 voice-owner scan, using the live count in X:49236, and restores the
outer loop and stack before the next authentic P4FCC1 dispatch. Both
untouched roles agree over 1,540 receiver operations. Both directed
controls compare 1,545 operations with the authored balance byte and
the current part linked into the first voice-owner slot. The untouched
voice skips its Y:73 write. The directed voice writes the signed
coefficient there. Both paths advance X:55FE4 by 0x201. Both O2 and UBSan
match the original live timing, 181 receiver interrupts, and four
genuine MMU mappings without reference faults or retained scratch.
An earlier matching-owner test reached the correct boundary, but its
final check still expected the original sentinel at the one slot
deliberately replaced for the test. The corrected case compares that
slot as the actual current part against both engines.

The measured cold voice scan iterates once.
`--cold-receiver-section-volume --authored-section 55 58 1 127 2`
extends the timed replay through P4FCB8 sub-oscillator shape, P4FC9A
section volume and both outcomes of the P5042A filter-gain link. Both
roles reach the next authentic P4FE8D dispatch. The untouched cases
compare 1,840 receiver operations each. The separate directed cases
compare 1,869 each and use the five A-page fields from OblivioUXS, slot
73 (zero based) of the second EDM bank, with its original filter-link
descriptor read from the loader image. The first and second linked
filter gains are 0x7B7791 and 0x248000, compared with 0x7FFFFF for both
gains in the untouched catalog. The linked sub word is 0x0DCD82. The
two previously qualified aggregate receivers agree with the timed receiver
and original interpreter for all 68 final journal word checks across
eight calls.

The directed source level exposed a fractional arithmetic error before
the section gain link. P23D transfers the saturated 24-bit interpolation
word to B, clearing its low accumulator word. The first timed candidate
retained those fractional bits. The corrected transfer agrees with
the existing native P238 receiver. Both O2 and UBSan cover 212 receiver
interrupts, four genuine MMU mappings, zero reference faults and clean
scratch per configuration. Private section-volume receipts retain the
first failure, both passing runs, the original-only branch trace, and
the authored byte provenance.

`--cold-receiver-noise --authored-noise 49 17` continues through P4FE8D
noise level, the original no-op row at A38, and P4FE92 noise color. The
noise level reuses the timed P238 curve with its final three-bit shift.
The color writes the original control word. The two untouched roles
and the two directed roles reach the actual P4FEC3 filter-cutoff entry.
Each agrees over 1,943 receiver operations, and the four cases cover
218 receiver interrupts. The directed pair replaces only A37 and A39,
using Elevate from slot 8 (zero based) of the first EDM bank. The
original and native words agree at X:0xC53 and Y:0xC53. The untouched
words are 0 and 0x400000. The directed words are 0x02CB45 and 0x110000.
The existing source-control aggregates match 76 final word checks
across 16 calls alongside the independent timed comparisons.

Both O2 and UBSan confirm four genuine MMU mappings with zero reference
faults and clean scratch. This closes the first 40 of the 512 initial
records in the first catalog table for these cold fixtures, covering
27 distinct targets. The 41st dispatch enters the next filter receiver.
The private noise receipts retain the two exact runs, the original-only
branch trace and the authored byte provenance.

The aggregate default owner independently verifies returned arithmetic
state for the other receivers. The untouched catalog has later branches
whose live cycle and write boundaries need their own comparisons.

## Later source controls

The loader contains 512 first-table and 257 second-table records before
their sentinels. The inventory identifies 33 direct source receiver
addresses, all in the first table. Indirect callbacks remain a separate
source of changes to the part state.

| First-table rows | Native receiver |
| --- | --- |
| 17–28, 31 | The timed prefix covers the ordinary waveform, width, pitch, detune, balance, FM amount and Sync controls. |
| 162–163, 169–172 | `canonical_controllers128` handles FM selection, initial phase and OSC3 mode, level, pitch and detune. |
| 286, 291 | `canonical_mode_controls` sets the source model and requests rebuild from the live part and bulk-update gates. |
| 293, 298–300, 313, 318–320 | `canonical_extended_fx_controls` holds model spread, shift, detune and sharpness in the current part context. |
| 504–507 | `canonical_unison_controls` sets count, detune, spread and LFO phase. Allocation and per-lane history use the corresponding note and voice owners. |

The later-source probe lets the original interpreter execute the intervening
catalog rows after the timed prefix. At six selected receiver entries it
compares a native invocation using the current original input. Both roles
run with untouched values and a separate six-byte Hemmend JS control.
Optimized and UBSan builds each match 24 calls, 36 ordered stores and
717 receiver-owned register values with zero original faults and genuine MMU
mapping. The comparison attributes 13 intervening serial stores and three
R7 updates to the board owner.

The timed native catalog still ends at row 40. The same-input checks qualify
the later receiver arithmetic and describe the remaining join to model
rebuild, note admission, cache publication and the first source visit.
[Source pipeline](ti2-native-source-pipeline.md)

### Mode selection and the rebuild budget

At the unmodified cold model receiver the current part link is zero. The
original Classic and directed Grain Complex controls each publish two words
and return before the rebuild. A separate fixture establishes the link
through the original P56287 part setup, then enters with the original mode
caller frame. Both model selections now reach the rebuild. The retained
native aggregate matches the original gate, the 1,581 ordered rebuild stores
and the final physical image for each selection in O2 and UBSan.

The subsequent original and native builder checks reach P550AA with the
rebuilt owner queued and the same free heap span. Both return after the load
meter yields 0x7FFFFF against the 0x400000 admission threshold. This
abbreviated calibration fixture still has zero R7 and Y:55247. The actual
initial read pointer comes from P51F8F, and the write pointer follows X-ESAI
sync and its clocked updates. The next joined model comparison needs those
live producers before the first builder visit.

The original master reaches the first calibration call with a serial
prelude already due. The slave reaches the same call before its next
deadline. The separate retained-board replay carries both states through
the authentic calibration start and first SHI receive poll, using the
original catalog CPU to drive the board. Both roles wait on the empty
SHI queue. This fixture retains its timers-disabled policy, so the active
startup path beyond the poll needs the qualified stock timer and peer
behavior.

## Panel entry and SHI

A separate stock OsTIrus boot uses the connected DSP pair, the stock JIT
and the real Timer 0 schedule. After P52E58 the timer queues 30 overflow
requests per DSP. The original P56 vector and P0DA1 body read HRX with an
empty SHI FIFO each time. OsTIrus supplies its defined empty-read value
of zero. The ADC cursor X2B advances from 0x48380 to 0x4839E and the
wrapped transmit cursor X2C ends at 0x483CE. P52E5E finds an all-zero sample
window, then P52E73 disables the panel and returns to P4F122 with the
original outer P51FFE frame. No peer exchange was injected. This observed
headless path establishes neither the value of an empty read on physical
hardware nor the result of a connected panel calibration.

Both stock runs continue through resource and part setup, the first
P53840 MAIN entry and P550E4 with a live ring. The isolated P550AA test
above cannot substitute for that handoff. At 44.1 and 48 kHz the probe's
observed and untouched builds render byte-identical audio and emit
byte-identical initial and final program readbacks for the authored
sine fixture. All four captures used two genuine memory mappings with
zero emulator faults. The local JIT probe and receipts are private
`private/check-stock-cold-calibration.py` and
`private/cold-stock-calibration-pilot.json`. The probe's first attempt
recorded the same non-role word for both DSPs, so that receipt establishes
the two executions without attributing individual instruction epochs to
the master or slave. The fixture's JIT block counters serve as reference
epochs; they cannot substitute for timed native board interrupts.


The follow-up reads the actual role latch and qualifies the same bootstrap
at both rates. It includes the authored sine and the factory Grain
Complex preset Overtones. The stock and observed PCM and both readbacks
match exactly in all three pairs. The sine verifies 440 Hz within one
cent at both rates. Native P52E5E matches the disabled-panel continuation
and retry-counter update in all six DSP boots. The stock graph scheduler
also reaches P543D0 in both roles.

After the clocked boot and ordinary part setup, P56634 runs at its
authentic catalog caller. The sidecar passes the genuine entry registers,
hardware stack and current RAM to the existing native mode receiver. It
matches all 84 final journal observations from 12 receiver runs, including
raw selectors 0, 2 and 5. The first pass sees one differing general register
in five master-role snapshots. Two of those calls already show R7 advance
between P56634 and P56642. This comparison retains the mismatches while a
separate check attributes them to the scheduled serial handlers.
raw selectors 0, 2 and 5. The first pass found an R7 difference in five
master-role calls. The final observer identifies three P78 transmit pairs
and two P70 receive pairs within those calls. Each leaves R7 two words
farther along its live modulo ring. Applying the observed serial events
alongside the native receiver matches all 30 general registers in all
12 calls. The no-event calls preserve their incoming R7. The original
comparison and its five mismatches remain in the private evidence.

The private replay uses a fresh stock CMake reference build and the
same JIT with read-only hooks at selected instruction sites, Timer 0
publication and HRX reads. Each render uses two genuine MMU mappings
and has zero emulator faults. The final receiver receipt is
`private/cold-stock-calibration-serial-receiver.json`. The probe leaves
the original firmware and device scheduler intact. It qualifies the
native evaluation and receiver projections against one real stock
boot and load sequence per arm. A native scheduler still needs to
produce that sequence and reach the later graph and source owners
from its own continuous state.

The cold dispatcher calls calibration at P4F120 and returns to P4F122 before resource allocation P53871 and part initialization P56287. The native calibration progresses through the original sample and alignment polls. It reuses the recovered P922 shared-noise update and waits for admitted SHI words to advance the ADC cursor. It handles the original aligned-panel, retry, exhausted retry, and disabled-panel outcomes. The receive body advances both request and sample cursors and preserves the caller's saved PC and status on return.

`canonical_startup::Owner::publishBootStores` validates the mixed RAM and peripheral journal before publication. The caller retains the ordered journal, including repeated SHI clock writes, and supplies actual peripheral state. The method is available after the loader and before heap initialization. The disabled-panel path uses the existing native MIDI queue implementation. If a required program word, peripheral word, return frame, or journal slot is missing, no partial register or journal change is returned.

### Sole owner of the admitted Y serial ring addresses

`canonical_esai_interrupt::advanceAdmittedYRing` carries the stock TI2
Y-ESAI producer and frame-head addresses across already admitted
P70, P78 and P7E handlers. It checks the original vector words and
shares the frame-end address calculation with the full IRQ owner.
The caller supplies the genuine 8,192-word modulo geometry, including
N7=16 and the aligned frame head. A fast pair advances R7 by two
words. A frame interrupt advances from retained X17 and updates both
addresses. An unknown vector, changed handler, or unsupported geometry
returns without changing either address.

The two stock Note On contrasts start with R7=0x4A036 and X17=0x4A030
at P53337. Each full note carries both coordinates across 23 fast
pairs and four frame interrupts, ending with R7=0x4A074 and X17=0x4A070.
The independently checked onset prefix commits the first fast pair in
a separate projection. All original R7/X17 observations match their
native values at the intervening boundaries and at both returns.
The native cursor reads its two addresses once at the entry. Later
original values serve as independent comparisons.

The complete note journals and represented registers remain exact.
Both stock audio and program-readback pairs remain byte-identical
with instrumentation. The optimized and UBSan suites cover the
full master and slave frame bodies, wrap, rejection and the other
ESAI clock and admission contracts. The private
`cold-note-ring-owner-summary.json` binds those receipts and sources.
The first unit compile omitted the repository's allocation probe
object. That attempt is retained separately from the successful runs.

Applying these address effects in ordinary playback still requires
the caller to produce the admitted interrupt order at the actual
note boundaries. Its full IRQ and board owners supply serial RAM and
port writes, the clock and RTI state, and the resulting graph handoff.
The ring cursor owns only the two addresses within that composition.

### First ordinary Note On after stock boot

The next probe sends MIDI note 69 at velocity 100 through the ordinary
host interface after stock boot and program load. The two 48 kHz
stock-versus-observed pairs use the same authored sine and EDM Overtones
program. Both render byte-identical audio and produce byte-identical
initial and final program readbacks. Each capture has two genuine
memory mappings and zero emulator faults.

Both DSPs take P5231D, P54FA5 and P54F3C. The program scan selects
P547DA in R5 but skips that program handler for these two notes.
The native P5231D router admits the actual entry state without an
external program-note call. It stages 41 words on each slave and
553 and 551 words on the two master arms. The stock probe separately
checks the part-note publication at its authentic return boundary.

The slave declines local allocation. The master takes P5340B,
P55FE5 and P546A7 to allocate the physical record and publish its
work pointer. It then reaches P564CB and returns to P56061. The
scheduler runs P543D0, P0F59, P0C4E, P5648D, P72F and P430 using
that same work owner. These are the new note's visits. The probe
also observes existing idle work visits on both DSPs.

From the real RAM, SSH and LA at P53337, both master dispatch prefixes
match all ten journal observations and all 30 represented registers.
The sine enters P53379 and Overtones first enters P5347D before
rejoining the ordinary onset. At P56061 the native note owners match
all 520 sine and 518 Overtones journal observations and all 30
registers. The probe composes the observed 23 fast Y-ESAI pairs and
four P7E frame interrupts with each onset. At the first P7E, after
three fast pairs, R7 goes from 0x4A03C to 0x4A040. The final R7 is
0x4A074. The first comparison had the same matching note journal
but missed this frame contribution to R7.

This sequence establishes a live-input native part-note continuation.
Ordinary plugin playback still needs the persistent board, HDI and
interrupt scheduler to supply the actual input state and clock, and
to carry the published note to the live graph owner. The reference
observer supplied those IRQ admissions for the comparison. Active
P547DA program-note dispatch remains outside the checked cohort.

The private `cold-stock-ordinary-note-summary.json` audit binds the
probe and final receipt and verifies those counts and return sites.
The initial `cold-stock-ordinary-note-frontier.json` keeps both
mismatches, repeat counts and log hashes. The generated captures and
full repeat logs were removed.

## Verification

`research/check_boot_ram.py --calibration` runs the native stages and the original TI2 interpreter from independent loader state with genuine MMU mappings. The reference enters through P4F120, exchanges the declared words with the SHI peripheral, and alternates the original Timer 0 overflow vector with a test caller through the patched P293 trampoline. Both take the firmware's original P0DA1 body through RTI. The check verifies the native data and address registers, RAM images, final peripheral values, and the original interrupt return frame. Event scheduling and the timer register's autonomous status transitions remain outside this CPU-side test.

- O2 and UBSan each passed **39,070,349 exact comparisons** across 120 scenarios, 823 stages, and 5,670 admitted transfers. The cases cover all 29 marker positions, 30 panel-enable outcomes, 90 panel-disable outcomes, 45 restarts, 15 invalid alignment tokens, and 15 exhausted retry paths. Genuine MMU setup succeeded with zero emulator faults.
- The native startup test also passed at O2 and with UBSan. It checks rollback on missing code and peripheral data, invalid interrupt frames and journal exhaustion, and validates that an invalid mixed RAM and peripheral transaction leaves both owners unchanged.
- The first compile exposed C++17's nonassignable lambda closure in the reset adapter. The first runtime probes exposed Timer 0 fixture status bits and the full signed ADC marker word used by the original. Both fixture failures and the marker correction remain in the private receipts.

Run with the pinned DSP Lab environment, local authenticated firmware, and matching interpreter archives. Use a fresh private `--output` for each run and add `--ubsan` for the sanitizer configuration. The final receipts are `private/cold-shi-calibration-11-final-o2.json` and `private/cold-shi-calibration-12-final-ubsan.json`. Both record source and reference hashes and confirm removal of their temporary workspaces.

## Retained resources and parts

The `canonical_cold_owned_setup` cursor takes the completed calibration and its preserved caller into P4F122. The resource stage applies P53871's heap and code setup and retains all seven DMA disable stores in their original order. The part stage uses that same owner and the P4F126 return address to initialize the 16 linked part programs. A missing DMA control word or incomplete calibration leaves the incoming RAM, peripheral state, and cursor unchanged.

`research/check_boot_ram.py --cold-owner --startup-reference-receipt <qualified-startup-receipt>` checks both actual calls on the RAM retained from each calibration scenario. Use the JIT archives from the qualified P53871 run. The original comparison uses its interpreter for the control path and its JIT for the aligned allocator's mapped scratch and the part hardware loop. The first attempts crashed at the allocator because the fixture wrote executable loader words directly through the memory object, bypassing the original JIT's program-write notifications. Applying those ordered loads through the original DSP write interface fixed the reference. The native resource code stayed the same.

Both O2 and UBSan checks passed **33,571,880 exact comparisons** over eight independent cold scenarios, including 56 DMA disable stores and 128 retained part programs. Each run had eight genuine MMU mappings and zero emulator faults. The private `cold-owned-setup-final-o2.json` and `cold-owned-setup-final-ubsan.json` receipts record provenance and confirmed scratch removal.

## Scratch release and allocation

P4F126 calls P4F129, which releases 1,471 words starting at X49241 and 1,188 words starting at X49B5C through two P53BDC calls. `stageScratchRelease` advances the native resource clock through both calls and returns to the actual outer P51FFE return address with the first transfer in flight and the second queued. In the joined comparison those registers come from the native P56287 owner described below.

The canonical startup owner admits the two exact scratch spans when it publishes the actual release journal. Neither pool enters the free table before P53C24 reclaims it. The aperture excludes the gaps and is rebound on copy or move and revoked on reload. Invalid queue journals, duplicate release, a range crossing a pool boundary and an already-free overlap all reject without changing the owners.

The joined reference runs declared idle CPU steps while the original DMA peripheral completes both transfers and takes both vector 18 interrupts. It then executes P53863 through P53C24 and compares the actual free table, registers, return stack, instruction counts and complete physical RAM. Two original P53B0F first-fit calls allocate both reclaimed intervals exactly, including the exhausted row boundaries. This is an isolated resource-lifetime fixture. The complete startup scheduler still needs to connect the first wait and active device events to MIDI and source frames.

O2 and UBSan each passed **75,557,936 exact comparisons** over eight cold scenarios with genuine MMU mapping and zero emulator faults. The private `cold-scratch-aperture-final-o2.json` and `cold-scratch-aperture-final-ubsan.json` receipts retain the exact inputs and source provenance. DSP Lab removed the compiled checkers and their loader images.

Existing high-heap allocation and retirement checks passed at 156,534,304 exact words. The ordinary startup and active builder regressions also passed with 25,952,085 and 56,626,821 exact comparisons respectively. The recorded native startup contract still reports zero processing allocations.

## Part return and first MAIN entry

The native part owner now returns all general data and address registers used by the release caller. The original DMA-list setup contributes N0 and N1. P56287's last snapshot and stack restore contribute the selected part pointers, descriptor bound and allocation words from actual RAM. R3, R7 and the unchanged increment and modifier words carry through from the preceding calibration. The comparison uses these native registers at P4F126 and checks them against the independent original before the two scratch releases. Eight controls vary R3, R7 and four inherited increment words and reserve a matched interval with the actual P53B0F allocator before part creation. The returned allocation and part pointers track the displaced addresses. The admitted cold profile uses all eight linear modifiers. An independent non-linear M6/M7 contrast already diverged before the part call and remains outside the profile.

P51FFE jumps to P55253 with an empty hardware stack. The existing wait owner retires the 12 inactive descriptors and advances the reader before the first P53840 entry. `stageFirstMain` accounts for 151 retired instructions through P55254 and 11 more through P53840 in that verified cold state. It takes a certified interval without other peripheral work and rejects a due DMA event atomically. The real DMA transfer remains active and scheduled at P53840. The subsequent reclamation control still uses declared idle CPU steps rather than running an audio frame.

The cold reference carries the incoming hardware context separately from the general registers. In the original part setup, P52044 temporarily clears the hardware stack and P5204F restores its high words. The inner P51AAE loop overwrites the saved outer LC slot with its status word, seen as `0x888010` at P562FA/P4F126 in the linear-modifier profile. The native general-register carrier has no SR, LA or LC fields. Adding `--cold-main-jit` to the replay measures model cycles in the original JIT for the same two instruction segments, giving 335 and 31 in all 16 cases. The mixed reference interpreter used for the main regression does not advance its model-cycle counter in this segment. A complete host owner still needs the actual board clock, status and loop state before admitting live first-frame interrupts. The first MAIN transition makes no absolute cycle-origin claim.

Optimized and UBSan replays each passed 179,426,545 exact checks with genuine MMU mappings and zero emulator faults. The optional JIT model-cycle replay passed 179,426,577 checks. The private receipts are `cold-first-main-replay-o2.json`, `cold-first-main-replay-ubsan.json`, and `cold-first-main-replay-jit-o2.json`. Their temporary workspaces were removed.
