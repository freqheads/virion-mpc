"""Explicit TI2 mechanism interventions separate from the frozen C9 bank.

Only static-filter controls and the existing source adapter's declared source
controls can change. Address/timing geometry and all neutral destinations stay
fixed. Callers must predeclare their settings and obtain fresh actual readback.
"""
import source_filter_isolation as bank_recipe
from bank import decode_single


def expected(message, oscillator, filter_edits, source_edits=None):
    source_edits = source_edits or {}
    source_values = bank_recipe.source.controls(message, oscillator, source_edits)
    values = bank_recipe.expected(message, oscillator, 'near_bypass')
    # The established source adapter validates its own edit whitelist, including
    # rejection of source type changes and external processor destinations.
    for key in source_edits:
        values[key] = source_values[key]
    for key, value in filter_edits.items():
        if (type(key) is not int or key not in bank_recipe.FILTER_STATIC or
                type(value) is not int or not 0 <= value <= 127):
            raise ValueError('Only explicit static filter controls may change')
        values[key] = value
    if values[50] != 0 or values[169] != 0:
        raise ValueError('Ring and OSC3 must remain off')
    return values


def stage(message, oscillator, filter_edits, source_edits=None):
    _, raw = decode_single(message)
    raw = bytearray(raw)
    for key, value in expected(message, oscillator, filter_edits, source_edits).items():
        raw[key] = value
    return bank_recipe.source.prior.isolation.encode(raw, message)


def _notes(script, notes):
    if len(notes) != 3 or any(type(n) is not int or not 0 <= n <= 127 for n in notes):
        raise ValueError('Declare all three MIDI notes')
    note_frames = {frame: note for onset, note in zip(bank_recipe.ONSETS, notes)
                   for frame in (onset, onset + bank_recipe.GATE)}
    rows = []
    for line in script.splitlines():
        fields = line.split()
        if fields[1] in ('note_on', 'note_off'):
            fields[2] = str(note_frames[int(fields[0])])
        rows.append(' '.join(fields))
    return '\n'.join(rows) + '\n'


def reference_events(message, oscillator, filter_edits, source_edits=None,
                     notes=(69, 69, 69)):
    values = expected(message, oscillator, filter_edits, source_edits)
    rows = []
    for line in bank_recipe.reference_events(message, oscillator, 'near_bypass').splitlines():
        fields = line.split()
        if fields[1] == 'parameter':
            fields[3] = str(values[int(fields[2])])
        rows.append(' '.join(fields))
    return _notes('\n'.join(rows) + '\n', notes)


def native_events(notes=(69, 69, 69)):
    return _notes(bank_recipe.native_events(), notes)


def validate(current_program, original, oscillator, filter_edits, source_edits=None):
    raw = bank_recipe.current_program_values(current_program)
    differences = {key: {'expected': value, 'actual': raw[key]}
                   for key, value in expected(original, oscillator, filter_edits, source_edits).items()
                   if raw[key] != value}
    if differences:
        raise ValueError(f'Mechanism program readback differs: {differences}')
    return raw
