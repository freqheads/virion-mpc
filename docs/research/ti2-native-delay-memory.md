# Native TI2 delay allocation, memory and clock controls

The native canonical graph can now execute the delay constructor, clear,
writer, fractional reader and capacity/clock/ratio nodes against live canonical
RAM. The typed Tape processor also preserves the original single-bank descriptor
and high-delay reader behavior. Ordinary imported Clocked Tape uses the
recovered target calculation in the qualified clock domain. Its wet path still
uses Virion's existing delay and feedback processors.

## Clocked target in ordinary playback

For ordinary imported Clocked Tape at 44.1 or 48 kHz and whole BPM 63–190,
Virion computes the settled original tempo word using P53F50/P53F62 and the
shared DSP Lab divider. Both stereo clock targets use the P5C48D fixed-point
transfer, including signed 24-bit saturation. Both the ordinary and
modulation-routed Delay paths read these targets. The qualified change concerns
the Q7 coordinate before the original reader. Allocation, retune, feedback and
return on the ordinary wet path remain open.

The independent original witness compared 3,840 P5C48D targets at each sample
rate, including the nine exposed choices, four additional internal rows and
above-cap controls. The final native clock header matches all 256 original
tempo words and all 2,304 original targets for the exposed choices. The released
V3 resource's 48 kHz tempo words also agree across all 128 tempos. No preset
fields or parameter ranges changed, and the clock calculation needs no extra
resource. Native regressions exercise profile and rate transitions, tempo edits,
and the first stereo arrivals in the ordinary and modulation-routed paths.
Other rates, fractional/out-of-range tempo and native-authored or comparison
profiles retain their original Virion time calculation.

The later [fractional effect-tempo stage](ti2-native-fractional-effect-tempo.md)
extends this initial clocked target domain to fractional 63–190 BPM through
the recovered Q16 receiver. It also removes fractional-tempo substitution from
native Room targets and cold fixed Classic activation. Existing integer
resource rows and the earlier frozen comparison cohorts remain preserved.

## Free and Doppler base timing

Ordinary and modulation-routed imported Tape Free and Doppler use their
original stereo Time receiver at 44.1 and 48 kHz. The receiver applies the
original full-Time Q7 cap, the seven stereo ratio pairs, and the 196-sample
minimum on each tap. The renderer feeds smoothed edits and Time modulation
into the same receiver at fractional coordinates, so these changes preserve
the ratio. Tape Time remains active when the preset retains a Classic Delay
Clock. Cold routed Doppler initializes both taps from the recovered target.
The warm reader movement, Wow, and remaining wet algorithms still rely on
the existing renderer pending the retained graph integration.

The original instruction checks cover 1,792 combinations of rate, authored
Time, and Ratio. They include controls passed through the MPC SDK's normalized
parameter round trip. Ordinary and routed playback reach the first integer
sample of the original Q7 target in all 64 static impulse cases. All 64 stored
Classic Clock contrasts null. Targeted playback checks also cover a tiny
Time offset, a larger offset with a 1:4 ratio, and the minimum and cap. A
separate original receiver check adds 924 fractional cases under three
host anchors, including the raw-zero carrier and both ends of the Time range.
All three anchors reproduce the corresponding stereo targets exactly.

## Retained Tape sample visits

The native Tape graph now exposes its 64-word original visit as begin, sample
steps and finish. It reads the delayed vectors before consuming the current
input vector, so each current stereo return is available on its sample. The
visit accumulates the mono send, then applies the original activity and quiet
gates, saturation, Color filter, and physical-ring writes. The caller must
treat the returns and state as provisional until the visit finishes; discarding
an incomplete visit cannot publish its ring writes or clear.

The split visits matched the authentic compiled Clocked, Free and Doppler
wrappers across 144 retuned vectors and 18,432 stereo output words. Both
allocated banks, their cursors, activity and shared RNG matched on every visit.
In 12 separate checked-null and zero-Mix visits, the original skipped the
effects and preserved all 1,536 current stereo words in the aliased buffers.
The native word-output path now preserves those current words as well.
This qualifies the signed-word Tape boundary. Ordinary MIDI playback still
requires a continuous producer for its signed insert words, original control
cadence and allocation lifecycle before it can select the complete Tape graph.

## Retained program controls

The word-output runtime can now bind a Tape graph to its executing program's
ten published control words. The controls and the borrowed Tape heap must
come from the same physical DSP. Each visit reads the current X/Y/P aliases
and validates the selector. Tests cover missing controls, a second DSP with
the same addresses, and a conflicting diagnostic snapshot. The separate
snapshot input remains available for independent comparisons.

Settled snapshots at 44.1 and 48 kHz verified 200 original control receiver
words and eight allocation transitions. A selector edit updates the pending
program while older held-note graphs keep their original history and advancing
delay cursors. A new note opens the new program's allocation. Zero Mix can
leave an existing allocation active. These observations establish ownership
for the retained path. Four further runs crossed 44.1 and 48 kHz with raw
Feedback 0 and 112. With the successor note held and no further edits, both
banks advanced through the predecessor's note-off and the next 4,096- and
16,384-frame render chunks. The predecessor was gone by the snapshot after
the following 65,536-frame chunk, while the successor kept advancing. These
snapshots bound retirement for the tested programs. Determining its exact
trigger requires a finer trace of the live program scheduler.

## Native ownership

`ti2_canonical_delay_construction.hpp` owns P5C3EA, threaded P5C3DE and clear
P5C38D. Its allocations use the existing P5C422 and P53B71 native allocators,
the actual free table and X1F02 chain. MAIN Raw511 delegates to the same
constructor. A genuine checked-null bank allocation remains the original
firmware result; no descriptor, successful allocation or cleared heap is invented.
The second allocation retains its original unchecked continuation.

P5C3EA writes only descriptor words 0–4 for a single bank. Words 5–7 retain
actual heap contents. `Allocation::valid` now checks their bank geometry only
when word 4 actually names a second bank; signed24 validation remains required
for every supplied word. Full clear visits retain the CPU/caller and previous
control gates, both actual bank ranges, neighboring cells and ordered stores.
Caller journals must accommodate the complete clear or the transaction rejects.

The writer shares the existing MAIN prefetch implementation with an explicit
cursor-publication order. Tape P5C30D publishes its cursor after each bank's
stores; MAIN P5C34A advances and publishes before them. Both preserve the two
prefetched tail words and actual M-register restoration.

`ti2_canonical_fractional_delay.hpp` owns P5C1D3's null, constant and varying
readers, including complete data/address results, previous delay/output words,
X0E and Y34/35 scratch, and physical source/output aliases. The arithmetic uses
the maintained DSP Lab transfer, addressing and fixed-point mechanisms.

`ti2_canonical_delay_controls.hpp` owns P5C3C1 capacity production, P5C48D tempo
clock lookup and P5C4B3 ratio lookup. They read the actual Y45, X1F75 and current
Y-table words. No host milliseconds, reciprocal-rate estimate or guessed clock
curve supplies those inputs.

The six added bodies are registered in the authenticated copied-code catalog
and threaded dispatcher. The existing Engine canonical-FX API reaches them
without an external accepting callback. Unknown words, modes, code identities,
late continuations and insufficient journal capacity reject atomically. Complete
SR/CCR, asynchronous peripheral timing and ordinary host activation remain
separate owners.

## Corrected high-delay reader

A new directed cohort reproduced a mismatch in the existing typed Tape reader.
At P5C1EA, a previous delay at or above the second-bank threshold loads the bank
pointer into A, replacing the delay delta. If that pointer is zero, the original
selects the constant reader even when the requested target changed. The typed
path previously kept the varying reader. It now takes the original branch,
still publishing the new target history. Its retune scratch remains untouched
on that constant path.

This correction is independently exercised in the typed component and the native
full-register reader. The original random cohort retains its sample/RNG order.
The untouched-descriptor and high-delay cohorts are additional invocations,
with exact comparisons and no gain, alignment or threshold adjustment.

## Qualification

The [scalar receipt](../validation/ti2-native-delay-memory.json) records the final
qualified source hashes, retained failures and cleanup. The native comparison
uses the authenticated FORCE_INTERPRETER reference and genuine MMU mapping,
independent native/original RAM and register states, and real caller/loop state.
Copied original bodies are written through the reference DSP's program-write
API so previously executed instruction-cache entries are invalidated.

| Native cohort | Visits | Exact RAM/register checks |
| --- | ---: | ---: |
| Constructor and retained allocation | 288 | 301,998,816 |
| One/two-bank clear and gates | 192 | 201,332,544 |
| Tape writer, wrap, prefix and aliases | 96 | 100,666,272 |
| Fractional reader, 4–64 words, both retune directions | 384 | 402,665,088 |
| Capacity, tempo clock and ratio controls | 384 | 402,665,088 |

These counts are dominated by complete RAM comparisons; they are not counts of
independent audio samples or full-preset parity cases. MAIN Raw511's separate
576-scenario original cohort has 603,997,056 exact checks. The typed Tape gate
retains its original, untouched-descriptor and high-delay cohorts, each with
674,349,056 checks, including 3,072 graph vectors, 2,048 memory cases and 65,536
control contexts. Native contracts check late rollback, copied ownership,
registry dispatch and zero processing allocations.

Run `research/check_canonical_global_frame.py --delay-construction
--force-interpreter` with the local firmware, original source/build and a fresh
output receipt. Add `--ubsan --asan` for the sanitizer build. The typed gate is
`research/check_tape_delay_word.py --force-interpreter` with the same inputs and
optional sanitizer flags. `research/check_canonical_graph_nodes.py
--main-raw511 --force-interpreter --ubsan` retains the separate MAIN regression.
No private firmware, tables, snapshots or audio are committed.

The remaining Tape work includes its other scalar/filter/nested-selector nodes,
uncut compiled-template execution, actual graph/global/control lifetime joins,
and ordinary wrapper activation. Source, Hard4 and the broader continuous
startup/cache/voice/output ownership remain part of the all-fallback request.

## Combined integration checks

The recovered delay stage is merged with main `f097bbd1`. The native gate
completed in two stages on identical production headers: the first full
`make all test` compiled 346 targets and completed C++ execution, then failed
in the imported CLI resource fixture. The corrected fixtures explicitly
provide public synthetic oscillator mixing/output-highpass tables. The
independent two-rate Character routing and legacy section-gain opt-in probes
keep their declared isolated input/mixer scope. A fresh CLI rebuild, complete
CLI suite and all remaining Python recipes (73 unit tests) pass. The missing-EQ
negative control includes oscillator resources so each admission guard is
checked independently. The original failed make is retained as a failed run.

The actual MPC SDK native library builds and passes host MIDI audio, finite
output, parameter sweeps, exact state/chunk recall and no-clipping checks.
Twenty-five combined SDK operations pass, including 49 skin tests. One preset
browser matching-row delivery predicate failed. Three focused replays with
the same predicate pass; failure-only diagnostics were added, with no UI
runtime change. The first failure remains unresolved intermittent evidence,
so the full SDK run is not represented as clean. All owned workspaces were
removed after retaining scalar reports and replay provenance. ARM, hardware,
desktop VST3 and full TI2 audio parity remain separate qualification.

## Whole-preset follow-up

The three Factory EDM presets with active Tape Free or Doppler were replayed
with the same verified 0.1.46 resources before and after the stereo Time
change. The original OsTIrus captures passed the archived source, control,
event, and audio checks. All six native renders completed.

SW_HseChrd improved by 2.27 dB in attack spectral error and 2.55 dB in
sustain spectral error. Its tail level moved 1.55 dB farther below the
reference, and its 88 near-rail attack samples persisted. Disabling only
the recovered Tape Time receiver reproduced the previous native WAV
exactly, isolating the change to the Time path. The remaining wet
processing and upstream gain require separate controls. The other two
presets and their full-window metrics remain in the private receipt.
