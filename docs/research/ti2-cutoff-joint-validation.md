# Cutoff correction with integrated oscillator code

Feature-branch merge31b9099 combines main511d3c5 with the reference-diagnostics
and cutoff corrections. This integration preserves oscillator metadata, legacy
preset migration, the canonical filter slope, independent noise and opt-in
filter-envelope/oscillator adapters. Main itself is unchanged by this validation.

These results use511d3c5 as baseline, separately from the earlier1e9bd65 trial in
[the original cutoff report](ti2-cutoff-endpoint.md). Both sides use identical
original SysEx, tempo, events and private resource hashes. No offset, normalization
or gain fitting is applied. See the
[joint numeric report](ti2-cutoff-joint-validation.json).

All256 default48kHz native WAVs are byte-identical across this joint comparison.
The final native caller also matches all256 clean original rate/raw coordinate
observations. This proves the narrow correction survives integration; it does
not prove complete oscillator or whole-bank sound parity.

For the same32 endpoint presets at44.1kHz,18 spectral scores improve, two regress
and12 remain unchanged. The median is25.49858→25.44878dB; the seven-preset holdout
median is26.05718→26.46448dB. Clipped-preset count stays1, with no new clips.
The different aggregate from the older baseline reflects the oscillator
integration and is not evidence of a new cutoff adjustment. Full44.1kHz bank
behavior and holdout generalization remain unproved.

The joint engine/CLI/comparison suite,17 skin tests,19 desktop host checks and
focused filter sanitizers pass. All383 native fields remain bound; the4165 prior
host parameter definitions are preserved and the61 internal fields remain appended.
Regenerating the skin adds caption tables for appended internal Boolean fields;
no prior parameter IDs, control ranges or page layouts change.

No MPC installation, restart, main merge or push is part of this feature-branch
validation. Desktop checks do not establish MPC hardware sound or CPU performance.
