# Section and unison gain interaction

This root follow-up tested four predeclared combinations using the same256 original EDM patches, MIDI fixture, tempo and resources. It adds no independent agent to the301–400 campaign. No output normalization, delay/pitch fit or measured gain compensation is used.

The unison adapter is enabled only for the75 two-, three- and four-voice patches in its earlier controlled scope. The remaining181 presets are byte-identical to their respective unison-disabled baseline: ordinary default for the unison-only trial, section-gain-only for the combined trial.

| Profile | All256 median spectral error | Fixed50 holdout median | Native clipped presets | Improve / regress / unchanged vs default |
|---|---:|---:|---:|---:|
| Default | 23.34796dB | 26.81898dB | 8 | 0 / 0 / 256 |
| Section only | 24.60600dB | 27.01135dB | 6 | 27 / 118 / 111 |
| Unison only | 21.86835dB | 22.74394dB | 10 | 63 / 12 / 181 |
| Combined | 22.72941dB | 23.90239dB | 7 | 83 / 86 / 87 |

Lower error is better. The combined trial adds no newly clipped preset and removes one existing native clip. Unison alone newly clips bank02-patch012 and038; only038 is unclipped in the reference. Lower clipping alone is not a compatibility verdict.

The combined result is useful evidence of interacting level stages, but86 presets regress and87 remain unchanged. Both switches stay off by default. The current source/bus normalization, arbitrary source scheduling and renderer selection are not fully recovered; these aggregate numbers do not establish near-identical TI2 sound.

The fixed holdout split has been examined in previous research and is not a new blind test. All four results, cohort details and hashes are retained in the [numeric report](ti2-source-gain-factorial.json). These full-patch measurements are separate from the other chat's oscillator/filter-only ablation.
