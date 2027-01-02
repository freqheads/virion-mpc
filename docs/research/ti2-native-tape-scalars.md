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
