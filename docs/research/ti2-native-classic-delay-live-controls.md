# Native Classic Delay live controls

The fixed native Classic Delay stream previously stopped being admitted when
Send, feedback or Color changed after its first sample. Effects then used the
portable delay. Send zero additionally reset the native stream and discarded
its retained tail. These transitions are removed for the existing fixed,
unmodulated native domain.

`StaticStream::setControls` publishes the six recovered Send, feedback and
Color carriers together at a real 64-sample boundary. It validates every word
before changing state. The ring, cursor, read geometry and interpolation/filter
histories stay owned by the running stream. The runtime uses the existing
original receiver arithmetic and queues edits until the next boundary; the
last edit before that boundary wins. Copies retain the queued controls.
An already running stream continues processing at Send zero. A never-started
zero-Send stream retains its existing dry bypass policy.

The maintained reference fixture executes the actual original Send, feedback
and Color receivers and P50C93 on independently retained original/native banks.
It covers twelve scenarios, six signed stereo ratios, zero and populated
initial rings, three Color rate inputs and eight control endpoints across
128 retained vectors per scenario. Native outputs never repair original memory.
Each optimized and UBSan run passes 1,536 visits and 50,548,224 exact comparisons
of carriers, stereo output, complete ring, cursor and filter/interpolation
histories. There are 12,330 nonzero output words at Send zero after input has
stopped, zero output rails, zero differences and zero reference faults.
Counts include unchanged ring cells, not independent audio samples.
The fixture supplies the fixed-time caller, enabled gate and interpolation
clock value of 1,024 explicitly. It does not execute an original
part/allocation bootstrap or qualify a moving reader under shared FX state.

The native contracts preserve the original fixed-control cohorts and append
nonaligned live edits, multiple edits before a boundary, full ring/history
equivalence, Send-zero tails and copies with queued changes. Ordinary and
Expanded Effects integrations cover all seventeen existing clocked modes;
live edits use modes 6, 14 and 22 with synthetic resources. Optimized and
ASan/UBSan builds pass without processing allocations. These integration
fixtures establish native dispatch and lifecycle behavior separately from the
firmware comparison.

Run the original comparison with the pinned DSP Lab environment:

```sh
python research/check_classic_delay.py --live-static-controls --force-interpreter \
  --firmware /path/to/Access\ Virus\ TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-interpreter \
  --output /path/to/fresh-receipt.json
```

Add `--ubsan` for the sanitized run. The driver verifies the qualified
interpreter's source and library hashes, genuine MMU mapping, diagnostics,
stable maintained sources and temporary-workspace cleanup.

The domain remains 48 kHz imported Classic, modes 6 through 22, integral
tempo 63 through 190, decoded resources, zero modulation and no active matrix
assignments on the guarded delay controls. A mode/tempo retune still leaves
this fixed-reader domain and cannot reenter until reset. This change does not
invent the moving-reader owner, enable ordinary Tape wet processing, replace
Hard4 or finish continuous source/cache/output scheduling. It does not establish
full-preset, MPC hardware, CPU or listening parity. Complete fallback removal
remains unfinished.

The later [fractional effect-tempo stage](ti2-native-fractional-effect-tempo.md)
extends cold activation beyond this checkpoint's integral-tempo restriction,
using the original Q16 receiver. The warm-retune restriction remains separate.

[The scalar validation receipt](../validation/ti2-native-classic-delay-live-controls.json)
separates the firmware, synthetic integration, broader regression and desktop
wrapper checks, including their source hashes and cleanup evidence.

The unsigned implementation `84b6c8ad` is combined with main `0ca1acc6` in
merge `1c13126e`. Fresh optimized and UBSan original comparisons on that source
both reproduce the full live-control counts above. The preexisting original
Classic Delay cohort also passes through the updated driver, followed by its
four native word-output/LFO checks. The two focused stream/Effects contracts
pass optimized and ASan/UBSan builds, and seven broader native targets pass:
Effects, bypass, rhythm-delay stability, patch updates, features, Engine and
Classic Delay.

A fresh arm64 generic-editor VST3 build on the combined source passes all nine
CTest checks, including Steinberg's validator. The actual host smoke passes at
44.1, 48 and 96 kHz with MIDI, automation, instance isolation and state recall.
That bundle contains no TI2 Content; it is wrapper regression evidence, not an
audible native Classic Delay host comparison. No plugin is installed.

All final sources remain stable during qualification and the temporary build,
reference, dependency and host workspaces are removed. A private duplicate of
the reference source is removed after proving byte-exact replay from the
maintained source. One initial broader-regression shell launch had a one-second
timeout and produced no completed result. It is retained as an interrupted
attempt, separately from the successful full-timeout runs.
