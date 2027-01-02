# Retained physical RAM for TI2 source visits

The `--physical-source-owner` comparison repeats the existing original
Classic/Wavetable and gain fixture with `canonical_memory::Owner` on the native
side. A single comparison-only image is initialized from the prepared
reference at the original relocated graph entry. Subsequent native visits
read and publish only that owner. The original continues independently. The
original array-backed comparison runs in the same binary as a control.

The fixture verifies eight 64-frame source visits and four gain successors.
The same resident ROM wave and both original source bodies are active. The
test explicitly arms the Wavetable graph before its first and third visits
without reseeding the Y4A/Y4B pair. The pair advances on those visits, stays
fixed on the next two unarmed visits, and the live phase moves on all four.
The test authoring touches the graph's initialization flag directly. It is
independent of the host MIDI or boot scheduler.

The second Wavetable visit first hides one actual sample read from the native
selector's resident table, after the source phase and table-selection stages
have staged writes. The failure preserves the full input RAM, the existing
journal entry, and the result sentinel. The real visit then proceeds on the
same owner with that read available. All comparisons cover the complete
physical P/X/Y image, with the external banks sharing one backing store.
The intercepted native source calls and their journal publications allocate
no heap memory.

Run the reference comparison with the pinned DSP Lab environment, matching
debugger-off FORCE_INTERPRETER archives and the authenticated local firmware.

```sh
python research/check_canonical_compiled_work.py --physical-source-owner \
  --firmware /path/to/local/TI2.bin --original-source /path/to/gearmulator \
  --original-build /path/to/reference-build --output /path/to/private/receipt.json
```

Repeat with `--ubsan` and a fresh receipt. This fixture verifies the shared RAM
boundary for the tested source and gain visits. Production hookup still needs
cold initialization, live-wave cache timing and MIDI-to-host scheduling.
The [OSC3 selector-64 replay](ti2-retained-physical-selector64.md) checks the
mutable oscillator read separately.
