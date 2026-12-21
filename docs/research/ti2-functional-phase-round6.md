# Round6: isolated EDM source history and periodicity

This campaign studies whether silent-gap history changes later oscillator,
wavetable and granular behavior. The objective is consistent timing, phasing,
evolution and periodicity, allowing different random sequences and constant
cross-engine phase offsets. PCM identity is a same-engine diagnostic, not the
acceptance criterion for Virion versus TI2. There is no universal numerical
sonic threshold.

The [predeclared protocol](ti2-functional-phase-round6-protocol.md) records the
frozen recipe and coverage policy. Later diagnostics and native-only regression
replays are reported separately from those primary conditions.

## Controlled endpoint

The source cohort is the actual 256 EDM programs with OSC1 and OSC2 isolated
separately. OSC3, sub, noise, ring, FM and sync are disabled; balance selects one
primary source. Effects, LFO/modulation and envelope destinations are neutralized,
including Character 282, with a flat amplitude gate. LPF1 is low-pass,
cutoff 127/resonance 0, with the serial balance at zero. This is a practical
near-bypass: filter1, VCA, source mixer, pan/master and output remain.
Muting the other primary source does not establish that its internal state
updates stop executing or that shared state becomes independent.

Every fresh condition must pass the original's executed current-program readback
for all 116 neutral and 54 source/shared controls, with identical 169-setter
times/addresses and fault diagnostics. One storage-only reserved byte is not
dispatched. Native keytracking is explicitly enabled. Selected source model,
wave, shape, tuning and local controls come from the verified EDM program.

At 48 kHz, block 256 and 278,528 frames, the released three-note fixture uses
49,152-frame gates and onsets 65543/131096/196649. Two contrasts extend the first
silent gap by 1 or 64 frames, shifting **both** later note-on/off pairs by the same
delta. Baseline original/native captures are reused explicitly; fresh conditions
retain fixed reference carriers from the baseline second target note. The
first-held region provides a pre-intervention null check within each engine.

The primary campaign stays frozen at 40ec2ed. Later public-main UI changes and
the optional Saw/Pulse extension are joint-tested separately; they do not change
the running campaign's executable or 672 frozen input files. Primary native
profiles enable keyfollow, Classic pitch, high-fine, static-fine base and the
existing Spectral cycle profile; resident and new Saw/Pulse extensions are off.
These experimental settings are explicit, separate from shipping defaults.

## Complete source coverage

All 88 source investigators completed their frozen assignments: 512 source
selections, 1,024 fresh original/native pairs and 512 explicitly reused baseline
pairs, with no new baseline executions. The compact export contains 1,024
contrast rows and 6,144 note/channel rows. Every fresh process returns zero in
both engines, and every same-engine first-held comparison is exactly null.

| Source model | Isolated selections | Fresh pairs |
| --- | ---: | ---: |
| Classic | 361 | 722 |
| HyperSaw | 53 | 106 |
| Wavetable | 42 | 84 |
| Wavetable PWM | 7 | 14 |
| Grain Simple | 2 | 4 |
| Grain Complex | 20 | 40 |
| Formant Simple | 7 | 14 |
| Formant Complex | 20 | 40 |

These counts reflect the bank's contents at the declared note69 recipe. They do
not constitute an exhaustive parameter, pitch, polyphony or renderer-quality
sweep for each model.

| First-gap extension | Original selections with a later non-null region | Native |
| --- | ---: | ---: |
| 1 sample | 7 / 512 | 0 / 512 |
| 64 samples | 290 / 512 | 0 / 512 |

These are same-engine, event-relative output diagnostics. They are not counts
of failed oscillators or a requirement for identical cross-engine PCM. The
observed history response motivates the retained-state/drift investigation.

Full-capture flags retain 114 clipped original conditions and 48 numerically
silent native conditions; the latter represent 24 unique source selections.
Those full captures include startup and tails. Many corresponding original
signals are extremely quiet, and some have brief startup clipping, so the flags
do not establish missing sustained audible notes or a generator-only cause.
Per-note level and phase data remain available for each case.

The reference has 168 of 6,144 note/channel regions without a median conditional
rate; native has 304. Each side also has 156 regions where the shared carrier is
unavailable and interval counts are absent. Those absent counts remain unknown,
separate from reported zero counts; no numeric value is imputed. Full existing
phase-window files are hash-linked rather than exported a second time.

See [the immutable scalar core](ti2-functional-phase-round6-core.json),
[all contrast rows](ti2-functional-phase-round6-contrasts.csv) and
[all note/channel rows](ti2-functional-phase-round6-notes.csv). The final audit
and current-code replay are recorded separately from this primary dataset.

## Recovered mechanisms and bounded improvements

The firmware-backed investigations recover an explicit waveform-history cache
and its initializer, not a complete autonomous voice. The cache uses 16 entries
of five words plus a signed counter. Original opcode execution resolved the
eligibility bound as `0x7f0000` and counter stores as signed24 saturation;
integer127 and modulo wrapping were incorrect alternatives. Eighteen actual
81-word transitions replay exactly. See
[the component evidence](ti2-source-history-component.md).

The loader explicitly initializes physical context 0x50's fine pair to max/max;
preboot observers bracket both writes. Existing fine preparation matches all
4,674 recorded source2 prepared words when its drift operand is taken from
`4 * signed X(base+28)`. This is a recovered operand and warm arithmetic result,
not a recovered runtime clock or universal allocation policy.

This matters for the user's VCO-drift question: a retained pitch-state process
can affect note history and later rates independently of an oscillator's initial
phase. One qualified Classic OSC2 case directly demonstrates later prepared-pitch
changes as that fine state evolves. Virion's static D0 fine approximation omits
that evolution. A complete model needs the observed state transition, update
schedule and voice/cache ownership; the present evidence does not establish
those lifetimes for every oscillator or source family.

A separate default-OFF extension improves static SOURCE1 Saw/Pulse mean periods.
Three endpoint programs reproduce 7,002 warm blocks exactly using the existing
explicit-input kernel. In separate 512-source native replay banks, the extension
changes 61 WAVs and leaves 451 unchanged. All 364 defined affected note/channel
median-rate errors improve; two quiet undefined measurements and nine raw
spectral regressions remain. Details, full scalar rows, eligibility and
validation are in [the Saw/Pulse report](ti2-classic-cycle-shapes.md). It supplies
no phase seed or source-history clock and is not promoted to a default.

## Interpretation boundaries

Changes in final output windows do not by themselves prove changed generator
state. A separate diagnostic for bank02-patch064 OSC2 reproduces both archived
histories, then observes identical fine pairs, prepared words, source vectors and
cache states. Its third-note PCM is identical at common absolute indices but
differs at the explicitly shifted note-relative indices. Both coordinate systems
are declared; neither is fitted. That result qualifies this one case, not every
other source or timing exception.

The complete posthoc coordinate diagnostic covers all seven gap1 exceptions.
For six, the changed later region is null at common absolute sample indices;
one remains non-null in both coordinate systems. No searched offset is used and
the primary event-relative flags stay intact. These output checks do not extend
the separate bank02-patch064 internal-state proof to the other six cases. The
[coordinate report](ti2-functional-phase-round6-coordinate.json) retains every
case and both declared comparisons; it adds no captures or primary pairs.

Actual bounded GrainComplex evidence shows constant within-note phase increments
across all 778 recorded deltas, with gap 64 changing a per-note phase offset;
that offset is allowed by the objective. Separate Classic source2 fine-state
evidence changes later after a saturation/service event, while the native static
fine approximation has no corresponding history driver. HyperSaw initialization
and waveform-cache ownership also depend on original state not supplied by the
new mean-period extension.

Remaining unknowns include exact source-vector/output ownership and MIDI epochs,
service/admission cadence, general voice allocation and autonomous fine/history
evolution. No invented tick, fitted gain/pitch/time/phase, captured-state injection
or new audio seed is used to hide them. Conditional component rates are interval
averages, not guaranteed fundamentals or instantaneous frequencies; undefined,
clipped, silent and very-low-level cases must remain visible. Neither these
measurements nor byte-identical default regressions establish complete source,
full-preset or hardware parity.

## Integration and verification

A separate native-only replay executes all 1,024 frozen gap commands with the
current reviewed code. All 1,024 complete WAVs are byte-identical to their
corresponding frozen native captures, with zero failures. It reuses the original
inputs, adds no original executions or primary pairs, and preserves all measured
history differences. Disposable audio is owned and cleaned by DSP Lab.

The source-history component and optional period correction pass native and
comparison suites plus actual-resource sanitizer checks. Native MPC validation
checks all 455 native fields and 256 complete imported resource snapshots at
44.1/48 kHz; 19 SDK host checks pass without warnings. The separately integrated
138d07a UI passes all 30 skin checks after regenerating its ignored wavetable
atlas at the new dimensions. The earlier stale-atlas failure remains recorded.
The optional correction has no MPC selector, and these host checks do not
constitute MPC hardware or sonic-parity qualification. No package or device
installation is part of this campaign.

The [final verification and investigator ledger](ti2-functional-phase-round6.json)
records the independent campaign audit separately from the immutable scalar
core, including the role of investigator100. Firmware-backed unit results,
source comparisons, native compatibility and plugin host checks remain distinct
claims.

DSP Lab provides capture, execution, workspace ownership, provenance, waveform
metrics and phase analysis. Virion owns the firmware/device adapters, isolation
controls, fixture policy and interpretation. Firmware, extracted tables,
snapshots and audio remain private.
