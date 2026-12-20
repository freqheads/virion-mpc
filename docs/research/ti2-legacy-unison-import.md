# Legacy unison parameter locations

TI2 preset layout versions9 and10 store unison mode, detune, stereo spread and
LFO phase at97..100. The newer layout uses504..507. Virion previously read the
newer locations unconditionally, dropping older presets' unison settings.

The importer now uses a partial canonical parameter view for these two layouts.
It retains the original source bytes for lossless export and deliberately does
not relabel the program version or pretend to perform a complete firmware
upgrade. Other layouts and256-byte non-TI programs keep their existing behavior.
Mode, detune and spread reach the existing native controls; unison LFO phase
remains unimplemented and stays listed as unmapped.

## Evidence

All124 legacy-layout EDM programs agree with the field relocation in actual
firmware current-program readbacks.54 have a nonzero old unison mode and a zero
new field, so the old importer selected the wrong voice count. The C++ canonical
view matches all1,024 unison words across all256 EDM readbacks, including the
132 newer-layout programs whose field precedence remains unchanged.

Twenty additional authored original-firmware checks cover all eight modes in
layouts9/10 plus layouts11/12 as controls. Old and new fields deliberately
conflict. All80 stored output words match: layouts9/10 relocate the old fields,
while11/12 retain the new fields. Every original log has zero reported DSP
faults. These establish the stored-program conversion, not full unison audio or
voice-scheduling equivalence. Source, state and log hashes are retained privately;
no firmware data or audio is distributed in this report.

The behavioral test fails on the previous importer and passes after correction.
It checks source preservation, mode/clamp behavior, detune/spread, modern
precedence, unsupported phase reporting and exclusion of256-byte layouts.
Native/CLI suites and ASan/UBSan pass. No parameter fields or IDs are added.

The oscillator/filter comparison already used the firmware-upgraded programs,
so its before/after routing scores do not count this correction as an additional
measured improvement. This change brings direct legacy-file import closer to
that comparison's actual settings. Other legacy migrations and unison gain,
phase and scheduling differences remain unfinished.

Reproduce controlled original export checks with
`research/verify_legacy_unison_upgrade.py`. The optional readback-directory
argument to `build/legacy-unison-import-test` checks all256 observed programs.
