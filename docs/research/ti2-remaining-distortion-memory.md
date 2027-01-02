# Remaining distortion memory observations

The extended read-only TI2 observer confirms a real live-state dependency in
Hard4's outer lookup neighborhood. It does not change production resource masks
or remove another fallback. Soft2/Medium3's complete immutable rows remain a
separate, qualified native playback implementation.

At48kHz,18 fresh authored cases select Light1/Hard4/Wave Shaper6, Drive0/64/127
and OSC1 Shape raw17=0/127. Each uses MIDI65 velocity100,256-frame blocks and
163840 rendered frames. Both DSPs are read through their existing thread queue
40960 frames after the initial49152-frame readback, during the held note. This
is a current-state observation, not an exact-instruction tap.

The untouched golden renderer, the newly compiled uninstrumented renderer and
the observer renderer first produce identical calibration PCM. For every case,
observer-off and observer-on audio hashes then match exactly. Both complete
512-byte initial/final current-program readbacks match the authored controls.
All captures have two genuine MMU mappings and zero emulator faults. Generated
code dumps, binaries and audio are removed; private scalar/protocol receipts and
required lookup observations remain local for the next recovery stage.

| Region | Cells | Observed result across both DSPs and all cases |
| --- | ---: | --- |
| Wave aperture40042..40143 |258|All words match loader values; no observed variation|
| Reachable Wave Shaper pair region40082..40102 |129|All words match loader values; no observed variation|
| Light outer4535B..4545A |256|No observed variation;34 words are absent from loader stores|
| Hard outer45C63..45D62 |256|18 cells vary across the captured cases/cores;19 populated loader cells differ from at least one live value;197 cells have no loader store|

Ten Hard-neighborhood cells vary within the active core0 across the cohort;
core1 remains constant. The varying addresses fall in the live voice-template
region beginning45C80. Existing native startup code initializes those templates,
but startup alone cannot supply their later voice/control history in ordinary
playback. A static loader or single captured Hard curve cannot replace that
owner. Light's34 loader-absent cells likewise require an actual initialization
and ownership explanation; observed zeroes must not become guessed fill data.

Wave Shaper's reachable region is inside the existing decoded sine atlas. The
observation narrows the next ownership investigation but does not prove universal
immutability or authorize unmasking the entire wave aperture. Source/cache writes
and the actual shared atlas owner must be reconciled before ordinary activation.
The original signed wrapped coordinate must be retained, without clipping it to
an assumed central curve.

The unchanged command interface without the new flag also passes its original
PCM-neutral calibration. Three initial harness failures are retained separately:
the old golden CLI lacked the final-readback argument, the added default link
initially lacked its archive working directory, and run_case rejected a cwd
keyword. None of those attempts supplies a passing control observation. All owned
scratch and generated dumps from failed and successful attempts are removed.

Reproduce with the pinned DSP Lab environment:

```sh
python comparison/distortion_globals_probe.py --curve-neighborhoods \
  --output /private/path/fresh-observation
```

The [scalar receipt](../validation/ti2-remaining-distortion-memory.json) retains
source and evidence hashes, exact-PCM/readback gates, address counts and failed
attempts. It contains no extracted lookup values. Engine-wide fallback removal
remains incomplete.

## Native lookup from the retained physical owner

The explicit signed-word graph can now run Hard with the executing DSP's
canonical memory owner. P0B62's two lookup addresses use the same signed
coordinate and fixed-point interpolation as the existing native kernel. The
current physical contents take effect even when the original graph reads
through another alias. If a reached live word is missing, the complete
word-output transaction rejects without changing audio or graph histories.

Optimized and UBSan runs against the original P506DE each matched 524,288
words across 4,096 stereo vectors, including 73,333 samples that reached the
mutable neighbor region. Both DSP memory images received independent authored
neighbor edits before each vector. Native integration tests check the real
word-output order, a missing reached word despite a complete legacy snapshot,
live alias edits, and allocation-free processing. The initial synthetic test
never reached a mutable word. An explicit higher-drive synthetic fixture
exercises that branch while retaining the original-resource comparison.

Use `research/check_distortion_classic_word.py --hard-live` to reproduce this
restricted original comparison. Ordinary Hard playback still needs the
retained physical source and voice-template owners before it can use this
path.
