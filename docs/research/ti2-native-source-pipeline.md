# Native TI2 cached-source and primary-vector pipeline

`Engine::renderTI2CanonicalPrimarySource` now executes the recovered cached-source
replay, envelope/LFO/matrix producer, primary frontend and primary source vector
in one canonical-memory transaction. Its output includes actual source samples
at Y:C00 and source histories, rather than stopping at a prepared oscillator
visit. This remains a canonical Engine endpoint; ordinary `Engine::render` has
not been switched to it.

## Cached-source replay

`ti2_canonical_source_cache.hpp` implements the C4E entry before P5648D. When
Y(part+B2) is nonzero, it restores seven current expanded words at X(expanded+2B)
through X(expanded+31) into Y7..YD, then executes the C7D dynamic matrix entry.
That entry bypasses the later C79 X(part+B2) gate. The native matrix service has
an explicit `restoredDynamic` scope for this distinction; existing `complete`
and `dynamicOnly` callers preserve their previous gates and arithmetic.

C4E does not advance envelopes or LFOs and does not execute the separate P37B
assigned-LFO tail. Its zero gate preserves the current source words. A selected
unsupported receiver, missing input or capacity failure preserves both the
incoming journal and result. Every callback reads the provisional canonical
epoch, including restored words and earlier callback changes.

`Engine::serviceTI2CanonicalSourceCache` borrows the existing authenticated
receiver/matrix binding. `prepareTI2CanonicalPrimarySource` now starts with this
replay before control production and frontend preparation. Its returned `cache`
field records whether replay ran. A failure in any later stage also rolls back
the replay and its receiver publications.

## Source-word execution

`canonical_primary::processWords` exposes the existing native P430 kernel's
canonical-memory outputs without requiring firmware volatile registers. Its
`WordContext` supplies the actual AGU modifiers and alternate-output N6. The
physical identity is read from current X2; P430's C00 cursor and N0=17 are literal
entry setup. Internal arithmetic locals are overwritten by the semantic kernel
before they affect memory. This is qualified against the existing full-register
API by comparing its entire ordered store sequence, including intermediate
stores. The register-returning API remains available and unchanged.

The Engine method composes preparation with this source-word call and publishes
only when both succeed. It uses the executing input's modifiers/N6 and requires
the admitted actual addressing context: M0..M5 linear FFFFFF, source M6 equal to
the source span minus one, and the existing source geometry/code-epoch limits.
Invoke this composition at the original first-source entry with R6=C00; it is
not an arbitrary later-partition or graph-dispatch API.
Caller-supplied XY reads provide live tables, wave samples, noise, histories and
descriptors. A separate `ReadCode(address)` supplies current P template words.
These are data inputs to native C++ processing; production executes no firmware
instructions. The interface returns canonical RAM and source-vector metrics,
not firmware volatile registers, flags, a full P-code epoch or a float audio bus.

No second resource bank is added to Engine. The existing canonical setup and
48 kHz lifecycle guard applies. Copies need rebinding; rate changes invalidate
the binding. All processing calls allocate zero heap memory and reject absent
inputs. The existing 8,192-store transaction capacity remains explicit.

## Shared-noise scratch correction

The joined checker exposed three real P4FE33 publications omitted by the prior
frontend bridge: full frames at X:F, pair count at Y:F, and the saved caller
half-frame geometry at X:E. The frontend now stages those words alongside the
shared noise cells, expanded histories and restored Y4856E. Earlier component
cohorts did not track all three cells; the broader retained-bank check does.

## Reference qualification

Firmware SHA-256:
`8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.

The cached-source checker uses seed 100014 and genuine MMU mapping. It has two
separate modes: C4E alone/with P5648D, and the complete Engine source pipeline
against original C4E -> P5648D -> P72F/P430 calls. Both retain independent native
RAM from the ordered loader/fixture stores and subsequent native journals.
P templates are independently seeded too. No post-visit reference memory or
registers feed the native candidate. Explicit fresh-allocation zeroes belong to
this authored fixture, never to production read policy.

The full pipeline uses two external part identities supported by the existing
Engine setup, all 55 physical identities, four retained 512-word source visits
per scene, eight control shifts, seven LFO shapes, clocked/unclocked/follower
contexts, fourteen matrix destinations, four coupling selectors, ring modes,
four noise colors and current primary waveform descriptors. Selected FM modes
can have zero amount in this cohort; the separate frontend/source cohorts cover
nonzero amounts. Input SR is zero. Repeated visits exercise the source phase;
filter/audio/FX passes between graphs are outside this cohort.

The cache-only/control mode additionally includes internal part identities.
An initial attempt to bind the full Engine cohort to an internal part was
rejected by the existing setup's external-part requirement. That limitation is
retained, rather than broadening the setup without qualification. The separate
ordinary/alternate/split source oracle and the frontend/source join remain
distinct compatibility cohorts.

Final optimized and UBSan runs each passed with maximum error zero:

| Cohort | Visits | Exact checks |
| --- | ---: | ---: |
| Engine cache/control/frontend/source pipeline | 4,096 | 29,530,042 |
| Cache replay alone/with control producer | 3,456 | 22,394,312 |
| Frontend joined with canonical source vector | 4,096 | 5,476,706 |
| Ordinary/alternate/split source and ordered word-interface stores | 2,048 | 8,530,231 |

The full Engine cohort produced 2,097,151 nonzero words out of 2,097,152 source
samples in each build. The source-only live-resource positive controls changed
output in 470 atlas interventions and 583 pitch-table interventions. These are
authored word-level comparisons, not full-preset audio or hardware qualification.

The final `make -j6 all test` gate passed with 206 compiler invocations and stable
source hashes, including existing Engine audio/lifecycle/allocation, canonical
DSP, import/preset, CLI and extraction checks. All reference receipts confirm
stable source hashes, clean diagnostics and removal of their DSP Lab workspaces.
The native gate also confirms removal of its owned build symlink and workspace.

The same-platform default-render probe against `c1f25b3` remained byte-identical:
15,360,480 bytes across five sample rates, four host block sizes, both procedural
FX modes, control edits, release and panic. This confirms compatibility of the
ordinary renderer; it is not a TI2 audio-parity measurement.

Reproduce using the pinned DSP Lab environment:

```sh
python research/check_canonical_source_cache.py --primary \
  --firmware /path/to/local/TI2.bin \
  --original-source /path/to/local/gearmulator \
  --original-build /path/to/local/reference-build \
  --output /path/to/fresh/private-receipt.json
```

Omit `--primary` for cache replay alone/with controls. Repeat both modes with
`--ubsan` and fresh receipts. The other recipes are
`research/check_canonical_primary_frontend.py` and
`research/check_canonical_primary_source.py`, with the same resource arguments.
Native tests cover the C7D gate, exclusion of the assigned-LFO tail, pending-word
forwarding, exact retries, late failures, capacity, Engine binding and allocation.
They also check rollback across the complete Engine source transaction when a
late P template read fails.

Private receipts retain source/input/binary hashes, dependency identity, commands,
diagnostics and cleanup. Failed fixtures are retained separately: missing R1/R4
caller context, confusion between intermediate journal stores and final memory,
internal Engine setup rejection, and a checker P/Y space mix-up. None was fixed
by adjusting processing gain, fitting output or relaxing a comparison threshold.
The missing noise scratch stores were a processing defect and are fixed in code.
DSP Lab workspaces remove seeds and compiler products; static inspection retains
hashes/ranges and findings while raw disassembly is removed.

## Compiled-source control publication

The canonical P72F frontend now publishes the live P566C6 descriptor bank for
mixed and dual advanced source pairs. It uses the same descriptor producer as
the existing Wavetable, Grain, Formant and HyperSaw kernels. The preceding
shape and FM stages preserve the firmware's advanced-source gates. In
particular, an advanced source skips the Classic pulse-pitch correction, and
its paired ordinary source uses the original normalization. The firmware
retains the pre-gate FM word for the compiled path separately from its ordinary
FM input. The returned ordinary-source count is two, one, or zero. The compact
ordinary-only frontend keeps its rejection contract.

The ordinary-quality Engine P430 endpoint now also renders the ordinary
contribution of a mixed pair. P70C copies the operand load at P712 into
P430's ring slot, disabling ordinary Ring in this case. That instruction
leaves OSC3 refresh to its own caller. A fully advanced pair returns before
P430 and uses compiled graph nodes.

`research/check_canonical_primary_frontend.py --advanced` exercises seven
nonzero selector words and both mixed source orders with changing live
controls. It compares original RAM at the P72F return for dual advanced pairs
and at both the P430 entry and return for mixed pairs. The mixed comparison
covers the ordinary part of the source output. Compiled nodes keep their own
reference checks. O2 and UBSan each pass 3,175,445 exact comparisons across
2,732 mixed vectors and 1,364 dual-advanced descriptor visits. The mixed
vectors contain 491,520 nonzero source words. The separate ordinary test
passes 5,476,706 exact comparisons across 4,096 continued P430 vectors with
two ordinary sources.

## Mixed Alternate quality

When P72F requests the Alternate quality patch, the native frontend now
publishes the three actual instruction-template words alongside its data
geometry. The next voice reidentifies the same live program state. The
frontend retains the original outer-count trigger, including a repeat
write of the identical template after a larger vector.

The first complete 512-word mixed visit exposed a capacity failure in the
ordered P430 journal. Its oversampled loop repeatedly writes phase and
history words. The native voice now observes P430's final memory image
through DSP Lab's bounded latest-write journal. Source reads include the
preceding ordered control transaction. The standalone ordered P430 API
still exposes its exact write sequence.

The direct Alternate comparison reports 798,220 exact checks. It covers
684 mixed vectors, 340 dual-advanced prefixes, 129 code changes and 387
matched template stores. The original recorder and native rollback tests
pass. The separate authenticated DE0 fixture runs two frames with four
original work returns, eight compiled-source contributions, 12 matched
template stores and two output visits, with 8,388,608 full-image
comparisons. This verifies the native work path to the tested output
boundary. Desktop and MPC still need continuous host integration.

## Mixed Split routing

With Split routing and an advanced source, the original preserves the Split
descriptor, then selects the regular single-plane P430 body. The native
frontend follows that distinction and publishes the three final program words
alongside the selected quality from X4816D. X:C00 stays intact in the tested
mixed vectors. Two ordinary sources still use the separate Split body.

The first joined comparison matched memory at P53859 but found the original N3
register held 7 at cache return while native held 0. The original trace
identified relocated P14B6 as the direct branch from constructor P54DEA. Its
relative displacement remains in N3. The retained native dispatcher now
publishes this effect alongside the existing conditional gate N4 contract.
The standalone gate check passes 311,296 exact comparisons across 8,192
visits at O2 and under UBSan, including rollback and zero allocations.

The direct Mixed Split check passes 968,847 exact comparisons at O2 and under
UBSan, covering both mixed source orders and both qualities. The joined
`--engine --voice-schedule split-source-program` check also passes both
builds with genuine MMU mapping. It crosses both quality states with the same
retained Split graph. Each run matches 8,388,608 physical image words, complete
register checks, four work returns, eight compiled source contributions, 12
quality-code stores and two output visits. Ordinary host playback remains a
separate integration gate.

The ordinary retained-work control after the N3 change also passes, with
2,097,152 exact physical image checks, four work returns, eight compiled source
contributions and no Alternate code stores.

## Native wavetable resource generation

The [bank converter](../../research/decode_ti2_wave_bank.cpp) builds the
ordinary `ti2-waves.t2w` content from local packed spectra. For each streamed
identity it uses the recovered P5FC2A selector, P5FDB1 spectral decoder,
P5FC4F band layout and P5FCA2 frame and band IFFT. Identity zero reads the
original fixed ROM definition. The same bank format serves MPC and VST3.

The complete local capture comparison matched all 100 identities, 817 pitch
bands and 928,776 signed sample words in optimized and UBSan builds. The bank
matches the captured 0.1.46 rollback bank byte for byte. The converter rejects
truncated and overlong inputs before writing an output. The MPC and desktop
builds can call the same converter using the options in
[Build Virion from source](../build.md#generate-the-ti2-wavetable-bank).

The generated Apple Silicon VST3 bundle passes the Steinberg validator and
the host playback, MIDI, EDM catalogue and state checks. Reconfiguring that
build with an invalid spectral input rejects generation and preserves the
previous bundle's bank. The MPC native adapter passes its 257-program
factory-resource comparison and its held and live wavetable readout checks.
The MPC SDK builds native, ARM32 and ARM64 libraries and validates the
assembled bundle with zero errors or warnings using the generated bank.
The native MPC candidate and baseline produce byte-identical Init audio in
the generic SDK host. That host reports the same existing full-view preset
picker and browser-state failures in both builds.

The converter generates the finished payload in an offline arena. Playback
still needs the live budget, partially published frames and cache retirement
schedule described below.

The original sampler reads the live cache payload during a budget pause.
At the verified partial-table boundary, sampling the decoded frame and its
blend yields nonzero output while the later frame still reads its current RAM
value. Changing one unpublished word changes one sample and restoring the
word restores the output. Resuming the same table then reproduces the
uninterrupted payload and output.
[Partial cache visibility](ti2-native-cache-frontiers.md)

## OSC3 Slave mute and resume

P4F946 skips the Slave recurrence when the recovered source ingress is
exactly zero. The ordinary Engine now retains OSC3 phase at that boundary for
imported TI2 Slave routing with an active recovered mix. Both the ordinary and
voice-bank render paths apply the same gate. Genuine-MMU optimized and UBSan
checks each matched 1,864,704 comparisons, including 1,024 muted and 512
resumed visits. The playback regression covers block partitioning, allocation
and compatibility controls.

An imported Slave program also requires the TI2 Classic atlas even when both
primary oscillators are Saw. The separate Slave recurrence can read that atlas
using OSC2's shape and spectral selector. Engine, MPC and VST3 resource
admission share this requirement. Regression tests cover loading with the
original atlas, rejecting older or sampled substitutes, and preserving the
current patch if a resource replacement fails.

The Classic spectral selector 64 has a separate dependency. The original
receiver selects it, and its sampler can read live external RAM below the
immutable atlas. Changing one observed word in that range changed the
original source in 133 of 134 paired interventions. Restoring the word
restored every output. The canonical source comparison matched 1,005,416
checks. Removing the ordinary selector fallback requires that live RAM and
the retained phase/receiver state.

## Retained physical RAM

One canonical physical RAM owner now carries the native Classic/Wavetable
comparison across eight source and four gain visits. The same owner retains
phase and random state after a late missing-sample rejection and retry.
[Classic/Wavetable owner replay](ti2-retained-physical-source.md)

The separate OSC3 Slave comparison retains one owner across four visits in
each of 32 scenes. Alias edits change the sampled waveform while keeping the
native and original images exact, and restoring the word through another
memory alias preserves the continuation.
[OSC3 owner replay](ti2-retained-physical-selector64.md)

These experiments begin from a prepared original graph. The production owner
still needs to construct and retain its own state between MIDI and audio
callbacks. In the retained replay, the same board state now passes the ring
and MIDI services, LFO controls, serial return, program service and load
governor before reentering the voice scheduler. Stock boot and two ordinary
Note On captures separately verify the native receiver and onset journals
with the observed serial events. The current playback caller still needs
to drive that event sequence and retain the graph state.
[Source frame boundaries](ti2-native-source-frame-boundaries.md) ·
[Cold calibration](ti2-native-cold-calibration.md)

## Remaining fallback removal

The ordinary Engine uses the decoded bank for imported TI2 wave identities.
The build-time decoder reproduces all 100 identities, 817 bands and 928,776
sample words. Both hosts require the recovered oscillator mixer and output
high-pass tables when the imported program requests those stages. In both
render loops, an imported OSC3 Slave with zero OSC2 ingress preserves its
expanded phase history. Slave requires the Classic atlas even when OSC2 is Saw.

| Source | Normal playback | Remaining integration |
| --- | --- | --- |
| Classic pair, Sync, FM and Sub | Eligible imported Classic pairs use the [recovered keyfollow slope](ti2-classic-keyfollow.md). `oscillatorSample`, `oscillatorAt` and the normal source mixer still use portable processing in some modes. | Use the recovered P430 owner and qualified mixed Split routing in normal playback. |
| OSC3 and Slave | `oscillatorSlaveSample` and the ordinary OSC3 renderer still approximate the third-source path, including its shared waveform, pitch and phase history. | Reach P56421/P4F946 from normal note admission and retain the expanded voice owner through release and reuse. |
| HyperSaw | Active HyperSaw uses the native Curve, Sub Mix and applicable Cross-Sync resources. | Route live descriptor and controller words, random state, pitch and quality changes through the original compiled graph schedule. |
| Wavetable and Wave PWM | TI2 modes use the selected decoded identity and native word samplers. Eligible OSC1 and OSC2 notes read ROM immediately. Eligible OSC2 notes also use recovered high-Fine pitch. Other starts still use the modeled cache wait. | Use the current TI2 cache descriptors and actual loader, cache service, partial-table and retirement events. Connect compiled source controls and history. |
| Grain and Formant | `grainSample` uses the decoded table and the native grain window, with work-pitch and frame adaptation in the ordinary Engine. | Execute the selected model in `compiled_source` with the live compiler records, native clocks, buffers and histories. |

P565BA is the per-voice work graph. Its census and physical-binding stages
must run before the P543D0 transition copies the master records from X1F67 to
the live X1F88 work block. The retained work dispatcher now identifies source
invocations by their actual R3 cursor and relocated runtime PC. The compiler
manifest uses master coordinates, while gains, phase and history words are
read and written in the live copy. Pointer words already bound by the
compiler retain their values. The dispatcher follows the original gates and
mixers and binds the copied P563D6/P5641A nodes to their native voice stages.

The [retained-work comparison](ti2-native-compiled-work.md) exercises a
continuous Classic/Wavetable segment with original-generated controls and
the real next node. The separate 256-shape compiler inventory covers all 64
source pairs under four compiler-flag combinations. Its scope is the
constructor inventory.

The optimized `--engine --voice-schedule all` comparison passes all 26
retained-work schedules in this checkpoint, including the ordinary,
alternate, HyperSaw, Wavetable, Wave PWM, Grain and Formant cases. It matches
342,884,352 physical image words from the tested original work records.
These cases begin from prepared programs and cover the source work and its
retained successors.

Normal MIDI-to-output playback still needs a shared retained owner for startup,
program construction, note allocation, graph and code lifetime, quality and
Unison scheduling, and source-to-filter/output publication. The tests above
establish individual boundaries of that path.

The retained source reaches the physical output after an original cache
miss and through a complete reader cycle with 65 original wait returns.
The timed transform publishes the first four bands in the live cache
fixture, including the first band's X-sync interrupt and the 64-point
transforms and copy pauses for the following bands. The fifth descriptor
selects a 32-point transform.

The timed MIDI receive path now stores deferred bytes and returns through
the receive loop, including ring wrap. For immediate traffic it parses
channel and running-status messages up to the original channel dispatcher
or the system and echo continuations. The deferred and immediate probes
match 266,592 and 427,872 checks respectively against the original with
optimized and UBSan builds. The channel dispatcher still needs the live
caller stack and LA, the MIDI word and serial events on the board timeline,
and the same voice owner that performs allocation and source rendering.

## Default OSC2 playback routes

Normal MPC and VST3 rendering uses the recovered D-bypass pitch branch for an
imported, single-lane plain OSC2 wavetable when the Fine coefficient exceeds
`0x300000`. Admission requires a fixed phase at note start, the settled
imported Fine carrier, valid raw pitch tables and a 48 kHz Engine. An active
OSC2 pitch or FM receiver, hard sync or OSC1 HyperSaw Cross-Sync excludes this
route. In a controlled SimmFill derivative with OSC1 Wave PWM retained,
toggling the stored Sync bit changed just A28 in the original readback and
produced a whole-render PCM null. A Classic sync control changed audibly.

Eligible fixed-phase, single-lane imports whose OSC2 starts as plain wavetable
identity zero now read ROM immediately when Fine, settled Detune and effective
FM are zero and the recovered pitch is available. The note must start with
that topology. The first wave read confirms the live controls and latches
the decision. If a held edit enters Wave PWM or Grain, both taps keep that
decision. Tests exercise ordinary and banked rendering, including a held
free-phase sine edited into a ROM wave. `--ti2-high-fine-pitch 0` and
`--ti2-resident-wave 0` select the previous behavior for comparisons. Worker
banks inherit explicit overrides.

Live Chippy7 and VeloRing captures select ROM on the first 64-frame source
visit. With independent captured inputs, native calculations match the phase,
sampler and gain words of both first vectors. Chippy7 at Fine 89 still has a
separate pitch-preparation discrepancy. At Fine zero all 64 phase words match.
Erasing the first 64 samples of exported immediate-read PCM recreates its
apparent disadvantage in the raw equal-bin spectral comparison. The immediate
read improves transport-aligned onset waveform and envelope error in the tested
Chippy7, VeloRing and KiKk cases. Weak-band spectral differences remain. The
streamed and free-phase controls are exact PCM nulls between automatic and OFF.

The reference export has an independently measured 255-frame transport delay.
For isolated CLASSICARP OSC2, accounting for this delay keeps correlation above
0.9976 across five held-note windows. The recovered branch accumulates 0.00046
radians of phase difference over 1.28 seconds. The OFF comparison accumulates
31.43 radians over that interval. Aligned spectral differences remain and the
test excludes the stock preset's ARP and modulation.

The 256-program EDM comparison uses archived version-12 edit buffers and plays
notes 57, 69 and 81 at 48 kHz. Compared with explicit OFF for both routes,
253 WAVs are byte-identical. VeloRing, KiKk and SimmFill change and none reaches
a PCM rail in this fixture. The four existing rail samples elsewhere in the
bank are unchanged. Repeating the same test directly on the two shipped MIDI
banks leaves 255 of 256 WAVs byte-identical. Only KiKk changes and the existing
2,895 rail samples elsewhere remain unchanged. A separate 12-case
source-isolation comparison uses original program readback and genuine MMU
mappings. Its low-Fine, streamed and free-phase controls retain their previous
output. Optimized and UBSan native tests also cover note admission, worker
banks, held edits and zero rendering allocations.

Three fresh full-program TI2 comparisons preserve the 32,768-frame prefix of
the same renders used for original program readback. Both native arms use the
fresh readback. VeloRing and SimmFill are exact on/off render nulls in these
controls. KiKk's transport-aligned spectral RMSE rises by 0.21 dB, while
envelope and level errors improve slightly. Over 99.99% of KiKk's render
difference is in the first 1,024 note-on frames. The strongest spectral bins,
which carry 99% of the reference spectral energy, improve. Exchanging the
first 64 frames between the two renders removes the apparent penalty in both
directions, implicating how that first vector interacts with the rest of the
attack. The frame exchange is an analysis control. Existing SimmFill clipping
is unchanged at 178 rail samples in the automatic versus OFF comparison.

The focused MPC adapter passes the 257-program state and note-on comparison,
held wavetable Position edits, 3,072 pitch edits and resource admission with
and without the oscillator resource. The Apple Silicon VST3 build passes the
Steinberg validator and the MIDI, automation, catalogue and state smoke test.

The previous DRY DRUM keyfollow clipping case depends on note admission. The
current import recalls the authored Mono1 mode. The last note in the historical
same-frame chord is MIDI 60, where the keyfollow correction is zero. Separate
notes 48 and 55 exercise the correction without hitting a PCM rail. Forcing
polyphonic playback of the same chord increases its near-rail count from 47 to
145. The separate keyfollow profile changes ten shipped EDM renders and the
rail count rises from 2,895 to 3,082. SimmFill's OSC2 pitch modulation falls
outside the static high-Fine guard. The generic pitch path still responds to
the broader keyfollow profile even though OSC2 is a wavetable, and SimmFill's
rail count rises from 178 to 539. The profile remains opt-in while the live
modulated pitch route is qualified.

The timed MIDI parser also hands echo transmission to the verified clock
transmit-ring routine. Optimized and UBSan original comparisons each pass
516,555 immediate-parser checks and 33 echo scenes, including wraparound and
the expected transmit interrupt. The parser still needs the live note-dispatch
caller.

### OSC1 ROM startup

Plain oscillator-1 wavetable notes using ROM identity zero now read the ROM
from their first source vector when the imported note begins in fixed phase
with a single lane, supports the verified raw pitch path, and has the tested
neutral Fine and Detune settings. Sync, portamento, initial-phase routing,
Classic FM and wavetable FM exclude the automatic route. A held note that
already read ROM keeps that residency if an edit switches it to a two-tap mode.

For the source-isolated Plugged KS derivative, the native pitch calculation
produces the original increment of 76,937 without using the captured pitch as
an input. All 64 first-vector phase words match on both ROM and streamed
variants. The ROM note's native audio now matches the previous forced-resident
comparison. The streamed source remains a null control. The original stream
initially selects a pending descriptor with scale zero and publishes the
allocated descriptor before its next source visit. That transition still needs
the original cache owner in ordinary playback.

The optimized and UBSan tests exercise the primary and worker paths, both FM
exclusions, held edits and free-phase controls. Native audio for the six other
paired source controls remains byte-identical. The focused MPC adapter,
desktop VST3 validator and targeted VST3 host playback checks pass. Across
all 256 presets from the shipped MIDI banks, audio is byte-identical to
`de65f038` in the 48 kHz notes 57/69/81 test. Neither bank contains a plain
OSC1 identity-zero preset, so this bank test checks collateral changes.

The archived User corpus has 22 plain oscillator-1 identity-zero occurrences
among 3,328 programs. Three also have fixed phase, neutral Fine, zero stored
Sync and FM, and zero in the newer Unison field. Their readback-matched
original-version and upgraded native render pairs are byte-identical across
the change. Neutron@ upgrades its v9 Unison selector from the old location to
selector 3 and is therefore outside the single-lane admission.

The authored Teknoid BC program still uses its original admission because its
matrix targets oscillator initial phase. The final matched full-preset replay
is byte-identical to baseline. Neutralizing only the phase destination admits
the ROM path. In this derivative, adding OSC1 to the existing OSC2 route
improves aligned residual by 0.0023 dBFS and raises spectral RMSE by 0.0089 dB.
The two original edit-buffer WAVs are byte-identical with this MIDI recipe,
which sends no Data Entry (CC6) events. This establishes the routing null
for that inactive controller.

### Data Entry at note admission

One imported Data Entry leg targeting Osc Initial Phase now uses the TI
Q23 accumulator and expanded depth for a single-lane fixed-phase OSC2
plain ROM-zero start. The phase is latched at note admission. A held CC6 edit
changes the next note's phase and leaves the sounding note's phase intact.
The two ROM admission guards are independent of this correction.

The positive and negative endpoint, midpoint, upper saturation and
held-to-retrigger controls match all 1,088 words from 17 fixed first vectors.
The maximum-depth CC64 and CC126 controls reproduce the original phase
carriers 4,259,839 and 8,323,071. The no-CC and disconnected-route Teknoid
controls remain byte-identical to baseline.

Two expanded-depth full-output comparisons regress in onset spectral error
by 1.004 and 1.457 dB despite the exact phase vectors. Forcing the immediate
ROM read in an analysis control reverses both spectral deltas, but a
sample-residual regression remains. The existing admission guards stay in
place. A zero publication stays a valid result and enters Virion's existing
free-phase allocation. The half-word control with A163=64, amount −32 and
CC6=127 catches the previous fixed-phase word of 1. The free-phase waveform
still needs the retained random and voice owner.

## Timed MIDI system and channel messages

The retained receive worker runs the original system-message table lookup,
reserved message returns, parser reset, Active Sense, Stop and two
packet-initialization bodies. The Active Sense panel timer uses the retained
counter and clears the activation word at expiry. Its subsequent receiver
call and reset are a separate continuation.

Start and Continue carry the nested return context through tempo publication,
the live program-hook literal return and the shared secondary phase reset.
Clock advances the live timebase, phase and selector words through both early
routes and the late route, including the zero clamp. The next boundaries are
phase reconciliation and the priming call.

With genuine memory mappings, the optimized and UBSan reference runs each
pass 282,267 instruction-state checks across 97 system-message scenes. These
include all 16 status bytes and 6 Start/Continue phase resets. Seventy-five
scenes return through the receive loop and 22 reach explicit continuations.
The 16 panel cases add 10,733 exact checks and reach both timeout controls.
Each retirement compares registers, stack, instruction count, cycles and
resulting writes. Native checks cover absent and changed program words,
invalid context, unknown targets, journal capacity and zero allocations.

The same receive loop now enters P5231D and P54FA5 with its real stack,
saves M6, and reads the original handler table. Note On, velocity-zero
Note On, Note Off, Program Change and running status reach P54F3C with the
original part-routing arguments and three nested frames. The optimized and
UBSan comparisons each pass 43,368 register, write and timing checks across
eight messages.

Ordinary streaming still needs to advance and retain the same board epoch
across MIDI, channel fan-out and packet continuations, scheduler and voice
histories, and the source-to-output graph.

Normal MPC and VST3 playback still needs note admission, asynchronous cache
service, cold boot and the physical voice histories on one retained timeline.
The MIDI and cache comparisons keep their prepared schedules until that
ordinary callback integration is verified.
[Retained output verification](ti2-native-compiled-work.md) ·
[Cold-start verification](ti2-native-cold-calibration.md)
