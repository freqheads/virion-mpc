# EDM bank release lifecycle audit

The two checked-in EDM banks contain 256 presets. Their largest unmodulated AMP
release value is 95/127, in bank 1 preset 114, **Aiyn**. Bank 2 preset 26,
**DisasterMH**, uses 93/127. No preset selects Hold key mode.

The native envelope model and the portable fallback have different time laws.
The fallback maps these two values to approximately 1.420 and 1.218 seconds.
Those numbers must not be used to predict resource-backed TI2 envelope duration.

Using the previously supplied TI2 OS 5.1.7.00 envelope data, the earlier recovered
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

These envelope-model measurements use a one-second note. Matrix release
modulation, note duration, sustain slope, velocity and playback configuration
can change results. Both 20-second cases terminate in the earlier model when
the high word reaches zero and the interpolation ramp finishes.

## Recovered amplitude release retirement

The table above records the earlier native model, which kept voices active
until the AMP envelope's high word reached zero. For DisasterMH, a calibrated
OsTIrus capture of note 60 at velocity 100 held for one second remained audible
through a long release. The last AMP and output-target updates for that note
occurred 12.724 seconds after note-off, at envelope high word 256. The PCM
became exactly silent at 13.008 seconds. The AMP recurrence requires another
13 control updates to drop below 256, and none were observed. A DisasterMH
contrast with AMP Release 64 and a separate stock Aiyn capture ended at the
same high word. The observer captures reproduced the untouched PCM exactly.
The traces cover AMP processing and the mixer output. A physical TI2
allocator's internal free-slot state remains unobserved.

Virion now completes its 16-sample ramp to zero once a released recovered AMP
envelope reaches high word 256. DisasterMH's tested single-note slot becomes
available after 12.725 seconds. The first output change is 12.725 seconds after
note-off and the peak difference is −106.43 dBFS. In a separate 16-note replay,
the previous implementation still occupies all 16 slots after 14 seconds.
The updated engine accepts the next note at that point without replacing a voice.
Four successive four-note chords played a quarter-second apart can still fill
all 16 slots while the intended releases are sounding.

`Engine::activeVoices()` counts active AMP envelopes. Reverb and delay run after
voice summation and can remain audible with zero active voices. A long filter
release alone cannot retain a voice after its AMP envelope finishes. The new
key-mode regression test explicitly checks that an audible delay tail continues
after the active voice count reaches zero.

The retirement level is separate from the saved Release setting and its
coefficient. Filter and portable envelopes retire at their own terminal levels.
The early retirement applies to voices without shared effects or arpeggiator
matrix routes. A released voice can still supply those routes while a wet tail
or arpeggiated sequence is audible. On Droplet, an unrestricted retirement
changed the wet tail. Removing the three effects routes reduced that difference
from −47.78 to below −125 dBFS across the tested Unison counts.
Private firmware and lookup data stay local.
