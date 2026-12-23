# TI2 reference comparison

Shared host, capture, and comparison helpers come from
[FreqHeads DSP Lab](https://github.com/freqheads/dsp-lab).
See [setup and ownership](../docs/DSP_LAB.md) and install this checkout's pinned
`requirements-dsp-lab.txt` before running the commands below.

These tools render the current native engine and measure differences against
local Ostirus audio. They do not establish Virus preset compatibility, sound
identity or lower CPU at feature parity. Keep firmware and reference presets in
`private/` (ignored by Git).

## Calibrated native EDM comparisons

The direct reference adapter must notify the firmware of its sample rate after
boot. Older adapter builds omitted that call, producing approximately 478.9 Hz
for A4 in a 48 kHz file. Regenerate those references. `render_bank.py` now runs
authored sine probes at 44.1/48 kHz first and records the results and binary hash.
`render_native_bank.py` requires a matching calibration record and verifies
source SysEx, reference WAV and event-fixture hashes.

After building the optional direct reference adapter and preparing local banks,
patterns and wave resources as described below:

```sh
build/comparison-venv/bin/python comparison/render_bank.py \
  --bank private/edm --firmware 'private/ostirus/Access Virus TI.bin' \
  --renderer build/reference/ti2-reference --output build/edm-reference-current --count 12
build/comparison-venv/bin/python comparison/render_native_bank.py \
  --reference build/edm-reference-current/reference-manifest.json \
  --bank private/edm --renderer build/render-sequence --output build/edm-native-current \
  --arp-library private/ti2-arpeggiator.patterns \
  --wavetable-library private/virus-wave-library/ti-wavetables.vwt \
  --classic-library private/virus-wave-library/classic-waveforms.vcw
```

The native tool imports each exact staged SysEx, keeps all warnings in its
report, and renders the same notes/velocities/gates without gain or latency
fitting. It records `pending_validation` even when a render succeeds. Unsupported
HyperSaw/Wave PWM/grain/formant modes are still explicit saw fallbacks, and the
native algorithms/scales do not reproduce every TI filter/envelope/effect.
Reports are `native-comparison.json`, per-patch logs and WAVs, all local.

For a qualified full-bank trial, pass `--require-mmu` to `render_bank.py` so
rate calibration and every capture require both original DSP memory mappings.
The state-capable renderer also supports `--expected-readbacks` for comparing
each actual post-load program with an independently recorded version-12
`<bank-slot>.syx` in the supplied directory. The native renderer still imports
the unmodified source. Pass `--effect-library` to `render_native_bank.py` when
the matching MPC build uses the recovered effect resource.

`render-sequence` and `benchmark` accept a native preset, raw SysEx or MIDI bank.
An optional final index selects a bank entry (zero by default), following all
three resource arguments. Native `.virion` files do not contain host tempo;
direct bank import uses the source tempo for synced LFO/effect controls.

The original sine fixture and patch-volume sweep can be reproduced separately:

```sh
build/comparison-venv/bin/python comparison/calibrate_reference.py \
  --renderer build/reference/ti2-reference --firmware 'private/ostirus/Access Virus TI.bin' \
  --output build/volume-calibration --volume-curve
```

The optional sweep uses a reference-only `parameter` event: `frame parameter
offset value`, with flattened TI parameter offsets 0–511 and values 0–127.
It measures a sine/cosine/DC least-squares peak after 150 ms settling at each
patch-volume setting. This calibrates neutral sine output amplitude, rather
than claiming a recovered firmware gain formula or complete sound equivalence.

## Setup and native fixtures

```sh
make all test
python3 -m venv build/comparison-venv
build/comparison-venv/bin/pip install -r comparison/requirements.txt
build/comparison-venv/bin/python tests/comparison_test.py
build/comparison-venv/bin/python comparison/suite.py build/comparison
```

On a macOS Command Line Tools installation that cannot find C++ headers, add
`CXXFLAGS="-O2 -std=c++17 -Wall -Wextra -Werror -pedantic -isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"`
to `make`.

The suite creates 12 five-second stereo 24-bit PCM renders, native patches,
sample-offset event TSVs, standard MIDI files and a manifest. Stimuli include
sine/saw/pulse at MIDI 36/60/84, a filter-envelope sweep, velocity steps and
bend/sustain. MIDI is 120 BPM; set both engines' bend range to +/-2 semitones.
Native rendering has no output fade, gain replacement, normalization or dither.
All event offsets are relative to the first exported frame. Renders include
500 ms initial silence and a release tail. Native patch targets initialize
before playback. Existing demo exports retain their listening gain and fade.

The event renderer also accepts other sequences:

```sh
build/render-sequence output.wav patch.virion events.tsv 48000 240000 256
```

Rows are `frame event note value`, ordered by frame. Supported events are
`note_on`, `note_off`, `wheel`, `pressure`, `sustain`, `bend`. Bend uses semitones;
wheel/pressure/pedal use 0..1. Notes and velocities are MIDI 0..127. Event values
are validated before creating the output file. Notes at the final frame affect
state after the audio. All tools can overwrite their requested outputs.

## Reference rendering

Use the official [Ostirus release](https://github.com/dsp56300/gearmulator/releases)
and your own firmware. Put the `.bin` beside the local `.vst3` bundle. The
firmware container contains several models; Ostirus selects the TI2 model by
default. Record the release, firmware checksum, embedded version and model.
A mapping's `device_model` field records the intended model; it does not query
or change the plugin's actual model. Verify model selection separately.

Copy `ostirus-mapping.example.json` to `private/` and review a complete reference
patch mapping. The example covers only three middle-C oscillator probes. It is
provisional: opening Virus filters is not an exact equivalent of native bypass,
and firmware envelope times, gain, modulation and cutoff are not calibrated.
Unmapped fixtures are explicitly skipped. Every raw normalized parameter value
and its displayed value is recorded. Pedalboard 0.9.26 is pinned because the
adapter accesses its low-level parameter API to avoid probing thousands of
multipart parameters through its convenience wrapper.

```sh
build/comparison-venv/bin/python comparison/render_ostirus.py \
  --plugin private/ostirus/vst3/OsTIrus.vst3 \
  --suite build/comparison --mapping private/ti2-mapping.json
```

A successful load alone is insufficient. The renderer rejects silent/nonfinite
reference audio. Firmware startup, controller initialization and plugin host
compatibility must work before sound or CPU comparisons are credible. As an
alternative, import each generated MIDI into a DAW hosting Ostirus, configure the
reviewed patch and bounce exactly five seconds, stereo 48 kHz integer PCM,
without effects on the master, normalization, dither or silence trimming.

## Measurements

```sh
build/comparison-venv/bin/python comparison/compare.py \
  build/comparison/saw-60-ostirus.wav build/comparison/saw-60-virion.wav \
  --output build/comparison/saw-60-report.json
```

Reports include input hashes, RMS/peak/DC, near-full-scale sample count, level
difference, residual RMS, correlation, 10 ms envelope error and averaged spectral
magnitude error over reference bins above -80 dB relative to the strongest bin.
Spectral analysis uses 4096-frame Hann windows (or shorter for short inputs) and
50% overlap. Stereo channels remain separate. Silence is flagged and undefined
ratios use JSON null. The numerical dB floor is -240 dBFS; it does not measure a
physical noise floor. Sample rates and durations must match exactly.

No automatic time, gain or polarity fit hides errors. `--offset-frames N`
explicitly removes N leading candidate frames when it arrives late, and trims
the reference end; negative values reverse that operation. The report records
the chosen offset and remaining overlap. Preserve an unaligned report too.
Oscillator phase randomness makes residual/correlation unsuitable as sole
sound-matching criteria. Spectral and envelope errors require a reviewed patch
mapping as well; there is no automatic compatibility pass/fail threshold.

## CPU benchmark

```sh
build/benchmark build/comparison/saw-60.virion 48000 256 8 10 5
build/comparison-venv/bin/python comparison/benchmark.py \
  --plugin private/ostirus/vst3/OsTIrus.vst3 \
  --patch build/comparison/saw-60.virion \
  --mapping private/ti2-mapping.json --case saw-60 \
  --voices 8 --seconds 10 --trials 5 \
  --output build/comparison/cpu-8voices.json
```

Both paths sustain the same consecutive MIDI pitches starting at 48, velocity
100, with one second of sounding warmup. Startup and file I/O are excluded.
Compare 0/1/8/16 voices and 64/256/1024-frame buffers on an otherwise idle machine.
Process CPU sums all threads; 100% means one full core for the audio duration.
Wall-time/audio-duration is reported separately as offline real-time load.
Multiple trials report median and range; all native trials below all reference
trials is an observed separation, not a statistical significance test.

The native benchmark is standalone C++; Ostirus runs in Pedalboard and includes
host/output-array overhead. This measures their current implementations, with
unequal feature coverage. It does not prove lower CPU at identical sound, peak
callback safety, power efficiency or MPC performance. A silent reference is an
error and cannot support a reduction claim. Re-run comparisons as sound matching
and missing synthesis modes are implemented.

## Requested TI EDM bank and tested reference path

The direct reference-core adapter is the tested path on this machine. The
Pedalboard VST3 adapter returned silence, and the approved Audio Unit attempt
crashed during initialization. Keep those adapters experimental. The direct
adapter uses the same TI2 device implementation as Ostirus 2.2.30, without GUI,
plugin hosting or sample-rate-conversion overhead.

```sh
build/comparison-venv/bin/python comparison/bank.py \
  /Users/cnolet/Downloads/Virus_TI_EDM_Soundbank_2015.zip private/edm
```

The catalog validates both checksums of every 512-byte TI dump, preserves the
original archive, records patch names/positions and unsupported engine modes,
and writes local edit-buffer SysEx with correctly recomputed checksums. It is
not a native preset translator. All 256 patches in the requested bank validate.
Do not publish the generated bank dumps or include them in a plugin package.

Build the optional adapter against a separate pinned upstream checkout. No
upstream library is included in the native engine or committed to this repo.
The linked reference binary is subject to Gearmulator's GPL license; review
upstream licensing before distributing that binary.

```sh
git clone --depth 1 --branch 2.2.30 https://github.com/dsp56300/gearmulator.git private/gearmulator
git -C private/gearmulator submodule update --init --depth 1 --recursive source/cpu/dsp56300
build/comparison-venv/bin/pip install cmake ninja
build/comparison-venv/bin/cmake -S comparison/reference -B build/reference -G Ninja \
  -DCMAKE_MAKE_PROGRAM="$PWD/build/comparison-venv/bin/ninja" \
  -DGEARMULATOR_SOURCE="$PWD/private/gearmulator" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
build/comparison-venv/bin/cmake --build build/reference --target ti2-reference -j 6
```

For macOS CLT missing-header installations, add the CMake argument
`-DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"`.
Provide a local unzipped firmware `.bin`. Example calls:

```sh
build/reference/ti2-reference render private/firmware.bin \
  private/edm/bank01-patch008.syx build/comparison/saw-60.tsv \
  48000 240000 256 build/edm-elevate.wav
build/reference/ti2-reference bench private/firmware.bin \
  private/edm/bank01-patch008.syx 48000 256 8 3 5 build/edm-elevate-cpu.json
build/comparison-venv/bin/python comparison/render_bank.py \
  --bank private/edm --firmware private/firmware.bin \
  --renderer build/reference/ti2-reference --output build/edm-reference --count 12
```

`render` uses the shared sample-offset event format, validates reference audio,
and writes exact-length stereo 24-bit PCM without normalization. Internal
firmware MIDI latency is retained; measure and record alignment explicitly.
Bend probes assume the patch's bend range is +/-2 semitones; bank presets can
choose other ranges. The reference samplerate is checked after patch warmup.
`bench` repeats fresh-device initialization and one second of sounding warmup
outside timing, then measures rendering only. Original EDM patches retain their
unison, effects and modulation. Silent final blocks reject the sustained-note
benchmark; use a sustaining patch. A batch selects each bank's first patch,
then maximizes coverage of unsupported modes. Use `--count 256` for the full bank.
Native EDM renders and sound-matched CPU ratios remain blocked by the missing
native Virus preset decoder and calibrated synthesis/effects.

See [recorded results and limits](../docs/comparison-status.md).

## Native sample resources and oscillator probes

The Adam Szabo sample archive is personal-use only and prohibits bundling or
re-uploading the WAVs. Keep original samples and derived resources in `private/`.
The importer preserves their float payloads and source notice. It recognizes all
99 supplied TI table IDs and adds analytic sine at ID 0, and provides the 64
classic slots with analytic sine/triangle for the two absent elementary waves.

```sh
build/comparison-venv/bin/python comparison/wavetables.py \
  /Users/cnolet/Downloads/Adam-Szabo-Virus-Waves.zip private/virus-wave-library
build/wave-tool inspect private/virus-wave-library/ti-wavetables.vwt
build/wave-tool preset wavetable 1 0.5 build/harmonic-sweep.virion
build/render-sequence build/harmonic-sweep.wav build/harmonic-sweep.virion \
  build/comparison/saw-60.tsv 48000 240000 256 - \
  private/virus-wave-library/ti-wavetables.vwt -
```

The three optional resource arguments after block size are arp library, TI
wavetable library and classic-wave library; `-` means absent. `benchmark` accepts
the same three trailing resources after its existing arguments. Missing required
resources reject a patch instead of rendering a different sound. Preparing FFT
levels and loading files happen before rendering/timing.

For classic waves, use `wave-tool preset classic ID SHAPE OUTPUT`, where ID 0/1
are sine/triangle and 2–63 correspond to Wave 03–64. Shape 0 selects the spectral
wave; 64/127 selects saw; 1 selects pulse. This native shape implementation and
its scaling are not established equivalent to the TI.

## Native arp data and reference-scheduler checks

```sh
python3 research/extract_arp_patterns.py \
  private/firmware-analysis/private/vti_2/command.words private/ti2-arpeggiator.patterns
build/arpeggiator-test private/ti2-arpeggiator.patterns
build/comparison-venv/bin/cmake --build build/reference --target ti2-arp-check -j 6
build/reference/ti2-arp-check private/firmware.bin private/ti2-arpeggiator.patterns \
  presets/ti-edm/EDM-Soundbank-1.mid
```

The command stream is the local output of `research/inspect_firmware.py` with
`--private-images`. Extraction emits pattern data only. Pattern 0 lives in each
patch; the resource supplies patterns 1–63. The optional check uses the upstream
reference scheduler and compares actual due times, including MIDI lead. Current
runs pass 105/116 cases for the two banks, including 12 changing-key/hold cases
per run. Matching note counts/pitches/velocities and times within one sample are
required. These tests do not validate Arp>Matrix transfer behavior or host
position/seek behavior against the DSP.

The experimental Pedalboard adapters require the separate optional dependency
file `comparison/requirements-plugin-host.txt`; the tested direct-core tools do
not require Pedalboard or an installed plugin.

## Recovered native amplitude stages

`render-sequence` accepts `--ti2-envelopes PRIVATE_RESOURCE` after its positional
arguments. `render_native_bank.py` accepts `--envelope-library PRIVATE_RESOURCE`
and records its hash. Both require the user's version 2 extracted resource and
44.1/48 kHz. See [implementation and validation limits](../docs/research/ti2-envelope-integration.md).

## Recovered native classic filters

`render-sequence` accepts `--ti2-filters PRIVATE_RESOURCE`, in either order with
the envelope flag. `render_native_bank.py` accepts `--filter-library PRIVATE_RESOURCE`
and records its hash. Version 2 filter resources enable all four analog pole modes and their recovered
control/sample/dither kernels; missing analog resources reject the patch. Split
routing and separate saturation combinations remain partly approximate.
See [filter integration and validation](../docs/research/ti2-filter-integration.md).

## Complete-bank fixture equality audit

Use the same hashed EDM sources and events when evaluating new native kernels.
After rendering the whole bank, run:

```sh
python comparison/verify_bank_parity.py \
  --reference build/edm-reference-envelope-full/reference-manifest.json \
  --candidate build/edm-native-candidate/native-comparison.json \
  --bank private/edm --output build/edm-native-candidate/parity-audit.json
```

The audit returns 1 when the fixture fails exact decoded PCM equality and 2 for
invalid evidence. It checks the entire bank, source/audio/event hashes, reference
calibration, rate/length and absence of fitting. It records mismatched sample
counts, the first differing frame/channel and maximum error. Silence or clipping
makes a case inconclusive even when PCM agrees. A successful audit establishes
only that recorded fixture; it does not establish all-note/controller or hardware
sound equivalence. Aggregate spectral/envelope improvements alone cannot pass it.

Version 3 filter resources additionally enable a scoped nonlinear parallel-balance
adapter for unsaturated classic parallel imports. Generate with
`research/extract_filter_tables.py ... --version 3`. The existing envelope resource
also enables recovered filter-specific envelope controls on newly imported patches.
See [DSP integration and all-bank results](../docs/research/ti2-dsp-campaign-integration.md)
for the component checks and remaining sound mismatches.

`build/benchmark` accepts the same trailing `--ti2-envelopes` and `--ti2-filters`
resource flags as `render-sequence`. Use these flags when measuring recovered
native DSP; omitting them measures the earlier approximations and cannot describe
the current audible path. Output records resource activation/version. Resource
loading, setup and one second of sounding warmup remain outside the measured
region. Run performance trials serially after experiment workers finish; keep
same-patch sound errors alongside any CPU numbers.

After all 100 campaign references exist, evaluate a frozen improved renderer with
`comparison/evaluate_campaign_candidate.py --campaign PRIVATE_CAMPAIGN --renderer
FROZEN_RENDERER --filter-library PRIVATE_FILTERS --output PRIVATE_AUDIO_DIR --report
NUMERIC_REPORT.json`. It validates all source/event/reference/resource hashes
before rendering and requires the full 100-case campaign. Its authored probes
are separate from the 256-preset EDM-bank fixture.

The completed second campaign has 100 distinct worker reviews and fresh reference
renders. Final native-candidate measurements and serial resource-enabled CPU
trials are linked from the [integration report](../docs/research/ti2-dsp-campaign-integration.md).
The measured full-bank equality failure remains the current result.

### Original TI2 wave and HyperSaw resources (experimental)

The native comparison renderer can use decoded original TI2 wave frames/bands
and recovered fixed-period HyperSaw impulse/integrator kernels:

```sh
build/render-sequence output.wav PATCH.syx EVENTS.tsv 48000 288000 256 \
  ARP_LIBRARY SAMPLED_WAVE_LIBRARY CLASSIC_LIBRARY \
  --ti2-envelopes ENVELOPE_TABLES --ti2-filters FILTER_TABLES \
  --ti2-waves private/ti2-waves.t2w \
  --ti2-oscillators private/ti2-oscillators.tables
```

A decoded wave resource can replace the sampled-wave library (`-`) when it
contains the requested identities. The optional HyperSaw adapter requires
48 kHz. `benchmark` accepts the same two final flags. The full-bank comparison
script accepts `--ti2-wave-library` and `--oscillator-library` and hashes both.

These paths remain opt-in: exact component checks pass, but full EDM parity
fails and the current full-bank median spectral error regresses. Classic
oscillator matching, HyperSaw sync/sub/transitions, voice control/gain and
phase remain unfinished. See [evidence and extraction instructions](../docs/research/ti2-native-oscillators.md).

Version-3 oscillator resources also provide all 64 original classic spectral
waves and the recovered dynamic HyperSaw event/submix controls. Both sampled
WAV library arguments can then be `-`. See the [latest oscillator evidence](../docs/research/ti2-native-oscillators-v3.md), including the remaining full-bank regression.

The [version-4 follow-up](../docs/research/ti2-native-oscillators-v4.md) adds native
wavetable phase/frequency-FM/phase-FM processing and connects HyperSaw
CrossOscSyncFreq. Nonzero native cross-sync requires a version-4 oscillator
resource. Reimport source banks to retain the new FM/initial-phase fields.

Native Wave PWM mode 3 and its firmware/capture checks are documented in
[`ti2-native-oscillators-v5.md`](../docs/research/ti2-native-oscillators-v5.md).
The complete-bank comparison still fails parity and includes regressions; the
resource-enabled oscillator path remains experimental.

The [version-6 grain/formant follow-up](../docs/research/ti2-native-oscillators-v6.md)
adds native modes 4–7, advanced phase initialization, recovered oscillator
balance and shared audible-source calibration. It records 100 actual experiment
agents, deterministic authored probes, explicit reference-reported latency
diagnostics and the complete 256-patch audit. Aggregate spectral error improves,
but clipping rises and some groups regress; full sound parity remains unfinished.
Version-6 private oscillator resources are required for the new imported balance
controls. The core renderer/benchmark is validated; MPC packaging is not.

The [version-7 controller and readiness follow-up](../docs/research/ti2-native-oscillators-v7.md)
records 100 new actual agent investigations, recovered velocity and global bus
high-pass kernels, the oscillator-2 initialization correction, shared per-wave
readiness and classic source/pulse controls. Controlled advanced-FM probes are
close, but full-bank median spectral error regresses and PCM parity still fails.
Private envelope/oscillator formats 3/7 enable the new stages. The native MPC
resource loader and packaging remain outside this validation.

### Qualified live source packets

`ti2_source_packets.py` composes DSP Lab's JSONL reader with TI2-specific
graph layouts. `read_source_capture(path, cpu)` validates the device observer's
ordinal/call/frame sidecar instead of silently truncating mismatched files.
`cpu0_grain_component_packets(records)` validates the same-execution pair of
samplers and their continuation, including stream advances, buffer identities
and full64-word geometry. It reports excluded512-word invocations separately.
`grain_kernel_corpus(packets)` emits the existing grain checker's `M` dialect.
The archived `cpu1_grain_component_packets` recipe validates only a stateless
component; its CPU1 captures were disqualified as selected-note source evidence.

These functions do not replace golden audio,116+54 original post-load control
readbacks, fault checks, resource hashes or independent selected-note causality.
Delayed JIT PCs need their own instruction/alias qualification. Same-run graph
chronology differs from fitting callback ordinals between separate renders.
Captured-input kernel equality and actual Engine cold-source equality are
separate results. Keep cache readiness, random phase, and output gain stages
explicit; max-cutoff LPF/resonance0 retains filter/VCA coloration.

The earlier111-control isolation recipe omitted the independent LFO1/2 user
assignments raw207–210. The current recipe additionally neutralizes these to
0/64/0/64 and external input ring mix227 to0. Use fresh original readbacks and
the protocol recorded in each case; archived111-control audio is residual-
assignment evidence. See the [scope correction](../docs/research/ti2-source-isolation-lfo-correction.md).

The renderer's `--ti2-resident-wave 0|1` is a separate, default-OFF
comparison profile. Enabling it requires a loaded TI2 wave library containing
identity zero; the Engine rejects changes while voices are active. It reads
resident wave zero immediately while retaining streamed-wave warmup. Selected
source replays are exact, but the full-bank transient metric regresses, so this
is not a recommended default or a complete onset correction. See
[the third source round](../docs/research/ti2-source-exact-round3.md).

Install the pinned shared base for these optional research checks:

```sh
python -m pip install -r requirements-dsp-lab.txt
make source-packet-test PYTHON=python
```

The optional bounded native record and multisite DSP56300 capture mechanisms
were developed in DSP Lab, not duplicated here. Their local development branch
ends at `4142b0e` (including `381c90a`, `a7ed3f7` and `e5e8051`); it has not been published
or made a new production dependency. Installed DSP Lab1.1 supplies the Python
trace APIs used by this device recipe. Device captures and firmware stay private.

### Functional generator comparisons

The random-phase campaign treats matching generator behavior as the objective,
with exact words/samples retained as diagnostics. Inspect
[the main-based functional baseline](../docs/research/ti2-random-phase-functional-baseline.md)
for the 512-condition protocol and limitations. Different random starts alone
do not establish a timbre error; pitch/drift, waveform shape, harmonic balance,
level, phase relationships, grain windows and retrigger behavior still matter.

`edm_source_probe.run` honors an optional frozen `native_profile` list containing
the declared keyfollow/classic-pitch/fine-base/high-fine/resident flags. The list is validated, rejects
duplicates, and must keep keytracking enabled. A freeze without this field
preserves the historical keytracking-only native command.

`ti2_source_functional.compare_sources` composes shared DSP Lab measurements
over an explicitly selected steady region. It preserves absolute levels and
labels its spectral peak as a dominant component, not necessarily a fundamental.
This optional research adapter requires the separately recorded DSP Lab
functional-metrics development wheel; the normal published dependency pin is
unchanged. Its installation and full hash are recorded in each local experiment.
It does not fit alignment, change audio, or invent pass/fail thresholds.

The default-OFF `--ti2-classic-pitch 0|1` profile recovers ordinary classic base
pitch while preserving native continuous fine/host offsets. It requires raw
48-kHz oscillator tables, keytracking enabled and singleton unison; it is
instance-only and rejects active changes. Its [report](../docs/research/ti2-classic-base-pitch.md)
includes the full 512-condition trial, pure-sine frequency tier, regressions and
default compatibility. It is a functional base-clock model with remaining
calibration error, not the original fine-control or phase-lifecycle model.

The separate default-OFF `--ti2-fine-base 0|1` profile applies the recovered
static OSC2 fine component to eligible classic, wavetable, HyperSaw and grain
paths. It requires classic-pitch and keytracking enabled, raw 48-kHz resources,
singleton unison, unchanged native detune and no dynamic pitch offsets, FM,
sync or coupled source. It deliberately sets the evolving lower-fine operand
to zero; it does not initialize, clock or reset the original evolving state.
The existing high-fine profile retains its narrower coefficient gate when
fine-base is off. When both are on, fine-base supplies the fine interval.
See [the component report](../docs/research/ti2-fine-state-components.md) for
the complete 512-condition trial, regressions and remaining lifecycle limits.

The [round5 timing protocol](../docs/research/ti2-functional-phase-round5-protocol.md)
adds explicit released-note histories through `edm_phase_timing.capture` and
functional measurements through `ti2_phase_consistency.analyze`. The latter
uses the optional full DSP Lab pin in `requirements-dsp-lab-phase.txt` and
measures all three declared regions with a fixed target-note carrier. Paired
contrasts reuse the primary carrier list; no output alignment or per-window
pitch recentering is performed. Raw comparisons and conditional component
measurements remain separate from a functional fidelity verdict.

For the same captures, `analyze_edm_phase_startup.py` measures each scheduled
onset through onset+8192 with the primary held carriers, 2048/128 phase geometry
and 64-frame RMS bins. It validates executed control readbacks and capture
hashes before writing a fresh report. For example:

```sh
python comparison/analyze_edm_phase_startup.py --capture /path/to/contrast \
  --primary /path/to/same-source-released --output /path/to/new-startup.json
```

Use `--primary-analysis /path/to/same-source-released/phase.json` when that
primary's analysis has a different filename. These event-relative descriptors
include the residual processors and transport; they do not estimate pure
generator latency or select an onset using a threshold.

The separate `--ti2-classic-cycle-pitch 0|1` experiment supplies the recovered
first-source spectral lookup-cycle mean. It requires Classic pitch and
keytracking enabled at 48 kHz and remains default OFF. Its compatibility
checks sample instantaneous source/mode/control values every16 frames,
excluding spectral blends and KeyFollow overrides. They do not establish
stationarity or exclude every moving-control transition. The audited scope
uses stable controlled fixtures. It
does not initialize random phase or an autonomous fine-state clock. Read the
[bounded period report](../docs/research/ti2-classic-cycle-pitch-round5.md)
before using its measurements. `run_edm_phase_candidate.py` replays an explicit
frozen case list through DSP Lab while reusing hash-verified original captures;
these native replays are not new original executions.

### C9 isolated sources with static filters

`source_filter_campaign.py` compares both isolated primary sources from the
256 EDM programs in two named cohorts: `near_bypass` and `preset_filters`.
The latter restores the 15 declared static filter controls while leaving
external modulation/effect destinations neutral. LPF cutoff maximum and zero
resonance remain a practical near-bypass, with filter/VCA/mixer/output stages
still present. The uniform native profile enables the actual source keyfollow;
it does not overwrite every program's keyfollow amount.

Given a prepared, hash-frozen C9 base:

```sh
python comparison/source_filter_campaign.py --base /path/to/frozen-base \
  --output /path/to/fresh-results --phase-python /path/to/recorded-research-python
```

Use the matching archived adapter/harness with an archived C9 base, or prepare
a fresh base frozen against the current recipe. The current recipe includes the
extra shaper-off cohort and deliberately rejects the archived primary base's old
recipe hash. Do not edit a sealed freeze to make that check pass. The command
above assumes a fresh base prepared for the current adapter.
Archived harnesses remain immutable; independently audit their returned version
12 when reproducing an old run, since the original archived validator only
recorded that byte. The current adapter enforces it before native rendering.

The base contains the calibrated reference with its optional current-program
state-output interface, native renderer, resource manifest, canonical EDM
inputs, inventory and exact recipe hash. The current generic reference renderer
is not a substitute for that frozen wrapper. The adapter verifies actual
post-load readback before native rendering, and retains the completed reference
hash even if the native profile rejects a case. A failed case makes the campaign
command fail; it is not silently removed from the population.

C9 functional analysis uses the retained combined DSP Lab research wheel
`20497118943dbb0ec1361a0d849c1b0f1a9e5b473921c6e568209313aa4ba5f2`.
This is separate from its E7 analysis/native-header environments and is not a
pure direct-Git phase installation. Use the recorded interpreter rather than
silently substituting another metrics implementation. All projections preserve
their component-support flags, ordered rows and undefined values; there is no
automatic sonic-equivalence threshold or fitted correction.

The optional `--cohort preset_filters_no_saturation` changes only the separate
voice-saturation selector to Off. It is a different reference target and never
replaces either primary cohort. See the [C9 report](../docs/research/ti2-source-filter-c9.md)
and its per-case scalar CSV for results, regressions and remaining limitations.
