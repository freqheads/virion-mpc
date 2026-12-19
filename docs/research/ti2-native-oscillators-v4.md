# Native wavetable phase/FM and HyperSaw cross-sync

Virion now runs the recovered wavetable phase generator, frequency FM, phase
modulation and fixed/random phase initialization in native playback. HyperSaw
CrossOscSyncFreq now drives the recovered pitch curve, two event periods,
density limit and DC/integrator controls. These replace missing or portable
control paths when the original TI2 resources are installed.

**Exact oscillator and full-patch matching remain unfinished.** The original
classic saw/pulse generators, source phase/attenuation, modulation routing and
voice/event timing still have portable adapters. Wave PWM, grain and formant
modes remain earlier native saw fallbacks. The new processing remains opt-in;
no emulator or executable firmware runs in native rendering.

## Verified arithmetic and connections

The [machine-readable evidence](ti2-native-oscillators-v4.json) records the
Downloads firmware provenance, source-patch/reference/event/resource hashes,
verification binaries and all 256 patch measurements. Firmware SHA-256:
`8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.

| Component | Firmware path | Exact checks |
| --- | --- | ---: |
| Wavetable phase, frequency FM and interpolated phase modulation | `$17DB–$185D` | 5,504,736 samples and 32,768 state transitions |
| Fixed note-on phase setter | `$566F1–$566F9` | All 128 values |
| FM working-word endpoint conversion | `$1BD–$1C0` | All 128 values |
| Classic spectral/saw FM-source gain pair | `$7C9–$7F1` | 16,384 pairs |
| Pitch wrapping and within-octave interpolation | `$17A0–$17BD` | 32,768 controls |
| Live phase/FM vectors | Captured actual phase input/output/state | 3,456 samples, 12 transitions |
| Wavetable master output → FM input | Exact captured buffer equality | Two 64-sample connections |

The phase tests cover vector sizes 16, 32, 64, 128, 256 and 512, signed working
inputs, 56-bit accumulation, wrapping phase words, final-vector ties-even
rounding, FM mode changes, amount interpolation and initialization state. Live
captures contain both 64- and 512-sample graph contexts. Those captures establish
the listed component equality; full scheduling/context alignment is unproved.
The native audible adapter currently uses 64-sample vectors.

The streaming implementation consumes one sample at a time without buffering
an extra audio vector, allocating memory or changing the tested arithmetic.
Pitch/selector setup latches at vector boundaries. Table-identity changes
invalidate cached sample addressing, including a held-note switch from the
large table 99 cache to the smaller table 0 cache.

The original sample selector/kernel, classic spectral bank, HyperSaw impulse,
initialization, density, gain and persistent-tail checks from the
[previous implementation](ti2-native-oscillators-v3.md) remain available.
Controlled instruction checks are not full hardware equivalence or arbitrary
DSP-status-mode proofs. The interpreter emits initialization diagnostics; the
unchanged calibrated Ostirus JIT remains the full audio reference.

## Native parameter routing

The importer now retains wavetable FM amount (27), FM mode (162) and oscillator
initial phase (163). Wavetable FM mode 0 selects frequency modulation and mode 1
selects phase modulation. The initializer follows the firmware's fixed-phase
encoding; zero uses the native oscillator phase recurrence.

The classic FM-source gain pair is recovered, including the quarter-level
source path used with advanced oscillators. The bridge still uses portable
classic primitives/phase/shape controls and neutral band attenuation. Direct
FM-source buffer wiring is captured for the tested wavetable master; the full
classic/HyperSaw source bridge is not proven equivalent.

HyperSaw cross-sync uses the original 13-point within-octave pitch curve,
rather than a fitted frequency law. A raw value of 32 adds one octave and 64
two octaves in the checked neutral controls; fractional values retain the
original curve. The corrected pitch feeds the event oscillator while the
fundamental pitch supplies its reset period. Density limiting and DC/integrator
setup use the corrected pitch, matching the inspected graph. Oscillator 2's
CrossOscSyncFreq parameter is retained in native presets. Envelope/LFO/velocity
modulation of these depths and pitches remains incomplete.

The version-4 resource adds the pitch curve. Older resource versions remain
readable; a native HyperSaw patch requiring nonzero cross-sync rejects a
resource without that curve instead of silently omitting the control. Older
native presets without the new fields retain their previous processing.
Reimport the original TI2 banks to populate the newly retained controls.

## Full EDM comparison

All 256 presets render with the original TI2 resources and no sampled WAV
libraries. Both variants use the same source patches and six-second MIDI
chord/release fixture at 48 kHz, with 256-frame host blocks. No gain, pitch,
phase or time fitting is applied. Groups overlap.

| Metric | Previous version 3 | Current version 4 |
| --- | ---: | ---: |
| All-patch median spectral RMSE | 23.3397 dB | 23.2305 dB |
| Wavetable-group median spectral RMSE, 33 patches | 28.5496 dB | 21.5622 dB |
| HyperSaw-group median spectral RMSE, 42 patches | 27.7994 dB | 26.6624 dB |
| All-patch median envelope RMSE | 0.06765 | 0.06821 |
| Native clipped presets | 11 | 11 |
| PCM-identical reference fixtures | 0 | 0 |

Thirty-eight patches change; 20 improve in spectral error. The strict audit
finds 219 different fixtures, 37 inconclusive because of silence or clipping,
and no render failures. The pre-oscillator native baseline remains better in
aggregate spectral error (22.3871 dB), despite the current wavetable-group
improvement. This is progress in specific paths, not complete sound equality.

[Fresh serial CPU trials](ti2-native-oscillators-v4-cpu.json) use eight held
notes, 48 kHz, 256-frame blocks, a one-second sounding warmup and five trials of
three measured seconds. Loading, setup and file I/O are excluded.

| EDM patch | Native median, one-core % | Ostirus TI2 median, one-core % |
| --- | ---: | ---: |
| bank01-patch000 | 4.82 | 35.94 |
| bank01-patch016 | 6.27 | 34.31 |
| bank01-patch030 | 9.95 | 33.32 |

These are lower CPU measurements for unequal-sound workloads. Matched-sound CPU
advantage and formal statistical significance remain unestablished. MPC
hardware and reference GUI/host overhead are outside this measurement.

## Reproduction and checks

```sh
python3 research/extract_oscillator_tables.py TRACE-y.bin private/ti2-oscillators-v4.tables

# In the isolated interpreter reference build:
ti2-wavetable-phase-check SNAPSHOT_PREFIX [LIVE-phase.tsv]
ti2-oscillator-source-gain-check CLASSIC_SNAPSHOT_PREFIX
ti2-hypersaw-kernel-check private/ti2-oscillators-v4.tables HYPER_SNAPSHOT_PREFIX private/hyper-controls.words
python3 research/verify_oscillator_source_capture.py CAPTURE_PREFIX
```

`ti2-oscillator-trace` now saves phase-generator inputs, outputs, frame sizes
and persistent states to `PREFIX-phase.tsv`. The optional live phase checker
compares those rows directly, including the saved phase recurrence state.
The source-connection checker requires nonzero, exactly equal source buffers
and applies no scale or offset fitting.

Use `--ti2-waves PRIVATE.t2w --ti2-oscillators PRIVATE.tables` with
`render-sequence` or `benchmark`. The complete native oscillator resource
adapter currently requires 48 kHz. Source firmware, decoded samples, capture
payloads, generated resources and audio remain private and ignored.

Native and comparison regression suites pass. The integration test checks
frequency/phase FM audio, LFO-driven table positions, callback independence,
zero render allocations, preset/import round trips, fixed phase controls,
audible cross-sync and atomic incompatible-resource rejection. ASan/UBSan pass
with 2,700 original wavetable cases, 192 classic cases, 144 FM/phase cases,
135 HyperSaw/sync cases and a held-note table-identity change. Full patch and
oscillator parity remain pending for the remaining adapters listed above.
