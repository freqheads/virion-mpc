# Patch complexity and note capacity

Virion has **16 polyphonic note slots per active engine bank**. Compatible
polyphonic patches can use 1, 2, or 4 banks with Engine Thread enabled. Each
additional bank contributes 16 slots before Voice Budget applies the patch's
penalties. A synthesis voice is one Unison lane. A note uses one to eight lanes,
and each lane can contain several oscillators or HyperSaw partials. TI2's 16
multitimbral Parts are a separate concept.

Settings uses the inverse of **unrounded** remaining reference capacity as its
complexity score. Unison 3 is ×3 complexity and 33.3% reference capacity, even
though flooring a 16-note reference gives five admitted notes. It is not ×3.2.

The Settings bar fills as reference capacity falls: its normalized fill is
`1 − remaining capacity`. For example, 100% capacity leaves the bar empty,
50% fills it halfway, and 12.5% (two of sixteen reference notes) fills it
87.5%. The adjacent reciprocal score is respectively ×1, ×2 and ×8. The
capacity percentage and admitted note count remain separate readouts; the bar
is an estimated patch-complexity indicator rather than measured CPU usage.

Access's [TI Quickstart](https://www.virus.info/download/199), printed pages
41–43, documents a five-level complexity meter and individual polyphony
reductions. It does not publish the complete allocation formula or five-level
thresholds. Virion therefore labels its own reciprocal score and reference
capacity rather than inventing official TI2 meter levels.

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

Voice Budget defaults to On. The allocator floors `16 × remaining capacity`
once per bank and admits at least one note per bank. For example, with Unison 8
and no other penalties, 1, 2, or 4 workers allow 2, 4, or 8 notes respectively,
using 16, 32, or 64 synthesis voices. With Voice Budget disabled, each bank
allows up to 16 notes regardless of Unison. Mono/legato and other patches with
coupled note histories use a single bank. Worker and Voice Budget settings
apply when host audio next resumes. If a live Unison increase exceeds the hard
lane limit, excess notes retire immediately in the established stealing order.
Each retired note fades from its last stereo sample without processing more
synthesis lanes. Changes to the other patch penalties only affect new note
admission. The compatibility API `activeVoices()` counts notes. The explicit APIs are
`activePolyphonicNotes()`, `unisonVoicesPerNote()` and `activeSynthesisVoices()`.

The separate Settings FX count describes settled, unmodulated global module
admission. It is not multiplied by Unison or note count. Access gives no numeric
per-effect capacity factor to insert here. Long releases, feedback, modulation,
resource/backend choice, block size and scheduling still require measurement.
Even a one-note patch can exceed its buffer budget.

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
