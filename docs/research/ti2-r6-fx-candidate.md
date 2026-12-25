# R6 FX: validated defaults and remaining fidelity work

Validated state, bypass and compatibility fixes apply automatically. Each
preset's effect switches, selectors and Mix values remain authoritative; the
fixes do not turn every effect on. Broader FX sound-model changes remain
instance-only research, OFF by default. This is not a claim that all effects
reproduce TI2. No MPC installation or restart was performed by this campaign.

Commit `805e14d` separates the automatic fixes from research models. Joint
integration `d2a883e` preserves public main `e0e1f40` and its already-approved
audio optimization defaults, including the independent Unison/polyphony
preferences. The native Engine API and MPC project preferences retain their
existing distinct defaults. The campaign's original baseline is `f3bdb8f`.

## Automatic fixes and preserved activity

The automatic bundle includes nine persistent bypass controls, constant-time
logical delay reset, the FX-only control-lifetime fix, the narrow legacy Chorus
upgrade, and Matrix menu-state restoration. It preserves the original legacy
algorithm/admission policy and the previously qualified ordinary Classic Delay
send-law scope.

The default-true native bypass fields are compatibility permissions. An
unselected effect or an effect with settled effective Mix zero does no wet
processing. Existing Mix smoothers finish before sleeping; explicit bypass and
actual Off selectors stop wet processing immediately. Bypass discards wet
history and re-enable starts empty. This native policy is not proof of TI2
tail-resume behavior.

`--ti2-effect-research-models 1` explicitly enables the separate proposed legacy
distortion, room-profile/network, additional-stage and algorithm-routing
changes. Functional selector tests alone do not qualify these models for
automatic use. The V1/V2/V3 bank measurements below describe those research
epochs, not the validated-default bundle.

Exactly 100 new investigator identities completed this round, excluding the
root and coordinator. All 200 canonical report/result hashes verify, with no
active investigator jobs. Sixteen disjoint groups cover all 256 preset IDs;
same-output presets remain separate programs in the measured cohort.

Virion automatically selects the optional logical-reset policy from the separately tested DSP Lab branch
at `f0ea53cee4b6d337cccb13ffe4402716fb00cd16`. The user approved publication as
[draft DSP Lab PR #23](https://github.com/freqheads/dsp-lab/pull/23), stacked on
the published Engine Thread branch. The consumer now pins this full immutable
revision. Earlier validation used the isolated editable environment; fresh
published-pin validation is recorded separately.

## Controls and processing admission

Nine default-enabled native fields provide explicit, persistent Virion bypass
buttons. These convenience fields are not asserted to be nine separate original
TI2 firmware switches. The two FX pages and local Filter Bank view retain their
existing selectors.
The inactivity rules below apply after the existing legacy-module or Expanded
admission gates; they do not newly activate latent Character or Atomizer stages.

| Effect | Additional native bypass | Other inactive condition |
| --- | --- | --- |
| Distortion | `distortionEnabled` | Type Off or effective Mix zero |
| Filter Bank | `filterBankEnabled` | Type Off or Mix zero |
| Character / Analog Boost | `characterEnabled` | Amount zero for applicable algorithms; types 1–6 ignore Amount/Tune |
| Three-band EQ | `eqEnabled` | All gains neutral |
| Chorus / Flanger | `chorusEnabled` | Modern Type Off or effective Mix zero |
| Phaser | `phaserEnabled` | Mix zero |
| Delay | `delayEnabled` | Classic Mode Off or effective Mix zero; Tape is selected separately |
| Reverb | `reverbEnabled` | Mode Off or effective Mix zero |
| Atomizer | `atomizerEnabled` | Mode Off or Mix zero |

Type zero is not universally Off: it also denotes Classic Delay, Ambience
Reverb, and Analog Boost in their respective selectors. Original Medium
Distortion plus Ring Filter Bank controls respond together in the tested
fixture; reversing setter order with the same final state is an exact null.
That supports keeping both controls available, without claiming a universal
internal processing order or inventing one exclusive Distortion/Filter Bank slot.

Existing legacy Mix smoothers finish before processing sleeps. An explicit
bypass or actual Off selector acts immediately. Effects without an existing
smoother retain their immediate control behavior. Sleeping skips wet histories,
filters and phase updates. A bypass transition discards wet history; waking
starts empty. This is an explicit native policy, not proof of TI2 tail-resume
behavior.

DSP Lab owns the optional constant-time logical reset, selected automatically
by Virion. It invalidates the
sequentially initialized ring span without clearing samples or allocating.
Default shared physical reset remains unchanged. The native tests count wet
operations only in test builds; production contains no instrumentation counters.

## Confirmed fixes

* In the broader research model, legacy reverb consumes its recovered room
  profile through the native implementation. All four
  profiles differ in the native impulse fixture, including Hall versus Small
  Room, in all three active modes and both native topologies. Off and zero Mix
  are exactly dry. This is selector functionality, not a recovered complete TI2
  reverb network or a listening verdict.
* In the broader research model, Chorus and delay algorithm dispatch no longer
  depends on neutral modulation route presence. Selective consumers receive the existing effective Mix and
  common smoothed controls. Clocked Tape retains its independent left/right
  clocks. Wrapper histories cover the selectable 80 ms chorus and 8 s delay
  reads. The recovered return-gain profile retains its previously qualified
  ordinary-Classic scope and independent legacy/Expanded switches.
* An unrelated dry FX edit no longer temporarily restores base AMP coefficients,
  resets all voice control ticks, reconfigures the arpeggiator, or invalidates an
  otherwise unchanged experimental fine-drift lifetime. Expanded-topology edits
  remain outside this shortcut.
* Restoring Matrix Native View no longer closes menu flags restored earlier in
  the same bulk operation. Full-host independent flags remain independent;
  the compact shared picker retains one owner and its uncommitted cursor/page.

## Original readbacks exposed an importer defect

The existing, hash-verified 256-program original capture has complete post-load
version-12 readbacks, two MMU mappings per execution, and zero recorded DSP
faults. Auditing these states found:

| Source version and Chorus type | Original post-load Chorus type | Programs |
| --- | --- | ---: |
| v9 / 0 | Classic / 1 | 107 |
| v10 / 0 | Classic / 1 | 17 |
| v11 / 0 | Off / 0 | 4 |
| v12 / 0 | Off / 0 | 24 |

Forty-six of the legacy programs have positive Chorus Mix. Interpreting their
old zero as modern Off therefore loses an active effect. The narrow importer
fix upgrades only the established v9/v10 layout, preserves Mix and source export
bytes, and leaves modern Off untouched. These are reused acquisition readbacks,
not newly executed original captures or a universal migration specification.

## Validation and fidelity limits

The validated-default bundle has a separate all-256 full-patch capture at
`805e14d` and a joint reproduction at `d2a883e`. All 256 joint WAVs are
byte-identical to the pre-merge validated bundle. Relative to the frozen F3
baseline, 246 WAVs are byte-identical; five spectral scores improve and five
regress. Median spectral error remains 18.947199 dB. The 21 existing
near-full-scale programs and 139,650 near-full-scale samples are unchanged,
with no new or increased cases and no silent programs. These are measured
compatibility/fidelity outcomes, not a complete TI2 match.

This bank uses the CLI's independent default-OFF shared-filter/adaptive-voice
preferences, the same eight resources, original SysEx/tempo and events, requested
Classic keytracking on, raw offset zero, and no fitting. It does not measure
the MPC project's default-ON performance preferences or worker latency; those
have separate wrapper checks. The combined native suite and bypass/604-field
ASan/UBSan checks pass. No comparative CPU or hardware claim follows from them.

The final regenerated native MPC wrapper also passes: 604 bindings and 451
editable fields, all 256 factory state/audio checks, actual-resource snapshots
and 44.1/48 kHz lifecycle/SRC/MIDI/block/no-allocation checks, Engine Thread,
17 skin and nine static-panel checks, and SDK host 19/19 with zero warnings.
All 5,661 public-main parameter definitions are unchanged; 45 R6 definitions
append for a total of 5,706. Fresh full/compact Matrix menu and project-setting
round trips retain independent effect state and main's optimization defaults.
This followup builds native only; it does not qualify a new ARM package or
establish on-device performance or listening acceptance.

The subsequent merge with main `9b79909` preserves its faster OSC/filter views.
All 57 DSP headers and the native renderer source are unchanged from the
validated bundle, so the retained bank measurements keep their original epoch.
The regenerated combined wrapper passes native SDK 19/19, 18 skin and nine
static-panel checks, actual-resource/factory checks and fresh full/compact
state tests. All 5,661 main parameter definitions remain unchanged.

The compact fixture supplies the complete preset resource cohort and checks
readiness before asserting audible ARP state. A smaller skin can need no second
relocation after permanent MPC aliases; the test checks real canonical aliases,
inert slots, automation indices and reversible bindings instead. No product
default or DSP algorithm was changed to resolve these fixture assumptions.

The earlier broad importer/send-law candidate passed native SDK host 19/19 with no warnings,
604 native bindings, all 256 factory state/audio checks, actual resources,
44.1/48 kHz lifecycle/SRC, Engine Thread, held controls and skin checks. All
5,659 published parameter definitions remain unchanged; 45 fields are appended.
The complete native `make test` suite passes. Earlier integration failures and
their corrections remain in the private receipts. A fresh installation from
the published full DSP Lab pin has identical shared-header hashes; its direct
native build/host check is recorded separately from the editable-source suite.

Native effect tests cover 173 variants, nine bypasses in both topologies, cold
wake, actual Off values, effective Mix settlement, no allocations, algorithm
admission, and common modulation transport. ASan/UBSan covers bypass and all
604 serialized-field mutations. Actual-resource fine tests also prove exact
subsequent source audio and retained state across a dry FX-only edit. The
original AMP phase diagnostic exposed a 31-frame discrepancy at one phase;
the corrected 32-case cohort is exactly null. None of these native nulls is a
claim of complete original-voice equivalence.

### Historical broad research epochs (not defaults)

The research full-patch comparisons use original SysEx and tempo, eight frozen resources,
requested Classic keytracking on, raw offset zero, and no normalization or
fitted gain/delay. No numerical threshold establishes a full-patch match.

| Measured audio epoch | Median spectral error, dB | Improve / regress vs F3 | Programs near full scale | Samples near full scale |
| --- | ---: | ---: | ---: | ---: |
| F3 baseline | 18.947199 | — | 21 | 139,650 |
| Broad FX V1 | 17.738662 | 157 / 98, one unchanged | 33 | 524,435 |
| Joint routing V2 | 18.609241 | 135 / 121 | 28 | 507,583 |
| Chorus/send integration V3 | 18.413024 | 141 / 115 | 30 | 499,718 |

V1 and V2 predate the narrow chorus upgrade and final send-law correction.
Their results remain separate and must not be attributed to later source.
V3 changes 96 V2 WAVs (59 spectral improvements, 37 regressions), with 160
byte-identical; this two-fix contrast is not attribution to Chorus alone.
Near-full-scale counts use the maintained shared threshold
`abs(sample) >= 1 - 2**-15`; they are not independently measured pre-clamp peaks.
No whole-plugin or MPC CPU reduction is claimed by these captures.

## Regressions are diagnostic inputs

The source-gain × FX four-cell comparison does not justify a global correction:
the experimental source law reduces many clipped samples but worsens the median
in both FX states. LA BASS4FZ is gain-invariant yet gains clipping in the FX
candidate, so the source law cannot explain that case.

Forty-four additional native stage contrasts preserve original tempo and first
require the serialized control to reproduce its parent WAV hash exactly. EQ
bypass clears near-full-scale samples in LA BASS4FZ, Dee Pad BC and Beam KS;
HypnoDrnBC retains multiple interacting contributors. Disabling a stage can
also worsen the spectrum dramatically, as Beam KS demonstrates. These are
native causal interventions, not proof that original EQ should be removed.
Existing original v12 readbacks retain the nonneutral gains in those programs.

A fresh four-cell LA BASS4FZ original/native comparison changes only Character
Amount and the three EQ gains, with a constant setter schedule. Every original
execution has two MMU mappings, zero DSP faults, and all 512 current-program
values equal to the staged v12 program. The unchanged original cell also
reproduces the full-bank reference WAV byte for byte. Raw captures are removed
after saving their hashes and scalar results.

| LA BASS control cell | Original RMS, dBFS | Native RMS, dBFS | Original peak, dBFS | Native peak, dBFS |
| --- | ---: | ---: | ---: | ---: |
| Original Character and EQ | -8.1294 | -8.2036 | -0.1817 | approximately 0, clipped |
| Character Amount neutral | -12.7868 | -11.7028 | -3.4866 | approximately 0, clipped |
| EQ gains neutral | -18.8129 | -19.4366 | -9.2210 | -8.8362 |
| Both neutral | -24.0876 | -23.2749 | -11.8370 | -8.8726 |

The original really uses the EQ boost: neutralizing it reduces original RMS
by about 11.30 dB with Character neutral, versus 11.57 dB natively. Removing
EQ to eliminate clipping would therefore erase intended sound. The native
signal already has higher peaks with both investigated stages neutral, and
its Character response also differs. This localizes remaining work without
establishing a universal EQ bug, a complete internal stage order, or a justified
global attenuation. Filter/source/envelope and other retained differences must
be resolved through their own controlled tests.

Remaining work includes original transfer/order/gain qualification for EQ and
Character, unsupported distortion selectors, chorus/tape details, feedback and
room-network behavior, Atomizer's external-input assumptions, and joint audible
acceptance at high polyphony/Unison. Preserve the separate default-off source,
fine, gain and phase profiles. Do not replace these investigations with global
attenuation or preset-specific fitted switches.

Private evidence is under the R6 campaign's `baseline/`, `fx-controls/`,
`candidates/fx-section-factorial/`, `candidates/fx-native-v2-joint/`, and later
explicitly named audio epochs. Public reports contain scalar/provenance data
only. Original firmware, tables, source banks and reference audio remain local.
