# TI2 fallback removal: implementation checkpoint

The target is to replace every approximate synthesis/effect substitute with the
corresponding TI2 processing. **That target is not complete.** The normal plugin
still runs approximate paths; this checkpoint must not be packaged or described
as a fallback-free engine.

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

The [native program bank-cache service](ti2-canonical-buffer-cache.md) now
replaces the supervisor's external P5CC42 dependency with the actual native
arbitration and two-bank save/load owner. Its uncut original comparison passes
128 scenarios and134,221,184 exact State/physical-memory checks in each of
optimized and UBSan builds. P5FBAB and ordinary canonical streaming remain
separate work; this does not remove Hard4 or Tape Delay approximations.

The [native complete-context quality/replay join](ti2-canonical-quality-replay.md)
now executes P545FE through P5385F, replacing its external segment callback.
Quality table dispatch, physical refresh/P patches, fresh work allocation and
work load/save/retirement use actual native owners. Optimized and UBSan each
pass4096 quality scenarios and512 replay/allocation scenarios, including48
retained extra-work visits through actual empty graphs. P5FBAB, new-work graph
rebuild/physical-source construction and ordinary streaming remain open.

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
shared-noise FM. Ordinary streaming activation remains incomplete.

This checkout preserves a maintained-source snapshot of the existing
`virion-ti2-completion-100` recovery candidate (base
`86c8168175c1c34a732f7e26135c4bc843c6597f`, with its existing uncommitted work).
The recovery code predates this checkpoint. Its source hashes are retained in
`private/no-fallbacks/candidate-source.json`. The source worktree, main and
installed plugins were not edited. The separately cached public main revision
`d155566` is not merged into this snapshot.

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
