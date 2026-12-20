# TI2 comparison checkpoint

The [main merge checkpoint](research/ti2-oscillator-main-merge.md) preserves both
branches and verifies identical output for the 27 frozen oscillator fixtures.
The measurements below retain their original source commits; combined-bank sound
and CPU were not remeasured for this merge.

## Latest native oscillator campaign

The [native oscillator report](research/ti2-native-oscillators-v9.md) records
100 actual completed experiment agents and native coupled spectral/saw/pulse
source kernels, exact prepared pitch, and experimental unison controls. All
27 guarded source/coarse-pitch probes were replayed from frozen binaries.
Full EDM matching remains unfinished: default-bank median spectral error is
21.5105 dB versus the v7 baseline's 21.4387 dB. Experimental unison improves it
to 19.4305 dB but introduces three newly clipped presets, so it remains opt-in.

Five paired serial CPU trials per workload show 69.6–82.8% lower native cost
on three EDM workloads and about 94% lower on two restricted near-match source
probes. The EDM sound differs; these measurements do not establish a full-bank
CPU advantage at equal sound or MPC performance. See the
[CPU evidence](research/ti2-native-oscillators-v9-cpu.json) and
[100-agent ledger](research/ti2-native-oscillators-v9-campaign.json).
The checkpoints below are historical or subsystem-specific.

## Current recovered DSP checkpoint

All 256 EDM presets have full native/reference fixture measurements. The latest
native candidate adds recovered filter envelopes and a scoped nonlinear parallel
balance adapter. Median spectral error improves from 25.24 to 22.39 dB; full equality still
fails, with 217 different fixtures and 39 inconclusive due to clipping. Native
clipping presets increase from 11 to 13. See the
[integration report](research/ti2-dsp-campaign-integration.md) and
[strict equality audit](research/edm-native-parity-audit.json).
The [second independent-agent campaign](research/edm-experiment-campaign-v2.md)
completed all 100 new workers on a frozen earlier baseline. A separate final
candidate improves median diagnostic spectral error from 7.400 to 5.842 dB.
[CPU trials](research/edm-current-dsp-cpu.json) show lower current native cost on
three source patches; sound is unequal, so matching-sound CPU savings remain
unproved.
The development checkpoints below are historical.

## Firmware-internal 100-agent campaign

All 100 distinct experiment workers completed 20 DSP families at five settings each,
using the exact Downloads firmware with TI2 selected. All 100 render pairs are
nonsilent and unclipped; none establishes full sound compatibility. The campaign
uses authored probes alongside the existing twelve actual EDM-patch comparisons.

Instruction/data-flow tracing produced original native filter and envelope-stage
arithmetic: 8,096 samples and 160,512 updates respectively agree with actual
instruction execution under explicitly tested DSP modes. Three envelope-control
converters agree with all 768 captured setting values across 44.1/48 kHz. These
math components remain standalone until live modes, timing and voice integration
are validated. A live import fix follows separately: the observed OS5.1.7 TI2 path
clamps high unison settings to six allocated records; raw5/6/7 also produce
byte-identical reference audio in the controlled test. Native-authored presets
still support eight lanes.

See [campaign results](research/edm-experiment-campaign.md) and
[kernel evidence](research/firmware-kernel-reconstruction.md). The campaign's
frozen baseline predates the count fix. All 256 default patches remain pending
validation; HyperSaw/grain/formant/Wave PWM, full modulation, filters, envelope
integration and effects parity still prevent complete native EDM playback.

## Native EDM mapping and calibrated reference update

**Full EDM sound matching is unfinished.** All 256 default patches now pass
native import/resource-binding/serialization integration checks, but this does
not validate their sound. Twelve complete native renders have been measured
against the same SysEx patches and MIDI events in the TI2 reference.

The reference adapter previously configured the DSP clock without notifying the
firmware of its sample rate. At 48 kHz, a 440 Hz note then sounded around 478.9 Hz.
The adapter now calls `setSamplerate` explicitly after boot. Authored sine probes
at 44.1/48 kHz check tuning within one cent before bank rendering. **Earlier
48 kHz reference audio and reference CPU comparisons below are superseded.**
They must not be used for DSP calibration or CPU conclusions.

The importer now connects classic spectral morphs, sampled wavetable identities
and positions, oscillator 3, unison count/spread, sync, ring modulation and the
stored arpeggiator controls, including all 32 user steps. The stored arp mode is
at parameter 129, rather than its live-control alias at 143. Missing local wave
or factory-pattern resources fail patch loading rather than silently replacing
that resource. Unsupported HyperSaw, Wave PWM, grain/formant modes still produce
explicit saw-fallback warnings; they are not sound-compatible implementations.

Square and triangle sub-oscillators now replace the imported sine approximation.
Amplitude velocity amount is respected: 209 of the 256 EDM presets use raw 64,
which disables velocity-based loudness. Nonzero sensitivity remains a native
linear approximation. All 128 patch-volume settings were measured with an
authored neutral sine probe, and the importer now uses that measured curve.
Four independent volume anchors agree within 0.5% output amplitude across three
velocities with sensitivity disabled. This narrow calibration is not proof of
gain/filter/effect parity for arbitrary sounds.

Calibrated six-second chord/release comparisons, at 48 kHz/256 frames without
gain or time fitting, still show spectral-magnitude errors from **5.35 to
41.89 dB** across the twelve selected patches. “ES Clasynt” has a −0.22 dB level
difference and 5.35 dB spectral error; “BsDo3Notes” is −26.72 dB and 33.42 dB.
All presets retain `pending_validation` status. Remaining work includes
HyperSaw/grain/formant/Wave PWM, FM-source behavior, complete modulation/LFO
coverage, TI filters/nonlinearities, envelope slopes, main oscillator gain,
mono/portamento and effects calibration. Twelve patches have measured sound
comparisons; all 256 have import integration checks, not reference sound tests.

New same-source-patch CPU probes, eight held notes, five three-second trials,
exclude startup, resource preparation and one second of sounding warmup:

| Patch | Native median, one core | TI2 reference median, one core |
| --- | ---: | ---: |
| Bank 1 / 000, Cut KS | 6.159% | 46.542% |
| Bank 2 / 000, ES Clasynt | 2.239% | 45.771% |

The native DSP remains audibly and measurably different. These figures do not
establish a CPU reduction at equal sound, a significance test or MPC performance.

Recorded numeric evidence (no firmware or sample audio):

- [Native/reference audio metrics](research/edm-native-comparison.json).
- [CPU trials and binary/source hashes](research/edm-cpu-comparison.json).
- [Volume calibration and tuning checks](research/ti2-volume-calibration.json).

Ten C++ test executables, CLI checks and thirteen Python tests pass. The new
integration test binds mathematical placeholder resources for all 256 patches;
the listening comparisons use the actual local sampled wave libraries.

## Earlier development checkpoints (historical)

The current branch extends `codex/native-engine-prototype`; `main` contained only
the progress README when cloned. This is a comparison-development checkpoint,
not completion of the Virus TI2 feature set.

Implemented in this checkpoint:

- Triangle oscillator with polynomial slope correction, harmonic/DC/range checks,
  and native preset support preserving existing oscillator enum values.
- Sample-offset sequence renderer with strict event validation, configurable
  sample rate/buffer size, and unnormalized stereo 24-bit PCM exports.
- Twelve shared MIDI/native fixtures and manifests for oscillator, filter-envelope,
  velocity and controller probes.
- PCM difference reports with explicit alignment, gain and spectral/envelope
  metrics; identity, attenuation, inversion, latency and malformed-audio tests.
- Ostirus offline host adapter with explicit parameter mappings, macOS message
  servicing, nonfinite/silent-output rejection and parameter provenance.
- Native and Ostirus repeated CPU benchmarks with startup/warmup/file I/O excluded.
  Host overhead and unequal feature coverage are identified in reports.

Validation on 2026-12-18:

- Native engine, feature, preset and triangle tests pass.
- Native tests also pass with AddressSanitizer and UndefinedBehaviorSanitizer.
- Five Python comparison tests pass, including identical exported samples at
  buffer sizes 1/64/257/8192 and matching native/MIDI event times.
- The user-supplied `Access-Virus-Ti.zip` passes firmware verification: all 130
  formula-generated lookup entries match; three model command streams parse;
  six malformed inputs are rejected. This is not an audio equivalence test.
- Official Ostirus 2.2.30 test console produces non-silent TI2 audio with the
  supplied firmware. The offline VST3 path initially returned silence and is
  not used as evidence of CPU savings.

## Initial native CPU baseline (before oscillator/arp/wavetable expansion)

Apple Silicon arm64, macOS, optimized C++17 build. Stereo 48 kHz, single saw per
voice, filters bypassed, effects dry, gain 0.12, sustain 1. Five trials per cell;
each trial renders ten seconds after one second of sounding warmup. Pitches are
consecutive MIDI notes beginning at 48, velocity 100. Values below are median
process CPU time / audio duration, as percent of one core; 100% is one full core.

| Notes | 64 frames | 256 frames | 1024 frames |
| --- | ---: | ---: | ---: |
| 0 | 0.567% | 0.564% | 0.563% |
| 1 | 0.701% | 0.703% | 0.703% |
| 8 | 1.707% | 1.698% | 1.702% |
| 16 | 2.896% | 2.905% | 2.894% |

Full trials and binary provenance are local in
`build/comparison/native-cpu-matrix.json`. These are average offline CPU costs,
not peak callback timings or MPC results. A calibrated matching native patch
is required before claiming a sound-matched reduction. CPU differences at the current
unequal feature sets do not establish lower CPU at the same sound.

## Still required for TI2 compatibility

Reference parameter/time/gain calibration and repeatable matching-patch audio
comparisons are unfinished. Firmware-compatible filter coefficients, nonlinear
behavior, scaling/rounding/saturation and envelope curves are not implemented.
HyperSaw, grain/formant/Wave PWM oscillator transformations, vocoder, complete
modulation and effects parity, multitimbral operation, and accurate Virus-to-native
parameter conversion remain development work. Native FM/sync/unison and a wavetable
player now exist, but their TI transfer functions remain unverified. Native effects are original
algorithms, not verified TI models. MPC/VST3 adapters and target hardware
measurements are also outstanding.

See [comparison instructions](../comparison/README.md) for reproduction.

## Initial sounding Ostirus CPU result using the requested EDM bank

`Virus_TI_EDM_Soundbank_2015.zip` contains two banks of 128 patches. All 256
TI single dumps pass framing, name and both checksum checks. The original MIDI
banks are included as requested; extracted edit-buffer SysEx stays local. The catalog records
unsupported synthesis modes rather than substituting other sounds.

A renderer linked directly to the Ostirus 2.2.30 TI2 core successfully loads
these patches. This avoids the failing plugin hosts: VST3 returned silence;
the approved out-of-sandbox Audio Unit run crashed during initialization.
The direct core runs with offline processing enabled and the original patch
settings. It excludes plugin GUI/host/resampler overhead.

At 48 kHz and 256 frames, five three-second trials with eight held notes
(MIDI 48–55, velocity 100) gave:

| Current implementation/workload | Median CPU, one core | Trial range |
| --- | ---: | ---: |
| Virion single-saw baseline, bypassed filters, dry effects | 1.706% | 1.696–1.716% |
| Ostirus TI2 core, EDM bank 1 patch 008, “Elevate” | 45.045% | 44.568–45.346% |

The observed ratio is 26.40× (96.21% less CPU for the current Virion baseline).
**These are different patches and synthesis/effect paths. This is not evidence
of lower CPU at matching sound or complete TI2 feature parity.** A native Virus
preset decoder and calibrated implementations are still missing, so the EDM
patch has not been rendered faithfully in Virion. No matched-patch CPU claim or
MPC extrapolation is supported. Full measurements and this limitation are saved
in `build/comparison/cpu-comparison.json`.

The source renderer pins Gearmulator commit
`451e71abb1bd4c7edb35d7fc7d514456270c7218`, DSP core
`8b731966f9792789adc39fe180a8cf68508f816a`, and its pinned AsmJit dependency.
Startup, preset load, one second of sounding warmup and file I/O are excluded
from timed regions. Each reference trial constructs a fresh device; all engine
threads contribute to process CPU. The native/reference build options are
-O2/-O3 respectively, with NDEBUG for the reference. This is observed separation
of trial ranges, not a statistical significance test.

## Latest native development checkpoint

The two requested EDM banks are committed as default-library assets, with all
256 names/program numbers indexed. The native C++ SMF/SysEx reader validates all
256 presets, including both legacy/extended checksums, split SysEx and running
status. The original MIDI bytes are retained. Preset catalog entries remain
`pending_validation`; parsing is not equivalent to correct native playback.

Added native oscillator 3, independent transposition, ring modulation,
linear/exponential FM, fractional hard sync and eight stereo unison lanes per
note, retaining 16 note slots. There are now 32 modulation routes, including
wavetable position and classic-shape destinations. Functional audio tests cover
third-oscillator tuning, ring/FM sidebands, sync locking, coherent/stereo unison,
voice lifecycle and legacy preset loading. Native settings now serialize as
version 2; version 1 remains readable.

The original native arp compiles all 63 factory patterns extracted locally from
the user's firmware and the patch-defined 32-step user pattern. It implements
all six note-order modes, hold, octave range, 18 clock values, swing, note length,
velocity/rest fields and the TI2 growing lead with delayed event emission.
Optional reference-scheduler checks pass **105 scenarios for bank 1 and 116 for
bank 2**, with note/velocity counts matching and event times within one sample.
These include every factory pattern/clock and dynamic key/hold cases. This
compares with Ostirus's established C++ TI scheduler, not a new direct proof
against every DSP firmware instruction. Arp>Matrix's transfer function, dynamic
host PPQ/seek handling and further controller cases remain unverified.

The sampled archive has been analyzed and converted to local resources. All
100 TI slots (99 sampled tables plus analytic sine) and all 64 classic slots
load in C++; the TI resource contains 1,011 frames including sine. Harmonic-limited
levels are prepared outside rendering. HarmncSweep and a classic sampled wave
have been rendered natively. Source captures and derived resources stay local
under the archive's personal-use terms. See [the findings](research/sampled-wavetables.md).

Eight native C++ test executables pass, including ASan/UBSan runs. Eleven Python
tests pass. Zero-allocation tests include native wavetable rendering and the
expanded unison/FM/sync/arp path. The older CPU numbers above describe an earlier
prototype and must not be treated as measurements of every added feature.

### Current native wavetable CPU probes

Rebuilt native benchmark, Apple Silicon arm64, 48 kHz/256 frames, eight held
notes (MIDI 48–55, velocity 100), five three-second trials after one second of
sounding warmup. Filters are bypassed and effects dry. Resource loading and
harmonic-limit preparation occur before timing. CPU is process CPU time divided
by rendered duration, expressed as percent of one core.

| Native workload | Median CPU | Trial range |
| --- | ---: | ---: |
| Single saw, one lane per note | 1.631% | 1.593–1.810% |
| Sampled TI table 1, position 0.5, one lane per note | 2.067% | 2.056–2.090% |
| Same sampled table, eight unison lanes per note | 10.586% | 10.503–10.761% |

Full trials, commands and binary/preset hashes are saved locally in
`build/comparison/current-native-wave-cpu.json`. These measure the expanded native
engine, but still do not represent matched TI2 patches. The earlier Ostirus
numbers cannot establish a matching-sound CPU advantage for these workloads.

**The request for proper native playback of the entire bank is not complete.**
The missing parameter conversion, TI-specific oscillator transformations and
filter/envelope/effect equivalence prevent that claim. No firmware backend is
used by the native engine. The direct TI2 core is confined to optional reference
tools. Matching-sound CPU savings and MPC performance remain unverified.

## Recovered amplitude integration

The ordinary fixed-point amplitude stages now drive an optional native audio
path, including sustain slopes. The existing approximations remain available
for controlled comparison. See [the integration report](research/ti2-envelope-integration.md)
for all-bank measurements, firmware evidence, activation and remaining limits.
Full EDM sound matching and CPU savings at equivalent sound remain unverified.

The [recovered classic filter integration](research/ti2-filter-integration.md) now
implements all eight main filter-1 modes and all four filter-2 modes, including
recovered analog control/sample kernels. All 256 EDM presets have been compared;
full sound parity remains unfinished.
