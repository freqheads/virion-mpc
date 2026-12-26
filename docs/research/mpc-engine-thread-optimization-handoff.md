# Virion engine and Unison optimization handoff

This patch combines the accepted work against Virion main at
0f59e698440480f6e96d757b19e52e1b5f2518e1. The earlier Unison-only bundle at
bb9deb6 contains the last DSP change alone. Use the full patch on the original
base, or the companion incremental diff if that bundle is already applied.

## Default behavior

- Engine Thread and adaptive polyphony start on. Automatic voice stealing
  remains active. Engine Workers starts at one, with two and four selectable
  under Settings. Compatible voice banks share a stereo effects bus.
  The upper limits are 16, 32 and 64 polyphonic notes respectively, subject
  to the patch budget. Those are admission limits. They do not guarantee
  glitch-free playback at those counts.
- With 32-frame callbacks, adaptive playback starts at 96 frames. At 44.1 kHz
  that is 2.18 ms of engine delay, with a 256-frame (5.80 ms) recovery cap.
  Other configured blocks through 128 frames start two blocks behind.
  Larger configured blocks use fixed delay. Output rate conversion and
  the device can add latency.
- A late worker can cause up to two callback periods of waiting, followed by
  silence for unavailable samples. The worker can still advance synthesis
  and MIDI while discarding expired audio. The 64-slot request queue is
  independent of the playback-age cap. Audio-only overflow preserves held
  notes. If the queue fills and loses MIDI, a safety reset prevents stuck notes.
- With one worker and a 32-frame block, the callback can render one due block
  when the engine is available. This applies to eligible unison-off sine
  patches with both filters bypassed. Patch loads and resets remain worker
  operations.
- Four-worker short spans can render compatible banks inline with the
  coordinator when the admitted synthesis budget is at most 64 voices.
  Globally coupled patches use a single bank.
- The portable Classic oscillator and lowpass24 specialization selects itself
  once per render segment. The eligible patch uses Classic for both main
  oscillators and lowpass24 for both filters, with native TI oscillator and
  filter resources absent. The optimized path skips redundant work at the
  ordinary Classic sine endpoint and retains independent oscillator phase,
  filter histories and mix order.

## How the configuration was chosen

The main paced runs used one instance of the Linux MPC SDK host at 44.1 kHz
and 32-frame callbacks, a period of about 0.726 ms. Early studies also ran
256-frame callbacks. We compared a fixed 16-synthesis-voice workload against
expanded per-bank capacity. With Unison off, 16 notes use 16 synthesis voices.
With Unison 8, two notes use 16 synthesis voices. More process CPU can mean
more cores are in use. It needs to be read alongside delivery and note
residency. The worker-count and voice-cap runs showed mixed timing results,
so one worker remains the default.

Tracing separated work waiting in the worker queue from work actively
rendering. Coalescing expired requests and discarding expired PCM helped the
worker recover without discarding MIDI. Synchronous callback rendering
eliminated internal worker gaps in its test, with more execution overruns.
Large fixed buffers improved some trials but their engine latency alone
exceeded the 10 ms target.

Warpline's documented policy starts two host blocks behind, waits for late
audio, inserts silence when necessary and can keep late samples for
subsequent callbacks. We tested that policy in Virion and added a tighter
256-frame playback-age bound. The initial implementation rejected work at
eight queued blocks and reset voices on rejection. We removed that early
cutoff while retaining bounded playback delay. In the rerun, adaptive
playback held every note in 12 of 12 trials with zero rejections. The earlier
version held every note in 9 of 12. The forced-stall tests also exercised
note-on and note-off from an expired audio block and audio-only overflow.

Shorter waits, enqueue signals, publication wakes and CPU pinning were
tested against controls. Screening sometimes favored a shorter wait.
Independent confirmation did not establish it as a better default. The
96-frame startup lead improved both missing audio and overruns in its
confirmation. Single-block callback rendering improved the light sine
workloads, while Unison 8 had more overruns in the broad rescue experiment.
That led to the narrower production eligibility. Unison profiling then
targeted the portable Classic oscillator and generic filter. Pan caching
and narrower render variants did not show a consistent gain. The final
dispatch was moved to the render boundary after a broad fast path slowed
some sine workloads.

## Key comparisons

Each row compares policies within the same experiment. These rows use
different run lengths and sometimes different workloads. Counts cannot
be added across studies as though they were one run.

| Comparison | Callbacks per policy | Missing audio, before to after | Execution overruns, before to after |
|---|---:|---:|---:|
| Fixed 256 to Warpline-policy prototype | 41,340 | 704 to 34 | 88 to 196 |
| Fixed 256 to adaptive with full request queue | 41,340 | 526 to 98 | 85 to 244 |
| Two-period yield to three-quarter-period yield, confirmation | 57,876 | 41 to 201 | 176 to 176 |
| 64-frame to 96-frame startup, confirmation | 57,876 | 69 to 48 | 241 to 192 |
| Worker only to selective callback rescue, eligible sine patches | 19,292 | 55 to 9 | 118 to 94 |
| Classic lowpass24, Unison 1, final DSP specialization | 12,400 | 9 to 9 | 55 to 81 |
| Classic lowpass24, Unison 4, final DSP specialization | 12,400 | 17 to 5 | 59 to 34 |
| Classic lowpass24, Unison 8, final DSP specialization | 12,400 | 13 to 9 | 55 to 49 |

In the final Classic host comparison, Unison 1, 4 and 8 used 16, four and
two notes respectively, for 16 synthesis voices each. Median per-run mean
worker times changed from 158.4 to 122.1 µs, 102.9 to 70.5 µs, and 109.7 to
63.0 µs. All runs kept the admitted notes and rejected zero requests.
The standalone final dispatch matched 24 stereo PCM cases byte for byte.
The sine bend control at Unison 8 was 3.5% slower in that direct-engine run.

A missing-audio callback contains unavailable samples. An execution overrun
runs longer than the nominal period. A nominal late finish can also include
the host waking late. These counters can overlap. A late return containing
complete audio can sound different from a buffer with missing samples.
The final patch has no measured end-to-end latency, hardware underrun rate
or audible dropout rate on an MPC. The goal of zero misses remains open.

## Rechecking the patch

Run the focused MPC adapter tests, DSP tests and skin tests with a compatible
MPC Plugin SDK and the repository's DSP Lab headers. The historical Linux run
used GCC 14.2.0, SDK 0e1866d2bb7d7527b4a1bde532aa754516bd0544 and DSP Lab
f0ea53cee4b6d337cccb13ffe4402716fb00cd16. The unpaced host check is a
correctness check. It is separate from the paced experiments.

The companion benchmark archive contains the reports, raw CSVs and selected
local runners. Earlier reports describe experimental configurations at that
stage. Some runners require an earlier experimental source snapshot or a
frozen comparison build. See the archive README for the distinction between
collected data and rerunnable checks.

[Warpline engine thread source](https://github.com/CLVRK3/warpline-mpc/blob/main/src/Warpline.cpp#L964-L1033)
