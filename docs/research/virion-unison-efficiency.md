# High-Unison processing efficiency

This change reduces repeated work in Virion's source, control and filter paths.
The baseline is `416294d`; the candidate combines source-cache commit `a9c215e`
(the narrow import of `2045af5`) with `876fc4a`. Voice count, Unison count,
phase, random-state advancement, note events and retirement rules are retained.
No parameter definitions, preset formats, resources or UI bindings change.

## Changes

- Reuse pure HyperSaw coefficients, decoded-wavetable lookup inputs and
  render-local Unison detune factors. Stateful source operations still execute
  in their original order.
- Evaluate only contributing Classic components, preserving sync calculations.
- Advance a muted sub oscillator's phase without evaluating its stateless
  waveform. Live unmuting resumes at the same phase.
- Reuse an exactly stationary smoother's **current** value, including its zero
  sign. A smoother can reach a floating-point fixed point just short of its
  target; the optimisation does not snap that value to the target. Strict
  `settledAt` admission for the fine-pitch runtime remains unchanged.
- Use unsigned word extraction with DSP Lab's existing sign extension for
  Q22/Q24 rounding. Saturation and ties-to-even are preserved.
- Skip an exactly identity second recovered filter section while updating all
  of its input, intermediate and output histories. Later coefficient and mode
  changes therefore retain their original initial conditions.

## Preservation checks

The engine comparisons use unchanged stereo samples, no alignment, no gain fit
and no normalization, against the frozen baseline with identical resources.

- All 256 EDM programs under both declared engine profiles: 33,562,628 bytes
  exact per floating-point policy.
- Existing 108 authored contexts: 10,622,016 bytes exact per policy.
- Additional 54 actual-resource timelines: six source families, Unison 1/4/8,
  and 1/8/16 held notes. Held edits, sub activation, bend, sync changes, releases,
  note stealing, panic and retrigger produce 7,949,016 exact bytes per policy.
  These timelines also pass ASan/UBSan, finite-output, active-note and zero
  processing-allocation checks.
- Production and contraction-OFF compiler policies are tested separately.
- Independent integer edge/random oracles, identity-stage history transitions
  and stationary-control regressions are included in `make test`.

The per-candidate private audit also covers more than one million integer
rounding inputs, 526,336 filter output/history transitions, 176 full-filter
contexts and explicit broken controls that detect lost histories or phase
advancement. These are correctness checks, not speed measurements.

## Compiled-plugin results

The fresh baseline and candidate SDK plugins produce identical float32 PCM,
fixed audio statistics and latency in all 42 workloads. The native, ARM32 and
ARM64 builds pass, as do native/CLI/comparison suites, actual-resource wrapper
checks, all 256 factory snapshot/audio checks and SDK host simulation (19
passed, zero warnings). All 5,031 parameter definitions, 455 native fields and
400 editable bindings are preserved.

The performance experiment runs on an ARM64 macOS desktop. It retains 252
serial invocations: three alternating AB/BA pairs for every workload, with no
retry or outlier exclusion. Each run includes 0.25 seconds of no-note warmup
outside the timer and two seconds of main audio. Values below compare medians
of the three per-run average callback times. Percent reductions are relative,
not percentage-point changes.

| Workload group | Reduction in average callback CPU |
| --- | ---: |
| All 32 authored general stress cases | 13.5–51.0% |
| Eight held-chord cases: 8/16 notes, Unison 8, 44.1/48 kHz, blocks 32/128 | 47.7–50.6% |
| Dual Classic, 8/16 notes, Unison 8 | 44.2–44.9% |
| Decoded wavetable, 8/16 notes, Unison 8 | 37.6–37.8% |
| Dual maximum-density HyperSaw, 8/16 notes, Unison 8 | 45.6–46.6% |
| Factory NoiseArpQR: original one-note / eight-note Unison-8 recipes | 19.7% / 20.7% |

The held-note Classic Unison 1→8 edit callback improves 45.0%; its subsequent
Unison-8 callbacks improve 44.9%. Every candidate run's average is below every
baseline run's average for the same workload. The source recipes use 48 kHz /
128-frame blocks. They are not an all-256 EDM CPU census; granular paths receive
preservation tests, without a separate granular SDK speed claim.

Median observed maximum callback time also improves in all 42 cases. Individual
maximums are mixed: three of the generic cases retain a larger candidate
outlier, and their max-metric means regress. The largest maximums, expressed as
a percentage of that callback's real-time budget, are:

| Generic workload | Baseline largest observed maximum | Candidate largest observed maximum |
| --- | ---: | ---: |
| 8 notes / Unison 8 / 48 kHz / block 32 | 54.94% | 6,343.89% |
| 1 note / Unison 1 / 48 kHz / block 128 | 1.93% | 3.25% |
| 8 notes / Unison 8 / 48 kHz / block 128 | 96.02% | 506.92% |

These wall-time outliers remain in the raw records and summaries. Their cause
is not established. The measurements support lower sustained processing cost
and lower typical peaks, **not elimination of stalls or overloads**.

The [scalar results](virion-unison-efficiency.json) retain each case's average
and maximum mean/median/min/max, live-edit metrics, binary/resource hashes and
receipt hashes. DSP Lab owns process execution, disposable audio, hashes and
reports; the unchanged MPC SDK renderer owns hosting and callback timing.

Desktop callback timing is not MPC hardware qualification. Observed maximum
callback duration is not a worst-case execution-time guarantee. No device
installation, restart or hardware CPU measurement is performed by this task.
Private resources, raw captures, binaries and detailed execution receipts stay
under the ignored `private/unison-efficiency/` directory.
