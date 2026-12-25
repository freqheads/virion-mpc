# FreqHeads Virion

The latest [native DSP checkpoint](docs/research/ti2-dsp-campaign-integration.md)
adds recovered filter envelopes and a scoped nonlinear parallel-filter balance
adapter. All 256 EDM patches render; complete Ostirus sound matching remains
unfinished. Firmware and sampled resources stay local.

Virion aims to recreate the Virus TI DSP for native CPU platforms on x86 and ARM architectures, targeting standalone Akai MPC hardware and desktop VST3. Its goal is to provide the same level of sonic closeness as DSP emulators like OSTirus at a fraction of the CPU cost. Virion can also read and write Virus TI patches.

**The experimental standalone MPC plugin and native skin are in [mpc/Virion](mpc/Virion/README.md).** The current adapter binds 605 native fields, including 453 editable controls, and builds for ARM32 and ARM64. The 0.1.20 candidate separates OSC and FILTER and places SETTINGS last. Its [complexity meter and note budget](docs/research/patch-capacity.md) distinguish 16 polyphonic note slots from up to eight Unison synthesis voices per note. The capacity estimate combines documented Access factors using an explicitly approximate Virion policy; it is not a CPU percentage or a recovered TI2 allocation formula.

The native engine includes resource-backed oscillators, filters and envelopes, modulation, stereo effects, sample-accurate events, preset persistence and Virus TI SysEx/MIDI import. Playback remains approximate, and there is no VST3 wrapper yet. The [100-investigator CPU study](docs/research/cpu-shared-work-100.md) retains exact-output checks, mixed timing results and the preset-buffer survey. Full TI2 sound matching and the latest candidate's MPC hardware performance remain unqualified.

## Signal chain

```mermaid
flowchart LR
    M[MIDI and patch controls] --> V[Oscillators, sub and noise]
    V --> F[Two routable filters]
    F --> A[Voice amplitude and pan]
    A --> S[Voice sum and main gain]
    S --> X[Stereo effects]
    X --> O[Output guard]
    E[Envelopes, LFOs and modulation matrix] -.-> V
    E -.-> F
    E -.-> A
```

The filters support serial, parallel and split routing. Oscillator modes,
unison and effects depend on the patch; the native effects include distortion,
chorus, delay and reverb, with additional profile-dependent modes. Resource-backed
TI2 profiles can add an output high-pass before effects. This describes the
current native implementation, not complete Virus TI signal-path equivalence.

## Build the synth prototype

Requires Make, a C++17 compiler and Python 3 for CLI tests; no firmware or plugin SDK is needed:

```sh
make all test demo
```

Listen to `build/virion-engine-pad.wav`, `build/virion-engine-pluck.wav` and `build/virion-engine-motion.wav`. Each includes effect tails. See [engine controls, preset tools, CPU implications and integration](docs/engine.md).

Factory patches: `init`, `pluck`, `pad`, `bass`, `brass`, `motion`.

```sh
./build/preset-tool save motion build/my-patch.virion
./build/render-demo build/my-patch.wav build/my-patch.virion
```

New `.virion` files use the sparse `VirionPatch 3` format: they store only
settings that differ from the format's frozen defaults. Older v1/v2 presets
remain readable. On MPC, copy `.virion` files into the `Virion/` folder at the
root of the plugin's drive, alongside supported `.syx`, `.sysex`, `.mid` and
`.midi` banks. The filename supplies a native preset's browser label; native
presets appear in the User and Uncategorized filters.

## Import native Virus TI patches

```sh
./build/preset-tool list-virus /path/to/bank.syx
./build/preset-tool report-virus /path/to/bank.mid 0
./build/render-demo build/imported.wav /path/to/bank.mid 0
./build/preset-tool extract-virus /path/to/bank.mid 0 build/original.syx
```

Raw SysEx and MIDI banks load directly, with both TI checksums validated and all original parameters retained for lossless export. Playback is approximate and reports unsupported features. See [formats, mapping and limitations](docs/virus-sysex.md).

## Progress

- Parsed the supplied TI, TI2, and Snow update containers and complete DSP boot command streams.
- Reconstructed initial P/X/Y/shared DSP memory maps.
- Identified linear interpolation and a two-stage biquad filter structure through static instruction analysis.
- Recreated exponential and square-root lookup tables from formulas: all 130 entries match the inspected TI2 firmware exactly.
- Added native interpolation/biquad reference code and analytic signal checks.
- Designed six desktop pages and standalone MPC touchscreen concepts using the **Virion** name.
- Implemented an original native synth engine and deterministic offline WAV renderer, with automated audio and lifecycle checks.
- Added multimode serial/parallel filters, filter/modulation envelopes, LFO/matrix modulation, stereo effects with post-release tails, native preset persistence and six factory patches.
- Added native Virus single/bank parsing, MIDI extraction, lossless source export and partial native-engine translation.
- Verified filter responses, sample-accurate events, effect impulses/decay, preset round trips, and zero render/event allocations.

See the [DSP findings](docs/research/virion-dsp-findings.md) and [recorded verification](docs/research/verification.json). The [MPC skin](mpc/Virion/README.md) has real parameter bindings; generated concept images remain separate design references.

## Run native checks

Requires a C++17 compiler:

```bash
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra -Werror -pedantic research/verify_native.cpp -o build/verify-native
./build/verify-native
```

The executable runs analytic checks and prints two generated lookup tables. It does not run the original firmware.

## Reproduce firmware comparison

Requires Python 3.9+, g++, and your own compatible firmware archive:

```bash
python3 research/verify_analysis.py /path/to/Access-Virus-Ti.zip
```

The full check compares all 130 generated lookup entries with the supplied image, parses all three model command streams, and rejects malformed inputs. Firmware working copies use a temporary directory. The recorded results apply to the inspected release, whose embedded version text is 5.1.7.00.

## Repository contents

| Path | Contents |
| --- | --- |
| `include/virion/` | Portable voice engine, DSP, effects, patch schema, native preset I/O and factory patches |
| `tests/`, `scripts/` | Signal/lifecycle/preset checks, WAV renderer and preset CLI |
| `docs/engine.md` | Build, controls, CPU implications and host integration contract |
| `research/` | Reproducible parsers, native reference components, validation, upstream source manifest |
| `docs/research/` | Findings, initial inspection, loader metadata, validation results |

## Next milestones

1. Validate the MPC wrapper and touchscreen skin on actual MPC hardware, benchmark CPU use, and implement a desktop VST3 wrapper.
2. Expand oscillators and improve discrete parameter transitions and voice-steal crossfades.
3. Continue tracing Virus filter coefficient generation, scaling, rounding and oscillator parameter mappings.
4. Compare single oscillator/filter patches with a running reference engine before claiming sound compatibility.
5. Expand Virus parameter translation and remaining synthesis modes, modulation and effects incrementally.

Firmware, waveform dumps, raw disassembly, compiled binaries and downloaded vendor source are excluded from this repository. The user-selected TI EDM preset banks are included under `presets/` as the default library for CLI research; native playback validation is in progress. The experimental MPC plugin ships six native factory programs. Concept images remain mockups; native skin previews show the generated controls with illustrative MPC host framing pending a running-device test.

## TI2 comparison tools

See [comparison/README.md](comparison/README.md) for shared native/MIDI stimuli,
24-bit exports, explicit Ostirus parameter mappings, audio difference reports
and repeated CPU benchmarks. Triangle oscillators are also available. These tools
do not establish complete TI2 synthesis/preset compatibility or CPU savings at
equivalent sound. Firmware and downloaded reference software remain local.

Current validation, CPU baselines and outstanding compatibility work are recorded
in [the comparison checkpoint](docs/comparison-status.md).

The [100-agent firmware experiment campaign](docs/research/edm-experiment-campaign.md)
records actual TI2 instruction/data-flow findings, checked native fixed-point
kernels and a verified unison import correction. The standalone recovered math
is not yet integrated into complete native voices; full EDM sound matching remains
unfinished.

The [default preset library](presets/README.md) now contains both TI EDM banks
and an index of all 256 patches. Native playback remains pending validation.

Native expansion now includes oscillator 3, stereo unison, ring/FM/sync,
32 modulation routes, a sample-based 100-slot wavetable player, classic spectral
morphing, and a native TI-pattern arpeggiator. Both default MIDI banks parse in
C++ without Python. These components do not yet make all EDM patches play with
correct TI2 sound: complete parameter conversion and several oscillator/effect
models remain unfinished. Sampled wave resources stay local under their
personal-use terms. See [sample archive findings](docs/research/sampled-wavetables.md).

The regular AMP and filter ADSRs use the recovered TI2 envelopes when the
envelope tables are installed. Fresh SysEx imports retain the original attack,
decay, sustain, slope and release controls. Full EDM sound parity remains
unfinished. See the [amplitude envelope report](docs/research/ti2-envelope-integration.md)
and [filter-envelope report](docs/research/ti2-filter-envelope-integration.md).

The [recovered classic filter integration](docs/research/ti2-filter-integration.md) now
implements all eight main filter-1 modes and all four filter-2 modes, including
recovered analog control/sample kernels. All 256 EDM presets have been compared;
full sound parity remains unfinished.

The separate [100-agent filter/LFO/envelope campaign](docs/research/ti2-filter-lfo-envelope-campaign.md)
records completed audits, tested corrections and remaining runtime proof gaps.

The [new 100-agent five-domain campaign](docs/research/ti2-five-domain-campaign.md)
adds clean JIT cutoff validation, reference-fault checks and MPC ADSR editor
reconciliation, with separate modulation/effects audits and explicit parity limits.

## DSP experiments

Development measurements use [FreqHeads DSP Lab](https://github.com/freqheads/dsp-lab).
See [experiment setup and usage](docs/DSP_LAB.md) for the pinned installation,
existing commands, and contribution guidance. Released plugins install normally
without DSP Lab.

Developer reference: [shared runtime DSP integration](docs/RUNTIME_DSP.md).
