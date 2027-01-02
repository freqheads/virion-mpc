# Virion and shared runtime DSP

Expanded imported BP VariSlope now composes the existing ordinary imported BP
insert, including its inactive stored Mix control. This corrects profile and
stage selection; it introduces no new coefficients or shared kernels. The
existing measured floating response remains an approximation, separate from
the original word-domain Graph and its vector/cooldown ownership. Native,
research and other Filter Bank selectors retain their paths. The
[targeted qualification](research/expanded-bp-insert.md) retains Thalium's level
regression and the remaining quiet-preset deficits alongside the improvements.

Expanded imported Classic Chorus ignores A104's native-only delayed tap.
With the existing rate resource and supported sine/triangle selection, it
reuses the ordinary imported Classic helper. Its three control carriers track
the Classic family while the resource/waveform is ineligible, without advancing
recovered audio or phase there. The same Phaser runs once before Chorus and
the same output high-pass runs once after it, including Chorus Mix zero.
Native-authored, research and unsupported selectors retain their paths. The
[composition report](research/classic-chorus-callback-cascade.md) separates
control-state, ordering and remaining whole-preset defects.

Imported Expanded Cabinet processes its existing character kernel/widening
once after the current Reverb, before the global Character callback. Its
measured floating coefficient design is unchanged. The
[placement study](research/cabinet-placement.md) retains mixed regional results
and the exact VerbPad null; placement does not explain that preset's quietness.

Random chorus modulation converts a floored phase cell through signed64 before
unsigned32 wrapping. Internal chorus/delay callers supply finite phase in
[-0.5, 2), giving cells [-8, 31]; the conversion preserves the hash, seed and
clock while defining negative Rotary offsets. See the
[cascade qualification](research/volume-saturation-cascade.md) for the original
sanitizer failure and joint regression results.

Virion composes the header-only [DSP Lab runtime API](https://github.com/freqheads/dsp-lab/blob/e7ed8b6bdfff04e5ea280a23a2f020f4bece1d47/docs/RUNTIME_DSP.md).
This extraction shares processing mechanisms while retaining this plugin's sound-specific design, parameter/state contracts and signal-chain timing.

| Usage | Shared configuration | Local behavior retained |
| --- | --- | --- |
| Effects delays | `DelayLine<double>`; linear interpolation; `1e-20` write floor | Each effect selects its capacity/time/modulation; read-before-write ordering and minimum one sample remain. |
| Effects filters | `biquadTransposed<double>` with `1e-20` state flushing | EQ/tone coefficient design and settings remain local; TI2-specific filter kernels are separate. |
| Control smoothing | Double delta smoothing; absolute settling tolerance `1e-12` | Keep the existing milliseconds-to-coefficient calculation and sample cadence. |
| Voice/oscillator paths | Specialized voice kernels remain local | No changes to oscillator/envelope tables, firmware/resource semantics, voice allocation or native-rate adaptation. |

## Independent integer filter lanes

Phaser also uses DSP Lab's signed24/Q22 first- and
second-order fixed filters from `runtime_fixed_filters.hpp` and integer transfer
policies from `runtime_integer.hpp`. The original Phaser integration used
`7fdcc3e4ae6e773a8223a68c13a86b2e2f5671ad`. The current published runtime pin is
`69f0dfbd2f60086074c1f6837e28a5ae7e06eb76`; installation from that exact remote
commit has been verified. No generic filter implementation is copied into
Virion. Virion owns the recovered coefficient tables, topology, 64-frame vector
cadence, native float bridge, control projection, resource ownership and bus
placement. See [the integration contract and remaining qualification](research/ti2-phaser-integration.md).

The native EQ stream also uses these signed24/Q22 fixed filters and integer
transfers, with the immutable DSP Lab pin
`22502a639b0f92634b7be846572f1e33f7096d29`. Virion owns the original 50773
coefficient preparation, private curves, Q16 receiver laws, MID → LOW → HIGH
cascade, shared PART histories, gain/headroom composition and float-bus bridge.
Processing allocates nothing. Coefficients update on a continuous 64-frame
core clock, including idle frames, independently of host callback boundaries.
That adapter clock and float bridge do not qualify the complete original
scheduler or effect chain. See [native EQ integration](research/ti2-equalizer-integration.md)
for the explicit admission and validation scope.


The original-word Character and filter-routing components also use
`fixedSecondOrder24Q22ShiftedFeedforward<Shift, Rounding>` from
`runtime_fixed_filters.hpp`. Virion selects the original feedforward shift
and nearest-even or floor transfer for each callback; the shared recurrence
updates only its caller-owned four-word filter history. Virion separately
retains vector-edge transfers and the original saved coefficient histories.
This is a new recovered component, not a replacement of native playback by a
similar generic filter.

The original-word LFO/table components use
`interpolateSigned24Accumulator(first, second, fractionQ23)` from
`runtime_fixed_interpolation.hpp`. Arguments are signed24 words; the result is
a wide accumulator retaining 24 fractional bits. The plugin owns address
selection, the following round/floor/saturation transfer, resource validation,
reset and service cadence. These shared kernels allocate no memory and add no
latency. Their complete source and owner integration still needs original
audio qualification; isolated arithmetic checks do not establish that claim.

`ti2::Cascade::stepPair` uses `dsp_lab::runtime::dot5I32x2` from
`<dsp_lab/runtime_integer.hpp>`, supplied by the immutable DSP Lab revision
`37bac0f92baed862bcf12d641eea78cb0faa24bb`. The shared operation returns two
independent signed 64-bit sums of five signed 32-bit widening products. Its
portable and AArch64 NEON implementations allocate nothing and add no state or
latency. Every ordered partial sum must fit `int64_t`; Virion's signed 24-bit
coefficients and samples satisfy that condition (sum of absolute products is
at most `5 * 2^46`).

Virion retains coefficient selection, filter topology, ties-to-even transfer,
signed 24-bit saturation, each lane's histories and stage ordering. The two
distinct filters passed to the pair adapter must have identical coefficients
and cascade mode. Engine control updates establish that invariant across a
voice's Unison lanes. Independent notes can also share a pair when the
coefficient-copy stamps for both filters match. No samples or histories are
shared between lanes.

Paired processing is default-OFF. When explicitly enabled, the Engine admits
it on AArch64 NEON at Unison 4–8 only when both
filters use the ordinary recovered integer kernel. Analog, bypass, generic,
lower-Unison and other architectures use the original scalar renderer.
`Engine::setPairedFilterProcessing(bool)` is a setup-time override: it rejects
changes while AMP voices are active and is neither a Patch field nor a saved
parameter. Enabling it cannot override the architecture/filter admission
guards.

`Engine::supportsNeonVoiceBatching()` reports AArch64 NEON support.
`Engine::setNeonVoiceBatching(bool)` enables the same Unison path and adds
two-note groups at Unison 1 when two active notes use matching recovered
filter designs. Unpaired notes use scalar filters. Oscillator, modulation,
envelope and mix order remain unchanged. The setting defaults to off, is
independent of the preset and survives preparation and panic. Configure it
outside render, before playing notes. The API rejects changes during active
notes and rejects enabling on unsupported targets.

Consumers must rebuild against the updated Engine header.

`make test` includes independent literal rounding/saturation cases, two-lane
history and cross-excitation checks, plus 128 Engine comparisons across routes,
Unison changes, voice steals, sustain, reset and callback sizes without audio
thread allocation. Exact same-platform output is the compatibility objective.
The measured performance domain and adverse callback results are recorded in
[the round3 report](research/polyphonic-cpu-round3.md); this is not a claim of
universal spike reduction, hardware qualification or new TI2 sonic parity.

## Integral output-rate clock

`NativeOutputRate` uses `dsp_lab::runtime::IntegerRateFrameMapper` from
`<dsp_lab/runtime_clock.hpp>` for eligible host-rate coordinates. The mapper
owns checked rational floor/fraction and ceiling arithmetic; Virion retains
its 48-kHz backend, FIR coefficients/interpolation/history, event segmentation
and declared host latency. No generic rate arithmetic is copied into Virion.

The two-argument `prepare(rate, enabled)` contract remains valid. Its optional
third argument is `NativeOutputRate::ClockMode`: `platformDefault`, `legacy` or
`integerIfIntegral`. The platform default enables integer mapping only on
AArch64 when `LDBL_MANT_DIG > 64`, where the legacy per-output `long double`
expression otherwise uses software binary128. Apple AArch64 and other targets
retain the legacy default. Forced integer mode is for explicit qualification;
it admits integral rates from 8,000 through 192,000 Hz. Nonintegral rates and
checked-mapper failures retain the original floating expression. Disabled
conversion and 48 kHz remain direct. Reset, history clearing, render allocation
behavior and event ordering are unchanged.

For integer mapping, preparation caches the existing double-blended FIR rows
when `rate / gcd(rate, 48000) <= 147`. The row key is the absolute output frame
modulo that period, with the current declared latency included during row
construction. The original float coefficient subtraction, double interpolation
and FIR accumulation order remain intact. Preparation owns at most 302,232
additional heap bytes; render/reset/history clearing never allocate. Larger
periods and failed mappings retain the original coefficient interpolation.
The cache is converter-specific policy over the existing float coefficient
bank; it neither changes the shared mapper nor enables integer mode on Apple.

For host frame `h`, the output coordinate is `(h - latency) * 48000 / rate`;
negative preroll uses mathematical floor with a fraction in `[0,1)`. Events
reach native frame `ceil(h * 48000 / rate)`. Fractions are rounded separately
to double, so this is numerical compatibility under the declared C1 gate,
not universal legacy bit identity. At enormous absolute counts, legacy
binary64 ceiling can differ by one frame; the retained test documents a
44.1-kHz counterexample after about 9,234 days. Mapping failures do not extend
the old converter's supported lifetime through counter wrap or out-of-range
floating-to-integer conversion.

The round4 standalone qualification compared forced integer and legacy modes
on 414 authored cases: 17 rates, blocks 1/37/256, impulse, DC, tones, chirps,
noise, transients, timed gain changes and four-second decaying tails. All
passed the raw error/level/pitch portions of C1 with unchanged event/native
counts, first activation and latency. The spectral-band gate remains preliminary
until the shared normalized dBFS/mask API is qualified; raw captures are retained
for reanalysis without recapture. 370 cases were Float32 byte-identical; 44 retained differences, maximum
absolute error `1.1641532182693481e-10`. All 414 candidate legacy outputs and
metadata exactly matched the unchanged frozen header. Optimized and
ASan/UBSan tests include no-allocation and history/reset checks. These are
standalone macOS results, not ARM execution, full SDK/bank qualification,
listening acceptance or measured CPU gains.

This staged integration was developed with an explicit include override to
shared commit `dcf2325209287ade07a76de687528e79b7240f1a`. It requires that
API; the combined integration must update the published dependency pin before
a normal clean build. The old installed dependency is not a fallback.

## Optional Vital interpolation prototype

The [Vital prototype](VITAL_PROTOTYPE.md) adds a default-OFF instance profile
for portable wavetable corner interpolation through
`dsp_lab::runtime::vitalInterpolate4`. It batches four independent float32
corner lookups, while Virion retains phase/frame/mip selection and the final
double blending. Native TI2 resource kernels are outside this profile.

This optional API is supplied by the immutable DSP Lab revision in
`requirements-dsp-lab.txt` and requires a separately supplied, pinned
GPL-3.0-or-later Vital header. Default builds use the same shared dependency
without including Vital and preserve scalar arithmetic. The profile is absent from patches and saved state. See the
prototype guide for explicit build flags, setup guards, arithmetic limits and
functional tests; do not infer MPC performance or TI2 sonic parity from this
integration.

## MPC Engine Thread

The Engine Thread switch belongs to the project and is applied on an explicit host audio resume. With the switch off, the MPC callback renders synchronously. With it on, the callback copies sample-offset MIDI and changed patch settings into a preallocated `dsp_lab::rt::SpscQueue`. A dedicated worker owns mutable synth and sample-rate conversion state during playback. It uses the SDK denormal guard and returns audio tagged by host-rate sample position. Host calls and parameter mirroring stay on the callback or existing editor paths.

The added reported latency is the greater of 256 host samples and the host's declared maximum block. The existing output converter reports its own latency in addition to this. Worker mode supports declared blocks up to 8192 frames. A host that sends a callback larger than its declared maximum may request samples before the worker has received them. Missing frames are silent and stale frames are discarded. If the input queue fills, dropped MIDI is recovered by clearing voices and restoring the latest accepted patch and controller state at the next admitted block. The callback never joins the worker. The host's suspension and reconfiguration operations stop it before transferring ownership.

## Build dependency

### TI equalizer coefficient consumer

Ordinary imported EQ with no active distortion now precedes the output
high-pass. Qualified original bus captures at 44.1/48 kHz establish this
ordering: the recovered EQ's internal gain restoration feeds the existing
signed-word high-pass recurrence. This matters when coefficients move or the
word transfer saturates; these stages cannot generally be interchanged.
The distortion and carrier-bank ordering cases keep their separate existing
paths. The shared kernels, native-authored topology, resource formats and
parameter/state contracts are unchanged. See
[the R9 investigation](research/level-cascade-fixes-r9.md) for the complete
300-preset replay and exposed level regressions.

At 48 kHz, imported Rectifier (selector 7) with active EQ has a separately
qualified order: Rectifier, EQ, then the common signed-word high-pass. The
established flat-EQ transfer and deferred carrier-bank path are preserved.
This changes composition only; Rectifier coefficients, mix, delay and shared
kernels are unchanged. See [R10](research/level-cascade-fixes-r10.md) for the
original word proof, full bank replay and connected level regressions.

The EDM256 research candidate retains DSP Lab's double-precision
`biquadTransposed` state/update kernel and `1e-20` denormal floor. Virion owns
the TI-only coefficient design in `ti2_equalizer_controls.hpp`. Mid-band
frequency/Q conversion happens when effective settings reach the effects
consumer, including matrix gain changes. Stored frequency/Q carriers and
native-authored generic EQ retain their existing contracts.

Imported TI shelves use a measured first-order approximation through the same
kernel, with zero second-order coefficients. Positive gains keep a fixed pole;
cuts shift the analog-domain pole before digital conversion. Native quarter-dB
gain carriers convert to amplitude with `exp2(db/6)`. This is a measured control
model, not recovered firmware arithmetic. Calibration and response checks cover
44.1/48 kHz; other rates retain a bounded approximation without a new reference
match claim. Coefficient updates allocate nothing and add no audio delay.

Tempo-synced TI LFO1 and LFO2 use the host clock without scaling it by the
stored Key Follow value. Original preset controls confirm this for both LFOs
and for clocked envelopes. Free-running TI LFO envelopes use their own rate
basis and also ignore Key Follow when selecting the clock. The free-running
Classic Mono clock continues to ignore it. Free-running polyphonic LFOs in
ordinary cycling mode retain Key Follow, and the rate-modulation and LFO3
paths keep their existing clock policies.

These are intentional TI sound changes, separate from the byte-preserving
runtime extraction objective below. Native-authored EQ stays on its original
generic path. See the [EDM256 campaign report](research/edm-parity-256.md)
and response evidence: all66 new
shelf controls pass the predeclared.15dB target, while eleven strong-boost
conditions and a low-frequency Mid boundary remain unresolved. The strong-boost
input-level dependency requires a separate stage investigation, rather than
fitting a compensating gain or clipping the new response.

Install `requirements-dsp-lab.txt` with the Python used by the build before compiling. The pin selects immutable shared source; no sibling-checkout include fallback or copied shared headers are used. Native binaries embed the code and need no Python/DSP Lab installation on a DAW or MPC. Rebuild after upgrading the pin. Retain the existing floating-point flags and denormal behavior.

The MPC Engine Thread build retains the SPSC queue and its contiguous spans
from DSP Lab commit `567bd58a2ed590b79abbea3cfca752ad74a2e2ac`. The R6 candidate
pins its descendant `f0ea53cee4b6d337cccb13ffe4402716fb00cd16`, published in
[draft PR #23](https://github.com/freqheads/dsp-lab/pull/23), which adds optional
logical delay reset without changing that queue.

R6 effect histories select
`DelayLine<double, double, DelayReset::logical>`: double samples/storage, linear
interpolation, read-before-write latency and the existing `1e-20` denormal
cutoff. Preparation allocates and initializes capacity off the callback. Reset
invalidates the sequential valid span in constant time; reads mask each stale
interpolation tap until written again. The default shared physical reset is
unchanged. Virion owns effect admission, the existing effective-Mix smoothing
policy, and cold re-enable after discarding a wet tail. Native wet-work and
allocation tests validate that policy separately from TI2 equivalence or MPC
CPU acceptance.

For CMake consumers, `DSPLab::runtime` works through the installed Python package or an explicit native `DSPLab_DIR`. SDK build entry points obtain the same include directory from DSP Lab. Direct compiler invocations must add `-I` followed by the directory from `dsp_lab.cpp.get_include()`. Virion Make users may instead set `DSP_LAB_INCLUDE` for a Python-free native header installation.

## Regression objective

The objective is unchanged output from the pre-extraction version on the same platform and compiler recipe. It is not a new match claim against a commercial reference plugin. The frozen source commit, settings and procedural signal recipe are in `tests/runtime_reuse.py` and `tests/runtime_reuse_probe.cpp`.

```sh
python tests/runtime_reuse.py --output build/runtime-reuse.json
```

The adapter calls DSP Lab's generic immutable-source comparison API. It exports only tracked source from the specified locally available Git commit, compiles the same probe against baseline and working headers, compares the unmodified result stream byte for byte, retains hashes/commands/compiler identity and removes temporary audio/binaries. It never normalizes, aligns or fits gain. A mismatch fails the command. Keep the baseline commit available locally (fetch it explicitly when using a shallow checkout).

The declared cohort includes 8/44.1/48/96/192 kHz, automation, reset and tails. Callback sizes are 1, 37, 128 and 511 frames, compared at the same schedule. Focus additionally checks spectrum-analyzer levels and the archived limiter. This cohort does not establish universal cross-compiler/ARM output equivalence or replace real host/device and listening validation.

## Extending this integration

Prefer the same block with explicit numeric arguments or compile-time policies when a new usage shares its mechanism. Keep distinct filter topologies, transfer laws and sound-specific coefficient design distinct. Document any new selection here and in DSP Lab's runtime API, add relevant behavior checks, and rerun this oracle plus the existing plugin/wrapper tests. Preserve state IDs, reset/warmup, precision/FMA/grouping, update clocks, approximation functions, stereo linking and latency.

The default probe recipe uses the plugin's contraction setting: explicit off
for FATSTACK/Focus, compiler default for Virion/VoxShift. Use
`--fp-contract off` and `--fp-contract on` to check both modes. Delta smoothing
retains the original single expression so compiler-permitted fusion remains
possible; explicitly fused decay and separately rounded gain/filter kernels
retain their distinct policies.

Recorded local results and scope: [runtime-reuse.json](validation/runtime-reuse.json).

`requirements-dsp-lab-phase.txt` remains an optional frozen research environment.
Use the normal runtime pin for current native builds; keep historical captures
and their tooling environments separate.


The Vital prototype originally selected shared revision
`f6a2010e5830418435390678b2433a5cd073d9f7`; the integer-lane integration above
updates the runtime pin. The existing scalar audio processing kernels retain
their behavior; newer shared FIR/block helpers remain available. Optional build/licensing and measured limits
are recorded in [VITAL_PROTOTYPE.md](VITAL_PROTOTYPE.md).

Further adoption prioritizes reducing Virion-owned DSP maintenance while preserving sound behavior and TI2 similarity. A CPU gain is not required; target resource use must remain acceptable. See the maintenance policy in [VITAL_PROTOTYPE.md](VITAL_PROTOTYPE.md#maintenance-benefit-and-adoption).

## TI insert and modulation level corrections

Imported Classic Delay modes 1–22 share the recovered Send-curve admission.
The independent bandwidth bypass now covers modes 1–22 so Tape Bandwidth
cannot filter Classic ring inputs. Multi-tap, feedback,
history and modulation algorithms are unchanged. Tape retains its own Send
law. No global gain or limiter accompanies this control-admission correction.

The qualified single Arp Input to Phaser Frequency route publishes its signed
Q16 delta with the same newest shared bank-effect frame. Runtime adds the
current base and retains the full frequency word through its existing
`beginVector(..., LiveWords, ...)` path, recomputing derived depth using DSP
Lab's signed fixed-point transfer. The rounded controls readback remains
unchanged. Existing mix/rate/spread/feedback, phase, vector cadence and audio
history owners are retained; unsupported and mixed-writer profiles retain
their earlier path. No new Patch, project or UI field is introduced.

Qualified assigned LFO1 Sample-and-Hold notifications feeding Oscillator Volume
use the recovered half-scale source and clear nine low publication bits. The
source guard leaves its existing random history and clock untouched. Triangle
envelope LFO1/2 values can use the separate optional version-5 envelope resource:
the recovered unipolar curve, notification masking, direct/assigned section
receiver scale and positive depth endpoint are kept distinct from native LFO
carrier units. Earlier resource versions retain their previous behavior.
Dynamic contour offsets retain the existing branch until their notification
history is qualified. See [the value-law report](research/lfo-envelope-triangle-values.md).

Within that optional Triangle-envelope profile, separately guarded consumers
convert the source to wavetable-index raw-step units, raw EQ mid-frequency
Q16 deltas and nonlinear fixed LFO2 cutoff-depth units. A single static-depth
EQ writer uses DSP Lab's floor-shift transfer before exact power-of-two
normalization; mixed/dynamic writers retain the unit-correct real-product
fallback. Retained attach history can still differ by one Q16 word. Fixed
cutoff changes exclude Analog Filter 1, Rectifier and dynamic depth writers.
These given-word receiver laws preserve the existing source clock and do not
establish whole-patch scheduling or waveform parity.

The part-effects profile does not select the voice's Oscillator Volume
destination. Imported destination 22 continues to use the raw A36 section
curve with Expanded FX enabled. In the resource-backed 48 kHz digital
saturation path, an admitted nonzero volume offset also updates each mode's
drive-dependent controls. Modes 1–6 use matching input-drive and output-gain
curves, including Digital's internal pair. Rectifier preserves the fractional
Q16 control and its original bounded transfer. Bit reduction, rate reduction
and saturation filters consume the same prepared control at their existing
update sites. The first-filter design key includes the input drive, and cached
controls belong to each voice, including linked Unison lanes. These updates
add no Patch fields, source evaluations, allocations or audio histories.
For resource-backed TI2 Analog Filter 1 at 48 kHz, destination 22 also supplies
the fractional Q16 drive to the existing Analog coefficient law. The unsigned
static-control API retains its integer behavior. The filter design key includes
that fractional carrier; this changes neither dither advancement nor audio
histories. Native-authored and zero-offset controls retain their existing path.
The supplied-word law is checked against the canonical Moog control component;
this does not establish original live-writer or full-chain scheduling parity. See the
[cascade investigation](research/volume-saturation-cascade.md) for validation
and the explicit full-preset and Analog limits.

Virion retains the selector-specific recovered overdrive graph, Tone/Treble
coefficient design, fixed-word reducer gain/control laws and dry/wet ordering.
Their first- and second-order audio sections compose DSP Lab runtime filter
kernels. This includes placing the supported modern inserts before the part
output high-pass, and applying Patch Volume after the nonlinear insert.
For imported Expanded FX Digital (selector 5), the existing MAIN high-pass
deferral until after Chorus remains. The supported imported Classic family
additionally uses Phaser → Chorus → high-pass; selector 5 outside that family
retains its previous post-Chorus/pre-Phaser route. Both earlier high-pass sites
are suppressed where deferred so its state advances exactly once per frame.
No high-pass coefficient or gain is changed. The
[cascade report](research/volume-saturation-cascade.md) retains the resulting
level regressions and incomplete whole-wrapper qualification.
The new Bit Reducer retains all128 original Quality values as nonautomatable
playback metadata; the historical native oversampling selector remains separate.
Its zero-Drive branch is an exact dry null, and its original graph ignores
High Cut. At48 kHz, imported Rate Reducer also uses retained Quality, the
original capture/interpolation clock and a first-signal clock start; silent
host preroll does not alter the sampled carrier. Other rates retain the earlier
Rate fallback. Gain/Quality setup runs only on control changes and processing
adds no allocation or lookahead. Nine nearly-DC pulse transfer rows and remaining
whole-patch clipping/quietness defects remain unresolved; this research candidate
has not passed whole-chain release acceptance. See [the current measurements and unresolved
whole-chain regressions](research/level-cascade-fixes-r2.md).

The V4 envelope resource supplies the original LFO1/2 key-follow grid.
Virion computes all128 per-note factors at setup, including the imported patch
transpose, then applies the prepared factor and original free-clock ceiling
in the eligible voice path. Original table interpolation/control units remain
local to Virion; no new runtime dependency or Patch/parameter field is added.
Older resources and unqualified receiver modes keep their previous policy.


### TI2 room candidate

Already-started imported recovered Classic Chorus retains ring and phase
processing at zero Mix, matching its allocated-cursor gate. Cold zero Mix and
explicit module bypass retain their separate policies; the first-nonzero
startup guard remains unchanged pending MAIN lifetime evidence. See
[the Chorus history regression](research/classic-chorus-running-zero.md).

The optional private V2/V3 effect resources enable the TI2-specific half-rate
room composition in `ti2_room_reverb.hpp`. It uses DSP Lab signed-word/rounded
transfer primitives and the existing filter arithmetic helpers; geometry,
control curves, topology and acceptance remain Virion-specific. V1 resources
retain their existing path. V3 clock receipts are local derived resources,
not UI parameters or serialized room buffers. See
[the R7 report](research/level-cascade-fixes-r7.md) for exact instruction tests,
admission limits and unresolved full-chain clipping/level regressions.

The local Expanded-chain candidate uses this consumer at the Reverb slot,
after Delay and before Cabinet, under the same original Room guards. Its Send
carrier advances once per frame across bypass/resource/matrix fallback and
refreshes its target during matrix changes. This changes no stored parameter
or serialized audio history. The Room admission restores missing PlukSwl tails
but exposes VerbPad/ES Emotion excess and more CXS near-rail samples. See
[Room admission and Send history](research/room-admission-and-send-history.md)
for the separate edit regression, static controls and unresolved live-bank
coefficient question; this is not a full-chain parity claim.

### Imported Tape dry gain and EQ modulation

`ti2::tapeDelayDryWord` reduces the original Tape raw113 receiver and its
plateau/linear dry curve to integer arithmetic. `tapeDelayDryWeight` interpolates
MIDI knots for continuous native controls. Both static and selective imported
Tape dispatch use this contribution; wet processing, native-authored effects,
Classic delay and the research/expanded paths retain their existing behavior.
This is a dry-path correction, not a recovered complete Tape model.

Imported EQ Mid Gain modulation uses the original 32 dB receiver span and
±16 dB bounds. Native/research/expanded EQ retains its 48 dB span. Frequency
and Q retain their separately checked units. No Patch field, parameter ID,
state layout, allocation or latency changes. See [R8 evidence and remaining
cascades](research/level-cascade-fixes-r8.md).

## Original word accumulator wrapping

The recovered LFO phase and per-voice ring owners use DSP Lab's existing
`sign_extend(value & 0xFFFFFFFFFFFFFF, 56)` to preserve the original signed
56-bit accumulator before its signed24 transfer. Masking satisfies the shared
word helper's payload precondition. This introduces no allocation or reset
policy. The ring owner supports up to 512 source words and gain shifts 0–9;
the canonical graph context supplies the matching partition exponent.
`research/check_large_voice_vectors.py` qualifies legacy and expanded component
cohorts independently against original instructions in optimized and sanitizer
builds. These checks do not establish complete instrument or device parity.

The explicit TI2 common-body distortion boundary composes DSP Lab signed-word
extension, fractional interpolation and integer transfers for selectors1–7 and
12–17. Virion owns the original type records, addresses, transfer/control laws,
lookup masks and graph topology. `ti2_distortion_common_word.hpp` masks payloads
before `dsp_lab::sign_extend`; its Wide kernel preserves signed56 accumulator
wrap, while Fold preserves the distinct raw A1 word boundary. Actual resources
and controls are published at the original64-word service boundary. The typed
word-output path keeps Rectifier's shared PART histories in `SingleOutputOwner`
and commits them with POSTMIX across retained graphs. See
[Investigator070](research/ti2-completion-100/agent070.md) for qualification and
remaining automatic-owner boundaries.

## Original Classic Delay word owner

`ti2_classic_delay.hpp` composes the original positive-mode P50C93 delay at its
existing 64-word scheduler visit. DSP Lab's
`advanceCircularAddress24(address, signedDisplacement, {32766, 0x7fff}, direction)`
retains each absolute address after the original single correction; a later
operation calculates its region from that address. Neighboring memory is never
folded into the allocation. The backing aperture is the existing actual
`resource_completion::HeapWords`, supplied explicitly by the executing owner.
`FixedWriteJournal<Word, std::uint32_t, 128>` forwards staged neighbor writes;
publication waits until the complete POSTMIX transaction succeeds.

Setup restores the actual aligned allocation, DMA-populated words and physical
part snapshot. Processing allocates nothing and adds no buffering latency.
The canonical aperture, when it covers the allocation, supplies the current
physical words and receives the successful transaction's stores. Callers
serialize original visits and retain the borrowed aperture's lifetime. Missing
words return `missingMemory`; neither allocation nor DMA completion is inferred.
The part's delay state survives retained old/new graph visits and is independent
of graph construction, MIDI note-off and panic.

The rate/tempo, ramp coefficient, LFO partition exponent, random source and
control events are original words. There is no host-rate or milliseconds
conversion. The original nonlinear controls, filter design, right/left order,
phase accumulator fractions and explicit reset/snapshot ownership remain in
Virion. See [agent068](research/ti2-completion-100/agent068.md) and run
`research/check_classic_delay.py` with owned firmware/original libraries for the
component oracle and native transaction checks. Tape selectors, the distinct
Reverb subregion, ordinary streaming playback and hardware qualification are
separate work.

The explicit56BD5 distortion boundary (`ti2_distortion_rate_word.hpp` and
`ti2_distortion_rate_graph.hpp`) composes the same published DSP Lab signed-word,
interpolation and integer-transfer helpers for selectors8–11/18–19. Virion owns
the original quantizer/sample-hold/filter programs, coefficient tables, short
immediates, exponent/control construction, dry/wet graph and cooldown. Resources
contain every required observed table word; no missing cell is synthesized.
The64-word graph adds no buffering or latency. Stateful legacy visits require
the actual canonical PART X35/Y35/X36/Y36 owner; modern Rate Reducer instead
retains its three original graph words per channel. Copy/rollback and POSTMIX
commit preserve these separate identities. The original DMAC boundary retains
its subword precision before the final shift. See
[Investigator071](research/ti2-completion-100/agent071.md) for exact-component
qualification and the remaining live-control integration boundary.

## TI2 Classic Reverb part subregion

`ti2_classic_reverb.hpp` composes the original P50C8F/P50F14/P51004
negative-mode graph using DSP Lab's signed24 interpolation, floor/limiting
transfers, convergent rounding, explicit circular-address policy and fixed write
journal. MAIN563A9/56576 adjusts both original part pointers by0x1B before
P50C93, so Reverb runs after the selected57323 Delay graph and before Character.
These two actual part subregions have separate canonical histories in the
shared `word_output::SingleOutputOwner`; retained Runtime generations do not
own independent effect copies.

Setup supplies authenticated private resources, an actual populated16382-word
aligned allocation snapshot and literal original part state. Each visit supplies
its original executing-DSP clock/rate/global coefficient context. No host clock,
startup clearing, allocator success or DMA completion is inferred. The exact
word API requires either that restored owner's context or explicit observed
words proving the immediate null gate; unknown Reverb state rejects the visit.
Raw260's retained LFO-rate side effect can require the actual Y4696C lookup
predecessor. The shared Classic helper's optional predecessor preserves old
callers and rejects a required missing value.

The64-word input is downsampled to32, processed through the original retained
pre-delay/filter and complete lattice, and reconstructed with the original
left/right interpolation histories. Processor latency is the original effect
itself; no additional block latency is introduced. Mode and type publication
retain histories. The explicit P50EF5 setup constructor clears its original
cells and invalidates both allocation caches while leaving the caller's actual
heap intact.

Two persistent Graph buffers are allocated at setup (66824 bytes each on the
qualified build). Rendering allocates nothing, stages into the work buffer and
commits after all MAIN/POSTMIX checks. Delay's128 ordered stores forward into
Reverb's reads, with canonical heap aliases preserved. After Delay-then-Reverb
publication both ring caches refresh from the final actual aperture. Borrowed
simultaneous-owner heap contexts must name the same serialized aperture covering
both rings. Missing memory fails atomically; single-wrap addresses are never
substituted with repeated modulo or zero samples.

`tests/ti2_classic_reverb_test.cpp` runs synthetic ownership contracts without
arguments and accepts a private resource path for parser/resource coverage.
`research/check_classic_reverb.py` additionally runs the untouched original
instruction components, actual two-DSP rate-context replay and affected native
suites using installed `get_include`. The published dependency qualification,
controls, exact original word counts, aliasing counterexamples and remaining
allocator/streaming/hardware limits are recorded in
[Agent069's report](research/ti2-completion-100/agent069.md). This remains an
explicit component API, not complete normal Single playback.

The later5658C..565A2 graph has been identified independently as the raw511
signal delay, through receiver565A8 and its sole literal566B1 store. Its
neutral API names use `raw511LateDelay`; legacy enum aliases preserve their
ordinals. It remains explicitly unsupported and is independent of Classic
Delay/Reverb activation. No external-input exclusion is inferred for it.

TI2 selectors20–25 additionally use `ti2_distortion_spice_word.hpp` and
`ti2_distortion_spice_graph.hpp`. Their original56C09 graph copies private
Y555FF..Y55862 neighborhood resources and the5BCA7 Wide record. Resources
are explicit observed memory epochs, with an initialized mask; an unavailable
lookup rejects the vector without updating audio or histories. `Sources`
supplies actual drive, tone, unity, rateY43, lookup offsetY16, X1FA8 and Y17
words. Observed callbackY16 is1; it is never inferred from the sample rate.
The six distinct nested templates preserve their filter order, additive
first-order destinations, nonlinear records and graph-private histories.
Shared DSP Lab034a2c5 integer dot, interpolation, filter and transfer kernels
supply arithmetic; plugin code retains the firmware-specific composition.
Typed visits process this graph after Filter Bank and before HP, stage its
histories until successful POSTMIX, and add no allocation, buffering or latency.
Their histories do not own or reset retained legacy PART X35/Y35/X36/Y36.
ordinals. `ti2_raw511_late_delay.hpp` now implements its exact producer and
64-word writer/readers, independently of Classic Delay/Reverb activation.
`Setup::raw511LateDelay` restores the two actual allocation descriptors;
`Visit::raw511LateDelayContext` supplies the canonical executing-DSP heap and
vector geometry. A missing allocation remains the observed null pointer and
produces the original zero output; no successful allocator/DMA event is inferred.

The writer advances its retained cursor before writing, mirrors the original
secondary bank when present, and the reader replaces the lane while extending
X1F48 activity. Its cached current-plus-previous gate includes the original
trailing-zero visit. Processing occurs after late tail retirement and before
POSTMIX. The complete transaction stages at most256 heap stores and forwards
newest Raw511 stores, actual Reverb stores, then Delay stores before canonical
memory. Reverb records all 736 actual stores and clears that journal on null
visits and commit. POSTMIX failure preserves heap, descriptors and caller output;
success refreshes earlier effect caches after the final Raw511 writes.

The published034a2c5 DSP Lab addressing/journal helpers supply checked single-wrap
AGU arithmetic and bounded stores. No processing allocations, host-rate guesses
or fallback delays are introduced. Original O2/UBSan component comparisons and
synthetic composition contracts are documented in [Agent073's report](research/ti2-completion-100/agent073.md).
Automatic allocation service, normal MIDI streaming and hardware parity remain
separate integration requirements.

## Original Classic Chorus word owner

`ti2_classic_chorus_word.hpp` implements Classic selector1 at its original
64-word pre-HP visit. It composes the published DSP Lab signed-word transfer,
fixed interpolation, exact circular-address and fixed-write-journal helpers.
Virion retains the two1024-word Y-space ring topology, full56-bit LFO return,
control producers and physical PART51–5C state. Construction requires the
actual allocated/populated words; processing adds no buffering and allocates
nothing. Failed output transactions preserve canonical memory and histories.

External Y rings share the canonical X/Y heap. A borrowed, synchronous
`classic_delay::Context::priorWrites` forwards Chorus128 stores into subsequent
Delay and Reverb visits. Their successful commits preserve execution order;
returned runtime contexts clear this borrowed pointer. No source or host clock
is inferred. See [investigator074](research/ti2-completion-100/agent074.md) for
exact original/native qualification, missing modern variants and the separately
identified MAIN5654E EQ/Phaser subchain.
## Rotary multirate helper composition

`ti2_chorus_multirate.hpp` composes the published DSP Lab full-width address
policy, fixed journals and integer transfers at the original Rotary helper
boundaries. Virion owns the private geometry lookup, Y-space scratch layout,
constructor arguments, two-history feedback design and node order.

Setup/restore require actual geometry rows and modifier state. Sampler/join
require actual absolute X-space buffers, prefixes and tails; they return staged
`FixedWriteJournal<Word, unsigned, 1024>` writes and next histories. Own writes
forward before borrowed reads. The graph owner publishes them only after its
complete successful transaction. Missing words reject, with no zero-neighbor or
host-rate substitution. The original sample phase is retained; no extra host
block queue is introduced. See the [helper contract and qualification](research/ti2-completion-100/root-rotary-multirate.md).

Raw511's canonical descriptor correction uses
`FixedWriteJournal<Word, unsigned, 260>` for 256 payload and four cursor stores.
Full records in the supplied canonical aperture override retained snapshots;
partial records reject. Descriptor and payload writes commit together. See the
[descriptor ownership correction](research/ti2-completion-100/root-raw511-descriptors.md).


### Literal MAIN EQ and Phaser

`ti2_classic_eq_phaser_word.hpp` supplies the omitted56388 subchain at
MAIN5654E, between selected Distortion and Chorus. Original EQ50773 and
Phaser509D6 retain shared PART37–50, original interpolation/transfer laws,
phase/descriptor cells, scratch and physical48-word Phaser histories. Shared
DSP Lab034a2c5 fixed filters, interpolation and bounded journals provide the
arithmetic mechanisms; mappings, topology and authenticated resources stay
in Virion. Fifteen receiver bindings update the existing canonical PART
snapshot. Allocation preserves reused payload and returns actual manager,
chain and allocation changes for publication by the caller.

The explicit word-output owner requires actual restored state/context or an
explicit immediate-null observation. Vocoder51161 is excluded by the input
scope and must satisfy its original inactive X93/Y116 predicate. Missing
observations reject the visit. Phaser stores forward into later Delay,
Reverb and Raw511 reads before publication; POSTMIX failure preserves heap
and retained PART history. Returned contexts clear borrowed journal pointers.
Processing allocates no memory and adds no host latency. Exact O2/UBSan
original-word checks and native owner/rollback/alias gates are described in
[Agent077's report](research/ti2-completion-100/agent077.md); automatic normal
playback, resource transport and hardware qualification remain separate work.

## Original VariSlope conditional stereo sections

`ti2_filterbank_varislope.hpp` composes the three original Filter Bank models
LP 9, HP 10 and BP 11. Their MAIN port arguments are the literal in-place pair
`1E80/1EC0 → 1E80/1EC0`; this adapter does not infer arbitrary graph-buffer
aliasing. Three independent stereo `fixedSecondOrder24Q22` section histories
use DSP Lab's published integer/filter/interpolation helpers. Virion retains
coefficient design, private table identity, 5AB72/5AC42 control programs,
constructor argument order and both 54E29/54E8A conditional joins.

The second/third sections retain separate original cooldown counters. A zero
amount runs until its real counter expires; skipping section 2 also preserves
section 3's counter. The full-amount threshold skips coefficient regeneration
and reuses the preceding coefficient row. Controls and visits preserve each
section's audio histories; only a genuine new graph constructor clears them.
The old 59674 numerator now accepts positive f2 produced by these cooldown
states and preserves the original full56 band-term/add/sub wrapping. Its
previously supported nonpositive-f2 domain remains unchanged.

`CoefficientWrites` is the explicit six-cell result (Y34 and Y38–3C) of an
executing coefficient producer. `Graph::producedScratch()` has no value until a
successful visit. `Result.filterbankCoefficientWrites` is present only for an
executed, successful XFade 5–8 or VariSlope 9–11 join; dormant visits do not
republish stale graph values. The existing `XFadeProcessor::generate` accepts
an optional `CoefficientWrites*` output and leaves it unchanged on failure.
These values describe stores for the actual canonical DSP owner to apply;
they do not create an independent authoritative scratch owner.

Setup parses exactly 11,027 bytes (32-byte header plus 3,665 signed24 words) after
the caller authenticates the private firmware/resource provenance. Resources
contain the original control curves, endpoint neighbors and denominator
surface, rather than sampled coefficient contexts. Every executing visit
requires explicit actual Y16=1, X1FA7 reload and Y43 rate words; there is no
host-rate conversion or synthesized clock. Consumed coordinates use their
original nonnegative signed24 stored domain. Mix and the separately named
Resonance coordinate are unused by these three audio topologies; ShapeRight
has its actual model-specific coefficient role.

`Graph::process(resources, context, storedControls, rateY43, audio, frames)`
accepts even component vectors 2–128 within the supplied fixed array; the
word-output runtime supplies its established 64-word geometry. It validates
inputs and commits histories/output only after the complete visit succeeds.
Processing allocates nothing, performs no I/O and adds no buffering latency.
The low-level coefficient helpers require validated resources. The runtime
copies the graph with other mutable histories, publishing it only after
successful POSTMIX; failed visits, dormant prefixes and independent copies
retain their correct histories. Private resources remain setup-only. See
[Investigator079](research/ti2-completion-100/agent079.md) for the exact-component
cohorts and remaining automatic compiler/host integration boundaries.

The cached model2 Wavetable boundary (`ti2_wavetable_word_source.hpp`) composes
DSP Lab's signed-word transfers, exact interpolation and retained raw56
non-restoring divider. Virion owns the pitch/sharpness producers, original
phase/FM sequencing, decoded-wave band/frame design, template port bindings
and sample topology. The descriptor producer566C6..56782 updates existing
canonical primary owners. The caller supplies actual decoded resources,
absolute sample base, RNG/cache owners and neighboring phase words; missing
cells are never synthesized. Y:E and Y34 remain in the existing primary owners.
The result preserves every observed shared scratch store and publishes only
the actual phase/output prefix. Setup can bind immutable resources; processing
is allocation-free and adds no buffering latency. See
[investigator076](research/ti2-completion-100/agent076.md) for exact-component
O2/UBSan evidence and pending published-divider qualification. Automatic
advanced frontend, graph/cache allocation and complete playback remain open.

### Explicit TI2 HyperSaw word source

ti2_hypersaw_word_source.hpp implements the authenticated model 1
P569F9 graph, including actual table distribution, retained density, Cross-Sync,
paired sub stream, nine conditional saw histories and original prepare/integrate
tails. Source::service consumes model 1 control descriptors and actual private
resources, explicit physical buffer identities, original vector geometry,
canonical FX random owner and borrowed primary Y34/Y35/Y57F0F/X1F16 cells.
All processing is fixed-word and allocation-free. Publication is atomic; missing
inputs and unsupported partial buffer aliases reject.

The original exponential frequency/period producer is shared with Wavetable2
through advanced_control::pitchFromExponential. DSP Lab supplies its arithmetic,
interpolation and non-restoring division primitives. The divider publication
and final immutable-pin replay remain pending. These explicit APIs do not yet
establish automatic normal-renderer, quality, outer Unison or full-preset parity.
See [agent081](research/ti2-completion-100/agent081.md) for the exact admission,
ownership and original-interpreter qualification scope.

The original Tape Delay1–3 (`ti2_tape_delay_word.hpp`,
`ti2_tape_delay_memory.hpp`, `ti2_tape_delay_graph.hpp`) composes DSP Lab's
fixed24 filters/interpolation, exact single-correction addressing, bounded
journal and raw56 nonrestoring divider. Virion retains the three distinct
send/feedback topologies, coefficient laws, retune/crossfade history, actual
allocation descriptors and original64-word cadence. Reverb and Raw511 observe
ordered Tape stores and complete-allocation clears through a synchronous
TI-specific predecessor adapter. POSTMIX success publishes all memory/state;
failure preserves it for retry. No buffering latency or processing allocation
is added. Actual allocation/DMA and the borrowed canonical aperture remain
caller responsibilities. See [Investigator075](research/ti2-completion-100/agent075.md)
for development-header qualification and the still-required immutable-pin and
normal-playback gates.

## Original modern Chorus word owners

`ti2_modern_chorus_runtime.hpp` adds the original Vintage2, Hyper3, Air4,
Vibrato5 and Rotary6 graphs at the64-word pre-HP boundary. Setup supplies the
actual resolved records, continuations, allocations and buffer words; visits
supply the executing-DSP scratch, modifiers and live control cells. Rotary
composes the original multirate helpers and its nested low-pass graph. Private
resources come from `research/extract_modern_chorus.py`.

The owner stages its full ordered journal until successful POSTMIX. Later
processors consume only partial staged lookups, followed by older predecessors
and canonical memory. The modern context uses `precedingOwner` and `precedingWord`; Classic Delay
and Reverb use `earlierOwner` and `earlierWord`. Returned contexts clear both
fields. All callbacks return partial staged values only. See
[investigator078](research/ti2-completion-100/agent078.md) for the exact oracle
cohorts, explicit producer requirements and remaining integration gates.

## Original cached Grain Simple and Complex sources

`ti2_grain_word_source.hpp` composes literal Grain models4/5 with the existing
Wavetable pitch/phase/cache selector and sampler. It preserves separated
center/ratio controls, full56 scaling, Complex half-phase and independent
signed-detune drift/phase-shift histories, constructors and the original window
join. The compatible `wavetable_word::sampleVector` helper factors the existing
sampler's output and canonical scratch publication for advanced-source reuse.

Control tables and decoded waves remain immutable setup resources. Processing
accepts explicit signed24 original words, compiled fill argument, cache base
and phase prefetch tails; vectors are powers of two2–512. A failed visit leaves
all output, owner state, random state and canonical scratch unchanged. Copies
retain independent graph histories. No processing allocation, I/O or additional
buffering latency is introduced. Original code composition, parameter mapping,
state and resource interpretation remain Virion-owned; shared arithmetic,
interpolation, divider and workspace mechanisms remain DSP Lab-owned.

See [investigator082](research/ti2-completion-100/agent082.md) for exact original
and native cohorts, preserved failures, the fill/compiler boundary and pending
published-divider/normal-renderer qualification.

## Original cached WavePWM source

`ti2_wavepwm_word_source.hpp` implements the literal model3 source graph using
model2's shared cached selector/sample components. Virion owns its control
curves, thirteen-node order, constructors, phase/FM and detune histories,
wrapped phase offset and two final gain states. DSP Lab supplies exact integer,
interpolation and transfer mechanisms. No private wave/table data is embedded.

The setup-bound resource owns33 private spread words and borrows the existing
immutable decoded wave library through `wavetable_word::Resources`. Every visit
requires actual working controls, cache-base identity, two prefetch tails per
sample pass and explicit final-gain alias geometry. It retains the canonical
primary Y34/Y:E owners and publishes the shared random pair/cache flags only
after a complete successful visit. Failure preserves output, histories and all
caller-owned scratch. The typed component accepts power-of-two2–512 vectors,
allocates nothing and adds no buffering delay. Arbitrary compiled-memory aliases
and automatic cache/compiler/quality/Unison scheduling remain separate.

The shared Character `GainVector` geometry admits512 frames/shift9 for the two
literal source gain nodes; its arithmetic and the Character renderer's own
limits remain unchanged. Investigator082's separately qualified `sampleVector`
compatibility delta is a prerequisite. See [investigator083](research/ti2-completion-100/agent083.md)
for the original O2/UBSan, constructor, canonical scratch and native allocation
cohorts. Final immutable divider-pin qualification remains pending.

## Original Formant source composition

`ti2_formant_word_source.hpp` binds the two authenticated Formant6/7 profiles
and composes the shared cached Grain/Wavetable graph with its distinct literal
subtract/add/add center producer. Actual X1E70, compiler fill argument, decoded
sample base, phase tails and canonical scratch/RNG owners remain explicit.
Vectors2–512 preserve original transfer/rounding, histories and zero allocation;
failed visits publish nothing. Grain4/5 keep their original warp path, while
Formant6/7 bypass that unused stage. See
[investigator084](research/ti2-completion-100/agent084.md) for original/native
qualification, the focused compatibility delta and remaining published-divider,
compiler/cache/scheduler/quality/full-renderer boundaries.

## Original source template bindings

`ti2_source_bindings.hpp` composes DSP Lab's published8192-entry fixed journal
with Virion's original57DA5/57DC4 compiler frame/tag rules. The caller supplies
canonical absolute24-bit X readers and writable-address predicates, actual
register cursors and Y16=1. Each successful operation stages all stores; the
caller publishes only after its enclosing constructor transaction succeeds.
Failure preserves cursors and previously staged stores. The component allocates
nothing and performs no I/O; it runs no firmware in the native plugin.

`ti2_source_binding_resources.hpp` consumes authenticated private model0–7
source templates and implements the literal57DFB dispatch before registering
thirteen source ports. Unknown epochs/tables, missing cells and capacity errors
remain explicit. The model0 inactivity branch is the original selected branch.
The module does not fabricate decoded samples, temporary buffers or successful
allocation outcomes. See [investigator085](research/ti2-completion-100/agent085.md)
for bounds, exact original/native cohorts and the remaining full compiler/cache
producer chain.

## Original wave-cache producer components

`ti2_wave_cache_producer.hpp` composes original cache lookup/pending registration,
usage aging, packed spectral decode, checked metadata allocation, scratch save/
restore and the existing resource manager's synchronous/deferred release paths.
All values come from explicit canonical X/Y reads and actual allocator state;
DSP Lab's fixed journal stages partial stores. No C++ heap allocation or I/O
occurs in these primitives. Their large fixed temporaries still require final
device stack qualification.

The private data adapter in `ti2_wave_cache_resources.hpp` binds packed ROM
indices1–99 and authentic static source0, including the original5FB87 waveform;
5FB90 remains a distinct pending definition. It does not fill absent heap tails
or treat a pending cache as decoded. `AgeCursor` exposes per-row background
continuations, while genuine DMA completion and full budget scheduling remain
owned by the executing service/event scheduler. See [investigator086](research/ti2-completion-100/agent086.md)
for exact original/native cohorts, ownership and remaining integration limits.

## Literal waveform-cache FFT and band publication

`ti2_wave_cache_fft.hpp` composes the original5FCA2/5FD0D fixed-point cache
producer with investigator086's actual decoded spectra, metadata and workspace.
It uses DSP Lab's checked24-bit reverse-carry address helper in addition to the
existing normal circular, fixed integer and bounded-journal APIs. This new
shared helper remains a separately qualified development dependency until its
published immutable pin is installed; no generic FFT or locally vendored
addressing substitute is used.

The caller supplies actual register/status words and canonical read backing.
The native processor reloads the fixed low workspace, preserves full56
accumulation/rounding and stages original ordered stores. Failure leaves the
published plan and backing unchanged; rendering allocates nothing. A complete
frame returns the real next budget-check or workspace-release entry rather
than inferring scheduling or resource completion. See
[investigator087](research/ti2-completion-100/agent087.md) for signatures,
qualified geometry,365,203,471 original checks per O2/UBSan build, actual99-source
pipeline coverage and remaining automatic-renderer boundaries.

## Original program cache loading

`ti2_program_code_relocation.hpp` composes DSP Lab's `FixedWriteJournal` and the
existing TI stored-word/accumulator transfers for original P53B41 first-fit
allocation, P57D81 descriptor loading and P57D5E/P57D72 bootstrap. The caller
supplies authenticated canonical X data, writable X/P regions, the actual P/X
external split and the qualified linear M0/M5/M6 calling context (plus M4 for bootstrap). Unknown layout
or missing data is an explicit error; real allocation misses preserve the
original high runtime entry.

A complete compiler transaction owns its X journal and `program_code::Programs`.
On-chip P writes are pending separately. External P/X aliases are staged in the
same X journal, so subsequent X stores retain their original order. Publish the
X journal and then `publishPrograms` only after complete constructor/liveness
success; the latter clears pending P state. Roll back both journals on a later
failure. Processing allocates nothing and adds no audio buffering. Read/write
callbacks must be nonthrowing and retain their backing lifetime through commit.

The original DEBUG prefix and copied boundary overlap are intentional. This
producer neither patches copied instructions nor frees/reference-counts code.
Native signal processing continues through recovered C++ ports; private code
words model the original compiler/resource state. See
[investigator089](research/ti2-completion-100/agent089.md) for original/native
qualification and remaining full-renderer/scheduler integration.


## Original source descriptor compiler

`ti2_descriptor_compiler.hpp` composes the authenticated source 0–7 binding
producer with original 54C07 emission, all 32 source constructors, 54C2A symbolic
reference census, 54C72 physical scalar/vector storage reuse and 54D3F globals.
The 551CC cold/retained bootstrap and 551AA storage-allocation prefix require
callbacks that stage actual canonical allocation changes. Actual 089 P-code
relocation joins the same enclosing X/P transaction. Missing memory, allocation,
constructor, handler or relocation fails without publishing partial state.

The optional bounded emission manifest follows real source-wrapper ownership
and 57DC4 completion. Renderers consume canonical final node arguments; literal
1F03 and prior buffer tails remain original values. Model 0 reads primary
Y:C00 audio, a different bank from the X:C00 compiler stack. The caller supplies
actual addressing, Y16, Y2C, tables and allocation/reset lifetimes. No heap
allocation or added audio buffering is introduced. Complete compiler scheduling,
551AA orchestration, cache ownership, retirement and normal renderer admission
remain separate. See [investigator 088](research/ti2-completion-100/agent088.md)
for signatures, bounds, transaction rules and exact original O2/UBSan validation
against installed published DSP Lab 4c2807e.


## Event-interleaved TI2 waveform-cache service

`ti2_wave_cache_service.hpp` composes the actual cache producer and fixed FFT
with the authored budget/aging/pending-source/workspace-restore/release order.
DSP Lab owns fixed journals, address arithmetic and fixed-point primitives;
Virion retains the firmware-specific addresses, branches and event semantics.

`service::begin(actualRegisters, actualSR)` validates and copies the actual
register context. `step(read, manager, cursor, actualR7, scratch, result)` produces
one journal transaction and the next value-owned cursor. `actualR7` is the actual
producer pointer at that checkpoint; no host callback budget or guessed elapsed
cost substitutes for it. Callers serialize each successful ordered journal and
resource-manager publication before the next step or DMA event. X/Y use the
producer's canonical shared-external-address convention. `Scratch` must be
preallocated and exclusive to a call. Readers and backing memory remain caller
owned. Inputs and output are unchanged on failure; scratch is disposable. No
processing call allocates, performs I/O, retains a reader, adds audio buffering,
or publishes canonical memory itself.

`issued(before, after)` captures the original fixed-source DMA's token and
already-published payload value. `completeDma(read, manager, transfer, event,
plan)` requires the genuine vector18 event, matching issue/block and completed
hardware registers, actual IRQ R6/M6/full56 A context, and all earlier fill words
visible in canonical backing. Stale tokens, incomplete hardware and unpublished
payloads are rejected. The event adapter stages original IRQ save words and
queue advancement; it never invents DMA completion. Actual Y4D/source changes
must be reflected in the explicit resource-manager input before issuing another
transfer. `serviceCompleted` implements the separate CPU reclamation at P53C24.
Reset starts with a newly supplied valid canonical owner/context; cursor copies
hold values, while resource-manager heap views remain borrowed and must be
rebound when duplicating memory. Allocation failures and malformed/missing
resources are explicit statuses, with output publication deferred until success.

The maintained `research/check_wave_cache_service.py` gate compares 638,446,660
original/native values per O2 and O1+UBSan build: all100 source identities,
1014 produced frames,273 real budget pauses/resumes,727 genuine DMA interrupts
and405 CPU reclamation calls. Native synthetic/authenticated checks cover
late-tail rollback, stale/busy events, payload-publication guards, independent
copies and zero processing allocations. These are component/event-state
qualifications; normal host playback, source graph integration and hardware
scheduling remain separate work.

### Canonical compiled source visits

`ti2_compiled_source.hpp` executes source models 0–7 from the original descriptor
compiler's emitted manifest and its published X argument records. Control cells,
phase/drift/gain histories, HyperSaw conditional branches and impulse buffer,
shared Y4A/Y4B random state and sampler scratch remain in canonical memory.
Model 0 performs its actual Y-to-X copy after the primary source owner has
produced Y:C00. The binding stack at X:C00 is a separate on-chip bank.

`compiled_source::process(emission, sourceIndex, readBank, journal, result)` takes
a nonthrowing `readBank(wave_cache::Space, address)` callback returning an
optional signed24 word. The caller owns both low memory banks, aliased external
RAM and an 8192-entry DSP Lab write journal. Processing allocates nothing, does
no I/O and adds no buffering latency. Success appends the complete source visit;
failure leaves the supplied journal and result unchanged. Commit the journal
only with the original graph/control/cache owner's complete transaction. Retain
the old graph's memory until its last admitted visit has finished.

`ti2_canonical_wave_source.hpp` reads cache metadata and samples directly; it
does not construct a decoded `WaveLibrary`. Static 5FB87, pending 5FB90 and an
allocated table that is still being produced retain their actual identities.
The pending definition's scale 0 samples its actual canonical words. Every
interpolation read and prefetched phase word remains required, including the
blend path's final discarded third tail read. Missing reads reject atomically.
Compiler phase/output buffer reuse observes the original prefetch order.

`compiled_source::Owner` value-owns the manifest and source identity. Engine's
`bindTI2CompiledSource` and `processTI2CompiledSource` additionally check Engine
identity, native voice/lane generation and an ownership epoch. Copies and copy
assignment cannot borrow another Engine's binding; panic, prepare and voice
assignment reset invalidate earlier epochs. Explicitly invalidate an Owner
before the original graph owner releases its argument storage.

These hooks require the actual original compiler/control/cache schedule. They
do not change ordinary native rendering or establish complete preset playback,
quality/outer-Unison scheduling, final source/filter admission, ARM cost or
listening parity. Existing decoded-library source APIs remain separate and
retain their previous compatibility behavior. See
[investigator091](research/ti2-completion-100/agent091.md).


### Canonical TI2 physical memory owner

`ti2_canonical_memory.hpp` owns the TI2 P/X/Y banks used by the recovered
compiler, receivers and processors. Addresses below `0x20000` retain distinct
P/X/Y storage; external addresses `0x20000..0xbffff` share one physical word.
`canonical_memory::Owner::prepare(Seed*, count)` allocates storage and applies
actual loader words in order. It does not infer a boot image. An unspecified
word remains absent, even when its backing allocation contains zero.

`read(Area, address)` and `read(wave_cache::Space, address)` return optional
signed24 words. `write(Area, address, value)` publishes an actual initializer or
kernel store. `publish(journal)` validates a complete DSP Lab write journal
before publishing its ordered stores; invalid addresses or words preserve the
whole image. Journal keys use the recovered canonical convention: low X has no
prefix, low Y has `0x1000000`, low P has `0x2000000`, and external keys have no
bank prefix. A malformed external bank-prefixed key is rejected.

Preparation and value copies may allocate. Reads, individual writes and journal
publication allocate nothing, perform no I/O and add no sample latency. Copies
own independent word and presence storage. `clear()` forgets initialized words
without releasing storage. Callers serialize access and retain the complete
bank owner for all readers of a graph. This supplies physical storage only;
actual cold initialization, reset/service timing, resource loading and normal
Engine admission remain their respective owners' work. See
[canonical memory qualification](research/ti2-completion-100/root-canonical-memory.md).


## Canonical live Single controls

`ti2_live_controls.hpp` joins byte/Q16/native plain-ID and MIDI ingress to
original Smooth/replay and a canonical callback receiver. DSP Lab owns its
fixed journal; Virion owns descriptor identity, source/part scopes, control
units and TI callback laws. Successful visits publish authored/current words,
actual part mode/countdown and the shared retained-owner queue atomically.
Copies relocate transaction contexts; Engine copies require a fresh binding.
Actual retirement services are explicit. The concrete alias uses investigator093
canonical receivers, not caller-captured control snapshots.

The original O2/UBSan owner gate checks21504 states/build across3 retained
Single owners and all21 Smooth modes, including owner-specific flush and
retirement. Native checks cover55 existing stable IDs/6060 importer inverses,
concrete canonical receiver publication, copy/reset/rollback and noalloc.
Unrecovered physical UI inverses and absent receivers reject explicitly. The
normal renderer still needs the actual canonical-bank/bootstrap/compiler and
service coordinator; this component does not invent those producers. See
[INV092](research/ti2-completion-100/agent092.md).

## Original Single arpeggiator words

`ti2_arpeggiator.hpp` composes DSP Lab's existing fixed write journal and signed
integer floor/nearest-even transfers with Virion-owned original TI2 pattern,
clock, physical-key and note-selection semantics. It consumes canonical words
and private factory/user resources at actual addresses, produces raw ordered
note/program owner requests, and allocates nothing. Its synchronous consumer
must execute the corresponding original owner in the same provisional journal;
unsupported consumers reject atomically. No host-tempo scheduler or native
voice fallback is added. See [the exact request contract and qualification
limits](research/ti2-completion-100/agent094.md). Ordinary renderer activation,
full note/Unison admission and output-ring/peripheral consumers remain separate
parent-owned work. The native regression uses the existing canonical-memory
owner and a test endpoint recorder; it does not establish complete audio parity.


### Original startup and auxiliary callbacks

The canonical startup owner reconstructs authenticated local loader stores,
physical RAM ownership, heap/resource/code/compiler initialization, internal
part descriptors and original voice templates. Its separately named fresh
OsTIrus allocation models the proven initial backing and retained self-test
words once; warm overlays preserve state. The strict memory owner still rejects
missing reads. Linked allocation, resource-chain retirement, program selection
and frame save/load share canonical journals and actual manager state. See
[startup ownership](research/ti2-completion-100/agent095.md),
[program contexts](research/ti2-completion-100/agent096-program-context.md) and
[root qualification and reference limits](validation/ti2-completion-100-startup-root.json).

The [auxiliary receiver owner](research/ti2-completion-100/root-auxiliary-receivers.md)
adds79 bare raw callbacks, actual filter history transitions and modern control
stores. Its startup/control context is distinct from CB4 ingress. Neither these
components nor internal descriptor counts establish complete default replay,
Multi-mode support or ordinary MIDI playback. Virion's Single-mode target and
external-audio exclusions remain unchanged.

The boot RAM owner publishes actual master/slave RAM stores and requires the
retained R5 for post-default tuning. Raw and linked allocation share the actual
resource-manager journal and retain distinct DMA arm/completion events. Program
rebuild exposes a required part-snapshot continuation for higher identities;
[explicit Single-mode observations](research/ti2-completion-100/agent095-single-identity.md)
confirm those identities are used by Single mode. Physical note control shares
actual hold, pedal, mode and key-history stores with note admission.
[Integrated root checks](validation/ti2-completion-100-startup-resource-controls-root.json)
qualify these components separately from complete startup and playback.



## Canonical matrix/control integration (investigator093)

The canonical receiver provides196 ordinary ordinals (170 callbacks plus26 selectors) and actual descriptor-keyed pre512 pressure/pitch ingress. `receive` and `receiveDescriptor` execute CB4; `dispatch` bypasses it for projected coordinates. `receiveSustain` requires096 actual P535A3 continuation. Live queue mirroring/adoption preserves in-callback P51ADD cancellation. Case93 scans literal2*X49236 records through the canonical bank. Component O2/UBSan qualification does not close mutable469xx–475xx lookup reads or full P51AA9 X0/L3/Y481A2 wrapper context;098 must compose and prove these contracts before playback completion. See `docs/research/ti2-completion-100/agent093.md` and `docs/validation/ti2-completion-100-agent093.json`.

The [canonical clock alignment owner](research/ti2-completion-100/agent097-clock.md)
executes the original three-LFO note alignment using current canonical ratios,
actual loaded/detached program context and shared musical-clock words. Its
note-call adapter returns actual register outputs. [Root optimized and sanitized
checks](validation/ti2-completion-100-clock-root.json) cover sparse reads, rollback,
copies and zero processing allocations. The complete564CB initializer remains
a separate integration dependency.



## TI2 canonical note and program-event ownership

`ti2_note_owner.hpp` composes DSP Lab's fixed write journal and integer transfer/
raw56-division mechanisms with actual TI physical/work/program identities. It
owns ordinary/mono/retained-key admission, physical outer-Unison pairing and
phase cache, graph-budget admission, program/work retirement, real resource
reclamation/DMA plans, sustain/hold, private key-scale resources, queued player
records and the original output ring. Program selection/frame loading and
physical control scans use maintained shared TI owners. No native Engine voice
allocation or heuristic timing/steal policy substitutes for original ownership.

`processOwned`, `processOwnedKernel`, `processArpeggiator`, `processQueue` and
`processDirect` keep canonical stores and fixed value source/resource state
pending until complete acceptance. External physical aliases use the canonical
key; missing actual reads, required register/peripheral context or continuations
reject atomically. Resource heap borrows must reference an initialized canonical
span and be rebound after copying/resetting its memory owner. Processing
allocates zero memory; there is no host-frame or nominal-tempo conversion.

Sources consume `Call&`, a staged canonical Read and the same journal. Actual
P564CB initialization, P51AA9 live-control flush and P52CAD queued MIDI routing
require their real surrounding owners. P56119 already composes the qualified
canonical clock owner. An absent continuation returns false. Accepted register,
peripheral, resource and memory state publish together through the outer owner.
This component does not activate the ordinary renderer or establish audio,
wrapper, hardware or CPU parity. API/evidence details are in
[agent096](research/ti2-completion-100/agent096.md).



## TI2 canonical note and program-event ownership

`ti2_note_owner.hpp` composes DSP Lab's fixed write journal and integer transfer/
raw56-division mechanisms with actual TI physical/work/program identities. It
owns ordinary/mono/retained-key admission, physical outer-Unison pairing and
phase cache, graph-budget admission, program/work retirement, real resource
reclamation/DMA plans, sustain/hold, private key-scale resources, queued player
records and the original output ring. Program selection/frame loading and
physical control scans use maintained shared TI owners. No native Engine voice
allocation or heuristic timing/steal policy substitutes for original ownership.

`processOwned`, `processOwnedKernel`, `processArpeggiator`, `processQueue` and
`processDirect` keep canonical stores and fixed value source/resource state
pending until complete acceptance. External physical aliases use the canonical
key; missing actual reads, required register/peripheral context or continuations
reject atomically. Resource heap borrows must reference an initialized canonical
span and be rebound after copying/resetting its memory owner. Processing
allocates zero memory; there is no host-frame or nominal-tempo conversion.

Sources consume `Call&`, a staged canonical Read and the same journal. Actual
P564CB initialization, P51AA9 live-control flush and P52CAD queued MIDI routing
require their real surrounding owners. P56119 already composes the qualified
canonical clock owner. An absent continuation returns false. Accepted register,
peripheral, resource and memory state publish together through the outer owner.
This component does not activate the ordinary renderer or establish audio,
wrapper, hardware or CPU parity. API/evidence details are in
[agent096](research/ti2-completion-100/agent096.md).


### Canonical source initialization

`ti2_canonical_source_voice_init.hpp` composes actual P564CB source initialization
with current canonical LFO/pitch/noise resources, shared RNG and physical/expanded
state. The note-call adapter returns original register words and publishes only
through the provisional journal. Its explicit C79-only matrix provider shares
that transaction and must not invoke P37B. `VoiceOwner<>` now defaults to the
recovered `canonical_control::DynamicMatrixOwner`; the rejecting placeholder is
removed. `initialize(receiver, matrixResources)` or the overload taking original
control resources and metadata binds that implementation before processing.
[Source ownership and scope](research/ti2-completion-100/agent097.md)
and [exact original/native checks](validation/ti2-completion-100-agent097-source.json)
remain separate from ordinary rendering and complete preset/hardware qualification.

The custom-LFO callback P4F579 reads live descriptor and sample words through
`detail::LfoResources::customSample(wave, warped)`. `wave` is the original low16
selector; `warped` is a signed24 word. The optional signed64 result preserves the
full interpolated accumulator before the original final ASR. Its visit-local
reader forwards provisional stores, allocates nothing and retains no separate
sample cache. Missing or invalid physical words reject the transaction. It adds
no latency or smoothing. Decoded `lfo_words::Resources` supplies the same method
for its authenticated, bounded loader-resource view; that file format does not
change. The [replacement report](research/ti2-no-fallback-removal.md) records the
original-instruction checks and remaining ordinary-renderer integration.

`Engine::configureFreshTI2CanonicalControls(..., matrixResources)` binds the same
original resources/receiver to both control ingress and source initialization.
`initializeTI2CanonicalSource(call, read, journal)` executes P564CB/P56119 through
that bound native source owner. The caller supplies the actual physical/program
identities and register context; writes remain provisional until the outer
canonical transaction commits. Processing allocates nothing and adds no clock,
latency or native modulation conversion. The caller serializes visits on the
executing bank. Setup is atomic, copied workers must rebind, moves transfer and
clear the old binding, and prepare clears both bindings. Missing matrix resources
or a non-48k internal rate return failure before processing. This explicit
canonical endpoint does not replace the complete ordinary MIDI renderer.

The canonical register owners use DSP Lab's published
`advanceDsp56300Address24` to compose actual R/N/M registers, including indexed
forms. The [published dependency checks](validation/ti2-completion-100-address-register-published.json)
verify its full-revision remote installation, generic original AGU comparisons
and packaging. Concrete TI2 owners still require their own register-context and
processing checks; this helper alone does not activate ordinary playback.


The [canonical Moog owner](research/ti2-completion-100/agent100-moog.md) executes actual P4FFD2 with live resource words, original code-tap writes, actual indexed/postincrement modifiers and shared histories/RNG. Its register carrier is shared across TI2 canonical call owners. Classic source/saturation graph composition remains under integration; the qualified component adds no floating fallback.


Native Analog Boost's floating bus adapter composes the maintained
`analog_boost_word::Owner` and DSP Lab's `fixedFirstOrder24Q22` kernel. Original
curves, raw225/226, coefficient production, one-visit guard, part-effect ordering
and admission belong to Virion. The adapter owns a continuous64-frame coefficient
clock and signed24 input/decode boundary, without claiming original MAIN service
or owner-lifetime parity. No generic filter replacement or extra smoothing is
introduced. See [its contract](research/ti2-analog-boost-integration.md).

The [canonical voice graph caller](research/ti2-native-voice-graph.md) composes
native primary/third sources, controls, filters and output through the original
continuations. It uses DSP Lab `LatestWriteJournal<int32_t,unsigned,8192>` only
for the audio stage's final RAM image, after physical alias canonicalization.
The outer `IndexedWriteJournal<int32_t,unsigned,8192>` retains all ordered
receiver/queue events and their duplicate-capacity behavior. Both are fixed
storage with no processing allocation or sample latency; only successful stages
publish. Copy/clear costs include the ordered journal's fixed lookup index.
Missing words and capacity failures preserve context, results and journals.
The linked report separates exact canonical graph checks from the still-open
ordinary streaming/MIDI/MAIN-effect integration.

The canonical shared-LFO and classic EQ/phaser/delay/reverb graph uses
DSP Lab's pure raw56 accumulator classifier to retain the independently live E
condition while keeping an unavailable complete copied status word unknown.
The published pin `6250403bde67f4715bdb65bd2812be23cd615b2d` combines that API with
the existing ordered/indexed/latest-value journal policies. Its journal header
is unchanged from the preceding pin. The actual caller arithmetic-mode
projection, SSH stack and loop address remain explicit Virion inputs.

`Engine::processTI2CanonicalFXGraph` executes native shared-LFO, matrix,
EQ/phaser, classic delay/reverb and postmix nodes against the caller's retained
canonical bank. It accepts current native receiver services or an explicit
typed receiver policy. No host sample rate, control defaults, status flags or
resource epoch is inferred by this endpoint. The caller must publish successful
journals to the same bank and supply its actual frame context. Whole-graph
rejection preserves registers, callback policy and the preceding journal.
The ordinary renderer does not yet own this complete canonical frame lifecycle.

The [common-distortion stream](research/ti2-native-common-distortion-stream.md)
uses the same pinned DSP Lab fixed-point kernels as its vector graph:
`fixedSecondOrder24Q22ShiftedFeedforward<5, nearestEven>` for the projected
treble section, signed24 interpolation for private folding records and the
existing exact gain/biquad transfers. Virion owns selector12..17 topology,
coefficient producers,64-sample cadence and retained histories. The typed
`beginOriginal`/`begin` and `step` APIs require explicit original resources and
word controls; they infer no float bus scale. Failure is transactional at begin
or at one stereo sample, with zero processing allocation and zero buffering
latency. Whole-vector rollback remains the vector graph's separate contract.

`CommonRuntime` now binds that stream into ordinary/expanded Effects for
selectors12..17. It uses the existing normalized signed24 Engine/Character bus,
native control coordinates and modern MAIN globals, with no fitted gain.
Resources are immutable setup-time copies propagated into voice banks; rendering
allocates no memory. Its48kHz/64-frame control clock and selector/reset policy
are explicit adapter contracts, separate from full TI2 owner/pool scheduling.
See the [playback qualification](research/ti2-native-common-distortion-playback.md).

`distortion_rate_word::ModernStream` and `ModernRuntime` similarly bind the
original56BD5 reducers18/19 to ordinary/expanded Effects. DSP Lab supplies the
same signed24 interpolation, integer transfer and gain-ramp primitives used by
the qualified vector graph. Virion owns coefficient tables, topology, original
Quality/Drive/Mix coordinates, wide phase within each64-frame vector and the
48kHz adapter lifecycle. No fitted scale, first-signal clock shortcut, sample
buffering or processing allocation is added. The native resource is copied at
setup and propagated to voice banks; rejection never chooses the removed
legacy or portable reducer. See the
[modern reducer qualification](research/ti2-native-modern-reducer-playback.md).

`distortion_spice_word::Stream` and `Runtime` bind the original56C09 spice
selectors20–25 to ordinary/expanded Effects. They use the same pinned DSP Lab
fixed-point interpolation, filter, integer-transfer and gain-ramp primitives
as the vector graph. Virion owns original topology, coefficient design,
Drive/Mix/Tone/High Cut coordinates,64-frame control cadence, retained histories
and48kHz adapter lifecycle. The59587 addition preserves the separately rounded
wide result before destination limiting. No fitted bus gain, buffering,
latency or processing allocations are added. Immutable private tables are
bound at setup and propagated into voice banks; unsupported configurations
reject instead of choosing the removed legacy/portable spice code. See the
[native spice qualification](research/ti2-native-spice-distortion-playback.md).

`distortion_rate_word::LegacyStream` and `LegacyRuntime` bind56BD5's old
reducer/filter selectors8–11 to ordinary/expanded Effects. They reuse the same
pinned DSP Lab integer transfer/interpolation and original gain-ramp primitives
as their qualified vector graph. Virion owns quantization/filter/rate topology,
coefficient design/tables, narrow PART selector/Drive/history publication,
64-frame phase/control cadence and48kHz adapter lifecycle. The original wide
rate phase is transferred only at vector end; PART histories publish then.
The private bundle contains the qualified live48kHz rate globals, rather than
loader defaults. No fitted gain, buffering, latency or processing allocations
are added. Missing/unsupported resources reject selection. See the
[old reducer/filter qualification](research/ti2-native-legacy-reducer-playback.md).

`distortion_classic_word::LegacyCommonStream` and `LegacyCommonRuntime` bind
Digital5/Rectifier7's56B80 graph to ordinary/expanded Effects. The same pinned
DSP Lab signed24 interpolation/transfer, shifted first-order filters, biquads
and original gain-ramp primitives serve both vector and sample schedules.
Virion owns the staged Digital multiplies, asymmetric Rectifier transfer,
coefficient design/tables, PART publication,64-frame controls/cooldown and
48kHz adapter lifetime. The private bundle supplies static Drive/common data
and qualified globals, with no primary curves or mutable Wave Shaper epoch.
Processing adds no fitted gain, buffering, latency or allocation. See the
[Digital/Rectifier qualification](research/ti2-native-digital-rectifier-playback.md).


`distortion_classic_word::PrimaryStream` and `PrimaryRuntime` bind Soft2 and
Medium3's56B80 graph and P506DE/P0B62 interpolation to ordinary/expanded Effects.
They reuse the pinned DSP Lab signed24 interpolation/transfer, shifted
first-order filters, biquads and gain-ramp primitives. Virion owns the original
complete immutable curve neighborhoods, coefficient design, PART publication,
64-frame controls/cooldown and48kHz adapter lifetime. The new private bundle
requires every Soft/Medium curve mask; it does not certify the outer Light/Hard
neighbors. No fitted gain, buffering, latency or processing allocation is added.
See the [Soft/Medium qualification](research/ti2-native-soft-medium-playback.md).


`distortion_classic_word::WaveShaperStream` specializes the same maintained
common legacy sample schedule as Digital/Rectifier, with separate6-only
admission. `WaveShaperRuntime` binds the existing decoded FilterTables sine,
Drive/gain owner and the primary bundle's graph coefficient controls. The pinned
DSP Lab signed24 interpolation/transfer, shifted first-order filters, biquads
and gain ramps retain original arithmetic. Virion owns the signed wrapping,
129-cell reachability, control/resource epoch, topology and48kHz lifecycle.
The broad wave-memory aperture stays unavailable. No fitted scale, buffering,
latency or processing allocations are added. See the
[Wave Shaper qualification](research/ti2-native-wave-shaper-playback.md).

## Native TI2 audio peripheral section

The [audio-peripheral contract](research/ti2-native-audio-peripherals.md) binds
DSP Lab's `FixedEventClock<unsigned, Capacity>` to TI2 ESAI/DAX clock and request
ownership. The current immutable dependency is
`a5805e7b7645f9d62a6ecd4030991bab52bf9edf`; its journal policies retain the
existing ordered receiver events and latest-value audio image semantics.
Clock-domain selection, dividers, FIFO eligibility, concrete interfaces, word
processing, IRQ handling and acceptance remain Virion-owned.

`Engine::serviceTI2CanonicalAudioPeripherals` receives a retained device state,
actual instruction/model-cycle counters, the actual CPU/request context and
bounded RX/TX sink facts. It adds no sample latency or processing allocations.
Late failures preserve every owner. Its returned effects publish only on
success, and its deadline covers the audio section rather than the complete
peripheral set. `Engine::dispatchTI2CanonicalAudioInterrupt` shares that same
state and requires an authenticated caller/code epoch. Neither API invents
startup, a CPU instruction, mode, missing frame or completed board event.

The new dependency and final Engine source preserve the five-rate ordinary
renderer probe exactly. This section's native and original-device checks do
not activate or qualify the complete ordinary canonical renderer.


### Original Saw value and optional envelope V6

`ti2::lfo_words::sawAtGivenPhase(phase, contour, exponential, inverse)`
factors the existing TI2 Saw callback without changing its word arithmetic.
It accepts a signed 24-bit phase, expanded contour in `0..0x7fffff`, an
authenticated 110-word exponential curve and five-word inverse curve. It
returns the original bipolar/unipolar words and retained accumulator, or
unavailable for invalid coordinates. It allocates nothing and mutates no
clock, phase, history, trigger, fade or envelope owner. The ordinary recovered
dispatcher reuses this function.

`ti2::envelopeSawAtGivenPhase(tables, phase, rawContour)` accepts the raw
`0..127` contour and applies its original endpoint expansion. It requires both
optional curve flags. Envelope resource version 6 appends `lfoSawInverse` to
the complete V5 data; versions 1–5 keep their existing words and behavior and
report this new adapter unavailable. No fake full LFO resource is constructed.
The private upgrader `research/upgrade_lfo_saw_envelope_tables.py` reuses the
existing authenticated firmware readers, verifies the V5 curve and preserves
every existing resource byte except the version header. Extracted words stay
local. This capability adds no Patch/UI field or automatic audible profile.

Actual combined-root checks pass six optimized and three ASan/UBSan suites,
including resource versions/bounds, callback state, descriptor/clock ownership
and the Triangle Engine regression. The static V5-to-V6 upgrade also matches
the independently retained resource hash and preserves its core bytes. All
owned test artifacts were removed. No LSan, full SDK/ARM/device, listening or
whole-patch fidelity qualification is implied by these component checks.

### Canonical Tape saturation audio

`ti2_canonical_tape_saturation_audio.hpp` composes the pinned DSP Lab raw56
arithmetic, signed transfers, DSP56300 address updates and indexed pending
journal with the TI2-specific P5BD34/P5BD77 schedule. It consumes actual current
drive/gain/curve/geometry words, X/Y E/F scratch and retained caller context;
it does not design coefficients or derive geometry from a host callback.
The main count Y26 admits1..255, conditional prescale count Y25 admits1..256.
Ordered overlap, pending forwarding, full data/address outputs, real stack
admission and atomic rollback are preserved; full SR stays caller-owned.
It is registered for original and authenticated copied threaded graph entries.
[Qualification and remaining integration](research/ti2-native-tape-saturation-audio.md)
distinguish this endpoint from ordinary approximate Tape wet playback.

### Canonical Tape color and branch

The native P54DF3/P5ABDA/P595BD/P596A1 bodies use actual constructor records,
current coefficient/curve memory and caller-owned registers/pending writes.
`ti2_canonical_tape_color_filter.hpp` reuses the maintained TI2 ClassicVisit
scaled rounding/transfer schedule over pinned DSP Lab primitives, preserving
paired overlap, signed Y27, history stores and actual M6 restoration. Y26 admits
1..255; the filter's actual-entry stack carrier must admit its two-word DO frame.
The coefficient API admits only direct continuation and Tape callback5960E;
other callback shapes remain explicitly outside this contract. The relative
branch requires no journal headroom. Full SR/hardware-stack ownership stays
separate. [Cohorts and remaining integration](research/ti2-native-tape-color.md).

### Copied native FX instances

`canonical_fx_code::Bindings::add(source, actual, copiedWords)` records each
actual native-code instance. Repeating an identical binding is idempotent;
multiple actual entries may share a source only with the same copied length.
Overlapping ranges, conflicting entries, wrong known ABI lengths and more than
1,024 bindings reject without changing the existing registry. Unknown bodies
remain reserved solely for collision detection; they do not become executable.
Storage is fixed and binding/lookup performs no allocation or I/O.

`source(sourceEntry, actualEntry=0)` returns the requested instance. With zero
actual entry it succeeds only for a unique source. `actual(actualEntry)` remains
an exact lookup. `returnPC(sourceEntry, originalReturnPC, actualEntry=0)` maps
an in-body nested return through that same instance, excluding the shared
prefetch slot. Missing, ambiguous and out-of-range inputs return no binding.
Callers must reauthenticate their current code epoch through the existing
compiled manifest admission; a registry does not retain program lifetime.

Copied matrix and shared-LFO wrapper dispatch passes the actual executing
entry to nested return mapping. Direct unique-instance wrapper callers remain
compatible with the existing optional arguments. `canonical_default_graphs`
also accepts the optional trailing actual-entry argument for explicit multiple
copies. Registers, pending stores and callback state still publish atomically.
The change adds no buffering or signal latency. See the
[Tape program join](research/ti2-native-tape-program-join.md) for its declared
reference cohorts and remaining ordinary-playback boundaries.
