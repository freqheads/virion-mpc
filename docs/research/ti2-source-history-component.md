# Explicit source-history and fine-template components

Round 6 adds a small native source-history cache and a fine-state data template.
They are standalone components. They do not change Engine audio, experimental
profile defaults, presets, MPC parameters or voice allocation. A complete
audible phase/fine driver still needs source admission, output ownership and
the service clock; these components do not infer a tick from a 64-word vector.

`ti2_source_history.hpp` models sixteen five-word entries and a separate
24-bit counter. Lookup selects the greatest strictly positive signed age for
the given key, advances the counter by two, clears the selected age and returns
three payload words. A miss returns no payload; the caller owns the supplier.
Save selects the first strictly smallest signed age below `0x7f0000`, decrements the
counter and stores the key and three words. Unsupported save states reject
atomically. Ties, invalid inputs, signed ages and counter endpoint saturation
have authored tests. Full device-history coverage at extreme ages is unproved.
Independent reviewer 099 executed the actual original MOVE opcode to establish
this expanded short-immediate bound. The initial integer-127 interpretation
was wrong; the eighteen small-age transitions could not distinguish the bounds.
Authored tests cover ages 128 and `0x7effff` as eligible and `0x7f0000` as rejected.
The same reviewer executed sixteen original load/arithmetic/store endpoint
cases and caught a second initial error: counter stores saturate as signed
24-bit words rather than wrapping. Positive and negative saturation tests now
cover the three cases that distinguish those policies. These opcode tests are
separate from the eighteen small-age device transitions.

Investigator 009's three qualified Classic OSC2 original conditions provide
eighteen cache transitions. The C++ component reproduces all 81 words of every
transition. This actual witness covers one program key and entry 0; it does not
establish arbitrary voice stealing, load, CPU1 or a universal save time. Saved
payloads are waveform coordinates and a supplier word. They are separate from
the fine position/derivative, and are saved before the last ten source calls.
Using a native oscillator's final retirement phase as this payload would
conflate distinct lifetimes.

`classicFineTemplate()` gives the fine pair in the loader's initial context 0x50
record. The firmware's explicit X/Y payloads contain the two positive endpoints.
Root reanalysis of investigator 005's independently golden-qualified preboot
capture brackets both writes: the pair changes from zero/zero to max/zero and
then max/max across those loader records. This identifies a data-template
initializer rather than inventing a captured seed. It does not prove how every
other physical context is allocated or copied. Investigator 009 separately
observes this physical context retaining its warm fine pair across nine note
starts and all intervening idle callbacks; it is not a per-note reset value.

A separate operand correction closes an earlier failed component check.
Following the actual register postincrements through753–778 identifies
X(base+28), loaded into Y1, as the drift operand. Y(base+30) is another operand.
Using four times the signed former word as `RawPitchInputs::allocationWord`,
the existing `prepareRawFinePitchWithD` reproduces all 4,674 captured Classic
OSC2 prepared-pitch words from two qualified executions. The previous failed
Y(base+30) assumption remains archived. This validates explicit-input math;
neither an allocation trajectory nor a runtime clock is recovered by this check.

All capture, firmware inspection and provenance mechanisms use DSP Lab. The
new cache is TI-specific synth data policy. Firmware, table payloads, snapshots,
audio and replay fixtures remain private and ignored. These checks establish
bounded component correctness, not full source or preset parity.
