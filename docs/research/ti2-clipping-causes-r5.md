# TI2 EQ import scale and native rhythm-delay feedback

This followup fixes two demonstrated causes of excessive level rather than
adding an output limiter or reducing the global volume. It is based on
`afa80cd1492113230526e8ce617a4bd500c0a69b`; the separate R5 CPU research
candidates remain outside this clipping change. No device deployment or CPU
speedup is established by this work.

## EQ control units

The importer interpreted TI low/mid/high EQ gain as approximately −24 to
+24 dB. The original OsTIrus TI control descriptor specifies quarter-dB steps:
raw 0→−16, 64→0, 96→+8, 126→+15.5, and 127→+16 dB. The upper endpoint expands
the final MIDI value; multiplying the previous bipolar conversion by 16 would
still get that endpoint wrong.

An unchanged calibrated TI2 reference confirmed the positive low-shelf scale.
The four captures used the same isolated Sine source, note 45, low master level,
fully open LPF1, fixed setter schedule, 48 kHz and 256-frame callbacks. All 169
requested controls matched fresh version-12 current-program readback; both DSP
memory mappings initialized and no emulator faults occurred. Two neutral-gain
captures were PCM-identical. Raw 96 and 127 measured +7.7776 and +15.7649 dB
against neutral, within the predeclared 0.35 dB shelf-transition allowance of
the nominal +8/+16 dB. These observations distinguish the physical scale from
the previous +12/+23.625 dB interpretation; they do not prove every native EQ
coefficient or frequency/Q mapping.

Only imported EQ gain changes. Native-authored ±24 dB controls, parameter IDs,
Patch fields, saved native values and original SysEx bytes retain their meaning.
Reload the original SysEx or regenerate factory native presets to obtain the
correct conversion; previously saved native EQ values are not blindly rescaled.

In the full 256-program Expanded-ON experiment, the gain correction cleared
nine clipped presets, reducing the clipped count 22→13 and near-full-scale
samples 1,126,294→699,613, with no newly clipped presets. The separate legacy-OFF
256-program WAV/metric null was exact. This is not an overall fidelity win:
raw spectral-error median changed 37.5657→37.9210 dB, with 25 improvements,
157 regressions and 74 exact WAVs. Other native effects remain approximate;
the wrong gain had partly compensated other mismatches. Expanded Effects is
not enabled automatically by this change.

## Rhythm-delay feedback

The native patterned delay divided its audible tap sum by √N, then sent that
same sum around the feedback loop. Coherent taps therefore multiplied feedback
gain by √N. With left/right tap counts NL/NR, the small-signal DC loop radius
was `feedback × (NL × NR)^(1/4)`. Legal five/five taps and feedback 0.95 give
approximately 2.124, allowing a tiny excitation to grow during silence.

At 48 kHz with recovered preset data, a 0.0001 input for 50 ms followed by
12 seconds of zero input reached 68.116 before the ±32 storage guard; the
audible tap sum reached 71.554. There were 1,112,636 clamped channel writes.
The observed stored samples matched the predicted pre-limit feedback values.

The correction keeps the audible tap sum and delay positions intact and feeds
the mean of those taps back instead. The recirculating pickup has unity DC
gain, keeping the legal feedback range below unity. Repeats intentionally
change where the old loop was over-amplified. This is a native stability fix,
not a claim that the complete TI2 delay topology has been recovered.

The regression covers small excitation, fixed long silence, live feedback and
mode edits, disable/reenable and reset at 44.1/48 kHz. All 20 cases across the
no-resource/recovered-resource fixtures fail before the correction and pass afterward under normal contraction,
contraction disabled and ASan/UBSan. Feedforward-only tests preserve all 136
tested outputs exactly; 60 non-pattern and 68 earliest-echo checks also retain
their bytes and history. Each combined stream includes both resource conditions.
The maintained test also runs without private assets.

## Evidence and remaining work

Private stage observations replayed the 22 Expanded-ON clipped presets and
their OFF counterparts. All 44 instrumented WAV hashes matched the retained
uninstrumented outputs. Each ON program actually exceeded unity before the
final Engine clamp; this was not merely a near-full-scale metric threshold.
The first observed over-unity stage was EQ in 15 cases, Character in four,
Chorus in two, and Distortion in one. The separate rhythm-feedback instability
does not explain those 22 short-bank outcomes.

The full native/CLI/comparison suites pass. The final combined two-fix code
also preserves the authored compatibility stream and all 256 actual-resource
programs under both source profiles, with production and disabled contraction:
10,622,016 authored bytes and 33,562,628 bank bytes per arithmetic profile match
the baseline exactly. These compatibility fixtures do not exercise the
intentionally changed patterned-feedback domain as an exactness claim.
The regression and independent
review retain the intentional repeat changes and unresolved cases. Descriptor
evidence also identifies frequency/Q mapping differences, and rectifier gain,
DC removal, Character, chorus/phaser headroom and nested reverb feedback need
their own original-transfer tests. No arbitrary global attenuation, shortened
release, per-preset switch or extra limiter was used.

All original firmware, extracted resources, state snapshots and audio remain
private. Public scalar provenance accompanies this report. Desktop correctness
and the separate retained CPU study do not establish MPC performance, listening
acceptance, universal stability or complete TI2 sonic parity.

## Integration with newer main

The merge onto `dfd0104821ed384563834cadf8699cc407859e5c` preserves its Soft
Knob/matrix handling, oscillator layout and shared delay-history API. The
feedback correction now covers both the complete Expanded chain and the
selectively enabled legacy delay bridge. Four added bridge cases verify that
the processor reads and writes the caller's history, produces real echoes,
decays after excitation, and clears on reset. With private resources the
combined regression contains 24 cases; without them it contains 12.

Newer main can enable EQ through legacy modulation routing. The corrected
import units can therefore intentionally change audio in that path too. The
older 256-program legacy-OFF null above belongs to its explicitly named
`afa80cd` cohort, not every later main revision. A separate merge compatibility
check neutralizes the three EQ base gains and selects nonpattern delay mode 1
in both implementations while retaining all other imported controls. Its
256-program/two-source-profile streams match under production and disabled
contraction. This is a neutralized-domain compatibility check, not a new stock
fidelity or clipping measurement. The adjacent integration JSON records the
final validation results.

The final integration also preserves `91767c01f3ef9ad72fed6e7a15fe4a99f8e663d0`
(MOD/ARP UI and TI playback/send updates). The same full suite, 24-case
red/green stability matrix, two exact neutral-domain streams and resource-backed
MPC adapter checks passed again against that newer tip. Both validation
receipts are retained; no older cohort statistics were substituted.
