# Native TI2 Tape scalar nodes

The native threaded FX registry now implements six more concrete TI2 bodies:

| Original body | Processing | Retained inputs and state |
| --- | --- | --- |
| P5BA4C | Curve interpolation | Current descriptor, X slope, Y16 offset and Y curve |
| P59234 | Exponential coefficient | Current Y43 rate word, Y17 and Y5BA8A curve |
| P5B78B | Control smoothing | Both raw48 history words, sentinel, Y20 shift and target |
| P5B75E | Phase integration | First-use marker, retained phase and actual Y4A/Y4B RNG pair |
| P5B836 | Oscillator interpolation/morph | Current phase, offset, shape and Y5F986 waveform |
| P5C54E | Modulation rate/rescaling | Current descriptor, X5CCAA and both raw56 DIV sequences |

These are native descriptor ABIs with explicit memory and register ownership.
They do not execute firmware. The code catalog grows from 30 to 36 identities;
source constructors and copied counts are checked against the original headers.
Authenticated copied bindings dispatch the same native processing.

No host-rate exponent, guessed time conversion, freshly invented seed or
replacement smoothing law is supplied. P5B75E consumes the current physical RNG
pair only when its retained marker is zero. That path requires room for the
actual nested BSEQ frame. An initialized integrator has no nested call and can
run without a stack carrier through the direct API. Graph entry still requires
its actual stack and loop context.

The processing APIs publish full data/address registers and ordered stores
atomically. Unknown entries, unsupported arithmetic-mode projections, exhausted
journals, missing late words and invalid stack contexts preserve prior state.
Condition flags remain separately owned; this is not complete-SR reconstruction.

P5C564's parallel `B,A` is a limited word move. Its full-accumulator substitute
failed the private candidate comparison, and the exact failed-source replay is
retained. The native implementation uses the original limited transfer before
rescaling. This register discrepancy does not establish a separate defect in
the existing typed Tape rate helper or ordinary audio.

## Qualification and limits

Use `research/check_canonical_global_frame.py --tape-scalars
--force-interpreter` with authenticated local firmware, original source/build
and a fresh output receipt. Add `--ubsan --asan` for sanitizers. The reference
requires genuine MMU mapping; sandbox mapping failures are invalid evidence.

The cohort preserves the original first 768 visits and their RNG order, then
appends 768 copied-body visits. Each build compares 1,610,663,424 RAM/register
values with zero error, including 86 first-use RNG calls and 152 rescale paths.
The copied half also runs through the native threaded registry. The counts
include complete RAM comparisons, not independent audio samples. Native
contracts inject failure at all 57 reached reads and check capacity/mode/entry/
stack rollback, original/copied registry dispatch, late unknown nodes and zero
processing allocations. Private resources and snapshots remain uncommitted.

The first integrated ASan native contract attempt exposed an invalid test
fixture: external coefficient/wave addresses were written past the on-chip Y
array instead of into the shared external RAM fixture. Its earlier optimized
contract pass is superseded. The fixture was corrected, and exact failed-source
patches and hashes are retained. The independent original RAM/register comparison
passed before this fixture correction; its data and RNG order did not change.

The [scalar receipt](../validation/ti2-native-tape-scalars.json) identifies the
qualified source and build receipts. Tape Clocked, Free and Doppler now use the
same recovered dry gain in ordinary imported playback, including the selective
routing path. The original graph reads that lookup before choosing the Tape
mode. Focused playback checks cover seven raw Mix settings at 44.1 and 48 kHz,
including bypass, endpoints and the existing native, research and Expanded
profiles. The dry-gain change uses the existing host smoothing policy.

The 256 shipped EDM programs were rendered with notes 57, 69 and 81 at
48 kHz. Holding the Classic keyfollow change off, the Tape dry gain changes
four full-program renders. None of the changed programs clips. The existing
2,895 rail samples elsewhere in the bank are unaffected.

Fresh Tape Free readbacks for Chippy7 BC and SW_HseChrd verify that setting
Mix to zero changes only the Mix byte. The first 256 frames of the original
wet-enabled renders match the recovered dry gain multiplied by each original
Mix-zero signal within 1.5e-6 RMS. The native before/after difference matches
the predicted dry change within 3.4e-7 RMS. Against the original, aligned
spectral error falls by 4.39 and 1.68 dB respectively. Sample-by-sample attack
error rises because the incoming dry sources already differ. The existing wet
output is too quiet on Chippy7 and arrives later on SW_HseChrd.

Ordinary Tape still uses its approximate wet path. Remaining filter and nested
selector nodes, full-template execution and live control, global state and
lifecycle joins still need recovery and qualification.
Hard4 and wider continuous source/output ownership also remain open. This
stage does not establish complete fallback removal or TI2 sonic parity.

## Delay switch

The copied FX graph now executes the original Tape delay switch body at
P5C4E2. It reads the current target, transition, and pointer state, then
publishes updated state and its crossfade coordinates in original order.
The original and copied-body comparison covers 256 additional visits,
including unchanged targets, retunes, completed transitions and aliased
history words. Optimized and ASan/UBSan runs match the original register and
memory results, and the runtime contracts cover 71 rejected reads and
allocation-free processing.

A separate genuine-MMU comparison follows the original MAIN compiler and
storage handoff for all three Tape algorithms and a checked-null allocation
control. It matches the original constructor descriptor, switch and first
fractional-read prefix. In the extended comparison, the native run starts
from original RAM, registers and stack at the first activity gate and retains
its own state through first-use RNG, the constructor, switch and first reader.
All four arms pass, including the checked-null case.

## Saturation and compiled playback boundary

The threaded graph now runs the recovered P5BD0E control setup and P5BD34
shaping body. It uses the actual descriptor coefficients, the limited
transfer and overload pre-pass, both interpolation scratch words, and the
original source lookahead and store order. The original and copied-code
component comparison passes 512 visits, including 128 visits through the
overload pre-pass. Native contracts check missing reads, capacity, stack
and downstream rollback, and allocation-free execution.

The compiled MAIN replay now continues through saturation for Tape Clocked,
Free and Doppler and a checked-null Clocked allocation control. A controlled
nonzero marker at the original quiet-gate input is identical in both arms.
Each replay produces 64 nonzero saturation words and matches the original
retained RAM, represented registers and next continuation. A first-frame
replay with the unstimulated authored ingress reached the same stage with
zero output. It supplies a zero-input control only.

The post-saturation Color path now reaches P5ABDA after the activity gate,
Color-base addition and tuning interpolation. The recovered resonance node
uses the live addressing and table words and preserves ordered writes to
aliased addresses. The optimized and ASan/UBSan runs pass 256 original and
copied node visits with exact RAM and register comparisons. The four compiled
MAIN cases continue through the nonzero Color node and P595BD/P5960E
coefficient stage to the original P596A1 biquad. The native coefficient
stage preserves the table-prefetch reads and publication order. Its
optimized comparison matches 256 original and copied visits, and the
compiled cases retain nonzero numerator coefficients.

The P596A1 path uses the existing paired biquad kernel and now returns the
original terminal registers, including the final prefetched input and
full rounded accumulators. The four compiled MAIN cases continue through
the delay writer and both wet returns into the Reverb entry with exact
retained words and registers. The separate Clocked control reads zero from
fresh allocated delay history and reads 64 nonzero words when the same
history is seeded in both arms. Both arms match through the stereo returns.

These are controlled first-vector replays. The regular host callback still
uses the approximate Tape wet path, pending the persistent scheduler,
physical input and control publication, and history lifecycle that supply the
original graph in continuous playback.
