# Random-phase functional baseline

**Protocol correction:** the historical 111-control recipe below omitted the
LFO1/2 user assignments at raw207–210. Some captures retain active modulation;
their all-LFO-off interpretation is superseded. Audio and scalar measurements
remain unchanged as residual-assignment evidence. The corrected recipe also
explicitly clears external input ring mix raw227. See the
[isolation correction](ti2-source-isolation-lfo-correction.md) before reusing
these captures for generator conclusions.

The objective is the same generator behavior: pitch tracking, waveform shape,
harmonic balance and level, phase relationships, band-limiting, and grain/formant
windows, overlap, drift and retrigger behavior. Bitwise sample equality is a
separate diagnostic. Different random starts are not automatically a failure;
fixed starts should remain predictable. No numerical acceptance thresholds
were requested or invented.

The new campaign starts from merged local main `6f4ed16`. Its initial bank
replays all 256 EDM presets with OSC1 and OSC2 separately selected: 512 native
renders at note69/48k, against immutable original captures with revalidated
111 neutralized and 54 source/shared live control readbacks. These are not
512 new original renders. There are 388 retained random-phase source conditions
and 124 fixed-phase conditions. Individual causal investigations are separate
fresh paired experiments.

LPF1 uses type0, cutoff127 and resonance0 with serial balance0. OSC3, sub, noise,
ring, FM and sync are off; unison is singleton and the amplitude envelope is a
flat gate. Filter/VCA, mixer, pan/master and output stages remain. These controls
give a practical near-bypass, not a physical source-only output.

Native comparisons enable keytracking and the guarded high-fine profile,
leaving the resident-wave experiment OFF. All 512 fresh native WAVs match the
previous guard/high-fine cohort byte for byte. This establishes the new
main-based baseline; it does not claim an audio improvement.

The [scalar report](ti2-random-phase-functional-baseline.json) preserves raw
offset-zero metrics alongside absolute levels, spectral bands, dominant
components and their changes over time. It separates random/fixed conditions
and source modes. All audio remains unaligned and unnormalized. A dominant
component may be a harmonic or formant, so its frequency difference is not
automatically a pitch-tracking error. The steady-region silence counts also
differ from full-render silence counts.

Optional functional measurements use DSP Lab development commit `d5254a7`,
validated as an independently installed wheel, with its hash in the report.
The normal published DSP Lab pin remains unchanged. This optional adapter
requires that recorded research revision; the earlier published pin provides
the separate source-packet checks. A later additive shared revision, `5741930`,
also measures harmonic phase relationships for separately established stationary
fundamentals: `phi_h - h*phi_1` removes a constant time origin analytically,
without fitting or shifting audio. It is not justified by a grain dominant
peak alone. Shared code has synthetic tests; actual TI2 source evidence remains
in Virion's private experiment receipts.

The new 100-investigator campaign investigates causal initialization, RNG
consumption, muted-source eligibility and classic pitch/phase behavior before
promoting changes. Its final manifest will distinguish actual investigators
from queued tasks and preserve inconclusive/failed experiments. The preceding
[completed 100-investigator round](ti2-source-exact-round3.md) remains a separate
cohort and report.
