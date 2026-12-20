# Independent noise at the filter input

The TI2's raw36 oscillator-section gain does not multiply its independently
controlled noise source. Main d311c23 mistakenly applied that gain to the entire
source bus, which made noise-only/percussion patches silent at raw36zero.
This correction moves only noise outside the section-gain multiplication.
It preserves the existing oscillator/sub/OSC3/ring paths and source-sum
normalization; it does not claim those remaining gains match the TI2.

Campaign worker011 traced raw36's descriptor/handler at P:$4FC9A through $244
to oscillator coefficients at $4FCB1–B5 and sub scaling at $4FCC1–CE. Noise's
raw37 handler at $4FE8D uses $238 independently. Its consumer adds scaled noise
into the pre-filter sum at $4FE01–0A and $4FE27–2F. Other-chat oscillator and
unison research is separate. The exact raw36 gain lookup and OSC3/ring control
laws remain unverified; no three-point fitted gain curve was introduced.

An independent authored reference intervention confirms that sine alone at
raw36zero is silent, while adding raw37=64 noise produces −51.2705dBFS RMS
in the TI2 reference and silence in the baseline native engine. This is a
controlled probe, not a bank or hardware compatibility verdict. Noise coloration
and level still differ; the probe does not calibrate either.

## Paired full-bank results

All256 original source patches use the same calibrated Ostirus reference,
MIDI events and native resources, with zero offset and no normalization.
Firmware/reference/source/event/resource hashes and per-preset metrics are in
[the numeric report](ti2-noise-filter-ingress.json). A fixed206 development /
50 holdout split was recorded before integration.

| Metric | d311c23 baseline | Noise correction |
| --- | ---: | ---: |
| Median spectral magnitude error |25.06659dB|23.32939dB|
| Median envelope RMSE |0.07221210|0.07221210|
| Native-silent presets |8|2|
| Native-clipped presets |15|15|
| Holdout median spectral error |25.98673dB|25.98673dB|

Thirty spectral scores improve,39 regress and187 are unchanged. On the common
215-preset unclipped cohort, median spectral error is25.15833→24.01287dB.
The unchanged holdout median and per-preset regressions prevent a broad
generalization claim. Six previously silent presets regain output; two remain
silent, and their other missing signal paths require investigation.

The source-level test checks independent noise at section gains0/0.5/1. Existing
source behavior remains covered separately. Focused AddressSanitizer/
UndefinedBehaviorSanitizer checks pass. Firmware, disassembly, tables, snapshots
and audio stay private. This work corrects a verified routing error; whole-patch
Virion/Ostirus parity remains unfinished.
