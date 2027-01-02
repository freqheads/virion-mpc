# Native fractional effect tempos

Fractional host tempos within 63–190 BPM no longer force synchronized Room
or a cold fixed Classic Delay stream onto the portable processor. Clocked
Tape also uses its recovered target receiver at fractional tempos. These
changes use the settled TI2 internal-clock receiver, not interpolation between
integer tempo rows or an ordinary seconds-per-beat estimate.

The shared effect adapter rounds BPM to the nearest original Q16 control
coordinate. Integer coordinates retain their supplied original resource rows;
fractional coordinates execute the recovered P53F50/P53F62 arithmetic and
DSP Lab's existing fixed-point divider. Room caches that word until the control
coordinate or resources change. Fixed Classic Delay uses the Q16 coordinate
for its configuration identity. Host changes smaller than its quantization
remain nulls without clearing histories. No Patch fields, parameter IDs,
resource formats or dependency pins change.

The maintained original comparison executes P53F50 twice per control, both
44.1/48 kHz rate contexts, and nine Tape target selectors in their two original
encodings. At 48 kHz it then executes the actual Classic mode receiver P50E06
and P50E47 target producer, checking all seventeen fixed modes. Room target
checks use all four original profile limits and four musical clocks. The
original integer receiver outputs supply the declared native resource rows;
native results never repair original target state.

Optimized and UBSan runs each pass 141,020 exact checks, covering 260 whole
and 2,304 fractional tempo cases, 46,152 Tape target words, 660 signed24 cap
witnesses, 21,794 Classic targets and 20,512 Room targets. Both use the qualified
interpreter with genuine MMU mapping and zero differences or reference faults.
This is a control/target comparison with explicit callers, not an original
allocation bootstrap or complete audio/preset comparison.

The native contracts check endpoints, Q16 nulls, original scalar witnesses,
integer resource authority, resource replacement, ordinary/Expanded Classic
activation and allocation-free processing. Existing seventeen-mode Classic
audio and live Send/feedback/Color cohorts remain. The actual retained V3
effect, V8 filter and V6 envelope resources also pass the complete Room suite
in optimized and ASan/UBSan builds. Its appended eight ordinary/Expanded Room
cases retain the native history through fractional tempo edits at odd sample
positions, sub-Q16 nulls, Send-zero tails and all four profiles, with no
processing allocations. Those are native Effects integration checks against
the maintained original time producer and Room runtime, separately from the
firmware target comparison above.

Seven broader native regression targets pass, and the new test builds and
runs through the actual Make completion target, including its shared fixture
dependency. The final processor headers are the same across these gates;
the final Make dependency annotation is checked by that separate target run.

The arm64 generic-editor VST3 build passes all nine CTest checks, including
Steinberg's validator. The actual host smoke passes MIDI, automation,
independent instances and state recall at 44.1, 48 and 96 kHz. The exact tested
binary digest is retained. That bundle contains no TI2 Content and supplies
wrapper regression evidence rather than audible native Classic/Room host
qualification. No plugin is installed. All final sources and private resource
inputs remain stable, and completed reference/build/dependency/host workspaces
are removed.

The earlier recovered fractional Tape receiver and its two focused tests are
reused from existing work without editing that worktree or importing its
unrelated source/serial changes. All comparisons above are fresh checks of
this combined implementation. The first new reference fixture called 50E93
instead of the actual mode receiver 50E06 and reported a factor-of-two target
difference. Only the fixture entry was corrected. The failed run and exact
source replay remain retained, and do not count as passing DSP evidence.

Run the maintained target comparison with the pinned DSP Lab environment:

```sh
python research/check_classic_delay.py --fractional-effect-tempo \
  --force-interpreter --firmware /path/to/Access\ Virus\ TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-interpreter \
  --output /path/to/fresh-receipt.json
```

Add `--ubsan` for the sanitized run. `ti2_room_reverb_test` requires the three
actual resource arguments for its complete lifecycle/audio suite. Its
no-argument invocation checks the missing-resource contract only.

Classic and Room admission remains at 48 kHz; Clocked Tape targets retain
their qualified 44.1/48 kHz domain. Genuine live mode/tempo retunes of an
already running fixed Classic stream still leave its domain until reset.
Room's existing Feedback2 geometry and active time/profile restrictions remain.
External MIDI-clock acquisition, other rates and unqualified control routing
remain separate work. Ordinary Tape wet processing, Hard4 and wider continuous
source/cache/output ownership remain unfinished. Complete fallback removal and
full TI2 sonic parity are not claimed.

[The scalar receipt](../validation/ti2-native-fractional-effect-tempo.json)
separates the firmware, native resource, regression and wrapper cohorts,
source/resource hashes, failed fixture and cleanup evidence.

The later [warm Classic tempo-null qualification](ti2-native-classic-delay-warm-nulls.md)
keeps an already sounding native reader active when distinct tempo controls
produce the same original time target. Actual moving-reader retunes still
require their separate owner.

The [moving-reader continuation](ti2-native-classic-delay-retunes.md) now
provides that owner with the explicitly bound shared live-rate resource.
