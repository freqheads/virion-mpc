# Preserve the recovered cutoff endpoint at44.1kHz

The recovered filter path now retains the full raw-control carrier before
modulation. Raw cutoff127 maps to20480 in Virion's approximate Hz interface;
that value is a reversible control representation, not a calibrated physical
cutoff frequency. Clamping it to0.45Fs at44.1kHz lost part of the control before
it reached the recovered coefficient generator, including after downward
modulation. Generic filters and resource-free fallback keep their existing guard.

The correction uses the existing recovered-model flags and adds no preset fields
or parameter IDs. Installing the resource after the patch refreshes targets while
preserving smoothing. Filter1 and filter2 use their own applicable limits. The
linked-cutoff and envelope/keytracking transfer laws remain approximate.

## Clean original-engine proof

An isolated JIT state probe uses the pinned reference renderer's reset path and
unchanged reference libraries. A copied header exposes read-only instrumentation;
shared headers, firmware and reference binaries are untouched. The probe sweeps
all128 raw values at44.1/48kHz with one authored note and no cutoff modulation.
All256 rate/raw cases preserve the expected base words. Both original filter
coordinates match the native raw projection in all512 observations, and every
run has zero emulator fault diagnostics. These are steady-state observations,
not instruction-exact event timing or complete audio matching.

A compiled native caller probe independently exercises import, resource setup,
patch sanitation, prepare and actual smoother targets. Baseline matches255/256
cases; its sole mismatch is44.1k/raw127, coordinate7909 versus original7935.
The correction matches256/256. Earlier noisy interpreter captures are rejected;
they are not part of this proof. Source, fixture, binary and resource provenance
are recorded in the [numeric report](ti2-cutoff-endpoint.json).

## Audio results and limits

All256 original EDM presets at48kHz render byte-for-byte identically to the
frozen1e9bd65 baseline. A separate44.1kHz trial covers all32 stored filter1/raw127
or unlinked-filter2/raw127 presets, retaining the existing development/holdout
split and original preset tempo. No offset, normalization or fitted gains are used.

| Endpoint subset metric | Baseline | Correction |
| --- | ---: | ---: |
| Presets |32|32|
| Median spectral error, dB |25.62644|25.81912|
| Median envelope RMSE |0.08578332|0.08578328|
| Clipped native presets |1|1|
| Holdout spectral median, dB,7 presets |26.05718|26.46448|

Eighteen spectral scores improve, two regress and12 are unchanged;20 WAVs change.
There are no new clipped presets. The median worsens, so this is a verified
control-representation correction, **not an aggregate EDM parity improvement**.
This subset does not establish behavior for all44.1kHz patches or modulation cases.

The full engine/CLI suite, reference-pipeline regressions,17 skin tests,19 desktop
MPC host checks and focused filter sanitizers pass. Resource-install ordering,
negative envelope modulation and the generic fallback are covered. The existing
MPC cutoff parameter maximum remains18000; this correction does not migrate
normalized host states or establish complete standalone endpoint coverage.
Full TI2 voice, effect and hardware parity remain unfinished.
