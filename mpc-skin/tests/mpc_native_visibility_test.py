"""Check native widget construction and conditional visibility contracts."""
import copy
import json
from pathlib import Path
import re
import sys
import unittest

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
import mpc_extra_panels
import mpc_graphics
import mpc_source_grid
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
        def flatten(nodes,origin=(0,0),gates=(),stack=(),clip=None):
            for node in nodes:
                bounds=node['bounds'];x,y,_,_=map(float,bounds['bounds'].split())
                position=(origin[0]+x,origin[1]+y)
                conditions=gates+tuple(bounds.get('additionalInvalidatingHandles',[]))
                key=node['componentData']['type']
                if key in definitions:
                    self.assertNotIn(key,stack)
                    current_clip=(*position,*map(float,bounds['bounds'].split()[2:])) if key.startswith('NativeCurveCell') else clip
                    yield from flatten(definitions[key]['componentsData'],position,conditions,stack+(key,),current_clip)
                else:yield node,position,conditions,clip
        def allowed(gates,values):
            for gate in gates:
                match=re.fullmatch(r'IndexedEnabling/(\d+)/(\d+)/Parameter (\d+)',gate)
                ranged=re.fullmatch(r'RangedEnabling/(\d+)/(\d+)/(\d+)/Parameter (\d+)',gate)
                self.assertTrue(match or ranged,gate)
                if match:minimum,count,index=map(int,match.groups());maximum=minimum
                else:minimum,maximum,count,index=map(int,ranged.groups())
                parameter=self.params[index];value=values.get(index,parameter['default'])
                step=round((value-parameter['min'])/(parameter['max']-parameter['min'])*(count-1))
                if not minimum<=step<=maximum:return False
            return True
        for osc in range(3):
            page=next(page for page in self.layout if page.get('source_ids')==[osc])
            leaves=list(flatten(definitions[page['navigation_component']]['componentsData']))
            algorithm=byid[f'source{osc}.algorithm'];layout=byid[f'source{osc}.ui.layout']
            for selected in range(8):
                geometry=mpc_source_grid.plot_geometry(osc,selected)
                values={algorithm:selected,layout:geometry['columns']-1,byid['ui.osc.details']:0}
                active=[];captions=[]
                for node,position,gates,clip in leaves:
                    name=node['componentData']['name']
                    match=re.fullmatch(rf'Source {osc+1} scope (\d+) native envelope',name)
                    if match and allowed(gates,values):active.append((int(match[1]),node,position,clip))
                    elif name in ('Waveform caption','Reference wave caption') and allowed(gates,values):captions.append(node['componentData']['data']['text'])
                with self.subTest(source=osc,algorithm=selected):
                    self.assertEqual(sorted(point for point,_,_,_ in active),list(range(0,96,3)))
                    self.assertEqual(captions,['REFERENCE WAVE' if selected>=2 else 'WAVEFORM PREVIEW'])
                    for point,node,position,clip in active:
                        data=node['componentData']['data']
                        self.assertEqual(node['componentData']['type'],'Envelope')
                        self.assertEqual(data['envelopeType'],'Pitch')
                        expected=[byid[mpc_graphics.key(0,'wave',osc,index)] if index<96 else byid[mpc_graphics.end_key('wave',osc)] for index in range(point,point+4)]
                        fields=('pitchEnvelopeLevel1Handle','pitchEnvelopeLevel2Handle','pitchEnvelopeLevel3Handle','pitchEnvelopeSustainHandle')
                        self.assertEqual([data[key] for key in fields],[f'Parameter {index}' for index in expected])
                        self.assertEqual(position,(43+point*geometry['wave_step'],154))
                        self.assertEqual(clip,(*position,3*geometry['wave_step']+1,416))
                        self.assertEqual(float(node['bounds']['bounds'].split()[2]),5*geometry['wave_step']+1)
                        self.assertEqual(float(node['bounds']['bounds'].split()[3]),416)
                        self.assertEqual((data['handleWidth'],data['handleHeight']),(1,1))
                        self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
        encoded=json.dumps(self.tui)
        for forbidden in ('source-scan-touch-','source-plot-','table-source-','SourceTableDisplay','DRAG HORIZONTALLY','DRAG: SCAN'):
            self.assertNotIn(forbidden,encoded)


if __name__=='__main__':unittest.main()
