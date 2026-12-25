# Virion and shared runtime DSP

Virion composes the header-only [DSP Lab runtime API](https://github.com/freqheads/dsp-lab/blob/e7ed8b6bdfff04e5ea280a23a2f020f4bece1d47/docs/RUNTIME_DSP.md).
This extraction shares processing mechanisms while retaining this plugin's sound-specific design, parameter/state contracts and signal-chain timing.

| Usage | Shared configuration | Local behavior retained |
| --- | --- | --- |
| Effects delays | `DelayLine<double>`; linear interpolation; `1e-20` write floor | Each effect selects its capacity/time/modulation; read-before-write ordering and minimum one sample remain. |
| Effects filters | `biquadTransposed<double>` with `1e-20` state flushing | EQ/tone coefficient design and settings remain local; TI2-specific filter kernels are separate. |
| Control smoothing | Double delta smoothing; absolute settling tolerance `1e-12` | Keep the existing milliseconds-to-coefficient calculation and sample cadence. |
| Voice/oscillator paths | Specialized voice kernels remain local | No changes to oscillator/envelope tables, firmware/resource semantics, voice allocation or native-rate adaptation. |

## Independent integer filter lanes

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
