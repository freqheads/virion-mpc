# Virion Desktop VST3

Virion is a stereo software instrument for VST3-compatible DAWs. Each instance
plays one patch. For Akai hardware, see [Virion for MPC Standalone](../mpc/Virion/README.md).

[See the desktop parameter reference and patch workflows](../docs/user-guide.md#desktop-vst3-parameter-reference).

## Install and play

Start with a `Virion.vst3` bundle. For compilation instructions, see
[Build from source](#build-from-source).

1. Copy the full `Virion.vst3` bundle to your VST3 folder:
   - **macOS 11 or later:** `~/Library/Audio/Plug-Ins/VST3/`. The universal
     bundle contains Apple Silicon ARM64 and Intel x86-64 code.
   - **Windows x86-64:** `C:\Program Files\Common Files\VST3\`.
   - **Windows ARM64:** the same Windows folder, using the ARM64 build with a
     native ARM64 DAW. An x64 DAW running under emulation needs the x64 plugin.
   Match the plugin architecture to the DAW process. These are 64-bit plugins.

   The standard Windows builds use Microsoft’s Visual C++ v14 runtime. Install
   the [current Visual C++ Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist)
   for the plugin’s architecture if it is not already installed.

2. Rescan VST3 plugins in your DAW, add **Virion** to an instrument track, and
   play a MIDI note.
3. Open Virion's editor and choose a sound with **Preset**. The
   standard bundle includes Init, Pluck, Pad, Bass, Brass, and Motion.

Use the **Synth**, **Filters**, **Envelopes**, **LFOs**, **Matrix**,
**Arpeggiator**, **Effects**, and **Settings** tabs to edit sounds. Scroll within
a tab to see its remaining controls. Choice menus select discrete types;
numeric fields accept values in the displayed control's units.

Search presets in the field below the tabs, then choose a matching result.
Toggle **User**, **Favorites**, or several categories in the adjacent menu.
Matches include any selected category and must match the search. **All** clears
category filters. Use **<** and **>** to step through matching sounds.
**Star** toggles the current library preset as a favorite. Favorites and browser
settings are stored with this instance's DAW state.

The desktop binding layer includes all 1,070 maintained MPC patch bindings,
including retained patch data. Contextual oscillator/LFO selectors bring the
visible surface to 436 sound controls under
the **MPC** prefix in the DAW's generic editor. These include the third
oscillator, the six-slot TI matrix, all 32 arpeggiator steps, modulation
envelopes, LFO 3, effect types and their detailed controls. Internal retained
metadata stays hidden.

The Synth tab has three assignable Soft Knobs, contextual labels and custom
caption fields. Assign destinations in Settings; clear a custom caption to use
the automatic name. Source, filter, envelope, LFO and EQ plots use the shared
MPC/native display models. Oscillator Type menus switch all dependent mode
fields together. An arpeggiator step edit selects the User pattern. Matrix
rows have a two-click Clear row action. Existing desktop automation names and IDs are preserved.

Use your DAW's automation lanes to record sound edits. Virion
responds to velocity, sustain, pitch bend, mod wheel, and channel pressure.
The arpeggiator and tempo-synced effects follow your DAW's tempo.
Save sounds with your DAW's preset commands. Your project recalls the patch
and its settings when you reopen it.

## Optional TI2 resources and EDM presets

The factory list includes six native sounds. **Init** plays without extra
files; some factory effects require their matching native resources. The EDM
banks appear in **Preset** when Virion has the matching TI2 resources. For a bundle
with those resources included, open Virion and choose an EDM preset.

To use a separate content folder, place the
[matching TI2 resources](../mpc/Virion/README.md#optional-local-resources) in
that folder. Use version 9 oscillator tables, version 4 envelope tables,
version 8 filter tables, and version 3 effect tables. Include
`ti2-equalizer.bin` v1 for authored EQ, `ti2-phaser.bin` v2 for wet Phaser,
and the complete 22,773-byte `ti2-character.bin` for all nine native Character
profiles. The earlier 21,634-byte profile bundle supports selectors1,2,4,5,6,7,8;
native Vintage3 requires the authenticated empty graph in the complete bundle. The standalone
`ti2-analog-boost-word.bin` supports Analog Boost only. The old
`ti2-analog-boost.bin` grid cannot satisfy native Analog Boost admission.
Place the [two EDM banks](../presets/README.md) in its
`Presets/` subfolder.

Quit your DAW and launch it again from Terminal. Substitute your DAW's name
and the full path to the content folder.

```sh
open -a "Your DAW" --env "VIRION_VST3_CONTENT_DIR=/path/to/Content"
```

On Windows, launch the DAW from PowerShell after setting the folder:

```powershell
$env:VIRION_VST3_CONTENT_DIR = 'C:\Virion\Content'
& 'C:\Path\To\Your DAW.exe'
```

Use the same content folder when reopening a project that uses EDM presets.

## Personal patches and banks

Place `.virion`, `.syx`, `.sysex`, `.mid`, or `.midi` files in your Documents
folder under `Virion/Patches`. Nested folders are scanned too. Restart the DAW
after changing the library; accepted sounds appear as **USER** entries in
**Preset**. A MIDI file must contain Virus patch SysEx, rather than only notes.
User-native patches can load without installing the EDM banks. Imported Virus
sounds still need their matching resources.

**Load Patch** opens an individual `.virion` file immediately. **Save Patch**
writes the edited patch fields as a `.virion` file that can also be used in
the MPC user library. Save the DAW project or a VST3 preset to retain instance
settings, including explicit per-source native routing, custom Soft Knob
captions, Favorites and browser settings. Use the patch folder to import complete Virus banks.

Set `VIRION_VST3_PRESET_DIR` before launching the DAW to choose a different
patch folder. Project and VST3 preset recall saves the full edited patch,
including matrix routes, effect settings, and original parameter data.
External-audio processors and multitimbral mode are excluded on both platforms;
use another Virion instance for another part.

## Troubleshooting

- **Virion does not appear.** Check that the full `Virion.vst3` bundle is in
  your VST3 folder, then rescan plugins.
- **Virion is silent.** Choose **Init** to check MIDI routing and track volume.
  If **Init** plays and an EDM patch is silent, restore its TI2 resources and
  restart the DAW.
- **The EDM banks are missing.** Check the names of both MIDI files and make
  sure the complete resource set is available. Restart the DAW after replacing
  files or changing the content folder.

## Build from source

See [Build Desktop VST3](../docs/build.md#desktop-vst3).

Character effects use the private `Content/ti2-character.bin` resource. Select
Vintage 1/2/3, Pad Opener, Lead/Bass Enhancer, Stereo Widener or Speaker Cabinet
in the Character Type menu. Widener and Cabinet expose Amount and Tune. Cabinet
has one original model; there is no separate cabinet-type or microphone selector.
Fixed profiles ignore Amount/Tune, and the original Vintage 3 template is empty.
See [native Character playback](../docs/research/ti2-character-playback.md) for
resource generation, packaging, verification and fidelity limits.
