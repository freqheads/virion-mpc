# Virion / OSTirus source-isolation campaign

All **100 actual investigators** completed: three bootstrap investigators and
97 paired investigations, covering **194 executed conditions**. Identities,
handoff receipts, immutable inputs, current-program readbacks, logs and audio
hashes were independently audited with **zero errors**. Plans and root replays
do not count as additional agents. The baseline is main `6baedf8`.

The useful implementation result is a recovered classic-oscillator keyboard-
tracking consumer. An explicit research profile corrects multi-octave pitch
errors to within **0.423 cent** in 24 independent original sine tests. It stays
**off by default** because a complete-preset guard finds a new clipping case.
Wavetable, PWM, grain/formant and HyperSaw waveform parity remains unfinished.

## Requested isolation

- Select one primary oscillator with mixer endpoint 0 or 127. OSC3, sub, noise,
  ring modulation, FM, sync and unison are disabled.
- Filter 1 is **low-pass, cutoff 127, resonance 0**, as requested. Serial balance
  zero selects its output and excludes Filter 2's output.
- All matrix routes, direct LFO destinations, velocity modulation, filter-
  envelope depths, punch, arpeggiation, external inputs and effects are off.
  Character is explicitly Off (`282=0`); amount zero alone is insufficient.
- The amp envelope uses instant attack, full sustain and zero release. It still
  gates the note; there is no physical VCA bypass. LFOs may continue internally
  with no enabled destinations. Source-internal grain/PWM evolution remains part
  of the algorithms being tested.

Every original render checks all 111 isolation controls plus authored source
settings after firmware upgrade. Virion imports that actual current program.
Control edits use the same ordering and frame schedule in each pair, one per
256-frame block before note-on. Reserved raw129 is never dispatched.

The fixed filter, VCA, pan/master and mixer remain in the measurements. Changing
the muted oscillator gives an exact original WAV null at the tested OSC1
endpoint. At the tested OSC2 endpoint, nominally muted OSC1 retains a tiny
dependence: maximum full-render difference 7.15e-7 and steady residual RMS
−136.17 dBFS. This is qualified endpoint isolation, not a direct source-bus or
mathematical bypass claim. No contribution is removed from the audio.

## Fixture and coverage

The native CLI and pinned unmodified OSTirus JIT reference run at 48 kHz, stereo
24-bit PCM, 256-frame callbacks, 163,840 frames per condition. Notes start at
65,536 and stop at 131,072, velocity100. The steady window is 90,112–122,880.
Most cases use note69; tracking cases also use notes48/84. Measurements keep
offset0 and unity gain, with no gain, pitch, phase or alignment fitting.

| Paired investigations | Count |
| --- | ---: |
| Classic keyboard/coarse pitch | 20 |
| Classic wave identity, shape and pulse width | 18 |
| Wavetable identity, position, sharpness and pitch | 20 |
| Wave PWM width and internal detune | 12 |
| Grain/formant center, separation and internal detune | 20 |
| HyperSaw density and spread | 6 |
| Source2 encoded initial phase | 1 |

Both full-featured primary sources and all eight source models are covered.
This round keeps the separate third oscillator/sub/ring paths muted.

The frozen default exhibits 81 pairs where both engines change, four where
both are exact nulls, and 12 where the original changes while native does not.
All 12 missing responses are classic keyboard tracking. The four shared nulls
are separation controls in non-complex grain/formant modes, consistent with
their applicability. A non-null response proves a dependency, not waveform
equivalence. Repeated identical original/native input groups produce identical
WAV hashes; no nondeterministic output group was found.

## Recovered consumer and validation

The importer retained raw21/31, but generic classic DDS pitch ignored them.
The existing recovered source-pitch arithmetic gives the relative correction
`(mappedRaw−96)*(note−60)/32` semitones, with raw127 mapped to128. This follows
the original integer coordinate law, not fitted frequencies or gain ratios.

The new instance-local profile consumes it for imported classic/sine/saw/pulse
OSC1/2. Advanced wavetable/grain/HyperSaw, OSC3 and non-TI patches retain their
existing paths. It adds no Patch fields or parameter IDs. Enable it before
notes with `Engine::setTI2ClassicKeyfollow(true)` or append
`--ti2-classic-keyfollow 1` to `render-sequence`. Active-voice changes are rejected.

In the 24 separate original sine cases, previous pitch errors reach several
octaves; corrected frequencies differ by at most0.4223cent. Full stored-pitch
rounding, extreme clamps/attenuation, source phase and complete gain composition
remain separate limitations. See [the consumer evidence](ti2-classic-keyfollow.md).

Across the194 campaign conditions, the explicit profile changes12 native WAVs;
182 remain identical. Eight changed cases improve raw spectral RMSE and four
regress. There is no new source-test clipping. Spectral RMSE includes level and
weak-bin differences and is not a perceptual verdict. Near-cancellation PWM
conditions around−130dBFS remain in the CSV with their measured levels.

Native/CLI and comparison suites, real-time allocation checks, callback37/256,
serialization, profile lifecycle/default-off tests and ASan/UBSan pass. The
preserved consumer-only regression fails on the previous implementation. Final
default output is **byte-identical for all256 complete EDM presets**. Thirteen
explicit-profile full-preset WAVs and152 source-prefix WAVs reproduce the
initial experimental implementation exactly.

## Why the profile remains off

These release guards are separate from the requested effects/modulation-off
source comparison. They retain each complete preset and use notes48/55/60.

The key-only profile newly clips148 channel samples in bank02-patch118
(DRY DRUM), while its original reference is unclipped. Of the13 presets with
nondefault classic tracking, four spectral scores improve, four regress and
five WAVs remain unchanged. No new silence appears. This exposes remaining
gain/voice-composition incompatibility; no fitted attenuation, limiter or
preset-specific switch was introduced.

A predeclared global profile combines the correction with the independently
recovered section-volume law. It removes new clipping, but a fresh256-preset
guard worsens median spectral RMSE **22.69768685 → 23.28825481 dB**:29 improve,
120 regress and107 WAVs remain identical. Both profiles stay opt-in. These are
full-preset scores and must not be combined with source-only condition scores
or previous oscillator/filter banks.

## Firmware observation and remaining work

The third bootstrap investigator rebuilt a private NOP-to-DEBUG JIT observer
with explicit cache invalidation. A fresh full-preset positive control captures129 callbacks
and64 records while remaining golden-WAV exact with zero reported faults.
Strict source fixtures produce zero callbacks at that address. Its source-bus
role is therefore unproved; no generic pre-filter capture claim is made.
Instrumented observations are labeled separately from the unmodified reference.

Remaining priorities are validated default source-graph/quality selection,
classic single/coupled renderer integration, source2 fine-detune producer and
drift cadence, original grain/PWM initialization, phase/cache ownership, and
complete bus/VCA gain composition. Existing exact microkernels do not establish
these missing handoffs. The other oscillator chat confirmed ownership was free
at campaign start and received the final results. Its archived state was restored
after delivery.

## Artifacts

- [Measurements and provenance](ti2-source-isolation.json)
- [All194 condition rows](ti2-source-isolation.csv)
- [100-agent audit ledger](ti2-source-isolation-campaign.json)
- [Classic tracking evidence](ti2-classic-keyfollow.json)

The private audio browser is `private/source-isolation-20261220/index.html`,
with original, frozen-native and explicit-profile playback at original levels.
`comparison/plan_source_campaign.py`, `run_source_campaign_case.py`,
`audit_source_campaign.py`, `render_source_candidate.py` and
`report_source_campaign.py` reproduce the public measurements using the private
frozen inputs. Protocol tests prevent enabling effects/modulation or moving the
requested filter settings; CLI tests verify explicit/default profile behavior.

Firmware, waves, tables, program/RAM captures and audio remain private/ignored.
Native Virion processing never runs the original firmware or a DSP VM. This
campaign is neither MPC hardware capture nor complete TI2/EDM sound parity.
