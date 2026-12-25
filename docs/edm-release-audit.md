# EDM bank release lifecycle audit

The two checked-in EDM banks contain 256 presets. Their largest unmodulated AMP
release value is 95/127, in bank 1 preset 114, **Aiyn**. Bank 2 preset 26,
**DisasterMH**, uses 93/127. No preset selects Hold key mode.

The native envelope model and the portable fallback have different time laws.
The fallback maps these two values to approximately 1.420 and 1.218 seconds.
Those numbers must not be used to predict resource-backed TI2 envelope duration.

Using the previously supplied TI2 OS 5.1.7.00 envelope data, the current recovered
`AudibleEnvelope` model, 48 kHz, a one-second note, no live parameter edits and no
matrix modulation gives:

| Preset | AMP release raw | Envelope level at note-off | Time to voice retirement | Time to 80 dB below note-off level |
| --- | --- | --- | --- | --- |
| 1:114 Aiyn | 95 | 0.357628 | 20.664 s | 12.288 s |
| 2:026 DisasterMH | 93 | 1.000000 | 20.222 s | 11.275 s |
| 1:056 AerosyncBC | 89 | 0.957855 | 16.960 s | 9.481 s |
| 2:086 CYCLE | 89 | 0.992188 | 16.997 s | 9.481 s |
| 2:098 Spacious 1 | 88 | 0.903147 | 16.208 s | 9.092 s |
| 1:055 Landing BB | 88 | 0.537415 | 15.695 s | 9.093 s |

These are envelope-model measurements, **not recordings of the TI2** and not
complete preset renders. Matrix release modulation, note duration, sustain
slope, velocity and playback configuration can change results. The recovered
model retires at zero high word after its interpolation ramp. Whether the TI2
uses an earlier voice-allocation threshold is not established by this audit.
Both 20-second cases terminate in the model; this test does not reproduce a
permanently stuck voice.

`Engine::activeVoices()` counts active AMP envelopes. Reverb and delay run after
voice summation and can remain audible with zero active voices. A long filter
release alone cannot retain a voice after its AMP envelope finishes. The new
key-mode regression test explicitly checks that an audible delay tail continues
after the active voice count reaches zero.

The audit does not justify shortening release or introducing an arbitrary
silence threshold. An exact TI2 comparison should measure both dry amplitude
and voice allocation after note-off, with sustain and arpeggiation disabled,
then repeat with the original matrix and effects restored. Private firmware
and lookup data are excluded from the repository.
