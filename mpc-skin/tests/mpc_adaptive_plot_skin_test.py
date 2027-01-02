"""Validate adaptive graph placement and the stable MPC host projection."""

import argparse
import copy
import json
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'mpc-skin/scripts'))
import mpc_adaptive_plot_skin as adaptive
import mpc_all_plot_path_skin as paths
import mpc_dense_skin as dense
import mpc_host_parameters as host
import mpc_source_grid
from mpc_graphics import NATIVE_TABLE_FOCUS_LAYOUTS, NATIVE_TABLE_LAYERS, NATIVE_TABLE_POINTS
from mpc_graphics import key, native_table_available_key, native_table_focus_depth_key, native_table_key
from mpc_native_curves import LEVEL_HANDLES
from mpc_navigation import get
from mpc_parameter_catalog import ENVELOPE_PLOT_PATHS, ENVELOPE_PLOT_VIEWS, envelope_plot_key, sort_key


class AdaptivePlotSkinTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        project = ROOT / 'mpc/Virion'
        cls.parameters = json.loads((project/'parameters.json').read_text())
        cls.by_id = {parameter['id']: index for index, parameter in enumerate(cls.parameters)}
        cls.dense_tui = json.loads((project/'skins/TUI.json').read_text(), object_pairs_hook=ui.Obj)
        cls.raw_links = json.loads((project/'skins/Q-Links.json').read_text(), object_pairs_hook=ui.Obj)
        table = [[depth / 99] * 13 for depth in range(dense.HIGH_DEPTH_COUNT)]
        dense.install(ui, cls.dense_tui, cls.parameters, [table] + [None] * 99, depth_count=dense.HIGH_DEPTH_COUNT)
        cls.old_links = copy.deepcopy(cls.raw_links)
        _, cls.scalar = host.project(ui, copy.deepcopy(cls.dense_tui), cls.old_links, cls.parameters, grouped=True)
        legacy = copy.deepcopy(cls.dense_tui)
        cls.lfo_samples = [[.5] * 97] * adaptive.LFO_CHOICES
        cls.legacy_carriers = adaptive.install(ui, legacy, cls.parameters, cls.lfo_samples, oscillator_paths=False)
        cls.legacy_links = copy.deepcopy(cls.raw_links)
        cls.legacy_skin, cls.legacy_mapping = host.project(ui, legacy, cls.legacy_links, cls.parameters, grouped=True,
                                                           prior_mapping=cls.scalar, retire_unused_plots=True)

    def test_legacy_projection(self):
        parameters, by_id = self.parameters, self.by_id
        scalar, old_links = self.scalar, self.old_links
        skin, mapping, links = self.legacy_skin, self.legacy_mapping, self.legacy_links
        self.assertEqual(self.legacy_carriers, 140)
        self.assertEqual(old_links, links)
        old_table_paths = {by_id[native_table_key(osc, layer, point)]
                           for osc in range(2) for layer in range(2) for point in range(25)}
        envelope_ids = {envelope_plot_key(prefix, view, path)
                        for prefix, view, *_ in ENVELOPE_PLOT_VIEWS for path in ENVELOPE_PLOT_PATHS}
        demand_ids = {'ui.graphRequest.' + graph for graph in ('osc1', 'osc3', 'oscMix', 'filters', 'lfos')}
        old_tail = old_table_paths | {by_id[identity] for identity in envelope_ids | demand_ids}
        self.assertEqual(mapping[len(scalar):], sorted(old_tail, key=lambda index: sort_key(index, parameters)))
        retired = {old for old, new in zip(scalar, mapping) if new < 0}
        self.assertGreater(len(retired), 400)
        self.assertTrue(all(parameters[index]['id'].startswith('visual.') for index in retired))
        self.assertTrue(all(old == new or new < 0 for old, new in zip(scalar, mapping)))
        page = get(skin, 'pageData')
        tabs = get(page, 'tabs')
        definitions = host.reachable_definitions(page)
        used = host.bindings(tabs) | host.bindings(definitions)
        self.assertTrue(all(mapping[index] >= 0 for index in used))
        self.assertFalse(old_table_paths & {mapping[index] for index in used})
        self.assertEqual(len([k for k in definitions if get(k, 'key').startswith('AdaptiveFilter')]), 12)
        plot_definitions = [node for row in definitions
                            for node in adaptive.children(get(row, 'value'))
                            if get(adaptive.component(node), 'type') == 'Path']
        filter_paths = [node for node in plot_definitions
                        if get(adaptive.component(node), 'name').startswith('Filter path ')]
        wave_paths = [node for node in plot_definitions
                      if get(adaptive.component(node), 'name').startswith('Active wave path ')]
        self.assertEqual(len(filter_paths), 96)
        self.assertFalse(wave_paths)
        for node in filter_paths:
            self.assertIs(get(get(adaptive.component(node), 'data'), 'drawPath'), False)
        self.check_wavetable_highlights(tabs, definitions, mapping, by_id, parameters)
        references = {get(get(adaptive.component(node), 'data'), 'handleName')
                      for node in plot_definitions
                      if get(adaptive.component(node), 'name') == 'Dense wavetable reference'}
        reference_rows = [row for row in get(page, 'replacementStrings')
                          if get(row, 'key') in references]
        self.assertEqual(len(reference_rows), 4)
        for row in reference_rows:
            self.assertEqual(get(row, 'value')[0].count(' z'), 30)

        envelope_carriers = set()
        envelope_views = 0
        for tab in tabs:
            for mount in adaptive.children(get(tab, 'componentDefinition')):
                if get(adaptive.component(mount), 'type', '').startswith('SharedADSREnvelope_'):
                    remaps = get(get(mount, 'handle remapping'), 'map')
                    scoped = [get(r, 'value') for r in remaps
                              if get(r, 'value', '').startswith('TabLimited/')]
                    self.assertEqual(len(scoped), 5 + len(ENVELOPE_PLOT_PATHS))
                    for rule in remaps:
                        if get(rule, 'key').startswith('EnvelopePlot'):
                            slot, = host.bindings([get(rule, 'value')])
                            self.assertTrue(parameters[mapping[slot]]['readonly'])
                            envelope_carriers.add(parameters[mapping[slot]]['id'])
                    envelope_views += 1
        self.assertEqual(envelope_views, 6)
        self.assertEqual(envelope_carriers, envelope_ids)
        envelope_paths = [node for node in plot_definitions
                          if get(adaptive.component(node), 'name').startswith(('Linear Attack ', 'Sustain slope '))]
        self.assertEqual(len(envelope_paths), 2 * len(ENVELOPE_PLOT_PATHS))
        self.assertTrue(all(get(get(adaptive.component(node), 'data'), 'drawPath') is False
                            for node in envelope_paths))

    def test_native_oscillator_paths(self):
        candidate = copy.deepcopy(self.dense_tui)
        adaptive.install(ui, candidate, self.parameters, self.lfo_samples)
        links = copy.deepcopy(self.raw_links)
        prior = self.scalar + self.legacy_mapping[len(self.scalar):]
        vacant_slots = [slot for slot,index in enumerate(self.legacy_mapping) if index < 0]
        skin, mapping = host.project(ui, candidate, links, self.parameters, grouped=True,
                                     prior_mapping=prior, retire_unused_plots=True,
                                     vacant_slots=vacant_slots)
        self.assertEqual(len(mapping), len(self.legacy_mapping))
        self.assertEqual(links, self.legacy_links)
        self.assertEqual(mapping[len(self.scalar):len(prior)], self.legacy_mapping[len(self.scalar):])
        for old, new in zip(self.legacy_mapping, mapping):
            if old >= 0 and old != new:
                self.assertEqual(new, -1)
                self.assertTrue(self.parameters[old]['id'].startswith('visual.'))

        legacy_page = get(self.legacy_skin, 'pageData')
        page = get(skin, 'pageData')
        legacy_tabs = {get(tab, 'tabName'): tab for tab in get(legacy_page, 'tabs')}
        tabs = {get(tab, 'tabName'): tab for tab in get(page, 'tabs')}
        self.assertEqual(list(tabs), list(legacy_tabs))
        self.assertEqual(tabs['FILTER'], legacy_tabs['FILTER'])
        self.assertEqual(tabs['LFO'], legacy_tabs['LFO'])
        self.assertEqual(get(page, 'replacementStrings'), get(legacy_page, 'replacementStrings'))
        legacy_groups = {get(row, 'key'): get(row, 'value') for row in host.reachable_definitions(legacy_page)}
        definitions = host.reachable_definitions(page)
        groups = {get(row, 'key'): get(row, 'value') for row in definitions}
        self.assertFalse(any(kind.startswith('NativeWavetableFocus') for kind in groups))
        for kind, group in legacy_groups.items():
            if kind.startswith(('AdaptiveFilter', 'SharedADSREnvelope_')):
                self.assertEqual(groups[kind], group)
        used = host.bindings(list(tabs.values())) | host.bindings(definitions)
        self.assertTrue(all(0 <= index < len(mapping) and mapping[index] >= 0 for index in used))

        def component_name(node):
            return get(adaptive.component(node), 'name')

        scope_views = set()
        highlight_views = 0
        scope_prefix = r'((?:Overview source|Source) ([1-3]) scope)'
        for title in ('MAIN', 'Oscillators 1 + 2', 'Osc 3 / Unison / Noise / Punch'):
            main = title == 'MAIN'
            old_nodes = adaptive.children(get(legacy_tabs[title], 'componentDefinition'))
            nodes = adaptive.children(get(tabs[title], 'componentDefinition'))
            self.assertFalse(any(re.fullmatch(scope_prefix + r' \d+', component_name(node)) for node in nodes))
            for old in old_nodes:
                match = re.fullmatch(scope_prefix + ' 0', component_name(old))
                if not match:
                    continue
                prefix, number = match.groups()
                osc = int(number) - 1
                with self.subTest(tab=title, scope=osc+1):
                    scope_views.add((main, osc))
                    x, y, width, height = adaptive.dimensions(old)
                    step = (width - 1) // 3
                    tiles = [node for node in nodes if component_name(node).startswith(prefix + ' Path ')]
                    self.assertEqual(len(tiles), 96)
                    for chunk, tile in enumerate(tiles):
                        self.assertEqual(component_name(tile), f'{prefix} Path {chunk+1}')
                        carrier = native_table_key(osc, *divmod(chunk, NATIVE_TABLE_POINTS)) if main else key(0, 'wave', osc, chunk)
                        self.check_native_path(tile, mapping, carrier, (x+chunk*step, y, step+1, height))
                        self.assertEqual(get(get(tile, 'bounds'), 'additionalInvalidatingHandles'),
                                         get(get(old, 'bounds'), 'additionalInvalidatingHandles'))

            surfaces = [node for node in nodes if get(adaptive.component(node), 'type').startswith('NativeWavetableSurface')]
            self.assertEqual(surfaces, [node for node in old_nodes
                                       if get(adaptive.component(node), 'type').startswith('NativeWavetableSurface')])
            for surface in surfaces:
                kind = get(adaptive.component(surface), 'type')
                osc = int(kind[-1])
                with self.subTest(tab=title, highlight=osc+1):
                    highlight_views += 1
                    parts = adaptive.children(groups[kind])
                    reference, = [node for node in parts if component_name(node) == 'Dense wavetable reference']
                    previous_reference, = [node for node in adaptive.children(legacy_groups[kind])
                                           if component_name(node) == 'Dense wavetable reference']
                    self.assertEqual(reference, previous_reference)
                    trace = [node for node in parts if component_name(node).startswith('Wavetable focus Path ')]
                    self.assertEqual(len(trace), 25)
                    self.assertGreater(parts.index(trace[0]), parts.index(reference))
                    for chunk, tile in enumerate(trace):
                        self.assertEqual(component_name(tile), f'Wavetable focus Path {chunk+1}')
                        carrier = native_table_key(osc, 0, chunk) if main else key(0, 'wave', osc, chunk)
                        bounds = (288, 0, 289, 204) if not main and chunk >= 13 else adaptive.dimensions(reference)
                        self.check_native_path(tile, mapping, carrier, bounds)
        self.assertEqual(scope_views, {(main, osc) for main in (False, True) for osc in range(3)})
        self.assertEqual(highlight_views, 4)

    def check_native_path(self, node, mapping, carrier, bounds):
        entry = adaptive.component(node)
        self.assertEqual(get(entry, 'type'), 'Path')
        self.assertEqual(adaptive.dimensions(node), bounds)
        self.assertEqual(get(get(node, 'bounds'), 'acceptsHWFocus'), 'No')
        data = get(entry, 'data')
        self.assertIs(get(data, 'drawPath'), False)
        self.assertEqual(get(data, 'path'), '')
        self.assertEqual(get(data, 'colour'), paths.ACTIVE_COLOUR)
        handle = get(data, 'handleName')
        self.assertRegex(handle, r'^Parameter [0-9]+$')
        canonical = mapping[int(handle.split()[1])]
        self.assertEqual(canonical, self.by_id[carrier])
        self.assertTrue(self.parameters[canonical]['readonly'])

    def check_wavetable_highlights(self, tabs, definitions, mapping, by_id, parameters):
        by_name = {get(row, 'key'): get(row, 'value') for row in definitions}
        for title in ('MAIN', 'Oscillators 1 + 2'):
            tab = next(tab for tab in tabs if get(tab, 'tabName') == title)
            surfaces = [node for node in adaptive.children(get(tab, 'componentDefinition'))
                        if get(adaptive.component(node), 'type').startswith('NativeWavetableSurface')]
            self.assertEqual(len(surfaces), 2)
            for osc, surface in enumerate(surfaces):
                with self.subTest(tab=title, oscillator=osc+1):
                    expected_bounds = (385, 152) if title == 'MAIN' else (577, 204)
                    self.assertEqual(adaptive.dimensions(surface)[2:], expected_bounds)
                    mode = mapping.index(by_id[mpc_source_grid.mode_id(osc)])
                    available = mapping.index(by_id[native_table_available_key(osc)])
                    gates = get(get(surface, 'bounds'), 'additionalInvalidatingHandles')
                    self.assertIn(f'RangedEnabling/2/7/8/Parameter {mode}', gates)
                    self.assertIn(f'IndexedEnabling/1/2/Parameter {available}', gates)
                    nodes = adaptive.children(by_name[get(adaptive.component(surface), 'type')])
                    focus = [node for node in nodes
                             if get(adaptive.component(node), 'type').startswith('NativeWavetableFocus')]
                    self.assertEqual(len(focus), NATIVE_TABLE_FOCUS_LAYOUTS)
                    selector = mapping.index(by_id[native_table_focus_depth_key(osc)])
                    expected_samples = {by_id[native_table_key(osc, NATIVE_TABLE_LAYERS, point)]
                                        for point in range(0, NATIVE_TABLE_POINTS, 2)}
                    for depth, layout in enumerate(focus):
                        self.assertEqual(get(get(layout, 'bounds'), 'additionalInvalidatingHandles'),
                                         [f'IndexedEnabling/{depth}/{NATIVE_TABLE_FOCUS_LAYOUTS}/Parameter {selector}'])
                        curves = adaptive.children(by_name[get(adaptive.component(layout), 'type')])
                        self.assertEqual(len(curves), 8)
                        values = set()
                        for curve in curves:
                            cell = by_name[get(adaptive.component(curve), 'type')]
                            plot, = adaptive.children(cell)
                            self.assertEqual(get(adaptive.component(plot), 'type'), 'Envelope')
                            self.assertEqual(get(get(adaptive.component(plot), 'data'), 'lineColour'), 'ffff304a')
                            remaps = get(get(curve, 'handle remapping'), 'map')
                            levels = [get(rule, 'value') for rule in remaps if get(rule, 'key') in LEVEL_HANDLES]
                            self.assertEqual(len(levels), 4)
                            for level in levels:
                                self.assertRegex(level, r'^Parameter [0-9]+$')
                                slot, = host.bindings([level])
                                self.assertTrue(parameters[mapping[slot]]['readonly'])
                                values.add(mapping[slot])
                        self.assertEqual(values, expected_samples)

    def test_lfo_atlas_contains_full_outline(self):
        trace = adaptive.lfo_ribbon([0., 1.] * 48 + [0.])
        self.assertTrue(trace.startswith('m 0 380 l '))
        self.assertTrue(trace.endswith(' z'))
        self.assertIn('1152 383', trace)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--sdk', required=True, type=Path)
    args, rest = parser.parse_known_args()
    sys.path.insert(0, str(args.sdk/'tools'))
    import gen_ui as ui
    unittest.main(argv=[sys.argv[0], *rest])
