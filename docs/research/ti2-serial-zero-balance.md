# Serial balance-zero endpoint correction

The historical 110-control bank numbers below are superseded for oscillator/filter
isolation: Character amount zero did not bypass every Character algorithm.
The causal endpoint tests remain evidence for the routing correction. See
[the final comparison](ti2-osc-filter-parity.md) for the corrected 111-control bank.

Virion previously applied Filter2 after Filter1 for every serial balance value.
The TI2's zero endpoint selects Filter1's output. The native engine now selects
that output when serial balance is exactly zero, while continuing to run Filter2
to preserve its native history. Other balance values and parallel/split routing
are unchanged. No parameter fields, IDs, indices or resource formats change.

## Original-audio evidence

Using the same frozen note60/velocity100 fixture and a flat full-sustain gate,
FX, LFO destinations, matrix routes, arpeggiation and velocity modulation were
disabled. Each original run used the actual current program after firmware
upgrade; all110 isolation controls were checked via public program readback.
The readback wrapper's pilot PCM is byte-identical to the unchanged JIT renderer,
and its44.1/48kHz pitch calibration passes within one cent. Reference logs report
zero DSP faults. No normalization, gain fitting, latency search or phase fitting
is used.

At serial balance0, changing F2 from LP to HP produces **byte-identical original
WAVs in four contexts**: Elevate and PlukSwl1BC (classic Serial4), DirtyLd BC
(Analog4 Serial4), and Quarry (Analog4 Serial6). The old native engine changes
roughly294,000 channel samples and has maximum errors .12–.42 in the heldouts.
A center-balance positive control changes224,353 original channel samples, so
the null is not an ignored F2 selector. At raw127 a separate original check
retains small, nonzero F1 influence; that endpoint is deliberately not inferred
as an exact bypass.

## Fixed-bank validation

All256 EDM patches were measured in a frozen oscillator/filter-only comparison
against main31c5ce8 at48kHz,196,608 frames,256-frame blocks. The steady comparison
is frames73,728..135,168. Source settings including oscillator FM/sync, unison,
noise/sub/ring, static filter settings and saturation remain enabled. This is a
native engine/resource comparison, not MPC hardware audio capture.

On the **same249 baseline cases audible/unclipped in both engines**, median
spectral-magnitude RMSE decreases24.07171355→21.95693202dB.46 improve and two
regress: HypnoDrnBC +.14875dB, VerbPad BC +.54587dB.206/256 native WAVs remain
byte-identical. Two false silences recover: PlukSwl1BC and KICK03 XM. Three native
silences remain, and there are no new native clipped cases or silent outputs.
All251 cases now audible in both engines still exceed the declared difference
threshold; complete parity is not claimed.

The behavioral regression test fails on the old code and passes after this
change, including audible F1 and center-balance positive controls for both serial
modes. Rendering allocates no memory; full native/CLI tests and the new test under
AddressSanitizer/UndefinedBehaviorSanitizer pass.

This fixes a proven static endpoint dependency. Intermediate serial crossfades,
original state scheduling, gain staging and complete TI2 processing remain
unfinished. The remaining two small spectral regressions reflect the full chain;
no patch-specific coefficients or exceptions are introduced.

## Live endpoint transition

The internal output-tap selector uses the existing5ms smoothing behavior when
the balance control enters or leaves zero. This prevents a held-note click
without changing any saved parameter or its IDs. The live-transition regression
fails on the initial endpoint correction and passes with smoothing; updating
and rendering remain allocation-free, and ASan/UBSan pass. All256 static bank
WAVs are byte-identical to the initial correction. Original transition timing
is not claimed recovered.
