# Mixer and imported-control corrections

This change integrates the evaluated R2 mixer/section-gain and distortion
corrections with the R3 filter, noise and importer fixes. It is not a claim of
complete TI2 parity, resolved clipping or hardware performance.

Imported TI source sums no longer receive the native source-count denominator.
Fixed-phase imports use coherent unison starts and the existing recovered
sum/pan/taper. The recovered section coefficient applies to main/sub/OSC3 when
the required resources are present, while the raw section-volume and drive
controls remain stored separately. Already implemented TI distortion selectors
operate independently of the broad experimental effects profile, retaining
their selector-specific bus-highpass ordering.

The independent ordinary parallel Filter 2 now retains its own recovered
backend when Filter 1 has unsupported voice saturation. Effective policy also
keys coefficient and graph-preview caches. History is preserved only for the
proven TI saturation-only transition; ordinary mode/topology changes retain
the historical reset-both behavior. Newly imported parallel TI presets carry
the existing parallel marker across saturation edits. Old saved false/false
backend flags remain legacy generic until original-preset reimport; Classic
Filters Off alone can retain recovered Filter 2 if the parallel marker is true.
No hidden migration or new serialized field is introduced.

Nonneutral static noise color activates its existing consumer without requiring
a modulation assignment. Imported XFade selectors 5–8 share the raw279 Type
control across both channels; Frequency Shifter's raw280 no longer initializes
their right type. Native-authored independent shapes remain available.

The UI caption is PATCH GAIN. BodyROX's stored raw Patch Volume100 is loaded:
its calibrated linear gain coefficient is0.1320700136, displayed13.207%.
Raw control position100/127 is a different quantity. No compensating gain,
limiter, fitted alignment, preset exception or guessed saturation was added.

## Validation and retained limits

The code/test tree qualified before this documentation was added is
`1dccfee2d262f86a5a7b75453fcec4e143d1229f`, based on public main409afa8.
Twenty distinct investigators completed the campaign; the independent final
audit passed73/73 checks. Fresh native/comparison tests, native/ARM32/ARM64 SDK
builds, resource-backed256 presets, Engine Thread, full host19/19, compact
host19/19,21 skin and9 static-panel tests passed. Compiler warnings are zero.
Compact host reports2079 intentional reserved-empty-parameter warnings, with
zero failures; full host reports zero warnings. All eight resource hashes,
605 native/453 editable/5721 parameter definitions, and stable IDs/order are
preserved. The focused lifecycle test passes959789 checks in production and
ASan/UBSan. A blocked predecessor failed14 discriminating compatibility checks
and was corrected before qualification.

All256 fresh corrected bank PCM hashes match the evaluated combined cohort.
Relative to R2,59 programs change and197 remain exact nulls;39 absolute-level
and39 spectral regressions are retained. The same33 programs reach the PCM
rail; stereo sample-value counts fall72377→71876. The earlier high-count
fixed-phase response gate still fails7/36 cases. These aggregate improvements
do not supersede those failures.

BodyROX sustain improves1.340dB but remains5.815dB below the original reference.
Its whole-patch level error worsens1.045dB. Rail values fall740→298 versus182
in the original. Quietness and clipping therefore remain unresolved. Missing
voice saturation, OSC3 allocation, LFO/link semantics and approximate effect
transfers remain investigation targets. Cross-compilation and simulated-host
checks do not establish physical MPC playback, listening acceptance or CPU
speedup. Disposable renders/builds were removed; private originals and resource
assets were preserved and are not published with this change.
