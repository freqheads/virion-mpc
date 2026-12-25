# Shared filtering and adaptive polyphony on the MPC plugin

Historical measurement: this report used the earlier work-unit allocator.
The current [note-capacity policy](patch-capacity.md) supersedes that admission
formula. Do not transfer its note limits or CPU figures to the new policy.

**Shared Unison Filter** sums the panned lanes before one filter chain per stereo channel and note. Each lane keeps its oscillators, phase and pan. Normalization happens before drive, so the nonlinear Analog ladder can sound different. Virion already shares amplitude and filter envelopes, per-note modulation, oscillator tables, and compatible oscillator controls across lanes.

**Adaptive Polyphony** scores each patch in relative work units based on source modes, modulation, lanes, and filter paths. It applies the cap when admitting new notes, keeps existing notes sounding after a cap decrease, and spreads subsequent 16-sample control updates after each note's initial update. It leaves inexpensive patches at 16 notes. The score has no dependency on host wall time. The benchmark CLI reports the score, estimated cap, active voices, and process CPU time.

**Engine Thread**, **NEON Voice Batching**, **Shared Unison Filter**, and **Adaptive Polyphony** default to On. Projects retain their explicitly saved settings. The worker reports a fixed output delay and can leave samples silent when it misses that delay. The benchmark selected both tested filter and voice-budget settings explicitly for each run.

## Measurement

The timed host was the MPC SDK 1.2 simulator with Linux thread CPU timing, wall callback timing, real-time pacing, and a counter for wholly silent blocks. The plugin was built with GCC 14.2 at `-O2` on Linux x86-64 (Xeon Platinum 8573C). DSP Lab used Virion's pin `567bd58a2ed590b79abbea3cfca752ad74a2e2ac`. The 44.1 kHz workloads ran for 2.5 seconds at 32 or 128 frames with 0.25 seconds before the callback statistics. Test inputs were sustained or repeated clusters of simultaneous MIDI note-ons, each at velocity 100. The Analog workload used Analog 4 and LP24, Unison 8, cutoffs of 2,800/3,900 Hz, and authored synthetic filter tables. The timed patch uses native synthesis and generated filter tables. The simulator ran Virion’s production worker queue and render transport. Worker-mode comparisons omit the Engine Thread setting from the state and check the resulting 256-sample host latency, so the new default selects the render path.

## Paced SDK host with Engine Thread On

All 36 runs reported 256 samples of host latency, or 5.80 ms at 44.1 kHz. CPU seconds are process-wide over a 2.5-second render, including the worker. Callback p99 and CPU seconds are medians across runs. The highest callback is the maximum over all runs in the row. Silent callbacks count fully silent buffers after warmup. There were 774 measured callbacks per run at 128 frames and 3,100 at 32 frames.

| Workload | Frames | Shared filter | Adaptive | CPU seconds | p99 callback (µs) | Highest callback (µs) | Silent callbacks per run |
| --- | ---: | --- | --- | ---: | ---: | ---: | --- |
| 16 held Analog notes | 128 | Off | Off | 1.908 | 84.4 | 6890.4 | 104, 45, 63 |
| 16 held Analog notes | 128 | On | Off | 0.994 | 99.5 | 3967.7 | 0, 0, 0 |
| 16 held Analog notes | 128 | Off | On | 0.508 | 179.1 | 3771.0 | 2, 0, 0 |
| 16 held Analog notes | 128 | On | On | 0.587 | 320.9 | 7517.5 | 6, 4, 0 |
| 8 held Analog notes | 128 | Off | Off | 1.045 | 153.3 | 7732.2 | 0, 14, 1 |
| 8 held Analog notes | 128 | On | Off | 0.660 | 85.9 | 1481.8 | 0, 0, 0 |
| 16 held Analog notes | 32 | Off | Off | 1.732 | 156.0 | 7227.3 | 56, 935 |
| 16 held Analog notes | 32 | On | Off | 1.105 | 121.6 | 3308.6 | 69, 0 |
| 16 held Analog notes | 32 | Off | On | 0.612 | 142.1 | 11454.9 | 0, 25 |
| 16 held Analog notes | 32 | On | On | 0.682 | 141.1 | 2188.3 | 0, 0 |
| Repeated Analog note-ons | 128 | Off | Off | 1.890 | 99.9 | 2842.7 | 19, 97, 34 |
| Repeated Analog note-ons | 128 | On | On | 0.587 | 239.1 | 6490.3 | 1, 1, 1 |
| 16 held classic notes | 128 | Off | Off | 0.441 | 132.9 | 2395.0 | 0, 0 |
| 16 held classic notes | 128 | Off | On | 0.448 | 117.2 | 2568.7 | 0, 0 |

At 128 frames, shared filtering alone cut median process CPU by 47.9% in the 16-note Analog workload and yielded zero fully silent callbacks in all three runs. The per-lane baseline had 45 to 104 fully silent callbacks per run. The callback p99 moved from 84 to 99 µs. Callback peak behavior varied by workload.

Adaptive mode allowed fewer notes in the heavy fixtures. Its CPU figures include that polyphony tradeoff. At 32 frames, both settings together delivered output in all measured callbacks in the two held-note runs. Other settings still had occasional or sustained gaps. These measurements reflect this x86 host and its scheduler.

Per-run timing records follow. The process and callback clocks include different work. The callback may return while the worker is busy or has missed its output deadline.

```csv
workload,frames,shared,adaptive,cpu_seconds,p99_wall_us,p999_wall_us,max_wall_us,silent_callbacks
analog-held,128,0,0,1.875482,354.524,6890.383,6890.383,104
analog-held,128,1,0,1.098398,430.656,3967.676,3967.676,0
analog-held,128,0,1,0.508233,393.587,3771.005,3771.005,2
analog-held,128,1,1,0.586504,320.938,3768.231,3768.231,6
analog-held,128,1,1,0.594389,331.481,7517.516,7517.516,4
analog-held,128,0,1,0.510151,179.096,3309.187,3309.187,0
analog-held,128,1,0,0.945912,25.706,120.592,120.592,0
analog-held,128,0,0,1.908139,80.189,542.37,542.37,45
analog-held,128,0,0,2.002450,84.424,2062.231,2062.231,63
analog-held,128,1,0,0.993849,99.48,848.301,848.301,0
analog-held,128,0,1,0.478905,107.63,367.489,367.489,0
analog-held,128,1,1,0.577351,171.738,190.722,190.722,0
analog-8-held,128,0,0,0.999045,60.805,287.16,287.16,0
analog-8-held,128,1,0,0.666595,85.916,1481.824,1481.824,0
analog-8-held,128,1,0,0.660230,171.458,740.016,740.016,0
analog-8-held,128,0,0,1.056254,237.797,7732.181,7732.181,14
analog-8-held,128,0,0,1.044740,153.264,1910.364,1910.364,1
analog-8-held,128,1,0,0.636565,40.989,451.268,451.268,0
analog-held,32,0,0,1.921281,115.286,1181.314,2388.151,56
analog-held,32,1,0,1.132660,73.794,1137.314,1329.936,69
analog-held,32,0,1,0.606233,168.566,1110.788,2153.135,0
analog-held,32,1,1,0.676366,114.588,1633.679,1908.278,0
analog-held,32,1,1,0.686654,167.526,1160.416,2188.343,0
analog-held,32,0,1,0.618311,115.563,2242.532,11454.882,25
analog-held,32,1,0,1.077649,169.403,1585.356,3308.635,0
analog-held,32,0,0,1.542877,196.71,2542.533,7227.335,935
analog-retrigger,128,0,0,1.793634,218.799,890.469,890.469,19
analog-retrigger,128,1,1,0.586517,239.093,2427.893,2427.893,1
analog-retrigger,128,1,1,0.598311,379.8,6490.317,6490.317,1
analog-retrigger,128,0,0,1.889807,99.862,2842.726,2842.726,97
analog-retrigger,128,0,0,1.977397,33.055,1264.936,1264.936,34
analog-retrigger,128,1,1,0.573087,179.943,1433.221,1433.221,1
light-held,128,0,0,0.447505,96.43,2395.026,2395.026,0
light-held,128,0,1,0.454166,64.634,2568.695,2568.695,0
light-held,128,0,1,0.441496,169.708,1990.748,1990.748,0
light-held,128,0,0,0.435209,169.309,901.348,901.348,0
```

Benchmark plugin SHA-256 was `164e6fc84c26db6602d80b74ae2694163ff2e3e23571621213bce8dc1ccec9ea`. The later unpaced SDK-test override affects the build smoke test only. The paced protocol leaves it unset.

## Direct DSP control

These separate runs use `build/benchmark` on the same host. The authored Analog patch requests 16 sustained notes, Unison 8, and 128-frame blocks. The table reports the median process CPU over three trials after one second of sounding warmup. The benchmark excludes the host and render worker, so it isolates the cost of the DSP feature.

| Shared filter | Adaptive budget | Patch score | Active notes | CPU as % of one core |
| --- | --- | ---: | ---: | ---: |
| Off | Off | 148 | 16 | 109.0 |
| On | Off | 64 | 16 | 49.5 |
| Off | On | 148 | 2 | 14.4 |
| On | On | 64 | 6 | 19.2 |

The shared filter lowers steady DSP CPU by 54.6% at 16 notes. The two budget modes render fewer notes, and the shared mode allows six instead of two on this fixture.

## Coverage of the earlier CPU work

- Wavetable preparation, sharing of oscillator control data and envelopes, fixed audio storage, and shared post-mix effects are already present in the tested engine. Each detuned lane still needs its own oscillator phase to preserve beating.
- Shared filtering cuts repeated filter work. Adaptive polyphony sets a cost-based cap and spreads control ticks. The existing Analog ladder's two substeps remain active.
- ARM64 NEON batching remains available in its existing eligible filter path. Shared filtering uses the scalar path. The x86 host cannot measure ARM64 SIMD performance.
- The package preview step needs the private factory preset resources, which were absent. This session built and ran the native MPC plugin in the SDK simulator. A resource-complete package and MPC hardware measurements remain pending.

## Correctness

The native DSP control with shared filtering and adaptive polyphony disabled matched `c1f1e6119478dc6c206c32a482832e2f4336379a` byte for byte for 470,160 bytes of stereo float PCM across 18 authored cases at 44.1 and 48 kHz. Cases included serial, parallel and serial-6 routing, classic/Analog/bypass filtering, held Unison edits and releases. SHA-256 of both outputs was `ee8d3f412921bceca1a6a0e8b7e0ad085fb87201d8530ed3d10c85ce08e48d02`. Engine tests check block-size independence, stereo spread, the linear reference, nonlinear response, note limits, live edits, and zero processing allocations. Native wavetable preparation and interpolation, oscillator stacking, the worker's reported latency, aligned worker PCM, queue recovery, unpaced simulator playback, and project settings persistence passed their targeted tests. ASan and UBSan passed for the engine tests with LeakSanitizer disabled for the sandbox. The existing compact-host ARP zero-velocity assertion also fails on the original revision in this fixture.
