# Native TI2 Tape color and threaded branch

Four native bodies extend the copied-code registry from 51 to 55 identities:

| Body | Native processing | Constructor / copied words |
| --- | --- | --- |
| P54DF3 | Actual relative threaded branch | P54DEA / 11 |
| P5ABDA | Resonance/gain/shape curve interpolation | P5ABCA / 33 |
| P595BD | Current coefficient surface and Tape bandpass callback | P595AD / 53 |
| P596A1 | Paired color biquad with original retained history | P59690 / 45 |

The branch reads the constructor's displacement and actual next entry. It has
no stores or nested calls and can execute with a full pending journal. Signed
relative targets use the maintained DSP56300 address policy.

The resonance body consumes actual source/gain/shape descriptors and current Y
curve samples. The coefficient body preserves the actual limited coordinate,
resonance clamp, low/high row reads, both interpolation fractions, rounded
accumulators, callback flag and coefficient stores. Its declared callback scope
is the original direct continuation or Tape bandpass P5960E. Other callbacks
reject the entire transaction; this does not qualify all Biquad callback shapes.

The color filter preserves the original paired input prefetch/re-read and output
schedule, signed Y27 prefix, retained four-word descriptor history, Y38..3C
coefficients, five-word coefficient cycle and returned M6. It reuses the existing
`canonical_filter::detail::ClassicVisit` scaled transfers and rounding, which
compose pinned DSP Lab primitives. It does not substitute a generic floating
filter or derive coefficients/geometry from a host callback.

Y26 must be1..255 (4..512 output words). The filter requires the declared valid
entry-stack carrier with capacity for its two-word DO frame. All full data and
address register outputs and ordered pending stores publish atomically.
Missing late reads, invalid modes/addresses, unknown coefficient callbacks,
stack/count bounds and partial journal exhaustion leave prior state intact.
Full SR and the physical hardware stack image remain separately owned.

## Declared reference cohorts

Original/copy comparisons use independent RAM/registers, current original tables,
actual constructor/length checks and native copied graph dispatch. The first256
visits and RNG order of each private color candidate remain unchanged; directed
cohorts are appended afterward.

| Body | Visits per build | Exact RAM/register checks | Added coverage |
| --- | ---: | ---: | --- |
| P54DF3 | 256 | 268,443,904 | Eleven signed branch distances |
| P5ABDA | 648 | 679,498,632 | 7 resonance x7 shape x4 gain values |
| P595BD | 768 | 805,331,712 | 8 frequency x8 resonance x4 rate values |
| P596A1 | 768 | 805,331,712 | 8 lengths x4 prefixes x8 overlaps, through512 words |

Counts include unchanged RAM; they are not independent audio samples. Reference
entry SP/SC is zero with actual preserved LA/LC. Native stack-bound contracts are
separate from reconstruction of every hardware stack state. No gain, timing,
phase or waveform fitting is performed.

Use `research/check_canonical_global_frame.py --force-interpreter` with one of
`--tape-branch`, `--tape-resonance`, `--tape-bandpass-coefficients` or
`--tape-color-filter`, authenticated `--firmware`, `--original-source`,
`--original-build`, and a fresh `--output`. Add `--ubsan --asan` for sanitizers.
The filter driver also runs the shared four-body native contracts. Other flags
run their original/copy cohort; the shared contract is qualified jointly.

The initial private coefficient candidate used a nonexistent status enumerator
and failed compilation. The first private filter candidate passed raw unsigned
N bits as a positive address displacement and rejected the original signed
prefix-1. The candidate now uses the actual signed24 displacement. Original
inputs and comparisons are preserved, with failure receipts and exact replays.

These are concrete graph components. Actual complete-template construction and
retained global/control lifetimes, ordinary Tape activation, Hard4, wider
source/output ownership, SDK/ARM/device and full-preset qualification remain
separate integration gates. Complete fallback removal is unfinished.

Optimized and ASan/UBSan builds each pass every cohort above, including actual
copied graph dispatch. Shared native contracts pass133 injected missing reads,
callback/mode/address/count/stack checks, partial-capacity and late-graph
rollback, pending forwarding, maximum512-word filtering and zero allocations.
The ordinary renderer matches main20afbf71 byte for byte across15,360,480 bytes.

The complete native build compiled339 targets before one compiler invocation
received an empty auto-discovered DSP Lab include path. It did not complete its
full native/comparison gates. The documented explicit include override is the
next build recipe; no DSP was changed to address that infrastructure failure.

The initial complete Tape wrapper comparison failed copied-code admission:
original no-cache construction emits distinct copies of P5BA4C. The candidate
now supports per-instance bindings and return-context mapping. Its current
qualification and remaining playback boundaries are recorded in the
[Tape construction and program join](ti2-native-tape-program-join.md). The
original failed admission and invalid-memory fixture remain separate failures;
neither is counted as a successful DSP comparison.

The explicit-include rerun subsequently passed the complete native and
comparison-test gates with 355 compiler invocations on the frozen premerge
source. The current merged source preserves main's processor owners and passes
18 focused native gates plus the maintained grouped and wet-tail original
comparisons. See the [program-join receipt](../validation/ti2-native-tape-program-join.json)
for the separate source scopes; the initial failed build remains retained.
