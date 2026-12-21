# Functional source timing, round5 protocol

This new campaign targets consistent timing, phase evolution and periodicity
across all 256 actual EDM presets, with OSC1 and OSC2 selected separately.
Literal PCM identity and an identical random sequence are not acceptance
requirements. A constant cross-engine phase offset is allowed. Control and
history responses, stable periods and unexplained phase discontinuities remain
meaningful. No universal numerical sonic threshold is defined.

The native starting revision is main18c129f. The research baseline uniformly
enables keytracking, classic-pitch, high-fine and static fine-base; resident-wave
is off. Static fine-base deliberately uses D=0 and is not an autonomous drift
model. These experimental instance settings remain distinct from shipping
defaults. Native DSP and the firmware/reference/resources are frozen by hash.

The source endpoint retains the selected actual generator, waveform, shape,
tuning, keyfollow and local grain/formant parameters. The other primary source
is muted with balance 0/127; OSC3, sub, noise, ring, FM and sync are off. All 116
neutral processor/destination controls and 54 source/shared controls must match
the executed original current-program readback. This includes Character282,
the LFO user assignments 207–210, and input ring 227. The 169 parameter setters
finish before the first note and keep their times/addresses across contrasts.

LPF1 is low-pass, cutoff 127 and resonance 0, with serial balance 0 and a flat
amplitude gate. Filter/VCA/mixer/pan/master/output remain. Measurements through
this practical near-bypass do not establish a physically removed filter or
pure-generator onset latency.

## Fresh histories and controls

All 512 source selections require a new original/native released-three-note
capture, plus at least 88 new representative causal contrasts. Assignment
shards are disjoint and selected without looking at scores. These captures are
separate from the 512 fresh native single-note baseline replays, whose original
single-note audio is explicitly reused from qualified unchanged inputs.

The named `released` recipe uses 48kHz, block 256, 278528 frames, velocity 100,
and MIDI note 69 at frames 65543/131096/196649, each held 49152 frames. The held
regions are each onset+8192:+40960. MIDI note 69 is a stimulus, not a claim that
the actual retained preset's dominant component is 440Hz. Global transpose,
coarse tuning, keyfollow and grain/formant partials can change that component.

Named contrasts shift all note events by 17 or 63 samples, extend the first
gate by one sample, or change only the first note to 57/81 before the unchanged
target notes. Every pair preserves the source setter schedule. Mechanism
experiments may declare other controls explicitly; they are counted separately
from the 512 primary histories and 88 additional contrasts.

`edm_phase_timing.capture` composes the existing device adapter. Its v2
provenance records actual reference and native process return codes. The
initial v1 capsule is preserved separately; it did not store those codes and
does not gain them retrospectively. Logs, failures, actual control readbacks,
fault diagnostics, script/audio hashes and source/package versions remain.

## Shared phase measurements

Reusable phase evolution and optional DSP56300 context sampling live in DSP
Lab. The optional analysis dependency is pinned in
`requirements-dsp-lab-phase.txt`; use an isolated environment for it. Existing
frozen capture environments retain their original published69 dependency.

```sh
python3 -m venv .venv-phase
.venv-phase/bin/python -m pip install -r requirements-dsp-lab-phase.txt
make phase-consistency-test PYTHON=.venv-phase/bin/python
```

The Virion policy selects a component carrier from the SECOND target-note
reference region, separately for both channels. It retains that same carrier
across engines and all three notes. Every contrast reuses its primary
released-history carrier list, including first-note 57/81 contrasts. Per-note
dominant components remain annotations, not recentered carriers or established
fundamentals. Carrier projection does not align or modify the audio.

Held-region phase projections use an 8192-frame Hann window and 512-frame hop.
The positive 1e-9 amplitude floor is a numerical observability policy, not a
sonic tolerance. Declared frequency bands do not prove actual isolated support.
Rates and periods are conditional interval-average measurements; phase jumps,
multiple components and aliasing can invalidate a simple periodic interpretation.
All undefined values and low-level/clipped cases remain in coverage.

Root also predeclares startup descriptors on each onset through onset+8192,
using 2048/128 phase geometry and 64-frame event-relative RMS bins through the
same shared measurement primitives. Startup includes residual processors,
API timing and source warmup; no fitted latency or automatic onset threshold
is introduced. Full raw outputs and offset0 comparisons are retained beside
these functional measurements.

The campaign is in progress. Investigator counts, source coverage and final
results must come from completed actual identity/assignment/result receipts,
not this plan. Private firmware, tables, snapshots and audio remain untracked.
