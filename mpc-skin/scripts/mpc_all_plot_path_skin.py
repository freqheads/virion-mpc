"""Mount live native Paths over the original waveform and filter viewports."""

import argparse
import copy
import json
from pathlib import Path
import re
import sys

from build_mpc_skin import dump_tui
from mpc_dense_table_paths import HIGH_DEPTH_COUNT, TABLE_COUNT
from mpc_editor_path_skin import children, component, dimensions, editor_children, unique
import mpc_filter_panels
import mpc_graphics as graphics
from mpc_host_parameters import bindings, reachable_definitions
import mpc_main_panel
from mpc_parameter_catalog import ENVELOPE_ATTACK_PATHS, ENVELOPE_PLOT_PATHS, ENVELOPE_PLOT_VIEWS, envelope_plot_key
from mpc_native_curves import LEVEL_HANDLES, WAVEFORM_CELL_STARTS, native_y
from mpc_native_table_surface import ACTIVE_COLOUR, TABLE_COMPONENT, TABLE_GUIDE_COLOUR, editor_projection
from mpc_navigation import NATIVE_FUNCTION_KEYS, get, put


WAVE_CHUNKS = 96
TABLE_CHUNKS = 25
TABLE_REFERENCE_DEPTHS = 50
TABLE_SECOND_CYCLE = 13
DETAIL_TABLE_SECOND_ORIGIN = 288
DETAIL_FILTER_CHUNKS = 32
MAIN_FILTER_CHUNKS = 24
GUIDE_LEVEL = re.compile(r'\bvalue (\d+(?:\.\d+)?)$')


def native_path(ui, name, bounds, handle, colour, *, original=None):
    node = ui.entry(name, 'Path', ui.obj(
        ('version', 1), ('handleName', handle), ('path', ''),
        ('drawPath', False), ('colour', colour), ('opacity', 1.0)),
        ' '.join(map(str, bounds)), 'No', 'Show', 'Always')
    if original is not None:
        old_bounds = copy.deepcopy(get(original, 'bounds'))
        put(old_bounds, 'bounds', get(get(node, 'bounds'), 'bounds'))
        put(node, 'bounds', old_bounds)
    return node


def install_envelope_plots(ui, tabs, definitions, by_id, aliases, handle):
    views = {}
    for prefix,view,*geometry in ENVELOPE_PLOT_VIEWS:
        index = by_id[prefix+'.attack']
        views[view, f'Parameter {aliases.get(index,index)}'] = (prefix,*geometry)
    kinds = {'SharedADSREnvelope_1_Fade': 'summary', 'SharedADSREnvelope_0_Fade': 'detail'}
    path_handles = tuple('EnvelopePlot' + role[0].upper() + role[1:] for role in ENVELOPE_PLOT_PATHS)
    mounted = set()
    for tab in tabs:
        for node in children(get(tab, 'componentDefinition')):
            kind = get(component(node), 'type')
            if kind not in kinds:
                continue
            remap = get(get(node, 'handle remapping'), 'map')
            attack = next(get(row, 'value') for row in remap if get(row, 'key') == 'EnvelopeAttack')
            view = kinds[kind]
            prefix,width,height,_,_ = views[view,attack]
            if (width,height) != dimensions(node)[2:] or (view,attack) in mounted:
                raise ValueError('Unexpected native envelope view geometry')
            for key,role in zip(path_handles, ENVELOPE_PLOT_PATHS, strict=True):
                remap.append(ui.obj(('key', key), ('value', handle(envelope_plot_key(prefix,view,role)))))
            mounted.add((view,attack))
    if mounted != views.keys():
        raise ValueError('Missing a native envelope plot overlay')

    for key,view in kinds.items():
        nodes = children(definitions[key])
        base, = nodes
        data = get(component(base), 'data')
        # Draw the original quadratic fill under the straight Attack mask.
        put(data, 'attackShapeHandle', 'Invalid')
        width,height,handle_size,line_width = next(geometry[1:] for (kind,_),geometry in views.items() if kind == view)
        if get(data, 'curveType') != 'Quadratic' or get(data, 'handleWidth') != handle_size or \
                get(data, 'handleHeight') != handle_size or get(data, 'lineWidth') != line_width:
            raise ValueError('Unexpected native envelope rendering settings')
        bounds = (0, 0, width//4 + handle_size//2 + 1, height)
        line = get(data, 'lineColour')
        colours = (get(data, 'backgroundColour'), line, line)
        for index,role in enumerate(ENVELOPE_ATTACK_PATHS):
            nodes.append(native_path(ui, 'Linear Attack ' + role, bounds, path_handles[index], colours[index]))
        tile = width//2 if width <= 480 else 480
        for index,role in enumerate(ENVELOPE_PLOT_PATHS[len(ENVELOPE_ATTACK_PATHS):]):
            bounds = (index//2*tile, 0, tile, height)
            nodes.append(native_path(ui, 'Sustain slope ' + role, bounds,
                                     path_handles[index+len(ENVELOPE_ATTACK_PATHS)], line))
        if view == 'detail':
            # The native handles stay above the mask and retain their hit areas.
            controls = copy.deepcopy(base)
            put(component(controls), 'name', 'Envelope handles')
            controls_data = get(component(controls), 'data')
            for colour in ('backgroundColour', 'lineColour', 'fillColour', 'highlightColour'):
                put(controls_data, colour, '00000000')
            for field,_ in tuple(data):
                if field.startswith('handle') and 'Colour' in field:
                    put(data, field, '00000000')
            nodes.append(controls)


def phase_guide(ui, node):
    """Draw the same fixed guide samples as a one-pixel path ribbon."""
    if get(component(node), 'type') == 'Separator':
        return node
    x, y, width, height = dimensions(node)
    step, remainder = divmod(width - 1, 3)
    if remainder or not get(component(node), 'type').startswith('NativeCurveCell_1_'):
        raise ValueError('Expected a fixed wavetable phase guide')
    remaps = {get(row, 'key'): get(row, 'value') for row in get(get(node, 'handle remapping'), 'map')}
    points = []
    for index, handle in enumerate(LEVEL_HANDLES):
        level = GUIDE_LEVEL.search(remaps[handle])
        if level is None:
            raise ValueError('Wavetable phase guides must have fixed levels')
        points.append((2 * index * step, round(2 * native_y(float(level[1]), height))))
    upper = [(px, max(0, py - 1)) for px, py in points]
    lower = [(px, min(2 * height - 1, py + 1)) for px, py in reversed(points)]
    geometry = ' '.join(f'{"m" if index == 0 else "l"} {px} {py}'
                        for index, (px, py) in enumerate(upper + lower)) + ' z'
    handle = ("Fixed/displayRange 0 1 valueRange 0 1 fineIncrement 0.01 "
              f"coarseIncrement 0.1 defaultValue 1 displayString '{geometry}' name 'Guide' value 1")
    return native_path(ui, get(component(node), 'name'), (x, y, width, height),
                       handle, TABLE_GUIDE_COLOUR, original=node)


def main_scope_carrier(oscillator, ordinal):
    layer, point = divmod(ordinal, graphics.NATIVE_TABLE_POINTS)
    return graphics.native_table_key(oscillator, layer, point)


def filter_carrier(channel, ordinal):
    points = graphics.NATIVE_FILTER_POINTS
    if ordinal < len(points):
        point = points[ordinal]
        if point == graphics.FILTER_POINTS:
            return graphics.end_key('filter', channel)
    else:
        point = 2 * (ordinal - len(points)) + 1
    return graphics.key(0, 'filter', channel, point)


def thin_wavetable_references(tui, depths=TABLE_REFERENCE_DEPTHS):
    """Retain evenly spaced reference contours, including both endpoints."""
    page = get(tui, 'pageData')
    definitions = get(get(page, 'componentDefinitions'), 'localComponentDefinitions')
    handles = {get(get(component(node), 'data'), 'handleName')
               for definition in definitions for node in children(get(definition, 'value'))
               if get(component(node), 'name') == 'Dense wavetable reference'}
    bindings = [entry for entry in get(page, 'replacementStrings') if get(entry, 'key') in handles]
    if len(handles) != 4 or len(bindings) != len(handles):
        raise ValueError('Expected four wavetable reference lookups for MAIN and OSC')
    selected = [round(index * (HIGH_DEPTH_COUNT - 1) / (depths - 1))
                for index in range(depths)]
    for entry in bindings:
        paths = get(entry, 'value')
        if len(paths) != TABLE_COUNT:
            raise ValueError('Unexpected wavetable reference lookup size')
        reduced = []
        for path in paths:
            if not path:
                reduced.append(path)
                continue
            contours = path.removesuffix(' z').split(' z ')
            if not path.endswith(' z') or len(contours) != HIGH_DEPTH_COUNT:
                raise ValueError('Unexpected dense wavetable reference contour count')
            reduced.append(' z '.join(contours[index] for index in selected) + ' z')
        put(entry, 'value', reduced)


def replace_waveform(ui, nodes, prefix, params, starts, geometry):
    pattern = re.compile(rf'{re.escape(prefix)} (\d+)')
    cells = [(int(match[1]), node) for node in nodes
             if (match := pattern.fullmatch(get(component(node), 'name', '')))]
    if [point for point, _ in cells] != list(starts):
        raise ValueError(f'Unexpected {prefix} scalar layout')
    first = cells[0][1]
    x, y, width, height = dimensions(first)
    step, expected_height = geometry
    if (width, height) != (3 * step + 1, expected_height):
        raise ValueError(f'Unexpected {prefix} viewport')
    for point, node in cells:
        if (dimensions(node) != (x + point * step, y, width, height) or
            get(get(node, 'bounds'), 'additionalInvalidatingHandles', []) !=
            get(get(first, 'bounds'), 'additionalInvalidatingHandles', [])):
            raise ValueError(f'Inconsistent {prefix} scalar layout')
    trace = [native_path(ui, f'{prefix} Path {chunk + 1}',
        (x + step * chunk, y, step + 1, height), param, ACTIVE_COLOUR, original=first)
        for chunk, param in enumerate(params)]
    replaced = {id(node) for _, node in cells}
    nodes[:] = [item for node in nodes for item in
                (trace if node is first else () if id(node) in replaced else (node,))]



def install_oscillator_paths(ui, tabs, by_name, handle):
    """Replace the live scopes and highlight, keeping the original visibility gates."""
    main = editor_children(tabs, 'MAIN')
    osc_details = [children(get(tab, 'componentDefinition')) for tab in tabs
                   if get(tab, 'fnKeyIndex') == NATIVE_FUNCTION_KEYS.index('OSC')]
    for osc in range(3):
        number = osc + 1
        main_handles = [handle(main_scope_carrier(osc, chunk), unused=True)
                        for chunk in range(WAVE_CHUNKS)]
        detail_handles = [handle(graphics.key(0, 'wave', osc, chunk)) for chunk in range(WAVE_CHUNKS)]
        replace_waveform(ui, main, f'Overview source {number} scope', main_handles, WAVEFORM_CELL_STARTS, (4, 152))
        detail = unique(osc_details, lambda nodes: any(get(component(node), 'name') == f'Source {number} scope 0'
                        for node in nodes), f'Source {number} detail scope')
        replace_waveform(ui, detail, f'Source {number} scope', detail_handles, WAVEFORM_CELL_STARTS,
                         (8, 212) if osc == 2 else (6, 204))
        if osc == 2:
            continue
        for suffix, params, bounds in (('Overview', main_handles, (0, 0, 385, 152)),
                                        (editor_projection(osc).suffix, detail_handles, (0, 0, 577, 204))):
            surface = f'{TABLE_COMPONENT}{suffix}{osc}'
            nodes = children(by_name[surface])
            dense = unique(nodes, lambda node: get(component(node), 'type') == 'Path' and
                           get(component(node), 'name') == 'Dense wavetable reference', 'dense wavetable reference Path')
            focus_prefix = f'NativeWavetableFocus{suffix}{osc}_'
            focus_kinds = {f'{focus_prefix}{depth}' for depth in range(graphics.NATIVE_TABLE_FOCUS_LAYOUTS)}
            focus = [node for node in nodes if get(component(node), 'type') in focus_kinds]
            if (len(focus) != len(focus_kinds) or {get(component(node), 'type') for node in focus} != focus_kinds
                    or dimensions(dense) != bounds or any(dimensions(node) != bounds for node in focus)):
                raise ValueError(f'Unexpected live wavetable viewport in {surface}')
            # Rebase the detail view's second cycle to fit the 31-byte display
            # payload. The seam retains the original origin with the first cycle.
            second_bounds = (DETAIL_TABLE_SECOND_ORIGIN, 0,
                             bounds[2] - DETAIL_TABLE_SECOND_ORIGIN, bounds[3])
            trace = [native_path(ui, f'Wavetable focus Path {chunk + 1}',
                                 second_bounds if suffix != 'Overview' and chunk >= TABLE_SECOND_CYCLE else bounds,
                                 param, ACTIVE_COLOUR)
                     for chunk, param in enumerate(params[:TABLE_CHUNKS])]
            updated = []
            for node in nodes:
                if get(component(node), 'name', '').startswith('Wavetable phase guide '):
                    updated.append(phase_guide(ui, node))
                elif node is focus[0]:
                    updated.extend(trace)
                elif get(component(node), 'type') not in focus_kinds:
                    updated.append(node)
            nodes[:] = updated


def install(ui, tui, parameters):
    page = get(tui, 'pageData')
    tabs = get(page, 'tabs')
    definitions = get(get(page, 'componentDefinitions'), 'localComponentDefinitions')
    by_name = {get(entry, 'key'): get(entry, 'value') for entry in definitions}
    by_id = {parameter['id']: index for index, parameter in enumerate(parameters)}
    aliases = graphics.native_mpc_parameter_aliases(parameters)
    live = bindings(tabs) | bindings(reachable_definitions(page))
    if any(get(component(node), 'name', '').endswith('Path 1')
           for tab in tabs for node in children(get(tab, 'componentDefinition'))):
        raise ValueError('The all-plot Path profile is already mounted')

    def handle(identity, *, unused=False):
        index = by_id[identity]
        physical = aliases.get(index, index)
        detail = parameters[index]
        if (not 0 <= physical < graphics.NATIVE_MPC_PARAMETER_LIMIT or not detail.get('readonly')
                or detail.get('hostHidden') or detail.get('retired')):
            raise ValueError(f'Unusable native Path handle for {identity}')
        if unused and physical in live:
            raise ValueError(f'Native Path handle for {identity} is active; install the dense wavetable reference first')
        return f'Parameter {physical}'

    install_oscillator_paths(ui, tabs, by_name, handle)
    main = editor_children(tabs, 'MAIN')
    lfo = editor_children(tabs, 'LFO')
    filter_detail = editor_children(tabs, 'FILTER')
    for channel in range(2):
        lfo_handles = [handle(graphics.key(0, 'lfo', channel, chunk)) for chunk in range(WAVE_CHUNKS)]
        replace_waveform(ui, lfo, f'LFO {channel + 1} line', lfo_handles, range(0, 96, 3), (6, 192))
        filter_colour = 'ff' + mpc_filter_panels.RESPONSE_COLOURS[channel][1:]
        view_specs = (
            (filter_detail, [f'FilterResponse{suffix}{channel}' for suffix in ('', 'PreviewA', 'PreviewB')],
             0, DETAIL_FILTER_CHUNKS, mpc_filter_panels.NATIVE_PLOT_WIDTH, mpc_filter_panels.NATIVE_PLOT_HEIGHT),
            (main, [f'MainFilterResponse{channel}_{bank}' for bank in range(3)],
             3 * DETAIL_FILTER_CHUNKS, MAIN_FILTER_CHUNKS, mpc_main_panel.PLOT_WIDTH, mpc_main_panel.PLOT_HEIGHT),
        )
        for root, views, offset, count, width, height in view_specs:
            for bank, view in enumerate(views):
                mount = unique(root, lambda node: get(component(node), 'type') == view, view)
                _, _, plot_width, clip_height = dimensions(mount)
                if plot_width != width or clip_height >= height:
                    raise ValueError(f'Unexpected clipped filter viewport in {view}')
                nodes = children(by_name[view])
                shields = [node for node in nodes if get(component(node), 'type') == 'NativeGraphReadOnlyShield']
                if (len(shields) != int(root is filter_detail) or
                        any(dimensions(node) != (0, 0, width, height) for node in shields) or
                        any(not get(component(node), 'type').startswith('NativeCurveCell')
                            for node in nodes if node not in shields)):
                    raise ValueError(f'Unexpected scalar filter contents in {view}')
                trace = [native_path(ui, f'{view} Path {chunk + 1}', (0, 0, width, height),
                            handle(filter_carrier(channel, offset + bank * count + chunk)),
                            filter_colour) for chunk in range(count)]
                nodes[:] = trace + shields

    install_envelope_plots(ui, tabs, by_name, by_id, aliases, handle)
    thin_wavetable_references(tui)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--tui', type=Path, required=True)
    parser.add_argument('--parameters', type=Path, required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.sdk/'tools'))
    import gen_ui as ui

    tui = json.loads(args.tui.read_text(), object_pairs_hook=ui.Obj)
    install(ui, tui, json.loads(args.parameters.read_text()))
    temporary = args.tui.with_name('.all-plot-paths-TUI.json')
    temporary.write_text(dump_tui(ui, tui) + '\n')
    temporary.replace(args.tui)
    print('All-plot Path profile mounted for MAIN, OSC, FILTER and LFO')


if __name__ == '__main__':
    main()
