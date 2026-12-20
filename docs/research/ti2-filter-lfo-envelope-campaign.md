# Filter, LFO and envelope parity campaign

This campaign used 100 distinct spawned agents, including one coordinator, to
audit Virion's filters, LFOs and envelopes against private TI2 firmware evidence.
The root agent is excluded from that count. At most three leaf workers ran
alongside root; this was not 100 concurrent processes. The
[identity and report-hash ledger](ti2-filter-lfo-envelope-campaign.json) records
all 100 completed reports. The earlier EDM experiment campaign and the separate
oscillator chat's campaign are excluded.

The frozen native baseline is d311c2349a3456a1f9c1b59930093470706ef54b.
Firmware/reference hashes, the shared stimulus and paired EDM metrics are in
the [filter-envelope integration report](ti2-filter-envelope-integration.json).
Workers compared the immutable baseline and committed0249e1d, rather than treating
the other chat's changing worktree as a fixed source. Cross-chat ownership kept
oscillator/pitch/unison work separate. No CPU comparison was performed here.

## Integrated results

Commit `e04dbd7` corrects a verified input-bus error: oscillator-section volume no
longer mutes the independent noise source. Across all 256 EDM presets, spectral
error falls from a median25.06659dB to23.32939dB, six false silences are restored,
and native clipped-preset count stays15. Some individual presets regress and the
holdout spectral median is unchanged. See the
[noise report](ti2-noise-filter-ingress.md).

Commit `4b7939b` adds the recovered filter-envelope program as an explicit opt-in,
with preset/CLI/MPC controls and compatibility checks. The combined noise/envelope
experiment reaches21.24764dB median spectral error, but introduces three clips in
presets whose references are unclipped. It therefore remains disabled by default.
Setter arithmetic and ordinary stage replay are verified separately from the
unproven runtime adapter. See the
[filter-envelope report](ti2-filter-envelope-integration.md).

Final fresh renders reproduce all256 default and all256 experimental WAV hashes.
Engine/CLI/reference-pipeline checks,17 skin tests,19 desktop MPC host checks and
focused sanitizers pass. These results establish bounded corrections and
reproducibility, not complete TI2 sound parity or MPC performance.

## Remaining priorities

| Area | Established gap or constraint | Evidence needed before integration |
| --- | --- | --- |
| Filter envelope lifecycle | Filter initialization differs from amplitude initialization; resetting the whole state is approximate. | Sample-stamped fresh/reused voice traces, event offsets and guard branches. |
| Envelope-to-cutoff transfer | Native depth, velocity, keyfollow and linked cutoff use approximate physical units. | Live operands and cutoff coordinates across authored interventions; preserve modulation/clamp order. |
| Serial/parallel balance | Serial balance is ignored; parallel uses an approximate linear blend. | Full live signed coefficients, routing dispatch, bus gain and rounding. |
| Saturation | Distinct modes require different callbacks, state and gain paths. | Original-entry input/output and effective table addresses, including bypass conditions. |
| LFO mode/shape | Envelope/key-trigger/poly behavior, contour and LFO3 remain incomplete. | Runtime phase, rate, triggering and shape captures; quantify audible dependencies. |
| LFO/matrix destinations | Independent oscillator pitch depths, wavetable index and rate routes are omitted in relevant presets. | Physical scaling, per-voice ordering and engine destination lanes; coordinate pitch hooks with oscillator chat. |
| Parameter transitions | Lookup interpolation does not prove temporal smoothing or caller cadence. | Stored/live control traces before choosing a smoothing implementation. |

Stored-field census describes possible exposure, not an audible defect count.
Examples include82 presets with unequal LFO1 oscillator-pitch depths,16 with
explicit wavetable-index route candidates,27 with LFO-rate route candidates,
and188 with cutoff link enabled. These subsets overlap. Missing destination
conversion must not be repaired with guessed semitone/octave scales.

Two audit corrections matter for future work. First, saturation tables may use
centered signed coordinates: earlier base-to-next-base slices are not proven
complete mode curves. Second, the existing MPC amplitude controls already bridge
to raw TI2 controls; the initial broad editor-mismatch assertion was withdrawn
in agent049's amended report. Its final report hash is in the ledger.

Private reports preserve instruction/caller evidence, uncertainty, census,
original probes and proposed next tests. They do not promote a static instruction
match into a live-audio or hardware claim. Firmware, raw disassembly, extracted
tables, snapshots and rendered audio remain private. Full EDM parity is unfinished.
