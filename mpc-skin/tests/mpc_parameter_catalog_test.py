"""Check the actual VST index permutation, not optional display hints."""
import json
import copy
import importlib.util
from pathlib import Path
import sys
import unittest

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
from mpc_graphics import native_mpc_parameter_aliases
from mpc_parameter_catalog import (
    BROWSER_CURRENT_CATEGORIES, CATEGORY_PICKER_SLOTS, FILTER_ENVELOPE_AMOUNT_CONTROLS, GROUPS, SETTINGS_CATEGORY_LIST_SLOTS,
    ENVELOPE_FADE_LEVELS, MATRIX_CLEAR_CONTROLS, MOD_ENVELOPE_SLOPES, SOFT_DESTINATION_NAVIGATION_SLOTS,
    group, host_name,
)


class ParameterCatalogTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.parameters=json.loads((ROOT/'mpc/Virion/parameters.json').read_text())
        cls.by_id={parameter['id']:parameter for parameter in cls.parameters}

    def test_visual_outputs_are_nonautomatable_and_absent_from_q_links(self):
        header=(ROOT/'mpc/Virion/src/Parameters.hpp').read_text().splitlines()
        declarations={line.split('("',1)[1].split('"',1)[0]:line for line in header
                      if 'plugin.addParam' in line and '("' in line}
        visuals=[p for p in self.parameters if p['id'].startswith('visual.')]
        self.assertTrue(visuals)
        for parameter in visuals:
            with self.subTest(identity=parameter['id']):
                self.assertTrue(parameter['readonly'])
                self.assertFalse(parameter.get('ui_control',False))
                self.assertNotIn('expression',parameter)
                self.assertIn('p.automatable=false',declarations[parameter['id']])
        aliases={slot:index for index,slot in native_mpc_parameter_aliases(self.parameters).items()}
        links=json.loads((ROOT/'mpc/Virion/skins/Q-Links.json').read_text())
        rows=[links['Program Mode Q-Links'],*(row['Q-Links'] for row in links['Screen Mode Q-Links']['map'])]
        for row in rows:
            for index in row.values():
                if index>=0:self.assertFalse(self.parameters[aliases.get(index,index)]['id'].startswith('visual.'))

    def test_generation_rejects_editable_visual_outputs(self):
        spec=importlib.util.spec_from_file_location('virion_schema',ROOT/'scripts/configure_mpc.py')
        schema=importlib.util.module_from_spec(spec);spec.loader.exec_module(schema)
        visual=next(i for i,p in enumerate(self.parameters) if p['id'].startswith('visual.'))
        for change in ({'readonly':False},{'ui_control':True},{'expression':'gain'}):
            with self.subTest(change=change):
                parameters=copy.deepcopy(self.parameters);parameters[visual].update(change)
                with self.assertRaisesRegex(ValueError,'must remain read-only and nonautomatable'):
                    schema.generate_header(parameters)

    def test_navigation_rejects_plot_q_link_targets(self):
        import mpc_navigation
        index=next(i for i,p in enumerate(self.parameters) if p['id'].startswith('visual.'))
        mappings=[[('Q-Links',[('Q-Link 1',index)])]]
        with self.assertRaisesRegex(ValueError,'cannot be a Q-Link target'):
            mpc_navigation.write_header(None,[{'kind':'grid'}],mappings,self.parameters)

    def test_compaction_rejects_aliased_plot_q_link_targets(self):
        sdk=Path(__import__('os').environ['MPC_PLUGIN_SDK']);sys.path.insert(0,str(sdk/'tools'))
        import gen_ui as ui
        import mpc_host_parameters as host
        def read(name):return json.loads((ROOT/'mpc/Virion/skins'/name).read_text(),object_pairs_hook=ui.Obj)
        aliases=native_mpc_parameter_aliases(self.parameters)
        visual=next(i for i in aliases if self.parameters[i]['id'].startswith('visual.'))
        for grouped in (False,True):
            links=read('Q-Links.json');program=host.get(links,'Program Mode Q-Links')
            program[0]=(program[0][0],aliases[visual])
            with self.assertRaisesRegex(ValueError,'cannot be a Q-Link target'):
                host.project(ui,read('TUI.json'),links,self.parameters,grouped=grouped)

    def test_soft_knobs_are_explicit_without_patch_names(self):
        for knob in range(3):
            parameter=self.by_id[f'ui.qlink.{8+knob}']
            self.assertEqual(host_name(parameter),f'Soft Knob {knob+1}')
            self.assertEqual(group(parameter),'Main')

    def test_soft_destination_navigation_is_editor_state(self):
        for field,kind,maximum in (('cursor','int',127),('confirm','bool',1),('count','int',128)):
            identity=f'ui.softDestinationPicker.{field}'
            with self.subTest(identity=identity):
                parameter=self.by_id[identity]
                self.assertEqual((parameter['kind'],parameter['min'],parameter['max'],parameter['default']),
                                 (kind,0,maximum,0))
                self.assertTrue(parameter['readonly'])
                self.assertNotIn('expression',parameter)
                self.assertEqual(group(parameter),'Editor')

    def test_every_section_has_its_intended_prefix(self):
        examples={'classic0.shape':'Osc 1','wavetable1.position':'Osc 2',
                  'oscillator3Level':'Osc Mixer','fmAmount':'Osc FM','cutoffHz':'Filter 1',
                  'amplitude.attack':'Env Amp','lfo0.rateHz':'LFO 1',
                  'arpeggiator.mode':'Arp','effects.delayMix':'FX Delay'}
        for identity,prefix in examples.items():
            parameter=self.by_id[identity]
            self.assertTrue(host_name(parameter).startswith(prefix+' '),identity)
            self.assertEqual(group(parameter),prefix.split()[0])
        for identity,category in {'gain':'Main','tiModulation.slot0.amount0':'Matrix',
                                  'keyMode':'Settings','browser.previous':'Presets'}.items():
            self.assertEqual(group(self.by_id[identity]),category)

    def test_legacy_macros_are_internal_and_patch_pan_keeps_its_skin_name(self):
        for name in ('Attack','Brightness','Character','Movement','Release','Resonance','Space','Width'):
            with self.subTest(name=name):
                parameter=self.by_id['macro.'+name.lower()]
                self.assertTrue(parameter['hostHidden'])
                self.assertTrue(parameter['readonly'])
        pan=self.by_id['pan']
        self.assertEqual(pan['name'],'Pan')
        self.assertEqual(host_name(pan),'Patch Pan')
        self.assertEqual(group(pan),'Main')

    def test_legacy_interpolation_switches_and_pickers_are_internal(self):
        for osc in range(3):
            switch=f'wavetable{osc}.interpolate'
            for identity in (switch,*(f'ui.choice.{switch}.{part}' for part in ('open','page','cursor','confirm'))):
                with self.subTest(identity=identity):
                    self.assertTrue(self.by_id[identity]['hostHidden'])
                    self.assertTrue(self.by_id[identity]['readonly'])

    def test_real_project_profile_rewrites_all_numeric_bindings(self):
        sdk=Path(__import__('os').environ['MPC_PLUGIN_SDK'])
        sys.path.insert(0,str(sdk/'tools'))
        import gen_ui as ui
        import mpc_host_parameters as host
        def read(path):return json.loads(path.read_text(),object_pairs_hook=ui.Obj)
        skins=ROOT/'mpc/Virion/skins'
        aliases=native_mpc_parameter_aliases(self.parameters)
        canonical_for_slot={slot:index for index,slot in aliases.items()}
        by_id={parameter['id']:index for index,parameter in enumerate(self.parameters)}

        def maps(links):
            links=dict(links)
            screens={}
            for row in dict(links['Screen Mode Q-Links'])['map']:
                screen=dict(row)
                page=(screen['Tab'],screen['SubTab'])
                self.assertNotIn(page,screens)
                screens[page]=(screen['Bank Direction'],dict(screen['Q-Links']))
            return dict(links['Program Mode Q-Links']),screens

        def canonical_links(links,decode):
            return {key:decode(slot) if slot>=0 else -1 for key,slot in links.items()}

        program, screens=maps(read(skins/'Q-Links.json'))
        def source_index(slot):return canonical_for_slot.get(slot,slot)
        expected_program=canonical_links(program,source_index)
        expected_screens={page:(direction,canonical_links(links,source_index))
                          for page,(direction,links) in screens.items()}
        soft_knobs=[by_id[f'ui.qlink.{8+knob}'] for knob in range(3)]
        row_categories=[by_id[f'visual.browserRowCategory.{row}'] for row in range(7)]
        current_categories=by_id[BROWSER_CURRENT_CATEGORIES]
        favorite_controls=[by_id['browser.favoritesFilter'],by_id['visual.browserFavorite']]
        category_selection=[by_id[identity] for identity in CATEGORY_PICKER_SLOTS]
        category_selection.extend(by_id[f'visual.browserCategorySelected.{bit}']
                                  for bit in range(len(CATEGORY_PICKER_SLOTS),24))
        browser_navigation={by_id[identity] for identity in
                            ('browser.cursor','browser.confirm','browser.drag','visual.browserSelectionRow')}
        browser_navigation.update(by_id[f'browser.select.{row}'] for row in range(7))

        rename_keyboard={by_id['ui.softKnob.nameCommand'],by_id['ui.softKnob.nameDraft']}
        category_editor={index for identity,index in by_id.items() if identity.startswith('ui.presetCategories.')
                         and identity not in SETTINGS_CATEGORY_LIST_SLOTS}
        self.assertEqual(len(category_editor),13)
        destination_picker={index for identity,index in by_id.items() if identity.startswith('ui.softDestinationPicker.')
                            and identity not in SOFT_DESTINATION_NAVIGATION_SLOTS}
        self.assertEqual(len(destination_picker),11)
        destination_navigation={by_id[identity] for identity in SOFT_DESTINATION_NAVIGATION_SLOTS}
        self.assertEqual(len(destination_navigation),3)
        eq_response={index for identity,index in by_id.items() if identity.startswith('visual.eq.')}
        preset_steppers=[by_id['browser.next'],by_id['browser.previous']]
        for grouped in (True,False):
            with self.subTest(grouped=grouped):
                links=read(skins/'Q-Links.json')
                projected,mapping=host.project(ui,read(skins/'TUI.json'),links,self.parameters,grouped=grouped)
                bound=[index for index in mapping if index>=0]
                self.assertEqual(len(bound),len(set(bound)))
                self.assertLessEqual(len(mapping),4096)
                self.assertEqual(mapping[0],0)
                if grouped:
                    self.assertEqual(len(bound),len(mapping))
                    appended=row_categories+favorite_controls+category_selection
                    latest_additions=preset_steppers+[by_id[identity] for identity in
                        ('visual.settings.view','visual.filter0.response','visual.filter1.response',
                         'effects.eqHighEnabled','effects.eqLowEnabled','effects.eqMidEnabled')]
                    latest_additions.extend(sorted((by_id[identity] for identity in SETTINGS_CATEGORY_LIST_SLOTS),
                                                   key=lambda i:host_name(self.parameters[i]).casefold()))
                    latest_additions.extend(sorted(destination_navigation,
                                                   key=lambda i:host_name(self.parameters[i]).casefold()))
                    latest_additions.append(current_categories)
                    latest_additions.extend(by_id[identity] for identity in FILTER_ENVELOPE_AMOUNT_CONTROLS)
                    latest_additions.extend(by_id[identity] for identity in MOD_ENVELOPE_SLOPES)
                    latest_additions.extend(by_id[identity] for identity in MATRIX_CLEAR_CONTROLS)
                    latest_additions.extend(sorted((by_id[identity] for identity in ENVELOPE_FADE_LEVELS),
                                                   key=lambda i:host_name(self.parameters[i]).casefold()))
                    latest_additions.extend(sorted((index for identity,index in by_id.items()
                                                    if identity.startswith('visual.eqPath.')),
                                                   key=lambda i:host_name(self.parameters[i]).casefold()))
                    self.assertEqual(mapping[-len(latest_additions):],latest_additions)
                    before_steppers=mapping[:-len(latest_additions)]
                    self.assertEqual(set(before_steppers[-len(eq_response):]),eq_response)
                    before_eq=before_steppers[:-len(eq_response)]
                    self.assertEqual(set(before_eq[-len(destination_picker):]),destination_picker)
                    before_destinations=before_eq[:-len(destination_picker)]
                    self.assertEqual(set(before_destinations[-len(category_editor):]),category_editor)
                    before_categories=before_destinations[:-len(category_editor)]
                    self.assertEqual(set(before_categories[-len(rename_keyboard):]),rename_keyboard)
                    before_rename=before_categories[:-len(rename_keyboard)]
                    self.assertEqual(set(before_rename[-len(browser_navigation):]),browser_navigation)
                    legacy=before_rename[:-len(browser_navigation)]
                    self.assertEqual(legacy[-len(appended):],appended)
                    existing=legacy[:-len(appended)]
                    sections=[GROUPS.index(group(self.parameters[index])) for index in existing]
                    self.assertEqual(sections,sorted(sections))
                    for section in set(sections):
                        names=[host_name(self.parameters[index]).casefold() for index,item in zip(existing,sections)
                               if item==section and index!=0]
                        self.assertEqual(names,sorted(names))
                from mpc_effects import LEGACY_INSERT_BYPASS_KEYS
                retained_inserts={by_id[identity] for identity in LEGACY_INSERT_BYPASS_KEYS}
                hidden={index for index in bound if self.parameters[index].get('retired') or
                        self.parameters[index].get('hostHidden')}
                self.assertEqual(hidden,retained_inserts)
                for index in retained_inserts:
                    self.assertTrue(self.parameters[index]['readonly'])
                    self.assertTrue(self.parameters[index]['reserveHostSlot'])
                # Keeping the exact host slots is independent of exposing a
                # control: the projected live skin must not bind those slots.
                live={mapping[slot] for slot in host.bindings(projected)}
                self.assertFalse(live&retained_inserts)
                self.assertTrue(set(category_selection)<=set(bound))
                self.assertTrue(browser_navigation<=set(bound))
                self.assertTrue(rename_keyboard<=set(bound))
                self.assertTrue(category_editor<=set(bound))
                self.assertTrue(destination_picker<=set(bound))
                self.assertTrue(destination_navigation<=set(bound))
                self.assertIn(current_categories,bound)
                self.assertTrue(self.parameters[current_categories]['readonly'])
                replacements=dict(dict(projected)['pageData'])['replacementStrings']
                for identity in ('browser.cursor',
                                 'ui.choice.shared.cursor','ui.softDestinationPicker.cursor'):
                    cursor=by_id[identity]
                    cursor_handle=f'Parameter {mapping.index(cursor)}'
                    steps=int(self.parameters[cursor]['max'])+1
                    self.assertEqual([dict(entry)['value'] for entry in replacements
                                      if dict(entry)['key']==cursor_handle],
                                     [[str(rank) for rank in range(1,steps+1)]],identity)
                retired_category=mapping.index(by_id['ui.presetCategories.cursor'])
                self.assertNotIn(retired_category,host.bindings(projected))
                self.assertNotIn(f'Parameter {retired_category}',
                                 [dict(entry)['key'] for entry in replacements])
                for osc in (0,1):
                    self.assertIn(by_id[f'wavetable{osc}.sharpness'],bound)
                handles=host.bindings(projected)
                self.assertNotIn(mapping.index(by_id['browser.drag']),handles)
                page=host.get(projected,'pageData')
                widget_handles=host.bindings(host.get(page,'tabs')) | host.bindings(host.reachable_definitions(page))
                for suffix in ('open','cursor','confirm'):
                    retired=by_id[f'ui.choice.effects.distortionQuality.{suffix}']
                    self.assertIn(retired,bound,'Removing the old Quality menu must preserve published MPC slots')
                    self.assertFalse(mapping.index(retired) in widget_handles,'The retired Quality menu stays absent from reachable widgets')
                for handle in handles:self.assertLess(handle,len(mapping))

                page=dict(dict(projected)['pageData'])
                definitions={d['key']:dict(d['value']) for d in map(dict,dict(page['componentDefinitions'])['localComponentDefinitions'])}
                matrix,=(dict(tab) for tab in page['tabs'] if dict(tab)['tabName']=='MATRIX')
                matrix_nodes=[dict(node) for node in dict(matrix['componentDefinition'])['componentsData']]
                picker,=(node for node in matrix_nodes if dict(node['componentData'])['type']=='MatrixChoicePicker')
                def handle(identity):
                    return f'Parameter {mapping.index(by_id[identity])}'

                def remaps(node):
                    return {pair['key']:pair['value']
                            for pair in map(dict,dict(node['handle remapping'])['map'])}

                wheel_cursors={handle(identity) for identity in (
                    'browser.cursor','ui.presets.categoryCursor',
                    'ui.choice.shared.cursor','ui.softDestinationPicker.cursor')}
                mounted_cursors=set()
                roots=[dict(dict(tab)['componentDefinition']) for tab in page['tabs']]
                for scene in [*roots,*definitions.values()]:
                    for node in map(dict,scene['componentsData']):
                        if dict(node['bounds'])['acceptsHWFocus']!='Yes':continue
                        cursor=remaps(node).get('Data')
                        if cursor not in wheel_cursors:continue
                        kind=dict(node['componentData'])['type']
                        self.assertTrue(definitions[kind]['disableCoarseDataWheel'],kind)
                        mounted_cursors.add(cursor)
                self.assertEqual(mounted_cursors,wheel_cursors)

                def gates(node):
                    return set(dict(node['bounds']).get('additionalInvalidatingHandles',[]))

                confirm=handle('ui.choice.shared.confirm')
                cursor_handle=handle('ui.choice.shared.cursor')
                mode=handle('ui.choice.shared.open')
                count=handle('ui.choice.shared.count')
                list_gate=f'IndexedEnabling/2/4/{mode}'
                keyboard_gate=f'IndexedEnabling/3/4/{mode}'
                picker_strings={dict(entry)['key']:dict(entry)['value'] for entry in replacements}
                self.assertEqual(picker_strings.get(mode),['Closed','Options','Matrix list','Matrix search'])
                self.assertEqual(picker_strings.get(count),[str(i) for i in range(11)])
                self.assertEqual(gates(picker),{f'RangedEnabling/2/3/4/{mode}'})
                self.assertEqual(remaps(picker),{'Data':cursor_handle})
                self.assertEqual(dict(picker['bounds'])['acceptsHWFocus'],'Children')
                self.assertEqual(definitions['MatrixChoicePicker']['actions'],[])
                picker_children={dict(dict(node)['componentData'])['name']:dict(node)
                                 for node in definitions['MatrixChoicePicker']['componentsData']}
                for name,expected in (
                        ('Matrix choice scrollbar',{list_gate,f'RangedEnabling/8/10/11/{count}'}),
                        ('No matrix choice matches',{list_gate,f'IndexedEnabling/0/11/{count}'}),
                        ('Matrix keyboard',{keyboard_gate})):
                    self.assertEqual(gates(picker_children[name]),expected)
                self.assertEqual(remaps(picker_children['Matrix keyboard']),{'Data':keyboard_gate})
                self.assertEqual(dict(picker_children['Matrix keyboard']['bounds'])['acceptsHWFocus'],'Children')
                self.assertEqual(dict(picker_children['Matrix choice scrollbar']['bounds'])['acceptsHWFocus'],'No')
                # Native rows have their own real handles and list gate, so a
                # separate unbound container cannot hide every valid row.
                for name,definition in definitions.items():
                    if name.startswith('MatrixChoice'):
                        for node in map(dict,definition['componentsData']):
                            self.assertFalse(any(key==value for key,value in remaps(node).items()),name)
                for row in range(7):
                    row_target=handle(f'ui.choice.shared.row{row}')
                    node=picker_children[f'Matrix choice row {row+1}']
                    self.assertEqual(dict(node['componentData'])['type'],f'MatrixChoiceRow{row}')
                    self.assertEqual(dict(node['bounds'])['acceptsHWFocus'],'Yes')
                    self.assertEqual(remaps(node),{'Data':cursor_handle})
                    self.assertEqual(gates(node),{list_gate,f'NonZero/{row_target}'})
                    definition=definitions[f'MatrixChoiceRow{row}']
                    actions={dict(action)['onAction']:dict(action)['handleName'] for action in definition['actions']}
                    self.assertEqual(actions,{'Mouse Down':handle(f'browser.select.{row}'),
                                              'Double Click':handle(f'browser.load.{row}'),
                                              'Enter Pressed':confirm})
                    value_node,=(dict(node) for node in definition['componentsData']
                            if dict(dict(node)['componentData'])['name']=='Matrix choice name')
                    self.assertEqual(remaps(value_node),{'Data':row_target})
                    value=dict(value_node['componentData'])
                    text_style=dict(dict(value['data'])['textStyle'])
                    self.assertGreaterEqual(dict(text_style['font'])['height'],28)
                select=picker_children['Select matrix choice']
                self.assertEqual(remaps(select),{'Data':cursor_handle})
                self.assertEqual(dict(select['bounds'])['acceptsHWFocus'],'Yes')
                self.assertEqual(gates(select),{list_gate,f'NonZero/{count}'})
                select_actions=[(dict(a)['onAction'],dict(a)['handler'],dict(a)['handleName'])
                                for a in definitions['MatrixChoiceSelect']['actions']]
                self.assertEqual(select_actions,
                                 [(event,'Toggle Switch',confirm) for event in ('Mouse Down','Enter Pressed')])
                for slot in range(6):
                    for field in ('source','dest0','dest1','dest2'):
                        identity=f'ui.tiMatrix.{slot}.{field}'
                        with self.subTest(identity=identity):
                            selector=f'MatrixSelector{by_id[identity]}'
                            node,=(node for node in matrix_nodes if dict(node['componentData'])['type']==selector)
                            remaps={pair['key']:pair['value'] for pair in map(dict,dict(node['handle remapping'])['map'])}
                            self.assertEqual(remaps,{'Data':cursor_handle,'MatrixChoiceValue':handle(identity)})
                            self.assertEqual(dict(node['bounds'])['acceptsHWFocus'],'Yes')
                            components=[dict(dict(component)['componentData'])
                                        for component in definitions[selector]['componentsData']]
                            readout,=(component for component in components if component['name']=='Selected option')
                            self.assertEqual(dict(readout['data'])['handleName'],'MatrixChoiceValue')
                            qlink_actions=[(action['onAction'],action['handleName'])
                                           for action in map(dict,definitions[selector]['actions'])
                                           if action['handler']=='Q-Link']
                            expected_qlinks=[]
                            if field=='source' and slot<4:
                                expected_qlinks.append(('Mouse Down',handle(f'ui.matrix.qlink{(3-slot)*4}')))
                            self.assertEqual(qlink_actions,expected_qlinks)

                program,screens=maps(links)
                for row in [program,*(slots for _,slots in screens.values())]:
                    for index in row.values():
                        self.assertTrue(index==-1 or 0<=index<len(mapping))
                        if index>=0:
                            self.assertFalse(self.parameters[mapping[index]]['id'].startswith('visual.'))
                            self.assertNotIn(mapping[index],browser_navigation | rename_keyboard | category_editor |
                                             destination_picker | destination_navigation)
                actual_program=canonical_links(program,mapping.__getitem__)
                actual_screens={page:(direction,canonical_links(slots,mapping.__getitem__))
                                for page,(direction,slots) in screens.items()}
                self.assertEqual(actual_program,expected_program)
                self.assertEqual(actual_screens,expected_screens)

                main_direction, main_slots=actual_screens[(1,1)]
                self.assertEqual(main_direction,'Row')
                for row in (main_slots,actual_program):
                    self.assertEqual([row[f'Q-Link {slot}'] for slot in range(1,4)],soft_knobs)


if __name__=='__main__':unittest.main()
