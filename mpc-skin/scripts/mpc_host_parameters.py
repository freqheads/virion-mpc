"""Publish only the parameter handles used by the standalone MPC skin."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import sys

from build_mpc_skin import dump_tui
from mpc_choice_panels import reuse_ti_matrix_rows
from mpc_graphics import NATIVE_MPC_PARAMETER_LIMIT, native_mpc_parameter_aliases
from mpc_navigation import get


PROFILE_NAME = 'virion-mpc-parameters.profile'
PROFILE_VERSION = 'VIRION_MPC_PARAMETERS_1'
HANDLE = re.compile(r'\bParameter (\d+)\b')


def strings(value):
    if isinstance(value, str):
        yield value
    elif isinstance(value, list):
        for item in value:
            yield from strings(item[1] if isinstance(item, tuple) else item)


def bindings(value):
    return {int(match[1]) for string in strings(value) for match in HANDLE.finditer(string)}


def reachable_definitions(page):
    definitions = get(get(page, 'componentDefinitions'), 'localComponentDefinitions')
    if get(get(page, 'componentDefinitions'), 'importFiles'):
        raise ValueError('Expected self-contained native MPC definitions')
    by_name = defaultdict(list)
    for row in definitions:
        by_name[get(row, 'key')].append(get(row, 'value'))
    tabs = get(page, 'tabs')
    scenes = [get(tab, 'componentDefinition') for tab in tabs]
    used = set()
    while scenes:
        scene = scenes.pop()
        components = [get(get(node, 'componentData'), 'type') for node in get(scene, 'componentsData', [])]
        overlays = [get(action, 'additionalData') for action in get(scene, 'actions', [])
                    if get(action, 'handler') == 'Show Overlay']
        for name in components + overlays:
            if name in by_name and name not in used:
                used.add(name)
                scenes.extend(by_name[name])
    return [row for row in definitions if get(row, 'key') in used]


def project(ui, tui, qlinks, parameters):
    """Rebind UI-only handles into the space below the last sound automation slot."""
    page = get(tui, 'pageData')
    definitions = get(get(page, 'componentDefinitions'), 'localComponentDefinitions')
    definitions[:] = reachable_definitions(page)
    tabs = get(page, 'tabs')
    aliases = native_mpc_parameter_aliases(parameters)
    physical = {p['id']: aliases.get(i, i) for i, p in enumerate(parameters)}
    reuse_ti_matrix_rows(ui, definitions, parameters, physical)
    definitions[:] = reachable_definitions(page)
    matrix_handles = {}
    for identity, index in physical.items():
        choice = re.fullmatch(r'ui\.choice\.(?:mod|matrix)\d+(?:\.target\d+)?\.(source|destination)\.(cursor|page)', identity)
        if choice:
            group='matrixDestination' if '.target' in identity else choice[1]
            matrix_handles[index] = physical[f'ui.modulation.{group}.{choice[2]}']
        ti_choice = re.fullmatch(r'ui\.choice\.ui\.tiMatrix\.\d+\.(source|dest[0-2])\.(cursor|page)', identity)
        if ti_choice:
            role = 'source' if ti_choice[1] == 'source' else 'destination'
            matrix_handles[index] = physical[f'ui.tiMatrix.shared.{role}.{ti_choice[2]}']

    def rewrite(value, handles):
        if isinstance(value, ui.Obj):
            return ui.Obj([(key, rewrite(item, handles)) for key, item in value])
        if isinstance(value, list):
            return [rewrite(item, handles) for item in value]
        if isinstance(value, str):
            return HANDLE.sub(lambda match: f'Parameter {handles.get(int(match[1]), int(match[1]))}', value)
        return value

    # The visible panel still owns Open and Confirm. The shared controls only
    # carry the highlighted item and page within the active modulation menu.
    tabs[:] = rewrite(tabs, matrix_handles)
    definitions[:] = rewrite(definitions, matrix_handles)
    links = [get(qlinks, 'Program Mode Q-Links'),
             *(get(row, 'Q-Links') for row in get(get(qlinks, 'Screen Mode Q-Links'), 'map'))]
    link_indices = {index for mapping in links for _, index in mapping if index >= 0}
    used = bindings(tabs) | bindings(definitions) | link_indices

    canonical = {physical: index for index, physical in aliases.items()}
    sound = {aliases.get(index, index) for index, parameter in enumerate(parameters)
             if not parameter.get('readonly') and not parameter['id'].startswith(('browser.', 'ui.', 'visual.'))}
    browser_commands = {aliases.get(index, index) for index, parameter in enumerate(parameters)
                        if parameter['id'] in ('browser.previous', 'browser.next') or
                        parameter['id'].startswith('browser.load.')}
    count = max(max(sound) + 1, len(used | sound))
    if not all(0 <= index < NATIVE_MPC_PARAMETER_LIMIT for index in used | sound) or count >= len(parameters):
        raise ValueError('The full skin cannot be compacted within the MPC parameter range')
    remap = {index: index for index in used | sound if index < count}
    free = (index for index in range(count) if index not in remap and index not in browser_commands)
    for index in sorted(used - remap.keys()):
        slot = next(free, None)
        if slot is None:
            raise ValueError('No spare MPC handle for the remaining editor controls')
        remap[index] = slot

    replacements = get(page, 'replacementStrings')
    replacements[:] = [row for row in replacements
                       if bindings(row) <= remap.keys()]
    for mapping in links:
        mapping[:] = [(key, remap[index] if index >= 0 else index) for key, index in mapping]
    projection = [-1] * count
    for old, new in remap.items():
        projection[new] = canonical.get(old, old)
    if len(set(projection) - {-1}) != len(remap):
        raise ValueError('Duplicate canonical parameter in MPC projection')
    return rewrite(tui, remap), projection


def install(ui, plugin_folder, parameters_path):
    skins = plugin_folder / 'Plugin Skins'
    tui_path = skins / 'TUI.json'
    links_path = skins / 'Q-Links.json'
    tui = json.loads(tui_path.read_text(), object_pairs_hook=ui.Obj)
    links = json.loads(links_path.read_text(), object_pairs_hook=ui.Obj)
    parameters = json.loads(parameters_path.read_text())
    projected, mapping = project(ui, tui, links, parameters)
    tui_path.write_text(dump_tui(ui, projected) + '\n')
    links_path.write_text(ui.dump_json(links) + '\n')
    profile = plugin_folder / 'Content' / PROFILE_NAME
    profile.write_text(f'{PROFILE_VERSION} {len(parameters)} {len(mapping)}\n' +
                       ' '.join(map(str, mapping)) + '\n')
    bound = sum(index >= 0 for index in mapping)
    print(f'MPC parameters: {len(mapping)} advertised slots, {bound} bound, from {len(parameters)} internal values.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--parameters', type=Path, required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.sdk / 'tools'))
    import gen_ui as ui
    install(ui, args.plugin, args.parameters)


if __name__ == '__main__':
    main()
