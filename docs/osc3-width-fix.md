# Imported OSC3 pulse-width routing

Imported TI OSC3 Pulse follows OSC2's static pulse width and TI matrix width
destination 12. Earlier Virion used OSC1's width and destination 7 instead.
The correction applies when both existing TI width/mixer flags are enabled;
native-authored routes retain their previous behavior.

A Classic width edit intentionally promotes legacy Pulse to Classic at the
pulse endpoint. A shared Patch-level selector keeps the effective width source
stable through that transition. Both Engine render paths, live and pending
state edits, the physical knob, static waveform preview and graph cache use
the same selector. PW1 and PW2 remain independent stored controls. Width edits
resolve the final narrow-duty flag in the same transaction.

No gain, limiter, preset exception, wavetable PWM, note policy, parameter ID,
range or serialized field is changed. The schema remains605 native fields,
453 editable fields and5722 definitions. The adapter-test health-status setter
observer is notified consistently with other setters; that change is compiled
only for tests and retains the exact factory setter-count assertion.

## Validation and limits

The maintained regressions are `tests/ti2_osc3_pwm_test.cpp`,
`tests/ti2_osc3_transition_test.cpp` and the existing MPC adapter suite.
They check native/default routing, TI positive/null controls, all four renderer
preferences, muted-source independence, exact block partitions, held voices,
save/reload, pending edits, cached-host physical controls and graph invalidation.
The resource-free preference tests do not prove paired recovered-filter execution.
The transition test also runs with portable Classic primaries and two LP24
filters, exercising its interaction with the portable Classic specialization.

The pre-integration qualification passed 1,600 routing renders, 3,872 transition
segments, the full adapter suite and 1,200 recovered-table Classic segments.
Generated Parameters.hpp matched its generator exactly. Release-specific native,
ARM and shipping-profile results belong to that release's validation receipts.

Original captures qualify pure OSC3 Pulse routing. Classic continuation and
morph coverage establish native consistency, not full original morph parity.
The separate OSC3 level/Slave-mode, EQ/shelf and higher-Unison investigations
remain unresolved and are not enabled by this release. This correction does
not establish a complete BodyROX gain or remaining clipping fix.
