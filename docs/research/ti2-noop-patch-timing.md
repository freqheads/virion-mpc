# Preserve voice timing for unchanged patches

Reapplying an unchanged patch reset every active voice's control tick. With pitch modulation active, that shifted the next control update and changed sustained audio. A clean TI2 reference remains byte-identical for the corresponding same-value edit in experiment320.

The native engine now compares patch values after sanitization and resource validation. An unchanged patch returns before arpeggiator configuration or voice resets. Explicit value comparison avoids dependence on object padding; all108 top-level members and their nested values are covered. No preset fields or parameter IDs change.

The regression test fails on the previous engine and passes with the fix. It independently mutates all383 serialized fields, checks the additional unencoded raw array slot, verifies allocation-free no-op updates, and checks two off-grid update times with real pitch edits as positive controls. Root replays of experiment320 also restore exact no-op PCM on both notes while preserving the original native baseline.

All256 ordinary EDM WAVs remain byte-identical to frozen main511d3c5 using identical resources, original SysEx and tempo, offset0, and no normalization. The native/CLI and comparison suites and the new test under ASan/UBSan pass. See the [numeric report](ti2-noop-patch-timing.json) for hashes and resource provenance.

The unchanged bank is a regression check: its fixture contains no off-grid patch update. Real-edit timing, MCU/MIDI ingress and complete TI2 sound parity remain unverified.

Later experiment345 supplies a counterexample to universal original-setter invariance: a same-value raw50 ring edit changes original audio. The guard establishes native whole-Patch value identity; it does not emulate all TI2 setter side effects. Experiment320 remains specific to raw25. Actual filter edits can still perturb the shared native source control cadence, which remains separate unfinished work.
