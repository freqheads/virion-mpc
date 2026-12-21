# Comparison objectives and evidence

Read the DSP Lab skill and its usage/development guides before extending probes, hosts, metrics, artifacts or replay. Use shared mechanisms for all reusable infrastructure; keep TI parameter maps, firmware boot, SysEx readback, calibration and source recipes in Virion. Follow `comparison/README.md` for existing adapter entrypoints, but reconcile historical limitations with current source and the report's frozen revision.

## Freeze meaning before rendering

Declare the question, cohort, source/model, notes/velocity/gate, rate/block/frame count, resets/warmup, setter schedule, expected null/positive controls and acceptance criteria. Freeze source commits plus reference/native binary, firmware, resource, preset, event and script hashes. Use fresh output directories and record diagnostics/faults; reject invalid references rather than optimizing against them. Existing direct reference calibration includes sample-rate notification after boot; stale uncalibrated exports are not valid comparison data.

Primary comparisons use offset0, raw audio and no normalization or fitted gain, pitch, phase or delay. A separately declared API-latency diagnostic may be supplementary; never promote aligned scores to primary results. Do not transfer a hardcoded API delay into a new host path. MPC rate-conversion latency is a separate layer. Preserve nulls, silence, clipping and undefined metrics in reports, including regressions and very low-level cells.

Keep these cohorts separate:

| Cohort | Meaning and limits |
| --- | --- |
| Full patch | Actual imported program through the complete current native/reference paths |
| Isolated source | Modified practical endpoint with all declared controls verified; not full-patch parity |
| Fixed monitor | Separate intervention with the same explicit pan/source gain/master controls in both engines; not post-render normalization |
| CPU | Frozen implementation/workload timing; unequal audio cannot establish matched-sound efficiency or MPC performance |

A byte-identical default bank is a compatibility result, not parity with the reference. Retain all default-OFF profile and candidate metrics separately; do not make per-preset switches based on reference scores. Publish scalar reports/provenance only; keep firmware, tables, snapshots and audio private.

The optional `--ti2-fine-base 1` comparison profile requires classic-pitch and
keytracking enabled and deliberately zeroes the evolving lower-fine operand.
It is a recovered static-component trial, not a phase/drift initializer or a
complete lifecycle model. Keep its results separate from the existing
high-fine-only profile and unchanged application defaults; see
`docs/research/ti2-fine-state-components.md`.

When the user selects functional generator matching, bitwise equality is a
separate diagnostic rather than the acceptance requirement. Establish correct
pitch/control tracking, waveform shape and harmonic balance, absolute level,
band-limiting, phase relationships and evolution, and grain/formant timing,
windows, overlap and drift. Do not demand numerical tolerances when the user
has explicitly chosen qualitative same-generator behavior. Support conclusions
with causal and mathematical evidence plus measurements; do not infer a match
from a single aggregate score. Different random starts alone are acceptable;
fixed-phase predictability and free-running state continuity remain meaningful
contracts. A growing phase difference can indicate a pitch/drift error.

Magnitude spectra miss harmonic-phase and polarity errors. Shared DSP Lab
harmonic profiles can measure `phi_h - h*phi_1` for independently established
stationary fundamentals without fitting audio alignment. Dominant grain or
formant peaks are not necessarily fundamentals. Treat comparisons through the
near-bypass filter/VCA as endpoint evidence until qualified source observations
localize the cause. Preserve the published dependency pin and record optional
development-wheel hashes separately during shared-infrastructure development.

## Current actual-EDM source endpoint

Use `comparison/edm_source_isolation.py`, `source_isolation.py` and `osc_filter_ablation.py` as the current recipe authority; preserve their historical entrypoints during migration. Select actual upgraded/readback-verified EDM source settings, not an invented generic oscillator or blank padded program. Retain selected model/wave/shape/width/coarse/keyfollow and grain/formant/local controls; retain source2 fine and declared shared controls unless explicitly intervened.

The endpoint is **singleton**: raw504–507 are zero. Prior prose claiming preset unison was retained conflicts with this implemented recipe; do not repeat it. It mutes the other primary source by mix endpoint, disables sub/noise/OSC3/ring/FM/sync, sets LPF1 type0/cutoff127/resonance0 with serial balance0, and uses the flat amplitude gate and neutral filter keytracking/depth controls. Filter1, VCA, source mixer, pan/master and output stages remain. Call it a practical near-bypass, never a physical bypass. Output differences alone cannot isolate a source error from residual filter/VCA coloration.

Require all **116** neutralized FX/LFO/matrix/envelope destination controls, explicitly including Character raw282=0, LFO1/2 user assignments raw207..210=0/64/0/64 and external input ring mix227=0, plus all **54** source/shared values to match newly executed original post-load current-program readback for every condition. Correct extended SysEx payload indexing is index+10 for index>=256 (checksums create the gap). The earlier111-control cohort retained user assignments and remains separate residual-assignment evidence; see `docs/research/ti2-source-isolation-lfo-correction.md`. A locally encoded stage is not a live readback. The reserved129 byte is cleared in storage but not dispatched as a parameter event. Pair conditions keep setter times/addresses identical and complete edits before note-on; current helper dispatches169 setters. Preserve retained source keyfollow values and explicitly pass `--ti2-classic-keyfollow 1` in every native baseline/candidate command. This enables the consumer; it does not force every raw keyfollow to96.

For new rounds predeclare notes and interventions; do not reuse earlier60/72/84 or69 scores as measurements at57/81. Advanced wave-ID interventions must respect actual table ranges, avoiding native clamping as an apparent control response. Muted-source causal independence, adaptive renderer quality/load, fine-pitch prepared/generic guards and live coefficients require their own evidence. A private delayed-PC observer is not automatically an exact-instruction or pre-filter audio tap: require separate untouched golden renders, fault diagnostics and qualified scope. Do not guess seeds, normalize away errors or broaden guards from an output-only correlation.

Use canonical, executed/readback-verified templates for native source trials.
The campaign's `presets/` and `original-presets/` are different contracts:
original layouts9/10 import unison from97..100, while canonical layout12 uses
504..507. Clearing504 alone in a direct legacy native input can leave multiple
native lanes even when the original's working modern selector is off. Verify
the actual imported lane count before claiming singleton isolation; do not
transfer an original-presets exposure audit onto a canonical matched-input bank.
A declared97=0 intervention in both engines is a distinct diagnostic unless
input/control equivalence with the canonical cohort is proved.

## Existing verified command interfaces

The native renderer consumes a preset/SysEx, event TSV and explicit audio geometry:

```sh
build/render-sequence /path/to/output.wav /path/to/patch.virion /path/to/events.tsv 48000 240000 256
```

See `scripts/render_sequence.cpp` for optional resource/tempo/profile flags. Native `.virion` overrides can lose host tempo: preserve original tempo explicitly. Reference rendering must use calibrated assets and matched readback. Given an already prepared frozen source-campaign base, existing entrypoints include:

```sh
python comparison/run_edm_source_bank.py --base /path/to/frozen-base
python comparison/run_edm_source_bank.py --base /path/to/frozen-base --neutral-monitor
python comparison/edm_source_probe.py --base /path/to/frozen-base --preset bank01-patch000 --source 1 --output /path/to/fresh-case --note 57
```

Inspect the current harness before running it: the bank runner's note69 recipe is not a new57/81 bank, and flags alone do not prepare/freeze its required inventory/resources. For new generic mechanics extend DSP Lab first, retaining plugin-specific recipes here. Install dependencies into the interpreter actually invoking the harness, not an unrelated global Python.

For a user-authorized multi-agent campaign, audit actual unique investigator identities, task/result receipts and hashes; plans, repeated runs and same-identity amendments do not add investigators. Coordinate shared resources and avoid concurrent production edits. Before paired CPU timings obtain explicit quiet coordination across active chats/builds/workers, freeze the final intended code, alternate trial order and report ranges and workload audio limitations. Never generalize standalone timing to MPC SRC/GUI/device behavior.

The separate default-OFF `--ti2-fine-drift 1` profile adds retained lower-fine
state to a guarded isolated Classic OSC2 path. It requires classic keyfollow,
classic pitch, static fine-base and private raw oscillator resources. See
[retained fine drift](../../../docs/research/ti2-retained-fine-drift.md) for its
recovered relative cadence, explicit native lifetime/epoch choices, unsupported
modes and unknown phase/cache draws. It does not change static fine-base or
application/MPC defaults, and is not a complete random-phase initializer.

The [20-investigator retained-fine followup](../../../docs/research/ti2-drift-followup-20.md)
qualifies cache/phase initialization, a separate held per-note source27 matrix
path, graph-associated quiet retirement, and held advanced-generator consumers.
Keep those cohorts separate. Actual carrier handoffs leave cold initialization,
cache reuse, vector epochs and release/idle ownership open; they do not authorize
broadening the current autonomous runtime guards.

For live control probes, distinguish the reported parameter target from the
coefficient at its qualified DSP consumer. The followup's matched live-Fine
cohort has169 setup setters plus three additional setters (172 total) and four
matched current-program getters. A raw Fine93 target can precede the high
consumer coefficient. Values at the same address after graph return need their
own operand/ownership qualification. Do not assume instantaneous threshold
switches or a fixed smoothing law from the chosen event-window length. Retain
the current constant-control native guard until its live adapter is proved.
