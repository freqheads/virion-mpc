# EDM source isolation with keytracking enabled

This investigation retains the actual sound-generation settings from all 256 EDM programs and measures OSC1 and OSC2 separately: 512 configurations. All eight original source modes occur in this bank. It does not replace the presets with a generic oscillator fixture. The comparison is between the native engine and the frozen OSTirus TI2 firmware renderer; no hardware-equivalence claim is made.

The source endpoint retains the selected model, waveform, position, pulse width, coarse/fine tuning, keytracking, grain/formant and HyperSaw parameters. It retains preset phase, transpose, tempo, pan and source/master level settings. Unison controls504–507 are zero, isolating a singleton. OSC3, sub, noise, ring, FM and sync are disabled for this experiment. All 111 modulation/effect isolation controls, including Character raw282, and all 54 source/shared controls are verified against the original renderer's post-load current-program readback. The reference and native renderer use the same final program. Extended SysEx indexing uses payload index+10 above255.

Scope erratum from the round2 protocol audit: the first published revision incorrectly said preset unison was retained. The actual staged controls and original readbacks always enforced singleton settings504–507=0. This corrects the description; the original audio, measurements and provenance are unchanged.

Filter1 uses low pass, cutoff127 and resonance0; serial balance0 excludes Filter2's output. This is the requested practical near-bypass, not a physical bypass. Filter1, VCA, pan/master and source-mixer behavior remain in the signal path. The amplitude envelope is a flat gate; envelope/LFO/matrix destinations and external modulation are neutralized. Internal state machines need not stop running to make their modulation inaudible. Every native render explicitly enables `--ti2-classic-keyfollow 1`, including the baseline and candidate. The existing instance option remains default OFF outside this experiment.

All renders use48kHz,256-frame blocks, note69/velocity100, with note-on at65536 and note-off at131072 in163840 frames. The primary steady window is90112–122880. Scores use offset0 and no normalization, gain/phase/delay fitting, or reference-dependent per-preset switches. Full-render and steady scores are distinct; the former include startup and release. All-bin spectral error is a diagnostic, not a perceptual verdict. Undefined spectral measurements and silent cells are counted explicitly.

## Separate fixed monitor experiment

A second, independently rendered 512-cell cohort uses the same source configurations and protocol, with pan10=64, source gain36=64 and master volume91=64 in **both** renderers. All other selected source and shared parameters remain unchanged. These are explicit MIDI controls, not post-render level normalization. This supplementary cohort is kept separate from the original-level bank and does not replace inconvenient results in it.

| Steady-window measure | Original preset levels | Fixed monitor controls |
|---|---:|---:|
| Configurations |512|512|
| Defined spectral measurements |499|512|
| Median spectral error, baseline/candidate |31.270522 /31.270522dB|32.550473 /32.550473dB|
| Median envelope RMSE, baseline/candidate |.009020934 /.009020934|.000785892 /.000785892|
| Reference silent cells |13|0|
| Native silent cells |24|0|
| Clipped cells, either renderer |0|0|

The fixed monitor experiment has a median native/reference level delta of−.049355dB, despite substantial spectral differences. Similar loudness does not establish source equivalence. The original-level silent cells remain in its report; the fixed monitor experiment does not retrospectively explain every silent cell's cause.

Mode coverage across both primary sources is: Classic361, HyperSaw53, Wavetable42, WavePWM7, Grain4=2, Grain5=20, Formant6=7 and Formant7=20. See the JSON report for exact numeric mode IDs and per-mode scores.

## Implemented control-consumer correction

The default-OFF keyfollow option previously corrected only classic generic sources. Advanced OSC2 sources leave the exact prepared-pitch frontend when original fine26 or native detune is nonzero, and this generic fallthrough silently ignored their retained keytracking. The correction applies the existing relative keyfollow law to both primary generic pitch inputs before prepared pitch; eligible prepared sources still overwrite that input exactly once. The exact-pitch guard, raw source offsets, tables and parameter schema are unchanged.

Worker002's twelve independently readback-verified actual-EDM derivatives establish a response where the old native implementation was PCM-null: Console KS wavetable, Pacific KS HyperSaw, and Leader grain/formant. At note84/key64, spectral error changes57.738→32.493,38.536→19.866 and26.891→18.466dB respectively. Center-note controls remain exact nulls. These are explicit keytracking interventions, distinct from the unchanged source settings in the main bank.

In each512-cell bank at note69, exactly one native WAV changes: bank02-patch052 OSC2. Original-level spectral error improves7.550083→.694619dB; fixed-monitor error improves7.550322→.695118dB. The other511 WAVs in each cohort are byte-identical. No new clipped cells occur. The aggregate medians do not improve; this is a bounded missing-consumer fix, not full source parity or a general bank improvement.

## Executed firmware signal paths

Worker003 used independently built private JIT observers and separate untouched golden runs. Only verified original NOPs were replaced in private runtime program memory, with JIT cache invalidation. Shared firmware, reference binaries and emulator sources were not changed. Callback PCs are delayed; they must not be described as exact-instruction captures or arbitrary audio-buffer taps.

The first bounded cohort establishes375/375 stored OSC2 pitch words and375/375 drift operand words in actual EDM wavetable/grain profiles. With live coefficient c, multiplier m, modulator u, drift d and Q=2^24:

```
a = 2*c*m
w = floor(a/Q)
pitch2 = pitch1 + coarseDelta + floor((a + 2*w*(u+d))/Q)
```

That cohort uses explicitly neutral shared controls and is separate from the source-preserving bank. A subsequent six-cell source-preserving cohort independently matches225 live noteScale operands to the existing native function, including nonneutral original transpose and phase. Across these two cohorts,26 instrumented WAVs are byte-identical to separate golden runs.

A further six-cell source-preserving attenuation followup has12/12 observer/golden WAV nulls,192/192 exact existing-native gain-pair matches and384 fractional attenuation-bound checks. One high-pitch case has zero recovered attenuation and only a−132.17dBFS reference residual. This helps bound legitimate source attenuation; it does not justify suppressing unmatched outputs or injecting guessed residuals. The upstream producer, complete drift lifecycle and later audio-vector scheduling remain incompletely proven. No fine-pitch guard expansion or fitted gain was introduced from these traces.

The100 actual investigator identities, distinct from planned tasks or repeated renders, are audited in the JSON campaign ledger. Three bootstrap investigators cover protocol/inventory, keytracking consumers and executed firmware paths;97 investigators each render and inspect an actual-EDM counterfactual pair. Reports retain original/native nulls, non-null mismatches, extremely low-level cases, readbacks and fault diagnostics. Worker reports are not counted as independent full-bank parity fixes.

The candidate replays all194 paired conditions with keytracking still ON. Three previously missing native responses are restored in workers037/052/077. Their altered conditions improve44.627→27.412,43.663→33.208 and36.730→18.150dB spectral error respectively. The other191 native WAVs are byte-identical; no condition regresses and no new clipping occurs. The190 defined spectral scores have median29.858952→29.612693dB. These are the preselected intervention conditions, not the512 unchanged-preset bank; their improvement must not be presented as the main bank's median changing.

## Filter coloration and interpretation

No filter compensation has been applied to these results. A separately measured, linear, time-invariant transfer response could support regularized inverse filtering or transfer-domain comparison. That requires independently known input and output, phase as well as magnitude, and checks at multiple levels. An output-only comparison cannot uniquely distinguish oscillator differences from filter coloration. Saturation and other nonlinearities cannot generally be removed with one transfer function. A validated pre-filter audio tap would give a stronger direct source comparison; the pitch observers above are not such a tap. Any compensated scores should remain supplementary to these raw results.

## Validation and reproduction

Native/CLI and comparison suites pass, including the new actual-EDM protocol regression. The expanded keyfollow test passes ASan/UBSan with the private oscillator/wave pair, all seven advanced modes on both sources, prepared overwrite/fine/detune guards, callback partitions37/256, lifecycle, serialization and allocation checks. Firmware/resources, full programs, tables, snapshots and audio remain private and ignored. No MPC install or CPU benchmark was performed in this pass.

Given the frozen private directory, use comparison Python:

```
python comparison/run_edm_source_bank.py --base PRIVATE_BASE
python comparison/run_edm_source_bank.py --base PRIVATE_BASE --neutral-monitor
python comparison/render_edm_source_candidate.py --base PRIVATE_BASE --renderer CANDIDATE --group baseline --output PRIVATE_BASE/candidate-baseline
python comparison/render_edm_source_candidate.py --base PRIVATE_BASE --renderer CANDIDATE --group neutral-monitor --output PRIVATE_BASE/candidate-neutral-monitor
python comparison/report_edm_source_campaign.py --base PRIVATE_BASE --output REPORT.json
```

The archived harness hashes describe the code that actually generated the frozen banks. The current public bank entry point additionally exposes the previously private fixed-monitor runner through `--neutral-monitor`. The report fails on changed WAVs, mismatched readbacks, disabled keytracking, duplicate investigator identities or missing reports. Old synthetic-source and oscillator/filter-only campaign metrics are separate cohorts and are not substituted here. The other Virion DSP chat was archived at coordination time; its previous ownership constraints and reports remain preserved.
