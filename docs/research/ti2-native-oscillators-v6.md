# Native TI2 grain/formant integration and 100-agent experiments

**Initialization correction:** subsequent live descriptor checks identify X:`$566B7`
as oscillator 1 and X:`$566BE` as oscillator 2, including when both are advanced
oscillators. The older “classic versus advanced” classification below was wrong.
The version-7 follow-up corrects oscillator-2 routing; historical version-6
measurements and campaign results remain unchanged.

Virion's native core now renders Grain Simple, Grain Complex, Formant Simple and
Formant Complex (oscillator modes 4–7) through recovered ratio, phase, wavetable
lookup and complementary-window kernels. It also corrects advanced oscillator
note-on phase, oscillator balance and advanced-source audible polarity/level.
This is an experimental integration, not complete TI2 or EDM-bank equivalence.

The [numeric report](ti2-native-oscillators-v6.json) contains source/resource and
binary hashes, all 256 patch measurements, raw authored audio measurements and
separately identified latency diagnostics. The [100-agent report](ti2-native-oscillators-v6-campaign.json)
records actual worker identities, independent hypotheses, outcomes and confounds.
Experiments ran in batches under the available concurrency limit. A completed
experiment is not a successful sound match.

## Native audio changes

Modes 4/6 use one scaled wavetable and the original literal second-branch fill;
modes 5/7 use paired scaled tables, complementary windows and signed internal
detune. Parameter 298/318 controls center, while 293/313 controls complex-branch
separation. Simple modes ignore separation/internal detune. Width 18/23 does not
control these grain/formant graphs. Controls and selectors update on 64-sample
vectors, independently of host callback boundaries; table changes invalidate
the cached selector.

Version 6 used the half-cycle initializer for both advanced oscillators. This
was correct only for oscillator 1; oscillator 2 needs the encoded initializer
identified in the erratum above and corrected in version 7. Controller 33 uses the recovered
piecewise balance graph instead of a linear crossfade. Its center produces about
0.794 per source relative to an endpoint. Old presets without the new flags
retain their previous behavior; reimport source SysEx to enable the new mappings.

Advanced audible sources receive negative polarity and a shared magnitude
calibration of `2*sqrt(2)` relative to the existing classic-volume adapter. The
negative sign follows captured source coefficients. **The magnitude is empirical
reference calibration, not a recovered complete firmware gain law.** Raw FM
sources are unchanged. This adapter improves aggregate results but introduces
clipping and subset regressions; the measurements below include those failures.

Original wave resources and version-6 oscillator resources enable this path at
48 kHz. Version 5 adds the grain profile/window; version 6 adds balance data.
Use `research/extract_oscillator_tables.py --help` for extraction from matching
private snapshots. Existing Y-only extraction retains the version-4 format.
Firmware, decoded tables, snapshots, sampled WAV archives and rendered audio
remain private/ignored. Native audio executes C++ kernels, without an emulator,
executable firmware, added audio delay or callback allocations.

## Component and audio verification

The grain checker compares 32,768 ratio/frequency controls, 5,504,736 scaled-phase
samples, 5,504,736 window mixes, 5,504,736 half phases and 16,384 signed detune/RNG
transitions against the interpreter. Balance checks cover all 128 raw settings
plus 32,768 fractional controls/common levels: 65,792 exact gain words and 32,896
coordinates. Twelve live captures cover modes 4–7, wave identities 1/13 and notes
36/69/96. Reusing a random seed across captures does not multiply unique counts.
These component checks do not establish complete voice or hardware equivalence.
High-note traces with invalid-read diagnostics remain inconclusive for audio.

Native and comparison regression suites pass. ASan/UBSan pass existing oscillator
sweeps and 3,600 grain/formant cases covering all four modes, 100 identities,
three notes and three coupled control settings. Checks include callback streaming,
zero render allocations, audible center changes, raw-FM isolation, preset
compatibility and atomic rejection of incomplete original resources.

Authored deterministic single-oscillator fixtures show close steady-state matches.
The unchanged calibrated Ostirus TI2 renderer reports **255 frames of MIDI-to-output
latency** through its device API with MIDI timestamps enabled. Raw zero-offset
measurements remain in the numeric report. The following are separate steady-state
diagnostics using that reported offset, with no fitted gain, phase, pitch or delay:

| Mode / wave | Spectral RMSE | Correlation | SNR |
| --- | ---: | ---: | ---: |
| Wavetable / 1 | 0.0500 dB | 0.999990 | 42.71 dB |
| Wave PWM / 1, detune 0 | 0.0500 dB | 0.999990 | 42.73 dB |
| Wave PWM / 13, detune 0 | 0.0501 dB | 0.999972 | 40.56 dB |
| Grain Simple / 13 | 0.0534 dB | 0.999958 | 39.35 dB |
| Grain Complex / 13, detune 0 | 0.0500 dB | 0.999571 | 30.55 dB |
| Formant Simple / 13 | 0.0502 dB | 0.999895 | 36.18 dB |
| Formant Complex / 13, detune 0 | 0.0498 dB | 0.997698 | 23.37 dB |

These are restricted probes at note 69, fixed initialization and center/separation
64; they do not establish whole-bank matching. Detuned complex modes remain phase
divergent. Long HyperSaw spread-64/127 density-127 experiments support the shared
level calibration within about 0.05 dB, but coherent spread-zero interference is
an outlier. Global RNG warm state/call ordering and analog pitch drift remain
unproved. No captured warm seed was substituted into the engine.

Reference callbacks 128/256/512 produce identical PCM in the timing experiments;
16/64 form a separate identical group one sample later. This is an observed
reference difference, not justification to fit or insert a native delay.

## Full EDM-bank results

The same 256 source patches, six-second chord/release fixture, 48 kHz and 256-frame
callbacks were compared with the unchanged calibrated Ostirus reference. The
following primary metrics have zero offset and no normalization:

| Metric | Previous (v5) | Current (v6) |
| --- | ---: | ---: |
| Median spectral RMSE | 23.3397 dB | 20.4290 dB |
| Median envelope RMSE | 0.06765 | 0.06691 |
| Median native level delta | -8.4395 dB | -6.7071 dB |
| Native clipped patches | 10 | 15 |
| PCM-identical reference fixtures | 0 | 0 |

Spectral error improves for 157 patches. The audit reports 215 different fixtures,
41 inconclusive from silence/clipping and no render failures. The overlapping
37-patch grain/formant group changes only from 28.4431 to 28.3685 dB median
spectral error. The 37-patch wavetable/PWM median regresses from 21.5622 to
23.5656 dB despite 25 individual improvements. The 42-patch HyperSaw median
improves from 26.6624 to 21.4161 dB. **The full EDM bank is not nearly identical.**
Free phase/RNG can prevent PCM equality even for similar sounds; the large
spectral errors, clipped patches and subset regressions independently prevent
claiming complete sound equivalence here.

[CPU measurements](ti2-native-oscillators-v6-cpu.json) use three EDM sources,
eight held notes, one second of sounding warmup and five serial three-second
trials at 48 kHz / 256 frames. Setup, loading, warmup and file I/O are excluded.

| Patch / source modes | Native median, one-core % | Ostirus TI2 median, one-core % | Observed ratio |
| --- | ---: | ---: | ---: |
| Rollin’ BC / PWM + HyperSaw | 7.75 | 31.45 | 4.06× |
| Heligo / PWM + PWM | 9.34 | 34.85 | 3.73× |
| Membrane / Grain Complex + classic | 4.60 | 31.35 | 6.82× |

The native/reference sounds remain unequal, so lower measured CPU cannot establish
an advantage at matched sound or formal statistical significance. The reference
is the direct calibrated Ostirus core; plugin GUI/host overhead and MPC hardware
are outside the measurement.

## Reproduction and remaining work

Build the reference targets `ti2-grain-kernel-check`, `ti2-oscillator-mix-check`
and `ti2-reference-info`. `ti2-oscillator-trace` now emits `PREFIX-grain.tsv`
containing ratio, scaled phase, half-phase, window mix and literal-fill nodes.
The grain checker's `controls` mode exposes the native frontend for independent
experiments. The normal renderer/benchmark options remain:

```sh
--ti2-waves PRIVATE_WAVES.t2w --ti2-oscillators PRIVATE_OSCILLATORS_V6.tables
```

RNG initialization/warm state and global ordering, analog pitch drift, classic
coupled saw/pulse and anti-alias generators, modulation routing, oscillator-3
coupling and complete voice/effect timing remain unfinished. These measurements
validate the core renderer/benchmark. The MPC host adapter does not yet load these
original resources; rebuilt MPC packaging and hardware playback are not validated.
