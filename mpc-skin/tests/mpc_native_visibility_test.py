"""Check native widget construction and conditional visibility contracts."""
import copy
import json
from pathlib import Path
import re
import sys
import unittest
from mpc_choice_test_support import visual_instance_children

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
import mpc_extra_panels
import mpc_graphics
import mpc_native_table_surface
import mpc_source_panels
import mpc_static_panels


def entries(value):
    if isinstance(value,dict):
        if 'componentData' in value:yield value
        for child in value.values():yield from entries(child)
    elif isinstance(value,list):
        for child in value:yield from entries(child)


class NativeVisibilityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tui=json.loads((PROJECT/'skins/TUI.json').read_text())['pageData']
        cls.params=json.loads((PROJECT/'parameters.json').read_text())
        cls.layout=json.loads((PROJECT/'skin-layout.json').read_text())

    def _native_components(self,page):
        return next(tab['componentDefinition']['componentsData'] for tab in self.tui['tabs']
                    if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))

    def test_native_knobs_have_valid_shapes_and_no_scan_gesture_overlay(self):
        knobs=[node for node in entries(self.tui) if node['componentData']['type']=='Knob']
        self.assertTrue(knobs)
        for node in knobs:
            data=node['componentData']['data']
            with self.subTest(widget=node['componentData']['name']):
                self.assertNotIn(node['componentData']['name'],('Shape drag','Wavetable scan drag'))
                if data['knobType']=='FilmStrip':
                    self.assertGreaterEqual(data['numFrames'],2)
                    self.assertFalse(data['filmStrip'].startswith('source-scan-touch-'))
                else:self.assertIn(data['knobType'],('GenericLegacy','GenericNoLabel','ValueSlider','RotatingImage'))

    def test_visibility_gates_preserve_binding_policy_and_remaps(self):
        class UI:
            pass
        for policy in ('Show','Hide','HideOnInvalidName'):
            for initial in ([],['IndexedEnabling/0/2/Parameter 3']):
                with self.subTest(policy=policy,initial=initial):
                    remap=[('version',1),('map',[[('key','Data'),('value','Parameter 7')]])]
                    bounds=[('version',1),('showWhenDataModelInvalid',policy),('bounds','0 0 128 110')]
                    if initial:bounds.append(('additionalInvalidatingHandles',initial.copy()))
                    node=[('handle remapping',copy.deepcopy(remap)),('bounds',bounds)]
                    mpc_extra_panels.when(node,'IndexedEnabling/1/2/Parameter 9',UI())
                    actual=dict(dict(node)['bounds'])
                    self.assertEqual(actual['version'],2)
                    self.assertEqual(actual['showWhenDataModelInvalid'],policy)
                    self.assertEqual(actual['additionalInvalidatingHandles'],
                                     initial+['IndexedEnabling/1/2/Parameter 9'])
                    self.assertEqual(dict(node)['handle remapping'],remap)

    def test_literal_text_labels_have_a_valid_native_handle(self):
        # Native Label validates its handle before choosing the Text branch.
        # Invalid/unresolved Data makes literal captions empty on the MPC.
        labels=[node for node in entries(self.tui)
                if node['componentData']['type']=='Label'
                and node['componentData']['data']['type']=='Text']
        self.assertTrue(labels)
        self.assertTrue(any(node['componentData']['name'].startswith('Static panel text ')
                            for node in labels))
        self.assertTrue(any(node['componentData']['data']['text']=='×' for node in labels))
        for node in labels:
            with self.subTest(widget=node['componentData']['name']):
                data=node['componentData']['data']
                self.assertEqual(data['handleName'],mpc_static_panels.STATIC_TEXT_HANDLE)
                self.assertTrue(data['handleName'].startswith('Fixed/'))
                self.assertIsInstance(data['text'],str)

    def test_dynamic_label_bindings_are_preserved(self):
        labels=[node for node in entries(self.tui)
                if node['componentData']['type']=='Label'
                and node['componentData']['data']['type'] in ('Name','Value')]
        self.assertTrue(labels)
        for node in labels:
            with self.subTest(widget=node['componentData']['name']):
                handle=node['componentData']['data']['handleName']
                self.assertNotEqual(handle,mpc_static_panels.STATIC_TEXT_HANDLE)
                self.assertTrue(handle and handle!='Invalid')

    def test_gated_static_widgets_keep_their_visibility_policy(self):
        checked=[]
        for node in entries(self.tui):
            cd=node['componentData'];data=cd['data'];bounds=node['bounds']
            static=(cd['type']=='Image' and data.get('imageType')=='Regular'
                    or cd['type']=='Label' and data.get('type')=='Text')
            if not static or not bounds.get('additionalInvalidatingHandles'):continue
            checked.append(cd['name'])
            with self.subTest(widget=cd['name']):
                self.assertEqual(bounds['showWhenDataModelInvalid'],'Show')
        self.assertTrue(checked)

    def test_filter_graph_containers_bind_their_exposed_data_handle(self):
        graphs=[node for node in entries(self.tui)
                if re.fullmatch(r'FilterResponse[01]',node['componentData']['type'])]
        self.assertEqual(len(graphs),2)
        for node in graphs:
            with self.subTest(graph=node['componentData']['type']):
                remap={item['key']:item['value'] for item in node['handle remapping']['map']}
                handle=remap.get(node['componentData']['data']['handleName'])
                self.assertIsNotNone(handle)
                match=re.fullmatch(r'Parameter (\d+)',handle)
                self.assertIsNotNone(match)
                self.assertLess(int(match[1]),len(self.params))

    def test_each_source_algorithm_has_one_full_readonly_runtime_waveform(self):
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        definitions={item['key']:item['value'] for item in self.tui['componentDefinitions']['localComponentDefinitions']}
        native_tabs=len(self.tui['tabs'])>1
        physical=mpc_graphics.native_mpc_parameter_aliases(self.params) if native_tabs else {}
        canonical={alias:index for index,alias in physical.items()}

        def flatten(nodes,origin=(0,0),gates=(),stack=(),clip=None):
            for node in nodes:
                bounds=node['bounds'];x,y,_,_=map(float,bounds['bounds'].split())
                position=(origin[0]+x,origin[1]+y)
                conditions=gates+tuple(bounds.get('additionalInvalidatingHandles',[]))
                key=node['componentData']['type']
                if key in definitions:
                    self.assertNotIn(key,stack)
                    current_clip=(*position,*map(float,bounds['bounds'].split()[2:])) if key.startswith('NativeCurveCell') else clip
                    yield from flatten(visual_instance_children(node,definitions),position,conditions,stack+(key,),current_clip)
                else:yield node,position,conditions,clip
        def allowed(gates,values):
            for gate in gates:
                match=re.fullmatch(r'IndexedEnabling/(\d+)/(\d+)/Parameter (\d+)',gate)
                ranged=re.fullmatch(r'RangedEnabling/(\d+)/(\d+)/(\d+)/Parameter (\d+)',gate)
                self.assertTrue(match or ranged,gate)
                if match:minimum,count,index=map(int,match.groups());maximum=minimum
                else:minimum,maximum,count,index=map(int,ranged.groups())
                index=canonical.get(index,index)
                parameter=self.params[index];value=values.get(index,parameter['default'])
                step=round((value-parameter['min'])/(parameter['max']-parameter['min'])*(count-1))
                if not minimum<=step<=maximum:return False
            return True
        if native_tabs:
            page=next(page for page in self.layout if page.get('combined_sources'))
            self.assertEqual(page['source_ids'],[0,1,2])
            components=self._native_components(page)
            native_leaves=list(flatten(components))
        details=byid['ui.osc.details']
        for osc in range(3):
            if native_tabs:
                prefix=f'Source {osc+1} wavetable '
                table=next(node for node in components if node['componentData']['name']==prefix+'surface')
                missing=next(node for node in components if node['componentData']['name']==prefix+'unavailable')
                table_key=table['componentData']['type']
                projection=mpc_native_table_surface.OSC_EDITOR
                self.assertEqual(table_key,f'{mpc_native_table_surface.TABLE_COMPONENT}{projection.suffix}{osc}')
                self.assertTrue(definitions[table_key]['ignoreMousePresses'])
                shield=next(node for node in definitions[table_key]['componentsData']
                            if node['componentData']['name']=='Read-only wavetable surface')
                self.assertEqual(shield['bounds']['acceptsHWFocus'],'No')
                available=byid[mpc_graphics.native_table_available_key(osc)]
                plot_left=31+416*osc
                plot_top=144
                plot_height=projection.height
                wave_step=4
                leaves=native_leaves
            else:
                page=next(page for page in self.layout if page.get('source_ids')==[osc])
                components=definitions[page['navigation_component']]['componentsData']
                plot_left=43
                plot_top=154
                plot_height=416
                leaves=list(flatten(components))
            algorithm=byid[f'source{osc}.algorithm'];layout=byid[f'source{osc}.ui.layout']
            for selected in range(8):
                if native_tabs:
                    # The adjacent sections use different algorithm values.
                    # The selected section's controls must follow its own ID.
                    values={byid[f'source{other}.algorithm']:(selected+other-osc)%8 for other in range(3)}
                    values[details]=0
                else:
                    geometry=mpc_source_panels.source_plot_geometry(osc,selected)
                    wave_step=geometry['wave_step']
                    values={algorithm:selected,layout:geometry['columns']-1,details:0}
                active=[];captions=[]
                for node,position,gates,clip in leaves:
                    name=node['componentData']['name']
                    match=re.fullmatch(rf'Source {osc+1} scope (\d+) native envelope',name)
                    if match and allowed(gates,values):
                        active.append((int(match[1]),node,position,clip))
                        if native_tabs:self.assertTrue(allowed(gates,{**values,details:1}))
                    elif not native_tabs and name in ('Waveform caption','Reference wave caption') and allowed(gates,values):
                        captions.append(node['componentData']['data']['text'])
                with self.subTest(source=osc,algorithm=selected):
                    use_table=native_tabs and selected>=2
                    self.assertEqual(sorted(point for point,_,_,_ in active),[] if use_table else list(range(0,96,3)))
                    if not native_tabs:
                        self.assertEqual(captions,['REFERENCE WAVE' if selected>=2 else 'WAVEFORM PREVIEW'])
                    if native_tabs:
                        table_gates=table['bounds']['additionalInvalidatingHandles']
                        missing_gates=missing['bounds']['additionalInvalidatingHandles']
                        self.assertEqual(allowed(table_gates,{**values,available:1}),use_table)
                        self.assertFalse(allowed(table_gates,{**values,available:0}))
                        self.assertFalse(allowed(missing_gates,{**values,available:1}))
                        self.assertEqual(allowed(missing_gates,{**values,available:0}),use_table)
                        self.assertEqual(allowed(table_gates,{**values,details:1,available:1}),use_table)
                        self.assertEqual(allowed(missing_gates,{**values,details:1,available:0}),use_table)
                        self.assertEqual(table['bounds']['bounds'],
                                         f'{plot_left} {plot_top} {projection.span} {plot_height}')
                    for point,node,position,clip in active:
                        data=node['componentData']['data']
                        self.assertEqual(node['componentData']['type'],'Envelope')
                        self.assertEqual(data['envelopeType'],'Pitch')
                        expected=[byid[mpc_graphics.key(0,'wave',osc,index)] if index<96 else byid[mpc_graphics.end_key('wave',osc)] for index in range(point,point+4)]
                        fields=('pitchEnvelopeLevel1Handle','pitchEnvelopeLevel2Handle','pitchEnvelopeLevel3Handle','pitchEnvelopeSustainHandle')
                        self.assertEqual([data[key] for key in fields],
                                         [f'Parameter {physical.get(index,index)}' for index in expected])
                        self.assertEqual(position,(plot_left+point*wave_step,plot_top))
                        self.assertEqual(clip,(*position,3*wave_step+1,plot_height))
                        self.assertEqual(float(node['bounds']['bounds'].split()[2]),5*wave_step+1)
                        self.assertEqual(float(node['bounds']['bounds'].split()[3]),plot_height)
                        self.assertEqual((data['handleWidth'],data['handleHeight']),(1,1))
                        self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
        encoded=json.dumps(self.tui)
        for forbidden in ('source-scan-touch-','source-plot-','table-source-','SourceTableDisplay','DRAG HORIZONTALLY','DRAG: SCAN'):
            self.assertNotIn(forbidden,encoded)

    def test_native_wavetable_unavailable_notice_is_centered_in_each_plot(self):
        if len(self.tui['tabs'])==1:
            self.skipTest('Legacy editor uses a waveform preview in place of the native wavetable surface')

        def named(components,name):
            node=next(node for node in components if node['componentData']['name']==name)
            return tuple(map(int,node['bounds']['bounds'].split()))

        page=next(page for page in self.layout if page.get('combined_sources'))
        nodes=self._native_components(page)
        main=next(page for page in self.layout if page.get('main_overview'))
        main_nodes=self._native_components(main)
        for osc in range(3):
            prefix=f'Source {osc+1} wavetable '
            x,top,width,height=named(nodes,prefix+'surface')
            with self.subTest(page=page['title'],source=osc+1):
                self.assertEqual(named(nodes,prefix+'unavailable'),(x,top+(height-36)//2,width,36))
            prefix=f'Overview source {osc+1} wavetable '
            x,top,width,height=named(main_nodes,prefix+'surface')
            with self.subTest(page=main['title'],source=osc+1):
                self.assertEqual(named(main_nodes,prefix+'unavailable'),(x,top+(height-36)//2,width,36))


if __name__=='__main__':unittest.main()
