# Native TI2 Tape arithmetic and bypass nodes

Eight more concrete threaded bodies are implemented in native C++:

| Body | Operation |
| --- | --- |
| P5B90E | Signed variable shift, preserving both stores on the positive path |
| P5B92C | Twice the descriptor immediate minus the source word |
| P5B944 | Add two current source words |
| P5B98E | Rounded fractional product |
| P5B9C1 | Rounded fractional multiply-add |
| P5B9DC | Apply the current minimum bound |
| P5CEAC | Decode the actual clear-request state from X1FAF |
| P5CEC1 | Select actual unity/fade/zero from X1FAF, X1FAC and Y17 |

The copied-code registry grows from 36 to 44 identities. Constructor addresses
and copied lengths are checked against the original headers. These are concrete
native descriptor ABIs; firmware is used only as a local verification reference.
Arithmetic and rounding reuse the pinned DSP Lab word/accumulator mechanisms.

Operands, immediates, bypass state and fade cells come from actual canonical
memory. The API does not infer a host bypass transition or invent a fade. It
retains full data/address registers and ordered stores. P5B90E writes the right
shift result before selecting the positive left-shift path, including source/
destination aliases. Journal exhaustion on its second store must roll back the
first, rather than exposing a partly applied visit.

## Qualification and limits

Run `research/check_canonical_global_frame.py --tape-arithmetic
--force-interpreter` with the authenticated local firmware, original source/build
and a fresh receipt. Add `--ubsan --asan` for sanitizers. The reference uses genuine
MMU mapping, independent RAM/registers, original and copied bodies, original
constructor/length checks and native copied-address registry dispatch.

The cohort has 2,048 visits and 2,147,551,232 exact RAM/register checks per build,
with zero error. The shift cases include counts from -65 to 65 around signed and
six-bit boundaries. The bypass cases include clear, active fade, neutral and
other states; aliases include current sources and descriptor words. These are
complete-RAM comparison counts, not independent audio samples. Native contracts
inject failure at all 44 reached reads and cover unknown entry/mode, journal
capacity, original/copied dispatch, late unknown nodes and zero allocations.
The positive-shift one-entry journal explicitly tests rollback after its first
store. Condition flags remain separately owned.

The initial private arithmetic contract inherited an invalid fixture writing
external tables beyond an on-chip Y vector. Those tables are irrelevant to these
arithmetic bodies, but the fixture write was invalid. It was corrected to shared
external RAM, and the failed-source replay remains retained. Earlier contract
results from that fixture are superseded. Original full-memory comparisons use
their independent valid fixture and keep their samples and RNG order.

See the [scalar receipt](../validation/ti2-native-tape-arithmetic.json) for source
hashes, qualification and cleanup. Ordinary Tape still uses the approximate wet
path. Activity/skip and switch nodes, filters, nested selectors, complete-template
execution and live global/control/lifecycle joins remain open. Hard4 and broader
continuous source/output ownership also remain open. This is not complete
fallback removal or TI2 sonic parity.
