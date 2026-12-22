"""Scalar-driven native curve cells using the MPC's Pitch Envelope renderer."""
import ctypes
import math

LEVEL_KEYS = ('pitchEnvelopeLevel1Handle', 'pitchEnvelopeLevel2Handle',
              'pitchEnvelopeLevel3Handle', 'pitchEnvelopeSustainHandle',
              'pitchEnvelopeLevel5Handle')
TIME_KEYS = ('pitchEnvelopeDelayHandle', 'pitchEnvelopeAttackHandle',
             'pitchEnvelopeDecayHandle', 'pitchEnvelopeReleaseHandle')
WRAPPER_BYTES = 18320


def shield(ui, definitions, name, bounds):
    """Intercept graph gestures without editing scalar levels or audio controls."""
    key='NativeGraphReadOnlyShield'
    if not any(next(value for field,value in item if field=='key')==key
               for item in definitions):
        definitions.append(ui.obj(('key',key),('value',
            ui.component_definition([],[],'00000000',ignore_mouse=False))))
    return ui.entry(name,key,ui.obj(('version',1),('handleName','Data')),
        bounds,'No','Show','Always',remap=[('Data',FIXED_TIME)])


def fixed(value):
    """Native constant handle for curve timing and static guide geometry."""
    return ("Fixed/displayRange 0 1 valueRange 0 1 fineIncrement 0.01 "
            f"coarseIncrement 0.1 defaultValue {value:g} displayString '{value:g}' name 'Const' value {value:g}")


FIXED_TIME = fixed(1)


def native_y(value, height):
    """Native size-one Pitch handle centre, in logical widget pixels."""
    level = ctypes.c_float(min(1.0, max(0.0, float(value)))).value
    scaled = ctypes.c_float(ctypes.c_float(height - 1).value * level).value
    return height - 1 - math.ceil(scaled) + .5


def place_cell(ui, name, key, x, y, step, height):
    return ui.entry(name, key, ui.obj(('version', 1), ('handleName', 'Data')),
        f'{x} {y} {3 * step + 1} {height}', 'No', 'Show', 'Always',
        remap=[('Data', FIXED_TIME)])


def cell(ui, definitions, name, x, y, step, height, levels, time_index, colour, *, line_width=4):
    """Draw three intervals from four readonly normalized-y parameters.

    Pitch's first three stages are straight lines. Clip its hold/release
    region away, and overlap the adjacent cells by one native pixel. Explicit
    size-one handles bypass the native control's zero-means-AUTO sizing.
    """
    if len(levels) != 4 or step < 1 or height < 2:
        raise ValueError('A native curve cell needs four levels and positive geometry')
    handle = lambda level: f'Parameter {level}' if isinstance(level, int) else level
    a, b, c, d = map(handle, levels)
    # MPC comparison: native Fixed timing draws the expected slopes, while
    # the VST-backed shared timing carrier collapses them. Keep that carrier's
    # permanent schema identity; geometry uses an entirely native constant.
    del time_index
    time = FIXED_TIME
    data = ui.obj(
        ('version', 1), ('envelopeType', 'Pitch'),
        ('envelopeStyle', 'WithoutHeader'), ('envelopeName', ''),
        ('backgroundColour', '00000000'), ('scaleColour', '00000000'),
        ('lineColour', colour), ('fillColour', '00000000'),
        ('highlightColour', '00000000'), ('lineWidth', line_width),
        ('handleWidth', 1), ('handleHeight', 1), ('handleShape', 'Circle'),
        ('handleLineWidth', 0), ('handleLineColour', '00000000'),
        ('handleFillColour', '00000000'), ('handleTextColour', '00000000'),
        ('handleLineWidthOnPressed', 0), ('handleLineColourOnPressed', '00000000'),
        ('handleFillColourOnPressed', '00000000'), ('handleTextColourOnPressed', '00000000'),
        ('handleArrowLineColourOnPressed', '00000000'),
        ('handleArrowFillColourOnPressed', '00000000'),
        ('pitchEnvelopeLevel1Handle', a), ('pitchEnvelopeDelayHandle', time),
        ('pitchEnvelopeLevel2Handle', b), ('pitchEnvelopeAttackHandle', time),
        ('pitchEnvelopeLevel3Handle', c), ('pitchEnvelopeDecayHandle', time),
        ('pitchEnvelopeSustainHandle', d), ('pitchEnvelopeReleaseHandle', time),
        ('pitchEnvelopeLevel5Handle', d),
        ('forceHideShapeHandles', True), ('forceCurveShape', .5), ('curveType', 'Quadratic'))
    envelope = ui.entry(name + ' native envelope', 'Envelope', data,
        f'0 0 {5 * step + 1} {height}', 'No', 'Show', 'Always')
    # Cells refer directly to numeric parameter IDs or native constants.
    key = f'NativeCurveCell{len(definitions)}'
    definitions.append(ui.obj(('key', key), ('value',
        ui.component_definition([], [envelope], '00000000', ignore_mouse=True))))
    return place_cell(ui, name, key, x, y, step, height)


def inventory(page_data):
    """Report curve wrapper storage separately from decoded PNG assets."""
    definitions = {item['key']: item['value'] for item in
                   page_data['componentDefinitions']['localComponentDefinitions']}
    cells = [definition for key, definition in definitions.items()
             if key.startswith('NativeCurveCell')]
    count = len(cells)
    return {
        'curve_cell_definitions': count,
        'pitch_envelope_widgets': count,
        'native_wrapper_bytes_each': WRAPPER_BYTES,
        'native_wrapper_bytes_estimate': count * WRAPPER_BYTES,
        'curve_png_assets': 0,
        'graph_banks': 1,
        'time_source': 'native Fixed value 1',
        'estimate_excludes': ['native child objects', 'listeners', 'renderer storage',
                             'page and clip containers', 'ordinary control widgets'],
        'hardware_qualified': False,
    }
