# EDM fidelity and CPU, round 4

This round completed 100 distinct investigators and reviewed all 256 EDM bank
slots (249 unique programs). The frozen baseline is
`d240bc49b579dab0ca129f677364a4b559a356e4`. The local integration preserves the
later `06de2e7` UI/ARP changes. This report concerns headless desktop experiments;
MPC performance, active-editor cost and listening acceptance are separate.

The initial exact-core candidate produced a modest stock-bank mean improvement.
A subsequent exact source-dispatch change reduces mean callback CPU by 8.47% in
the declared short Unison 8 cohort and 3.41% across the stock bank, relative to
that preceding core candidate. It is included in the local integration. Peak
results remain mixed, and high-Unison overloads are not eliminated. The explicit
Float32 effects-storage experiment passed the numerical sound limits but was
slower across the stock bank. The section-gain and Unison fidelity profiles
remain disabled because their spectral improvements introduced clipping in
programs where the reference was unclipped. Full TI2 parity remains unfinished.

## Implementation

- Prepare typed modulation destinations outside the audio route loop, retaining
  source evaluation, route order and arithmetic.
- Skip extended-effect ring clearing only while the rings remain pristine.
  Processed histories, scalar resets and reenabling behavior stay intact.
- Use the shared checked integral-rate frame mapper on AArch 64 platforms with
  software wide-long-double arithmetic. Apple keeps its existing clock path.
- Fuse paired Q22 nearest-even transfers through shared integer support.
  Paired filtering remains a setup-only experiment, default OFF. Its timing
  contrast measures the new transfer against the existing paired path, rather
  than attributing the earlier paired-renderer work to this round.
- Classify immutable oscillator-level routing once per render/event segment,
  retaining the original scalar operations and dynamic Classic morph path.

The shared dependency is published in [draft DSP Lab PR20](https://github.com/freqheads/dsp-lab/pull/20).
Its final corrective revision is `2425a71abe5b4e9b3790d04cccf1d2d6c0ee2e36`.
It also provides explicit delay storage precision and off-realtime Float32
capture. Float32 effects storage is retained in a separate experimental branch;
the default integration retains double storage.

Linux CI exposed an optimizer-sensitive portable integer-lane failure at the
full signed 32 endpoints. Expressing each ordered scalar reduction independently
restores the expected two results; the native NEON body is unchanged. The
literal regression and independent signed-magnitude oracle retain exact
equality. The full Linux/macOS CI matrix passes. This is a shared-kernel
correctness result, separate from whole-bank TI2 fidelity or a CPU speedup.

## Stock and complementary CPU measurements

The first two timing batches contain 1,412 serial captures. Each pair alternates
AB/BA according to the sealed recipe. All captures preserve their variant's
qualified audio descriptors. Callback wall/thread clocks and uninstrumented SDK
wall measurements remain separate. No outliers were retried or removed.

| Contrast | Paired observations | Callback-thread mean change | Interpretation |
| --- | ---: | ---: | --- |
| Exact default candidate, all 256 stock |256|−1.0554%|One sampled pair per preset; modest aggregate gain |
| New transfer versus old paired path |66|−0.7587%|11 admitted programs, stock/dense, three pairs; opt-in |
| Forced integer SRC on Apple |48|+2.4366%|Slower here; Apple default remains legacy |
| Float32 retained FX samples |256|+0.8448%|Slower stock mean; no default promotion |

The fixed 16 uninstrumented subset gives −0.7590% mean wall cost for the exact
candidate over 32 pairs. Its callback-max results are mixed. Across the observed
all 256 default comparison, maximum wall time is 2,307→7,641 µs and wall deadline
overruns are 0→2; maximum thread CPU is 590.917→603.208 µs with zero CPU-budget
overruns in either variant. These samples establish no worst-case bound or
general spike reduction. The repeated Float32 subset is also slower on average
(+0.3760% wall cost over 48 pairs).

The single-pair all-bank observations are descriptive, not replicated per-preset
confidence estimates. Cross-contrast absolute costs must not be pooled: the
contrasts ran at different times with different baselines. Smaller storage and
shorter assembly do not establish a complete-plugin speedup.

## Voice/Unison scaling

The final version 2 scaling batch contains 288 captures. The
predeclared recipe has 56 cases: four source-family representatives, authored
chords 1/4/8/16, Unison 1/4/8, extra SRC cases and two 88-second lifecycle cases.
Short cases also include a17-key pressure burst, so whole-run means are stress
recipe costs, rather than pure fixed-polyphony throughput. Input keys and pedal
state are observed; internal native voice counts are not.

The exact candidate's equal-case mean callback CPU cost falls 0.4938% across all 56
heterogeneous cases. Across the 48 short 48 kHz cases, the change is only −0.0391%.
The 16 short 48 kHz Unison 8 cases are 0.4511% slower in the aggregate, despite a
0.5179% median reduction and 11 individual wins versus 5 regressions. The separate
eight-case uninstrumented Unison 8 SDK subset is 1.2281% slower. These measurements
do not establish a high-Unison fix. The worst individual observed regression is
12.5456% for the wavetable/classic representative at Unison 8/eight input keys.

Across all 56 observed exact cases, wall deadline counts fall 128→105 while
thread CPU-budget exceedances rise 63→77. Maximum wall time rises 8,055→10,723 µs
and maximum thread CPU time 3,923.167→4,107.916 µs. Different wall and CPU outcomes
must be retained; neither maximum is a worst-case execution bound. The mixed
storage candidate is also slower across scaling (+0.4510% mean), with CPU-budget
exceedances 34→84 and wall deadlines 58→106, reinforcing its rejection.

Both 88-second cases retain exact audio. Average callback CPU changes
995.284→992.085 µs for Classic 086 and 999.334→989.439 µs for grain/formant 185, with
Unison 8/eight input keys. Load is high during held chords/pedal and falls through
release; phase averages alone do not prove internal voice-retirement timing.

The version 1 scale launch stopped before invoking any host because tuples in
the in-memory plan read back as JSON lists. The original source, plan and error
receipt remain retained. Version 2 changes serialization and output names only;
all cases, binaries and numerical thresholds remain unchanged. A noncapturing
preflight verifies 168 expected contracts, plan roundtrip equality and runtime
hashes; independent review rechecks these with host/capture/write sentinels.
This is not a repeated measured sample or an outlier exclusion.

## Supplemental source-level dispatch

After the first 1,700 timing captures, a qualitative high-Unison stack sample
identified repeated `oscillatorLevel` routing checks in a grain/formant case.
The follow-up prototype classifies each source's fixed level route once per
render/event segment. Direct return, saw unary sign then multiply, pulse gain
and advanced-source gain retain their exact expressions. Dynamic Classic
morphing, sync correction and source 3 positive-level gating retain their
original per-sample paths. It adds no persistent state or voice policy.

All 12 complete-consumer streams are exact: routing edge values, runtime audio,
authored polyphony, and all 256 programs under two existing profiles, each with
production contraction, contraction off and sanitizers. The full native and
comparison suite passes. Two fresh 2425-header MPC builds preserve the same
compact 3319 wrapper/schema and differ only in `engine.hpp`; both replay all 768
stock/SRC/dense plus 56 scaling/lifecycle cases exactly, without callback
allocations. The prospective timing driver and route code have separate
same-identity independent reviews; these add no investigators to the 100 count.

The separate 708-capture phase contains 354 pairs. Both DSP variants use the final
2425 headers; the old compact wrapper, E5 observer and factory/resource recipes
remain frozen. These are incremental results against the preceding exact R4
core, and must not be added to the earlier percentages:

| Supplemental contrast | Pairs | Mean cost change |
| --- | ---: | ---: |
| All 256 stock, observed callback thread CPU |256|−3.4141% |
| Fixed 16 stock, uninstrumented SDK wall |32|−5.2458% |
| Sixteen 48 kHz Unison 8 cases, observed thread CPU |32|−8.4657% |
| Same Unison 8 cases, uninstrumented SDK wall |32|−7.9732% |
| Two 88-second cases, observed thread CPU |2|−5.6987% |

Observed Unison 8 CPU improves in 31/32 pairs, with one 0.1711% regression;
uninstrumented Unison 8 wall cost improves in 32/32. Across those observed pairs,
wall deadlines fall 202→21 and CPU-budget exceedances 152→15. Maximum thread CPU
falls 3,847.417→3,156.500 µs and wall time 15,465→3,900 µs. The long Classic 086 case
improves 9.8510% CPU, while grain/formant 185 improves 1.3162%; their aggregate is
not a promise of the same benefit for every source family or note lifetime.

Peaks remain mixed. Stock observed wall maximum rises 2,164→3,592 µs and deadlines
0→1, while thread CPU maximum falls 556.750→510.167 µs with zero CPU-budget
exceedances. The fixed 16 uninstrumented callback-max mean rises 19.6028%, and its
worst callback reaches 116.8688% of budget versus 66.5344%. All observations,
including regressions, remain retained. This is a measured mean-load improvement
with exact tested audio, not a complete spike fix, WCET bound or MPC CPU result.

## Numerical preservation

Exact modulation/transfer/default/reset candidates each retained all 768 stock,
SRC and dense SDK Float32 outputs and descriptors. The original storage
experiment has 237 exact and 531 nonexact SDK cases; the latter all pass the
unchanged numerical policy, across 5,310 channel-regions. Peak error is at most
`2.384185791015625e-7`, maximum relative RMS error `1.8399248327506633e-7`, and
maximum qualified spectral p95/RMS deviations are
`5.7493688287024685e-5`/`2.7372631934150995e-5` dB. No new clipped positions occur.
Undefined spectral regions remain explicitly recorded.

The scale sound qualification passes all 56 cases, including both 88-second
recipes. Exact reset is 56/56 exact; storage is 16 exact and 40 nonexact, with
468 per-channel regions checked and 12 quiet undefined spectral regions retained.
The final composed storage/reset binary replays all 768 SDK and 56 scale cases
exactly against the actual earlier storage candidate. Composition equality
does not turn storage approximation into exact compatibility with the baseline.

C1 limits are relative RMS≤0.001, peak≤0.00316228, level≤0.05 dB, and qualified
spectral p95≤0.15 dB/RMS≤0.1 dB. Quiet regions below 1e-5 RMS use absolute error
≤1e-6. The normalized spectral mask is baseline power>−80 dBFS with a periodic
Hann, NFFT 1024/hop 512, incomplete windows dropped and no implicit padding. No
gain, phase, delay or normalization fitting is applied. Pitch/lifecycle/state
proofs are limited to the explicitly exercised component and engine fixtures;
polyphonic SDK outputs do not provide an internal voice observer or general
pitch estimate. Numerical success is not a universal inaudibility claim.

## Reference fidelity

All 256 original captures retain calibrated firmware/reference hashes, version 12
current-program readback, all 512 controls and two MMU mappings with zero faults.
The baseline full-patch spectral magnitude RMSE median is 22.2986151 dB, envelope
RMSE median 0.0718396278 and level delta median −8.0940611 dB. There are zero native
silent programs and 8 native-clipped versus 26 reference-clipped programs.
These are measurements, not a complete sonic-equivalence verdict.

The four-cell full-bank trial retains original tempo and applies no fitted gain:

| Cell | Spectral RMSE median, dB | Native-clipped programs | Newly clipped, reference-unclipped |
| --- | ---: | ---: | --- |
| Baseline |22.29862|8|—|
| Section profile |22.74877|7|—|
| Unison profile |20.61997|12|01-119,02-038,02-096|
| Both |20.79143|10|01-119,02-096|

Neither profile is promoted. Per-program envelope/level regressions and the
reference-silent tails remain in the scalar export. Fixed regional labels are
authored time windows, not detected envelope stages. The ignored LFO envelope
mode and OSC2 wavetable-index routing remain bounded research leads; warnings
alone do not establish active causes, and unproved cadence/depth is not filled
with guessed oscillation, seeds or per-preset correction.

## Provenance and limits

The initial 1,700 timing captures use frozen published f187/local 97 headers and the
sealed E5 observer. The supplemental 708 use fresh 2425-header DSP builds with the
same E5 observer. Final-pin rebuilds are distinct from the older binaries;
older observations are not relabeled. Fresh final-pin comparisons preserve
15,360,480 complete-engine bytes and 11,309,360 effects bytes in each production,
alternate-contraction and sanitizer profile. Actual prior Float32 effects also
retain 11,309,360 bytes in each profile. Shared storage defaults remain exact.

The final published-pin local integration passes the full native/comparison
suite and MPC native compile, adapter/resource/all 256 snapshot/SRC/live AMP
checks and SDK host 19/19 with zero warnings. These desktop checks do not establish
MPC CPU cost, active-editor cost, Linux ARM execution or listening acceptance. Firmware,
tables, snapshots and audio remain private; only scalar summaries and hashes
are exported. Investigator 039's tempo allegation is retained with its explicit
withdrawal: digest, source, importer and all four capture cells agree at 78 BPM;
the issue was review transcription, with no acquisition mismatch established.

The [scalar report](edm-cpu-r4-100.json), [all-preset regional CSV](edm-cpu-r4-100-presets.csv)
and [100-investigator ledger](edm-cpu-r4-100-agents.json) retain cohort labels,
per-case regressions, decisions and provenance. All 2,408 serial timing captures
remain separate from correctness replays. No R4 deployment is implied by the
local integration or desktop tests.
