# Native TI2 Tape saturation audio

The native `canonical_tape_saturation_audio::process` implements the P5BD34
vector body and its conditional P5BD77 prescale. The copied-code catalog contains
51 identities, including P5BD34's actual constructor P5BD28 and 68-word copied
allocation. Both original and authenticated copied addresses dispatch to this
native processor through the threaded FX graph.

The processor reads the live Y34/Y35 drive and gain, Y36/Y37 curve mapping,
Y25/Y26/Y27 vector geometry, current curve samples and caller-owned source and
destination descriptors. It preserves the original signed prefix, conditional
prescale, overlapping read/write schedule, full accumulator transfers and the
physical long-word X/Y scratch at E/F. Pending journal stores are visible to
subsequent reads. It supplies no replacement waveform, normalization, host
smoothing or block-derived control state.

The main loop admits Y26 from 1 through 255 (4 through 512 output words).
The conditional prescale admits Y25 from 1 through 256 (2 through 512 words).
These are explicit API bounds; neither count is inferred from the other.
The main loop requires a valid entry stack with room for its two-word DO frame;
the prescale additionally requires room for the actual nested JSR. Invalid
counts, missing late words, bad addressing, stack exhaustion and journal capacity
failures preserve the caller's registers and complete pending transaction.
Condition flags and full SR remain separately owned.

The original comparison preserves the preceding private candidate's first
256 visits and RNG order, followed by its full 5-length by 10-drive by 4-prefix
by 8-overlap matrix for both original and copied bodies. Original registers and
RAM are independent of the native journal. The copied half also runs through
native graph dispatch. The tested vectors span 4 through 64 words, signed drive
and extension boundaries, signed prefixes, partial overlaps and physical scratch.
Constructor identity and copied length are checked against the original headers.
These are controlled component comparisons, not ordinary playback or full-patch
sonic qualification.

Use the installed pinned DSP Lab environment and authenticated local resources:

```sh
python research/check_canonical_global_frame.py --tape-saturation-audio \
  --force-interpreter --firmware /private/Access-Virus-TI.bin \
  --original-source /private/gearmulator \
  --original-build /private/provenance-verified-interpreter \
  --output /private/fresh-saturation-audio-receipt.json
```

Add `--ubsan --asan` for the sanitized run. The driver requires genuine MMU
mapping and stable reference archives. DSP Lab workspaces remove extracted seeds
and disposable binaries. Only reviewed scalar receipts and hashes are published.

The first sandbox comparison could not create the original shared-memory map
and is invalid evidence. A new native contract fixture initially reversed Y36's
slope and Y37's table base. It then produced an invalid address at drive65535.
The fixture was corrected without changing production DSP; exact replay,
diagnostics and the failed driver/combined runs remain retained separately.

Ordinary Tape playback still uses its approximate wet path. The remaining
resonance/filter nodes, complete-template execution, actual shared globals,
control publication and lifecycle joins remain open, alongside Hard4 and wider
continuous source/output ownership. Complete fallback removal is unfinished.

Optimized and ASan/UBSan original/copy comparisons each pass 3,456 visits and
3,623,992,704 exact RAM/register checks, with 1,728 prescale calls and 3,456 main
loop entries. Counts include unchanged RAM, not independent audio samples.
Corrected native contracts pass in both builds with all 748 injected missing
reads, stack/geometry/mode/capacity and late-graph rollback, pending forwarding
and zero allocations. Fifteen related native regressions pass. Actual CLI,
six source CLI and four extraction cases pass. An inherited CLI expectation
still selected the portable keyfollow default after de65f038; its exact default
comparison now checks the authored eligible case against explicit recovered
keyfollow, while retaining on/off pitch and invalid-profile assertions.

The ordinary renderer remains byte-identical against ab56f2c6 across 15,360,480
bytes in the existing five-rate, four-block-size lifecycle/control probe. This
is compatibility evidence, not TI2 parity or normal saturation activation.
The [scalar receipt](../validation/ti2-native-tape-saturation-audio.json) separates
passing components, retained failed gates, source identities and cleanup.
