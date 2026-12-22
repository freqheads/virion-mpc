# Virion performance campaign: 100 investigators

The final candidate is `10d6349`, compared with released baseline
`0ebf7c9121da9c200a5f19a47b52dbe31a369a66`. This baseline already contains the
previous Unison campaign; those earlier savings are not counted again.

The new changes substantially reduce sustained wavetable, granular and
HyperSaw processing cost in the measured desktop workloads. Tested audio
remains identical to the baseline. Callback stalls remain unresolved, and one
Classic workload has a worse untrimmed mean. This is not an MPC overload fix
or a new claim about matching TI2 audio.

## Final measured results

Each workload has three serial, alternating AB/BA pairs. Values below are
relative reductions in callback CPU, rather than percentage-point changes.
A negative reduction means a regression. Both the untrimmed mean and median
of trial-average CPU are retained; no trial was excluded or retried.

| Workload, 48 kHz / 128 frames unless stated | Mean CPU reduction | Median CPU reduction |
| --- | ---: | ---: |
| Decoded wavetable, 8 notes / Unison 8 | 51.90% | 52.06% |
| Decoded wavetable, 16 notes / Unison 8 | 51.42% | 51.41% |
| Native wavetable, 8 notes / Unison 8 | 48.16% | 48.32% |
| Simple grain, 8 notes / Unison 8 | 47.06% | 46.68% |
| Complex grain, 8 notes / Unison 8 | 60.82% | 59.50% |
| HyperSaw, 8 notes / Unison 8 | 26.56% | 26.12% |
| HyperSaw, 16 notes / Unison 8 | 24.26% | 23.89% |
| Classic, 8 notes / Unison 8 | **−6.54%** | 1.49% |
| Classic, 16 notes / Unison 8 | 2.50% | 3.20% |
| Held Classic, live Unison 1 → 8, whole timeline | 3.00% | 2.83% |

The 32 authored general stress workloads cover 44.1/48 kHz, blocks 32/128,
1/8/16 notes, Unison 1/8, held and burst notes, moving FX/mix and legacy drive.
All 32 untrimmed means improve, by 3.22–24.83%. The dense, 8/16-note Unison-8
subset improves by 16.99–21.96% using medians of trial averages.

Across all 45 workloads, 44 untrimmed means and all 45 medians of trial-average
CPU improve. Classic 8-note/Unison-8 candidate averages are
20.30763115%, 25.924512%, and 20.4328095% of the callback budget; baseline
averages are 20.7428267%, 20.69231875%, and 21.136655%. The slower candidate
trial is retained. Its cause is not established; a better median does not
erase the worse mean.

The full callback that consumes the live-Unison edit has a 0.16% lower mean
and 2.87% lower median, but a 5.20% worse largest observation. It includes
ordinary rendering and staged reconfiguration; the parameter setter itself
is outside the timer. There is no per-note or pure edit-cost breakdown.
This does not establish that edit spikes are solved.

## Peak timing remains a limitation

For the final cohort, candidate callback maxima exceed the nominal block
duration in 10 of 135 trials; baseline does so in 9 of 135. These are trials
containing at least one observed deadline exceedance, not counts of dropped
audio blocks or device glitches.

The largest candidate observation is 799.47% of a callback budget in the
44.1 kHz / block-32 / 16-note / Unison-8 held case. A candidate Classic trial
reaches 252.55%; the largest baseline observation is 2661.24% in complex grain.
All are retained. No causal attribution to operating-system scheduling,
thermal behavior, page faults, UI activity or a particular DSP stage follows
from these wall-time maxima alone. Thirty-one of 45 workloads improve the
mean of per-trial maximum CPU; 38 improve its median. There is no universal
peak improvement, worst-case execution-time guarantee or overload-elimination
claim.

## What changed

- Reuse pure Classic spectral/saw/pulse components across audible gain and
  native-FM consumers at the same source/sample. Prepare shared gain metadata
  once per voice/frame. Sync-edge reads keep independent inputs.
- Create/use the component memo only when another consumer can reuse it.
  Keep the readiness mask initialized; do not initialize unread component
  doubles. Independent source review checked every producer/readiness/read
  path and absence of whole-object copies. Pattern-initialized sanitizer runs
  are additional fixture evidence, not an uninitialized-memory proof.
- Hoist invariant mixer and source-routing work outside Unison lanes and
  reuse exact per-source KeyFollow factors, keeping their original final
  pitch-application point.
- Prepare four generic envelope attack/decay rate pairs after accepted
  settings/rate changes; retain the stage machine, release and retirement
  behavior through a shared private implementation.
- Cache filter coefficient designs in Engine-owned storage, with complete
  design keys and resource invalidation. Preserve independent lane histories,
  control ticks and analog-dither draw/injection order.
- For two eligible recovered/analog filters, quantize input once and carry
  the first filter's word directly into the second. Generic, mixed and bypass
  configurations retain the existing float adapter path.
- Replace repeated fixed-word rounding/index extraction with equivalent
  integer operations. Use a trusted bounded sampler only for validated,
  immutable signed-24-bit wave resources and internal bounded controls; keep
  the general public sampler's saturation and required weight clamp.
- Size event-free native-rate conversion chunks to the host rate while
  retaining FIR arithmetic, absolute sample-clock formula, latency and buffer
  capacity guard. The numerical clock study is bounded through `2^40` host
  frames, not all possible `uint64_t` clocks.
- Remove a second redundant Patch sanitation. Share one mixer reciprocal
  per frame; this last arithmetic change is mathematically approximate.

Voice/Unison limits, Patch fields, parameter IDs, resource data, processing
allocation policy and experimental-profile defaults are unchanged. There are
455 native fields, 400 editable fields and 5,118 existing parameters.

## Sound, state and build qualification

All comparisons use the same frames/events/latency, unfitted stereo output and
no gain, delay, pitch, phase or normalization fitting.

- All 256 actual EDM presets in two profiles, plus 108 authored contexts,
  match the baseline under compiler-default and contraction-OFF builds:
  33,562,628 actual-bank bytes and 10,622,016 authored bytes per policy.
- Fifty-four actual-source timelines exercise Classic/basic, decoded/native
  wavetable, grain and HyperSaw, dense voices/Unison, held changes, steals,
  releases and panic. Each policy compares 7,949,016 exact bytes, including an
  ASan/UBSan run with zero processing allocations.
- Final Classic component/state and native-FM gain-off/on fixtures match the
  earlier `aa2f1e3` candidate under default, contraction-OFF and
  pattern-initialized ASan/UBSan builds. Readiness and applicability received
  an independent source review.
- All 45 SDK workloads using freshly built plugin libraries match exact stereo float32 PCM before
  timing. Every timing trial retains its qualified audio descriptors and
  unchanged source, binary, schema, recipe, resource and environment freeze.
- Full native/CLI/comparison suites, native/ARM32/ARM64 builds, validator
  (zero errors/warnings), SDK host (19 passes, zero warnings), adapter,
  resource/rate, state and skin checks pass.

The bank's opt-in profile covers keyfollow, pitch, cycle, fineBase and highFine;
it is not differential bank coverage of FineDrift, ResidentWave, SectionGain,
EffectSends or instance-routing masks. Separate focused functional tests do
not turn those omissions into a universal profile/state preservation proof.
The authored FX probe enables effects before notes; it does not establish
every live FX toggle during a sounding tail or arbitrarily long feedback tails.

The mixer reciprocal must remain classified approximate even though selected
float PCM matches. An earlier independent bounded semantic-state study on a
pre-final snapshot found exact phase, RNG, envelope and lifecycle projections,
but separate generic SVF
double histories differ by up to `4.440892098500626e-16`. Its exclusions
include active fine/coupled/arp/effects and recovered-filter processing.
Its successful bulk state streams were disposable, and it is not a fresh
universal state replay of the final candidate. Final audio and focused Classic
state tests are separate evidence. Each reciprocal trial retains
3,344 regions across both policies (1,672 per policy) and no sample differences. An auxiliary historical
rate annotation mistake is preserved and corrected by accompanying annotation
receipts; the rate-independent raw gates and byte equality remain valid.

The predeclared approximate gates were NRMS ≤ 0.001, maximum sample error
≤ 0.005 FS and level difference ≤ 0.01 dB per audible case, with absolute
quiet-signal rules, ≤ 0.05 cents for pitch math, and unchanged event/lifetime
contracts. These are screening gates, not universal listening acceptance.
No new generic sine/exp approximation, FFT backend, reduced voice count,
shortened release or lower-quality oscillator substitute was promoted.

## Evidence and reproduction

[Scalar results and all raw timing trials](virion-performance-100.json) retain
two separate 270-trial cohorts: the initial `aa2f1e3` pilot and final
`10d6349` follow-up. They are not pooled. The pilot's small Classic regressions
motivated the scratch-applicability follow-up; it remains intact with frozen
binaries and receipts. The final Classic mean regression remains disclosed.

[Investigator ledger](virion-performance-100-campaign.json) records unique
actual identities, questions, terminal outcomes and result/report hashes;
all 100 investigators finished, and the coordinator is excluded. Private detailed receipts, builds and reviewed
SDK recipe adapters remain in `private/performance-100/`. Successful bulk
audio was disposable; firmware, extracted resources and audio are not included
in the public report.

DSP Lab is the pinned, noneditable published-Git installation at
`f6a2010e5830418435390678b2433a5cd073d9f7`. It owns compilation/process
execution, workspaces, metrics and provenance. The existing unmodified MPC SDK
Renderer owns transport and callback timing; Virion owns recipes and acceptance.
Setup, setter calls and PCM extraction are outside the measured callback.
The unchanged SDK CPU aggregate includes full callbacks only; a final partial
callback is rendered and audio-qualified but omitted from CPU statistics.
Fresh quiet acknowledgments cover the campaign and collaborating chats for
each timing window. No other coordinated heavy jobs ran during timing.

The public authored-only preservation entry point needs no private resources:

```sh
python tests/efficiency_preservation.py --reference 0ebf7c9 --output /absolute/new-report.json
```

Actual-resource and bank checks additionally require the local hashed resource
map and 256-row canonical preset inventory. SDK workload recipes and host
compile commands, source/binary/resource hashes and every retained trial are
in the receipts. The plugin build log records the SDK release recipe, Zig
0.17.1 and all-target success. A contemporaneous full final plugin compiler
argument list was not captured; reconstructing it from the SDK/defaults is
different from a logged command and is a provenance limitation.
These are desktop callback measurements; ARM binaries were cross-compiled,
not executed on an MPC. No install, restart or public push was performed by
this campaign. Full GUI cost, hardware performance, independent listening and
TI2 sonic parity remain separate objectives.
