"""Check every mounted Path against the dense scalar-renderer baseline."""

import argparse
import copy
import json
from pathlib import Path
import re
import sys
import unittest


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'mpc-skin/scripts'))
import mpc_all_plot_path_skin as paths
import mpc_dense_skin
import mpc_graphics as graphics
from mpc_parameter_catalog import ENVELOPE_PLOT_PATHS, ENVELOPE_PLOT_VIEWS, envelope_plot_key, sort_key
import mpc_host_parameters as host
from mpc_editor_path_skin import children, component, dimensions
from mpc_navigation import get


def scene(tui):
    return get(tui, 'pageData')


def groups(tui):
    return {get(row, 'key'): get(row, 'value') for row in
            get(get(scene(tui), 'componentDefinitions'), 'localComponentDefinitions')}


def tabs(tui):
    return {(get(tab, 'fnKeyIndex'), get(tab, 'fnKeySubIndex')): children(get(tab, 'componentDefinition'))
            for tab in get(scene(tui), 'tabs')}


def name(node):
    return get(component(node), 'name')


def kind(node):
    return get(component(node), 'type')


class AllPlotPathTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        project = ROOT/'mpc/Virion'
        cls.parameters = json.loads((project/'parameters.json').read_text())
        cls.by_id = {parameter['id']: index for index, parameter in enumerate(cls.parameters)}
        cls.aliases = graphics.native_mpc_parameter_aliases(cls.parameters)
        cls.original = json.loads((project/'skins/TUI.json').read_text(), object_pairs_hook=ui.Obj)
        cls.links = json.loads((project/'skins/Q-Links.json').read_text(), object_pairs_hook=ui.Obj)
        cls.before = copy.deepcopy(cls.original)
        table = [[depth / 99] * 13 for depth in range(100)]
        mpc_dense_skin.install(ui, cls.before, cls.parameters, [table] + [None] * 99, depth_count=100)
        cls.after = copy.deepcopy(cls.before)
        paths.install(ui, cls.after, cls.parameters)

    def assert_path(self, node, carrier, bounds, colour):
        index = self.by_id[carrier]
        data = get(component(node), 'data')
        self.assertEqual(kind(node), 'Path')
        self.assertEqual(dimensions(node), bounds)
        self.assertEqual(get(get(node, 'bounds'), 'acceptsHWFocus'), 'No')
        self.assertEqual(get(data, 'handleName'), f'Parameter {self.aliases.get(index, index)}')
        self.assertEqual(get(data, 'path'), '')
        self.assertFalse(get(data, 'drawPath'))
        self.assertEqual(get(data, 'colour'), colour)

    def test_scope_tiles_match_original_viewports_and_retain_page_controls(self):
        before, after = tabs(self.before), tabs(self.after)
        for coordinate in before:
            with self.subTest(coordinate=coordinate):
                scalar_name = r'((?:Overview source|Source) [1-3] scope|LFO [12] line) \d+'
                path_name = r'((?:Overview source|Source) [1-3] scope|LFO [12] line) Path \d+'
                def controls(nodes, pattern):
                    return [node for node in nodes
                            if not re.fullmatch(pattern, name(node)) and not kind(node).startswith('SharedADSREnvelope_')]
                self.assertEqual(controls(before[coordinate], scalar_name), controls(after[coordinate], path_name))
                for first in before[coordinate]:
                    match = re.fullmatch(scalar_name, name(first))
                    if match is None or not name(first).endswith(' 0'):
                        continue
                    prefix = match[1]
                    channel = next(int(word) - 1 for word in prefix.split() if word.isdigit())
                    x, y, width, height = dimensions(first)
                    step = (width - 1) // 3
                    tiles = [node for node in after[coordinate] if name(node).startswith(prefix + ' Path ')]
                    self.assertEqual(len(tiles), 96)
                    for chunk, node in enumerate(tiles):
                        if coordinate == (0, 0):
                            identity = graphics.native_table_key(channel, *divmod(chunk, 25))
                        else:
                            graph = 'lfo' if prefix.startswith('LFO') else 'wave'
                            identity = graphics.key(0, graph, channel, chunk)
                        self.assert_path(node, identity, (x + step*chunk, y, step+1, height), paths.ACTIVE_COLOUR)
                        self.assertEqual(get(get(node, 'bounds'), 'additionalInvalidatingHandles'),
                                         get(get(first, 'bounds'), 'additionalInvalidatingHandles'))

    def test_linear_attack_keeps_native_decay_fade_release_and_touch_controls(self):
        old_tabs, new_tabs = tabs(self.before), tabs(self.after)
        old_groups, new_groups = groups(self.before), groups(self.after)
        mounts = 0
        for coordinate, nodes in old_tabs.items():
            for old in nodes:
                component_name = kind(old)
                if not component_name.startswith('SharedADSREnvelope_'):
                    continue
                mounts += 1
                new, = [node for node in new_tabs[coordinate] if name(node) == name(old)]
                untouched = copy.deepcopy(new)
                remaps = get(get(untouched, 'handle remapping'), 'map')
                count = len(ENVELOPE_PLOT_PATHS)
                self.assertEqual([get(entry, 'key') for entry in remaps[-count:]],
                                 ['EnvelopePlot' + role[0].upper() + role[1:] for role in ENVELOPE_PLOT_PATHS])
                for row in remaps[-count:]:
                    physical = int(get(row, 'value').split()[-1])
                    canonical = next(index for index, alias in self.aliases.items() if alias == physical)
                    self.assertTrue(self.parameters[canonical]['id'].startswith('visual.envelope.'))
                    self.assertTrue(self.parameters[canonical]['readonly'])
                del remaps[-count:]
                self.assertEqual(untouched, old)
                previous, = children(old_groups[component_name])
                base, *overlays = children(new_groups[component_name])
                original_data = dict(get(component(previous), 'data'))
                original_data['attackShapeHandle'] = 'Invalid'
                base_data = dict(get(component(base), 'data'))
                self.assertEqual({key:value for key,value in base_data.items() if 'Colour' not in key},
                                 {key:value for key,value in original_data.items() if 'Colour' not in key})
                self.assertEqual(base_data['curveType'], 'Quadratic')
                for path in overlays[:count]:
                    self.assertEqual(kind(path), 'Path')
                    self.assertFalse(get(get(component(path), 'data'), 'drawPath'))
                    self.assertEqual(get(get(path, 'bounds'), 'acceptsHWFocus'), 'No')
                if component_name.startswith('SharedADSREnvelope_0_'):
                    self.assertEqual(len(overlays), count+1)
                    controls_data = dict(get(component(overlays[-1]), 'data'))
                    for colour in ('backgroundColour','lineColour','fillColour','highlightColour'):
                        self.assertEqual(controls_data[colour], '00000000')
                        controls_data[colour] = original_data[colour]
                    self.assertEqual(controls_data, original_data)
                else:
                    self.assertEqual(len(overlays), count)
        self.assertEqual(mounts, 6)

    def test_wavetable_surfaces_preserve_references_shields_and_phase_guide_gates(self):
        before, after = groups(self.before), groups(self.after)
        old_lookups = {get(entry, 'key'): get(entry, 'value') for entry in get(scene(self.before), 'replacementStrings')}
        new_lookups = {get(entry, 'key'): get(entry, 'value') for entry in get(scene(self.after), 'replacementStrings')}
        self.assertEqual(set(old_lookups), set(new_lookups))
        reduced_handles = set()
        surfaces = [key for key in before if key.startswith('NativeWavetableSurface')]
        self.assertEqual(len(surfaces), 4)
        for mount in surfaces:
            number = int(mount[-1])
            main = 'Overview' in mount
            old_nodes, nodes = children(before[mount]), children(after[mount])
            old_static = [node for node in old_nodes if not name(node).startswith(('Wavetable focus ', 'Wavetable phase guide '))]
            static = [node for node in nodes if not name(node).startswith(('Wavetable focus ', 'Wavetable phase guide '))]
            self.assertEqual(static, old_static)
            dense, = [node for node in static if name(node) == 'Dense wavetable reference']
            handle = get(get(component(dense), 'data'), 'handleName')
            reduced_handles.add(handle)
            original, = [path for path in old_lookups[handle] if path]
            reduced, = [path for path in new_lookups[handle] if path]
            self.assertEqual(len(new_lookups[handle]), 100)
            original_rows = original.removesuffix(' z').split(' z ')
            reduced_rows = reduced.removesuffix(' z').split(' z ')
            self.assertEqual(len(original_rows), 100)
            self.assertEqual(len(reduced_rows), 50)
            indices = [original_rows.index(row) for row in reduced_rows]
            self.assertEqual((indices[0], indices[-1]), (0, 99))
            self.assertTrue(all(right-left in (2, 3) for left,right in zip(indices, indices[1:])))
            trace = [node for node in nodes if name(node).startswith('Wavetable focus Path ')]
            self.assertEqual(len(trace), 25)
            self.assertEqual(nodes[nodes.index(dense)+1:nodes.index(dense)+1+len(trace)], trace)
            for chunk, node in enumerate(trace):
                identity = (graphics.native_table_key(number, *divmod(chunk, 25)) if main
                            else graphics.key(0, 'wave', number, chunk))
                bounds = (288, 0, 577 - 288, 204) if not main and chunk >= 13 else dimensions(dense)
                self.assert_path(node, identity, bounds, paths.ACTIVE_COLOUR)
            old_guides = [node for node in old_nodes if name(node).startswith('Wavetable phase guide ')]
            guides = [node for node in nodes if name(node).startswith('Wavetable phase guide ')]
            for old, new in zip(old_guides, guides, strict=True):
                self.assertEqual(get(old, 'bounds'), get(new, 'bounds'))
                if kind(old) == 'Separator':
                    self.assertEqual(old, new)
                else:
                    self.assertEqual(kind(new), 'Path')
                    data = get(component(new), 'data')
                    self.assertFalse(get(data, 'drawPath'))
                    self.assertEqual(get(data, 'path'), '')
                    self.assertRegex(get(data, 'handleName'),
                                     r"^Fixed/.*displayString 'm \d+ \d+(?: l \d+ \d+){7} z' name 'Guide' value 1$")
        self.assertEqual(len(reduced_handles), 4)
        for handle in set(old_lookups) - reduced_handles:
            self.assertEqual(old_lookups[handle], new_lookups[handle])

    def test_filter_keeps_all_original_projection_and_visibility_banks(self):
        old, new = groups(self.before), groups(self.after)
        for channel, colour in enumerate(('ffff304a', 'ffd5d8dc')):
            views = (
                ([f'FilterResponse{suffix}{channel}' for suffix in ('', 'PreviewA', 'PreviewB')], 0, 32, (0, 0, 434, 112)),
                ([f'MainFilterResponse{channel}_{bank}' for bank in range(3)], 96, 24, (0, 0, 241, 58)),
            )
            filter_points = (*graphics.NATIVE_FILTER_POINTS, *range(1, 22, 2))
            for names, offset, count, bounds in views:
                for bank, key in enumerate(names):
                    original, updated = children(old[key]), children(new[key])
                    shields = [node for node in original if kind(node) == 'NativeGraphReadOnlyShield']
                    self.assertEqual(updated[count:], shields)
                    for chunk, node in enumerate(updated[:count]):
                        point = filter_points[offset + bank*count + chunk]
                        identity = (graphics.end_key('filter', channel) if point == 288
                                    else graphics.key(0, 'filter', channel, point))
                        self.assert_path(node, identity, bounds, colour)

    def test_grouped_host_projection_preserves_all_prior_slots_and_qlinks(self):
        links = copy.deepcopy(self.links)
        _, before = host.project(ui, copy.deepcopy(self.before), links, self.parameters, grouped=True)
        candidate_links = copy.deepcopy(self.links)
        projected, after = host.project(ui, copy.deepcopy(self.after), candidate_links, self.parameters,
                                        grouped=True, prior_mapping=before)
        self.assertEqual(candidate_links, links)
        self.assertEqual(after[:len(before)], before)
        osc_carriers = {self.by_id[graphics.native_table_key(osc, *divmod(chunk, 25))]
                        for osc in range(3) for chunk in range(96)}
        filter_carriers = {self.by_id[graphics.key(0, 'filter', channel, point)]
                           for channel in range(2) for point in range(1, 22, 2)}
        envelope_carriers = {self.by_id[envelope_plot_key(prefix, view, part)]
                             for prefix, view, *_ in ENVELOPE_PLOT_VIEWS
                             for part in ENVELOPE_PLOT_PATHS}
        self.assertEqual(len(osc_carriers | filter_carriers), 310)
        self.assertEqual(len(envelope_carriers), 42)
        self.assertTrue(all(self.parameters[index]['readonly'] for index in envelope_carriers))
        appended = after[len(before):]
        self.assertEqual(len(appended), 352)
        self.assertEqual(appended[:310],
                         sorted(osc_carriers | filter_carriers, key=lambda index: sort_key(index, self.parameters)))
        self.assertEqual(appended[310:], sorted(envelope_carriers))
        self.assertFalse(any(key.startswith('NativeWavetableFocus') for key in groups(projected)))
        for coordinate, nodes in tabs(projected).items():
            for node in nodes:
                if kind(node).startswith('NativeCurveCell'):
                    self.assertEqual(coordinate, (6, 0))
                    self.assertTrue(name(node).startswith('EQ response '))

    def test_rejects_nondense_input_without_partial_change(self):
        candidate = copy.deepcopy(self.original)
        with self.assertRaisesRegex(ValueError, 'dense wavetable reference'):
            paths.install(ui, candidate, self.parameters)
        self.assertEqual(candidate, self.original)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--sdk', type=Path, required=True)
    args, remaining = parser.parse_known_args()
    sys.path.insert(0, str(args.sdk/'tools'))
    import gen_ui as ui

    unittest.main(argv=[sys.argv[0], *remaining])
