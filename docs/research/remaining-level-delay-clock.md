# Remaining clipping and quietness: delay and source-clock continuation

The earlier [fixed rhythm-delay correction](static-classic-delay-level-repair.md)
is preserved in the working source. It improves five affected stock presets'
full-render level errors without adding output near-rails. **The remaining
severe clipping and near-silent presets are not fixed.** This continuation
does not disguise them with amplification, normalization, a limiter, preset
exceptions or relaxed comparisons.

Two additional native candidates have been implemented and evaluated privately.
Their reproducible source is retained below; neither changes the final normal
renderer. The final rebuild exactly equals the binary used for all 300 baseline
anchors. No commit, push, installation, device experiment or CPU measurement is
part of this continuation.

## Additional Classic delay modes

The [preserved candidate](fixed-classic-free-delay-candidate.patch) extends the
fixed shared-ring adapter to Simple and Ping Pong modes 1–5. It uses the existing
recovered free-time receiver and original musical clock coordinate, rather than
turning milliseconds directly into a read offset. Internal pattern clocks take
precedence; synchronized free-Time edits remain exact nulls. Unsafe read heads,
modulation and live retunes retain the existing domain restrictions. The native
cold-clear lifetime policy remains distinct from original allocation history.

Optimized and ASan/UBSan checks each match **5,767,168 output words**, complete
ring storage and fractional/filter histories against the maintained recovered
vector algorithm. They cover all 22 modes, free and synchronized time, both
ordinary and Expanded Effects and zero processing allocations. Actual four-bank
`VirionVoiceWorkers` matches direct Engine PCM in sixteen synthetic cases, with
mixed 32/128/512 callbacks and release tails. The previous fixed-ring component
and seventeen-mode tests also pass in both builds. Ten existing native programs
pass separately. This does not clear the previously documented full MPC Engine
Thread Matrix assertion, which also fails on unchanged main.

The matched bank comprises all 256 EDM and 44 eligible user-preset occurrences,
using the same eighteen resources, 48 kHz, block 256, 262,144 frames, notes
48/55/60 at velocity 100, on at 65,536 and off at 196,608. Stock tempo, Unison
and ARP are retained; there is no fitted alignment or gain. All 300 baseline
WAVs reproduce the earlier qualified source exactly. Fourteen outputs change
and 286 remain byte-identical. Near-rail sample values increase **84,388 →
84,393**, entirely in the already affected PVDChordQR occurrence. Neither arm
has an exactly silent program. Existing major clipping cases are unchanged.

Twenty fresh original calls include endpoint calibrations and eighteen preset
conditions. All initial/final 512-byte readbacks, stock golden hashes, genuine
MMU mapping and zero-fault checks pass. Independent synchronized Time 0/127
controls are exact original and candidate nulls; Delay Off is a native null.
An additional free-time derivative is a positive test. Spectral and SNR changes,
including regressions, are retained; these additional modes do not materially
resolve the very quiet presets. For example, Terminated remains approximately
10.19 dB too quiet in the full window and bsDamnHot approximately 6.08 dB.

The first bank process hit its outer 200-second shell timeout after 105 complete
pairs. Its additional unpaired baseline and interrupted candidate are retained
as an incomplete attempt, not counted as a successful pair. The remaining 195
pairs resume with the same frozen recipe and binaries. Exact baseline audio
identifies the interrupted workspace before its removal. The final 600 counted
captures are complete; the run is not described as uninterrupted or retry-free.

## PVDChordQR: connected clipping, not a gain prescription

Seven additional original calls, including calibration endpoints, and ten native
captures pass the same gates. Independent interventions give:

| Condition | Native near-rails before → candidate | Full level error before → candidate |
| --- | ---: | ---: |
| Stock | 73 → 78 | +1.070 → +1.071 dB |
| Delay Off | 0 → 0 | +0.952 → +0.952 dB |
| Saturation Off | 73 → 78 | +1.038 → +1.039 dB |
| Unison one lane | 217 → 216 | +2.594 → +2.596 dB |
| OSC3 Off | 75 → 78 | +1.575 → +1.577 dB |

The stock original has no near-rail values. Turning off the delay removes the
native output rails but retains its level excess; turning off saturation does
not remove them, and fewer Unison lanes make this case worse. This narrows the
connected question to the delayed signal, its source/crest history and output
ownership. It does not identify a faulty delay multiply or justify normalizing
Unison, changing authored Mix, or attenuating this preset. The exact given-word
delay correction and its tests remain available while that join is unresolved;
they have not been discarded merely for a worse aggregate score.

## Source phase and clock: a new joint control

The completed earlier phase-plus-generic-pitch experiment is not repeated. This
new test uses the existing recovered **source-1 reset-cycle** profile. Its Engine
guard admits only Osc Mix zero. A private diagnostic removes just that mix guard
while retaining the other eligibility restrictions, and independently changes
the relative startup phase. All arms explicitly enable the same opt-in Classic
pitch/keyfollow/cycle profiles. This is a mean-cycle diagnostic, not a recovered
canonical two-source scheduler or a complete held-edit implementation.

Nine original calls and 28 native captures cover five mixed phases and two
isolated endpoints. All originals reproduce the earlier golden hashes, complete
readbacks, calibration and MMU/fault gates. There is no fitted detune, phase or
frequency constant. The [startup-only source patch](phase-cycle-startup-candidate.patch)
is retained as a failed diagnostic; the exact recipe retains all four arms.
This test plays note 69 alone. Its held window is frames 131,072–196,608;
the bank's earlier held window remains 98,304–196,608.

| Mixed phase | Original held RMS | Current | Phase only | Phase plus reset-cycle |
| --- | ---: | ---: | ---: | ---: |
| 1 | −25.832 dBFS | −57.859 | −25.660 | −26.617 |
| 32 | −30.911 | −28.668 | −28.667 | −26.162 |
| 64 | −40.558 | −25.657 | −99.415 | −33.000 |
| 96 | −26.910 | −28.667 | −28.668 | −33.617 |
| 127 | −25.850 | −57.860 | −25.659 | −26.380 |

The joint arm removes the phase-only candidate's extreme cancellation at 64,
but remains 7.56 dB too loud there and 6.71 dB too quiet at phase 96. Both
isolated endpoints are exact nulls across the four native arms. These positive
controls contradict treating this mean-cycle extension as a complete two-source
fix. Native pair scheduling, source histories and coherent phase ownership
remain unresolved. Neither the phase-only nor joint arm is activated.

## Retained evidence and final source

The [receipt](../validation/remaining-level-delay-clock.json) links hashes,
qualification scope and all scalar tables:

- [All 300 preset regions](../validation/fixed-classic-simple-bank300.csv).
- [Fresh delay controls](../validation/fixed-classic-simple-controls.csv).
- [PVDChordQR controls](../validation/fixed-classic-simple-pvd-cascade.csv).
- [All four source-phase/clock arms](../validation/classic-source-phase-cycle.csv).

The newer public-main high-Fine/ROM oscillator work was inspected without
overwriting the dirty source. It does not supply the missing ordinary coupled
source, complete Patch Volume or absolute post-FX bus owner. The final source
retains the earlier fixed rhythm-delay correction and exactly reproduces its
baseline binary; both new candidates stay isolated. LA BASS4FZ, Beam, Cut KS,
Clubing and other remaining mismatches retain their earlier failure evidence.
No claim of complete TI2 parity, clipping repair or hardware qualification is
made. The [cleanup receipt](../validation/remaining-level-delay-clock-cleanup.json)
records removal of 145.18 MiB of exact-owned disposable binaries and tools;
completed media workspaces are removed separately. Original resources and
other tasks are kept.
