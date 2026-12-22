> Hardware status: the 0.1.12 single-root navigator locked an MPC XL during
> loading and is not hardware-qualified. The eager page tree is being replaced
> through isolated on-demand frontend research. Do not reuse that navigator as
> a validated MPC design. No backtrace has established the lockup's cause.

# MPC skin development

Editable skin support lives here.

## Source layout

Skin generators and preview code live in `mpc-skin/scripts/`; fonts and source
artwork belong under this directory as well. General build, test and comparison
commands live in the repository's `scripts/` directory. SDK-required project
inputs and generated `skins/` / `Plugin Skins/` outputs keep their package layout.

Run skin checks with `python -m unittest discover -s mpc-skin/tests -p "*_test.py" -v`.

## Shared controls

Rotaries use native `GenericNoLabel` knobs; faders and ARP velocity displays
use native `ColourBar` sliders. `mpc_control_theme.install` gives selectors
native panel fills while preserving their labels, touch handling, bindings
and focus. `mpc_static_panels` turns fixed panel captions, fills and grids into
native Labels, backgrounds and Separators. All selectors use explicit option
panels, including filter modes; shared translucent button images sit above
native captions so the native Button remains the touch target.
Tapping an option applies it and closes the panel. The data wheel edits a
separate browse cursor; crossing ten-option boundaries follows the cursor to
the next page. Pressing the wheel confirms that staged option, while the larger
× cancels. Focusable selector wrappers retain the original target-bound
children so native value labels and touch behavior keep their actual binding.
Wheel confirmation enters the normal input-mapping callback; browsing and
page notifications remain independent of audio rendering.

Live oscillator, filter and LFO curves use native `Envelope` / `Pitch`
geometry. Each clipped cell shows three straight intervals from four shared
readonly y samples; its native hold/release region is outside the clip.
Explicit size-one transparent handles avoid zero-means-AUTO layout. All time
stages use native Fixed constants; the retained VST timing carrier is legacy
state only. Adjacent cells share an endpoint handle and one pixel column. The existing four ADSR
editors remain independent native controls.

There are no live Path widgets, curve PNGs, display-string paths or frame-bank
visibility swaps. The source overview shares source samples. The display
worker coalesces relevant input changes and publishes only the active page's
curve scalars with bounded host callbacks, including while audio is idle.
A plugin-owned PAGES picker writes the active page explicitly. Hidden curves
retain cached values and refresh on entry; preset/page epochs cancel stale work.
Sixteen normalized Q-Link aliases retain each original page's hardware mapping.
Literal Text labels require a valid native Fixed binding on the MPC; Invalid
clears them before the native renderer checks their literal text.

The page controls and native widget objects are instantiated with the skin;
lazy refresh concerns graph computation and notifications. The host still owns
its parameter caches. Q-Link target ordinals follow the original page maps;
the single native tab uses fixed RowTopDown banking without group rectangles.
The proxy fields are UI state, outside the canonical sound patch. Explicit SDK
program/chunk bulk loads keep their setters inert. Ordinary proxy setters are
live control edits; untagged scalar state replays are not a supported bulk-load
contract. Tests cover synchronous echoes and bounded crossing-callback races;
VST2 float writes carry no origin token for arbitrary delayed replays.
 Old display IDs remain
loadable; unused bank/table/frame parameters trigger no drawing work.

This replaces the failed 0.1.10 Path and 0.1.11 VST-timed native candidates.
A device comparison confirmed fixed native timing with plugin y levels and
narrow clipping; the complete new page/navigation candidate remains unqualified. The recovered native
geometry contract and local checks do not establish hardware acceptance;
check clipping, joins, interaction, playback and responsiveness on the device.

The release assembly reuses the SDK's skin walker to keep only referenced
images and enforces a decoded PNG budget below 10,000,000 bytes. Native widget
drawing buffers are separate from this asset budget. Set `MPC_PLUGIN_SDK` to
the SDK checkout when running the complete skin test suite. Gallery images
are layout previews; the MPC supplies the actual native control theme.

The PAGES picker provides the three-source OSC Mix overview plus OSC1, OSC2,
and OSC3. The overview uses tall, read-only waveform panels with type/table
labels above a single mixer row. Timing and C4 captions are omitted.
Each individual source displays enabled controls only. One, two or three
compact columns, with up to four parameters down each column, leave room for
waveform views of 1064, 872 or 776 pixels wide,
all 464 pixels tall. All source types use a full-height read-only runtime
waveform. Table/grain/formant modes show their selected reference wave;
their phase/window history is not represented. The overview keeps its
three-source layout and single mixer row, with larger 80px native knobs.
The bottom status bar is omitted; OSC panels use that space for taller waveforms
and more vertical separation between controls.
The old four-choice type handles keep their stored ranges; appended algorithm
aliases drive the eight-type editors. The six table-based modes expose a
second dropdown beside Type. Classic Shape and Wave Type / PW stay adjacent.

Source waveform geometry follows three appended read-only layout aliases,
so each plot exists once per distinct width rather than once per algorithm.
Keep the source grid, native curve scalar bindings and geometry tests aligned.
Oscillator traces fit their sampled minimum and maximum to the plot height;
silent or constant traces remain centered.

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
