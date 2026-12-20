# Final full-patch bank after legacy normalization

All256 original EDM patches were rendered with source1b95cb8, the same original TI2 references, MIDI, tempo and frozen five resources as baseline511d3c5. 48kHz/288000frames/block256/offset0, no normalization or fitting. Experimental section-gain and unison-mix profiles remain off.

| Stage | Median spectral error | Median envelope RMSE | Native clipped presets | Native silent |
|---|---:|---:|---:|---:|
| Frozen baseline |23.34796245dB|.07190971|8|2|
| Corrected serial routing, old import |21.40975033dB|.07313198|9|2|
| Routing plus legacy unison normalization |22.69768685dB|.07190971|8|2|

The final stage improves48 presets, regresses50 and leaves158 WAVs byte-identical to baseline. There are no newly clipped presets relative to baseline; the routing-only single-sample false clip is removed. Bank01-patch079 andbank02-patch124 remain silent natively.

Against the routing-only candidate, normalization improves11, regresses43 and leaves202 WAVs unchanged. The importer now agrees with observed firmware unison-field relocation, but other gain, scheduling and modulation differences prevent the additional voices from matching the original sound. No compensating gain or seed was fitted.

These are native CLI48k measurements, separate from the MPC resource/timing integration and the other chat oscillator/filter-only ablation. The numeric report retains all256 paired metrics, waveform hashes and exact resource/reference provenance. Complete TI2/EDM audio parity remains unfinished.
