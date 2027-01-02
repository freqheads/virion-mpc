# Virion user guide

Virion is a stereo instrument for Akai MPC Standalone and macOS/Windows VST3 hosts. This guide covers the current Virion editor, the desktop DAW parameters, and how to work with Access Virus single patches.

| To do this | Go to |
| --- | --- |
| Get sound from Virion and find your way around the editor | [MPC Standalone](#mpc-standalone) or [Desktop VST3](#desktop-vst3) |
| Import a Virus bank, save an edited sound, or return an original patch to the Virus | [Load and save Virus patches](#load-and-save-virus-patches) |
| Understand the signal path, voice use, or gain controls | [How the engine works](#how-the-engine-works) |
| Edit the sound on MPC | [Oscillators and mixer](#oscillators-and-mixer), [Filters](#filters), [Envelopes and LFOs](#envelopes-and-lfos), [Modulation Matrix](#modulation-matrix), [Arpeggiator](#arpeggiator), or [Effects](#effects) |
| Assign performance controls or adjust engine settings | [Soft Knobs and patch settings](#soft-knobs-and-patch-settings) or [MPC engine and performance settings](#mpc-engine-and-performance-settings) |
| Look up a desktop parameter or an MPC modulation target | [Desktop parameter reference](#desktop-vst3-parameter-reference) or [Matrix and Soft Knob menus](#matrix-and-soft-knob-menu-options) |
| Recover a missing preset or diagnose silence | [Resources and troubleshooting](#resources-and-troubleshooting) |

## MPC Standalone

### Install and play on MPC

1. On MPC OS 3.10.1 or later, enable external plugins. On OS 3.11, turn on **Enable Enhancements** and **External Plugin Support** under **Preferences → Enhancements (Beta)**.
2. Unzip the MPC release. Copy the whole `FreqHeads - VST - Virion` folder into `VST2 Plugins` at the root of a mounted MPC drive. Keep **Content** beside the other plugin files.
3. Add a plugin track, choose **Virion** under **External Plugins**, and open the plugin editor. Choose a sound in **MAIN → PRESET** and play the pads or a MIDI keyboard.

Virion uses an instrument slot. The effects-only MPC Sample cannot load it. If an installed plugin does not appear, check the folder and preferences, then save your project before restarting MPC to rescan. [MPC installation guide](../mpc/Virion/README.md#install)

### Navigate the MPC editor

Open a function tab in the plugin editor, then pick the page within that group. On the MPC, the function tabs sit along the bottom of the editor. **MAIN** gives you the performance controls and previews. Use the other pages to edit the sound.

| Tab or group | Pages and controls |
| --- | --- |
| **MAIN** | Preset search, categories, favorites, previous and next preset, three Soft Knobs, both filters’ **Cutoff** and **Res**, oscillator previews, and amp/filter envelope previews. |
| **OSC** | **Oscillators 1 + 2** shows both primary sources side by side, each with its own type, controls, and waveform. **Common / FM / Mixer** holds the shared oscillator, FM, and mixer controls. **Osc 3 / Unison / Noise / Punch** groups the third oscillator, voice stacking, noise, and attack punch. |
| **FILTER** | Edit both filters on one page. The center panel holds **Balance**, **Saturation**, **Routing**, **Keyfollow Base**, and **Link**. |
| **ENV** | **ENV** for Amp and Filter envelopes. **MOD ENV** for the two modulation envelopes. |
| **LFO** | Edit LFO 1 and LFO 2 and see their waveforms. |
| **FX** | Four pages. Reverb and Delay, Chorus and Phaser, Distortion and Analog Colorizer, and Atomizer and Filter Bank. |
| **EQ** | Edit the three EQ bands on a response graph or with the frequency, gain, and Q knobs. |
| **ARP** | **ARP** edits steps 1–16. **ARP17–32** edits the second half of the same pattern. |
| **MATRIX** | Edit the six modulation routing slots. |
| **SETTINGS** | **Patch Settings** holds Key Mode, Patch Gain, Pan, Glide, pitch bend, preset categories, and Soft Knob setup. The second page, **Global Settings**, holds engine controls, voice budget, and diagnostics. |

**EQ**, **ARP**, **MATRIX**, and **SETTINGS** use function positions 7–10. Access to those positions depends on the MPC model and firmware.

Turn an onscreen knob to edit its value. An oscillator type or effect selector changes which controls you see. For detailed gestures, see [Modulation Matrix](#modulation-matrix) and [Arpeggiator](#arpeggiator). [MPC editor guide](../mpc/Virion/README.md#touchscreen-pages)

### Play with Q-Links and Soft Knobs

- Choose the MPC's **Screen Q-Link** mode to use the mappings for the visible Virion page. On four-knob models, use the MPC's bank selector to reach the other controls. A touch on a mapped control can request its bank on supported firmware. Program or track mappings follow the MPC project.
- **MAIN** starts with **Soft Knob 1**, **Soft Knob 2**, and **Soft Knob 3** on Q-Links 1–3. Each patch carries its own assignments. See [Soft Knobs and patch settings](#soft-knobs-and-patch-settings) to change the assignments or names.
- On either ARP page, Screen Q-Links address the velocities of that bank’s 16 steps. Turn a step to **OFF** to disable it. **0** is a velocity setting with the step enabled. An older MPC project can retain prior Q-Link mappings. If it displays **Plugin Parameter** followed by a number or moves the wrong control, edit that mapping in the MPC Q-Link editor.

### Find and organize MPC presets

The **PRESET** field on **MAIN** shows the loaded patch name on the left and its category tags on the right, just like the preset list. Both views show **Factory** before the tags for built-in presets and **User** for presets loaded from a drive’s `Virion/Patches/` folder. In the preset list, a filled star marks each favorite.

1. Tap **PRESET** on **MAIN**. The list highlights and scrolls to the current preset when it matches the filters. Scroll with the wheel or scrollbar, or tap the search field and type part of a name. The result count tracks the filtered list.
2. Tap once to highlight a sound. Tap **Select**, double-tap the row, or press the data wheel or center navigation button to load it. The **‹** and **›** buttons beside the preset field step through the matching sounds.
3. Open **CATEGORIES** and tap names to toggle their **Selected** state. A divider separates **All / Clear**, **Favorites**, and **User** from the alphabetical categories, including **Uncategorized**. You can scroll with the wheel or scrollbar and toggle the focused category with a wheel press or center button. Tap **Done** at the bottom to close the category picker. Presets match any selected category and must also match the search text. **All / Clear** clears the category and Favorites filters and becomes the sole selected row. Selecting a category deselects **All / Clear**. Use the keyboard’s **Clear** key to clear search text.
4. Tap the star beside the current preset to toggle its favorite status. A filled star means it is saved as a favorite. Use the **Favorites** category for those presets. Favorites are stored on the drive where Virion is installed.

A new Virion instance opens on **Init**, the first entry in both preset lists. When you load a preset from **MAIN**, Virion shows its name immediately. The MPC preset field picks up the name on its next normal refresh. MAIN’s first three Q-Links stay assigned to Soft Knobs 1–3.

The category list comes from the patches in the library. **SETTINGS** shows the current patch’s two stored categories. Each slot can be empty or use one of the TI2’s built-in categories. To change a tag for use on a TI2, edit the patch in Virus Control or on the hardware and save it as Virus SysEx. Replace the file in `Virion/Patches/` and reopen Virion to rescan the library.

## Desktop VST3

### Install and play in a DAW

1. On **macOS 11 or later**, copy the complete `Virion.vst3` bundle to `~/Library/Audio/Plug-Ins/VST3/`. The universal bundle contains Apple Silicon ARM64 and Intel x86-64 code. On **Windows**, copy the complete bundle to `C:\Program Files\Common Files\VST3\`. Choose x64 for an Intel/AMD DAW or an x64 DAW under emulation; choose ARM64 for a native Windows ARM64 DAW. Match the DAW process architecture. Virion VST3 is 64-bit.

   Windows builds also require the matching Microsoft Visual C++ v14 runtime; see the [desktop setup guide](../desktop/README.md#install-and-play) for the Redistributable link.

2. Rescan your DAW’s VST3 plugins. Add **Virion** to an instrument track, route a keyboard or MIDI clip to the track, and open the plugin.
3. Use the DAW’s **Preset** selector or the **Preset** parameter in its generic editor. Start with **Init** to check routing. The standard bundle includes **Init**, **Pluck**, **Pad**, **Bass**, **Brass**, and **Motion**.

The desktop instrument has a stereo output and a tabbed editor. Open **Synth**, **Filters**, **Envelopes**, **LFOs**, **Matrix**, **Arpeggiator**, **Effects**, or **Settings**, and scroll to reach the remaining controls. Discrete settings have menus; numeric settings accept typed values. The same sound controls are available in the DAW’s generic editor under the **MPC** prefix, alongside the original desktop controls. Existing desktop automation keeps its original IDs.

**Synth** includes three assignable Soft Knobs with contextual captions and editable names. Assign their destinations in **Settings**; blank custom names restore automatic captions.

Source, filter, envelope, LFO and EQ plots follow the sound controls. Choose the oscillator **Type** menus to change algorithms in one action. Choosing a wavetable activates that source; editing native Interpolation or Wavetable FM selects the corresponding source’s native routing. Editing an arpeggiator step selects the **User** pattern. In **Matrix**, click a row’s **Clear row** button twice to confirm clearing its source, destinations and amounts.

Type in **Search presets** and select a matching sound. The adjacent menu toggles **User**, **Favorites**, and category filters. Sounds match any selected category and the search text; **All** clears the category selection. Use **<** and **>** to step through the matches. **Star** toggles the current library sound as a favorite. Favorites, custom Soft Knob captions, the browser query/filter, and the selected tab are stored with the instance's DAW state.

Use **Load Patch** to open an individual `.virion` file and **Save Patch** to save the edited patch fields for desktop or MPC use. Save a DAW project or VST3 preset to preserve instance settings such as explicit native source routing and custom Soft Knob captions. Add complete Virus banks through the personal patch folder below.

Use automation lanes to record repeatable moves, or map a hardware controller using your DAW’s MIDI mapping. Virion responds to notes and velocity, pitch bend, mod wheel, sustain, channel pressure, and MIDI CCs handled by the shared engine. Set the song tempo in the DAW for the arpeggiator and synchronized effects. Load a separate instance on each track when arranging several patches. [Desktop setup guide](../desktop/README.md#install-and-play)

### Add the optional EDM factory library

A bundle with the complete **Content** folder included adds compatible EDM sounds to the DAW’s **Preset** list. For a separate folder, place the compatible TI2 resource files at its root and place `EDM-Soundbank-1.mid` and `EDM-Soundbank-2.mid` in its `Presets/` subfolder. Launch the DAW with `VIRION_VST3_CONTENT_DIR` pointing to that folder. Quit and relaunch the DAW after changing the folder or its contents.

```sh
open -a "Your DAW" --env "VIRION_VST3_CONTENT_DIR=/path/to/Content"
```

On Windows, set the same variable in PowerShell before starting the DAW:

```powershell
$env:VIRION_VST3_CONTENT_DIR = 'C:\Virion\Content'
& 'C:\Path\To\Your DAW.exe'
```

For personal banks, put `.virion`, `.syx`, `.sysex`, `.mid`, or `.midi` files in **Documents/Virion/Patches**. Subfolders are included. Restart the DAW to rescan; accepted sounds appear as **USER** entries in **Preset**. Set `VIRION_VST3_PRESET_DIR` before launching the DAW to select another patch folder. A corrupt bank is skipped while other files remain available. Keep the same resources available when you reopen a session. [Desktop content setup](../desktop/README.md#optional-ti2-resources-and-edm-presets) · [EDM factory banks](../presets/README.md)

## Load and save Virus patches

### Choose the right file

| File | Use it for |
| --- | --- |
| `.syx` or `.sysex` | An original Virus single or a file containing several singles. Keep it as your archival copy or for sending the original sound back to a Virus. |
| `.mid` or `.midi` | A standard MIDI file containing embedded Virus patch SysEx. A MIDI clip containing only notes and controllers does not contain a patch. |
| `.virion` | A Virion-native sound file containing the translated synth controls. Put it in the MPC user library or open it with Virion’s offline tools. |
| MPC `.xpl` | A host preset containing the edited Virion sound. Open it from MPC’s native preset or file browser. |
| DAW project or VST3 preset | Saves the edited Virion sound for desktop recall. Use your DAW’s plugin preset command for a reusable file where the DAW supports it. |

Virion accepts supported Classic and TI-family single-patch dumps, including TI, TI2, and Snow dumps in a supported Single format. Use one Virion instance per sound to recreate an arrangement from its individual Single patches. A corrupt dump can block the entire file. Use a fresh standard dump when a bank fails to load. Patches that require external audio or Vocoder are skipped. Some imported sounds use additional resources or play differently from the original. [Virus patch formats and compatibility](virus-sysex.md#supported-formats-and-validation)

### Load a personal Virus bank on MPC

1. On your Virus or editor, save a **Single** or **Bank** SysEx dump. Keep a separate copy of the source. If the dump is inside a MIDI file, keep it in that file or extract the single as shown below.
2. On a mounted drive, create `Virion/Patches/` at the drive root. Copy your `.syx`, `.sysex`, `.mid`, `.midi`, or native `.virion` files there. Subfolders are scanned too.
3. Save your project and reopen the Virion instance to refresh the library. Open **CATEGORIES** and select **User**. Clear any search that would exclude the sound, then choose it in **PRESET**. Each accepted single in a bank appears as its own entry. A `.virion` sound uses its filename as the preset name.

### Save an edited sound

On **MPC**, save your project for track recall. To reuse just the sound, use the MPC’s native **Save Preset** command from the plugin edit screen and give the file a new name. MPC writes an `.xpl` in `Plugin Presets/FreqHeads - VST - Virion/` on the chosen drive. Bring it back through the MPC’s native preset or file browser. Keep Virion installed and its resources available. An `.xpl` can refer to the original installation path, so save the preset again from the destination setup if a drive move prevents MPC from finding it.

On **desktop**, use your DAW’s plugin preset save command or save the project. The DAW recalls the edited sound through Virion’s VST3 state. When moving the project, provide the same resources as well as the Virion build. Keep the source SysEx in a separate backup if you may need it on hardware.

### Convert or recover the original SysEx offline

From the repository root, build `preset-tool` and list the singles inside the source bank. If you are setting up the tools for the first time, follow the [build requirements](build.md). Copy a zero-based index from the first column. The index follows file order and can differ from the Virus program number.

```sh
make build/preset-tool
./build/preset-tool list-virus "My Bank.mid"
./build/preset-tool report-virus "My Bank.mid" 0
./build/preset-tool convert-virus "My Bank.mid" 0 "Converted Sound.virion"
./build/preset-tool extract-virus "My Bank.mid" 0 "Original Sound.syx"
```

`convert-virus` writes the Virion controls for the selected sound. `report-virus` lists import notes. `extract-virus` writes the **original** Single, preserving its name, values, and device, bank, and program numbers. To send it to a Virus, route the SysEx sender to the hardware’s MIDI input and check the device ID and receive destination on the Virus. Keep a backup of the destination sound before sending a dump. For a new Virus-format sound, edit and save the Single on the Virus, then make a fresh SysEx dump. [Conversion and export commands](virus-sysex.md#usage)

## How the engine works

Virion is a native stereo synthesizer based on the Access Virus TI2 sound engine. Each instance plays one patch. Add instances on separate instrument tracks to play several patches together. The MPC and VST3 versions share the engine. Both expose the maintained MPC sound controls through layouts suited to their hosts.

```mermaid
flowchart LR
    MIDI["Notes and host tempo"] --> Keys["Key mode and arpeggiator"]
    Keys --> Sources["Oscillators, sub oscillator, and noise"]
    Sources --> Filters["Voice filters and saturation"]
    Filters --> Sum["Envelopes, pan, and voice mix"]
    Sum --> FX["Shared patch effects"]
    FX --> Out["Stereo output"]
    Mod["Envelopes, LFOs, and performance controls"] -.-> Sources
    Mod -.-> Filters
    Mod -.-> FX
```

**Sources and filters.** The main oscillators generate the pitch and harmonic content. The sub adds low-end weight and noise adds broadband energy. The oscillator mixer controls the feed into the filters. The selected routing determines how Filter 1 and Filter 2 share that feed. Filter saturation shapes the voice signal. Patch effects process the combined stereo sound. The exact placement of individual effects depends on the active sound and algorithms.

**Modulation.** An envelope shapes a note over time. An LFO repeats a motion or uses a sample-and-hold or glide shape. The Matrix sends sources such as these to selected controls. Velocity, key position, the mod wheel, and channel pressure can also shape a sound when the patch routes them. A Soft Knob provides direct access to an assigned sound or performance control.

**Notes and voices.** Each sounding note uses one or more synthesis voices. Unison 4 uses four voices per note. Release tails continue to occupy voices after you let go of the keys. On MPC, monitor **Usable notes** for your current patch and **Voice limit** for the synthesis voice ceiling. For example, four active workers can provide 64 voices and up to 16 Unison 4 notes before patch-specific limits apply. Parallel voice rendering leaves the patch on one track and the stereo effects shared.

**Levels.** Oscillator Volume sets the source section level and can drive filter saturation. Oscillator Volume modulation keeps that destination with Expanded FX enabled. Patch Gain is saved with the sound. Some patch algorithms apply that gain at different points in the signal path, so changing it can change the response of effects as well as the output level. On MPC, **Master** in every page header trims the instance’s stereo output. **0 dB** is unity, the lowest position mutes, and the top of the range is **+12 dB**. On desktop, use the DAW’s track fader for session balance. A percentage on the Patch Gain control represents that gain setting. The actual output also depends on the source, how many notes are playing, and the effects.

Some imported presets still differ from the TI2 in level, including clipping
or unusually quiet output. These are known signal-chain compatibility issues;
Virion does not automatically normalize presets. Digital FX distortion's DC
removal follows Chorus in the corrected imported Expanded FX path. This
path also places Phaser before supported Classic Chorus, and Speaker Cabinet
after Reverb. These corrections do not resolve every preset's level mismatch.

**Timing.** The arpeggiator and effects with sync enabled follow the host tempo. Set the tempo in the MPC project or DAW. Virion handles any sample-rate conversion needed by the loaded TI2 resources.

## Oscillators and mixer

On MPC, **OSC** has three pages. Edit the primary sources side by side on **Oscillators 1 + 2**. Screen Q-Links 1–8 address oscillator 1 and Q-Links 9–16 address oscillator 2. **Common / FM / Mixer** controls how the sources interact and how they are mixed. **Osc 3 / Unison / Noise / Punch** sets the third source and the voice stack. The waveform plots show the selected source settings. The bright line in a wavetable stack shows the current position in the table.

### Oscillators 1 and 2

Tap **Type** to choose a source. **Semitone** transposes either oscillator from −96 to +96 semitones. The oscillator-wide **Detune** offsets Oscillator 2 by up to ±100 cents. It’s labeled **Fine Tune** when the same panel also has a wavetable **Detune** knob. Fine detune between two similar sounds adds beating without a full semitone change.

| Type | Controls and use |
| --- | --- |
| **Classic** | **Shape** blends the selected spectral wave into a saw, then from saw into pulse. Saw sits at the midpoint. Below the midpoint, **Wave Type** selects or blends spectral waves, including sine and triangle. At and above the midpoint the same knob becomes **Pulse Width**, which changes the harmonic balance of the pulse. **Key Follow** sets how pitch follows the keyboard. **Norm** gives standard tracking. |
| **Hypersaw** | **Density** controls the amount of saw stacking. **Spread** varies the tuning separation inside the stack. **Sync** controls Cross-Sync, which changes the harmonic character of the stack. |
| **Wavetable** | **Wavetable** chooses WT 00 through WT 99. **Position** sweeps from 0 to 100% through its frames. **Interp** changes the transition between neighboring frames. Try assigning an LFO or modulation envelope to Position for continuous movement. |
| **Wavetable PWM** | Adds **Pulse Width** for the width of the table waveform and **Detune** for relative tuning inside the table source. |
| **Simple Grain Table** and **Simple Formant Table** | Use the same table, position, and interpolation controls. **Formant** shifts the spectral emphasis. The grain and formant types read the selected table differently, so the same table can produce different timbres. |
| **Complex Grain Table** and **Complex Formant Table** | Add **Spread** and **Detune** for the paired parts of the source, alongside **Formant** and the table controls. |

For Oscillator 2’s six table-based types, adjust **FM** and **FM Mode** on **Common / FM / Mixer**. **Frequency** applies frequency modulation and **Phase** applies phase modulation. Both use the Oscillator 1 signal.

### Common, FM, and mixer

| Control | What it changes |
| --- | --- |
| **Osc 1 + 2 Sync** | In Classic operation, resets Oscillator 2 from Oscillator 1's cycle. Tune Oscillator 2 above Oscillator 1 and change Oscillator 2's pitch to hear the sync sweep. Hypersaw uses the corresponding Cross-Sync controls where applicable. |
| **Filter Env** | Applies the filter envelope to Oscillator 2 pitch. Positive and negative amounts sweep in opposite directions. |
| **Phase Init** | Sets the oscillator starting-phase relationship when a voice starts. Zero leaves the normal free-running behavior. A nonzero value sets phase offsets for Oscillators 2 and 3 relative to Oscillator 1. |
| **PW Vel** | Makes key velocity change pulse width. At zero, velocity has no effect on width. The sign chooses the direction. |
| **FM** and **FM Mode** | With Classic Oscillator 2, these set modulation depth and source. **Pos Triangle**, **Triangle**, **Wave**, and **Noise** are usable internal sources. The external-input choices **In L**, **In L+R**, and **In R** remain inactive in Virion. With a table-based Oscillator 2, the choices are **Frequency** and **Phase**. A low amount can add edge and a high amount can produce strong sidebands. |
| **X-Sync** | The FM panel presents Cross-Sync when Oscillator 2 is Hypersaw. These common depths can also operate on Oscillator 1 Hypersaw with **Osc 1 + 2 Sync** active. |
| **FM Filt Env** and **FM Vel** | Signed depths from the filter envelope and key velocity to FM or the active Cross-Sync path. |
| **Osc 1/2 Bal** and **Osc 1+2 Vol** | Balance shifts the source blend from Oscillator 1 toward Oscillator 2. Volume sets the level of the pair. |
| **Osc 3** | Level of the independently tuned third oscillator in **Classic**. In **Slave**, the contribution follows the Oscillator 2 balance. |
| **Sub** and **Sub Shape** | The sub adds weight below the primary source. With Classic Oscillator 1, the sub follows it one octave down and **Sub Shape** offers **Square** and **Triangle**. Hypersaw can blend in its own sub. |
| **Ring Mod** | Sets the level of the product of Oscillators 1 and 2. It emphasizes sum and difference frequencies. Try different oscillator tunings to hear the change. |
| **Osc Volume** | Sets oscillator-section gain into the filters and the level driving a selected filter saturation curve. For a harder filter sound, adjust this alongside **Saturation Curve**. Use **Patch Gain** to balance the patch’s level. |

### Oscillator 3, Unison, Noise, and Punch

| Control | What it changes |
| --- | --- |
| **Osc 3 Mode** | **Off** silences Oscillator 3. **Slave** adds a Classic source that follows Oscillator 2's effective pitch and Classic shape controls. **Classic** enables independent **Shape**, **Wave Type / Pulse Width**, **Semitone** (−96 to +96 st), and **Detune** (±100 ct). |
| **Unison Mode** | Stacks one to eight synthesis voices under each note. **1** is a single voice. Larger stacks sound fuller and use more of the voice budget. |
| **Detune** and **Pan Spread** | Unison detune spreads the stack by up to 100 cents. Pan spread sets stereo separation from 0 to 100%. These controls apply to the stack. |
| **Phase Spread** and **LFO Phase** | Phase spread offsets oscillator starts across the stack. LFO Phase, displayed as −64 to +63, offsets modulation phase between voices in the stack. Zero aligns the LFO phases. |
| **Noise Volume** and **Color** | Volume adds noise to the signal. Lower Color values emphasize lows, 64 is the center, and higher values emphasize highs. Color also changes the noise used as a Classic FM source. |
| **Punch Intensity** | Adds a short accent at note onset. The effect is most apparent with a fast amp attack. |

## Filters

The **FILTER** tab opens **Dual Filters**. Turn **Cutoff** or **Res** to see each filter’s response curve change. The frequency axis uses logarithmic spacing. The two panels center their controls below the response plots and show only the knobs used by the selected mode.

The header shows the effective slope. Choose **LP12**, **LP24**, **HP12**, or **HP24** to set that filter’s slope directly. Imported TI presets retain their routing-derived response until you select a slope. The effective cutoff and Q readouts help when filter cutoff is linked.

### Filter 1 and Filter 2

| Control | What it changes |
| --- | --- |
| **Mode** | On MPC, choose **LP12**, **LP24**, **HP12**, **HP24**, **Bandpass**, **Notch**, or **Bypass**. Filter 1 also offers **Analog 1–4 Pole** ladder modes with compatible filter resources. In Bypass, Filter 1 still offers **Cutoff** if an active Filter 2 follows it through **Link**. |
| **Cutoff** | Sets the base frequency for the filter response. The MPC control ranges from 20 Hz to 18 kHz. The VST3 control reaches 20.48 kHz. Envelope, key tracking, and modulation can move the effective cutoff. |
| **Res** | Changes emphasis or sharpness around the cutoff. The Q control ranges from 0.5 to 10. Higher resonance can produce a strong peak. |
| **Env Amount** | On MPC, turn the bipolar knob left for downward cutoff movement or right for upward movement as the envelope rises. The center sets depth to zero and remembers the direction for modulation. TI presets retain their separate amount and polarity values. |
| **Keyfollow** | Makes the cutoff respond to the note pitch, from −200% to +200%. Positive settings brighten higher notes and negative settings reverse the relationship. **Keyfollow Base** sets the reference note. |
| **Vel > Env** and **Vel > Res** | Signed velocity sensitivity from −100% to +100%. **Vel > Env** changes envelope depth with playing strength. **Vel > Res** changes resonance. |
| **Link** and **Offset** | Turn on **Link** in **COMMON** to make Filter 2 follow Filter 1. Filter 2 then shows **Offset** (−64 to +63 semitones) for relative placement, with its own filter envelope and tracking depth. Turning Link off restores the independent Filter 2 Cutoff control. |
| **Osc Volume** | In Filter 1’s Analog modes, adjusts the oscillator level and ladder drive. The same control is available in the oscillator mixer. |

### Shared filter controls

These controls are in the **COMMON** panel between Filter 1 and Filter 2. Screen Q-Links 11 and 12 adjust **Balance** and **Keyfollow Base**. Tap **Saturation** or **Routing** to open its picker.

| Controls | What they change |
| --- | --- |
| **Routing**, **Balance**, **Keyfollow Base**, **Saturation** | Set how the filters interact and shape the signal. Keyfollow Base sets the reference MIDI note from 0 to 127. |

| Routing | What it does |
| --- | --- |
| **Serial 4** | Sends Filter 1 into Filter 2. Two two-pole sections are typical with the TI classic filter profile. |
| **Serial 6** | Sends Filter 1 into Filter 2 with a steeper first stage on the TI classic filter profile. |
| **Parallel 4** | Feeds the oscillator mix into both filters and combines their outputs. Use **Filter Balance** to hear more of either response. |
| **Split Mode** | Routes the primary oscillator groups into separate filters. Oscillator 1 and its sub form the first group. Oscillator 2, applicable Oscillator 3 signals, and noise feed the other group. |

**Filter Balance** sets the branch mix in parallel and split operation and changes the crossfeed in supported TI serial patches. For a parallel patch, try a low-pass on Filter 1 and a high-pass on Filter 2, then sweep the balance.

| Saturation Curve | What it does |
| --- | --- |
| **Off** | Bypasses the separate saturation stage. |
| **Light**, **Soft**, **Middle**, **Hard** | Different drive curves for changing the amount and character of harmonic color. |
| **Digital**, **Wave Shaper**, **Rectifier** | Digital clipping, waveshaping, or rectification for more pronounced harmonic changes. |
| **Bit Reducer**, **Rate Reducer** | Reduces amplitude resolution or updates the signal at a lower rate. |
| **Rate+Follow**, **Low+Follow**, **High+Follow** | Adds note tracking to the rate or filter control. |
| **Low Pass**, **High Pass** | Adds low-pass or high-pass shaping at the saturation stage. |

For classic filter paths, the saturation stage shapes Filter 1’s output before the next stage. In parallel, Filter 2 receives its own branch. Ladder modes have their own drive behavior. The filter-stage **Saturation Curve** and the later **FX Distortion** are separate controls.

## Envelopes and LFOs

On MPC, open **ENV** for Amp and Filter or choose **MOD ENV** within that tab for Mod 1 and Mod 2. Open **LFO** next to **ENV** for LFO 1 and LFO 2. Each envelope starts with a note and changes over its lifetime. An LFO creates repeating movement. Connect a modulation source to a destination in the matrix to give it something to control.

### Four Envelopes

| Envelope | Use |
| --- | --- |
| **Amp** | Shapes the note's volume from onset through release. Its release time determines how long a released note can keep sounding and using a voice. **Amp Velocity** sets how playing strength changes level. |
| **Filter** | Shapes the motion sent to the filters through their individual **Env Amount** knobs. **Env > FM** sets how much this envelope modulates oscillator FM. It shares its value with **FM Filt Env** on the oscillator page. |
| **Mod 1**, **Mod 2** | TI2 Envelopes 3 and 4. Select one as a matrix source and set a destination amount. |

Each envelope has **Attack**, **Decay**, **Sustain**, **Slope**, and **Release**, in that order. Attack is the rise after a note starts. Decay moves from the peak toward Sustain. Turn the bipolar **Slope** knob left to fall toward zero while a note is held, or right to rise toward maximum. At the center **Hold** position, the fade point stays level with Sustain. The graph uses a schematic time scale. Release starts at the current level on note-off.

In Screen Q-Link mode, the upper envelope uses Q-Links 13–16 for Attack through Slope. The lower envelope uses Q-Links 9–12. Q-Links 5 and 1 adjust Release for the upper and lower envelopes respectively. On the Amp / Filter page, Q-Link 6 adjusts **Amp Velocity** and Q-Link 2 adjusts **Env > FM**.

### Low Frequency Oscillators

| Control | What it changes |
| --- | --- |
| **LFO 1 / LFO 2 Waveform** | **Sine** and **Triangle** give smooth cycling, **Saw** ramps and resets, **Square** alternates between two levels, **Sample Hold** steps through random levels, and **Sample & Glide** moves between random levels. MPC also offers **Spectral 3–64** with compatible spectral content. |
| **Rate** | Free rate from 0.01–40 Hz. Use this when **Tempo Sync** is off. |
| **Tempo Sync** | Follows host tempo when switched on. |
| **Beats Per Cycle** | Length of one LFO cycle when synced, from 1/16 beat to 64 beats. Four beats gives one cycle per bar in 4/4. The desktop editor calls this **Clock Period**. |

The MPC LFO page shows three cycles of each selected waveform. Rate and tempo sync control modulation speed. The preview keeps the same cycle count so the shape stays readable. Rate and Beats per Cycle appear below their knobs. Imported patches can use additional Virus LFO settings. The TI matrix includes LFO 3 as a source, and the LFO page edits LFO 1 and 2.

## Modulation Matrix

On MPC, open **MATRIX**. Each of the six rows takes one **Source** and up to three **Destination / Amount** pairs. The same source can open a filter, move an oscillator, and change panning at three different depths. Turn an **Amount** clockwise for positive modulation or counterclockwise for negative modulation. Zero leaves the destination at its normal setting. Set a destination to **Off** to remove that route, or set the source to **Off** to silence the whole row. To reset the source, all three destinations and their amounts, tap the row’s **×**, then confirm with **Clear row**.

The MATRIX uses Virus TI sources, destinations and amounts from −64 to +63. Slot Amount destinations let one route change the depth of another. **Bipolar** sources can move a destination above and below its starting value. **Unipolar** sources move from the starting value in one direction, determined by the sign of **Amount**. [Full Matrix menus](#matrix-and-soft-knob-menu-options).

Older projects that used Virion’s Native matrix may sound different. Recreate those routings with the corresponding TI source and destination.

Tap a **Source** or **Destination** field to open its list. Turn the data wheel to move the highlight and scroll, or use the scrollbar or **Search** to find an option. Tap once to highlight a row. Double-tap the row, tap **Select**, press the data wheel, or press the MPC XL center navigation button to confirm.

A saved TI destination may depend on the oscillator or effect selected in that patch. If a route has no audible effect, check the destination's mode and **Amount** first.

**Try it.** Set a low Filter 1 cutoff, give the filter some resonance, and route **LFO 1 bipolar** to **Filter 1 Cutoff** with a small positive amount. Play a held note and raise the amount gradually.

## Arpeggiator

On MPC, open **ARP** to edit steps 1–16. Choose **ARP17–32** to edit the second half of the same pattern.

| Control | What it does |
| --- | --- |
| **Mode** | **Off** plays normally. **Up** and **Down** walk the held pitches. **Up Down** changes direction. **As Played** follows the order in which you pressed the keys. **Random** changes their order. **Chord** repeats the held chord. **Matrix** plays the keys directly and supplies the step pattern to **Arp Input** for modulation. |
| **Pattern** | **User** runs the editable step grid. **Factory 01–63** play the corresponding factory patterns if the TI2 arpeggiator pattern library is present. |
| **Clock** | Sets the pace relative to host tempo. See [Clock divisions](#clock-divisions) for the choices. |
| **Octaves** | Spreads the notes or chords over 1–4 octaves. |
| **Note Length** | Sets the overall gate length. Lower values give short notes, and higher values let them fill more of the step. |
| **Swing** | Increases the timing difference between alternating steps. |
| **User Length** | Sets how many of the 32 editable steps are in the loop. Use it with **Pattern → User**. |
| **Hold** | Keeps the pattern playing after you release the keys. Play again after lifting all keys to replace the latched notes. |
| **Step On/Off, Length, and Velocity** | Tap a step number to enable it or turn it into a rest. Drag horizontally in its editor for length and vertically for velocity. Both values run from 0 to 127, and a velocity setting of 100 preserves the played velocity. The step’s Q-Link adjusts velocity, with a separate **OFF** position below 0. |

The **TI** matrix can modulate **Arp Note Length**, **Arp Swing Factor**, and **Arp Pattern**. Use the step grid to change individual steps. **Arp Input** is also available as a source, so a rhythmic pattern can animate a held sound without repeating its notes.

### Clock divisions

**Default**, **1/128**, **1/64**, **1/32**, **1/16**, **1/8**, **1/4**, **3/128**, **3/64**, **3/32**, **3/16**, **1/48**, **1/24**, **1/12**, **1/6**, **1/3**, **3/8**, **1/2**.

## Effects

The MPC **FX** tab has four pages. Reverb, Delay, Chorus, Distortion, Atomizer and Filter Bank have a switch beside their names. The red, right-hand position means the effect is enabled. Phaser and Analog Colorizer use their original TI2 controls directly.

The type and mode menus choose the algorithm independently of the remaining switches. Older switched-effect **Off** settings open with the first available algorithm selected and the effect switched off. Native Distortion retains its original **Off** selector.

| Page | Effects |
| --- | --- |
| 1 | Reverb and Delay |
| 2 | Chorus and Phaser |
| 3 | Distortion and Analog Colorizer |
| 4 | Atomizer and Filter Bank |

The **FILTER** tab's filters shape individual voices. The **FX Filter Bank** processes the combined patch signal. Delay feeds Reverb, so you can add a reverb tail to echoes by raising both sends.

On MPC, factory presets and newly imported Virus presets use the expanded effects chain by default. Saved Virion presets keep their effect settings. The FX panels show the controls for the selected algorithm and sync mode. Use a heading switch where available to bypass an effect while keeping its controls available. Where an effect has a **Mix** or **Send** control, raise it to hear the wet effect and lower it to hear more of the dry patch. On desktop, open **Effects** for the detailed **MPC** effect controls; the original **FX** automation parameters remain available.

### Reverb, delay, chorus and phaser

| Effect | Choices and controls |
| --- | --- |
| **Reverb** | **Room Preset** selects **Ambience**, **Small Room**, **Large Room**, or **Hall**. **Mode** selects **Reverb**, **Feedback 1**, or **Feedback 2**. The feedback modes recirculate the wet signal in two ways and reveal **Feedback**. Set **Mix** for the reverb level, **Size** for length and space, **Damping** to tame the bright tail, and **Color** to change its character. **PreDelay** spaces the first reflections away from the dry sound. Turn **Sync** on to set that interval in **Beats** in place of milliseconds. |
| **Classic Delay** | **Pattern** selects **Simple Delay**, **Ping Pong 2:1**, **4:3**, **4:1**, **8:7**, or one of the rhythm patterns. **Sync** switches from **Time** in milliseconds to **Beats**. **Mix** sets the echo level and **Feedback** controls how many repeats ring out. **Mod Rate**, **Mod Depth**, and **Waveform** shape echo pitch motion in Simple Delay and Ping Pong modes. **Bandwidth** and **Color** shape the repeats where the selected algorithm uses them. |
| **Tape Delay** | **Tape Clocked** provides independent **Left Clock** and **Right Clock** divisions. **Tape Free** and **Tape Doppler** have a **Tape Ratio** plus **Sync** and **Time** or **Beats**. Doppler emphasizes pitch motion as delay time changes. The ratio choices are **1/4**, **2/4**, **3/4**, **4/4**, **4/3**, **4/2**, and **4/1**. Clocked left and right choices are **1/32**, **1/16**, and **2/16–8/16**. Tape modes share the delay's **Mix**, **Feedback**, modulation, **Bandwidth** and **Color** controls. |
| **Chorus** | **Algorithm** selects **Classic**, **Vintage**, **Hyper Chorus**, **Air Chorus**, **Vibrato**, or **Rotary Speaker**. Set **Mix**, **Rate**, and **Depth** for the strength, speed, and width of the motion. **Delay** sets the base time for the moving copy, and **Feedback** sends some of that copy back into the effect. **Waveform** sets the modulation shape. **Secondary Mix** applies to a mode's secondary contribution. **Air Chorus** also provides **Balance** and **Crossover**. |
| **Phaser** | Has its own **Mix** even when Chorus is off. Native TI2 Mix uses 0–127; set it to 0 for dry output. Choose **Stages** from 1–6. **Rate** and **Depth** set the sweep, **Frequency** places it, **Feedback** emphasizes the notches, and **Spread** adds stereo variation. The former Virion bypass editor is removed. |

**Delay rhythm patterns** include 1+1, 2+1, 3+1, 4+1, 5+1, 2+3, 2+5, 3+2, 3+3, 3+4, 3+5, 4+3, 4+5, 5+2, 5+3, 5+4, and 5+5. **Chorus and delay modulation waveforms** are Sine, Triangle, Saw, Square, Sample Hold, and Random Glide.

Imported Classic rhythm patterns have a recovered fixed-delay path when **Mod Depth** is zero and tempo is a whole BPM from 63 to 190. Their pattern clock determines repeat spacing; changing free **Time** does not retime them. Live retiming or modulation leaves that fixed path until the effect is reset. Other delay conditions still use the existing approximate processing.

### Distortion, Analog Colorizer, and Atomizer

| Effect | Choices and controls |
| --- | --- |
| **Distortion** | **Algorithm** selects the type of clipping, shaping, reduction, or overdrive. **Drive** pushes the input harder, while **Mix** blends the result with the unprocessed signal. Depending on the algorithm, **High Cut**, **Treble**, **Tone** and **Quality** edit its original controls. These editors use TI2 coordinates 0–127. This effect acts on the complete patch. Use **FILTER → Saturation** to color each voice within its filter routing. |
| **Analog Colorizer** | Choose **Analog Boost**, **Vintage 1–3**, **Pad Opener**, **Lead Enhancer**, **Bass Enhancer**, **Stereo Widener**, or **Speaker Cabinet**. **Amount** and **Tune** appear for **Analog Boost**, **Stereo Widener**, and **Speaker Cabinet** and use TI2 coordinates 0–127. Their meaning depends on the selected original processor. Select **Analog Boost** with **Amount 0** for neutral processing. The former Virion bypass editor is removed. |
| **Atomizer** | The expanded internal effect slices and repeats Virion's own audio. Select **On** or **2–16** for different subdivision sizes. **Beats** sets the loop interval, **Mix** sets the effect level, **Reverse** plays it backward, and **Freeze** keeps the existing slice. **Transpose** shifts it in semitones and **Gate** controls how much of each slice is audible. Let it capture sound before freezing. The Virus TI2's external-input Atomizer workflow requires a separate audio input and is unavailable in Virion. |

**Distortion algorithms** are Light, Soft, Medium, Hard, Digital, Wave Shaper, Rectifier, Bit Reducer Old, Rate Reducer Old, Low Pass, High Pass, Wide, Soft Bounce, Hard Bounce, Sine Fold, Triangle Fold, Sawtooth Fold, Rate Reducer, Bit Reducer, Mint Overdrive, Curry Overdrive, Saffron Overdrive, Onion Overdrive, Pepper Overdrive, and Chili Overdrive.

### EQ

Open **EQ** to see the combined response and a dot for each band. Tap **Low**, **Mid**, or **High** to select a dot. Drag it left or right to set frequency and up or down to set gain. Use **Mid Q** to narrow or widen the bell.

Native TI2 controls use 0–127, with neutral gain at 64. Set all three gains to 64 for a flat EQ. The former Virion master and band switches are removed; their saved flags cannot block native knob edits or bypass native EQ. Native EQ requires the matching Content resource. Remap older bypass automation to native gain controls, and remap automation written in dB, Hz, or Q.

### FX Filter Bank

Use **Filter Bank On** to bypass or enable the selected algorithm. Every mode offers **Mix**. The remaining controls follow the type you choose.

| Type | Additional controls |
| --- | --- |
| **Ring Modulator** | **Filter Bank Frequency** sets the internal carrier pitch. **Stereo Phase** offsets the carrier between left and right. This mode adds sidebands to the source. |
| **Frequency Shifter** | **Shift** offsets partials upward or downward by a fixed number of Hz. **Stereo Phase** changes the stereo relationship. **Shape L/R** blend the sidebands in the TI carrier model. |
| **Vowel Filter** | **Vowel Morph** moves between vowel-like resonances. **Res** changes how sharply they stand out. **Stereo Phase** changes the stereo relationship of the morph. |
| **Comb Filter** | **Comb Note** tunes the spacing of its regularly repeated peaks. **Res** changes their emphasis. |
| **1 Pole XFade**, **2 Pole XFade**, **4 Pole XFade**, **6 Pole XFade** | **Frequency** and **Res** set the filter response. **Shape L** and **Shape R** morph the response separately in each stereo channel. The selected pole count changes the filter slope. |
| **LP VariSlope**, **HP VariSlope**, **BP VariSlope** | Choose low-pass, high-pass, or band-pass. **Frequency** and **Res** set the response. **Slope** changes how sharply it falls away. **Shape L** adjusts bandwidth for the TI band-pass response. |

Imported TI **BP VariSlope** runs as an insert in both the ordinary and Expanded
FX paths: its stored **Mix** value does not bypass it. Use the Filter Bank enable
control to disable the insert. Its current native response is an approximation;
some presets still differ in level and tone from the TI2.

## Soft Knobs and patch settings

On MPC, open **SETTINGS → Patch Settings** to assign the three **Soft Knobs**. Tap the destination field under a knob to open the list at its current assignment. Turn the wheel to move the highlight and scroll, or use the scrollbar or **Search**. Tap a row to highlight it, then confirm with a double-tap, **Select**, a wheel press, or the MPC XL center navigation button. Tap **×** to close the list without applying the highlighted destination.

Tap the name above the knob to open the keyboard with its current name filled in. Edit it and tap **Save**, or use **Clear** and **Save** to return to the automatic name. Set the destination to **Off** to leave that knob unused. A controller assignment such as **Mod Wheel** needs a corresponding modulation route to change the sound. Some destinations are available only for certain oscillator types or active effects. [Full Soft Knob destination menu](#matrix-and-soft-knob-menu-options)

| Control | What it does |
| --- | --- |
| **Patch Gain** | Sets the saved level of the current patch. Use it to balance one sound against another. |
| **Pan** | Sets the saved stereo position of the patch. Turn it left or right from the centered value of 0. |
| **Glide** | Sets the portamento time. **Off** gives immediate pitch changes. Higher settings give a longer transition. The selected **Key Mode / Legato** determines when glide applies. |
| **Bend Up** and **Bend Down** | Set the signed semitone offset reached at either end of a MIDI pitch wheel's travel, from −64 to +63 semitones. For a two-semitone wheel in both directions, set **+2** and **−2**. |
| **Bender Scale** | **Linear** distributes the pitch range evenly across the wheel. **Exponential** gives finer control near the middle and more change toward the ends. |
| **Category 1 / Category 2** | Shows the category tags stored in the current preset. |

### Key mode and glide

In a Mono mode, the most recently held note takes priority. Release it to return to an earlier note you are still holding. **Glide** must be on for the glide differences below to apply.

| Mode | Playing behavior |
| --- | --- |
| **Poly** | Play more than one note at a time. |
| **Mono 1** | Retriggers the envelopes on each note. Glide can also apply between separated notes. |
| **Mono 2** | Retriggers the envelopes on each note. Glide applies only when notes overlap. |
| **Mono 3 (Legato)** | Keeps envelopes running on overlapping notes. Glide can also apply between separated notes. |
| **Mono 4 (Legato)** | Keeps envelopes running on overlapping notes. Glide applies only when notes overlap. |
| **Hold** | Sustains notes after you release the keys. A new phrase replaces the previously held group. This setting sustains the synth. **Arp Hold** latches the arpeggiator pattern. |

## MPC engine and performance settings

Open **Global Settings**, the second page under **SETTINGS**, to see the active engine configuration and voice use. A setting of **Unison 1** uses one synthesis voice per note. Higher Unison settings use more voices per note.

| Control | What it does |
| --- | --- |
| **Engine Thread** | Enables worker rendering when the host next starts plugin audio. Turn it off to render in the host callback using one bank. |
| **Engine Workers** | Requests 1–4 parallel voice banks. Each active bank has a ceiling of 16 synthesis voices. Four active banks can provide 64 voices, which can hold up to 16 notes at Unison 4 before other limits or release tails. The engine can use fewer banks for a patch that requires one shared voice history. Mono, Hold, glide modulated by a route, and glide used with an active arp are examples. |
| **Voice Budget** | Lets the engine reduce the note limit for heavier patches. Toggle this setting, then allow the host to restart plugin audio. Use the readouts to see the current limit. With the budget off, the voice ceiling and Unison cost still apply. |

| Readout | How to read it |
| --- | --- |
| **Patch Complexity (Est.)** | A relative estimate of how much note capacity a patch uses. Unison, the oscillator and filter setup, and amp release contribute. The bar rises as the percentage of **reference capacity** falls. Use it to compare patches. |
| **Usable notes** | The number of notes the current patch can admit across its active banks, followed by the available synthesis voices. An arrow can show a pending change. |
| **Voice limit** | The active synthesis voice ceiling. A parenthetical **selected** value shows the higher ceiling you requested if fewer banks are active. |
| **Active notes / voices** | The notes and synthesis voices sounding or fading at the moment. With Unison, the voice count can exceed the note count. |
| **Global FX** | Counts the remaining legacy effect On flags, native EQ with nonneutral base gains, native Phaser with nonzero Mix and native Character with a nonneutral selection/Amount. It describes base controls, excluding modulation and running tails. Global effects share the summed patch signal. |
| **Audio Engine** | **Underrun** means worker audio was missing, **Late** means a callback exceeded its deadline, and **Both** means the engine flagged both. The missed count persists after the light clears and resets when a new instance opens. |
| **Voice Steal** | **Note stolen** means a held or sustained note was replaced. **Release tail reused** means a fading note was shortened to make room. |

If notes disappear early, check **Active notes / voices** and **Voice Steal**. Try reducing **Unison** or shortening the **Amp Env Release**. If audio drops out and the missed callback count increases, try fewer simultaneous notes, less Unison, or a larger host audio buffer if your setup provides one.

## Desktop VST3 parameter reference

The original desktop parameters below retain their published names and automation IDs. The **Preset** list also appears in the DAW’s program selector when the host exposes it.

The desktop also exposes **436 MPC sound controls**, generated from the same maintained patch bindings as Standalone. Look for the **MPC** prefix in the DAW’s generic editor, or use the corresponding Virion editor tab. This includes oscillator 3, native source controls, sustain slopes, both modulation envelopes, LFO 3, all six TI matrix slots and their three destinations, all 32 user arpeggiator steps, and the detailed controls for each effect type. Patch state preserves all 1,070 maintained patch bindings plus contextual oscillator and LFO selectors, including hidden original parameter data. Controls that need TI2 resources retain the same resource requirements as MPC. The desktop editor has its own layout; MPC Screen Q-Links and device status indicators belong to the MPC host.

### Levels, key mode, and oscillators

| DAW parameter | Values | What it controls |
| --- | --- | --- |
| **Preset** | Available native and loaded EDM presets | Loads a complete sound. |
| **Patch Volume** | 0–100% | Saved patch gain. |
| **Panorama** | −100 to +100% | Stereo position, with 0 at center. |
| **Key Mode** | Poly, Mono 1–4, Hold | How notes trigger and retrigger. See [Key mode and glide](#key-mode-and-glide). |
| **Portamento** | 0–127 | Pitch glide amount. |
| **Osc 1 Waveform**, **Osc 2 Waveform** | Sine, Saw, Pulse, Triangle, Wavetable, Classic, HyperSaw | Sound source for each oscillator. |
| **Osc 1/2 Balance** | 0–100% | Blends from oscillator 1 to oscillator 2. |
| **Osc 1 Classic Shape**, **Osc 2 Classic Shape** | 0–100% | Moves through the Classic wave blend. |
| **Osc 1 Tuning**, **Osc 2 Tuning** | −96 to +96 semitones | Coarse pitch for each oscillator. |
| **Osc 2 Fine** | −100 to +100 cents | Fine detune for oscillator 2. |
| **Osc 1 Pulse Width**, **Osc 2 Pulse Width** | 0–100% | Duty cycle for a pulse source. |
| **Osc 1 Wavetable**, **Osc 2 Wavetable** | 0–99 | Table number. Table data must be present. |
| **Osc 1 Wavetable Position**, **Osc 2 Wavetable Position** | 0–100% | Position within the selected table. |
| **Osc 1 Spectral Wave**, **Osc 2 Spectral Wave** | 0–63 | Classic wave index. |
| **Osc Sync** | Off, On | Restarts oscillator 2 from oscillator 1’s cycle in supported source modes. |
| **Osc Sub Level**, **Osc Noise Level** | 0–100% | Adds the sub oscillator or noise. |
| **Osc Sub Waveform** | Sine, Square, Triangle | Waveform of the sub oscillator. |
| **Unison Voices** | 1–8 | Copies stacked per note. |
| **Unison Detune** | 0–100 cents | Pitch separation between stacked voices. |
| **Unison Stereo Spread** | 0–100% | Stereo separation between stacked voices. |

### Filters, envelopes, and LFOs

| DAW parameter | Values | What it controls |
| --- | --- | --- |
| **Filter 1 Mode**, **Filter 2 Mode** | Low Pass 12, Low Pass 24, High Pass 12, High Pass 24, Band Pass, Band Stop, Bypass. Filter 1 also offers Analog 1 Pole through Analog 4 Pole. | Filter shape and slope for native presets. Imported TI presets derive the classic filter slope from Filter Routing. Explicit slopes previously set on MPC are preserved when loading a Virion preset. |
| **Filter 1 Cutoff**, **Filter 2 Cutoff** | 20–20,480 Hz | Cutoff frequency. With Cutoff Link on, use the linked offset to set Filter 2 relative to Filter 1. |
| **Filter 1 Res**, **Filter 2 Res** | 0.5–10 Q | Emphasis around the cutoff. |
| **Filter Routing** | Serial 4, Parallel, Serial 6, Split | How the two filters are fed and combined. |
| **Filter Balance** | −64 to +63 on MPC, 0–100% on desktop | Relative contribution of the two paths. The result depends on routing. On MPC, 0 is the center. |
| **Filter Cutoff Link** | Off, On | Links Filter 2 cutoff to Filter 1. |
| **Filter 2 Linked Offset** | −64 to +63 semitones | Relative Filter 2 cutoff when linked. |
| **Filter Shared Envelope Amount** | −8 to +8 octaves | Shared signed cutoff movement from the filter envelope. |
| **Filter 1 Envelope Amount**, **Filter 2 Envelope Amount** | 0–8 octaves | Per-filter envelope depth. |
| **Env Amp Attack**, **Env Amp Decay**, **Env Amp Release** | 0–30 s | Time stages of the volume envelope. |
| **Env Amp Sustain** | 0–100% | Volume envelope level while a note is held after decay. |
| **Env Filter Attack**, **Env Filter Decay**, **Env Filter Release** | 0–30 s | Time stages of the filter envelope. |
| **Env Filter Sustain** | 0–100% | Filter envelope level while a note is held after decay. |
| **LFO 1 Waveform**, **LFO 2 Waveform** | Sine, Triangle, Saw, Square, Sample & Hold, Sample & Glide | Modulation shape. |
| **LFO 1 Rate**, **LFO 2 Rate** | 0.01–40 Hz | Repetition rate when running freely. |
| **LFO 1 Sync**, **LFO 2 Sync** | Off, On | Locks the LFO period to DAW tempo. |
| **LFO 1 Clock Period**, **LFO 2 Clock Period** | 1/16–64 beats | Cycle length when synced. |

### Arpeggiator and effects

| DAW parameter | Values | What it controls |
| --- | --- | --- |
| **Arp Mode** | Off, Up, Down, Up & Down, As Played, Random, Chord, Matrix | Playback order or arpeggiator mode. |
| **Arp Clock** | Default and the [clock divisions](#clock-divisions) | Step duration in host time. |
| **Arp Octaves** | 1–4 | Pitch range through which the pattern repeats. |
| **Arp Hold** | Off, On | Continues the pattern after you release the keys. |
| **Arp Pattern** | 0–63 | User pattern at 0 or a factory pattern. |
| **FX Distortion Mix**, **FX Distortion Drive** | 0–127 | Original TI2 Mix and Drive coordinates. |
| **FX Chorus or Rotary Mix** | 0–100% | Wet level for the patch’s Chorus or Rotary algorithm. |
| **FX Chorus Rate**, **FX Chorus Depth** | 0.01–10 Hz, 0–8 ms | Speed and depth of chorus movement. |
| **FX Phaser Mix** | 0–127 | Wet phaser level. |
| **FX Delay Send**, **FX Delay Time**, **FX Delay Feedback** | 0–100%, 0.001–2 s, 0–95% | Delay level, repeat spacing, and regeneration. |
| **FX Delay Sync**, **FX Delay Clock Period** | Off or On, 1/32–16 beats | Locks the delay to host tempo and sets its synced period. |
| **FX Reverb Send**, **FX Reverb Size**, **FX Reverb Damping** | 0–100%, 0–100%, 0–95% | Reverb level, room scale, and how quickly highs fade. |
| **FX EQ Low Gain**, **FX EQ Mid Gain**, **FX EQ High Gain** | 0–127 | Original TI2 gain controls; 64 is neutral. |
| **FX Distortion Enabled**, **FX Chorus Enabled** | Off, On | Bypasses or activates the legacy effect settings. |
| **FX Delay Enabled**, **FX Reverb Enabled** | Off, On | Bypasses or activates the legacy effect settings. |

## Matrix and Soft Knob menu options

These are the names you can look up in the MPC menus. Some destinations appear only as a Matrix or Soft Knob assignment. Their audible effect depends on the active patch settings and loaded resources. **Off** clears the assignment.

<details>
<summary>TI Matrix sources</summary>

`Off`, `1% constant`, `10% constant`, `Amp Envelope`, `AnaKey1 Fine`, `AnaKey1Coarse`, `AnaKey2 Fine`, `AnaKey2Coarse`, `Arp Input`, `Balance`,
`Breath`, `Chan Pressure`, `Controller 12`, `Controller 13`, `Controller 14`, `Controller 15`, `Controller 16`, `Controller 3`, `Controller 9`, `Data Entry`,
`Envelope 3`, `Envelope 4`, `Expression`, `Filter Envelope`, `Foot Pedal`, `Hold Pedal`, `Key Follow`, `LFO 1 bipolar`, `LFO 1 unipolar`, `LFO 2 bipolar`,
`LFO 2 unipolar`, `LFO 3 bipolar`, `LFO 3 unipolar`, `Mod Wheel`, `Pitch Bend`, `Portamento Sw`, `Random`, `Sost Pedal`, `Velocity Off`, `Velocity On`

</details>

<details>
<summary>TI Matrix destinations</summary>

`Off`, `Amp Env Attack`, `Amp Env Decay`, `Amp Env Release`, `Amp Env Slope`, `Amp Env Sustain`, `Arp Note Length`, `Arp Pattern`, `Arp Swing Factor`, `Chorus Delay`,
`Chorus Feedback`, `Chorus Mix`, `Chorus Mod Depth`, `Chorus Mod Rate`, `Delay Coloration`, `Delay Feedback`, `Delay Mod Depth`, `Delay Mod Rate`, `Delay Send`, `Delay Time`,
`Distortion Intensity`, `Distortion Mix`, `EQ Mid Frequency`, `EQ Mid Gain`, `EQ Mid Q-Factor`, `FiltEnv > Osc 2 Pitch`, `FiltEnv>FM/Sync`, `Filter 1 Cutoff`, `Filter 1 Env Amount`, `Filter 1 Res`,
`Filter 2 Cutoff`, `Filter 2 Env Amount`, `Filter 2 Res`, `Filter Balance`, `Filter Env Attack`, `Filter Env Decay`, `Filter Env Release`, `Filter Env Slope`, `Filter Env Sustain`, `Filterbank Freq`,
`Filterbank Poles`, `Filterbank Res`, `Filterbank Slope`, `LFO 1 Assign Amt`, `LFO 1 Contour`, `LFO 1 Rate`, `LFO 1>Filter Gain`, `LFO 1>Osc 1 Pitch`, `LFO 1>Osc 2 Pitch`, `LFO 1>Pulse Width`,
`LFO 1>Res`, `LFO 2 Assign Amt`, `LFO 2 Contour`, `LFO 2 Rate`, `LFO 2>Cutoff 1`, `LFO 2>Cutoff 2`, `LFO 2>FM Amount`, `LFO 2>Panorama`, `LFO 2>Shape`, `LFO 3 Assign Amt`,
`LFO 3 Rate`, `Noise Color`, `Noise Volume`, `Osc 1 F-Shift`, `Osc 1 F-Spread`, `Osc 1 Interpolation`, `Osc 1 Pitch`, `Osc 1 Pulse Width`, `Osc 1 Shape/Index`, `Osc 1 Wave Select`,
`Osc 1 Wavetable Index`, `Osc 2 Detune`, `Osc 2 F-Shift`, `Osc 2 F-Spread`, `Osc 2 FM Amount`, `Osc 2 Interpolation`, `Osc 2 Pitch`, `Osc 2 Pulse Width`, `Osc 2 Shape/Index`, `Osc 2 Wave Select`,
`Osc 2 Wavetable Index`, `Osc 3 Detune`, `Osc 3 Pitch`, `Osc 3 Volume`, `Osc Balance`, `Osc Initial Phase`, `Osc Volume`, `Pan Spread`, `Panorama`, `Patch Volume`,
`Phaser Feedback`, `Phaser Frequency`, `Phaser Mix`, `Phaser Mod Depth`, `Phaser Mod Rate`, `Phaser Spread`, `Portamento`, `Punch Intensity`, `Reverb Color`, `Reverb Damping`,
`Reverb Feedback`, `Reverb PreDelay`, `Reverb Send`, `Reverb Time`, `Ring Modulator`, `Slot 1 Amount 1`, `Slot 1 Amount 2`, `Slot 1 Amount 3`, `Slot 2 Amount 1`, `Slot 2 Amount 2`,
`Slot 2 Amount 3`, `Slot 3 Amount 1`, `Slot 3 Amount 2`, `Slot 3 Amount 3`, `Slot 4 Amount 1`, `Slot 4 Amount 2`, `Slot 4 Amount 3`, `Slot 5 Amount 1`, `Slot 5 Amount 2`, `Slot 5 Amount 3`,
`Slot 6 Amount 1`, `Slot 6 Amount 2`, `Slot 6 Amount 3`, `Sub Osc Volume`, `Surround Balance`, `Transpose`, `Unison Detune`, `Unison LFO Phase`

</details>

<details>
<summary>Soft Knob destinations</summary>

`Off`, `Aftertouch`, `Analog Boost Int`, `Analog Boost Tune`, `Arp Hold`, `Arp Mode`, `Arp Note Length`, `Arp Octaves`, `Arp Pattern`, `Arp Resolution`,
`Arp Swing`, `Assign 1 Amount 1`, `Assign 2 Amount 1`, `Assign 2 Amount 2`, `Assign 3 Amount 1`, `Assign 3 Amount 2`, `Assign 3 Amount 3`, `Assign 4 Amount 1`, `Assign 5 Amount 1`, `Assign 6 Amount 1`,
`Balance`, `Bend Down`, `Bend Up`, `Breath`, `Channel Volume`, `Chorus Delay`, `Chorus Depth`, `Chorus Feedback`, `Chorus Mix`, `Chorus Rate`,
`ClockTempo`, `Control 03`, `Control 09`, `Control 12`, `Control 13`, `Control 14`, `Control 15`, `Control 16`, `Data Entry`, `Delay Coloration`,
`Delay Depth`, `Delay Feedback`, `Delay Rate`, `DelayTime`, `Distortion Intensity`, `Effect Send (Delay)`, `Effect Send (Revb)`, `EQ Mid Frequency`, `EQ Mid Gain`, `EQ Mid Q-Factor`,
`Expression`, `FiltEnv > FM Amount`, `FiltEnv > Osc 2 Pitch`, `Filter 1 Env Amount`, `Filter 1 Key Follow`, `Filter 1 Res`, `Filter 2 Env Amount`, `Filter 2 Key Follow`, `Filter 2 Res`, `Filter Bank Mix`,
`Filterbank Frequency`, `Foot Pedal`, `InputThru`, `LFO 1 > Assign Amt`, `LFO 1 > Filter Gain`, `LFO 1 > Osc 1`, `LFO 1 > Osc 2`, `LFO 1 > Pulse Width`, `LFO 1 > Res`, `LFO 1 Contour`,
`LFO 2 > Assign Amt`, `LFO 2 > Cutoff 1`, `LFO 2 > Cutoff 2`, `LFO 2 > Fm Amount`, `LFO 2 > Panorama`, `LFO 2 > Shape`, `LFO 2 Contour`, `LFO 3 > Assign Amt`, `LFO 3 Rate`, `Modulation Wheel`,
`Noise Color`, `Noise Volume`, `Osc 1 F-Shift`, `Osc 1 F-Spread`, `Osc 1 Interpolation`, `Osc 1 Key Follow`, `Osc 1 Local Detune`, `Osc 1 Pitch`, `Osc 1 Pulse Width`, `Osc 1 Wave Select`,
`Osc 2 F-Shift`, `Osc 2 F-Spread`, `Osc 2 Interpolation`, `Osc 2 Key Follow`, `Osc 2 Local Detune`, `Osc 2 Pulse Width`, `Osc 2 Wave Select`, `Osc 3 Detune`, `Osc 3 Pitch`, `Osc 3 Volume`,
`Osc Initial Phase`, `Panorama`, `Patch Volume`, `Phaser Depth`, `Phaser Feedback`, `Phaser Frequency`, `Phaser Mix`, `Phaser Rate`, `Phaser Spread`, `Portamento`,
`Punch Intensity`, `Reverb Coloration`, `Reverb Damping`, `Reverb Decay`, `Reverb Feedback`, `Ring Modulator`, `Surround Balance`, `Transpose`, `Unison Detune`, `Unison LFO Phase`,
`Unison Spread`, `Velo > Filt 1 Env Amt`, `Velo > Filt 2 Env Amt`, `Velo > FM Amount`, `Velo > Panorama`, `Velo > Res 1`, `Velo > Res 2`, `Velo > Volume`

</details>

## Resources and troubleshooting

### Keep the content with the sound

The plugin uses optional TI2 data files for sounds that depend on original wave shapes, filter and envelope responses, factory arp patterns, or effect profiles. Use the matching set supplied for your Virion build. On MPC the files go in **Content** inside the Virion plugin folder. On desktop they go in the bundle's **Content** or the configured desktop content folder.

| Resource file | What uses it |
| --- | --- |
| `ti2-oscillators.tables` and `ti2-waves.t2w` | TI2 oscillator and waveform data. Keep the pair together. |
| `ti-wavetables.vwt` | Sampled wavetables. |
| `classic-waveforms.vcw` | Classic spectral waves. |
| `ti2-envelope.tables` | TI2 amp and filter envelope responses. |
| `ti2-filter.tables` | TI2 filter responses and saturation curves. |
| `ti2-arpeggiator.patterns` | Factory arp steps. |
| `ti2-effect-presets.tables` | TI2 effect profiles and room data. |
| `ti2-analog-boost.bin`, `ti2-phaser.bin` | Analog Boost and wet Phaser data for patches that use them. |
| `ti2-equalizer.bin` | Native EQ data for authored nonneutral gains or gain modulation. |

A saved project or preset carries patch settings. Keep the needed Content files with the destination installation when you move the sound. After restoring missing content, reopen the Virion instance on MPC or relaunch the DAW on desktop. [MPC resource guide](../mpc/Virion/README.md#optional-local-resources) · [Desktop content guide](../desktop/README.md#optional-ti2-resources-and-edm-presets)

### Find the cause of a playback or editing problem

| Symptom | What to check |
| --- | --- |
| Virion is missing | Rescan plugins in the DAW. On MPC, check the OS preferences and the `VST2 Plugins` folder. |
| Every preset is silent | Play a known sound on an instrument track. On desktop, start with **Init**. Check that MIDI reaches the track and that the track and output are audible. |
| One import is silent or sounds different | Check the matching TI2 resources and verify that the source is a supported Single patch. External-audio and Vocoder patches are skipped. Some settings can sound different in Virion. |
| A personal MPC bank is missing | Check the mounted drive’s `Virion/Patches/` path, reopen the instance, select **User**, and clear the search field. A corrupt Single can prevent the bank from loading. |
| A wavetable plot shows one wave | Some tables have a single frame. A multi-frame table displays several slices, and **Position** moves the highlighted slice. |
| A MAIN Q-Link has the wrong name | Select Screen Q-Link mode and the correct bank. For a project with saved custom mappings, inspect the track’s MPC Q-Link assignments. |
| Notes fade abruptly or new notes disappear | Check **Usable notes** and **Voice Steal** on MPC. Reduce Unison or shorten long amp release tails if you need more simultaneous notes. |
| The MPC audio cuts out | Check the **Audio Engine** light and missed count in **Global Settings**. A larger buffer where available, fewer held notes, or lower Unison can reduce the load. |
| A control is missing on desktop | Open its Virion tab and scroll, or find its **MPC** name in the DAW’s generic editor. Check [desktop controls](#desktop-vst3-parameter-reference). |
