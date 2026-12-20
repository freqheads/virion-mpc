# Main integration checkpoint

This merge combines main `1e9bd65` and oscillator branch `3378c03` (native
implementation `fbda3be`). Original research reports retain their frozen source
commits and measurements. No new sound-equivalence or CPU claim is made for the
combined default bank.

The integration preserves main's filter modes, linked/per-filter controls,
canonical filter-envelope slope parameter, opt-in recovered filter envelope and
independent noise ingress. It adds the native oscillator, wavetable, grain,
HyperSaw, prepared-pitch and comparison work. Experimental coupled-source and
unison adapters retain their original opt-in policy.

Older oscillator-branch presets with `ti2FilterEnvelope3` load through a migration
to main's existing `filterEnvelopeSlope`. Equal aliases are accepted, conflicting
values fail atomically, and saving emits only the canonical parameter. Both
branches' filter-envelope reports are preserved, with the older one archived
under the oscillator-history filename.

All 4,165 existing MPC parameter definitions, IDs and indices are unchanged.
The 61 added native DSP metadata fields are appended read-only and nonautomatable.
They survive program/state binding without introducing raw implementation controls
into the touch interface. The adapter now covers all 383 native fields.

New sibling-header includes work with the SDK's standalone build. An explicit
64-bit pitch conversion also fixes a confirmed Linux `long`/`long long` template
deduction mismatch. Sanitizer CI links the allocation probe for the new oscillator
test and provides stack space for its multiple-engine fixtures.

Validation completed:

* Full native/CLI and comparison suites pass.
* All 27 frozen source/coarse-pitch renders are byte-identical to the oscillator
  branch, including loading its older native preset schema.
* Oscillator and envelope overlap paths pass ASan/UBSan; optional current-resource
  oscillator tests pass.
* The native MPC SDK build and all 19 official host-simulator checks pass with
  audible output and no warnings, using ignored local resource files.
* All 17 skin checks, all 383 adapter field bindings, cached-host notification
  tests and filter control/display checks pass. Pixel tests use shipped atlases.
* Linux x86-64, ARM64 and ARM32 object compilation of the oscillator engine test
  succeeds. These are compile checks, not MPC hardware execution.

Firmware, tables, sampled wave libraries, rendered audio and locally generated
sample-based artwork remain ignored and are not part of the merge.
