# Native TI2 resources in the MPC audio path

The comparison CLI already installed the private oscillator and original-wave resources. The MPC wrapper did not. It also built audio/display patches from editable controls only, dropping 61 retained native metadata fields even though program/chunk serialization stored them. A successful CLI render therefore did not establish that the plugin ran those native kernels.

The wrapper now snapshots all 448 native fields and eight macro controls. Automation eligibility, parameter IDs and ordering stay unchanged. Initial programs, program switches and later changes use this same complete snapshot. This fixes transport of existing native settings; it does not prove those settings reproduce firmware semantics.

A valid optional `Content/ti2-oscillators.tables` and `Content/ti2-waves.t2w` pair is parsed before installation at construction. Native resources satisfy the corresponding oscillator-library checks, with actual capabilities and wave IDs still checked by `Engine::setPatch`. Missing/invalid pairs retain the existing host-rate backend. Existing portable resources remain available for fallback and displays.

The SDK host contract specifies 44,100 Hz for MPC. The recovered oscillator backend remains at its validated 48,000 Hz. A causal, streaming, Blackman-windowed sinc output converter bridges these rates; no firmware emulator runs in the audio callback. At 44.1 kHz it declares 120 host samples (about 2.72 ms) of latency through the SDK. At 48 kHz the output is direct and reports zero added latency. MIDI segments use a persistent absolute clock: an event at host frame h is applied before native frame ceil(h*48000/hostRate). Conversion never renders across the next event. Buffers are fixed and host blocks are chunked independently of their announced maximum.

`scripts/build_mpc.py --ti2-oscillators /private/path/oscillators.tables --ti2-waves /private/path/waves.t2w` installs the private pair locally. Both arguments must be supplied together. Optional `--ti2-envelopes`, `--ti2-filters` and `--ti2-arp` select the matching private resource versions explicitly; otherwise the local legacy resource behavior is retained. The resources remain ignored; they are not included in source control. This adds no firmware or recovered numeric tables to the repository.

Validation includes:

- Streaming conversion at 8/44.1/48/96/192 kHz: identical output for blocks 1/37/256, exact one-second native frame counts, 440 Hz pitch/gain/declared-delay checks, stereo alignment, reset and zero allocations. At 44.1 kHz, 20 kHz passband power stays within .02 dB and the 23 kHz rejection test passes.
- Real private oscillator/wave/envelope/filter/arp resources: every one of the 256 imported EDM patches reaches the audible engine with its complete sanitized native settings.
- Resource-backed MPC rendering at 44.1 kHz: identical stereo output for 256/37 host blocks with a note at offset147, no output before the note, finite audible output, no allocations, and 44.1/48/44.1 kHz lifecycle checks.
- Existing legacy MPC adapter regressions remain enabled, independently of private resources.

The complete-patch test compares the MPC path to Virion's importer. It does not compare imported values to the firmware's legacy-preset upgrade rules. The other chat is investigating those rules separately. Grain type UI selection still has its existing limitations; preserving imported grain settings does not recover every edit/control mapping. Full TI2/EDM sound parity, exact modulation units, and hardware MPC CPU/latency measurements remain unfinished. The standalone 48 kHz CLI benchmark excludes this output converter and the plugin display thread.
