---
name: virion
description: Use, build, install, develop, or compare the FreqHeads Virion synthesizer and MPC plugin, including TI SysEx playback, source isolation, and native versus TI2 reference experiments.
---

# Virion

Help with the requested usage, development, build/install, or comparison task. Locate the current Virion checkout and read its applicable repository instructions; paths below are relative to that checkout unless stated otherwise. Do not infer current implementation coverage, package versions, or hardware performance from old README counts or campaign summaries.

## Required shared infrastructure boundary

**DSP Lab is mandatory for ANY/ALL reusable infrastructure components.** Reuse its mechanisms; if an API is missing, extend DSP Lab first and validate it there before integrating it into Virion. This includes probes/signals, rendering orchestration and host transport, metrics, audio/MIDI I/O, artifacts/workspaces, provenance, replay, scheduling and inspection. Do not add a parallel generic implementation, vendor a copy, or use sibling-checkout `sys.path` fallbacks in Virion.

Discover and read the DSP Lab skill (`SKILL.md` at the actual DSP Lab repository root, or the installed `dsp-lab` skill) when using or changing this infrastructure. Its repository is [freqheads/dsp-lab](https://github.com/freqheads/dsp-lab). The current original checkout may still use legacy comparison helpers; the separate DSP Lab consumer integration proposal is not evidence it has landed. One verified local checkout is `Documents/New project 2/dsp-lab-migration/dsp-lab` beneath the user's home; discover the current location rather than assuming an empty project named “DSP Lab” contains it. Follow its build/install, usage and development guides. Use a consumer's full revision pin when present; inspect migration status before assuming it is integrated.

Virion owns synth DSP, TI import/migration semantics, firmware/device startup, parameter mappings and units, resource adapters, preset recipes, experiment questions, thresholds and interpretation. Keep these local while composing shared mechanisms. Existing legacy helpers and archived hashes remain valid historical entrypoints: migrate incrementally with compatibility tests and preserved sample/RNG/format/metric behavior; do not abruptly delete or silently replace them. This skill does not authorize an infrastructure migration beyond the user's task. If shared-repository edits are outside authorized scope or permissions, report that dependency and prepare the focused proposal rather than duplicating it locally.

## Route by objective

- Playing, loading presets, resources, missing sound or MPC controls: read [usage](references/usage.md).
- Source changes, native/MPC builds, packages or installation: read [development, build and install](references/development-build-install.md). Read the SDK's relevant build/test/deploy skills before those operations.
- Original/native experiments, bank regressions or performance: read [comparison](references/comparison.md), plus the DSP Lab skill. Retain the task's predeclared hypothesis and protocol.

## Evidence and scope

Complete TI2 sonic parity and hardware performance are goals, not established facts. Keep full-patch, isolated-source, fixed-monitor and CPU cohorts separate. Default-OFF experimental profiles remain opt-in unless a separately reviewed default change is requested and proven. No single aggregate score, recovered helper or interface exposure establishes full voice/effect parity.

Keep firmware, extracted tables/snapshots, reference audio and other private resources local and ignored. Do not publish private materials in reports or commits.

Build/package authorization does not imply device installation. Obtain explicit consent for the intended install/update and destination unless already authorized in the current conversation. A restart is a separate action requiring explicit authorization after a save-project reminder. Preserve existing cross-chat ownership and coordinate shared-file edits and quiet CPU windows. Launch agents only when the user or applicable instructions explicitly authorize them; a planned task or repeated render is not an actual investigator identity.
