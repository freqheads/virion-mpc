# Joint full-patch routing validation

At source38a3f78, all256 original EDM patches were rendered against the same frozen TI2 references and five resources as511d3c5. 48kHz,288000frames,block256,offset0; no normalization or fitting. This predates the independently discovered legacy v9/v10 unison-field migration.

Median spectral error improves23.34796245→21.40975033dB:40 improve,10 regress,206 WAVs byte-identical. Median envelope RMSE worsens.07190971→.07313198. Native clipped presets increase8→9:bank02-patch096 adds one clipped sample although its reference is unclipped. Both native silent presets remain(bank01-patch079,bank02-patch124).

Worst spectral regressions arebank01-patch098(+10.28357dB) and082(+9.67296dB). The serial-zero correction has separate original static-routing evidence; whole-patch behavior still exposes unresolved gain, modulation and effect interactions. No arbitrary compensation was added.

This is a full-patch native CLI cohort, separate from the other chat oscillator/filter-only ablation and from the new MPC44.1kHz integration. The latter has functional/resource/timing tests, not a new TI2 audio parity claim. See the numeric report for all256 paired metrics and hashes.
