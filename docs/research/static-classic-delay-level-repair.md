# Fixed Classic rhythm-delay level correction

The native engine now uses the recovered two-read-head, shared-ring Classic
delay for eligible imported rhythm patterns, replacing their approximate delay
path. Five of six affected stock presets improve in full-render level error;
all six improve in full-render spectral-magnitude error. This is a partial
level/parity correction, **not a resolution of the remaining clipping cases**.
There is no preset-name guard, output boost, normalization, limiter or change
to oscillator/filter gain, Patch Volume, polyphony or parameter/state schema.

## Processing and ownership

`ti2_classic_delay_static.hpp` projects the maintained original vector algorithm
into sample order without adding latency. It preserves signed24 transfers,
fractional addressing, independent interpolation/color-filter histories,
right-before-left writes, subtractive feedback and one common 32,766-word ring.
It does not sum invented equal-power taps or use separate stereo feedback rings.

Interleaving the two original 64-word loops is valid only when neither read head
can address the current write interval, including its interpolation neighbor.
Admission checks those bounds and requires zero read-position ramp step. The
component comparison covers 655,360 exact output words and complete ring/filter/
fractional-history equality, with both cursor parities, nonzero initial rings,
signed head ratios, copies and guard failures. Optimized and ASan/UBSan builds
pass without processing allocations.

The ordinary and Expanded adapters derive Mix, Feedback, Color, clock/ratio and
time from the existing recovered receivers and private resources. Pattern
clock records determine time; the free-time control is an exact null for this
path. No host-millisecond estimate supplies the clock word. Native cold-clear
activation and its 64-word boundary are explicit adapter policies, not claims
of original allocation, program-pool, LFO or supervisor lifetime equivalence.

Current admission is limited to imported Classic records 6–22, zero base and
effective modulation depth, provisioned resources, 48 kHz engine processing,
whole tempos 63–190 and safe fixed read positions. Changing an active fixed
epoch's time/tempo/control configuration or entering a modulated domain leaves
it on the existing fallback until reset. Bypass/reset/resource replacement
starts a new native epoch. Free Time edits do not change the fixed target.
Other delay families, native-authored and research profiles retain their paths.

## Full presets and controls

The source base is `5ea7bbd4`. The standard unfitted protocol remains 48 kHz,
block 256, 262,144 frames, notes 48/55/60 at velocity 100, on at 65,536 and off
at 196,608, stock tempo/Unison/ARP and the same 18-resource cohort. Full and
held windows are distinct. No pitch, phase, time, level or polarity is fitted.

Fresh original controls pass all 512 initial/final program-byte readbacks,
two genuine MMU mappings, zero faults, stock golden hashes and matching
before/after calibration. Frippz's Delay-Off control is a strict native null;
its free-Time 0/127 controls reproduce stock in original and corrected native
audio. All changed and unchanged outcomes, including SNR regressions, remain
in the scalar reports.

| Preset | Full level error before | After | Spectral magnitude RMSE before → after |
| --- | ---: | ---: | ---: |
| Yesman | −6.431 dB | −3.665 dB | 25.546 → 22.357 dB |
| BsDo3Notes | −2.598 dB | +0.144 dB | 7.850 → 5.825 dB |
| Frippz MH | +1.616 dB | −0.467 dB | 10.749 → 7.976 dB |
| ES Emotion | −0.518 dB | +4.645 dB | 10.171 → 8.307 dB |
| Omnipeg SV | −7.394 dB | −4.243 dB | 21.483 → 15.172 dB |
| Boingy HS | −2.867 dB | +0.235 dB | 41.127 → 38.264 dB |

The complete 300-preset comparison makes 600 native calls. Exactly these six
presets change; the other 294 are byte-identical. Final-source replay makes
another 300 calls and reproduces every candidate WAV byte-for-byte. No output
near-rail count increases; the total remains **84,388**, with zero completely
silent outputs. The existing clipped presets are unchanged, not repaired by
this delay correction. Whole-patch waveform parity remains far from complete:
five affected stock SNR measurements worsen despite the magnitude improvements.

## ES Emotion: investigated connected regression

Independent Room-Off and Character-Off controls retain the excess. With both
disabled, the candidate is +3.914 dB louder than the reference. With only
Delay Off, the unchanged baseline and candidate are already +4.673 dB too loud.
Thus the old delay's attenuation partly concealed an upstream discrepancy;
Room and Character alone do not explain the exposed excess. None of these
controls adds output rails.

Further Delay-Off controls leave +4.672 dB with Chorus Off and +4.101 dB with
the filters opened. The Unison1 intervention is a documented sham because
this stock program already uses one lane; it is exact and does not establish
a broader Unison law. Chorus Mix is also zero in stock, so that selector
intervention must not be treated as evidence of an active wet contribution.
Source composition, split filtering, modulation and gain ownership remain
open. The supported delay correction is kept while that discrepancy remains
explicit; no compensating attenuation is added.

## Verification and retained failures

Native tests cover all 17 clocked records in ordinary/Expanded Effects,
nonzero tails, resource/reset/retune guards, free-time nulls and processing
allocations. The actual four-bank `VirionVoiceWorkers` path matches direct PCM
exactly with the delay active, mixed 32/128/512-frame calls and release tails,
under optimized and sanitizer builds. The test initially used public MIDI
Note Off for a bank-owned note; the correct matching API is
`noteOffInVoiceBank`. That fixture failure, initial missing audit/counter
defines and an incomplete synthetic filter fixture remain retained.

The new tests are part of the native/SDK build recipes. Existing engine,
patch-update, effects, bypass, Expanded composition, delay stability, Classic
delay, routed delay, word-delay and Room regressions are checked separately.

The full MPC Engine Thread program is **not claimed passing**. It fails its
existing two-bank Matrix exact-PCM assertion at 48 kHz, channel 0, frame 105.
A disposable unchanged-main control using the same compiler, SDK, tests and
complete resources fails at the same point with the same diagnostic. No
predicate or tolerance was changed. The focused active-delay VoiceWorkers
regression passes, but does not erase this broader wrapper limitation.

Other retained attempts include a missing allocation-probe link dependency,
a fixture that incorrectly expected a zero-age read head to be admitted, and
an initial integration connected only to Expanded processing which left all
ordinary preset captures unchanged. Corrected recipes preserve the acceptance
conditions; none of those attempts counts as positive audio evidence.

See the [validation receipt](../validation/static-classic-delay-level-repair.json),
[all bank regions](../validation/static-classic-delay-bank300.csv), and
[matched control regions](../validation/static-classic-delay-controls.csv).
No main push, installation, ARM/device deadline, hardware listening or complete
TI2 parity qualification is part of this change. Owned scratch is removed
after retaining scalar evidence and source/build recipes; original resources,
presets, firmware, shared libraries, other worktrees and releases are preserved.

The [subsequent delay/source-clock investigation](remaining-level-delay-clock.md)
preserves this qualified source and records additional candidates, complete
300-preset regressions and connected clipping controls. Those additional
candidates remain isolated; they are not a resolution of the remaining levels.

The [current-main integration](classic-delay-main-integration.md) separately
qualifies this correction together with the newer oscillator/keyfollow/Tape
changes. Its new source cohort and rail totals are kept distinct from this
original acquisition.
