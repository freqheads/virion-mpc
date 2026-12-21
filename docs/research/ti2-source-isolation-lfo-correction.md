# Source-isolation protocol correction

The earlier 111-control recipe left the direct LFO1 and LFO2 user assignments
active. Disabling dedicated LFO depths and modulation-matrix routes does not
disable these separate destinations. Current comparisons explicitly set
raw207/208 and raw209/210 to destination0/amount64. The recipe also clears
external input ring-modulator mix raw227 to0; its audible influence with input
mode already Off has not been established.

The revised protocol, `neutral-user-lfo-and-input-ring-v2`, validates all116
neutralized controls and54 source/shared controls against newly executed
original current-program readbacks. It dispatches115 neutralization setters
(reserved129 is stored only), followed by54 source setters, before note-on.
Pair conditions retain equal setter addresses/times. Original firmware,
resources, snapshots and audio remain private.

Investigator036 isolated the LFO2 assignment in an actual EDM source fixture.
All conditions used the same four additional setter addresses/times and passed
independent clean-golden audio equality, live readbacks, fault checks and
program-epoch checks. In512 steady source observations, retaining the route
produced37 zero coefficients and475 highpass callbacks. Disabling that route
produced no zero coefficients and512 highpass callbacks, with every consumed
coefficient equal697157. This establishes a causal modulation leak in the
comparison recipe; it does not establish complete source or gain-law parity.

An inventory of the512 archived matched inputs finds active user assignments
(nonzero destination and nonneutral amount) in204 source conditions from102
presets. This is an input classification, not proof every route was audible.
The old recordings and metrics remain immutable residual-assignment evidence.
Their all-LFO-off interpretation and the affected static-gain counterexample
interpretations are superseded. Do not transfer old aggregate improvements to
the corrected cohort. Earlier component arithmetic and native compatibility
results retain their separately stated scope.

Corrected comparisons retain the current main's opt-in generator improvements
explicitly in frozen commands, including keytracking. They use actual EDM
source settings, singleton unison, one primary oscillator selected by balance,
and OSC3/sub/noise/FM/sync/ring off. LPF1 at cutoff127/resonance0 remains a
practical near-bypass: filter/VCA, mixer and output coloration remain. Matching
waveform shape, pitch, phase behavior and response to controls is the objective;
bitwise equality is a diagnostic, and no universal numerical match threshold
has been supplied.

The [corrected512-pair baseline](ti2-source-isolation-neutral-baseline.md) is
complete. It uses freshly executed originals and records the new cohort
separately from every old111-control trial.
