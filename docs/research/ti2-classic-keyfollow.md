# Classic source keyfollow consumer

Ordinary playback now uses the recovered raw 21/31 pitch slope for imported
uncoupled Classic pairs with one unison lane and a fixed-phase note start.
The automatic route covers Classic, sine, saw and pulse, with Sync, FM and
portamento off. It excludes mixed and advanced source pairs. Continuous
Key Follow edits replace the raw slope. The primary and worker renderers use
the same rule, and a held note keeps its phase eligibility when the saved
start phase changes.

`render-sequence --ti2-classic-keyfollow 0` keeps the previous pitch path for
comparison. `--ti2-classic-keyfollow 1` selects the historical broad profile,
including generic advanced-source fallthrough. No Patch fields or parameter
IDs change.

Actual worker identity `/root/source002_kernel_gaps` performed the bootstrap and this followup under the same identity. Baseline is `6baedf8`. This is one worker and24 original render cases, not24 workers.

## Independent original evidence

24 fresh original renders cover OSC1/OSC2, keyfollow0/64/96/127 and notes48/60/84. Each uses the same111-control and authored setter schedule, actual post-upgrade current-program readback, Character282Off, FM27Off, sync28Off and a fixed F1 LP at cutoff127/resonance0. All mandatory and authored control readbacks pass, and every original log has zero emulator faults. The waveform is the selected sine source through fixedF1 and a flat full-sustain amplitude gate; no physical filter or VCA bypass is claimed.

For OSC1 at note84, original frequencies are16.35435,261.66963,1046.67886 and4186.71346Hz as raw keyfollow changes0/64/96/127. Previous native playback emitted1046.50211Hz for all four. At note60 every keyfollow setting is an exact null within each renderer. OSC2 independently establishes the same slopes, with small original stored-pitch/drift differences.

## Change and derivation

Existing recovered `classicKeyfollowCorrection` maps127 to128, then computes `(mapped−96)*16384`. `classicSourcePitch` adds twice this word times `(note−60)*65536` to the pitch accumulator. Dividing the24 fractional bits and4096 source units per semitone gives `(mapped−96)*(note−60)/32` semitones. This relative correction is consumed by the generic DDS; the advanced stored-word frontend keeps its existing rounding and tuning. No coefficient is fitted to the audio.

The automatic correction requires `ti2PitchControls` and retained original
parameters. The renderer applies it before the native relative pitch and
continuous controls. Coupled Classic, HyperSaw and the wavetable and grain
renderers retain their separate pitch paths.

## Verification and limits

The preserved consumer-only Engine regression fails against frozen old headers at the audible frequency assertion and passes with the recovered consumer. The final test additionally exercises the explicit profile gate and default-off behavior. It covers both source consumers, physical note slopes, muted-other-source nulls, all classic waveform kinds, nonTI/raw96/note60 exact PCM nulls, advanced exclusions, preset roundtrip, callback37/256 invariance and zero rendering allocations. Address/undefined-behavior sanitizers pass. All six factory presets plus the TI-default preset serialize byte-identically before and after the change.

All24 production WAVs are byte-identical to the independently compiled private candidate. Corrected sine frequencies differ from original by at most0.4223cent, compared with prior errors reaching multiple octaves. These results establish the missing keyfollow consumer; they do not establish exact stored-pitch, PCM, gain or bank parity. Root native/CLI, comparison and profile-lifecycle checks pass. Default output is byte-identical across all 256 full EDM presets. The explicit profile reproduces the initial prototype in all 13 affected full-preset cases; the source prefix of 152 cells is also byte-identical.

The numeric report records all24 physical frequencies, hashes, readback receipts and scope limits. Raw firmware, resources, program states and audio remain private and ignored. The earlier fine-detune Y0/D-state proposal was not recovered or integrated.

Root integration: full native/CLI and comparison suites pass. The old volume-calibration test omitted raw21/31; its fixture now explicitly uses96, matching the actual original volume-probe SysEx, without changing amplitude anchors. Extreme pitch clamping/attenuation and complete stored-word/phase/source-chain fidelity remain separate limitations.

## Historical wide-profile comparison

The source-level correction remains experimental. A separate full-preset guard
retains each preset's effects/envelopes and plays notes48/55/60. Keyfollow alone
creates148 clipped channel samples in bank02-patch118 (DRY DRUM), whose reference
is unclipped. Its native RMS rises from−11.8645 to−7.1499dBFS; the original is
−20.0922dBFS. This establishes a remaining gain/voice-composition incompatibility;
it does not justify a fitted attenuation or a preset-specific exception.

Globally combining keyfollow with the independently recovered section-volume
curve removes new clipping, but a fresh256-preset guard worsens median spectral
RMSE from22.69768685 to23.28825481dB:29 improve,120 regress,107 WAVs are unchanged.
Both comparison profiles stay opt-in. These full-preset guards are separate from
the requested all-effects/modulation-off source comparison.

The comparison override is instance-local and rejects changes while voices
are active. With the profile off at that checkpoint, all 256 full-preset WAVs
matched the previous default exactly. The source comparison contains 194
conditions across 97 pairs plus three bootstrap investigators.
See [the campaign report](ti2-source-isolation.md).

## Ordinary playback qualification

Optimized and UBSan tests cover the raw slope on both oscillators, the primary
and worker paths, zero processing allocations, block partitions, held phase
edits, manual override and unsupported source contexts. The current 256-program
EDM screen uses the shipped MIDI banks and plays notes 57, 69 and 81 at 48 kHz.
With the recovered Tape dry gain held constant, automatic Classic keyfollow
changes Bassdrum BB, Clap BB and DRY DRUM. None of those renders clips and the
remaining 253 are byte-identical. The mixed, pitch-modulated SimmFill case
that added rails under the broad profile is outside the automatic Classic scope.

Fresh TI2 renders of the three changed programs verified the same PCM prefix
in a second run that captured current-program state. Both native arms used that
fresh readback. With the independently measured 255-frame reference offset,
DRY DRUM's waveform residual fell by 2.38 dB and its envelope error fell.
Bassdrum's residual fell by 0.11 dB. Clap's envelope error fell slightly and
its waveform residual rose by 0.04 dB. All three show some remaining spectral
error. None of the native renders reached a PCM rail.
