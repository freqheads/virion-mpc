# Rejected unison pan preparation study

The candidate did not meet its predeclared performance gate. Static Unison8
saved **0.056% median process CPU**, below the required 2%. The working Engine
was restored byte-for-byte to the baseline. No runtime optimization from this
study is enabled or retained in the working implementation. The
[candidate patch](unison-pan-cache-rejected.patch) is retained for reproduction
and review, alongside the tests and benchmark adapter.

Objective: reduce repeated preparation of Virion's existing per-lane pan law
without changing sound, voice count, update cadence, defaults or latency.
Baseline: `e0e1f40265acdbc54b68ea750759ecac7f18894d`. The candidate memoizes
only pan coefficients, keyed by lane count, the separate pan/modulation/spread
double representations, recovered-pan mode, and both raw TI pan/spread controls.
Each voice retains its own pan values, oscillator phases and filter histories.
This is synth-specific control composition; shared runtime APIs stay unchanged.

Before timing, acceptance was declared as exact unfitted PCM for the authored
regression cohort, at least 2% median process CPU reduction for static Unison8,
and no greater than 3% median process CPU regression in any measured case.
These are local study gates, not real-time bounds or MPC qualification.

The timing protocol is five alternating AB/BA pairs for six authored sustained
patches: Unison1/8 crossed with static pan, key-dependent per-voice pan,
and moving LFO pan. The latter two expose cache misses. Use the existing native
`scripts/benchmark.cpp`, 48 kHz/block128, 16 held notes starting at MIDI48,
velocity100, one second of sounding warmup and ten measured audio seconds.
Shared filtering and adaptive polyphony are explicitly disabled in both builds;
the direct Engine uses scalar dispatch. No host, SRC, render worker, GUI,
private resources or device is measured. Raw CPU uses the legacy CLI's
`std::clock`; wall/process CPU and all pairs are retained separately. Build and
correctness checks finish before a freshly coordinated quiet timing window.

To reproduce the rejected candidate, use an isolated checkout at the baseline,
apply the retained patch, and install the unchanged consumer runtime pin.
`tests/unison_pan_probe.cpp --presets DIR` generates the six public diagnostic
presets. Compile the original `scripts/benchmark.cpp` against baseline and
candidate headers with identical Makefile production flags, including the
documented macOS libc++ include path when required. The only changed baseline
header is `include/virion/engine.hpp`; all other headers must remain identical.
Run `comparison/unison_pan_benchmark.py --reference-binary REF
--candidate-binary CAND --presets DIR --output REPORT` using experiment tools
with DSP Lab's `benchmark` module. Install
`comparison/requirements-unison-pan-benchmark.txt` in a separate tooling
environment; it freezes the shared summary API at published commit
`30535e9bf065c79213ab0614a0b22ad739a79b3b`. Build executables with the consumer's
unchanged runtime pin, not the tooling environment's newer headers.

Correctness is independent of timing. Run:

```sh
python tests/unison_pan.py --output docs/validation/unison-pan-exact.json
make all test
```

The exact-output cohort includes 96 cases at 44.1/48/96 kHz, Unison1/2/4/8,
static/velocity/LFO pan, shared-filter settings, pan extremes, independent raw
control edits, recovered-mode toggles, held lane-count edits, sustain/release,
panic/reset and variable block segmentation. Recovered pan requires oscillator
resources at 48 kHz; its fixture is authored algebra, not firmware data.
The oracle checks nonzero finite output and compares all stereo float bytes
against the baseline without alignment, fitted gain or normalization.

Initial probe setup failures were rejected before candidate comparison:
recovered-pan mode requires valid raw-pitch resources, and the first authored
table used the wrong center units. The corrected fixture passes `valid()` and
uses the existing resource admission contract. Temporary failed outputs are
removed by DSP Lab; they are not performance samples.

The full native `make all test` passed. Apple Clang and the SDK Zig compiler
each matched all 9,437,184 PCM bytes against the baseline under their own
same-platform recipe. ASan/UBSan passed the processing cohort. The existing
128-case paired-filter/no-allocation test exercised AArch64 NEON admission.
The real SDK host passed 19 checks with zero warnings/failures; Engine Thread
latency, stereo PCM, lifecycle and overflow recovery passed with both the
default fixture and the resource-backed fixture. Native, ARM32 and ARM64
libraries compiled and the SDK's all-target package validation passed.

Evidence: [Apple Clang oracle](../validation/unison-pan-exact.json),
[SDK Zig oracle](../validation/unison-pan-zig-exact.json), and
[build/test provenance](../validation/unison-pan-builds.json). The native
host's unpaced smoke test uses `VIRION_SYNC_HOST_TEST=1`; it is correctness
evidence, not a render-worker deadline measurement.

The complete Virion wrapper recipe is **not a passing result**: its six-minute
command limit expired after the native build/parameter dump and creation of
the adapter test executable. A separate full default-adapter invocation also
exceeded a 60-second limit. No assertion failure was captured, and no baseline
diagnosis of that timeout is asserted. The focused wrapper/host checks above
passed separately. The initial resource-missing preview was resolved using
the DSP thread's validated local cohort; those inputs and their hashes are
separate from the resource-free CPU experiment.

Completed build artifacts, test audio and copied resources were removed after
retaining scalar evidence. Regenerated artwork differences were restored;
original resources were verified unchanged. The timing executables and
generated fixtures are disposable; their hashes and all raw timing pairs are
retained in the scalar report.

The handoff's `virion-arm-gemm-benchmark.zip` and
`virion-oscillator-cache-benchmark.zip` were absent from Downloads and the
local project search. This is a new, bounded pan-preparation experiment; it
does not complete or reconstruct those unavailable studies. No MPC device
execution, target-device CPU claim, TI2 sound-equivalence claim, install or
restart is part of this result. The source baseline predates the concurrent
mono/legato/FX merge; integration with that newer main requires its own checks.

## Paired native CPU results

All three active threads supplied explicit quiet acknowledgments; START and
END were sent to each. A process audit found no compiler/render jobs before
START. Light source/text review and ordinary app services remained; the whole
machine is not claimed idle. The six cases completed in one batch with no
reruns, trimming or sample exclusions. The measured binaries match the hashes
in the build provenance. The separate report-tool pin supplied only shared
statistics; native binaries used the consumer's original runtime pin.

Positive percentages below mean CPU saved; negative values mean regression.
The range is the minimum/maximum of five paired reductions, not a confidence
interval. Every run retained 16 active notes and matched the counterpart's
legacy CLI checksum; the independent full-PCM oracle is stronger evidence.

| Lanes | Pan workload | Median CPU saved | Five-pair range |
| ---: | --- | ---: | ---: |
| 1 | Static | 0.565% | -0.686% to 2.130% |
| 1 | Per-note key modulation | -1.044% | -1.358% to -0.328% |
| 1 | LFO modulation | -0.225% | -31.644% to 0.244% |
| 8 | Static | 0.056% | -6.571% to 1.428% |
| 8 | Per-note key modulation | -0.066% | -0.412% to 4.745% |
| 8 | LFO modulation | -0.058% | -1.030% to 0.764% |

The static Unison8 gain gate failed; the no-greater-than-3% median regression
gate passed. The large adverse single pair is retained, with no scheduler or
hardware cause assigned. These results do not support shipping this cache or
claiming a general CPU improvement. Correct audio alone does not justify it.
The adapter exits with status 1 when its performance gate rejects a candidate;
the complete timing report is still written.

[Raw timing pairs and provenance](unison-pan-timing.json) retain all 60 runs,
CPU and wall summaries, preset/binary/source hashes, order, commands, compiler
and runtime identities. Archived candidate oracles identify the candidate's
headers, while build provenance also identifies the restored final Engine.
