# FreqHeads Virion — experimental MPC instrument

A real VST2 instrument and native MPC touchscreen skin for MPC OS 3.11 / Open MPC.
This build wraps the current native Virion engine. It is **not a complete Virus TI
implementation**, and this revised skin has not yet been tested on an MPC XL. The separate full-TI
coverage inventory remains incomplete.

## Install

Unzip `virion-0.1.12-mpc.zip`. Copy the complete **FreqHeads - VST - Virion** folder
into **VST2 Plugins** at the root of an MPC drive, USB drive or SD card. Keep its
folder name and contents intact. It includes both ARM32 and ARM64 binaries;
the MPC XL uses the ARM64 binary.

Requires **MPC OS 3.10.1 or later**. On OS 3.11, enable **Preferences → Enhancements
(Beta) → Enable Enhancements** and **External Plugin Support**. Select Virion as an
instrument under External Plugins, then play it from pads, keys or a sequencer.
This instrument does **not** run on the MPC Sample.

No root access, firmware patch, SSH installation or system-file modification is
required. To remove it, remove its plugin folder while it is not loaded.

### 0.1.12 native drawing and page refresh candidate

**Hardware acceptance failed.** This candidate locked an MPC XL during loading,
before any controls were touched, and required a hard reboot. Do not load
0.1.12 on an MPC while the recovery is being investigated. The desktop and
cross-build checks below do not qualify it for hardware use.

The unified native root eagerly constructs every page. Native MPC tabs
construct their selected page on demand. Isolated, small frontend probes are
being used to investigate page buttons that defer construction; the lockup's
failing thread and definitive cause have not been captured.

Use **PAGES** to select an editing view. Each page keeps its existing control
layout and hardware Q-Link assignments. Presets apply their complete sound
state immediately; graph calculation and publication follow the visible view.
Opening another view refreshes it from the current sound. A newer preset or
page selection cancels obsolete queued graph work.

Built-in SysEx banks are imported once when the plugin opens. Preset changes
use in-memory snapshots. Factory selection retains graph caches while applying
sound controls, instead of resetting thousands of derived display parameters.
Browser rows and host notification scans run only when their inputs change.

Native constant handles supply graph timing and literal-caption bindings.
Small clipped curves and plugin-driven levels with native timing drew the
expected slopes in a dedicated MPC comparison. The complete new navigator,
Q-Links, plots, responsiveness and playback still need device acceptance.

Oscillator, filter and LFO displays use the MPC's native envelope geometry
renderer with scalar point handles. Curves are stroked directly; the skin has
no Path widgets, curve-image atlases or graph display-string transport.
The overview and source editor share one set of waveform samples. Retired
second-bank and table-plane display parameters keep their identities but no
longer trigger rendering work.

Knobs, bars, panel backgrounds and captions use native MPC components. Tap an
option to apply it and close the panel. Turn the wheel to browse across pages,
then press it to apply. The larger × cancels. Change-only UI notifications
prevent repeated cursor/page updates when a host echoes parameter messages.

The skin references about 2.3 MB of decoded PNG artwork, below the build's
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

Choose **Osc Mix**, **Osc 1**, **Osc 2**, or **Osc 3** in the PAGES picker.
The overview shows three tall oscillator waveforms side by side, with their
mix controls underneath. Its source summaries are read-only. Each individual
editor shows only the controls used by its selected type.
The controls pack down one, two or three compact columns on the right, with
up to four parameters per column. The waveform expands into the available
space on the left. The Wavetable
selector appears only for table-based types.

The oscillator Type menu contains **Classic**, **Hypersaw**, **Wavetable**,
**Wavetable PWM**, **Simple Grain Table**, **Complex Grain Table**,
**Simple Formant Table**, and **Complex Formant Table**. The six table-based
types show a Wavetable dropdown beside Type. This selects one of the 100 tables.
The overview displays the type and table names for all three sources; their
selectors remain on the individual editor steps.

Classic provides Shape and Wave Type / Pulse Width, with Key Follow on OSC1/2.
Semitone and Detune remain with the active controls; the shared More view is also
reachable directly from OSC2 and from the overview.
Shape morphs continuously from spectral at 0%, through saw at 50%, to pulse at
100%. The adjacent knob blends the 64 spectral waves below 50% Shape, then
adjusts pulse width from 50% to 100%. Its caption changes with its function.
Shape shows a percentage and waveform icons. OSC1 and OSC3 share pulse width.

Hypersaw enables Density, Spread and Sync. Wavetable enables Position and
Interpolation. OSC2 also exposes FM Amount and a Frequency/Phase mode selector
for its table-based algorithms. Wavetable PWM enables its native width and
table-detune controls. Simple Grain and
Formant types expose Index and Formant. Their Complex variants also expose
Spread and Table Detune. These controls use the existing native DSP fields.
Advanced types require the original local oscillator/wave resources when
explicitly selected. The resource requirement and new type aliases are saved
in plugin state; existing parameter IDs, ranges and imported Patch metadata
are retained. Grain/formant displays show the selected table reference rather
than a live rendering of their changing phase/window history. Full TI phase,
initialization and sound parity remain under validation.

The overview mixer is one row: Osc 1/2 Bal, Osc 1+2 Vol, Osc 3, Sub, an
icon-only square/triangle sub-wave switch, Noise, and Ring Mod. The switch
is enabled only when OSC1 is Classic and OSC2 is not Hypersaw. Existing Sine
sub-wave states remain stored until edited. Osc 1+2 Vol controls the existing
OSC1/2 gain field; the broader oscillator section gain is available in More.
Mixer levels and tuning have Q-Link assignments. Unison remains in every step's header.
Rotaries and bars use the MPC's native rendering, with native full-resolution
labels and simple panel fills. Buttons share small backgrounds and native
captions; the frontmost button remains the touch target. Source visualizations
are 776, 872 or 1064 × 464 pixels according to the active control count.
All eight source types have a tall, read-only runtime waveform with their
active knobs to its right. Table modes show the selected reference waveform
instead of a large raster overview; grain/formant history is not represented.
Use the knobs and selectors to edit the sound.
Filter response plots use 288 connected segments per filter, a labelled -60 to
+42 dB range and a highlighted unity-gain line. Their static magnitude response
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
sync and transport-tempo edits affect the trace. Oscillator displays use a 20 ms reference window with repeated waveform
periods; tuning changes the visible cycle count. Arp XY editors use right for longer steps and up
for higher velocity. Popup open/page state uses shared plugin parameter handles
so triggers, option panels and close buttons resolve the same state.
Navigation now lives inside Virion's 1280 × 628 area. The **PAGES** picker
replaces the old MPC function-key sub-tabs and includes all More views.

There are **23 editing views in six groups**:

| Section | States/pages | Controls |
| --- | --- | --- |
| MAIN | 1 | Eight macros, filter 1/2 cutoff and resonance knobs, category filter and preset grid |
| OSC | 5 | OSC Mix overview, OSC1, OSC2, OSC3, and shared More settings. Each source is type-adaptive |
| FILTER / ENV / LFO | 5 | Two filter panels, four envelopes, two LFO panels, and filter/envelope More settings |
| MOD | 8 | Four routes per page, with source/destination dropdowns and amount controls |
| FX | 3 | Effects 1: Reverb, Delay, Chorus; Effects 2: Distortion & Analog Coloration, Atomizer, EQ; More: filter bank |
| ARP | 1 | All 32 steps with individual enable, length and velocity controls |

Choose **Effects 1** or **Effects 2** in the PAGES picker.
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

OSC Mix, Filter and Envelope each have a **More / Back** view for their secondary settings.
These views do not add host tab steps. Their controls use touch
and the data wheel; Q-Links keep their primary-state assignments.

All 455 native patch fields and eight macros remain available. Predefined choice
lists open explicit option panels with radio buttons and native captions, page buttons for
long lists, and a × close button. These replace the stock MenuOverlay editor, which
showed blank pages on the MPC XL. Touch behavior still needs hardware verification. MAIN's preset grid shows 21 names in three columns, sorted by category/name, with
Previous / Next controls. The original program indices remain stable. Browser controls, arp steps and the extra delay control
use touch; Q-Links cover the principal controls on those pages.

## Presets and user SysEx

Both EDM banks are included: **256 factory presets**. Category filtering uses
the category metadata in each Virus preset. Imported TI sounds are approximate
because the native engine does not implement every original TI algorithm.

The native MPC built-in program dropdown is flat. Names include a category
prefix while preserving their original program indices. For directory browsing,
`dist/virion-0.1.5-category-presets.zip` contains 256 real `.xpl` presets under
`Plugin Presets/FreqHeads - VST - Virion/<Category>/`. Merge that folder into the
root of Samsung USB. These files target the ARM64 plugin at its current Samsung
USB installation path; they are not portable to a different plugin path without
regeneration. The states have been exported and reloaded by the native plugin,
and their XML/base64 validated. Loading them through the MPC file browser still
needs hardware confirmation. This folder pack is not a registered MPC expansion.

Place personal `.syx`, `.sysex`, `.mid` or `.midi` files directly in **Virion/**
at the root of the same drive as the plugin, for example
`Samsung USB/Virion/My Bank.syx`. The plugin creates this fixed directory when
loaded from the standard `VST2 Plugins` folder. Subdirectories are not scanned.
Reopen the plugin instance after adding files, preserving your project first.
Imported presets appear alongside factory programs and under **User Files**;
their original categories also participate in category filtering. Files over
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

This regenerates direct parameter bindings and skins, cross-compiles both ARM
libraries, checks the package, tests every native binding and realtime parameter
edit, checks skin geometry/assets/Q-Links, and runs the native host simulator.
The SDK's Zig compiler must be installed or available for its normal first-run
setup. The local native adapter test needs a C++17 compiler.

Outputs relative to this folder:

- `build/FreqHeads - VST - Virion/` — complete MPC plugin folder.
- `dist/virion-0.1.12-mpc.zip` — installable package.
- `build/previews/index.html` — all pages and More views, with exact-size content PNGs.
- Repository `build/mpc-validation.txt` — build and test results.

UID `FhVr`, parameter IDs and order are permanent. `parameters.json` is the stable
binding schema; `scripts/configure_mpc.py` appends new engine fields instead of
reordering existing ones. Generated bindings never call the allocating preset
visitor inside the audio callback.

## Current limits

Full Virus TI control/algorithm and sound compatibility is not implemented. Missing
families include LFO 3, the complete TI routing
vocabulary, vocoder and exact TI effect algorithms and Atomizer external-input behavior. This
native engine's 32 routes are not equivalent to the TI's entire modulation system.
No external audio-input path or 16-part multi mode is implemented by this wrapper.
TI SysEx/MIDI bank import is available through the fixed drive-root Virion/ folder
and repository CLI tools. Host project/preset state is also supported.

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
The revised native-control skin still needs hardware acceptance. More has three local
views: Per-filter (independent polarity and velocity depths), Routing / Voice
(routing, balance, cutoff link, filter-2 offset, keyfollow base and saturation),
and Envelope / Legacy (filter ADSR, experimental raw TI2 envelope controls,
sustain slope and compatibility controls).
These local views preserve the three-state Filter/Envelope/LFO host tab.

[filter-coverage.json](filter-coverage.json) maps all 27 referenced controls in
the main TI2 filter/filter-envelope section to skin parameters. Per-filter
envelope, keyfollow and velocity depths, linked cutoff and Serial 6 cascading
are implemented with native approximations. Existing native field IDs and
older preset loading are preserved. New SysEx imports populate these controls
instead of hiding the envelope/keyfollow values in modulation slots.

Saturation type remains stored only. Filter-envelope sustain slope runs in
experimental TI2 Filter Env mode with the private envelope resource. This mode
defaults off, including for SysEx imports, because full-bank testing found new
clipping despite aggregate improvement. Legacy filter ADSR remains the default.
Split remains a parallel approximation, and analog modes require a
private filter resource. The builder copies an existing local
`private/filter-integration/ti2-filter-v2.tables` into ignored Content when present;
no personal filter tables are committed. These are engine
gaps, not full TI2 compatibility. Effect filter-bank and vocoder controls belong
to separate TI sections and are outside this main filter-control inventory.
