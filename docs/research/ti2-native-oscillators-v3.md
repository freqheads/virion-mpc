# Original classic waves and dynamic HyperSaw in native playback

See the [version-4 follow-up](ti2-native-oscillators-v4.md) for native wavetable phase/FM and connected HyperSaw cross-sync controls.

Virion now loads all 64 original classic spectral waves and runs the recovered
HyperSaw event, note-on, density and submix arithmetic in its native audio path.
Together with the previous 100-table wavetable implementation, all 256 EDM
presets render using original TI2 lookup resources without either sampled WAV
library. No emulator or firmware interpreter runs in native rendering.

**Complete oscillator and EDM sound matching remains unfinished.** Original
classic spectral lookup is implemented, but the coupled saw/pulse, morph, FM,
sync and mixer/control paths still have portable adapters. The HyperSaw event
kernel supports synchronized periods, while the audible adapter does not yet
connect CrossOscSyncFreq/envelope routing to those periods. Full-bank sound
parity fails and the aggregate spectral metric remains worse than the earlier
native engine. These paths remain opt-in.

## New firmware checks

The unchanged Downloads TI2 firmware is SHA-256
`8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.
[Machine-readable evidence](ti2-native-oscillators-v3.json) records firmware
provenance, source-patch hashes, binary hashes, event/reference hashes, resource
hashes and every full-bank measurement.

| Component | Original instruction path | Exact comparisons |
| --- | --- | ---: |
| Classic wave identity → descriptor | `$4FD07–$4FD20` | All 64 identities |
| Classic phase → address → interpolation | `$4BE–$4D6` | 262,144 samples across all 64 waves |
| HyperSaw changing periods, alternate impulses and synchronization | `$1706–$177B` | 16,384 buffers and persistent states |
| HyperSaw note-on phase and initial buffer correction | `$177C–$179E` | 8,192 initializations and first buffers |
| HyperSaw equal-power paired amplitudes | `$17C0–$17D8` | 8,192 control cases |
| Pitch-dependent density ceiling | `$59405–$59415` | 32,768 cases |
| Density slew and persistent control state | `$59425–$5943D` | 32,768 transitions |

The previous 4,096 density distributions, 4,096 fixed-period impulse buffers,
4,096 prepare/integrate/tail blocks, and 819,200 wavetable samples plus 12,800
selector blocks also pass. These are controlled instruction-level comparisons,
not full hardware or arbitrary-DSP-status equivalence. Live classic tracing did
not reach those sample entries on either inspected DSP, so classic validation
is isolated-instruction only. The reference interpreter emits initialization
diagnostics; the unchanged calibrated Ostirus JIT supplies full audio fixtures.

The classic bank contains 21,308 decoded sample words. Its descriptors contain
fractional centers and phase scales, including non-power-of-two cycles. The
native implementation preserves those descriptors, the original phase-address
arithmetic and interpolation rather than reconstructing cycles or using the
sampled-wave pack. Original sine and classic spectral resources now drive the
audible native oscillator. The existing classic morph adapter still combines
that spectral output with portable saw/pulse generators.

HyperSaw now uses the actual period-change quotient quantization and rounding,
alternate-impulse signs, conditional synchronization resets, phase sequence
recurrence, initial integrator correction, pitch-dependent density ceiling,
density slew, paired amplitude curves and submix lookup. Zero-gain nodes retain
their event state. The previous evenly distributed phase initialization and
simple period rescaling are removed. The oscillator-1 sub stream is generated
inside HyperSaw; the portable external sub contribution is suppressed for that
resource path.

The local native phase sequence has a deterministic seed. The firmware's global
seed, shared call order and note scheduling are unverified. Upstream pitch/FM,
CrossOscSyncFreq and envelope routing, oscillator balance, ring/noise mixing,
linked filter routing and effects remain unfinished.

## Full EDM-bank comparison

Both native variants and Ostirus use the same patches, MIDI chord/release event
fixture, 48 kHz rate, 256-frame blocks and six-second duration. There is no gain,
phase, pitch or timing fitting. Groups overlap when a patch uses multiple modes.

| Metric | Before oscillator recovery | Previous opt-in kernels | Current version 3 |
| --- | ---: | ---: | ---: |
| All-patch median spectral RMSE | 22.3871 dB | 23.2729 dB | 23.3397 dB |
| All-patch median envelope RMSE | 0.06866 | 0.06798 | 0.06765 |
| HyperSaw-group median spectral RMSE | 23.3262 dB | 28.1713 dB | 27.7994 dB |
| Native clipped presets | 13 | 11 | 11 |
| PCM-identical reference fixtures | 0 | 0 | 0 |

Relative to the previous experimental build, 166 presets change and 88 improve
in spectral error. The strict final audit finds 219 different fixtures, 37
inconclusive because of silence or clipping, and zero render failures. These
measurements do not establish sound equality. The baseline before oscillator
recovery remains better in aggregate, so this work does not enable the new
paths by default or mark presets validated.

[Fresh CPU measurements](ti2-native-oscillators-v3-cpu.json) use eight held notes,
48 kHz, 256-frame blocks, one second of sounding warmup and five serial trials
of three seconds per patch. Setup and resource loading are excluded.

| EDM patch | Native median, one-core % | Ostirus TI2 median, one-core % |
| --- | ---: | ---: |
| bank01-patch000 | 4.50 | 36.72 |
| bank01-patch016 | 7.35 | 35.46 |
| bank01-patch030 | 9.65 | 34.10 |

Sound remains unequal. These measurements establish lower CPU for these tested
workloads, not a matched-sound advantage or formal statistical significance.
Reference GUI/host overhead and MPC hardware are outside the measurement.

## Local use and validation

Version-3 oscillator resources add paired amplitude/submix curves and the
original classic wave bank. Versions 1 and 2 remain readable. Resource loading
copies data during setup and rejects active-note replacement or removal of
classic data required by the current patch. The combined oscillator adapter
currently requires 48 kHz. Firmware, decoded samples and generated resources
remain private and ignored.

```sh
python3 research/extract_oscillator_tables.py TRACE-y.bin private/ti2-oscillators-v3.tables
python3 research/extract_hypersaw_controls.py COMMAND.words private/hyper-controls.words

# In the isolated interpreter reference build:
ti2-classic-wave-check private/ti2-oscillators-v3.tables CLASSIC_SNAPSHOT_PREFIX
ti2-hypersaw-kernel-check private/ti2-oscillators-v3.tables HYPER_SNAPSHOT_PREFIX private/hyper-controls.words
```

The firmware anchors and classic sample quantization are checked before export.
No original table or executable firmware payload is embedded in the sources.

Both `render-sequence` and `benchmark` accept
`--ti2-waves PRIVATE.t2w --ti2-oscillators PRIVATE.tables`. The sampled wavetable
and classic library positions can be `-` when the original resources satisfy
the patch. The full-bank script hashes these resources and records their use.

All native and comparison regression suites pass. The new integration test
covers audible output, callback-size independence, zero render allocations,
resource ownership and atomic resource removal. ASan/UBSan pass with 2,700 real
wavetable cases, 192 real classic cases and 45 HyperSaw cases. The remaining
priority is the coupled oscillator mixer/control path, followed by a fresh
full-bank audit; exact component counts are not a substitute for that audit.
