# Fine-pitch components and the static comparison profile

The recovered OSC2 fine control is nonlinear. Its lower branch also consumes
an evolving state operand; replacing the whole control with a linear
0–100-cent interval loses both behaviors. Native component helpers now express
the recovered state arithmetic and the fine-pitch frontend separately. A new
instance-only `--ti2-fine-base 1` profile tests the recovered static component
with that evolving operand deliberately zero. It remains off by default.

This is progress on tuning, not a completed random-phase implementation.
The evolving fine operand, pitch-allocation variation and oscillator phase
history are distinct state paths. No captured state, guessed seed, fitted
frequency, gain correction or guessed clock is injected into the Engine.

## Components and verification

`ti2_classic_fine_state.hpp` supplies warm-state advancement and endpoint
derivative refresh from explicit signed inputs. It preserves the half-word
derivative fraction until the saturated word store. The endpoint calculation
negates the full accumulator before taking its stored word. The helper
matches 1,025 qualified original state advances and 26 endpoint records.
It supplies no initializer, service schedule or physical sample clock.

`ti2_raw_fine_pitch.hpp` computes the source-pitch frame from raw controls and
an explicitly supplied evolving quarter-state operand. In 12 qualified
classic conditions, all 12,420 source-pitch/attenuation records match the
original. Independent actual wavetable, PWM, HyperSaw, complex-grain and
formant observations establish the same frontend arithmetic in their bounded
fixtures. These do not prove every downstream generator or its timing.

`ti2_signal_words.hpp` expresses the original four-word signal-service data
recurrence and its separate cache-miss draw operation. Replaying 1,537 actual
service entries reproduces all 1,536 captured successor states. The last
entry has no captured successor and is not counted as a committed-state
match. This helper is not a CPU/status model, a seed or a scheduler. Neither
this recurrence nor the warm-state helpers run autonomously in the Engine.

The shared original-capture and metric mechanisms remain in DSP Lab. The
normal dependency stays pinned to published revision
`69c7bc282a66d4b912612fa9d1f7cc004d540882`. Optional functional-frequency
measurements retain their separate research-wheel provenance. Firmware,
tables, snapshots, captured words and reference audio remain private.

## Static component experiment

The instance API is `Engine::setTI2FineBase(bool)`. The CLI flag is
`--ti2-fine-base 0|1`; it requires classic-pitch and keytracking enabled, raw
48-kHz oscillator resources and inactive voices at configuration. Its render
guards require singleton unison, no coupled source/FM/sync, unedited native
detune and no dynamic pitch offsets. Ordinary classic additionally requires
saturated base and fine attenuation. The existing high-fine-only interface
retains its narrower coefficient gate when this new option is off.

For the lower branch this profile deliberately uses D=0, not an estimate of
the instantaneous original D. The original high-coefficient branch supplies
zero independently. The option changes no preset fields, parameter IDs,
resource formats or MPC defaults. It is not an exact or distributionally
equivalent drift model.

The bank experiment uses main `187aed7` and all 256 actual upgraded EDM
presets, each selected once through OSC1 and once through OSC2. Every retained
source setting and the corrected 116 neutral controls plus 54 source/shared
controls follow the existing executed original readbacks. OSC3/sub/noise/
ring/FM/sync and outgoing modulation/effects are disabled. LPF1 is low-pass,
cutoff 127 and resonance 0, with serial balance 0 and a flat amplitude gate.
Residual filter1/VCA/mixer/pan/master/output remain: this is a practical
near-bypass. The oscillator keytracking, classic-pitch and high-fine profiles
are enabled in both native trial arms; resident-wave remains off.

The same immutable corrected original captures are reused; this trial does
not claim 512 newly executed original renders. Geometry is 48kHz, 163,840
frames and block256, with the declared note69 events. Primary comparisons
use the complete raw output at offset0, without alignment, normalization or
fitted gain/pitch/phase/delay. The separate steady region remains
90112:122880. No sonic-equivalence threshold was invented.

| Full-render measurement | Main profile | Static fine component |
| --- | ---: | ---: |
| Median spectral magnitude RMSE |13.137892dB|10.423557dB|
| Native clipped conditions |0|0|
| Native exact-zero conditions |24|24|

The unchanged reference captures include57 conditions with clipped samples;
these remain in the complete raw measurements.

Of all 512 conditions, 155 improve and 12 regress on the raw spectral metric;
345 outputs are byte-identical. Every OSC1-selected output is unchanged. All
167 changes are OSC2 selections: 136 classic, 7 HyperSaw, 9 wavetable, 1 PWM,
5 complex-grain, 3 simple-formant and 6 complex-formant. No condition is
excluded for silence, clipping or regression. These counts are measurements,
not 500 matches or a complete-source fidelity verdict.
The [scalar report](ti2-fine-state-components.json) lists each full-render
spectral regression;
the [512-selection CSV](ti2-fine-state-components.csv) preserves each measured
condition and its native output hashes.

The separately declared steady window is more mixed:113 conditions improve,
54 regress,335 have equal metrics and10 have undefined spectral metrics.
Its median decreases from 28.662254 to 27.075395dB. These results remain
separate from the full-render counts and further limit any fidelity claim.

A separate 12-condition actual classic Saw trial at notes57/81 and
fine0/1/32/59/97/98 compares the fine-response interval to the original.
At fine 32, the old interval error of 22.36/23.13 cents becomes0.081/0.038
cents; at fine 59,38.82/40.92 cents becomes0.205/0.128 cents. These are
unfitted frequency-response measurements in the declared steady window,
not phase or drift equivalence. The already supported upper branch is
unchanged in this trial.

## Remaining lifecycle work

Qualified original traces distinguish intrinsic fine-state from oscillator
phase history. In a bounded released-note retrigger, the same physical voice
resumes its fine state after 494 sampled dormant callbacks. Separate phase
history probes show released notes reusing evolved history without new
cache-miss draws, while an overlapping note allocates a different physical
voice and draws new state. A MIDI-note change alone does not necessarily
redraw phase. These are observed cases, not a universal allocator model.

Actual wavetable and HyperSaw cases can closely match dominant component
frequency while differing in idle/retrigger waveform response. A dominant
grain/formant component is not automatically its fundamental. The remaining
work includes initializer provenance, source-to-output timing, reuse and
invalidation rules, and mode-specific phase/window behavior. A blanket reset,
one random draw per note or a guessed update tick is not supported by the
current evidence.

## Final integration checks

The final API/CLI build reproduces all 512 main-profile WAVs with fine-base
off, and all 512 private static-trial WAVs with it on. This establishes native
compatibility with those two frozen outputs, not equality with TI2 audio.
Native, CLI, comparison and source-packet suites pass. Actual-resource audio
tests cover classic, wavetable and grain paths, callback partitioning,
allocation-free rendering, profile prerequisites and active-voice lifecycle
guards. Actual-resource ASan/UBSan checks pass. This round does not claim an
MPC package, device installation or CPU benchmark.
