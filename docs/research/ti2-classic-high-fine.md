# Functional classic high-fine interval

Enabling both `--ti2-classic-pitch 1` and `--ti2-high-fine-pitch 1`, alongside
`--ti2-classic-keyfollow 1` and the original resources, now replaces the
approximate fine interval for eligible ordinary classic OSC2 sources. Both
profiles remain instance-only and default Off. No preset field, MPC default,
parameter ID or resource format changes.

The adapter uses the recovered source-coordinate difference with and without
fine tuning:4096 units per semitone. It removes the native cents interval
already in the generic DDS increment and applies the recovered interval after
the classic base correction. It uses neither the advanced oscillator's clock
converter nor an audio-fitted frequency correction.

The guard requires48kHz, singleton unison, no coupled source/FM/sync, unchanged
raw fine versus native detune, no dynamic pitch offsets, and saturated base
and high-fine attenuation. The recovered coefficient must exceed0x300000;
fine0 is an exact identity. Lower-fine D-operand evolution and nonsaturated
classic attenuation remain unsupported by this adapter. Advanced generators
keep their existing paths.

Eight fresh corrected116-control conditions use the actual EDM01-033 OSC2
Saw, fixed phase1, notes57/81 and fine0/98/99/127. The six nonzero-fine cases
reduce absolute fundamental-frequency error from48.30–62.72 cents to at most
0.431 cents. Both fine0 cases remain byte-identical to their baseline. Existing
qualified original working-word/consumer captures support the bounded source
arithmetic; these new endpoint measurements do not establish identical source
sample stepping, waveform shape, amplitude or phase lifecycle.

The complete [corrected512-source cohort](ti2-source-isolation-neutral-baseline.md)
uses freshly executed original controls and compares the same inputs/resources
before and after this interval adapter:

| Measurement | Baseline | High-fine adapter |
| --- | ---: | ---: |
| Median raw full-render spectral RMSE |13.388033dB|13.137892dB|
| Native clipped conditions |0|0|
| Native exact-zero conditions |24|24|

Only nine ordinary classic OSC2 WAVs change; all nine improve on this raw
spectral metric. The other503 are byte-identical, including every OSC1-selected
case and all151 advanced-generator conditions. No gain, pitch, phase or delay
was fitted, and no clipped or silent condition was excluded. Full/steady
measurement details and absolute levels remain in private receipts; the
[scalar report](ti2-classic-high-fine.json) records results and provenance.

A separate512-case replay with classic-pitch disabled is byte-identical to
the previous native baseline. Strict native/CLI/comparison suites and authored
helper tests pass. Eight actual-resource ASan/UBSan renders reproduce optimized
audio; four actual-resource block1/37 comparisons reproduce block256 audio.
This is a tested opt-in pitch improvement, not complete generator parity or
an MPC build/deployment claim.

Integration with GitHub main's DSP Lab migration and source-directory
organization passes native/CLI/comparison, source-packet and firmware-tool
checks. All44 DSP headers remain byte-identical; the merged renderer reproduces
all512 candidate WAVs and the pinned shared metric reproduces all512 frozen
comparison dictionaries exactly. Historical paths in old receipts remain
unchanged; current native tools now live under `scripts/`.
