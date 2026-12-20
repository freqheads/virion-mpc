# Wavetable blended interpolation fixture follow-up

The native sample kernel matches all 256 directed original-instruction samples after correcting the incomplete fixture used by experiment290. The fixture omitted the frame stride and full-scale blend-complement inputs. No production DSP change is needed for these cases.

Sixteen combinations of four blend and four resampling controls exercise sixteen signed phase endpoints and interpolation-cell boundaries each. Both ascending and descending synthetic data are covered. All executions returned normally with zero DSP memory faults. The [numeric report](ti2-wavetable-blend-fixture.json) records the hashes and limits.

This is a root follow-up, excluded from the 100-agent count. It uses offline captured-instruction replay, not live JIT or hardware audio, and does not establish live table selection or complete preset parity. The original experiment290 record remains unchanged.
