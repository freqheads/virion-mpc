# Functional source timing: round5 results

All 100 actual investigators completed their work. Fresh comparisons cover
every EDM preset with OSC1 and OSC2 isolated separately: 512 primary
conditions and 88 causal history contrasts. It found a bounded Classic period
correction and additional unresolved source-history differences. Complete
Classic, wavetable, granular or random-phase parity is not established.

The user accepts different literal random phases and PCM bits. The objective
is consistent source timing, phase evolution, periodicity, shape and causal
control/history behavior. There is no universal numerical sonic threshold or
automatic per-preset match verdict.

## Source endpoint and coverage

The original and native conditions retain the selected EDM generator, wave,
shape, tuning, keyfollow and local grain/formant controls. Balance selects
OSC1 or OSC2; OSC3, sub, noise, ring, FM and sync are disabled. All 116 neutral
controls, including Character (raw 282), and 54 source/shared controls are verified
against executed original current-program readback. All 169 setters retain
their times/addresses across each contrast.

Filter1 is low-pass, cutoff 127, resonance 0 with serial balance 0 and a flat
amplitude gate. Filter/VCA/mixer/pan/master/output remain. This is a practical
near-bypass; output differences alone do not locate every error in a generator.

The 48 kHz, block-size 256 recipe contains three released notes, with all three held
regions measured in both channels. Each paired comparison retains its
primary's second target-note reference carrier. First-note 57/81 contrasts
do not recenter their off-carrier first-note projections. Grain/formant and
beating components are not automatically fundamentals.

| Successful source cohort | Conditions |
| --- | ---: |
| Released three-note primaries: 256 presets × 2 sources |512 |
| Whole-schedule shift 17 |18 |
| Whole-schedule shift 63 |18 |
| First gate +1 sample |18 |
| First note 57 before target 69 |17 |
| First note 81 before target 69 |17 |

All 600 successful original/native pairs return0 with zero reported DSP
faults. The report preserves 63 reference-clipped conditions, 29 native-silent
conditions and unavailable/undefined projections; none are removed for a
better score. Earlier failed/interrupted attempts and separate mechanism
probes remain in the private audit, outside this successful source cohort.

The [source scalar table](ti2-functional-phase-round5-source-measurements.csv)
has 3600 channel/note entries, including explicit unavailable entries when no
reference carrier exists. The [coverage/provenance JSON](ti2-functional-phase-round5-sources.json)
records every source condition and its hashes. The [protocol](ti2-functional-phase-round5-protocol.md)
defines the recipes and interpretation limits. Startup descriptors also cover
all 600 conditions, with frozen source, package and ledger snapshots; these
include residual processors and API timing, not pure-generator latency.

## Bounded Classic correction

The first Classic spectral source's lookup coordinate resets early rather
than wrapping modulo 2^24. Its scheduler and discrete reset length determine
the mean coordinate advance. The new default-OFF
`--ti2-classic-cycle-pitch 0|1` profile uses this derived mean and retains
fractional mean DDS progress on its qualified OSC1 path. It introduces no
preset fields or MPC parameter IDs. See the
[derivation and pilot](ti2-classic-cycle-pitch-round5.md).

For the fixed-phase sine pilot, measured held frequency changes from
220.004081715 Hz to 220.037043071 Hz, versus 220.037042748 Hz from the original.
These measurements use raw audio without gain, pitch, time or phase fitting.
The eight disabled pilots remain byte-identical, and gate +1 preserves all
three held PCM regions. This corrects a bounded mean-period model, not the
original nested event waveform, cold initializer or phase-cache lifecycle.

| Native replay cohort | Disabled identical | Enabled changed | Spectral improve/regress | New clips/silences |
| --- | ---: | ---: | ---: | --- |
|512 single-note cells, old originals explicitly reused |512 |33 |20/13 |None |
|600 fresh three-note/history captures, originals reused for replay |600 |41 |29/12 |None |

The 600-condition enabled trial changes 33 primaries and 8 contrasts, all
Classic OSC1; 559 conditions remain byte-identical. Its campaign spectral
median remains 5.608415179 dB. The single-note cohort has a different geometry
and must not be mixed with this three-note score. Raw spectral regressions
are retained; these metrics are measurements, not the user's functional
acceptance criteria. The profile remains default OFF.

Eligibility checks instantaneous compatible controls every 16 frames. This
does not establish stationarity or prove every moving-control transition
is excluded. The audited evidence uses stable controlled fixtures. No
arbitrary modulated-transition, adaptive-renderer or full-patch guarantee
follows. The [trial JSON](ti2-classic-cycle-round5-trial.json) and
[all 600 raw trial rows](ti2-classic-cycle-round5-trial.csv) retain the results.

## Remaining mechanisms

The existing warm Classic kernel already matches 149376 captured output
words across 2334 blocks, plus 79356 voice and 56016 work words. Reset/first-block
follow-ups also reproduce observed arithmetic from explicit original inputs.
These are not autonomous initialization proofs. See the
[state/history investigation](ti2-classic-phase-state-round5.md).

The original retains distinct event residuals, waveform lookup coordinates
and an earlier cached supplier payload. A private DDS-retention prototype
introduced a gate+1 history effect absent from the original and was rejected.
The period correction supplies no replacement seed, cache ownership rule,
fine-state initializer or service clock.

Several Classic and advanced sources show original within-note component
rate evolution absent from the native static fine D=0 profile. Some shifted
wavetable/formant histories change original trajectories beyond a constant
phase offset while native remains invariant. Other history contrasts are
null in both engines. Conditional components, residual processors, weak
signals and aliasing prevent a universal causal or fundamental-frequency
claim from these output-only differences.

## Integration and checks

Research captures remain frozen at `main` revision `18c129f`. The integrated native source
includes `main` revision `742568f`'s 455 fields and appended Classic wave-blend/KeyFollow
controls. The cycle profile excludes those overrides. All 512 joint
single-note and eight pilot outputs are byte-identical to their corresponding
pre-integration candidates. Later knob-size, icon, Detune-caption and conditional Wave Type/Pulse Width
followups change only the skin.

Native, CLI, comparison and phase suites pass. Authored recurrence/domain
tests and actual-resource audio/scope tests pass, including block sizes 1/37/256,
allocation and lifecycle checks, AddressSanitizer and UndefinedBehaviorSanitizer.
MPC adapter checks pass all 455 bindings / 400 editable controls and 256 complete
resource-backed snapshots, with 44.1/48 kHz, MIDI offsets, block partitioning
and no-allocation checks. All 29 skin checks pass with the matched private
wavetable resources. These are software tests; no MPC installation, hardware
qualification, new release package or CPU comparison was performed here.

Reusable measurements, process execution, bounded replay scheduling and
provenance use DSP Lab. The optional phase environment pins full revision
175932ecf546e1ef00920d29fcc5e63c9aa1ef68. Original captures keep their frozen
environment. Firmware, extracted tables, snapshots, private atlases and audio
remain local and ignored.

The [completed campaign ledger](ti2-functional-phase-round5-campaign.json)
records all 100 unique identities and receipt hashes. Independent reviewers
found no blocking bounded-profile defect and zero coverage/replay audit
errors. Their scope qualification is retained above. Root independently
verified both final result receipts and every artifact hash they claimed.
