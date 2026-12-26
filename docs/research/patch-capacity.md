# Patch complexity and note capacity

Virion retains **16 polyphonic note slots**. A note can have one to eight Unison
synthesis voices; the maximum is therefore **128 synthesis voices**, not a
16-synthesis-voice pool. Mono/legato key modes, the arpeggiator and release tails
also affect actual note occupancy. TI2's 16 multitimbral Parts are a different
concept.
Here a synthesis voice means a Unison lane; a lane can contain several
oscillators or HyperSaw partials. The count is not an executed-operation meter.

The Settings complexity score starts with the inverse of **unrounded**
remaining resource capacity. It multiplies that cost by estimated note
occupancy for a one-second held note plus its AMP release. With a negligible
release, Unison 3 is about ×3 complexity and 33.3% reference capacity. A
one-second release makes that ×6 and 16.7% in the same reference pattern.

The Settings bar fills as estimated reference capacity falls. Its normalized
fill is `1 − 1 / score`, so ×1 leaves it empty, ×2 fills it halfway, and ×8
fills it 87.5%. The percentage describes the reference pattern, while the
note-limit readout shows how many slots the allocator can admit.

Access’s Quickstart, printed pages 41–43, documents a five-level meter and
individual polyphony reductions. Page 42 explains that longer release tails
can make the active voice count stack up. The one-second reference pattern
and reciprocal display are Virion estimates. [Access TI Quickstart](https://www.virus.info/download/199)

| Patch feature | Remaining capacity factor |
| --- | ---: |
| Unison N | 1 / N |
| Any selected Analog filter | 1 / 2 |
| OSC3 enabled, represented by nonzero OSC3 level | 3 / 4 |
| Any selected Wavetable PWM, Complex Grain or Complex Formant generator | 1 / 2 |

Virion applies each feature penalty once per patch and multiplies the factors.
This combination is an explicit **Virion approximation**. Simple Grain and
Simple Formant do not receive the Complex penalty. Unselected advanced-source
metadata does not create a penalty. OSC3's factor uses its level because Virion
does not currently retain an independent live OSC3 Off selector.

With Voice Budget enabled, the allocator floors the full rational expression
`16 × remaining resource capacity` once and admits at least one note. With it
disabled, the hard maximum is 16 notes per bank. A mono patch uses one note
slot and its subsequent notes reuse that slot. Changes to the project policy
apply when host audio next resumes. Lowering the budget through a live patch
edit lets existing notes finish. Later note requests use the established
stealing order. The explicit occupancy APIs are `activePolyphonicNotes()`,
`unisonVoicesPerNote()` and `activeSynthesisVoices()`.

The release estimate uses the recovered AMP coefficient and nominal quiet
level when envelope tables are available. Portable envelopes use their stored
time in seconds. The estimate assumes a full-level note-off and settled
controls. Filter and effect tails have separate lifetimes. The Settings FX
count reflects settled global module admission. Feedback, live modulation,
resource/backend choice, block size and scheduling also affect measured CPU.

The previous integer work heuristic remains available as a diagnostic API. It
no longer determines this capacity estimate or note admission. Historical CPU
reports using that old admission policy remain historical measurements; fewer
admitted notes are not evidence of a faster synthesis kernel.

The generated page order separates OSC and FILTER and places SETTINGS on the
sixth and final function key. Both ARP banks share the ENV/LFO/MATRIX group's
fourth and fifth substeps, preserving all 32 step controls and Q-Link targets.
This avoids relying on an unverified seventh function key. The current layout
still needs device acceptance; the repeated-OSC-visit slowdown is not yet
causally attributed to the native MPC widget lifecycle by the desktop simulator.
