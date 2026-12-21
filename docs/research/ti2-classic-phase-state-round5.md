# Classic source state and note history, round5

The existing native Classic kernel reproduces the observed warm source
arithmetic. The unresolved phase problem includes initialization and the
state carried between notes. Replacing that state with a retained DDS phase
does not reproduce the measured history response.

This is a bounded investigation of actual EDM bank02-patch033, OSC1, Classic
spectral sine, phase control zero. MIDI note69 is the stimulus; the retained
transpose makes its measured component about220Hz. It is separate from the
512 source selections and88 contrasts in the
[campaign protocol](ti2-functional-phase-round5-protocol.md).

## Warm source arithmetic

Investigator007 captured current source operands, state, work vectors, output
and branch epochs in a fresh original execution. Its instrumented WAV is
identical to a separate untouched golden render. Original, native and observer
processes return0; all116 neutral and54 source/shared controls match executed
readback, with zero reported DSP faults.

The unmodified `ClassicSpectralBlock::render` and `finish` reproduce:

| Warm replay quantity | Exact words |
| --- | ---: |
| Raw source output across2334 blocks |149376 |
| Voice state |79356 |
| Work state |56016 |
| Separate address-state recurrence |9336 |

Strict C++17 and ASan/UBSan replays pass. These are captured-input arithmetic
results, not proof that `Engine` produces the correct cold state or source
scheduling. No kernel correction follows from this result.

Callback-current program words select the coupled path with128 internal
updates and64 stored output words. A passive snapshot initially suggested a
different output-tail branch; the callback epochs rule that inference out.
Post-source register counts alone do not identify the active source branch.

## Distinct persistent state

| Captured field | Established role in this fixture |
| --- | --- |
| X(R0+17), X(R0+1D) | Nested source-event residual coordinates |
| X(R0+1A), Y(R0+20) | Coordinates directly used for waveform lookup |
| X(R5+5) | Additional saved supplier word; full supplier semantics remain open |

Independent recurrences predict all four coordinate words on2334 adjacent
warm blocks. A simpler modulo-only model fails685 blocks and is rejected.
The actual zero-FM deferred refresh changes the second coordinate's recurrence
at an extension event. Mutating either OSC1 coordinate changes all64 output
words in a bounded discriminator; changing the muted OSC2 coordinates changes
their state without changing that block's output.

Investigator006 independently observes the cache saving the lookup
coordinates and supplier word before ten further source callbacks. The live
event residuals continue evolving separately. The next note restores the
earlier cached payload while retaining the later event residuals. A single
normalized DDS phase cannot represent both mechanisms.

## Functional discriminator and rejected prototype

In five fresh readback-verified history conditions, every observer WAV equals
its own untouched golden and every reported DSP fault count is zero:

| First-note intervention | Original later held notes | Current native later held notes |
| --- | --- | --- |
| Gate+1 sample | Unchanged | Unchanged |
| Gate+64 samples | Changed phase relationship | Unchanged |
| Note57 before target69 | Changed phase relationship | Unchanged |
| Note81 before target69 | Changed phase relationship | Unchanged |

A private prototype retaining native DDS phase at voice retirement introduces
about0.460386rad of later-note phase change for gate+1, where the original and
baseline native held output remain unchanged. It is excluded from production.
An improved spectral score does not override this false history response.

Constant cross-engine phase offsets and different literal random sequences
are allowed. These interventions test causal history behavior; they are not
an automatic sonic-fidelity verdict. Cold initialization, supplier ordering,
cache ownership, producer timing and other generators still require evidence.
There is no guessed seed, clock, fitted phase or production guard relaxation.

## Reset and first-block follow-up

Investigator008 qualifies a fresh post-reset/pre-voice-setup observation point
against its untouched golden. The existing reset helper plus the actual
modulation-target writes reproduces all102 voice words at three note starts.
Starting from the observed live state, cache payload, controls and work inputs,
the unchanged setup/render/finish helpers reproduce192 first-block output
words,102 voice words and72 work words; ASan/UBSan replay agrees.

The first cache miss makes three supplier draws, in lookup1, lookup2,
supplier order. The existing `drawSignalWord` arithmetic reproduces those
draws from explicit service state. The two later cache hits restore the
earlier lookup/supplier payload without new draws, retaining distinct live
event residuals. An apparent first-note target-state discrepancy is resolved
by the actual target-store stage, rather than a kernel correction.

This closes a bounded reset/consumer arithmetic question. The required live,
cache, service and control inputs still come from the original observation;
they are not an autonomous initializer derived from a native patch. The fine
derivative initializer, update eligibility and complete global service order
remain unproved. No captured per-preset state is injected into production.
The fresh observer retains all controls, fault, CPU/voice and current-program
qualifications, including the disclosed absence of an individual cleanup-line
print for its additional site. Its acquisition used the original helper
header; a later root edit only clarified the residual-coordinate comment.

The private immutable investigator results are006 SHA256
`2beb7248892fb15d1966b17efa6786240a4d775f5b4ecb3c5548f69c3d9cc3bc`
and007 SHA256
`a8ed3561e3b7c9e06c52ac2123c3f0b042123a3c1a7602d39699c936f4c16591`.
The reset follow-up008 is SHA256
`bcf187e394da706d448065dc7b732e06002915b13d83c18cd16f4b15c3dc9a57`.
Firmware, snapshots, source vectors, private prototype and audio stay local.
