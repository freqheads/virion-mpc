# Native Classic Delay warm tempo nulls

The fixed Classic Delay runtime previously rejected every changed Q16 tempo
after playback started. Some distinct controls produce the same settled TI2
clock word; others produce different clock words but the same delay target
after the original maximum-time halving. Switching those cases to the portable
delay discarded a native reader whose geometry did not change.

The runtime now executes the recovered clock and time producers before leaving
the fixed-reader domain. It admits the edit only when the actual target,
current time and modulation depth stay identical. It keeps the ring, cursor
and both interpolation/filter histories. Send, feedback and Color changes
continue to queue to their original 64-sample boundary. A changed mode or
actual moving-reader target still rejects and retains the no-reentry guard
until reset. No ramp, clock observation or allocation state is invented.

## Evidence

The maintained fractional-tempo reference appends eight tempo pairs across all
17 fixed clocked modes, preserving its earlier cases and RNG order. Optimized
and UBSan runs each pass 136 warm cases: 34 clock-quantization nulls, 15
maximum-time-halving nulls and 87 genuinely changed targets. Admission agrees
with the original P53F50/P50E06/P50E47 words in every case. The appended cohort
passes 1,618,845 exact checks, including the separate native unchanged-tempo
output/ring/history comparison for admitted nulls. These are original target
proofs plus native signal invariance, not a new original full-audio comparison.

The preceding cohort retains its exact counts: 141,020 checks, 260 integer and
2,304 fractional clock cases, 46,152 Tape target words, 21,794 Classic targets
and 20,512 Room targets. Both runs have zero differences and zero reference
faults, with qualified FORCE_INTERPRETER libraries and genuine MMU mappings.

The native integration adds 18 ordinary/Expanded cases: three tempo pairs,
three modes and two profiles, with 41,216 frames per case. It checks nonaligned
edits, multiple edits before a boundary, complete ring/history equality and
nonzero tails after Send becomes zero. Optimized and ASan/UBSan checks pass
with no processing allocations. The existing 17-mode activation, live-control,
copy and rejection cases remain in the same tests.

Seven broader native regressions pass: Effects, bypass, rhythm-delay stability,
patch updates, features, Engine and Classic Delay. A real arm64 generic-editor
VST3 passes all nine CTests, including Steinberg's validator. That bundle has
no TI2 Content and this stage has no separate Pedalboard host smoke or audible
original host-parity claim. No plugin was installed.

The initial synthetic halving fixture used a coefficient of 24. At that
coefficient, 63 to 126 BPM really changes the target from 5,851,440 to 2,925,720;
the production check correctly rejected it at frame 73. The failure, scalar
diagnostic and exact source replay are retained privately. Only the authored
fixture coefficient changed to 48 to exercise a true halving null. No
production guard or acceptance threshold was relaxed.

Replay with `research/check_classic_delay.py --fractional-effect-tempo
--force-interpreter`, the authorized firmware/source/build arguments and a
fresh receipt. Add `--ubsan` for the sanitized run. The ordinary native targets
are `build/ti2_effect_tempo-test` and
`build/ti2_classic_delay_static_runtime-test`. See the
[validation report](../validation/ti2-native-classic-delay-warm-nulls.json)
for source hashes, broader regressions, wrapper qualification and cleanup.

The supported domain remains decoded 48-kHz imported Classic fixed clocked
modes with zero delay modulation and the existing matrix guards. Actual moving
retunes, ordinary Tape wet/Hard4 activation, guarded Room footprints and
source/cache/output scheduling remain unfinished. Complete fallback removal
and full-preset TI2 parity are not established.

The later [moving-reader continuation](ti2-native-classic-delay-retunes.md)
adds genuine mode/tempo retunes when the qualified shared live-rate word is
available. The target-null behavior above remains valid without that binding.
