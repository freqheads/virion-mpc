# Corrected source-isolation baseline

All256 EDM presets have fresh original and native renders with OSC1 and OSC2
selected separately:512 pairs at note69/48k. Every newly executed original
current-program readback passes116 neutralization and54 source/shared checks,
including LFO1/2 user assignments and external input ring mix. An independent
audit also checks original state extraction, profiles, events and file hashes.
The [protocol correction](ti2-source-isolation-lfo-correction.md) explains why
the old111-control captures remain a separate residual-assignment cohort.

The native renderer contains `e4c28e7` and explicitly enables classic
keytracking, high-fine and classic base-pitch profiles; resident-wave remains
Off. This is a frozen comparison configuration, not a change to engine or MPC
defaults. OSC3/sub/noise/FM/sync/ring and outgoing modulation are disabled;
LPF1 is type0/cutoff127/resonance0, with a flat amplitude gate. Filter/VCA,
mixer and output stages remain, so this is a practical near-bypass.

| Full-render measurement | Corrected baseline |
| --- | ---: |
| Source selections |512|
| Median raw spectral RMSE |13.388033dB|
| Median absolute level difference |0.591550dB|
| Median envelope RMSE |0.00604068|
| Original/native clipped conditions |57 /0|
| Original/native exact-zero conditions |0 /24|

These are measurements, not matching criteria or an improvement over the
different old cohort. Exact-zero counts also do not establish audibility:
many original residuals are below−130dBFS, while some full-render discrepancies
are dominated by startup transients or DC. The [scalar report](ti2-source-isolation-neutral-baseline.json)
retains mode groups and full/steady details for those conditions. No cases,
startup samples or clipped references were removed; no audio gain, pitch,
phase or delay was fitted.

Functional shape, pitch, phase behavior and response to controls remain the
objective. This corrected baseline supports the remaining investigators;
it is not a claim that all generators match.
