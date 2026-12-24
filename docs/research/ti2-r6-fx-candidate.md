# R6 FX candidate: functional fixes and remaining fidelity work

This is a local research candidate based on `f3bdb8f`, integrated with public
main `c1f1e6119478dc6c206c32a482832e2f4336379a`. It is not a qualified release or
a claim that all effects reproduce TI2. No MPC installation or restart was
performed by this campaign.

Exactly 100 new investigator identities completed this round, excluding the
root and coordinator. All 200 canonical report/result hashes verify, with no
active investigator jobs. Sixteen disjoint groups cover all 256 preset IDs;
same-output presets remain separate programs in the measured cohort.

The optional logical delay reset requires the separately tested DSP Lab branch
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

DSP Lab owns the optional constant-time logical reset. It invalidates the
sequentially initialized ring span without clearing samples or allocating.
Default shared physical reset remains unchanged. The native tests count wet
operations only in test builds; production contains no instrumentation counters.

## Confirmed fixes

* Legacy reverb previously ignored its room profile. It now consumes the
  recovered profile resource through the native implementation. All four
  profiles differ in the native impulse fixture, including Hall versus Small
  Room, in all three active modes and both native topologies. Off and zero Mix
  are exactly dry. This is selector functionality, not a recovered complete TI2
  reverb network or a listening verdict.
* Chorus and delay algorithm dispatch no longer depends on neutral modulation
  route presence. Selective consumers receive the existing effective Mix and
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

The final importer/send-law candidate passed native SDK host 19/19 with no warnings,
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

The full-patch comparisons use original SysEx and tempo, eight frozen resources,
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
