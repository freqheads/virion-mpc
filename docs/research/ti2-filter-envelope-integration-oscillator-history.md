> Historical oscillator-branch checkpoint. The newer main-branch filter-envelope report is [here](ti2-filter-envelope-integration.md); its recovered mode remains opt-in.

# Recovered native TI2 filter envelope

Imported TI2 patches now retain raw filter-envelope controls (54–58) and use
recovered native attack, decay, sustain, sustain-slope and release stages when
the host installs the private version 2 envelope resource. This joins the
previously integrated amplitude envelope and all main filter modes in the
native audible engine. No firmware interpreter or emulation backend runs in
native audio. Whole-patch parity remains unfinished.

## Filter-specific controls

The firmware is the user's Downloads TI2 image, SHA-256
`8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.
The actual descriptor table maps filter controls as follows:

| Offset | Handler | Native conversion |
| --- | --- | --- |
| 54 attack | `$04F40C` | Falling-table lookup with retained fraction and quadratic correction; raw zero is immediate |
| 55 decay | `$04F4A5` | Advance coefficient/target bases by six and reuse ordinary falling converter |
| 56 sustain | `$04F4A8` | Expanded linear coordinate plus `$100`, limited to signed Q23 maximum |
| 57 sustain slope | `$04F4B4` | Advance bases by six and reuse signed sustain-slope converter |
| 58 release | `$04F4B8` | Advance bases by six and reuse ordinary falling converter |

Filter attack and sustain differ from amplitude controls: copying the amplitude
attack table or sustain curve would be incorrect. The attack setter retains the
lookup/rate product's fractional part until after its correction. Its target is
`$7FFFFF`; the amplitude adapter's attack target remains `$7F0000`. Both signed
filter sustain-slope targets retain their observed ordinary values.

The standalone differential driver checks every raw value 0–127 for all five
controls at 44.1 and 48 kHz: **1,280 exact firmware/native words**. Its private
instruction image is reconstructed directly from the same loader stream, with
instruction anchors checked before extraction. Tables and verification images
are local resources and are not distributed with the source.

## Live arithmetic and audible integration

Separate full-interpreter captures identify the filter envelope at `r0=$53`,
with coefficient pointers `$074DE4` (attack), `$074DE5` (decay), `$074DE6`
(sustain slope) and `$074DE8` (release) in the controlled test voice. The running
firmware uses the ordinary envelope kernel at `$00029B`, shift 2 and batches
of 16 frames at both sample rates.

Eight traces verify **1,024 live entries**, including all 48-bit level-state
words and the resulting stage pointer: attack/decay/release at both sample
rates, plus positive and negative sustain slopes at 48 kHz. These checks use
the existing native ordinary-stage implementation and trace verifier.

The native voice now configures its filter envelope with the distinct recovered
controls before each note. The output reaches both direct filter-envelope
cutoff depth and modulation-matrix sources. Raw controls survive native preset
serialization; older presets retain their previous envelope behavior. Incomplete
new metadata groups are rejected. The host-owned resource is copied outside
rendering, and native filter-envelope rendering allocates nothing. Focused tests
check audible cutoff changes, 37-frame host-block independence, the distinct
attack target, and AddressSanitizer/UndefinedBehaviorSanitizer behavior.

Linear interpolation between control targets and the native event-grid phase
remain adapters. Filter-envelope depth, cutoff linking, key tracking and routing
remain approximate. Negative target marker stages and special multi-trigger
paths are outside this ordinary adapter. Full-interpreter initialization emits
out-of-range read diagnostics, so these component checks do not establish
whole-device or hardware parity. The calibrated Ostirus JIT remains the audio
reference for full EDM comparisons. Numeric provenance and exact scope are in
[ti2-filter-envelope-integration-oscillator-history.json](ti2-filter-envelope-integration-oscillator-history.json).

## Reproduce

Use the same private version 2 resource as the recovered amplitude engine.
Generate a separate private setter verification image:

```sh
python3 research/extract_filter_envelope_program.py \
  private/firmware-analysis/private/vti_2/command.words \
  private/filter-envelope-program.words
```

Build `ti2-filter-envelope-controls-check` in the optional reference project and
run it with the private resource and image:

```sh
build/reference/ti2-filter-envelope-controls-check \
  private/kernel-integration/ti2-envelope-v2.tables \
  private/filter-envelope-program.words
```

The live captures use an isolated copy of the inspection header; the original
reference checkout and its accessor are unchanged. Reuse
`research/verify_envelope_trace.cpp` for the recorded ordinary-stage rows.
For audio, use the normal `--ti2-envelopes` renderer flag or call
`Engine::setTI2EnvelopeTables` outside rendering. There is no additional filter
envelope resource or native firmware dependency.
