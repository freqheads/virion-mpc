# Native Classic Delay mode and tempo retunes

Ordinary and Expanded imported Classic Delay can now retain their native ring
through mode and tempo changes when the qualified shared live rate resource
is available. The runtime executes the original time target, smoothing and
reader-ramp processing rather than selecting the portable delay for those
changes. The existing 48-kHz, zero-modulation, clocked-mode and matrix-route
admission boundaries remain explicit.

## Processing and ownership

`StaticStream::setTimeControls` takes receiver carriers and explicit original
tempo, rate, initialization/event and interpolation-clock words. It preserves
the running current-time word and both channel histories. Repeated edits before
the first sample of a vector do not advance smoothing more than once. The
runtime queues host edits until the next actual 64-sample boundary; the last
edit before that boundary wins. Copies preserve a partially rendered vector
and pending mode/tempo edits.

The stream reuses P50CAB's recovered current-time smoothing and P50DA5/P50D9F's
retained interpolation pair and per-sample increment. It checks every upcoming
read offset before publishing the vector's state. Each interpolation neighbor
must stay outside the entire shared 64-word write interval. This permits the
existing right/left sample interleaving while preserving the original
right-vector-then-left-vector ring result, without buffering input or adding
latency. Unsafe footprints reject before state publication. A runtime that
leaves its admitted domain cannot reenter until reset.

The ordinary adapter obtains X484B5 from the existing validated
`ti2-distortion-legacy-rate.bin` resource through
`Effects::setTI2LegacyReducerTables`. This is a shared live global, available
even when the old reducer itself is unselected. It does not substitute the
similarly named static filter-table rate carriers. The existing
[live-rate qualification](../validation/ti2-native-legacy-reducer-playback.json)
records X484B5=3E8000h (4,096,000) on both DSPs at 48 kHz. The interpolation
clock is P50C89's literal YB48=400h, already recovered by cold-part startup.
The ordinary cold-clear adapter retains its continuation event policy; the
canonical stream API accepts the actual caller event words separately.

Removing or replacing an installed moving-reader rate requires reset. Invalid
resource replacement preserves the previous resource. Without an explicit
shared live rate, cold fixed playback and the previously qualified warm target
nulls remain available; genuine moving targets and mode changes retain their
guard. Other native resource lifetimes, actual allocation/IRQ/DMA scheduling
and full program bootstrap are not manufactured by this adapter.

## Qualification

The original comparison drives explicit time/stereo-ratio carriers, actual
Send/feedback/Color receivers and P50C93 on independent original/native banks.
It varies six signed stereo ratios, three rate words (including the actual
48-kHz value), three ramp clocks, initialization/event flags, zero/populated
rings, Color and controls through 1,536 retained visits. Optimized and UBSan
runs each pass 50,554,368 exact checks with 1,535 moving-time visits, 12,307
nonzero zero-Send tail words, zero output rails, zero differences and zero
emulator faults. Counts include complete unchanged ring images and are not
independent audio samples. Both runs use the qualified interpreter with a
genuine MMU mapping.

Native stream contracts independently compare 3,072 vector visits and 393,216
audio words against the recovered vector-order processor, including 3,024
nonzero right-channel ramps. The ordinary/Expanded integration exercises all
17 modes through nonaligned edits, multiple pending edits, full ring/history
checks, moving copies, Send-zero tails and clock removal/no-reentry. It passes
589,824 frames and 9,216 vectors, including 9,204 current-time changes.

That integration passes optimized and ASan/UBSan builds with both synthetic
control resources and the retained actual V3 effects, V8 filters and V6
envelopes. The latter supplies the qualified rate scalar in an unused
synthetic Legacy transfer fixture; it does not newly qualify actual Legacy
transfer-table import. All measured native processing scopes allocate zero
heap memory. Actual resource hashes and this distinction are retained in the
[validation report](../validation/ti2-native-classic-delay-retunes.json).

The unchanged fixed-reader original cohort reproduces its 50,548,224 checks
and 12,330 positive tail words. The fractional/warm-null original cohort also
retains its preceding 141,020 and 1,618,845 check counts. Its old moving-target
negative controls intentionally have no shared live-rate binding.

Ten native Make targets pass, including both new maintained targets, the
existing Legacy rate-resource runtime, and seven broader effect/Engine
regressions. A real arm64 generic-editor VST3 passes all nine CTests, including
Steinberg's validator. That bundle contains no TI2 Content and has no separate
Pedalboard host smoke or audible original retune-parity claim. No plugin was
installed. Temporary binaries, builds, reference workspaces and owned Python
caches were removed; actual shared resources and environments were preserved.

Run the new original cohort with:

```sh
python research/check_classic_delay.py --moving-static-controls --force-interpreter \
  --firmware /path/to/Access\ Virus\ TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-interpreter \
  --output /path/to/fresh-receipt.json
```

Add `--ubsan` for the sanitized run. The maintained native Make targets are
`build/ti2_classic_delay_retune_stream-test` and
`build/ti2_classic_delay_retune_runtime-test`. The runtime test optionally
accepts the three actual effects/filter/envelope resource paths. The driver
checks interpreter provenance, diagnostics, maintained hashes and workspace
cleanup. Exact source replays for the preliminary pre-runtime and
pre-resource-CLI runs remain private; final combined qualifications are
recorded separately.

This stage does not establish complete Classic/Room shared-program behavior,
delay modulation, missing-resource playback, ordinary Tape wet/Hard4
activation, continuous source/cache/output ownership, full-preset parity,
external clock acquisition or unsupported-rate/device/CPU qualification.
Complete fallback removal remains unfinished.
