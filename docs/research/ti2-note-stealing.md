# Measured OsTIrus/TI2 note-pressure behavior

This experiment executed **160 instrument renders and six calibration renders**
using the TI2 firmware hosted by the OsTIrus 2.2.30 device implementation.
There are **52 fresh repeat pairs with identical audio hashes**. The fixtures
are authored diagnostic sine programs, not the 256 EDM presets or physical TI2
recordings. No Virion DSP, allocation policy, presets or installed plugin was
changed.

The subsequent [direct fade observations](ti2-note-stealing-fades.md) add
57 instrument and eight calibration renders. They establish a bounded
64-sample output fade in the tested retiring slots and distinguish it from
ordinary AMP release. The original output-only counts and findings below
remain unchanged.

The most important scope finding is that upstream OsTIrus **disables note
handover between the two DSPs**. Measurements using that default are not proof
of hardware TI2 allocation. A separate, guarded counterfactual restores only
that original branch on each emulated DSP; it still is not a physical TI2.

All 160 instrument captures passed exact readback of all 512 program bytes,
two successful MMU mappings, zero emulator/illegal-opcode faults and finite,
unclipped output. Fresh calibration at 44.1/48 kHz passed within one cent for
each reference profile. The source, firmware, event, program, readback and audio
hashes are retained with the scalar reports. See the
[summary and capture ledger](ti2-note-stealing-summary.json) and the separately
frozen `ti2-note-stealing-*-plan.json` protocols.

The fixture uses one Classic sine, fixed initial phase, Unison 8 with zero
detune/spread, silent secondary sources, no effects or modulation, an open
low-pass filter at zero resonance, full AMP sustain and finite long release.
The quiet monitor is an explicit firmware setting, not post-render scaling.
Source-level 8/16 interventions check the early pressure result against a lower
input level. Stereo channels were measured separately. No fitted gain, delay,
pitch or phase alignment was used.

## Victim-selection observations

The table gives changes relative to an exact, same-duration no-extra-note
control. A carrier that remains audible is not counted as a completely stolen
note, and its dB reduction does not identify a number of stolen Unison lanes.

| Profile and intervention | Measured response |
| --- | --- |
| Stock OsTIrus, ninth note after eight held notes | Oldest carrier 60 loses about 3.81 dB; other existing carriers remain essentially unchanged. |
| Stock, same pitch set in reverse age order | Oldest carrier 76 loses about 5.81 dB. |
| Stock, younger note made about 13 dB quieter with velocity | The older held carrier is still attenuated. This does not look like quietest-audible-note-first selection. |
| Stock, younger note released before the ninth note | The released carrier 74 receives about 3.80 dB additional attenuation beyond its normal release; the oldest held carrier is preserved. |
| Stock, same note-off while sustain is held | Audio is identical to the ordinary held-note pressure capture. |
| Handover restored, ninth note | No comparable attenuation of the existing eight carriers; differences from the holding control are below 0.002 dB. |
| Handover restored, seventeenth note | Carrier 72 loses about 3.80 dB. It is not the globally oldest note 60. |
| Handover restored, reversed seventeen-note age order | Carrier 80 loses about 3.80 dB. |
| Handover restored, young note 90 released first | The additional attenuation follows 90 instead of the previous held-note target 72. |

The source 8/16 pressure pilots produce almost identical early attenuation:
the source-level contrast stays approximately 6.546 dB while the ninth-note
loss remains approximately 3.81 dB. This argues against simple clipping or
compression as the cause of that early response. It does not establish
linearity for every later state in the 32-note pilot.

Unison 1 sustained the 20-note control without the corresponding first-note
loss. Unison 4 showed pressure later than Unison 8. These are workload-dependent
observations, not universal maximum-polyphony figures.

The two-releasing-note matrix counterbalanced velocity, simultaneous note-off
order and time spent in release. Stock candidates were 72/74; the separate
handover-restored candidates were 72/90 at its seventeen-note pressure point.
**All six conditions in each profile selected the older note 72**, with two
identical fresh repeats per condition. Swapping velocity or releasing the
younger note earlier did not divert that response. Velocity is an output-level
intervention, not a direct observation of the internal envelope comparator.
The result supports an age preference among these releasing candidates;
it does not recover the complete scheduler or prove a universal ranking law.

The handover-restored results are especially important: the held-note target
is not always globally oldest. DSP load, routing and allocation history matter.
Virion should not be changed to copy a single stock-emulator ordering as if it
were the complete hardware TI2 policy.

## Transition and click-suppression observations

Four victim-phase positions were measured with matched overload/no-overload
captures at victim velocities 100/40. Raw differences of those contrasts help
separate the victim response from the newly introduced note. Entire preevent
audio prefixes match exactly. The main transition fixture uses victim note 36
to provide a slower waveform, source level 8 and no effects.

The first differential exceeding the declared absolute threshold `2e-6`
appears after **1,033–1,361 output frames**, approximately **21.5–28.4 ms** after
the requested event. This includes the reference transport, dispatcher,
processing cadence and output path. **It is not the fade duration or a hardware
latency measurement.**

At that threshold, the summed victim differential is about 77–86% of its
preceding peak, well away from an output zero crossing. This challenges a
simple model in which the visible change always starts at the summed note's
zero crossing. It does not rule out per-lane zero-crossing logic, earlier
sub-threshold changes, or phase shifts from the output path.

Fine observations around two onsets reproduce the original audio hashes and
show the output difference growing over multiple samples rather than making
one full-level step. In one phase, its peak grows from roughly `1.26e-5` at the
first threshold sample to `0.00235` within the next 64 samples. Because this is
a phase-dependent differential through the full output path, it does **not**
identify a 64-sample fade kernel, a crossfade law or held-sample smoothing.
Those mechanisms require direct per-voice state/AMP observations or additional
validated transfer models.

The victim carrier persists at roughly 65–84% of the matched control in the
late transition window. Partial Unison replacement is one plausible
explanation; a complete old-note termination followed by a simple residual
cannot be assumed from these output measurements.

An independent review caught a confound in the first 64/256-frame comparison:
setter timestamps originally used `n × callback size`. Those 16 original
64-frame captures remain in the ledger as combined-history interventions.
The corrected 16-capture cohort freezes every setter and note timestamp.
Its event hashes match the 256-frame conditions, and all four detected onset
times then match exactly across the two callback sizes. No prior cells were
discarded or replaced by favorable retries.

## Reproduction and remaining limits

`comparison/note_stealing_probe.py` contains the TI-specific recipes and composes
DSP Lab's workspace, process execution, provenance, PCM and harmonic APIs.
`comparison/analyze_note_stealing.py` reconstructs the summary from the retained
scalar reports. The pinned DSP Lab revision is
`f0ea53cee4b6d337cccb13ffe4402716fb00cd16`.

The original sealed reference SHA-256 is
`39aef029f2a8236eb36adc5ea338dba6b5a09302f6662f31cc2a3f4d915bd58d`;
the private diagnostic reference is
`e75974498925b92e3a4c3b776c0a8f7e01883ec46511f3af7612f8981469af87`.
The read-only diagnostic control changes no program words and exactly
reproduces both sealed nine-note audio controls. Its restored mode verifies
exactly one source-proven original branch word changes on each DSP, using
owning-DSP writes and JIT invalidation. Shared libraries and the firmware file
remain unchanged. Counterfactual source, header-generation recipe and build
provenance remain private.

The experiment evolved in separately declared stages. Early captures lack a
per-capture Python-file hash; their actual event lists and input/readback/audio
hashes are retained. Later stages additionally freeze recipe snapshots and
record the script hash. The final recipe exposes `--setter-step 64` to reproduce
the historical combined intervention and `--setter-step 256` for the corrected
callback-only test.

The highest pitch in the initial 32-note pilot, note 122, was below a usable
identification level. Its nonresponse cannot establish rejection or capacity.
This original output-only series does not establish physical TI2 behavior,
Multi-Part priority, arbitrary repeated-note policy, an exact fade/crossfade
kernel, per-lane zero crossing, or all-256 EDM fidelity. Its proposed targeted
allocator/AMP-state follow-up has since produced the separate bounded
[fade result](ti2-note-stealing-fades.md). Neither study alone qualifies a
production note-stealing rewrite.

All generated audio was disposable inside DSP Lab workspaces and was removed
after each analysis. Scalar measurements, failed/confounded cases, protocols,
hashes and source recipes are retained; private firmware and shared resources
were not changed. No MPC access or CPU-performance comparison was performed.
