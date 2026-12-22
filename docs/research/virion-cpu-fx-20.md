# Virion CPU and effects campaign

The 20-investigator campaign produced seven default-sound-preserving CPU changes and a separate, default-OFF TI2 Send comparison profile. The final main-based build preserves the recent UI and live-AMP work; no Patch fields or MPC parameter definitions changed.

Across 32 fixed SDK-plugin workloads and 320 serial, counterbalanced trials, median average callback load changed by -4.32%. Average-load medians improved in 28/32 workloads; four minimal workloads regressed by up to 1.34%. These are desktop measurements, not an MPC overload fix or a hardware performance qualification.

The median change in each trial's maximum callback was -1.53%; 23/32 workload medians improved and nine regressed, with the largest regression 4.03%. Maxima remain sensitive to scheduling. All observations and ranges are in the accompanying JSON.

## Implemented CPU work

- Design lane-invariant filter coefficients once per voice control tick, preserving lane histories and analog dither order.
- Hoist three unchanged source pitch multipliers out of the unison loop.
- Remove a redundant route guard after active-route compaction.
- Reuse a control vector only after every smoother is exactly settled, and only within its current render call.
- Construct reset Voice state in place at note allocation, preserving tails and all initialization.
- Cache settings-only effects coefficients and the exact observed legacy-drive normalization.
- Memoize the last recovered oscillator-mix integer coordinate within one render call.

No voice/unison limits, quality settings, arithmetic approximations, envelope lifetimes or RNG/state advancement were reduced. New cache fields are implementation state, not preset or parameter fields.

## Sound and integration gates

Final comparisons against main `66d9a963` are exact under production and contraction-OFF arithmetic: 108 authored contexts plus all 256 actual EDM programs in two declared profiles, including block changes and note-off tails. Each policy compares 10,622,016 authored bytes and 33,562,628 bank bytes, including PCM and small activity/profile metadata.

A separate recovered fine/drift probe preserves 5,831,964 PCM/state bytes per production, contraction-OFF and ASan/UBSan run. It includes fine-zero/ordinary/high regimes, block 1/37/256, release retirement, retained reattacks, idle service, overlap invalidation, bend, panic and prepare. Independent live-AMP and rapid-effects-update tests preserve output and report no callback allocations.

All 32 built-plugin host workloads preserve 23,577,600 raw float PCM bytes exactly. Every official timing trial additionally retains the qualified peak/RMS/clipping/frame/latency values. No fitting or gain/delay/phase alignment is used.

Native, ARM32 and ARM64 builds, SDK validation, full adapter/private-resource/SRC checks, 14 selected native skin/static-panel checks and all 19 SDK host checks pass. The existing filter-preview test assumed a single edit would still count as motion after 120ms of callbacks. Its test-only repair sustains real edits while testing A/B ordering; immutable snapshots, hidden-bank ownership and final Detail assertions remain. Baseline and candidate both pass that fixture. No UI worker behavior changed.

Compile-only stack frames for note allocation fall from 29,464 to 272 bytes on ARM32 and 29,472 to 352 on ARM64. Panic frames remain unchanged at 29,400/29,600 bytes. Render/update frames increase modestly; complete per-method values are retained in JSON. Frame sizes alone do not prove total call-stack headroom or hardware execution.

## Timing cohort

Existing, unmodified SDK Renderer timing surrounds `processReplacing`. Queued MIDI and patch work consumed there are included; host parameter delivery, event packing, setup and optional verification capture are outside. Main runs are two seconds after 0.25 seconds of no-note warmup. Editor/graph demand is not opened.

The 24 held cases cover 1/8/16 notes, 1/8 unison, 32/128-frame blocks and 44.1/48kHz. Eight stress cases add bursts/steals, moving expanded effects, per-voice mix modulation and moving legacy drive. The 44.1kHz plugin SRC path is included. These authored CPU recipes are distinct from the all-256 EDM compatibility bank and all TI2 fidelity scores.

Both other Virion chats explicitly acknowledged a quiet window. Five AB/BA pairs per workload ran serially with frozen binary/resource hashes. The CPU-brand query returned empty; the machine/platform are recorded without borrowing an identifier from earlier campaigns.

| Workload | Average load change | Median maximum-callback change |
| --- | ---: | ---: |
| held-n1-u1-b32-r44100 | +0.63% | -1.22% |
| held-n1-u8-b32-r44100 | -2.84% | -1.23% |
| held-n8-u1-b32-r44100 | -0.62% | +1.77% |
| held-n8-u8-b32-r44100 | -4.37% | -0.00% |
| held-n16-u1-b32-r44100 | -0.86% | +0.45% |
| held-n16-u8-b32-r44100 | -4.73% | -2.37% |
| held-n1-u1-b128-r44100 | +0.01% | +0.47% |
| held-n1-u8-b128-r44100 | -3.07% | -6.18% |
| held-n8-u1-b128-r44100 | -0.58% | -1.33% |
| held-n8-u8-b128-r44100 | -4.57% | +0.23% |
| held-n16-u1-b128-r44100 | -4.57% | -1.72% |
| held-n16-u8-b128-r44100 | -5.13% | -8.03% |
| held-n1-u1-b32-r48000 | +1.34% | +4.03% |
| held-n1-u8-b32-r48000 | -3.32% | -9.10% |
| held-n8-u1-b32-r48000 | -0.20% | -7.44% |
| held-n8-u8-b32-r48000 | -4.75% | -4.82% |
| held-n16-u1-b32-r48000 | -1.75% | +1.21% |
| held-n16-u8-b32-r48000 | -4.76% | -5.42% |
| held-n1-u1-b128-r48000 | +0.99% | -0.88% |
| held-n1-u8-b128-r48000 | -4.13% | -6.74% |
| held-n8-u1-b128-r48000 | -0.67% | +0.62% |
| held-n8-u8-b128-r48000 | -5.03% | -3.95% |
| held-n16-u1-b128-r48000 | -1.40% | -0.99% |
| held-n16-u8-b128-r48000 | -4.89% | +0.84% |
| burst-n16-u8-b32-r44100 | -4.90% | -7.25% |
| burst-n16-u8-b128-r48000 | -4.74% | -6.69% |
| moving-fx-n8-u8-b32-r44100 | -7.02% | -6.75% |
| moving-fx-n8-u8-b128-r48000 | -6.61% | -6.36% |
| moving-mix-n16-u8-b32-r44100 | -4.27% | -5.00% |
| moving-mix-n16-u8-b128-r48000 | -4.53% | -0.86% |
| legacy-drive-n8-u8-b32-r44100 | -6.07% | -7.62% |
| legacy-drive-n8-u8-b128-r48000 | -4.93% | +0.00% |

## Effects work

The [Send profile report](ti2-effect-send-profile.md) describes the scoped implementation and regressions. All 256 original component wet/dry pairs match. Ten fresh original captures verify full current-program readback and strict DSP/MMU diagnostics. Twenty native before/after renders show improved early Delay Send behavior and several lower full-output errors, alongside tail and whole-output regressions. All twenty effects renders replay byte-identically after integration onto current main; missing-resource and out-of-range CLI options reject without creating output. The profile stays OFF. Chorus/phaser coupling, distortion Quality, EQ/comb mappings and Atomizer input/performance dependencies remain unresolved; static metadata was not turned into guessed DSP.

All 10 CPU and 10 effects investigators have unique task/result receipts. Followups retained the same identities. Firmware, tables, raw traces and audio remain private and ignored; public artifacts contain scalar evidence and hashes. This campaign has not installed or restarted the MPC, merged public main or pushed a branch.
