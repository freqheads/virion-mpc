# Bounded TI2 effect Send comparison profile

The optional `Engine::setTI2EffectSends(true)` profile replaces the expanded
Classic Delay and Reverb mode 1 linear return blend with the identified TI2
Send coefficient curve. It requires a validated envelope resource, changes no
Patch fields or MPC parameter IDs, and is **off by default**. Tape delay,
Reverb modes 2/3 and the legacy effects branch retain their existing processing.

For the native renderer, supply the normal resources and
`--ti2-envelopes /path/to/private.tables --ti2-effect-sends 1`. Enable expanded
effects in the input native preset. Neither this option nor an envelope table
turns expanded effects on automatically. Change the instance option with no
active notes; it is not saved in presets or MPC project state.

The native helper matches all 256 original integer setter wet/dry pairs: 128
Classic Delay settings and 128 Reverb settings under the declared ordinary-SR
input convention. Seven additional original accumulator diagnostics identified
the limiting transfer before interpolation fractions are discarded. The curve
reuses the existing envelope sustain table. No new firmware data is embedded.
Fractional host coordinates interpolate integer knots as a native policy.

Six new Classic Delay and four new Reverb captures used one fixed-phase actual
EDM Sine source, the practical near-bypass filter, a flat amplitude gate and
disabled other processors. Every capture verified the executed version-12
current program, all 512 payload bytes, all 180/179 declared controls, zero DSP
faults and exactly two successful MMU initializations. Zero-Send repeats match
exactly. These are bounded interventions, not the 256-program full-patch bank.

Independent recovered coefficients predict the original intermediate-Send
outputs from original Send 0/127 captures with about 0.4–0.6 micro-unit RMS
error. This supports the gain law in this fixture. It does not uniquely prove
input versus return placement in a linear processor, original gain-ramp cadence,
nonlinear feedback topology or all effect modes. The native profile explicitly
uses return placement and retains its existing processing histories.

At Delay Send 96, the original early-region dry change is about -0.275765 dB;
the profile reproduces it, while the prior native blend gives -12.2488 dB.
At 127, the original has a small **negative** dry contribution near -30.1032 dB;
the prior native blend removes that contribution. This endpoint must not be
replaced with a positive floor or silently forced to zero.

Same-recipe raw, offset-zero full-output spectral errors improve for Delay
Send 64/96/127 and Reverb Send 64. Delay Send 32 and Reverb Send 127 regress;
some tail and held-envelope measures also regress. No fitting, normalization,
post-render gain correction, clipping exclusion or per-preset selection was
used. All twenty native renders are finite and unclipped, and both repeat pairs
remain exact. Reverb wet output still differs substantially from TI2.

This is a comparison option, not a completed TI2 delay/reverb port or a default
sound change. Other investigators found unresolved chorus/phaser coupling,
distortion Quality, EQ/comb control mappings and Atomizer input/performance
dependencies. Metadata and static dispatch findings were not promoted to DSP
corrections without audio/consumer qualification.

Private acquisition, component traces, failures and scalar reports remain in
`private/cpu-fx-20/`; firmware, extracted tables and audio are not published.
