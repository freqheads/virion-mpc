# Classic rhythm-delay integration on current main

The qualified fixed Classic rhythm-delay correction is integrated onto public
main `de65f03806f286707fdb26802e326d6d20890660`. The newer high-Fine/ROM oscillator,
Classic keyfollow and Tape dry-gain work is preserved. The source changes do not
activate either additional free-delay or phase/cycle candidate retained by the
[level investigation](remaining-level-delay-clock.md).

The two merge overlaps were resolved by retaining all current Tape test targets
and the new fixed-delay targets, and preserving Tape's current dry-send guard in
the portable fallback after the fixed Classic delay hook. No oscillator default,
Patch field, parameter ID, binding, gain law or preset asset is replaced.

Thirteen focused native programs pass: Engine, patch update, Effects, bypass,
Expanded FX composition, rhythm-delay stability, Classic delay, routed delay,
word delay, Room, Classic keyfollow, Fine state and oscillator Engine. The fixed
delay component, seventeen-mode runtime and actual four-bank VoiceWorkers tests
also pass optimized and ASan/UBSan builds. These are native source checks, not
an ARM/device deadline or full wrapper qualification. The previously documented
full Engine Thread Matrix failure is not waived or described as passing.

A fresh 600-call comparison compiles both untouched current main and the merged
source. It retains the same 256 EDM plus 44 eligible user-preset occurrences,
eighteen resource hashes, 48 kHz / block 256 / 262,144 frames, stock tempo/Unison/
ARP, notes 48/55/60 at velocity 100, on 65,536 and off 196,608. Exactly six change:
Yesman, BsDo3Notes, Frippz MH, ES Emotion, Omnipeg SV and Boingy HS. All other
294 WAVs are byte-identical. No declared region adds near-rails; both arms have
84,471 full-window near-rail values. The older 84,388 total belongs to the older
source cohort and is not substituted for this new main comparison.

The five earlier full-level improvements remain. ES Emotion's exposed upstream
excess remains recorded, with no added rails. The original stock/control and
word-level evidence remains tied to its earlier acquisition source; this is a
new native integration comparison, not fresh original waveform qualification.
The remaining major clipping and quietness cases are still open.

The [receipt](../validation/classic-delay-main-integration.json) records source,
binary and resource hashes, all checks and failed setup attempts. The
[complete table](../validation/classic-delay-main-integration.csv) retains all
1,200 regional rows. Three setup failures completed zero renders: two incorrect
working-directory arguments to the workspace API and an incomplete baseline
source archive. All failed scopes were removed before the corrected run; no
sound comparison or acceptance threshold was altered.

All six hundred counted renders and their owned baseline/candidate build
workspace completed and were removed. Original resources, presets, firmware,
shared libraries, other worktrees and retained releases remain intact. No
installation, device restart or CPU measurement is part of this integration.
