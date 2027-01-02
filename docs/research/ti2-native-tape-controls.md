# Native TI2 Tape switching and saturation controls

The native copied-code registry now contains 50 concrete bodies. This stage
adds P5C4E2 delay switching and P5BD0E saturation control generation.

P5C4E2 retains the three distinct constructor sentinels and the actual stable,
retune, progress and completion branches. It reads X5C4C9/X5C4CA increments and
distance thresholds, current Y20 shift, Y16/Y17 and its retained descriptor.
It preserves the original magnitude comparison, full accumulator progress,
limited transfers and ordered output/history stores. Source and descriptor
aliases observe earlier writes from the same visit. No host time, crossfade
schedule or replacement smoothing law is supplied.

P5BD0E reads its actual input/offset/three-word control record and publishes
Y34/Y35/Y36/Y37. It calls the already maintained P143 implementation through
`canonical_exponential::process`; there is no duplicate exponent or curve. The
public leaf API reads pending Y5BA8A table words using the caller's actual M6
address policy, publishes its full data/address outputs atomically, and leaves
the pending RAM journal unchanged. Its caller owns mode and JSR admission.
The saturation node requires a real stack with room for that nested JSR; the
switch node makes no nested call.

All full data/address registers and ordered stores publish atomically. Missing
late words, unsupported mode, bad address, exhausted journal or invalid nested
stack leave prior state intact. Direct P143 contracts also test pending-table
forwarding and register rollback. Condition flags remain separately owned.

## Qualification

Use `research/check_canonical_global_frame.py --tape-switch` or
`--tape-saturation-controls`, with `--force-interpreter`, authenticated local
firmware/original source/build and a fresh output receipt. Add `--ubsan --asan`
for sanitizers. Both original and copied bodies use genuine MMU mapping and
independent RAM/registers. Native copied visits run through the actual threaded
registry; source constructors and copied lengths match the original headers.

| Cohort, per build | Visits | Exact RAM/register checks | Missing-read contracts |
| --- | ---: | ---: | ---: |
| Delay switch | 1,040 | 1,090,553,360 | 98 |
| Saturation controls / reused P143 | 256 | 268,443,904 | 56 |

Both optimized and sanitizer cohorts have zero error and zero processing
allocations. Counts include complete RAM comparisons, not independent audio
samples. Switch qualification preserves the first 1,024 visits/RNG order, then
appends 16 directed visits. Actual original branch witnesses include stable,
new retune, ongoing and completed states. Fourteen related native regressions,
actual CLI, source CLI and effect extraction checks pass on the same source.

The first private switch witness exposed an unvisited stable branch, so the
original cohort remains and the directed cases were appended. A separate native
fixture wrongly expected signed `-1` to be invalid RAM; it is peripheral address
FFFFFF. Distinct invalid-RAM and missing-peripheral cases now pass. The first
saturation probe had an unused-variable build failure. These failures and exact
source replays remain retained; no processing thresholds were relaxed.

See the [scalar receipt](../validation/ti2-native-tape-controls.json). Firmware,
extracted resources, snapshots and audio stay private. Completed private source
copies are replaced by verified replay patches when no active run needs them.

Ordinary Tape still uses its approximate wet path. Saturation audio, filter and
nested nodes, full-template execution and real shared control/global/lifecycle
joins remain open, alongside Hard4 and continuous source/output ownership.
This is not complete fallback removal or TI2 sonic parity. SDK/ARM/device and
desktop VST3 qualification remain separate from these component/native checks.
