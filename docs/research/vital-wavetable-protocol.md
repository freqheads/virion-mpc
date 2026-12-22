# Vital wavetable prototype protocol

The question is whether Vital's four-float SIMD arithmetic is a useful optional
implementation of Virion's portable wavetable corner interpolation. This is a
consumer integration and precision study, not a TI2 sound-match experiment.

Freeze the starting Virion source at
`34b49b4435de35559450d39abbb654e7ffaaba6b` and Vital at
`636ca0ef517a4db087a6a08a6a8a5e704e21f836`. The optional dependency lock in DSP
Lab supplies the header digest. Record final working-source digests, compiler,
flags, platform, dependency state, and result hashes before interpreting results.

The fixture contains three original procedural frames per table: a fundamental,
a low harmonic and a high harmonic, with declared phase changes between frames.
It uses no firmware, extracted wavetable, reference recording or commercial
preset. `tests/vital_wavetable_probe.cpp` defines the exact sample recipe.

## Checks and thresholds declared before measurement

1. **Scalar compatibility:** compile the same default-mode probe against the
   frozen and changed Virion headers. Require identical unmodified float32
   output bytes. Cover 8/44.1/48/96/192 kHz, blocks 1/37/128/511, portable
   wavetable and classic-table paths, and one/four notes. Include note starts,
   position/interpolation/filter automation, pitch bend, note releases and panic
   followed by retrigger. Run both compiler-default contraction and explicit
   contraction OFF. This is a same-platform result, not universal compiler proof.
2. **Candidate precision:** in the optional build, compare scalar and Vital
   output at 44.1/48/96 kHz, blocks 1/128, both portable oscillator paths and
   one/four notes: 24 cases, each 8,192 stereo samples. Require finite outputs
   and maximum absolute error no greater than `2e-5` full scale for this bounded
   fixture. Use offset zero, no gain/phase/delay fitting and no normalization.
   Record raw residual and level/spectrum measurements through DSP Lab. Passing
   this implementation tolerance is not a listening or TI2 fidelity verdict.
3. **Functional contracts:** reject unsupported/invalid backend selection;
   preserve scalar defaults, instance isolation and preset bytes; preserve
   selection through prepare/panic; prohibit backend changes while notes are
   active; check lookup boundaries and zero allocations while processing.
4. **Host CPU screening:** only after explicit quiet coordination. Reuse
   `scripts/benchmark.cpp`; compare both backends in the same optional binary
   at 48 kHz, block 128 and four notes. Use both original procedural presets,
   one second of sounding warmup, two measured audio seconds and eight pairs
   per preset, alternating AB/BA order. Report every CPU/wall result, medians
   and ranges. A median CPU reduction of at least 5% in both presets is a
   screening result worth further investigation, not MPC qualification.

The optional build uses separate float subtract/multiply/add and
`-ffp-contract=off`. The scalar default retains the original float subtraction
with double fraction/product/addition. Final frame/mip blending remains double
in both profiles. Precision differences are intentional and stay opt-in.

Native TI2 resource-specific oscillator kernels bypass this portable-table
adapter. They must remain unchanged. No result from these fixtures demonstrates
faster native TI2 source rendering or a closer reproduction of TI2 sound.

## Run

Build the default and optional targets as described in `../VITAL_PROTOTYPE.md`.
With the consumer's DSP Lab environment active:

```sh
python comparison/vital_wavetable_prototype.py \
  --vital-include /absolute/vital/src/synthesis/framework \
  --build-flags='-O2 -std=c++17 -ffp-contract=off' \
  --build-log /absolute/compiler-invocations.log \
  --output /absolute/new-validation.json
```

The script consumes existing `build/vital-wavetable-probe` and records its
digest. Run correctness with no competing source writes. For a separately
coordinated timing window, use `--timings-only --quiet-window-confirmed` with
`build/vital-benchmark` already built. The flag records caller coordination;
it does not pause other jobs or establish CPU isolation automatically.

Large result streams and procedural resources are kept in DSP Lab temporary
workspaces. Retain only scalar evidence and hashes.
