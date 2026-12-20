# Recovered section coefficient, experimental audible adapter

The original oscillator-section coefficient is nonlinear below raw64 and saturates above that setting. Virion's existing raw/64 mapping keeps increasing. The new native integer helper matches all128 original setter calls; nine steady settings in the running TI2 engine also match at both observed snapshots. All nine observer renders remain byte-identical to the unmodified golden renderer, and all18 live logs pass the published emulator-fault guard.

The coefficient uses the same33-word curve already present in the user's envelope resource. No firmware or table data is embedded. The optional offline `ti2-section-gain-check` target can repeat the128 comparisons using an independently supplied program capture and envelope resource. Its interpreter backing-store/profiler initialization diagnostics are recorded separately from DSP memory faults; all calls return normally.

This coefficient is available in audible native DSP through `Engine::setTI2SectionGain(bool)`, an instance-local experimental switch that defaults off. The sequence renderer accepts `--ti2-section-gain 1` alongside `--ti2-envelopes`; the bank runner accepts `--section-gain 1` alongside `--envelope-library`. Explicit0 or omission retains the existing sound. No preset fields, MPC controls or parameter IDs change.

The adapter applies relative gain to OSC1/2 and sub. It preserves the independent noise path, the current OSC3/ring scaling, and the separate analog drive control. Its native source normalization, control smoothing, sub-consumer integer rounding and full downstream gain model remain approximations.

## Full EDM bank result

Same original SysEx/tempo,288000frames at48kHz per preset, offset0 and no normalization:

| Cohort | Presets | Baseline spectral median | Experimental median | Improve / regress / unchanged |
|---|---:|---:|---:|---:|
| All | 256 | 23.34796dB | 24.60600dB | 27 / 118 / 111 |
| Development | 206 | 22.89808dB | 23.51666dB | 22 / 98 / 86 |
| Holdout | 50 | 26.81898dB | 27.01135dB | 5 / 20 / 25 |

Higher error is worse. Clipped native presets fall from8 to6 with no new clipped preset; the two silent presets remain silent. The option stays **off by default** because spectral matching worsens on all three medians. These results do not identify which remaining stage causes the mismatch, and no fitted gain compensation was added.

A fresh final pair verifies all256 default WAVs byte-identical to the frozen integrated-main511d3c5 baseline, and all256 explicit experimental WAVs byte-identical to the initial trial. The final code also contains the later585fd72 main changes and the separate no-op patch fix. Resource hashes are recorded in the [numeric report](ti2-section-gain-integration.json); other research reports using different envelope/filter resource versions are distinct cohorts.

Native, CLI, comparison, allocation and callback tests pass, along with ASan/UBSan,383 MPC bindings,17 skin checks and19 native host checks. There was no paired CPU benchmark during the research workers.

This root follow-up is excluded from the100-agent count. Full TI2 sound equivalence remains unfinished.
