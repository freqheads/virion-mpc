# Native TI2 oscillator counterfactual campaign

Completed on `codex/ti2-native-oscillators`, based on `0249e1d`.
All 100 actual independent experiment agents (201–300) are terminal. Their
identities and result hashes were verified; the retained agent states are
completed. Workers ran in batches of two. Reused captures and root replays are
not additional agents. See the [campaign record](ti2-native-oscillators-v9-campaign.md)
and [machine-readable ledger](ti2-native-oscillators-v9-campaign.json).
Complete EDM-bank, PCM and hardware equivalence remain unfinished.
The tested native implementation is committed as `fbda3be`. The
[numeric report](ti2-native-oscillators-v9.json) contains frozen hashes and results.

The different approach in this campaign is to intervene on registers and persistent
state at actual running DSP instructions, replay the original source block, and
independently express the arithmetic in ordinary C++. Captured program words are
research inputs. Native audible processing does not execute firmware, interpret
opcodes, or use a DSP virtual machine. Firmware, wave data, tables, snapshots and
audio remain private and ignored.

## Integrated scope

The compact coupled spectral source includes phase and residual recurrences,
interpolation, deferred coefficient updates, six-word source state, initialization,
block priming, and the original raw-sample output compensation. Immutable
coefficients come from optional version-8/9 resources. The raw source profile is
explicitly opt-in (`ti2ClassicCoupled`): renderer selection depends on DSP load,
not merely the oscillator mode. Free-phase initialization, alternate renderer
selection, nonzero fine-detune drift and arbitrary source shapes are not generally
supported by this audible coupled path.

Version 9 retains original coarse, keyfollow, transpose, fine-detune, unison-detune
and initial-phase controls when importing TI512 patches. Exact prepared pitch is
consumed by advanced wavetable, PWM, grain/formant and HyperSaw producers. Generic
classic DDS retains its existing pitch path. Source2 requires raw fine-detune zero
and zero native detune; source1 remains independently eligible. Coarse pitch uses
its original twelve-note remainder table, rather than assuming equal temperament.
Pitch is stored/truncated before conversion to the advanced working coordinate.

The native allocation model starts at cursor zero, performs the original 55
constructor allocations, and implements the lazy 16-entry wrap. Fixed phase does
not consume allocation entries. Odd unison counts allocate a singleton before
pairs; each pair shares an allocation word. The signed unison pitch ordering and
nonlinear raw505 control are retained. The actual UI clamps unison to six voices;
low-level seven/eight-voice research cases do not justify expanding the importer.

The independently validated single-source spectral and unison amplitude/pan
helpers are present as native math. Their existence does not mean that automatic
renderer selection or the full bus scheduler has been reproduced.

## Component evidence

* Coupled compact kernel: 40 captured blocks, 2,560 raw source samples exact.
* Streaming initialization from raw controls, without snapshot state: 1,792
  postfilter samples and 952 voice words exact; callback partitions exact.
* Two additional phase64/127 streaming cases: 512 samples and 272 committed
  voice words exact.
* Public prepared-pitch API: 64 per-voice cases / 384 source, advanced and
  attenuation words exact against independent original-opcode results, under
  address/undefined-behavior sanitizers.
* Single-source spectral kernel: 8 independent cases / 512 outputs exact;
  not automatically selected in audible playback.
* Public unison helpers: 137 amplitude and 8 pan cases exact under sanitizers.
  Separate bus investigation reconstructs 7,936 live bus updates exactly.
  These have no additional N division. N4/N6 source cursor/phase differences
  remain; zero pre-saturation overflows were observed in those captured intervals.

These scopes do not establish whole-firmware, JIT, or hardware equivalence.
The full interpreter emits out-of-range read diagnostics during initialization;
scoped source output/state exactness does not validate those unrelated reads.

## Audible evidence and limitations

Twenty controlled wavetable/PWM/grain/formant carrier cases have raw steady
spectral RMSE around 0.16–0.33 dB. Secondary comparisons use the unchanged reference
API's documented −255-frame offset and reach correlation at least 0.9999999977.
No gain, pitch, or delay was fitted. A roughly −0.05 dB level difference remains.

Two additional high-phase/high-note heldouts use phase64/wave31/PW64/note84 and
phase127/wave63/PW127/note108. Raw zero-offset spectral RMSE is 0.798714 and
0.340465 dB. The documented-latency diagnostic correlations are 0.999999999721
and 0.999999999632, with spectral RMSE 0.050230 and 0.050561 dB. Correlation is
insensitive to a scalar level error; these are close restricted matches, not PCM
identity. Private evidence is in `private/oscillator-integration-v9/phase-heldout-audible/`.

Exact coarse conversion reduces heldout raw25=63/65/71 raw spectral errors from
20.44/21.68/14.79 dB to 0.254/0.173/0.095 dB. These isolated improvements do not
predict a full preset's behavior while modulation, effects, envelopes, filters,
free-phase drift and bus scheduling remain incomplete.

The frozen scoped-pitch bank renders 256/256 presets with no failures or silence.
Compared with frozen v7, primary zero-offset median spectral error changes from
21.438674 to 21.510536 dB; 48 presets improve, 48 regress and 160 are unchanged.
Median envelope RMSE changes from 0.067406 to 0.068409; clipped patches increase
from 6 to 7. This is **not an aggregate improvement**. A preserved earlier
preliminary incorrectly supplied advanced increments to generic classic DDS and
had median 21.682805 dB. That producer-scope mistake is corrected in current code.
Neither result demonstrates complete EDM-bank matching.

## Verification

Authored tests cover allocation constructor consumption, paired/lazy-wrap
allocation, unison index ordering, transpose endpoints, source isolation,
nonfinite input rejection, fractional amplitude retention, pan endpoints and
legacy profile rejection. Private-resource engine tests cover audible FM,
callback partitions and zero render allocations.

Native control tests pass address/undefined-behavior sanitizers. The many-engine
resource test passes with a 64-MB stack under instrumentation; the default
sanitizer stack overflows in the existing multi-instance harness. Normal optimized
resource tests pass with the default stack. Full native and CLI checks, current-resource engine sanitizers, legacy-v7/v8
compatibility checks, 27 frozen audible replays and 40 fresh compact-block
sanitizer checks pass. The final default bank is byte-identical to the scoped
baseline for all 256 presets. All 100 experiment results and the serial CPU comparison are complete.

## Reproducing optional resources

`research/extend_oscillator_tables.py` extends an unchanged version-7 private
resource using matching 48-kHz classic-profile X/Y snapshots. Pass the base,
X snapshot, Y snapshot and private output path; `--version 8` reproduces the
legacy profile and the default version 9 adds exact raw-pitch data. An optional
`--manifest` records input/output hashes. The version-9 output reproduces every
current private resource token exactly. Snapshot sizes, 24-bit storage, runtime
constants, sample-rate agreement and input/output aliasing are checked. The
native resource loader remains the final schema/range validator. Captured
profile coefficients do not establish global producer invariance.

## Subsequent saw/pulse and unison integration

The same compact native source now supports two additional explicitly guarded
FM-modulator profiles: shape64/PW32 and shape127/PW64, note69, phase1, FM32,
grain/formant mode7 with carrier identity13, mix1 and no ring modulation. Both
use the shared verified residual/history kernel with named saw phase/refresh
math and data-dependent pulse behavior. No runtime opcode selection is used.
Cold initialization and five consecutive public-source blocks match 320
postfilter samples and 290 compact persistent words under sanitizers, after
independently applying the already proved finish/postfilter to original captures.
The limited inactive backup descriptor for this carrier is retained separately.

Identical-resource audible before/after probes reduce raw steady spectral RMSE
from 6.682518 to 0.280631 dB (saw), and 6.753148 to 0.223619 dB (pulse). Secondary
documented-latency correlations are 0.999999999747 and 0.999999999658, with
roughly 0.0502 dB remaining level error. These add two controlled cases, bringing
the total described here to 24 including the two high-phase heldouts. These
profiles do not establish arbitrary shape, note, width, FM, or renderer support.

`ti2UnisonMix` connects the recovered signed-index taper and piecewise pan through
an **experimental relative volume adapter**, enabled only by explicit native
preset opt-in. Raw Panorama10 and spread506 are retained on import. The Panorama
endpoint expands127 to128, saturates, then clears its marker bit; a generic
bipolar conversion misses that endpoint. Full original bus coefficient ramps,
VCA composition, cursor scheduling and quantization are not replaced here.

For fixed-phase, zero-detune, zero-FM controlled probes, native/reference level
error becomes −0.05038 dB for N2/N3/N4, from −3.57220/−8.00918/−10.28805 dB.
The original taper and absence of N division establish this response; no
measured gain ratios are used in code. N1 is unchanged. N6 still has correlation
about 0.9086 and becomes +3.84382 dB too loud, so source scheduling must be resolved
before generalizing this adapter.

A full-bank experimental trial enables the adapter only for N2–N4. Compared with
the scoped-pitch baseline, 64 presets improve, 11 regress and 181 are unchanged;
median raw spectral RMSE falls from 21.510536 to 19.430487 dB and median envelope
RMSE from 0.06840939 to 0.06780596. All 181 disabled presets are byte-identical.
Clipped presets increase from 7 to 10; the three new clips (bank01-patch099,
bank02-patch037, bank02-patch049) are unclipped in the reference. Consequently
this remains opt-in, without changing automatic default preset playback.

The bank tool now accepts separately hashed experimental native preset overrides.
It retains original source/reference integrity checks and explicitly preserves
source host tempo (`63+raw144`) using `render-sequence --tempo`. This matters:
`.virion` presets do not implicitly restore host tempo. A preserved earlier
trial omitted that override, changing 33 disabled presets through clocked LFOs
and effects. Its 19.168883-dB median is confounded and must not be attributed to
unison. The corrected trial is in
`build/edm-native-unison-v9-source-tempo/native-comparison.json`.
An authored 93-BPM clocked-modulation regression verifies byte-identical direct
and converted-preset renders with explicit tempo; malformed tempo values fail
before creating output.

## Backend and quality diagnostics

Passive callbacks preserve every PCM word of the default JIT N1/N4/N6 reference
fixtures. Identical-lifecycle interpreter output differs under N4/N6 unison
load, and passive captures show different quality-mode choices. This invalidates
using interpreter source cursor origins alone as evidence of golden JIT timing.
The original golden JIT remains the primary audible oracle.

A separately copied JIT quality override is a counterfactual diagnostic only.
Fresh final-native N6 comparison over frames 48000–90000 gives secondary
documented-latency correlation 0.90860 against default JIT and 0.94343 against
forced high quality; level errors remain +3.8444 and+3.4137 dB. Quality alone does
not solve the mismatch. No quality threshold, measured voice delay, or gain ratio
is fitted into native playback.

## Final CPU comparison

The [CPU report](ti2-native-oscillators-v9-cpu.json) records five paired trials
per workload, alternating native/reference order, after both campaigns finished
and the other chat explicitly confirmed a quiet window. Each trial renders
three seconds after one second of sounding warmup. Resource loading, setup and
file I/O are excluded. Values are process CPU time divided by audio duration,
expressed as a percentage of one core on this Apple M2 Pro, at 48 kHz/256 frames.

| Workload | Held notes | Virion median | Ostirus median | CPU reduction |
| --- | ---: | ---: | ---: | ---: |
| EDM bank01-patch072 | 8 | 10.7002% | 38.5604% | 72.25% |
| EDM bank02-patch043 | 8 | 12.8519% | 42.2534% | 69.58% |
| EDM bank01-patch010 | 8 | 6.4754% | 37.6544% | 82.80% |
| Guarded saw FM source | 1, MIDI 69 | 2.3978% | 39.9869% | 94.00% |
| Guarded pulse FM source | 1, MIDI 69 | 2.3749% | 39.7523% | 94.03% |

Every native trial is below every corresponding reference trial. The three EDM
workloads have unequal sound. The two source probes are restricted close matches
with the remaining approximately 0.05-dB level error and documented reference
latency; they do not establish PCM equality. These measurements therefore do
not prove lower CPU at equal sound across the bank, a formal statistical
significance result, peak callback timing, plugin GUI/host cost, or MPC performance.

The controlled CPU adapter selects MIDI 69 explicitly so the bounded native
source is exercised. Its separately built JIT reference links the unchanged
original libraries and reproduces two golden reference WAVs byte-for-byte. The
golden reference binary remains unchanged. Raw trial values, hardware details,
source/resource/binary/library hashes and scope limits are retained in the report.

The default bank still has median spectral error 21.510536 dB versus v7's
21.438674 dB. The experimental unison result 19.430487 dB remains opt-in because
of its new clipping failures. Completing modulation, gain staging, renderer
selection, stochastic initialization and full voice scheduling remains necessary
before claiming complete EDM-patch matching.
