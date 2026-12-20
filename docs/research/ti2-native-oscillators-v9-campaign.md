# TI2 oscillator mechanism campaign

Status: complete; 100 actual distinct agents, 100 terminal.

Independent experiments used controlled kernel/state interventions and captured arithmetic. These counts do not establish full-bank audio equivalence. Raw firmware, decoded tables, snapshots, audio and per-case state remain in separate private evidence.

## Experiment 201

Agent: `/root/oscillator_campaign_300/exp201`; status: completed.

Task: The coupled classic generator uses exactly two unconditional spectral lookups per emitted sample.

Outcome: supported_two_inner_states_per_output_with_lookup_branch_counts_inconclusive.

Result SHA256: `b4d81cd4e6e7b2c2009e394216066848106b86d3bc4e1d6f9ce7e7b314221fed`

Limits: ['Existing trace was manually stepped around nested DO; extra PC visits and unmatched4C0 visits show interrupt/re-entry or instrumentation confounds. Complete exact iteration accounting remains inconclusive.', 'Counts motivate rejecting an assumed unconditional lookup implementation, but do not definitively reject that implementation until trace-coverage confounds are removed; no sound equality or hardware equivalence shown.', 'No tracked code edits, audio calibration or fitted offset.']

## Experiment 202

Agent: `/root/oscillator_campaign_300/exp202`; status: completed.

Task: The P4BC lookup is signed-phase affine addressing plus adjacent linear interpolation, while complete coupled phase motion differs from an unconditionally wrapping oscillator.

Outcome: supported_captured_intermediate_arithmetic_and_rejected_unconditional_modulo_phase.

Result SHA256: `9fef37fc3a92a3e58a0e26479cf728228cb1b4040a6d1474f95279ef901f9a8c`

Limits: ['Snapshot-derived classic table used only for deterministic diagnostic checking; no native playback integrated.', 'Phase exceptions identify behavior, not responsible instructions; must recover remaining coupled state updates before production.', 'No proof for other pitches, pulse paths or spectral IDs; no full sound-equivalence claim.']

## Experiment 203

Agent: `/root/oscillator_campaign_300/exp203`; status: completed.

Task: Runtime P4A3 substitutes a decimation/history branch at P51A whose exact arithmetic differs materially from original static P4A3 MAC.

Outcome: supported_exact_offline_runtime_opcode_arithmetic_and_history_mapping.

Result SHA256: `6b47268500ca6523f82dc944f3e366670f51a933ba6bb0f84cfa0bfa2fee6a19`

Limits: ['Offline copied-opcode checker uses SR=0, linear addressing and bounded arithmetic with explicit saturation cases; allSR/addressing/overflow domains not exhausted.', 'Final step-p.bin is a multi-voice snapshot; actual entry-time dynamic opcode attribution per patch must still be independently captured.', 'Does not prove fullP430 output equivalence, audio equality or hardware parity.']

## Experiment 204

Agent: `/root/oscillator_campaign_300/exp204`; status: completed.

Task: The ordinary P489-P4A3 branch stores a phase sum and converts the adjacent X/Y residual pair into difference/sum tail inputs; these states must not be collapsed into a single phase accumulator.

Outcome: supported_exact_isolated_original_opcode_state_interventions.

Result SHA256: `b854fc9739204449c2456681b2542f22da3427ef6aec38e456c49350df54593e`

Limits: ['Only ordinary branch SR=0 with nonoverflowing positive phase tested; extension-sign and crossing branch are not established.', 'Synthetic copied-runtime opcode execution, not captured full P430 replay; supplied snapshot may reflect a different active source configuration.', 'Residual state interpretation follows independent causal arithmetic, not proof of complete waveform or downsample behavior.', 'No whole-audio, soundbank or hardware parity claim.']

## Experiment 205

Agent: `/root/oscillator_campaign_300/exp205`; status: completed.

Task: P4A4-P4A8 maintains a coupled residual recurrence and conditionally adds a second correction when its accumulated B has extension; independent arithmetic can exactly reproduce parallel moves and persisted history.

Outcome: supported_exact_isolated_runtime_opcode_interventions.

Result SHA256: `bc55929294aed633f071a4800ec5bdb78702efe73acf29c90ccd7c4c5aa20251`

Limits: ['Original-runtime-opcode microkernel execution with synthetic causal inputs, not new live capture or full P430 render.', 'Initial B is an exact signed word without lower fraction/extension; general accumulator-to-word limiting and nonzero SR scaling are outside this proof.', 'Physical meanings of input residual/control words depend on caller branches not recovered here.', 'No full audio, firmware or soundbank equivalence claim.']

## Experiment 206

Agent: `/root/oscillator_campaign_300/exp206`; status: completed.

Task: P470-P476 uses incoming extension state for renderer bypass and extended phase sum for first-oscillator crossing, independently of A replacement.

Outcome: supported.

Result SHA256: `fe9fa2caf725bc1701045ecdae4cce29ae57a19c01d4c4e42d0a7bbe328193f3`

Limits: ['Synthetic copied-runtime original-opcode execution; not a whole P430 replay, live firmware intervention, JIT run or audio equality result.', 'P470 old-B saturation was not boundary-swept; tested B is in range. Phase sums use integral A1 units with A0=0 and SR scaling bits zero.', 'CCR sweeps deliberately permit synthetic initial E that disagrees with A; this establishes flag causality but does not prove every combination is naturally reached.', 'No complete oscillator normalization, crossing correction, or original hardware parity claim.']

## Experiment 207

Agent: `/root/oscillator_campaign_300/exp207`; status: completed.

Task: P477-P482 computes crossing residual as g-z+2*h*(u-b), with saturation only on the latched input accumulator and stored negated Y state.

Outcome: supported.

Result SHA256: `81be0051d1de065bcd7ad52191ccb1baaf71a281bc463212eed968fa8822203d`

Limits: ['Isolated copied runtime original-opcode interpreter execution, not live P430 replay, JIT audio, hardware or whole-audio equality.', 'Only SR=0, linear addressing and N0=N5=6,N1=1 tested; modulo modes and other scaling/saturation SR modes are untested.', 'Interior randomized signed states and specified endpoint cases tested; arbitrary full-accumulator wraparound not established.', 'Meaning as crossing impulse/residual follows block location and causal equation; this does not establish the upstream crossing condition or complete waveform.']

## Experiment 208

Agent: `/root/oscillator_campaign_300/exp208`; status: completed.

Task: P483-P488 ordinary first oscillator branch uses rounded A sign/zero to select and sign B, then accumulates original parallel-move operands.

Outcome: supported.

Result SHA256: `2d3aa04311ffbb07c5cf4690745a4b4987c9e07ed129ca00e9de75156bcdff7b`

Limits: ['Copied-runtime opcode execution under synthetic states; no full P430 replay, hardware test or live JIT audio comparison.', 'Only SR scaling modes S0=S1=0; RM and incoming CCR varied. No 56-bit MAC overflow or most-negative-56-bit negate case tested.', 'Crossing P477-P482 branch is outside this experiment; this validates its ordinary alternate branch only.']

## Experiment 209

Agent: `/root/oscillator_campaign_300/exp209`; status: completed.

Task: P489-P492 second oscillator phase add and signed-boundary branch select, including conditional flag provenance

Outcome: supported.

Result SHA256: `c8593107a71ac0ecb8abce2109b8016099f4368ef6b89af5f6d0b7412808bf21`

Limits: ['Original captured runtime opcodes executed offline in interpreter; no live DSP, JIT audio or whole-waveform equality claimed.', 'Scaling/saturation control bits kept zero; both initial low-byte CCR settings tested. No claim about nonzero SR scaling modes.', 'P492 target established by actual PC transition; crossing interpolation and memory store after target are delegated to exp210.', 'Uses synthetic initial registers and memory with copied original program; original firmware and snapshots unmodified.']

## Experiment 210

Agent: `/root/oscillator_campaign_300/exp210`; status: completed.

Task: Captured-runtime P492-P49F computes a clipped interpolation coefficient, rounds a branch selector, and stores that coefficient as residue.

Outcome: mixed.

Result SHA256: `4421af0dbf0ca5e40b5a908c456ecc6bc40a79f02efbad4f2adf70189a73ca94`

Limits: ['Copied opcode-image interpreter execution; not live classic replay, JIT audio, hardware or whole-audio equality.', 'Program capture time/path provenance is uncertain; coordinator explicitly warned of possible unrelated R0=$B59 path.', 'Only SR=0 and linear addressing with N1=1,N5=6 tested. Directed cases cover zero/positive/negative branch selection and saturation but no specially constructed rounding ties.', 'No assertion about arbitrary full-width accumulator wraparound or all possible input states.']

## Experiment 211

Agent: `/root/oscillator_campaign_300/exp211`; status: completed.

Task: Crossing spectral branch changes state writes and residual recurrence beyond the shared interpolation.

Outcome: supported.

Result SHA256: `1109801c5e63af662eb0beaad72dcc9590cb4b625ea746f679c41d89f9450085`

Limits: ['Synthetic positive nonoverflowing arithmetic inputs; tested no saturation or negative table coordinates.', 'Branch selector E was directly intervened; preceding phase arithmetic generating E was outside this experiment.', 'Initial final step-p program could belong to unrelated B59 voice; exact analyzed opcode range was independently matched to capture-time classic programs. No claim of matching all program memory.', 'No full P430 state replay, live synthesis, JIT or audio equality claim.', 'Internal accumulator equations use interpreter 64-bit representation with 8 extra low bits; memory/register words are 24-bit.']

## Experiment 212

Agent: `/root/oscillator_campaign_300/exp212`; status: completed.

Task: Complete explicit named-math native spectral-only coupled loop can reproduce captured classic64-output blocks and persistent oscillator/history state without any opcode VM.

Outcome: supported_exact_all28_captured_blocks.

Result SHA256: `3091b8038ac824169d4e360f076cd7df9d997624b50803ebe4b22339b5cf83d3`

Limits: ['This proves arithmetic against captured original-interpreter oscillator outputs/states; no live JIT audio, hardware, or complete synth/audio equality claim.', 'Supported configuration is captured classic spectral-only coupled loop, inner2 outer64, SR scaling0 and convergent rounding, linear state addressing, fixed output circular64. Other active renderer variants are outside this prototype.', 'No new dynamic-control intervention validates the newly added source2 helper; independent control-change validation remains assigned elsewhere.', 'Semantic initial registers and pending source2 helper flag are supplied as text fixtures derived by the separate oracle; production must initialize these from actual native frontend state.', 'Peripheral timing/interrupt scratch, stack, complete final CPU registers, and program selfpatch bytes are outside persisted state comparisons.', 'Prototype allocates full captured memory vectors for lookup access; production must compact verified tables and state.']

## Experiment 213

Agent: `/root/oscillator_campaign_300/exp213`; status: completed.

Task: Recover active classic pitch and six-word oscillator state initialization from copied P430 setup and active P46A snapshots

Outcome: mixed.

Result SHA256: `2d6111a4e94e18aeca257d53d4805fd88c766ef918c2d9de2b983bbff9407d17`

Limits: ['MIDI→Y46A45/46 producer remains unresolved; no conversion from note number or inferred frequency introduced.', 'Cold seed origins and raw163-derived initialization not recovered; copying cold seeds is not a native initialization solution.', 'No heldout note/wave proof; independent frontend arithmetic verified on baseline and controlled pitch changes only.', 'Variable modulation interpolation formula only exercised at block position0; target/previous happen equal in captured initialization.', 'P430 snapshot block2 uses different voice and is deliberately excluded.', 'No full source/audio parity claimed.']

## Experiment 214

Agent: `/root/oscillator_campaign_300/exp214`; status: completed.

Task: Compact explicit named-math classic P430 beginBlock produces captured setup state from working pitch/gain controls and persistent voice seeds.

Outcome: mixed.

Result SHA256: `3470ed2b29d4cb0d5578314185ece863329977dcf7efcc780f76d8795a146b0d`

Limits: ['No MIDI-to-working-pitch producer inferred.', 'No full reset from phase alone: residual/integrator/descriptor seeds precede P430; caller must provide valid persistent initial state.', 'Warm coefficient changes via external event helpers not modeled.', 'Scope source1 spectral/classic setup with source2 coupled path as captured.', 'lookupPitch checked positive captured exponent range only; throws outside table bounds.', 'No new audio/end-to-end renderer claim.', 'Compact voice range65..75 plus workB1C..B27; primeBlock additionally requires explicit priorWorkY(B1B).']

## Experiment 215

Agent: `/root/oscillator_campaign_300/exp215`; status: completed.

Task: Recover actual MIDI-note to Y46A45/46 working-pitch producer including note-dependent one-word rounding, without fitted note69 offset

Outcome: supported.

Result SHA256: `04f07f9826a2d98b60e3d62432f16c1e36b2ca6af2742b8d1731d839ae60a5a8`

Limits: ['Arbitrary glide trajectories, nonzero modulation matrices, source detune, alternate sample-rate selection, nonzero microtuning and transpose were not proven end-to-end.', '44 interventions cover11note values times4rate-tuning word values with fixed captured patch. Seven full working-pitch replays use derived native target/lookup as causal inputs into actualP72F state.', 'Live full device captures emit existing out-of-range memory-read diagnostics during initialization; bounded diagnostic logs preserve counts. New offline relevant-opcode replays complete normally and agree with live selected pitch outputs.', 'No whole audio/native renderer equality is claimed.']

## Experiment 216

Agent: `/root/oscillator_campaign_300/exp216`; status: completed.

Task: Deferred source2 helper in production named native loop preserves original-opcode causal behavior under pitch/gain, threshold, block-position and nonconstant gain-ramp interventions.

Outcome: supported.

Result SHA256: `caf0599d43843f7653285f83876e3d25aa21b300d9379086aa8aed4de1e1135d`

Limits: ['Offline original-opcode execution versus native integer loop; no live/JIT/hardware/audio equivalence claim.', 'Bounded to active spectral-only standard branch, original block1 register/state fixture, 2x64 loops, one deferred source2 refresh and tested literal controls.', 'No validation of additional refresh after retained pending flag, source2 audible contribution, arbitrary pitch table coordinates, different mode counts, alternate external/saw paths, or frontend producer.', 'R6 offsets rotate output-buffer placement; rotated output changes alone do not prove coefficient interpolation. Unequal ramp endpoint added to create a causal persisted-state difference at offset17.', 'Semantic entry text remains fixture-derived, and wrapper memory is full captured arrays rather than production compact memory adapter.']

## Experiment 217

Agent: `/root/oscillator_campaign_300/exp217`; status: completed.

Task: Recover actual pre430 classic phase and filter seed producer with live original instruction write provenance and causal reset interventions.

Outcome: mixed.

Result SHA256: `480ebcf964efe04a86b7fa5cbb02e4e5d688f453894427b566e3503bf42d59d4`

Limits: ['One actualTI2 interpreter saw fixture at note69 velocity100,48k. Counterfactual interventions are original opcode live interpreter; no JIT or full audio equality claimed.', 'Snapshot binary files and original firmware stay private. No tracked files changed.', 'No boot-time descriptor loader recovered. No claim constants are independently proven universal.', 'Nonzero phase reset branch is explicit. Zero control keeps previous integrator values; full native random phase/voice initialization policy not solved here.', 'note_seed.hpp only recovers note reset and modulation-target storage. Existing beginBlock pitch/source coefficient producer still required, with explicit known work descriptors/gain/wavetable views.']

## Experiment 218

Agent: `/root/oscillator_campaign_300/exp218`; status: completed.

Task: Y46A5D supplies the outer count, and Y46A5C supplies inner state updates per emitted output; native production is limited to captured 2x64 spectral mode.

Outcome: supported.

Result SHA256: `7583eb00b66ab0793f2c32e248d5c19ac7c831f5986c510c6cf171125824184d`

Limits: ['No audio, hardware or JIT equivalence claim. Original-opcode counterfactual oracle only.', 'Write counts established by every observed changed buffer word, exact unmodified suffix, final output pointer, and original DO structure; no independent memory-write hook instrumentation.', 'P430 upstream mode selection was not re-executed: count-memory mutations occur after P468 load. Mode switching may also alter opcode patches or setup before capture.', 'Native wrapper supports neither register Y0 interventions nor variable loop bounds. Short-count original-only results do not validate native variable modes.', 'Native fixed inner2 versus original inner1 is deliberately outside supported production scope. Seven targeted counterfactuals were run because first three count-memory interventions exposed the already-loaded-register confound.']

## Experiment 219

Agent: `/root/oscillator_campaign_300/exp219`; status: completed.

Task: P4F7D2 special downsample path selected by count2 and exact filter state

Outcome: supported.

Result SHA256: `1825c722618653ffc5701a86912b7feb3e090a6348c0a65839161ad9ded9de10`

Limits: ['One captured block at count2, N6=2, M6=63, frames64; six counterfactual cases. No claim for odd counts, other modulo layouts, coefficient overflow, saturation boundaries, interrupts or JIT/hardware audio.', 'Captured full-exit comparison has14 unrelated X/Y scratch/stack/time-counter differences, listed exactly; C00 output and voice epilogue state are exact.', 'Stops at captured P4F7FE before RTS, not after call return. No downstream FM consumer or audible routing was executed.', 'Task record has no actual_agent_id field; canonical executing agent path recorded.', 'X48167 is read-only during this continuation; its producer and global lifetime are unknown. Header takes it as an explicit profile/runtime parameter. Header documents tested nonoverflow coefficient bounds.']

## Experiment 220

Agent: `/root/oscillator_campaign_300/exp220`; status: completed.

Task: Y46A52=0 selects an alternate classic source, with count-dependent fallback and first-source state ownership.

Outcome: supported.

Result SHA256: `b3d9ae4d6c956d347309d8089d6e78b252a2d32859eb2b8191abaf0e20f37ad1`

Limits: ['Original-opcode interpreter counterfactuals only; no hardware, JIT, audible-output, or native alternate parity claim.', 'Only captured block0, spectral source selector0x559, inner2/64, specified phase and gate mutations tested; nonspectral P4F816 and external coupled generator modes not recovered.', 'Shared runner assumes baseline terminal PC0x4F7FE. Its alternate64 attempt continued past real source return and hit200000 steps; preserved failure is runner termination artifact, not alternate firmware hang. Private runner changes termination to original capture rule: first RTS at entry stack depth. Baseline333-step64-output/120-persistent-state equality validates this instrumentation.', 'PC visitation counts measure outer execInterpreter calls: original DO executes its body internally, so counts do not represent per-inner-instruction frequencies.', 'No production code edited and no alternate renderer equations implemented.']

## Experiment 221

Agent: `/root/oscillator_campaign_300/exp221`; status: completed.

Task: Y46A4F is the cold setup refresh flag, tested across zero/nonzero transitions with pitch and held increment controls; compact beginBlock must preserve the same setup decision boundary.

Outcome: mixed.

Result SHA256: `a13706ff54cf12cc4e5c336fa7b61fe791d6c9bba9384ebfffbe962b4ddf8b92`

Limits: ['Original-opcode interpreter counterfactual oracle, not live/JIT or hardware audio.', 'Single block0 cold state only; flagclear creates an adversarial transition, not an independently captured valid warm state.', 'Compact final state discrepancies with flagclear remain unresolved; output equality does not establish source2 state equality.', 'Native wrapper uses production compact state and setup/render helpers; snapshot arrays only load verification inputs and table views, never production opcode execution.', 'No FFT or long recovery; no tracked files modified.']

## Experiment 222

Agent: `/root/oscillator_campaign_300/exp222`; status: completed.

Task: Recover actual FM amount setter law without assumed quadratic

Outcome: supported.

Result SHA256: `1394cc6385947c1978545c2e3695dee2fb5a7670241e2b49ad523f7b6e6ec75e`

Limits: ['Raw injection begins at identified original setter, not a new live CC27 host event; parameter identity is corroborated by TI parameter metadata.', 'Only captured no-modulation mode6A0 path validated. Alternative handlers6BC/6BF scale amount differently and require separate profiles.', 'No claim about full audio equality, arbitrary modulation, out-of-range raw inputs or alternate sample rates.']

## Experiment 223

Agent: `/root/oscillator_campaign_300/exp223`; status: completed.

Task: Y46A55/Y46A56 are a clipped affine law of full source-specific pitch accumulator, before truncation into working pitch; existing source gain helper composes exactly

Outcome: supported.

Result SHA256: `6b566f843680388594cbf0c3b015d1bb13a13534adb1ee6fee0425224712ad9d`

Limits: ['Private helper models only attenuation and isolated source1 additive patch controls. Shared pitch/modulation frontend is not fully reimplemented here. Source2 symmetric patch-control arithmetic located in original runtime disassembly but not separately intervened.', 'Heldout105/120 use exact full accumulators from exp215 original frontend traces injected at P8F5, not new live-device captures. Source1 gain continued toP7F3 on captured patch; arbitrary shape/amplitude behavior remains existing helper validation scope.', 'No claim about whole native audio, downstream route, hardware/JIT equality, high-attenuation postfilter coefficient overflow semantics or full source selector frontend.', 'DspRegs A/B raw var storage has8 low padding bits; analysis and helper use semantic56 units. No firmware payload or full memory snapshots embedded in result.']

## Experiment 224

Agent: `/root/oscillator_campaign_300/exp224`; status: completed.

Task: A compact streaming native voice can reproduce the verified coupled spectral path directly from raw note/phase/width/FM controls and explicit profile/eligibility inputs without captured-state injection

Outcome: supported.

Result SHA256: `141df9ced3cebef56bf6d91d732c65bf9b0122bb382d56202779c78d9d6ad119`

Limits: renderer eligibility, pendingSecond, initialize/resetFlag input, driftAmount's complete patch mapping, and refreshThreshold. priorWorkY=-0x800000 and descriptor literals have observed/causal scope, not recovered boot-producer proofs. The resource profile is captured at48k and does not claim immutable globals. Glide, arbitrary source tune/keytrack, modulation matrices, microtuning, transpose, host sample rates besides48k, phase0, other classic shapes, single renderer and audible source2 implementation are unsupported. Stable tested controls use source2 classic gain0 and shape0 quarter-level spectral gain.

## Experiment 225

Agent: `/root/oscillator_campaign_300/exp225`; status: completed.

Task: A separate compact semantic single-source spectral kernel reproduces P4F84D..P4F889 without coupled rendering, history FIR or output compensation.

Outcome: supported.

Result SHA256: `29ab16ab75bd83e6414cf0ec1a79f859181dfc97ed400bf42dd24cf17d19d956`

Limits: ['Evidence is original-opcode interpreter counterfactual versus standalone native kernel, not hardware/JIT/audible parity.', 'Only classic shape0 spectral selector0x559,64 output words supported. Gate0, nonspectral shapes, alternate sample counts and full upstream PW/phase/table-coordinate producers remain outside this kernel contract.', 'Held-block1 is independent fullP430 captured state. Held-note36-prepared explicitly redirects original PC from prepared coupled P46A entry to P4F84D, retaining prepared seed/coefficient state; it is a counterfactual kernel heldout, not a captured natural alternate block.', 'Header accepts explicit semantic refreshFirst instead of opcode state; caller must supply one-time pitch refresh eligibility.', 'Kernel input is after source coefficient setup and before alternate work priming. Existing coupled beginBlock writes extra workX5/workY2 and must be factored or those writes excluded.', 'Earlier debugging artifacts include unsupported nonspectral/gated cases and DO-unrolled first-step diagnostic; only eight validation.json rows constitute final parity evidence.', 'No tracked files edited.']

## Experiment 226

Agent: `/root/oscillator_campaign_300/exp226`; status: completed.

Task: Recover actual upstream runtime control producers for coupled2x64 and single64x1 eligibility, without forcing renderer counts.

Outcome: supported.

Result SHA256: `904a93eb31ff2044269b7ff3f12a947eb0f4796bf1fa4179424f9c678a6d8f1c`

Limits: ['Original-opcode offline setter execution only; eight cases, no FFT, JIT, hardware, end-to-end native audio, or fresh live patch capture.', 'Runtime raw controls are not SysEx bytes. Names balance/globalCoupled/voiceOffset are descriptive; UI labels and raw byte correspondence remain unproved.', 'Scratch pointers isolate setter semantics and do not prove real patch structure provenance. Snapshot includes dynamically substituted opcodes.', 'Count initialization is explicitly included in each case; no inferred general count behavior outside actual tested setters. Existing count mode matters when P60A global flag is zero.', 'The private semantic guard combines new producer evidence with exp220 downstream gate/dispatch evidence; it is not a standalone full renderer correctness proof.', 'Early build attempt terminated at1s and was rebuilt successfully. Initial diagnostic test A register shift24 was corrected to ABI A1 shift32; final logs and hashes correspond to corrected eight cases. Uncorrected exploratory files overwritten.']

## Experiment 227

Agent: `/root/oscillator_campaign_300/exp227`; status: completed.

Task: Prove original count2 FIR coefficient overflow semantics when both attenuation words below 0x400000, including note120 0x28f070

Outcome: supported.

Result SHA256: `765d4d93c6dd7bbc3cb3bb876cd4b98905a0e8c8cf03b41d9f8e1a81fa5b58b3`

Limits: ['Offline original-opcode continuation, not hardware or JIT audio. Stops before RTS at P4F7FE.', 'Fixed count2, frames64, N6=2,M6=63 and captured base coefficient0x400000. No claim for arbitrary negative attenuation or arbitrary coefficient globals.', 'note120 denotes the supplied recovered attenuation value0x28f070; this experiment intervenes epilogue state and does not rerun MIDI note production or the oscillator core.', 'Engineered near-note probe modifies first8 raw samples and previousRaw solely to expose saturation and fractional truncation boundaries.']

## Experiment 228

Agent: `/root/oscillator_campaign_300/exp228`; status: completed.

Task: Production full56 wrap and explicit raw signed B1 extraction agree with captured clean P496..P49A at adversarial second crossing boundaries.

Outcome: supported.

Result SHA256: `ea33bc41002b0befbfc5752209937b56b8281fa8e62bed8540b720663063d916`

Limits: ['Microsequence entry states deliberately adversarial; no claim these full56 extremes are reachable from physical patch inputs.', 'Tests original copied runtime opcodes in offline interpreter, not live JIT/hardware audio.', 'Directly validates production arithmetic helpers and correspondence to secondPhase snippet, not an independent full secondPhase or full block invocation.', 'SR=0 and linear addressing only.']

## Experiment 229

Agent: `/root/oscillator_campaign_300/exp229`; status: completed.

Task: Recover raw keyfollow21/31 original setters and source-specific frontend; test corrective(raw-96)*0x4000 and zero total follow

Outcome: supported.

Result SHA256: `7af6d817af33c388208c08f7eaf1ee9041be7d3b4d9de1c187225bbe5667fec5`

Limits: ['Offline original opcode execution using copied captured state; no live MIDI setter dispatch capture or whole-audio equivalence claim.', '24 targeted cases: raws0/64/80/96/126/127, source1/2, notes36/96; full128 raw sweep not performed.', 'Zero-follow test disables captured glide Y76 and vibrato X4815B, feeds targets from independently executed original common-note producer; unrelated modulation and transpose not expanded.', 'Integer input to private helper is assumed valid raw0..127.']

## Experiment 230

Agent: `/root/oscillator_campaign_300/exp230`; status: completed.

Task: Recover original source tuning20/25 setters and exact pitch contributions before attenuation

Outcome: supported.

Result SHA256: `77cb090a0672c45c970d533e3324c0fcbac8b7f564540ad0f3ebbc8da3bf3e31`

Limits: ['Offline original-opcode interpreter in copied runtime snapshot; no live setter dispatch or whole-audio equivalence claim.', 'Eight focused raw/source cases at captured MIDI note60; no full128-value sweep.', 'Integer raw input0..127 only. Fractional A1 interpolation visible in disassembly is outside helper contract.', 'Source identity based on metadata plus paired storage/frontend addresses; direct live MIDI dispatch not captured.']

## Experiment 231

Agent: `/root/oscillator_campaign_300/exp231`; status: completed.

Task: Recover raw parameter producer for X[r1+0x20]==0x50201, required to exclude forced-single voice modes from coupled renderer eligibility.

Outcome: supported.

Result SHA256: `ef15dcd522100e91624e21bd83a6206d8e11e11e81f6751c2a611b9a41789fc4`

Limits: ['Offline original-opcode execution only; no hardware, live UI edit, JIT audio, or end-to-end SysEx import run.', 'Metadata page association is disassembly provenance plus actual index53 callback execution; tests enter at P519BA rather than the entire MIDI parser.', 'Two dispatcher runs intentionally set X4810F=1 to follow direct dispatch and use scratch voice/work pointers. This proves callback mapping, not all active-voice smoothing paths.', 'Stops at P4FF70 before cleanup routines. Six setter runs and two metadata-dispatch controls; no broader sweeps.', 'This experiment does not recover the separate raw globalCoupled control mapping, selector silence gates, or pendingSecond producer. Automatic full coupled import remains dependent on those separate proofs.']

## Experiment 232

Agent: `/root/oscillator_campaign_300/exp232`; status: completed.

Task: Recover actual raw/global producer behind P56274 A1 and X4816D, to assess automatic renderer eligibility.

Outcome: mixed.

Result SHA256: `b9f97e39a12bdcb4755983091792391086a77502805a38a5174c387d21b910c4`

Limits: ['Offline copied original-opcode interpreter execution; no hardware/JIT/end-to-end audio equality asserted.', 'One captured profile. Six interventions force old scalar and ascending table cursors; one additional intervention retains captured pointers. Descending, zero/negative and full hysteresis/cursor behavior not verified.', 'Entry is actual caller P5465F, but earlier scheduler routines not executed in these interventions; upstream buffer/scheduler interpretation is static bounded provenance.', 'Probe retains exp226 scratch R1=0x2000/R4=0x3000 to isolate setter subcalls. Real voice-list effects and correct UI field remain unproven.', 'No direct UI metadata/sample-rate identity established. Distortion Quality in plugin metadata is unrelated evidence and was not used.', 'Private helper provides tested positive ascending dispatch formula only; it is not production automatic eligibility.']

## Experiment 233

Agent: `/root/oscillator_campaign_300/exp233`; status: completed.

Task: Hard-sync reset selection and fractional reset timing

Outcome: mixed.

Result SHA256: `4e763209ce4b3124243125859da28fe2586acc5775f9840ea9428b8565b77c1e`

Limits: ['Six targeted checks plus baseline, offline interpreter/native only.', 'Snapshot entry is postsetup and holds primed accumulator/register state; memory-only phase mutations do not replace primed registers.', 'Second-source gain in captured profile limits audible sensitivity. No raw SysEx sync mapping or general eligibility proven.', 'Setter trace proves branch execution; reused setter reporter omits relevant patched program addresses, so specific final patch words are static-only provenance.', 'True phase/integrator labels refer to upstream initializer roles; active coupled loop reuses/mutates these slots.', 'Production wrapper is the existing frozen exp216 binary; production header bytes hashed at analysis time, no recompile or new whole-header equivalence claimed.']

## Experiment 234

Agent: `/root/oscillator_campaign_300/exp234`; status: completed.

Task: Recover bounded adaptive hysteresis and scheduler inputs behind X548D4

Outcome: mixed.

Result SHA256: `022c254c676f00ffc50a390ed994b6955ac4db81733a31b962d22c3d2468aadc`

Limits: ['Entry snapshots are oscillator-time state, not real updater/scheduler call-entry snapshots. R7 therefore demonstrates address arithmetic, not an authentic scheduler input lifetime. Entry R7=0x4A8CC and Y55247=0x4A000 are copied runtime values.', 'X55248 was populated by a separate earlier scheduler call; X545FC, D0, D8, DB and X5524A producer lifetimes/units remain unresolved. No timer-cycle, percent-load, wall-time, UI or fixed-sample-rate interpretation is established.', 'Stopped at P549A6 before downstream housekeeping. The high-branch P544EE service/retry loop was not taken in the boundary case. Full lifecycle/reset, all negative/overflow arithmetic, candidate>=0x300000 force path, metadata cursor hysteresis, and repeated-block scheduling remain unverified.', 'Probe retains prior helper scratch R1=0x2000 and R4=0x3000 for metadata subcalls; real voice-list side effects not validated. Runtime interpreter oracle is private research only.']

## Experiment 235

Agent: `/root/oscillator_campaign_300/exp235`; status: completed.

Task: Held-state quality transitions require preserving phase/history and ordinary commits across complete original coupled/single global setter changes.

Outcome: supported.

Result SHA256: `2c5ba143928e8ae359dd9abadf5adef29130ac933ae7906a7491544c31366f36`

Limits: ['One held-note/wave fixture, four vectors per case; copied-state offline original opcode execution. No live/JIT/hardware audio, FFT, or broad capture.', 'Source selector is a semantic per-voice intervention alongside genuine complete global setters. This does not prove any UI/global-control-to-patch mapping or cross-voice timing.', 'Compact kernels are seeded from original pre-prime state per vector. Exact kernel samples and34 voice words are proved; autonomous native setup/switch streaming and24 scratch-work words were not independently compared in this experiment.', 'Original full calls include coupled219 processing; single does not use that coupled-only formula. Raw kernel equality is not full sound/audio equality.', 'Resetting phase/history changes legitimate state; no aesthetic preference or optimal click suppression inferred. Continuous waveform equality across different algorithms is neither expected nor proved.', 'Initial probe omitted coupled work primes and missed single terminal capture; corrected before final six-case run. Probe JSON is exploratory only and excluded from quantitative evidence; final case0..5 and validation are authoritative.']

## Experiment 236

Agent: `/root/oscillator_campaign_300/exp236`; status: completed.

Task: Held classic spectral waveform identity changes refresh descriptors at the production 64-sample latch and preserve phase/history rather than resetting the voice.

Outcome: supported.

Result SHA256: `54f8845354e982e17005ccdd17dcb699885c45e588d1c9e83ba50564c03aeeef`

Limits: ['Counterfactual block cases share one actual warm captured entry; return0 restores its descriptor on that same state, rather than claiming an original continuously rendered0→7→31→63→0 audio capture.', 'Original setter runs sequential0→7→31→63→0 in isolated offline interpreter, with R1 relocated to0x100 and ordinary modulus; firmware control scheduler timing is not measured.', 'Production latch cases are independent warm0→selected-wave transitions. Boundary comparison uses the production explicit begin() path; cross-implementation exactness is established separately for compact render descriptor interventions.', 'No hardware or live JIT audio claim; no full FFT sweep; no tracked files changed.']

## Experiment 237

Agent: `/root/oscillator_campaign_300/exp237`; status: completed.

Task: Recover actual uncached classic phase-zero writer source/update/draw ordering from provided state, and compare OscillatorRandom::advance without fitting seeds.

Outcome: supported.

Result SHA256: `412947426beae36471603e0ba294a886970edc845a07bef63a4d54a340179065`

Limits: ['Offline original runtime opcode execution using copied snapshot memory/register ABI; no live/JIT/audio equivalence claim.', 'Uncached branch entry was controlled directly, so this does not establish all caller/cache lifetimes or all note-mode eligibility. Cache hit is tested separately.', 'Bootstrap contents and timing-dependent noise-buffer refresh remain unknown. No captured or fitted seeds supplied by the helper.', 'Existing HyperSaw recurrence at P177C is a different producer; this experiment does not reject that implementation for its own path.']

## Experiment 238

Agent: `/root/oscillator_campaign_300/exp238`; status: completed.

Task: Default raw pan64 or master fixed coefficients explain shared remaining ~0.0502dB advanced level discrepancy

Outcome: mixed.

Result SHA256: `71494a2235d2192fc2de6cc53c3d39e8467da93d9ef1f03652398a2c56cc6f3b`

Limits: ['Does not isolate raw advanced output through complete filter/envelope/master chain in one live captured block.', 'Pan consumer held modulation inputs zero and tested positive halfscale amplitude only. Master upstream volume lookup was deliberately bypassed; tail selection/coefficient evidence only.', 'Equal neutral pan symmetry rejects raw64 offset hypothesis, but calibration-relative gain depends on full source and filtering stages.', 'Shared production engine may change concurrently; hash below records inspected bytes. No native pan implementation or full audio parity established.']

## Experiment 239

Agent: `/root/oscillator_campaign_300/exp239`; status: completed.

Task: Production engine consumes the newly returned classic source word as FM input exactly once per active lane/sample, across callbacks and audible source mute.

Outcome: supported.

Result SHA256: `3385def92ec35dc6e6d4d14e60fd6b6cedd3412f562c2881ab2cb6cf77a15c7d`

Limits: ['Native engine schedule only; no original-firmware FM read observer was available, so original timing remains inconclusive.', 'Controlled synthetic six-word decoded carrier wave, real private classic tables, note69 wave0 phase1 width32 fixed48k profile; no external firmware snapshot or previously proven198576-word buffer evidence counted as new.', 'Observer copy adds recordings and public visibility only; does not validate realtime performance. Scalar oracle reuses production arithmetic and validates scheduling/dataflow rather than independent arithmetic recovery.', 'Source block computes a full64-word vector ahead of scalar consumption; no extra advance means exact expected vector state and cursor, not one arithmetic kernel iteration per returned sample.', 'Source mute is zero audible mix weight, not a separate oscillator volume parameter. Native current code has no independent source1-volume field.']

## Experiment 240

Agent: `/root/oscillator_campaign_300/exp240`; status: completed.

Task: Midvector pitch/FM/PW controls latch at next native64-vector and agree with original timestamped frontend behavior.

Outcome: inconclusive.

Result SHA256: `1ee8396b3563d8765ac42332a6341b60556c6595a52130a6051f09e5ecd99fb7`

Limits: ['Original opcode entry controls are not timestamped host events and do not prove the frontend accepts events at offsets1/17/63.', 'No new original host/interpreter/JIT audio trace or frontend interpolation reconstruction.', 'Only wave0,note69 baseline,coupled spectral,known48k profile,source2 output muted; sound insensitivity does not imply control ignored.', 'Exploratory R6-offset replay artifacts pitch1/pitch63/fm17/fm63/width11/width117 are excluded from timing and causal-output comparisons: R6 relocates output destination and is not a host timestamp. Final comparison.json uses only entry_* fixed-R6 cases.', 'Selected120 persistent words exclude scratch/control globals; no whole-state/audio equality claim.']

## Experiment 241

Agent: `/root/oscillator_campaign_300/exp241`; status: completed.

Task: Recover direct exact native advanced working pitch and phase increment from raw25 tuning through active graph arithmetic, preserving integer order

Outcome: supported.

Result SHA256: `afb0bfb3d81c19d2e7315779ac265062df87f9f1af8f0bbcf5c591eea0cd1def`

Limits: ['Native common-pitch calculation in probe is bounded to this captured note69/default modulation state (X76 target plus captured MIDI lookup contribution); helper exposes common accumulator explicitly rather than claiming the complete frontend is recovered.', 'Keyfollow80 and tuning16/112 are original-opcode counterfactuals; only63/65/71 are additionally checked against live original parameter-dispatched patches.', 'Live capture uses research interpreter and copied snapshots; no claim of JIT whole-audio equality or recovered oscillator renderer.', 'Device diagnostic stream includes unrelated out-of-range reads; retained bounded node events and32KiB tail. Exact node returns were bounded25steps and direct heldout words independently cross-checked.', 'No new logarithm or fitted offset. The16scale,0x362D0 subtraction,masterTune andX1E70 operands are literal original active runtime instructions/state.', 'V8schema/resource and all tracked files unchanged; source1 nonneutral routing remains outside this7case bounded proof.']

## Experiment 242

Agent: `/root/oscillator_campaign_300/exp242`; status: completed.

Task: Source1 tune20/key21 retains source1 full fractional accumulator; source2 tune25/key31 starts from separately stored common word, before exact clamp/attenuation composition.

Outcome: supported.

Result SHA256: `674570e19fba7bfec4cc19abb6c08ee8aba625e9b92ad202dc2550723e1e4a75`

Limits: ['Counterfactual original interpreter evidence; no whole audio equality or live/JIT claim.', 'Shared frontend producer intentionally bypassed at source split. This isolates composition; it does not independently validate exp241 shared producer.', 'Source2 separate modulation is explicitly represented by helper but only zero contribution tested. Source1Input may include arbitrary separate modulation, not independently decomposed here.', 'Advanced-working arithmetic reused exp241; its X1E70 provenance remains unresolved.', 'Raw tuning/key validity0..127; no claim beyond signed24/56 arithmetic and tested values.']

## Experiment 243

Agent: `/root/oscillator_campaign_300/exp243`; status: completed.

Task: Recover local noise-buffer evolution and copy refresh feeding classic phase draws, independent of scheduler/lifetime.

Outcome: supported.

Result SHA256: `6222856cd237e87a1ed93b953606d09a2e7dcf404f3d91887bcdea901683b282`

Limits: ['Offline original runtime opcode execution on copied memory/register ABI, not live interpreter/JIT audio equivalence.', 'Direct local entries and explicit linear M registers isolate arithmetic; modulo addressing, zero loop count semantics, all buffer alias layouts, alternate SR scaling/rounding modes, and saturation edges are not independently validated.', 'Copy arithmetic cases use zero and positive half-scale gains with signed source values. Saturation formula follows accumulator store semantics but no tested sum saturates.', 'Caller gate probes stop before filter/evolution body where applicable; no whole caller, boot, scheduler, cross-DSP transfer, cache lifetime, or refresh timing claim.', 'No captured seeds selected or fitted. Baseline uses original provided memory; counterfactuals use literal diagnostic values. Exact engine startup source contents remain unresolved.']

## Experiment 244

Agent: `/root/oscillator_campaign_300/exp244`; status: completed.

Task: Y46A4E signed fractional drift injection and floor rounding causally affect source2 and advanced working pitch when consumed

Outcome: supported.

Result SHA256: `3e3d2a819a938a16b565a4a62c080a1df959531016462d065caa1342cf880f88`

Limits: ['Original copied runtime opcode interpreter counterfactuals on one captured frontend entry; no live JIT/hardware audio claim.', 'Six targeted interventions plus one own clean baseline; no random boundary reseed or alternate P52162 branch exercised. RNG input was neither fitted nor mutated.', 'Gate is itself another pitch input, so cross-case output deltas are accompanied by exact per-instruction isolated MAC checks; gate-high differs by one word LSB from active threshold.', 'Working state tested through P5674B..P56759 independently after frontend; no phase allocation or downstream oscillator synthesis claim.', 'No production header modified or native drift recurrence implementation integrated.']

## Experiment 245

Agent: `/root/oscillator_campaign_300/exp245`; status: completed.

Task: Identify actual Y[voice+2E] allocation producer feeding driftAmount atP4FB44 across note, velocity, allocation, phase and unison changes

Outcome: supported.

Result SHA256: `75d1cb15891c7c9c11669fc02da145e7a0c2fe0e530c399669dc68abb3217e5d`

Limits: ['No new complete-device cold/warm/poly MIDI delivery was run. The warm and unison cases are controlled allocation-state interventions with recorded live entry registers, not timed host MIDI sequences.', 'Initial standalone replay from pre-MIDI full-start did not reach note allocation because device peripherals were absent; it was abandoned. Successful experiments explicitly enterP533A3. Retained probe source documents this contract.', 'Phase-table initialization, initial cursor seed, lifetime across patch/reset, intervening users of that table, voice stealing, release/retrigger and arbitrary polyphonic scheduling remain unproved. Helper requires caller-supplied table/cursor; no captured seed or fitted values are embedded.', 'Parameter163 semantic name/encoding is corroborated through existing importer and fixture, while the actual firmware parameter-dispatch traversal was not replayed. The original allocation/phase-init routines unambiguously read the identicalX[r1+F] field.', 'Only unison2 paired allocation and one occupied-voice case were exercised. No arbitrary unison count or whole audio equality claim.']

## Experiment 246

Agent: `/root/oscillator_campaign_300/exp246`; status: completed.

Task: Recover phase0 table/cursor initializer and allocation/unison/reallocation consumption, separating loader state from warm snapshot

Outcome: supported.

Result SHA256: `394ec3cb529392b6a8b6db0149b629b046586adf0ff6ff7fd0db4bda7c0f612b`

Limits: ['No complete boot or scheduling execution. Loader initialized cursor48490 is proved, but whether P4F8B3 always precedes first note under every lifecycle is not established. Its55-consumption result explains captured7offset without establishing all preceding actions.', 'Patch change, program reload, all-notes-off, MIDI retrigger dispatcher, voice stealing and release handlers were not traced. Released-note case explicitly changes gate state to free markerFC0000 before bounded allocation; no universal reset policy claimed.', 'No table mutations were introduced. Literal scan cannot exclude indirect table/cursor writers. Loader table remains private, helper requires caller-supplied table; it embeds no firmware payload.', 'Native helper covers valid loader/allocation cursor domain48490..484A0 and tested counts1,3,4,8; no complete audio-equality claim.']

## Experiment 247

Agent: `/root/oscillator_campaign_300/exp247`; status: completed.

Task: Exact raw working-pitch routing and ordered HyperSaw warp/distribution/period inputs

Outcome: supported.

Result SHA256: `a369a92c5af9e052067674fdcc6ee737ab6207152c903b85c718ecfff500471e`

Limits: ['Three fresh patch cases plus three controlled runtime mutations at active node entry; no random HyperSaw PCM/audio equivalence claim.', 'Counterfactual control 0x13579B, spread 0x600000 and density 0x608100 are applied to copied in-memory runtime state; they are not authored UI-patch claims.', 'Captures bound the first32 relevant graph nodes per case at note69/48000; source1 analogous path is not independently captured here.', 'Uses production arithmetic kernels and frozen v6 lookup resource, not a complete native voice-adapter/PCM comparison.', 'No full firmware snapshots saved; hashes bind firmware input, lookup resource, live-capture source and output node traces.']

## Experiment 248

Agent: `/root/oscillator_campaign_300/exp248`; status: completed.

Task: Actual standard Device boot/setup accounts for cold-to-warm allocation cursor without fitted offset

Outcome: supported.

Result SHA256: `5f9cbbca8a2c097ecc1cbda18b0117ce39f808877c6a0ed934ce1607cd14800b`

Limits: ['Private original-opcode interpreter execution, not hardware or JIT audio proof.', 'Probe postnote256 has no cursor advance; focused result is constructor and setup allocation lifecycle.', 'Existing reference generates ~3.08million memory-read diagnostics; stream counted/discarded while exact instrumentation events preserved.', 'Both DSP threads log concurrently; event records verified complete independently by DSP pointer; no cross-thread ordering claimed.']

## Experiment 249

Agent: `/root/oscillator_campaign_300/exp249`; status: completed.

Task: Pitch bend signed control setter fixed-point multiplication and clipping before common pitch accumulation

Outcome: mixed.

Result SHA256: `0f7a6553cc4eeebf5d8c7536b65b5c135087fc73c6ea26598ab942ad3ec6f314`

Limits: ['Seven clean-snapshot original-opcode executions (own baseline plus six new control interventions), not live MIDI event or JIT audio validation. Each bounded setter completes21 instructions; consumer check executes two actual original instructions.', 'The signed24 setter control representation is established, but MIDI 14-bit raw bend decoding and dispatch into P4FBB7 were not recovered. Do not claim this accepts native float pitchRatio or already implements raw MIDI bend.', 'All cases force linear scale0 and inject distinct signed range coefficients up0x234567/down0x123456 to expose sign selection and fixed-point flooring. Range-setter equations and metadata are instruction provenance, not additional executed endpoint validation.', 'Default metadata scale1 takes nonlinear lookup and remains unvalidated here. Shared snapshot baseline originally has other frontend state; only this bounded writer and consumer mechanism are claimed.', 'Header is a private formula artifact; original execution compared against independently written Python integer equations, not a compiled native header validation. No tracked files changed.']

## Experiment 250

Agent: `/root/oscillator_campaign_300/exp250`; status: completed.

Task: Recover actual raw26 source2 fine detune independently from source1/common pitch and master fine

Outcome: supported.

Result SHA256: `cd84954f3cc36c440080669ad72efb69614afe7bec7f5556e07906cda592acd7`

Limits: ['Offline copied runtime opcode execution only; no full boot/JIT/audio claim.', 'The exact native helper requires original Y0 multiplier and captured Y1/drift operands. Producer of Y0 at P775..P778 / P5325F has not been recovered independently.', 'This experiment isolates raw26 with other source2 envelope modulation coefficients cleared, using the captured coarse63/key96 source2 state. Source1/default master parameter setters are not independently recovered here; their invariant words separate contributions only.', 'No clamp boundary crossed in5 raw26 cases. Original source2 clamp remains P8F5 after detune/coarse/keyfollow; unsupported overflow and out-of-range raw values not proven.', 'Public native v9 helper accepting full source2 modulation is appropriate as bounded explicit-operand API; complete raw26-to-pitch frontend unsupported until Y0/drift producers and state timing are integrated. No new approximation or native sound equality claim.']

## Experiment 251

Agent: `/root/oscillator_campaign_300/exp251`; status: completed.

Task: Synth unison voice index supplies a common pitch offset before source tuning; distinct from internal HyperSaw lanes and phase selection.

Outcome: supported.

Result SHA256: `a4268c99a663427ed61bec9673fbf7cdd34d5697446b8003b1921870393cb108`

Limits: ['Original interpreter counterfactuals; no hardware/JIT/whole-audio equality claim.', 'Allocation indices are transferred to independently captured frontend state; full polyphonic scheduler, voice stealing and continuous drift over time are not executed.', 'Metadata-to-setter dispatcher mapping not traced: raw detune entry contract explicitly supplied as Y0=raw<<16. Setter interpolation table remains private runtime input; helper takes coefficient and Y0 explicitly rather than guessing curve or constant.', 'Index helper only experimentally validated N1,3,4,8, positive valid coefficient and captured Y0=1837; no saturation/wrap boundary claim.', 'Both paired voice slots examined, but physical left/right output routing, pan spread, LFO phase offset, source2 modulation interaction and other stereo output buses unsupported.', 'No complete source-composition reproof: final source comparisons establish equal stored deltas for captured existing source controls; exp242 remains authority for distinct source fractional handling.']

## Experiment 252

Agent: `/root/oscillator_campaign_300/exp252`; status: completed.

Task: Raw global transpose93 setter and lookup/common pitch composition

Outcome: supported.

Result SHA256: `c16b1fe5e8bd6e46a29c8e232a6d41ce602225be966de2b3c35825bf9c36ecd7`

Limits: ['Offline original-runtime opcode execution; no audio or live/JIT equality claim.', 'Seven targeted raw/note cases; arbitrary part-offset overflow not verified.', 'Transpose expands note-scale lookup address range beyond exp215 transpose0 seven-word subset; observed lookup indices46AA5..46AAF.', 'Helper is private compact mathematical law; not integrated or compiled against production.']

## Experiment 253

Agent: `/root/oscillator_campaign_300/exp253`; status: completed.

Task: Recover P736-P74E pitch drift state initialization/reset across note lifecycle and dynamic supplied-state D cadence

Outcome: mixed.

Result SHA256: `02cfd01b93921737581565829a22a22d1168968d2c247fb732ef284d9db67aec`

Limits: ['Copied runtime original opcode interpreter, not live hardware/JIT/audio.', 'Release intervention marks all voice release status Y(base+2C)=FC0000 before reallocation; did not execute complete incoming MIDI note-off handler.', 'Loader seed and isolated clone are proven; complete boot ordering and later patch/program reset calls were not executed.', 'Exact engine cadence across scheduling/voice inactivity remains unvalidated; cannot infer sample rate from repeated isolated calls.', 'Private helper is deliberately bounded to K6/no reflection and returns empty for required noise-dependent reflection; reflection algorithm not independently recovered here.', 'No tracked edits, no production integration, no whole-audio equivalence claim.']

## Experiment 254

Agent: `/root/oscillator_campaign_300/exp254`; status: completed.

Task: Compose raw26 nonlinear fine-detune and exact common pitch/drift state into streaming native frontend with explicit state contracts

Outcome: supported.

Result SHA256: `aaae0c7050d7e7a89118e6a14b37dfe620bef434e88fa3b0810845024093ba07`

Limits: ['Offline original runtime-opcode counterfactual execution; no whole audio/JIT or whole-engine frontend claim.', 'Caller supplies persistent drift state and controls at one frontend update per block. Actual scheduler cadence is not recovered. No allocator/bootstrap guess or lifecycle reset is introduced.', 'Drift helper bounds Y55FDA=6 and no reflection; unsupported reflection returns empty atomically. Noise-dependent reflection is not implemented.', 'Stable note target and note-scale state only; common function uses existing native stable-note equation. Note transitions, glide, alternate P5325F branches, transpose and remaining envelope/LFO coefficients are outside this helper contract.', 'Six cases use note69, tune1=64,tune2=63,key1=key2=96; source2 envelope modulation coefficients cleared. Attenuations all saturated to0x7fffff, so these cases do not establish new attenuation-boundary coverage.', 'Both working values compared by running original source2 working consumer P5674B..56757 separately with each stored source pitch, restoring source2 afterward; source1-specific writer path not independently exercised here.']

## Experiment 255

Agent: `/root/oscillator_campaign_300/exp255`; status: completed.

Task: Actual flattened raw505 Unison Detune dispatch, nine-knot data provenance and exact interpolation/halving

Outcome: supported.

Result SHA256: `23b48ba11b625217a4184220e7735189792abfa8b05c35dbac5ba11ea4922299`

Limits: ['Offline original-opcode continuations; no live/JIT/hardware/audio equality claim.', 'Nine-word table provenance established to exact runtime snapshot, identical setter pointers, actual reads and causal mutation. Firmware loader initialization or ROM source for those table words was not replayed.', 'Page selection, index selection and callback dispatch run as three bounded continuations, skipping intervening serial input scheduler. Part pointers explicitly supplied as scratchR1=2000,R4=3000.', 'Eight valid raw cases and one safe table mutation; no out-of-range input, negative curve or arbitrary overflow guarantee. Signed index allocation and full pitch frontend were not repeated; exp251 covers that mechanism.', 'Helper is private and takes caller-provided curve; no production integration or cents/frequency calibration claimed.']

## Experiment 256

Agent: `/root/oscillator_campaign_300/exp256`; status: completed.

Task: Compose raw505 nonlinear coefficient, synth unison indices and phase allocator into bounded compact native common/source/advanced working-pitch frontend.

Outcome: supported.

Result SHA256: `062dc3c6c6dbc123b2e186f8b0cfc113c5a84967ae706c45d1df790ef53aa400`

Limits: ['Offline original-opcode counterfactual evidence; no hardware/JIT/whole-audio equality claim.', 'Allocation-derived index/phase are transferred to independently captured frontend fixture. Full scheduler, voice stealing/release, pan, stereo routing, note glide, envelope/LFO pitch contributions and live pervoice rendering are not reconstructed.', 'Stable note69; tune1=64,tune2=63,key1=key2=96; rawFine0 only. Source2 fine detune nonzero requires independently supplied/proven D state and is deliberately rejected here.', 'Frontend update cadence is caller-owned; block is a stateless fine0 pitch update over persistent allocated Voice. Repeating blocks does not consume allocator entries. Allocator cursor persists between note allocations, not between rendered samples.', 'Working conversion of each source uses original source2 working consumer with supplied stored word; source1-specific writer path remains outside this experiment.', 'Runtime curve, phase table, noteScale and coarse tables are explicit supplied views. Runtime tables are not rederived from firmware loader, and constructor boot is not rerun.', 'Only raw0/127 phase selection, specified raw505 controls, transpose63/64/65 and captured profile are experimentally verified. Out-of-contract unsupported controls fail closed; arbitrary valid profiles and extreme arithmetic boundaries are not claimed.', 'No tracked files edited by this experiment. Native dependency headers copied privately at final compilation so exact analyzed implementation is preserved despite concurrent coordinator integration.']

## Experiment 257

Agent: `/root/oscillator_campaign_300/exp257`; status: completed.

Task: Recover original unison stereo spread and signed voice-index pan coefficients

Outcome: mixed.

Result SHA256: `b7c6f1aa28847a8b52dff82b75eeec96c04ea2bd7c3dc61a29430286cf7a65a0`

Limits: ['Original-opcode counterfactual execution only; no hardware/JIT/full-audio parity claim.', 'Exp251 signed allocation indices are supplied to copied frontend state; real allocator-to-pan scheduler cadence and automatic pervoice runtime wiring were not executed together.', 'Amplitude fixed positive halfscale, unrelated modulation inputs zero. Extreme combined modulations and negative amplitude arithmetic not independently exercised.', 'N gain normalization is unresolved. Upstream P B97..BA9 also consumes absolute unison index and other gains; this experiment does not establish its full meaning.', 'X destination5000/5001 receives coefficients times supplied amplitude. Physical bus selection, voice summation, output polarity and full stage buffer cadence are not validated.']

## Experiment 258

Agent: `/root/oscillator_campaign_300/exp258`; status: completed.

Task: Recover exact supplied-noise velocity reflection law in P736..P751 at cold MAX/MAX and signed boundaries

Outcome: supported.

Result SHA256: `a971928fea8d8fec71bff3fe52fbcbba0f63289fef2583d2fc274b73df1402ed`

Limits: ['Eight focused supplied-state cases, two steps each; exact standalone C++ versus copied original runtime opcode interpreter, not hardware/JIT/audio equivalence.', 'Native helper bounds K=6, signed24 U/V/noise/gate, ordinary accumulator scaling as captured SR888050, OMR204080. No RND instruction exists on this path; saturation and floor extraction were checked. Full SR is not emulated, only extension/reflection and arithmetic intermediates checked.', 'Explicit supplied noise stays fixed between the two isolated ticks. Boot noise generation, clock advancement, integration cadence, and scheduler remain separate experiments259/260.', 'No tracked files changed. Helper is private and not production-integrated. Eight targeted conditions support the instruction-derived formula; no exhaustive state-space claim.']

## Experiment 259

Agent: `/root/oscillator_campaign_300/exp259`; status: completed.

Task: Observe actual recursive DSP::execOp drift call startup/cadence through device lifecycle without assuming audio sample cadence or fitting D

Outcome: mixed.

Result SHA256: `197e59372ba6397890273be4366f67c17d83c0b118a42ddf5bb50ba843924ed4`

Limits: ['Original-opcode interpreter Device execution only; no hardware/JIT equivalence claim.', 'Owner50 lifecycle on this one supplied classic patch and note69/velocity100, with primary DSP ownership; other55-voice population and other modes not exhaustively traced.', 'Nominal render frame labels include snapshot callback render8 loops; no exact relation between hostframe count and control-call count inferred. Exact validated cadence is one frontend drift update per captured classic64-word vector, with startup/release scheduling counted explicitly.', 'No output audio captured, so the reason a previously captured first audible D equals2092762 remains unresolved; this experiment disproves treating it as a universal cold initial D.', 'Gate at renderer P46A is not drift gate since R4 has changed toB1C; drift arithmetic validates only the gate captured atP736.', 'Reference logs emit4.63million memory-read diagnostics; filtered streaming discarded those without retaining payload.']

## Experiment 260

Agent: `/root/oscillator_campaign_300/exp260`; status: completed.

Task: Recover global noise bootstrap and live call cadence before first reflection without captured warm seeds

Outcome: mixed.

Result SHA256: `09a0abf211fa749ea8485bbd8b842db50be172ed1d46560b38f49cd38a552076`

Limits: ['Bounded live interpreter evidence only; no hardware or JIT comparison, no universal boot/patch lifecycle theorem. Runtime zero startup is observed, but loader does not specify physical initial RAM.', 'No native independent arithmetic replay of modulo4 producer or full engine scheduling was completed. Scheduler cadence is measured stage totals, not reduced to a complete portable model. Source/noise-render updates and MIDI allocator add additional consumers.', 'Logging limits first12 entries/site/stage and20 changed4C000 observations/stage. Aggregate calls cover entire stage, but not every caller; observer samples before746 after noise load744, with no intervening writer observed.', 'Each DSP has independent state; pointer identities vary. Nested execOp causes outer DO observations duplicate changed-word events. Do not interpret writes counts as number of raw stores.', 'Asynchronous DSP stage boundaries render callback padding, so stage counts characterize this harness and sample rate. No exact arbitrary-request frame-to-noise mapping proven.']

## Experiment 261

Agent: `/root/oscillator_campaign_300/exp261`; status: completed.

Task: Recover unison-count dependent amplitude normalization and bus accumulation coefficients from original mixer stages

Outcome: mixed.

Result SHA256: `ce29f3db9f89c344d005b1deb23c85e00bb3e5a34d501383954d431d5520f369`

Limits: ['Original-opcode interpreter counterfactuals only; no live hardware/JIT/audio equivalence.', 'No complete upstream coefficient writer or real allocation-to-bus scheduler was recovered. Explicit coefficient substitutions prevent claims about total voice amplitude or bus normalization.', 'No constant-voicebuffer downstream bus experiment completed; N8 request resolves only to clamped serialized raw7 in this original callback.', 'Master-tail .707 selection meaning remains unresolved and was held bit22 clear. No conclusion about its tie to unison.', 'Normalizer hypothesis remains inconclusive globally; current 1/sqrtN assumption cannot be confirmed or rejected from these isolated producers.']

## Experiment 262

Agent: `/root/oscillator_campaign_300/exp262`; status: completed.

Task: Actual raw504 unison-mode setter clamp and allocator mapping

Outcome: supported.

Result SHA256: `1bdde2ea358a45479baa959aa92776e2c7a8e354dba7e592aa789843378cdc90`

Limits: ['Copied-state offline original-opcode interpreter evidence; not live/JIT audio equivalence. Baseline register restoration makes this a producer-to-allocator composition, not uninterrupted scheduler execution.', 'Only one captured runtime descriptor/profile tested, eight standard raw values0..7, fixed part pointers, phase0, and fixed cursor. Other firmware/model/profile descriptor selection remains unverified.', 'Literal callback clamp law is exact for this callback contract; it does not prove a universal maximum across all contexts or quantify audio correlation/gain.', 'Explicit phase0/cursor intervention establishes bounded allocator behavior and exact wrap, not lifecycle cursor initialization.']

## Experiment 263

Agent: `/root/oscillator_campaign_300/exp263`; status: completed.

Task: Recover actual P922 modulo4 ADD/ROL producer and P4FE01..11 shared-source renderer as compact independent native arithmetic

Outcome: supported.

Result SHA256: `a433a69f88432845e1b98065162cb738d82e697bc8449ea1041daa08d22ea2ea`

Limits: ['Frozen runtime opcodes and controlled state only; no hardware or JIT claim and no full engine scheduling recovered.', 'M6=63 is present in the captured classic-loop register fixture. Actual entry to live P4FE01 was not newly captured; helper contract explicitly requires M6=63 and independent 64-word Y ring at initial index zero. Other modulo sizes and offsets unvalidated.', 'Incoming gain fixed at 400000 in four renderer cases; varied signed source/audio fixtures exercise positive and negative contributions and saturation.', 'Only final C/N/Z/V and per-ROL C/N/Z/V are validated; E/U/L/S and full low accumulator words are not exposed by native contract. Block count constrained 1..64; no zero-count DO emulation.']

## Experiment 264

Agent: `/root/oscillator_campaign_300/exp264`; status: completed.

Task: Separate actual unison phase cancellation, gain normalization and bus recurrence using live pervoice vectors and actual coefficients

Outcome: supported.

Result SHA256: `123ff5752f4836ffa33d29b67c26bf01d52fb8487b3c7e96fc0394cf4c714758`

Limits: ['Live interpreter timing and node capture, not supplied full JIT WAV reconstruction. This experiment does not prove JIT pervoice phases or explain N6 JIT correlation=.9086.', 'Bus reconstruction uses captured actual pervoice inputs and already existing bus contents; it establishes each accumulation exactly, not entire downstream output pipeline.', 'Other muted R0=$B59 system paths are excluded. Their bus pointers can be unmapped in this reference; capturing those paths emitted read diagnostics, but active scoped voices and their bus arithmetic reconstruct exactly.', 'No filter/envelope algorithms analyzed or altered; upstream coefficients are observed inputs only. Source RAW vectors are oscillator node output; SRC vectors are actual bus input after intervening existing stages.', 'Only specified exact probes, one steady captured interval each, fixed phase/fine0/source2/detune0/spread0. No generalized nonzero spread/detune claim.']

## Experiment 265

Agent: `/root/oscillator_campaign_300/exp265`; status: completed.

Task: Named native classic Saw first-phase variant reproduces actual shape64 classic oscillator driving advanced mode7 carrier

Outcome: supported.

Result SHA256: `20e394690c6081060b1684892b86079d7c1cc8dd4c9153503e8b50afdbb09761`

Limits: ['Private prototype uses full X/Y arrays as snapshot Memory adapter; production compact adapter not ported.', 'Single note69 fixture, shape64, advanced carrier7; no new JIT/audio/hardware comparison.', 'Transient R2 mismatch at one second-oscillator refresh in block1; all compared first-phase endpoints exact, final output/persistent state exact. Not a claim of universal all-register equivalence.', 'P4A4 checkpoint list misaligns because prototype trace is emitted only when historyFilter executes; excluded from checkpoint equivalence.', 'P101 deferred continuation when Y46A5F>0x100000 intentionally unsupported; actual cases do not enter it.', 'SR0x888060 entry; scaling variants not tested.']

## Experiment 266

Agent: `/root/oscillator_campaign_300/exp266`; status: completed.

Task: Actual classic Pulse shape127 can reuse named Saw core with exact pulse-width state and retained deferred-refresh control

Outcome: supported.

Result SHA256: `e99725103c8eec578736ac0da69729e070984f9cb2fc8311cbb0e6fa15172711`

Limits: ['Single note69 and carrier mode7; no generic classic carrier-mode0 or width modulation trajectory proven.', 'Two actual blocks per width and one first-phase crossing per block; no multiple-first-crossing block tested.', 'No new JIT/audio/hardware comparison, whole engine parity claim, production compact-memory port or frontend parameter equations.', 'The endpoint comparison omits SR/stack/modifier registers and does not claim full all-register downstream equivalence.', 'Three focused interpreter boots were used for the final six-block corpus; an initial one-block-per-width capture was replaced during validation.']

## Experiment 267

Agent: `/root/oscillator_campaign_300/exp267`; status: completed.

Task: Actual shape17 setter selects classic source program and component workstate for intermediate shapes

Outcome: mixed.

Result SHA256: `7d8e8ab056ffb1dd96ba88a6def36610ba789e397ed8365350276bf14dd20f8b`

Limits: ['This is original-opcode setter/program replay, not new live patch capture, JIT, hardware or whole-audio equivalence.', 'Synthetic isolated part controls deliberately zero modulation, quarter source flag, full attenuation and SR0. No claim all-profile raw controls routing.', 'Snapshot is valid advanced carrier7 / modulator0 fixture from265; independent carrier0 capture not obtained.', 'No claim exact independent spectral/saw/pulse arithmetic sum or compact native adapter validated. Public212/265 intermediateShape enablement should remain guarded until shared setup and workstate renderer proof exists.', 'Captured baseline P478/P4C3 values may be stale outside active first-phase program; unchanged cells are not proof they execute.', 'Inherited interpreter emits shm_open warning; completes all5 bounded cases with no memory read errors.']

## Experiment 268

Agent: `/root/oscillator_campaign_300/exp268`; status: completed.

Task: Compact native Saw/Pulse adapter and bounded raw-control streaming reproduce original captures

Outcome: supported.

Result SHA256: `60ca2dde93dda95931b4644e3b6f09e4f84c43d2a541afc68b90372d609870a7`

Limits: ['No new live/JIT/hardware/audio comparison; exact raw source comparison only.', 'Raw adapter deliberately guards note69,phase1,default16384 drift,FM32,width2=32,wave0,known48k profile,reset1,source2 threshold8100,priorWorkY800000 and shape64/PW32 or127/PW64.', 'Carrier7 descriptor13 is fixture-observed supplied mode constant; other carrier modes and intermediate shapes unsupported.', 'Snapshot checker compares58 compact words; full120-word claim additionally checks62 unallocated original persistent words are unchanged, rather than allocating them in native state.', 'Streaming partition proof reuses established postprocess arithmetic; no independent new postprocess oracle claim.', 'Private header references current public APIs; root alone should integrate or redesign guards.']

## Experiment 269

Agent: `/root/oscillator_campaign_300/exp269`; status: completed.

Task: Actual production engine and grain callers preserve carrier cursor and previousAmount over hot FM off/frequency/phase/off changes, and their latched working controls yield exact original P17DB outputs.

Outcome: supported.

Result SHA256: `1f525dba8f38f1eba73ae0df337b6feec646014d51ee2518ff748cdfdf091f3e`

Limits: ['This proves original phase-kernel equivalence for actual native-engine supplied words, not original firmware host edit timing or metadata-to-working-control producer cadence. No original live host transition observer was run.', 'Only fixed grain modes0/4/5/7, note69, phase1, wave0 synthetic six-word table, 48k and six64-sample vectors per case. No hot grain-mode switching or full audible grain equality claim.', 'Interpreter countermodel executes captured runtime opcodes only. It is research tooling and is not used by production. Baseline phase/state at each block is copied from engine observer; endpoint equality establishes the tested transition chain.', 'Synthetic carrier table and supplied working controls isolate carrier integration. Existing32768 unit transitions and20 static audible cases were not counted.', 'Observer adds public visibility and vectors; no realtime performance claim. OS prints shared-memory/profiler notices but original interpreter completes all cases.']

## Experiment 270

Agent: `/root/oscillator_campaign_300/exp270`; status: completed.

Task: Recover actual raw10 pan dispatcher endpoints, even-bit clear and toggle branch before exact unison pan routing

Outcome: supported.

Result SHA256: `99ef8b221dbd32bc18067c911ba066f078a8dab67cef9c527a552dc4455791ee`

Limits: ['Original-opcode counterfactual setter evidence only; no hardware/JIT, full audio, downstream stereo summation or complete unison parity claim.', 'Only seven requested raw values and one old-bit1 case executed; integer law follows observed runtime opcode branch and those bounds, not exhaustive128-value execution.', 'Old-bit1 with nonzero Y481A6 was initially attempted but exceeded2000-step bound; no inference about that notification path effects or completion. Final8 runs fix this gate0 to isolate numeric setter.', 'No raw importer/exporter storage conversion was executed. Preserve raw metadata and existing round-trip values separately from this DSP mapper; UI normalization remains product policy.']

## Experiment 271

Agent: `/root/oscillator_campaign_300/exp271`; status: completed.

Task: Saw correction coefficient interpolation versus nearest entry

Outcome: supported.

Result SHA256: `b34936a795988ceece104558ed9be9ac60c8c86364d2807a28e8abb176e0d3e0`

Limits: ['Captured Saw source, block0 state; five controlled pitch mutations. No hardware/JIT audio claim.', 'Compact native persistent comparison covers58 named state words per block; no claim of equality for all firmware scratch memory.', 'Midpoint labels denote primary pitch interpolation coordinates. Actual DSP-derived blends and table addresses are recorded; table-index transition occurs at control0x7b001.', 'Native helper uses current production ClassicSpectralLoop with exp268 private Saw adapter; native checker linked through existing build helper but executes no VM.']

## Experiment 272

Agent: `/root/oscillator_campaign_300/exp272`; status: completed.

Task: Signed two-step first spectral phase crossing treats positive and negative extension boundaries symmetrically, with exact original-opcode residual and arithmetic output state.

Outcome: supported.

Result SHA256: `ac24916ad3dc996cc089ac3c391850039da3a0bc4db0d4252f0065deb5f4fb93`

Limits: ['Deliberately controlled copied-state microkernel experiment; no full render, compact voice admission, hardware/JIT, FFT, or audio equivalence claim.', 'Negative increments probe unsupported negative-frequency behavior; they are not evidence that the public voice API admits negative-frequency patches.', 'Refresh is intentionally disabled by a research control-flow intervention on original copy and init=false natively. No claim about pitch producer or refreshed coefficient behavior.', 'Memory comparison covers X/Y 0xF0..0x50F; fixed controlled table cells X1000/X1001 are read only. Comparison stops at P489 before second phase.', 'Uses current production arithmetic kernel directly rather than exercising compact adapter mapping.']

## Experiment 273

Agent: `/root/oscillator_campaign_300/exp273`; status: completed.

Task: Zero first-source increment preserves phase and yields bounded residual transient followed by DC for captured spectral-state contexts.

Outcome: supported.

Result SHA256: `41b152b6dbf0db914c57cf3f5266381ac071cb69624dbd6d0ae0685e5bf71b36`

Limits: ['Offline original-opcode execution compared with standard-C++ production header; no hardware/JIT/audio or actual MIDI zero-Hz claim.', 'One captured spectral baseline, two phase values, 64 outputs per case; no long-term or global decay theorem, no Saw/Pulse coverage.', 'No crossing occurs in first source, so deferred first pitch refresh is not exercised and cannot overwrite the zero increment.', 'Selected-history controls zero only explicitly recorded memory and B/X0 priming; other captured coefficients and coupled state remain. X6D is an integrator seed; Y6D is address-labelled and is not called a second phase increment.', 'Output constancy is established from index3 through63 for the two first-only captured-history cases; no fitted gain, pitch, delay, phase or random state.']

## Experiment 274

Agent: `/root/oscillator_campaign_300/exp274`; status: completed.

Task: Maximal signed 24-bit increments and two successive out-of-range phase endpoints preserve original spectral microkernel arithmetic and execute a single crossing event.

Outcome: supported.

Result SHA256: `3742ed7284d6d8ee427146898c8dc928ffb543f9e9907ceb6e46aab37cb8c10c`

Limits: ['Arithmetic microkernel only, not a render, public admission path, hardware/JIT audio result, or frequency calibration.', 'Negative increments and maximal positive increment admission through supported public patch controls are unvalidated; no supported MIDI note or Hertz bound is inferred.', 'Only legal signed24 y1 increments are tested. Wider raw integers would not describe an original DSP Y1 register and are unsupported.', 'Freeze of deferred pitch refresh intentionally removes upstream producer behavior.', 'State dumps cover X/Y0xF0..0x50F; read-only X1000/X1001 are fixed in hashed checker. Register comparisons cover eight address regs and A/B/X0/X1/Y0/Y1; evidence contains A/B and comparison counts, not SR equality.', 'The original entry program is a captured clean runtime opcode image; execution is offline original interpreter. Any original emulator diagnostic output is retained in evidence.tsv.']

## Experiment 275

Agent: `/root/oscillator_campaign_300/exp275`; status: completed.

Task: Classic source C00 writes overwrite existing output contents rather than accumulate.

Outcome: supported.

Result SHA256: `10e0e79ea651e98ffb4decf2efa7399eec89a7d3be0bdcdfeb5d35f8b640a2b8`

Limits: ['Offline original-opcode interpreter counterfactual replay, not live hardware/JIT audio. Each complete nested DO returns in one interpreter call.', 'One captured classic spectral block; no saw/noise/stereo bus or postprocess coverage. Later stereo/noise accumulation is a separate stage and is not contradicted.', 'Native tables loaded directly from the exact copied source snapshot as data; standalone compact adapter executes native equations without VM.', 'Silent all-history-zero memory intervention retains captured original registers whereas compact render reprimes from modified memory. Three X-state mismatches are disclosed, not interpreted as a production defect.', 'Outside-buffer preservation explicitly checks two unrelated reported words; no claim of exhaustive whole-memory write-set validation.']

## Experiment 276

Agent: `/root/oscillator_campaign_300/exp276`; status: completed.

Task: Zero spectral descriptor scale and zero source gain may silence the copied block through distinct state mechanisms.

Outcome: supported.

Result SHA256: `a5983ae08c1d703cbfd75a8b71dd37f1f2f2571651eedc26c4c9f2f4e8f3f6c5`

Limits: ['Offline captured original-opcode counterfactual replay only; no live JIT/hardware/audio claim, no boots or FFT sweeps.', 'One warm block1 source snapshot. Second source is retained with captured zero gain and nonzero state, not reset.', 'Copied entry registers retain captured primed A (semantic fixture token A=1564c000000000). No phase or accumulator fitting/repriming was performed for oracle/full native. Compact recomputes primeBlock from copied state; chosen interventions do not alter prime operands.', 'Copied histories and residuals remain intact; first samples/transient and -1 quantization tails are not discarded. Zero scale has 47 nonzero words including transients/tiny tails.', 'Compact adapter validity true; original scratch controls Y:46A58/46A59 differ from native scratch as reported in each case. These are excluded from the 58-word persistent match claim. Refresh count is native instrumentation; original equality is verified through output and persistent state, not direct original write tracing.', 'All input mutations are literal replacements in fresh in-memory copies, not cumulative or writes to frozen snapshot files.']

## Experiment 277

Agent: `/root/oscillator_campaign_300/exp277`; status: completed.

Task: Classic source clipping occurs before later mix attenuation.

Outcome: supported.

Result SHA256: `428193afe4dfe4c598e59bea3c3183f58363078da84b417ec061017080afe428`

Limits: ['Synthetic source accumulators include +/-1.5 signed24 full scale and out-of-range fractional boundaries; their reachability from admitted MIDI is not established.', 'Synthetic fixed half-gain isolates arithmetic and is not claimed as an admitted MIDI coefficient or full sound equivalence.', 'Six isolated opcode cases only; no whole oscillator, intervening stage, stereo ramp, live interpreter audio, hardware or JIT equivalence claim.', 'Original P:4A9 also loads A from X:(R3), but source transfer uses preinstruction A; next instruction stores transferred Y0. Source buffer is Y:C00, while mixer consumes an explicitly loaded X0 word; no cross-memory alias claim.']

## Experiment 278

Agent: `/root/oscillator_campaign_300/exp278`; status: completed.

Task: Five directed half-cycle pairs expose table arithmetic asymmetry separately from stateful phase crossing normalization, with native and original complete-loop equivalence.

Outcome: mixed.

Result SHA256: `58d904597ac195bd629ea99a1b76bb90e9f1d516154396b215569cb539a5c155`

Limits: ['One captured block state and one captured spectral table/descriptor only; ten counterfactual phase interventions.', 'Table198 and block1 captured table states are separate evidence sets; no general theorem about all descriptors/tables.', 'Initial A-only halfcycle intervention intentionally leaves history, residual, companion oscillator and pending-refresh state unchanged. Full output anti-symmetry is therefore not a clean isolated table test.', 'Native intermediate snap trace is instrumented native execution; original verification covers complete block outputs and persistent state, not intermediate phase entries.', 'No boots, audio equivalence, production edits, broad sweeps or cryptographic work.']

## Experiment 279

Agent: `/root/oscillator_campaign_300/exp279`; status: completed.

Task: Retained Pulse correction/history state cannot be replaced by simple duty-dependent DC subtraction

Outcome: supported.

Result SHA256: `c2161f9d11b44f3abd7fea85231a36b8192ea44dcba7b370195fb4806174c17c`

Limits: ['One warm width64/Pulse127/note69/advanced-carrier7 capture,64 outputs/case; no endpoint or width-modulation trajectory established.', 'Interventions are counterfactual copied-state words and need not correspond to reachable front-panel histories.', 'Finite history response alone does not exclude a separate duty-dependent DC term inside a larger stateful renderer. This experiment rejects discarding the tested history/residue state, not every possible DC component.', 'Original execution is offline interpreter replay of runtime opcodes; no new hardware,JIT,audible output,postProcess,or entire engine equivalence claimed.', 'Native compares58 compact persistent words; all-register/SR/scratch equality is outside scope.']

## Experiment 280

Agent: `/root/oscillator_campaign_300/exp280`; status: completed.

Task: Captured coupled residual/history perturbations stay bounded over three supplied consecutive vector windows, and native arithmetic matches original runtime-opcode replay.

Outcome: mixed.

Result SHA256: `f3bcd1e02e8e6a20aa3cd39da6ae21602074bd3f086bfad2b242c27c6aabda16`

Limits: ['Three supplied64-output windows only; no new boot, live interpreter audio, JIT audio, or hardware measurement.', 'At each vector boundary captured registers and upstream control setup are restored. Propagating memory differences while restoring registers can erase a dependency; the vanishing X67 difference in window2 must not be interpreted as autonomous damping.', 'No fitted damping constant, eigenvalue/global nonlinear stability proof, saturation-free guarantee, or arbitrary coefficient-region claim.', 'Observed peaks apply solely to the listed captured controls, states, and four perturbation specifications.', 'Native wrapper binds captured memory and semantic register fixture; this test targets the production arithmetic header, not complete upstream compact-adapter beginBlock/finish lifecycle.']

## Experiment 281

Agent: `/root/oscillator_campaign_300/exp281`; status: completed.

Task: Identical host lifecycle may reconcile interpreter and golden JIT unison audio and permit shared phase-origin claims.

Outcome: mixed.

Result SHA256: `ff4da620d44164d7af0d5c2e06b9c1e5199504ee2140de6245a70273b030cfba`

Limits: ['Only supplied N1,N4,N6 exact probes at note69/velocity100, rate48000/block256 and stated lifecycle. No broader bank, spread/detune, sample-rate, block-size or engine-general claim.', 'N1 whole render differs by max24 PCM24 units over134 samples despite exact steady output; no onset/tail causal claim.', 'Passive reads retain no user data and do not analyze filter/envelope algorithms; observed taper is supplied downstream coefficient only.', 'Raw pervoice state captured, but common sample coordinate/semantic boundary not proven, so phase differences are not interpreted.', 'Task282 owns per-DSP readiness; no claim about readiness cause, JIT correctness, interpreter defect, or native N6 cause.']

## Experiment 282

Agent: `/root/oscillator_campaign_300/exp282`; status: completed.

Task: Per-DSP cache ownership and first ID13 cold-read scheduling explain N4/N6 mismatch

Outcome: mixed.

Result SHA256: `4c88ecfccbda46baad85d5ec4115a37af3c16d16ade72bb511d09b19fc3f332a`

Limits: ['Experiment281 already found identical-lifecycle interpreter/JIT audio disagreement. Interpreter timing, vector sizes, first opcode order and cold phase are not golden JIT facts.', 'DSP1 remains idle in these N4/N6 fixtures; independently cold active DSP1 readiness cannot be inferred. JIT snapshots prove separate descriptor loading state, not two exercised readiness machines.', 'Callbacks perturb scheduling; instruction stepping can run idle DSP1 ahead of host flow. DSP1 trace saw six idle512-frame vectors, so absence of use in stepped trace is complemented by actual passive JIT steady voice/cache state.', 'Interpreter phase output records cap vectors at128 samples; all N4/N6 DSP0 cold vectors fit the cap. Idle DSP1 vectors512 are truncated and not used for cold advancement conclusions.', 'Interpreter logs contain large emulator diagnostic output; original logs retained and hashed. Callback phases stop after64calls or3million outer steps. The first attempted sequential runner was tool-timeout interrupted during N6; both N6 cases were subsequently rerun to completion.', 'No production modifications, whole-audio parity claim, gain/phase/shift fitting or broad bank sweep.']

## Experiment 283

Agent: `/root/oscillator_campaign_300/exp283`; status: completed.

Task: Passive snapshots can identify JIT unison voice state owner and discrete quality profile without fitted phase offsets.

Outcome: mixed.

Result SHA256: `ba620e6de3f053a6f9f188f37c58a2e5eee8c7ece4c2c20e321c8dd28d911638`

Limits: ['Callback PCs differ and snapshots are mid-kernel: profiles are observed, but natural common phase boundaries are unproved.', 'Advanced selected renderer entry/exit state and phase update consumer are still required to label the actual active advanced phase fields; CLASSIC backup/increment fields are not relabeled as advanced phase.', 'The threshold-table reachability is static runtime-opcode evidence, not a traced dynamic selector call.', 'An initial full-memory interpreter dump attempt read invalid addresses, emitted errors and timed out before completing WAV. It is rejected, not used as state/audio evidence. Replaced with quality-only read callback whose complete WAV is byte-identical. Full-memory JIT controls completed and are whole-WAV-identical.', 'No production edits and no filter, LFO, or envelope analysis.']

## Experiment 284

Agent: `/root/oscillator_campaign_300/exp284`; status: completed.

Task: Held ADVANCED wavetable caller identity transitions update descriptors and per-ID readiness while preserving carrier history and 64-frame latching.

Outcome: supported.

Result SHA256: `be237ac79633038734ec65eca71a39a4609fa3326cc6b623825ab7b336407b68`

Limits: ['This is controlled native caller integration plus original phase opcode execution, not original firmware host transition timing, golden JIT audio, or descriptor setter/lookup opcode equality. Original setter/lookup replay was not added; descriptor assertions concern actual native identity and scale, not all lookup arithmetic.', 'Native per-ID readiness is directly validated against cumulative-read semantics. Firmware cache ownership/eviction and matching golden JIT per-ID readiness cadence remain unproved. Experiments281/282 show interpreter host timing cannot stand for golden JIT ownership.', 'Only simple advanced wavetable caller, synthetic four-ID library, note69/initphase1, supplied FM controls and384 frames. No grain/PWM hot switching, stochastic initialization, full production audio equivalence or performance claim.', 'Original opcode blocks are reseeded from observed pre-state to isolate arithmetic; all tested endpoints match, but this does not independently recover the full original live transition chain.', 'Observer makes private fields visible and records vectors. Captured firmware resource and decoded tables remain private. Interpreter emitted shared-memory/profiler notices and completed successfully.']

## Experiment 285

Agent: `/root/oscillator_campaign_300/exp285`; status: completed.

Task: Current native cold wavetable lookup advances the carrier with nonzero supplied FM, preserves vector state, and exposes the correctly advanced first warm lookup coordinate under new PWM/grain controls, including same-ID concurrent voices.

Outcome: supported.

Result SHA256: `6b910eb3379a292daedd32705779e640ef3f320d67d4568fbf7b74768c96f91e`

Limits: ['Original opcode execution validates P17DB arithmetic for actual supplied words; it does not validate original firmware FM producer controls or JIT cache schedule.', 'Cold mute assertion applies to table lookup return values; complex grain combines literal fill descriptor and other downstream stages, so no blanket claim of fully silent output bus.', 'Only ID13 synthetic one-frame six-word table, fixed controls and grain modes0/4/7; no hot grain switch, eviction, reload or native DSP ownership inference.', 'Original phase oracle restarts each64-word block from observed native entry state; all tested block outputs and45 endpoints match, but no full firmware oscillator graph/audio equality claim.', 'Detuned PWM/grain paths consume existing native random state; no fitted phase/pitch/gain/RNG values. Initial phase37 fixed by supplied patch.', 'Observer copied Engine makes internals public and records vectors; no realtime timing/performance inference. First source FM input per voice is zero, remaining955 supplied inputs nonzero.']

## Experiment 286

Agent: `/root/oscillator_campaign_300/exp286`; status: completed.

Task: A copied JIT renderer with explicit runtime quality override can force N6 HQ and determine whether quality alone removes the existing waveform mismatch.

Outcome: mixed.

Result SHA256: `bde362728e7a53b046557031ea5b02351dc4b741733d794b294dfa501f69eb64`

Limits: ['Golden default remains primary reference. Every override render is counterfactual diagnostic only.', 'Only N4/N6, one patch family, note69 velocity100, 48kHz,144000frames,block256. Boundary snapshot at65536 is not a full time history.', 'One-time override callback after reset; override scheduling before/within note allocation and per-voice hysteresis are not separately isolated.', 'No firmware original, binary, library or tracked source was modified. Source edits and all generated files are under this private temporary experiment directory.', 'Native comparisons use saved native.wav inputs whose SHA256 is recorded; no assertion about a newer root build.']

## Experiment 287

Agent: `/root/oscillator_campaign_300/exp287`; status: completed.

Task: GrainHalfPhase vector restart relatches firstPhase independently of the preceding vector carry; raw signed carry and offset wrap feed the original complementary grain window exactly.

Outcome: supported.

Result SHA256: `0da9aba95edc048605881d3cefc3bd4b22d0a410eb3efe0f91f98698302c3c49`

Limits: ['Original-opcode offline provided-state counterfactual execution, not fresh hardware, live JIT, whole-audio, host automation timing or scheduler equivalence.', 'Local negative-FM independent-ramp branch only; no claim for GrainScale sentinel, positive-FM branch, all vector sizes or entire grain graph.', 'Second-vector initial phase is a directed intervention, not inferred natural continuation; this verifies vector restart mapping rather than upstream phase producer correctness.', 'Resource loads successfully for this local run; resource publication/readiness and host control update cadence are outside evidence.', 'Shared original interpreter prints inherited shm_open/profiler diagnostics, but all eight bounded kernel calls per stage terminate successfully.']

## Experiment 288

Agent: `/root/oscillator_campaign_300/exp288`; status: completed.

Task: Late quality overrides distinguish sustained quality control from pre-note/allocation-history effects in N6.

Outcome: supported.

Result SHA256: `aaa400c4a28f09b680604a40f2029eba3e0182aa68e97bc54cc8331720c3cd8b`

Limits: ['Golden default remains primary; counterfactual diagnostic renders never redefine it.', 'Only N6 one patch, note69 velocity100, rate48000,block256,144000frames. Sole note_on24000,note_off96000; no per-voice allocation trace captured.', 'Quality snapshots are selected global/runtime scratch fields at eight existing block boundaries, not proof every voice executes HQ arithmetic for every output.', 'Always-HQ comparison reuses exp286 saved artifact and recorded hash, rather than adding another early render. No native comparison, fitted shifts/gain, normalization or latency inference.', 'No tracked file, original firmware, library or golden modified. All new files are private exp288 artifacts.']

## Experiment 289

Agent: `/root/oscillator_campaign_300/exp289`; status: completed.

Task: Center fields298/318 at raw0/127 and adjacent setter boundaries 0/1,63/64,126/127 preserve original pitch and ratio arithmetic with mode-specific pitch interaction. Separation293/313 is held at64.

Outcome: supported.

Result SHA256: `a6308a4981563ba2f28a5a64f90d595cb319c8f0d081beef1537317cb29a8ff1`

Limits: ['Offline original-opcode kernel execution with frozen P snapshot; not live interpreter/JIT audio.', 'Control composition uses independently staged arithmetic and original pitch/ratio kernels; original full parameter setter and full grain control graph not executed, so raw center addressing fields298/318 is taken from production/documented mapping.', 'Only separation64, increment0x12345, pitch0x220f82/0x2e0f82, modes4..7, center0/1/63/64/126/127; no saturation-crossing or arbitrary unsupported raw coordinates.', 'Adjacent boundaries are setter raw-step neighbors, not sub-LSB parameter values; exact interpolation fractions/indices appear per lane.']

## Experiment 290

Agent: `/root/oscillator_campaign_300/exp290`; status: completed.

Task: Grain sample lookup preserves classic-like truncation for the direct path but selects distinct rounded interpolation when resampling or frame blending.

Outcome: mixed.

Result SHA256: `70e5728a3bb1f9085a0c15186b40f5300cd89bb28a65f73ee868255389399cd8`

Limits: ['Only synthetic source data, scale1, center3, stride8 and16 directed phases per case. No live grain integration or audio equality claim.', 'Blended fixture is inconclusive and its16 mismatches must not be treated as a production defect.', 'Classic comparison is static source arithmetic, not an independently executed classic opcode check.', 'Offline original runtime execution is research-only and remains outside production.']

## Experiment 291

Agent: `/root/oscillator_campaign_300/exp291`; status: completed.

Task: Grain two-window overlap normalization from captured arithmetic

Outcome: supported.

Result SHA256: `c7a6397c8b99daffa2c753608a12001cae8dbf90e5e13737d828919a3d515ef5`

Limits: ['Offline isolated interpreter execution of captured runtime opcodes, not live hardware or JIT audio.', 'Six directed 16-sample vectors cover signed phase endpoints, table-cell seams, center and asymmetric opposed endpoints; this is not exhaustive over all phase/source words.', 'Supplied resource table establishes window data; this experiment validates its runtime arithmetic and complementary mixing, not upstream grain scheduling or table provenance.', 'No complete oscillator integration or whole-audio equality claim.']

## Experiment 292

Agent: `/root/oscillator_campaign_300/exp292`; status: completed.

Task: Grain phase-FM input is carrier-phase displacement, not persistent phase accumulation, for steady phase-FM branch.

Outcome: supported.

Result SHA256: `ec059d5283804f4beda5a8dbcf5eec72c2da4fbfa2ba244701bed448e5568c58`

Limits: ['Offline original-opcode execution; no live boot, JIT audio, hardware or full grain render equivalence claimed.', 'Stable positive amount and mode2 only for displacement; amount-transition ramps and negative amount grain-half branch not tested.', 'Original phase-zero comparisons at each nonbaseline case use public native phase path; original opcode modified outputs are independently compared sample-for-sample.', 'Whole source phase snapshot is hashed; only opcode interval17DB..185D was loaded. Initialization and RNG behavior excluded.', 'Five causal interventions plus baseline; no broad sweep.', 'First exploratory power-of-two impulses aliased modulo full phase turns; final nonaliased impulses intentionally avoid that ambiguity.']

## Experiment 293

Agent: `/root/oscillator_campaign_300/exp293`; status: completed.

Task: Grain frequency-FM carrier phase integrates source input and preserves its contribution in previous phase across vector boundaries; previousAmount is not a dependency in frequency-FM mode.

Outcome: supported.

Result SHA256: `a56598c4bd09b8b46c04af304877fb32a3a6145c7ea28ae4b03102ae1546ce2b`

Limits: ['Provided-state counterfactual execution, not full grain graph, hardware/JIT/audio equality or raw-controller producer validation.', 'One fixed working increment/amount and 64-frame vectors; other modes and parameter ranges not established.', 'Previous phase tested via X70007 retained carrier phase; no claim that grain window or scale history is irrelevant.', 'Interpreter emits inherited shm_open/profiler diagnostics; all12 bounded calls terminated successfully.']

## Experiment 294

Agent: `/root/oscillator_campaign_300/exp294`; status: completed.

Task: Grain width changed mid-vector state continuity

Outcome: inconclusive.

Result SHA256: `dfa70e0bbd9ee98ffc975d328b48fcee8e89e1b8f6b539b9c535db32ba2f779b`

Limits: ['Offline original-opcode replay and native full-memory wrapper only; no hardware/live/JIT audio claim.', 'One captured spectral block1; fixed 2x64 loop and prior-width/control/voice state from that fixture.', 'R6 offsets are equivalent deferred-refresh coordinates, not temporal suspension/resumption; output changes versus baseline are confounded by rotated buffer placement.', 'No compact voice adapter or raw-control producer validation.']

## Experiment 295

Agent: `/root/oscillator_campaign_300/exp295`; status: completed.

Task: Grain source amplitude versus master output gain intervention

Outcome: mixed.

Result SHA256: `b8148bcdfa2af8de6fced4cfe30120e4d73e61fef08e17803f672b77b89630f3`

Limits: ['Offline isolated interpreter replay of copied runtime opcodes; no full boot, live capture, JIT audio, hardware or whole-audio parity claim.', 'This is a gain-placement arithmetic test around a supplied grain window, not an experiment on envelope/filter algorithms.', 'Master parameter wiring, actual master scalar quantizer/saturation/ramp, upstream grain sample amplitudes and complete oscillator scheduling are unvalidated.', 'Six narrow 16-sample checks including one identity baseline; finite directed coverage, not exhaustive.', 'Compiler emitted pre-existing warnings in interpreter/asmjit headers; runtime reported no profiler and shared backing-store unavailable, but all 12 routines terminated and 96 exact native/original matches were observed.']

## Experiment 296

Agent: `/root/oscillator_campaign_300/exp296`; status: completed.

Task: HyperSaw phase is retained as event-time countdowns in 1/128 sample units, with previousPeriod and separate syncTime; it is not a single phase accumulator. Test exact persistent layout and period-spacing boundaries against current public native hyperEvents.

Outcome: supported.

Result SHA256: `43c51b590356ae771f58dcaa63e8e372172a74e494c1fa773068fbac1337f187`

Limits: ['Local opcode kernel evidence only; does not establish full renderer/control graph or audible/JIT equality.', 'Only main unsynchronized stream with otherAmplitude0 was exercised; signedOther/nextOther remain zero, so their nonzero semantics are unvalidated here.', 'No raw density-to-multiple-lane pitch spacing producer or live pervoice enclosing storage layout was validated. ABI scratch location0x70000 is synthetic.', 'Captured program is historical hyper0 image; current hardware runtime opcode substitution was not recaptured.', 'Version7 table load failed before execution; all reported comparisons use the hashed version9 resource.', 'Interpreter emitted shm_open failure and no-profiler diagnostics; execution still reached return sentinel in all seven cases.']

## Experiment 297

Agent: `/root/oscillator_campaign_300/exp297`; status: completed.

Task: HyperSaw saw-count thresholds: discrete versus fractional voices

Outcome: supported.

Result SHA256: `3dfb45820b10a64bf40983ea7851e4fb229bf91a7b5a5f35d1125e5588c8aca6`

Limits: ['Isolated distribution subroutine only; no live JIT/hardware audio equality claim.', 'Does not validate raw UI density mapping, upstream pitch-dependent density ceiling, density slew or actual renderer scheduling.', 'Only two count thresholds and a ninth-lane half-density point are checked, with one fixed pitch/spread/amplitude/increment.', 'Snapshot and production header are exact hashed inputs; unrelated worktree changes may be concurrent.', 'Interpreter emitted shared-memory/profiler initialization diagnostics but all six routines terminated and agreed.']

## Experiment 298

Agent: `/root/oscillator_campaign_300/exp298`; status: completed.

Task: HyperSaw detune lane ordering uses symmetric pairs versus a centered voice

Outcome: mixed.

Result SHA256: `345c1271873681c87ac9e51a28a0cd673e41724c1b0568daf66956454a8e76f1`

Limits: ['Isolated original runtime-opcode distribution invocation with directed control inputs; no full firmware boot or JIT/audio rendering.', 'No phase-step or period conversion check; pitch ordering is not full rendered parity.', 'Six cases at one base pitch, one nonzero spread, and one amplitude; no universal control-domain claim.', 'Runtime backing-store allocation emitted a diagnostic, but interpreter execution completed and all requested comparisons matched.', 'No tracked files or original snapshots modified.']

## Experiment 299

Agent: `/root/oscillator_campaign_300/exp299`; status: completed.

Task: HyperSaw random initial phase is consumed at node initialization and retained in event state across subsequent blocks, rather than redrawn each block.

Outcome: mixed.

Result SHA256: `a321dfec5f49f08414fee2f5005e902cd1be3c91822fc929201f4404ebe1ebf0`

Limits: ['Offline historical captured hyper0 opcode kernel; current live opcode substitution, hardware and JIT audio not recaptured.', 'Synthetic ABI storage and selected period20123/amplitude0x400000, syncPeriod equal period, otherAmplitude0. No full firmware boot, allocator, note-off/retrigger or poly/unison scheduling experiment.', 'Native arithmetic dispatch deliberately tested a nonzero-flag assumption. Flag1 falsified it; native HyperSawVoice instead uses previousPeriod==0. Exact firmware flag predicate and equivalence of previousPeriod guard to actual firmware lifecycle remain unproven.', 'Synthetic RNG state chosen explicitly, with no captured warm seed fitting; actual global cold bootstrap and inter-node call schedule unvalidated.', 'Interpreter emitted shared-memory/profiler diagnostics but all calls reached return sentinel.']

## Experiment 300

Agent: `/root/oscillator_campaign_300/exp300`; status: completed.

Task: Current native mode dispatch reaches proven grain and HyperSaw component kernels, with resource-dependent fallback and remaining parity limits explicit.

Outcome: supported.

Result SHA256: `b15797dfb3cf56adf6bdd7004ad6f2098426a5419ed26331398b8577e79fbf40`

Limits: ['No render()/MIDI allocation/public setPatch or full audible audio path was executed. Direct private dispatcher state was supplied through a visibility-only copied header.', 'Synthetic wavetable tests wiring and state progression; not decoded waveform parity or actual hardware grain audio.', 'No new original-opcode comparisons, JIT comparisons, control-transition, sync, sub, unison, cache-ownership or full bus/mix parity established.', 'Modes5/6 checked at import only; dynamic grain calls bounded to modes4/7 and source0, HyperSaw bounded to density100/spread50/sub0/sync0.', 'Existing exp290 blended-path mismatch remains unresolved; current test does not diagnose it. Component results are historical evidence with their own captured-program limitations.', 'Resource-free HyperSaw fallback checked internally; public resource setup acceptance was not tested.']
