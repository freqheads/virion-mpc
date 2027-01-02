# Build Virion from source

## Desktop VST3

Install a C++17 compiler, CMake 3.25 or newer, and the
[pinned DSP Lab dependency](DSP_LAB.md#install-the-experiment-tools). Build
against Steinberg VST3 SDK 3.8.1 build 84.

Run these commands from the repository root.

```sh
git clone --branch v3.8.1_build_84 --recurse-submodules \
  https://github.com/steinbergmedia/vst3sdk.git ../vst3sdk
cmake -S desktop -B build/desktop \
  -DCMAKE_BUILD_TYPE=Release \
  -DVST3_SDK_DIR="$PWD/../vst3sdk" \
  -DPython3_EXECUTABLE="$PWD/.venv/bin/python" \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
cmake --build build/desktop --config Release --parallel
ctest --test-dir build/desktop -C Release --output-on-failure
```

The macOS bundle is at `build/desktop/VST3/Release/Virion.vst3`. With Apple
Command Line Tools, use Ninja or Unix Makefiles. If Clang cannot find the C++
standard headers, set `CPLUS_INCLUDE_PATH="$(xcrun --show-sdk-path)/usr/include/c++/v1"`
in the build environment. You can point CMake at an installed DSP Lab package
with `-DDSPLab_DIR=/path/to/dsp_lab/cmake`.

The default macOS configuration builds both `arm64` and `x86_64` with a macOS
11.0 deployment target. Select one architecture explicitly for a local debug
build. The graphical editor uses the SDK's VSTGUI submodule; keep all SDK
submodules present. `-DVIRION_DESKTOP_EDITOR=OFF` builds the same synth with
the DAW's generic parameter editor only.

### Windows x64 and ARM64

Install Visual Studio 2022 or 2026 with **Desktop development with C++**, a Windows SDK,
CMake, and Python. Use CMake 3.25+ with VS 2022 or CMake 4.2+ with VS 2026.
For ARM64, also install the MSVC ARM64 build tools.
Use a developer shell for the chosen target. Install the pinned DSP Lab
requirements in that shell's Python environment, and clone the same VST3 SDK
tag with its submodules.

From PowerShell in the repository root:

```powershell
$env:VST3_SDK_DIR = (Resolve-Path '..\vst3sdk').Path
Set-Location desktop
cmake --preset windows-x64
cmake --build --preset windows-x64
ctest --preset windows-x64
```

Substitute `windows-arm64` for all three preset names to build Windows ARM64.
The presets select Visual Studio 2022. For Visual Studio 2026, add
`-G "Visual Studio 18 2026"` to the configure command; the build and test
commands stay the same. The Windows ARM64 CI runner uses that generator.
The output is `build/desktop-windows-x64/VST3/Release/Virion.vst3` or
`build/desktop-windows-arm64/VST3/Release/Virion.vst3`. The SDK places the binary
under `Contents/x86_64-win` or `Contents/arm64-win`; distribute the entire
bundle. Run the ARM64 preset on Windows ARM64 so the SDK’s module-info tool and
validator execute natively. The documented presets qualify native builds;
a separate host-tools configuration is needed for x64-to-ARM64 cross-builds.

For the equivalent named macOS preset, set `VST3_SDK_DIR` and run
`cmake --preset macos-universal`, then the matching build and test presets,
from `desktop/`. Ninja must be installed.

### Parameter coverage and platform checks

`desktop/generate_parameters.py` projects all maintained MPC patch bindings
into desktop controls with permanent IDs. It keeps the original desktop IDs
and reserves a separate namespace for the added controls. After changing the
MPC schema or generated MPC bindings, regenerate the desktop controls and display adapters:

```sh
python desktop/generate_parameters.py
python desktop/generate_editor.py
python desktop/generate_plots.py
python desktop/generate_soft_controls.py
```

CTest checks the generated files, sound-control endpoints, patch recall,
personal-library discovery, corrupt-file handling, search/category/favorite
filtering, browser-state validation, contextual Soft Knob/editor actions, display
kernels, and Steinberg's plugin
validator. The **Desktop VST3** workflow builds and runs these checks on
Apple Silicon, Intel macOS, Windows x64, and Windows ARM64. Windows builds use
the selected native toolchain and preserve explicit floating-point grouping.
CI packages each complete VST3 bundle as a ZIP after validation. These checks
do not establish performance or compatibility with every DAW.

Set `-DVIRION_CONTENT_DIR=/path/to/Content` to package the supported local
TI2 resources. Use the host smoke test to check MIDI, automation, and state
recall.

```sh
.venv/bin/python -m pip install pedalboard mido
.venv/bin/python desktop/tests/test_host.py build/desktop/VST3/Release/Virion.vst3
```

Add `--edm` to check a bundle built with the complete EDM content set.

[Install and play Virion VST3](../desktop/README.md#install-and-play)

## Generate the TI2 wavetable bank

Use your local firmware to extract the packed spectral data and sharpness
curve. The native converter runs the recovered TI2 packed-spectrum decoder
and fixed-point inverse FFT for every frame and pitch band, then writes the
`ti2-waves.t2w` resource used by both plugins.

```sh
.venv/bin/python research/extract_wave_cache_producer.py --with-index \
  --firmware "/path/to/Access Virus TI.bin" \
  --output /path/to/packed-waves.bin --report /path/to/packed-waves.json
make PYTHON=.venv/bin/python build/decode-ti2-wave-bank
build/decode-ti2-wave-bank /path/to/packed-waves.bin /path/to/Content/ti2-waves.t2w
```

Use a fresh output path and keep the generated resource local.

- Desktop VST3 can package the finished bank from `VIRION_CONTENT_DIR`.
  To generate the bank during a native desktop build, also configure with
  `-DVIRION_TI2_WAVE_SPECTRA=/path/to/packed-waves.bin`. Both paths use
  `ti2-oscillators.tables` from the selected content directory.
- For MPC, pass `--ti2-waves /path/to/Content/ti2-waves.t2w` with
  `--ti2-oscillators`. To generate the bank during the build, pass
  `--ti2-wave-spectra /path/to/packed-waves.bin` and keep the packed file
  outside `mpc/Virion/Content`. The build validates explicitly supplied
  `--ti2-oscillators` tables or reuses valid `ti2-oscillators.tables` already
  in `mpc/Virion/Content`. The plugin package receives the decoded bank.

## MPC Standalone

Install the MPC Plugin Builder SDK, a C++17 compiler, and the pinned DSP Lab
dependency. The SDK uses Zig to build the ARM32 and ARM64 binaries.
[MPC Plugin Builder SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk) ·
[Install DSP Lab](DSP_LAB.md#install-the-experiment-tools)

Run these commands from the repository root.

```sh
.venv/bin/python -m pip install Pillow
.venv/bin/python scripts/build_mpc.py --sdk /path/to/mpc-plugin-builder-sdk \
  --target native --ti2-envelopes /path/to/ti2-envelope.tables \
  --ti2-filters /path/to/ti2-filter-v8.tables \
  --ti2-phaser /path/to/ti2-phaser.bin \
  --ti2-equalizer /path/to/ti2-equalizer.bin \
  --ti2-distortion-common /path/to/ti2-distortion-common.bin \
  --ti2-distortion-rate /path/to/ti2-distortion-rate.bin \
  --ti2-distortion-legacy-rate /path/to/ti2-distortion-legacy-rate.bin \
  --ti2-distortion-legacy-common /path/to/ti2-distortion-legacy-common.bin \
  --ti2-distortion-primary /path/to/ti2-distortion-primary.bin \
  --ti2-distortion-spice /path/to/ti2-distortion-spice.bin \
  --ti2-character /path/to/ti2-character.bin
```

To use the original TI2 startup sound, extract ROM A slot 128 from your local
bank before building. The extractor takes a zero-based slot.

```sh
build/preset-tool extract-virus "/path/to/Virus TI2 Rom A.mid" 127 mpc/Virion/Content/Presets/Init.syx
```

Keep that dump local. Builds without it use Virion’s built-in Init.

The MPC build generates `Content/virion-wave-plots.bin` from the local
oscillator resources. It stores the display samples as flat 16-bit rows.
Rebuild the MPC package after replacing those resources so the plots use
the matching samples. HyperSaw selects the nearest stored display trace.
The filter plot combines its precomputed frequency basis with the current
filter coefficients, so the curves stay live as Cutoff and Res change.

Add `--adaptive-plot-paths` to a grouped all-target MPC build for native Paths
on the oscillator and filter plots, cached LFO outlines, and linear Attack and
signed Fade envelope displays. Wavetable highlights use live native Paths
with 30 pre-rendered reference traces. MAIN and OSC use the same waveform
samples, drawn at each viewport’s size.

The separate `--all-plot-paths` profile uses closed live Paths and 50 wavetable
reference traces. Both profiles require the native oscillator and wavetable
resources.

The native target checks the MPC wrapper on your computer. Native amplitude
and filter envelope controls require the extracted envelope resource. Native
amplitude velocity also requires its version-3-or-later lookup guard; validation
copies it into its test fixture. To package it for an MPC, also supply a
compatible version 8 TI2 filter table.

Wide, Soft/Hard Bounce and Sine/Triangle/Sawtooth Fold require the private
`ti2-distortion-common.bin` resource and a48kHz Engine. The desktop Content
loader, MPC builder and render CLI accept this file. Both wrappers use host-rate
conversion when needed. Missing data rejects these selectors instead of using
an approximation. Extract it locally with
`research/extract_distortion_common_resource.py`; see the
[native playback contract](research/ti2-native-common-distortion-playback.md).

Modern Rate Reducer and Bit Reducer require the private
`ti2-distortion-rate.bin` resource at a48kHz Engine rate. Extract it using
`research/extract_distortion_rate_resource.py`; the CLI and MPC builder accept
`--ti2-distortion-rate FILE`. Both wrappers load the same Content filename and
use host-rate conversion as needed. Missing data rejects these selectors. See
the [modern reducer contract](research/ti2-native-modern-reducer-playback.md).

Mint, Curry, Saffron, Onion, Pepper and Chili require the private
`ti2-distortion-spice.bin` resource at a48kHz Engine rate. Extract it using
`research/extract_distortion_spice_resource.py`; the CLI and MPC builder accept
`--ti2-distortion-spice FILE`. Both wrappers load that Content filename and
use host-rate conversion as needed. Missing data rejects these selectors. See
the [native spice contract](research/ti2-native-spice-distortion-playback.md).

Old Bit Reducer, Old Rate Reducer, Low Pass and High Pass require
`ti2-distortion-legacy-rate.bin` at a48kHz Engine rate. The extractor
`research/extract_distortion_legacy_rate_resource.py` also requires the
qualified original48kHz rate-global context; loader defaults are insufficient.
The CLI and MPC builder accept `--ti2-distortion-legacy-rate FILE`. Both
wrappers load that Content filename and reject unavailable configurations.
See the [old reducer/filter contract](research/ti2-native-legacy-reducer-playback.md).

Digital and Rectifier require `ti2-distortion-legacy-common.bin` at a48kHz
Engine rate. Extract it with
`research/extract_distortion_legacy_common_resource.py`, supplying the same
qualified original48kHz context. The CLI and MPC builder accept
`--ti2-distortion-legacy-common FILE`; both wrappers load that Content filename.
This bundle does not provide the Wave Shaper sine owner or primary curves.
See the [Digital/Rectifier contract](research/ti2-native-digital-rectifier-playback.md).

Light, Soft and Medium use `ti2-distortion-primary.bin` at a48kHz Engine rate.
Extract the complete Soft/Medium neighborhoods with
`research/extract_distortion_primary_resource.py`. The CLI and MPC builder
accept `--ti2-distortion-primary FILE`; both wrappers load that Content filename.
Light requires version2, built with `--include-light --context FILE` using the
qualified read-only observation protocol and the actual native startup owner.
Version1 remains compatible with Soft/Medium and Wave Shaper graph controls.
Fresh resource-free Light/Soft/Medium at Mix0 can execute the exact native dry
gain endpoint, provided no possible Mix receiver is present. A wet request
requires the actual resources; no alternate transfer is selected. Hard remains
separate recovery work. See the [Light contract](research/ti2-native-light-playback.md)
and [Soft/Medium contract](research/ti2-native-soft-medium-playback.md).

Wave Shaper requires the existing `ti2-filter.tables` shaper/Drive/gain owner
(version5 or later) and `ti2-distortion-primary.bin` graph controls at a48kHz
Engine rate. Both wrappers load those files. The CLI and MPC builder use
`--ti2-filters FILE --ti2-distortion-primary FILE`; missing either resource
rejects selection. See the [Wave Shaper contract](research/ti2-native-wave-shaper-playback.md).

Native Phaser editors use original raw212–218. Wet Phaser playback and possible
Mix receivers require the private v2 Phaser resource at a 48 kHz engine rate;
missing resources or incompatible effect profiles reject playback. Fresh dry
Phaser with no Mix receiver needs no tables. Desktop content loading already
selects the 48 kHz engine and host-rate converter when this resource is present.
Older normalized Phaser automation needs remapping to the new native ranges.
Native Phaser ignores the legacy software bypass flag; use original Mix0
for dry output. The old MPC switch and desktop ID92 remain hidden state only;
their existing host indices stay reserved. Character's old MPC switch is also
hidden. Its native selector and Amount/Tune remain active independently of that
record. Use Analog Boost with Amount0 for a neutral Character insert.

The seven EQ editors use original 0–127 coordinates, with gain neutral at 64.
Native wet EQ and possible Mid Gain receivers require `ti2-equalizer.bin` v1
and a 48 kHz engine. The EQ bypass record does not disable native EQ; set its
three gains to 64 to flatten it. Missing tables, unsupported rates, and
the research effect profile reject native wet EQ. Expanded FX retains native EQ. Desktop loads the
same resource and uses its 48 kHz core behind host-rate conversion. Old EQ
automation in dB, Hz, or Q needs remapping. See the
[native EQ contract](research/ti2-equalizer-integration.md).

Character Type edits original raw282 (0–8); Amount/Tune edit raw225/226
(0–127), including assigned Soft Knob destinations85/86. Supply
`--ti2-character /path/to/ti2-character.bin` for the complete private Character
bundle. Both wrappers load it and select their 48 kHz core. The CLI accepts
the same flag at44100 or48000 Hz. The standalone `--ti2-analog-boost-word`
resource remains sufficient for selector0 only; the old grid cannot substitute.
The earlier 21,634-byte profile bundle supports selectors1,2,4,5,6,7,8; native
Vintage3 requires the complete 22,773-byte bundle even at Amount0. Fixed profiles ignore
Amount/Tune, as the original graphs do. Native Character ignores the legacy
software bypass, and ordinary/expanded FX use the same recovered kernels.
Missing resources, unsupported rates and the research profile reject playback.
Original selector/program ownership and scheduling remain unqualified. See the
[Character contract](research/ti2-character-integration.md) and the earlier
[Analog Boost contract](research/ti2-analog-boost-integration.md).
`research/extract_character_runtime.py` accepts either its existing authenticated
decoded command words or `--firmware /private/path/TI.bin`, with the same
`--fixed-44100` and `--fixed-48000` original coefficient banks. Both input paths
produce the same complete bundle; the firmware route avoids retaining a decoded
command dump solely for packaging.

```sh
.venv/bin/python scripts/build_mpc.py --sdk /path/to/mpc-plugin-builder-sdk \
  --target all --package --ti2-filters /path/to/ti2-filter-v8.tables \
  --ti2-envelopes /path/to/ti2-envelope.tables \
  --ti2-phaser /path/to/ti2-phaser.bin \
  --ti2-equalizer /path/to/ti2-equalizer.bin \
  --ti2-character /path/to/ti2-character.bin
```

Find the installation ZIP under `mpc/Virion/dist/` and the validation log
at `build/mpc-validation.txt`. Run `scripts/build_mpc.py --help` through the
same Python environment to see the other resource options.

[Install Virion on MPC Standalone](../mpc/Virion/README.md#install)

## Native tools

Activate the [DSP Lab environment](DSP_LAB.md#install-the-experiment-tools),
then build the command-line tools and run the tests.

```sh
make all test demo
```

Demos are saved to `build/`. See the [engine reference](engine.md) and
[TI preset conversion tools](virus-sysex.md).

Imported TI Singles select native envelopes. Render them with `render-sequence`
and `--ti2-envelopes /path/to/ti2-envelope.tables`. `render-demo` cannot load
those resources and rejects such patches before opening its output file.

For imported presets with authored EQ, also supply
`--ti2-equalizer /path/to/ti2-equalizer.bin` to `render-sequence` at 48000 Hz.
Use `--ti2-phaser /path/to/ti2-phaser.bin` for authored wet Phaser. These
resources are private local inputs and are not included in the source tree.
