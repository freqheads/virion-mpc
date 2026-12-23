# Virion CPU efficiency: 100-agent follow-up

The selected source reduces repeated setup and unused modulation work while
preserving tested sound. On three metadata-selected EDM presets at Unison 8,
median trial-average callback time falls 1.84–2.82%. Mean first-ready callback thread
CPU falls 77.11–79.99% across seven separate observed recipes. Playback gains are
mixed; long callbacks remain and some workloads regress.

Code: `0a9dbfd`, relative to published baseline `db2c664` on
`codex/virion-cpu-spikes-100`. The baseline already includes the previous
performance campaign; those gains are not counted again. All 100 actual
investigator identities and 200 primary report/result hashes were verified;
the coordinator, plans, repeated renders and amendments are excluded.

## Changes and sound checks

The implementation retains pure Unison/source-pitch preparations, skips unchanged
envelope/effect setup and coefficient payload copies, persists admitted stationary
controls with stack-local render reads, and avoids redundant clearing of untouched
zero effect rings. All scalar resets and analog noise injections remain.
Cutoff 1, cutoff 2 and pan matrix routes now run only when their existing consumer runs;
pitch stays audio-rate for the coupled Classic guard. Per-destination addition
order, total-route admission guards and all LFO/envelope/RNG/voice clocks remain.
The global matrix reference/result cache was removed after measured regressions.

Exact raw output passes for 256 EDM presets × 2 profiles plus 108 authored cases
under compiler-default and contraction-OFF policies. The 54 source and 103 route
timelines retain exact PCM/projected state; affected ASan/UBSan checks pass.
An additional 64 actual-resource timelines cover nonzero routing masks,
held-note transitions, valid idle resource rebinds and SectionGain toggles.
Allocation assertions cover the declared render/setPatch/mask windows;
resource setters are outside those allocation windows. These are bounded
same-platform checks, not universal state equality or a TI2 parity claim.

The actual compiled plugin passes 53 baseline comparisons and 8 incremental
comparisons with exact stereo float32 PCM, plus 45 observer transparency checks.
Native, ARM32 and ARM64 builds pass; the SDK host reports 19/19 with zero warnings.
All 5,124 parameter definitions, 455 native fields/400 editable fields, and 13
Content files are unchanged. Generated PNG encoding differences were restored
only after mode, pixels, dimensions and metadata matched exactly. No quality,
polyphony, Unison, retirement or tail pruning was introduced. No approximation was
needed for the retained changes.

## Measurements

There are 366 serial uninstrumented trials: 53 recipes versus db2 and 8 incremental
recipes versus 1731, each with three alternating AB/BA pairs. The SDK times full
`processReplacing` callbacks. It renders and qualifies final partial callbacks
but excludes them from its existing timing aggregate. Each main recipe lasts
2 seconds after 0.25 seconds warmup. Reported percentages are callback wall time
divided by audio budget, not measured thread CPU. Setup/setters/MIDI packing
outside that callback are outside the timer; staged work consumed inside it is
included. No trials or outliers were removed.

Mean trial-average time improves in 42/53 final recipes; median trial-average
time improves in 41/53. Both are summaries across three trial averages, not
callback-duration medians or p99. Small differences have limited evidence from
three pairs; counts are not an overall weighted CPU reduction.

Factory selection preceded timing: top three presets by eligible control-route
count, then active count and canonical ID, plus the first zero-eligible nonempty-route
control. Exact SDK index/name readback identifies each preset. Only the Unison count
is overridden to 1 or 8; host tempo is 120 BPM. 195/256 presets have eligible routes, but
that census does not prove a speedup for all 195 or constitute a 256-preset CPU
benchmark. Changes are relative to baseline; negative changes mean less callback time.

| Factory preset | Unison | Mean change | Median trial-average change |
| --- | ---: | ---: | ---: |
| Arpeggiator / Squashy | 1 | -6.58% | -6.68% |
| Arpeggiator / Squashy | 8 | -1.83% | -1.84% |
| Bass / Beatbox KS | 1 | -3.60% | -4.01% |
| Bass / Beatbox KS | 8 | -2.49% | -2.82% |
| Bass / RotationKS | 1 | -8.85% | -8.90% |
| Bass / RotationKS | 8 | -2.17% | -2.18% |
| Lead / HappyLd BB | 1 | -0.77% | -1.44% |
| Lead / HappyLd BB | 8 | +0.34% | +0.37% |

The six eligible factory conditions also improve incrementally versus 1731. The
zero-eligible control regresses 2.21% mean/3.01% median at Unison 1 in that separate
incremental pass; its Unison 8 result is approximately flat. Nested private
projects inherit the current Git label: the 1731 baseline is identified by
Engine hash `16b884b2…` and native binary `3bace883…`, not that label alone.

Every final recipe with a positive mean or median change is retained here;
full precision, per-variant ranges and every trial are in the JSON sidecar.

| Recipe | Mean change | Median trial-average change |
| --- | ---: | ---: |
| `held-n1-u1-b32-r44100` | +0.867% | -0.521% |
| `held-n1-u8-b32-r44100` | +0.644% | -0.086% |
| `held-n8-u8-b32-r44100` | +1.016% | +0.231% |
| `held-n16-u1-b32-r44100` | -0.662% | +0.002% |
| `held-n8-u1-b128-r44100` | +0.566% | -0.755% |
| `held-n16-u1-b128-r44100` | +0.153% | +0.647% |
| `held-n16-u8-b32-r48000` | +0.696% | +0.495% |
| `held-n1-u1-b128-r48000` | +3.903% | +2.349% |
| `held-n8-u8-b128-r48000` | -1.928% | +0.002% |
| `burst-n16-u8-b32-r44100` | +2.321% | +1.906% |
| `moving-mix-n16-u8-b32-r44100` | +0.371% | +0.119% |
| `noisearpqr-n1-preset` | -0.169% | +0.138% |
| `simple-grain-n8-u8` | +0.247% | +0.101% |
| `complex-grain-n8-u8` | -0.886% | +0.578% |
| `factory-15-n8-u8` | +0.343% | +0.371% |

## Spikes and limits

Uninstrumented trials with a callback above 100% budget increase from 3/159 to 6/159;
the largest observed maximum falls 997.73%→466.46%. These are finite trial
maxima, not WCET bounds. The SDK aggregate does not identify their event/cause.

| Variant | Recipe | Trial | Maximum callback budget |
| --- | --- | ---: | ---: |
| baseline | `held-n16-u8-b32-r44100` | 2 | 997.73% |
| baseline | `held-n16-u8-b128-r44100` | 1 | 119.14% |
| candidate | `held-n8-u8-b32-r48000` | 2 | 104.09% |
| candidate | `held-n16-u8-b32-r48000` | 0 | 246.92% |
| candidate | `held-n16-u8-b32-r48000` | 2 | 103.58% |
| candidate | `burst-n16-u8-b32-r44100` | 0 | 101.92% |
| candidate | `burst-n16-u8-b32-r44100` | 2 | 466.46% |
| baseline | `classic-n8-u8` | 0 | 168.52% |
| candidate | `hypersaw-n8-u8` | 2 | 132.21% |

The 42 separately observed captures retain every full/partial main callback and
warmup independently. Mean first-ready thread CPU improves 77.11–79.99%. Main thread
CPU improves in 5/7 selected recipes; the observed live-Unison mean regresses
10.647%; its median of capture means also regresses 1.58%.
One candidate capture reaches 18.254% audio budget versus roughly
13.7–14.2% in the others. Its uninstrumented recipe improves, so the conflicting
observations remain explicit. Observed main wall overruns are 2→6, with zero
thread-CPU budget overruns in either variant. No cause is established.

The exported AudioScope ends before enqueue; drain is outside the SDK timer.
Four clock reads and the differing observer boundaries are retained without
subtraction. Empty-scope calibration is not a full-trampoline overhead estimate.
Observed and uninstrumented populations are not pooled. No induced load or
descheduling control supports attributing a stall to the OS or DSP.

The initial 745 combined candidate was rejected after 44/45 mean and 43/45 median
trial-average regressions. Seven diagnostic ablations retained 378 trials; 1731
then improved 35/45 means and 32/45 medians. Those stages, failures and all raw
receipts remain separate from the final results. Compiler-wrapper argv and
verbose text are retained, with no claim of complete token-exact compiler,
linker, sysroot or contraction observation.

One early diagnostic readiness file was modified after capture. The changed
original, a labelled reconstruction matching the captured hash, and the correction
are retained. The final window uses fresh readiness receipts and separate resume
notes; none of its acknowledgments was rewritten.

This is a desktop macOS arm64 SDK result, including the declared rate paths,
without GUI demand or MPC execution. Overload/spike reduction is unfinished.
No device installation or release package was made. Firmware, tables, audio and
private captures remain ignored. Scalar results, trial records, source/resource
hashes and the actual 100-agent ledger are in
[the JSON report](virion-cpu-spikes-100.json).
