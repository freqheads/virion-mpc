# Native TI2 Tape activity, skip and quiet-vector nodes

Four concrete threaded bodies extend the native copied-code registry to 48
identities:

| Body | Processing |
| --- | --- |
| P54E29 | One-source activity countdown and actual descriptor skip |
| P54EAC | Three-source activity sum/countdown and actual descriptor skip |
| P54E8A | Near-unity skip at the original `0x7ffff0` word boundary |
| P5C662 | Sparse vector magnitude check and original quiet-vector clear |

These bodies read actual descriptor words, retained countdowns, X1FA7 reload,
Y22 frame count, Y20 shift and X5C656 threshold. They do not derive a host gate,
reset a counter per callback or substitute a silence threshold. Skip offsets use
the actual R/N/M addressing policy, and a taken skip reads its real next entry.

The quiet-vector API admits positive frame counts divisible by eight through
8,192 words. Its actual two-word DO frame requires an explicit valid stack with
at most 61 occupied words. The original comparison cohort exercises 8, 16, 32
and 64-word vectors, including signed magnitude/threshold boundaries and source/
descriptor aliases. Counts outside the declared boundary reject atomically.
Condition flags remain separately owned; this is not complete-SR reconstruction.

Registers and ordered stores publish atomically. The native contracts exercise
missing reads on taken and untaken branches, late unknown continuations, copied
bindings, loop-stack/frame bounds, journal exhaustion during clear and zero
processing allocations. A nearly full journal is valid for the read-only unity
skip body; it is not rejected merely because it could not accept a write.

## Qualification and retained failure

Use `research/check_canonical_global_frame.py --tape-gates --force-interpreter`
with authenticated local firmware, original source/build and a fresh output
receipt. Add `--ubsan --asan` for sanitizers. Both original and copied bodies use
genuine MMU mapping and independent native/original RAM/registers. Copied native
visits also dispatch through the concrete threaded registry. Constructor and
copied-length metadata are checked against the original headers.

Each build has 1,024 visits and 1,073,775,616 exact RAM/register checks with zero
error. These are complete-RAM comparison counts, not independent audio samples.
The [scalar receipt](../validation/ti2-native-tape-gates.json) records the qualified
sources, native contracts and combined regression evidence.

The first native contract attempts caught an error-status defect: a missing
initial word already preserved all state, but the quiet-vector frame check
replaced `missingWord` with `invalidInput`. The implementation now returns the
first error before validating the frame count. Exact failed-source replay and
failure-only diagnostics are retained. This corrects error reporting, not the
valid DSP arithmetic; both original/copy data comparisons passed before the
correction. Initial failed gates remain recorded as failures.

Ordinary Tape playback still uses its approximate wet path. Delay switching,
saturation/filter/nested nodes, complete-template execution and actual live
control/global/lifecycle joins remain open, alongside Hard4 and continuous
source/output ownership. This stage does not complete fallback removal or
establish TI2 sonic parity, SDK/ARM/device or desktop VST3 qualification.

## Combined source-engine merge

This stage is merged with main `20b2a9d0`, preserving the newly verified ordinary
high-Fine and ROM source paths and the retained tempo/MIDI-echo continuation.
The changed source/tempo headers and source/FX joins pass eleven focused native
cases, two additional actual-resource Fine/oscillator audio/lifecycle/allocation
runs, and actual CLI/source/effect extraction checks. The original tempo,
secondary-clock and retained MIDI echo cohort also passes under UBSan. Only
reviewed scalar hashes/receipts are public; extracted resources remain private
and the owned validation workspaces were removed. This source integration does
not activate ordinary Tape wet playback.
