# Experimental retained OSC2 fine drift

Virion now has an opt-in native model of the retained lower-fine state found in
TI2 source processing. This is intrinsic pitch evolution with LFO and matrix
routes neutralized. It is evidence of a source mechanism, not proof of a named
analog/VCO-emulation feature or complete oscillator parity.

The implementation reuses `ti2_signal_words.hpp`,
`ti2_classic_fine_state.hpp` and `prepareRawFinePitchWithD`. The new
`ti2_fine_supplier.hpp` and `ti2_fine_runtime.hpp` own explicit supplier state,
a retained physical fine pair, and separate relative clocks. The Engine owns
their lifetime. No firmware interpreter, captured trajectory, injected warm
state, fitted pitch/seed or new Patch/MPC parameter is used in native audio.

## Recovered behavior

Qualified original captures establish a shared service every 64 relative
source frames and an eligible physical fine admission every 64 frames in the
tested singleton Classic 48 kHz path. The live cadence fixtures use CPU0,
physical context0x50, Classic Pulse, note69, 48 kHz and block256; other loads,
DSPs and generator modes do not inherit that live timing qualification. Their exact absolute PCM epoch is not
required for functional modeling. The native render loop drives both clocks
per source frame; the existing 16-sample parameter refresh does not drive them.

The per-context position and derivative survive reattacks and idle gaps.
Idle shared services continue without advancing the dormant physical pair.
An eligible admission advances the saturated position, refreshes its derivative
at a boundary from current supplier **word 0**, and commits the signed quarter
of the new position as D. The shared service return is a different operand.
Existing recovered pitch math then applies the nonlinear, note-dependent fine
coefficient. A generic fixed cents noise signal would not implement this law.

Fine=0 advances the pair but has zero audible depth. A resource-derived
coefficient greater than `0x300000` skips pair advancement and supplies D=0.
The threshold is calculated from the installed curve; raw92/93 is specific to
the tested v9 resource. Recorded prepared-pitch spans are internal coordinate
measurements, not acoustic fundamental-frequency measurements.

Original processing continues after MIDI-off and waveform-cache save. A
controlled longer-release case continues source admissions beyond the shorter
case's graph retirement. There is no universal fixed tail-block rule.

## Explicit limits and native policies

The initial Engine integration supports isolated ordinary Classic OSC2 at
48 kHz (native sine/saw/pulse/Classic modes), singleton, with OSC1 muted by
balance, OSC3/sub/noise/ring/FM/sync off,
no modulation routes, no continuous spectral blend or KeyFollow override, and
unchanged raw controls. Existing raw pitch, attenuation and resource guards
remain authoritative. The separate native triangle shortcut is excluded;
a spectral Triangle selected within Classic remains a Classic source. Wavetable/PWM, grain/formant and HyperSaw have related
arithmetic evidence but lack a complete validated runtime handoff here.

Native context initialization uses the existing positive-endpoint template
once per experimental lifetime. Periodic service precedes a coincident native
admission, with an explicit zero first-event delay. Native frame-entry amplitude
activity approximates source graph admission through release. None of those
choices claims the original allocator, precise startup prefill, graph-quiet
retirement, or a universal event-to-output epoch.

One separately observed initialization service is modeled per accepted singleton
note. Additional phase/cache draws are not guessed: observed draw counts vary
between cold notes and reattacks. Other writers of the original shared region
are also incompletely recovered. Different random sequences are permitted by
the functional objective, but statistical equivalence is not established.

Changing the Patch, bending pitch or overlapping live voices invalidates the
experiment; it does not silently resume an old shared state. `panic()` starts a fresh native lifetime only with eligible, settled controls;
`prepare()` settles controls and explicitly starts a fresh lifetime. Normal note-off, retirement,
and reattack retain the pair. Enable/disable and resource configuration require
inactive voices. The CLI reports unsupported runtime transitions as errors.

## Use and validation

Enable the instance-only profile after installing the private raw oscillator
resource, setting a supported isolated patch, and preparing the Engine:

```cpp
engine.setTI2ClassicKeyfollow(true);
engine.setTI2ClassicPitch(true);
engine.setTI2FineBase(true);
// Set supported isolated patch and prepare(48000), then check the return value:
engine.setTI2FineDrift(true);
```

The renderer accepts `--ti2-fine-drift 1` together with
`--ti2-classic-keyfollow 1 --ti2-classic-pitch 1 --ti2-fine-base 1` and the
required private `--ti2-oscillators` resource. The old static fine-base profile
retains its D=0 meaning unless this separate flag is explicitly enabled.
`ti2FineDriftRuntime()` exposes read-only state and counters for diagnostics.
There is no MPC control enabling this experimental profile in this change.

The portable test target is `build/ti2-fine-runtime-test`; an optional private
oscillator-resource argument adds actual-table audio, lifecycle and allocation
checks. The campaign report records independent arithmetic, timing, lifecycle,
reference-observer and compatibility evidence. Exact replay of an offline
transition or default audio is a bounded correctness/compatibility result;
it is not a claim of identical original/native audio, global random state,
full-bank parity, listening acceptance or hardware qualification.

The disabled-profile compatibility fixture covers all 256 canonical isolated
OSC2 EDM inputs at note69, 48 kHz and 48000 frames, with original program tempo
and the existing keyfollow/classic-pitch/static-fine profiles preserved. All
256 WAVs match the frozen baseline; all 12 short-fixture silent pairs remain
included, with no clipping or render failures. This is endpoint compatibility
for that declared fixture, not full-patch fidelity or an enabled-drift match.
