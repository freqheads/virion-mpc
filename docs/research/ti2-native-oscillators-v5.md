# Native TI2 Wave PWM: recovered kernels, incomplete patch matching

Virion now imports oscillator mode 3 as Wave PWM and connects recovered TI2
phase-offset, detune-drift, paired wavetable and mixer kernels to native audio.
Previously this mode imported as a saw fallback. The original oscillator and
wave resources enable the recovered path at 48 kHz; portable wave resources
provide an approximate two-read fallback. Reimport the source patches to retain
the newly supported controls. Old native presets keep their earlier behavior.

**Full oscillator and EDM-patch equivalence remain unfinished.** Five EDM patches
use seven Wave PWM oscillators. Two improve in spectral error and three regress.
The aggregate spectral result also regresses, so this remains experimental.
No patch is PCM-identical to the calibrated Ostirus TI2 reference.

The [machine-readable report](ti2-native-oscillators-v5.json) records firmware
provenance, source and resource hashes, verification binaries, capture hashes,
all affected patch measurements and the complete-bank audit summary. The
supplied Downloads firmware still matches SHA-256
`8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.
Source firmware, decoded tables, snapshots and audio remain private and ignored.

## What runs in the native engine

Wave PWM now uses two lookups of the selected original wavetable. The second
lookup receives the firmware's interpolated phase offset; the pair is subtracted
and scaled through the original two word transfers and rounding stages.
The adapter retains the existing table selection, pitch-band and index-sharpness
kernels, wavetable phase/FM generator and initialization controls.

Internal detune parameters 299/319 use the firmware's `raw << 16` spread-curve
lookup. The resulting control adds a rounded offset to the first oscillator's
working pitch before frequency lookup. A persistent detune accumulator generates
the second member's phase drift once per vector. Width parameters 18/23 supply
the recovered width/drift combination, with raw 24-bit wrapping. The phase-offset
interpolator retains its fractional first step, subsequent truncated steps,
shortest wrapped phase difference and sentinel initialization.

The streaming renderer makes both table reads and the fixed-point mix directly,
without an emulator, executable firmware, sampled WAV pack, additional audio
vector latency or render-time allocations. Setup stays cached at 64-sample
boundaries, independently of host callback size. Original wavetable and HyperSaw
paths from [version 4](ti2-native-oscillators-v4.md) remain available.

## Exact component checks

| Native component | Firmware path | Exact comparisons |
| --- | --- | ---: |
| Internal-detune curve lookup | `$124D–$1261` | All 128 controls |
| Rounded paired pitch offset | `$13F5–$1401` | 32,768 working-word cases |
| Exponential ratio and persistent drift/RNG | `$12D–$142`, `$59058–$59084` | 32,768 transitions |
| Width/drift combination | `$59094–$5909F` | 32,768 controls |
| Phase-offset interpolation | `$59029–$59045` | 5,504,736 samples, 32,768 states |
| Subtract and final gain nodes | `$12C9`, `$12A4` | 262,144 samples |
| Live captured drift/width/shift nodes | Actual input/output/state | 36 nodes, 768 shifted phase samples |
| Live captured paired mixer | Actual table buffers and mixed output | 768 samples |

Randomized vectors cover 16, 32, 64, 128, 256 and 512 frames. Live checks cover
64-frame vectors at MIDI notes 36, 69 and 96; width values 0/32/64/96/127 and
internal detune 0/64/127. Repeating the checker against six captures reuses one
random seed campaign; the randomized counts above are not multiplied by six.

The reference interpreter executes complete DSP `DO` loops inside one interpreter
call. Tracing therefore captures complete node inputs, outputs and persistent
state, including both mixer nodes, rather than assuming every inner instruction
is visible to an external stepping loop. Interpreter initialization diagnostics
remain. These are controlled arithmetic and captured-node checks, not proofs of
hardware status modes, full voice scheduling or complete oscillator equivalence.

Native and comparison regression suites pass. ASan/UBSan pass the original
wavetable/classic/FM/HyperSaw sweeps plus 45 Wave PWM width/detune/pitch cases.
Tests also cover callback independence, zero audio allocations, audible width
changes, mode/control import, preset round trips and older-preset compatibility.

## Complete EDM-bank comparison

All 256 presets render against the unchanged calibrated Ostirus TI2 reference,
with the same source SysEx and six-second chord/release fixture, 48 kHz and
256-frame callbacks. No gain, pitch, phase or time fitting is applied. The 251
patches without Wave PWM produce byte-identical native WAV files to version 4.

| Metric | Version 4 | Version 5 |
| --- | ---: | ---: |
| All-patch median spectral RMSE | 23.2305 dB | 23.3397 dB |
| Wave PWM median spectral RMSE, five patches | 22.3261 dB | 40.8084 dB |
| All-patch median envelope RMSE | 0.06821 | 0.06765 |
| Native clipped presets | 11 | 10 |
| PCM-identical reference fixtures | 0 | 0 |

| Wave PWM patch | Previous spectral RMSE | Current spectral RMSE |
| --- | ---: | ---: |
| Rollin' BC | 19.3051 dB | 12.3514 dB |
| FibocadeBC | 21.4831 dB | 19.4750 dB |
| Heligo | 22.3261 dB | 40.8084 dB |
| SimmFill @ | 100.0788 dB | 103.3409 dB |
| E-GUIT. FZ | 81.3611 dB | 82.1515 dB |

The strict audit finds 220 different fixtures, 36 inconclusive because of
silence or clipping and no render failures. Large errors and inconclusive
fixtures must not be interpreted as sound matches. These results establish the
need to finish the remaining adapters before promoting the path by default.

[Serial CPU measurements](ti2-native-oscillators-v5-cpu.json) use eight held notes,
one second of sounding warmup, five three-second trials, 48 kHz and 256-frame
blocks. Setup, resource loading, warmup and file I/O are excluded.

| Patch | Native median, one-core % | Ostirus TI2 median, one-core % |
| --- | ---: | ---: |
| Rollin' BC | 7.69 | 32.49 |
| FibocadeBC | 10.13 | 36.11 |
| Heligo | 9.37 | 35.42 |

Sound remains unequal. These lower measured CPU values establish neither a
matched-sound performance advantage nor formal statistical significance.
MPC hardware and plugin GUI/host overhead are outside the measurement.

## Reproduction and remaining work

Build `ti2-wavetable-pwm-check` in the isolated interpreter reference build:

```sh
ti2-wavetable-pwm-check PRIVATE_OSCILLATORS.tables SNAPSHOT_PREFIX \
  SNAPSHOT_PREFIX-pwm.tsv SNAPSHOT_PREFIX-pwm-output.tsv
```

`ti2-oscillator-trace` writes both new capture files for applicable patches.
Use `render-sequence` or `benchmark` with `--ti2-waves PRIVATE.t2w` and
`--ti2-oscillators PRIVATE.tables` to enable native resources. Version-4
oscillator resources suffice; no additional firmware tables are distributed.

Classic coupled saw/pulse and anti-alias generators, grain/formant modes 4–7,
Wave PWM width envelope/LFO/velocity routing, source gains/mixing, global RNG
ordering, oscillator-3 coupling and full voice/effect timing still require work.
The working-pitch frontend and generic hard-sync adapter also remain approximate.
