# Remaining quiet and clipped presets

The remaining level defects are **not fixed** by this continuation. No new
production audio change is activated. The previously merged native Room and
Feedback corrections remain on main. A phase-only change and an output-gain
adjustment are not substitutes for the missing connected behavior.

The new comparisons use native `3b1fa2e9`, the unchanged calibrated local
reference, the same 18 resources, 48 kHz / block 256 / 262,144 frames,
notes 48/55/60 at velocity 100, note-on 65,536 and note-off 196,608.
Stock Unison, ARP and tempo are retained. There is no fitted gain, pitch,
phase, delay or normalization. Full and held results are separate.

The local checkout was subsequently fast-forwarded to public main `f097bbd1`,
preserving its desktop and native source work. The measurements below do not
claim to qualify that newer source. No push or installation occurred.

## New causal controls

Twenty-four original and eighteen native calls complete. Every original preset
has identical initial/final 512-byte program readback, two real MMU mappings,
zero emulator faults and matching endpoint calibration. Stock recordings
reproduce the frozen original and native goldens. All capture workspaces are
removed. One earlier inventory setup stops after calibration, before its first
preset call; its failure record remains private and is not counted as a
completed comparison.

| Preset | Stock full level error | Wet effects neutralized | Modulation neutralized | Flat amplitude envelope |
| --- | ---: | ---: | ---: | ---: |
| Cut KS | −19.332 dB | −6.007 dB | −8.659 dB | −18.574 dB |
| Opener1 BB | −13.098 dB | +0.008 dB | −13.098 dB | −13.156 dB |
| Clubing KS | −9.635 dB | −7.353 dB | −1.482 dB | −9.643 dB |

These are independent group interventions, not production bypass proposals.
The modulation intervention includes dedicated depths, matrix sources, velocity
depths and Punch; it does not isolate a single writer. Clubing's native stock
and modulation-Off captures are byte-identical. Its original changes strongly.
This corroborates the separately established missing velocity-to-Patch-Volume
consumer; it does not validate the previously isolated gain-placement candidate
or clear that candidate's clipping regressions.

Cut has both modulation and wet-chain dependencies. Its quietness is not
explained by its amplitude-envelope settings alone. Opener1's near-zero
full-window wet-Off error must not be described as waveform or held parity:
its held error in that condition is still +8.544 dB.

## Opener1 insert and delay interaction

A second matched experiment independently disables one stage group:

| Condition | Full level error | Held level error |
| --- | ---: | ---: |
| Stock | −13.098 dB | −8.245 dB |
| EQ Off | −11.653 dB | −9.217 dB |
| Delay Off | −8.989 dB | −2.217 dB |
| Distortion Off | −4.094 dB | +0.996 dB |

Distortion and delay each contribute. The result does not justify changing only
the EQ gain or bypassing the authored processing. All these conditions have
zero final near-rail samples in both engines.

A separate read-only owner-thread probe samples the retained original Medium
selector and its two legacy control words during the held note. The original
selector and both words match the native `LegacyPart` mapping. The probe's
default and enabled recordings reproduce the stock golden exactly, with all
reference gates intact. This closes the suspected static legacy-control
mapping discrepancy for this observation. It does **not** establish consumed
input/output vectors, native/original bus units, stage ordering or exact
instruction timing. The raw snapshot and copied reference-only sources remain
private; no original tables or vectors are published.

The next causal boundary is the signal entering and leaving the Medium graph,
then its delay ingress and post-FX volume consumer. Existing recovered
given-word kernel checks cannot establish that the ordinary floating Engine
supplies the corresponding original bus signal.

## Phase and excess-clipping branch

The retained isolated Classic phase candidate completes all 300 presets.
Native near-rail samples increase from 84,388 to 84,668. Every regression
remains retained. The fresh two-sine controls show why a phase-only activation
is unsafe: correcting false Phase1/127 cancellation creates roughly
−99.4 dBFS held output at Phase64, where the original is about −40.6 dBFS.
The original's two sources have slightly different evolving frequencies;
the native probe gives both the same frequency. A fitted detune or invented
startup history is not inserted to mask this connected source-clock defect.

LA BASS still has 41,332 near-rail samples versus zero original, and Beam has
9,991 per occurrence versus zero original in the retained full-preset screen.
BodyROX is a different classification: 21 native versus 313 original samples.
Near-rail samples alone are neither proof of an internal overflow nor evidence
that every reference patch should be completely free of saturation.

The [scalar receipt](../validation/quiet-clipping-continuation.json) and
[all 36 new regional rows](../validation/quiet-clipping-continuation.csv)
record the bounded findings and provenance. No blanket amplification, limiter,
preset exception, relaxed gate, device result or complete sonic-parity claim
is part of this continuation.

## Publication integration

The documentation-only publication is based on public main `ae04eb0f`,
preserving its newer native delay recovery. Historical measurements retain
their tested source above. JSON/CSV integrity, local evidence hashes, relative
links and cleanup receipts are checked for publication; no audio was rerun
and no runtime DSP change is included.
