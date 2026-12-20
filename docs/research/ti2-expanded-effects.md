# Expanded native effects and TI2 selector recovery

Virion 0.1.6 implements native processors and MPC controls for character/analog
boost, distortion, chorus/flanger, phaser, ring modulation/frequency shifting and
other filter-bank modes, three-band EQ, delay, reverb and Atomizer. **These are
native models; full Virus TI2 audio parity has not been established.**

The two FX tab states expose all 78 native effect controls. Additional filter-bank
controls are contained in the second page's More panel. Predefined choices use
native MPC menus. All 4,226 previous parameter IDs/indices remain stable; 65 native
fields and their UI state were appended. Expanded FX is visibly selectable and
defaults off, preserving the established effect path in existing patches. New
fields load from TI SysEx, but their physical scales are approximate. Original
firmware may also upgrade older patch layouts and supply defaults; direct raw-byte
import does not reproduce every such migration. Enabling
Expanded FX applies the complete new chain; imported patches retain the old chain
until it is explicitly enabled.

## Recovered data

The owned TI2 image yielded four 43-word reverb profiles with nine-word control
curves: **Ambience, Small Room, Large Room, Hall**. Reverb Mode is a separate
selector: Off, Reverb, Feedback 1, Feedback 2. Complete original interpretation of
the 43-word profile and original reverb processing topology remains unproved.
The native processor uses part of the profile to configure a comb/diffuser model;
this is not a port of the complete firmware reverb.

Delay Type has four entries: **Classic, Tape Clocked, Tape Free, Tape Doppler**.
There is no additional independent four-choice algorithm selector established by
this recovery. Classic Delay Mode contains Off, Simple Delay, four Ping Pong
ratios, and these **17 Pattern rhythms**:

1+1, 2+1, 3+1, 4+1, 5+1, 2+3, 2+5, 3+2, 3+3, 3+4, 3+5, 4+3, 4+5, 5+2, 5+3,
5+4, 5+5.

The original 26 shared selector records are extracted along with the reverb
profiles. The native delay uses the selected ratios and pattern counts; original
routing, send law, tape behavior and time interpolation are not fully recovered.

Another 67 labels were checked in the actual firmware control image: seven chorus
types, nine character types, 12 filter-bank types, 26 distortion types, six phaser
stage choices and seven tape ratios. Labels/type selectors are distinct from
named banks of multi-control presets. Additional such banks for each effect have
not been identified; none are fabricated or claimed recovered. Flanging uses the
Classic chorus short delay and feedback controls.

Atomizer provides native loop capture, repeat, reverse, freeze, transpose, gate
and mix over Virion's synth output. Its mode-scaled loop behavior is native;
original external-input processing and MIDI key performance semantics remain
unrecovered. Virion is still an instrument, not an external-input effect plugin.

## Verification

- 384 original-instruction selector cases (all 128 raw values across room type,
  Classic delay mode and reverb mode).
- 62 clean live selector-state captures at 44.1/48 kHz: 54 room/delay and eight
  reverb-mode cases. All reference logs were checked for DSP faults. Reverb mode
  lives in the FX object's separate +0x1B block; its active markers are -1/-2/-3.
  These are selection proofs, not complete algorithm or audio equivalence proofs.
- 173 native effect variant/reset checks, shelf isolation, Atomizer performance,
  rate extremes, resource validation/atomic failure and old/new preset loading.
- AddressSanitizer and UndefinedBehaviorSanitizer pass. They caught a fractional
  delay wrap that could round its index to capacity; a nextafter regression now
  covers that boundary.
- Processing, settings updates and reset allocate no memory. CLI tests establish
  37/256-frame block independence with Expanded FX enabled, and unchanged PCM
  when private effect data is loaded while Expanded FX remains off.
- All 256 EDM presets render byte-identical PCM against main585fd72 with the
  legacy chain: 32,768 frames per patch at 48 kHz, original source/tempo and the
  same fixed resources, note60/velocity100 with halfway note-off. Three selected
  presets also match for 96,000-frame renders. These are regression checks, not
  matches against original TI2 audio. The new chain's parity is unproved.
- Full native/CLI suites, 19 skin checks and native/ARM32/ARM64 builds pass.
  Final host simulation reports 18 passes and zero failures. It warns that
  re-saved chunks differ because dynamic non-parameter UI/visual data changes;
  direct parameter/preset round-trip checks pass. No hardware CPU or on-MPC
  validation claim is made here.

Recovery scripts and the public selector catalog carry provenance. Firmware,
profile words, snapshots and audio stay private/ignored. No emulator is linked
into Virion's native audio engine. Extraction is reproducible with:

```sh
python3 research/extract_effect_presets.py \
  'private/ostirus/Access Virus TI.bin' \
  --output private/ti2-effect-presets/extracted --verification-image
```

`scripts/build_mpc.py` copies the optional private table resource into Content.
Without it, the new processors use native defaults. `render-sequence` accepts
`--ti2-effects resource.tables`; activating the new chain remains a saved patch
setting (`effects.expanded`). The resource loader rejects malformed or partial
data atomically. No private profile words are included in the public report.
