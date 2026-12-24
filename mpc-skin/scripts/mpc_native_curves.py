"""Scalar-driven native curve cells using the MPC's Pitch Envelope renderer."""
import ctypes
import math

LEVEL_KEYS = ('pitchEnvelopeLevel1Handle', 'pitchEnvelopeLevel2Handle',
              'pitchEnvelopeLevel3Handle', 'pitchEnvelopeSustainHandle',
              'pitchEnvelopeLevel5Handle')
TIME_KEYS = ('pitchEnvelopeDelayHandle', 'pitchEnvelopeAttackHandle',
             'pitchEnvelopeDecayHandle', 'pitchEnvelopeReleaseHandle')
LEVEL_HANDLES = ('CurveLevel0', 'CurveLevel1', 'CurveLevel2', 'CurveLevel3')
CELL_RELATIVE_BOUNDS = '0, 0, (parent.width - 1) / 3 * 5 + 1, parent.height'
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


def place_cell(ui, name, key, x, y, step, height, *, levels):
    if len(levels) != 4:
        raise ValueError('A shared native curve instance needs four bound levels')
    bindings=[('Data', FIXED_TIME)]
    bindings.extend((handle, f'Parameter {level}' if isinstance(level,int) else level)
                    for handle,level in zip(LEVEL_HANDLES,levels))
    return ui.entry(name, key, ui.obj(('version', 1), ('handleName', 'Data')),
        f'{x} {y} {3 * step + 1} {height}', 'No', 'Show', 'Always',
        remap=bindings)


def cell(ui, definitions, name, x, y, step, height, levels, time_index, colour, *, line_width=4):
    """Draw three intervals from four readonly normalized-y parameters.

    Pitch's first three stages are straight lines. Clip its hold/release
    region away, and overlap the adjacent cells by one native pixel. Explicit
    size-one handles bypass the native control's zero-means-AUTO sizing.
    """
    if len(levels) != 4 or step < 1 or height < 2:
        raise ValueError('A native curve cell needs four levels and positive geometry')
    # Geometry/style are shared by every source, frequency bin and page.
    # Parameters belong to each placement's remap, not the shared definition.
    key=f'NativeCurveCell_{line_width:g}_{colour.lower()}'
    if any(next(value for field,value in item if field=='key')==key
           for item in definitions):
        return place_cell(ui,name,key,x,y,step,height,levels=levels)
    a, b, c, d = LEVEL_HANDLES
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
    envelope = ui.entry('Shared native curve', 'Envelope', data,
        f'0 0 {5 * step + 1} {height}', 'No', 'Show', 'Always')
    # A native Relative rectangle preserves the old size-one-handle margins
    # exactly: a 3*step+1 clip contains a 5*step+1 Pitch envelope at any size.
    bounds=next(value for field,value in envelope if field=='bounds')
    bounds[:]=ui.Obj([(field,'Relative' if field=='boundsType' else value)
                     for field,value in bounds if field!='bounds']+
                    [('relativeBounds',CELL_RELATIVE_BOUNDS)])
    definitions.append(ui.obj(('key', key), ('value',
        ui.component_definition([], [envelope], '00000000', ignore_mouse=True))))
    return place_cell(ui, name, key, x, y, step, height,levels=levels)


def inventory(page_data):
    """Report curve wrapper storage separately from decoded PNG assets."""
    definitions = {item['key']: item['value'] for item in
                   page_data['componentDefinitions']['localComponentDefinitions']}
    cells = [definition for key, definition in definitions.items()
             if key.startswith('NativeCurveCell')]
    def instances(nodes,stack=frozenset()):
        count=0
        for node in nodes:
            kind=node['componentData']['type']
            if kind.startswith('NativeCurveCell'):
                count+=1
            elif kind in definitions:
                if kind in stack:raise ValueError('Recursive native skin definition')
                count+=instances(definitions[kind]['componentsData'],stack|{kind})
        return count
    per_page=[]
    for tab in page_data['tabs']:
        definition=tab.get('componentDefinition') or definitions[tab['componentName']]
        per_page.append(instances(definition['componentsData']))
    count=sum(per_page)
    return {
        'curve_cell_definitions': len(cells),
        'shared_curve_definitions': True,
        'curve_cell_instances_all_pages': count,
        'pitch_envelope_widgets': count,
        'max_page_pitch_envelope_widgets': max(per_page,default=0),
        'native_wrapper_bytes_each': WRAPPER_BYTES,
        'native_wrapper_bytes_estimate': count * WRAPPER_BYTES,
        'curve_png_assets': 0,
        'graph_banks': 1,
        'time_source': 'native Fixed value 1',
        'estimate_policy': 'All expanded placements, not shared definition count; pages and conditional groups need not all be instantiated together.',
        'estimate_excludes': ['native child objects', 'listeners', 'renderer storage',
                             'page and clip containers', 'ordinary control widgets'],
        'hardware_qualified': False,
    }
