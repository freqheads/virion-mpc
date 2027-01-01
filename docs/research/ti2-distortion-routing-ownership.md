# Explicit distortion ownership

Effects no longer contains the unreachable generic normalized-tanh transfer or
its Drive/normalization cache. Sanitized nonzero selectors are fully partitioned
between the native graph owners and the explicitly configured remaining Hard4
processor. Missing native resources reject at admission before processing;
they cannot reach another transfer. Ordinary and expanded orchestration now
call those owners directly.

| Selectors | Owner |
| --- | --- |
|0|Off|
|1–3|Native primary graph|
|4|Remaining Hard approximation|
|5/7|Native Digital/Rectifier|
|6|Native Wave Shaper|
|8–11|Native old reducers/filters|
|12–17|Native common distortion|
|18/19|Native modern reducers|
|20–25|Native spice graphs|

This removes dead code after the [Light replacement](ti2-native-light-playback.md).
It does not replace Hard, delete supported features, change resource errors or
establish engine-wide fallback completion. The standalone portable Hard transfer
also remains. Canonical startup, live program/voice memory, shared heap/clock
and complete ordinary scheduling remain required for the wider request.

The [scalar receipt](../validation/ti2-distortion-routing-ownership.json) records
exact preservation against unsigned commit598d4fdf. DSP Lab compares4160 cases
under O2 and O3: every selector, five rates, ordinary/expanded, authored/imported,
research/production, missing/present synthetic resources, bypass, Drive/Mix/
matrix edits, reset and tails. Each variant emits17405444 identical bytes,
including stereo doubles and wet-work counters. Synthetic resources exercise
routing; these are compatibility checks, not new firmware-fidelity claims.

A fresh native all/test gate passes251 compiler invocations and all tests.
A fresh actual native SDK build passes19 host checks with zero warnings or
failures, restores2084 parameters and re-saves byte-identical state. Runtime
source hashes match the preservation, native and SDK snapshots. All completed
owned workspaces are removed; no audio, binaries or private tables are committed.
