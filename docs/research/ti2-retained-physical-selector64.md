# Retaining TI2 OSC3 Slave state with spectral selector 64

The `--retained-selector64` comparison uses the original P4FD21 receiver
to select OSC2's spectral definition 64, then runs four consecutive P4F946
Slave visits in each authored scene. The native `canonical_memory::Owner`
starts from one private comparison image per scene. The original and native
paths then carry their own physical, expanded, and instruction-template
state across visits. The original 2,048-case source comparison also runs
as a control.

The second visit finds when a live interpolation would read an external
word below the Classic atlas. For each such case, the test uses one
unpublished native trial to record the expected output without the edit.
It then edits that same word through the Y alias on each side. The original
and native vectors and all physical RAM match after the edited visit.
Restoring the original word through the native P alias also restores the
X/Y contents without resetting the source phase or histories. This test is
separate from the earlier contrast that independently restored the original
pre-visit state to control phase while replaying a one-word intervention.

Run from the pinned DSP Lab environment with the authenticated local firmware
and the matching debugger-off FORCE_INTERPRETER archives.

```sh
python research/check_canonical_third_source.py --retained-selector64 \
  --firmware /path/to/local/TI2.bin --original-source /path/to/gearmulator \
  --original-build /path/to/reference-build --output /path/to/private/receipt.json
```

Repeat with `--ubsan` and a fresh receipt. This is a direct source-kernel
comparison. The fixture does not replace the cold boot, loaded parameter
catalog, note activation, or the retained host voice-graph schedule.
