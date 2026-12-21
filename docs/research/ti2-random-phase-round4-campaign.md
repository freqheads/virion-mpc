# Functional generator and random-phase campaign, round4

All 100 actual investigator identities completed their assigned investigations
and produced hashed results. Repeated renders and amendments by the same
identity do not increase that count. The
[campaign ledger](ti2-random-phase-round4-campaign.json) records each identity,
question, chronological stage and final receipt hash. Root independently
rechecked all 100 completed-result hashes after the final investigator finished.

The objective remains functional generator matching: waveform and harmonic
shape, pitch/tracking/tuning, absolute level, phase relationships and evolution,
and grain/formant windows and retrigger behavior. Matching a literal random
sequence or every PCM bit is not required. A growing phase difference or a
different response to idle time cannot automatically be dismissed as a
constant phase offset. No universal numerical pass threshold was invented.

## Protocol and chronology

The final main-based baseline covers all 256 actual upgraded EDM presets, with
OSC1 and OSC2 selected separately: 512 source selections. Other primary-source
balance is at the opposite endpoint; OSC3, sub, noise, ring, FM and sync are
off. The corrected recipe verifies 116 neutral effect/LFO/matrix/envelope
destination controls plus 54 source/shared controls through executed original
current-program readback. The 169 original setters finish before note-on.
Selected generator, wave, shape, tuning, keyfollow and local grain/formant
settings remain the actual preset values unless a paired intervention is
explicitly declared.

LPF1 is low-pass, cutoff 127 and resonance 0, with serial balance 0; amplitude
uses a flat gate. Filter1/VCA/mixer/pan/master/output remain. This is a
practical near-bypass, not removal of those processors or proof that their
coloration can be subtracted from the output.

The campaign evolved while improving that protocol and integrating main:

| Chronological stage | Investigators | Evidence scope |
| --- | ---: | --- |
| Historical111-control recipe or associated audits |43|Archived residual-assignment observations and explicitly bounded component evidence|
| Corrected116-control recipe on the earlier e4 native baseline |18|Corrected captures or audits with their original source/provenance|
| Corrected116-control main187 stage, published DSP Lab69 |39|Main-based investigations and final reviews; reused traces retain their own scope|

These are assignment stages, not100 fresh captures of main. The earlier
111-control recipe omitted independent LFO user assignments; its output
scores are not pooled with the corrected cohort. Current main-based512
baseline records separately verify the corrected controls and frozen native
profile. Investigators can audit an older capture without turning it into a
new capture or changing its source revision.

The audit retains archival gaps: the original versions of six rewritten early
task files (011–015 and 020) were not archived, and investigator001 has no
standalone task file. Four results (018/040/071/080) lack a directly checked
top-level identity key; 016/021 use suffix labels and 023 uses a logical alias.
Their ledger bindings remain explicit rather than silently rewriting those
results. Some assignment records, including021, are retrospective. Fifteen
later-stage ledger entries omit raw cohort metadata; chronology does not
replace execution provenance. These limitations are recorded separately from
the verified final result hashes and current 512-selection baseline.

The main baseline is `187aed7`, including the previously integrated base-pitch
and high-fine fixes. Every current native baseline explicitly enables
keytracking, classic-pitch and high-fine, while resident-wave is off. Normal
application defaults are a separate contract. Shared capture, metrics and
provenance use DSP Lab; the published dependency pin remains
`69c7bc282a66d4b912612fa9d1f7cc004d540882`. Optional research-wheel functional
measurements keep separate provenance. Firmware, extracted resources, raw
traces and audio remain private.

## Implemented result

The reviewed [fine-state components](ti2-fine-state-components.md) add explicit
warm-state arithmetic, the four-word signal-service data recurrence and the
raw fine-pitch frontend. Component replays reproduce 12,420 original
source-pitch/attenuation records, 1,025 state advances, 26 endpoint refreshes
and 1,536 captured successor states. These are bounded explicit-input
component results, not an autonomous state initializer or scheduler.

The new instance-only `--ti2-fine-base 1` option tests the recovered nonlinear
static OSC2 fine component, with the evolving lower-fine operand deliberately
zero. It remains off by default. All 512 source selections retain
their original comparison inputs; no profile is selected by an individual
preset's score.

| Raw spectral comparison | Improve | Regress | Other |
| --- | ---: | ---: | --- |
| Complete render |155|12|345 byte-identical outputs|
| Declared steady window |113|54|335 equal metrics;10 undefined|

Full-render median spectral error decreases 13.137892→10.423557dB;
steady-window median decreases 28.662254→27.075395dB. Native clipping stays 0
and exact-zero outputs stay 24. All 256 OSC1-selected outputs are unchanged.
All 57 reference-clipped conditions, every regression, silence and undefined
metric remain in the reports. These measurements do not establish complete
generator fidelity or listening acceptance.

Final API/CLI replays reproduce all 512 frozen main-profile outputs with the
new option off and all 512 static-trial outputs with it on. Independent
review also compares 2,560 actual-resource old/new high-fine component cases
with identical return values and pitch/attenuation frames. Native, CLI,
comparison, source-packet and actual-resource ASan/UBSan checks pass. The
new helpers add no Patch fields, parameter IDs or resource-format changes.

## What the phase investigations establish

Intrinsic fine-state and oscillator phase history are distinct. A released
physical voice resumes its fine state through sampled dormant contexts;
that bounded observation does not establish panic, prepare or voice-stealing
semantics. Separate phase-history probes show evolved state reused by a
released physical voice without new cache-miss draws. An overlapping note
allocates a different physical voice and draws fresh state. Changing MIDI
note alone does not universally force a new phase draw.

The warm fine calculation must retain fractional products and signed floor
ordering. A coefficient above 0x300000 bypasses the evolving operand; the
condition is a coefficient rule, not a universal raw-knob threshold. Pitch
lookup caches can lag the current frontend word: the observed cached value
must be compared to its actual refresh, not an arbitrary current D value.

Actual wavetable and HyperSaw examples track dominant component frequency
closely while differing in idle or repeated-note waveform behavior. Grain
and formant dominant components can move or switch partials; their largest
spectral peak is not automatically a fundamental-frequency estimate. The
shared pitch frontend does not establish identical window, overlap, phase
or downstream generator behavior.

Initializer provenance, physical source-to-output scheduling, phase-history
reuse/invalidation and mode-specific window behavior remain open. No guessed
seed, extra random tick, blanket note reset, output normalization or fitted
gain/pitch/phase/delay was added. Archived filter-transfer observations from
the residual 111-control cohort do not calibrate the corrected116 cohort.
This round claims neither complete sonic parity nor an MPC package, device
installation or CPU benchmark.
