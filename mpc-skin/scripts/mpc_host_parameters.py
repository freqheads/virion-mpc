"""Publish only the parameter handles used by the standalone MPC skin."""

import argparse
from collections import defaultdict
import copy
import json
from pathlib import Path
import re
import sys

from build_mpc_skin import dump_tui, readable_size
from mpc_choice_panels import (
    ITEM_SIZE, PAGE_SIZE, close_items, item_button, item_grid, item_panel, mount_item_panel,
)
from mpc_graphics import NATIVE_MPC_PARAMETER_LIMIT, native_mpc_parameter_aliases, native_table_key
import mpc_matrix_choice_picker
from mpc_navigation import NATIVE_FUNCTION_KEYS, get
from mpc_parameter_catalog import ENVELOPE_SLOPES, sort_key
from mpc_effects import LEGACY_INSERT_BYPASS_KEYS


PROFILE_NAME = 'virion-mpc-parameters.profile'
PROFILE_VERSION = 'VIRION_MPC_PARAMETERS_1'
# V2 stored separate picker names. V3 keeps the live host names and stores only the permutation.
GROUPED_PROFILE_VERSION = 'VIRION_MPC_PARAMETERS_3'
SPARSE_GROUPED_PROFILE_VERSION = 'VIRION_MPC_PARAMETERS_4'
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


def install_shared_picker(ui, definitions, tabs, physical):
    """One modal is mounted per tab rather than one subtree per dropdown."""
    def handle(name):
        return f"Parameter {physical['ui.choice.shared.'+name]}"

    def label(name, bounds, *, target=None, caption=None, size=23, align='left verticallyCentred', gates=None):
        data=ui.label_data('Value' if target else 'Text','fff4f3ef',readable_size(size),align,text=caption)
        return ui.entry(name,'Label',data,bounds,'No','Hide' if gates else 'Show','Always',
                        remap=[('Data',target)] if target else (),invalidating=gates)

    command=handle('command')
    def close_caption(x,y,width,height):
        return label('Close caption',f'{x} {y} {width} {height}',caption='×',size=32,
                     align='horizontallyCentred verticallyCentred')

    def cell(row,_page,x,y):
        width,height=ITEM_SIZE
        visible=[f"RangedEnabling/{row+1}/{PAGE_SIZE}/{PAGE_SIZE+1}/{handle('count')}"]
        return [label(f'Option {row+1} label',f'{x+18} {y} {width-36} {height}',
                      target=handle(f'row{row}'),gates=visible),
                item_button(ui,f'Option {row+1}',row+1,f'{x} {y} {width} {height}',command,14,gates=visible)]

    children=[label('Choice title','38 16 920 48',target=handle('title'),size=27),
              *close_items(ui,close_caption,command,13,14),
              *item_grid(PAGE_SIZE,cell)]
    for title,code,x in (('Previous',11,422),('Next',12,708)):
        bounds=f'{x} 560 150 48'
        children.append(label(title+' caption',bounds,caption=title,size=17,align='horizontallyCentred verticallyCentred'))
        children.append(item_button(ui,title,code,bounds,command,14,style='page',invalid='Show'))
    children.append(label('Page number','582 560 116 48',target=handle('page'),size=17,
                          align='horizontallyCentred verticallyCentred'))
    key='NativeSharedChoicePicker'
    scene=item_panel(ui,children,handle('confirm'))
    by_name={get(definition,'key'):get(definition,'value') for definition in definitions}
    tab_roots=[get(tab,'componentDefinition') for tab in tabs]

    def has_picker(root):
        pending=[root]
        visited=set()
        while pending:
            current=pending.pop()
            kinds=[get(get(node,'componentData'),'type') for node in get(current,'componentsData')]
            if any(kind.startswith('ChoicePanel') for kind in kinds):
                return True
            overlays=[get(action,'additionalData') for action in get(current,'actions',[])
                      if get(action,'handler')=='Show Overlay']
            for name in kinds+overlays:
                if name in by_name and name not in visited:
                    visited.add(name)
                    pending.append(by_name[name])
        return False

    roots_with_pickers=[root for root in tab_roots if has_picker(root)]
    for root in [*tab_roots,*by_name.values()]:
        nodes=get(root,'componentsData')
        nodes[:]=[node for node in nodes if not get(get(node,'componentData'),'type').startswith('ChoicePanel')]
    definitions.append(ui.obj(('key',key),('value',scene)))
    for root in roots_with_pickers:
        get(root,'componentsData').append(mount_item_panel(ui,'Shared selection options',key,handle('cursor'),
                                                          [f"IndexedEnabling/1/4/{handle('open')}"]))


def project(ui, tui, qlinks, parameters, *, grouped=False, prior_mapping=(), retire_unused_plots=False,
            vacant_slots=()):
    """Project the skin and Q-Links onto one shared host parameter ordering."""
    page = get(tui, 'pageData')
    definitions = get(get(page, 'componentDefinitions'), 'localComponentDefinitions')
    definitions[:] = reachable_definitions(page)
    tabs = get(page, 'tabs')
    aliases = native_mpc_parameter_aliases(parameters)
    physical = {p['id']: aliases.get(i, i) for i, p in enumerate(parameters)}
    install_shared_picker(ui,definitions,tabs,physical)
    for tab in tabs:
        if get(tab,'tabName')=='MATRIX':
            mpc_matrix_choice_picker.install(ui,definitions,tab,physical,parameters)
    definitions[:] = reachable_definitions(page)

    def rewrite(value, handles):
        if isinstance(value, ui.Obj):
            return ui.Obj([(key, rewrite(item, handles)) for key, item in value])
        if isinstance(value, list):
            return [rewrite(item, handles) for item in value]
        if isinstance(value, str):
            return HANDLE.sub(lambda match: f'Parameter {handles.get(int(match[1]), int(match[1]))}', value)
        return value

    links = [get(qlinks, 'Program Mode Q-Links'),
             *(get(row, 'Q-Links') for row in get(get(qlinks, 'Screen Mode Q-Links'), 'map'))]
    link_indices = {index for mapping in links for _, index in mapping if index >= 0}
    canonical = {physical: index for index, physical in aliases.items()}
    for index in link_indices:
        identity=parameters[canonical.get(index,index)]['id']
        if identity.startswith('visual.'):
            raise ValueError(f'Plot/display output cannot be a Q-Link target: {identity}')
    used = bindings(tabs) | bindings(definitions) | link_indices
    backing_slots=set(aliases.values())
    hidden = {physical[p['id']] for index,p in enumerate(parameters)
              if (p.get('hostHidden') or p.get('retired')) and index not in backing_slots}
    if used & hidden:
        raise ValueError('MPC skin references an unpublished parameter')
    # Preserve the existing read-only diagnostic slot. The Settings lamps
    # use the older combined health handle for native visibility.
    used.add(physical['visual.settings.voiceSteal'])
    # Keep the existing diagnostic handle when the visible status line uses
    # the new combined reason/cumulative-count readout.
    used.add(physical['visual.settings.audioIssue'])
    # The native Fade uses the sustain-slope control directly. Keep the
    # former level readbacks in their published positions.
    used.update(physical[f'visual.envelope.{prefix}.fade'] for prefix in ENVELOPE_SLOPES)
    # Keep the old EQ response slots when the skin uses adaptive Paths.
    used.update(index for identity,index in physical.items() if identity.startswith('visual.eq.'))
    # Removing the Virion-only insert switches must not shift existing MPC
    # automation. Keep the old slots as hidden, nonautomatable state carriers.
    used.update(physical[key] for key in LEGACY_INSERT_BYPASS_KEYS)
    # Retain the retired row-drag slot so it cannot shift the wheel or the
    # later browser bindings in an existing MPC project.
    if 'browser.drag' in physical:
        used.add(physical['browser.drag'])
    # Keep the former filter and FX view selectors and Filter Common Q-Link
    # carriers at their existing host indices.
    used.update(index for identity,index in physical.items()
                if identity in ('ui.filter.settings','ui.fx.details')
                or identity.startswith('ui.filterCommon.link'))
    # Keep both former oscillator-panel FM aliases from shifting host slots.
    used.update(physical[key] for key in ('ui.osc2.link8', 'ui.osc2.link16') if key in physical)
    # Keep the category mask and legacy action and grid slots in their original
    # positions. The virtual list fills the rest of the old grid's slots.
    used.update(index for identity,index in physical.items()
                if identity in ('browser.categories','browser.categoryCommand')
                or identity.startswith('visual.browserCategorySelected.'))
    # The searchable Soft Knob picker uses shared result rows. Preserve
    # the older menu handles so existing MPC slots do not shift.
    for slot in range(3):
        for suffix in ('confirm', 'cursor', 'open'):
            used.add(physical[f'ui.choice.tiModulation.softDestination{slot}.{suffix}'])
    # Keep the published category editor slots so removing the editor cannot
    # move unrelated MPC host parameters. Only the two readouts remain live.
    used.update(index for identity,index in physical.items() if identity.startswith('ui.presetCategories.'))
    used.add(physical['ui.softDestinationPicker.mode'])
    # Preserve the published picker slots replaced by dedicated filter controls.
    for identity in ('filter1EnvelopePositive','filter2EnvelopePositive','filterEnvelopeSlope','filterCutoffLink'):
        for suffix in ('open','cursor','confirm'):
            used.add(physical[f'ui.choice.{identity}.{suffix}'])
    # Native Quality is a seven-bit knob. Its retired oversampling menu must
    # keep all three published slots so later MPC bindings retain their IDs.
    for suffix in ('open','cursor','confirm'):
        used.add(physical[f'ui.choice.effects.distortionQuality.{suffix}'])

    sound = {aliases.get(index, index) for index, parameter in enumerate(parameters)
             if not parameter.get('readonly') and not parameter['id'].startswith(('browser.', 'ui.', 'visual.'))}
    published = used | sound
    if prior_mapping and not grouped:
        raise ValueError('A prior grouped mapping requires grouped host parameters')
    # A renderer comparison must preserve the exact prior host indices even
    # when fewer widgets bind the old visual outputs.
    prior_order = [aliases.get(index,index) for index in prior_mapping]
    prior_slots = set(prior_order)
    retain=prior_slots
    if retire_unused_plots:
        if not prior_slots:
            raise ValueError('Adaptive plots require a baseline host projection')
        old_plots={physical[parameter['id']] for parameter in parameters
                   if parameter['id'].startswith(('visual.filter.', 'visual.curve.', 'visual.lfo.',
                                                   'visual.table.surface.', 'visual.envelope.'))}
        retain=prior_slots-old_plots
        # The previous adaptive skin published 25 Path carriers per wavetable
        # view. Reserve their original indices so the envelope overlays that
        # follow them retain their published assignments.
        published.update(physical[native_table_key(osc, layer, point)]
                         for osc in range(2) for layer in range(2) for point in range(25))
    published.update(retain)
    count = len(published|prior_slots) if grouped else max(max(sound) + 1, len(published))
    if not all(0 <= index < NATIVE_MPC_PARAMETER_LIMIT for index in published) or count >= len(parameters):
        raise ValueError('The full skin cannot be compacted within the MPC parameter range')
    if grouped:
        ordered = prior_order.copy()
        added = iter(sorted(published-prior_slots, key=lambda old: sort_key(canonical.get(old, old), parameters)))
        for slot in vacant_slots:
            if ordered[slot] in published:
                continue
            replacement = next(added, None)
            if replacement is None:
                break
            ordered[slot] = replacement
        ordered.extend(added)
        count = len(ordered)
        remap = {old: new for new, old in enumerate(ordered) if old in published}
    else:
        # The legacy profile keeps sound automation and former automation slots pinned.
        reserved = {aliases.get(index, index) for index, parameter in enumerate(parameters)
                    if parameter.get('reserveHostSlot')}
        browser_commands = {aliases.get(index, index) for index, parameter in enumerate(parameters)
                            if parameter['id'] in ('browser.previous', 'browser.next') or
                            parameter['id'].startswith('browser.load.')}
        # Allocate the new plot carriers after the existing overflow handles,
        # too. A free native alias can already be an occupied legacy host slot.
        eq_paths = {index for identity,index in physical.items()
                    if identity.startswith('visual.eqPath.') and index in used}
        remap = {index: index for index in published - eq_paths if index < count}
        free = (index for index in range(count) if index not in remap and index not in reserved and index not in browser_commands)
        for index in sorted(used - remap.keys() - eq_paths) + sorted(eq_paths):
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


def four_knob_links(links):
    variant=copy.deepcopy(links)
    # Swap the bank slots after remapping so every parameter keeps its host ID.
    swaps={(NATIVE_FUNCTION_KEYS.index(name)+1,subtab):moves for name,subtab,moves in (
        ('MAIN',1,[(13,5),(14,6),(15,7),(16,8)]),
        ('SETTINGS',2,[(12,16)]),
    )}
    for row in get(get(variant,'Screen Mode Q-Links'),'map'):
        moves=swaps.get((get(row,'Tab'),get(row,'SubTab')),())
        slots=get(row,'Q-Links')
        values=dict(slots)
        for first,second in moves:
            left,right=f'Q-Link {first}',f'Q-Link {second}'
            values[left],values[right]=values[right],values[left]
        slots[:]=[(key,values[key]) for key,_ in slots]
    return variant


def install(ui, plugin_folder, parameters_path, *, grouped=False, prior_tui=None,
            retire_unused_plots=False, baseline_profile=None, scalar_oscillator_tui=None):
    skins = plugin_folder / 'Plugin Skins'
    tui_path = skins / 'TUI.json'
    links_path = skins / 'Q-Links.json'
    tui = json.loads(tui_path.read_text(), object_pairs_hook=ui.Obj)
    links = json.loads(links_path.read_text(), object_pairs_hook=ui.Obj)
    parameters = json.loads(parameters_path.read_text())
    prior_mapping=()
    vacant_slots=()
    if prior_tui is not None:
        baseline=json.loads(prior_tui.read_text(),object_pairs_hook=ui.Obj)
        _,prior_mapping=project(ui,baseline,copy.deepcopy(links),parameters,grouped=grouped)
    if baseline_profile is not None:
        if not prior_mapping or not grouped:
            raise ValueError('A baseline profile requires the unprojected grouped comparison skin')
        baseline_profile.write_text(f'{GROUPED_PROFILE_VERSION} {len(parameters)} {len(prior_mapping)}\n' +
                                    ' '.join(map(str, prior_mapping)) + '\n')
    if scalar_oscillator_tui is not None:
        scalar_oscillators = json.loads(scalar_oscillator_tui.read_text(), object_pairs_hook=ui.Obj)
        _, previous = project(ui, scalar_oscillators, copy.deepcopy(links), parameters,
                              grouped=grouped, prior_mapping=prior_mapping, retire_unused_plots=True)
        # Retain the original reservations for retired slots and the published
        # adaptive tail. A returning carrier can then reuse its old index.
        prior_mapping += previous[len(prior_mapping):]
        vacant_slots = (slot for slot,index in enumerate(previous) if index < 0)
    projected, mapping = project(ui, tui, links, parameters, grouped=grouped,
                                 prior_mapping=prior_mapping,retire_unused_plots=retire_unused_plots,
                                 vacant_slots=vacant_slots)
    tui_path.write_text(dump_tui(ui, projected) + '\n')
    standard_links = ui.dump_json(links) + '\n'
    links_path.write_text(standard_links)
    (skins/'Q-Links - 4by4.json').write_text(standard_links)
    (skins/'Q-Links - 1by4.json').write_text(ui.dump_json(four_knob_links(links)) + '\n')
    profile = plugin_folder / 'Content' / PROFILE_NAME
    version = GROUPED_PROFILE_VERSION if grouped else PROFILE_VERSION
    if retire_unused_plots:
        version = SPARSE_GROUPED_PROFILE_VERSION
    profile.write_text(f'{version} {len(parameters)} {len(mapping)}\n' +
                       ' '.join(map(str, mapping)) + '\n')
    bound = sum(index >= 0 for index in mapping)
    print(f'MPC parameters: {len(mapping)} advertised slots, {bound} bound, from {len(parameters)} internal values.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--parameters', type=Path, required=True)
    parser.add_argument('--group-by-prefix', action='store_true',
                        help='Group the physical host order by parameter prefix')
    parser.add_argument('--preserve-grouped-slots-from', type=Path,
                        help='Append new bindings after those of an unprojected comparison skin')
    parser.add_argument('--preserve-adaptive-oscillator-slots-from', type=Path,
                        help='Include the published scalar-oscillator adaptive bindings')
    parser.add_argument('--retire-unused-plots', action='store_true',
                        help='Leave unused legacy plot indices vacant in the preserved mapping')
    parser.add_argument('--baseline-profile-out',type=Path,
                        help='Export the preserved pre-change profile for comparison tests')
    args = parser.parse_args()
    sys.path.insert(0, str(args.sdk / 'tools'))
    import gen_ui as ui
    install(ui, args.plugin, args.parameters, grouped=args.group_by_prefix,
            prior_tui=args.preserve_grouped_slots_from,retire_unused_plots=args.retire_unused_plots,
            baseline_profile=args.baseline_profile_out,
            scalar_oscillator_tui=args.preserve_adaptive_oscillator_slots_from)


if __name__ == '__main__':
    main()
