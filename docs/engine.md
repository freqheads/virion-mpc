# Virion native sound engine

Virion has an original C++17 subtractive synthesis engine with a complete signal
path from note events through stereo effects. It renders without firmware or a
plugin SDK. An [experimental MPC adapter and native skin](../mpc/Virion/README.md)
now expose the native engine on standalone hardware. A VST3 adapter, MPC XL hardware
validation and full Virus sound compatibility remain outstanding.

## Build, listen and save patches

Requires Make and a C++17 compiler on Linux or macOS, plus Python 3 for CLI tests:

```sh
make all test demo
```

Open the three `build/virion-engine-*.wav` files in a DAW. They demonstrate a pad,
pluck and moving parallel-filter patch, including effect tails. Each file is
eleven seconds, stereo 48 kHz, signed 16-bit PCM. A final 250 ms export fade avoids
truncating the remaining tails; this fade is outside the engine. The renderer uses
the same engine as the tests and sets output gain to 0.12 for listening headroom.

```sh
./build/preset-tool list
./build/preset-tool save motion build/my-patch.virion
./build/preset-tool validate build/my-patch.virion
./build/render-demo build/my-patch.wav build/my-patch.virion
./build/render-demo build/bass.wav bass
```

Both tools overwrite their requested output files. Factory patches are `init`,
`pluck`, `pad`, `bass`, `brass` and `motion`. Native `.virion` files start with
`VirionPatch 3` and store only named numeric settings that differ from the
format's frozen defaults. A default patch needs only the header. The reader
identifies native presets by their contents and restores omitted v3 settings
from those defaults. Legacy v1/v2 presets remain readable, and the internal
`savePreset` writer retains its complete v2 representation; CLI file writers use
`saveSparsePreset` for v3.

Enum values follow their declaration order in `dsp.hpp` and `patch.hpp`. Loading
rejects unknown versions/fields, duplicates, invalid enums/bools, nonfinite
numbers and lines longer than 255 bytes. Legacy missing-field checks still
apply, with their existing exceptions for later controls. Failure leaves the
destination patch unchanged. Missing legacy tuning defaults to zero; missing
legacy second width inherits the first width. Finite continuous values are
clamped to supported ranges. Serialization supports CRLF and uses a fixed
decimal locale. It stores settings, not sounding voices, effect buffers, pedal,
bend, host tempo or controller positions. Native Virus SysEx/MIDI banks also
load through the separate [SysEx importer](virus-sysex.md), with partial playback
mapping and lossless original export.

For MPC, place `.virion` presets in the `Virion/` directory at the root of the
plugin's drive. This directory also accepts `.syx`, `.sysex`, `.mid` and `.midi`
banks. The native preset's filename supplies its browser label; it appears in
the User and Uncategorized filters. Native files carry no Virus category or
original SysEx payload.

## Voice signal path

The engine preallocates **16 polyphonic note containers**. Each note can use one
to eight Unison synthesis voices, for a maximum of 128 lanes; a lane may contain
up to three core oscillators plus sub and noise. This count is distinct from
TI2's sixteen multitimbral Parts. The compatibility API `activeVoices()` counts
notes; `activePolyphonicNotes()`, `unisonVoicesPerNote()` and
`activeSynthesisVoices()` make the distinction explicit. Synthesis occupancy
does not count HyperSaw partials, fade-only work or global effects.

The selected source, filter routing and resource profiles determine the signal
path. Filters can run per lane or through the supported shared stereo topology.
Note amplitude, velocity and pan feed the voice sum and stereo effects. Effect
tails may remain after all notes release; `panic()` logically clears notes and
effect history. The optional note budget limits new admission using the
patch's source, filter and Unison settings, with a hard maximum of sixteen
notes per bank. The Settings complexity estimate also accounts for AMP release
occupancy, using a reference note duration. [Patch complexity and note capacity](research/patch-capacity.md)

| Oscillator and output control | Range | Sound and CPU implications |
| --- | --- | --- |
| Oscillator 1/2 | Sine, saw, pulse, triangle, classic morph, wavetable | Saw/pulse use polynomial discontinuity correction to reduce aliasing. Sine is smooth; triangle uses a polynomial slope correction. |
| Oscillator mix | 0–1 | 0 selects oscillator 1, 1 selects oscillator 2; both always process. |
| Oscillator 1/2 tuning | −96 to +96 semitones | Independent pitch offsets, including imported transpose. |
| Detune | −100 to +100 cents | Offsets oscillator 2 and produces beating. |
| Pulse width 1/2 | 0.05–0.95 | Changes pulse harmonics; width is limited further near Nyquist and its analytic DC offset is removed. |
| Sub/noise level | 0–1 each | Adds bass weight or noise. The mix is divided by `1 + subLevel + noiseLevel` for headroom. |
| Sub waveform | Sine, square, triangle | Older native presets default to sine; Virus import selects the stored square/triangle shape. |
| Amp velocity amount | −1 to +1 | Zero disables velocity-based amplitude. Native presets default to +1; nonzero TI depth laws remain uncalibrated. |
| Pan | −1 to +1 | Equal-power law with unity gain per channel at center; extremes reach √2 in one channel. |
| Gain | 0–1 | Scales the voice sum before effects. The final output clamps to ±1. |

The oscillators clamp increments to 0.45 × sample rate. Tuning ceases to be exact
beyond that limit. Oversampling and TI-specific HyperSaw, grain and formant oscillator models remain unimplemented.
Native wavetable/classic-morph, FM, hard sync and stereo unison paths are described below; TI sound equivalence is unverified. The output clamp and oscillator
correction do not eliminate aliasing. High resonance, distortion and polyphony
can clip; lower gain when necessary.

## Filters and envelopes

| Filter control | Range and behavior |
| --- | --- |
| Filter 1/2 mode | Classic lowpass/highpass, bandpass, notch, bypass; 1/2/3/4-pole analog ladder modes with local version 2 filter resources |
| Cutoff 1/2 | 20 Hz to 0.45 × sample rate, after modulation |
| Resonance Q 1/2 | 0.5–10 per two-pole stage; can strongly boost level |
| Routing | Serial: filter 1 then filter 2. Parallel: both receive the same oscillator mix. |
| Filter balance | 0–1 blend between filter 1 and 2 in parallel; ignored in serial |
| Filter-envelope depth | −8 to +8 octaves, applied to both filter cutoffs |
| Key tracking | −2 to +2; 1 shifts cutoff one semitone per MIDI note from middle C |
| Velocity to cutoff | −8 to +8 octaves multiplied by normalized velocity |

The default classic path uses topology-preserving state-variable stages. The 24 dB modes cascade
two identical stages, each using the selected Q; they are not normalized
four-pole Butterworth designs. Bandpass is normalized by inverse Q. Bypass passes
its input directly. The optional TI2 resource path uses recovered fixed-point
classic coefficient/sample kernels. Analog modes use the recovered nonlinear
ladder and require version 2 resources, with distinct pole taps and preserved
preset identities. See [filter implementation and matching limits](research/ti2-filter-integration.md).

Every voice has four linear ADSRs: amplitude, filter and two modulation envelopes.
Attack, decay and release range from 0–30 seconds; sustain ranges from 0–1. Zero
stage time takes one sample. Release starts from the current envelope level.
The sustain pedal holds all four envelopes until pedal up. A voice's lifetime is
determined by its amplitude envelope, so modulation envelopes do not extend it.
Sustain level zero still occupies a voice until release. Longer releases increase
the number of concurrently processed voices and therefore CPU load.

## LFOs and modulation

TI presets use six source groups with three signed destination amounts each.
Their three LFOs include clock division, dedicated destinations, independent
oscillator pitch depths, and the original Assign targets. The playable shapes
include Sample & Glide and the TI spectral waves when the resource is present.
Voice and global effect controls update during playback. Where two matrix
amount routes feed back into one another, playback uses the previous control
tick to keep that feedback causal. Physical transfer laws for the recovered
controls remain approximate.

Native presets and legacy Virion projects also support the original flat
routing format described below.

Two global, free-running LFOs provide sine, triangle, saw, square and sample/hold.
Rates range from 0.01–40 Hz. Tempo sync uses `beatsPerCycle` (0.0625–64 beats) and
host tempo (20–300 BPM), clamped to the same LFO rate range. Notes do not retrigger
the LFOs. `prepare()` and `panic()` reset their phases.

The matrix has six slots. Each slot multiplies one source by three
independent amounts and sends the results to its three destinations.
The engine also evaluates the independent routes saved by older Virion
presets and the dedicated LFO depths from Virus imports.

| Sources | Value |
| --- | --- |
| LFO 1/2 | −1 to +1 |
| Amplitude/filter envelope, modulation envelope 1/2 | 0–1 |
| Velocity, mod wheel, channel aftertouch | 0–1 |
| Key | `(note - 60) / 60`, limited to −1..+1 |

| Destination | Amount units and limits |
| --- | --- |
| Pitch | Semitones, combined modulation limited to ±48, plus ±24 bend |
| Cutoff 1/2 | Octaves; combined cutoff exponent limited to ±16 before frequency clamp |
| Pulse width | Additive fraction; final width limited to 0.05–0.95 |
| Oscillator mix | Additive fraction; final mix limited to 0–1 |
| Amplitude | Added to unity gain; resulting multiplier limited to 0–2 |
| Pan | Additive position; final position limited to −1..+1 |
| Wavetable position 1/2/3 | Additive normalized frame position, limited to 0–1 |
| Classic shape 1/2/3 | Additive normalized spectral→saw→pulse shape, limited to 0–1 |

Each slot amount accepts −48..+48; choose small fractions for width, pan and mix.
Dedicated envelope, velocity and key cutoff modulation adds to the matrix routes.
Unconnected slots do nothing.

## Effects

All mix knobs are linear dry/wet blends from 0–1. A zero mix is exact bypass in
normal finite operation. Delay and reverb buffers continue processing when their
mix is zero so raising a mix can expose the existing tail.

| Effect | Controls | Behavior |
| --- | --- | --- |
| Distortion | Drive 1–20; mix | Normalized tanh waveshaper adds harmonics; no oversampling. Drive 1 is still nonlinear when mixed in. |
| Chorus | Rate 0.01–10 Hz; depth 0–8 ms; mix | Interpolated delay around 12 ms with quarter-cycle stereo LFO offset. Time changes can create pitch movement. |
| Ping-pong delay | Time 1 ms–2 s; feedback 0–0.95; mix | Cross-feeds left/right echoes. Mono input excites both sides; a one-sided signal alternates echoes. |
| Delay sync | 0.03125–16 beats | Converts host beats to seconds, limited to the 2-second storage range. Tempo/time changes glide and can pitch-shift echoes. |
| Reverb | Size 0–1; damping 0–0.95; mix | Four damped feedback combs and two allpasses per channel. Size changes feedback/decay, not physical delay lengths. Stereo delay offsets create width. |

The delay has bounded feedback; reverb feedback ranges from 0.55 to 0.95. These
are original algorithmic effects and do not claim to model the Virus effects.

## Host integration and realtime behavior

Include `virion/engine.hpp` and initialize `virion::Engine` with the host sample
rate. `prepare()` supports 8–192 kHz, allocates effect storage and resets sounding
state; call it only while rendering is stopped. All other engine methods must
run on the same audio thread. Queue UI/preset changes externally. Preset I/O uses
streams, strings and containers and must run outside the audio callback.

`render(left, right, frames)` overwrites separate writable float buffers.
Zero-frame calls permit null buffers. `renderEvents` accepts a pointer/count of
sorted `Event` objects and splits rendering at their sample offsets. Offsets must
be within 0..frames; equal offsets keep their input order, and events at the block
end apply after the audio. An unsorted/out-of-range list or nonempty null list is
rejected without changing output or engine state. Direct note/controller calls
are also available. This is a single-part engine; hosts route MIDI channels.

Event velocity is 0–127, bend is semitones, and pedal/wheel/aftertouch use 0–1.
Velocity-zero note-on releases a note. Repeated pitches release FIFO. Allocation
prefers an inactive voice, then the quietest release, then the oldest held voice.
A short exponential residual fade reduces discontinuities when replacing voices;
it is not a full crossfade between two independently running voices. Note-offs
for a stolen note may release a newer matching pitch because MIDI 1.0 has no note ID.

Continuous oscillator levels, pitch bend, wheel/aftertouch, filter settings, pan,
LFO rates and effect parameters use 5 ms one-pole smoothing. Filter coefficients,
pitch modulation and pan gains update every 16 samples per voice, with phase
preserved across host blocks. Envelopes, LFOs, width/mix/amplitude modulation and
effects process per sample. Envelope times/sustain, matrix amounts, waveform/mode
switches and routing are not smoothed and may click. Changing filter modes or
routing resets filter states. `panic()` intentionally silences immediately.

Rendering, note events, patch edits and panic allocate no heap memory in the
tested paths. `panic()` clears large effect buffers, so it can take substantially
longer than an ordinary controller event. These checks do not establish worst-case
realtime deadlines. CPU grows with active voices, filter stages and modulation;
the stereo chorus/delay/reverb continue processing even at zero mix. Sub/noise
sources also run at zero level. Filter updates use transcendental calculations
every 16 samples, and sine sources/LFOs use sine per sample.

The two-second stereo delay alone needs about 1.54 MB at 48 kHz or 6.14 MB at
192 kHz using double samples, plus chorus/reverb storage. No MPC CPU measurements
or reduced-CPU claims are available yet.

## Validation and remaining integration

`make test` covers tuning, ADSR timing, pedal and note lifecycle, voice stealing,
filter spectra/slopes, fast high-Q filter modulation, filter-envelope sweeps,
controller pan, serial/parallel routing, event equivalence, effect bypass, exact
delay taps/feedback/sync, chorus stereo separation, distortion harmonics, reverb
decay, post-release tails, panic, zero allocations, multiple sample rates,
nonfinite controls, and native-preset round trips and malformed-input rejection.

CI compiles all checks with AddressSanitizer/UndefinedBehaviorSanitizer and exports
the listening WAVs. Local sanitizer runs disable LeakSanitizer because this
environment uses ptrace; memory-access and undefined-behavior checks remain on.

Remaining work includes MPC hardware UI/control validation, a VST3 adapter,
target-device performance tests, remaining TI oscillator/effect models, smoother
discrete changes, and complete Virus-to-native parameter conversion and sound matching. The native engine's
complete signal path does not establish complete Virus TI feature compatibility.

## Reference and CPU comparison

See [comparison tools](../comparison/README.md) for sample-timed PCM/MIDI fixtures,
Ostirus reference rendering, audio metrics and repeated CPU throughput measurements.
Triangle adds enum value 3; original version 1 waveform values 0–2 retain their meaning.
Older Virion builds reject presets using the new waveform.

## Native oscillator and arp expansion

Version 2 native presets add independent transposition of oscillators 1/2,
oscillator 3 with its own waveform/transpose/fine detune/level, ring modulation,
linear and exponential FM, fractional hard sync and 1–8 stereo unison lanes per
note. Each lane has independent oscillators, noise, filters and pan. The engine
retains 16 note slots, up to 128 physical unison lanes; levels are divided by the
lane count. These are original native algorithms with functional tests; the TI's
wave-shaping, detune distributions, gain curves and numerical behavior have not
been established equivalent. Strong FM/sync can still alias.

The native wavetable reader supports 100 slots, variable frame counts and
continuous frame interpolation, with harmonic-limited levels prepared off the
audio thread. A separate 64-wave library supports classic spectral/saw/pulse
morphing. Three independent table/shape positions can be modulation destinations.
Sampled source resources are local personal-use assets, not bundled with the
code. The converter preserves source floats; sine and triangle missing from the
archive are generated analytically. See [the archive findings](research/sampled-wavetables.md).

`setWavetables`, `setClassicWaveforms` and `setArpPatterns` attach immutable
resources whose lifetime must cover rendering. Build/load resources outside the
audio thread, and hand pointers over while rendering is stopped or through the
host's audio-thread command queue. Resource attachment/preset edits do not load
files in the callback. `setPatch` now returns false atomically when a required
resource is absent. It does not substitute a sine or a default patch.

The native arp implements Up, Down, Up&Down, As Played, Random, Chord and a matrix
source, hold, 1–4 octaves, all 18 raw clock values, note length, swing, 32-step user
patterns with rests/velocities, and the 63 factory rhythm patterns extracted
locally from the user's firmware. Its fixed event queue plans notes ahead and
plays them at their due samples. Dynamic key/hold decisions account for the
TI2's growing lead, capped at 896 samples. Pattern compilation reproduces the
firmware's fixed-point tick rounding. The matrix-source transfer function and
host PPQ start/seek behavior are not TI-validated; current sync follows tempo.

Version 1 native patches remain readable with advanced features disabled.
Current dense version 2 and sparse version 3 presets store six shared-source
matrix slots with three destination/amount pairs each. Older files keep their
independent routes and load the grouped slots at their defaults.
Classic/wavetable resource readers and preset bank I/O
allocate and must not run in an audio callback.

Later version 2 files also store `subWaveform` and `amplitudeVelocityAmount`.
Earlier files may omit them and retain sine/linear-velocity defaults. Virus
imports map amp-velocity raw 64 to zero sensitivity. Neutral sine volume anchors
are checked against the recorded TI2 response; complete patch sound remains
unverified. See [current comparison evidence](comparison-status.md).

The recovered envelope resource also drives filter-specific raw controls 54–58;
its attack and sustain laws differ from amplitude controls. Version 3 filter
resources optionally enable the recovered nonlinear parallel-balance controls
for unsaturated classic parallel imports. See the
[DSP checkpoint](research/ti2-dsp-campaign-integration.md) for audible integration,
validation evidence, setup and current limits.


## Key Mode, Mono, Legato and Glide

On **SETTINGS**, **Key Mode / Legato** selects Poly, one of the four mono
modes, or Hold. The **Portamento / Glide** knob uses the original range of
**Off (0)** through **127**. Key Mode and Glide save with the preset and
restore with the MPC project.

| Key Mode | Voice allocation | Overlapping notes | Glide eligibility |
| --- | --- | --- | --- |
| Poly | Independent voices | Each note starts its own envelopes | Every new note after the first |
| Mono 1 | One voice, last-note priority | Retrigger all four envelopes | Overlapping and detached notes |
| Mono 2 | One voice, last-note priority | Retrigger all four envelopes | Overlapping notes only |
| Mono 3 (Legato) | One voice, last-note priority | Continue all four envelopes and oscillator phases | Overlapping and detached notes |
| Mono 4 (Legato) | One voice, last-note priority | Continue all four envelopes and oscillator phases | Overlapping notes only |
| Hold | Independent voices | Hold the phrase until all keys are released and a new key arrives | Every new note after the first |

Legato envelope triggering and legato-only glide are different decisions.
For example, Mono 2 retriggers envelopes even though it glides only during
legato playing; Mono 3 preserves envelopes during legato yet also glides into a
new detached phrase. Glide Off does not disable Mono 3/4 envelope legato.
There is no separate polyphonic single-trigger Legato mode in the documented
TI Key Mode list.

Mono keeps a fixed-storage stack of all 128 MIDI keys. Releasing the current
key returns to the most recently pressed key still held. Releasing a different
key leaves the current note alone. Repeated note-ons require matching note-offs;
velocity-zero note-ons act as note-offs. Sustain extends the final released
voice, but pedal-held notes do not count as physically overlapping keys. Mono
legato preserves oscillator, filter, LFO and all envelope histories. A detached
phrase starts the envelopes again. Unison remains a stack within the one mono
voice. All Notes Off clears the key stack and releases voices; Panic also clears
pitch history. Changing Key Mode clears the old voices and note stack.

Portamento works without enabling the imported TI modulation matrix or assigning
a Soft Knob. It also feeds filter key tracking. Polyphonic voices retain
independent glide/envelope state. Mid-glide mono changes and held-key returns
begin from the current glide pitch. Pitch bend and oscillator detune remain
separate from glide, and glide is not limited by the generic pitch-modulation
48-semitone clamp. Host callback partitioning does not change the sample sequence.
Raw SysEx A94 and A5 map to Key Mode and Portamento; legacy native presets and
older MPC states without Key Mode default to Poly.

**Compatibility boundary:** the four mono trigger/glide combinations and Hold
semantics follow Access's [TI manual](https://www.americanmusical.com/media/manuals_rebates/AccessVirusTIManual.pdf),
pp. 109 and 122. Access also describes glide as particularly useful in mono modes
(p. 34), rather than limiting it to mono. The manual does not specify the timing
curve, voice allocation origin for polyphonic glide, last-key fallback retrigger,
velocity inheritance, sustain interactions or oscillator reset details. Those
edge behaviors above describe Virion's tested policy, not measured TI2 parity.
Glide retains a portable exponential semitone profile (approximately 5 ms to
1.28 s time constant, with settling), **not a recovered TI2 transfer function**.
Exact timing/curve, duplicate-key history, release-return behavior and polyphonic
allocation guarantees require TI2 or an authorized emulator reference capture.
MPC hardware validation is also pending.

The processing path allocates no memory for note events, key recall or glide.
Cost is one small note-stack update per event and one glide update per active
voice per control interval while pitch is moving; Unison does not multiply the
glide-state work. Regression checks: `make build/key-mode-test`, then
`./build/key-mode-test`. The MPC build also runs `key-mode-adapter-test` for the
Mono switch and saved-state precedence.
