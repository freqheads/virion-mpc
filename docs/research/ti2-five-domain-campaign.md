# Five-domain TI2 parity campaign

This new campaign completed 100 distinct worker audits: 20 each for filters,
LFOs, envelopes, modulation and effects. Root and the previous campaign are
excluded. Workers ran in two successor chains with a transient handoff slot;
scheduling used up to four active agents, including root. Successful spawn receipts and current
JSON/Markdown report hashes are recorded in the
[100-identity ledger](ti2-five-domain-campaign.json). Failed handoffs are excluded.

The immutable research baseline is `1e9bd65`. Workers used its source snapshot and
original EDM patches, keeping the existing 206 development/50 holdout split.
Original-entry seeded interpreter tests, static caller audits, native executable
counterexamples and clean live JIT observations are labeled separately. Many
reports establish a boundary or a missing proof, rather than a production fix.

## Implemented and tested

The [cutoff correction](ti2-cutoff-endpoint.md), commit `907b4f9`, preserves the full
recovered control carrier at 44.1 kHz. Clean original JIT sweeps cover all 128 raw
settings at 44.1/48 kHz: both original filter coordinates match the raw projection
in all 512 observations. The native caller improves from 255/256 exact cases to
256/256. The original failure was raw 127 at 44.1 kHz:7909 versus7935. No coefficient
table, preset schema or physical modulation scale was fitted or replaced.

The [reference diagnostic correction](ti2-reference-diagnostics.md), commit `f9ea57c`,
rejects known DSP fault diagnostics even when a process exits successfully.
New reference log hashes/status are checked again during native comparison.
Legacy noisy interpreter captures were rejected before they could justify a fix.
A separate clean JIT probe used a copied header overlay and unchanged reference
libraries; shared firmware, headers and reference executables were not modified.

Feature-branch merge `31b9099` brings in oscillator main at `511d3c5` without altering main.
[Joint validation](ti2-cutoff-joint-validation.md), commit `dc6c042`, confirms all 256
48 kHz EDM WAVs remain byte-identical to that newer baseline. The32 endpoint
presets at 44.1 kHz have 18 spectral improvements, two regressions and 12 unchanged
scores, with no new clipping. Median 25.49858→25.44878dB improves slightly, while
the seven-preset holdout median 26.05718→26.46448dB worsens. These are targeted
results, not a full44.1 kHz bank or general parity claim. The older-baseline trial
is retained separately and must not be mixed with the joint trial.

Joint engine/CLI/comparison tests,17 skin tests, 19 desktop MPC host checks and
focused sanitizers pass. All 383 native fields remain bound and the prior 4165
host parameter definitions remain intact. Generated caption tables cover the 61
appended internal fields. No MPC installation or hardware/CPU parity claim follows
from desktop tests. The existing 18000 MPC cutoff range remains a separate limit.

The [ADSR editor reconciliation](ti2-adsr-editor-reconciliation.md) fixes a
reproduced MPC adapter discrepancy when raw and displayed controls change in
the same callback. Raw controls already drive the active DSP; both views now
reconcile consistently across all eight stage/domain combinations and the next
callback. This changes editor synchronization, preserving engine arithmetic.

## New evidence and remaining work

| Area | Concrete evidence from this round | Limit before a production change |
| --- | --- | --- |
| Filter envelope start/reuse | Original-entry tests verify high-word-only clearing, low-word preservation and guard promotion at the amplitude threshold. | Actual allocation, MIDI survival and event-grid timing remain unproved. |
| Envelope boundaries | Native executable tests distinguish target crossing, fractional residue, slope endpoints and filter activity from voice lifetime. | Ordinary arithmetic does not establish special-marker or audible scheduling parity. |
| Filter balance/linking | Signed profile arithmetic and a distinct statically reachable split callback are established. | Complete bus gain, source separation and live rounding are not recovered. |
| LFO pitch routing | Exhaustive native tests expose OSC1 depth changing when only OSC2 crosses the equality gate; prepared pitch requires offsets before preparation. | Original physical depth scaling and independent destination handoff need live proof. |
| Matrix source/destination units | Seeded original tests verify conditional quantization and bookkeeping; native probes expose nonlinear Q/coordinate and cutoff-clamp ambiguities. | Shared arithmetic cannot prove a particular live selector or physical destination scale. |
| Effects | Executable tests characterize native delay echoes, tempo transitions and unused phaser controls; distortion selector10/11 cannot reuse same-number saturation records. | Original routing, per-mode state, wet laws, chorus/phaser/reverb coefficients and delay ratios need clean runtime evidence. |

The final checksum-validated importer census ranks positive imported mixes:
distortion 145, delay 114, chorus 92 and reverb 87 presets. These overlapping
counts describe potential native dependencies, not original audible activation.
For example, 45 active imported chorus presets select a nonclassic type, and
81 imported delays use supported clock divisions. The current shared delay-time model and generic tanh
cannot represent all corresponding TI algorithms. No guessed effect algorithms,
normalized filter gains or scalar error-fitting were added to improve a score.

Twenty-three presets store at least one unsupported legal LFO waveform; those
currently fall back to sine with a warning. Reverb predelay also has no native
consumer: all tested raw values produce the same native impulse. Original
waveform/algorithm transfers still require clean runtime proof.

Two review clarifications prevent misleading fixes. The frozen native-file tempo
counterexample reproduces an issue already handled by the oscillator chat's
explicit tempo override; that fix is preserved through the main merge. Also,
review of the actual MPC SDK confirms its aftertouch predicate recognizes D0
channel pressure only. A0 poly pressure is excluded, so the observed global
pressure hook is not evidence of an A0 parsing bug. Per-note pressure coverage is
a separate question requiring identified TI selectors and events.

## Collaboration and provenance

The oscillator chat received findings, clean-probe provenance, tested commit IDs,
paired metrics and ownership updates throughout the campaign. It owns oscillator,
grain and prepared-pitch transient handoffs; this campaign owns filters, LFOs,
envelopes, effects and matrix setter/scaling research. Its new live-boundary
campaign is independent and excluded from this ledger. No whole Engine/Patch
copy or resource-version swap was used for integration.

Private reports retain reproducible probes, instruction/caller evidence,
uncertainty and proposed next tests. Firmware, raw disassembly, tables, snapshots,
binaries and rendered audio remain private. Full Virion/Ostirus EDM parity remains
unfinished. These changes are local to the feature branch until separately merged
and pushed.
