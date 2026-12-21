# C9: isolated EDM sources and static filters

The two bounded corrections in this campaign improve the measured spectral
medians slightly. They do not establish complete oscillator or filter parity.
Four original-filter cases regress, and the median absolute level error in that
cohort increases. Random-phase and advanced-source ownership remain open.

All 100 actual investigator identities have closed results. The JSON report
records their result hashes; repeated renders, same-identity followups and one
excluded administrative child do not add investigators.

The scalar exports contain [1,024 case summaries](ti2-source-filter-c9-cases.csv)
and [3,072 held-note rows](ti2-source-filter-c9-notes.csv). The latter retains
left-channel dominant descriptors, both-channel conditional phase/period
projections, support flags and undefined values without an acceptance score.

## Comparison objective and protocol

The user accepts different random sequences and constant phase offsets between
Virion and TI2. Functional shape, timing, phase evolution and periodicity matter;
bit equality between engines is not the acceptance requirement. No numerical
sonic-equivalence threshold was supplied. The measurements below are diagnostics,
not automatic equivalence verdicts.

Each bank contains 256 actual EDM programs, separately selecting OSC1 and OSC2,
with two filter cohorts: **1,024 comparisons per bank**. Source balance selects
one primary oscillator; OSC3, sub, noise, ring, FM and sync are disabled. Declared
external modulation and effect destinations are neutral, including Character
raw 282. A flat amplitude gate remains necessary to hear the source.

The near-bypass cohort uses low-pass Filter 1, cutoff 127, resonance 0 and the
serial balance endpoint. This is a practical monitor, not a physical filter
bypass. The other cohort restores the preset's 15 static filter controls,
including the separate saturation selector. Source-local controls and actual
keyfollow values are retained. All programs use singleton unison.

The reference runs at 48 kHz, block 256, for 278,528 frames. Three MIDI69 notes start
at 65543, 131096, 196649, each gated for 49,152 frames. Held analysis covers the last
32,768 frames of each gate. The reference receives the same setter-address/time
schedule in paired conditions: 172 setters across 171 addresses. Character 282 is
set twice; reserved 129 is checked in storage but is not dispatched. Actual
post-load current-program readback occurs at 49152, before the notes. Each case
checks 172 unique control bytes, version 12 and singleton state. This readback is
not a live coefficient or end-of-render state capture.

The explicit native research profile enables classic keyfollow, classic pitch,
high-fine pitch, fine base, cycle pitch and cycle shapes. Fine drift, section gain,
filter envelope and resident wave remain off. These settings are uniform, with
no per-preset selection from reference scores. Shipping profile defaults remain
unchanged.

Primary measurements use offset 0, raw levels and no fitted gain, phase, pitch or
delay. Source-helper dominant-peak/track descriptors use the research API's
left-channel default; RMS aggregates stereo. Phase analysis handles left and
right separately, with fixed reference anchor-note carriers. Firmware, recovered resources, states and audio remain private and
ignored. Scalar evidence and hashes are reported here. Reusable orchestration,
provenance, audio workspaces and metrics compose DSP Lab; the TI control recipe
and interpretation remain in Virion.

Silence and clipping are numerical reporting policies, not listening acceptance.
The shared waveform metric marks silence when peak amplitude is below `1e-8`;
the functional source helper uses stereo RMS below `1e-12`. The dB display floor
is `1e-12` (−240 dBFS). “Clipped samples” counts amplitudes at or above
`1 - 2**-15`, a near-full-scale policy. Historical JSON keys containing
`audible` mean numerically nonsilent eligibility, not human audibility. None of
these policies is a new sonic-equivalence threshold.

## Implemented corrections

1. **Exact Saw64 ignores the hidden spectral WaveID.** The existing optional
   cycle-shapes path unnecessarily required WaveID 0 even when the spectral
   contribution was zero. Two actual preset contexts, all 64 WaveIDs and three
   notes qualified the original null behavior, with separate spectral positive
   controls. The candidate removes this restriction only for exact Saw64.
   PulseID 0 and all other guards remain. The profile remains default off.
2. **Analog modes retain recovered Filter 2 when the separate saturation selector
   is ignored.** Original Analog 1–4 bypass that dispatcher. Previously a nonzero
   stored selector disabled the native recovered Filter 2 backend. Four Serial
   mode contexts plus Analog2 Serial6 and Analog1 Parallel holdouts qualify
   original selector 0/7 nulls: six original pairs, not a full mode-by-route
   Cartesian sweep. The importer now preserves Filter 2 eligibility in these
   supported contexts. The ladder's own drive, stored selector, unsupported
   route guards and separate parallel-gain policy remain intact. Classic
   nonzero saturation is still an implementation gap.

The CLI rejection message now includes the unsupported pitch/attenuation domain.
The case adapter retains completed reference hashes and verified readback before
attempting native rendering, so a rejected native profile cannot erase that
provenance. Functional reports explicitly distinguish full-input sample equality
from equality within a declared region. An additional shaper-off cohort is
explicitly selected; it does not replace either primary cohort.

## Complete-bank results

Both baseline and candidate banks completed 1,024 comparisons. All 1,024 candidate
reference WAV hashes reproduce their baseline reference. The candidate audit
checks 176,128 actual control bytes and 9,216 retained artifact hashes.

| Cohort | Common defined middle spectra | Spectral error median, baseline → candidate | Improve / regress | Native WAVs unchanged |
| --- | ---: | ---: | ---: | ---: |
| Near-bypass |499|6.532346 → 6.460034 dB|4 / 0|508 / 512|
| Original static filters |486|11.140355 → 11.032538 dB|30 / 4|478 / 512|

The candidate changes 38 native outputs; 986 remain byte-identical. There is no
new clipping or silent held window. The original-filter absolute middle-level
error median **worsens from 2.940718 to 2.960832 dB** among 477 common numerically nonsilent,
unclipped cases. Near-bypass level error median remains 0.479500 dB among 488 such
cases. These are separate measurements with different defined populations.

Existing silence disparities remain. Among 1,536 held windows per cohort, the
near-bypass reference has 39 numerically silent windows and native has 72;
original filters have 85 reference and 57 native. These counts are unchanged by
the candidate and do not establish equivalent behavior for the silent cases.

The four spectral regressions are bank01-patch026 and bank01-patch123, each on
OSC1 and OSC2 with original filters. They remain in the results. No score-based
fallback or fitted correction hides them. A corrected selector/backend invariant
does not guarantee that the surrounding filter/gain implementation is accurate.

## Separate interventions

An additional 178 comparisons cover all 89 Classic-Filter 1 programs with a
nonzero separate saturation selector, on both sources. Only raw 49 changes to
Off: the full 512-byte program difference and common setter schedule are checked
for every case. Across 166 commonly defined middle spectra, the median mismatch
changes from 21.156482 to 8.937773 dB. **Both reference targets change**, so this is
a localization diagnostic, not an engine improvement score or proof of an
identical-input filter transfer. Native silent held windows change 6→22 and
reference 35→30; these remain explicit.

Earlier profile interventions are retained separately. Section gain completes
1,024 cases and improves near-bypass level error, while original-filter spectral
median worsens. Fine-drift and combined trials attempt 398 cases each; 392 measure
successfully and six reject at the pitch/attenuation guard. Those are first-note
domain failures, not established overlap failures. The old adapter did not
retain reference audio hashes for those failed native cases, so their reference
hash reproduction is unknown. None of these profiles is promoted automatically.

## Source-family coverage

The 512 selected source slots comprise 361 Classic, 53 HyperSaw, 42 Wavetable,
7 Wavetable PWM, 2 Simple Grain, 20 Complex Grain, 7 Simple Formant and
20 Complex Formant slots. Each slot is measured with both filter cohorts.
The two Simple Grain slots are OSC1; the EDM bank supplies no OSC2 Simple Grain
example, so that missing context is not represented as tested.

There are bounded close results as well as large discrepancies. For example,
bank02-patch091 Simple Grain has close changing component-rate descriptors in
the near-bypass cohort, while its original filters produce a large level and
spectral contrast. A separate section-gain intervention brings the near-bypass
level close while leaving the original-filter discrepancy. These are component-level observations through the
monitor chain, not general generator or filter-transfer qualifications.

## Measuring filter coloration

A relative linear transfer can be estimated from filtered/near-bypass outputs
only if the same source reaches both filters, the processing is sufficiently
linear and stationary, and the analyzed frequencies contain energy. Equal source
control bytes do not prove identical live ingress. The current Analog and
saturation contexts do not establish these assumptions. Subtracting their output
waveforms is not a filter inverse, and a fixed inverse cannot remove general
nonlinear processing. No such correction is applied to the primary scores; a
bounded follow-up validation protocol remains unexecuted.

## Random phase and remaining uncertainties

Fine 0 Classic OSC2 evidence includes 42 cases: 18 fixed-phase and 24 free-phase.
The examined fixed-phase held descriptors repeat within each engine; equal
summary values alone do not establish repeat-note PCM identity. Free-phase dominant-rate
ranges across notes have similar medians (approximately 0.88721 Hz reference and
0.89323 Hz native), but this association does not establish RNG ownership,
allocation policy or an autonomous drift clock. The fine-enabled experiment adds
evolution while its three-note trend patterns differ. Different draws are
permitted; same-frame residuals alone cannot decide stochastic fidelity.

Advanced wavetable/PWM/grain/formant/HyperSaw lower-fine native paths supply a
zero fine-state input in the examined adapter. Original ownership/cadence is not
proved. This does not justify broadening the Classic-only runtime guards.

Zero-depth native LFOs continue advancing their own random generators, which
are separate from oscillator initialization. Advanced primary-source
initializers share an oscillator stream before the mixer, even for a muted
source. Audibility isolation does not imply inactive source-state computation;
no firmware RNG policy or fitted seed follows from this code observation.

Native clocks have distinct ownership: frame-rate smoothing, note-relative
16-sample voice/filter refresh, source-local 64-read latches and cache warmth.
These do not establish a firmware-wide 64-sample modulation clock. Static
Analog settings still receive native dither on coefficient refresh; that path
cannot be treated as a startup-only assignment.

Phase projections marked `component_support_established=false` remain
unsupported. `band_hz` is a support bound, not bandpass filtering. Filters can
change a dominant harmonic without changing the source fundamental. Preserve
full versus held silence, DC, transients, clipping, undefined projections and
ordered per-note measurements.

Two private observer attempts fail qualification. Worker 066 does not reproduce
its untouched golden audio; worker 077 reproduces its goldens but lacks the
required post-install containing-JIT-block receipts and exact-site qualification.
Their internal state and numerical consumer conclusions are rejected. Missing
receipts do not prove the site never executes. Neither attempt justifies a
keyfollow, transpose, scaling or lifecycle change.

Native inter-note residuals are compatible with the global high-pass recurrence's
fixed zero-input range of ±258 stored words. Original retained outputs reach zero.
Ingress and the original reset law are unobserved, so no threshold clearing or
guessed reset is added.

## Validation and scope

The full native/CLI/comparison suites and optional functional checks pass. A
fresh all-64-WaveID actual-resource C++ test also passes under ASan/UBSan with
explicit runtime arguments and source/resource hashes. An independent audit
found that the older sanitizer receipt omitted argv; that old receipt cannot
independently prove the optional resource sweep ran and remains unchanged. The
fresh test closes that gap. Its first compile missed a repository include path;
no test ran on that attempt, and both attempt receipts are retained. The old Engine fails the new Saw regression, and the old
case adapter fails the reference-provenance regression.

The final independent review also found a forward qualification gap: validators
recorded the program version without rejecting non-12 readbacks. A shared
C9-specific version gate now rejects them in both bank and mechanism adapters,
without adding a parameter 0 setter or changing any event schedule. Ten focused
Python tests pass; the preserved old validators fail all 35 invalid-version
subcases as expected. All 2,226 retained baseline/candidate/extra readbacks pass
the new version 12 gate and 382,872 control-byte checks. No acquired metrics are
invalidated, and no new audio was rendered for this qualification fix. The combined native plugin at a8870ae (including UI main93d1d965) also passes
455-field binding, 256-preset snapshot, 44.1/48kHz lifecycle/MIDI/block/allocation
checks, 57 skin tests and all 19 SDK host checks with no warnings. All 4,725
parameters restore, including byte-identical re-saved host state. Generated PNG
churn is restored to the released UI assets; the 57 skin tests pass again.
These are native compatibility checks, not an ARM/package/validator or hardware
qualification. The 256 snapshots cover factory programs, not a direct bridge of
the C9-modified programs; snapshot equality also does not cover the instance-only
source routing mask. The ordinary adapter log records 7/9 held-edit checks.
Metadata coverage is not 256-program audio parity.

A separate static risk census finds that the importer correction changes
eligibility in 16 of 256 native factory programs (135→151 eligible); 15 select a
nonzero steady F2 contribution. One remains at the F1 endpoint. This is not a
performed full-patch audio regression. The upgraded C9 templates already have
neutral source-endpoint dynamics; equality of all 15 static filter bytes against
the original files supports the eligibility census, not an inference that the
factory envelopes, modulation or effects are off. Full-patch sound after this
change remains unmeasured in C9.

The frozen bank starts at 861c341; its candidate is explicitly a dirty-tree build
with a complete hashed native source snapshot, not a clean build of that commit.
Later UI releases must be integrated and tested without relabeling the frozen
bank. No C9 hardware installation, restart, hardware audio acceptance or controlled CPU
benchmark is performed. Incidental SDK host timing is an orientation check,
not a matched-sound efficiency comparison. MPC UI recovery has separate ownership and evidence.
