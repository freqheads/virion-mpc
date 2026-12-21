# Usage and resources

Start with the current `README.md`, `docs/engine.md`, `docs/virus-sysex.md` and `mpc/Virion/README.md`; reconcile stale prose against current source/tests before asserting a feature is available. Virion is an experimental native synthesizer with partial TI import/playback. UI coverage, stored controls and sonic implementation are different claims. Do not promise a desktop wrapper without checking current build targets.

## Native listening and presets

From the Virion repository root, these entrypoints are defined by the Makefile and CLI tools:

```sh
make all test demo
./build/preset-tool save motion build/my-patch.virion
./build/render-demo build/my-patch.wav build/my-patch.virion
./build/preset-tool list-virus /path/to/bank.syx
./build/preset-tool report-virus /path/to/bank.mid 0
./build/render-demo build/imported.wav /path/to/bank.mid 0
./build/preset-tool extract-virus /path/to/bank.mid 0 build/original.syx
```

Choose fresh output paths when preserving previous results. The final index selects the bank entry. Lossless retained-source export does not mean full TI playback compatibility. Native `.virion` preset files do not retain the original host tempo; use the source tempo explicitly for a converted preset experiment.

## MPC usage

The installable unit is the entire generated `FreqHeads - VST - Virion` folder, placed inside `VST2 Plugins` at a chosen drive's root. Keep the full folder and Content together. Derive the release filename/version from the current package manifest/output instead of copying an old version number. Check current OS/model support in the SDK and Virion documentation; Virion is an instrument and is not supported by the effects-only MPC Sample.

The plugin appears under External Plugins after the MPC rescans. Preserve the project before removing/re-adding an instance or restarting. The adaptive FX UI groups editors into two states; its layout does not define DSP effect order. Expanded FX and experimental recovered adapters are opt-in; visible algorithm labels are not proof of recovered TI algorithms or additional factory preset banks.

Personal `.syx`, `.sysex`, `.mid` and `.midi` files are loaded from the drive-root `Virion/` directory associated with the standard plugin installation. Check current scanning limits and lifecycle in `mpc/Virion/src`; do not assume recursive discovery. Reopen the instance after adding files, preserving the project first. Exported MPC category presets may embed installation paths; verify/regenerate for the intended drive rather than silently distributing a machine-specific path.

## Resource diagnosis

Inspect `scripts/build_mpc.py`, current Content and loader diagnostics. Original-resource oscillator tables and waves are a dependency pair; a valid-looking single file is insufficient. Current build flags map to these Content names:

| Build flag | Destination under Content |
| --- | --- |
| `--ti2-oscillators` | `ti2-oscillators.tables` |
| `--ti2-waves` | `ti2-waves.t2w` |
| `--ti2-envelopes` | `ti2-envelope.tables` |
| `--ti2-filters` | `ti2-filter.tables` |
| `--ti2-arp` | `ti2-arpeggiator.patterns` |

Other loaders may use `ti-wavetables.vwt`, `classic-waveforms.vcw` or local effect profiles. Read the current code for supported resource versions and fallback/error behavior. Resource files are external dependencies, not embedded in a saved project; keep their hashes with reproducible sessions. Missing-resource diagnostics should remain explicit; do not silently substitute a different model to make a preset audible.

The recovered oscillator backend runs at48kHz. The MPC adapter handles host-rate conversion and reports latency; standalone renderer latency, MPC SRC latency and firmware API latency are different. Use the current implementation/tests for supported rates and reported latency. Desktop host checks do not demonstrate real MPC touch, project lifecycle, CPU or audio performance.
