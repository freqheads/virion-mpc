# TI2 fallback removal: implementation checkpoint

The target is to replace every approximate synthesis/effect substitute with the
corresponding TI2 processing. **That target is not complete.** The normal plugin
still runs approximate paths; this checkpoint must not be packaged or described
as a fallback-free engine.

The [native Classic Delay live-control change](ti2-native-classic-delay-live-controls.md)
keeps the existing fixed native stream active during Send, feedback and Color
edits, including a retained tail at Send zero. It uses the recovered receivers
and publishes carriers at native vector boundaries without rebuilding the ring.
The wider shared-program delay domains remain separate work.

The subsequent [fractional effect-tempo change](ti2-native-fractional-effect-tempo.md)
extends native Room targets and cold fixed Classic activation to fractional
63–190 BPM, and reuses the recovered fractional Clocked Tape target receiver.
The [native Classic moving-reader continuation](ti2-native-classic-delay-retunes.md)
now admits mode/tempo retunes with the qualified shared live-rate resource,
preserving the ring and both channel histories. Missing-rate and unsafe-read
footprints retain their guards; delay modulation and the wider shared-program
domains remain unfinished.

The [native source-clock/MIDI frame](ti2-native-source-midi-frame.md) joins
retained queue and controller processing to the pre-serial global-frame
boundary through a caller-owned canonical State. Its maintained original/native
comparisons and native MPC wrapper regression pass.
This does not activate ordinary continuous playback or replace the remaining
audible approximations.

The [native common-distortion playback](ti2-native-common-distortion-playback.md)
now replaces ordinary Wide/Bounce/Fold processing, selectors12..17, with the
qualified stream and modern MAIN globals. Their legacy approximations are
deleted and their generic tanh path is no longer admitted. Both wrappers load
the private resource; unsupported configurations reject selection. Original
program-pool lifetime, wider graph activation and complete-engine fidelity
remain open.

The [native modern reducer playback](ti2-native-modern-reducer-playback.md)
also replaces selectors18/19 in ordinary and expanded playback, using the
original coefficient producers, rate/bit arithmetic, Mix ramps, cooldown and
64-frame control clock. Their legacy and duplicate portable algorithms are
deleted.

The [native spice playback](ti2-native-spice-distortion-playback.md) replaces
Mint/Curry/Saffron/Onion/Pepper/Chili20–25 in ordinary and expanded playback.
The six original nested topologies, controls, ramps and histories now run
natively; legacy and portable spice substitutes are deleted.

The [native old reducer/filter playback](ti2-native-legacy-reducer-playback.md)
replaces selectors8–11 in ordinary and expanded playback, with actual PART
Drive/gain/history publication, native quantization/filter/rate arithmetic and
the observed48kHz globals. Its legacy and portable substitutes are deleted.
The [native Digital/Rectifier playback](ti2-native-digital-rectifier-playback.md)
also replaces selectors5/7, with original nested arithmetic, Treble/High Cut,
ramps and actual PART control/history publication. Their legacy and portable
substitutes are deleted.
The [native Soft/Medium playback](ti2-native-soft-medium-playback.md) now
replaces selectors2/3 with the complete immutable primary neighborhoods,
original graph arithmetic, PART publication and64-frame controls. The legacy
and portable2/3 substitutes are deleted.
The [native Wave Shaper playback](ti2-native-wave-shaper-playback.md) also
replaces6 using the existing decoded sine/Drive/gain owner and native graph
controls. Its fitted bus/High Cut and portable transfers are deleted.
The [native Light playback](ti2-native-light-playback.md) additionally replaces1
with the actual native startup-owned neighborhood, graph and PART controls.
Its v2 primary resource retains v1 Soft/Medium compatibility. The original
never-wet Mix0 endpoint is separately qualified without curve data. Hard4
remains approximate; its valid Drive/full signed24 input domain reaches live
physical voice-template memory, requiring the actual runtime owner rather than
a frozen table. Wider engine gaps remain open.
The [explicit distortion ownership cleanup](ti2-distortion-routing-ownership.md)
also removes the now-unreachable generic tanh route and its normalization cache,
with exact frozen-source preservation. This does not remove Hard's remaining
approximation or complete the wider target.

The [native graph construction](ti2-native-graph-construction.md),
[copied-code FX dispatch](ti2-native-relocated-fx.md) and
[retained compiler admission](ti2-native-compiled-fx.md) now connect actual
allocation, emission, relocation and graph records to qualified native FX
bodies. This includes the shared LFO, matrix publication, classic EQ/phaser,
classic delay/reverb, postmix and gain/mix/ramp bodies. The construction-to-FX
join is qualified for the declared gain graphs in all three graph roles;
the wider classic FX graph has its separate copied-code comparison cohort.
These callable components still need ordinary playback activation, complete
program/event/code-epoch ownership and the selected modern MAIN bodies.

The [native program FX call](ti2-native-program-fx.md) additionally joins the
actual E04/E65 supervisor prefix, geometry and cost/return around an admitted
graph, with executable and manifest checks on every visit. This closes those
specific control/audio call boundaries; it does not supply the full DE0
supervisor, selected modern MAIN processing or ordinary MIDI-to-output activation.

The [native voice graph caller](ti2-native-voice-graph.md) now joins primary
source, OSC3, control/filter/output passes and actual graph return. Its initial
4,096-visit independent-memory cohort passes 47,777,376 exact tracked-word
checks. Normal streaming activation and engine-wide fallback removal remain open.

The latest [source pipeline checkpoint](ti2-native-source-pipeline.md) connects
cached-source replay, native envelope/LFO/matrix production, P72F preparation
and canonical P430 source-vector execution in one Engine transaction, including
shared-noise FM. The same control frontend now publishes exact P566C6
control words for mixed and dual advanced source pairs. Native wrapper
admission requires the decoded wave identity and oscillator tables for TI
wavetable, PWM, Grain and Formant, and the paired-gain/Sub and applicable
pitch-warp tables for HyperSaw. The normal renderer still has Classic
Saw/Pulse, OSC3/Slave, pitch/phase and wavetable cache approximations.
Continuous source scheduling remains open.

This checkout preserves a maintained-source snapshot of the existing
`virion-ti2-completion-100` recovery candidate (base
`86c8168175c1c34a732f7e26135c4bc843c6597f`, with its existing uncommitted work).
The recovery code predates this checkpoint. Its source hashes are retained in
`private/no-fallbacks/candidate-source.json`. The source worktree, main and
installed plugins were not edited. The separately cached public main revision
`d155566` is not merged into this snapshot.

The [Tape program join](ti2-native-tape-program-join.md) closes repeated-copy
code admission and per-instance nested returns, then composes the actual Tape
workspace, constructors, census and physical-storage owners with retained native
control/audio graphs. Full native regressions and bounded reference comparisons
pass. A longer wet-tail probe exposed a separate larger-geometry boundary; the
original's invalid memory reads remain retained and unqualified. Ordinary Tape
activation and complete engine-wide fallback removal remain unfinished.

## Replaced restriction

The canonical custom-LFO callback P4F579 previously passed live descriptor and
sample memory through the loader resource's 64-record and fixed-atlas bounds.
The canonical source initializer could therefore reject a live aliased selector
that the original callback handles by reading current physical memory.

The recovered callback now delegates the custom lookup to its resource owner.
The canonical owner reads the two actual Y descriptor words at
`40002 + 2 * low16(selector)`, computes the original signed fixed-point
coordinate, and interpolates the actual current X sample pair. Provisional
stores are forwarded through the existing transaction. An absent or invalid
physical word rejects the visit; there is no guessed waveform or invented
resource data. The immutable decoded resource retains its authenticated file
format and bounds.

The callback comparisons use original linear M2 addressing. Other modifier
contexts are not qualified by this checkpoint.

The shared TI2 coordinate arithmetic, interpolation, full returned accumulator,
phase history and audible transfer remain explicit. DSP Lab supplies the
existing integer/interpolation primitives through the unchanged published pin
`22502a639b0f92634b7be846572f1e33f7096d29`.

## Native source/matrix binding

The source initializer's `RejectMatrixInitialization` default is removed.
`VoiceOwner<>` now owns the recovered native C79 producer/receiver composition.
Its setup overloads bind the actual control resources, receiver metadata and
matrix source descriptors. Enabled matrices execute that processor directly;
there is no portable modulation substitute or rejecting placeholder policy.

Engine canonical-control setup now binds the same source/matrix implementation
when matrix resources are supplied. `initializeTI2CanonicalSource` processes the
actual P564CB/P56119 invocation with the caller's original identities/registers
and provisional canonical journal. Failed setup preserves the existing binding;
copies require rebinding, moves transfer and clear the old owner, and prepare
clears both control and source bindings. Native checks exercise a real constant
source through the recovered target/Panorama law, exact journals, copy/move,
missing-word rollback, resource failure, rate rejection and zero allocations.

This completes the default implementation/binding at that explicit canonical
source/matrix endpoint. Complete ordinary MIDI-to-output rendering and the
remaining engine-wide fallback replacements are separate work.

## Verification

The new original-instruction oracle runs actual P4F579 with genuine MMU mapping,
seed 980123, eight selector identities from 0 through 65535, current signed
descriptor/sample words, fractional coordinates and four sample regions. Each
optimized and UBSan build passes 81,920 exact checks over 16,384 visits, including
10,240 visits beyond the loader's 64 records and 12,288 reads outside its atlas.
No gain, delay, phase or waveform fitting is used.

The existing uncut P564CB source-initialization oracle passes 4,096 scenarios
and 6,644,839 exact checks in each build. Its C79 matrix gate remains zero;
this is not qualification of the previously failing enabled-matrix case512.
Native contracts additionally check provisional descriptor/sample forwarding,
independent journals, missing-word rejection and allocation-free processing.

An additional uncut P564CB cohort now binds the production C79 provider and
twenty ordinary Panorama destinations. Its 4,096 scenarios alternate enabled
and disabled matrix service. Both optimized and UBSan builds pass 6,648,935
exact original memory/register checks, with physical/shared seven-wave LFO
initialization. This qualifies that declared join, not every matrix target.

A second declared cohort uses the default native source owner across fourteen
controller/LFO/Panorama destinations: raw1,10,68,80,136,67,79,135,71,83,69,81,72,84.
It explicitly authors current custom-selector0 before each case so that a route
changing the LFO type has a valid physical descriptor. Optimized and UBSan each
pass all 4,096 scenarios and 6,649,753 exact original memory/register checks.
This controlled intervention is recorded separately from the invalid random
selector cohort; it does not assert correctness for every initialized program.

The complete native `make -j4 test` gate passes against the pinned installed
dependency. The first invocation exposed an inherited control-test include
error: the test instantiated the new register-aware live interface while
including only its forward declarations. It now includes the implementation
facade, with every assertion preserved; focused optimized/UBSan checks and
the full rerun pass. Both failed and passing receipts remain retained.

After binding the real default source/matrix processor through Engine, the full
native gate passes again, followed by all four SDK adapter suites (plugin state,
legacy parameter order, performance matrix and controller lifecycle). Engine
ownership/rollback/rate checks also pass under UBSan. Source hashes remain stable
and the combined workspace is removed. The first Engine-specific fixture used an
on-chip part where the live-control API requires an external retained part; that
failed fixture is retained, followed by the correctly mapped external-part pass.

An exploratory fourteen-target controller/LFO matrix cohort is **not qualified**.
The original reference reports reads at invalid addresses 800000/800001, and
the native initializer rejects case119. This authored fixture cannot support
changes to production DSP or a claim about the prior case512. Further broad
joins require valid initialized program state; no reference fault, rejected
case or selected destination was hidden to produce a passing cohort.

Run the plugin-specific firmware check through the existing driver:

```sh
python research/check_canonical_source_voice_init.py --custom-lfo \
  --firmware /path/to/Access\ Virus\ TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/reference --output /path/to/fresh-receipt.json
```

Add `--ubsan` for the sanitized run; use `--matrix` instead of `--custom-lfo`
for the declared C79/Panorama join, `--matrix-controllers` for the fourteen-target
cohort with explicit selector0, or omit these flags for the unchanged
source-initialization cohort. The native custom-LFO contract is in the ordinary
`make test` completion gate. The [scalar receipt](../validation/ti2-no-fallback-removal.json)
separates passing cohorts and retained failures. Private receipts retain the commands, source,
firmware and library hashes and cleanup results. Initial sandbox/MMU and
self-overwriting-fixture failures are retained separately. Firmware working
images and disposable binaries are removed by DSP Lab workspaces.

## Remaining work for the requested target

| Boundary | Required before removal of the corresponding normal-playback substitute |
| --- | --- |
| Source initialization and matrix | Extend qualification beyond the declared Panorama and fourteen-target cohorts, including the retained case512, with valid original current-memory and returned-context checks. The default implementation and Engine binding are complete at the explicit canonical endpoint. |
| Oscillator/source scheduling | Connect canonical startup, compiler/cache, note allocation, primary/advanced source visits and quality/Unison owners to normal streaming. |
| Envelope, filter and gain chain | Run the actual canonical control/voice/filter/saturation/output owners continuously with original timing, histories and all supported routings. |
| Effects | Connect the recovered distortion, Character, Filter Bank, Chorus, Phaser, Delay and Reverb graphs with their live constructors, shared state, resource lifetimes and bus order. |
| Controls and host state | Complete actual MIDI/automation/transport publication and project restoration without substituting native control laws. |
| Resources and wrapper | Bootstrap and package the required private resource cohort; exercise the real wrapper and both desktop/MPC rate adapters. |
| Acceptance | Run combined full-preset original comparisons, lifecycle/automation/reset/tail tests and device qualification; keep failures visible. |

Existing standalone recovered processors and their historical receipts provide
components for this work. They do not establish that normal playback has
stopped selecting fallbacks. Deleting those branches, making an unqualified
research profile the default, or returning silence would not complete the
requested replacement.

The next shared runtime owners are now maintained and independently qualified:
the [load governor](ti2-native-load-governor.md), the
[control queue/snapshot/replay service](ti2-native-control-service.md), and the
[global input filter/attenuation/scratch service](ti2-native-global-input.md).
The [supervisor pre-cache boundary](ti2-native-supervisor-cache-boundary.md)
also publishes a real successful native continuation before staged cache work.
The [combined receipt](../validation/ti2-native-runtime-owner-recovery.json)
records exact original comparisons, sanitizer contracts and native/SDK checks.
These owners do not activate ordinary canonical streaming; the remaining
global-producer calls, Hard4, Tape Delay and end-to-end qualification stay open.

The [selected-program global control call](ti2-native-global-programs.md) and
[physical pending-release service](ti2-native-pending-release.md) now also have
complete native CPU owners with actual context/queue/work state. Their exact
comparisons include real program swaps and a full55-slot pending-release pool.
The [current-main integration receipt](../validation/ti2-native-runtime-owner-current-main.json)
records the combined oscillator-admission/native-owner build and SDK checks.
Program iteration/arpeggiation, reset/state service, descriptor input mixing
and the complete ordinary runtime still require integration.

## Subsequent native MIDI-router work

The [canonical queued MIDI router](ti2-canonical-midi-router.md) now has a
native implementation of52CAD,5231D,54FA5,54F3C and5605B, with original
program/part iteration and protocol output. Its original comparisons stop only
at explicitly observed terminal indirect handlers. It remains a callable
canonical component; the normal Engine does not yet produce every required
original entry/return context or automatically select this composition.
No engine-wide fallback completion or ordinary audio parity is claimed.


## Joined per-voice control producer

The [native envelope/LFO/matrix producer](ti2-native-voice-controls.md) now
executes the complete control source-word sequence and is bound through
`Engine::serviceTI2CanonicalVoiceControls` to the existing canonical source
resources. Independent retained native memory matched the uncut firmware in
3,456 visits and 22,407,044 exact tracked-memory/source checks, including
coherent geometry and fourteen live destinations, under optimized and UBSan
builds. Existing LFO compatibility and the full native suite also passed.

This adds an executing canonical Engine endpoint; it does not switch ordinary
streaming to the canonical renderer. Startup/note/oscillator/cache/quality
scheduling, retained graphs, audio-chain sequencing and MAIN effects remain
necessary. Complete removal of production fallbacks is still unfulfilled.

The [descriptor input mixer](ti2-native-global-input-mixer.md) now supplies
actual50565/50580 and native55440/55452 reads, including external parallel-move
alias ordering. The [MIDI control frontends](ti2-native-midi-controls.md) also
supply native controller/alternate/pressure/bend entry laws and actual51A10/CB4
continuations. Both have independent original-memory and sanitizer qualification.
Global reset/iteration, retained streaming ownership and the remaining normal
synthesis/effect approximations still prevent complete fallback removal.

The [global reset/state service](ti2-native-global-reset.md) now supplies the
actual counter, sixteen-channel replay, physical/key/program cleanup, protocol
output and front-panel reset entries. The MIDI router exposes its real5231D
entry with initialized visit budgets. Native dependencies and stock receiver PC
positives pass independent original comparisons. Ordinary streaming, complete downstream program-message receivers, full heap
lifetimes and the remaining source/effect
approximations still require completion.

The [selected LFO/input/load/pulse timing service](ti2-native-selected-lfo-timing.md)
now implements25D and all current4693E..46948 target bodies with actual live
vector/buffer code words and Timer0 post-write state. Its21-entry independent
original comparison passes, including input clipping, pulse overflow and load
fallthrough. Complete timer/interrupt epochs, program iteration/arpeggiation,
ordinary retained streaming and normal source/effect replacements remain open.

The [combined reset/MIDI/input-mixer validation](../validation/ti2-native-runtime-owner-reset-midi-mixer.json)
records the full300-target native gate and19 passing packaged MPC SDK checks,
including2,090 restored parameters and byte-identical re-saved state. Existing
compiled inputs remain unchanged; the subsequently added selected-timing owner
has separate optimized/sanitizer original and contract checks. No desktop,
ARM/device, complete TI2 parity or coordinated CPU claim follows from these gates.

The [post-public UI merge validation](../validation/ti2-native-runtime-owner-public-ui-merge.json)
preserves73cfd8ce and passes the refreshed packaged SDK host, four adapter suites
and47 native-skin tests. A stale legacy HyperSaw assertion now checks the actual
strict native-resource admission, retained authored intent and atomic rejection;
it still requires audible HyperSaw whenever the resources support it and checks
subsequent Classic recovery. Production admission/DSP was not weakened. Invalid
fixtures and the genuine pre-correction assertion remain retained separately.

The [native arpeggiator State/global iterator](ti2-native-arpeggiator-state.md)
now supplies560A6 and the actual clock, factory/user compile, key, selection,
pulse and octave bodies with complete represented register output. Original
mode51607 and silent-chord controls qualify that join with real program/physical
admission/release. Downstream note-voice callbacks, complete MIDI frontends,
retained continuous runtime and the remaining normal synthesis/FX substitutions
still require completion; complete fallback removal remains unfulfilled.

The [native global frame preparation](ti2-native-global-frame.md) now composes
actual P5630A and all eleven native pre-serial callees in one retained-memory
transaction through PC5633F, also exposed by the shared Engine API. Independent
original comparisons cover selected control/graph-end calls, reset replay,
arpeggiation, pending releases, MIDI dump and input/timing processing. This
closes that explicit global-service join; serial events, complete ordinary
streaming and the normal source/FX substitutes remain open. The engine must
still not be described as fallback-free.

The [native matching-program message owner](ti2-native-program-messages.md)
now implements54FF0/55991/55AA5, including actual controller/data-entry laws,
descriptor search, immediate quantization/receiver calls, smoothing-record
insertion/retargeting and real scratch/free-list ownership. The original
matching-program MIDI router/fan-out is independently qualified with native
519B2 and50EEC receivers; other downstream receivers and complete ordinary
activation remain explicit. This closes that callable program-message gap,
not the remaining normal source/effect substitutions or complete streaming.

The [native key-scaling owner](ti2-native-key-scale.md) now supplies the full
represented53285/53292/532AF/53301/53319 bodies, all128 note-on/off pitches,
actual family/interval resources and duplicate/release histories. The cold
catalog's duplicate53319 body is removed in favor of this owner; actual program
message dispatch into it is independently qualified. Full physical note/voice
activation and the remaining ordinary source/effect replacements remain open.


The [native note-release and MIDI-echo owners](ti2-native-note-release-midi-echo.md)
now replace the arpeggiator's external53569 release and523EB/523ED echo calls,
and the cold-default catalog's unsupported controller-feedback branch. They
preserve actual pool/key ownership, deferred queue selection/backpressure,
transmit queue words and peripheral state. Incoming note dispatch, physical
onset/legato, ordinary continuous scheduling and remaining normal source/FX
substitutes are still open; complete fallback removal remains unfulfilled.


The [native transport owner](ti2-native-transport.md) replaces the cold catalog's
unsupported active540D3 branch with the actual start/stop, measured-period
smoothing, phase reset/restart and112-word history clear. Both540D6 clock
continuations are independently qualified against unmodified firmware. This
closes that receiver body while incoming note/legato, ordinary activation and
the remaining normal synthesis/effect substitutes remain open.


The [native physical preparation and note-on owners](ti2-native-note-on.md) now
replace the arpeggiator's remaining external onset/legato callbacks. They retain
actual phase/RNG selection, allocation and work links, three admission
placements, paired onset, legato source initialization, deferred packet creation
and the firmware's stack-dependent allocation skip. Global-frame preparation
supplies the actual56330 caller context. Independent CPU-body checks include
real program/chord return frames and ordered DMA commands. Real DMA/timer/IRQ
parent timing, incoming MIDI/special-keyboard frontends, ordinary retained
activation and normal source/effect substitutes remain open. Complete fallback
removal remains unfulfilled.


The [native incoming note and MIDI part routing](ti2-native-note-input.md) now
composes the actual 53337/53548 frontends, retained top/middle/last release,
arpeggiator key/hold/latch processing and special-keyboard controls. The MIDI
router owns the part-note calls internally and carries actual caller frames
through program fan-out and retained routing. The Engine exposes the same
caller-owned canonical endpoint. This removes those accepting-policy paths;
program-note 547DA/5483D and other unbound indirect handlers remain explicit
policies. Real DMA parent epochs, serial/timer/IRQ scheduling, continuous
ordinary playback and remaining source/effect substitutes are still open.


The [native program-note bodies and MIDI routing](ti2-native-program-note.md)
now replace the canonical router's external547DA/5483D program-note policies.
They preserve actual queued/immediate admission, N+1 work creation, retained
mono restoration and the original odd B store. The existing native part-note
routing remains internally owned. This closes those accepting-policy paths;
other indirect handlers, deferred-queue activation, real DMA parent epochs,
ordinary retained playback and normal source/effect substitutes remain open.
Complete fallback removal remains unfinished.


The [native retained note queue](ti2-native-note-queue.md) now supplies the real
53C6F parent preparation, 53CDC dispatcher and six program/physical/MIDI packet
consumers through a caller-owned Engine endpoint. It retains actual descriptor
selection, source call frames, transmit-control authority and atomic failure.
Original retained-memory comparisons and maintained Engine contracts qualify
this callable composition. The older frame-service/global traversal, full serial
intake, real DMA/IRQ instruction epochs and ordinary source/effect substitutions
still need their final runtime joins. The engine is not fallback-free.

The [native MIDI controller routing](ti2-native-midi-controller-routing.md)
additionally binds the actual controller/alternate/pressure/bend frontends,
matching-program messages and 19B protocol reset inside the canonical router
and retained queue. These targets no longer dispatch to an external accepting
policy. Their Engine overloads take the separate original P view explicitly;
the six literal system-value receivers also share one native owner with cold
defaults. Unknown indirect targets, complete incoming-byte and peripheral
epochs, ordinary retained playback and the remaining normal source/effect
substitutes remain open. This is not complete fallback removal.

The [native delay memory and clock nodes](ti2-native-delay-memory.md) now share
P5C3EA/P5C3DE allocation with MAIN Raw511 and supply the real clear, Tape writer,
fractional reader, capacity, clock and ratio bodies to canonical graph dispatch.
Original and copied bodies pass 1,344 controlled visits and 1,409,327,808 exact
RAM/register checks per optimized/sanitized build. The typed Tape processor also
retains untouched single-bank descriptor words and the original high-delay
absent-bank constant-reader branch; its old and two additional cohorts all pass.
These changes remove invalid admission and processing behavior in the recovered
components. Other Tape scalar/filter/nested nodes, live graph/global/control
joins and ordinary Tape wet-path replacement remain open, alongside the broader
continuous native source/output work. Complete fallback removal is unfinished.

The [Tape scalar node stage](ti2-native-tape-scalars.md) adds native curve lookup,
coefficient generation, raw48 smoothing, phase/RNG, oscillator morph and rate
processing to the copied threaded registry (36 identities). Optimized and
sanitizer original/copy gates pass 1,536 visits and 1,610,663,424 exact RAM/register
checks each, with real first-use RNG and rescale branches. Missing-read, stack,
mode, capacity, copied dispatch and allocation contracts pass. An invalid external
Y-array fixture was corrected; its earlier contract passes are superseded and
failed-source replay is retained. Other Tape filter/nested/control-lifetime joins
and the ordinary approximate wet path remain open. Complete fallback removal is
still unfinished.

The [Tape arithmetic/bypass stage](ti2-native-tape-arithmetic.md) adds eight
concrete bodies for signed shifting, add/complement, rounded product/MAC,
minimum bound and actual clear/fade masks (44 registry identities). Both original/
copied optimized and sanitizer cohorts pass 2,048 visits and 2,147,551,232 exact
RAM/register checks each, including native copied dispatch. All 44 missing-read
rollback points and the positive-shift second-store capacity failure pass. Ten
related native tests and actual CLI/source/effect extraction regressions pass.
Activity/skip/switch/filter nodes, full Tape template/lifecycle integration,
ordinary wet-path replacement and wider source/output work remain open.
Complete fallback removal remains unfinished.

The [Tape activity/skip/quiet stage](ti2-native-tape-gates.md) adds four concrete
bodies (48 registry identities). Optimized and sanitizer original/copy gates pass
1,024 visits and 1,073,775,616 exact RAM/register checks each, including copied
native dispatch. Contracts cover 36 baseline missing reads, three taken-skip
late reads, real DO-stack/frame bounds, capacity rollback and zero allocations.
A quiet-node error-status defect was corrected: missing initial words must remain
`missingWord` rather than being reclassified by frame validation. Failed gates
and exact-source replay remain retained. Eleven related native tests and actual
CLI/source/effect extraction regressions pass. Delay switching, saturation/filter
and complete-template/live-lifetime joins remain open; ordinary Tape wet playback
and the broader all-fallback target are still unfinished.

## Current source and Tape continuation

The [source pipeline](ti2-native-source-pipeline.md) tracks the ordinary OSC1
ROM startup admission and the canonical MIDI and board timeline separately.
The [Tape graph](ti2-native-tape-scalars.md#delay-switch) traces recovered
switch, saturation and Color processing through the original compiled
records. The ordinary host still needs one continuous owner for the MIDI
and voice lifecycle, streamed table state, signed-word bus and effects
scheduling before those graph paths can replace the remaining DSP.

The live Filter Bank XFade probe identifies the original contiguous section
chains on Pine and Diva UXS and confirms their in-place signed 24-bit input.
The native kernel matches 1,185 identified visits, including 75,840 output
samples, 4,740 history words and 5,925 coefficient words. The observer also
preserves the complete original render and all 512 preset values. Host
admission remains pending on the upstream signed-word bus and lifecycle.

The canonical graph dispatcher now executes six more XFade control and
coefficient routines through the same authenticated direct/copied dispatch.
The optimized original-instruction comparisons cover both rates and all four
XFade selectors, with 82,432 control contexts and 85,952 cascade sample words
matching exactly. The genuine-memory ASan/UBSan cohort also passes. This
qualifies the individual routines and their coefficient/section composition.
The integrated dispatcher additionally matches the live signed-word graph on
Pine and Diva UXS through the original continuation. All 144 node visits
account for 1,024 audio samples, 128 retained history words and 40 coefficient
words with no graph-state differences. The strict whole-CPU comparison
retains 48 differences in register and scratch state owned by the intervening
ESAI interrupts. The graph replay does not supply that interrupt scheduling.

The [retained Tape visits](ti2-native-delay-memory.md) now provide original
stereo words as signed samples arrive, with commit after the complete vector.
An idle Tape graph preserves current words in the original aliased buffers.
Ordinary Clocked Tape also consumes the recovered control target in its
qualified profile, rate and tempo domain. The host still needs the exact insert
bus producer and persistent scheduling to use the complete wet graph.

The combined native effects and Tape sanitizer tests pass. The macOS arm64
VST3 build passes all ten CTest checks, including Steinberg's validator.
The native MPC adapter passes its resource-backed state and note-on review
for all 257 programs, including Init. The initial MPC fixture lacked newer
distortion and Character resources. The complete fixture passes with the
same validation requirements. MPC callback timing remains unmeasured here.

The [Tape switching/saturation-control stage](ti2-native-tape-controls.md) adds
P5C4E2 and P5BD0E (50 registry identities), reusing the maintained P143 body
through a native atomic leaf API. Original/copy optimized and sanitizer cohorts
pass 1,040 switch visits/1,090,553,360 exact RAM/register checks and 256 saturation
control visits/268,443,904 checks each. All seven switch branch witnesses, 154
missing-read contracts, copied dispatch, stack/capacity/mode/address guards,
pending-table forwarding and zero allocations pass. Fourteen related native
regressions and actual CLI/source/effect extraction checks pass. Saturation audio,
filters/nested nodes and real full-template/shared-state/lifecycle joins remain
open; ordinary Tape wet playback and complete fallback removal remain unfinished.

The [native Tape saturation audio stage](ti2-native-tape-saturation-audio.md)
adds P5BD34 and its real conditional P5BD77 prescale to the copied-code registry
(51 identities). Optimized and ASan/UBSan original/copy checks each pass3,456
visits and3,623,992,704 exact RAM/register comparisons, including native copied
graph dispatch. Contracts cover748 missing reads, geometry/stack/capacity and
late-graph rollback with zero allocations. Fifteen related native cases and
actual CLI/source/extraction checks pass; the ordinary-render probe remains
byte-identical against ab56f2c6. Initial invalid-MMU and reversed synthetic curve
fixtures, plus the inherited keyfollow CLI expectation, remain retained failures.
Remaining color/filter and complete-template/control/global/lifecycle joins keep
ordinary Tape wet playback approximate. Hard4 and wider continuous source/output
ownership also remain open. Complete fallback removal is still unfinished.

The [Tape color and relative-branch stage](ti2-native-tape-color.md) adds four
concrete native bodies and a55-identity registry: P54DF3, P5ABDA, P595BD with
Tape bandpass/direct continuation, and P596A1. Original/copy optimized and
ASan/UBSan cohorts each pass2,440 visits/2,558,605,960 whole-RAM/register checks,
including4..512-word filter vectors and native copied dispatch. Contracts pass
133 missing reads, ordered/late rollback, stack/count/callback/mode guards and
zero allocations. Full-template exploratory admission still rejects actual
multiple copies of one source body; that binding/return-context defect is now
identified, not hidden by a different processor. The complete native build also
needs its explicit-include rerun after one auto-discovery invocation returned an
empty include path. Ordinary Tape wet playback, Hard4 and wider source/output
ownership remain open. Complete fallback removal is unfinished.

## Tape Free/Doppler and retained MAIN continuation

The ordinary imported renderer now uses the [original Tape stereo Time
receiver](ti2-native-delay-memory.md#free-and-doppler-base-timing) at 44.1 and
48 kHz. Authored, smoothed, and modulated Time values share that receiver.
Pending MPC picker edits preserve the original choice byte through state
save and reload. An unchanged host write preserves the existing raw choice.

The [retained program publication owner](ti2-native-program-builder.md#retained-manifest-publication)
commits graph records, RAM, and copied P code before exposing the activated
manifest in the supplied allocation generation. The canonical Tape consumer
uses the active program's ten published control words. Hard4 reads the current
physical curve neighborhood, including mutable cells. The typed XFade path
validates the denominator word for the selected native sample rate.

The [retained program registry](ti2-native-retained-program-registry.md)
now connects active physical program identities to their allocation
generations. The owned supervisor boundary publishes RAM/I/O and logical
retirement together, and retains metadata until actual free-table coverage
permits reclamation. This supplies the missing lookup/publication connection;
it does not yet activate the ordinary Tape or Hard4 native playback paths.

Classic Delay now preserves its native stream for
[warm tempo edits with an unchanged original target](ti2-native-classic-delay-warm-nulls.md).
The original clock/time producers decide admission, including clock-word
quantization and maximum-time-halving nulls. Actual moving targets and changed
modes retain their guard; this is a bounded fallback removal, not complete
warm-retune support.

The combined MAIN comparison lowers XFade 5 and Tape Free through the
original graph builder and runs eight scheduled visits at 48 kHz with the
retained Classic and Wavetable voices. Both Tape banks keep their physical
owner and advance. The ring receives live voice audio, and the test observes
nonzero delayed history after the cold interval. Stereo postmix and final
output-scale state match the original through 27,262,976 exact memory-image
word comparisons in both unoptimized and optimized builds. Simultaneous
predecessor and successor output, ordinary plugin scheduling and host-rate
conversion remain separate qualifications.
