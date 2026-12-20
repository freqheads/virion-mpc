# Bounded original runtime observation

A private NOP→DEBUG tap now observes real instruction-boundary state using the existing pinned JIT. The JIT flushes registers for its debugger callback; the tool explicitly invalidates the changed program address. No shared firmware file, reference binary, source header or library is modified. This is an **instrumented private process**, not an unmodified/read-only original reference.

At4FC9D, two callbacks per DSP expose the original raw36 coefficient immediately before storage. All eight captured coefficients across raw32/16 and48/80 match the independently checked original setter result. At4F7E7,65/129 actual callbacks expose bounded memory before that function's high-pass loop;64 records per case are retained. The complete role of this function in the source/filter graph is not yet established.

Both short active-note fixtures preserve byte-identical golden WAVs:4096frames/block256 at note69 and8192frames/block64 at note76, with different section-volume edits. The observer and golden logs have zero DSP faults. The [numeric report](ti2-live-runtime-taps.json) records hashes, current contexts and limits. Raw state, buffers, audio and program captures remain private.

The first attempt omitted JIT invalidation and saw zero callbacks; its output-null was insufficient and it remains rejected as runtime evidence. A separate ADE candidate also had zero callbacks and is not evidence of the live filter path.

This root tooling work is excluded from the100-agent count. Fresh presets/tap locations require their own active-audio null, code-context and timing validation. The host-call marker is not an exact output-sample timestamp, and this tool does not establish TI2/native audio equivalence.
