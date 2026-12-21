# Corrected isolated-source section-gain trial

The existing default-Off section-gain profile was retested across all512
corrected116-control source conditions, using the same improved classic
fine-pitch build, inputs and original recordings. No engine code, preset
selection, normalization or fitted correction changed for this trial.

| Full-render measurement | Profile Off | Profile On |
| --- | ---: | ---: |
| Median absolute level difference |0.591550dB|0.057145dB|
| Median raw spectral RMSE |13.137892dB|13.851334dB|
| Native clipped conditions |0|0|
| Native exact-zero conditions |24|24|

The level measurement improves substantially, while the raw spectral metric
improves24 conditions and worsens266;222 WAVs remain byte-identical. These
measurements support different component conclusions. They do not establish
complete waveform equivalence or justify a default change. The profile stays
Off; phase, source shape and downstream coloration remain unresolved.

The [scalar receipt](ti2-isolated-section-gain-trial.json) preserves the mixed
result. Earlier full-patch and residual-assignment trials remain separate
cohorts; this result does not supersede their actual measured outcomes.
