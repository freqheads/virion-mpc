# TI2 EDM preset fidelity

## Playback changes

- Imported TI presets now use the recovered wet and dry weights on the ordinary
  Classic Delay mode 1 return when the envelope resource is present. The
  existing delay taps, feedback and smoothing run as before. Eligibility uses
  the current smoothed Send, so a preset with an authored Send of zero can use
  the curve after live modulation. Tape, selective TI routing and Expanded
  Effects retain their own default behavior. The native renderer accepts
  `--ti2-effect-sends 0` to select the previous weights.
  [Send curve and scope](ti2-effect-send-profile.md)
- The imported TI Up/Down arp repeats each turn pitch for a single held note
  spanning octaves. With multiple held pitches it reverses directly. Controlled
  TI2 tests covered 24 cases across modern and legacy preset layouts. On
  DirtyBitKS, Werkish1 and Frippz MH, the corrected ordered pitch and velocity
  matched 440 comparable original note-ons across the held-note and chord
  captures. The old traversal had 108 pitch mismatches, all in the single-key
  captures. Eight original captures had an extra terminal onset. Event timing,
  gate lengths and transitions between held-note counts remain open.

## Full bank

The stock program settings and stored tempos were used for all 256 programs at
48 kHz and 256 frames per block. The archived calibrated reference fixture
plays notes 48, 55 and 60 at velocity 100 from sample 24,000 to 168,000 and
continues to sample 288,000. Metrics use the original frame origin and raw
levels. There is no gain, pitch or time fit. The Virion baseline is the installed
0.1.18 modulation and arp import source at `4fd61ac`.

| Virion playback | Median spectral magnitude RMSE | Presets with clips | Presets clipped only in Virion | Clipped samples |
| --- | ---: | ---: | ---: | ---: |
| Installed baseline | 19.41 dB | 17 | 14 | 87,818 |
| Recovered Classic Delay Send default | 18.63 dB | 23 | 20 | 168,386 |
| Recovered filter envelope only, separate comparison against the installed baseline | 17.26 dB | 18 | 15 | 90,421 |

The TI2 reference clips on 26 programs and has 43,722 clipped samples under
the same metric. All Virion programs were audible in each cohort.

The recovered Send changes 57 programs. Spectral error falls in 42 and rises
in 15. Elevate improves from 14.73 to 11.68 dB. Its original Send 80 probe
changes pre-echo level by about 0.005 dB against Send 0. The previous Virion
linear blend attenuates that region by 8.63 dB.

Clipping increases in ten programs, including six previously unclipped.
DLAY SAW goes from 3,090 to 63,233 clipped samples, with zero in the TI2
reference. The user approved enabling the recovered Send with that headroom
issue open. All 256 default WAVs match the earlier Send-on renders byte for
byte, and all 256 explicit Send-off WAVs match the installed baseline for this
chord fixture.

The optional filter envelope improves spectral error in 129 programs, raises
it in 62 and leaves 65 unchanged. The median paired change is −0.0015 dB.
Clipping increases in eight programs, including two previously unclipped,
and clears in one. Elevate's spectral error rises to 30.35 dB in this
full-patch cohort. The filter-envelope setting remains opt-in.

## Distortion and headroom

For four presets with large level gaps, the diagnostic changed only FX
Distortion Type to Off in both engines. It ran with authored effect settings
and again with the Delay and Reverb sends at zero. The untreated WAVs reproduced
the sealed controls byte for byte. Every TI2 capture completed both memory
mappings without DSP faults. Complete version-12 readback matched the expected
program with only the declared Distortion Type change within each pair.
The authored-run manifest's type label was initially zero for its baseline
rows. The archived correction reads the selector from the sealed inputs.

| Program | TI2 distortion type | Virion minus TI2 held level, sends zero | Same gap with distortion off | Virion clipped samples, authored sends | Same count with distortion off |
| --- | --- | ---: | ---: | ---: | ---: |
| DLAY SAW | High Pass | +16.66 dB | +0.09 dB | 63,233 | 0 |
| Squashy | Light | +8.66 dB | −3.08 dB | 11,807 | 0 |
| WhinePadBB | Rectifier | +15.51 dB | −4.88 dB | 1,381 | 0 |
| Flood | Wide | +8.41 dB | −1.33 dB | 5,394 | 0 |

The held window spans samples 72,000 through 167,999. The paired control
demonstrates that these four overloads depend on the active distortion stage
under the test settings. Virion's legacy stage uses the same normalized tanh
for all four types. TI2 switches among distinct types with different effects
on level. The authored distortion settings remain intact in playback. A
correction needs per-type transfer and control measurements.

## Build and verification

The native and comparison suites passed. The MPC SDK built native, ARM32 and
ARM64 libraries. Package validation reported zero errors and warnings. The
compact host reported 18 passing checks and zero failures. Its 1,415
reserved-parameter empty-name warnings and its saved-chunk round-trip warning
matched the baseline. The adapter validated all 256 factory states and note-on
outputs against the full setter path and verified the factory arp imports.
These results cover local builds and simulation. MPC playback and listening
acceptance remain unverified.

## Investigation coverage

All 100 distinct investigators completed. The count includes nine direct
investigators and 91 launched by the coordinator. The coordinator is excluded.
Sixty-four reviewers covered four EDM presets each, assigning every preset
exactly once. The remaining investigators reviewed mechanisms, tested scoped
interventions or audited measurements and receipts. The final audit verified
investigator identities, receipt hashes, preset coverage and both distortion
comparisons.

The private campaign ledger, per-program metrics, readbacks and build receipts
are under `private/edm-sonic-parity-100/`. The playback changes are in
`48fe389c31b9eeec3eefa68addeebc8e8d02b27e`.
