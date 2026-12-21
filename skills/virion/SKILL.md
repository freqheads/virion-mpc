---
name: virion
description: Use, build, install, develop, or compare the FreqHeads Virion synthesizer and MPC plugin, including TI SysEx playback, source isolation, and native versus TI2 reference experiments.
---

# Virion

Help with the requested usage, development, build/install, or comparison task. Locate the current Virion checkout and read its applicable repository instructions; paths below are relative to that checkout unless stated otherwise. Do not infer current implementation coverage, package versions, or hardware performance from old README counts or campaign summaries.

## Required shared infrastructure boundary

**DSP Lab is mandatory for ANY/ALL reusable infrastructure components.** Reuse its mechanisms; if an API is missing, extend DSP Lab first and validate it there before integrating it into Virion. This includes probes/signals, rendering orchestration and host transport, metrics, audio/MIDI I/O, artifacts/workspaces, provenance, replay, scheduling and inspection. Do not add a parallel generic implementation, vendor a copy, or use sibling-checkout `sys.path` fallbacks in Virion.

Discover and read the DSP Lab skill (`SKILL.md` at the actual DSP Lab repository root, or the installed `dsp-lab` skill) when using or changing this infrastructure. Its repository is [freqheads/dsp-lab](https://github.com/freqheads/dsp-lab). The current original checkout may still use legacy comparison helpers; the separate DSP Lab consumer integration proposal is not evidence it has landed. One verified local checkout is `Documents/New project 2/dsp-lab-migration/dsp-lab` beneath the user's home; discover the current location rather than assuming an empty project named “DSP Lab” contains it. Follow its build/install, usage and development guides. Use a consumer's full revision pin when present; inspect migration status before assuming it is integrated.

Virion owns synth DSP composition and specialized voice kernels, TI import/migration semantics, firmware/device startup, parameter mappings and units, resource adapters, preset recipes, experiment questions, thresholds and interpretation. Keep these local while composing shared mechanisms. Existing legacy helpers and archived hashes remain valid historical entrypoints: migrate incrementally with compatibility tests and preserved sample/RNG/format/metric behavior; do not abruptly delete or silently replace them. This skill does not authorize an infrastructure migration beyond the user's task. If shared-repository edits are outside authorized scope or permissions, report that dependency and prepare the focused proposal rather than duplicating it locally.

## Route by objective

- Playing, loading presets, resources, missing sound or MPC controls: read [usage](references/usage.md).
- Source changes, native/MPC builds, packages or installation: read [development, build and install](references/development-build-install.md). Read the SDK's relevant build/test/deploy skills before those operations.
- Original/native experiments, bank regressions or performance: read [comparison](references/comparison.md), plus the DSP Lab skill. Retain the task's predeclared hypothesis and protocol.

## Evidence and scope

Complete TI2 sonic parity and hardware performance are goals, not established facts. Keep full-patch, isolated-source, fixed-monitor and CPU cohorts separate. Default-OFF experimental profiles remain opt-in unless a separately reviewed default change is requested and proven. No single aggregate score, recovered helper or interface exposure establishes full voice/effect parity.

Keep firmware, extracted tables/snapshots, reference audio and other private resources local and ignored. Do not publish private materials in reports or commits.

Build/package authorization does not imply device installation. Obtain explicit consent for the intended install/update and destination unless already authorized in the current conversation. A restart is a separate action requiring explicit authorization after a save-project reminder. Preserve existing cross-chat ownership and coordinate shared-file edits and quiet CPU windows. Launch agents only when the user or applicable instructions explicitly authorize them; a planned task or repeated render is not an actual investigator identity.

## Prefer reusable DSP building blocks

Before adding or changing runtime audio code, inspect DSP Lab's
[runtime DSP API](https://github.com/freqheads/dsp-lab/blob/e7ed8b6bdfff04e5ea280a23a2f020f4bece1d47/docs/RUNTIME_DSP.md).
Reuse a maintained block with explicit arguments for sample type, coefficients,
thresholds, interpolation, smoothing cadence/settling, arithmetic policy and
lookahead when those describe a genuine common mechanism. If a needed reusable
mechanism is missing, extend and document DSP Lab, then integrate its immutable
commit. Do not create plugin-local copies, sibling-source fallbacks or switches
on plugin names in shared code.

Keep signal-chain topology, sound-specific coefficient/transfer design, control
mappings, tables, state/presets and acceptance policy in the plugin. Distinct
algorithms can share low-level kernels without merging their behavior. Preserve
Float/double precision, explicit FMA/grouping, approximations, denormal/nonfinite
handling, update clocks, reset/warmup/tails, stereo linking and measured/reported
latency. A generic replacement with similar controls is not a neutral refactor.

For a behavior-preserving extraction, run the consumer's
`tests/runtime_reuse.py` (and its SDK argument when required) against its frozen
pre-extraction commit with the same compiler recipe. Require exact unfitted
output for the declared same-platform cohort; include automation, reset, silence,
tails, rate/block changes and opt-in profiles affected by the change. Run real
wrapper/native tests too. State remaining host, ARM/device, CPU and listening
limits; do not infer universal sound parity from one cohort.

Document each shared API's signature, units, bounds/preconditions, arithmetic,
state/reset, ownership, allocation/error behavior and latency in DSP Lab's
runtime API reference, with a runnable example and behavioral checks. Document
each consumer's settings and rationale in `docs/RUNTIME_DSP.md`. Keep shared
headers a build dependency; compiled plugins require no Python or shared runtime
installation. Follow the consumer's pinned build instructions and rebuild when
that pin changes.

Preserve numerical call boundaries when extracting inlined DSP. A standalone
kernel can match while the complete engine differs under another compiler;
compare both levels with production flags. A fixed-size shared plan can retain
the original combined algorithm boundary when smaller helper calls cannot.
