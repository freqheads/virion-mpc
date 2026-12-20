# Main-based EDM source campaign, round2

Baseline `f7c9bf6` contains the preceding source-keytracking correction and all earlier merged native/MPC work. A fresh build from its archived source reproduces all512 native source WAVs from the corrected baseline byte-for-byte. The new campaign therefore does not fall back to the earlier, uncorrected native renderer.

The audited ledger contains100 actual unique investigators: three bootstrap investigations and97 paired actual-EDM source investigations,194 conditions. Same-identity followups are additional evidence, not additional agents. Source selection is stratified32 Classic,13 HyperSaw,17 Wavetable,7 WavePWM,2 Grain4,10 Grain5,6 Formant6 and10 Formant7. Within each mode the prior fixed-monitor spectral discrepancies determine priority. This is a diagnostic cohort, not an unbiased bank aggregate.

Each condition uses one selected primary oscillator, OSC3/sub/noise/ring/FM/sync disabled, mix balance0 for OSC1 or127 for OSC2, and singleton unison504–507=0. The selected actual-EDM model, tuning, wave/grain parameters and declared shared controls remain intact except the explicit counterfactual. Filter1 is low-pass/type0, cutoff127 and resonance0, with serial balance0. All111 isolation controls, including Character282, plus54 source/shared controls are checked against newly executed original current-program readback. Setter times/addresses are constant across a pair; final512-byte programs differ only at declared edited fields. Every native baseline and candidate enables keytracking. Notes57/81 and wave-ID, local grain detune, phase and fine-pitch interventions distinguish this cohort from earlier rounds.

This endpoint retains Filter1, VCA, source mixing and output stages. It is not a physical filter bypass or a pre-filter source tap. Raw comparisons use offset0 and no normalization, fitted gain, pitch, phase or delay. The protocol audit corrected an older report's inaccurate claim that preset unison was retained; actual old/new readbacks enforced singleton settings throughout.

## What the investigators found

Of97 interventions,88 affect both engines, six affect only the original and three are null in both. A null can be legitimate: one case clamps coarse112→119, another grain mode does not consume its local detune, and one source is muted by its retained level. Similar RMS or a non-null response does not establish waveform equality. These194 conditions have192 defined steady spectral scores, median50.414899dB, two silent steady cells in each engine and no clipped cells. These scores must not replace the full512-source bank's scores.

The original-only controls include raw163 changes on generic classic paths. Raw163 also affects allocation-dependent pitch; these observations do not prove that a pure phase-offset adjustment alone would fix the audio. No guessed reset phase was installed.

Bootstrap003 recovered the executed note-on producer of the OSC2 fine-stage operand pair. Four preserved EDM cells yield12 observer/golden WAV nulls, eight attributed producer callbacks and150 stable downstream handoffs. A further fine63 cohort yields six golden nulls,75 exact pitch/drift matches and73 exact scheduled drift updates. It exposes a fractional shift nuance, but does not close initial drift seeding or the whole lower-fine lifecycle. Existing lower-fine eligibility remains unchanged.

## Added opt-in high-fine pitch path

The executed branch with fine coefficient greater than`0x300000` disables the unresolved D operand. A further four preserved EDM fixtures verify132/132 native pitch and attenuation words from raw note/allocation/transpose/coarse/key/fine inputs. Thirty-three unsaturated attenuation cases distinguish the full accumulator calculation from word-only rounding: a representative attenuation is802823, while truncating first produces802880. The helper preserves every source1 field and reproduces the entire old frame at fine0.

`Engine::setTI2HighFinePitch` and renderer flag`--ti2-high-fine-pitch 0|1` expose this **default-OFF, instance-local** comparison path. It requires loaded48k raw-pitch resources and keytracking enabled. Effective adaptation is limited to tested HyperSaw and plain wavetable OSC2 modes, a singleton, the imported fine-detune value, no extra pitch offsets, FM, sync or coupled source kernel, and fine0 or the proved high-coefficient branch. PWM/grain and lower nonzero fine remain guarded. No Patch fields, parameter IDs or MPC snapshot layout change. Returned attenuation is verified control evidence; this patch connects pitch, not an independently recovered complete advanced-source gain stage.

The512-source replay uses the existing frozen original EDM references and the same resource cohort, at note69. It is separate from the new194-condition live-reference investigation.

| Changed OSC2 source | Spectral error before→after, dB |
| --- | ---: |
| bank02-patch052 | .694619→.174857 |
| bank02-patch097 |26.628643→19.939668|
| bank02-patch102 |17.257874→6.484520|
| bank02-patch103 |33.137394→23.614372|
| bank02-patch108 |21.968625→12.841294|

Exactly these five cells change;507 are byte-identical. All five improve, with no new clipping. The512-case median remains31.270522dB. All512 default-OFF WAVs remain byte-identical. In the new194-condition cohort only worker046's two conditions change, both improve, and the previously missing raw163 response is restored;192 WAVs are byte-identical and no new clipping occurs. This is a targeted pitch correction, not exact generator/audio parity.

## Gain experiment kept private

Bootstrap002 adds128 exact source2 gain pairs at fresh notes57/81, plus a separately traced source1 caller with128 exact gain pairs at notes57/81/105/117. Observer WAVs equal untouched goldens and readbacks/fault checks pass. A private classic-only gain adapter restores the original high-note silence and improves some level/envelope measures, but worsens spectral error. Its194-condition trial changes two conditions and worsens both. It was not integrated; no fitted gain or guessed seed was used.

## Validation and limits

Native/CLI and comparison suites pass. Private-resource tests exercise fine0/63/99/107/127, supported and excluded modes, extra detune, source1 invariance, callback sizes37/256, lifecycle, stale HyperSaw metadata and allocation-free rendering. ASan/UBSan checks run with the actual local oscillator/wave resource pair. Seventeen final public-CLI controls reproduce the frozen prototype WAVs: the five changed cells ON/OFF and seven excluded/unchanged controls ON. The512 bank receipts belong to the frozen prototype; this final public-binary corroboration is separately identified rather than relabeled as another512 run. An independent code review found no blocking integration issue.

The JSON report includes the100-identity ledger,194 conditions, hashes, full/steady measures, bank deltas and both candidate trials. Firmware, extracted tables/snapshots, audio and raw private observer artifacts remain ignored. No MPC install, app restart or CPU benchmark occurred. Complete classic, wavetable and granular sample equality remains an objective; the current audio does not meet it.

Reproduce the audited report with the prepared private base:

```sh
python comparison/report_edm_source_round2.py --base PRIVATE_BASE --output REPORT.json
```

Virion-specific source recipes and numeric acceptance rules stay here. New reusable infrastructure must use/extend DSP Lab; frozen historical helper behavior is retained for comparability instead of silently substituting metrics midway through this campaign. The installed`$virion` skill covers usage, native/MPC build/install, that infrastructure boundary and comparison protocols.
