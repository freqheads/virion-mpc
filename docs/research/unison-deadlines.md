# Unison preparation and callback deadlines

This work compares topology-preserving preparation changes against
`666cc4b4417cb067a561d183c03ed96df6fa0fd0`. The objective is fewer missed
callback deadlines and missing output frames at the same admitted note count,
Unison, resource cohort, sound, worker count and latency policy. A lower average
CPU value alone does not establish that objective.

## Selected implementation

Classic shape, morph and spectral coordinates are prepared once per note and
sample for eligible Unison paths. Detuned lanes share these pure coordinates;
each lane retains its pitch, sample lookup, phase and component history.
Dedicated prepared Classic leaves avoid repeatedly dispatching through unrelated
wavetable, grain and HyperSaw branches. Five original unprepared helper bodies
and signatures remain unchanged for other paths. The existing portable Classic
specialization stays separate. OSC3 keeps its imported PW2 routing, with the
patch-only width-source choice hoisted to the render span.

This adds no approximation, parameter, note cap, gain law, admission rule,
worker setting or serialized state. Preparation is local to the current sample:
no persistent Engine, Voice or Oscillator storage is added. Source and note
modulation remain live; this does not share phase or audio between voices.

Two other exact candidates were measured separately and left out: a rounded
phase-step memo and a per-lane raw-pitch memo. Their sound gates passed, but
the target tests did not establish a reliable CPU benefit. Their patches,
failed hypotheses and measurements remain in the local research evidence.

## Sound and lifecycle checks

`tests/unison_deadlines_exact.py` composes DSP Lab's immutable-revision export,
compilation, byte comparison and disposable workspace APIs. The runtime remains
pinned to DSP Lab `f0ea53cee4b6d337cccb13ffe4402716fb00cd16`; timing tools are a
separate published install at `8ab2dd68f2c4a01ec5f209355d6c2ea31759b7ec`.

The all-bank recipe uses both original EDM MIDI banks and all actual required
resources. It renders each of the 256 presets at its authored Unison and at
2, 4 and 8 lanes, with a four-note chord, pitch/modulation changes, note-offs,
panic and retrigger. Native processing is 48 kHz, with 128/37/32-frame spans;
host 44.1 kHz requires the production native-output rate converter. Both default
contraction and `-ffp-contract=off` comparisons require exact, unfitted audio and
occupancy streams. Each reference/candidate stream has 23,920,640 bytes.

Authored fixtures additionally cover live lane edits, shape endpoints and
blends, spectral interpolation, modulation, FM/sync, release retirement,
callback partitioning and processing allocations. Final selected sources pass
both cohorts at `-O2` and `-O3`, each with default contraction and
`-ffp-contract=off`: 124,049,408 matching audio/state bytes per implementation.

Final ARM compile checks retain baseline Engine/Oscillator sizes: 710,832/8
bytes on ARM64 and 706,456/8 on ARM32. Reset and note-on frames are unchanged.
The largest emitted static frame remains 3,136 bytes in Arpeggiator rebuild;
no dynamic frames were reported. These are individual-function compile checks,
not whole-wrapper stack or device deadline proofs. ASan/UBSan passes the
96 synthetic and 48 actual-resource Classic cases.

## Deadline interpretation

The instrumented SDK adapter reuses the maintained real VST fixture and worker
implementation. DSP Lab supplies absolute callback pacing and separate callback
thread CPU/wall clocks. Retain callback zero, silent warmup, first-note admission,
late releases and every outlier. Keep scheduled finish misses, callback execution
overruns and worker missing-output counters separate. Process CPU includes worker
and visualization threads and is distinct from callback-thread CPU.

The primary geometry is configured maximum 128 with delivered blocks of 32;
configured 32/delivered 32 is a different continuity experiment. The qualification
fixture observes 256 frames of initial playback delay rather than assuming 128.
Adaptive admission is off for fixed-residency stress. Shared-filter and native
NEON policies, actual resident notes/lanes and worker count must match.

Untimed lockstep sound qualification waits for the actual worker after each
callback; it is not a deadline result. Paced trials do not perform that wait.
The test-instrumented Mac SDK translation unit is not an unmodified shipping
dynamic plugin, MPC benchmark or universal real-time guarantee.

Final performance measurements and any retained limitations are recorded after
the frozen paired trials. No MPC installation or restart is part of this task.

## First combined screen

All 96 scheduled runs completed in the first 16-case screen. Median worker
render-time reductions across three alternating pairs were:

| Workload | Unison 1 | Unison 2 | Unison 4 | Unison 8 |
| --- | ---: | ---: | ---: | ---: |
| Authored Classic | -8.12% | 13.95% | 13.32% | 17.23% |
| Authored HyperSaw | -2.50% | -2.52% | 0.12% | -0.83% |
| BodyROX | -1.11% | 6.80% | 8.51% | 10.76% |
| NoiseArpQR | -1.47% | 1.82% | 1.36% | -0.11% |

Negative reductions are regressions. Whole-process CPU supports the larger
Classic and BodyROX gains, but also shows control regressions. This first
combined implementation therefore remains an investigated candidate rather
than a universal improvement.

Across the first screen, callback execution overruns were 8 versus 0, scheduled
finish misses 60 versus 4, and missing frames 192 versus 0. The missing-output
baseline run had a host scheduling stall of 5.48 ms before the first missing
callback, with zero active synthesis voices. These totals **do not establish**
that the DSP changes fixed an overloaded active-note callback. All raw cases,
including that failure and the slower controls, are retained locally.

The follow-up separates the three changes and tests a Classic-only prepared
leaf path that restores the original unprepared helper signatures. Its exact
audio gates remain separate from its performance result. The final selected
implementation and high-note-count results follow after those trials.

## Final primary screen

The selected Classic preparation/leaves implementation completed all 96
scheduled primary runs. Median worker render-time reductions were:

| Workload | Unison 1 | Unison 2 | Unison 4 | Unison 8 |
| --- | ---: | ---: | ---: | ---: |
| Authored Classic | -0.41% | 25.73% | 30.48% | 35.51% |
| Authored HyperSaw | -1.57% | -0.51% | -0.48% | 0.68% |
| BodyROX | -0.69% | 21.79% | 23.10% | 29.21% |
| NoiseArpQR | -1.58% | -1.52% | -2.54% | -0.52% |

Whole-process CPU reductions for Classic Unison 2/4/8 were 14.33/19.26/26.30%;
BodyROX reductions were 14.34/16.62/24.21%. Small control regressions remain
reported; this does not establish an improvement for every generator.

All requested worker processing completed, with no missing/stale/rejected/
dropped/expired output, rescues, worker over-period events or callback execution
overruns. Actual note/voice counts matched and every observed delay remained
256 frames. Main scheduled-finish misses were baseline 0 / selected 1. That
one host wake was already 0.363 ms beyond its deadline; processing took 3 us
wall / 2.667 us CPU and delivered all 32 frames with 4 notes/16 lanes.

Startup is retained separately: 47 first silent-warmup releases per binary
were already late in this instrumented host. Thus this result establishes
additional compute headroom and complete audio delivery in this cohort, not a
universal absence of late host callbacks or MPC deadline qualification.

## Final high-note and stability results

All 21 fixed stress cases completed three AB/BA pairs each, followed by three
pairs of the separately qualified 8-second BodyROX hold. Together with the
primary screen, this is 228 final captures, with no omitted or retried cases.
Stress batches retained consecutive frozen ordinals across independently
coordinated quiet windows. These are desktop ARM64 instrumented SDK results.

At 16 held notes and Unison 8 (128 synthesis lanes), median reductions were:

| Workload | Host rate / delivered block | Worker render time | Whole-process CPU |
| --- | --- | ---: | ---: |
| Authored Classic | 48 kHz / 32 | 38.32% | 35.37% |
| Authored Classic | 48 kHz / 128 | 38.18% | 35.79% |
| BodyROX | 48 kHz / 32 | 32.37% | 30.76% |
| BodyROX | 48 kHz / 128 | 32.19% | 30.87% |
| Authored Classic with SRC | 44.1 kHz / 32 | 36.92% | 34.34% |

All 63 stress pairs reduced both elapsed worker render time and whole-process
CPU. Per-case median reductions range from 27.38–38.42% and 22.98–35.79%,
respectively, including live Unison edits and retriggers. Both variants had
zero main-phase execution overruns, scheduled-finish misses, missing/stale/
rejected/dropped/expired frames, rescues or worker-over-period events. Startup
scheduled-finish misses were 37 reference / 38 candidate; all had already-late
host wakes. At 44.1 kHz, reported latency was 376 frames and worker delay was
256, equal between variants; the 48 kHz delay remained 256 frames.

The separate 8-second hold retained 16 notes and 128 synthesis lanes in every
capture, with no steals or missing audio. Median elapsed worker render time
fell 32.19% and whole-process CPU fell 30.68%. Reference versus candidate
counts were 24 versus 0 worker-over-period events, 5 versus 0 main execution
overruns and 11 versus 0 main scheduled-finish misses. The reference outliers
clustered in the first quarter of the first pair, and both variants delivered
all audio; this does not establish that the optimization causally fixed
dropouts. Startup misses were 3 per variant, separate from these main counts.

Candidate pending snapshots remained at one, and callback-thread CPU averaged
about 1.55 us in the first quarter versus 1.50 us in the last. This shows no
growth in those observations over eight seconds, not a long-play or worker-CPU
growth proof: no per-quarter worker CPU was measured. Worker render time is
elapsed time, while whole-process CPU includes all plugin threads.

The final native SDK qualification passed all 256 resource-backed presets,
state/audio and Engine Thread checks, 22 skin and 9 static checks, and host
19/19 with zero warnings. No new parameter or generated UI change remains.
The machine-readable [validation summary](../validation/unison-deadlines.json)
records identities, all final per-case paired reductions and retained counters.
Raw callback traces, failure reports and compiler/input hashes remain in the
ignored local experiment evidence. Disposable binaries, builds, the detached
baseline worktree and tools environment were removed after sealing the evidence,
releasing approximately 149 MiB of logical file data. Original resources and
shared Git stores remain intact.

This establishes more compute headroom for the tested Classic Unison paths
without changing their audio. MPC callback performance, listening acceptance
and a universal absence of missed callbacks remain unqualified. The change is
local; this task does not merge, push, install or restart the plugin.
