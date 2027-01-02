<h1 align="center">
  <img src="mpc-skin/assets/virion-ui-logo.png" alt="FreqHeads Virion" width="520" />
</h1>

Virion brings the character of the Access Virus TI2 to x86 and ARM with a ground-up
native rewrite of its synthesis engine. DSP emulators like OsTIrus spend part
of the CPU budget reproducing the original processor's instructions in
software. Virion is designed to spread synthesis work efficiently across
threads and cores, with the goal of leaving more headroom for the rest of your
session.

[Read the Virion user guide](docs/user-guide.md) for setup, patch workflows,
and the MPC and VST3 control reference.

## Plugin platforms

- **Desktop VST3** targets macOS and Windows on Intel/AMD x86-64 and ARM64.
  Use Virion's tabbed editor or the DAW's parameter and automation controls.
  [Desktop VST3 guide](desktop/README.md#install-and-play)
- **Akai MPC Standalone** runs on supported MPC hardware with a touchscreen
  editor, Q-Links, and a preset browser. [MPC Standalone guide](mpc/Virion/README.md#install)

## Presets

Start with the native factory sounds or load the 256-preset Virus TI EDM
library with compatible TI2 resource files. Each instance plays one patch.
For several sounds, load an instance on each instrument track. Some TI presets
sound different in Virion. Patches that require external audio or a vocoder
are unsupported. [EDM preset library](presets/README.md)

## Build from source

[Build the desktop and MPC plugins](docs/build.md).

## Native DSP development

The recovered native TI2 source/matrix binding and its verification are described
in [the source/matrix report](docs/research/ti2-source-matrix-binding.md). The complete ordinary MIDI renderer and engine-wide
fallback removal remain unfinished.
