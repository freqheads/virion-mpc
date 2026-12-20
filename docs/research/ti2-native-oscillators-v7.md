# Native TI2 controller, phase and wavetable-readiness corrections

This follow-up integrates six corrections from **100 new independent experiment
agents** into Virion's native core. Controlled advanced-oscillator probes now match
much more closely. **The full EDM bank still fails sound matching and its median
spectral error regresses.** These features remain experimental.

The [numeric report](ti2-native-oscillators-v7.json) contains source/resource/binary
hashes, all 256 patch measurements and all 96 final authored replays plus 13
advanced-modulator supplements. The [100-agent record](ti2-native-oscillators-v7-campaign.md)
and [machine-readable campaign](ti2-native-oscillators-v7-campaign.json) list actual
worker IDs, hypotheses, outcomes, result hashes and limitations. Workers ran in
batches of two; follow-ups and shared baselines are not additional agents.
Four investigations inspect firmware/live nodes; 96 render fresh reference audio.
The workers use frozen v6, while final-candidate replays are separately identified.

## Corrections connected to native audio

* **Velocity depth:** the recovered nonlinear amplitude-velocity lookup replaces
  the linear approximation when version-3 envelope data is installed. It retains
  the raw source-188 control and caches gain per voice. The MIDI velocity expansion,
  lookup interpolation, accumulator-to-word transfer and adjacent lookup guard
  are preserved, including the tiny negative inverse-depth endpoint at velocity
  127. Velocity zero remains MIDI note-off.
* **Global high-pass:** the active firmware stereo kernel now processes the native
  bus using original coefficient data, Q22 products, convergent rounding and
  signed 24-bit limiting. Its two histories persist between notes. Its exact
  position among all firmware effects and normalization is still unproved; the
  native adapter inserts it before the approximate effect chain after native gain.
* **Oscillator-2 initialization:** the v6 “classic versus advanced” classification
  was wrong. X:`$566B7` belongs to oscillator 1 and X:`$566BE` to oscillator 2,
  including when both are advanced. Oscillator 2 now receives its encoded raw
  initial phase. The [historical report](ti2-native-oscillators-v6.md) has an erratum;
  old captures and measurements remain unchanged.
* **Shared wavetable readiness:** a cold identity initially selects a dimension-zero
  table. Native phase/control state advances through that observed vector while
  table reads return zero. Readiness is shared across oscillators/voices by ID,
  retained across notes and restored immediately when returning to a warm ID.
  A previously unseen held-note identity receives its own cold vector. The literal
  simple-grain fill is retained. Full cache eviction and scheduling are unproved.
* **Classic audible source gains:** the existing recovered spectral/saw gain kernel
  now drives audible mixing relative to the sine-volume adapter. Independent
  basis probes confirm the old saw polarity and saw/pulse gain mismatch. The raw
  classic FM path remains separate and still needs its coupled renderer recovered.
* **Classic pulse controls:** the original seven-bit normalization narrows duty in
  the positive controller direction. The full near-zero range and additive,
  overlapping BLEP corrections are enabled for new TI2 imports; pulses are no
  longer widened to one phase step. LFO pulse-depth direction follows the working
  controller, but native LFO timing and the remaining modulation scales are approximate.

Native playback executes C++ kernels, without firmware execution or an emulator.
No fitted audio delay was added. The earlier advanced-source magnitude calibration
of `2*sqrt(2)` remains empirical and unchanged. Callback allocation checks pass.
Original firmware, decoded tables, snapshots and audio remain private/ignored.

## Component and authored-audio evidence

The production velocity helper matches **16,256 active velocity/depth combinations**
against the original setter and kernel, plus 12 actual live MIDI cases. The high-pass
helper matches **223,878 samples in 8,192 blocks**, including eight rounding ties and
15,644 saturated outputs, plus 512 live samples. Phase verification rechecks
5,504,736 samples and 32,768 persistent transitions; an active frequency-FM capture
adds 1,152 exact live samples. Repeated random seeds are not counted twice.

The clean native/comparison suites and ASan/UBSan pass. Original-resource sweeps
exercise the new flags, 3,600 grain/formant cases and all 16,384 velocity inputs
(including note-off). Tests cover shared readiness, held identity changes,
callback partitioning, phase advancement during cold reads, narrow pulse endpoints,
metadata compatibility and zero callback allocations.

Fourteen active velocity probes reduce paired response errors of about -5.994 /
+3.080 dB to at most **0.000106 dB**.
Sixteen grain/formant center probes reduce errors reaching 4.073 dB to at most
**0.000546 dB** without mean subtraction.

Thirteen supplemental probes use an already validated advanced wavetable as the
FM modulator to isolate carrier processing. After the phase/readiness fixes,
frequency and phase FM reach a minimum steady correlation of
**0.9999999989** and maximum spectral RMSE
**0.05756 dB** in the explicitly reported-latency diagnostic.
These supplements do not replace the original classic-modulator failures.

Raw zero-offset full/steady measurements remain in the report. Secondary steady
comparisons use the unchanged Ostirus TI2 API's reported **255-frame MIDI-to-output
latency**, never a fitted shift. They use fixed initialization, detune zero and
limited authored controls at 48 kHz. Correlation is insensitive to scalar gain;
the retained roughly 0.05 dB advanced-level difference remains visible in SNR and
level metrics. These are restricted close matches, not every wavetable/note/patch.

A separate 128-setting pulse-width sweep validates the relative fundamental
control curve: maximum native/reference normalized peak difference is
**0.00000830**. Each engine's frequency is estimated
only to measure amplitude and each curve is normalized to its own raw-0 endpoint;
no waveform or parity audio is retuned, aligned or rescaled. This diagnostic
establishes the control response, not the complete classic pulse generator.

## Full EDM-bank comparison

Both versions use the same 256 source patches, six-second chord/release fixture,
48 kHz, 256-frame callbacks and unchanged calibrated Ostirus TI2 JIT reference.
These primary measurements have no offset or normalization.

| Metric | Previous v6 | Current v7 |
| --- | ---: | ---: |
| Median spectral RMSE | 20.4290 dB | 21.4387 dB |
| Median envelope RMSE | 0.06691 | 0.06741 |
| Median native level delta | -6.7071 dB | -8.2090 dB |
| Final-output clipped presets | 15 | 6 |
| PCM-identical reference fixtures | 0 | 0 |

Spectral error improves for **102 patches**. The strict audit finds
224 different fixtures, 32 inconclusive from silence/clipping and no render
failures. It intentionally exits with a parity failure. Fewer final-output clipped
patches do not establish absence of internal clipping: the new bus kernel has
word limiting and its gain/effects placement remains under validation.

Recovered controller/source laws were retained in the experimental path because
of direct component and controlled audio evidence. The aggregate regression is
not accepted as full-patch improvement or a nearly-identical-bank result.

[Serial CPU measurements](ti2-native-oscillators-v7-cpu.json) use eight held input
notes, one second of sounding warmup and five three-second trials, at 48 kHz /
256 frames. Setup, resources, warmup and file I/O are excluded.

| Patch | Native median, one-core % | Ostirus TI2 median, one-core % | Observed ratio |
| --- | ---: | ---: | ---: |
| Rollin' BC | 8.00 | 31.28 | 3.91× |
| Heligo | 9.72 | 34.88 | 3.59× |
| Membrane | 4.84 | 32.13 | 6.64× |

Sound remains unequal; arpeggios and voice activity can also differ despite the
same input workload. These measurements establish neither a matched-sound CPU
advantage nor formal statistical significance. Plugin GUI/host overhead and MPC
hardware are outside the measurement.

## Use and remaining work

Reimport source SysEx to enable the new control flags. Install private version-3
envelope data and version-7 oscillator data, with original wave frames, using the
existing renderer/benchmark options:

```sh
--ti2-envelopes PRIVATE_ENVELOPES_V3.tables \
--ti2-waves PRIVATE_WAVES.t2w --ti2-oscillators PRIVATE_OSCILLATORS_V7.tables
```

`research/extract_envelope_tables.py` reads the private loader words;
`research/extract_oscillator_tables.py --x-snapshot MATCHING_X.bin` reads matching
48 kHz runtime snapshots. No original data is bundled. Older resource versions
remain readable; the new velocity/HP stages require their new data. Older presets
retain their gain, width and startup policies when new flags are absent. The
oscillator-2 initialization correction also applies to existing native-phase presets.

Reference targets `ti2-amplitude-velocity-check`, `ti2-output-highpass-check` and
`ti2-wavetable-phase-check` reproduce the component checks. The numeric report
pins their binaries, sources, resources and logs.

Classic coupled bandlimiting/downsampling and its raw FM buffers remain unfinished.
High-note aliases, initialization-dependent working pitch, analog drift, global
RNG warm state/order, HyperSaw coherent phase/beating, modulation, voice scheduling
and effects still differ. The new initialization probes demonstrate that equal
first-slot phase fields do not imply equal working pitch. No seed or tuning offset
was fitted around those failures. Interpreter diagnostics remain explicit; this
is comparison against calibrated Ostirus, not a hardware recording.

Validation covers the core renderer/benchmark. The MPC host adapter does not yet
load the original resources, and rebuilt MPC packaging/hardware are not validated.
