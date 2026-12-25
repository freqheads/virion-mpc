# Quiet preset correction and remaining mixer investigation

## Implemented: static EQ activation

Runtime correction: `7c65bcb`, based on installed-source commit
`c1d620c946632591e17cf719e772c882b25707c9`.

`Effects::setSettings` now derives static EQ admission from its actual enable
switch and non-flat band gains. Modulation and Soft Knob assignments are no
longer required for a preset's EQ to run. The same correction covers imported
and native-authored presets. Flat EQ means all gains are 0 dB (unity amplitude);
it correctly sleeps and does not add a gain boost. Explicit bypass remains dry.

Admission is cached when settings change. Removing the last reason to run EQ
clears its filter history, so bypass/neutralization cannot resurrect a stale
tail. Adding/removing assignments preserves an already running static EQ.
The old Rate Reducer ordering remains unchanged for flat EQ; active static EQ
uses the existing EQ-before-distortion order. Parameter IDs, fields, units,
serialization format, source banks, patch-volume LUT, and Master are unchanged.

### All factory presets checked

The actual two packaged MIDI banks contain 256 programs:

| Configuration | Presets | Corrected behavior |
|---|---:|---|
| Non-flat EQ previously skipped | 159 | EQ now executes |
| Non-flat EQ already admitted by an assignment | 23 | Exact original native WAV output |
| Flat EQ | 74 | Sleeps; exact original native WAV output |

The 256-program execution census checks the wet-work counter rather than merely
checking imported values. A full 6-second raw audio replay changes exactly the
159 affected programs. All 97 remaining programs are exact WAV-hash nulls.
There are no unexpected changed programs.

This restores BodyROX's actual +16/-16/+16 dB band settings, rather than replacing
its patch-volume control with a fitted output multiplier. The fresh original
control experiment measured a 14.556 dB effect from BodyROX EQ; EQ-only native
admission restores 14.570 dB in the same single-note fixed monitor. BASSLINE9
independently demonstrates the omission and its correction.

### Validation

* Focused native/imported EQ tests at 44.1/48/96 kHz: each band, boosts/cuts,
  flat and bypass nulls, assignment changes, state recall, stale-history
  prevention, ordering, and allocation-free live edits pass.
* Existing effects and bypass suites pass, including 173 effect variants.
* The complete native `make test` suite passes for the EQ-only revision.
* The stock native MPC SDK wrapper passes with all eight actual resources,
  including all 256 factory state/audio/resource tests and Engine Thread tests.
  The host simulator reports **19 passed, zero warnings, zero failures**;
  all 5,717 parameters restore and the re-saved state is byte-identical.
* ASan/UBSan pass for the EQ regression test. Broader mixer tests also pass
  sanitizers, but this does not qualify their sound.

An initial temporary SDK fixture accidentally omitted the arpeggiator
`.patterns` asset. It failed the ES Groovy readiness check. The complete
eight-resource stock rerun passes without changes to the preview driver.
The earlier speculative attribution to an asynchronous preview race was
withdrawn. These failed fixtures were cleaned and their scalar failure reports
are retained.

### Headroom limit of this correction

The three-note 48/55/60, velocity-100, 6-second stress fixture has 16 clipped
native presets before EQ correction and 24 afterward; the qualified original
reference has 22. The eight newly clipped native programs are StcatoBsBC,
ElectricKS, both Beam KS slots, Oddity KS, Heave HS, LA BASS4FZ, and CHUNK O'.
All cells are retained. Applying previously skipped authored EQ exposes
remaining source/FX/headroom differences; the correction is not a claim that
every factory program now matches original loudness or headroom. No hidden
gain reduction, limiter, normalization, or preset exception was added.

## Separate candidate: additive mixing and fixed-phase unison

Candidate `58e2f3d` is retained on `fix/ti-fixed-phase-mix`; it is **not part of
the EQ-only runtime correction**. It connects coherent fixed-phase TI lane
starts and the existing recovered sum/pan/taper adapter, removes legacy source
averaging only when original source mixing is admitted, and retains native
authored mixing. It uses existing metadata rather than adding parameter IDs.
Its unison pan/taper arithmetic needs retained raw controls, not optional pitch
tables, so the unnecessary pitch-resource admission guard is removed.

For the original authored patch controls at MIDI60/velocity100, raw patch
volume64 on both engines, this candidate changes the level deficits as follows:

| Preset | Original shipping-source deficit | Candidate minus original |
|---|---:|---:|
| BodyROX | -35.373 dB | +2.494 dB |
| BASSLINE9 | -28.511 dB | -1.259 dB |

These are real control/stage corrections, not per-preset gain offsets. However,
the candidate is **not ready for default promotion**:

* Full-bank median absolute level difference improves from9.563 to6.870 dB,
  but clipped programs increase to56 (EQ-only:24). That is an unresolved
  bank-wide headroom problem.
* Fresh original captures at notes48/60/72 and lane counts1–6, with detune set
  to0 on both engines and actual raw patch volume48, were tested against a
  prospectively declared 1 dB lane-count response tolerance. Seven of36 cells
  fail. BASSLINE9 passes; BodyROX has pitch-dependent higher-count differences.
* BodyROX's six-lane response error is1.60/2.49/5.66 dB at notes48/60/72.
  Lowering the actual source-volume control to32 leaves its note60 error
  around2.46 dB. A simple source-level saturation explanation therefore
  does not account for this response error.
* Disabling OSC3 reduces the note60 six-lane discrepancy to0.10 dB, but a
  five-lane discrepancy remains. Zeroing oscillator2 fine detune does not
  eliminate it; disabling sync changes the response again. OSC3/sync and
  lane/source phase or scheduling remain active suspects, rather than a
  single missing gain constant.
* An unfitted OSC3-level difference probe retains the OSC3 selector and
  changes only its level to0. The dominant difference is near131 Hz in the
  original and130.81 Hz natively, close to expected MIDI48. This is useful
  component evidence, not proof of phase/allocation equivalence or complete
  primary-source independence.

The candidate passes the complete native suite, native/ARM32/ARM64 SDK builds,
full and compact host checks, actual-resource factory checks, state/lifecycle,
partition/allocation tests, and ASan/UBSan. Those functional passes do not
override the failed sound/headroom gates. A test main containing many complete
Engine objects overflowed the platform stack under the changed optimization;
ASan identified it, the test instances were moved to heap ownership outside
realtime probes, and the corrected test passes sanitizers. No runtime stack
limit or audio allocation allowance was changed.

Historical experiment264's detailed per-voice vectors/source were independently
confirmed absent by their owner. Its surviving index reports7,936 exact bus
updates but **zero overflow cases**; it cannot establish missing saturation
arithmetic. The retained older audible unison comparisons also describe an
unresolved six-lane discrepancy. No hardcoded phase delay, guessed bus clamp,
fitted gain, or per-preset switch has been introduced to hide these limits.

## Reproduction and ownership

`comparison/quiet_edm_diagnosis.py` exports an explicit source revision into a
DSP Lab-owned workspace and composes the existing Virion importer/renderer,
original adapter, live readback checks and DSP Lab audio/metric/provenance APIs.
The EQ run uses `--revision 7c65bcb --phase bank`; the separate candidate uses
`--revision 58e2f3d`. `--baseline-report` records every exact null and level
change. `--phase coherent`, `--note`, `--source-volume`, and explicit `--control`
interventions reproduce the response investigations. Every fresh original
condition requires all512 matching live control bytes, two MMU mappings, and
zero emulator faults. Reports pin binaries, firmware, resources, inputs and
event geometry. No output normalization or fitted alignment is used.

`quiet-preset-fix-summary.json` records report hashes, bank-wide metrics and
the failed response cells. The `static-eq-*` reports describe the narrow fix;
`ti-mix-*`, `coherent-*`, and component reports describe the separate candidate.
Reports retain scalar measurements and hashes, not preset payloads or audio.

The other Virion owner received the EQ commit and validation evidence. No
public-main write, plugin installation, or restart was performed here. All
owned audio, source snapshots, fixtures, binaries, caches, and private-resource
copies were removed through DSP Lab and cleanup verified. Original banks,
firmware, captures, release/rollback packages and other threads' files remain
preserved. Simulator timing lines are incidental correctness output; no CPU
speedup, hardware performance or listening-equivalence claim is made.
