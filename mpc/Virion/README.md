# FreqHeads Virion — experimental MPC instrument

A real VST2 instrument and native MPC touchscreen skin for MPC OS 3.11 / Open MPC.
This build wraps the current native Virion engine. It is **not a complete Virus TI
implementation**. Native oscillator controls and live oscillator and filter
traces were checked on an MPC XL during the repair. Full hardware acceptance
of the latest build, including the filter frame update, is pending.

## Install

Unzip `virion-0.1.23-mpc.zip`. Copy the complete **FreqHeads - VST - Virion** folder
into **VST2 Plugins** at the root of an MPC drive, USB drive or SD card. Keep its
folder name and contents intact. It includes both ARM32 and ARM64 binaries;
the MPC XL uses the ARM64 binary.

Requires **MPC OS 3.10.1 or later**. On OS 3.11, enable **Preferences → Enhancements
(Beta) → Enable Enhancements** and **External Plugin Support**. Select Virion as an
instrument under External Plugins, then play it from pads, keys or a sequencer.
This instrument does **not** run on the MPC Sample.

No root access, firmware patch, SSH installation or system-file modification is
required. To remove it, remove its plugin folder while it is not loaded.

### 0.1.23 synthesis voice budget

Voice Budget defaults to On. With 1, 2, or 4 active engine workers the budget
caps synthesis voices at 16, 32, or 64. Raising Unison on held notes retires
excess notes with the existing voice-steal fade.

### 0.1.21 OSC3 pulse-width correction

Imported TI OSC3 Pulse uses OSC2's pulse-width and matrix-width controls. This
routing also remains active when a Classic width edit promotes the pulse to
Classic, including the shared knob, saved edits and waveform preview. Native
patches without both TI width/mixer flags retain their previous width routing.
The patch-volume law and unfinished Slave/source-gain experiments are unchanged.

### 0.1.20 note capacity candidate

OSC and FILTER have separate generated sections; SETTINGS is last. Settings
shows inverse-capacity complexity, estimated reference capacity, note budget
and global effect count. The default engine supports 16 polyphonic notes, with
up to eight Unison synthesis voices per note. See the [capacity policy](../../docs/research/patch-capacity.md)
for the documented factors and the limits of this estimate. The two ARP banks
share the ENV/LFO/MATRIX group so SETTINGS fits the sixth physical function key.
The current layout and progressive OSC revisit symptom need hardware acceptance.

Enabled nonflat static EQ now runs without requiring a modulation assignment.
Exact CPU candidates reuse pitch/cutoff ratios, pair eligible recovered stereo
filters and cache bounded integer-clock SRC phase rows. CPU measurement of this
combined candidate is mixed: the authored native recipes show a small median
reduction, while the selected SDK recipes are slightly slower overall. See the
[CPU study and raw pairs](../../docs/research/cpu-shared-work-100.md). These
results do not establish a broad speedup or MPC hardware improvement.

### 0.1.19 settings and envelopes

OSC includes the oscillator and filter pages. SETTINGS holds Key Mode, Glide,
Patch Gain, Master Volume, Engine Thread and Voice Budget. The AMP and filter
envelopes use the recovered TI2 models with the envelope tables installed. AMP
Velocity and Sustain Slope sit beside the AMP ADSR knobs on ENV.

### 0.1.18 shared Main and detail visualizations

Main and the oscillator, filter and envelope editors reuse native
drawing definitions and the same underlying display parameters. Reusable
four-point curves keep their original clipping and handle margins at each
panel size. The two envelope styles share their definitions across all six
placements, with separate parameter bindings for each envelope.

Filter response models and frequency samples are cached by their actual
inputs. Detail reuses frequencies already calculated for the fast preview;
page changes and unrelated edits keep valid cached samples. This changes
display work only: no synthesis parameters or audio DSP algorithms changed.
The MPC still paints each visible widget; shared definitions do not imply
one shared framebuffer or fewer native widget instances. Hardware rendering
acceptance is separate from the local binding, geometry and host checks.

### 0.1.17 native paths and filter display

A local build with `--dense-wavetable-paths` renders 100 wavetable reference
slices per view with one native Path per surface. The live Position trace
continues to use the oscillator's current shape. The HyperSaw preview renders
a short reference from its current Density, Spread and Sync controls. The builder derives the
reference geometry from the local wavetable resources and stages it in the
package only. A regular build uses the 17-slice native skin.

The filter display uses the same frequency points as before. It evaluates
only the preview points during movement and calculates the full response when
the controls settle.

### 0.1.16 wavetable display and picker

This release introduced 17 reference slices and a live Position highlight on
OSC Mix and the individual oscillator pages. The depth guides and projected
slice widths give the stack its perspective. WT 00 has one sine frame, so
Position has no audible effect in that table. The wavetable popup keeps all
100 choices.

### 0.1.15 wavetable overview and Unison

This release added a perspective wavetable to the OSC Mix overview for every
table-based oscillator. The Unison renderer reuses unchanged wavetable lookup
controls, HyperSaw block coefficients, and detune factors across lanes or
notes where their inputs match. Classic shapes evaluate the waves needed for
the mix.
The engine also skips redundant filter and control calculations and advances
the phase of a muted sub oscillator without evaluating its waveform.

### Native tabs and wavetable displays

Use the MPC tabs to select an editing view. The host creates each view on
demand. Oscillator, filter and LFO plots appear automatically and follow
parameter edits. The display worker publishes changes through bounded host callbacks.
The filter prepares a complete preview in a hidden layer before showing it,
then restores the detailed curve when edits settle.

Selecting a preset inside Virion applies its complete sound state and updates
the preset label and visible controls. Virion asks the MPC to refresh its own
preset header after the selection settles. The MPC manages the refresh for
selections made in its preset browser. The oscillator, filter and LFO plots update
automatically after a brief pause in preset browsing.

The plugin imports the built-in SysEx banks when an instance opens. It retains
compact preset overrides against a shared set of defaults. Preset changes
reuse those values and restore defaults for parameters the new preset omits.

The default MPC package exposes all 256 factory sounds as built-in VST programs.
On the MPC XL running MPC OS 3.11.0.12, selecting a factory preset in Virion's
picker updates the name in the MPC's top preset selector. Virion saves full
editable project state and lists user presets in its own browser.

The optional file-based catalogue puts 256 portable factory presets under the
installed plugin's `Presets/` folder. Each file contains a 28-byte state chunk
that refers to its original bank slot. Keep the two factory banks in their
original order when maintaining these files. Both VST program name queries return
the active factory preset's XPL title. To stage a separate file-based build:

```sh
python3 scripts/package_mpc_factory_xpl.py \
  --copy-plugin 'mpc/Virion/build/FreqHeads - VST - Virion' \
  --stage-plugin 'build/factory-xpl-candidate/FreqHeads - VST - Virion'
```

On the MPC XL, the file-based menu keeps showing the last XPL selected in the
host when a different preset is loaded from Virion's picker. Use the default
built-in catalogue for synchronized preset names. [MPC SDK portable preset format](https://github.com/inmusic-software/mpc-plugin-builder-sdk/blob/v1.2/docs/presets.md)

The MPC XL exposes parameter handles 0–4095 to the skin. Native pages use
aliases in retired graph slots for controls above that range. Presets and
saved projects continue to use the original parameter IDs.

Standalone MPC builds publish the handles used by reachable skin controls,
plots, and Q-Links, plus the existing sound automation parameters. Unused
indices below the last automation slot stay blank so older MPC automation
keeps its numeric mapping. The SDK requires a contiguous index space.
Desktop builds retain the full list. To build the standalone package with
the original numeric interface, pass `--full-host-parameters` to `scripts/build_mpc.py`.

The **MATRIX** page shows all six slots in a single matrix. Each row has one
source and three destination and depth pairs. **TI** shows the original TI
mapping. **Native** shows grouped routes saved by Virion. The same Q-Links
edit the source and depths in the selected view.

The standalone skin shares one option picker on each tab. Tap a selector
to open it, turn the data wheel to browse, then press the wheel or tap an
option to apply it. Use **Previous** and **Next** to browse by page or the
**×** to close the picker.

Under **SETTINGS**, **Patch Gain** recalls the preset's linear gain coefficient. Its percentage is coefficient ×100, not the source TI raw Patch Volume divided by127 (BodyROX raw100 loads about13.207% gain). **Master Volume** trims the final
plugin output from mute to +12 dB, starts at 0 dB, and saves with the MPC
project. Loading a preset keeps the current Master setting.

The three Soft Knobs on Main follow the loaded TI preset's assignments.
Tap a knob's caption to choose a TI2 label. Choose **Auto (assignment)** to
show the target or effect type. An explicitly saved **Mix** label is retained.
Label selections use the original preset fields and save with the preset or
project. Direct assignments edit the same sound settings as the dedicated
controls, and controller assignments drive the preset's modulation routes.

The ARP key cycles between steps 1–16 and 17–32. Screen Q-Links 1–16 edit
steps 1–16 on the first page and steps 17–32 on the second. Tap a numbered
step to toggle it, or drag
its pad horizontally for length and vertically for velocity. The settings
above the steps are touch controls. Each step retains its own automation.
The lowest Q-Link detent reads **OFF** and stores velocity 0 with the step
disabled. The next detent reads **0** and enables the step at zero velocity.

The earlier 0.1.12 single-root **PAGES** candidate (`6279399`) locked an MPC XL
during loading and required a hard reboot. The failing thread and cause were
never established. The single-root build remains available for isolated
research. The standard build uses separate host-managed tabs.

Oscillator, filter and LFO displays use the MPC's native envelope geometry
renderer with scalar point handles. The dense wavetable option uses native
Path widgets for the background slices and the same scalar point handles
for the highlighted position.
MAIN and OSC share a four-period preview for Classic and Hypersaw. Table-based
sources draw two periods per slice in a perspective stack, with the current
Position highlighted in red. Semitone and Detune change audio pitch
while the displayed waveform keeps its fixed view. An oscillator without a
chosen table starts on a multi-frame table when you explicitly switch it to
Wavetable. If you choose a one-frame table, the graph shows one slice.

Knobs, bars, panel backgrounds and captions use native MPC components. Tap an
option to apply it and close the panel. Menus with a wheel cursor support
browsing across pages and pressing the wheel to apply. Oscillator Type,
Wavetable and FM Mode selectors use direct touch selection, with page buttons
on longer lists. The larger × cancels. Change-only UI notifications prevent
repeated cursor/page updates when a host echoes parameter messages.

The native skin references about 2.1 MB of decoded PNG artwork, below the build's
10,000,000-byte limit. Native geometry objects, child widgets and total host
RAM are separate from this asset budget. All older parameter identities and
ranges, 455 native fields and 400 editable native bindings are preserved.
Active sound-control edits reach the next audio block; normal smoothing remains.

Versions 0.1.10 and 0.1.11 passed local checks but failed actual MPC UI
acceptance. Version 0.1.10 also had a reported playback crash without a captured
backtrace. No specific crash cause has been established. Do not treat those
versions, or the complete new candidate, as hardware-qualified.

### 0.1.9 skin fix

Adds the required transparent colour field to 35 oscillator image definitions.
Omitting that field can make the MPC reject the entire skin and show a blank
plugin window. A regression checks every generated Image's required fields and
their native parser order. Artwork, parameter identities and audio processing
are unchanged. This release also includes the 0.1.8 startup fix below.

### 0.1.8 startup fix

Reset now clears one voice at a time. The ARM64 reset stack frame drops from
467,984 to 29,600 bytes, addressing a stack-overflow risk on the MPC's 512 KiB
audio workers. The 0.1.7 device journal recorded a crash on AudioWorker2 at
initialization; no crash backtrace was retained. Full-polyphony reset/replay and
allocation checks pass, and the desktop host's audio render is byte-identical to
0.1.7. Parameters, presets, resources, skin and audio algorithms are unchanged.

## Touchscreen pages

All actual content is laid out at **1280 × 628**, within the MPC's 1280 × 800 screen.
MPC owns the header and function-key area. The preview gallery's host framing is
illustrative; only the plugin content is generated by this skin.

Open **OSC** to edit OSC 1, OSC 2 and OSC 3 in three bordered sections. Each
section shows a 204-pixel-tall waveform above two rows of controls for its
selected type. The mixer occupies its own row across the bottom of the same page.
**MAIN** shows read-only oscillator summaries, the filter responses and
controls, the amp and filter envelope previews, and the three Soft Knobs. The
single-root research layout retains its OSC Mix and individual oscillator pages.

**Engine Thread** and **Voice Budget** under **SETTINGS** start On. **Engine
Workers** starts at 1. Changes to these settings take effect when the host
next restarts plugin audio. Compatible NEON batching and
the shared unison filter run automatically.

Two lights in the **SETTINGS** header show recent playback events. **Audio
Engine** turns red when the engine worker misses a block deadline and Virion
fills the missing frames with silence. **Voice Steal** turns red when a new
note replaces an active or releasing note at the polyphony limit. Each light
returns to green about three quarters of a second after its last event.

- **Engine Thread** moves synthesis to a dedicated worker. With configured
  blocks of 128 frames or less, the host reports a two-block engine delay.
  A 32-frame host block starts three blocks behind (96 frames, or 2.18 ms at
  44.1 kHz). If the worker falls behind, the callback can wait for up to two
  block periods. It fills any
  remaining gap with silence and can play recovered samples later, up to
  256 frames of engine delay. Stale samples can be discarded while queued MIDI
  and voice state still advance. With one worker and 32-frame blocks, the
  callback can render one due block if the worker is idle. This fallback applies
  to unison-off sine patches with both filters bypassed. The host reports the
  startup delay separately. Larger block sizes use the fixed-delay path, with an
  engine delay of 256 samples or one configured block if longer. Sample-rate
  conversion adds its own delay when active.
- **Engine Workers** selects 1, 2, or 4 workers for this plugin instance. Each
  active bank adds 16 synthesis voices to the default budget, for a total of
  16, 32, or 64 voices. An Unison 8 note uses eight voices, so those budgets
  allow up to 2, 4, or 8 notes before other patch penalties.
  The workers share the stereo effects bus and the same reported latency.
  Mono, Hold, arpeggiated, gliding, and voice-modulated global effects use
  one bank so they keep a shared note history. Switching into or out of this
  mode releases the currently held notes. The project stores the selection.
- **NEON Voice Batching** batches compatible polyphonic filter calculations
  on ARM64. The scalar path handles incompatible filters and other platforms.
  It can run with either engine-thread setting.
- **Shared Unison Filter** mixes panned unison lanes before filtering. Each
  note uses one filter chain per stereo channel. Detuning and stereo spread
  remain available, and the setting adds no latency. The Analog ladder processes
  the combined signal, which changes how it responds to drive. Shared mode
  pairs compatible recovered stereo histories with NEON on ARM64; Analog and
  unsupported paths remain scalar. Unison 1 uses the usual single-lane path.
- **Voice Budget** uses the documented Access resource penalties to estimate
  remaining note capacity: Unison divides by its count, Analog filtering and
  Wavetable PWM/Complex Grain or Formant each halve it, and OSC3 reduces it
  by a quarter. Virion multiplies these factors once per patch, then rounds
  down once; this combination is an approximation, not TI2's unpublished
  allocator. It limits admission per voice bank. Each bank can host up to
  16 notes with up to eight Unison synthesis voices per note. Once all banks
  reach their budget, a new note uses the selected bank’s voice-stealing order.
  A live Unison increase immediately retires excess notes to keep each bank
  within 16 synthesis voices. Retired voices fade from their last sample.
  Other patch edits can lower the estimate while held notes finish within the
  hard voice cap. Voice Budget also spreads periodic control updates across
  notes after their initial update.
  Settings shows reciprocal complexity (Unison 3 is ×3), unrounded reference
  capacity, the effective note budget and a separate global FX count. These
  estimates do not measure available CPU or guarantee a buffer deadline.

See the [unison and voice budget benchmark](../../docs/research/virion-unison-budget-benchmark.md) for measured CPU time and silent callback counts.

The oscillator Type menu contains **Classic**, **Hypersaw**, **Wavetable**,
**Wavetable PWM**, **Simple Grain Table**, **Complex Grain Table**,
**Simple Formant Table**, and **Complex Formant Table**. The six table-based
types show a Wavetable dropdown under Type. This selects one of the 100 tables.
MAIN displays the type and table names for all three sources.

Classic provides Shape and Wave Type / Pulse Width, with Key Follow on OSC1/2.
Semitone and applicable Detune controls sit in the lower row of each source
section. **OSC COMMON** is the second OSC step for shared controls.
Shape morphs continuously from spectral at 0%, through saw at 50%, to pulse at
100%. The adjacent knob blends the 64 spectral waves below 50% Shape, then
adjusts pulse width from 50% to 100%. Its caption changes with its function.
Shape shows a percentage and waveform icons. Native OSC1 and OSC3 share pulse
width. Imported TI OSC3 Pulse and its Classic continuation instead share OSC2's
width, including the corresponding TI matrix destination.

Hypersaw enables Density, Spread and Sync. Wavetable enables Position and
Interpolation. For table-based algorithms, OSC 2 adds FM Amount and places
its Frequency/Phase selector beside Wavetable. Wavetable PWM enables its
native width and table-detune controls. Simple Grain and
Formant types expose Index and Formant. Their Complex variants also expose
Spread and Table Detune. These controls use the existing native DSP fields.
Advanced types require the original local oscillator/wave resources when
explicitly selected. The resource requirement and new type aliases are saved
in plugin state; existing parameter IDs, ranges and imported Patch metadata
are retained. Grain/formant displays show the decoded source table before
phase and window processing. Full TI phase, initialization and sound parity
remain under validation.

The OSC mixer includes Osc 1/2 Bal, Osc 1+2 Vol, Osc 3, Sub, an
icon-only square/triangle sub-wave switch, Noise, and Ring Mod. The switch
is enabled only when OSC1 is Classic and OSC2 is not Hypersaw. Existing Sine
sub-wave states remain stored until edited. Osc 1+2 Vol controls the existing
OSC1/2 gain field. The broader oscillator section gain is available in OSC COMMON.
Mixer levels and tuning have Q-Link assignments. Unison is in the OSC header.
Rotaries and bars use the MPC's native rendering, with native full-resolution
labels and simple panel fills. Buttons share small backgrounds and native
captions; the frontmost button remains the touch target.
All eight source types have a read-only plot above their active knobs.
Table types show a perspective stack spanning the table from first to last,
with the active table position highlighted in red. A one-frame table shows
its single wave.
Filter response plots have a labelled -60 to +42 dB range and a highlighted
unity-gain line. Their static magnitude response
matches the native state-variable filter DSP (including 24 dB cascades), and
includes macro cutoff/resonance offsets before envelopes, key tracking and
modulation. Effective cutoff/Q readouts include the settled clamp and link rules.
For the recovered models, cutoff remains the native control carrier rather
than a measurement of the response's corner frequency; the frequency axis is Hz.
The graphs are read-only; use the knobs and switches to tune the filters.
Linked Filter 2 switches its knob from Cutoff to the legal -64 to +63 semitone
Offset range, so the visible control always affects its settled cutoff.
Existing saved parameter identities and ranges are preserved.
With the local filter resource installed, classic curves evaluate the configured
Q22 cascade coefficients directly. Analog curves show the configured ladder's
nominal small-signal response, including its two substeps and drive coefficients;
they exclude nonlinear distortion, rounding and voice dither. This avoids the
old FFT interpolation and finite-impulse errors around narrow resonance peaks.
Without that resource, generic modes use their verified transfer function and
unavailable analog models are identified. Full TI2 sound parity is not implied.

Filter and LFO displays are larger; all four envelopes retain their ADSR knobs.
Graph changes are published through coalesced, bounded host notifications,
without rebuilding the active page. Connected native geometry groups share endpoints,
and source views share scalar samples. Only changed live curve values are published. Stale frames are rejected after preset/project loads;
display settling uses wall time and does not require audio callbacks.
Envelope graphs retain native draggable handles with a stronger line stroke. LFO displays show a one-second window so rate,
sync and transport-tempo edits affect the trace. Analytic oscillator traces
show four fixed periods. The wavetable plots on MAIN and OSC show two periods
per slice. Arp XY editors use right for longer steps and up
for higher velocity. Popup open/page state uses shared plugin parameter handles
so triggers, option panels and close buttons resolve the same state.
The MPC function keys select the main tabs and their steps. **More / Back**
buttons give access to secondary controls within their parent tab.

The generated function-key order is MAIN, OSC, FILTER, MATRIX, FX, SETTINGS.
SETTINGS uses the sixth function key; the ARP banks share the ENV/LFO/MATRIX
group's last two substeps. This layout still requires MPC hardware acceptance.

| Section | States/pages | Controls |
| --- | --- | --- |
| MAIN | 1 | Three Soft Knobs, oscillator summaries, filter 1/2 plots and controls, amp and filter envelope previews, and the preset browser |
| OSC | 2 | OSC editors and mixer, OSC COMMON |
| FILTER | 2 | FILTER, FILTER COMMON |
| MATRIX | 5 | ENV with four envelopes, LFO with two panels, six-slot MATRIX, and ARP banks 1–16 / 17–32 with individual step controls |
| FX | 3 | Effects 1: Reverb, Delay, Chorus; Effects 2: Distortion & Analog Coloration, Atomizer, EQ; More: filter bank |
| SETTINGS | 1 | Key Mode, Glide, Patch and Master Volume, Engine Thread, Engine Workers, Voice Budget, complexity and reference capacity |

Choose **Effects 1** or **Effects 2** in the MPC's FX tab.
These steps group the editors; they do not change the DSP processing order.
Both pages expose the **Expanded FX** switch. It defaults off so existing patches
retain their legacy effect path. Turn it on to hear the additional algorithms.
Step 1 includes phaser controls in the Chorus panel. Step 2's **More / Back**
view exposes the filter bank, ring modulator, frequency shifter, vowel and comb
controls. Effect-type dropdowns sit beside the panel headings and open the existing
paginated touch option panels. Changing a type immediately replaces the panel's
controls, preserving stored values for the other types. Clocked tape delay shows
left/right clocks; free/Doppler tape shows its ratio; classic delay shows its
mode/pattern. Air Chorus adds balance/crossover. Reverb feedback appears in the
two feedback modes, and sync swaps time/predelay for beat divisions. Off hides
the bypassed effect's controls. Coloration and phaser remain independently
editable when distortion or chorus is off. The filter bank's More view also
adapts to its selected type. EQ has one fixed three-band algorithm.
Continuous parameters have knobs with native ranges and units.

Each effect has its own **On** bypass button. The validated reset, state and
compatibility fixes apply automatically; they preserve preset Type and Mix
settings and do not switch every effect on. Bypassing stops wet processing.
For effects with a Mix control, settled zero Mix also sleeps the wet processor
after any existing smoothing finishes. Bypass discards the tail; switching back
on starts empty. Broader legacy sound-model changes remain separate, default-off
[research models](../../docs/research/ti2-r6-fx-candidate.md).

All 65 appended effect controls are exposed, including seven chorus algorithms,
26 distortion choices, nine coloration types, four delay families with 23
classic delay modes/patterns, four reverb modes and four recovered room presets
(Ambience, Small Room, Large Room, Hall), and Atomizer Off/On/2–16.
These are algorithm/profile selectors, not newly recovered banks of effect-only
patches. No separate factory preset bank has been verified for each effect.
The native extended processors approximate the TI topology; full TI DSP recovery
and sound parity remain unfinished. Phaser stages 1–6 select native allpass
stages. Atomizer processes Virion's synth output; TI external-input/MIDI
performance behavior has not been recovered.

OSC COMMON, FILTER and FILTER COMMON are native steps under OSC. AMP velocity
and sustain slope sit beside the AMP ADSR knobs on ENV.

All 455 native patch fields and eight macros remain available. Predefined choice
lists open explicit option panels with radio buttons and native captions, page buttons for
long lists, and a × close button. These replace the stock MenuOverlay editor, which
showed blank pages on the MPC XL. Touch behavior still needs hardware verification. MAIN's preset grid shows 21 names in three columns, sorted by category/name, with
Previous / Next controls. The original program indices remain stable. Browser
controls, arp step toggles and the extra delay control use touch.

## Presets and user files

Both EDM banks are included: **256 factory presets**. Category filtering uses
the category metadata in each Virus preset. Imported TI sounds are approximate
because the native engine does not implement every original TI algorithm.

The native MPC built-in program dropdown is flat. Names include a category
prefix while preserving their original program indices. For directory browsing,
`scripts/build_mpc.py --package` also creates a separate
`dist/virion-<version>-category-presets.zip` archive with 256 full-state `.xpl`
presets under `Plugin Presets/FreqHeads - VST - Virion/<Category>/`. The XML
targets the ARM64 plugin at the Samsung USB installation path. Regenerate this
archive for a different plugin path. Its states were exported and reloaded by
the native plugin. Loading them through the MPC file browser still needs
hardware confirmation.

Place personal `.virion`, `.syx`, `.sysex`, `.mid` or `.midi` files directly in **Virion/**
at the root of the same drive as the plugin, for example
`Samsung USB/Virion/My Bank.syx`. The plugin creates this fixed directory when
loaded from the standard `VST2 Plugins` folder. Subdirectories are not scanned.
Reopen the plugin instance after adding files, preserving your project first.
Imported presets appear alongside factory programs and under **User Files**.
SysEx and MIDI imports keep their original category tags. A `.virion` file uses
its filename as the preset name and appears under **Uncategorized** as well.
Version 3 `.virion` files store only values that differ from the format's fixed
defaults. Older Virion formats still load. Files over
8 MiB or invalid files are skipped; the library is limited to 8192 programs.

### Performance macros

- **Brightness:** multiplies both cutoff frequencies; 50% is neutral.
- **Resonance:** offsets both filter Q values; 50% is neutral.
- **Movement:** changes both LFO speeds, including synced cycles; 50% is neutral.
- **Character:** adds native drive and distortion mix; 0% is neutral.
- **Attack / Release:** scale the ordinary amplitude-envelope stages; 50% is neutral.
- **Space:** raises delay/reverb mixes; 0% is neutral.
- **Width:** post-effects stereo width, from mono at 0% to unchanged at 100%.

Macros leave base parameter values intact and never consume a modulation slot.

The MOD function key cycles through **ENV**, **LFO**, and **MOD**. The
matrix has six slots. Each row has one source, three destinations, and three
signed amounts. Set a destination to **Off** to disable that route. TI SysEx
imports keep supported assignments in their original slot. Routing is saved
with the MPC project and Virion preset files.
Attack/Release macros also adjust the raw TI2 stage controls when optional TI2
amplitude mode is selected. Width changes an existing stereo
image; it does not turn a mono patch into a stereo source.

## Optional local resources

EDM presets that use sampled waveform modes, factory arp patterns or TI2
amplitude mode need the corresponding local resources.
Place them inside the plugin folder's **Content** directory, with these names:

| File | Enables |
| --- | --- |
| `ti-wavetables.vwt` | Native sampled wavetable playback |
| `classic-waveforms.vcw` | Native classic spectral-wave playback |
| `ti2-arpeggiator.patterns` | Factory arp-pattern data |
| `ti2-envelope.tables` | Optional TI2 amplitude stages; valid version-2 tables required |

Resources load when a new plugin instance is created. After adding a resource,
remove and re-add the plugin instance. Preserve your project first. Project state
saves parameters, not copies of these external files; keep them available when
moving projects between devices. The personal build can include local sampled resources; these are not tracked
in the public source repository. No firmware is bundled.

Selecting a mode requiring a missing resource silences the patch and reports
which library is missing through the read-only Resource Status parameter.
Return to a supported analytic waveform,
user arp pattern 0, or ordinary amplitude mode to recover. There is no hidden saw
fallback. Optional TI2 amplitude tables require 44.1 or 48 kHz operation.

## Build and verification

From the repository root, install Pillow into a local virtual environment, then:

```sh
.venv/bin/python scripts/build_mpc.py --sdk /path/to/mpc-plugin-builder-sdk --package
```

This regenerates direct parameter bindings and the native-tab skin, cross-compiles both ARM
libraries, checks the package, tests every native binding and realtime parameter
edit, checks skin geometry/assets/Q-Links, and runs the native host simulator.
The SDK's Zig compiler must be installed or available for its normal first-run
setup. The local native adapter test needs a C++17 compiler.

Outputs relative to this folder:

- `build/FreqHeads - VST - Virion/` — complete MPC plugin folder.
- `dist/virion-0.1.23-mpc.zip` — candidate installable package.
- `build/previews/index.html` — all pages and More views, with exact-size content PNGs.
- Repository `build/mpc-validation.txt` — build and test results.

UID `FhVr`, parameter IDs and order are permanent. `parameters.json` is the stable
binding schema; `scripts/configure_mpc.py` appends new engine fields instead of
reordering existing ones. Generated bindings never call the allocating preset
visitor inside the audio callback.

## Current limits

TI imports use six matrix slots with three destinations each and three
playback LFOs. The two LFO plots update automatically. Older Virion projects
retain their saved native modulation routes. Exact TI2 transfer functions,
external audio-input modulation, vocoder, Atomizer input and 16-part multi
mode remain open. TI SysEx and MIDI banks load through the drive-root Virion/
folder or repository CLI. Host project and preset state preserve the original
TI assignments.

Touch interaction, page navigation and CPU use still require an MPC XL OS 3.11
hardware test. Desktop host timing does not establish MPC performance, especially
with high unison/polyphony or sampled waves. Save/reload a project and test all
pages on hardware before relying on this experimental build in a live set.

The FreqHeads source has no redistribution license selected (`UNLICENSED`). The
external MPC Plugin SDK framework is MIT licensed; its required notice is included
in `Content/SDK-LICENSE.txt`. No third-party DSP emulator or firmware is linked.

## TI2 filter control coverage

The main filter page exposes cutoff, resonance, envelope amount, polarity,
keyfollow, velocity-to-envelope and velocity-to-resonance for each filter.
Analog Drive appears for Filter 1's analog modes; Cutoff Link appears on Filter 2.
Filter type uses the same explicit labeled selection panel as the other menus.
FILTER COMMON follows FILTER under OSC. It contains
the shared routing, balance, cutoff link, filter-2 offset and keyfollow
settings along with the envelope and compatibility controls.
During a filter edit the graph publishes a 31-sample preview per filter.
Once the controls settle, the full 157-sample response appears.

[filter-coverage.json](filter-coverage.json) maps all 27 referenced controls in
the main TI2 filter/filter-envelope section to skin parameters. Per-filter
envelope, keyfollow and velocity depths, linked cutoff and Serial 6 cascading
are implemented with native approximations. Existing native field IDs and
older preset loading are preserved. New SysEx imports populate these controls
instead of hiding the envelope/keyfollow values in modulation slots.

Saturation type remains stored only. With the envelope tables installed,
both AMP and filter use the recovered TI2 envelopes. The regular ADSR controls
edit the active envelopes. Filter Common contains the filter sustain slope,
and the AMP panel contains its sustain slope and velocity amount. Fresh SysEx
imports retain the original envelope bytes. Older MPC presets are adapted from
their saved ADSR values when a recovered envelope was inactive.
Split remains a parallel approximation, and analog modes require a
private filter resource. The builder copies an existing local
`private/filter-integration/ti2-filter-v2.tables` into ignored Content when present;
no personal filter tables are committed. These are engine
gaps, not full TI2 compatibility. Effect filter-bank and vocoder controls belong
to separate TI sections and are outside this main filter-control inventory.


### Mono, Legato and Portamento

**SETTINGS** has a **Key Mode / Legato** selector and a **Portamento / Glide**
knob (Off through 127). Key Mode determines whether playback is monophonic.
Mono 3/4 preserve envelopes during
legato playing. Mono 1/2 retrigger them. Mono 1/3 glide across detached notes;
Mono 2/4 glide only between overlapping keys. Poly also supports glide while
retaining independent voices. Glide Off still permits legato envelope behavior.

Key Mode is imported from TI SysEx A94, and Glide from A5. New project fields
append to the existing parameter schema. Older projects default to Poly.
The controls are regenerated by the normal build scripts; rebuild the plugin
and skin together after updating the source.

See [the behavior table and validation limits](../../docs/engine.md#key-mode-mono-legato-and-glide).
The mode combinations follow the TI manual. Exact TI2 glide timing, curve and
undocumented allocation edge cases have not yet been measured; the glide law
remains a portable approximation. Hardware validation remains pending.
