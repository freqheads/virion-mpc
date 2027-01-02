# Desktop VST3 platform and sound-control qualification

The tested implementation is `285a397eb622b7f0adc34ebaa0e2358a0c26a86d`,
based on main `3b1fa2e9efbb7fca373bda2958c7f69869646d53`. Subsequent
changes to this record and the guide are documentation only.

## Platform checks

| Target | Verification |
| --- | --- |
| macOS ARM64 | Universal release build on Apple Silicon; all 10 CTest checks; SDK validator; actual hosted audio, automation and state recall at 44.1, 48 and 96 kHz. |
| macOS x86-64 | Same universal binary; SDK validator 47/47 and parameter, content, browser, editor and sound-model tests executed under Rosetta. Native Intel CI also passed compilation and all 10 CTest checks; its hosted smoke check was running when this record was written. |
| Windows x64 | Native MSVC build, all 10 CTest checks including the plugin validator, and complete VST3 bundle packaging passed. |
| Windows ARM64 | Native ARM64 MSVC build, all 10 CTest checks including the plugin validator, and complete VST3 bundle packaging passed. |

[Desktop platform CI and downloadable artifacts](https://github.com/freqheads/virion-vst/actions/runs/53224229017).
The separate macOS ARM CI job was queued at capture time; the Apple Silicon
checks above used the actual locally built plugin. These checks qualify the
stated architectures and hosts, not every DAW or operating-system release.

The retained local universal executable has SHA-256
`7c584cf555f575c0af88c88c12b9cf9763f26eaed34ccc933c7fbfb146b27c2b`.
Both `arm64` and `x86_64` slices and the ad-hoc bundle signature were verified.

## Sound controls and editor behavior

The desktop projection contains all 1,070 maintained MPC patch bindings and
14 contextual selectors, with 436 visible MPC sound controls. Original desktop
parameter IDs remain intact. Generated-file checks detect stale projections.
Tests cover all binding endpoints/interiors, complete patch recall, unique
visible names, and unchanged host echoes without native-profile mutation.

The graphical editor provides the oscillator, filter, envelope, LFO, matrix,
arpeggiator and effects controls, three assignable Soft Knobs, shared native
plot models, personal-bank discovery, search, category unions, Favorites,
preset stepping, matrix-row clearing and native patch load/save. Widget tests
exercise gestures, retargeting, readback, custom captions, filtering and
confirmation callbacks. Soft Knob routing/captions and matrix selection are
projected from the maintained MPC policies.

Contextual regressions cover wavetable activation, per-source native routing,
retained Classic controls, filter slope/routing ownership, User arp selection,
and an actual audio change from a desktop-created TI matrix route receiving
MIDI. Hosted checks also cover pitch bend, sustain, CC120/121 behavior,
independent instances, legacy/MPC alias synchronization and state recall.

MPC device Q-Links, drive integration and device-specific engine/performance
settings remain in the MPC adapter. Desktop uses VST3/DAW integration and its
own editor layout. Instance settings such as native routing and custom
captions use DAW/VST3 state; `.virion` files exchange the patch fields.

## Shared engine and limits

No file under `include/virion` changes in this feature. The runtime reuse probe
matches the main baseline above exactly across 15,360,480 bytes, with SHA-256
`b5bcefeb85b7334b6a03d0a7010e556bf0579afd61db9945fa31a90d2a746342`.
Envelope, pitch (1,052,416 checks), distortion (1,946 cases), and native EQ
regressions passed separately.

The private TI2 resource cohort was not bundled in this qualification. Native
modes retain the same resource dependencies as MPC. This is not a claim of
complete TI2 sonic parity or an all-preset listening qualification. Windows
DAW testing beyond the SDK validator and full resource-dependent hosted
comparisons remain separate cohorts.

The repository-wide Runtime DSP source-parity workflow fails against its older
frozen reference on baseline main as well as this branch; see
[baseline main CI](https://github.com/freqheads/virion-vst/actions?query=branch%3Amain).
The baseline's Native engine workflow was also red; the current broad native
suite was still running at capture time. The successful current-main probe
comparison above is separate evidence and does not relabel those checks.

Local build workspaces, intermediate binaries and five redundant candidate
packages were removed after qualification. The final package and one previous
validated checkpoint were retained locally for review/rollback. Detailed
success/failure receipts and cleanup records remain in the task's ignored
private qualification directory. Private TI2 materials were not published.
