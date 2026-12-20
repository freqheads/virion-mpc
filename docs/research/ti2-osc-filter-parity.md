# Virion / OSTirus oscillator-and-filter comparison

All 256 EDM presets were compared using the pinned OSTirus JIT reference and
Virion native engine with complete frozen private resources. This is a native
CLI test, not MPC hardware capture. Substantial differences remain.

## Corrected isolation protocol

The final protocol explicitly selects Character Off (raw 282 = 0). The earlier
110-control protocol set Character amount to zero without disabling its type.
Original-render checks across all eight nonzero types found steady changes for
six, including an 8.29 dB level difference. All earlier bank and experimental
profile scores are superseded as oscillator/filter-only evidence. They remain
available with that qualification. The corrected protocol uses 111 controls and
freshly renders all 256 presets in both engines.

Presets retain oscillator models, FM, sync, unison, noise, sub/ring, mixer and
static filters, including saturation and keytracking. FX, LFO destinations,
matrix routes, arpeggiation, punch, velocity modulation and external inputs are
disabled. A flat full-sustain gate replaces the envelope; no physical VCA bypass
is claimed.

The reference loads each source, applies one edit per 256-frame block, and
exports its current program after firmware upgrade. All 111 stored controls are
checked before native import, including Character Off. Stored readback does not
prove every DSP state. A pilot readback-wrapper WAV is byte-identical to the
unchanged renderer with identical events; pitch calibration at 44.1/48 kHz is
within one cent. The public readback wrapper does not patch DSP instructions or
change shared reference files.

Audio is 48 kHz stereo 24-bit PCM, 196,608 frames per preset. Note 60, velocity
100 starts at frame 49,152 and ends at 147,456. The steady measurement window is
73,728–135,168. Offset is zero with unity gain: no normalization, phase fitting
or alignment search. The predeclared investigation threshold is spectral RMSE
above 3 dB or absolute level difference above 1 dB for both non-silent/unclipped
outputs. Spectral RMSE includes level error and is not a perceptual score.
Historical JSON keys use “audible” for peak >= 1e-8, not a listening verdict.

## Corrected results

| Measurement | Result |
| --- | ---: |
| Presets measured / reference DSP faults | 256 / 0 |
| Both baseline outputs non-silent and unclipped | 249 |
| Above declared difference thresholds | 249 / 249 |
| Exact baseline PCM matches | 0 |
| Median baseline spectral RMSE | 24.53452210 dB |
| Median absolute baseline level difference | 7.08113223 dB |
| Median spectral RMSE after routing fix, same 249 cases | 21.89111318 dB |
| Improved / regressed in that fixed cohort | 47 / 1 |
| Unchanged native WAVs | 206 / 256 |
| Recovered native false silences | 2 |
| New native silence / full-render clipping | 0 / 0 |

The single fixed-cohort regression is bank01-patch082 (HypnoDrnBC), +0.14087 dB.
The routing fix recovers bank01-patch016 and bank02-patch126. Three native silent
cases remain: bank01-patch047, bank01-patch079 and bank02-patch124. Reference-only
silences are tracked separately in the CSV. All 251 corrected comparisons with
both outputs non-silent/unclipped still exceed the thresholds. No complete parity
claim is made. These figures replace, rather than extend, the earlier
24.0717-to-21.9569 dB result.

## Proven changes

Commits c4ff632 and f13c0a8 select Filter 1 output at serial balance zero while
preserving Filter 2 history, then smooth live changes using the existing 5 ms
native smoother. Four original F2 interventions at balance zero were exact WAV
nulls, with a non-null center-balance positive control. Intermediate balance
laws and original transient timing remain unproved. Regression tests fail before
their fixes and pass afterward; native/CLI, allocation and ASan/UBSan checks pass.
All 256 static smoothing renders matched the initial correction under the old
protocol; the corrected bank independently measures its isolated effect.

Commit db8fe3c separately fixes legacy layout 9/10 unison locations. Actual
firmware readbacks match all 1,024 canonical words across 256 presets; 20 authored
cases add 80 matching words. Source bytes remain intact. This comparison already
imports upgraded programs, so this is not an extra measured score improvement.
Unison LFO phase, complete bus gain and voice scheduling remain unresolved.
These product fixes were integrated into main by the cooperating chat.

## Completed 100-agent campaign

All 100 actual agents completed, with 200 original/native conditions and zero
audit errors. Two bounded chains respected the session concurrency limit. Real
identities, handoff receipts, readbacks, logs, frozen binaries/resources and audio
hashes were independently audited. Twenty workers each covered saturation,
serial routing/balance, static filters, keytracking/linking, and source-to-filter
boundaries.

The campaign used the historical 110-control contract. Its receipts establish
work performed; its isolated-stage leads require revalidation under the corrected
protocol before further production changes. The 30 original-change/native-null
and six reverse-null conditions identify dependencies, not replacement laws.
No guessed gain, excitation seed or per-preset switch was promoted.

The cooperating oscillator chat received the fixes, isolation defect, qualified
findings and final results. Its full-preset banks and CPU tests are separate
cohorts; their numbers must not be combined with this comparison.

## Artifacts and reproduction

- [Per-preset CSV](ti2-osc-filter-only.csv): 256 rows, 1-based program labels and
  0-based file IDs, before/after errors, silence and clipping.
- [Corrected summary](ti2-osc-filter-only-baseline.json): protocol, hashes,
  measurements and routing comparison.
- [100-agent ledger](ti2-osc-filter-campaign.json): audited identities and
  interventions, qualified by the historical protocol.
- [Character isolation check](ti2-character-ablation-check.json): reproduce with
  `research/verify_character_ablation.py` and private inputs.
- [Historical experimental profiles](ti2-osc-filter-stage-profiles.json):
  superseded isolation scores; no profile promoted to default.

The corrected private audio browser is
`private/osc-filter-parity-20261219/strict-character-off/baseline/index.html`.
It plays original, baseline native and routing-corrected native at original
levels. Generate reports using `comparison/report_osc_filter_bank.py` with the
strict-character-off directory as `--base`. Render with
`comparison/run_osc_filter_bank.py` and `comparison/render_osc_filter_candidate.py`.
Audit the frozen campaign with `comparison/audit_osc_filter_campaign.py`.

Envelope 3, filter 3, oscillator 9 and original waves are frozen separately from
code, alongside portable wavetable/classic/arp resources. Firmware, tables,
snapshots and audio stay private and ignored. Native Virion audio processing
does not run the original firmware or VM. These results do not establish full
TI2 parity, MPC hardware parity or equal-sound CPU efficiency.
