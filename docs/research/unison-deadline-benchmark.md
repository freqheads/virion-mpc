# Unison callback deadline benchmark

This is a Virion-specific workload adapter around the maintained SDK
`mpc_engine_thread_test.cpp` fixture. DSP Lab owns scheduling, clocks, build
process/workspace cleanup, PCM capture, provenance and AB/BA statistics.
It measures an instrumented real SDK translation unit on the host platform;
MPC callback qualification is a separate experiment.

`tests/unison_deadline_probe.cpp` includes the fixture selected by the build
argument, so separate immutable source trees can supply the actual Virion
implementation. Do not compare a dirty candidate binary to HEAD's name alone.
The build records source closure hashes before and after compilation and fails
if those boundary snapshots differ.

## Build and qualify

The runtime pin stays in `requirements-dsp-lab.txt`. This experiment uses the
published tools pin `8ab2dd68f2c4a01ec5f209355d6c2ea31759b7ec`
(`1.2.0.dev36`) for cadence/profile headers and Python orchestration. Use a
separate tools environment; do not repoint protected historical environments.
F0 runtime headers come first in include order, tools second, SDK third.
Dev36 does not contain F0's `capture_pcm.hpp`.

Run the tools interpreter with explicit paths:

```sh
python comparison/performance/unison_deadlines/build_probe.py \
  --source-root /absolute/frozen-virion-source \
  --sdk /absolute/mpc-plugin-builder-sdk \
  --f0-include /absolute/f0-site-packages/dsp_lab/include \
  --output /absolute/owned-campaign/reference-probe
```

The probe source defaults to this repository's
`tests/unison_deadline_probe.cpp`; `--probe-source` can select an explicitly
frozen copy. The declared recipe is C++17, `-O2`, warnings as errors and the
native compiler selected as `c++`; the complete argv/compiler/SDK/source/header
identities are retained. Do not call this the shipping compiler recipe when
the production flags differ.

The plan provides explicit `variants.reference` and `variants.candidate`, each
with absolute `binary` and build-manifest `build` paths. It also supplies
`content_plugin_folder` and a verified resource manifest. The manifest's full
file/hash set must match `Content` before and after the batch. No source or
resource directory is hardcoded in the maintained CLI.

Either declare `cases` directly, or supply `first_screen` with `scenarios`,
`unison`, `notes_requested`, `sample_rate`, `delivered_block`,
`configured_block`, `main_callbacks`, `warmup_callbacks`,
`adaptive_polyphony`, `engine_workers`, `pattern` and `paired_repeats`.
An explicit case uses `scenario`, `rate`, `delivered`, `configured`, `unison`,
`notes`, `callbacks`, `warmup`, `adaptive`, `workers` and `pattern`.

```sh
python comparison/performance/unison_deadlines/paired_probe.py \
  --plan /absolute/frozen-plan.json --output /absolute/new-qualification
```

Default mode is **untimed lockstep qualification**, with Engine Thread enabled
and a worker wait after each callback. It requires exact unfitted Float32 PCM,
latency, policy and admitted-workload equality. It rejects
`VIRION_SYNC_HOST_TEST`, missing native tables, patch-not-ready, nonfinite or
silent resource failures, changed Unison and missing qualification output.
The wrapper's actual resources and 44.1 kHz SRC remain in use.

An approximate candidate needs a separately declared sound-error and behavioral
acceptance policy; this exact-preservation oracle does not supply one.

## Compare callbacks

Only after correctness and a freshly coordinated quiet window:

```sh
python comparison/performance/unison_deadlines/paired_probe.py \
  --mode paced --plan /absolute/frozen-plan.json \
  --oracle /absolute/new-qualification/run.json \
  --output /absolute/new-paced-results
```

Paced mode requires the passing oracle for the identical plan and binary/build
hashes. DSP Lab schedules every absolute release, retains all late callbacks,
and alternates sequential AB/BA order. There are no favorable retries,
outlier exclusions or implicit skips/rebases.

When a quiet checkpoint is shorter than the full cohort, declare consecutive
batches before starting it. `--case-start N --case-stop M` runs frozen ordinals
`[N,M)` without renumbering them. The sound oracle must still cover the entire
plan. Each result records the complete cohort size and its selected batch
ordinals; a passed batch does not mean unrun cases passed. Audit the union for
exact coverage and duplicates, and retain separate window identities. The final
21-case stress cohort uses `[0,7)`, `[7,14)`, `[14,21)` in order, followed by the
separate held-chord plan. Splitting changes no recipe, pair count or binary.

The callback CSV distinguishes:

- Host wake lateness from callback wall/thread CPU execution.
- Finish after the absolute deadline from callback execution longer than its
  delivered-frame budget.
- Missing worker output using maintained expected/delivered counters, rather
  than counting silent buffers.
- Worker render nanoseconds/over-period counts, callback rescue, final worker
  completion, and best-effort per-callback occupancy/pending observations.

Final diagnostics are read after worker quiescence. Live pending count is not
an enqueue-to-worker latency measurement. Clock/observer overhead remains
present and is not subtracted. Whole-process CPU is separate from callback CPU
and covers the stream before its final drain. All callback rows are retained,
including startup and first-note admission; phase summaries do not discard
those rows. A lower callback mean alone does not demonstrate improved worker
delivery or fewer missed buffers.

Keep note count separate from synthesis voices (notes × Unison lanes). Primary
comparisons use Adaptive Off and a fixed worker count, with actual peak/final
residency required to match. Adaptive On and worker-count changes are distinct
policy contrasts. Current wrapper shared-filter policy is fixed at construction;
the retired project knob cannot disable it. Record native NEON policy too.
The probe reports both policies and checks pair equality.

The reused host fixture runs transport-playing at 123 BPM. Chords request
consecutive MIDI notes starting at 48, velocity 100, with note-on offset 7;
note-off is offset 0. Factory key modes/ARP may reduce actual simultaneous
notes, which the qualifier and each timed pair report explicitly.

Configured and delivered blocks are separate: MPC-like 32-frame callbacks use
configured128/delivered32 in the primary cohort. Configured32/delivered32 is
another experiment. Observe actual delay: the initial qualification at 48 kHz
reported 256 frames, not an assumed one-block delay.

## Initial bounded cohort and cleanup

The prepared primary is Classic, HyperSaw, BodyROX (`factory181`) and
NoiseArpQR (`factory194`), each at Unison 1/2/4/8, four requested notes,
48 kHz/configured128/delivered32, Adaptive Off and one worker. It includes
32 silent warmup plus 3000 main callbacks and three AB/BA pairs. Factory
key-mode/ARP admission must be observed, not assumed to admit four notes.
The separate stress plan raises requested notes to 8/16, changes delivered block,
adds one 44.1 kHz SRC contrast and declares live/retrigger events.

The initial baseline 666 versus joint A+B+phase screen passed all 16 lockstep
cells with exact PCM and equal policy/latency/occupancy. This is a correctness
finding; no comparative timed result is implied. BodyROX reaches the output
rail in some stress chords; preserve that existing headroom evidence rather
than changing its gain to improve the CPU fixture.

DSP Lab removes generated PCM after each call. Retain the plan, compiler/source/
input/binary hashes, scalar/failure reports and compressed callback CSVs.
After the campaign, remove owned binaries, compiler artifacts, tools environment
and the clean detached baseline worktree using Git worktree removal. Preserve
shared Git stores, original resources and retained release/rollback packages.
