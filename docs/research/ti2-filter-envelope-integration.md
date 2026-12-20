# Experimental recovered filter envelope

Virion now offers an opt-in raw TI2 filter-envelope adapter. SysEx imports retain
its attack, decay, sustain and release bytes, and reuse the existing sustain-slope
field. The mode defaults off: the controlled full-bank trial improves aggregate
error but creates three clipping regressions. Existing presets keep their legacy
filter envelope unless this mode is explicitly enabled.

The narrowly ported helpers come from oscillator-chat commit0249e1d, with local
verification against the pinned firmware/reference. Filter attack differs from
amplitude attack: it preserves fractional falling-lookup arithmetic and its
quadratic correction. Filter sustain expands linearly with a small floor; attack
targets full signed Q23 scale, rather than the amplitude target127/128. Ordinary
sustain slope supports falling and rising targets. No firmware executes in the
native audio callback; private extracted resources remain required.

Fresh setter verification matches1280/1280 words across all128 settings, five
stages and both44.1/48kHz scale constants. An archived live capture replay matches
1024 state/stage entries. This replay is not a fresh live event-timing capture.
The16-sample, shift2 adapter, interpolation, event-grid alignment, initialization,
marker stages, voice retirement and full depth/cutoff transfer remain incompletely
verified. Correct setter/kernel arithmetic does not establish complete voice parity.

## Paired EDM bank trial

The trial uses all256 original SysEx patches,48kHz,256-frame host blocks and a
six-second shared MIDI fixture, with offset0 and no normalization or gain/pitch
fitting. The206 development/50 holdout split predates integration. Original bank
tempo is preserved; no converted-preset override is used. The
[numeric report](ti2-filter-envelope-integration.json) records source, renderer,
reference, event and resource hashes, paired per-preset results and cohort metrics.

| Metric | d311 baseline | Noise fix, default | Noise + experimental envelope |
| --- | ---: | ---: | ---: |
| Median spectral error, dB |25.06659|23.32939|21.24764|
| Median envelope RMSE |0.07221210|0.07221210|0.07001682|
| Silent native presets |8|2|2|
| Clipped native presets |15|15|17|
| Holdout median spectral error, dB |25.98673|25.98673|24.31547|

Against baseline, the combined experiment improves119 spectral scores, regresses79
and leaves58 unchanged. New clips occur in bank01 patches025,047 and116; all three
reference renders are unclipped. Patch106 stops clipping. These regressions rule
out enabling this mode automatically. The combined results include the separate
noise-routing correction and must not all be attributed to the envelope adapter.

A fresh final renderer reproduced all256 default WAVs byte-for-byte against the
noise-only candidate and all256 opt-in WAVs against the experimental candidate.
Reference, source SysEx, events and resource hashes agree across replays.

## Controls and verification

The engine adds five serialized fields: an enable flag and raw attack, decay,
sustain and release. The existing slope field and MPC parameter ID are preserved.
Older presets load with the mode off; partial new metadata groups are rejected.
The MPC Envelope More page exposes the mode/raw controls. Ordinary ADSR controls
bridge to the raw program while enabled. Changing active raw programs still
retires sounding voices; continuous live automation parity is unfinished.

For offline comparison, use `render-sequence --ti2-filter-envelope 1` together
with `--ti2-envelopes /path/to/private-resource`, or the bank renderer's
`--filter-envelope 1 --envelope-library /path/to/private-resource` options.
The native preset's flag is preserved when no override is supplied.

The final engine/CLI/reference-pipeline tests,17 skin tests and19 desktop MPC host
checks pass. Focused AddressSanitizer/UndefinedBehaviorSanitizer checks pass.
Allocation-free rendering, host-block independence, serialization compatibility,
audible modulation and inactive-control edits are covered. No hardware parity,
CPU advantage or full TI2 compatibility is claimed. Firmware, disassembly,
extracted tables and rendered audio remain private.
