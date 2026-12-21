# Functional classic base-pitch profile

**Comparison scope correction:** the historical 512-source trials below used
the 111-control isolation recipe, which omitted LFO1/2 user assignments. Their
raw measurements and OFF/ON compatibility results remain valid, but they do
not establish an all-LFO-off comparison. The profile remains opt-in. See the
[isolation correction](ti2-source-isolation-lfo-correction.md); corrected-cohort
results must be reported separately.

`Engine::setTI2ClassicPitch(true)` enables a default-OFF, instance-only research
profile for ordinary classic generators at 48 kHz with singleton unison. It
requires the original raw oscillator resources and explicit classic keytracking.
The renderer exposes `--ti2-classic-pitch 0|1`; append it to an existing verified
resource command using `--ti2-classic-keyfollow 1`. It is not stored in presets
or enabled by the MPC adapter.

The profile corrects the generic DDS base using the recovered source pitch
frontend: coarse tuning, keyfollow, transpose and allocation-dependent pitch.
The source coordinate has 4096 units per semitone. A neutral MIDI69/coarse64/
keyfollow96/transpose64/allocation0 input through that same frontend provides
the physical 440 Hz anchor. This is a functional clock model, not bit-exact
reconstruction of the original classic oscillator clock. Original neutral
frequency residuals around 0.3–0.4 cents remain explicit.

The caller multiplies its existing generic increment by the recovered-base to
legacy-base ratio. Native fine detune, bend, modulation and user transpose
offsets therefore retain their continuous behavior. Source1's correction is
independent of source2 fine. The profile preserves the existing fine adapter;
the original fine-control law is a separate unresolved component. In particular,
a tested original maximum-fine interval is about 51 cents while the native
adapter supplies 100 cents. No fitted frequency correction is applied.

The subsequent [classic high-fine follow-up](ti2-classic-high-fine.md) recovers
a bounded source2 interval when this profile and the separate high-fine
profile are both enabled. Its corrected-cohort results are separate from the
historical trials below; lower-fine behavior remains unresolved.

Current original execution joins establish 2092 exact raw-pitch/classic-lookup
records in the initial two-note fixture. Twenty-two fresh source/note/coarse/
keyfollow conditions reduce maximum absolute single-component frequency error
from 15.776 to 0.439 cents: 19 improve and three remain unchanged. Separate
retrigger checks track the original allocation-dependent pitch variation.
These results do not establish correct free-running phase retention or fixed
phase-control mapping.

The improved source-local implementation replays all 512 canonical isolated
conditions from the 256 EDM presets, against revalidated immutable originals:

| Measurement | Baseline | Profile ON |
| --- | ---: | ---: |
| Full-render median spectral RMSE (dB) | 13.673186 | 13.370624 |
| Median absolute frequency error, 31 measurable pure-sine conditions (cents) | 0.943678 | 0.305086 |

Of 333 changed WAVs, 248 improve and 85 regress under the raw spectral metric;
179 remain identical. The pure-sine tier has 26 frequency improvements, no
regressions and five unchanged conditions. No new clipping or silence appears.
All 151 selected advanced-source WAVs remain identical. The sine tier supports
a frequency conclusion; a dominant grain/formant peak is not automatically a
fundamental. The remaining filter/VCA and output stages also affect endpoint
metrics. These measurements are not a claim of complete generator parity.

The final API/CLI renderer separately reproduces all 512 profile-ON trial WAVs
byte for byte. Profile OFF reproduces all 512 prior baseline WAVs byte for byte.
Existing keytracking-only behavior is unchanged. Lifecycle checks reject active
profile changes, missing prerequisites and removal of required raw resources.
Native/CLI/comparison suites, callback partition checks, allocation checks and
real-resource ASan/UBSan pass. The large sanitizer test uses a 65520 KB stack
and disables unsupported macOS leak detection.

The [scalar report](ti2-classic-base-pitch.json) records provenance and limits.
The new 100-investigator random-phase campaign remains ongoing separately;
this is a tested component milestone, not its final report. Firmware, tables,
state captures and audio stay private. No MPC build, installation or performance
claim is attached to this profile.
