# CPU sharing, note capacity and preset-buffer study

The campaign launched **100 new, unique investigators**. All are terminal: 99
completed their current assignments; one completed a conditional review whose
earlier hard 16-synthesis-voice assumption was superseded by the user's final
16-note decision. Neither the coordinator nor resumed review turns add to the
count. The [ledger](cpu-shared-work-100-ledger.json) records identities and all
200 primary report/result hashes, independently checked after completion.

Investigators started from `c1d620c`. The combined candidate retains 16 musical
note containers and up to eight Unison voices per note. Its [capacity policy](patch-capacity.md)
is separate from measured CPU work. Both sides of every kernel comparison use
the same admission and topology; fewer admitted notes are not a kernel speedup.

## Implemented CPU candidates

| Change | Conditions and tradeoff |
| --- | --- |
| Memoize the common pitch ratio | Full binary64 final-exponent key; nonfinite inputs retain the original libm call. |
| Memoize final cutoff ratios per note/filter | Independent last values preserve interleaved keytracked notes. Cutoff arithmetic, coefficient design, histories and dither cadence remain unchanged. |
| Pair shared-stereo recovered filters | ARM64 NEON, existing shared topology and compatible recovered filters only. Left/right mutable histories remain independent; Analog and unsupported paths stay scalar. |
| Precompute bounded integer-clock SRC rows | Prepared double rows for periods no greater than 147; up to 302,232 extra heap bytes per converter and a 24-byte vector handle. Apple default legacy-clock processing is unchanged. |

The patches came from investigators 017, 031, 034 and 067. Their focused gates
include default and contraction-off arithmetic, sanitizers, allocation checks,
controls, lifecycle and resource variations. These checks establish bounded
correctness; CPU benefit requires the paired measurement below.

Static nonflat EQ also now runs without requiring a modulation assignment.
This is a sound correction, not a CPU reduction: 159 previously skipped presets
change, while 97 others were exact nulls in its independent bank comparison.
Both timing variants execute the correction. Its [qualification](quiet-preset-fix.md)
retains eight newly exposed clipping cases and unresolved gain/headroom issues.
The unqualified additive mixer/Unison gain prototype is excluded.

## Audio-preservation gates

The immutable matched-policy baseline is `e53a0a4`; candidate source is
`31feae0`. Production differences are confined to the four CPU implementations
in `engine.hpp` and `native_output_rate.hpp`. UI, settings, EQ and note budget
are equal between variants. Production shared headers stay pinned to DSP Lab
`f0ea53cee4b6d337cccb13ffe4402716fb00cd16`.

- All 256 EDM programs with four requested keys, block 128 and one second,
  plus 16 predeclared sixteen-key/block-32 cases: **272 exact SDK cases,
  93,683,968 bytes per variant**. Captures include PCM and eight explicit
  occupancy scalars, with no fitted gain or alignment.
- The twelve authored native timing recipes—Init, Brass and Motion, Unison 1/8,
  one/sixteen notes, 48 kHz/block 128, one second of sounding warmup and three
  seconds captured—match **13,824,192 bytes per variant** exactly.
- Every selected stock SDK timing recipe additionally has its own exact check
  using the actual compiled executables, the same four/sixteen keys, block 128
  and one-second sequence. The bank-local census index was corrected to global
  host index `(bank − 1) × 128 + slot0` before any timing. Names, key modes and
  Unison values were verified through actual plugin readbacks.

The first SDK proof used frozen exported sources, verified by independent
investigator 086. The original paired-filter fixture also compares against a
scalar opt-out and includes an intentionally wrong-right-input negative control.
There are no per-branch hit counters in the full bank proof. Explicit integer
SRC tests are separate because Apple's default SDK path does not exercise the
new row cache. These are Virion compatibility gates, not complete TI2 fidelity
or hardware qualification.

## Completed paired CPU measurements

All **360 calls** completed without a retry: 40 stock SDK recipes with three
alternating pairs, and twelve authored native recipes with five pairs. Each
pair retained its unchanged note occupancy and checksum/readback gates. The
[raw timing observations](cpu-shared-work-100-timing-pairs.csv) retain both
clocks, order, frame counts and warmup counts. The [SDK](cpu-shared-work-100-sdk.csv)
and [native](cpu-shared-work-100-native.csv) tables retain each recipe's paired
range and median. Positive reduction means less CPU time.

| Cohort | Median of recipe-median CPU reductions | Recipe median range | Positive / negative recipes |
| --- | ---: | ---: | ---: |
| Stock SDK, callback-thread CPU | **−0.380%** | −3.576% to +2.798% | 16 / 24 |
| Authored native, process CPU | **+0.705%** | −0.722% to +2.713% | 10 / 2 |

These results **do not establish a broad CPU improvement**. A median across
recipe medians is also not the total CPU reduction of a user workload. Keep
every regression; do not select only the faster recipes or call this matched
TI2 sound efficiency.

The native recipes enable shared filter topology but do not enable NEON or
load recovered filter resources, so they do not exercise the new recovered
stereo pair. Only four of the twenty selected SDK programs are structurally
eligible for it. Their eight recipe medians are negative in the combined
trial, but this is not an isolated measurement of that change. Apple's default
SRC mapping does not exercise the new integer-clock row cache either.
Linux AArch64 uses the integer clock by default when its `long double` would
otherwise require software binary128 arithmetic. Its eligible row-cache
performance therefore remains unmeasured by this Apple-default cohort; neither
a hardware speedup nor a lack of benefit on that path follows from these results.

Same-identity source reviews therefore propose isolated per-change contrasts,
not causal explanations from these combined numbers. A further finite-only
memo hit-path reorder passed focused PCM/state and sanitizer checks in a
separate branch; it is not part of the frozen measurements or a measured win.

The independent timer-free census found source-cache hits near 99%, while the
two filter caches hit only 12.443% and 21.415% across the forty recipes' included
phases. That observation motivated a causal counterfactual, not an immediate
rejection. `ec1138e` restores only the two filter `exp2` call expressions while
retaining the same arrays, object layout, invalidation and other changes.
All forty actual compiled PCM/occupancy recipes still match `31feae0` exactly.
Its further 240 paired calls completed without retries. Direct calculation
was **0.176% slower** at the median of recipe medians: 16 positive and 24
negative reductions, with case medians from −2.528% to +2.468%. The
[recipe table](cpu-shared-work-100-filter-direct.csv) and
[raw pairs](cpu-shared-work-100-filter-direct-pairs.csv) retain every result.
Thus a low hit rate alone does not establish that this memo caused the
combined candidate's regression, or justify a broad speedup claim.

## Isolated Unison dispatch prototype

Same investigators 011 and 014 prepared and independently reviewed `a0629fed`,
based on `31feae0`. It prepares immutable source capabilities per render segment
and resolves the live per-note waveform path before the Unison loop. It keeps
the existing sampler statements, call order, phase/RNG updates, bootstrap,
coupled-source early-out and OSC3 conditions. No new Patch fields, resource
formats, approximation or routing policy are introduced.

Its initial source186/filter234 comparisons passed under default,
contraction-off and ASan/UBSan policies with exact output and selected state
bytes. Fresh actual SDK executables then matched all 272 bank/dense cases
(93,683,968 bytes per variant), all forty exact timing recipes and occupancy
scalars, and the twelve authored native recipes. The maintained native suite
also passed without adapting source, assertions or tolerances: 41 executables
and two Python commands, including four FX extraction cases.

Its further **300 pairs / 600 calls** completed without retry. Independent
recalculation through DSP Lab reproduced every stored paired statistic.

| SourcePath comparison | Median of recipe-median CPU reductions | Positive / negative recipes |
| --- | ---: | ---: |
| Incremental SDK against `31feae0` | +0.748% | 29 / 11 |
| Combined SDK against matched `e53a0a4` | +0.472% | 28 / 12 |
| Combined authored native against matched `e53a0a4` | +1.451% | 7 / 5 |

The native Unison-8 subgroup improves in all six recipes, median +3.459%;
Unison-1 regresses in five of six, median −1.301%. Stock SDK programs 0 and 80
regress at both requested note counts, including every incremental raw pair
for those four recipes. Both are stock Unison 2, so the native subgroup does
not justify an untested `Unison > 1` shipping guard. Eighteen SDK recipes have
fewer sampled notes than requested because of stock key modes/ARP, identically
on both sides. The large negative native raw-pair outlier remains in the data.

The [incremental](cpu-shared-work-100-sourcepath-incremental-sdk.csv),
[combined SDK](cpu-shared-work-100-sourcepath-combined-sdk.csv), and
[combined native](cpu-shared-work-100-sourcepath-combined-native.csv) tables
have corresponding `-pairs.csv` raw records. These direct comparisons must not
be multiplied by percentages from earlier experiments.

SourcePath remains **isolated**, excluded from the release candidate and the
frozen `31feae0` buffer screen. Small mixed SDK gains do not establish a broad
CPU improvement; full target qualification has not been run for this prototype.
The [reproduction patch](cpu-shared-work-100-sourcepath.patch) applies to
`31feae0` with `git apply --unidiff-zero` and is documentation only; it is not
applied to the product sources. Published CSVs use LF line endings with verified
record equality; original capture and collector files remain unchanged.
Its two completed timing executables were removed after their hashes, build
recipes, source and scalar evidence were preserved; no original resources or
active screen binaries were removed.

## Completed buffer screen

The primary screen requests 1, 4, 8 and 16 keys for each of 256 unchanged EDM
programs at 44.1 kHz and blocks 32/128: **2,048 cells**, with Engine Thread and
Voice Budget enabled. A separate 512-cell ceiling screen requests sixteen keys
with Voice Budget disabled. Stock Unison, Mono/legato, ARP and FX settings stay
intact. The census contains 97 Mono and 71 ARP-enabled programs; requested keys
therefore do not imply that many admitted notes.

Each cell uses a fresh real VST instance. Host tempo is explicitly 120 BPM;
the short screen has 0.1 second before note-on, key-up at 70% of the nominal
half-second sequence, and an explicit final latency drain. It never waits for
the render worker between paced callbacks. Expected/delivered/missing frames
are counted independently of the audio level, including naturally silent
presets. Counts are sampled at request boundaries; synthesis occupancy is
active/releasing notes times current Unison, excluding fade-only work and
global FX tails.

Callback execution over budget, callback-thread CPU over budget, scheduled
lateness and missing worker output are different quantities. A start more than
zero nanoseconds late is not by itself a buffer failure. Aggregate observers
provide maxima, not p99 or a worst-case guarantee. Callback-start phase labels
can straddle note-on: raw warmup maxima remain relevant to spikes even though
the primary steady callback comparison excludes warmup-labeled callbacks.
With Engine Thread enabled, callback CPU measures the handoff, not the render
worker's DSP. The separate process-interval CPU includes the render and visual
workers, host and diagnostics; its percentage can exceed one core's 100%.
It excludes the final quiescence wait and does not provide per-render-job CPU
maxima. Low callback cost alone cannot qualify heavy polyphonic rendering.

Paired stock SDK comparisons measure **callback-thread CPU**, with worker and
adaptive admission disabled. Separate authored Unison comparisons measure
**whole-process `std::clock`** for the standalone engine, without SDK/SRC/UI.
They use DSP Lab's alternating AB/BA order and unfitted pair summaries. Those
CPU domains are labeled separately. Fresh quiet coordination was obtained;
correctness-build timing and unpaced functional checks are not performance
results.

All **2,560 declared cells** completed without retry. The strict collector
verified every coordinate exactly once, frozen executable/source/resource
bindings, per-directory completion receipts and valid callback clocks.
Corrupted completion, source and empty-clock negative controls are rejected.

| Cohort | Valid cells | Missing worker frames | Callback execution overruns | Scheduled late-exit cells |
| --- | ---: | ---: | ---: | ---: |
| Primary, budget enabled | 2,048 | 0 | 0 | 848 |
| Sixteen requested keys, budget disabled | 512 | 0 | 0 | 208 |

The primary [cells](cpu-shared-work-100-primary-cells.csv) and
[program summaries](cpu-shared-work-100-primary-programs.csv), and uncapped
[cells](cpu-shared-work-100-uncapped-cells.csv) and
[program summaries](cpu-shared-work-100-uncapped-programs.csv), retain actual
note/lane occupancy, both clocks, lateness and invalid status. All
56,960,000 expected worker-output frames were delivered. No preset failed
delivery in this short desktop cohort; this is not an MPC or long-session
guarantee. Scheduled lateness alone is not missing audio.

The highest short uncapped process interval was FutrHeliBB at 28.177% of one
desktop core: sixteen admitted notes and 96 Unison lanes, block 32. The process
clock includes render/visual workers and host/diagnostics. Callback maxima
describe the handoff thread, not the render worker's DSP maximum.

## Longer and observer follow-ups

The selection policy was fixed before final ranking: six valid PRIMARY cells
ranked by missing fraction, then all-context callback CPU peak as a percentage
of the audio budget, including warmup. All missing fractions were zero. The
selected programs are 41, 111, 192, 176, 38 and 210; each ran once for five
seconds without callback-clock instrumentation. Two original-census polyphonic
Unison-6 programs, 86 and 158, ran for ten seconds with the budget disabled.
The [eight raw observations](cpu-shared-work-100-long-followups.csv) have no
invalid results or missing worker frames.

FutrHeliBB reached sixteen notes / 96 lanes and averaged 33.116% of one desktop
core over its ten-second process interval. TriChordQR reached one note / six
lanes because of its stock ARP, averaging 5.903%. Longer gate/release windows
change the workload; these are not matched observer-overhead comparisons or
within-run CPU-growth measurements. Final active counts are retained rather
than treated as a retirement pass: FutrHeliBB has 16, 7th Sin QR has eight,
and HERE I AM has one. Release/key-mode/ARP evidence is needed before calling
remaining notes a lifecycle defect. MachineUXS also reaches six overlapping
notes from one requested key over the longer sequence; requested keys can be
less than actual ARP note occupancy.

The follow-up source audit confirmed that generic `ampSeconds` does not govern
the resource-backed AMP stage. Programs 86/176/210 use raw release 60/80/56;
their 48-kHz falling coefficients are −2378/−1000/−2829 with the frozen table.
The native path updates its 48-bit level every sixteen samples until the high
word reaches zero, followed by the final interpolation ramp. No recurrence
simulation or actual envelope-state probe was performed here, so the final
active counts remain finite-window observations, not a new leak diagnosis or
proof of complete original-TI2 release matching.

The same six ranked half-second recipes then ran three alternating pairs with
callback-clock observations enabled versus disabled: **36 captures**, all
valid with matched occupancy/delivery. The
[case summaries](cpu-shared-work-100-clock-contrast.csv) and
[raw pairs](cpu-shared-work-100-clock-contrast-pairs.csv) retain every result.
Removing the observations has mixed process-CPU results: three positive and
three negative case medians, median of medians −0.442%. No overhead subtraction
is applied to other measurements. These executables retain test-only delivery
counters in both modes and do not establish shipping-build overhead or provide
render-job CPU peaks.
Invalid resource, completion, recipe or clock-coverage results remain raw
invalid rows instead of being dropped. This grouping lets other active plugin
builds finish between measurement batches.

This study runs on the desktop ARM64 host. The MPC's actual configured buffer
size and in-app delivery are separate hardware evidence. No new installation
or MPC restart is part of these offline measurements.

## Shared tooling and unpromoted work

DSP Lab owns workspaces, hashing, byte capture/comparison, pair statistics,
clock observations and absolute frame pacing. The production f0 dependency is
unchanged. Python orchestration uses separate 305 tooling; its owned local wheel
was built from immutable Git source and is recorded as a local-wheel install,
not a published-Git install. The local pacing extension at `775d808` has 4,177
checked conversion vectors, injected-clock tests and sanitizer coverage, but
is not yet a published production dependency.

No new approximation is enabled. A shared sine-spline kernel achieved sampled
error below 1.47e-14, but its full-consumer sound/CPU gates remain unrun. Float
delay storage is available in f0 and could reduce memory, but feedback and long
tails require qualification. Mixed-precision SRC needs an explicit shared API
extension. Grain boundary-control caching, Vowel filterbank preparation and
duplicate chorus calculations remain hypotheses, not implemented savings.

The independent final audits verified all nine screen groups and their 27
manifest/row/completion hashes, all 1,125,120 valid callback observations, the
selection rank and all 44 follow-up captures. The original 100-investigator
ledger is unchanged. Temporary paired-study/SourcePath executables, owned Zig
caches and the clean linked benchmark worktree were removed after preserving
source commits, recipes, hashes and scalar evidence. The qualified release
bundle/ZIP, original resources and other chats' work remain intact. Allocated
file bytes removed are recorded locally; they are not a measured global disk
free-space delta.
