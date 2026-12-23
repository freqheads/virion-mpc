# Virion EDM patch fidelity and playback CPU

This campaign began at Virion main `79ce18c8b9a5b7cbe935fda2404d08a6bd3ba2d6`. All 100 individually spawned investigators completed their assignments, including 55 local and 45 delegated investigators. The campaign validated all 200 primary report and result hashes. The [investigator ledger](virion-edm-100-agents.json) records identities and checksums.

## Playback CPU

The selected CPU build preserves all 256 native factory renders byte-for-byte and passes 312 exact MPC SDK audio comparisons. The preceding CPU build preserves all 768 factory profile conditions and eight event cases. The tests exercise both ordinary playback and denser note loads at factory Unison settings. Changes include arpeggiator clock and release scheduling, clearing only previously used Unison lanes on note starts, in-place voice reconstruction during panic, and reuse of equivalent recovered filter coefficients. The final pass skips unused LFO values and inaudible chorus reads while retaining phase, random state, re-enable history and effect tails. TI2 amplitude controls reuse their prepared coefficients until the input controls change.

| Stock 48 kHz, 128 frames, all 256 | First CPU build | Selected CPU build |
| --- | ---: | ---: |
| Median paired mean callback-thread change | −0.28% | −2.55% |
| Median paired p99 callback-thread change | −0.70% | −1.74% |
| Median paired note-on callback-thread change | −5.21% | −5.98% |
| Mean callback-thread time improves | 144/256 | 209/256 |
| Observed audio callbacks per build | 192,000 | 192,000 |
| Observed wall deadline misses, baseline to candidate | 0 to 0 | 0 to 1 |
| Observed thread CPU deadline misses, baseline to candidate | 0 to 0 | 0 to 0 |

The selected V2 wall miss was a 6.222 ms callback with 0.293 ms of callback-thread CPU. A separate 32-frame stress run produced one 0.721 ms wall miss and 0.308 ms of thread CPU. The measured wall gaps have an unresolved cause. The 48 cross-profile observations improved median paired thread CPU by 2.28% for mean and 3.04% for p99. These contrast cases include both 44.1 kHz SRC and 32-frame callbacks with a negotiated 128-frame host block. Each callback has its own time budget.

The separately measured SDK wall pass on the 16-preset V2 subset improves average callback time on 15 presets. Its median paired average change is −3.17%, and its median paired maximum change is +3.68%. That pass uses a different observation scope from the dual-clock trace. The V1 adapter sorted both stock passes by ascending slot despite the requested reverse order for the wall pass. Within-preset A/B order alternated in those passes. All 1,264 V1 captures and 720 V2 captures are retained, including deadline misses and regressions.

All timings are desktop SDK results. The CPU-only builds were timed with byte-identical audio. The Ring mixer changes below were checked in separate factory playback comparisons. MPC hardware timing and listening acceptance remain open.

## Full factory audio

The comparison uses the OsTIrus 2.2.30 direct TI2 core and all 256 unmodified EDM SysEx programs. Both engines receive the same 48 kHz, 256-frame-block notes and timing. The original program controls are independently checked after loading. Both original DSP memory mappings, rate calibrations and fault checks passed. All measurements use raw stereo with no gain or delay fitting. The direct core uses stored tempo. The MPC SDK uses a separate 120 BPM host recipe for CPU measurement.

The Ring Mod mixer applies the wet oscillator product independently of oscillator section volume when the recovered mix and ordinary filters are active and saturation is bypassed. The controlled source panels show that changing section volume leaves the original Ring Mod sidebands at their measured amplitude, even at zero section volume. Older v9/v10 programs use their legacy Ring Mod field in this supported topology. Virion can export their original SysEx bytes. Other filter and saturation modes use the existing mixer. The implementation reuses existing parameters and automation indices.

| Full-bank trial | Spectral improvement | Spectral regression | Exact audio | New clipping cases | New silent cases |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU-only V1 | 0 | 0 | 256 | 0 | 0 |
| CPU-only V2 | 0 | 0 | 256 | 0 | 0 |
| Legacy Ring field alone | 4 | 30 | 222 | 0 | 0 |
| Additive Ring without section independence | 54 | 18 | 184 | 2 | 0 |
| Independent Ring without the topology guard | 57 | 20 | 179 | 2 | 0 |
| Independent Ring in the supported topology | 30 | 8 | 218 | 0 | 0 |
| Recovered filter envelope forced on | 116 | 66 | 74 | 1 | 0 |
| Recovered section gain forced on | 25 | 120 | 111 | 0 | 0 |

The selected Ring cohort has a median paired spectral improvement of 0.815 dB over its 38 changed programs. Level error improves on 28 and worsens on 10. FmPrcKt2BC now plays at −27.95 dBFS RMS against −32.28 dBFS in OsTIrus. It was digitally silent in the baseline. KICK 03 XM has the largest selected spectral regression at 5.10 dB. Its RMS rises 2.74 dB. Those changes and all pre-existing reference/native clipping remain visible in the scalar data.

The broader Ring trials introduce real rail samples on Theory and a near-full-scale cluster on ME LOW. Both use nonzero saturation and are byte-identical in the selected topology. The controlled dry and wet panels do not establish the complete Ring taper or a general saturator headroom law.

The forced recovered filter envelope improves some patches and adds clipping on Opener1 BB. A stricter 15-preset slope experiment, checked with a second note and velocity sequence, still increases second-attack spectral error by 10.05 dB on CHUNK O'. The recovered filter envelope remains opt-in. These results describe the measured note sequences. Audible equivalence would require separate listening tests.

The [bank CSV](virion-edm-100-bank.csv) records all 256 stock timing pairs and full-patch audio metrics. The [scalar report](virion-edm-100-results.json) keeps measured clock scopes, contrast results and deadline records separate.

## Combined-build checks

The combined native renderer matches all 256 qualified Ring mixer WAVs
byte-for-byte. In the actual compact MPC SDK build, 218 factory programs
match baseline Float32 audio exactly and 38 have the declared Ring mixer
change. Both checks found zero newly clipped or newly silent programs.
FmPrcKt2BC also plays in the SDK fixture. KICK 01 XM has no native audio in
the matched-note full-bank fixture. Its OsTIrus reference is audible.

The chorus shortcut also passes the SDK's denormal-mode differential
fixture in the normal and contraction-disabled builds. It covers 1,187,544
stereo frames and 36,420 subnormal input words in each build.

The native suite, focused comparison tests, native and both ARM builds,
SDK validator, saved-state tests, and skin tests passed. Both host profiles
passed all 19 checks. The compact host reported empty names at exactly the
1,439 reserved slots that preserve automation numbering.
