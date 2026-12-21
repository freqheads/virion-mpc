# Optional Classic Saw/Pulse period correction

`Engine::setTI2ClassicCycleShapes(true)` extends the existing isolated SOURCE1
cycle-period experiment to static Saw and Pulse endpoints. It is **off by
default** and requires the existing cycle-pitch profile. It changes mean period;
it does not reconstruct TI2's cold phase, fine-state service clock or note-history
behavior. There are no new Patch fields, MPC controls or parameter IDs.

## Actual original-source evidence

Three representatives were selected from their controls, before comparison
scores: bank01-patch021 OSC1 Spectral, bank01-patch000 OSC1 Saw and
bank01-patch007 OSC1 Pulse. Each used an untouched original render and a separate
instrumented render. All three observed WAVs reproduce their own untouched
goldens exactly, with all 116 neutral and 54 source readbacks, the unchanged
169-setter schedule and zero reported DSP faults. Three native pilot renders
are separate from the primary round6 campaign.

The existing explicit-input `ClassicSpectralBlock::render/finish` reproduces
2,334 warm blocks per endpoint: 7,002 blocks, 448,128 source output words,
238,068 voice-state words and 168,048 work words, all exact. This replay compares
captured inputs with original arithmetic results; captured state is not injected
into native audio.

The common qualified profile is 48 kHz, two internal steps per output and
64 output words, scheduler gain `0x7fffff`, scheduler wrap `-0x800000`, waveform
reset `-0x7ff000` and rate correction `0xc000`. The stored scheduler/reset law
therefore supplies the mean cycle advance without fitting pitch or phase.

Code qualification is mode-specific. The two deferred self-patching sites admit
NOP/JSR at P478 and NOP/JSES at P4EC. Other captured kernel words are stable
**within each endpoint mode**, not identical across modes: P472 and P4C3 also
select fixed Spectral versus Saw/Pulse paths, represented by the existing warm
kernel's `saw` flag. An initial overbroad constant-code check and a script syntax
failure remain archived; corrected qualification did not discard their records.

Proof receipt SHA256:
`ed3f7e798fe4b9e03a89c8dd70f5bc515006aa8994eff2c7b5341cebde5fe26b`.

## Separate 512-source trial

Two fresh native replay banks use the same 256 EDM programs, separately isolated
OSC1/OSC2, qualified released three-note recipes, resources, original reference
audio and parent cycle-pitch profile. Only the new extension differs. There are
1,024 native executions and **zero new original executions** in these banks;
they are separate from the 1,024 round6 gap-contrast pairs.

| Result | Count |
| --- | ---: |
| Extension OFF reproduces prior cycle-ON WAV bytes | 512 / 512 |
| Extension ON changes / leaves unchanged | 61 / 451 |
| Changed raw spectral scores improve / regress | 52 / 9 |
| New clipped / silent cases | 0 / 0 |
| Changed note/channel regions with paired defined rate measurements | 364 / 366 |
| Defined conditional median-rate errors improve / regress | 364 / 0 |

Across those 364 defined regions, median absolute rate error changes from
0.0631667693 Hz to 0.00000424469 Hz. Rates are conditional interval averages
about fixed original carriers, not instantaneous frequency or proof of waveform
equivalence. The two remaining regions, bank02-patch047 OSC1's third note in
both channels, have undefined candidate rates at the existing amplitude floor.
This source is extremely quiet (dominant components about -131 dBFS original,
-137 dBFS native); its missing measurements remain in the CSV, without changing
the carrier, floor or acceptance policy. No automatic sonic pass threshold is
introduced.

The Saw pilot moves from approximately 220.3073 Hz to 220.3395 Hz, near its
original's measured 220.3395 Hz. Its mean-period improvement does not establish
sample phase or complete source-history agreement. The nine raw spectral
regressions are retained, including the worst case; no per-preset selection or
default promotion is made.

All primary metrics use raw offset0 audio with no fitted gain, pitch, phase,
time shift or normalization. LPF1 cutoff127/resonance0 remains a practical
near-bypass: filter/VCA/mixer/output coloration is still present.

## API, guards and replay

Enable keyfollow, Classic pitch and the existing cycle profile before enabling
this child profile. The CLI exposes:

```text
--ti2-classic-keyfollow 1 --ti2-classic-pitch 1
--ti2-classic-cycle-pitch 1 --ti2-classic-cycle-shapes 1
```

The candidate runner adds `--cycle-shapes 0|1` alongside `--profile 1`.
Resource prerequisites, 48 kHz and inactive-voice setup are required. While the
child is enabled, removing required Classic tables or disabling its parent is
rejected. Existing `--ti2-classic-cycle-pitch 1` retains its Spectral-only
behavior when the new flag is omitted or zero.

Eligibility retains singleton/source1/mix0/FM0/sync0 and static-control guards.
Saw requires exact shape64/127 and Pulse shape1 with nondegenerate width;
digital wave ID0, recovered gain/width semantics, fine0, zero detune, saturated
source1 attenuation, muted ordinary source2 and no audible sub/noise/OSC3/ring
are required. Wave blends and independent KeyFollow overrides are excluded.
Unsupported settings keep the existing path. No inferred seed, artificial tick
or state reset is added.

Portable validation covers default-OFF setup and CLI rejection. Actual-resource
tests cover both basic and Classic endpoints, notes57/69/81, exact block1/37/256
partitioning, allocation-free rendering, unsupported-scope nulls and lifecycle
dependencies. Independent warm replay and sanitizer results accompany the
final validation receipts.

Final `make test` and `comparison-test` pass. The native MPC build verifies all
455 bindings and 256 complete actual-resource EDM snapshots at 44.1/48 kHz;
19 SDK host checks pass with zero warnings. Skin tests pass 29 of 30, with the
optional legacy wavetable-resource check skipped because that separate resource
is absent; the actual native oscillator/waves pair is tested. Tracked skin pixels
were restored after environment-dependent PNG regeneration, and the skin suite
was rerun. This validates the existing default MPC path; the new experimental
profile has no MPC selector. No device installation or package is part of this
change.

Same-investigator099 supplemental review receipt SHA256:
`d44e50da6229ea8b387c65b6801dd8b70d855dafbcbef39428221b6fb81df186`.

Machine-readable results are in [the JSON](ti2-classic-cycle-shapes.json),
[all 512 scalar rows](ti2-classic-cycle-shapes.csv) and
[changed-case timing rows](ti2-classic-cycle-shapes-timing.csv). Firmware,
extracted resources, snapshots and audio remain private.
