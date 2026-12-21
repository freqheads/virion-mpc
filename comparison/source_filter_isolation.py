"""C9 TI2 source isolation with two separately named static-filter cohorts.

This is a device recipe, not a generic renderer. The practical near-bypass
still contains Filter1, a flat VCA gate, mixer/pan/master and output stages.
"""
import edm_source_isolation as source
from bank import decode_single

RATE = 48000
BLOCK = 256
FRAMES = 278528
ONSETS = (65543, 131096, 196649)
GATE = 49152
NOTE = 69
REGIONS = tuple((on + 16384, on + GATE) for on in ONSETS)
COHORTS = ('near_bypass', 'preset_filters')
NO_SATURATION = 'preset_filters_no_saturation'
ALL_COHORTS = (*COHORTS, NO_SATURATION)
# raw50 is the oscillator ring amount and must NEVER be restored here.
FILTER_STATIC = (40, 41, 42, 43, 46, 47, 48, 49, 51, 52, 53,
                 158, 159, 160, 161)
# Polarity/base are retained in both cohorts. Envelope depths and near-bypass
# filter keyfollow are zero, so these fields do not activate a destination.
COMMON_FILTER_METADATA = (158, 159, 161)
SCOPE = ('One EDM source at balance endpoint; OSC3/sub/noise/ring/FM/sync off, '
         'all declared external modulation/effect destinations neutral, flat '
         'amplitude gate. Near-bypass and original static preset filters are '
         'separate cohorts. Output differences do not alone identify a filter '
         'error. No audio normalization or fitted gain/phase/pitch/delay.')


def controls(message, oscillator, cohort):
    if cohort not in ALL_COHORTS:
        raise ValueError('Unknown source/filter cohort')
    _, raw = decode_single(message)
    values = source.controls(message, oscillator)
    for key in COMMON_FILTER_METADATA:
        values[key] = raw[key]
    if cohort != 'near_bypass':
        for key in FILTER_STATIC:
            values[key] = raw[key]
    if cohort == NO_SATURATION:
        values[49] = 0
    # Keep a common address set and setter count across both filter cohorts.
    assert set(FILTER_STATIC).issubset(values)
    for key in (27, 28, 34, 37, 50, 169, 282, 504, 505, 506, 507):
        if values[key] != 0:
            raise ValueError(f'Non-isolated source control {key}')
    if values[33] != (0 if oscillator == 1 else 127):
        raise ValueError('Non-singleton source balance')
    for key, expected in source.prior.isolation.OVERRIDES.items():
        if key in values and values[key] != expected:
            raise ValueError(f'Non-neutral destination {key}')
    return values


def expected(message, oscillator, cohort):
    return source.prior.isolation.OVERRIDES | controls(message, oscillator, cohort)


def stage(message, oscillator, cohort):
    _, raw = decode_single(message)
    raw = bytearray(raw)
    for key, value in expected(message, oscillator, cohort).items():
        raw[key] = value
    return source.prior.isolation.encode(raw, message)


def reference_events(message, oscillator, cohort):
    edits = source.prior.isolation.OVERRIDES
    rows = ['0 wheel 0 0', '0 pressure 0 0', '0 sustain 0 0', '0 bend 0 0']
    rows += [f'{n * BLOCK} parameter {key} {value}'
             for n, (key, value) in enumerate(sorted(edits.items())) if key != 129]
    values = controls(message, oscillator, cohort)
    rows += [f'{32768 + n * BLOCK} parameter {key} {value}'
             for n, (key, value) in enumerate(sorted(values.items()))]
    if max(int(row.split()[0]) for row in rows) >= ONSETS[0]:
        raise ValueError('TI2 setters overlap the first note')
    for on in ONSETS:
        rows += [f'{on} note_on {NOTE} 100', f'{on + GATE} note_off {NOTE} 0']
    return '\n'.join(sorted(rows, key=lambda row: int(row.split()[0]))) + '\n'


def native_events():
    rows = ['0 wheel 0 0', '0 pressure 0 0', '0 sustain 0 0', '0 bend 0 0']
    for on in ONSETS:
        rows += [f'{on} note_on {NOTE} 100', f'{on + GATE} note_off {NOTE} 0']
    return '\n'.join(rows) + '\n'


def current_program_values(current_program):
    """Decode the post-load C9 program, including its required upgrade version.

    Version byte0 is stored metadata, not a parameter setter. Keep it separate
    from the 172-control map so validating it cannot alter the event schedule.
    """
    _, raw = decode_single(current_program)
    if raw[0] != 12:
        raise ValueError('C9 actual-program version must be 12')
    return raw


def validate(current_program, original, oscillator, cohort):
    raw = current_program_values(current_program)
    mismatches = {key: {'expected': value, 'actual': raw[key]}
                  for key, value in expected(original, oscillator, cohort).items()
                  if raw[key] != value}
    if mismatches:
        raise ValueError(f'C9 actual-program readback mismatch: {mismatches}')
    return raw
