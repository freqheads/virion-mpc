# Bounded Classic lookup-cycle period

The default-OFF `Engine::setTI2ClassicCyclePitch` experiment corrects the mean
lookup-coordinate period of the isolated first Classic spectral source. It
does not reconstruct cold phase, cache ownership, autonomous fine state or
the second source's different nested recurrence. The campaign and shipping
defaults remain separate.

The observed first-source consumer performs two internal iterations per
48 kHz output sample. Its scheduler transfers an integer word each iteration,
and its waveform coordinate resets early rather than wrapping modulo 2^24.
For steady positive shape coefficient `s` and lookup increment `i`:

```text
delta = floor(2 * 0x7fffff * s / 2^24)
N = ceil((2^24 - 4096) / (2 * i))
mean cycles per output sample = 2 * delta / (2^23 * N)
```

`ti2_classic_cycle.hpp` exposes this explicit profile and a guarded adapter
from the existing stored SOURCE pitch word and pitch tables. No fitted pitch
factor is used. Invalid or unproved inputs leave the caller's output intact.
The second source must not use this formula.

The engine experiment requires the existing keyfollow and Classic base-pitch
profiles, raw oscillator tables and 48 kHz. It applies only to a singleton,
isolated OSC1 spectral endpoint, with the muted second source sine, zero
FM/sync/other source levels, stable supported controls, saturated attenuation
and mean advance below .45 cycles/sample. Other static endpoints retain the
existing path. The CLI switch is `--ti2-classic-cycle-pitch 0|1`; it introduces
no preset fields or MPC parameter IDs.

The initial candidate rounded each mean DDS step to 24 bits. A second
candidate retains fractional mean progress on this qualified path, while
table lookup coordinates remain quantized. This changes neither generic DDS
behavior nor phase initialization, reset, cache or RNG policy.

In the fixed-phase bank02-patch033 OSC1 pilot, the measured held component
changed from 220.004081715 Hz to 220.037043071 Hz; the original measured
220.037042748 Hz. These are unfitted component measurements, not a universal
sonic tolerance. All eight disabled pilot renders are byte-identical, and
gate+1 preserves all three held PCM regions. First-note57/81 contrasts retain
the target-note carrier; their off-carrier first-note projections must not be
interpreted as those notes' fundamentals.

All 512 disabled single-note baseline replays are byte-identical. Enabling the
experiment changes 33 cells and leaves 479 identical; spectral magnitude
error improves in 20 changed cells and regresses in 13, without a newly
clipped or silent cell. The original audio in this replay cohort is explicitly
reused. These scores do not establish full generator parity or justify a
default change. Fresh three-note campaign validation is reported separately.

Authored integer recurrence/domain tests, actual-resource audio/scope tests,
block1/37/256 partition equality, allocation and lifecycle checks pass. Both
new C++ tests pass AddressSanitizer and UndefinedBehaviorSanitizer. macOS
does not support LeakSanitizer here; leak detection is disabled explicitly.
Private firmware, tables, captured state, audio and failed candidates stay
local. See the [phase-state findings](ti2-classic-phase-state-round5.md) for
the unresolved initialization and history problem.
