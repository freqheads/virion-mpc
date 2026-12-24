# Bounded TI2 effect Send comparison profile

Imported TI presets use the identified TI2 Send curve for the ordinary
Classic Delay mode 1 return when the envelope resource is available. Delay
taps, feedback, and mix smoothing use the existing native algorithms.
Tape delay and selective legacy TI delay routing retain their return laws.

The explicit `Engine::setTI2EffectSends(true)` comparison override also
applies the curve to expanded Classic Delay and expanded Reverb mode 1.
Passing `false` restores the previous weights for all paths. The setting
changes no Patch fields or MPC parameter IDs.

For default playback, supply the normal resources and
`--ti2-envelopes /path/to/private.tables`. Add `--ti2-effect-sends 0` for the
previous weights or `--ti2-effect-sends 1` to include the expanded comparison
paths. Set the instance override with no active notes. Presets and MPC project
state carry no override.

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

Other investigators found unresolved chorus/phaser coupling, distortion
Quality, EQ/comb control mappings and Atomizer input/performance dependencies.
The delay and reverb topology remains approximate.

Private acquisition, component traces, failures and scalar reports remain in
`private/cpu-fx-20/`; firmware, extracted tables and audio are not published.

In the later all-256 test of the ordinary legacy return, disabling the option
preserved all 256 WAVs byte for byte. Enabling it changed 57 programs. Spectral
error fell in 42 and rose in 15. Elevate improved from 14.73 to 11.68 dB.
Clipping increased in ten programs, including six without clips in the
previous comparison. The full-bank and distortion-only results quantify the
remaining headroom differences. [EDM sonic fidelity report](edm-sonic-parity-100.md)
