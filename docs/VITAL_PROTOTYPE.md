# Optional Vital wavetable lookup prototype

This prototype evaluates Vital's four-lane float SIMD implementation inside
Virion's portable wavetable lookup. It does not replace the synthesis engine.
The default backend remains scalar, and ordinary builds have no Vital source
or library dependency.

The experimental backend interpolates four table corners together: the two
selected wavetable frames at their lower and upper mip levels. Phase wrapping,
frame selection, mip selection, oscillator clocks and the final double-precision
mip/frame blends remain Virion's existing code. The four gathered corner
interpolations use `dsp_lab::runtime::vitalInterpolate4`; DSP Lab owns the reusable
SIMD adapter, and Virion owns the table and engine policy.

## Scope and arithmetic

The backend applies only to the portable `Wavetable` resource path, including
the portable classic spectral fallback. Resource-native TI2 wave/classic,
HyperSaw, grain, envelope and filter kernels keep their existing routing.
In particular, native TI2 wavetable paths bypass the portable lookup entirely.
This prototype therefore does not demonstrate a native TI2-source speedup or
closer TI2 sound.

Scalar corner lookup currently subtracts two float table values and performs
the interpolation with a double phase fraction. The candidate uses float
fractions, differences, products and sums before returning to double blending.
Rounding differences are expected. The optional Make targets use
`-ffp-contract=off` for an explicit multiply/add comparison; that flag is not
added to default builds. Record compiler, architecture, contraction/denormal
settings and exact source when comparing another target.

Gathering four noncontiguous corner pairs and packing SIMD lanes can cost more
than it saves. A successful build, or a standalone four-lane kernel result,
does not establish complete-engine efficiency or MPC performance.

## Build the optional target

`requirements-dsp-lab.txt` pins the shared adapter at published commit
`f6a2010e5830418435390678b2433a5cd073d9f7`. Install that requirement into the
chosen build environment. The new adapter is an explicit prototype; the
existing shared scalar audio kernels retain their behavior.
No editable installation or sibling-checkout include fallback is required.

Supply the external Vital framework directory explicitly. The reviewed source
is [Vital commit `636ca0ef517a4db087a6a08a6a8a5e704e21f836`](https://github.com/mtytel/vital/tree/636ca0ef517a4db087a6a08a6a8a5e704e21f836),
with `src/synthesis/framework/poly_values.h` SHA-256
`e31805d35e0c8fe5ba5277f7e6a8ce38dbea1d5c0876f15bf55eca9cb4d4671a`.
Retain the upstream license and source-origin record beside that external copy.
No Vital source is vendored into Virion or DSP Lab's default runtime.

```sh
make vital-prototype \
  PYTHON=/path/to/environment/bin/python \
  VITAL_FRAMEWORK_INCLUDE=/path/to/vital/src/synthesis/framework
```

This builds and runs scalar-only and optional functional tests and builds
`build/render-sequence-vital`. Other optional targets are
`build/vital-wavetable-probe` and `build/vital-benchmark`; building them does
not run a timing campaign. These targets receive `VIRION_ENABLE_VITAL=1`,
the validated DSP Lab Vital opt-in flags and the explicit external include.
Default `make all test` recipes do not receive those flags.

On a macOS command-line-tools setup that cannot locate libc++ headers, use the
same SDK/compiler configuration for both baseline and candidate. For example,
append `-isystem /path/to/MacOSX.sdk/usr/include/c++/v1` to the declared
`CXXFLAGS`; obtain the installed SDK location with `xcrun --show-sdk-path`.

Vital's header is GPL-3.0-or-later. An optional program that incorporates it
must be distributed in compliance with those terms, including corresponding
source and license notices. This local prototype is not a new plugin release
or a change to the licensing of unrelated existing files.

## Select the backend

```cpp
virion::Engine engine(48000);
if (!virion::wavetableBackendAvailable(virion::WavetableBackend::vitalFloat4)) {
    // This binary was built without the optional Vital dependency.
}
const bool selected = engine.setWavetableBackend(
    virion::WavetableBackend::vitalFloat4);
```

Call setup methods while rendering is stopped. The setter returns false for an
unavailable/invalid enum or a change while voices are active, leaving the prior
selection intact. Re-selecting the already active backend is a no-op. Selection
is instance-local, defaults to `scalar`, and survives `prepare` and `panic`.
It does not mutate shared wavetable resources, `Patch`, preset bytes or MPC
parameter/state schemas.

The existing renderer accepts a nonpersistent override:

```sh
build/render-sequence-vital output.wav patch.virion events.tsv 48000 48000 \
  128 - portable-wavetables.bin - 0 --wavetable-backend vital-float4
```

Use `--wavetable-backend scalar` for the paired scalar condition. A binary
without Vital rejects `vital-float4` before creating the output WAV. The flag
does not synthesize missing resources or redirect native TI2 kernels.

Low-level callers may also pass the optional fifth parameter to
`Wavetable::sample(phase, increment, position, interpolate, backend)`.
Unsupported explicit selections throw `std::invalid_argument`; normal engine
rendering only receives a previously accepted backend. Existing four-argument
and shorter calls retain scalar semantics.

## Functional acceptance

`tests/vital_wavetable_test.cpp` checks both scalar-only and opt-in builds:

- 7,200 lookup conditions across 64/256/4096-sample tables, independent frame
  material, phase wrapping, mip boundaries, endpoints, stepped/interpolated
  frames and nonfinite input handling.
- Exact default-versus-explicit scalar lookup bits. The opt-in candidate must
  exercise different float corner arithmetic and remain within the declared
  `2e-6` absolute bound for these synthetic materials.
- Audible low-gain portable wavetable and classic-fallback fixtures, with the
  same `2e-6` absolute output bound against scalar. This is a selected bypass
  cohort, not a universal error or listening threshold.
- Exact event/callback consistency at 1, 37, 128, 511 and 2048 frames for equal
  initial engine lifetimes; no lookup/render/panic allocations; setup guards;
  independent instances sharing resources; retained selection after reset;
  and byte-identical serialized presets across backend selection.

Frozen-source regression, stage/complete-engine timing, native TI2 reference
fidelity and physical MPC qualification are separate results. Use DSP Lab's
existing provenance, immutable-source comparison and timing mechanisms for
those measurements. Keep an experimental backend opt-in unless its declared
cohorts and actual target measurements justify another decision.


## Initial measured result

These figures describe prototype commit `56a87906dde3c75008359d137a815617e0918917`, before later main-branch setup and note-on optimizations. They remain acquisition-time evidence, rather than a fresh benchmark of the combined main branch.

The declared [protocol](research/vital-wavetable-protocol.md) was run on an Arm64
Mac using Apple Clang, with original procedural resources only. The
[validation receipt](validation/vital-wavetable-prototype.json) retains cohort
results and every paired CPU trial.

- The default scalar output matched the frozen source byte for byte over 80
  cases (5,242,880 bytes), under both compiler-default and OFF contraction.
- All 24 optional precision cases passed the predeclared `2e-5` output bound;
  the largest observed difference was `7.450580596923828e-9` full scale.
- The optional SIMD API and complete consumer probe compile for the SDK's
  Cortex-A17 ARM32 and Cortex-A55 ARM64 targets. Those were compile-only checks.

After five active DSP/UI chats acknowledged a quiet window, eight paired trials
per preset alternated scalar/Vital and Vital/scalar order. Each trial used
48 kHz, block 128, four notes, one second of sounding warmup and two measured
audio seconds in the same optional binary.

| Portable case | Scalar median CPU | Vital median CPU | Result |
|---|---:|---:|---|
| Wavetable | 50.857 ms | 50.852 ms | Essentially unchanged |
| Classic spectral fallback | 78.099 ms | 80.999 ms | 3.7% higher median CPU |

Neither case met the predeclared 5% CPU-reduction screening criterion. The
backend remains experimental and default OFF. These results do not justify
replacing the scalar implementation or establish a TI2 match or MPC speedup.
No device installation or listening acceptance was performed.


## Maintenance benefit and adoption

The purpose of further Vital reuse is to reduce Virion-owned DSP maintenance
while preserving Virion's sound and similarity to TI2. CPU improvement is a
useful measurement rather than a requirement for adopting a maintained
component. Processing cost, memory, polyphony and latency must remain acceptable
for the target MPC workload.

This first stage establishes the dependency, build and verification boundary
and retains the scalar implementation as a reference. Substantial maintenance
reduction comes from delegating complete DSP components and removing redundant
Virion implementations after sound and lifecycle validation. Review the amount
of owned algorithm code and compatibility scaffolding together.

For each replacement, retain Virion's parameter/state contract, event timing,
reset behavior and TI2-specific control laws. Compare both the previous Virion
implementation and the applicable TI2 reference cohort, with declared sonic
thresholds. A close match to the existing scalar implementation alone does not
establish a TI2 match. Default-backend changes remain separate reviewed changes.

The original CPU screening threshold and all recorded trial results above are
preserved. The current integration remains optional while larger component
reuse and target qualification are evaluated under this maintenance objective.

The [main integration receipt](validation/vital-main-merge.json) records conflict-resolution checks against the newer main branch, independently of the original timing study.
