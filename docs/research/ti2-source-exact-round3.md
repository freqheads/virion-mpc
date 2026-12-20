# Third isolated-source investigation round

The round completed 100 actual investigations. It recovered bounded classic
spectral behavior, corrected a singleton fine-pitch eligibility guard, and
qualified resident-wave behavior against the original TI2 execution. Complete
classic, wavetable and granular voice parity remains unfinished.

The [investigator manifest](ti2-source-exact-round3-campaign.json) records the
receipts and their limits. The [scalar report](ti2-source-exact-round3.json)
records the frozen bank results and final compatibility checks. An investigator
follow-up retains the same identity; it does not increase the count.

## Compared endpoint

The bank contains 256 actual EDM presets, each with OSC1 and OSC2 separately
selected: 512 conditions, note 69, 48 kHz. OSC3, sub, noise, ring, FM and sync
are disabled. Both engines use the same executed/readback-verified source
settings and singleton unison. All 111 neutralized controls, including
Character 282, and 54 source/shared controls were verified in the archived
reference captures. Native classic keytracking is enabled.

LPF1 is type 0, cutoff 127, resonance 0, with serial balance 0 and neutral
filter modulation. The amplitude envelope is a flat gate. This is a practical
near-bypass: the source mixer, filter, VCA, pan/master and output stages remain.
No inverse filtering or fitted gain, pitch, phase or delay is applied. All
primary metrics use raw audio at offset zero.

The bank reuses immutable original audio after revalidating input, binary,
resource, event, readback and diagnostic provenance. It does not claim 512 new
original renders. Individual investigators also used separate note 57/81,
retained-phase and declared-phase interventions; those are separate evidence.

## Changes and bounded evidence

* The high-fine profile now accepts retained unison detune when singleton lane
  index zero makes its contribution exactly zero. Other guards remain. In the
  retained EDM 02-052 OSC2/note81 case, the prepared increment changes from
  4423 to the original 4281. The profile remains default OFF. The guard alone
  leaves all 512 canonical bank WAVs byte-identical.
* The classic spectral OSC2 crossing path now respects the spectral selector
  and parallel X-space load order, preserving the triangle path. Four captured
  two-block component replays match 512 source words and 464 committed state
  words in total, including sanitizer runs. Authored tests distinguish X/Y
  loads and the legacy triangle path. This does not establish cold classic
  Engine or full-voice parity; the ordinary classic Engine route is unchanged.
* The firmware-resident wave-zero path can avoid the streamed-wave cold mute.
  Independent firmware requests and complete wave checks distinguish it from
  streamed identities. Enabled actual Engine replays match 16,384 source words
  in each of several declared conditions, including retained-phase cases.
  Broader onset integration is incomplete, so this is an instance-only,
  default-OFF profile: `setTI2ResidentWave(true)` or
  `--ti2-resident-wave 1`. It requires installed wave identity zero and rejects
  active-voice changes. Streamed-wave behavior remains unchanged.
* Original reference logs containing undefined-opcode/ILLEGAL diagnostics are
  rejected. Qualified TI2 packet adapters compose DSP Lab capture readers and
  validate complete graph geometry and chronology.

Captured-input component equality, cold Engine source equality and final
audio equality are distinct claims. Initial CPU1 grain captures were found to
be idle/unrelated to the selected note; their exact component results are
retained but disqualified as audible-generator evidence. Later CPU0 same-run
graph captures qualify the active path.

## Full bank result and default decision

Lower spectral magnitude RMSE is better. These are measurements, not a
perceptual acceptance verdict.

| Profile | Full-render median spectral error (dB) |
| --- | ---: |
| Prior main, high-fine ON | 13.6731861506 |
| Guard correction, high-fine ON | 13.6731861506 |
| Guard + resident ON, high-fine ON | 13.7999215759 |
| Prior main, high-fine OFF | 13.7075550368 |
| Guard + resident ON, high-fine OFF | 13.8343919008 |

Resident ON changes 12 conditions: four improve and eight regress under the
full-render metric; 500 WAVs remain identical. Steady-state median error stays
31.2705219687 dB across 499 defined conditions; 13 remain undefined. All profiles
retain 24 silent native conditions, versus zero silent references, and no
clipped conditions. Transient changes begin at frame 65536 and can reach
0.1974 peak absolute output difference. They are not assumed inaudible.

This is not an aggregate parity improvement. The final resident profile stays
OFF by default. Final compatibility validation separately replays all 512
conditions with the gated renderer: defaults must match prior main exactly,
and explicit resident/high-fine ON must reproduce the frozen enabled trial.
The JSON report records the completed checks and binary hash.

## Remaining issues

Random-phase initialization and global random-consumer lifecycle are not
fully recovered. A fixed random tick per vector is contradicted by observed
zero-step cases. Both engines exhibit drift, but their trajectories can differ.
Lower nonzero fine-pitch controls and streamed cache readiness remain bounded
or unresolved. Exact internal source matches in selected cases do not resolve
the residual filter/VCA, onset and output discrepancies across the bank.

Direct legacy layout9/10 inputs can retain native multi-lane unison through
raw97..100 even when modern504..507 are cleared. Those exposures qualify old
component claims but do not invalidate the canonical bank: all 512 actual
matched bank inputs are layout12 and independently verified singleton.

## Validation and infrastructure

Final native, CLI and comparison suites pass, including the six optional packet
tests. Real-resource resident and classic checks pass ASan/UBSan; the large
resident test uses a 65520 KB stack on macOS. An initial final Make run failed
because the Python path contained spaces; quoting Make's interpreter invocation
fixed it, and the complete rerun passed. Failures and superseded hypotheses
remain in private receipts.

Reusable capture, scheduling and provenance work stays in DSP Lab. The Python
adapter is checked against the exact published dependency pin; optional native
capture extensions remain on a separate unpublished shared branch and are not
silently made a production dependency. Firmware, extracted resources, captured
words and audio remain private. No MPC installation, hardware test or CPU
performance claim is part of this round.
