# Native TI2 wavetable and HyperSaw kernels

This is the initial-kernel report. See the [version-3 follow-up](ti2-native-oscillators-v3.md) for original classic waves, dynamic HyperSaw events, note-on phases and submix controls.

The native engine now has opt-in original TI2 wavetable lookup and the recovered
fixed-period, unsynchronized HyperSaw saw path. The firmware is used by separate
research tools. Virion rendering uses C++ arithmetic and private lookup data;
no firmware interpreter or emulator is linked into the native audio engine.

**The requested exact oscillator/full-patch match is unfinished.** Classic
oscillators still use the earlier portable/sampled implementation. The new
HyperSaw voice adapter does not reconstruct every firmware control, sync, sub,
note-on or transition path. Keep these experimental paths opt-in: the full-bank
median spectral error gets worse, despite exact component arithmetic.

## What is recovered

Runtime graph code is copied into internal program memory. The actual oscillator
sample routines are there, separate from the external graph descriptions.

| Component | Runtime entry | Original source | Verification |
| --- | --- | --- | --- |
| Phase increment / inverse period | `$1263` / `$1283` | helper near `$59260` | 65,536 exact output words |
| Wavetable selector | `$185F` | `$590D3` | 12,800 randomized blocks |
| Wavetable sampler | `$18A1` | `$59121–$591DA` | 819,200 exact randomized samples, all 100 identities |
| HyperSaw density distribution | `$1974` | `$593AB` | 4,096 exact distributions, including pitch/gain/DC |
| HyperSaw impulse generator | `$1701` | `$58015` | 4,096 exact fixed-period, unsynchronized buffers |
| HyperSaw buffer preparation | `$164F` | `$57F24` | 4,096 blocks |
| HyperSaw integration and tails | `$168C` | `$57F73` | 4,096 blocks, including persistent state |

These checks execute the original instructions separately against native C++.
They establish the listed branches and inputs, not all DSP status modes or
hardware equivalence. Live wavetable captures additionally match 3,328 samples.
Two other live captures fail inside the interpreter and are excluded. That
interpreter also emits initialization diagnostics; the unchanged calibrated
Ostirus JIT supplies full audio references.

All 100 original decoded wave caches are extracted, including all frames and
pitch bands. Fifty-five use descriptor resampling. The native sampler preserves
signed 24-bit phase, integer interpolation, ties-even rounding, saturation,
frame sharpness and the resampling divide limit near zero frequency. It does
not rebuild the original bands with an FFT or substitute the sampled WAV pack.
Virus parameters 300/320 are continuous index sharpness controls: zero is
linear morphing; 127 approaches stepped selection. The importer previously
collapsed them to booleans and reversed these endpoints. Raw values now survive
native preset save/load; older presets keep their former interpolation choice.

HyperSaw now emits the original fractional-time impulse table into a 64-sample
buffer, integrates it and carries its tail into the next block. Density controls
one through nine saw contributors with the recovered pitch, gain and DC
arithmetic. The audible adapter retains portable pitch/modulation routing, uses
an observed neutral MIDI-69 working-pitch anchor, and chooses deterministic
initial phases. Period rescaling, density slew, random phase, pulse/sub and sync
are not exact. Only the current 48 kHz adapter is accepted. These limitations
are material to sound matching.

## Full EDM-bank result

The [machine-readable report](ti2-native-oscillators.json) records binary,
firmware, patch, reference, event and resource hashes. Both variants use the
same 256 patches and six-second held-chord/release fixture. There is no gain,
pitch, phase or time fitting.

| Metric | Previous native engine | New paths enabled |
| --- | ---: | ---: |
| Median spectral magnitude RMSE | 22.3871 dB | 23.2729 dB |
| Median envelope RMSE | 0.06866 | 0.06798 |
| Native clipped presets | 13 | 11 |
| PCM-identical reference fixtures | 0 | 0 |

Seventy rendered patches change; 18 improve in spectral error. The 33 patches
using wavetable mode improve slightly as a group (median 28.7938 to 28.5496 dB).
The 42 patches using HyperSaw regress (23.3262 to 28.1713 dB); groups overlap.
The strict final audit finds 219 different fixtures and 37 inconclusive because
of silence or clipping, with no render failures. Presets remain
`pending_validation`. Exact kernels alone have not fixed voice gain/routing,
control modulation, envelopes, effects or oscillator interactions.

## CPU result

[Five serial CPU trials](ti2-oscillator-cpu.json) per patch use eight held notes,
48 kHz, 256-frame blocks and three seconds of measured audio after one second
of sounding warmup. Setup, loading and file I/O are excluded. Percentages are
process CPU divided by audio duration, expressed relative to one core.

| EDM patch | Native median | Ostirus TI2 median |
| --- | ---: | ---: |
| bank01-patch000, classic | 5.56% | 38.01% |
| bank01-patch016, wavetable | 7.41% | 36.39% |
| bank01-patch030, HyperSaw | 9.95% | 34.61% |

The native implementation is faster on these unequal-sound workloads. This
is not a matched-sound CPU advantage or a formal significance result; reference
GUI/host overhead and MPC hardware are outside the measurement.

## Reproduction and remaining work

Private firmware SHA-256:
`8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.
Decoded data, snapshots, firmware and audio remain ignored. Public sources
contain extraction/verification logic, not the firmware's wave or impulse data.

`ti2-oscillator-trace` is an optional interpreter research target, requiring the
same documented inspection accessor as `ti2-memory-trace`. Run it with
`firmware.bin patch.syx prefix [note [asset]]`. The `asset` mode waits for a
resolved decoded cache before saving it. Prepare each wave fragment with:

```sh
python3 research/extract_ti2_wave_cache.py extract PREFIX ID OUTPUT.json
python3 research/extract_ti2_wave_cache.py assemble FRAGMENT_DIRECTORY INDEX_TRACE_PREFIX private/ti2-waves.t2w
python3 research/extract_oscillator_tables.py TRACE-y.bin private/ti2-oscillators.tables
```

Assembly requires all 100 identities by default. `--allow-partial` is explicit.
The oscillator resource carries the captured 48 kHz rate offset. Both engine
APIs copy resources during setup and reject replacement during active notes.
Native rendering performs no allocations or file access. ASan/UBSan pass for
the new integration test and private sweeps of 2,700 original-wave cases and
45 HyperSaw cases. Existing native and comparison regression suites pass.

The isolated CMake checks are `ti2-oscillator-pitch-check` (runtime snapshot
prefix), `ti2-wavetable-kernel-check` (wave resource, snapshot prefix), and
`ti2-hypersaw-kernel-check` (oscillator resource, snapshot prefix).
`make build/verify-wavetable-samples` builds the live-capture verifier.

Enable native rendering with `--ti2-waves PRIVATE.t2w` and
`--ti2-oscillators PRIVATE.tables` on `render-sequence` or `benchmark`.
`comparison/render_native_bank.py` accepts `--ti2-wave-library` and
`--oscillator-library`, hashes both and records the flags in each command.
Default behavior without these resources retains the previous approximations.

Next work must recover the classic coupled oscillator sample path and its
self-modifying dispatch, then the remaining HyperSaw event/control paths and
the firmware's actual oscillator gain/phase/routing adapters. The current
full-bank regression must be resolved before enabling these paths by default
or claiming exact matching.
