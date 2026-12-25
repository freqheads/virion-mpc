# Original note-retirement fade: bounded direct observations

The tested OsTIrus/TI2 Classic path uses a **64-sample, quantized linear output
fade toward zero** when retiring selected processing slots under note pressure.
The fade starts on nonzero mixer input, including both polarities. It does not
require that input to reach an exact zero crossing first.

New-note and retiring-slot lifetimes overlap. That is evidence for overlapping
allocation plus a short fade, **not** a recovered complementary, equal-power or
fixed-pair crossfade law. These are original firmware observations inside the
emulator, not recordings or measurements of physical TI2 hardware.

This follow-up adds **57 instrument renders and eight calibration renders** to
the earlier [160-render selection study](ti2-note-stealing.md). All 37 observed
renders exactly match separate unobserved controls in PCM, with identical
programs, event schedules, rate and callback geometry. The final four observer
repeats also reproduce their earlier complete trace hashes exactly.

## Evidence and controls

The authored fixture retains the earlier fixed-phase Classic sine, silent other
sources, Unison 8, zero detune/spread, flat AMP sustain, open low-pass filter,
no modulation/effects and a quiet explicit monitor setting. It is not the
256-preset EDM bank. Every instrument capture passes all 512 live program-byte
comparisons, two MMU mappings, zero DSP faults and finite, unclipped output.
There is no fitted gain, phase or delay.

The observer is a private TI2 adapter using the existing emulator debugger,
owning-DSP callbacks and the pinned DSP Lab SPSC queue. One signature-verified
original NOP is temporarily replaced by DEBUG; both have one modeled cycle.
Only one site is observed per run. Attachment precedes the diagnostic word,
and the original word is restored before detachment. Shared firmware files,
libraries and the sealed reference executable remain unchanged.

Equal modeled cycles alone are insufficient: the exact PCM controls qualify
the observations. The wrapper rejects dropped records or incomplete removal.
Earlier runs enforce these checks through successful process exit; the final
four observed repeats additionally retain all eight per-DSP zero-drop and
restored-NOP receipts. PC, instruction-counter and condition-code fields are
diagnostic context, not exact instruction/sample timestamps.

| Intervention | Direct result |
| --- | --- |
| Stock profile, ninth note at 48 kHz | Two oldest observed slots for note 36 enter retirement; other slots for that note continue. |
| Four quarter-period event offsets | Same 64-sample retirement ramp; one offset retires one observed slot rather than two. |
| AMP Release 0, 100 and 127 | Same retirement ramp despite different ordinary AMP results. |
| Callbacks 64 and 256, absolute setter spacing 256 | Same events/program and retirement ramp. |
| Ordinary note-off, Release 100 | Different release state, full admission multiplier and a gradual AMP trajectory, rather than the pressure-retirement gate. |
| Handover-restored counterfactual, seventeenth note | Same ramp on two selected slots for note 72 on the other DSP; holding sixteen does not produce that retirement. |
| Stock profile, 44.1 kHz and 9/10/11 notes | No retiring-state observation in the declared windows. Inconclusive for fade duration or maximum capacity at that rate. |

Upstream OsTIrus disables cross-DSP handover. Restoring the one original branch
per DSP remains a separately calibrated emulator counterfactual; it does not
turn the emulator into hardware TI2 evidence.

## What the direct output observations establish

In the initial pressure case, two old slots stop ordinary AMP updates while
their stored AMP level is still near full scale. The output admission multiplier
for those slots becomes zero. Their previous output weights remain available
and the original mixer interpolates toward the zero target over 64 samples.
The fade therefore cannot be identified with simply waiting for the ordinary
Release envelope to reach zero.

Independent target-preparation and ramp-end observations agree exactly with
the original integer recurrence at **38 individual channel/slot endpoints** across
ten observed pressure conditions, including repeats. For one example, the
previous gain word is 2,654,278. The initial full-precision slope is divided by
64; subsequent integer additions use a step of 41,473. The last played gain
word is 41,479, about 1.56% of the original. The next stored target is zero.
The unused accumulator residual after that last addition is not the gain of
another played sample. Thus this is a fade **toward** zero, not evidence that
the final played sample has an exactly zero coefficient.

The first mixer inputs in that example are −53,595 and −53,549; the last is
−53,856. Other phase controls give positive input. The output-ramp code reads
successive source-buffer samples without a signal-sign test to start the ramp.
This establishes that exact-zero gating of this mixer input is absent in the
demonstrated path. It does not exclude zero-crossing operations elsewhere in
oscillator generation, different rendering paths or physical hardware.

The 64-sample ramp is approximately 1.33 ms at 48 kHz. It is separate from the
earlier 21.5–28.4 ms event-to-output differential, which included transport,
dispatch, scheduling and the output pipeline. That earlier delay must not be
used as the fade duration.

The new note uses distinct slots while the old trajectories are still present.
No evidence here establishes complementary gains, a one-to-one pairing, a
constant-power crossfade, or a universal rule that a whole MIDI note must be
removed at once. Requested Unison counts, observed processing slots and MIDI
notes are not interchangeable counts.

## Reproduction, cleanup and limits

[The sanitized summary](ti2-note-stealing-fades-summary.json) records the
controls, exact arithmetic checks, provenance and limits.
`comparison/analyze_note_stealing_fades.py` reconstructs it from the private
capture reports and retained retirement witnesses. DSP Lab remains pinned to
`f0ea53cee4b6d337cccb13ffe4402716fb00cd16` for these experiments. The private
ledger retains report, binary, event, input/readback and original trace hashes.

The initially narrow observer recorded only the first slot; a separately
declared revision expanded coverage to all current AMP slots. That partial
pilot is retained. An early calibration launch timed out before producing a
usable report and is excluded from the successful counts. A mistaken static
interpretation of a loop-end NOP was corrected before its first capture.
A naive reconstruction of the final mixer accumulator from an overwritten
parallel-read operand was insufficient; that failed analysis is retained and
is not presented as a successful output replay. The gain recurrence itself
matches independently observed integer endpoints exactly.

Generated audio was removed case by case through DSP Lab workspaces. Bulk
traces and diagnostic executables are removed after retaining compact
retirement witnesses, scalar reports, hashes and unique source/build recipes.
No production DSP, voice-allocation policy, 16-note limit, resource, UI or
installed plugin is changed by this research. A production port would require
its own polyphonic, Unison, sustain, mono/legato, tails, click and CPU validation;
copying a measured fade length alone does not reproduce the TI2 allocator.
