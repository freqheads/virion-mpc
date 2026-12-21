# Retained fine-pitch followup: 20 investigators

This followup starts from Virion `b497c618f3e2b26937074e81d3efc5cfb5d578a9`.
It investigates TI2 source-state ownership, initialization, live Fine edits and
actual generator consumers. It does not change the synthesis engine or enable
additional autonomous drift modes. The existing Classic OSC2 experiment remains
default OFF.

The results distinguish three mechanisms: a retained per-physical-context fine
pair, cache-dependent phase initialization, and a held per-note value available
through matrix source27. They also distinguish a control's reported target from
the effective coefficient actually consumed by the DSP.

## New findings

| Question | Qualified result | Remaining limits |
| --- | --- | --- |
| Why do initialization draw counts vary? | Six observed cache lookups use the same key across notes69/76 and physical contexts50/82. Eligible saved entries determine miss/hit and three/zero draws; the highest eligible age wins. | General program/channel key mapping, save-event ownership and native phase-coordinate conversion remain open. |
| Does fixed phase bypass the random draws? | Free0 and fixed64 consume identical cold-cache draws. Fixed64 later overwrites the phase coordinates. Fixed64/127 still show the retained fine/D evolution. | These are the named phase controls and fixtures, not every phase/model/load. |
| Which note events initialize the source? | An unused-note velocity-zero event adds no source initialization or extra922 service; the identical positive event does. | This does not settle all ignored events, legato, steals or allocation modes. |
| What consumes the separate initialization-service return? | Two accepted notes join the return to sourceRecord+E, source27's getter, matrix input, and an enabled common-pitch destination:602 active joins. The value stays constant through301 getter calls per note. | The human-readable source label, negative payloads and generalized physical destination scaling are not established. This is a deliberately routed modulation diagnostic. |
| Does retirement follow audible source level? | At fixed release32, reducing source gain changes sampled source data and audio by about16.9dB while quiet/fine/event histories remain identical. Both cases reach the retirement routine at the same producer frame.2,722 product/sign/store and subsequent quiet-writeback joins match. | This is a graph-associated envelope-bound/factor path in the tested patch. It is not a native-envelope threshold rule, a vector-peak detector proof or a universal lifetime. Negative/equality branch behavior is unqualified. |
| Is the retained pair keyed to MIDI pitch? | Physical50 retains the pair through retirement and reuse for69→76→57, matching all417 committed pair/D values of a same-note control. | Source-record/physical associations remain paired; this is not a universal allocator proof. Final retirement timing differs by55 producer frames. |
| Can noise share this state? | NoiseON directly changes the sampled shared region beyond its first four words.75 full64-word calls and prefixes of16 larger512-word calls are checked; every observed changed adjacent service interval contains a noise call. NoiseOFF has255 exact successor-service joins. | The remaining448 words and final output of each512-word call were not sampled. No full512-word or universal-writer claim is made. |
| What happens during live Fine edits? |169 setup setters plus three matched live setters and four matched getters expose129 source admissions. At the actual fine consumer,32 zero-coefficient admissions advance the pair,96 other low admissions advance it, and one high admission freezes it and supplies D0. The next low admission resumes the old pair. | Raw Fine93 readback precedes the high consumer coefficient. Neither an instantaneous raw-value switch nor a fixed32-step/linear/one-pole smoothing law is proved. |

Fine coefficient comparisons apply at the qualified fine-consumer bracket.
The same address can contain a different value at graph return; those readings
are not promoted to the same operand meaning outside that bracket. Live edit
results use a new172-setter/four-getter cohort, not the older constant-control
169-setter protocol.

The observed retirement entry has quiet254, threshold256 and mode2. A later
post-unlink state is not newly qualified by that particular entry callback.
The prior retirement evidence and the new scalar/writeback evidence remain
separate. In particular, this report does not infer an unexecuted equality or
negative-quiet branch case from the positive witness.

## Actual generator handoffs

The new probes follow the effective fine/D value into generator-specific
consumers. They do not treat a changing scratch buffer, an integer increment
alone, or a never-executed instruction address as a carrier proof.

| Selected source | New consumer evidence | Boundary still open |
| --- | --- | --- |
| Ordinary Classic Saw57 / Spectral81 |130 direct stored D commits, with actual source/admission ownership; one callback differs by a producer frame and launch exceptions are retained. | No universal64-frame driver, fixed prefill or PCM epoch. |
| Plain WT, Console KS |130 fine→prepared/advanced→converter→phase/decoder joins;130 exact existing-helper replays including attenuation. Fine50 evolves while the fine0 depth null retains a constant carrier increment. | Cold phase/cache and released/idle/reuse lifetimes. |
| PWM, Heligo |98 fine/prepared/converter groups;6,144 steady carrier-phase words,96 state/drift continuations,98 width results and6,272 shifted-phase words. | Cold initialization, autonomous timing and lifetime. |
| Complex Grain, Wedding |130 phase vectors,8,190 intravector steps and128 warm relatches, plus actual scale/control/window joins. | Simple Grain is not represented as an actual OSC2 preset in this bank; no invented Simple preset is counted. |
| Formant6 / Formant7 |98 supplied pitch/control cases match existing helpers. Complex7 has a complete captured graph with49 phase commits and48 warm relatches. | Simple6's graph lies outside the captured graph span; its full graph chain remains partial. |
| HyperSaw |98 physical admissions feed490 selected-node events and980 period conversions.480 event continuations and12 rebases match the existing helper. Fractional period words change even when integer periods do not. | Cold phase/distribution initialization, common-state ownership, lifetime and universal cadence. |

The plain-WT phase/converter and explicit-input component replay further pass
17,897 checks in each strict and ASan/UBSan run, including8,320 phase samples.
The starting phase is supplied algebraically for that component test; captured
states are never injected into Engine audio. Tests using original captured
operands establish a bounded component relationship, not a new autonomous
lifecycle or end-to-end audio match.

The following is a summary of separately qualified paths, not a claim that all
interventions belong to one unmodified full-patch cohort:

```mermaid
flowchart LR
    N[Accepted source note] --> C[Cache lookup]
    C -->|miss| P[Three phase draws]
    C -->|hit| H[Restore history]
    P --> S[Separate initialization service]
    H --> S
    S --> V[Held per-note value]
    V --> M[Source27 route when enabled]
    M --> O[Pitch destination]
    G[Shared supplier word0] --> F[Retained physical fine pair]
    F --> D[Committed quarter D]
    D --> K[Prepared pitch and generator consumers]
    Q[Envelope-bound and graph factor] --> R[Quiet and retirement path]
    R --> I[Stop admitting source work]
```

## Native model decision

Keep the current runtime scope. Supplied-input and held-note carrier proofs do
not supply missing cold initialization, cache ownership, vector-epoch alignment,
released/idle reuse or retirement adapters. A future advanced-mode integration
also needs an actual attenuation path or a proved full-scale guard, settled
wave controls, and invalidation on effective routing-mask or decoded-library
epoch changes. The current Classic setters cannot simply be reused unchanged
for that extension.

New offline native contract tests pass270,355 checks per strict and sanitizer
run, including velocity-zero ownership, different-note retention, block
partitioning, instance independence and zero render allocations. This is a
finite desktop contract check, not ARM stack, hardware, listening, full-patch
or full-bank qualification.

## Protocol and provenance

All new observers have their own untouched golden captures. Full-WAV equality
is an instrumentation check, not a requirement that TI2 and Virion audio be
bit-identical. Inputs preserve each declared program/control intervention;
current-program readbacks cover116 neutralized-control slots and54 source/shared
slots, with explicit release, gain, route, noise or Fine exceptions where
applicable. Character282 stays Off. Setter times/addresses match within each
condition pair; the three live setters and four getters are separately declared.
All accepted observer data pass code/site, capacity and DSP-fault checks.

The mismatching/overflowing quiet observer and the aborted/faulting source27
attempts are excluded and retained. Additional observer-only runs reuse their
own unchanged golden, remain the same investigator/condition, and are counted
as executions rather than new investigators. Nonexecuting sites, wrong pointer
assumptions and failed analysis assertions remain documented beside corrected
results. No gain, pitch, phase or delay was fitted to make a claim pass.

Capture/provenance uses DSP Lab `69c7bc282a66d4b912612fa9d1f7cc004d540882`;
C++ capture/context uses `333e0b7dbccbe781d5378777154a42330b11c510`.
The separate shared runtime-DSP draft handoff is not installed into these frozen
environments or substituted into this campaign. Firmware, extracted tables,
snapshots and reference audio remain private and ignored. See the adjacent
JSON for the final actual-identity ledger, result hashes and audit outcome.

The campaign has30 declared original conditions and71 original execution
attempts.38 complete observer/golden WAV nulls qualify accepted instrumentation;
the audio-mismatching quiet observer is retained separately. The aborted
source27 golden and its faulting/overflowing observer are also excluded.
These counts do not count an amended observer or repeated input as a new
investigator or a new golden condition.

An installed instruction document changed during the campaign: worker010's
historical Virion SKILL bytes resolve exactly to the immutable baseline copy.
Its historical DSP Lab SKILL hash remains recorded, but those installed bytes
are no longer available. This is an explicit instruction-document provenance
gap; it does not replace or invalidate the independently hashed capture data,
binaries, pinned packages or source evidence. No sealed result was rewritten
to hide the path change.
