# Repeated native OSC page investigation

The reported symptom is increasing OSC page load time after leaving and
returning to the page. The cause is **not established**. This investigation
does not change the production skin, adapter, audio engine, or installed MPC
package.

## Frozen input

- Source: `ee033cc4ecf874474e0d86abb0295175afda0b3f`.
- Installed production payload: `08a356946d3e75e1ffa0af0ef9fb12adffbd508a`;
  `ee033cc` adds benchmark evidence without changing production source.
- Shared headers: the published DSP Lab pin
  `f0ea53cee4b6d337cccb13ffe4402716fb00cd16`.
- Resource/profile inputs: the preserved 2026-12-25 main installation bundle.
  Its release, rollback, and resource files were read without modification.

## Adapter regression

`testAutomaticNativeOscillatorPlots()` now performs 50 alternating OSC/Main
parameter-readback visits (25 per page) after the worker settles. Each visit reads normalized
values, names, display strings, and units through the VST boundary, then echoes
the unchanged Unison and cutoff values through the ordinary host setter.
The worker must settle again without increasing any of these counters:

- graph computations;
- graph notifications;
- total parameter notifications;
- pending-host-update scans.

The test passed for both the ordinary resource profile and the installed
compact/dense-path profile. These are behavioral assertions, not CPU timing
measurements. The compile used the existing C++17/O2/warnings-as-errors adapter
recipe and the pinned shared headers.

Reproduction after compiling `build/mpc-adapter-test` with the recipe in
`scripts/build_mpc.py`:

```sh
MPC_PLUGIN_FOLDER=/path/to/ordinary-fixture build/mpc-adapter-test --native-wavetable-surface-test
MPC_PLUGIN_FOLDER=/path/to/installed-profile-fixture build/mpc-adapter-test --native-wavetable-path-test
```

The ordinary fixture contains the complete original resource cohort and MIDI
banks, without package profile markers. The installed fixture includes its
matching compact-parameter and dense-path profile files. Disposable fixtures
use DSP Lab's workspace context and are removed on exit. The test executable is
also disposable; source and scalar validation results are retained.

## What this rules out, and what remains

The audited adapter has one visual worker per instance, fixed notification
arrays and coalesced pending flags, fixed per-source/per-filter caches, and
unchanged-input suppression. The new test found no accumulating adapter work
for the declared read/echo sequence.

Native tabs do not notify the adapter when their widget trees are constructed.
The SDK host simulator does not instantiate those trees, their listeners, or
MPC Path resources. Consequently these results **do not rule out native view
retention**, nor do they reproduce every message the hardware might send on
entry.

The sealed 0.1.19 dense skin (TUI SHA-256
`73ca438c48a32210b269b6dbb66d18fc124ee59b9b0d8d2022be439324eaa705`)
has 978 expanded OSC placements, including 216 native Envelope leaves and
three Path leaves. Nine mutually exclusive focus layouts per source contribute
substantial fixed construction work. The retained diagnostic receipt includes
per-tab static counts. These counts identify investigation targets; they do
not measure native allocations/listener lifetimes or demonstrate a leak.

The next hardware observation should keep the preset and controls unchanged,
compare stopped-playback Classic and Wavetable cases, and record page-entry
delay together with MPC process memory/thread/file-descriptor counts across
repeated visits. Coordinate with other device users first. Do not reinstall,
restart, attach a debugger, or change system settings merely to obtain these
read-only observations.

No speculative worker-cache change or native timing/bounds rewrite is
justified by the current evidence. In particular, documented relative bounds
do not provide a parameter-driven transform that can safely replace the nine
highlight layouts; earlier native testing required constant timing handles.

## Hardware comparison status

The first baseline was taken at 06:27:30 UTC on 2026-12-25. After the user
reported ten page switches, the 06:47:42 snapshot had a different service PID.
Systemd reports that the current process started at 06:30:01 UTC, and the UI
owner confirmed the intervening 0.1.19 installation/restart. The first
before/after comparison is therefore invalid, including its apparently
unchanged memory/thread/file counts.

A fresh baseline was captured at 06:49:25 UTC in the current process. The user
subsequently confirmed that another ten MAIN/OSC switches became progressively
slower. The fresh snapshots are not a controlled native-widget allocation trace
and do not establish its cause. The 0.1.19 Settings release rearranges
native tab grouping and removes several header controls; its graph modules,
dense Path generator, and highlight layouts are unchanged from this audit's
source revision. Keep the new release and original adapter tests distinct.


## Temporary native-plot isolation diagnostic

A controls-only diagnostic was staged from the exact sealed 0.1.19 package.
Only `Plugin Skins/TUI.json` differs; both ARM libraries, Content, parameter
profile, Q-Links, and all other package files match the 113-file release
manifest. The SDK strict validator reports zero errors and zero warnings.

The transform removes only oscillator plots from MAIN and OSC, preserves all
615 expanded sound controls, 1,321 actions and 22 graph shields, and retains the
other 11 tabs unchanged. It removes six unused dense Path replacement lists
and 56 newly unreachable graph definitions. Expanded OSC placements fall from
978 to 495, MAIN from 815 to 344; TUI bytes fall from 16,471,254 to 1,910,669.
These are static construction differences, not measured loading improvements.

The diagnostic is ready for a user-approved install and saved-project restart;
no diagnostic device modification has been performed. The original release
and rollback packages remain preserved. The staged diagnostic is retained only
while the hardware case is pending. Its result will distinguish plot-related
native work from the remaining controls/host path; removing plots is not the
proposed permanent product behavior.
