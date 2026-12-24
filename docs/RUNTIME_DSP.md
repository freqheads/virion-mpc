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
voice's Unison lanes. No samples or histories are shared between lanes.

Paired processing is default-OFF. When explicitly enabled, the Engine admits
it on AArch64 NEON at Unison 4–8 only when both
filters use the ordinary recovered integer kernel. Analog, bypass, generic,
lower-Unison and other architectures use the original scalar renderer.
`Engine::setPairedFilterProcessing(bool)` is a setup-time override: it rejects
changes while AMP voices are active and is neither a Patch field nor a saved
parameter. Enabling it cannot override the architecture/filter admission
guards. Rebuild consumers after this header/pin change; Engine binary layout
compatibility is not promised.

`make test` includes independent literal rounding/saturation cases, two-lane
history and cross-excitation checks, plus 128 Engine comparisons across routes,
Unison changes, voice steals, sustain, reset and callback sizes without audio
thread allocation. Exact same-platform output is the compatibility objective.
The measured performance domain and adverse callback results are recorded in
[the round3 report](research/polyphonic-cpu-round3.md); this is not a claim of
universal spike reduction, hardware qualification or new TI2 sonic parity.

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

## Build dependency

Install `requirements-dsp-lab.txt` with the Python used by the build before compiling. The pin selects immutable shared source; no sibling-checkout include fallback or copied shared headers are used. Native binaries embed the code and need no Python/DSP Lab installation on a DAW or MPC. Rebuild after upgrading the pin. Retain the existing floating-point flags and denormal behavior.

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
