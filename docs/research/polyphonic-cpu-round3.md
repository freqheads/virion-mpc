# Polyphonic CPU investigation, round3

The guarded paired-filter candidate reduces sustained thread CPU by about **10.1%** in the tested stock Unison-4 grain/formant program and **5.3%** in the Unison-8 wavetable/SRC case, with exact same-platform sound compatibility. Other tested paths change little. It is an **experimental candidate**, not a released general fix for CPU spikes. Callback peaks and deadline counts include regressions, so shipping main and the MPC installation remain unchanged.

## What changed

Two independent ordinary recovered integer filter lanes share a coefficient vector for widening multiply/accumulate work. DSP Lab owns the reusable two-lane dot product; Virion retains ties-to-even rounding, saturation, topology and every lane history. Oscillator order/RNG, warmup, envelope/control clocks, pan and summing order remain unchanged. There is no new audio-thread allocation or processing latency.

The experimental build admits this path only on AArch64 NEON at Unison 4–8 with both ordinary recovered filters. Analog, bypass, generic, lower-Unison and other architectures retain the original scalar renderer. `Engine::setPairedFilterProcessing(bool)` is a setup-time override and rejects changes with active AMP voices. No Patch fields, Voice layout, presets, parameter IDs or UI are changed; rebuild Engine consumers after the header/pin change.

## Measured long-play CPU

Headless macOS M2 Pro SDK, seven authored 88-second workloads, fixed host transport 120 BPM, three alternating AB/BA pairs each, serial after fresh UI/DSP/local quiet acknowledgments. Builds and qualification ended before timing. Bounded metadata reads were allowed; this is not a claim that the entire machine was idle. No retries, exclusion, fitted gain or alignment. Each measured output passed the frozen audio checks.

Positive reduction below means less time. Ranges are the minimum and maximum of the three paired **thread CPU** reductions over the complete 88 seconds; they are not confidence intervals.

| Workload | Median CPU reduction | Three-pair range |
| --- | ---: | ---: |
| stock002 | 0.46% | -0.28% to 2.23% |
| stock194 | 0.30% | 0.07% to 0.65% |
| stock185-u4-grain-formant | 10.08% | 8.99% to 10.08% |
| long-release113 | 0.34% | 0.29% to 0.95% |
| wt002-u8-src | 5.30% | 5.10% to 5.73% |
| formant005-u8 | 0.55% | 0.08% to 0.75% |
| hyper018-u8-dense | 0.00% | -0.18% to 1.01% |

The U4 workload improves through early playback, pedal overlap and after-pedal phases by about 10.2–10.4%. Its median per-run worst thread callback improves 15.4%; every pair improves in that workload. The wavetable/SRC workload improves 4.3–6.5% through those phases, with mixed callback extremes.

The independent **ordinary uninstrumented SDK** subset (stock002 and long-release113) improves mean callback load 0.26% overall, while its paired worst-callback statistic worsens 6.80%; both subset case medians worsen in that peak statistic. Its percent-change convention is negative=faster, unlike the positive=faster reductions above.

All observed deadline counts across the three trials are retained:

| Workload | Wall overruns, baseline→candidate | Thread-budget overruns, baseline→candidate |
| --- | ---: | ---: |
| stock002 | 0→0 | 0→0 |
| stock194 | 0→0 | 0→0 |
| stock185-u4-grain-formant | 0→0 | 0→0 |
| long-release113 | 0→0 | 0→0 |
| wt002-u8-src | 0→3 | 0→3 |
| formant005-u8 | 0→2 | 0→1 |
| hyper018-u8-dense | 6→11 | 2→7 |

These are finite desktop observations, not hard real-time bounds. No OS/scheduler cause is assigned to the adverse callbacks. The result supports targeted sustained-load savings; it does not establish a universal spike cure, lower worst-case time or MPC performance. A separate earlier prototype improved high-Unison averages but regressed other paths; its acquisition window and results remain separate.

## Voice lifetime evidence

The actual-wrapper stock census admitted voices and finite nonzero audio for all 256 presets. All naturally retired under the four-chord schedule, with final active/held/releasing/fade/sustain counters zero. Long release overlap is substantial: up to 16 active voices after noteoffs and up to 20.488 seconds before safe retirement. This can keep polyphonic Unison expensive without a leaked voice.

This is a bounded 48 kHz/block 128 stock schedule, not a reproduction of every user MIDI session. It includes 27 active-ARP presets but no active ARP-Hold case; Unison 7/8, longer repeated playing, pedal/automation and device-specific behavior require separate evidence. No general leak or cause of the reported MPC saturation is diagnosed. Voices were not cut early and releases were not shortened.

## Compatibility and remaining limits

- All 256 CLI preset WAVs/import warnings match with original stored tempo.
- All 768 SDK raw Float32 cases match: 256 stock, 256 SRC and 256 dense.
- Seven long SDK cases match PCM16 WAV hashes and Float32 audio-bin scalars; this is not a retained raw Float32 long-file proof.
- Independent original-scalar comparisons cover576 cases/538,560 frames; additional 1,368-case state/admission audit and normal/ASan/UBSan checks pass.
- The maintained 128-case Engine regression covers rounding/saturation, independent histories, voice stealing, sustain/reset, route/Unison transitions and no allocation.
- Native and comparison suites pass. Both native host variants pass 19 checks with the same 1,088 empty-parameter-name warnings and no failures.
- ARM64 and ARM32 libraries compile. These binaries were not executed or timed on hardware; only ARM64 admits pairing. Stack-frame diagnostics are not complete call-chain bounds.

The short 161-tap SRC approximation and fixed-gain missing-LFO prototype remain unpromoted because they introduce adverse audio behavior. No threshold was relaxed to accept them. Exact compatibility of the filter optimization preserves existing Virion/TI2 differences; it is not new all-bank sonic parity.

## Evidence and delivery

Baseline: `d3e7d93ddd74e63bdd2e50486edaf57194bfd857`. Shared runtime pin: `37bac0f92baed862bcf12d641eea78cb0faa24bb`. Consumer and sealed E5 observer are separate installations. The measured Engine SHA is `bd0319044175bf385bae9aa66071bbd5c7cc5e98a552dbeb4434cceaa26afb72`; the subsequently added Makefile regression target and documentation do not change audio source.

Scalar summaries and input hashes are in [the report](polyphonic-cpu-round3.json) and [timing data](polyphonic-cpu-round3-timing.json). [The campaign ledger](polyphonic-cpu-round3-campaign.json) records 100 newly spawned actual investigator identities, excludes the coordinator and does not count followups as new agents. Raw firmware, tables, snapshots and audio remain private.

The recorded measurements above apply to the frozen experimental build. At the
user's subsequent request to merge these results, the integration keeps
`pairedFilterProcessing_` default-OFF on every architecture. The implementation
and evidence can therefore be merged while retaining the shipping scalar
policy. Explicit setup-time enabling remains subject to the AArch64/filter/
Unison guards; enabling that policy by default is a separate decision requiring
targeted qualification. No device install or restart accompanies this merge.

Local implementation commit: `3aff9b3d57d730623fada18bc80d4dc7382c81e3`. All 100 investigator receipts are terminal and hashed. The final independent audit verified all 99 prior receipts plus the public scalar projection. Historical coverage-file gaps and the earlier stale launch-ledger snapshot are declared in the final ledger; archived investigator files were not rewritten. Adding these closeout links/hashes after that review changed metadata only.
