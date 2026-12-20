# Reject successful reference processes with DSP faults

A legacy trace executable returned success while emitting millions of
`DSP 56300 ERROR:` diagnostics. Its apparent cutoff results disagreed with a
fresh clean JIT capture. Those legacy captures were rejected; they did not justify
any production DSP change.

Reference calibration, volume calibration and bank rendering now scan their
completed logs for the known emulator fault marker before accepting audio.
A zero process exit code and plausible waveform are insufficient when the
emulator reports a fault. Clean log hashes and zero-fault status are recorded.
When new manifests carry these records, native comparisons verify both log
contents and recorded hashes before measuring audio. Older cached manifests
remain compatible and are not retroactively declared diagnostic-clean.

Regression tests exercise exit0 plus DSP faults, rejection before audio reading
or new-manifest creation, changed calibration/render logs, and clean log handling.
Fresh pinned-reference calibration at44.1/48kHz passes with zero faults and the
same measured frequencies as before. The reference binary is unchanged. This
check detects the known marker; it does not prove freedom from every possible
emulation or instrumentation error.
