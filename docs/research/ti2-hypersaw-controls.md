# TI2 HyperSaw working-control recovery

The native advanced-oscillator density/spread control boundary now has an exact
standalone implementation and firmware differential checks. **HyperSaw audio
remains unimplemented:** this component is intentionally not connected to the
native saw fallback. A control conversion alone cannot reproduce its sound.

The firmware is the user's Downloads TI2 image, SHA-256
`8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.
Actual instruction execution verifies all 128 raw settings of density setter
`$04FC50` and spread setter `$04FC5F`, both using helper `$0001B9`. Their stored
control coordinate is `raw * 66052`, with raw 127 becoming `$7FFFFC`; it is not
an unchanged parameter byte or a host pulse-width percentage.

The mode-dependent consumer `$05671F–$056735` combines the expanded base with
signed modulation products. Density retains both product fractions, clears a
negative accumulator and limits the transferred working word at X:`$0566B3`.
Spread retains three products and a signed base through the final transfer to
X:`$0566B4`. Saturation and negative fractional-floor behavior are preserved.

The original portable implementation is
`include/virion/ti2_oscillator_controls.hpp`. A standalone differential driver
verifies **256 raw setter words and 32,768 randomized control pairs / 65,536
output words** against execution of the identified actual firmware instructions.
No recovered tables are required for this arithmetic. Fixed signed 24-bit
operands are the stated input domain; synthetic tests cover endpoint expansion,
negative fractional products, negative-density clamp and both saturation limits.
The kernel tests pass AddressSanitizer and UndefinedBehaviorSanitizer.

Fresh live interpreter traces explicitly select TI2 and oscillator mode 286=1.
Four probes cover density/spread pairs `(0,0)`, `(127,0)`, `(127,64)` and
`(127,127)`. All **128 live working-control pairs** match the native component.
These traces also verify reachability from internal `$0008AC` through `$0566C6`
to the identified consumer. The inspection header was copied privately; the
original checkout/accessor was not modified. Numeric provenance and source/trace
hashes are in [ti2-hypersaw-controls.json](ti2-hypersaw-controls.json).

This is a bounded input boundary for further oscillator reconstruction. The
surrounding firmware includes graph descriptions and generated dispatch data;
linear disassembly of opcode-looking data does not establish executed sample
code. Saw count, fractional-density weighting, detune distribution, phase state,
normalization and band limiting still need actual consumer/state/sample evidence.
No generic supersaw was substituted for those missing laws. The native importer
continues its explicit unsupported-mode warning, and full EDM parity remains
unfinished. Full-interpreter initialization emits out-of-range diagnostics, so
these captured component checks do not establish whole-device/hardware parity.

Generate the private verification image from the local loader stream and run
the optional reference driver:

```sh
python3 research/extract_oscillator_controls_program.py \
  private/firmware-analysis/private/vti_2/command.words \
  private/oscillator-control-program.words
build/reference/ti2-oscillator-controls-check \
  private/oscillator-control-program.words
```

The image contains private verification instructions and is never loaded by the
native renderer. Firmware, program images, private traces and audio stay local.
