# EDM advanced-source keyfollow fallback

The existing default-OFF keyfollow profile now corrects generic pitch for both imported primary sources, including wavetable, Wave PWM, grain/formant and HyperSaw. Previously the generic correction accepted only classic sources. Exact prepared pitch already handles raw keyfollow, but OSC2 exits that path when original fine26 or native detune is nonzero. Those advanced-source fallthroughs silently ignored raw31.

The change applies the recovered relative semitone correction before prepared pitch. The prepared frontend, its eligibility, source offsets and units are unchanged; eligible sources overwrite generic increments. No parameter/schema/default changes.

Actual worker `/root/edm002_pitch` tested twelve derivatives of three post-upgrade EDM programs: notes60/84 × raw31=96/64. Source2 model, waveform, width, coarse, fine and advanced controls were retained. Named mixer/FM/sync/OSC3/noise edits isolate source2. All111 processor-Off controls including Character282 were verified in original current-program readback, together with LPF1 type0/cutoff127/resonance0 and serial balance0. This open filter is not a physical bypass. Unison remains the original preset setting.

| EDM program | Source2 | Original fine26 | n84/key64 spectral RMSE before → after |
|---|---|---:|---:|
| bank01-patch012 Console KS | Wavetable | 50 | 57.7383 → 32.4934 dB |
| bank01-patch018 Pacific KS | HyperSaw | 77 | 38.5356 → 19.8656 dB |
| bank02-patch037 Leader | Grain/formant7 | 32 | 26.8909 → 18.4656 dB |

At note84, changing raw31 changes original audio in all three programs while the previous native implementation is exactly PCM-null. The correction restores native response. All center-note control edits are exact nulls in both implementations. Nine neutral/center native cases remain byte-identical. No gain, delay, phase or pitch fitting was used; metrics use offset0 and no normalization.

Six native guards using actual EDM derivatives prove fine0 prepared sources and source1 stay byte-identical across the change and across callback sizes37/256. The expanded unit test retains physical classic pitch, default-OFF/nonTI, serialization, lifecycle and allocation checks. Optional private oscillator/wave resources additionally exercise prepared overwrite and independent fine/detune fallthrough for all seven advanced modes on both primary sources.

The accompanying JSON records original provenance hashes, twelve case results and explicit limits. Remaining audio differences are substantial. This is a missing control consumer correction, with no full-bank, complete source parity, CPU or MPC claim.
