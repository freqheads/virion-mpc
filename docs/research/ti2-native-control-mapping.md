# TI2 native control mapping checkpoint

The requested target is for every sound control to edit its original TI2
parameter and reach the corresponding reconstructed native processor. **This
target is not complete.** Original parameter storage, matching control names,
and successful state recall do not establish original DSP behavior.

## Original parameter identity and state

`Patch::ti2OriginalParameters` retains 512 canonical Single parameter bytes.
Ordinal ranges 0–127, 128–255, 256–383, and 384–511 correspond to wire pages
`0x70`, `0x71`, `0x6e`, and `0x6f`, respectively. Import retains the caller's
unmodified Single separately and applies the existing recovered v9/v10/v11
upgrade only to the canonical playback view. Shorter Singles have no complete
original-parameter block.

The block participates in semantic patch equality and full/sparse preset
serialization. Legacy presets without it load with original provenance absent.
MPC stores the block as hidden state without consuming additional control
aliases or changing the existing parameter indices.

`projectOriginalTI2Parameters` validates the complete seven-bit v12 block and
projects it without allocation. This still invokes the compatibility importer;
its Hz, time, and other portable carriers are not recovered DSP transfer laws.
The helper is not wired as an authoritative live editor. Existing portable
edits do not yet synchronize every original byte, so replaying the retained
block after such edits would overwrite changes. Complete live synchronization
and migration remain prerequisites for exposing it as the native editor.

## Envelope identities

| Envelope | Attack | Decay | Sustain | Slope | Release |
| --- | --- | --- | --- | --- | --- |
| Filter | 54 | 55 | 56 | 57 | 58 |
| Amplitude | 59 | 60 | 61 | 62 | 63 |
| Envelope 3 | 336 | 337 | 338 | 339 | 340 |
| Envelope 4 | 341 | 342 | 343 | 344 | 345 |

The existing exact-byte live binding table includes amplitude/filter ADSR and
now includes `filterEnvelopeSlope` at ordinal57. This identifies the receiver
coordinate; it does not qualify every source/matrix destination or automatically
connect wrappers to the complete original renderer.

Amplitude/filter ADSR controls now use integer0–127 coordinates on both MPC and
desktop. The shared setter updates the active raw controls, original-byte state
when present, and the compatibility carrier. Filter slope retains original
ordinal57 and amplitude slope retains ordinal62. MPC synchronizes its legacy
raw aliases in the same coordinate space and snapshots all ten original bytes.
The generated skin removes the old millisecond/percent suffixes for these
controls. Main and detail pages keep their existing shared parameter IDs.

The former MPC time range advertised0–30000ms, while its conversion saturated
at raw127 and read back as16383ms. That conversion is removed from the live
editor. Native ranges take priority over old normalized automation, as requested;
previous automation may need remapping. Legacy portable Patch data is converted
once on entering native envelope mode. That conversion is a migration of old
data, not a claim about original TI2 timing or Envelope3/4 processing.

Legacy MPC macro records remain stored but are now inert. Their former extra
cutoff, resonance, LFO, distortion, envelope and ambience transforms are removed
so they cannot override the authored native coordinates. These records are
distinct from the TI2's assigned Soft Knobs, which remain available.

## Amplitude velocity

The MPC `amplitudeVelocityAmount` editor now uses original raw188, integer 0–127,
including the inverted half of its range. Its published parameter index16 and
existing aliases are preserved. The shared setter updates the native depth,
legacy migration carrier, and original byte188 when original provenance exists.
MPC synchronizes visible input, retained raw alias and original-byte state during
edits and recall. Older normalized automation needs remapping.

Native velocity rendering now requires an envelope resource with the original
velocity guard word and a usable neutral lookup denominator. Missing or
incompatible resources reject the patch atomically; replacing a required
resource with a guardless version also fails atomically. Both rendering paths
use the original lookup in native mode. The linear velocity law remains only
for explicitly legacy Patch data, not as a native resource fallback.

## Ordinary four-envelope integration work

`ti2_ordinary_envelope.hpp` and `ti2_ordinary_envelope_bank.hpp` provide a
streaming adapter over the original descriptor/state and receiver owners.
The executing DSP's shared B12–B19 bank stays caller-owned across retained
parts. Every bank visit refreshes those descriptors, even when only another
part received an edit. Per-bank sustain revisions preserve the original
selected-part retarget decision. Release admission belongs to the caller;
every admitted release performs the original pointer write. The adapter adds
no sample clock, time conversion, interpolation, or retirement threshold.

The common initialization helper now preserves the original fractions and
timer for all four banks. Existing source-owner initialization delegates to
that helper without changing its trigger decisions or bank order.

`tests/ti2_ordinary_envelope_test.cpp` is part of `ti2-completion-test`.
It checks output and all six state words against the separate canonical P29B
register/memory implementation, all eight shifts, both native rate words,
all 128 values of the 20 envelope receivers, shared descriptors across two
parts, repeated admitted releases, invalid visits and allocation-free service.
The test can additionally consume private static-template and receiver
resources. Optimized and undefined-behavior-sanitized runs pass with both
synthetic and extracted inputs. This is a component comparison; the new
adapter has not itself been compared directly with firmware execution.

**These adapters are not connected to ordinary Engine playback.** The two
ordinary render loops still process Envelope 3/4 through
`patch_.modulationEnvelopes`. Connecting the original source state requires
the actual dispatched receiver order, retained-part ownership, visit context
and saved event-owner release decisions. Ordinary native voice indices and
MIDI note-off flags do not supply those original identities or decisions.
The frontend coverage counts and incomplete gate therefore remain unchanged.

## Frontend coverage audit

`scripts/dump_mpc_fields.cpp` exports the actual exact-byte binding registry with
`--ti2-byte-bindings` and desktop descriptors with `--desktop-controls`. Compile
it using the pinned DSP Lab headers as for other native tools, then supply those
two JSON exports to:

```sh
python scripts/audit_ti2_control_coverage.py \
  --byte-bindings /path/to/byte-bindings.json \
  --desktop-controls /path/to/desktop-controls.json \
  --output /path/to/frontend-audit.json --require-complete
```

The audit walks definitions reachable from native tabs, resolves local handle
remapping and compact parameter aliases, and includes published Q-Links and
known mode-dependent source/filter targets. Unchanged compact aliases retain
their identity; only relocated aliases are inverted. Display-only `visual.*`
outputs are excluded. Callback semantics, dynamic Soft Knob destinations and
unlisted interactive SDK component types remain unqualified. The command's
strict mode intentionally fails while this coverage is incomplete.

Following the native EQ, Phaser and Character bypass cleanup, the inventory contains529 reachable MPC parameter identities, including editor commands, navigation and dispatchers; this is not a count of sound knobs. 28 have reviewed native coordinates and processor guards,24 have exact-coordinate bindings without qualified backend integration,15 have identified legacy or Virion behavior, and462 remain unverified. Of82 visible desktop descriptors,12 have reviewed native coordinates and guards,8 have exact-coordinate bindings without qualified complete backends,6 have identified legacy or Virion behavior, and56 remain unverified. Desktop IDs92/95 remain separate hidden legacy storage. Unverified does not mean nonnative.

The subsequent distortion bypass retirement leaves528 reachable MPC identities
(28 guarded,24 exact-coordinate-only,14 legacy/Virion and462 unverified) and81
visible desktop descriptors (12 guarded,8 exact-coordinate-only,5 legacy/Virion
and56 unverified). Desktop IDs90/92/95 are retained hidden storage. The refreshed
strict audit still reports7 unresolved local UI handles and0 unknown aliases;
its unreviewed callback/dynamic surfaces remain blockers. Registering the42
matrix byte bindings below does not automatically qualify their UI callbacks
or complete source/destination processors.

The refreshed strict audit has0 unknown compact aliases and7 unresolved local handles. Callback semantics, dynamic Soft Knob destinations and unlisted interactive SDK types remain unqualified. The audit still fails. The preceding runtime integration is recorded in [the integration report](../validation/ti2-native-pitch-distortion-runtime-main-integration.json); the EQ follow-up records the refreshed surface separately.

## Phaser controls and admission

The seven existing MPC Phaser editors now use original raw212–218, with stages
at 0–5 and the six other controls at 0–127. Desktop Phaser Mix uses raw213 at 0–127.
The shared editor updates native raw controls, compatibility carriers and the
retained original byte when present. Frequency 125,126,127 stay distinct even
though the compatibility Hz carrier collapses all three to 18 kHz. A historical
frequency-edit marker is migrated once; a new gesture does not revive stale
original bytes. Published parameter IDs and compact aliases are unchanged.
Older normalized Phaser automation needs remapping.

The native processor reads raw coordinates directly. Native wet Phaser playback
requires the private v2 tables, a 48 kHz engine, and the original effect topology.
Missing resources and the incompatible research profile reject the patch
without changing the active patch. Unsupported rate changes reject before
mutating the engine. Fresh dry Phaser needs no tables; Mix routes from the TI
matrix, assignable LFOs or assigned Soft Knobs require them even at a zero base
Mix. Resource removal cannot discard a selected native processor or its running
clock. Provisioned helper voice banks copy immutable Phaser tables and keep
effect histories on the primary bus.

An authored native Phaser never selects the alternate processor on resource or
profile failure. Explicit legacy Patch data still has its migration path.
Original lifecycle, fractional matrix automation and whole-chain audio
equivalence remain unqualified; original coordinates and a processor guard do
not establish those properties.

Native Phaser now ignores the retained Virion bypass flag. Its original Mix
coordinate controls wet output, and the complexity estimate follows that same
coordinate even without an assignment. Direct Effects callers fail closed for
unavailable or incompatible native wet Phaser rather than returning dry audio
or entering expanded DSP. EQ and Phaser guards also inspect modulation-driven
gain/Mix changes in the expanded profile, both with and without a legacy module
mask. An invalid original Phaser vector propagates failure instead of dry audio.
Engine admission also rejects incompatible profile edits while an original EQ
or Phaser owner remains running after its gain/Mix returns to neutral. The
active patch survives rejection; neutral controls do not imply retired owners.
The retained Phaser bypass record now has no touch, Q-Link or visible desktop
editor. Its existing canonical ID, compact alias and published MPC host slot
remain reserved, and desktop ID92 stays hidden and nonautomatable. All seven
original Phaser controls remain editable while the retained bit is false.

## EQ controls and admission

The seven MPC EQ editors and three desktop gain editors now use original
seven-bit coordinates. The shared editor and hidden metadata preserve all896
input positions, including paired Low Frequency labels and capped Mid Frequency
carriers. Native EQ reaches original50773 arithmetic through the ordinary
Engine effect bus, requires the private v1 resource for wet or possibly
modulated gain, and rejects unsupported rates/profiles atomically. Existing
parameter IDs/aliases remain stable; eight new storage-only records consume no
MPC control slots. Old EQ automation needs remapping.

Native EQ no longer accepts Virion's master or band bypass flags as DSP inputs.
All seven original receivers remain active; raw gain64 is neutral. Native
histories, vector timing, modulation, resource admission and response curves
ignore the four retained flags. MPC removes their switches and editor gates,
including the host ingress that previously blocked gain/frequency gestures.
The four existing MPC slots are reserved holes in full/compact host layouts,
and desktop ID95 is hidden. Their saved bits remain readable for explicit
legacy state; older native bypass automation needs remapping to original gains.
The remaining chorus, delay, reverb, filter-bank and Atomizer
software bypass controls remain unfinished.

Final optimized/UBSan checks pass, as do actual original-instruction comparisons,
MPC adapter/skin checks and the hosted universal desktop core/EQ cohort. The
full desktop EDM catalog remains unqualified because the archived fixture lacks
current filter/room resources. The regenerated CLI cohort also passes imported
EQ resource loading, block splitting, malformed resources, rate/profile
rejection and output preservation. The strict frontend audit still fails, as
required by its unresolved entries. See [the EQ contract and exact evidence
scope](ti2-equalizer-integration.md).

## Character Amount/Tune and native Analog Boost

MPC Character Amount/Tune now use original raw225/226, including assigned Soft
Knob destinations85/86. The existing IDs and compact aliases remain stable;
three hidden state fields append after all6500 prior canonical values. Physical
fields migrate old states and no longer own native coefficient selection.

Ordinary Analog Boost now uses the recovered continuous word coefficient owner
and original stereo recurrence, after the part's delay/reverb section. It retains
histories through Amount0 and ignores the Virion Character bypass record. Native
wet playback requires the private word resource and a supported rate/profile (ordinary and expanded FX are admitted);
missing resources cannot select the old grid or dry substitute. Both wrappers
and the CLI load the resource. The original instruction comparison reports zero
word mismatches; parameter, state, resource, ordering and callback tests pass.

All nine Character selectors now reach recovered native word kernels through
ordinary and expanded FX. The complete private resource is provisioned by MPC,
desktop and the CLI; selectors1–8 cannot substitute the Analog Boost-only
resource or generic Character DSP. Selector edits synchronize original282 during
live edits and queued saves. Bulk recall preserves unsupported original282 and
rejects it until an actual supported selector gesture. The three controls now
have processor guards in the audit. The native64-frame service, float bridge,
and boundary-based fresh-history selector replacement remain adapter policies;
original owner allocation, service epochs, fades and retirement remain
unqualified. See the [Character integration contract](ti2-character-integration.md)
and earlier [Analog Boost evidence](ti2-analog-boost-integration.md).
Overall native mapping is still incomplete.

The retained Character bypass record now has no touch or Q-Link editor. Its
canonical state, compact alias and MPC host slot are preserved alongside the
four retired EQ records and Phaser's record. Profile loading admits only these
six explicit hidden reservations and rejects duplicates or unrelated hidden
metadata. Selectors and Amount/Tune remain editable with the bit false and
retain their native values through project recall.

The Global FX meter now follows native Phaser Mix and Character's native wet
selection, alongside the existing native EQ gain test. Neutral Analog Boost
Amount0 and native wire-through selector3 do not count; the other nonneutral
native selectors do. Explicit legacy data without native coordinates retains
its old switch-based count. This is a base-control indicator, not a measure of
running tails, modulation activity, original program ownership or CPU cost.
See [the insert-control receipt](../validation/ti2-native-insert-bypass-retirement.json).

## Distortion coordinates and original Off selection

Drive, Mix, Treble, High Cut, Tone and Quality now use the original seven-bit
editor coordinates. All seven recovered runtime adapters read their retained
raw bases instead of inverting physical display carriers. This corrects the
High Cut ten-octave/logarithmic mismatch and removes the old Quality1x–4x menu.
The existing IDs and compact MPC aliases stay fixed; six new fields use hidden
storage only. Desktop Drive/Mix share the same native coordinate API.

Original Distortion selector0 remains Off through direct gestures, queued menu
selections, save-before-audio and state recall. Native Off is no longer coerced
to Light plus a Virion bypass flag. Historical pre-native switched-effect
state retains its explicit migration. Invalid native words and unsupported
original selectors reject admission without replacing the audible Patch.

See [the distortion coordinate checkpoint](ti2-native-distortion-coordinates.md)
for the mapping and remaining processor limits. Hard4 remains unqualified;
native distortion no longer uses the retained software bypass. That earlier
distortion checkpoint had535 MPC identities
and84 desktop identities; it still fails the strict completion gate.

## Matrix editor and original bytes

The six TI matrix rows retain their original source, three destination and
three signed amount coordinates. The shared byte-binding registry now includes
all42 fields. Amount is byte minus64; the editor admits the40 documented source
ordinals and all128 registered destination identities. A registered identity
does not establish that its complete destination processor is qualified.

The prior MPC projection could play amount-24 while leaving its original byte
at64 instead of40. The corrected projection synchronizes supported source
coordinates and all18 destination/amount pairs, without manufacturing a Single
block when original provenance is absent. Unsupported original source bytes
survive sanitized Off playback until an explicit source gesture replaces them.

Live edits mirror original storage immediately. An amount gesture writes only
its depth and preserves the source and destination identities.
Queued selector projection includes the corresponding original byte in a
save-before-audio, including explicit source Off when the sanitized source is
already Off. Row clear explicitly writes original source/destination Off and
neutral amount64. Existing canonical IDs, aliases and host slots are unchanged.

The component gate passes4,848 coordinate, synchronization and allocation cases
in optimized and UBSan builds. The complete binding inverse sweep passes17,989
cases. These are coordinate/state contracts, not complete qualification of the
matrix source producers, receiver events, destination processors or original
streaming owner. The actual full and compact MPC cohorts now also pass4,848
gestures each, immediate original-byte mirroring, all18 active route readbacks,
endpoint and queued recall, explicit Off over an unsupported source, row clear,
absent provenance and allocation checks. Compact menu/search, Undo/Redo and
stale-confirmation guards pass. The257-program factory state/Patch/audio
compatibility prefix passes on unchanged production sources. The optimized SDK
host passes19 checks with seven expected reserved-slot empty-label warnings.
The initial impossible unsupported-destination fixture and the attempted row
clear behind a restored modal are retained as corrected test failures, not
native DSP failures. All128 destination identities are registered; their
complete backend qualification remains a separate question.

See the [scoped distortion/matrix validation receipt](../validation/ti2-native-distortion-matrix-authority.json).

## Remaining implementation blockers

### Independent native pitch editors

OSC1/2/3 Coarse, OSC2 Fine, Transpose, Unison Detune, Panorama and Unison
Spread now edit integer0–127 TI2 coordinates. The shared editor retains
ordinals20/25/171/26/93/505/10/506, synchronizes original bytes when present,
and supplies compatibility carriers to the existing renderer. Desktop exposes
the same coordinates for its six corresponding controls. Published IDs,
parameter order and MPC compact aliases are unchanged; old automation needs
remapping where its former physical range differed.

Assigned Transpose no longer changes each oscillator's coarse editor or stops
at the former summed-semitone limits. Native coarse-plus-transpose carriers
retain their full -128 through126 range through sanitization. Explicit legacy
Patches retain their earlier carrier bounds until entering native coordinate
mode. Older portable carrier migration cannot establish original provenance.

The focused optimized and UBSan coordinate checks, all128-value MPC edits,
immediate raw/original mirroring, endpoint recall, assigned Soft Knob endpoint
travel, 256-program recall cohort, dependent regressions and regenerated skin
checks pass. See [the scoped receipt](../validation/ti2-native-pitch-coordinates.json).
These are coordinate and wrapper results: native Classic pitch/fine profiles,
original event/lifecycle timing and whole-patch sonic parity are not newly
qualified. The strict frontend gate still fails; these controls remain marked
as exact coordinates without a qualified complete backend.

The MPC legacy OSC3 mode and its shared Q-Link values now follow level and
possible Soft Knob/LFO/matrix receivers during live edits, using the same
activity predicate as project recall. The derived display update retains legacy
routing; an explicit Off selection still stays Off when its level is raised.
This fixes the Init-based SDK state regression without changing OSC3 synthesis,
parameter identities or its original selector's reconstruction status.

The canonical supervisor's special audio owner, work-mode transition,
alternate voice scheduler, pending activation and source-buffer ownership now
have native implementations. Its recovered work load/save/retirement and
frame notification calls dispatch directly. See the
[activation dependency contract](ti2-native-supervisor-activation.md).
This does not change the frontend coverage counts: full ordinary streaming
activation and the remaining control consumers still require integration.

The [cache CPU/resource frontiers](ti2-native-cache-frontiers.md) now include
joined pending preparation, workspace restoration, original budget/aging
decisions and a composed resource release with full register and DMA ownership
checks. The staged5FBAB CPU/resource/FFT composition now passes its complete
declared original-execution cohort. The [retained-program tail](ti2-native-retained-tail.md)
now executes natively through P5385F, including quality profiles and extra work.
The [program-cleanup CPU composition](ti2-native-program-cleanup.md) now also
executes directly, including two actual supervisor cleanup branches. The
executing cache/cleanup publication and event owners and
ordinary streaming remain unconnected, so these components do
not change the frontend inventory or make the strict completion gate pass.

The [native input-frame service](ti2-native-input-frame.md) now composes its
two original mixer visits with actual descriptors and histories. It remains
separate from the unfinished ordinary Engine owner.

The [staged native program builder](ti2-native-program-builder.md) now joins
the real budget/scan/context, workspace, graph-construction/storage, activation
and queued-release phases. The [output/wait CPU composition](ti2-native-output-wait.md)
also has explicit Engine APIs and original-execution qualification. Its polling
tests use declared ESAI samples and retained-peak interventions; they do not
establish an executing SSI clock or event owner. Ordinary streaming, full voice
call context and frontend consumers remain unfinished. A fresh strict audit
reported536 MPC and84 desktop identities and still failed. The refreshed
inventory above includes the later pitch, distortion and EQ frontend changes.

The [builder/output integration report](../validation/ti2-native-builder-output-integration.json)
records 28 passing native UBSan contracts on the combined sources. This includes
10,683 parameter-inverse checks. The prior test abort came from missing
test-only readback cases for the already registered original Envelope3/4 slope
coordinates339/344; those cases now participate in the full sweep. The earlier
failure is retained, and no production mapping or test threshold changed for it.

The subsequent [native audio-peripheral join](ti2-native-audio-peripherals.md)
now connects the original ESAI clocks/interfaces, DAX, FIFO and concrete IRQs
through shared Engine APIs. The final sources pass 31 dependent UBSan contracts
and 14 audio/resource ASan/UBSan contracts; both original-device builds pass
853,137 exact checks. This closes an audio-device integration boundary, not the
ordinary renderer or frontend gate. It does not change the inventory counts
above. Real CPU timing, startup/board/MIDI/voice ownership and the remaining
control consumers are still required.

- Complete the frontend audit's unresolved callback and dynamic-control
  semantics. `skin-layout.json` alone does not enumerate every control;
  counting all TUI handle strings also includes inactive definitions and
  display components, so neither count certifies coverage.
- Keep mode-specific TI2 aliases tied to the same original byte. OSC3's combined
  original selector and the shared oscillator/effect coordinates cannot be
  represented by independent portable knobs without explicit ownership rules.
- Replace the remaining lossy inverse conversions. Legacy oscillator coarse
  fields include global transpose, so readback cannot reconstruct those
  identities. The EQ editors now retain authoritative raw coordinates, including
  distinct Low Frequency steps with the same displayed Hz label.
- Rebind the remaining legacy frontend domains. The existence
  of a retained raw field does not make its visible editor or backend native.
- Remove or explicitly migrate Virion sound controls with no direct TI2
  counterpart: shared legacy filter modulation controls, unison phase spread,
  expanded effects, software effect bypasses, and the extra synth-bus Atomizer
  controls. Do not silently assign them unrelated original bytes.
- Complete native consumers for Envelope3/4, original post-effects Patch Volume,
  and the remaining voice/effect/control graph. The present Patch Volume gain
  table is a calibration, not the recovered original post-effects law.
- Complete native-resource admission for the remaining processors. Engine now
  rejects an authored native amplitude/filter envelope when its resource is
  absent, preserving the current patch. MPC keeps missing-resource playback
  silent. MPC adapter audio validation now requires the envelope resource in
  its disposable fixture; a no-resource fixture cannot qualify native audio.
- Validate live edits, reset, copy/move, old/new state recall, both wrappers and
  endpoint travel. Original-instruction and audible comparisons are separate
  from storage and unit-conversion tests.

The broader renderer limitations remain recorded in
[fallback removal](ti2-no-fallback-removal.md) and the
[recovery campaign](ti2-completion-100/README.md). Keep their admission/resource
guards in place while implementing the missing integrations. No complete native
mapping or TI2 sonic-parity claim follows from this checkpoint.

## Validation of this checkpoint

- Native parameter tests exercise all128 values of the ten envelope coordinates
  and eight desktop ADSR controls, original-byte preservation, legacy migration,
  invalid-input rejection and allocation-free original parameter projection.
- Envelope engine checks pass for live edits, slope/ramp state, release,
  allocation, both native rates and missing-resource rejection.
- The native regression gate was completed in stages: the completion components
  and preceding C++ tests passed; importer assertions were updated to account
  for distinct retained original bytes, then importer and CLI/extraction checks
  passed. Legacy calibration fixtures select their portable mode explicitly;
  native fixtures provide envelope resources. No acceptance threshold changed.
- The full MPC adapter, performance-matrix adapter, controller lifecycle adapter
  and legacy parameter-order checks pass. Endpoint and state tests verify that
  the ordinary control, retained raw alias and original parameter byte agree.
  Original5927 indices and existing native alias assignments remain unchanged.
- All33 native skin checks pass. Only generated envelope value suffixes change;
  Q-Link routes and navigation remain unchanged.

The velocity follow-up also passes all 128 input values, raw188/alias/state
synchronization, missing-guard and resource-replacement rejection, audible
native-vs-explicit-legacy velocity checks, callback splitting and allocation
checks. The full MPC adapter and all 33 skin checks pass; the generated velocity
readout drops its former percent suffix. These checks qualify this path, not
the remaining frontend inventory or the complete voice/effect graph.

A follow-up regression cohort passes velocity controls, Phaser runtime,
performance-matrix engine, controller lifecycle, original parameter state,
preset I/O, patch updates, engine, effects, legacy parameter upgrades, legacy
unison import, envelope parameters, envelope engine, live bindings and importer
tests. The general feature test crashes with the platform's default stack on
both unchanged base `03765d0` and this candidate; both pass with a 32 MiB Mach-O
executable stack reservation. This test setup issue is retained separately
from DSP regressions. No system stack configuration or audio threshold changed.
The actual controller-lifecycle and performance-matrix MPC adapters also pass
with fresh disposable content fixtures. CLI checks pass for native conversion,
render equivalence, missing-resource rejection and output guards using freshly
compiled tools. These functional tests do not qualify missing original DSP.
The legacy host parameter-order check passes on the final sources, preserving
published parameter identities and host read/write bindings.

The Phaser follow-up passes all 774 supported MPC coordinates (six seven-bit
axes and six stage selections), with agreement between editor, raw alias,
original byte and audible Patch input. Desktop Mix passes all 128 coordinates.
The full MPC adapter passes, including queued confirmations saved before audio
processing, original high-frequency state recall, and dense/compact factory
replay. All 33 native skin checks pass. All 6,440 IDs and existing compact aliases
remain unchanged; no new controls or parameter slots are added.

Processor checks pass with the local TI2 Phaser resource for control endpoints,
missing-resource/profile/rate rejection, idle resource retention, native voice
bank provisioning, callback splitting and allocation behavior. Bank-import
plumbing uses an explicitly synthetic coefficient fixture and passes all 256
imports; this is separate from original-resource fidelity checks. The focused
resource-backed direct/queued-worker test passes at declared latency for both
48 kHz and 44.1 kHz host rates. The engine remains at its supported native rate.

The initial missing UI-output directory and import-path setup failures are
retained with their corrected generation checks. The bank fixture's missing
resource, legacy omitted-metadata assertion, queued-save alias mismatch and
bulk-replay observer failure are retained with their fixes and passing reruns.
No sound thresholds or historical fingerprints for unrelated controls changed.

These checks do not include an installed MPC, a rebuilt VST3 bundle, or a new
original-firmware audio equivalence cohort. Private validation receipts retain
resource hashes, failures and scratch cleanup results without publishing the
resource data.
