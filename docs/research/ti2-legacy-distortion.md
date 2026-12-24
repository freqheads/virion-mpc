# TI2 legacy distortion

The TI import path now models Light, Soft, Medium, Hard, Digital, Rectifier,
Old Bit Reducer, Old Rate Reducer, Low Pass, High Pass and Wide. These selectors
cover 99 of the 145 EDM programs with active authored distortion. The models
use selector-specific Drive and Mix behavior, and treat the two channels
independently. Low and High Pass use a measured coefficient grid. The
saturation curves, Rectifier and Wide use separate transfer functions. Old
Rate Reducer holds samples at the measured clock scale, before the recovered
output high-pass when selective EQ is inactive.

The native model uses analytic curve approximations, a common calibrated
signal scale for Light through Hard and an approximate wet path delay at
nonzero High Cut. High Cut frequency response, Treble, Tone, Quality and
selective EQ ordering need further work. The earlier Send weights and
arpeggiator corrections are part of the baseline for this comparison.

## Measured fidelity

The reference work used the existing fixed-phase singleton sine source,
matched control schedules and complete version-12 current-program readback.
All 204 selector, Drive, source-level, Mix and High Cut reference captures
qualified with both DSP mappings and zero emulator faults. The distinct Old
Rate Reducer partial-Mix probes established 64/128 and 103/128 wet weights and
the full-wet 127 endpoint.

The 89 native comparisons use raw output beginning at reference frame zero.
Of the 81 active distortion comparisons, 80 improve full-record spectral
magnitude RMSE. The median falls from 19.44 to 9.41 dB. Median absolute level
error falls from 14.81 to 0.08 dB, with an improvement in all 81 cases.
Eight Off controls reproduce the baseline WAVs. Model-development phase and
scale estimates were performed separately from these raw comparisons.

The original-tempo, 48 kHz stock EDM chord fixture measures the full signal
chain through sample 288,000. The candidate changes 99 of 256 WAVs. The
remaining 157 are byte-identical. Full-preset spectral error falls in 41 and
rises in 58 of the changed programs. The complete-bank spectral median rises
from 18.63 to 19.67 dB. Whole-preset absolute level error rises from 9.46 to
11.23 dB at the median. These results show improved distortion behavior in
the controlled tests and substantial remaining full-patch differences.

## Headroom

| Measure | Before | After |
| --- | ---: | ---: |
| Presets reaching the PCM near-rail threshold | 23 | 14 |
| Samples reaching that threshold | 168,386 | 21,854 |
| DLAY SAW | 63,233 | 0 |
| OverdrveQR | 39,534 | 0 |
| AhJo KS | 12,510 | 0 |
| Squashy | 11,807 | 0 |
| Kill KS | 11,055 | 3 |
| Flood | 5,394 | 0 |
| WhinePadBB | 1,381 | 0 |

No preset acquires more near-rail samples or becomes silent. The final stage
trace reproduces every remaining WAV hash. Of the 21,854 near-rail samples,
21,593 exceed full scale before the final clamp. FMLikeBsBB also reaches
the saturation limit of the earlier fixed-point bus input.

| Remaining presets | Evidence |
| --- | --- |
| RotationKS, Beatbox KS | 12,110 and 6,325 near-rail samples. Neutralizing only LFO 1's cutoff depth clears both on the same event tape. Pre-high-pass peaks drop from 4.626 and 2.112 to 0.319 and 0.270 in the baseline-path control. |
| ELEFO KS | The bus already exceeds full scale before the global high-pass. Neutralizing the same LFO depth increases near-rail events from 1,174 to 2,944. |
| Theory | Filters and the bus exceed full scale before the delay. Setting F1 Resonance to zero clears the overload. The delay increases the count with authored settings. |
| Bassic | The comb Filter Bank and delay both cross the rail. Bypassing the comb leaves delay clipping. Muting only the delay return leaves 200 near-rail samples. |
| Cream | The phaser crosses first. Setting only Phaser Mix to zero clears clipping with the delay settings intact. |
| Pine | The delay is the first crossing. Zeroing feedback alone clears all 28 samples. |
| HAT1, HAT2, ChampionKS | The first crossing is in selective EQ. Neutralizing the high shelf clears the HATs. Neutralizing the low shelf clears ChampionKS. Removing neutral controller EQ routes changes native playback while the TI2 audio nulls against its authored state. |
| Kill KS | The three remaining crossings start at the frequency-shifting Filter Bank output. Zeroing its mix clears them. |
| FMLikeBsBB | The fixed-point bus input reaches its limit before the distortion slot. Distortion Type Off leaves the same 192 near-rail events. With distortion off, changing Oscillator Section Gain from raw 87 to neutral 64 clears them in Virion. The corresponding TI2 WAVs are byte-identical. |
| PD Bass BC, RETRO XM | The unrecovered Onion and Curry types still use the legacy approximation. It reaches the near-rail threshold on 46 and six samples respectively without final overflow. Turning off Distortion clears those events in Virion. |

The cutoff investigation identified two discrepancies in the three LFO
presets. TI2's Contour 0 waveform differs from Virion's signed square law.
TI2's cutoff-link callback incorporates the current modulated Filter 1 cutoff
when calculating the Filter 2 base. Virion's linked base comes from the patch
cutoff before those live offsets. The independent effect of each discrepancy
on clipping needs a linked/unlinked control test. ELEFO KS also has a second
LFO cutoff assignment.

## Local verification

The full native and comparison suites passed. The MPC native, ARM32 and ARM64
builds completed. The package validator reported zero errors and warnings.
The desktop host reported 18 passes and zero failures, with the same 1,415
reserved empty-name warnings and one saved-chunk warning as the previous
build. The compact adapter verified the bindings and all 256 factory states
and note-on outputs against the full setter path. Physical MPC playback
remains unverified.

The private paired manifests, stage receipts and staged build are in
`private/distortion-ti2/` and the earlier campaign's private stage-trace
directory.
