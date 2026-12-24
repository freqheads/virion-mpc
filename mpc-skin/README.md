The 0.1.12 single-root navigator (`6279399`) locked an MPC XL during loading.
No backtrace established the cause. The standard build now uses MPC tabs and
keeps the single-root navigator available for isolated research.

# MPC skin development

Editable skin support lives here.

## Source layout

Skin generators and preview code live in `mpc-skin/scripts/`; fonts and source
artwork belong under this directory as well. General build, test and comparison
commands live in the repository's `scripts/` directory. SDK-required project
inputs and generated `skins/` / `Plugin Skins/` outputs keep their package layout.

The standard `scripts/build_mpc.py` wrapper generates the native-tab skin and
runs its focused checks. The following commands generate and check that skin
directly from the repository root.

```sh
python mpc-skin/scripts/build_mpc_skin.py --sdk /path/to/mpc-plugin-builder-sdk --native-tabs
python mpc-skin/tests/mpc_skin_test.py --sdk /path/to/mpc-plugin-builder-sdk --native-tabs
```

For single-root research, use the same commands without `--native-tabs` in a
separate checkout. Both variants generate the skin and navigation bindings in
the same paths within their checkout.

## Shared controls

Rotaries use native `GenericNoLabel` knobs; faders and ARP velocity displays
use native `ColourBar` sliders. `mpc_control_theme.install` gives selectors
native panel fills while preserving their labels, touch handling, bindings
and focus. `mpc_static_panels` turns fixed panel captions, fills and grids into
native Labels, backgrounds and Separators. All selectors use explicit option
panels, including filter modes; shared translucent button images sit above
native captions so the native Button remains the touch target.
Tapping an option applies it and closes the panel. In menus with a wheel
cursor, turning the wheel browses across ten-option pages and pressing it
confirms the highlighted option. The larger × cancels. The native oscillator
Type, Wavetable and FM Mode menus use direct touch selection, with page
buttons on longer lists. Wheel browsing and confirmation use normal input
mapping independently of audio rendering.

Live oscillator, filter and LFO curves use native `Envelope` / `Pitch`
geometry. Each clipped cell shows three straight intervals from four shared
readonly y samples; its native hold/release region is outside the clip.
Explicit size-one transparent handles avoid zero-means-AUTO layout. All time
stages use native Fixed constants; the retained VST timing carrier is legacy
state only. Adjacent cells share an endpoint handle and one pixel column. The existing four ADSR
editors remain independent native controls.

The display worker publishes changed source, filter and LFO scalar points
automatically through bounded host callbacks, including while audio is idle.
The source overview and analytic editors share waveform samples. Filter previews
alternate between two hidden staging layers so the worker can publish a complete
frame before showing it. The detailed curve returns after edits settle. Preset
changes cancel outstanding plot work and refresh the automatic plots. Literal
Text labels use a native Fixed binding so the renderer can resolve their caption.

The MPC builds each native tab on demand and owns its parameter cache.
Oscillator, filter and LFO updates run independently of tab changes because
the host supplies no tab-open notification. The two LFO plots show one second
of the selected waveform, including Sample & Glide and the spectral waves.
The native skin maps canonical parameters 4096 and above through retired
low-numbered graph slots. The mapping applies to skin and Q-Link handles.
Saved projects and presets retain canonical parameter IDs.

The research **PAGES** picker supplies explicit page events, normalized Q-Link
proxies and controls shared across modes. Its single native root still creates
the page objects eagerly. The runtime scopes graph work and UI notifications
to the selected page. Its proxy fields are UI state outside the sound patch.
SDK program and chunk loads keep the proxies' setters inert. Tests cover
synchronous host echoes and bounded races between callbacks.

Device checks confirmed that fixed native timing and plugin y values drew
diagonals in clipped cells. The native repair also restored oscillator Type
selection, knobs and the requested oscillator and filter traces. Full acceptance
of the latest native-tab build, including filter frame transitions and overall
responsiveness, is still pending.

The release assembly reuses the SDK's skin walker to keep only referenced
images and enforces a decoded PNG budget below 10,000,000 bytes. Native widget
drawing buffers are separate from this asset budget. Gallery images
are layout previews; the MPC supplies the actual native control theme.

The MPC OSC tab provides the three-source OSC Mix overview plus OSC1, OSC2,
and OSC3. The overview uses tall, read-only waveform panels with type/table
labels above a single mixer row. Timing and C4 captions are omitted.
Each individual source displays enabled controls only. One, two or three
compact columns, with up to four parameters down each column, sit beside a
464-pixel-tall read-only plot. The table, grain and formant editors share one
perspective layout. Its 17 reference traces sample the decoded table from
first to last at seven points per cycle. The red trace follows Position at
25 points per cycle in the individual editor and 13 in OSC Mix. Each trace
shows two periods. One-frame tables show only the centered red trace.
Grain and formant plots show the source table before phase and
window processing. The overview keeps its three-source layout and single
mixer row, with larger 80px native knobs.
The bottom status bar is omitted; OSC panels use that space for taller waveforms
and more vertical separation between controls.
The old four-choice type handles keep their stored ranges; appended algorithm
aliases drive the eight-type editors. The six table-based modes expose a
second dropdown beside Type. Classic Shape and Wave Type / PW stay adjacent.

Native tabs use a fixed waveform width for each oscillator. The single-root
research view uses layout aliases to choose among three widths as the active
controls change. Keep the source grid, curve bindings and geometry tests aligned.
Analytic oscillator traces fit their sampled minimum and maximum to the plot
height. Silent or constant traces remain centered. The wavetable surfaces in
the overview and individual editors project each slice's amplitude and
position onto a common depth axis. Both views bind the same scalar samples.

Each filter panel has a 576 × 192 response graph and two rows of controls.
The graph's dB grid follows the native scalar curve's pixel centres.
The graphs are read-only, with tuning on the knobs and switches. The separate
Offset alias respects the DSP range without renumbering or narrowing the
legacy saved parameter. Curves and readouts include settled macro/link clamps.
The two filters each expose type, cutoff, resonance, envelope amount/polarity,
keyfollow and both velocity depths. Shared routing and legacy controls remain
available in More.

Classic oscillators use one continuous Shape knob: spectral at 0%, pure saw
at 50%, and pulse at 100%. The same Wave Select / PW knob continuously
crossfades the 64 recovered spectral identities below the midpoint; at and
above the midpoint it controls pulse width from 50.0% (square) to 100.0%
(zero-width silence). Wave 1 is sine and wave 2 is triangle. The spectral
selection and pulse width are retained independently when switching regions.
Waveform position, Shape and width changes use the engine's smoothed controls.
Fractional spectral position is saved without renumbering existing parameters
or changing integer-wave presets. Shape shows only a percentage, with waveform
icons at the minimum, midpoint and maximum positions.

The display uses the same recovered integer spectral tables as the audio when
those resources are loaded. Private waveform data stays in ignored Content
files. Native fallback Classic oscillators with phase zero run between notes;
TI-imported phase policies and experimental drift profiles are preserved.
These controls do not establish complete Virus oscillator/analog-drift parity.

Classic OSC1 and OSC2 expose independent Key Follow controls, -64 to 64,
with Norm (32) centered at 12 o'clock and values 31–33 snapping to Norm.
The audible range is -200% to 200%, with MIDI note 60 as the pivot.
Editing a knob enables only that oscillator's
continuous native tracking override. Zero holds the reference pitch; 100%
tracks one semitone per key. Existing imported raw key-follow controls remain
unchanged until an override is edited. These native continuous overrides are
not claimed as a newly recovered TI2 continuous transfer law.
