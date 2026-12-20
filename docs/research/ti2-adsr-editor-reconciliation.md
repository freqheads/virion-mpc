# Reconcile simultaneous ADSR editor changes

When a host callback changes both an ordinary ADSR control and its raw TI2
counterpart, the active recovered envelope already uses the raw program. The MPC
adapter previously synchronized these views only when exactly one value changed.
Both edits could therefore persist with contradictory displayed values, including
on the next unchanged callback.

The adapter now reconciles either change. A raw edit takes precedence when both
views change; an ordinary-only edit keeps the existing conversion to raw. This
applies to amplitude and the opt-in filter envelope, with no parameter IDs, ranges,
preset fields or engine arithmetic changes. Displayed times still use the existing
approximate import conversion; this does not recover exact TI2 envelope timings.

Agent057 identified the frozen caller condition and a control-flow counterexample.
A regression test then reproduced the discrepancy through the actual MPC adapter
with the SDK fixture. The old adapter fails the new assertion. The corrected
adapter passes all eight attack/decay/sustain/release × amplitude/filter cases and
remains consistent on the following callback. Existing single-side edit checks,
383-field bindings,17 skin tests and19 desktop host checks pass.

This correction covers simultaneous changes after previous values are known.
First-load and mode-transition precedence are not newly established here. The
portable engine and offline renderer are unchanged; the earlier matched-resource
bank comparisons remain applicable. No hardware or complete visual/DSP parity
claim follows from the editor test.
