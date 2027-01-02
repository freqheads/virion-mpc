"""Check the native skin; pass --sdk or set MPC_PLUGIN_SDK for SDK validation."""
import argparse
import copy
import importlib.util
import json
import math
import os
from pathlib import Path
import re
import shlex
import sys
import unittest

from PIL import Image
from mpc_choice_test_support import choice_panel_children,visual_instance_children

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
SDK=None
NATIVE_TABS=False
NATIVE_OSC_PAGES=('Oscillators 1 + 2','Common / FM / Mixer','Osc 3 / Unison / Noise / Punch')
sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
import mpc_native_curves
import mpc_main_panel
import mpc_filter_panels
import mpc_graphics
import mpc_dense_table_paths
from mpc_host_parameters import four_knob_links
import mpc_native_table_surface


class MpcSkinTests(unittest.TestCase):
    def test_native_tab_distortion_coordinates_and_quality(self):
        expected={'effects.drive':(0,229),'effects.distortionMix':(1,328),
                  'effects.distortionTreble':(2,326),'effects.distortionHighCutHz':(3,327),
                  'effects.distortionTone':(4,330),'effects.distortionQuality':(5,329)}
        components=self._components()
        for index,parameter in enumerate(self.params):
            if parameter['id'] not in expected:continue
            axis,ordinal=expected[parameter['id']]
            self.assertEqual((parameter['kind'],parameter['min'],parameter['max'],parameter['unit']),('int',0,127,''))
            self.assertEqual((parameter['nativeDistortionAxis'],parameter['ti2CoordinateOrdinal']),(axis,ordinal))
            if axis==5:self.assertNotIn('menuChoices',parameter,'Original Quality is not a1x..4x oversampling control')
            for node in components:
                handle=node['componentData'].get('data',{}).get('handleName','')
                if re.search(r'\bParameter '+str(index)+r'\b',handle):self.assertNotIn('WithSuffix[',handle)
        metadata=[p for p in self.params if p['id'].startswith('effects.ti2Distortion')]
        self.assertEqual(len(metadata),8)
        for parameter in metadata:
            self.assertTrue(parameter['readonly'] and parameter['hostHidden'] and parameter['nativeStorageOnly'])
            self.assertNotIn('nativeMpcAlias',parameter)

    def test_native_tab_pitch_coordinates_and_readout_units(self):
        expected={'oscillator1Semitones':(0,20),'oscillator2Semitones':(1,25),
                  'detuneCents':(2,26),'ti2TransposeRaw':(3,93),
                  'unisonDetuneCents':(4,505),'pan':(5,10),
                  'unisonStereoSpread':(6,506),'oscillator3Semitones':(7,171)}
        components=self._components()
        for index,parameter in enumerate(self.params):
            if parameter['id'] not in expected:continue
            axis,ordinal=expected[parameter['id']]
            self.assertEqual((parameter['kind'],parameter['min'],parameter['max'],parameter['unit']),('int',0,127,''))
            self.assertEqual((parameter['nativePitchAxis'],parameter['ti2CoordinateOrdinal']),(axis,ordinal))
            for node in components:
                data=node['componentData'].get('data',{})
                handle=data.get('handleName','')
                if re.search(r'\bParameter '+str(index)+r'\b',handle):
                    self.assertNotIn('WithSuffix[',handle,'Native byte readouts cannot retain physical-unit suffixes')

    def test_native_tab_equalizer_original_coordinates(self):
        params={p['id']:p for p in self.params}
        names=('LowGainDb','LowFrequencyHz','MidGainDb','MidFrequencyHz','MidQ','HighGainDb','HighFrequencyHz')
        for axis,name in enumerate(names):
            parameter=params['effects.eq'+name]
            self.assertEqual((parameter['kind'],parameter['min'],parameter['max'],parameter['unit']),('int',0,127,''))
            self.assertEqual(parameter['nativeEqualizerAxis'],axis)
        metadata=[p for p in self.params if p['id'].startswith('effects.ti2Eq')]
        self.assertEqual(len(metadata),8)
        for parameter in metadata:
            self.assertTrue(parameter['readonly'] and parameter['hostHidden'] and parameter['nativeStorageOnly'])
            self.assertNotIn('nativeMpcAlias',parameter)

    @classmethod
    def setUpClass(cls):
        sdk=SDK or os.environ.get('MPC_PLUGIN_SDK')
        if not sdk:raise RuntimeError('Pass --sdk or set MPC_PLUGIN_SDK to the MPC Plugin Builder SDK')
        validator=Path(sdk)/'tools/validate.py'
        spec=importlib.util.spec_from_file_location('virion_skin_sdk_validation',validator)
        cls.sdk_validation=importlib.util.module_from_spec(spec);spec.loader.exec_module(cls.sdk_validation)
        cls.params=json.loads((PROJECT/'parameters.json').read_text())
        cls.layout=json.loads((PROJECT/'skin-layout.json').read_text())
        cls.tui=json.loads((PROJECT/'skins/TUI.json').read_text())['pageData']
        cls.qlinks=json.loads((PROJECT/'skins/Q-Links.json').read_text())
        if NATIVE_TABS:
            cls.native_tui=cls.tui
            cls.native_qlinks=cls.qlinks
            cls.native_aliases=mpc_graphics.native_mpc_parameter_aliases(cls.params)
            canonical={alias:index for index,alias in cls.native_aliases.items()}
            handle=re.compile(r'\bParameter (\d+)\b')

            def resolve(value):
                if isinstance(value,str):
                    return handle.sub(lambda match:f'Parameter {canonical.get(int(match[1]),int(match[1]))}',value)
                if isinstance(value,list):
                    return [resolve(item) for item in value]
                if isinstance(value,dict):
                    return {key:resolve(item) for key,item in value.items()}
                return value

            # Check logical routes with the same canonical IDs as the DSP.
            # The hardware range test below inspects the original artifact.
            cls.tui=resolve(cls.native_tui)
        cls.defs={d['key']:d['value'] for d in cls.tui['componentDefinitions']['localComponentDefinitions']}
        if NATIVE_TABS:
            cls.logical_pages=cls.tui['tabs']
        else:
            # The legacy skin renders logical pages inside one native root.
            cls.logical_pages=[dict(tabName=page['title'],
                fnKeyIndex=page['logical_function_key'],fnKeySubIndex=page['logical_subtab'],
                componentDefinition=cls.defs[page['navigation_component']],
                qlinkBoundsData=page['qlink_rects'])
                for page in cls.layout if not page.get('is_more') and not page.get('native_hidden')]

    def _page_tab(self,page):
        if NATIVE_TABS:
            return next(tab for tab in self.logical_pages if
                (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
        return dict(componentDefinition=self.defs[page['navigation_component']],
                    qlinkBoundsData=page['qlink_rects'])

    def _components(self):
        return [value for _,value in self.sdk_validation.walk(self.tui)
                if isinstance(value,dict) and 'componentData' in value]

    def _image_references(self):
        image_keys=('/filmStrip','/image','/onImage','/offImage','/foregroundImage',
                    '/backgroundImage','/thumbImage','/revealedImage','/inactiveImage','/peakImage','/rmsImage')
        return {value for path,value in self.sdk_validation.walk(self.tui)
                if isinstance(value,str) and value and path.endswith(image_keys)}

    def _assert_native_curve(self,node,expected=None,*,line_width=4):
        self.assertEqual(node['componentData']['type'],'Envelope')
        data=node['componentData']['data']
        self.assertEqual(data['version'],1)
        self.assertEqual(data['envelopeType'],'Pitch')
        self.assertEqual(data['envelopeStyle'],'WithoutHeader')
        self.assertEqual((data['handleWidth'],data['handleHeight']),(1,1),'Zero means native AUTO sizing')
        self.assertEqual(data['lineWidth'],line_width)
        self.assertEqual(data['forceCurveShape'],.5)
        self.assertEqual(data['curveType'],'Quadratic')
        self.assertTrue(data['forceHideShapeHandles'])
        for key in ('backgroundColour','scaleColour','fillColour','highlightColour','handleLineColour','handleFillColour','handleTextColour','handleLineColourOnPressed','handleFillColourOnPressed','handleTextColourOnPressed','handleArrowLineColourOnPressed','handleArrowFillColourOnPressed'):
            self.assertEqual(data[key],'00000000',key)
        self.assertRegex(data['lineColour'],r'^[0-9a-fA-F]{8}$')
        keys=('pitchEnvelopeLevel1Handle','pitchEnvelopeLevel2Handle','pitchEnvelopeLevel3Handle','pitchEnvelopeSustainHandle')
        for key in keys:
            self.assertRegex(data[key],r'^Parameter \d+$')
            parameter=self.params[int(data[key].split()[-1])]
            self.assertTrue(parameter['id'].startswith('visual.'))
            self.assertTrue(parameter['readonly'])
            self.assertEqual((parameter['min'],parameter['max']),(0,1))
        if expected is not None:self.assertEqual([data[key] for key in keys],[f'Parameter {i}' for i in expected])
        self.assertEqual(data['pitchEnvelopeLevel5Handle'],data['pitchEnvelopeSustainHandle'])
        time=next(i for i,v in enumerate(self.params) if v['id']=='visual.curve.time')
        for key in ('pitchEnvelopeDelayHandle','pitchEnvelopeAttackHandle','pitchEnvelopeDecayHandle','pitchEnvelopeReleaseHandle'):
            self.assertTrue(data[key].startswith('Fixed/'))
            tokens=shlex.split(data[key][len('Fixed/'):])
            self.assertEqual([tokens[i] for i in (0,3,6,8,10,12,14,16)],
                             ['displayRange','valueRange','fineIncrement','coarseIncrement',
                              'defaultValue','displayString','name','value'])
            self.assertEqual(tuple(map(float,tokens[1:3])),(0,1))
            self.assertEqual(tuple(map(float,tokens[4:6])),(0,1))
            self.assertEqual((float(tokens[11]),float(tokens[17])),(1,1),
                             'Native timing must independently resolve to the end of each stage')
        self.assertEqual(self.params[time]['default'],1)
        self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
        self.assertEqual(node['bounds']['showWhenDataModelInvalid'],'Show')
        self.assertIn('_native_curve_cell',node,'Every native graph is clipped before its hold/release stages')
        cell=node['_native_curve_cell'];x,y,w,h=map(float,cell['bounds']['bounds'].split())
        ex,ey,ew,eh=map(float,node['bounds']['bounds'].split())
        step=(w-1)/3
        self.assertGreaterEqual(step,1);self.assertEqual((ex,ey,ew,eh),(x,y,5*step+1,h))
        self.assertEqual(cell['bounds']['acceptsHWFocus'],'No')
        definition=self.defs[cell['componentData']['type']]
        self.assertTrue(definition['ignoreMousePresses']);self.assertEqual(definition['actions'],[])

    def _curve_ids(self,graphics,kind,channel,start,count,stride=1):
        byid={v['id']:i for i,v in enumerate(self.params)}
        return [byid[graphics.key(0,kind,channel,i)] if i<count else byid[graphics.end_key(kind,channel)]
                for i in range(start,start+3*stride+1,stride)]

    def _graphic_children(self,nodes,offset=(0,0),conditions=()):
        """Inspect absolute primitive bounds and inherited native bank gates."""
        result=[]
        for original in nodes:
            node=copy.deepcopy(original);bounds=node['bounds']
            x,y,w,h=map(float,bounds['bounds'].split())
            x+=offset[0];y+=offset[1]
            bounds['bounds']=f'{x:g} {y:g} {w:g} {h:g}'
            handles=list(conditions)+bounds.get('additionalInvalidatingHandles',[])
            if handles:bounds['additionalInvalidatingHandles']=handles
            kind=node['componentData']['type']
            if kind.startswith('VisualBank'):
                result.extend(self._graphic_children(self.defs[kind]['componentsData'],(x,y),handles))
            elif kind.startswith(('NativeCurveCell','SharedADSREnvelope')):
                children=self._graphic_children(visual_instance_children(node,self.defs),(x,y),handles)
                if kind.startswith('NativeCurveCell'):
                    for child in children:child['_native_curve_cell']=node
                result.extend(children)
            elif kind.startswith('WheelSelector'):
                original=self.defs[kind]['componentsData'][0]
                children=self._graphic_children([original],(x,y),handles)
                for child in children:child['_wheel_selector']=node
                result.extend(children)
            else:result.append(node)
        return result

    @staticmethod
    def _selector_key(key):
        while True:
            plain=re.sub(r'^(?:NavigationBound\d+_\d+--|WheelOriginal\d+--)','',key)
            if plain==key:return key
            key=plain

    def _native_leaves(self,nodes,offset=(0,0),conditions=(),stack=frozenset()):
        """Expand actual instances, retaining each leaf's absolute position/gates."""
        result=[]
        for original in nodes:
            node=copy.deepcopy(original);bounds=node['bounds']
            x,y,w,h=map(float,bounds['bounds'].split());x+=offset[0];y+=offset[1]
            bounds['bounds']=f'{x:g} {y:g} {w:g} {h:g}'
            handles=list(conditions)+bounds.get('additionalInvalidatingHandles',[])
            bounds['additionalInvalidatingHandles']=handles
            kind=node['componentData']['type']
            if kind in self.defs:
                self.assertNotIn(kind,stack,'Recursive native component definition')
                children=self._native_leaves(visual_instance_children(node,self.defs),(x,y),handles,stack|{kind})
                if kind.startswith('NativeCurveCell'):
                    for child in children:child['_native_curve_cell']=node
                result.extend(children)
            else:result.append(node)
        return result

    def _control_definition(self,page,slot):
        tab=self._page_tab(page)
        bounds=' '.join(str(slot[key]) for key in ('x','y','w','h'))
        handle={'key':'Data','value':f'Parameter {slot.get("component_index",slot["index"])}'}
        nodes=[node for node in self._graphic_children(tab['componentDefinition']['componentsData'])
               if node['bounds']['bounds']==bounds and handle in node.get('handle remapping',{}).get('map',[])
               and not node['componentData']['type'].startswith('InactiveKnob-')]
        self.assertEqual(len(nodes),1,(page['title'],self.params[slot['index']]['id'],bounds))
        return self.defs[nodes[0]['componentData']['type']]

    def test_every_parameter_has_a_touch_control_and_unique_stable_identity(self):
        from build_mpc_skin import LEGACY_ENVELOPE_FIELDS
        seen={0}|{i for i,p in enumerate(self.params) if p.get('readonly') or p['id'] in LEGACY_ENVELOPE_FIELDS}
        if NATIVE_TABS:
            # Preserve the two legacy FM automation handles without mounting
            # duplicate controls beside the TI2 FM editor.
            seen.update(i for i,p in enumerate(self.params) if p['id'] in ('fmMode','fmAmount'))
        else:
            # These two sound parameters are mounted on the native OSC 3 page.
            seen.update(i for i,p in enumerate(self.params)
                        if p['id'] in ('tiModulation.noiseColor','tiModulation.punch'))
        for page in self.layout:
            seen.update(slot['index'] for slot in page['slots'])
            for slot in page['slots']:seen.update(slot.get('targets',[]))
        self.assertEqual(seen,set(range(len(self.params))))
        self.assertEqual(len({p['id'] for p in self.params}),len(self.params))

    def test_native_tab_arpeggiator_has_no_independent_tempo_controls(self):
        from mpc_extra_panels import ARP_SETTINGS
        retired={49:'arpeggiator.tempoSync',50:'arpeggiator.tempo'}
        for index,identity in retired.items():
            self.assertEqual(self.params[index]['id'],identity)
            self.assertTrue(self.params[index]['readonly'])
            self.assertEqual(self.params[index]['expression'],identity)
        pages=[page for page in self.layout if page['kind']=='arpgrid']
        self.assertTrue(pages)
        for page in pages:
            self.assertEqual(tuple(self.params[i]['id'] for i in page['params'][:len(ARP_SETTINGS)]),ARP_SETTINGS)
            self.assertFalse(set(page['params'])&retired.keys())
            self.assertFalse({slot['index'] for slot in page['slots']}&retired.keys())
            self.assertTrue(any(row['text']=='TEMPO: HOST' for row in page['static_text']))
        fields={p['field'] for p in self.params if 'field' in p}
        generated=(PROJECT/'src/Parameters.hpp').read_text()
        native_count=int(re.search(r'constexpr int kNativeFieldCount=(\d+);',generated)[1])
        self.assertEqual(len(fields),native_count)
        for key in ['ti2PitchControls','ti2CoarseRaw0','ti2KeyfollowRaw1','ti2ClassicCoupled','grain1.mode','hyper0.enabled']:
            param=next(p for p in self.params if p['id']==key)
            self.assertTrue(param['readonly'],key)
        obsolete=re.compile(r'(?:ui\.choice\.)?mod\d+\.(?:source|destination|amount)(?:\..*)?')
        self.assertFalse(any(obsolete.fullmatch(parameter['id']) for parameter in self.params))
        self.assertFalse(any(obsolete.fullmatch(field) for field in fields))
        for n in range(32):
            for field in ['length','velocity','enabled']:self.assertIn(f'arpStep{n}.{field}',fields)

    def test_pages_and_touch_targets_fit_the_real_host_area(self):
        self.assertLessEqual(len(self.layout),32)
        for page in self.layout:
            self.assertLess(page['logical_subtab'],8)
            for slot in page['slots']:
                x,y,w,h=(slot[k] for k in ['x','y','w','h'])
                self.assertGreaterEqual(x,0);self.assertGreaterEqual(y,0)
                self.assertLessEqual(x+w,1280);self.assertLessEqual(y+h,628)
                self.assertGreaterEqual(w,48)
                self.assertGreaterEqual(h,36 if slot['style'] in ('source.mode','source.tableSelector') else 48)
            # Gallery previews retain the full canvas; the device draws native
            # fills/separators/text and does not reference these PNGs.
            with Image.open(PROJECT/'skins'/page['background']) as im:self.assertEqual(im.size,(1280,628))
            self.assertEqual(page['native_background'],'')
            self.assertTrue(page['static_shapes']);self.assertTrue(page['static_text'])
        self.assertEqual(len(self.logical_pages),sum(not p.get('is_more') and not p.get('native_hidden')
                                                    for p in self.layout))
        self.assertFalse(any(n['componentData']['name']=='Resource status' for n in self._components()))
        main=next(t for t in self.logical_pages if t['fnKeyIndex']==0)
        background=next(n for n in main['componentDefinition']['componentsData'] if n['componentData']['name']=='Native panel background')
        self.assertEqual(background['bounds']['bounds'],'0 0 1280 628')
        self.assertEqual(background['bounds']['acceptsHWFocus'],'No')
        definition=self.defs[background['componentData']['type']]
        self.assertTrue(definition['ignoreMousePresses'])
        for state in ('focussed','unfocussed'):
            self.assertEqual(definition['backgroundData'][state],{'version':1,'colour':'ff141517','image':''})
        self.assertTrue(any(n['componentData']['type']=='Label' and n['componentData']['data'].get('text')=='VIRION' for n in main['componentDefinition']['componentsData']))

    def test_all_parameter_controls_have_matching_qlinks(self):
        for page in self.layout:
            mapped={i for i in page['qlink_targets'] if i>=0}
            touch={s['index'] for s in page['slots']}
            self.assertTrue(mapped<=touch)
            if not page.get('is_more') and page['section'] not in ('MAIN','FX','ARP') and page['kind'] not in ('sources','filterpanels') and not page.get('table3d'):self.assertEqual(mapped,touch)

    def test_fx_has_two_stages_with_every_effect_control_reachable(self):
        if NATIVE_TABS:
            self.skipTest('Generate the legacy skin to check its Filter Bank detail page')
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_extra_panels import FX_STAGES
        pages=[p for p in self.layout if p['section']=='FX' and not p.get('is_more')]
        self.assertEqual([p['title'] for p in pages],['STEP 1 / 2','STEP 2 / 2'])
        self.assertEqual([p['logical_subtab'] for p in pages],[0,1])
        self.assertEqual([[g[0] for g in stage] for stage in FX_STAGES],
                         [['REVERB','DELAY','CHORUS'],['DISTORTION & ANALOG COLORATION','ATOMIZER','EQ']])
        for page,groups in zip(pages,FX_STAGES):
            ids={self.params[s['index']]['id'] for s in page['slots']}
            self.assertEqual(ids,{'effects.'+key for _,keys in groups for key in keys})
            self.assertEqual(len([s for s in page['slots'] if s['style']=='fxheader']),3 if page['fx_stage']==0 else 2)
        fx_ids={self.params[s['index']]['id'] for p in self.layout if p['section']=='FX' for s in p['slots']}
        self.assertEqual(fx_ids,{p['id'] for p in self.params
                                 if p['id'].startswith('effects.') and p['id']!='effects.expanded'})
        detail=next(p for p in self.layout if p['title']=='FX FILTER BANK')
        self.assertTrue(detail['is_more'])
        native=[t for t in self.logical_pages if t['fnKeyIndex']==pages[0]['logical_function_key']]
        self.assertEqual([t['fnKeySubIndex'] for t in native],[0,1])
        more=next(n for n in native[1]['componentDefinition']['componentsData']
                  if n['componentData']['name']=='MORE  >')
        self.assertEqual(more['componentData']['data']['buttonId'],detail['page_id'])

    def test_native_tab_fx_groups_and_independent_header_switches(self):
        self._require_native_tabs()
        from mpc_extra_panels import native_fx_keys
        pages=[page for page in self.layout if page['section']=='FX' and not page.get('native_hidden')]
        expected=[('REVERB / DELAY',('REVERB','DELAY'),('reverbEnabled','delayEnabled')),
                  ('CHORUS / PHASER',('CHORUS','PHASER'),('chorusEnabled',None)),
                  ('DISTORTION / COLORIZER',('DISTORTION','ANALOG COLORIZER'),(None,None)),
                  ('ATOMIZER / FILTER BANK',('ATOMIZER','FILTER BANK'),('atomizerEnabled','filterBankEnabled'))]
        self.assertEqual([page['logical_subtab'] for page in pages],list(range(4)))
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        expanded=byid['effects.expanded']
        self.assertEqual(self.params[expanded]['default'],1)
        for page,(title,groups,switches) in zip(pages,expected,strict=True):
            self.assertEqual(page['title'],title)
            self.assertEqual(page['fx_groups'],list(groups))
            self.assertEqual({self.params[slot['index']]['id'] for slot in page['slots']},
                             set(native_fx_keys(groups)))
            self.assertEqual([slot['index'] for slot in page['slots'] if slot['style']=='fxswitch'],
                             [byid['effects.'+switch] for switch in switches if switch])
            tab=self._page_tab(page)
            self.assertNotIn(expanded,self._native_screen_qlinks(tab).values())
            nodes=tab['componentDefinition']['componentsData']
            self.assertFalse(any(node['componentData']['name'] in ('MORE  >','<  BACK','Expanded FX') for node in nodes))
            for group,(effect,switch) in enumerate(zip(groups,switches,strict=True)):
                if switch is None:
                    self.assertFalse(any(node['componentData']['name']==effect+' On' for node in nodes))
                    self.assertEqual(self._native_screen_qlinks(tab)[f'Q-Link {9+group}'],-1)
                    continue
                node,=[node for node in nodes if node['componentData']['name']==effect+' On']
                index=byid['effects.'+switch]
                self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
                self.assertFalse(node['bounds'].get('additionalInvalidatingHandles'))
                definition=self.defs[node['componentData']['type']]
                button,=[child['componentData']['data'] for child in definition['componentsData']
                         if child['componentData']['type']=='Button']
                self.assertEqual((button['onImage'],button['offImage']),('fx-switch-on.png','fx-switch-off.png'))
                self.assertIn(('Enter Pressed','Toggle Switch','Data'),
                              [(a['onAction'],a['handler'],a['handleName']) for a in definition['actions']])
                x,y,w,h=map(int,node['bounds']['bounds'].split())
                heading,=[record for record in page['static_text'] if record['text']==effect]
                self.assertGreater(x,heading['ink_bbox'][2])
                self.assertLess(y,heading['ink_bbox'][1])
                self.assertGreater(y+h,heading['ink_bbox'][3])
                self.assertEqual(self._native_screen_qlinks(tab)[f'Q-Link {9+group}'],index)
                for header in (slot for slot in page['slots'] if slot['style']=='fxheader'):
                    self.assertTrue(header['x']+header['w']<=x or x+w<=header['x'])
        effect_pages=pages+[page for page in self.layout if page['kind']=='eq']
        fx_ids={self.params[s['index']]['id'] for page in effect_pages for s in page['slots']}
        self.assertEqual(fx_ids,{p['id'] for p in self.params
                                if p['id'].startswith('effects.') and p['id']!='effects.expanded'
                                and not p.get('readonly')})

        tab=self._page_tab(pages[3])
        nodes=tab['componentDefinition']['componentsData']
        self.assertFalse(any(name.startswith(('NativeMoreScene','NativeMoreButton')) for name in self.defs))
        selector=byid['effects.filterBankType']
        self.assertEqual(self._native_screen_qlinks(tab)['Q-Link 14'],selector)
        menu,=[menu for menu in self._native_dropdowns([pages[3]]) if menu['parameter']==selector]
        self.assertEqual(menu['conditions'],set())
        self.assertEqual(sum(node['componentData']['type']==f'ChoicePanel{selector}' for node in nodes),1)
        self.assertEqual({slot['caption'] for slot in pages[3]['slots']
                          if slot['index']==byid['effects.filterBankResonanceQ']},{'RES'})
        self._assert_fx_type_headers_and_adaptive_visibility()

        from mpc_effects import LEGACY_INSERT_BYPASS_KEYS
        retired={byid[key] for key in LEGACY_INSERT_BYPASS_KEYS}
        self.assertFalse(retired & {slot['index'] for page in self.layout for slot in page['slots']})
        for row in self.qlinks['Screen Mode Q-Links']['map']:
            self.assertFalse(retired & set(row['Q-Links'].values()))

    def test_native_tab_phaser_stages_uses_a_knob_and_live_value(self):
        self._require_native_tabs()
        index=next(i for i,p in enumerate(self.params) if p['id']=='effects.phaserStages')
        parameter=self.params[index]
        self.assertEqual((parameter['kind'],parameter['min'],parameter['max']),('int',0,5))
        stages=[str(n) for n in range(1,7)]
        self.assertEqual(parameter['menuChoices'],stages)
        physical=self.native_aliases.get(index,index)
        self.assertEqual([item['value'] for item in self.native_tui['replacementStrings']
                          if item['key']==f'Parameter {physical}'],[stages])

        page,=[page for page in self.layout if page['title']=='CHORUS / PHASER']
        slot,=[slot for slot in page['slots'] if slot['index']==index]
        self.assertEqual(slot['style'],'fxmini')
        self.assertNotIn(index,{selector['parameter'] for selector in self._native_dropdowns([page])})
        definition=self._control_definition(page,slot)
        knob,=[node['componentData']['data'] for node in definition['componentsData']
               if node['componentData']['type']=='Knob']
        self.assertEqual((knob['knobType'],knob['handleName']),('GenericNoLabel','Data'))
        value,=[node for node in definition['componentsData'] if node['componentData']['type']=='Label'
                and node['componentData']['data']['type']=='Value']
        self.assertEqual(value['componentData']['data']['handleName'],f'Parameter {index}')
        self.assertEqual(value['bounds']['whenVisible'],'Always')
        self.assertFalse(value['bounds'].get('additionalInvalidatingHandles'))
        self.assertIn(('Mouse Down','Q-Link','Data'),
                      [(action['onAction'],action['handler'],action['handleName']) for action in definition['actions']])
        self.assertEqual(self._native_screen_qlinks(self._page_tab(page))['Q-Link 14'],index)

    def test_native_tab_knob_readouts_fit_and_bind_to_the_live_value(self):
        self._require_native_tabs()
        for title, identity, unit in (
            ('PERFORMANCE', 'cutoffHz', 'Hz'),
            ('Oscillators 1 + 2', 'source0.classic.shape', '%'),
            ('DUAL FILTERS', 'resonanceQ', 'Q'),
            ('AMP / FILTER ENVELOPES', 'amplitude.attack', ''),
            ('LOW FREQUENCY OSCILLATORS', 'lfo0.rateHz', 'Hz'),
            ('CHORUS / PHASER', 'effects.phaserStages', ''),
            ('EQ', 'effects.eqLowGainDb', ''),
            ('Patch Settings', 'tiModulation.portamento', ''),
            ('Global Settings', 'project.engineWorkers', ''),
        ):
            with self.subTest(page=title, parameter=identity):
                index, = [i for i, p in enumerate(self.params) if p['id'] == identity]
                page, = [page for page in self.layout if page['title'] == title]
                slots = [slot for slot in page['slots'] if slot['index'] == index]
                self.assertTrue(slots)
                handle = f'Parameter {index}'
                if unit:
                    handle = f'WithSuffix[ {unit}]/{handle}'
                for slot in slots:
                    children = self._control_definition(page, slot)['componentsData']
                    dial, = [node for node in children if node['componentData']['type'] == 'Knob']
                    value, = [node for node in children if node['componentData']['name'] == 'value']
                    data = value['componentData']['data']
                    self.assertEqual((data['type'], data['handleName']), ('Value', handle))
                    self.assertEqual(value['bounds']['whenVisible'], 'Always')
                    self.assertEqual(value['bounds']['acceptsHWFocus'], 'No')
                    x, y, width, height = map(int, value['bounds']['bounds'].split())
                    self.assertLessEqual(x + width, slot['w'])
                    self.assertLessEqual(y + height, slot['h'])
                    self.assertLessEqual(data['textStyle']['font']['height'] + 4, height)
                    dx, dy, dw, dh = map(int, dial['bounds']['bounds'].split())
                    self.assertTrue(dx + dw <= x or x + width <= dx or dy + dh <= y or y + height <= dy,
                                    'The rotary and its value need separate drawing areas')

    def test_native_tab_eq_uses_live_response_and_existing_sound_controls(self):
        self._require_native_tabs()
        import mpc_eq_panel as eq
        from build_mpc_skin import readable_size
        by_id={p['id']:index for index,p in enumerate(self.params)}
        page,=[page for page in self.layout if page['kind']=='eq']
        self.assertEqual(page['section'],'EQ')
        self.assertEqual({self.params[slot['index']]['id'] for slot in page['slots']},set(eq.KEYS))
        tab=self._page_tab(page)
        nodes=tab['componentDefinition']['componentsData']
        by_name={node['componentData']['name']:node for node in nodes}
        self.assertEqual(sum(node['componentData']['type']=='XYPad' for node in nodes),6)
        self.assertNotIn('EQ On',by_name)
        for key in eq.LEGACY_BYPASS_KEYS:
            self.assertTrue(self.params[by_id[key]]['readonly'])
            self.assertTrue(self.params[by_id[key]]['hostHidden'])
            self.assertTrue(self.params[by_id[key]]['reserveHostSlot'])
            self.assertNotIn(by_id[key],self._native_screen_qlinks(tab).values())
        shield=by_name['EQ passive marker shield']
        self.assertFalse(self.defs[shield['componentData']['type']]['ignoreMousePresses'])
        self.assertGreaterEqual(eq.GRAPH_H,210)
        self.assertEqual(shield['bounds']['bounds'],f'{eq.GRAPH_X} {eq.GRAPH_Y} {eq.GRAPH_W} {eq.GRAPH_H}')
        shapes,fill_colours=set(),set()
        for position,band in enumerate(('Low','Mid','High')):
            with Image.open(PROJECT/'skins'/eq.puck_asset(band)) as puck:
                shapes.add((puck.size,puck.getchannel('A').tobytes()))
                fill_colours.add(puck.getpixel((12,12)))
            selector_bounds=f'{eq.BAND_BUTTONS[position][0]} {eq.BAND_BUTTONS[position][1]} 112 60'
            caption=by_name[f'{band} edit caption']
            marker=by_name[f'{band} selected edit target']
            button=by_name[f'Edit {band} band']
            self.assertEqual(button['componentData']['type'],'Button')
            button_data=button['componentData']['data']
            self.assertEqual((button_data['buttonId'],button_data['numButtonsInGroup'],
                              button_data['handleName']),(position,len(eq.BANDS),eq.BAND_SELECTOR))
            self.assertEqual(button['handle remapping']['map'],[])
            self.assertEqual(button['bounds']['bounds'],selector_bounds)
            self.assertEqual(caption['bounds']['bounds'],selector_bounds)
            gate=f'IndexedEnabling/{position}/3/Local/3/eqBand'
            self.assertEqual(marker['bounds']['additionalInvalidatingHandles'],[gate])
            for decoration in (caption,marker):
                self.assertLess(nodes.index(decoration),nodes.index(button))
                self.assertEqual(decoration['bounds']['acceptsHWFocus'],'No')
                definition=self.defs[decoration['componentData']['type']]
                self.assertTrue(definition['ignoreMousePresses'])
                self.assertEqual(definition['actions'],[])
            caption_node,=self.defs[caption['componentData']['type']]['componentsData']
            self.assertEqual(caption_node['componentData']['type'],'Label')
            self.assertEqual(caption_node['componentData']['data']['text'],band.upper())
            self.assertEqual(caption_node['componentData']['data']['textStyle']['font']['height'],
                             readable_size(eq.BAND_CAPTION_SIZE))
            self.assertNotIn(f'{band} band On',by_name)
            passive,editor=(by_name[f'{band} EQ {role}'] for role in ('marker','editor'))
            self.assertLess(nodes.index(passive),nodes.index(shield))
            self.assertLess(nodes.index(shield),nodes.index(editor))
            for pad,gates in ((passive,[]),(editor,[gate])):
                data=pad['componentData']['data']
                self.assertEqual(pad['bounds'].get('additionalInvalidatingHandles',[]),gates)
                self.assertEqual(data['image'],eq.puck_asset(band))
                self.assertEqual(data['xPositionHandle'],f'Parameter {by_id[f"effects.eq{band}FrequencyHz"]}')
                self.assertEqual(data['yPositionHandle'],f'Parameter {by_id[f"effects.eq{band}GainDb"]}')
                x,y,w,h=map(int,pad['bounds']['bounds'].split())
                self.assertEqual((y,y+h-1),(int(eq.gain_y(16)),int(eq.gain_y(-16))))
                self.assertGreaterEqual(x,eq.GRAPH_X)
                self.assertLessEqual(x+w,eq.GRAPH_X+eq.GRAPH_W)
                self.assertGreaterEqual(y,eq.GRAPH_Y)
                self.assertLessEqual(y+h,eq.GRAPH_Y+eq.GRAPH_H)
            self.assertNotIn(f'{band} EQ flat response',by_name)
            control_names=('Frequency','Gain','Q') if band=='Mid' else ('Frequency','Gain')
            card_x,card_width=eq.BANDS[position][2:4]
            bounds=[]
            for name in control_names:
                control=by_name[f'{band} EQ {name}']
                self.assertNotIn(f'{band} EQ {name} disabled',by_name)
                self.assertFalse(control['bounds'].get('additionalInvalidatingHandles'))
                rect=tuple(map(int,control['bounds']['bounds'].split()))
                bounds.append(rect)
                self.assertGreaterEqual(rect[1],eq.GRAPH_Y+eq.GRAPH_H)
                self.assertLessEqual(rect[1]+rect[3],628)
                definition=self.defs[control['componentData']['type']]
                children={node['componentData']['name']:node for node in definition['componentsData']}
                knob,=[node for node in children.values() if node['componentData']['type']=='Knob']
                x,y,width,height=map(int,knob['bounds']['bounds'].split())
                self.assertEqual(width,height)
                self.assertEqual(width,eq.DIAL_SIZE)
                self.assertLess(width,156)
                self.assertLessEqual(abs(x+width/2-rect[2]/2),.5)
                for label in ('name','value'):
                    style=children[label]['componentData']['data']['textStyle']
                    self.assertGreaterEqual(style['font']['height'],22)
                    self.assertLess(style['font']['height'],29)
                    self.assertEqual(style['justification'],'horizontallyCentred verticallyCentred')
                _,caption_y,_,caption_h=map(int,children['name']['bounds']['bounds'].split())
                _,value_y,_,value_h=map(int,children['value']['bounds']['bounds'].split())
                self.assertLessEqual(caption_y+caption_h,y)
                self.assertLessEqual(y+height,value_y)
                self.assertLessEqual(value_y+value_h,rect[3])
            left=bounds[0][0]
            right=bounds[-1][0]+bounds[-1][2]
            self.assertLessEqual(abs((left+right)/2-(card_x+card_width/2)),.5)
        self.assertEqual((len(shapes),len(fill_colours)),(1,3))
        for segment in range(mpc_graphics.EQ_PATH_COUNT):
            node=by_name[f'EQ response segment {segment+1}']
            response=by_id[mpc_graphics.eq_path_key(segment)]
            self.assertTrue(self.params[response]['readonly'])
            self.assertEqual(node['componentData']['type'],'Path')
            data=node['componentData']['data']
            self.assertEqual(data['handleName'],f'Parameter {response}')
            self.assertFalse(data['drawPath'])
            x,y,w,h=map(int,node['bounds']['bounds'].split())
            tile=segment//mpc_graphics.EQ_PATH_SEGMENTS_PER_TILE
            self.assertEqual((x,y,w,h),
                             (eq.GRAPH_X+tile*mpc_graphics.EQ_PATH_TILE_WIDTH,eq.GRAPH_Y,
                              mpc_graphics.EQ_PATH_TILE_WIDTH+1,eq.GRAPH_H))
            self.assertLess(nodes.index(node),nodes.index(shield))
        self.assertEqual({i for i in self._native_screen_qlinks(tab).values() if i>=0},
                         {by_id[identity] for identity in eq.KEYS})

    def test_fx_type_headers_and_adaptive_native_visibility(self):
        self._assert_fx_type_headers_and_adaptive_visibility()

    def _assert_fx_type_headers_and_adaptive_visibility(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_effects import visible,visibility_handle
        byid={p['id']:i for i,p in enumerate(self.params)}
        pages=[p for p in self.layout if p['section']=='FX' and not p.get('native_hidden')]
        headers={self.params[s['index']]['id']:s for p in pages for s in p['slots'] if s['style']=='fxheader'}
        selectors=['reverbType','delayType','chorusType','distortionType','atomizerMode','filterBankType']
        if NATIVE_TABS:selectors.append('characterType')
        self.assertEqual(set(headers),{'effects.'+name for name in selectors})
        for page in pages:
            expected=(92,48) if NATIVE_TABS else (91,48)
            self.assertTrue(all((slot['y'],slot['h'])==expected for slot in page['slots']
                                if slot['style']=='fxheader'))
        def active(title,**settings):
            params=[dict(p) for p in self.params]
            for name,value in settings.items():params[byid['effects.'+name]]['default']=value
            page=next(p for p in pages if p['title']==title)
            slots=[s for s in page['slots'] if s['style']=='fxmini' and visible(s,params,byid)]
            # Every visible control is unique and has its own touch rectangle.
            ids=[self.params[s['index']]['id'].removeprefix('effects.') for s in slots]
            self.assertEqual(len(ids),len(set(ids)))
            for i,a in enumerate(slots):
                for b in slots[i+1:]:
                    self.assertFalse(a['x']<b['x']+b['w'] and b['x']<a['x']+a['w'] and a['y']<b['y']+b['h'] and b['y']<a['y']+a['h'])
            if NATIVE_TABS:
                for x in (24,652):
                    panel=[slot for slot in slots if x<=slot['x']<x+604]
                    for y in {slot['y'] for slot in panel}:
                        row=[slot for slot in panel if slot['y']==y]
                        left=min(slot['x'] for slot in row)
                        right=max(slot['x']+slot['w'] for slot in row)
                        self.assertLessEqual(abs(left+right-(2*x+604)),1,(title,settings,row))
            return set(ids)
        time_page='REVERB / DELAY' if NATIVE_TABS else 'STEP 1 / 2'
        modulation_page='CHORUS / PHASER' if NATIVE_TABS else time_page
        color_page='DISTORTION / COLORIZER' if NATIVE_TABS else 'STEP 2 / 2'
        bank_page='ATOMIZER / FILTER BANK' if NATIVE_TABS else 'FX FILTER BANK'
        atomizer_page=bank_page if NATIVE_TABS else color_page
        color_slots=next(page['slots'] for page in pages if page['title']==color_page)
        self.assertFalse(any(slot['index']==byid['effects.characterEnabled'] for slot in color_slots))
        for name,native_style in (('characterType','fxheader'),):
            slot,=[slot for slot in color_slots if slot['index']==byid['effects.'+name]]
            self.assertEqual(slot['style'],native_style if NATIVE_TABS else 'fxmini')
            self.assertFalse(slot.get('fx_conditions'))
        for kind in range(4):
            for sync in (0,1):
                ids=active(time_page,delayType=kind,delaySync=sync,reverbMode=2,reverbSync=sync)
                self.assertEqual('tapeLeftClock' in ids,kind==1)
                self.assertEqual('tapeRightClock' in ids,kind==1)
                self.assertEqual('tapeRatio' in ids,kind>=2)
                self.assertEqual('delayMode' in ids,kind==0)
                self.assertEqual('delaySeconds' in ids,kind!=1 and sync==0)
                self.assertEqual('delayBeats' in ids,kind!=1 and sync==1)
                self.assertEqual('reverbPredelayMs' in ids,sync==0)
                self.assertEqual('reverbBeats' in ids,sync==1)
                if NATIVE_TABS:
                    for rhythm in (0,1,5,6,22):
                        alternate=active(time_page,delayType=kind,delaySync=sync,delayMode=rhythm)
                        modulation={'delayModRateHz','delayModDepthMs','delayWaveform'}
                        self.assertEqual(alternate & modulation,modulation if kind or rhythm<6 else set())
        for kind in range(7):
            ids=active(modulation_page,chorusType=kind)
            self.assertEqual('chorusRateHz' in ids,bool(kind or NATIVE_TABS))
            self.assertEqual('chorusBalance' in ids,kind==4)
            self.assertEqual('chorusCrossoverHz' in ids,kind==4)
            self.assertTrue({'phaserStages','phaserMix','phaserDepth'}<=ids)
        for mode in range(4):
            ids=active(time_page,reverbMode=mode)
            self.assertEqual('reverbMix' in ids,bool(mode or NATIVE_TABS))
            self.assertEqual('reverbFeedback' in ids,mode>=2)
        distortion={'drive','distortionMix','distortionHighCutHz','distortionTreble',
                    'distortionTone','distortionQuality'}
        distortion_examples={
            1:{'drive','distortionMix','distortionHighCutHz'},
            6:distortion,
            9:{'drive','distortionMix'},
            15:{'drive','distortionMix','distortionHighCutHz','distortionTreble'},
            23:{'drive','distortionMix','distortionHighCutHz','distortionTone'},
        }
        for kind in range(26):
            bypassed=active(color_page,distortionType=kind,distortionEnabled=0,atomizerMode=0)
            for enabled in (0,1):
                ids=active(color_page,distortionType=kind,distortionEnabled=enabled,atomizerMode=0)
                if NATIVE_TABS:
                    self.assertNotIn('atomizerMix',ids)
                    self.assertEqual(ids,bypassed)
                    self.assertTrue({'drive','distortionMix'}<=ids)
                    if kind in distortion_examples:
                        self.assertEqual(ids & distortion,distortion_examples[kind])
                else:self.assertTrue(distortion<=ids,(kind,enabled,distortion-ids))
            for character in range(9):
                ids=active(color_page,distortionType=kind,characterType=character)
                self.assertEqual('characterTuneHz' in ids,character in (0,7,8))
                self.assertEqual('characterAmount' in ids,character in (0,7,8))
        atomizer={'atomizerMix','atomizerBeats','atomizerReverse','atomizerFreeze',
                  'atomizerTranspose','atomizerGate'}
        for mode in range(17):
            for enabled in (0,1):
                ids=active(atomizer_page,atomizerMode=mode,atomizerEnabled=enabled)
                self.assertTrue(atomizer<=ids,(mode,enabled,atomizer-ids))
        filter_bank={'filterBankMix','filterBankFrequencyHz','filterBankResonanceQ',
                     'filterBankShapeL','filterBankShapeR','filterBankSlope',
                     'frequencyShiftHz','filterBankStereoPhase','vowelMorph','combNote'}
        ring={'filterBankFrequencyHz','filterBankStereoPhase'}
        cutoff={'filterBankFrequencyHz','filterBankResonanceQ'}
        shape={'filterBankShapeL','filterBankShapeR'}
        bank_modes=(ring,ring,{'frequencyShiftHz','filterBankStereoPhase'}|shape,
                    {'vowelMorph','filterBankResonanceQ','filterBankStereoPhase'},
                    {'combNote','filterBankResonanceQ'},*([cutoff|shape]*4),
                    cutoff|{'filterBankSlope'},cutoff|{'filterBankSlope'},
                    cutoff|{'filterBankSlope','filterBankShapeL'})
        for mode in range(12):
            for enabled in (0,1):
                ids=active(bank_page,filterBankType=mode,filterBankEnabled=enabled)
                self.assertEqual('filterBankEnabled' in ids,not NATIVE_TABS)
                if NATIVE_TABS:self.assertEqual(ids & filter_bank,bank_modes[mode]|{'filterBankMix'})
                else:self.assertTrue(filter_bank<=ids,(mode,enabled,filter_bank-ids))
        if NATIVE_TABS:
            page=next(page for page in pages if page['title']==bank_page)
            slots=[slot for slot in page['slots']
                   if self.params[slot['index']]['id'].removeprefix('effects.') in filter_bank]
            self.assertEqual({self.params[slot['index']]['id'].removeprefix('effects.') for slot in slots},filter_bank)
            for slot in slots:
                self.assertLessEqual(652,slot['x'])
                self.assertLessEqual(slot['x']+slot['w'],1256)
                self.assertLessEqual(148,slot['y'])
                self.assertLessEqual(slot['y']+slot['h'],608)
        # Native visibility handles match the same predicates used in previews.
        nodes=[]
        for page in pages:
            tab=self._page_tab(page)
            children=tab['componentDefinition']['componentsData']
            nodes.extend(n for n in self._graphic_children(children) if n['componentData']['name'].startswith('Effect control '))
        from collections import Counter
        effect_handles={f'Parameter {i}' for key,i in byid.items() if key.startswith('effects.')}
        actual=Counter()
        for node in nodes:
            handle=node['handle remapping']['map'][0]['value']
            handles=node['bounds'].get('additionalInvalidatingHandles',[])
            predicates=tuple(sorted(h for h in handles if h.startswith(('IndexedEnabling/','RangedEnabling/')) and h.rsplit('/',1)[-1] in effect_handles))
            actual[handle,node['bounds']['bounds'],predicates]+=1
            if NATIVE_TABS:
                width=int(node['bounds']['bounds'].split()[2])
                children={child['componentData']['name']:child for child in self.defs[node['componentData']['type']]['componentsData']}
                knob=children.get('knob')
                if knob:
                    x,_,w,h=map(int,knob['bounds']['bounds'].split())
                    self.assertEqual(w,h)
                    self.assertGreaterEqual(w,76)
                    self.assertLessEqual(abs(2*x+w-width),1)
                    for label in ('name','value'):
                        style=children[label]['componentData']['data']['textStyle']
                        self.assertGreaterEqual(style['font']['height'],20)
                        self.assertEqual(style['justification'],'horizontallyCentred verticallyCentred')
        expected=Counter()
        for page in pages:
            for slot in page['slots']:
                if slot['style']!='fxmini':continue
                predicates=tuple(sorted(visibility_handle(name,values,count,byid) for name,values,count in slot.get('fx_conditions',[])))
                bounds=' '.join(str(slot[k]) for k in ('x','y','w','h'))
                expected[f'Parameter {slot["index"]}',bounds,predicates]+=1
        self.assertEqual(actual,expected)
        tune=f'Parameter {byid["effects.characterTuneHz"]}'
        self.assertLessEqual(sum(n for (handle,_,_),n in actual.items() if handle==tune),6)

    def test_native_tab_character_effect_bindings(self):
        if not NATIVE_TABS:self.skipTest('native artifact check')
        from mpc_effects import CHOICES
        byid={p['id']:i for i,p in enumerate(self.params)}
        self.assertEqual(CHOICES['characterType'],['Analog Boost','Vintage 1','Vintage 2',
            'Vintage 3','Pad Opener','Lead Enhancer','Bass Enhancer','Stereo Widener','Speaker Cabinet'])
        physical=lambda key:self.native_aliases.get(byid['effects.'+key],byid['effects.'+key])
        selector=self.params[byid['effects.characterType']]
        self.assertEqual((selector['min'],selector['max']),(0,8))
        self.assertEqual(selector.get('menuChoices',selector.get('choices')),CHOICES['characterType'])
        controls=[value for _,value in self.sdk_validation.walk(self.native_tui)
            if isinstance(value,dict) and 'componentData' in value]
        for key in ('characterEnabled','characterType','characterAmount','characterTuneHz'):
            handle=f'Parameter {physical(key)}'
            bound=[n for n in controls if any(m.get('value')==handle for m in n.get('handle remapping',{}).get('map',[]))]
            if key=='characterEnabled':
                self.assertFalse(bound,'retained Character bypass has no live skin control')
                self.assertTrue(self.params[byid['effects.'+key]]['hostHidden'])
                continue
            self.assertTrue(bound,key+' reaches a native skin control')
            if key not in ('characterAmount','characterTuneHz'):continue
            for selector in range(9):
                for distortion in range(26):
                    visible=0
                    for node in bound:
                        matches=True
                        for predicate in node.get('bounds',{}).get('additionalInvalidatingHandles',[]):
                            fields=predicate.split('/')
                            if not fields[-1].startswith('Parameter '):continue
                            alias=int(fields[-1].split()[-1])
                            if alias==physical('characterType'):value=selector
                            elif alias==physical('distortionType'):value=distortion
                            else:value=0
                            if fields[0]=='IndexedEnabling':matches &= value==int(fields[1])
                            elif fields[0]=='RangedEnabling':matches &= int(fields[1])<=value<=int(fields[2])
                        visible+=int(matches)
                    self.assertEqual(visible,int(selector in (0,7,8)),(key,selector,distortion))

    def test_fx_selectors_cover_native_ranges_and_recovered_presets(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_effects import CHOICES, SWITCHED_MODES, specifications
        params={p['id']:p for p in self.params}
        for name,choices in CHOICES.items():
            parameter=params['effects.'+name];spec=specifications()[name]
            if name in SWITCHED_MODES and name!='distortionType':
                self.assertEqual(parameter['menuChoices'],choices[1:],name)
                self.assertEqual(parameter['menuValues'],list(range(1,len(choices))),name)
                self.assertEqual(parameter['choices'],[choices[1],*choices[1:]],name)
                self.assertEqual(parameter['menuValueCount'],len(choices),name)
                self.assertEqual(parameter['default'],1,name)
            else:
                self.assertEqual(parameter.get('menuChoices',parameter.get('choices')),choices,name)
                if name=='distortionType':
                    self.assertEqual(parameter['menuValues'],list(range(26)))
                    self.assertEqual(parameter['choices'],choices)
            self.assertEqual(len(choices),int(spec['high']-spec['low'])+1,name)
            self.assertEqual(parameter['min'],spec['low'],name)
            self.assertEqual(parameter['max'],spec['high'],name)
        self.assertEqual(CHOICES['reverbType'],['Ambience','Small Room','Large Room','Hall'])
        self.assertEqual(len(CHOICES['distortionType']),26)
        self.assertEqual(len(CHOICES['delayMode']),23)
        self.assertEqual(len(CHOICES['filterBankType']),12)
        for name in ['eqLowGainDb','eqMidGainDb','eqHighGainDb']:
            self.assertEqual((params['effects.'+name]['min'],params['effects.'+name]['max']),(0,127))
        self.assertEqual(params['effects.atomizerTranspose']['unit'],'st')
        self.assertEqual(params['effects.frequencyShiftHz']['min'],-20000)

    def test_all_fx_bypass_buttons_bind_persistent_native_controls(self):
        names=['distortion','filterBank','character','eq','chorus','phaser','delay','reverb','atomizer']
        params={p['id']:p for p in self.params}
        slots={self.params[s['index']]['id']:s for page in self.layout if page['section'] in ('FX','EQ')
               for s in page['slots']}
        for name in names:
            key='effects.'+name+'Enabled'
            self.assertIn(key,slots)
            self.assertEqual(params[key]['field'],key)
            self.assertEqual(params[key]['kind'],'bool')
            self.assertEqual(params[key]['default'],int(name not in ('filterBank','atomizer')))
            self.assertEqual((params[key]['min'],params[key]['max']),(0,1))
            self.assertEqual(slots[key]['style'],'fxswitch' if NATIVE_TABS else 'fxmini')

    def test_legacy_filter_and_mod_views_keep_their_page_targets(self):
        self.assertFalse(NATIVE_TABS)
        pages={p['title']:p for p in self.layout}
        for title,position in [('DUAL FILTERS',(2,0)),('FOUR ENVELOPES',(3,0)),
                               ('LOW FREQUENCY OSCILLATORS',(3,1))]:
            page=pages[title]
            self.assertEqual((page['logical_function_key'],page['logical_subtab']),position)
        matrix=pages['MATRIX']
        self.assertEqual((matrix['page_id'],matrix['logical_function_key'],matrix['logical_subtab']),(11,3,2))
        self.assertEqual(len(matrix['slots']),6*7)
        self.assertEqual(len(self.qlinks['Screen Mode Q-Links']['map']),1)
        for title,detail_title in [('DUAL FILTERS','FILTER COMMON'),('FOUR ENVELOPES','AMPLITUDE DETAIL')]:
            tab=self._page_tab(pages[title])
            nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
            more=next(n for n in nodes if n['componentData']['name']=='MORE  >')
            detail=pages[detail_title]
            self.assertEqual(detail['page_id'],more['componentData']['data']['buttonId'])
            self.assertTrue(detail['is_more'])
            children=self._page_tab(detail)['componentDefinition']['componentsData']
            self.assertTrue(any(n['componentData']['name']=='<  BACK' for n in children))

    def test_native_images_keep_required_fields_in_mpc_parser_order(self):
        # A missing Image field rejects the entire TUI on the MPC, including
        # pages that do not display that image. Desktop previews do not parse it.
        def images(node):
            if isinstance(node,dict):
                component=node.get('componentData',{})
                if component.get('type')=='Image':yield component
                for child in node.values():yield from images(child)
            elif isinstance(node,list):
                for child in node:yield from images(child)
        components=list(images(self.tui))
        self.assertTrue(components)
        for component in components:
            with self.subTest(image=component['name']):
                data=component['data']
                required=['version']+(['imageType'] if data['version']==2 else [])+['colour','image']
                self.assertEqual(list(data)[:len(required)],required)

    def test_native_geometry_has_one_scalar_bank_without_frame_visibility_swaps(self):
        frame=next(i for i,p in enumerate(self.params) if p['id']=='visual.frame')
        gates={f'IndexedEnabling/{bank}/2/Parameter {frame}' for bank in (0,1)}
        curves=[]
        for tab in self.logical_pages:
            for node in self._native_leaves(tab['componentDefinition']['componentsData']):
                self.assertFalse(gates & set(node['bounds'].get('additionalInvalidatingHandles',[])))
                self.assertNotIn(node['componentData']['type'],('Path','Plotter'))
                data=node['componentData']['data']
                if node['componentData']['type']=='Envelope' and data['envelopeType']=='Pitch':
                    self._assert_native_curve(node);curves.append(node)
                    for key,value in data.items():
                        if key.endswith('Handle') and value.startswith('Parameter '):
                            identity=self.params[int(value.split()[-1])]['id']
                            self.assertFalse(identity.startswith('visual.segment.1.'))
                            self.assertFalse(identity.startswith('visual.table.'))
        self.assertTrue(curves)
        self.assertLess(len(curves),600,'Use native curve groups rather than thousands of cached Path objects')
        for index,identity in enumerate([f'visual.curve.{kind}.{channel}.end' for kind,count in [('wave',3),('filter',2),('lfo',2)] for channel in range(count)]+['visual.curve.time'],4717):
            parameter=self.params[index]
            self.assertEqual(parameter['id'],identity)
            self.assertTrue(parameter['readonly']);self.assertNotIn('field',parameter)
            self.assertEqual((parameter['min'],parameter['max']),(0,1))

    def test_remaining_images_and_native_controls_follow_the_host_schema(self):
        buttons=0
        for node in self._components():
            cd=node['componentData'];data=cd['data'];bounds=tuple(map(float,node['bounds']['bounds'].split()))
            if cd['type']=='Knob':
                self.assertEqual(data['knobType'],'GenericNoLabel')
                self.assertNotIn('filmStrip',data)
            elif cd['type']=='Image':
                self.assertEqual(data.get('imageType'),'Regular','Signal curves must use native geometry')
                self.assertLessEqual(bounds[2],64)
                self.assertLessEqual(bounds[3],48)
                with Image.open(PROJECT/'skins'/data['image']) as image:
                    self.assertLessEqual(image.width,64);self.assertLessEqual(image.height,48)
            elif cd['type']=='Button':
                buttons+=1
                for key in ('onImage','offImage'):
                    with Image.open(PROJECT/'skins'/data[key]) as image:self.assertEqual(image.size,bounds[2:])
            elif cd['type']=='Slider':
                if cd['name']=='Preset scrollbar':
                    self.assertEqual(data['sliderType'],'TrackAndThumb')
                    self.assertEqual(data['direction'],'Vertical')
                    self.assertRegex(data['handleName'],r'^Parameter \d+$')
                else:
                    self.assertEqual(data['sliderType'],'ColourBar')
                    self.assertNotIn('thumbImage',data);self.assertNotIn('revealedImage',data)
        self.assertGreater(buttons,0,'Native Button icons remain required by the SDK')

    def test_choice_panels_have_native_labels_real_bindings_and_complete_pagination(self):
        panels={int(key.removeprefix('ChoicePanel')):definition for key,definition in self.defs.items() if key.startswith('ChoicePanel')}
        self.assertTrue(panels)
        for index,panel in panels.items():
            children=choice_panel_children(panel,self.defs)
            choices=self.params[index].get('menuChoices',self.params[index].get('choices',['Off','On']))
            rows=[n for n in children if n['componentData']['type']=='Button' and n['componentData']['name'].startswith('Option ') and not n['componentData']['name'].startswith('Option page ')]
            self.assertEqual([n['componentData']['name'].split(' | ',1)[1] for n in rows],choices)
            self.assertEqual([n['componentData']['data']['buttonId'] for n in rows],
                             self.params[index].get('menuValues',list(range(len(choices)))))
            for option,(row,text) in enumerate(zip(rows,choices)):
                self.assertEqual(row['componentData']['data']['numButtonsInGroup'],self.params[index].get('menuValueCount',len(choices)))
                self.assertEqual(row['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
                self.assertEqual((row['componentData']['data']['onImage'],row['componentData']['data']['offImage']),('choice-row-on.png','choice-row-off.png'))
                caption=next(n for n in children if n['componentData']['name']==row['componentData']['name']+' caption')
                label=self.defs[caption['componentData']['type']]['componentsData']
                self.assertEqual(len(label),1)
                self.assertEqual(label[0]['componentData']['type'],'Label')
                self.assertEqual(label[0]['componentData']['data']['text'],text)
                self.assertEqual(caption['bounds']['bounds'],row['bounds']['bounds'])
                self.assertEqual(caption['bounds'].get('additionalInvalidatingHandles',[]),row['bounds'].get('additionalInvalidatingHandles',[]))
                if len(choices)>10:
                    page=next(i for i,p in enumerate(self.params) if p['id']=='ui.choice.'+self.params[index]['id']+'.page')
                    self.assertEqual(row['bounds']['additionalInvalidatingHandles'],[f'IndexedEnabling/{option//10}/{max(2,math.ceil(len(choices)/10))}/Parameter {page}'])
            for state in ('focussed','unfocussed'):self.assertEqual(panel['backgroundData'][state]['image'],'')
        self.assertIn('menu overlay',self.defs)
        native_menu_actions=[]
        for key,definition in self.defs.items():
            for action in definition['actions']:
                if action['handler']=='Show Overlay' and action['additionalData']=='menu overlay':native_menu_actions.append((key,action))
        self.assertEqual(native_menu_actions,[],'Every selector must use the explicit captioned option panels')
        for f in range(2):
            index=next(i for i,p in enumerate(self.params) if p['id']==f'filter{f+1}Mode')
            self.assertIn(index,panels,'Filter menus must avoid the blank native MenuOverlay')
            modes=['LP12','LP24','HP12','HP24','Bandpass','Notch','Bypass']
            if not f:modes.extend(f'Analog {pole} Pole' for pole in range(1,5))
            self.assertEqual(self.params[index]['choices'],modes)
            self.assertNotIn('menuValues',self.params[index])

    def test_choice_visibility_pages_and_close_share_real_parameter_handles(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        for tab in self.logical_pages:
            for node in tab['componentDefinition']['componentsData']:
                kind=node['componentData']['type']
                if not kind.startswith('ChoicePanel'):continue
                index=int(kind.removeprefix('ChoicePanel'));prefix='ui.choice.'+self.params[index]['id']
                opened=byid[prefix+'.open'];page=byid[prefix+'.page']
                cursor=byid[prefix+'.cursor'];confirm=byid[prefix+'.confirm']
                self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {cursor}'}])
                self.assertEqual(node['bounds']['acceptsHWFocus'],'Yes')
                self.assertEqual(node['bounds']['additionalInvalidatingHandles'],[f'IndexedEnabling/1/2/Parameter {opened}'])
                self.assertEqual(self.defs[kind]['actions'],[{'version':1,'onAction':'Enter Pressed','handler':'Toggle Switch',
                    'handleName':f'Parameter {confirm}','additionalData':''}])
                children=choice_panel_children(self.defs[kind],self.defs)
                self.assertFalse(any(n['componentData']['name']=='Done' for n in children))
                instruction=next(n for n in children if n['componentData']['name']=='instruction')
                self.assertEqual(instruction['componentData']['data']['text'],'TURN WHEEL TO BROWSE · PRESS TO APPLY · TAP AN OPTION TO APPLY')
                close=next(n for n in children if n['componentData']['name']=='Close')
                self.assertEqual(close['handle remapping']['map'],[{'key':'Data','value':f'Parameter {opened}'}])
                self.assertEqual(close['componentData']['type'],'Button')
                self.assertEqual(close['componentData']['data']['buttonId'],1)
                self.assertEqual(close['componentData']['data']['numButtonsInGroup'],1)
                self.assertEqual(close['bounds']['bounds'],'1176 12 64 64')
                self.assertEqual((close['componentData']['data']['onImage'],close['componentData']['data']['offImage']),
                                 ('choice-close-on.png','choice-close-off.png'))
                caption=next(n for n in children if n['componentData']['name']=='Close caption')
                self.assertEqual(caption['bounds']['bounds'],close['bounds']['bounds'])
                self.assertLess(children.index(caption),children.index(close))
                label=self.defs[caption['componentData']['type']]['componentsData']
                self.assertEqual([n['componentData']['data'].get('text') for n in label],['×'])
                self.assertEqual(label[0]['componentData']['data']['textStyle']['font']['height'],32)
                for entry in children:
                    if entry['componentData']['type']=='Button' and entry['componentData']['name'].startswith('Option page '):
                        self.assertEqual(entry['handle remapping']['map'],[{'key':'Data','value':f'Parameter {page}'}])

    def test_choice_wheel_focus_stages_cursor_and_preserves_actual_readouts(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        wrappers=[];readouts=0
        if NATIVE_TABS:
            edge=self.defs['NativeWheelFocusEdge']
            self.assertTrue(edge['ignoreMousePresses'])
            self.assertEqual(edge['actions'],[])
            self.assertEqual(edge['componentsData'],[])
        def resolve(handle,inherited):return inherited if handle=='Data' else handle
        def visit(nodes,inherited,stack):
            nonlocal readouts
            for node in nodes:
                key=node['componentData']['type']
                if key not in self.defs:continue
                self.assertNotIn(key,stack)
                mapping={pair['key']:pair['value'] for pair in node.get('handle remapping',{}).get('map',[])}
                handle=resolve(mapping.get('Data','Data'),inherited)
                definition=self.defs[key]
                if key.startswith('WheelSelector'):
                    wrappers.append(key)
                    self.assertEqual(node['bounds']['acceptsHWFocus'],'Yes')
                    cursor_index=int(handle.split()[-1]);cursor=self.params[cursor_index]
                    self.assertTrue(cursor['id'].startswith('ui.choice.') and cursor['id'].endswith('.cursor'))
                    identity=cursor['id'][len('ui.choice.'):-len('.cursor')]
                    target=byid[identity];actual=f'Parameter {target}'
                    readout=actual
                    if identity.startswith('tiModulation.softName'):
                        readout=f'Parameter {byid["ui.qlink."+identity[-1]]}'
                    self.assertEqual(cursor['choices'],self.params[target].get('menuChoices',self.params[target].get('choices',['Off','On'])))
                    confirm=byid['ui.choice.'+identity+'.confirm']
                    self.assertEqual(definition['actions'],[{'version':1,'onAction':'Enter Pressed','handler':'Toggle Switch',
                        'handleName':f'Parameter {confirm}','additionalData':''}])
                    original,*focus=definition['componentsData']
                    self.assertTrue(original['componentData']['type'].startswith('WheelOriginal'))
                    self.assertEqual(original['handle remapping']['map'],[{'key':'Data','value':actual}])
                    if NATIVE_TABS:
                        self.assertEqual(len(focus),4)
                        _,_,width,height=map(int,original['bounds']['bounds'].split())
                        horizontal={(0,0,width,2),(0,height-2,width,2)}
                        vertical={(0,0,2,height),(width-2,0,2,height)}
                        inset={(0,2,2,height-4),(width-2,2,2,height-4)}
                        edges=set()
                        for child in focus:
                            self.assertEqual(child['componentData']['type'],'NativeWheelFocusEdge')
                            self.assertEqual(child['handle remapping']['map'],[])
                            bounds=child['bounds']
                            self.assertEqual(bounds['acceptsHWFocus'],'No')
                            self.assertEqual(bounds['whenVisible'],'WhenFocussed')
                            self.assertEqual(bounds['boundsType'],'Absolute')
                            edges.add(tuple(map(int,bounds['bounds'].split())))
                        self.assertIn(edges,(horizontal|vertical,horizontal|inset))
                    else:
                        legacy_focus,=focus
                        self.assertEqual(legacy_focus['componentData']['type'],'Focus')
                    def inspect(children,parent,seen):
                        nonlocal readouts
                        for child in children:
                            self.assertEqual(child['bounds']['acceptsHWFocus'],'No')
                            component=child['componentData'];kind=component['type']
                            self.assertFalse(kind.startswith('WheelSelector'))
                            remap={pair['key']:pair['value'] for pair in child.get('handle remapping',{}).get('map',[])}
                            bound=resolve(remap.get('Data','Data'),parent)
                            if kind=='Label' and component['data'].get('type')=='Value':
                                readouts+=1
                                self.assertEqual(resolve(component['data']['handleName'],bound),readout)
                            if kind in self.defs:
                                self.assertNotIn(kind,seen)
                                for action in self.defs[kind]['actions']:
                                    self.assertNotEqual(resolve(action['handleName'],bound),handle)
                                inspect(self.defs[kind]['componentsData'],bound,seen|{kind})
                    inspect([original],handle,set())
                visit(definition['componentsData'],handle,stack|{key})
        for tab in self.logical_pages:visit(tab['componentDefinition']['componentsData'],None,set())
        self.assertTrue(wrappers)
        self.assertGreater(readouts,0)

    def test_choice_browse_highlight_has_independent_cursor_and_page_gates(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        highlight=self.defs['ChoiceBrowseHighlight']
        self.assertTrue(highlight['ignoreMousePresses'])
        self.assertEqual(highlight['actions'],[]);self.assertEqual(highlight['componentsData'],[])
        for state in ('focussed','unfocussed'):
            self.assertEqual(highlight['backgroundData'][state]['colour'],'ff34373d')
            self.assertEqual(highlight['backgroundData'][state]['image'],'')
        for key,panel in self.defs.items():
            if not key.startswith('ChoicePanel'):continue
            index=int(key.removeprefix('ChoicePanel'));identity=self.params[index]['id']
            choices=self.params[index].get('menuChoices',self.params[index].get('choices',['Off','On']))
            cursor=byid['ui.choice.'+identity+'.cursor'];page=byid['ui.choice.'+identity+'.page']
            nodes=choice_panel_children(panel,self.defs);count=math.ceil(len(choices)/10)
            for option,text in enumerate(choices):
                name=f'Option {option} | {text}'
                fill=next(n for n in nodes if n['componentData']['name']==name+' browse highlight')
                marker=next(n for n in nodes if n['componentData']['name']==name+' browse marker')
                caption=next(n for n in nodes if n['componentData']['name']==name+' caption')
                button=next(n for n in nodes if n['componentData']['name']==name)
                gates=([f'IndexedEnabling/{option//10}/{max(2,count)}/Parameter {page}'] if count>1 else [])
                gates.append(f'IndexedEnabling/{option}/{len(choices)}/Parameter {cursor}')
                self.assertEqual(fill['componentData']['type'],'ChoiceBrowseHighlight')
                self.assertEqual(fill['handle remapping']['map'],[{'key':'Data','value':f'Parameter {cursor}'}])
                self.assertEqual(fill['bounds']['bounds'],button['bounds']['bounds'])
                for node in (fill,marker):
                    self.assertEqual(node['bounds']['additionalInvalidatingHandles'],gates)
                    self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
                self.assertEqual(marker['componentData']['type'],'Separator')
                self.assertEqual(marker['componentData']['data']['colour'],'fff4f3ef')
                x,y,w,h=map(int,button['bounds']['bounds'].split())
                self.assertEqual(marker['bounds']['bounds'],f'{x+4} {y+6} 3 60')
                self.assertEqual(sorted((nodes.index(fill),nodes.index(marker),nodes.index(caption),nodes.index(button))),
                                 [nodes.index(fill),nodes.index(marker),nodes.index(caption),nodes.index(button)])
                self.assertEqual(button['bounds'].get('additionalInvalidatingHandles',[]),gates[:-1])
                self.assertEqual(button['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])

    def _assert_arp_step_editors(self):
        from mpc_extra_panels import ARP_STEP_TOP,ARP_STEP_TOUCH_IMAGE
        byid={p['id']:i for i,p in enumerate(self.params)}
        pages=[t for t in self.logical_pages if t['tabName'].startswith('ARP')]
        bank_size,height=(16,256) if NATIVE_TABS else (32,112)
        self.assertEqual(len(pages),32//bank_size)
        editor=self.defs['ArpStepEditor']
        template=[node for node in editor['componentsData'] if node['componentData']['type']!='Focus']
        self.assertEqual([n['componentData']['type'] for n in template],['XYPad','Label','Label'] if NATIVE_TABS else ['XYPad','Label'])
        pad,readout=template[:2]
        self.assertEqual(pad['bounds']['bounds'],f'0 0 72 {height}')
        self.assertEqual(pad['componentData']['data']['image'],ARP_STEP_TOUCH_IMAGE)
        with Image.open(PROJECT/'skins'/ARP_STEP_TOUCH_IMAGE) as image:
            self.assertEqual(image.size,(24,24))
            self.assertIsNone(image.getchannel('A').getbbox())
        self.assertEqual(readout['bounds']['bounds'],f'0 {height} {36 if NATIVE_TABS else 72} 18')
        if NATIVE_TABS:
            display=template[2]['componentData']['data']
            self.assertEqual((display['type'],display['handleName']),('Value','Data'))
        for bank,arp in enumerate(pages):
            nodes=arp['componentDefinition']['componentsData']
            editors=[n for n in nodes if n['componentData']['type']=='ArpStepEditor']
            self.assertEqual(len(editors),bank_size)
            for step,node in enumerate(editors,bank*bank_size):
                x=28+76*(step%16);y=ARP_STEP_TOP if NATIVE_TABS else 208+194*(step//16)
                length=f'Parameter {byid[f"arpStep{step}.length"]}'
                velocity=f'Parameter {byid[f"arpStep{step}.velocity"]}'
                enabled=f'Parameter {byid[f"arpStep{step}.enabled"]}'
                remap={pair['key']:pair['value'] for pair in node['handle remapping']['map']}
                self.assertEqual(node['bounds']['bounds'],f'{x} {y+48} 72 {height+18}')
                expected={'Data':velocity,'StepLength':length}
                if NATIVE_TABS:
                    step_link=f'Parameter {byid[f"ui.arp.velocity.{step}"]}'
                    expected.update(Data=step_link,StepVelocity=velocity)
                    self.assertEqual(node['bounds']['acceptsHWFocus'],'Yes')
                self.assertEqual(remap,expected)
                data=pad['componentData']['data']
                self.assertEqual(remap[data['xPositionHandle']],length)
                self.assertEqual(remap[data['yPositionHandle']],velocity)
                display_prefix,display_handle=readout['componentData']['data']['handleName'].split('/',1)
                self.assertEqual((display_prefix,remap[display_handle]),('WithPrefix[L ]',length))
                toggle=next(n for n in nodes if n['componentData']['name']==f'Step {step+1} enabled')
                self.assertEqual(toggle['bounds']['bounds'],f'{x} {y} 72 48')
                self.assertEqual(toggle['handle remapping']['map'],[{'key':'Data','value':enabled}])
                self.assertEqual(toggle['componentData']['data']['onImage'],f'step-{step+1:02d}-on.png')
                for state,colour in enumerate(('ff62666e','ffed2443')):
                    bar=next(n for n in nodes if n['componentData']['name']==f'Step {step+1} velocity display {state}')
                    self.assertEqual(bar['componentData']['type'],'Slider')
                    data=bar['componentData']['data']
                    self.assertEqual((data['sliderType'],data['direction']),('ColourBar','Vertical'))
                    self.assertEqual((data['handleName'],data['valueColour']),(velocity,colour))
                    self.assertEqual(bar['bounds']['bounds'],f'{x} {y+48} 72 {height}')
                    self.assertEqual(bar['bounds']['additionalInvalidatingHandles'],[f'IndexedEnabling/{state}/2/{enabled}'])
                    self.assertLess(nodes.index(bar),nodes.index(node))

    def test_native_tab_arp_steps_share_one_editor(self):
        self._require_native_tabs()
        self._assert_arp_step_editors()
        tabs=[tab for tab in self.native_tui['tabs'] if tab['tabName'].startswith('ARP')]
        self.assertEqual([tab['tabName'] for tab in tabs],['ARP','ARP17-32'])
        self.assertEqual([(tab['fnKeyIndex'],tab['fnKeySubIndex']) for tab in tabs],[(7,0),(7,1)])
        rows=[row for row in self.native_qlinks['Screen Mode Q-Links']['map']
              if row['Tab']==8]
        self.assertEqual([row['SubTab'] for row in rows],[1,2])
        for bank,(tab,row) in enumerate(zip(tabs,rows)):
            self.assertEqual(len(tab['qlinkBoundsData']),4)
            self.assertEqual(row['Bank Direction'],'Row')
            step_order=[row['Q-Links'][f'Q-Link {number}'] for number in range(1,17)]
            aliases={alias:index for index,alias in self.native_aliases.items()}
            self.assertEqual([self.params[aliases.get(index,index)]['id'] for index in step_order],
                             [f'ui.arp.velocity.{step}' for step in range(bank*16,bank*16+16)])
            for index in step_order:
                strings=[item['value'] for item in self.native_tui['replacementStrings']
                         if item['key']==f'Parameter {index}']
                self.assertEqual(strings,[['OFF']+[str(value) for value in range(128)]])

    def test_native_tab_arp_common_controls_use_the_wider_header_on_both_pages(self):
        self._require_native_tabs()
        from mpc_extra_panels import ARP_SETTINGS
        pages=[page for page in self.layout if page['kind']=='arpgrid']
        self.assertEqual(len(pages),2)
        regions=[]
        for page in pages:
            settings=[slot for slot in page['slots'] if slot['style']=='arpSetting']
            self.assertEqual(tuple(self.params[slot['index']]['id'] for slot in settings),ARP_SETTINGS)
            regions.append([(slot['x'],slot['y'],slot['w'],slot['h']) for slot in settings])
            step_top=min(slot['y'] for slot in page['slots'] if slot['style']=='step.enabled')
            self.assertGreaterEqual(step_top,260)
            for slot in settings:
                self.assertGreater(slot['w'],112)
                self.assertGreaterEqual(slot['h'],120)
                self.assertLess(slot['y']+slot['h'],step_top)
                definition=self._control_definition(page,slot)
                children={node['componentData']['name']:node for node in definition['componentsData']}
                for name in ('name','value'):
                    label=children[name]['componentData']['data']
                    self.assertGreaterEqual(label['textStyle']['font']['height'],24)
                if 'fader' in children:
                    fader=children['fader']
                    self.assertEqual(fader['componentData']['type'],'Slider')
                    data=fader['componentData']['data']
                    self.assertEqual((data['sliderType'],data['direction'],data['handleName']),('ColourBar','Horizontal','Data'))
                    _,y,w,h=map(int,fader['bounds']['bounds'].split())
                    self.assertEqual((w,h),(128,40))
                    _,label_y,_,label_h=map(int,children['value']['bounds']['bounds'].split())
                    self.assertLessEqual(label_y+label_h,y)
        self.assertEqual(regions[0],regions[1])

    def test_native_tab_four_knob_banks_keep_action_targets(self):
        self._require_native_tabs()
        sdk=SDK or os.environ['MPC_PLUGIN_SDK']
        sys.path.insert(0,str(Path(sdk)/'tools'))
        import gen_ui as ui
        path=PROJECT/'skins/Q-Links.json'
        source=json.loads(path.read_text(),object_pairs_hook=ui.Obj)
        variant=json.loads(ui.dump_json(four_knob_links(source)))
        defaults=self.native_qlinks
        screen='Screen Mode Q-Links'
        self.assertEqual(json.loads(ui.dump_json(source)),defaults)
        self.assertEqual(variant['Program Mode Q-Links'],defaults['Program Mode Q-Links'])
        expected={(1,1):[(13,5),(14,6),(15,7),(16,8)],(10,2):[(12,16)]}
        self.assertEqual(len(defaults[screen]['map']),len(variant[screen]['map']))
        for before,after in zip(defaults[screen]['map'],variant[screen]['map']):
            position=before['Tab'],before['SubTab']
            self.assertEqual(position,(after['Tab'],after['SubTab']))
            self.assertEqual(before['Bank Direction'],after['Bank Direction'])
            targets=before['Q-Links'].copy()
            for left,right in expected.get(position,()):
                left,right=f'Q-Link {left}',f'Q-Link {right}'
                targets[left],targets[right]=targets[right],targets[left]
            self.assertEqual(after['Q-Links'],targets)
        tabs={(tab['fnKeyIndex'],tab['fnKeySubIndex']):tab for tab in self.native_tui['tabs']}
        self.assertEqual(tabs[2,0]['qlinkBoundsData'],[])
        self.assertEqual(tabs[5,0]['qlinkBoundsData'],[])
        expected_focus={'ui.lfo0.waveform','ui.lfo1.waveform','effects.reverbType',
                        'effects.delayType','effects.chorusType','effects.distortionType',
                        'effects.characterType','effects.atomizerMode','effects.filterBankType'}
        focused=set()
        pages=[page for page in self.layout if not (page.get('is_more') or page.get('native_hidden'))]
        for selector in self._native_dropdowns(pages):
            identity=self.params[selector['parameter']]['id']
            if identity in expected_focus:
                focus, *actions=selector['definition']['actions']
                self.assertEqual((focus['onAction'],focus['handler'],focus['handleName']),
                                 ('Mouse Down','Q-Link','Data'))
                self.assertTrue(any(action['onAction']=='Mouse Down' and action['handler']=='Toggle Switch'
                                    for action in actions))
                focused.add(identity)
        self.assertEqual(focused,expected_focus)

    def test_ti_filter_inventory_is_exposed(self):
        coverage=json.loads((PROJECT/'filter-coverage.json').read_text())
        inventory=json.loads((ROOT/'docs/virus-ti-control-inventory.json').read_text())
        required={p['id'] for p in inventory['controls'] if p.get('public') and set(p.get('regions',[])) & {'Filter 1','Filter 2','Filters Common','Filter Env'}}
        self.assertEqual(required,set(coverage['controls']))
        ids={p['id'] for p in self.params}
        touch={self.params[s['index']]['id'] for p in self.layout for s in p['slots']}
        touch.update(self.params[index]['id'] for p in self.layout for s in p['slots'] for index in s.get('targets',[]))
        for value in coverage['controls'].values():self.assertIn(value['parameter'],ids & touch)
        self.assertTrue(all(len(self.defs[f'FilterSettingsState{i}']['componentsData'])>1 for i in range(3)))
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(p for p in self.layout if p['kind']=='filterpanels')
        tab=self._page_tab(page)
        nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
        for f in range(2):
            controls=[s for s in page['slots'] if s.get('filter')==f]
            core={'cutoff2Hz' if f else 'cutoffHz','resonance2Q' if f else 'resonanceQ'}|{f'filter{f+1}{key}' for key in ('EnvelopeOctaves','EnvelopePositive','KeyTracking','VelocityEnvelope','VelocityResonance')}
            extra={'filter1.graph.offset','filterCutoffLink'} if f else {'oscillatorSectionGain'}
            self.assertEqual({self.params[s['index']]['id'] for s in controls},core|extra)
            for slot in controls:
                self.assertEqual((slot['w'],slot['h']),(136,110))
                self.assertIn(slot['y'],(380,496))
                bounds=' '.join(str(slot[k]) for k in ('x','y','w','h'))
                component=slot.get('component_index',slot['index'])
                matches=[n for n in nodes if n['bounds']['bounds']==bounds and {'key':'Data','value':f'Parameter {component}'} in n.get('handle remapping',{}).get('map',[])]
                self.assertEqual(len(matches),1)
                gates=matches[0]['bounds'].get('additionalInvalidatingHandles',[])
                if slot['link_state'] is not None:
                    self.assertEqual(component,byid['ui.filter2.cutoffOrOffset'])
                    self.assertEqual(slot['style'],'sharedKnob')
                    self.assertEqual(slot['caption_parameter'],byid['ui.filter2.cutoffOrOffset.caption'])
                    self.assertFalse(any(f'Parameter {byid["filterCutoffLink"]}' in gate for gate in gates))
                if slot['filter_modes'] is not None:
                    self.assertEqual(slot['filter_modes'],[7,8,9,10])
                    self.assertIn(f'RangedEnabling/7/10/11/Parameter {byid["filter1Mode"]}',gates)
                if self.params[slot['index']]['id']=='filter1.graph.offset':self.assertIn(byid['filter2OffsetSemitones'],slot['targets'])
            for linked in (0,1):
                active=[s for s in controls if s['link_state'] in (None,linked)]
                for i,a in enumerate(active):
                    for b in active[i+1:]:
                        self.assertFalse(a['x']<b['x']+b['w'] and b['x']<a['x']+a['w'] and a['y']<b['y']+b['h'] and b['y']<a['y']+a['h'])
        proxy=byid['ui.filter2.cutoffOrOffset']
        shared_slots=[slot for slot in page['slots'] if slot.get('component_index')==proxy]
        self.assertEqual({slot['link_state'] for slot in shared_slots},{0,1})
        self.assertEqual({slot['index'] for slot in shared_slots},{byid['cutoff2Hz'],byid['filter1.graph.offset']})
        shared_nodes=[n for n in nodes if {'key':'Data','value':f'Parameter {proxy}'} in n.get('handle remapping',{}).get('map',[])]
        self.assertEqual(len(shared_nodes),1)
        def shared_primitives(definition,inherited):
            for node in definition['componentsData']:
                kind=node['componentData']['type']
                remaps={pair['key']:pair['value'] for pair in node.get('handle remapping',{}).get('map',[])}
                binding=remaps.get('Data',inherited)
                if binding=='Data':binding=inherited
                if kind in self.defs:yield from shared_primitives(self.defs[kind],binding)
                else:yield node,binding
        shared=list(shared_primitives(self.defs[shared_nodes[0]['componentData']['type']],f'Parameter {proxy}'))
        self.assertEqual(sum(n['componentData']['type']=='Knob' for n,_ in shared),1)
        caption_handle=f'Parameter {byid["ui.filter2.cutoffOrOffset.caption"]}'
        self.assertTrue(any(n['componentData']['type']=='Label' and n['componentData']['data']['type']=='Value' and
                            (n['componentData']['data']['handleName']==caption_handle or
                             n['componentData']['data']['handleName']=='Data' and binding==caption_handle) for n,binding in shared))
        offset=self.params[byid['filter1.graph.offset']]
        legacy=self.params[byid['filter2OffsetSemitones']]
        self.assertEqual((offset['min'],offset['max']),(-64,63))
        self.assertEqual((legacy['min'],legacy['max']),(-96,96))

    def test_filter_runtime_resolution_and_read_only_viewports(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'));import mpc_graphics as graphics
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(p for p in self.layout if p['kind']=='filterpanels')
        tab=self._page_tab(page)
        nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
        for f in range(2):
            definition=self.defs[f'FilterResponse{f}'];curve=self._graphic_children(definition['componentsData'])
            self.assertTrue(definition['ignoreMousePresses']);self.assertEqual(definition['actions'],[])
            self.assertEqual(sum(n['componentData']['type']=='Envelope' for n in curve),96)
            for point in range(0,288,3):
                node=next(n for n in curve if n['componentData']['name']==f'Filter {f+1} line {point} native envelope')
                self._assert_native_curve(node,self._curve_ids(graphics,'filter',f,point,288))
                self.assertEqual(node['_native_curve_cell']['bounds']['bounds'],f'{point*2-1} 0 7 192')
                self.assertEqual(node['componentData']['data']['lineColour'],'ffff304a' if f==0 else 'ffd5d8dc')
            root=next(n for n in nodes if n['componentData']['type']==f'FilterResponse{f}')
            self.assertEqual(root['bounds']['bounds'],f'{38+628*f} 144 {mpc_filter_panels.DETAIL_PLOT_WIDTH} 188')
            self.assertGreater(mpc_filter_panels.DETAIL_PLOT_WIDTH,2*graphics.FILTER_POINTS+1)
            self.assertEqual(root['bounds']['acceptsHWFocus'],'No')
            slope_index=byid[f'visual.filter{f}.response']
            slope,=[n for n in nodes if n['componentData']['name']==f'Filter {f+1} effective slope']
            self.assertEqual(slope['componentData']['data']['handleName'],f'Parameter {slope_index}')
            self.assertLessEqual(sum(map(int,slope['bounds']['bounds'].split()[1::2])),144)
            self.assertTrue(self.params[slope_index]['readonly'])
            self.assertEqual(self.params[slope_index]['choices'],list(mpc_filter_panels.RESPONSE_SLOPES))
            gate=f'Parameter {byid[f"visual.filter{f}.available"]}'
            self.assertIn(f'IndexedEnabling/1/2/{gate}',root['bounds']['additionalInvalidatingHandles'])
            unavailable=[n for n in nodes if n['componentData']['name']=='Unavailable filter model' and f'IndexedEnabling/0/2/{gate}' in n['bounds'].get('additionalInvalidatingHandles',[])]
            self.assertEqual(len(unavailable),1)
            for slot in page['slots']:
                self.assertFalse(slot['x']<38+628*f+mpc_filter_panels.DETAIL_PLOT_WIDTH and
                                 38+628*f<slot['x']+slot['w'] and slot['y']<336 and 144<slot['y']+slot['h'])
        self.assertFalse(any(n['componentData']['name'].endswith('cutoff resonance editor') for n in self._components()))
        self.assertNotIn('filter-touch.png',self._image_references())

    def test_filter_preview_clips_only_the_floor(self):
        for height,line_width,visible_height in ((192,4,188),(55,2,52)):
            with self.subTest(height=height):
                image=Image.new('RGB',(84,height+6))
                mpc_filter_panels.render_response(image,2,3,80,height,
                    [(0,0.),(79,0.)],'#ff304a',line_width)
                self.assertIsNone(image.getbbox())

                mpc_filter_panels.render_response(image,2,3,80,height,
                    [(0,.6),(16,.6),(25,1.),(40,0.),(79,0.)],'#ff304a',line_width)
                self.assertIsNotNone(image.crop((2,3,28,7)).getbbox())
                self.assertIsNotNone(image.crop((30,3+visible_height-1,48,3+visible_height)).getbbox())
                self.assertIsNone(image.crop((48,0,84,height+6)).getbbox())
                self.assertIsNone(image.crop((0,3+visible_height,84,height+6)).getbbox())

    def test_native_tab_filter_charts_have_no_grid_or_axis_labels(self):
        self._require_native_tabs()
        import mpc_main_panel

        main=next(page for page in self.layout if page.get('main_overview'))
        filters=next(page for page in self.layout if page['kind']=='filterpanels')
        filter_plots=[mpc_filter_panels.detail_plot_bounds(channel,native_tabs=True) for channel in range(2)]
        for page,lefts,top,width,height in (
            (main,[x+10 for x in mpc_main_panel.FILTER_X],mpc_main_panel.PLOT_Y,
             mpc_main_panel.PLOT_WIDTH,mpc_main_panel.PLOT_HEIGHT),
            (filters,[plot[0] for plot in filter_plots],*filter_plots[0][1:]),
        ):
            for left in lefts:
                with self.subTest(page=page['title'],left=left):
                    right=left+width-1
                    bottom=top+height-1
                    grid=[shape for shape in page['static_shapes'] if shape['kind']=='line'
                          and all(left<=x<=right and top<=y<=bottom for x,y in shape['points'])]
                    labels=[record for record in page['static_text']
                            for x,y in [record['xy']]
                            if left<=x<=right and top<=y<=bottom+5]
                    self.assertEqual(grid,[])
                    self.assertEqual(labels,[])

    def test_native_tab_presets_use_shared_navigation_search_and_count_bindings(self):
        from mpc_static_panels import STATIC_TEXT_HANDLE

        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        panel=self.defs['PresetListPanel']['componentsData']
        nodes={node['componentData']['name']:node for node in panel}

        def data_binding(identity):
            return [{'key':'Data','value':f'Parameter {byid[identity]}'}]

        def gates(node):
            return node['bounds']['additionalInvalidatingHandles']

        def check_origins(title,children,category,identity,positions):
            for source,caption in enumerate(('Factory','User')):
                origin=children[f'Preset origin {caption}']
                self.assertEqual(origin['componentData']['type'],'Label')
                data=origin['componentData']['data']
                self.assertEqual((data['type'],data['text'],data['handleName']),
                                 ('Text',caption,STATIC_TEXT_HANDLE))
                self.assertEqual(origin['bounds']['acceptsHWFocus'],'No')
                self.assertEqual(origin['handle remapping']['map'],[])
                self.assertEqual(gates(origin),[f'IndexedEnabling/{source}/2/Parameter {byid[identity]}'])
                bounds=[tuple(map(int,label['bounds']['bounds'].split())) for label in (title,origin,category)]
                self.assertEqual(bounds,positions)
                for (left,_,width,_),(right,_,_,_) in zip(bounds,bounds[1:]):
                    self.assertLessEqual(left+width,right)

        search=f'Parameter {byid["ui.presets.searchOpen"]}'
        categories=f'Parameter {byid["ui.presets.categoriesOpen"]}'
        opened=f'Parameter {byid["ui.presets.open"]}'
        count=f'Parameter {byid["browser.count"]}'
        cursor=byid['browser.cursor']
        cursor_steps=int(self.params[cursor]['max'])+1
        self.assertEqual([row['value'] for row in self.tui['replacementStrings']
                          if row['key']==f'Parameter {cursor}'],
                         [[str(rank) for rank in range(1,cursor_steps+1)]])
        confirm=f'Parameter {byid["browser.confirm"]}'
        selection=f'Parameter {byid["visual.browserSelectionRow"]}'
        list_gates=[f'IndexedEnabling/0/2/{search}']
        self.assertEqual(self.params[byid['browser.count']]['max'],32767)
        self.assertEqual(gates(nodes['No search matches']),
                         list_gates+[f'IndexedEnabling/0/32768/{count}'])
        scroll=nodes['Preset scrollbar']
        self.assertEqual(scroll['componentData']['type'],'Slider')
        self.assertEqual(scroll['componentData']['data']['direction'],'Vertical')
        self.assertEqual(scroll['componentData']['data']['handleName'],f'Parameter {byid["browser.scroll"]}')
        self.assertEqual(scroll['handle remapping']['map'],[])
        scroll_gates=list_gates+[f'RangedEnabling/8/32767/32768/{count}']
        self.assertEqual(gates(scroll),scroll_gates)
        self.assertEqual(scroll['bounds']['acceptsHWFocus'],'No')
        scroll_x,scroll_y,scroll_width,scroll_height=map(int,scroll['bounds']['bounds'].split())
        self.assertLessEqual(scroll_width,56)
        select_button=nodes['PresetSelect']
        select_definition=self.defs['PresetSelect']
        self.assertEqual(select_button['bounds']['acceptsHWFocus'],'Yes')
        self.assertEqual(select_button['handle remapping']['map'],data_binding('browser.cursor'))
        self.assertEqual(select_definition['componentsData'][0]['componentData']['data']['text'],'Select')
        self.assertEqual(
            [(action['onAction'],action['handler'],action['handleName']) for action in select_definition['actions']],
            [('Mouse Down','Toggle Switch',confirm),('Enter Pressed','Toggle Switch',confirm)])
        self.assertEqual(gates(select_button),list_gates+[f'NonZero/{count}'])
        self.assertEqual(gates(nodes['Preset scroll instructions']),gates(select_button))
        self.assertEqual(nodes['Preset scroll instructions']['componentData']['data']['text'],
                         'SCROLLBAR OR WHEEL  ·  DOUBLE-TAP TO LOAD')
        self.assertEqual(gates(nodes['Preset search keyboard']),[f'IndexedEnabling/1/2/{search}'])
        self.assertNotIn('Preset categories picker',nodes)
        search_box=self.defs['PresetSearchBox']
        for state in ('focussed','unfocussed'):
            self.assertEqual(search_box['backgroundData'][state]['image'],'preset-search-box.png')
        self.assertIn('preset-search-box.png',self._image_references())
        self.assertEqual(nodes['PresetSearchBox']['bounds']['bounds'],'0 4 1232 48')
        self.assertFalse(search_box['ignoreMousePresses'])
        search_labels={node['componentData']['name']:node for node in search_box['componentsData']}
        self.assertEqual(search_labels['Search text']['bounds']['bounds'],'54 0 1064 48')

        rows=[node for node in panel if node['componentData']['name'].startswith('BrowserRow')]
        self.assertEqual(len(rows),7)
        self.assertNotIn('browser-cell.png',self._image_references())
        self.assertNotIn('Browser-previous',nodes)
        self.assertNotIn('Browser-next',nodes)
        for row,node in enumerate(rows):
            identity=f'browser.row.{row}'
            key=f'BrowserRow{row}'
            self.assertEqual(node['componentData']['name'],key)
            self.assertEqual(node['handle remapping']['map'],data_binding('browser.cursor'))
            self.assertEqual(gates(node),[f'NonZero/Parameter {byid[identity]}',*list_gates])
            x,y,width,height=map(int,node['bounds']['bounds'].split())
            self.assertEqual((x,y,height),(0,64+46*row,46))
            self.assertEqual(x+width,scroll_x)
            self.assertLessEqual(scroll_y,y)
            self.assertGreaterEqual(scroll_y+scroll_height,y+height)
            self.assertEqual(node['bounds']['acceptsHWFocus'],'Yes')
            children={child['componentData']['name']:child for child in self.defs[key]['componentsData']}
            self.assertEqual(set(children),{'preset selection highlight','preset favorite star','preset name',
                                            'Preset origin Factory','Preset origin User','preset category','preset divider'})
            title,category,divider=(children[name] for name in ('preset name','preset category','preset divider'))
            highlight=next(child for child in children.values()
                           if child['componentData']['type']=='PresetRowHighlight')
            self.assertEqual(gates(highlight),[f'IndexedEnabling/{row+1}/8/{selection}'])
            self.assertEqual(highlight['bounds']['acceptsHWFocus'],'No')
            self.assertTrue(self.defs['PresetRowHighlight']['ignoreMousePresses'])
            self.assertEqual(title['componentData']['type'],'Label')
            self.assertEqual(title['handle remapping']['map'],data_binding(identity))
            self.assertEqual(category['componentData']['type'],'Label')
            self.assertEqual(category['componentData']['data']['type'],'Value')
            self.assertEqual(category['bounds']['acceptsHWFocus'],'No')
            category_identity=f'visual.browserRowCategory.{row}'
            self.assertEqual(category['handle remapping']['map'],data_binding(category_identity))
            self.assertTrue(self.params[byid[category_identity]]['readonly'])
            star=children['preset favorite star']
            star_data=star['componentData']['data']
            self.assertEqual(star['componentData']['type'],'Image')
            self.assertEqual((star_data['imageType'],star_data['image'],star_data['numFrames'],star_data['handleName']),
                             ('FilmStrip','preset-row-favorite.png',4,'Data'))
            self.assertEqual(star['bounds']['acceptsHWFocus'],'No')
            self.assertEqual(star['bounds']['bounds'],'16 11 22 22')
            self.assertEqual(star['handle remapping']['map'],data_binding(category_identity))
            check_origins(title,children,category,category_identity,
                          [(48,0,658,44),(712,0,92,44),(812,0,356,44)])
            self.assertEqual(divider['componentData']['type'],'Separator')
            self.assertEqual(divider['bounds']['bounds'],f'16 44 {width-32} 1')
            self.assertEqual(self.defs[key]['backgroundData']['unfocussed']['colour'],'00000000')
            actions=self.defs[key]['actions']
            self.assertEqual(
                [(action['onAction'],action['handler'],action['handleName']) for action in actions],
                [('Mouse Down','Toggle Switch',f'Parameter {byid[f"browser.select.{row}"]}'),
                 ('Double Click','Toggle Switch',f'Parameter {byid[f"browser.load.{row}"]}'),
                 ('Enter Pressed','Toggle Switch',confirm)])

        keyboard=self.defs['PresetSearchKeyboard']['componentsData']
        keys=[node for node in keyboard if node['componentData']['name'].startswith('Search key ')]
        mode=next(node for node in keyboard if node['componentData']['name']=='Search symbols')
        self.assertEqual(mode['componentData']['type'],'Button')
        self.assertEqual(mode['handle remapping']['map'],[{'key':'Data','value':'Local/2/presetSearchSymbols'}])
        def check_touch_targets(dialog,caption_layer,buttons):
            children=self.defs[dialog]['componentsData']
            layer=self.defs[caption_layer]
            self.assertTrue(layer['ignoreMousePresses'])
            placed=next(i for i,node in enumerate(children) if node['componentData']['type']==caption_layer)
            for button in buttons:
                bounds=button['bounds']['bounds']
                self.assertLess(placed,children.index(button))
                self.assertTrue(any(node['bounds']['bounds']==bounds for node in layer['componentsData']))
                self.assertFalse(any(node['componentData']['type']=='Label' and node['bounds']['bounds']==bounds
                                     for node in children[children.index(button)+1:]))
                face=button['componentData']['data']['offImage']
                with Image.open(PROJECT/'skins'/face) as bitmap:
                    self.assertLess(bitmap.getpixel((bitmap.width//2,bitmap.height//2))[3],16)
        check_touch_targets('PresetSearchKeyboard','PresetKeyCaptions',[*keys,mode])
        key_codes={node['componentData']['name']:node['componentData']['data']['buttonId'] for node in keys}
        self.assertGreater(len(keys),40)
        self.assertEqual(len(set(key_codes.values())),len(keys))
        self.assertEqual([key_codes[f'Search key {label}'] for label in ('SPACE','BACKSPACE','CLEAR')],
                         [32,8,127])
        for key in keys:
            self.assertEqual(key['handle remapping']['map'],data_binding('browser.searchCommand'))
            self.assertEqual(key['componentData']['data']['numButtonsInGroup'],128)

        key_positions={}
        for key in keys:
            command=key['componentData']['data']['buttonId']
            bounds=tuple(map(int,key['bounds']['bounds'].split()))
            key_positions[command]=bounds
            x,y,w,h=bounds
            self.assertGreaterEqual(h,60)
            self.assertTrue(0<=x<x+w<=1232 and 0<=y<y+h<=390)
        left_edges=[]
        row_ys=[]
        for letters in ('QWERTYUIOP','ASDFGHJKL','ZXCVBNM'):
            positions=[key_positions[ord(letter)] for letter in letters]
            self.assertEqual([x for x,_,_,_ in positions],sorted(x for x,_,_,_ in positions))
            self.assertEqual(len({y for _,y,_,_ in positions}),1)
            left_edges.append(positions[0][0])
            row_ys.append(positions[0][1])
        self.assertLess(left_edges[0],left_edges[1])
        self.assertLess(left_edges[1],left_edges[2])
        self.assertEqual(row_ys,sorted(set(row_ys)))
        self.assertGreater(key_positions[8][0],key_positions[ord('M')][0])
        self.assertEqual(key_positions[8][1],row_ys[2])
        for which in range(2):
            local_gate=f'IndexedEnabling/{which}/2/Local/2/presetSearchSymbols'
            active=[tuple(map(int,node['bounds']['bounds'].split())) for node in [*keys,mode]
                    if (not node['bounds'].get('additionalInvalidatingHandles')
                        or local_gate in gates(node))]
            active.append(tuple(map(int,next(node['bounds']['bounds'] for node in keyboard
                                            if node['componentData']['type']=='PresetSearchDone').split())))
            for i,(x,y,w,h) in enumerate(active):
                for ax,ay,aw,ah in active[i+1:]:
                    self.assertTrue(x+w<=ax or ax+aw<=x or y+h<=ay or ay+ah<=y,
                                    ('Overlapping search keys',which,(x,y,w,h),(ax,ay,aw,ah)))

        main_page=next(page for page in self.layout if page['section']=='MAIN')
        main={node['componentData']['name']:node
              for node in self._page_tab(main_page)['componentDefinition']['componentsData']}
        dropdown=main['BrowserCurrent']
        preset_panel=main['Preset dropdown']
        category_panel=main['Preset categories picker']
        self.assertEqual(gates(preset_panel),
                         [f'IndexedEnabling/1/2/{opened}',f'IndexedEnabling/0/2/{categories}'])
        self.assertEqual(gates(category_panel),[f'IndexedEnabling/1/2/{categories}'])
        self.assertEqual(category_panel['bounds']['bounds'],preset_panel['bounds']['bounds'])
        for panel in (preset_panel,category_panel):
            self.assertEqual(panel['bounds']['showWhenDataModelInvalid'],'Hide')
        x,y,width,height=map(int,dropdown['bounds']['bounds'].split())
        favorite_handle=f'Parameter {byid["visual.browserFavorite"]}'
        command_binding=data_binding('browser.searchCommand')
        star_names=('Favorite current preset','Unfavorite current preset')
        self.assertTrue(self.params[byid['visual.browserFavorite']]['readonly'])
        star_images=[]
        for state,name in enumerate(star_names):
            button=main[name]
            self.assertEqual(button['componentData']['type'],'Button')
            art=button['componentData']['data']
            self.assertEqual((art['buttonId'],art['numButtonsInGroup']),(3,128))
            self.assertEqual(art['onImage'],art['offImage'])
            star_images.append(art['offImage'])
            self.assertEqual(button['handle remapping']['map'],command_binding)
            self.assertEqual(gates(button),[f'IndexedEnabling/{state}/2/{favorite_handle}'])
            bx,by,bw,bh=map(int,button['bounds']['bounds'].split())
            self.assertEqual(by+bh/2,y+height/2)
            self.assertGreaterEqual(by,y)
            self.assertLessEqual(by+bh,y+height)
            self.assertEqual((bw,x-bx-bw),(56,8))
        self.assertNotIn(3,key_codes.values())
        self.assertEqual(star_images,['preset-favorite-outline.png','preset-favorite-filled.png'])
        with Image.open(PROJECT/'skins'/star_images[0]) as empty, Image.open(PROJECT/'skins'/star_images[1]) as filled:
            self.assertEqual(empty.size,(56,56))
            self.assertEqual(filled.size,empty.size)
            self.assertNotEqual(empty.getpixel((28,28)),filled.getpixel((28,28)))
        with Image.open(PROJECT/'skins/preset-row-favorite.png') as strip:
            self.assertEqual(strip.size,(22,88))
            frames=[strip.crop((0,top,22,top+22)) for top in range(0,88,22)]
            self.assertIsNone(frames[0].getchannel('A').getbbox())
            self.assertIsNotNone(frames[1].getchannel('A').getbbox())
            self.assertEqual(frames[0].tobytes(),frames[2].tobytes())
            self.assertEqual(frames[1].tobytes(),frames[3].tobytes())
        card=self.defs['BrowserCurrent']
        self.assertFalse(any(node['componentData']['name'] in star_names for node in card['componentsData']))
        self.assertEqual(dropdown['handle remapping']['map'],data_binding('browser.cursor'))
        current_label=next(node for node in card['componentsData'] if node['componentData']['name']=='value')
        self.assertEqual(current_label['handle remapping']['map'],data_binding('browser.current'))
        from mpc_parameter_catalog import BROWSER_CURRENT_CATEGORIES
        category_label=next(node for node in card['componentsData']
                            if node['componentData']['name']=='Preset categories')
        current_children={node['componentData']['name']:node for node in card['componentsData']}
        self.assertEqual(category_label['handle remapping']['map'],data_binding(BROWSER_CURRENT_CATEGORIES))
        self.assertTrue(self.params[byid[BROWSER_CURRENT_CATEGORIES]]['readonly'])
        self.assertEqual(category_label['componentData']['data']['textStyle']['justification'],
                         'right verticallyCentred')
        check_origins(current_label,current_children,category_label,BROWSER_CURRENT_CATEGORIES,
                      [(14,24,246,36),(266,24,92,36),(364,24,322,36)])
        category_left,_,category_width,_=map(int,category_label['bounds']['bounds'].split())
        arrow=next(node for node in card['componentsData'] if node['componentData']['name']=='arrow')
        self.assertLess(category_left+category_width,int(arrow['bounds']['bounds'].split()[0]))
        self.assertEqual(
            [(action['onAction'],action['handler'],action['handleName']) for action in card['actions']],
            [('Mouse Down','Toggle Switch',opened),('Enter Pressed','Toggle Switch',confirm)])

        for name,command in (('Previous preset',1),('Next preset',2)):
            button=main[name]
            identity='browser.previous' if command==1 else 'browser.next'
            self.assertTrue(self.params[byid[identity]]['readonly'])
            self.assertEqual(button['handle remapping']['map'],data_binding(identity))
            self.assertEqual(button['bounds']['acceptsHWFocus'],'Yes')
            self.assertEqual(button['bounds']['showWhenDataModelInvalid'],'Show')
            self.assertEqual(button['bounds']['whenVisible'],'Always')
            self.assertEqual(button['componentData']['type'],'Button')
            normal_face=f'preset-step-{command}.png'
            pressed_face=f'preset-step-{command}-focus.png'
            self.assertEqual(button['componentData']['data'],{
                'version':2,'onImage':pressed_face,'offImage':normal_face,
                'buttonId':1,'numButtonsInGroup':1,'handleName':'Data','gestureBehaviour':'Instant',
            })
            with Image.open(PROJECT/'skins'/pressed_face) as pressed, Image.open(PROJECT/'skins'/normal_face) as normal:
                arrow=(16,16,40,40)
                self.assertEqual(pressed.crop(arrow).tobytes(),normal.crop(arrow).tobytes())
                self.assertNotEqual(pressed.tobytes(),normal.tobytes())
            self.assertNotIn(command,key_codes.values())
            bx,by,bw,bh=map(int,button['bounds']['bounds'].split())
            self.assertEqual(by+bh/2,y+height/2)
            self.assertGreaterEqual(by,y)
            self.assertLessEqual(by+bh,y+height)
            previous_target=int(main[star_names[0]]['bounds']['bounds'].split()[0])
            self.assertEqual(previous_target-bx-bw if command==1 else bx-x-width,8)

        self.assertEqual(sum(p['id'].startswith('browser.row.') for p in self.params),21)
        self.assertEqual(sum(p['id'].startswith('browser.load.') for p in self.params),21)
        self.assertEqual({p['id'] for p in self.params if p['id'].startswith('browser.search')},
                         {'browser.searchCommand','browser.searchText'})
        self.assertEqual(nodes['Browser preset count']['handle remapping']['map'],data_binding('browser.count'))
        closed_count=next(node for node in self.defs['BrowserCurrent']['componentsData']
                          if node['componentData']['name']=='Preset count')
        self.assertEqual(closed_count['handle remapping']['map'],data_binding('browser.count'))
        self.assertEqual(gates(closed_count),[f'IndexedEnabling/0/2/{opened}'])

        picker={node['componentData']['name']:node for node in self.defs['PresetCategoriesPicker']['componentsData']}
        category_cursor='ui.presets.categoryCursor'
        category_confirm=f'Parameter {byid["ui.presets.categoryConfirm"]}'
        category_focus=f'Parameter {byid["visual.browserCategoryCursorRow"]}'
        detents=[str(rank) for rank in range(1,51)]
        self.assertEqual([row['value'] for row in self.tui['replacementStrings']
                          if row['key']==f'Parameter {byid[category_cursor]}'],[detents])
        for row in range(7):
            name=f'PresetCategoryRow{row}'
            row_handle=f'visual.browserCategoryRow.{row}'
            row_node=picker[name]
            self.assertEqual(row_node['bounds']['bounds'],nodes[f'BrowserRow{row}']['bounds']['bounds'])
            self.assertEqual(row_node['bounds']['acceptsHWFocus'],'Yes')
            self.assertEqual(row_node['handle remapping']['map'],data_binding(category_cursor))
            self.assertEqual(gates(row_node),[f'NonZero/Parameter {byid[row_handle]}'])
            definition=self.defs[name]
            self.assertEqual(
                [(action['onAction'],action['handler'],action['handleName']) for action in definition['actions']],
                [('Enter Pressed','Toggle Switch',category_confirm)])
            children={node['componentData']['name']:node for node in definition['componentsData']}
            self.assertEqual(children['Category name']['handle remapping']['map'],data_binding(row_handle))
            self.assertEqual(gates(children['Category cursor marker']),
                             [f'IndexedEnabling/{row+1}/8/{category_focus}'])
            self.assertEqual(children['Category cursor marker']['bounds']['showWhenDataModelInvalid'],'Hide')
            checked=byid[f'visual.browserCategoryChecked.{row}']
            selection=children['Category selection']
            self.assertEqual(selection['componentData']['type'],'Image')
            data=selection['componentData']['data']
            self.assertEqual((data['imageType'],data['numFrames'],data['handleName']),
                             ('FilmStrip',2,f'Parameter {checked}'))
            self.assertNotIn('additionalInvalidatingHandles',selection['bounds'])
            self.assertNotIn('Category selected',children)
            divider=children['Special category divider']
            self.assertEqual(divider['componentData']['type'],'Separator')
            self.assertEqual(divider['bounds']['acceptsHWFocus'],'No')
            self.assertEqual(gates(divider),[f'IndexedEnabling/1/2/Parameter {byid[row_handle]}'])
            _,dy,_,dh=map(int,divider['bounds']['bounds'].split())
            self.assertEqual(dy+dh,int(row_node['bounds']['bounds'].split()[-1]))
            self.assertGreater(dh,1)
            if row==0:
                width,height=map(int,selection['bounds']['bounds'].split()[2:])
                with Image.open(PROJECT/'skins'/data['image']) as strip:
                    self.assertEqual(strip.size,(width,2*height))
                    self.assertIsNone(strip.crop((0,0,width,height)).getchannel('A').getbbox())
                    on=strip.crop((width-184,height,width,2*height))
                    self.assertIn((255,207,103,255), on.get_flattened_data())
            touch=children['Toggle category row']
            self.assertIs(touch,definition['componentsData'][-1])
            self.assertEqual(touch['handle remapping']['map'],data_binding('ui.presets.categorySelect'))
            self.assertEqual(touch['bounds']['acceptsHWFocus'],'No')
            self.assertEqual(touch['bounds']['bounds'],'0 0 '+ ' '.join(row_node['bounds']['bounds'].split()[2:]))
            self.assertEqual(touch['componentData']['data']['buttonId'],row+1)
            self.assertEqual(touch['componentData']['data']['numButtonsInGroup'],8)
            with Image.open(PROJECT/'skins'/touch['componentData']['data']['offImage']) as bitmap:
                self.assertLess(bitmap.getpixel((bitmap.width//2,bitmap.height//2))[3],16)
        category_scroll=picker['Category scrollbar']
        self.assertEqual(category_scroll['bounds']['bounds'],scroll['bounds']['bounds'])
        self.assertEqual(category_scroll['bounds']['acceptsHWFocus'],'No')
        self.assertEqual(category_scroll['componentData']['type'],'Slider')
        self.assertEqual(category_scroll['componentData']['data']['direction'],'Vertical')
        self.assertEqual(category_scroll['componentData']['data']['handleName'],
                         f'Parameter {byid["ui.presets.categoryScroll"]}')
        favorites_filter=f'Parameter {byid["browser.favoritesFilter"]}'
        favorites_gates=[f'IndexedEnabling/{state}/2/{favorites_filter}' for state in (0,1)]
        category_header={node['componentData']['name']:node for node in self.defs['BrowserCategory']['componentsData']}
        self.assertEqual(gates(category_header['value']),[favorites_gates[0]])
        self.assertEqual(gates(category_header['Favorites filter']),[favorites_gates[1]])
        self.assertEqual(gates(category_header['Other categories active']),
                         [favorites_gates[1],f'NonZero/Parameter {byid["browser.categorySummary"]}'])
        self.assertEqual(main['BrowserCategory']['handle remapping']['map'],data_binding(category_cursor))
        self.assertEqual(
            {(action['onAction'],action['handleName']) for action in self.defs['BrowserCategory']['actions']},
            {('Mouse Down',categories),('Enter Pressed',category_confirm)})
        self.assertNotIn('Close preset categories',picker)
        done=picker['Done choosing categories']
        self.assertEqual(done['bounds']['acceptsHWFocus'],'No')
        x,y,w,h=map(int,done['bounds']['bounds'].split())
        _,_,panel_width,panel_height=map(int,category_panel['bounds']['bounds'].split())
        _,list_y,_,list_height=map(int,category_scroll['bounds']['bounds'].split())
        self.assertGreaterEqual(y,list_y+list_height)
        self.assertLess(x+w,panel_width)
        self.assertLessEqual(y+h,panel_height)
        done_scene=self.defs[done['componentData']['type']]
        self.assertEqual(done_scene['componentsData'][0]['componentData']['data']['text'],'Done')
        self.assertEqual([(a['onAction'],a['handler'],a['handleName']) for a in done_scene['actions']],
                         [('Mouse Down','Toggle Switch',categories)])
        self.assertEqual({action['handleName'] for action in self.defs['PresetSearchBox']['actions']},{search})
        self.assertEqual({action['handleName'] for action in self.defs['PresetSearchDone']['actions']},{'Data'})
        self.assertFalse(any(p['id'].startswith('browser.category.') for p in self.params))

    def test_main_has_both_filter_pairs_and_browser_uses_scrollable_rows(self):
        main=next(p for p in self.layout if p['section']=='MAIN')
        byid={p['id']:i for i,p in enumerate(self.params)}
        knobs={s['index'] for s in main['slots'] if s['style']=='mainfilter'}
        self.assertEqual(knobs,{byid[k] for k in ['cutoffHz','resonanceQ','cutoff2Hz','resonance2Q']})
        self.assertFalse(any(self.params[s['index']]['id'].startswith('macro.') for s in main['slots']))
        rows=[s for s in main['slots'] if self.params[s['index']]['id'].startswith('browser.select.')]
        self.assertEqual(len(rows),7)
        self.assertEqual(len({s['x'] for s in rows}),1)
        self.assertEqual(len({s['y'] for s in rows}),7)

    def test_osc_opens_with_the_three_source_overview_then_individual_sources(self):
        tabs=[t for t in self.logical_pages if t['fnKeyIndex']==1]
        self.assertEqual([t['fnKeySubIndex'] for t in tabs],[0,1,2,3])
        self.assertEqual([t['tabName'] for t in tabs],['OSC MIX','OSC 1','OSC 2','OSC 3'])
        sources=[p for p in self.layout if p['kind']=='sources']
        self.assertEqual([p['source_ids'] for p in sources],[[],[0],[1],[2]])
        self.assertEqual([p['mixer'] for p in sources],[True,False,False,False])
        self.assertEqual([p['title'] for p in sources],['OSC MIX','OSC 1','OSC 2','OSC 3'])
        self.assertFalse(any(p['title']=='WAVETABLES' for p in self.layout))
        more=next(p for p in self.layout if p['title']=='OSC COMMON')
        self.assertTrue(more['is_more']);self.assertEqual(more['logical_subtab'],0)
        semitone=next(index for index,param in enumerate(self.params) if param['id']=='oscillator2Semitones')
        self.assertIn(semitone,{slot['index'] for slot in more['slots']})
        more_ids={self.params[slot['index']]['id'] for slot in more['slots']}
        self.assertFalse({f'wavetable{osc}.interpolate' for osc in range(3)} & more_ids)
        self.assertFalse({f'classic{osc}.blend' for osc in range(3)} & more_ids)
        for title in ('OSC MIX','OSC 2'):
            page=next(page for page in sources if page['title']==title)
            tab=next(tab for tab in tabs if tab['fnKeySubIndex']==page['logical_subtab'])
            children=tab['componentDefinition']['componentsData']
            button=next(node for node in children if node['componentData']['name']=='MORE  >')
            self.assertEqual(button['componentData']['data']['buttonId'],more['page_id'])
        self.assertTrue(any(node['componentData']['name']=='<  BACK'
                            for node in self._page_tab(more)['componentDefinition']['componentsData']))
        ids={self.params[slot['index']]['id'] for page in sources for slot in page['slots']}
        labels=['Classic','Hypersaw','Wavetable','Wavetable PWM','Simple Grain Table','Complex Grain Table','Simple Formant Table','Complex Formant Table']
        for osc in range(3):
            source=next(page for page in sources if osc in page['source_ids'])
            self.assertIn(f'source{osc}.algorithm',ids)
            self.assertNotIn(f'source{osc}.type',ids)
            self.assertNotIn(f'source{osc}.waveform',ids)
            selector=next(slot for slot in source['slots'] if slot['style']=='source.mode')
            for hidden in (f'source{osc}.type',f'source{osc}.waveform'):
                self.assertIn(next(i for i,param in enumerate(self.params) if param['id']==hidden),selector['targets'])
            legacy=next(param for param in self.params if param['id']==f'source{osc}.type')
            self.assertEqual((legacy['min'],legacy['max'],len(legacy['choices'])),(0,3,4))
            algorithm=next(param for param in self.params if param['id']==f'source{osc}.algorithm')
            self.assertEqual((algorithm['min'],algorithm['max'],algorithm['choices']),(0,7,labels))
            self.assertTrue(algorithm['ui_control'])
            table_selectors=[slot for slot in source['slots'] if slot['style']=='source.tableSelector']
            self.assertEqual({slot['family'] for slot in table_selectors},set(range(2,8)))
            self.assertTrue(all(self.params[slot['index']]['id']==f'wavetable{osc}.id' for slot in table_selectors))
            self.assertTrue(all((slot['x'],slot['y'],slot['w'],slot['h'])==(648,92,592,36) for slot in table_selectors))
            self.assertFalse(any(slot['style']=='sourceRow' and self.params[slot['index']]['id']==f'wavetable{osc}.id' for slot in source['slots']))
            expected={0:{f'source{osc}.classic.shape',f'source{osc}.classic.waveOrWidth'},
                      1:{f'hyper{osc}.{key}' for key in ('density','spread','sync')},
                      2:{f'wavetable{osc}.{key}' for key in ('position','sharpness')},
                      3:{f'wavetable{osc}.position',f'wavetable{osc}.sharpness',f'wavePWM{osc}.width',f'wavePWM{osc}.detune'}}
            if osc<2:expected[0].add(f'classic{osc}.keyFollow')
            for family in (4,6):expected[family]={f'wavetable{osc}.position',f'wavetable{osc}.sharpness',f'grain{osc}.shift'}
            for family in (5,7):expected[family]={f'wavetable{osc}.position',f'wavetable{osc}.sharpness'}|{f'grain{osc}.{key}' for key in ('shift','spread','detune')}
            if osc==2:
                for family in range(2,8):expected[family].discard('wavetable2.sharpness')
            for family in range(8):
                controls={self.params[slot['index']]['id'] for slot in source['slots'] if slot.get('family')==family and slot['style'] in ('sourceRow','classicShape','classicDual')}
                tuning={f'oscillator{osc+1}Semitones'}
                if osc:tuning.add('detuneCents' if osc==1 else 'oscillator3DetuneCents')
                self.assertEqual(controls-tuning,expected[family],(osc,family))
            tab=next(tab for tab in self.logical_pages if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(source['logical_function_key'],source['logical_subtab']))
            self.assertFalse(any(node['componentData']['type'].startswith('SourceTableDisplay') for node in tab['componentDefinition']['componentsData']))

    def test_osc_controls_stay_distinct_and_reachable_for_every_source_mode(self):
        sources=[p for p in self.layout if p['kind']=='sources']
        for page in sources:
            for family in range(8):
                for mode in range(6):
                    with self.subTest(page=page['title'],family=family,mode=mode):
                        active=[s for s in page['slots']
                                if (s.get('family') is None or s['family']==family)
                                and (s.get('mode') is None or s['mode']==mode)]
                        ids=[self.params[s['index']]['id'] for s in active]
                        self.assertEqual(len(ids),len(set(ids)),ids)
                        for n,a in enumerate(active):
                            for b in active[n+1:]:
                                if a.get('source')==b.get('source') and a.get('region') is not None and b.get('region') is not None and a['region']!=b['region']:continue
                                overlaps=(a['x']<b['x']+b['w'] and b['x']<a['x']+a['w']
                                          and a['y']<b['y']+b['h'] and b['y']<a['y']+a['h'])
                                self.assertFalse(overlaps,(self.params[a['index']]['id'],self.params[b['index']]['id']))
                        for osc in page['source_ids']:
                            source_ids={self.params[s['index']]['id'] for s in active if s.get('source')==osc}
                            self.assertIn(f'oscillator{osc+1}Semitones',source_ids)
                            self.assertNotIn(f'source{osc}.waveform',source_ids)
                            self.assertEqual(f'source{osc}.classic.shape' in source_ids,family==0)
                            self.assertEqual(f'source{osc}.classic.waveOrWidth' in source_ids,family==0)
                            self.assertEqual(f'wavetable{osc}.position' in source_ids,family>=2)
                            self.assertNotIn(f'wavetable{osc}.interpolate',source_ids)
                            self.assertEqual(f'wavetable{osc}.sharpness' in source_ids,osc<2 and family>=2)
                            self.assertNotIn('ti2WaveFmAmount',source_ids)
                            self.assertNotIn('source1.wavetable.fmMode',source_ids)
                            self.assertNotIn(f'source{osc}.grain.index',source_ids)
                            self.assertEqual(f'grain{osc}.spread' in source_ids,family in (5,7))
                            self.assertEqual(f'grain{osc}.detune' in source_ids,family in (5,7))
                            self.assertEqual(f'hyper{osc}.density' in source_ids,family==1)
                            self.assertEqual(f'wavePWM{osc}.width' in source_ids,family==3)
                            if osc in (1,2):
                                self.assertIn('detuneCents' if osc==1 else 'oscillator3DetuneCents',source_ids)

    def test_osc_native_visibility_and_bindings_match_the_layout(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        for page in (p for p in self.layout if p['kind']=='sources'):
            nodes=self._graphic_children(self._page_tab(page)['componentDefinition']['componentsData'])
            for slot in page['slots']:
                if slot['style']=='subWaveSwitch':continue
                bounds=' '.join(str(slot[k]) for k in ('x','y','w','h'))
                component=slot.get('component_index',slot['index'])
                handle={'key':'Data','value':f'Parameter {component}'}
                matching=[node for node in nodes if node['bounds']['bounds']==bounds and
                          handle in node.get('handle remapping',{}).get('map',[])]
                if component!=slot['index'] and slot['source']==2:
                    selector=byid['source2.algorithm']
                    def visible(node):
                        for gate in node['bounds'].get('additionalInvalidatingHandles',[]):
                            interval=re.fullmatch(rf'RangedEnabling/(\d+)/(\d+)/8/Parameter {selector}',gate)
                            if interval:
                                return int(interval[1])<=slot['family']<=int(interval[2])
                        return True
                    matching=[node for node in matching if visible(node)]
                self.assertEqual(len(matching),1,(page['title'],self.params[slot['index']]['id'],bounds))
                gates=matching[0]['bounds'].get('additionalInvalidatingHandles',[])
                if slot['style']=='source.tableSelector':
                    family=byid[f'source{slot["source"]}.algorithm']
                    self.assertIn(f'RangedEnabling/2/7/8/Parameter {family}',gates)
                if component==slot['index']:continue
                identity=self.params[component]['id']
                caption=byid[identity+'.caption'];readout=byid[identity+'.readout']
                definition=self.defs[matching[0]['componentData']['type']]
                labels={node['componentData']['name']:node['componentData']['data'] for node in definition['componentsData'] if node['componentData']['type']=='Label'}
                self.assertEqual({name:data['handleName'] for name,data in labels.items()},
                                 {'name':f'Parameter {caption}','value':f'Parameter {readout}'})
                self.assertTrue(all(data['type']=='Value' for data in labels.values()))
                active=sum(entry.get('component_index')==component for entry in page['slots'])
                self.assertEqual(any(gate==f'NonZero/Parameter {caption}' or gate.startswith('RangedEnabling/')
                                     for gate in gates),active<8)

    def test_classic_dual_control_and_centered_shape(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        for osc in range(3):
            page=next(p for p in self.layout if p['kind']=='sources' and osc in p['source_ids'])
            slots={self.params[s['index']]['id']:s for s in page['slots'] if s.get('source')==osc}
            dual=slots[f'source{osc}.classic.waveOrWidth']
            self.assertEqual(dual['caption'],'WAVE TYPE')
            self.assertEqual(dual['style'],'classicDual')
            self.assertIn(byid[f'classic{osc}.id'],dual['targets'])
            self.assertIn(byid[f'classic{osc}.blend'],dual['targets'])
            if osc<2:self.assertEqual(slots[f'classic{osc}.keyFollow']['caption'],'KEY FOLLOW')
            shape=slots[f'source{osc}.classic.shape']
            self.assertIn(byid[f'classic{osc}.shape'],shape['targets'])
            menu=self.params[byid[f'classic{osc}.id']]['menuChoices']
            self.assertEqual((len(menu),menu[:2],menu[-1]),(64,['1 Sine','2 Triangle'],'64 Spectral'))
            self.assertNotIn(f'classic{osc}.id',slots)
            caption=self.params[byid[self.params[dual['component_index']]['id']+'.caption']]
            self.assertIn('WAVE TYPE',caption['choices'])
            self.assertIn('PULSE WIDTH',caption['choices'])
            self.assertEqual(self.params[shape['index']]['unit'],'%')
            caption=self.params[byid[self.params[shape['component_index']]['id']+'.caption']]
            self.assertIn('',caption['choices'][1:])

    def test_tuning_sits_beside_the_waveform_and_osc3_width_remains_shared(self):
        sources=[p for p in self.layout if p['kind']=='sources']
        byid={p['id']:i for i,p in enumerate(self.params)}
        for osc in range(3):
            source=next(p for p in sources if osc in p['source_ids'])
            tuning=[(f'oscillator{osc+1}Semitones','SEMITONE')]
            if osc:tuning.append(('detuneCents' if osc==1 else 'oscillator3DetuneCents','DETUNE'))
            for family in range(8):
                for key,caption in tuning:
                    slots=[slot for slot in source['slots'] if self.params[slot['index']]['id']==key and slot.get('family') in (None,family)]
                    self.assertEqual(len(slots),1)
                    slot=slots[0]
                    self.assertIsNone(slot.get('mode'))
                    self.assertIn(slot['y'],(142,260,319,378,496))
                    self.assertGreaterEqual(slot['x'],840)
                    self.assertEqual((slot['w'],slot['h']),(128,110))
                    expected='FINE TUNE' if key=='detuneCents' and family in (3,5,7) else caption
                    self.assertEqual(slot['caption'],expected)
                    self.assertIn(slot['index'],source['qlink_targets'])
        osc3=next(p for p in sources if 2 in p['source_ids'])
        dual=next(s for s in osc3['slots'] if self.params[s['index']]['id']=='source2.classic.waveOrWidth')
        self.assertIn(byid['pulseWidth'],dual['targets'])
        self.assertFalse(any(p['id']=='pulseWidth3' for p in self.params))

    def test_ui_tuning_titles_preserve_parameter_metadata(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'));import mpc_skin_theme as theme
        expected={'detuneCents':'OSC 2 DETUNE','oscillator3DetuneCents':'OSC 3 DETUNE',
                  **{f'oscillator{osc}Semitones':'SEMITONE' for osc in (1,2,3)}}
        for parameter in self.params:
            if parameter['id'] not in expected:continue
            before=copy.deepcopy(parameter)
            self.assertEqual(theme.title(parameter),expected[parameter['id']])
            self.assertEqual(parameter,before,'UI wording must not rewrite host parameter metadata')

    def test_more_tuning_controls_use_detune_and_semitone_titles(self):
        expected={'detuneCents':'OSC 2 DETUNE','oscillator3DetuneCents':'OSC 3 DETUNE',
                  'oscillator2Semitones':'SEMITONE'}
        seen=set()
        for page in (p for p in self.layout if p.get('is_more')):
            tab=self._page_tab(page)
            children=self._graphic_children(tab['componentDefinition']['componentsData'])
            for slot in page['slots']:
                identity=self.params[slot['index']]['id']
                if identity not in expected:continue
                seen.add(identity);bounds=' '.join(str(slot[k]) for k in ('x','y','w','h'))
                control=next(n for n in children if n['bounds']['bounds']==bounds and
                             {'key':'Data','value':f'Parameter {slot["index"]}'} in n.get('handle remapping',{}).get('map',[]))
                labels=[n['componentData']['data']['text'] for n in self.defs[control['componentData']['type']]['componentsData']
                        if n['componentData']['type']=='Label' and n['componentData']['name']=='name']
                self.assertEqual(labels,[expected[identity]])
        self.assertEqual(seen,set(expected))

    def test_enabled_controls_pack_without_overlap_for_all_algorithms(self):
        row_styles={'sourceRow','classicDual','classicShape'}
        self.assertFalse(any(key.startswith('InactiveSource') for key in self.defs))
        byid={param['id']:index for index,param in enumerate(self.params)}
        for page in (page for page in self.layout if page['kind']=='sources' and not page['mixer']):
            osc=page['source_ids'][0]
            tab=self._page_tab(page)
            self.assertFalse(any(node['componentData']['type'].startswith('InactiveSource') for node in tab['componentDefinition']['componentsData']))
            for family in range(8):
                controls=[slot for slot in page['slots'] if slot['style'] in row_styles and slot.get('family') in (None,family)]
                count=len(controls)
                self.assertGreaterEqual(count,3);self.assertLessEqual(count,9)
                column_count=max(2 if osc==1 else 1,(count+3)//4)
                columns={1:[1112],2:[976,1112],3:[840,976,1112]}[column_count]
                positions=[(x,y) for x in columns for y in (142,260,378,496)]
                expected=set(positions[:count])
                self.assertEqual({(slot['x'],slot['y']) for slot in controls},expected)
                self.assertEqual(count,len(expected))
                for slot in controls:
                    self.assertEqual((slot['w'],slot['h']),(128,110))
                    definition=self._control_definition(page,slot)
                    self.assertFalse(definition['ignoreMousePresses'])
                    dials=[node for node in definition['componentsData'] if node['componentData']['type']=='Knob']
                    if self.params[slot['index']]['kind']=='bool':continue
                    self.assertEqual(len(dials),1)
                    self.assertEqual(dials[0]['bounds']['bounds'],'32 22 64 64')
                self.assertFalse(any(slot.get('mode') is not None for slot in controls))
                active_ids={self.params[slot['index']]['id'] for slot in controls}
                gate=f'IndexedEnabling/{family}/8/Parameter {byid[f"source{osc}.algorithm"]}'
                for node in tab['componentDefinition']['componentsData']:
                    if gate not in node['bounds'].get('additionalInvalidatingHandles',[]):continue
                    if node['componentData']['type'] not in self.defs:continue
                    if not any(pair['key']=='Data' and pair['value'].startswith('Parameter ') for pair in node.get('handle remapping',{}).get('map',[])):continue
                    # Native controls for another source algorithm cannot leak into this layout.
                    if node['componentData']['type'].startswith('p') and node['bounds']['bounds'].split()[2:] == ['128','110']:
                        index=int(next(pair['value'] for pair in node['handle remapping']['map'] if pair['key']=='Data').split()[-1])
                        self.assertIn(self.params[index]['id'],active_ids)

    def test_all_source_modes_keep_full_height_runtime_waveforms_clear_of_controls(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'));import mpc_graphics as graphics
        byid={p['id']:i for i,p in enumerate(self.params)}
        row_styles={'sourceRow','classicDual','classicShape'}
        expected_aliases=[[0,0,0,1,0,1,0,1],[1]*8,[0,1,0,1,1,1,1,1]]
        self.assertFalse(any(key.startswith('SourceTableDisplay') for key in self.defs))
        for page in (p for p in self.layout if p['kind']=='sources' and p['source_ids']):
            osc=page['source_ids'][0];alias=byid[f'source{osc}.ui.layout']
            self.assertTrue(self.params[alias]['readonly']);self.assertEqual((self.params[alias]['min'],self.params[alias]['max']),(0,2))
            tab=self._page_tab(page)
            nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
            self.assertFalse(any(n['componentData']['name'] in ('Shape drag','Wavetable scan drag') for n in nodes))
            backdrops=[n for n in nodes if n['componentData']['name']=='Source waveform backdrop']
            self.assertEqual(len(backdrops),len(set(expected_aliases[osc])))
            scopes=[n for n in nodes if n['componentData']['type']=='Envelope' and n['componentData']['data']['envelopeType']=='Pitch']
            self.assertEqual(len(scopes),len(backdrops)*len(mpc_native_curves.WAVEFORM_CELL_STARTS))
            for family,layout_alias in enumerate(expected_aliases[osc]):
                controls=[s for s in page['slots'] if s['style'] in row_styles and s.get('family') in (None,family)]
                self.assertEqual(max(1 if osc==1 else 0,(len(controls)+3)//4-1),layout_alias)
                width,step={0:(1064,11),1:(872,9),2:(776,8)}[layout_alias]
                gate=f'IndexedEnabling/{layout_alias}/3/Parameter {alias}'
                backdrop=next(n for n in backdrops if gate in n['bounds'].get('additionalInvalidatingHandles',[]))
                self.assertEqual(backdrop['bounds']['bounds'],f'40 142 {width} 464')
                self.assertEqual(backdrop['bounds']['acceptsHWFocus'],'No')
                self.assertEqual(backdrop['bounds']['showWhenDataModelInvalid'],'Show')
                self.assertEqual(backdrop['handle remapping']['map'],[{'key':'Data','value':'Parameter 0'}])
                self.assertFalse(any(h.endswith(f'/Parameter {byid[f"source{osc}.algorithm"]}') for h in backdrop['bounds'].get('additionalInvalidatingHandles',[])))
                self.assertTrue(all(slot['x']>40+width for slot in controls))
                definition=self.defs[backdrop['componentData']['type']]
                self.assertTrue(definition['ignoreMousePresses']);self.assertEqual(definition['actions'],[])
                self.assertEqual(definition['backgroundData']['unfocussed']['image'],'')
                self.assertEqual(definition['backgroundData']['unfocussed']['colour'],'ff111317')
                grids=definition['componentsData'];self.assertEqual(len(grids),3)
                self.assertEqual({n['bounds']['bounds'] for n in grids},{f'4 {y} {width-8} 1' for y in (12,220,428)})
                self.assertTrue(all(n['componentData']['type']=='Separator' and n['componentData']['data']['separatorType']==1 and n['bounds']['acceptsHWFocus']=='No' for n in grids))
                self.assertTrue(all(n['componentData']['data']=={'version':1,'colour':'ff2f3337','separatorType':1} for n in grids))
                active=[n for n in scopes if gate in n['bounds'].get('additionalInvalidatingHandles',[])]
                self.assertEqual(len(active),len(mpc_native_curves.WAVEFORM_CELL_STARTS))
                for point in mpc_native_curves.WAVEFORM_CELL_STARTS:
                    node=next(n for n in active if n['componentData']['name']==f'Source {osc+1} scope {point} native envelope')
                    self._assert_native_curve(node,self._curve_ids(graphics,'wave',osc,point,96))
                    self.assertEqual(node['_native_curve_cell']['bounds']['bounds'],f'{43+point*step} 154 {3*step+1} 416')
                    self.assertFalse(any(h.endswith(f'/Parameter {byid[f"source{osc}.algorithm"]}') for h in node['bounds'].get('additionalInvalidatingHandles',[])),
                                     'Shared geometry remains visible for every algorithm using the same layout')
                caption=next(n for n in nodes if n['componentData']['name']==('Waveform caption' if family<2 else 'Reference wave caption') and gate in n['bounds'].get('additionalInvalidatingHandles',[]))
                self.assertEqual(caption['bounds']['bounds'],f'52 582 {width-24} 24')
                minimum,maximum=(0,1) if family<2 else (2,7)
                self.assertIn(f'RangedEnabling/{minimum}/{maximum}/8/Parameter {byid[f"source{osc}.algorithm"]}',caption['bounds']['additionalInvalidatingHandles'])
                self.assertEqual(caption['componentData']['data']['text'],'WAVEFORM PREVIEW' if family<2 else 'REFERENCE WAVE')

    def test_selection_button_captions_cannot_intercept_touches(self):
        def rect(node):return tuple(map(float,node['bounds']['bounds'].split()))
        checked_images=set()
        for key,panel in self.defs.items():
            if not key.startswith('ChoicePanel'):continue
            children=choice_panel_children(panel,self.defs)
            buttons=[n for n in children if n['componentData']['type']=='Button']
            direct_labels=[n for n in children if n['componentData']['type']=='Label']
            for button in buttons:
                x,y,w,h=rect(button)
                for label in direct_labels:
                    xx,yy,ww,hh=rect(label)
                    self.assertFalse(x<xx+ww and xx<x+w and y<yy+hh and yy<y+h)
                caption=next(n for n in children if n['componentData']['name']==button['componentData']['name']+' caption')
                self.assertEqual(rect(caption),rect(button))
                self.assertLess(children.index(caption),children.index(button),
                                'The native Button must remain above its caption as the touch target')
                for field in ('onImage','offImage'):
                    image_name=button['componentData']['data'][field]
                    if image_name in checked_images:continue
                    checked_images.add(image_name)
                    with Image.open(PROJECT/'skins'/image_name) as image:
                        self.assertLess(image.convert('RGBA').getpixel((image.width//2,image.height//2))[3],255,
                                        'The frontmost Button must leave its native caption visible')
                self.assertEqual(caption['bounds']['acceptsHWFocus'],'No')
                wrapper=self.defs[caption['componentData']['type']]
                self.assertTrue(wrapper['ignoreMousePresses']);self.assertEqual(wrapper['actions'],[])
                for label in wrapper['componentsData']:
                    self.assertEqual(label['componentData']['type'],'Label')
                    self.assertEqual(label['bounds']['acceptsHWFocus'],'No')
                    self.assertEqual(label['bounds']['showWhenDataModelInvalid'],'Show')
                    self.assertTrue(label['componentData']['data']['handleName'].startswith('Fixed/'))
                if button['componentData']['name'].startswith('Option page '):
                    handle=button['handle remapping']['map'][0]['value'];parameter=self.params[int(handle.split()[-1])]
                    self.assertEqual(len(parameter['menuChoices']),button['componentData']['data']['numButtonsInGroup'])

    def test_osc_mix_has_three_source_overviews_above_all_mixer_controls(self):
        page=next(page for page in self.layout if page['kind']=='sources' and page['mixer'])
        self.assertEqual(page['source_ids'],[])
        ids={'oscillatorMix','oscillator12Level','oscillator3Level','subLevel','noiseLevel','ringModLevel'}
        mixer=[slot for slot in page['slots'] if self.params[slot['index']]['id'] in ids]
        self.assertEqual({self.params[slot['index']]['id'] for slot in mixer},ids)
        self.assertEqual(len(mixer),6)
        self.assertEqual({slot['style'] for slot in mixer},{'sourceRow'})
        self.assertEqual({slot['y'] for slot in mixer},{490})
        self.assertEqual({slot['x'] for slot in mixer},{28+176*column for column in (0,1,2,3,5,6)})
        for slot in mixer:
            self.assertEqual((slot['w'],slot['h']),(168,124))
            self.assertGreater(slot['y'],476)
            definition=self._control_definition(page,slot)
            dials=[node for node in definition['componentsData'] if node['componentData']['type']=='Knob']
            self.assertEqual(len(dials),1)
            self.assertEqual(dials[0]['bounds']['bounds'],'44 20 80 80')
        self.assertTrue({slot['index'] for slot in mixer}<=set(page['qlink_targets']))
        sub_wave=next(slot for slot in page['slots'] if self.params[slot['index']]['id']=='subWaveform')
        self.assertEqual(sub_wave['style'],'subWaveSwitch')
        self.assertEqual((sub_wave['x'],sub_wave['y'],sub_wave['w'],sub_wave['h']),(732,500,168,110))
        self.assertNotIn(sub_wave['index'],page['qlink_targets'])
        self.assertNotIn(f'ChoicePanel{sub_wave["index"]}',self.defs)
        self.assertEqual({self.params[slot['index']]['id'] for slot in page['slots']},ids|{'subWaveform','unison'})
        tab=self._page_tab(page)
        nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
        byid={param['id']:index for index,param in enumerate(self.params)}
        switch=next(node for node in nodes if node['bounds']['bounds']=='732 500 168 110' and {'key':'Data','value':f'Parameter {sub_wave["index"]}'} in node.get('handle remapping',{}).get('map',[]))
        buttons=self.defs[switch['componentData']['type']]['componentsData']
        self.assertEqual(len(buttons),2)
        self.assertTrue(all(node['componentData']['type']=='Button' for node in buttons))
        self.assertEqual([node['componentData']['data']['buttonId'] for node in buttons],[1,2])
        self.assertTrue(all(node['componentData']['data']['numButtonsInGroup']==3 for node in buttons))
        self.assertEqual([node['bounds']['bounds'] for node in buttons],['16 30 64 48','88 30 64 48'])
        self.assertEqual([node['componentData']['data']['onImage'] for node in buttons],['sub-square-on.png','sub-triangle-on.png'])
        common=next(other for other in self.layout if other['title']=='OSC COMMON')
        common_ids={self.params[slot['index']]['id'] for slot in common['slots']}
        self.assertIn('oscillatorSectionGain',common_ids);self.assertNotIn('oscillator12Level',common_ids)
        for osc in range(3):
            types=[node for node in nodes if node['componentData']['name']==f'Overview source {osc+1} type']
            self.assertEqual(len(types),1)
            node=types[0]
            self.assertEqual(node['componentData']['type'],'Label')
            self.assertEqual(node['componentData']['data']['type'],'Value')
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {byid[f"source{osc}.algorithm"]}'}])
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
            tables=[node for node in nodes if node['componentData']['name']==f'Overview source {osc+1} wavetable']
            self.assertEqual(len(tables),1)
            node=tables[0]
            table_gate=f'RangedEnabling/2/7/8/Parameter {byid[f"source{osc}.algorithm"]}'
            self.assertEqual(node['componentData']['type'],'Label')
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {byid[f"wavetable{osc}.id"]}'}])
            self.assertEqual(node['bounds']['additionalInvalidatingHandles'],[table_gate])
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
            captions=[node for node in nodes if node['componentData']['name']==f'Overview source {osc+1} wavetable caption']
            self.assertEqual(len(captions),1)
            caption=captions[0]
            self.assertEqual(caption['componentData']['data']['text'],'WAVETABLE')
            self.assertEqual(caption['bounds']['additionalInvalidatingHandles'],[table_gate])
            self.assertEqual(caption['bounds']['showWhenDataModelInvalid'],'Show')
            self.assertEqual(caption['bounds']['acceptsHWFocus'],'No')
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'));import mpc_graphics as graphics
        scopes=[node for node in nodes if node['componentData']['type']=='Envelope' and node['componentData']['data']['envelopeType']=='Pitch']
        self.assertEqual(len(scopes),3*len(mpc_native_curves.WAVEFORM_CELL_STARTS))
        for osc in range(3):
            for point in mpc_native_curves.WAVEFORM_CELL_STARTS:
                node=next(n for n in scopes if n['componentData']['name']==f'Overview source {osc+1} scope {point} native envelope')
                self._assert_native_curve(node,self._curve_ids(graphics,'wave',osc,point,96))
                self.assertEqual(node['_native_curve_cell']['bounds']['bounds'],f'{31+416*osc+4*point} 154 13 316')
        unison=next(i for i,param in enumerate(self.params) if param['id']=='unison')
        definition=self.defs[f'p{unison}-unisonHeader']
        self.assertTrue(any(node['componentData']['type']=='Knob' for node in definition['componentsData']))
        self.assertNotIn(f'ChoicePanel{unison}',self.defs)

    def test_osc_mix_sub_shape_switch_matches_source_algorithm_pairs(self):
        page=next(page for page in self.layout if page['kind']=='sources' and page['mixer'])
        tab=self._page_tab(page)
        switches=[node for node in self._graphic_children(tab['componentDefinition']['componentsData'])
                  if node['componentData']['name']=='Sub waveform']
        self.assertEqual(len(switches),1)
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        first=byid['source0.algorithm'];second=byid['source1.algorithm']
        for node in switches:
            self.assertEqual(node['bounds']['bounds'],'732 500 168 110')
            self.assertEqual(node['handle remapping']['map'],
                             [{'key':'Data','value':f'Parameter {byid["subWaveform"]}'}])
            self.assertEqual(node['bounds']['acceptsHWFocus'],'Children')
            self.assertEqual(node['bounds']['showWhenDataModelInvalid'],'Hide')
        for first_mode in range(8):
            for second_mode in range(8):
                values={first:first_mode,second:second_mode}
                active=[]
                for node in switches:
                    enabled=True
                    for gate in node['bounds']['additionalInvalidatingHandles']:
                        indexed=re.fullmatch(r'IndexedEnabling/(\d+)/8/Parameter (\d+)',gate)
                        ranged=re.fullmatch(r'RangedEnabling/(\d+)/(\d+)/8/Parameter (\d+)',gate)
                        self.assertTrue(indexed or ranged,gate)
                        if indexed:
                            minimum,index=map(int,indexed.groups());maximum=minimum
                        else:minimum,maximum,index=map(int,ranged.groups())
                        self.assertIn(index,values)
                        enabled &= minimum<=values[index]<=maximum
                    if enabled:active.append(node)
                with self.subTest(osc1=first_mode,osc2=second_mode):
                    self.assertEqual(len(active),int(first_mode==0))

    def _native_dropdowns(self,pages=None):
        """Discover selectors from native actions, independent of layout metadata."""
        byid={p['id']:i for i,p in enumerate(self.params)}
        result=[]
        def resolve(handle,inherited):return inherited if handle=='Data' else handle
        def visit(nodes,inherited,origin,gates,tab,stack,wheel=None):
            for node in nodes:
                cd=node['componentData'];key=cd['type']
                if key not in self.defs or key in stack:continue
                definition=self.defs[key]
                remap={v['key']:v['value'] for v in node.get('handle remapping',{}).get('map',[])}
                handle=resolve(remap.get('Data','Data'),inherited)
                x,y,w,h=map(int,node['bounds']['bounds'].split())
                absolute=(origin[0]+x,origin[1]+y,w,h)
                conditions=gates+node['bounds'].get('additionalInvalidatingHandles',[])
                children=definition['componentsData']
                original_key=self._selector_key(key)
                focus_owner=(node,definition) if original_key.startswith('WheelSelector') else wheel
                # Toggle buttons may expose a value and an edit overlay too;
                # they retain their switch artwork rather than becoming menus.
                is_selector=any(c['componentData']['type']=='Label' and c['componentData']['data'].get('type')=='Value' for c in children) and not any(c['componentData']['type']=='Button' for c in children)
                targets=set()
                display_handle=handle
                if is_selector:
                    for action in definition['actions']:
                        target=resolve(action['handleName'],handle)
                        if action['handler']=='Show Overlay' and action['additionalData']=='menu overlay':
                            targets.add(target)
                        elif action['handler']=='Toggle Switch' and target and target.startswith('Parameter '):
                            identity=self.params[int(target.split()[-1])]['id']
                            if identity.startswith('ui.choice.') and identity.endswith('.open'):
                                targets.add(f'Parameter {byid[identity[len("ui.choice."):-len(".open")]]}')
                            elif original_key=='BrowserCurrent' and identity=='ui.presets.open':
                                value=next(child for child in children if child['componentData']['name']=='value')
                                display_handle=next(pair['value'] for pair in value['handle remapping']['map']
                                                    if pair['key']=='Data')
                                targets.add(display_handle)
                if targets:
                    self.assertEqual(targets,{display_handle},(key,targets,display_handle))
                    self.assertIsNotNone(display_handle,key)
                    self.assertTrue(display_handle.startswith('Parameter '),key)
                    result.append(dict(component=original_key,parameter=int(display_handle.split()[-1]),bounds=absolute,conditions=set(conditions),node=node,definition=definition,tab=tab,wheel=focus_owner))
                visit(children,handle,absolute[:2],conditions,tab,stack|{key},focus_owner)
        for page in self.layout if pages is None else pages:
            tab=self._page_tab(page)
            visit(tab['componentDefinition']['componentsData'],None,(0,0),[],
                  (page['logical_function_key'],page['logical_subtab']),set())
        return result

    def test_every_native_dropdown_uses_shared_chrome_including_more_scenes(self):
        actual=self._native_dropdowns();self.assertTrue(actual)
        expected=[]
        for page in self.layout:
            for item in page.get('dropdowns',[]):
                expected.append(dict(item,tab=(page['logical_function_key'],page['logical_subtab'])))
        self.assertTrue(expected,'No dropdown style metadata was generated')
        def matches(native,record):
            return native['tab']==record['tab'] and native['component']==record['component'] and native['parameter']==record['parameter'] and native['bounds']==tuple(record[k] for k in ('x','y','w','h')) and set(record.get('conditions',[]))<=native['conditions']
        for native in actual:
            records=[r for r in expected if matches(native,r)]
            self.assertTrue(records,('Unstyled native dropdown',native['component'],native['bounds'],native['tab']))
            self.assertFalse(native['definition']['ignoreMousePresses'],native['component'])
            if native['wheel'] is None:
                self.assertEqual(native['component'],'BrowserCurrent')
                self.assertEqual(native['node']['bounds']['acceptsHWFocus'],'Yes')
            else:
                self.assertEqual(native['node']['bounds']['acceptsHWFocus'],'No')
                wrapper,definition=native['wheel']
                cursor=next(i for i,p in enumerate(self.params) if p['id']=='ui.choice.'+self.params[native['parameter']]['id']+'.cursor')
                self.assertEqual(wrapper['bounds']['acceptsHWFocus'],'Yes')
                self.assertEqual(wrapper['handle remapping']['map'],[{'key':'Data','value':f'Parameter {cursor}'}])
            for state in ('focussed','unfocussed'):
                self.assertIn(native['definition']['backgroundData'][state]['image'],{r['image'] for r in records})
        for record in expected:
            self.assertTrue(any(matches(n,record) for n in actual),('Styled dropdown lost its native binding',record))
        # ENV uses continuous envelope controls. All other sections have selectors.
        self.assertEqual({n['tab'][0] for n in actual},{0,1,2,3,4,5,7})
        for page in (p for p in self.layout if p.get('is_more')):
            choice_ids={s['index'] for s in page['slots'] if self.params[s['index']]['kind']=='choice' or self.params[s['index']].get('menuChoices')}
            if choice_ids:self.assertTrue(page['dropdowns'],page['title'])

    def test_dropdown_native_fills_fit_their_original_controls_and_caption_space(self):
        body=self.defs['NativeDropdownBody'];self.assertTrue(body['ignoreMousePresses']);self.assertEqual(body['actions'],[])
        self.assertEqual(body['componentsData'],[])
        checked=set()
        for page in self.layout:
            for item in page.get('dropdowns',[]):
                token=(item['component'],item['w'],item['h'],tuple(item['body']))
                if token in checked:continue
                checked.add(token);self.assertEqual(item['image'],'')
                x,y,w,h=item['body']
                self.assertGreaterEqual(x,0);self.assertGreaterEqual(y,0);self.assertGreater(w,0);self.assertGreater(h,0)
                self.assertLessEqual(x+w,item['w']);self.assertLessEqual(y+h,item['h'])
                if item['component'].startswith(('SourceMode','SourceTableSelector')):
                    with Image.open(PROJECT/'skins'/page['background']) as panel:
                        rgb=panel.convert('RGB').getpixel((item['x']+1,item['y']+1))
                    self.assertEqual(item['background_colour'],'ff'+bytes(rgb).hex())
                    captions=[label['bounds'] for label in item['labels']
                              if label['name'] in ('osc','type','caption')]
                    self.assertEqual(x,max(left+width for left,_,width,_ in captions))
                definition=self.defs[item['component']]
                fills=[n for n in definition['componentsData'] if n['componentData']['name']=='dropdown body']
                if (x,y,w,h)==(0,0,item['w'],item['h']):
                    self.assertEqual(fills,[])
                    self.assertEqual(item['background_colour'],item['body_colour'])
                else:
                    fill,=fills
                    self.assertEqual(fill['componentData']['type'],'NativeDropdownBody')
                    self.assertEqual(fill['bounds']['bounds'],' '.join(map(str,item['body'])))
                    self.assertEqual(fill['bounds']['acceptsHWFocus'],'No')
                for state in ('focussed','unfocussed'):
                    self.assertEqual(definition['backgroundData'][state]['image'],'')
                    self.assertEqual(definition['backgroundData'][state]['colour'],item['background_colour'])
                    self.assertEqual(body['backgroundData'][state]['colour'],item['body_colour'])
                for label in item['labels']:
                    bx,by,bw,bh=label['bounds']
                    self.assertGreater(bw,0);self.assertGreater(bh,0)
                    self.assertLessEqual(bx+bw,item['w']);self.assertLessEqual(by+bh,item['h'])
        self.assertTrue(checked)

    def test_rotaries_and_faders_are_host_drawn_with_real_data_handles(self):
        knobs=[];sliders=[]
        for node in self._components():
            cd=node['componentData'];data=cd['data']
            if cd['type']=='Knob':
                knobs.append(node)
                self.assertEqual(data['version'],5);self.assertEqual(data['knobType'],'GenericNoLabel')
                self.assertIn(data['polarity'],('UniPolar','BiPolar'))
                self.assertIn(data['dragOrientation'],('Vertical','Horizontal','AbsoluteRotaryKnob'))
                self.assertTrue(data['handleName'])
                self.assertNotIn('filmStrip',data)
            elif cd['type']=='Slider':
                sliders.append(node)
                self.assertEqual(data['version'],2);self.assertEqual(data['sliderType'],'ColourBar')
                self.assertIn(data['direction'],('Horizontal','Vertical'))
                self.assertTrue(data['handleName']);self.assertIs(data['isBipolar'],False)
        self.assertTrue(knobs);self.assertTrue(sliders)
        self.assertEqual({n['componentData']['data']['polarity'] for n in knobs},{'UniPolar','BiPolar'})
        self.assertEqual({n['componentData']['data']['direction'] for n in sliders},{'Horizontal','Vertical'})

    def test_arp_native_bars_preserve_readouts_ranges_and_step_state_bindings(self):
        arp=next(t for t in self.logical_pages if t['tabName'].startswith('ARP'))
        nodes=self._graphic_children(arp['componentDefinition']['componentsData'])
        settings=[n for n in nodes if n['componentData']['name']=='Arp setting']
        numeric=0
        for setting in settings:
            index=int(setting['handle remapping']['map'][0]['value'].split()[-1]);parameter=self.params[index]
            if parameter['kind'] in ('choice','bool') or parameter.get('menuChoices'):continue
            numeric+=1;children=self.defs[setting['componentData']['type']]['componentsData']
            bar=next(n for n in children if n['componentData']['type']=='Slider')
            value=next(n for n in children if n['componentData']['name']=='value')
            if NATIVE_TABS:
                _,_,w,h=map(int,bar['bounds']['bounds'].split())
                self.assertEqual((w,h),(128,40))
            else:self.assertEqual(bar['bounds']['bounds'],'6 46 100 24')
            self.assertEqual(bar['componentData']['data']['direction'],'Horizontal')
            self.assertEqual(bar['componentData']['data']['handleName'],'Data')
            self.assertEqual(value['componentData']['data']['type'],'Value')
            vx,vy,vw,vh=map(float,value['bounds']['bounds'].split());bx,by,bw,bh=map(float,bar['bounds']['bounds'].split())
            self.assertLessEqual(vy+vh,by,'The native bar must not obscure the value readout')
        self.assertGreater(numeric,0)
        self._assert_arp_step_editors()

    def test_wavetable_resource_inventory_remains_complete_without_raster_previews(self):
        self.assertFalse(any(name.startswith(('table-source-','table-perspective')) for name in self._image_references()))
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'));import mpc_native_table_surface
        tables=mpc_native_table_surface.read_tables(PROJECT/'Content/ti-wavetables.vwt')
        if not tables:self.skipTest('Personal wavetable resource not present')
        self.assertEqual(len(tables),100);self.assertGreater(max(map(len,tables)),5)
        self.assertTrue(all(len(wave)==2048 for table in tables for wave in table))

    def test_native_curve_groups_share_endpoint_handles_and_pixel_columns(self):
        from collections import defaultdict
        count=0
        for tab in self.logical_pages:
            groups=defaultdict(list)
            for node in self._native_leaves(tab['componentDefinition']['componentsData']):
                data=node['componentData']['data']
                if node['componentData']['type']!='Envelope' or data['envelopeType']!='Pitch':continue
                self._assert_native_curve(node);count+=1
                match=re.fullmatch(r'(.+) (\d+) native envelope',node['componentData']['name']);self.assertIsNotNone(match)
                context=tuple(sorted(node['bounds']['additionalInvalidatingHandles']))
                groups[match[1],context].append((int(match[2]),node))
            for (name,context),cells in groups.items():
                points=288 if name.startswith('Filter ') else 96
                waveform='scope' in name or name.startswith('Osc ')
                starts=mpc_native_curves.WAVEFORM_CELL_STARTS if waveform else range(0,points,3)
                cells.sort(key=lambda item:item[0]);self.assertEqual([p for p,n in cells],list(starts))
                for (ap,a),(bp,b) in zip(cells,cells[1:]):
                    ar=tuple(map(float,a['_native_curve_cell']['bounds']['bounds'].split()))
                    br=tuple(map(float,b['_native_curve_cell']['bounds']['bounds'].split()))
                    step=(ar[2]-1)/3
                    self.assertEqual(br[0]-ar[0],(bp-ap)*step)
                    self.assertGreaterEqual(ar[0]+ar[2]-br[0],step+1 if waveform else 1)
                    self.assertEqual(ar[1:],br[1:])
                    fields=mpc_native_curves.LEVEL_KEYS[:4]
                    for point in range(bp,ap+4):
                        self.assertEqual(a['componentData']['data'][fields[point-ap]],
                                         b['componentData']['data'][fields[point-bp]])
        self.assertGreater(count,0)
        forbidden=('wave-line','wave-wide','wave-source','wave-overview','filter-line','filter-detail','filter-red','filter-grey','lfo-line','table-line','table-source','table-selected','table-perspective','source-scan-touch')
        self.assertFalse({name for name in self._image_references() if name.startswith(forbidden)})

    def test_native_tab_signal_views_use_native_geometry_and_bound_editable_envelopes(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        stages=('attack','decay','sustain','release')
        envelope_pages=[page for page in self.layout if page['kind']=='envelopepanels']
        expected=(('AMP / FILTER ENVELOPES',('amplitude','filterEnvelope')),
                  ('MOD 1 / MOD 2 ENVELOPES',('modEnvelope0','modEnvelope1'))) if NATIVE_TABS else (
                  ('FOUR ENVELOPES',('amplitude','filterEnvelope','modEnvelope0','modEnvelope1')),)
        self.assertEqual([page['title'] for page in envelope_pages],[title for title,_ in expected])
        self.assertFalse(self.defs['SharedADSREnvelope_0_Fade']['ignoreMousePresses'])
        self.assertTrue(self.defs['SharedADSREnvelope_1_Fade']['ignoreMousePresses'])
        slopes={'amplitude':'ti2Amplitude3','filterEnvelope':'filterEnvelopeSlope',
                'modEnvelope0':'modEnvelope0.slope','modEnvelope1':'modEnvelope1.slope'}
        for page,(_,prefixes) in zip(envelope_pages,expected):
            tab=self._page_tab(page)
            widgets=[n for n in self._native_leaves(tab['componentDefinition']['componentsData'])
                     if n['componentData']['type']=='Envelope'
                     and n['componentData']['data']['envelopeType']=='ADSFR']
            self.assertEqual(len(widgets),len(prefixes))
            for row,(node,prefix) in enumerate(zip(widgets,prefixes)):
                data=node['componentData']['data']
                self.assertEqual(data['lineWidth'],5)
                self.assertEqual(data['fadeHandle'],f'Parameter {byid[slopes[prefix]]}')
                for stage in stages:
                    self.assertEqual(data[f'{stage}Handle'],f'Parameter {byid[f"{prefix}.{stage}"]}')
                bounds=tuple(map(int,node['bounds']['bounds'].split()))
                if NATIVE_TABS:
                    self.assertEqual(bounds,(38,128+260*row,1204,112))
                else:
                    self.assertEqual(bounds,(38+628*(row%2),200+210*(row//2),576,56))
            if NATIVE_TABS:
                links=self._native_screen_qlinks(tab)
                amp_filter=prefixes[0]=='amplitude'
                slope,fm=(byid[key] for key in ('filterEnvelopeSlope','tiModulation.filterFmDepth'))
                mod1,mod2=(byid[key] for key in ('modEnvelope0.slope','modEnvelope1.slope'))
                releases=[byid[f'{prefix}.release'] for prefix in prefixes]
                auxiliaries=([releases[1],fm,-1,-1,releases[0],byid['amplitudeVelocityAmount'],-1,-1]
                             if amp_filter else [releases[1],-1,-1,-1,releases[0],-1,-1,-1])
                stages_and_slopes=[byid[key] for prefix in reversed(prefixes)
                                   for key in (*[f'{prefix}.{stage}' for stage in stages[:3]],slopes[prefix])]
                self.assertEqual([links[f'Q-Link {n}'] for n in range(1,17)],auxiliaries+stages_and_slopes)
                for row,prefix in enumerate(prefixes):
                    controls=sorted((slot for slot in page['slots'] if slot['y']==242+260*row),
                                    key=lambda slot:slot['x'])
                    identities=[self.params[slot['index']]['id'] for slot in controls]
                    expected=[f'{prefix}.{stage}' for stage in stages]
                    expected.insert(3,slopes[prefix])
                    if amp_filter:
                        expected.append('tiModulation.filterFmDepth' if row else 'amplitudeVelocityAmount')
                    self.assertEqual(identities,expected)
                    slope_slot=controls[3]
                    parameter=self.params[slope_slot['index']]
                    self.assertEqual((parameter['min'],parameter['default'],parameter['max']),(0,64,127))
                    labels=parameter['menuChoices']
                    self.assertEqual((labels[0],labels[64],labels[-1]),('Fall 64','Hold','Rise 63'))
                    self.assertEqual(slope_slot['caption'],'SLOPE')
                    definition=self._control_definition(page,slope_slot)
                    dial,=[node['componentData']['data'] for node in definition['componentsData']
                           if node['componentData']['type']=='Knob']
                    self.assertEqual(dial['polarity'],'BiPolar')
                    actions={action['additionalData'] for action in definition['actions']}
                    self.assertIn('knob bipolar',actions)
                    self.assertNotIn('menu overlay',actions)
                    for slot in controls:
                        children={node['componentData']['name']:node
                                  for node in self._control_definition(page,slot)['componentsData']}
                        _,_,width,height=map(int,children['dial']['bounds']['bounds'].split())
                        self.assertEqual((width,height),(56,56))
                        for label,expected_size in (('name',20),('value',18)):
                            font=children[label]['componentData']['data']['textStyle']['font']
                            self.assertEqual(font['height'],expected_size)
                bounds=['38 242 800 102','38 502 800 102','838 242 400 102','838 502 400 102'] if amp_filter else [
                    '38 242 960 102','38 502 960 102','998 242 240 102','998 502 240 102']
                self.assertEqual(tab['qlinkBoundsData'],bounds)
                if amp_filter:
                    for index,caption,x in ((slope,'SLOPE',638),(fm,'ENV > FM',1038)):
                        slot,=[slot for slot in page['slots'] if slot['index']==index]
                        self.assertEqual((slot['caption'],slot['x'],slot['y']),(caption,x,502))
                        self.assertFalse(self.params[index].get('readonly',False))
                        control=self._control_definition(page,slot)
                        dial,=[node['componentData']['data'] for node in control['componentsData']
                               if node['componentData']['type']=='Knob']
                        self.assertEqual(dial['polarity'],'BiPolar')
                        self.assertTrue(any(action['additionalData']=='knob bipolar' for action in control['actions']))
                        self.assertFalse(any(action['additionalData']=='menu overlay' for action in control['actions']))
                    labels=self.params[slope]['menuChoices']
                    self.assertEqual((labels[0],labels[64],labels[-1]),('Fall 64','Hold','Rise 63'))
                else:
                    for row,index in enumerate((mod1,mod2)):
                        slot,=[slot for slot in page['slots'] if slot['index']==index]
                        self.assertEqual((slot['caption'],slot['x'],slot['y']),('SLOPE',758,242+260*row))
                        parameter=self.params[index]
                        self.assertEqual((parameter['min'],parameter['default'],parameter['max']),(0,64,127))
                        self.assertNotIn(f'ChoicePanel{index}',self.defs)
                        definition=self._control_definition(page,slot)
                        dial,=[node['componentData']['data'] for node in definition['componentsData']
                               if node['componentData']['type']=='Knob']
                        self.assertEqual(dial['polarity'],'BiPolar')
                        self.assertTrue(any(action['additionalData']=='knob bipolar' for action in definition['actions']))
        lfo_page=next(page for page in self.layout if page['kind']=='lfopanels')
        lfo=self._page_tab(lfo_page)
        curves=[n for n in self._native_leaves(lfo['componentDefinition']['componentsData']) if n['componentData']['type']=='Envelope' and n['componentData']['data']['envelopeType']=='Pitch']
        self.assertEqual(len(curves),2*32)
        self.assertTrue(all(tuple(map(float,n['_native_curve_cell']['bounds']['bounds'].split()))[2:]==(19,192) for n in curves))
        nodes=self._graphic_children(lfo['componentDefinition']['componentsData'])
        links=self._native_screen_qlinks(lfo) if NATIVE_TABS else {}
        selectors={record['parameter']:record for record in self._native_dropdowns([lfo_page])}
        for channel in range(2):
            waveform=byid[f'ui.lfo{channel}.waveform']
            labels={node['componentData']['name']:node['componentData']['data']
                    for node in selectors[waveform]['definition']['componentsData']
                    if node['componentData']['type']=='Label'}
            for label in ('name','value'):
                self.assertGreaterEqual(labels[label]['textStyle']['font']['height'],28)
            if NATIVE_TABS:
                self.assertEqual(links[f'Q-Link {13+channel}'],waveform)
            for field,unit,qlink in (('rateHz','Hz',9),('tempoSync',None,5),('beatsPerCycle','beats',1)):
                identity=f'lfo{channel}.{field}'
                index=byid[identity]
                control,=[node for node in nodes if node['handle remapping']['map']==
                          [{'key':'Data','value':f'Parameter {index}'}]]
                _,y,width,height=map(int,control['bounds']['bounds'].split())
                definition=self.defs[control['componentData']['type']]
                children={node['componentData']['name']:node for node in definition['componentsData']}
                if NATIVE_TABS:
                    self.assertEqual(links[f'Q-Link {qlink+channel}'],index)
                name=children['name']['componentData']['data']['textStyle']
                self.assertGreaterEqual(name['font']['height'],24)
                self.assertEqual(name['justification'],'horizontallyCentred verticallyCentred')
                self.assertGreater(y,336)
                self.assertLessEqual(y+height,584)
                if field=='tempoSync':
                    sx,_,sw,sh=map(int,children['toggle']['bounds']['bounds'].split())
                    self.assertEqual(2*sx+sw,width)
                    self.assertGreaterEqual(sw,140)
                    self.assertGreaterEqual(sh,56)
                    continue
                dial,readout=children['dial'],children['value']
                dx,dy,dw,dh=map(int,dial['bounds']['bounds'].split())
                vx,vy,vw,vh=map(int,readout['bounds']['bounds'].split())
                self.assertEqual((2*dx+dw,2*vx+vw),(width,width))
                self.assertEqual(dw,dh)
                self.assertGreaterEqual(dw,112)
                self.assertTrue(0<=vy-(dy+dh)<=4,identity)
                self.assertLessEqual(vy+vh,height)
                data=readout['componentData']['data']
                self.assertGreaterEqual(data['textStyle']['font']['height'],24)
                self.assertEqual(data['textStyle']['justification'],'horizontallyCentred verticallyCentred')
                handle=f'Parameter {index}' if NATIVE_TABS else 'Data'
                self.assertEqual((data['type'],data['handleName']),('Value',f'WithSuffix[ {unit}]/{handle}'))

    def test_referenced_png_cache_stays_below_ten_megabytes(self):
        self.assertEqual(self.tui['componentDefinitions']['importFiles'],[],'Imported images must also enter the cache budget')
        refs=self._image_references();self.assertTrue(refs)
        decoded=0
        for name in sorted(refs):
            self.assertEqual(Path(name).suffix.lower(),'.png')
            image_path=(PROJECT/'skins'/name).resolve()
            self.assertTrue(image_path.is_relative_to((PROJECT/'skins').resolve()))
            with Image.open(image_path) as bitmap:decoded+=bitmap.width*bitmap.height*4
        self.assertLess(decoded,10_000_000,f'{len(refs)} unique referenced PNGs decode to {decoded:,} bytes')
        native_curves=0
        for tab in self.logical_pages:
            for node in self._native_leaves(tab['componentDefinition']['componentsData']):
                if node['componentData']['type']=='Envelope' and node['componentData']['data']['envelopeType']=='Pitch':native_curves+=1
        self.assertGreater(native_curves,0)
        print(f'Native skin: {len(refs)} referenced PNGs, {decoded:,} decoded bytes; '
              f'{native_curves} direct curve widgets. '
              f'Native wrapper estimate {native_curves*18320:,} bytes excludes child objects and actual host RAM.')

    def test_native_tab_main_and_detail_reuse_visual_definitions_with_independent_bindings(self):
        placements=[value for _,value in self.sdk_validation.walk(self.tui)
                    if isinstance(value,dict) and value.get('componentData',{}).get('type','').startswith('NativeCurveCell')]
        keys={node['componentData']['type'] for node in placements}
        self.assertGreater(len(placements),10*len(keys))
        shared_across_sizes=False
        for key in keys:
            widgets=[node for node in placements if node['componentData']['type']==key]
            proto=self.defs[key]['componentsData'][0]
            self.assertEqual(proto['bounds']['boundsType'],'Relative')
            self.assertEqual(proto['bounds']['relativeBounds'],mpc_native_curves.CELL_RELATIVE_BOUNDS)
            self.assertEqual([proto['componentData']['data'][k] for k in mpc_native_curves.LEVEL_KEYS],
                             [*mpc_native_curves.LEVEL_HANDLES,mpc_native_curves.LEVEL_HANDLES[-1]])
            sizes={tuple(node['bounds']['bounds'].split()[2:]) for node in widgets}
            bindings={tuple(pair['value'] for pair in node['handle remapping']['map'] if pair['key'] in mpc_native_curves.LEVEL_HANDLES) for node in widgets}
            shared_across_sizes|=len(sizes)>1 and len(bindings)>1
            self.assertTrue(all(len([v for v in node['handle remapping']['map'] if v['key'] in mpc_native_curves.LEVEL_HANDLES])==4 for node in widgets))
        self.assertTrue(shared_across_sizes,'The same drawing definition must serve Main and detail sizes')
        adsrs=[value for _,value in self.sdk_validation.walk(self.tui)
               if isinstance(value,dict) and value.get('componentData',{}).get('type','').startswith('SharedADSREnvelope')]
        self.assertEqual(len(adsrs),6)
        self.assertEqual(len({node['componentData']['type'] for node in adsrs}),2)
        self.assertEqual(len({tuple(pair['value'] for pair in node['handle remapping']['map'][1:]) for node in adsrs}),4)
        for node in adsrs:
            for envelope in visual_instance_children(node,self.defs):
                self.assertEqual(envelope['componentData']['data']['scaleColour'],'00000000')

    def test_native_tab_ti2_envelopes_join_fade_to_release(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        placements=[value for _,value in self.sdk_validation.walk(self.tui)
                    if isinstance(value,dict) and value.get('componentData',{}).get('type','').startswith('SharedADSREnvelope')]
        slopes={byid[identity]:0 for identity in mpc_main_panel.ENVELOPE_SLOPES.values()}
        for placement in placements:
            children=visual_instance_children(placement,self.defs)
            self.assertEqual(len(children),1)
            bindings={row['key']:row['value'] for row in placement['handle remapping']['map']}
            fade=bindings['EnvelopeFade']
            index=int(fade.split()[-1])
            slopes[index]+=1
            envelope,=children
            self.assertEqual(envelope['bounds']['whenVisible'],'Always')
            self.assertFalse(envelope['bounds'].get('additionalInvalidatingHandles'))
            data=envelope['componentData']['data']
            self.assertEqual(data['envelopeType'],'ADSFR')
            self.assertEqual(data['sustainHandle'],bindings['EnvelopeSustain'])
            self.assertEqual(data['fadeHandle'],fade)
            self.assertEqual(data['releaseHandle'],bindings['EnvelopeRelease'])
            self.assertNotIn('holdHandle',data)
            self.assertFalse(any(key.startswith('pitchEnvelope') for key in data))
            self.assertEqual(data['attackShapeHandle'],mpc_native_curves.fixed(.5))
            self.assertTrue(data['forceHideShapeHandles'])
            self.assertEqual((data['curveType'],data['forceCurveShape']),('Quadratic',.5))
        self.assertEqual(list(slopes.values()),[2,2,1,1])

    def test_native_tab_envelope_preview_sustain_direction_and_depth(self):
        bounds=(0,0,360,1024)
        for sustain in (0,.3,.5,1):
            stages=(.2,.3,sustain,.4)
            curves=[mpc_main_panel.envelope_preview_points(bounds,stages,raw) for raw in range(128)]
            hold=curves[64]
            self.assertEqual(hold[2][1],hold[3][1])
            self.assertEqual(curves[0][3][1],hold[-1][1])
            self.assertEqual(curves[127][3][1],hold[1][1])
            self.assertEqual(len({tuple(x for x,_ in points) for points in curves}),1)
            ends=[points[3][1] for points in curves]
            self.assertTrue(all(before>=after for before,after in zip(ends,ends[1:])))
            plot_height=bounds[3]-6
            self.assertAlmostEqual(ends[63]-ends[64],sustain*plot_height/64,delta=1)
            self.assertAlmostEqual(ends[64]-ends[65],(1-sustain)*plot_height/63,delta=1)

    def test_overlay_duplicate_version_keys_survive_generation(self):
        text=(PROJECT/'skins/TUI.json').read_text()
        self.assertRegex(text,r'"version": 2,\s*"version": 1,\s*"actions"')

    def _require_native_tabs(self):
        if not NATIVE_TABS:
            self.skipTest('Generate the native skin and run with --native-tabs')
        self.assertGreater(len(self.tui['tabs']),1)

    def _native_screen_qlinks(self,tab):
        aliases={alias:index for index,alias in self.native_aliases.items()}
        row=next(row for row in self.native_qlinks['Screen Mode Q-Links']['map']
                 if (row['Tab'],row['SubTab'])==(tab['fnKeyIndex']+1,tab['fnKeySubIndex']+1))
        return {key:aliases.get(index,index) for key,index in row['Q-Links'].items()}

    def test_native_tab_sections_follow_the_editor_order(self):
        self._require_native_tabs()
        import mpc_navigation
        self.assertEqual(mpc_navigation.FUNCTION_KEYS,('MAIN','OSC','FILTER','MOD','FX','ARP'))
        self.assertEqual([mpc_navigation.function_section(section) for section in ('FILTER','ENV','LFO')],
                         ['FILTER','MOD','MOD'])
        self.assertEqual(mpc_navigation.NATIVE_FUNCTION_KEYS,
                         ('MAIN','OSC','FILTER','ENV','LFO','FX','EQ','ARP','MATRIX','SETTINGS'))
        expected=[('MAIN',0,0),*((name,1,subtab) for subtab,name in enumerate(NATIVE_OSC_PAGES)),
                  ('FILTER',2,0),
                  ('ENV',3,0),('MOD ENV',3,1),('LFO',4,0),
                  ('FX',5,0),('CHORUS / PHASER',5,1),('DISTORTION / COLORIZER',5,2),
                  ('ATOMIZER / FILTER BANK',5,3),('EQ',6,0),('ARP',7,0),('ARP17-32',7,1),
                  ('MATRIX',8,0),('SETTINGS',9,0),('SETTINGS 2',9,1)]
        self.assertEqual([(tab['tabName'],tab['fnKeyIndex'],tab['fnKeySubIndex'])
                          for tab in self.native_tui['tabs']],expected)
        rows=self.native_qlinks['Screen Mode Q-Links']['map']
        locations=[(function+1,subtab+1) for _,function,subtab in expected]
        self.assertEqual([(row['Tab'],row['SubTab']) for row in rows],locations)
        self.assertEqual(len(set(locations)),len(locations))
        for tab,row in zip(self.logical_pages,rows):
            with self.subTest(tab=tab['tabName']):
                self.assertEqual(set(row['Q-Links']),{f'Q-Link {slot}' for slot in range(1,17)})
                page=next(page for page in self.layout if not page.get('native_hidden') and not page.get('is_more')
                          and (page['function_key'],page['subtab'])==(tab['fnKeyIndex'],tab['fnKeySubIndex']))
                self.assertEqual(row['Bank Direction'],page['bank_direction'])

    def test_native_tab_header_master_and_patch_settings(self):
        self._require_native_tabs()
        byid={param['id']:index for index,param in enumerate(self.params)}
        self.assertEqual(byid['gain'],0)
        patch=self.params[0]
        self.assertEqual((patch['name'],patch['field']),('Patch','gain'))
        master_index=byid['project.masterVolume']
        master=self.params[master_index]
        self.assertEqual((master['min'],master['default'],master['max']), (0,92,127))
        self.assertEqual(master['maximumDb'],12)
        self.assertNotIn('field',master)
        definition=self.defs['NativeHeaderMaster']
        children={node['componentData']['name']:node for node in definition['componentsData']}
        self.assertEqual(set(children),{'focus','dial','name','value'})
        self.assertEqual(children['dial']['bounds']['bounds'],'0 0 64 64')
        self.assertEqual(children['dial']['componentData']['data']['handleName'],'Data')
        self.assertEqual(children['name']['componentData']['data']['text'],'Master')
        self.assertEqual(children['value']['componentData']['data']['handleName'],'WithSuffix[ dB]/Data')
        self.assertEqual([(action['onAction'],action['handler'],action['handleName'])
                          for action in definition['actions']],
                         [('Double Click','Show Overlay','Data'),('Enter Pressed','Show Overlay','Data')])
        for tab in self.logical_pages:
            with self.subTest(tab=tab['tabName']):
                artwork,*body=tab['componentDefinition']['componentsData']
                self.assertEqual(artwork['componentData']['name'],'Tab artwork')
                header,=[node for node in body if node['componentData']['type']=='NativeHeaderMaster']
                self.assertEqual(body.index(header),3 if tab['tabName']=='MAIN' else 0)
                self.assertEqual(header['bounds']['bounds'],'868 4 192 64')
                self.assertEqual(header['bounds']['acceptsHWFocus'],'Yes')
                self.assertEqual(header['handle remapping']['map'],
                                 [{'key':'Data','value':f'Parameter {master_index}'}])
                self.assertNotIn(master_index,self._native_screen_qlinks(tab).values())

        for kind,heading in (('settings','Patch Settings'),('settingsadvanced','Global Settings')):
            page=next(page for page in self.layout if page['kind']==kind)
            artwork=self._page_tab(page)['componentDefinition']['componentsData'][0]
            labels=self.defs[artwork['componentData']['type']]['componentsData']
            self.assertTrue(any(node['componentData']['data'].get('text')==heading for node in labels))
        page=next(page for page in self.layout if page['kind']=='settings')
        slots={slot['index']:slot for slot in page['slots']}
        self.assertNotIn(master_index,slots)
        self.assertEqual(slots[byid['pan']]['x'],slots[byid['gain']]['x']+slots[byid['gain']]['w']+4)
        self.assertEqual(slots[byid['pan']]['y'],slots[byid['gain']]['y'])
        for key,caption in [('gain','PATCH GAIN'),('pan','Pan')]:
            children=self._control_definition(page,slots[byid[key]])['componentsData']
            name,=[node for node in children if node['componentData']['name']=='name']
            self.assertEqual(name['componentData']['data']['text'],caption)
            self.assertGreaterEqual(name['componentData']['data']['textStyle']['font']['height'],20)
            dial,=[node for node in children if node['componentData']['type']=='Knob']
            self.assertEqual(dial['componentData']['data']['polarity'],'BiPolar' if key=='pan' else 'UniPolar')

    def test_native_tab_settings_complexity_and_capacity_are_readonly(self):
        self._require_native_tabs()
        page=next(page for page in self.layout if page['kind']=='settingsadvanced')
        native_tab=next(tab for tab in self.native_tui['tabs']
                        if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
        nodes=native_tab['componentDefinition']['componentsData']
        by_name={node['componentData']['name']:node for node in nodes}
        names={'visual.patchComplexity':'Patch complexity level',
               'visual.patchCapacity':'Patch reference capacity',
               'visual.patchNoteLimit':'Patch note limit',
               'visual.settings.voiceLimit':'Settings voice limit',
               'visual.settings.activeVoices':'Settings active voices',
               'visual.settings.noteAllocation':'Voice allocation status',
               'visual.settings.missedCallbacks':'Audio engine status',
               'visual.patchFx':'Patch global effects'}
        targets=set(self._native_screen_qlinks(native_tab).values())
        for identity,name in names.items():
            index=next(i for i,p in enumerate(self.params) if p['id']==identity)
            parameter=self.params[index]
            self.assertTrue(parameter['readonly'])
            self.assertNotIn(index,targets)
            node=by_name[name]
            self.assertEqual(node['componentData']['data']['type'],'Value')
            self.assertEqual(node['componentData']['data']['handleName'],'Data')
            self.assertGreaterEqual(node['componentData']['data']['textStyle']['font']['height'],32)
            self.assertEqual(node['handle remapping']['map'],[
                {'key':'Data','value':f'Parameter {self.native_aliases.get(index,index)}'}])
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
        meter=by_name['Patch complexity meter']
        self.assertEqual(meter['componentData']['type'],'Slider')
        self.assertEqual(meter['componentData']['data']['sliderType'],'ColourBar')
        index=next(i for i,p in enumerate(self.params) if p['id']=='visual.patchCapacity')
        self.assertEqual(meter['componentData']['data']['handleName'],f'Invert/Parameter {self.native_aliases.get(index,index)}')
        self.assertEqual(meter['componentData']['data']['valueColour'],'ffff304a')
        self.assertIn('Read-only patch complexity',by_name)

    def test_native_tab_missed_callback_counter_has_no_reset_control(self):
        self._require_native_tabs()
        page=next(page for page in self.layout if page['kind']=='settingsadvanced')
        tab=self._page_tab(page)
        names={node['componentData']['name']:node for node in tab['componentDefinition']['componentsData']}
        index=next(i for i,p in enumerate(self.params) if p['id']=='visual.settings.missedCallbacks')
        self.assertEqual(index,5729,'The counter must append without moving existing parameter IDs')
        self.assertEqual(self.params[index]['default'],0)
        self.assertTrue(self.params[index]['readonly'])
        self.assertEqual(names['Audio engine status']['componentData']['data']['type'],'Value')
        self.assertFalse(any('reset' in name.lower() and 'callback' in name.lower() for name in names))

    def test_native_tab_header_logos_are_shared_inert_artwork(self):
        self._require_native_tabs()
        filename='header-branding.png'
        with Image.open(PROJECT/'skins'/filename) as asset:
            size=asset.size
            alpha=asset.getchannel('A')
        # The empty center leaves room for page titles and header controls.
        # Each end of the strip must contain artwork.
        freqheads_width=188
        self.assertIsNotNone(alpha.crop((0,0,196,size[1])).getbbox())
        self.assertIsNone(alpha.crop((196,0,size[0]-freqheads_width,size[1])).getbbox())
        bounds=alpha.crop((size[0]-freqheads_width,0,*size)).getbbox()
        self.assertIsNotNone(bounds)
        self.assertGreaterEqual(bounds[2]-bounds[0],freqheads_width-2)
        scenes=[(tab['tabName'],tab['componentDefinition']) for tab in self.logical_pages]
        scenes.extend((name,scene) for name,scene in self.defs.items() if name.startswith('NativeMoreScene'))
        for name,scene in scenes:
            with self.subTest(page=name):
                artwork,=[node for node in scene['componentsData'] if node['componentData']['name']=='Tab artwork']
                definition=self.defs[artwork['componentData']['type']]
                self.assertTrue(definition['ignoreMousePresses'])
                node,=[child for child in definition['componentsData']
                       if child['componentData']['name']=='Native panel brand marks']
                component=node['componentData']
                self.assertEqual((component['type'],component['data']['imageType']),('Image','Regular'))
                self.assertEqual(component['data']['image'],filename)
                self.assertNotIn('handleName',component['data'])
                self.assertEqual(node['handle remapping']['map'],[])
                self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
                x,y,w,h=map(int,node['bounds']['bounds'].split())
                self.assertEqual((x,x+w),(22,1256))
                self.assertEqual((w,h),size)
                self.assertLessEqual(y+h,72)
                self.assertGreaterEqual(y,0)
                for control in scene['componentsData']:
                    if control['componentData']['name']=='Master':
                        left,_,width,_=map(int,control['bounds']['bounds'].split())
                        self.assertLessEqual(left+width,x+w-freqheads_width)
                if name=='SETTINGS':
                    for status in scene['componentsData']:
                        if status['componentData']['name'].endswith(' status'):
                            sx,_,sw,_=map(int,status['bounds']['bounds'].split())
                            self.assertLessEqual(sx+sw,x+w-freqheads_width)

    def test_native_tab_settings_health_lights_are_independent_and_readonly(self):
        self._require_native_tabs()
        page=next(page for page in self.layout if page['kind']=='settingsadvanced')
        tab=self._page_tab(page)
        index=next(i for i,p in enumerate(self.params) if p['id']=='visual.settings.health')
        parameter=self.params[index]
        self.assertTrue(parameter['readonly'])
        self.assertEqual((parameter['kind'],parameter['min'],parameter['max'],parameter['default']),('int',0,3,0))
        self.assertNotIn(index,self._native_screen_qlinks(tab).values())
        self.assertEqual([row['value'] for row in self.tui['replacementStrings']
                          if row['key']==f'Parameter {index}'],
                         [['Healthy','Audio missed','Audio missed and voice stolen','Voice stolen']])
        children=tab['componentDefinition']['componentsData']
        nodes={node['componentData']['name']:node for node in children}
        for name,left,right in (('Audio engine status',24,628),('Voice allocation status',652,1256)):
            status=nodes[name]
            self.assertGreaterEqual(status['componentData']['data']['textStyle']['font']['height'],32)
            x,y,w,h=map(int,status['bounds']['bounds'].split())
            self.assertGreaterEqual(x,left)
            self.assertLessEqual(x+w,right)
            self.assertGreaterEqual(y,88)
            self.assertLessEqual(y+h,190)
            self.assertGreaterEqual(w,500)
        for title,red_states in (('AUDIO ENGINE',{1,2}),('VOICE STEAL',{2,3})):
            label=nodes[title+' status']
            self.assertEqual(label['componentData']['data']['text'],title)
            self.assertGreaterEqual(label['componentData']['data']['textStyle']['font']['height'],28)
            green=nodes[f'Settings health light {title} ok']
            red=nodes[f'Settings health light {title} warning']
            self.assertLess(children.index(green),children.index(red))
            self.assertEqual(green['bounds']['bounds'],red['bounds']['bounds'])
            self.assertNotIn('additionalInvalidatingHandles',green['bounds'])
            gate,=red['bounds']['additionalInvalidatingHandles']
            matched=re.fullmatch(rf'RangedEnabling/(\d+)/(\d+)/4/Parameter {index}',gate)
            self.assertIsNotNone(matched)
            first,last=map(int,matched.groups())
            self.assertEqual({state for state in range(4) if first<=state<=last},red_states)
            for lamp,colour in ((green,'ff64d594'),(red,'fff45365')):
                with self.subTest(indicator=title,colour=colour):
                    bounds=lamp['bounds']
                    _,y,w,h=map(int,bounds['bounds'].split())
                    self.assertGreaterEqual(y,88)
                    self.assertLessEqual(y+h,190)
                    self.assertEqual((w,h),(22,22))
                    self.assertEqual(bounds['acceptsHWFocus'],'No')
                    self.assertEqual(bounds['whenVisible'],'Always')
                    self.assertEqual(bounds['showWhenDataModelInvalid'],'Show')
                    self.assertEqual(lamp['handle remapping']['map'],[{'key':'Data','value':'Parameter 0'}])
                    component=lamp['componentData']
                    self.assertEqual(component['type'],f'VirionPanelFill{colour}')
                    self.assertEqual(component['data'],dict(version=1,handleName='Data'))
                    definition=self.defs[component['type']]
                    self.assertTrue(definition['ignoreMousePresses'])
                    self.assertEqual(definition['actions'],[])
                    self.assertEqual(definition['componentsData'],[])
                    for focus in ('focussed','unfocussed'):
                        self.assertEqual(definition['backgroundData'][focus]['colour'],colour)
                        self.assertEqual(definition['backgroundData'][focus]['image'],'')
        for other in self.logical_pages:
            if other is tab:continue
            self.assertFalse(any(node['componentData']['name'].startswith('Settings health light ')
                                 for node in other['componentDefinition']['componentsData']))

    def test_native_tab_settings_has_key_mode_and_a_glide_knob(self):
        self._require_native_tabs()
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        page=next(page for page in self.layout if page['kind']=='settings')
        tab=self._page_tab(page)
        self.assertEqual((tab['tabName'],tab['fnKeyIndex'],tab['fnKeySubIndex']),('SETTINGS',9,0))
        slots={self.params[slot['index']]['id']:slot for slot in page['slots']}
        self.assertIn('keyMode',slots)
        self.assertIn(f'ChoicePanel{byid["keyMode"]}',self.defs)
        self.assertEqual(self.params[byid['keyMode']]['choices'],
                         ['Poly','Mono 1','Mono 2','Mono 3 (Legato)','Mono 4 (Legato)','Hold'])
        glide_index=byid['tiModulation.portamento']
        glide_pages=[entry['title'] for entry in self.layout
                     for slot in entry['slots'] if slot['index']==glide_index]
        self.assertEqual(glide_pages,[page['title']])
        glide=self.params[glide_index]
        self.assertFalse(glide.get('readonly',False))
        self.assertEqual((glide['min'],glide['max'],glide['menuChoices'][0]),(0,127,'Off'))
        definition=self._control_definition(page,slots['tiModulation.portamento'])
        self.assertTrue(any(child['componentData']['type']=='Knob' for child in definition['componentsData']))
        self.assertNotIn(f'ChoicePanel{byid["tiModulation.portamento"]}',self.defs)
        links=self._native_screen_qlinks(tab)
        self.assertEqual([links[f'Q-Link {n}'] for n in (9,10,13,14)],
                         [byid[key] for key in ('gain','pan','keyMode','tiModulation.portamento')])
        envelope,mod=[page for page in self.layout if page['kind']=='envelopepanels']
        self.assertEqual((len(envelope['slots']),len(mod['slots'])),(12,10))
        for page in (envelope,mod):
            self.assertTrue({byid[key] for key in ('ui.voice.mono','keyMode','tiModulation.portamento')}.isdisjoint(
                slot['index'] for slot in page['slots']))
        self.assertFalse(any(slot['index']==byid['ui.voice.mono'] for page in self.layout for slot in page['slots']))
        amp={self.params[slot['index']]['id']:slot for slot in envelope['slots'] if slot['y']<344}
        self.assertEqual(set(amp),{'amplitude.attack','amplitude.decay','amplitude.sustain','amplitude.release',
                                   'amplitudeVelocityAmount','ti2Amplitude3'})
        for identity in ('amplitudeVelocityAmount','ti2Amplitude3'):
            definition=self._control_definition(envelope,amp[identity])
            self.assertTrue(any(node['componentData']['type']=='Knob' for node in definition['componentsData']))
        detail=next(page for page in self.layout if page['title']=='AMPLITUDE DETAIL')
        self.assertTrue(detail['native_hidden'])
        self.assertNotIn('NativeMoreScene9',self.defs)

    def test_native_tab_settings_has_pitch_bend_controls(self):
        self._require_native_tabs()
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        page=next(page for page in self.layout if page['kind']=='settings')
        slots={slot['index']:slot for slot in page['slots']}
        up,down,scale=(byid[f'tiModulation.{field}'] for field in ('bendUp','bendDown','benderScale'))
        for index in (up,down):
            knob=self._control_definition(page,slots[index])
            self.assertTrue(any(node['componentData']['type']=='Knob' for node in knob['componentsData']))
            self.assertEqual((self.params[index]['min'],self.params[index]['max']),(0,127))
        self.assertEqual(self.params[scale]['choices'],['Linear','Exponential'])
        self.assertNotIn('ui.choice.tiModulation.benderScale.open',byid)
        switch=self._control_definition(page,slots[scale])
        self.assertTrue(any(action['handler']=='Toggle Switch' for action in switch['actions']))
        links=self._native_screen_qlinks(self._page_tab(page))
        self.assertEqual([links[f'Q-Link {link}'] for link in (5,6,7)],[up,down,scale])

    def test_native_tab_settings_has_project_engine_controls(self):
        self._require_native_tabs()
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        page=next(page for page in self.layout if page['kind']=='settingsadvanced')
        tab=self._page_tab(page)
        children=tab['componentDefinition']['componentsData']
        for identity in ('project.engineThread','project.adaptivePolyphony'):
            index=byid[identity]
            parameter=self.params[index]
            self.assertEqual((parameter['kind'],parameter['default'],parameter['readonly']),
                             ('bool',1,True))
            toggle=next(node for node in children if node['componentData']['name']==parameter['name'])
            self.assertEqual(toggle['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
            self.assertEqual(toggle['bounds']['acceptsHWFocus'],'Yes')
            actions=self.defs[toggle['componentData']['type']]['actions']
            self.assertEqual([(action['onAction'],action['handler'],action['handleName']) for action in actions],
                             [(event,'Toggle Switch','Data') for event in ('Mouse Down','Enter Pressed')])
            self.assertNotIn(index,self._native_screen_qlinks(tab).values())
        legacy=byid['project.engineWorkerCount']
        self.assertEqual(legacy,5722)
        self.assertEqual(self.params[legacy]['choices'],['1','2','4'])
        self.assertEqual(self.params[legacy]['default'],0)
        index=byid['project.engineWorkers']
        worker_param=self.params[index]
        self.assertEqual((worker_param['kind'],worker_param['min'],worker_param['max'],worker_param['default']),
                         ('int',1,4,2))
        self.assertTrue(worker_param['readonly'])
        self.assertEqual(self.params[byid['visual.settings.voiceLimit']]['max'],16)
        slot,=[slot for slot in page['slots'] if slot['index']==index]
        definition=self._control_definition(page,slot)
        knob,=[node['componentData'] for node in definition['componentsData']
               if node['componentData']['type']=='Knob']
        self.assertEqual(knob['data']['knobType'],'GenericNoLabel')
        self.assertEqual(knob['data']['handleName'],'Data')
        self.assertTrue(any(action['handler']=='Q-Link' for action in definition['actions']))
        self.assertTrue(any(action['handler']=='Show Overlay' and action['additionalData']=='knob overlay'
                            for action in definition['actions']))
        self.assertEqual(self._native_screen_qlinks(tab)['Q-Link 12'],index)
        visible={slot['index'] for page in self.layout for slot in page['slots']}
        self.assertNotIn(legacy,visible)
        for identity in ('project.neonVoiceBatching','project.sharedUnisonFilter'):
            self.assertNotIn(byid[identity],visible)
            self.assertEqual(self.params[byid[identity]]['default'],1)

    def test_native_tab_settings_soft_knob_configuration_and_shared_keyboard(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}
        settings=next(tab for tab in self.logical_pages if tab['tabName']=='SETTINGS')
        nodes={n['componentData']['name']:n for n in settings['componentDefinition']['componentsData']}
        command=[{'key':'Data','value':f'Parameter {byid["ui.softKnob.nameCommand"]}'}]
        draft=f'Parameter {byid["ui.softKnob.nameDraft"]}'
        self.assertNotIn('Soft knob text keyboard',self.defs)
        dialog={n['componentData']['name']:n
                for n in self.defs['SoftKnobRenameDialog']['componentsData']}
        self.assertEqual(dialog['Soft Knob name draft']['handle remapping']['map'],
                         [{'key':'Data','value':draft}])
        cancel=dialog['Cancel Soft Knob rename']
        self.assertEqual(cancel['handle remapping']['map'],command)
        self.assertEqual(cancel['componentData']['data']['buttonId'],27)

        def keys(definition,prefix):
            return {n['componentData']['data']['buttonId']:n
                    for n in self.defs[definition]['componentsData']
                    if n['componentData']['name'].startswith(prefix+' key ')}

        browser_keys=keys('PresetSearchKeyboard','Search')
        rename_keys=keys('SoftKnobNameKeyboard','Rename')
        self.assertEqual(rename_keys.keys(),browser_keys.keys() | {13})
        for code,key in rename_keys.items():
            self.assertEqual(key['handle remapping']['map'],command)
            if code==13:continue
            self.assertEqual(key['bounds']['bounds'],browser_keys[code]['bounds']['bounds'])
            self.assertEqual(key['componentData']['data'],browser_keys[code]['componentData']['data'])
        mode=next(n for n in self.defs['SoftKnobNameKeyboard']['componentsData']
                  if n['componentData']['name']=='Rename symbols')
        self.assertEqual(mode['handle remapping']['map'],
                         [{'key':'Data','value':'Local/2/softKnobNameSymbols'}])
        for slot in range(3):
            name=nodes[f'Soft Knob {slot+1} name']
            opener=nodes[f'Rename Soft Knob {slot+1}']
            dial=nodes[f'Settings Soft Knob {slot+1}']
            selector=nodes[f'Choose Soft Knob {slot+1} destination']
            self.assertEqual(name['handle remapping']['map'],
                             [{'key':'Data','value':f'Parameter {byid[f"ui.softKnob.name{slot}"]}'}])
            self.assertGreaterEqual(name['componentData']['data']['textStyle']['font']['height'],25)
            self.assertEqual(opener['handle remapping']['map'],command)
            self.assertEqual(opener['componentData']['data']['buttonId'],slot+1)
            self.assertEqual(opener['bounds']['bounds'],name['bounds']['bounds'])
            self.assertLess(int(name['bounds']['bounds'].split()[1]),int(dial['bounds']['bounds'].split()[1]))
            self.assertLess(int(dial['bounds']['bounds'].split()[1]),int(selector['bounds']['bounds'].split()[1]))
            self.assertEqual(self._native_screen_qlinks(settings)[f'Q-Link {slot+1}'],byid[f'ui.qlink.{8+slot}'])
            choices=self.params[byid[f'tiModulation.softDestination{slot}']]['menuChoices']
            self.assertEqual((len(choices),choices[0],choices[81]),(128,'Off','Punch Intensity'))

    def test_native_soft_knob_destination_picker_shares_preset_search_and_rows(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}

        def named(scene):
            return {node['componentData']['name']:node for node in scene['componentsData']}

        def handle(field):
            return f'Parameter {byid["ui.softDestinationPicker."+field]}'

        def binding(value):
            return [{'key':'Data','value':value}]

        def action(node,code):
            self.assertEqual(node['componentData']['type'],'Button')
            self.assertEqual(node['componentData']['data']['buttonId'],code)
            self.assertEqual(node['handle remapping']['map'],binding(handle('command')))

        def gates(node):
            return node['bounds'].get('additionalInvalidatingHandles',[])

        def actions(scene):
            return [(a['onAction'],a['handler'],a['handleName']) for a in scene['actions']]

        settings=next(tab for tab in self.logical_pages if tab['tabName']=='SETTINGS')
        nodes=named(settings['componentDefinition'])
        picker='SoftDestinationPicker'
        mounted=nodes['Soft Knob destination picker']
        self.assertEqual(mounted['componentData']['type'],picker)
        self.assertEqual(mounted['bounds']['acceptsHWFocus'],'Children')
        self.assertEqual(actions(self.defs[picker]),[])
        for slot in range(1,4):
            name=f'Soft Knob {slot} destination'
            label=nodes[name]
            opener=nodes[f'Choose {name}']
            action(opener,slot)
            self.assertEqual(opener['bounds']['acceptsHWFocus'],'Yes')
            self.assertEqual(label['handle remapping']['map'],
                             binding(f'Parameter {byid[f"tiModulation.softDestination{slot-1}"]}'))

        children=named(self.defs[picker])
        view=f'Parameter {byid["visual.settings.view"]}'
        list_gate=f'IndexedEnabling/2/9/{view}'
        keyboard_gate=f'IndexedEnabling/3/9/{view}'
        self.assertEqual(gates(children['Destination results']),[list_gate])
        self.assertEqual(gates(children['Destination keyboard']),[keyboard_gate])
        self.assertEqual(children['Destination search field']['componentData']['type'],'SoftDestinationSearchField')
        close=children['Close destination picker']
        self.assertEqual(close['bounds']['acceptsHWFocus'],'No')
        self.assertEqual(close['bounds']['bounds'],'1152 0 64 64')
        close_nodes=named(self.defs[close['componentData']['type']])
        self.assertEqual(close_nodes['Close caption']['componentData']['data']['text'],'×')
        self.assertGreaterEqual(close_nodes['Close caption']['componentData']['data']['textStyle']['font']['height'],36)
        action(close_nodes['Activate destination close'],5)
        self.assertEqual(close_nodes['Activate destination close']['bounds']['acceptsHWFocus'],'No')
        field=named(self.defs['SoftDestinationSearchField'])
        self.assertEqual(field['Destination search text']['handle remapping']['map'],binding(handle('searchText')))
        action(field['Search destinations'],4)

        rows=named(self.defs['SoftDestinationRows'])
        scroll_node=rows['Destination scrollbar']
        scroll=scroll_node['componentData']['data']
        self.assertEqual((scroll['sliderType'],scroll['thumbImage'],scroll['handleName']),
                         ('TrackAndThumb','preset-scroll-thumb.png',handle('scroll')))
        self.assertEqual(scroll_node['bounds']['acceptsHWFocus'],'No')
        self.assertEqual(gates(scroll_node),[list_gate,f'RangedEnabling/8/128/129/{handle("count")}'])
        self.assertEqual(gates(rows['No destination matches']),[f'IndexedEnabling/0/129/{handle("count")}'])
        confirm=handle('confirm')
        for row in range(7):
            name=f'Destination row {row+1}'
            value=handle(f'row{row}')
            item=rows[name]
            self.assertEqual(item['bounds']['acceptsHWFocus'],'Yes')
            self.assertEqual(item['handle remapping']['map'],binding(handle('cursor')))
            self.assertEqual(gates(item),[list_gate,f'NonZero/{value}'])
            definition=self.defs[item['componentData']['type']]
            cells=named(definition)
            self.assertEqual(actions(definition),[
                ('Mouse Down','Toggle Switch',f'Parameter {byid[f"browser.select.{row}"]}'),
                ('Double Click','Toggle Switch',f'Parameter {byid[f"browser.load.{row}"]}'),
                ('Enter Pressed','Toggle Switch',confirm),
            ])
            self.assertFalse(any(child['componentData']['type']=='Button' for child in cells.values()))
            self.assertEqual(cells[name+' label']['handle remapping']['map'],binding(value))
            self.assertEqual(gates(cells[name+' current']),[f'RangedEnabling/129/256/257/{value}'])
        select=rows['Select destination']
        self.assertEqual(select['bounds']['acceptsHWFocus'],'Yes')
        self.assertEqual(select['handle remapping']['map'],binding(handle('cursor')))
        self.assertEqual(gates(select),[list_gate,f'NonZero/{handle("count")}'])
        self.assertEqual(actions(self.defs[select['componentData']['type']]),
                         [(event,'Toggle Switch',confirm) for event in ('Mouse Down','Enter Pressed')])
        self.assertEqual([entry['value'] for entry in self.tui['replacementStrings']
                          if entry['key']==handle('cursor')],[[str(rank) for rank in range(1,129)]])

        keys=named(self.defs['SoftDestinationKeyboard'])
        preset_keys=named(self.defs['PresetSearchKeyboard'])
        action(keys['Done searching destinations'],13)
        destinations={name.removeprefix('Destination search ') for name in keys
                      if name.startswith('Destination search key ')}
        presets={name.removeprefix('Search ') for name in preset_keys if name.startswith('Search key ')}
        self.assertEqual(destinations,presets)
        for name in destinations:
            base=preset_keys['Search '+name]
            key=keys['Destination search '+name]
            action(key,base['componentData']['data']['buttonId'])
            self.assertEqual(key['bounds']['bounds'],base['bounds']['bounds'])

    def test_native_tab_preset_categories_are_read_only(self):
        self._require_native_tabs()
        indices={param['id']:index for index,param in enumerate(self.params)}
        settings=next(tab for tab in self.logical_pages if tab['tabName']=='SETTINGS')
        nodes={node['componentData']['name']:node for node in settings['componentDefinition']['componentsData']}
        for slot in range(2):
            caption=nodes[f'Preset category {slot+1} caption']
            value=nodes[f'Preset category {slot+1}']
            index=indices[f'ui.presetCategories.slot{slot}']
            self.assertEqual(value['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
            self.assertEqual(value['componentData']['type'],'Label')
            self.assertEqual(value['bounds']['acceptsHWFocus'],'No')
            self.assertGreaterEqual(value['componentData']['data']['textStyle']['font']['height'],26)
            cx,cy,cw,ch=map(int,caption['bounds']['bounds'].split())
            vx,vy,vw,vh=map(int,value['bounds']['bounds'].split())
            self.assertEqual((cy,ch),(vy,vh))
            self.assertTrue(310<vy<vy+vh<=361)
            left=24+616*slot
            self.assertTrue(left<cx<cx+cw<vx<vx+vw<left+616)
        self.assertNotIn('Manage preset categories',nodes)
        self.assertNotIn('Settings preset category dialog',nodes)
        for slot in range(2):
            self.assertNotIn(f'Change preset category {slot+1}',nodes)
        for retired in ('PresetCategoryDialog','PresetCategoryRows','PresetCategoryNameKeyboard'):
            self.assertNotIn(retired,self.defs)

    def test_native_tab_main_has_overview_soft_knobs_and_filter_controls(self):
        self._require_native_tabs()
        import mpc_main_panel as main
        byid={param['id']:index for index,param in enumerate(self.params)}
        page=next(page for page in self.layout if page.get('main_overview'))
        self.assertEqual((page['kind'],page['section']),('performance','MAIN'))
        tab=self._page_tab(page)
        self.assertEqual((tab['fnKeyIndex'],tab['fnKeySubIndex']),(0,0))
        children=tab['componentDefinition']['componentsData']
        self.assertEqual([node['componentData']['name'] for node in children
                          if node['bounds']['acceptsHWFocus']=='Yes'][:3],
                         ['Soft Knob 1','Soft Knob 2','Soft Knob 3'])
        self.assertEqual({n['componentData']['name'] for n in children
                          if n['componentData']['name'].endswith('wavetable surface')},
                         {f'Overview source {osc} wavetable surface' for osc in (1,2)})
        osc3_type=next(n for n in children if n['componentData']['name']=='Overview source 3 type')
        self.assertEqual(osc3_type['handle remapping']['map'],
                         [{'key':'Data','value':f'Parameter {byid["oscillator3Mode"]}'}])
        self.assertFalse(any(n['componentData']['name'].startswith('Overview source 3 wavetable')
                             for n in children))
        qlinks=self._native_screen_qlinks(tab)
        mixer=('oscillatorMix','oscillator12Level','oscillator3Level','subLevel',
               'noiseLevel','ringModLevel','subWaveform','unison')
        mixer_indices={byid[key] for key in mixer}
        self.assertTrue(mixer_indices.isdisjoint(qlinks.values()))
        self.assertTrue(mixer_indices.isdisjoint(slot['index'] for slot in page['slots']))
        self.assertFalse(any(n['componentData']['name']=='Sub waveform' for n in children))
        browser=f'IndexedEnabling/0/2/Parameter {byid["ui.presets.open"]}'
        aliases={alias:index for index,alias in self.native_aliases.items()}
        program_qlinks=self.native_qlinks['Program Mode Q-Links']
        for index in range(3):
            caption=f'Parameter {byid[f"ui.qlink.{index}"]}'
            dial=byid[f'ui.qlink.{8+index}']
            readout=f'Parameter {byid[f"ui.qlink.{4+index}"]}'
            node=next(n for n in children if n['componentData']['name']==f'Soft Knob {index+1}')
            self.assertEqual(qlinks[f'Q-Link {index+1}'],dial)
            physical=program_qlinks[f'Q-Link {index+1}']
            self.assertEqual(aliases.get(physical,physical),dial)
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {dial}'}])
            self.assertFalse(node['bounds'].get('additionalInvalidatingHandles'))
            self.assertFalse(any(n['componentData']['name']==f'Inactive Soft Knob {index+1}' for n in children))
            caption_node=next(n for n in children if n['componentData']['name']==f'Soft Knob {index+1} label'
                              and n['componentData']['data']['handleName']==caption)
            readout_node=next(n for n in children if n['componentData']['name']==f'Soft Knob {index+1} value'
                               and n['componentData']['data']['handleName']==readout)
            self.assertEqual(caption_node['componentData']['data']['type'],'Value')
            self.assertEqual(caption_node['componentData']['type'],'Label')
            self.assertFalse(any(n['componentData']['name']==f'Wheel selector: Soft Knob {index+1} label'
                                 for n in children))
            for label, size in ((caption_node,24),(readout_node,26)):
                self.assertEqual(label['bounds']['acceptsHWFocus'],'No')
                self.assertIn(browser,label['bounds']['additionalInvalidatingHandles'])
                self.assertEqual(label['componentData']['data']['textStyle']['font']['height'],size)
            x,y,width,height=map(int,node['bounds']['bounds'].split())
            rotary,=[child for child in self.defs[node['componentData']['type']]['componentsData']
                     if child['componentData']['type']=='Knob']
            dx,dy,dw,dh=map(int,rotary['bounds']['bounds'].split())
            self.assertEqual((dw,dh,dx*2+dw,dy+dh),(104,104,width,height))
            caption_x,caption_y,caption_w,caption_h=map(int,caption_node['bounds']['bounds'].split())
            value_x,value_y,value_w,value_h=map(int,readout_node['bounds']['bounds'].split())
            self.assertEqual((caption_x,caption_w,value_x,value_w),(x,width,x,width))
            self.assertGreaterEqual(caption_y,main.PANEL_Y+36)
            self.assertGreaterEqual(y+dy-caption_y-caption_h,12)
            self.assertGreaterEqual(value_y-y-dy-dh,6)
            self.assertLessEqual(value_y+value_h,main.PANEL_BOTTOM-12)
            self.assertEqual(readout_node['componentData']['data']['type'],'Value')
        self.assertEqual([qlinks[f'Q-Link {n}'] for n in range(13,17)],
                         [byid[key] for key in ('cutoffHz','resonanceQ','ui.filter2.cutoffOrOffset','resonance2Q')])
        categories=f'IndexedEnabling/0/2/Parameter {byid["ui.presets.categoriesOpen"]}'
        for channel,x in enumerate(main.FILTER_X,1):
            label,=[node for node in children if node['componentData']['name']==f'Filter {channel} type']
            component=label['componentData']
            mode=byid[f'filter{channel}Mode']
            self.assertEqual((component['type'],component['data']['type'],component['data']['handleName']),
                             ('Label','Value',f'Parameter {mode}'))
            self.assertNotIn(mode,qlinks.values())
            self.assertEqual(label['bounds']['acceptsHWFocus'],'No')
            self.assertEqual(label['bounds']['additionalInvalidatingHandles'],[browser,categories])
            left,top,width,height=map(int,label['bounds']['bounds'].split())
            self.assertGreaterEqual(left,x+120)
            self.assertLessEqual(left+width,x+260)
            self.assertGreaterEqual(top,main.PANEL_Y)
            self.assertLessEqual(top+height,main.PLOT_Y)
        filters={self.params[slot['index']]['id']:slot for slot in page['slots'] if slot['style']=='mainCompact'}
        self.assertEqual(set(filters),{'cutoffHz','resonanceQ','cutoff2Hz','resonance2Q','filter1.graph.offset'})
        self.assertEqual({(slot['y'],slot['w'],slot['h']) for slot in filters.values()},
                         {(main.FILTER_CONTROL_Y,main.FILTER_CONTROL_WIDTH,main.FILTER_CONTROL_HEIGHT)})
        for slot in filters.values():
            definition=self._control_definition(page,slot)
            children_by_name={child['componentData']['name']:child for child in definition['componentsData']}
            _,caption_y,_,caption_h=map(int,children_by_name['name']['bounds']['bounds'].split())
            dx,dy,dw,dh=map(int,children_by_name['dial']['bounds']['bounds'].split())
            _,value_y,_,value_h=map(int,children_by_name['value']['bounds']['bounds'].split())
            self.assertEqual(dw,80)
            self.assertEqual((dw,2*dx+dw),(dh,slot['w']))
            self.assertLessEqual(caption_y+caption_h,dy)
            self.assertLessEqual(dy+dh,value_y)
            self.assertLessEqual(value_y+value_h,slot['h'])
            for label in ('name','value'):
                style=children_by_name[label]['componentData']['data']['textStyle']
                self.assertEqual(style['font']['height'],26)
                self.assertEqual(style['justification'],'horizontallyCentred verticallyCentred')
            self.assertEqual(children_by_name['name']['componentData']['data']['textStyle']['font']['style'],'Bold')
        self.assertEqual(filters['cutoff2Hz']['link_state'],0)
        self.assertEqual(filters['filter1.graph.offset']['link_state'],1)
        for key in ('cutoff2Hz','filter1.graph.offset'):
            self.assertEqual(filters[key]['component_index'],byid['ui.filter2.cutoffOrOffset'])
        for key in ('resonanceQ','resonance2Q'):
            param=self.params[byid[key]]
            self.assertEqual((param['min'],param['max'],param['unit']),(.5,10,'Q'))
            self.assertEqual(filters[key]['caption'],'RES')
        for title,prefix in [('AMP ENVELOPE','amplitude'),('FILTER ENVELOPE','filterEnvelope')]:
            node=next(n for n in children if n['componentData']['name']==title)
            self.assertTrue(node['componentData']['type'].startswith('SharedADSREnvelope'))
            data=visual_instance_children(node,self.defs)[0]['componentData']['data']
            self.assertEqual(data['envelopeType'],'ADSFR')
            bindings={row['key']:row['value'] for row in node['handle remapping']['map']}
            self.assertEqual(bindings['EnvelopeFade'],f'Parameter {byid[main.ENVELOPE_SLOPES[prefix]]}')
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
            self.assertIn(browser,node['bounds']['additionalInvalidatingHandles'])
            _,top,_,height=map(int,node['bounds']['bounds'].split())
            self.assertLess(top+height,main.PANEL_BOTTOM)
            for stage in ('attack','decay','sustain','release'):
                self.assertEqual(data[f'{stage}Handle'],f'Parameter {byid[prefix+"."+stage]}')
            shield=next(n for n in children if n['componentData']['name']==title+' read only')
            self.assertEqual(shield['componentData']['type'],'NativeGraphReadOnlyShield')
            self.assertEqual(shield['bounds']['bounds'],node['bounds']['bounds'])
            self.assertGreater(children.index(shield),children.index(node))

    def test_native_tab_parameter_focus_boxes_and_qlink_targets(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}
        def parameter(identity):
            return f'Parameter {byid[identity]}'

        def outline(definition):
            ring,=[node for node in definition['componentsData'] if node['componentData']['type']=='Focus']
            self.assertEqual(ring['bounds']['whenVisible'],'WhenFocussed')
            self.assertEqual(ring['bounds']['acceptsHWFocus'],'No')
            self.assertEqual(ring['componentData']['data']['outlineThickness'],2.0)

        for key in (f'p{byid["gain"]}-mixerMain',f'p{byid["pan"]}-mixerMain','NativeHeaderMaster',
                    'TISoftKnob0','SourceMode0','SourceTableSelector0',
                    'MatrixDepth','ArpStepEditor','SubWaveSwitch'):
            with self.subTest(control=key):
                outline(self.defs[key])

        mod=next(tab for tab in self.logical_pages if tab['tabName']=='MATRIX')
        source=parameter('ui.tiMatrix.0.source')
        selector=self.defs[f'MatrixSelector{byid["ui.tiMatrix.0.source"]}']
        outline(selector)
        action=next(item for item in selector['actions'] if item['handler']=='Q-Link')
        self.assertEqual(action['handleName'],parameter('ui.matrix.qlink12'))
        for node in mod['componentDefinition']['componentsData']:
            binding={p['key']:p['value'] for p in node.get('handle remapping',{}).get('map',[])}
            if binding.get('Data')==source:
                self.assertEqual(node['bounds']['acceptsHWFocus'],'Yes')
            if (binding.get('Data')==parameter('ui.tiMatrix.0.amount0') and
                node['componentData']['type']=='MatrixDepth'):
                self.assertEqual(binding['DepthQLink'],parameter('ui.matrix.qlink13'))

        native_links=self.native_qlinks['Screen Mode Q-Links']['map']
        filters=next(row for row in native_links if (row['Tab'],row['SubTab'])==(3,1))
        index=byid['ui.filter2.cutoffOrOffset']
        self.assertEqual(filters['Q-Links']['Q-Link 14'],self.native_aliases.get(index,index))
        page=next(page for page in self.layout if page['kind']=='filterpanels')
        for identity in ('cutoff2Hz','filter1.graph.offset'):
            slot=next(slot for slot in page['slots'] if slot['index']==byid[identity])
            definition=self._control_definition(page,slot)
            outline(definition)
            action=next(item for item in definition['actions'] if item['handler']=='Q-Link')
            self.assertEqual(action['handleName'],f'Parameter {index}')

    def test_native_tab_osc_section_pairs_the_first_two_editors(self):
        self._require_native_tabs()
        byid={param['id']:index for index,param in enumerate(self.params)}
        registered=[tab for tab in self.logical_pages if tab['fnKeyIndex']==1]
        self.assertEqual([(tab['tabName'],tab['fnKeySubIndex']) for tab in registered],
                         [(name,subtab) for subtab,name in enumerate(NATIVE_OSC_PAGES)])
        osc_pages=[page for page in self.layout if page['section']=='OSC']
        pages={page['subtab']:page for page in osc_pages if not page.get('native_hidden')}
        self.assertEqual([(pages[subtab]['title'],pages[subtab]['page_id']) for subtab in range(3)],
                         list(zip(NATIVE_OSC_PAGES,(2,5,4),strict=True)))
        self.assertEqual([(page['title'],page['page_id']) for page in osc_pages if page.get('native_hidden')],
                         [('OSC MIX',1),('OSC 2',3)])
        for subtab,title in enumerate(NATIVE_OSC_PAGES):
            nodes=self._native_leaves(registered[subtab]['componentDefinition']['componentsData'])
            self.assertTrue(any(node['componentData'].get('data',{}).get('text')==title for node in nodes),
                            f'Missing full-width OSC subpage caption {title}')
            self.assertIn(title,[record['text'] for record in pages[subtab]['static_text']])
        self.assertNotIn('NativeMoreScene5',self.defs)
        paired,osc3=pages[0],pages[2]
        self.assertEqual((paired['source_ids'],osc3['source_ids']),([0,1],[2]))
        for page in (paired,osc3):
            self.assertFalse(page.get('has_more',False))
            names={node['componentData']['name'] for node in self._page_tab(page)['componentDefinition']['componentsData']}
            selectors={f'Source {osc+1} type' for osc in page['source_ids']}
            selectors.update(f'Source {osc+1} wavetable' for osc in page['source_ids'] if osc<2)
            all_selectors={f'Source {source} {control}' for source in (1,2,3) for control in ('type','wavetable')}
            self.assertEqual(names & all_selectors,selectors)
            self.assertNotIn('MORE  >',names)
        expected_pair=('source0.algorithm','ui.osc1.link15','oscillator1Semitones',
                       *(f'ui.osc1.link{slot}' for slot in (1,2,3,4,7)),
                       'source1.algorithm','ui.osc2.link15','oscillator2Semitones','detuneCents',
                       *(f'ui.osc2.link{slot}' for slot in (1,2,3,4)))
        self.assertEqual(list(self._native_screen_qlinks(registered[0]).values()),
                         [byid[identity] for identity in expected_pair])
        expected_osc3={1:'ui.osc3.link1',2:'ui.osc3.link2',5:'noiseLevel',6:'tiModulation.unisonLfoPhase',
                       7:'ui.osc3.link7',9:'unisonDetuneCents',10:'unisonStereoSpread',11:'ui.osc3.link11',
                       12:'tiModulation.noiseColor',13:'unisonPhaseSpread',14:'tiModulation.punch',
                       15:'oscillator3Mode',16:'unison'}
        self.assertEqual(self._native_screen_qlinks(registered[2]),
                         {f'Q-Link {slot}':byid[expected_osc3[slot]] if slot in expected_osc3 else -1
                          for slot in range(1,17)})

        common=pages[1]
        self.assertFalse(common['is_more'])
        self.assertEqual(self._page_tab(common),registered[1])
        common_links={1:'oscillatorMix',2:'oscillator12Level',3:'oscillator3Level',
                      4:'subLevel',6:'oscillatorSectionGain',8:'ringModLevel',
                      9:'tiModulation.filterOsc2PitchDepth',10:'oscillatorSync',
                      11:'ti2OscInitPhase',12:'tiModulation.pulseWidthVelocity',
                      14:'tiModulation.filterFmDepth',
                      15:'tiModulation.velocityFmDepth'}
        secondary={'subWaveform','tiModulation.classicFmAmount',
                   'tiModulation.classicFmSource','ti2WaveFmAmount','source1.wavetable.fmMode',
                   'hyper1.sync'}
        self.assertEqual({self.params[slot['index']]['id'] for slot in common['slots']},
                         set(common_links.values())|secondary)
        common_links.update({slot:f'ui.oscCommon.link{slot}' for slot in (3,5,7,16)})
        self.assertEqual(self._native_screen_qlinks(registered[1]),
                         {f'Q-Link {slot}':byid[common_links[slot]] if slot in common_links else -1
                          for slot in range(1,17)})
        sync,=[slot for slot in common['slots'] if slot['index']==byid['oscillatorSync']]
        sync_control=self._control_definition(common,sync)
        switch,=[node['componentData']['data'] for node in sync_control['componentsData']
                 if node['componentData']['type']=='Button']
        from mpc_extra_panels import FX_SWITCH_OFF, FX_SWITCH_ON
        self.assertEqual((switch['onImage'],switch['offImage'],switch['buttonId'],switch['numButtonsInGroup'],
                          switch['handleName']),(FX_SWITCH_ON,FX_SWITCH_OFF,1,1,'Data'))
        self.assertEqual([(action['onAction'],action['handler'],action['handleName']) for action in sync_control['actions']],
                         [('Mouse Down','Q-Link','Data'),('Enter Pressed','Toggle Switch','Data')])
        self.assertFalse(any('scope' in node['componentData']['name']
                             for node in registered[1]['componentDefinition']['componentsData']))

    def test_native_tab_common_fm_edits_follow_the_oscillator_2_type(self):
        self._require_native_tabs()
        page=next(page for page in self.layout if page['title']==NATIVE_OSC_PAGES[1])
        nodes=self._graphic_children(self._page_tab(page)['componentDefinition']['componentsData'])
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        selector=byid['source1.algorithm']
        classic=f'IndexedEnabling/0/8/Parameter {selector}'
        hypersaw=f'IndexedEnabling/1/8/Parameter {selector}'
        table=f'RangedEnabling/2/7/8/Parameter {selector}'

        def bounds(identity,gate):
            index=byid[identity]
            slots=[slot for slot in page['slots'] if slot['index']==index]
            geometry={tuple(slot[key] for key in ('x','y','w','h')) for slot in slots}
            self.assertEqual(len(geometry),1,identity)
            rect,=geometry
            match={'key':'Data','value':f'Parameter {index}'}
            controls=[node for node in nodes if match in node.get('handle remapping',{}).get('map',[])
                      and tuple(map(float,node['bounds']['bounds'].split()))==rect]
            self.assertEqual(len(controls),1,identity)
            recorded=controls[0]['bounds'].get('additionalInvalidatingHandles',[])
            self.assertEqual([value for value in recorded if value.endswith(f'/Parameter {selector}')],
                             [gate])
            return rect

        amount=bounds('tiModulation.classicFmAmount',classic)
        mode=bounds('tiModulation.classicFmSource',classic)
        self.assertEqual(amount,(736,150,504,126))
        self.assertEqual(bounds('ti2WaveFmAmount',table),amount)
        self.assertEqual(bounds('source1.wavetable.fmMode',table),mode)
        self.assertEqual(bounds('hyper1.sync',hypersaw),(736,144,504,130))
        for identity,expected in (('tiModulation.filterFmDepth',(736,277,248,130)),
                                  ('tiModulation.velocityFmDepth',(992,277,248,130))):
            slot,=[slot for slot in page['slots'] if slot['index']==byid[identity]]
            self.assertEqual(tuple(slot[key] for key in ('x','y','w','h')),expected)
        x,y,w,h=mode
        self.assertGreaterEqual(x,800)
        self.assertLessEqual(x+w,1256)
        self.assertGreaterEqual(y,90)
        self.assertLessEqual(y+h,amount[1])

        link=f"Parameter {byid['ui.oscCommon.link7']}"
        for identity in ('tiModulation.classicFmSource','source1.wavetable.fmMode'):
            slot,=[slot for slot in page['slots'] if slot['index']==byid[identity]]
            definition=self._control_definition(page,slot)
            self._assert_source_control_children_fit(definition['componentsData'],w,h)
            for state in ('focussed','unfocussed'):
                self.assertEqual(definition['backgroundData'][state]['colour'],'ff212225')
            caption,=[node for node in definition['componentsData'] if node['componentData']['name']=='name']
            body,=[node for node in definition['componentsData'] if node['componentData']['type']=='NativeDropdownBody']
            caption_x,_,caption_w,_=map(int,caption['bounds']['bounds'].split())
            self.assertEqual(int(body['bounds']['bounds'].split()[0]),caption_x+caption_w)
            labels={node['componentData']['name']:node['componentData']['data']
                    for node in definition['componentsData'] if node['componentData']['type']=='Label'}
            self.assertEqual(labels['name']['text'],'Mode')
            self.assertEqual(labels['value']['type'],'Value')
            self.assertEqual(labels['value']['handleName'],'Data')
            opened=f"Parameter {byid[f'ui.choice.{identity}.open']}"
            self.assertEqual([(action['onAction'],action['handler'],action['handleName'],action['additionalData'])
                              for action in definition['actions']],
                             [('Mouse Down','Q-Link',link,''),
                              ('Mouse Down','Toggle Switch',opened,''),
                              ('Enter Pressed','Toggle Switch',opened,'')])

    def _assert_source_control_children_fit(self,children,width,height):
        for child in children:
            x,y,w,h=map(float,child['bounds']['bounds'].split())
            self.assertGreaterEqual(min(x,y),0)
            self.assertLessEqual(x+w,width)
            self.assertLessEqual(y+h,height)

    def test_native_tab_common_mixer_and_osc3_noise_punch_sections(self):
        self._require_native_tabs()
        common=next(page for page in self.layout if page['title']==NATIVE_OSC_PAGES[1])
        osc3=next(page for page in self.layout if page['title']==NATIVE_OSC_PAGES[2])
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        mix_keys=('oscillatorMix','oscillator12Level','oscillator3Level','subLevel',
                  'subWaveform','ringModLevel','oscillatorSectionGain')
        groups=((common,24,1256,424,mix_keys),
                (osc3,24,824,496,('noiseLevel','tiModulation.noiseColor')),
                (osc3,840,1256,496,('tiModulation.punch',)))
        for page,left,right,top,keys in groups:
            indices=[byid[key] for key in keys]
            controls=sorted((slot for slot in page['slots'] if slot['index'] in indices),key=lambda slot:slot['x'])
            self.assertEqual([slot['index'] for slot in controls],indices)
            self.assertGreaterEqual(controls[0]['x'],left)
            self.assertLessEqual(controls[-1]['x']+controls[-1]['w'],right)
            for first,second in zip(controls,controls[1:]):
                self.assertLessEqual(first['x']+first['w'],second['x'])
            for slot in controls:
                self.assertGreaterEqual(slot['y'],top)
                self.assertLessEqual(slot['y']+slot['h'],624)
                if slot['index']==byid['subWaveform']:continue
                self.assertFalse(self.params[slot['index']].get('readonly',False))
                self.assertEqual(slot['style'],'sourceRow')
                children=self._control_definition(page,slot)['componentsData']
                self._assert_source_control_children_fit(children,slot['w'],slot['h'])
                dials=[child['componentData']['data'] for child in children if child['componentData']['type']=='Knob']
                self.assertEqual([dial['handleName'] for dial in dials],['Data'])

        for key,caption in (('noiseLevel','VOLUME'),('tiModulation.noiseColor','COLOR'),
                            ('tiModulation.punch','INTENSITY')):
            slot,=[slot for slot in osc3['slots'] if slot['index']==byid[key]]
            self.assertEqual(slot['caption'],caption)

        unison_keys=('unison','unisonDetuneCents','unisonStereoSpread','unisonPhaseSpread','tiModulation.unisonLfoPhase')
        unison_indices={byid[key] for key in unison_keys}
        unison=[slot for slot in osc3['slots'] if slot['index'] in unison_indices]
        self.assertEqual([slot['index'] for slot in unison],[byid[key] for key in unison_keys])
        for slot in unison:
            self.assertGreaterEqual(slot['x'],840)
            self.assertLessEqual(slot['x']+slot['w'],1256)
            self.assertLessEqual(slot['y']+slot['h'],496)
            self.assertEqual(slot['style'],'sourceRow')
            nodes=self._control_definition(osc3,slot)['componentsData']
            self._assert_source_control_children_fit(nodes,slot['w'],slot['h'])
            dials=[node['componentData']['data'] for node in nodes if node['componentData']['type']=='Knob']
            self.assertEqual([dial['handleName'] for dial in dials],['Data'])
        mixer_indices={byid[key] for key in mix_keys}
        osc3_indices=unison_indices|{byid[key] for key in ('noiseLevel','tiModulation.noiseColor','tiModulation.punch')}
        paired=next(other for other in self.layout if other['title']==NATIVE_OSC_PAGES[0])
        self.assertTrue((mixer_indices|osc3_indices).isdisjoint(slot['index'] for slot in paired['slots']))
        self.assertTrue(mixer_indices.isdisjoint(slot['index'] for slot in osc3['slots']))
        self.assertTrue(osc3_indices.isdisjoint(slot['index'] for slot in common['slots']))

        sub_index=byid['subWaveform']
        sub_slot,=[slot for slot in common['slots'] if slot['index']==sub_index]
        self.assertEqual(sub_slot['style'],'subWaveSwitch')
        self.assertNotIn(f'ChoicePanel{sub_index}',self.defs)
        children=self._page_tab(common)['componentDefinition']['componentsData']
        level=next(node for node in children if node['handle remapping']['map']==[
                   {'key':'Data','value':f'Parameter {byid["oscillator3Level"]}'}])
        self.assertIn(f'IndexedEnabling/2/3/Parameter {byid["oscillator3Mode"]}',
                      level['bounds']['additionalInvalidatingHandles'])
        switches=[node for node in children if node['componentData']['name']=='Sub waveform']
        self.assertEqual(len(switches),1)
        first=byid['source0.algorithm']
        for node in switches:
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {sub_index}'}])
            self.assertEqual(node['bounds']['additionalInvalidatingHandles'],
                             [f'IndexedEnabling/0/8/Parameter {first}'])

    def test_native_tab_mod_matrix_has_six_slots_with_three_routes_each(self):
        self._require_native_tabs()
        byid={param['id']:index for index,param in enumerate(self.params)}
        page,=[page for page in self.layout if page['kind']=='tiMatrix']
        modulation_tabs=[tab for tab in self.logical_pages if tab['fnKeyIndex'] in (4,8)]
        self.assertEqual([(tab['tabName'],tab['fnKeyIndex'],tab['fnKeySubIndex']) for tab in modulation_tabs],
                         [('LFO',4,0),('MATRIX',8,0)])
        pages_by_title={entry['title']:entry for entry in self.layout}
        lfo=pages_by_title['LOW FREQUENCY OSCILLATORS']
        self.assertEqual([self._page_tab(entry) for entry in (lfo,page)],modulation_tabs)
        self.assertTrue(pages_by_title['AMPLITUDE DETAIL']['native_hidden'])
        self.assertEqual(len(self._native_screen_qlinks(modulation_tabs[0])),16)
        self.assertEqual(len(self._native_screen_qlinks(modulation_tabs[1])),16)
        tab=modulation_tabs[1]
        hidden=[entry['page_id'] for entry in self.layout if entry['section']=='MATRIX' and entry.get('native_hidden')]
        self.assertEqual(hidden,list(range(12,19)))
        slots={self.params[control['index']]['id']:control for control in page['slots']}
        amount_width=96
        expected=set()
        for slot in range(6):
            raw=f'ui.tiMatrix.{slot}.'
            expected.add(raw+'source')
            for leg in range(3):
                destination,amount=raw+f'dest{leg}',raw+f'amount{leg}'
                expected.update([destination,amount])
                self.assertEqual(slots[amount]['w'],amount_width)
                self.assertEqual(slots[amount]['x'],slots[destination]['x']+slots[destination]['w']+4)
        self.assertEqual(set(slots),expected)
        self.assertEqual({slot['y'] for slot in slots.values()},set(range(120,546,85)))
        self.assertEqual({slot['h'] for slot in slots.values()},{72})
        self.assertEqual(max(slot['y']+slot['h'] for slot in slots.values()),617)
        self.assertEqual(max(panel['xy'][3] for panel in page['static_shapes']),620)
        headings=[entry for entry in page['static_text']
                  if entry['text'].startswith('DESTINATION') or entry['text'] in ('SOURCE','AMOUNT')]
        self.assertEqual(len(headings),7)
        self.assertTrue(all(entry['font_size']>=24 and entry['ink_bbox'][3]<120 for entry in headings))
        self.assertTrue(all(entry['font_size']>=30 for entry in page['static_text']
                            if entry['text']=='MATRIX' or entry['text'].isdigit()))
        nodes=tab['componentDefinition']['componentsData']
        named={node['componentData']['name']:node for node in nodes}
        names=set(named)
        self.assertTrue({'TI','NATIVE'}.isdisjoint(names))
        self.assertFalse(any(re.match(r'matrix[0-5]\.',name) for name in names))
        command=f'Parameter {byid["ui.tiMatrix.clearCommand"]}'
        pending=f'Parameter {byid["ui.tiMatrix.clearPending"]}'
        idle=f'IndexedEnabling/0/7/{pending}'
        confirming=f'RangedEnabling/1/6/7/{pending}'

        def command_button(node, token, gate):
            self.assertEqual(node['componentData']['type'],'Button')
            self.assertEqual(node['componentData']['data']['buttonId'],token)
            self.assertEqual(node['componentData']['data']['numButtonsInGroup'],9)
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':command}])
            self.assertEqual(node['bounds']['additionalInvalidatingHandles'],[gate])
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')

        for row in range(1,7):
            clear=named[f'Clear matrix row {row}']
            command_button(clear,row,idle)
            x,y,w,h=map(int,clear['bounds']['bounds'].split())
            self.assertEqual((y,w,h),(124+(row-1)*85,64,64))
            self.assertLessEqual(x+w,1256)
            row_slots=sorted((slot for identity,slot in slots.items()
                              if identity.startswith(f'ui.tiMatrix.{row-1}.')),key=lambda slot:slot['x'])
            self.assertTrue(all(left['x']+left['w']<=right['x'] for left,right in zip(row_slots,row_slots[1:])))
            self.assertLessEqual(row_slots[-1]['x']+row_slots[-1]['w'],x)
            self.assertGreaterEqual(row_slots[0]['w'],200)
            self.assertTrue(all(slot['w']>=200 for slot in row_slots if slot['style']=='modSelect'))

        dialog=named['Confirm clearing a matrix row']
        self.assertEqual(dialog['bounds']['bounds'],'24 88 1232 540')
        self.assertEqual(dialog['bounds']['additionalInvalidatingHandles'],[confirming])
        self.assertEqual(dialog['bounds']['showWhenDataModelInvalid'],'Hide')
        self.assertEqual(dialog['handle remapping']['map'],[{'key':'Data','value':confirming}])
        modal=self.defs[dialog['componentData']['type']]
        self.assertFalse(modal['ignoreMousePresses'])
        self.assertFalse(modal['actions'])
        content,=modal['componentsData']
        self.assertEqual(content['bounds']['showWhenDataModelInvalid'],'Hide')
        self.assertEqual(content['bounds']['additionalInvalidatingHandles'],[confirming])
        self.assertEqual(content['handle remapping']['map'],[{'key':'Data','value':confirming}])
        card={node['componentData']['name']:node for node in self.defs[content['componentData']['type']]['componentsData']}
        command_button(card['Cancel matrix confirmation'],7,confirming)
        command_button(card['Clear row matrix confirmation'],8,confirming)
        for row in range(1,7):
            title=card[f'Clear matrix row {row} title']
            self.assertEqual(title['componentData']['data']['text'],f'Clear row {row}?')
            self.assertEqual(title['bounds']['additionalInvalidatingHandles'],
                             [f'IndexedEnabling/{row}/7/{pending}'])

        for identity,slot in slots.items():
            self.assertTrue(self.params[slot['index']]['readonly'],identity)
            node,=[node for node in nodes if node['componentData']['name']==identity]
            stored,=[node for node in nodes if node['componentData']['name']==identity+' stored value']
            if slot['style']=='modDepth':
                bounds=' '.join(str(slot[key]) for key in ('x','y','w','h'))
                self.assertEqual(node['bounds']['bounds'],bounds)
                self.assertEqual(stored['bounds']['bounds'],bounds)
            selector=identity.replace('.amount','.dest')
            available=byid[selector+'.available']
            self.assertEqual(node['bounds']['additionalInvalidatingHandles'],
                             [idle,f'IndexedEnabling/1/2/Parameter {available}'])
            self.assertEqual(stored['bounds']['additionalInvalidatingHandles'],
                             [idle,f'IndexedEnabling/0/2/Parameter {available}'])
            self.assertEqual(stored['bounds']['acceptsHWFocus'],'No')
            font=stored['componentData']['data']['textStyle']['font']['height']
            self.assertGreaterEqual(font,22 if slot['style']=='modSelect' else 28)
            readout=byid[identity+'.label'] if slot['style']=='modSelect' else slot['index']
            self.assertEqual(stored['handle remapping']['map'],
                             [{'key':'Data','value':f'Parameter {readout}'}])
        retired={index for index,param in enumerate(self.params) if param['id'].startswith('retired.parameter.')}
        self.assertTrue(retired)
        used={int(handle) for _,value in self.sdk_validation.walk(self.tui) if isinstance(value,str)
              for handle in re.findall(r'\bParameter (\d+)\b',value)}
        self.assertFalse(used&retired)
        links=self._native_screen_qlinks(tab)
        self.assertEqual([links[f'Q-Link {n}'] for n in range(1,17)],
                         [byid[f'ui.matrix.qlink{n}'] for n in range(16)])
        selectors={entry['parameter']:entry for entry in self._native_dropdowns([page])}
        self.assertEqual(set(selectors),{control['index'] for control in slots.values()
                                         if control['style']=='modSelect'})
        for identity,control in slots.items():
            if control['style']=='modSelect':
                available=byid[identity+'.available']
                self.assertIn(f'IndexedEnabling/1/2/Parameter {available}',
                              selectors[control['index']]['conditions'])
                definition=self.defs[f'MatrixSelector{control["index"]}']
                label,=[child['componentData'] for child in definition['componentsData']
                        if child['componentData']['name']=='Selected option']
                self.assertGreaterEqual(label['data']['textStyle']['font']['height'],22)
        depth={child['componentData']['name']:child for child in self.defs['MatrixDepth']['componentsData']}
        slider,value=depth['Depth slider'],depth['Depth value']
        for child in (slider,value):
            x,y,width,height=map(int,child['bounds']['bounds'].split())
            self.assertLessEqual(x+width,amount_width)
            self.assertLessEqual(y+height,72)
        self.assertGreaterEqual(value['componentData']['data']['textStyle']['font']['height'],28)

    def test_native_tab_handles_fit_the_mpc_parameter_range(self):
        self._require_native_tabs()
        limit=mpc_graphics.NATIVE_MPC_PARAMETER_LIMIT
        self.assertEqual(limit,4096)
        aliases=self.native_aliases
        storage_only={index for index,parameter in enumerate(self.params) if parameter.get('nativeStorageOnly')}
        required_storage={'effects.ti2DistortionQualityValid','effects.ti2DistortionQualityRaw'} | {
            f'ui.softKnob.customName.{slot}.{word}' for slot in range(3) for word in range(11)}
        required_storage.update(p['id'] for p in self.params if p['id'] in {
            'ti2ControlSmoothMode','ti2PatchVolumeControls','ti2PatchVolumeRaw'})
        self.assertTrue(required_storage <= {self.params[index]['id'] for index in storage_only})
        self.assertTrue(all(self.params[index].get('hostHidden') for index in storage_only))
        self.assertEqual(list(aliases),[index for index in range(limit,len(self.params))
                                      if index not in storage_only and self.params[index].get('nativeMpcAliasRequired',True)])
        self.assertEqual(len(aliases),len(set(aliases.values())))
        retired=set(mpc_graphics.bank_keys(1))|mpc_graphics.EQ_REPLACED_TABLE_HANDLES
        self.assertTrue(all(index<limit and (self.params[index]['id'] in retired or
                        (self.params[index].get('retired') and not self.params[index].get('reserveHostSlot')))
                            for index in aliases.values()))
        used={int(match) for _,value in self.sdk_validation.walk(self.native_tui) if isinstance(value,str)
              for match in re.findall(r'\bParameter (\d+)\b',value)}
        self.assertTrue(used)
        self.assertLess(max(used),limit)
        for layout in self.native_qlinks['Screen Mode Q-Links']['map']:
            self.assertTrue(all(-1<=index<limit for index in layout['Q-Links'].values()))
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        for key in ('source0.algorithm','ui.choice.source0.algorithm.open','visual.curve.wave.0.end',
                    'oscillator3Mode','ui.choice.oscillator3Mode.open',
                    'visual.filter0.available','filterCutoffLink','visual.filter.frame'):
            self.assertIn(aliases[byid[key]],used,key)
        self.assertNotIn(aliases[byid['visual.filter.preview']],used)
        for bank in range(2):
            for channel in range(2):
                for point in mpc_graphics.NATIVE_FILTER_PREVIEW_PARAMETER_POINTS:
                    key=mpc_graphics.native_filter_preview_key(bank,channel,point)
                    self.assertEqual(aliases.get(byid[key],byid[key]) in used,
                                     point in mpc_graphics.NATIVE_FILTER_PREVIEW_POINTS,key)
        for osc in range(3):
            keys=[mpc_graphics.native_table_reference_key(osc,layer,point)
                  for layer in range(mpc_graphics.NATIVE_TABLE_REFERENCE_LAYERS)
                  for point in range(mpc_graphics.NATIVE_TABLE_REFERENCE_POINTS)]
            keys.append(mpc_graphics.native_table_focus_depth_key(osc))
            keys.extend(mpc_graphics.native_table_key(osc,mpc_graphics.NATIVE_TABLE_LAYERS,point)
                        for point in range(0,mpc_graphics.NATIVE_TABLE_POINTS,
                                           mpc_native_table_surface.OSC_EDITOR.active_stride))
            for key in keys:
                index=byid[key]
                self.assertEqual(aliases.get(index,index) in used,osc<2,key)

    def test_native_tab_osc3_knobs_have_passive_off_and_slave_faces(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}
        selector=f'Parameter {byid["oscillator3Mode"]}'
        pages={page['title']:page for page in self.layout}
        for title,keys in (
            (NATIVE_OSC_PAGES[2],('source2.classic.shape','source2.classic.waveOrWidth',
                                 'oscillator3Semitones','oscillator3DetuneCents')),
            (NATIVE_OSC_PAGES[1],('oscillator3Level',)),
        ):
            roots=self._page_tab(pages[title])['componentDefinition']['componentsData']
            for key in keys:
                with self.subTest(control=key):
                    index=byid[key]
                    binding=[{'key':'Data','value':f'Parameter {index}'}]
                    instances=[node for node in roots if node['handle remapping']['map']==binding]
                    active,=[node for node in instances if node['componentData']['type'].startswith(f'p{index}-')]
                    inactive=[node for node in instances if node['componentData']['type'].startswith('InactiveKnob-')]
                    self.assertEqual(len(inactive),1,'The knob has one passive copy for both Off and Slave')
                    inactive=inactive[0]
                    self.assertEqual(inactive['bounds']['bounds'],active['bounds']['bounds'])
                    self.assertEqual(active['bounds']['additionalInvalidatingHandles'],
                                     [f'IndexedEnabling/2/3/{selector}'])
                    self.assertEqual(inactive['bounds']['additionalInvalidatingHandles'],
                                     [f'RangedEnabling/0/1/3/{selector}'])
                    self.assertEqual(active['bounds']['acceptsHWFocus'],'Yes')
                    self.assertEqual(inactive['bounds']['acceptsHWFocus'],'No')
                    definition=self.defs[inactive['componentData']['type']]
                    self.assertEqual(definition['actions'],[])
                    self.assertTrue(definition['ignoreMousePresses'])
                    children=definition['componentsData']
                    self.assertTrue(all(node['bounds']['acceptsHWFocus']=='No' for node in children))
                    self.assertEqual({node['componentData']['type'] for node in children},{'Image','Label'})
                    dial,=[node for node in children if node['componentData']['type']=='Image']
                    live_dial,=[node for node in self.defs[active['componentData']['type']]['componentsData']
                                if node['componentData']['type']=='Knob']
                    self.assertEqual(dial['bounds']['bounds'],live_dial['bounds']['bounds'])
                    asset=dial['componentData']['data']
                    self.assertEqual((asset['imageType'],asset['handleName']),('FilmStrip','Data'))
                    _,_,width,height=map(int,dial['bounds']['bounds'].split())
                    with Image.open(PROJECT/'skins'/asset['image']) as strip:
                        self.assertEqual(strip.size,(width,height*asset['numFrames']))
                    labels=[node['componentData']['data'] for node in children if node['componentData']['type']=='Label']
                    self.assertTrue(all(label['textStyle']['colour']=='ff989da7' for label in labels))
                    value,=[label for label in labels if label['type']=='Value']
                    self.assertTrue(value['handleName'].endswith(f'Parameter {index}'))

    def test_native_tab_oscillator_interpolation_has_only_continuous_knobs(self):
        self._require_native_tabs()
        from mpc_source_grid import tuning_keys
        byid={p['id']:i for i,p in enumerate(self.params)}
        switches={byid[f'wavetable{osc}.interpolate'] for osc in range(3)}
        sharpness={byid[f'wavetable{osc}.sharpness'] for osc in range(3)}
        # Centers relative to the plot's left edge, in mode order 2 through 7.
        centers_by_oscillator=(
            ((290,), (290,), (277.75,), (435,), (277.75,), (435,)),
            ((217.5,362.5), (145,435), (181,386.25), (290,435), (181,386.25), (290,435)),
        )
        for page in (p for p in self.layout if p['section']=='OSC'):
            self.assertFalse(switches & {slot['index'] for slot in page['slots']})
            if page.get('native_hidden'):continue
            nodes=self._graphic_children(self._page_tab(page)['componentDefinition']['componentsData'])
            self.assertFalse(any(remap['value'] in {f'Parameter {index}' for index in switches}
                                 for node in nodes for remap in node.get('handle remapping',{}).get('map',[])))
            for osc in page.get('source_ids',[]):
                slots=[slot for slot in page['slots'] if slot['index'] in sharpness and slot.get('source')==osc]
                if osc==2:
                    self.assertFalse(slots)
                    continue
                index=byid[f'wavetable{osc}.sharpness']
                self.assertCountEqual([(slot['index'],slot['family'],slot['style']) for slot in slots],
                                      [(index,mode,'sourceRow') for mode in range(2,8)])
                self.assertTrue(all(slot['caption']=='INTERP' for slot in slots))
                tuning=tuple(byid[key] for key in tuning_keys(osc))
                backdrop,=(node for node in self._page_tab(page)['componentDefinition']['componentsData']
                           if node['componentData']['name']==f'Source {osc+1} waveform backdrop')
                plot_left=int(backdrop['bounds']['bounds'].split()[0])
                upper_geometry={}
                for mode in range(2,8):
                    knobs=[slot for slot in page['slots'] if slot.get('source')==osc and
                           slot.get('family')==mode and slot['style']=='sourceRow']
                    lower_y=max(slot['y'] for slot in knobs)
                    upper=[slot for slot in knobs if slot['y']<lower_y]
                    lower=[slot for slot in knobs if slot['y']==lower_y]
                    expected_lower=set(tuning) | ({byid[f'grain{osc}.detune']} if mode in (5,7) else set())
                    self.assertEqual({slot['index'] for slot in lower},expected_lower)
                    self.assertLessEqual(max(slot['y']+slot['h'] for slot in upper),lower_y)
                    lower_by_index={slot['index']:slot for slot in lower}
                    for target,expected in zip(tuning,centers_by_oscillator[osc][mode-2],strict=True):
                        slot=lower_by_index[target]
                        self.assertAlmostEqual(slot['x']+slot['w']/2-plot_left,expected,delta=.5)
                    upper_geometry[mode]=[(slot['x'],slot['y'],slot['w'],slot['h']) for slot in upper]
                self.assertEqual(len(upper_geometry[3]),4)
                for mode in (5,7):
                    self.assertEqual(upper_geometry[mode],upper_geometry[3])
                for mode,key in ((3,f'wavePWM{osc}.detune'),(5,f'grain{osc}.detune'),(7,f'grain{osc}.detune')):
                    mode_slots={slot['index']:slot for slot in page['slots']
                                if slot.get('source')==osc and slot.get('family')==mode}
                    detune=mode_slots[byid[key]]
                    self.assertEqual(detune['caption'],'DETUNE')
                    if osc==1:
                        fine=mode_slots[byid['detuneCents']]
                        self.assertEqual(fine['caption'],'FINE TUNE')
                        self.assertNotEqual((detune['x'],detune['y']),(fine['x'],fine['y']))
                roots=self._page_tab(page)['componentDefinition']['componentsData']
                knobs=[node for node in roots if node['componentData']['type'].startswith(f'p{index}-sourceRow')]
                active_modes=[]
                for knob in knobs:
                    gate,=knob['bounds']['additionalInvalidatingHandles']
                    selector=byid[f'source{osc}.algorithm']
                    indexed=re.fullmatch(rf'IndexedEnabling/(\d+)/8/Parameter {selector}',gate)
                    if indexed:
                        active_modes.append(int(indexed[1]))
                    else:
                        ranged=re.fullmatch(rf'RangedEnabling/(\d+)/(\d+)/8/Parameter {selector}',gate)
                        self.assertIsNotNone(ranged,gate)
                        low,high=map(int,ranged.groups())
                        active_modes.extend(range(low,high+1))
                    kind=knob['componentData']['type']
                    self.assertEqual(sum(child['componentData']['type']=='Knob'
                                         for child in self.defs[kind]['componentsData']),1)
                self.assertCountEqual(active_modes,range(2,8))

    def test_native_tab_classic_shape_icons_use_closed_paths(self):
        self._require_native_tabs()
        from mpc_source_grid import mode_id

        byid = {parameter['id']: index for index, parameter in enumerate(self.params)}
        for osc, classic, count in ((0, 0, 8), (1, 0, 8), (2, 2, 3)):
            with self.subTest(oscillator=osc + 1):
                page = next(page for page in self.layout if osc in page.get('source_ids', []))
                nodes = self._page_tab(page)['componentDefinition']['componentsData']
                gate = f'IndexedEnabling/{classic}/{count}/Parameter {byid[mode_id(osc)]}'
                icons = [node for node in nodes
                         if node['componentData']['name'].endswith(' endpoint')
                         and gate in node['bounds'].get('additionalInvalidatingHandles', [])]
                self.assertCountEqual([node['componentData']['name'] for node in icons],
                                      ['Classic spectral endpoint', 'Classic sawtooth endpoint',
                                       'Classic pulse endpoint'])
                shape, = (node for node in nodes if '-classicShape-' in node['componentData']['type']
                          and gate in node['bounds'].get('additionalInvalidatingHandles', []))
                shape_x, shape_y, shape_width, shape_height = map(int, shape['bounds']['bounds'].split())
                children = self.defs[shape['componentData']['type']]['componentsData']
                dial, = (child for child in children if child['componentData']['type'] == 'Knob')
                dx, dy, diameter, _ = map(int, dial['bounds']['bounds'].split())
                mid_x, mid_y = shape_x + dx + diameter / 2, shape_y + dy + diameter / 2
                radius = diameter / 2 + 16
                centres = []
                paths = set()
                for icon in icons:
                    component = icon['componentData']
                    self.assertEqual(component['type'], 'Path')
                    data = component['data']
                    self.assertIs(data['drawPath'], False)
                    self.assertEqual(data['path'], '')
                    path = re.search(r"^Fixed/.* displayString '(m .+ z)'", data['handleName'])
                    self.assertIsNotNone(path)
                    paths.add(path[1])
                    bounds = icon['bounds']
                    x, y, w, h = map(int, bounds['bounds'].split())
                    self.assertEqual((w, h), (24, 16))
                    self.assertTrue(shape_x <= x and x+w <= shape_x+shape_width)
                    self.assertTrue(shape_y <= y and y+h <= shape_y+shape_height)
                    centre = x+w/2, y+h/2
                    self.assertAlmostEqual(math.dist(centre, (mid_x, mid_y)), radius, delta=0.75)
                    nearest = max(x, min(mid_x, x+w)), max(y, min(mid_y, y+h))
                    self.assertGreater(math.dist(nearest, (mid_x, mid_y)), diameter / 2)
                    for previous in centres:
                        self.assertAlmostEqual(math.dist(centre, previous), radius * math.sqrt(3), delta=1.5)
                    centres.append(centre)
                    self.assertEqual(bounds['additionalInvalidatingHandles'], [gate])
                    self.assertEqual(bounds['acceptsHWFocus'], 'No')
                    self.assertEqual(icon['handle remapping']['map'], [])
                self.assertEqual(len(paths), 3)

    def test_native_tab_oscillator_knobs_bind_directly_in_every_mode(self):
        self._require_native_tabs()
        import mpc_source_grid
        import mpc_source_panels
        byid={p['id']:i for i,p in enumerate(self.params)}
        more=f'IndexedEnabling/0/2/Parameter {byid["ui.osc.details"]}'
        algorithms=tuple(f'/Parameter {byid[mpc_source_grid.mode_id(osc)]}' for osc in range(3))
        for osc,algorithm in enumerate(algorithms):
            page=next(page for page in self.layout if osc in page.get('source_ids',[]))
            nodes=self._page_tab(page)['componentDefinition']['componentsData']
            count=3 if osc==2 else 8
            mode_geometry=((2,0),) if osc==2 else ((mode,mode) for mode in range(count))
            geometry={}
            for mode,shape in mode_geometry:
                controls=mpc_source_panels.native_source_control_layout(osc,shape,compact=osc==2)
                bounds=mpc_source_panels.source_control_bounds(
                    osc,shape,controls,paired=osc<2,combined=osc==2,native=True)
                geometry[mode]=[(byid[key],style,*area)
                                for (key,_,style,_,_),area in zip(controls,bounds,strict=True)]
            indices={control[0] for controls in geometry.values() for control in controls}
            backdrop,=[node for node in nodes if node['componentData']['name']==f'Source {osc+1} waveform backdrop']
            plot_x,plot_y,plot_width,plot_height=map(int,backdrop['bounds']['bounds'].split())
            bindings=[]
            dial_centers={}
            for node in nodes:
                kind=node['componentData']['type']
                self.assertFalse(kind.endswith('-sharedKnob'))
                match=re.match(r'^p(\d+)-(sourceRow|classicShape|classicDual)(?:-|$)',kind)
                if not match:
                    continue
                index=int(match[1]);style=match[2]
                if index not in indices:
                    continue
                self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
                x,y,w,h=map(int,node['bounds']['bounds'].split())
                if osc==2:
                    self.assertLessEqual(x+w,824)
                    self.assertLessEqual(y+h,mpc_source_panels.OSC3_PANEL_BOTTOM)
                    self.assertGreaterEqual(y,plot_y+plot_height)
                else:
                    self.assertGreaterEqual(x,plot_x)
                    self.assertLessEqual(x+w,plot_x+plot_width)
                    self.assertGreaterEqual(y,plot_y+plot_height)
                    self.assertLessEqual(y+h,620)
                visibility=node['bounds'].get('additionalInvalidatingHandles',[])
                self.assertNotIn(more,visibility)
                gates=[gate for gate in visibility if gate.endswith(algorithms)]
                self.assertTrue(all(gate.endswith(algorithm) for gate in gates))
                self.assertLessEqual(len(gates),1)
                minimum,maximum=0,count-1
                if gates:
                    indexed=re.fullmatch(rf'IndexedEnabling/(\d+)/{count}/Parameter \d+',gates[0])
                    if indexed:
                        minimum=maximum=int(indexed[1])
                    else:
                        ranged=re.fullmatch(rf'RangedEnabling/(\d+)/(\d+)/{count}/Parameter \d+',gates[0])
                        self.assertIsNotNone(ranged,gates[0])
                        minimum,maximum=map(int,ranged.groups())
                children=self.defs[kind]['componentsData']
                self._assert_source_control_children_fit(children,w,h)
                dial,=[child for child in children if child['componentData']['type']=='Knob']
                data=dial['componentData']['data']
                self.assertEqual((data['knobType'],data['handleName']),('GenericNoLabel','Data'))
                dial_x,_,dial_width,dial_height=map(int,dial['bounds']['bounds'].split())
                self.assertEqual(dial_width,dial_height)
                self.assertGreaterEqual(dial_width,91 if osc==2 else 83)
                labels=[node['componentData']['data'] for node in self._native_leaves(children)
                        if node['componentData']['type']=='Label']
                value,=[label for label in labels if label['type']=='Value']
                self.assertGreaterEqual(int(value['textStyle']['font']['height']),22)
                captions=[label for label in labels if label['type']=='Text']
                if style!='classicShape':
                    self.assertTrue(captions)
                self.assertTrue(all(int(label['textStyle']['font']['height'])>=19 for label in captions))
                if style=='classicDual':
                    region=byid[f'source{osc}.classic.pulseRegion']
                    captions={child['componentData']['data']['text']:child['bounds']['additionalInvalidatingHandles']
                              for child in children if child['componentData']['name'].startswith('name ')}
                    self.assertEqual(captions,{title:[f'IndexedEnabling/{state}/2/Parameter {region}']
                                               for state,title in enumerate(('WAVE TYPE','PULSE WIDTH'))})
                bindings.append((index,style,x,y,w,h,minimum,maximum))
                dial_centers[(index,style,x,y,w,h)]=x+dial_x+dial_width/2
            if osc<2:
                position=byid[f'wavetable{osc}.position']
                mounts=[node for node in nodes
                        if node['componentData']['type'].startswith(f'p{position}-sourceRow')]
                self.assertEqual(len(mounts),2)
                self.assertCountEqual([node['bounds']['additionalInvalidatingHandles'] for node in mounts],
                                      [[f'IndexedEnabling/2/8{algorithm}'],[f'RangedEnabling/3/7/8{algorithm}']])
                expanded,=(node for node in mounts if node['bounds']['additionalInvalidatingHandles']
                           ==[f'RangedEnabling/3/7/8{algorithm}'])
                self.assertEqual(expanded['bounds']['bounds'],f'{plot_x+4} {plot_y+plot_height+4} 137 134')
                self.assertTrue(all(node['bounds']['acceptsHWFocus']=='Yes' for node in mounts))
                kind,={node['componentData']['type'] for node in mounts}
                qlink=byid[mpc_source_panels.osc_link_id(osc,1)]
                actions=self.defs[kind]['actions']
                self.assertEqual([(action['onAction'],action['handleName']) for action in actions
                                  if action['handler']=='Q-Link'],[('Mouse Down',f'Parameter {qlink}')])
            for mode in range(count):
                with self.subTest(oscillator=osc+1,mode=mode):
                    active=[slot[:6] for slot in bindings if slot[-2]<=mode<=slot[-1]]
                    if osc<2 and mode==2:
                        pos,=(dial_centers[slot] for slot in active if slot[0]==position)
                        interp,=(dial_centers[slot] for slot in active if slot[0]==byid[f'wavetable{osc}.sharpness'])
                        self.assertEqual(pos-plot_x,plot_x+plot_width-interp,
                                         'Position and Interp are equally inset from opposite panel edges')
                    slots=[tuple(slot[field] for field in ('index','style','x','y','w','h'))
                           for slot in page['slots'] if slot.get('source')==osc and slot.get('family')==mode
                           and slot['index'] in indices]
                    self.assertCountEqual(active,geometry.get(mode,[]))
                    rows={}
                    for _,_,x,y,w,h in active:
                        rows.setdefault(y,[]).append((x,w))
                    for y,row in rows.items():
                        if osc<2 and mode>=2 and (mode==2 or y==max(rows)):
                            continue  # These rows follow dial centers instead of the control bounds.
                        right=plot_x+plot_width
                        self.assertLessEqual(abs(min(x for x,_ in row)-plot_x-
                                                 (right-max(x+w for x,w in row))),1)

                    self.assertCountEqual(active,slots)
                    for index,(_,_,x,y,w,h) in enumerate(active):
                        for _,_,other_x,other_y,other_w,other_h in active[index+1:]:
                            self.assertTrue(x+w<=other_x or other_x+other_w<=x or
                                            y+h<=other_y or other_y+other_h<=y)

    def test_native_tab_filter_common_controls_between_filters(self):
        self._require_native_tabs()
        pages={page['title']:page for page in self.layout}
        primary,common=(pages[title] for title in ('DUAL FILTERS','FILTER COMMON'))
        self.assertEqual((primary['section'],primary['function_key'],primary['subtab'],primary['page_id']),
                         ('FILTER',2,0,6))
        self.assertEqual((common['kind'],common['native_hidden'],common['page_id']),('reserved',True,7))
        self.assertEqual(common['slots'],[])
        self.assertFalse(primary.get('has_more',False))
        tab,=[tab for tab in self.logical_pages if tab['fnKeyIndex']==2]
        self.assertEqual((tab['tabName'],tab['fnKeySubIndex']),('FILTER',0))
        self.assertEqual(self._page_tab(primary),tab)
        self.assertEqual(tab['qlinkBoundsData'],[])
        root=tab['componentDefinition']['componentsData']
        self.assertFalse(any(node['componentData']['type'].startswith('FilterSettingsState')
                             or node['componentData']['name'] in ('MORE  >','PER-FILTER','ROUTING / VOICE','ENVELOPE / LEGACY')
                             for node in root))

        groups=mpc_filter_panels.GROUPS
        self.assertTrue(mpc_filter_panels.LEGACY_FIELDS.isdisjoint(
            self.params[slot['index']]['id'] for slot in primary['slots']))
        visible={self.params[slot['index']]['id'] for slot in primary['slots']}
        self.assertTrue({pair[0] for pair in groups[0] if pair and not pair[0].endswith('EnvelopePositive')}<=visible)
        for number,identity in enumerate(mpc_filter_panels.FILTER_ENVELOPE_AMOUNT_CONTROLS,1):
            self.assertNotIn(f'filter{number}EnvelopePositive',visible)
            self.assertNotIn(f'filter{number}EnvelopeOctaves',visible)
            amounts=[slot for slot in primary['slots'] if self.params[slot['index']]['id']==identity]
            self.assertEqual(len(amounts),2 if number==1 else 1)
            for amount in amounts:
                self.assertEqual((amount['caption'],amount['filter']),('ENV AMOUNT',number-1))
                self.assertEqual([self.params[index]['id'] for index in amount['targets']],
                                 [f'filter{number}EnvelopeOctaves',f'filter{number}EnvelopePositive'])
                dial,=[node['componentData']['data'] for node in self._control_definition(primary,amount)['componentsData']
                       if node['componentData']['type']=='Knob']
                self.assertEqual(dial['polarity'],'BiPolar')
        self.assertTrue({identity for identity,_ in groups[2][:4]}
                        <= {self.params[slot['index']]['id'] for slot in pages['AMP / FILTER ENVELOPES']['slots']})

        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        cutoff_link,=[slot for slot in primary['slots'] if slot['index']==byid['filterCutoffLink']]
        self.assertEqual((cutoff_link['style'],cutoff_link['caption']),('filterLink','Link'))
        self.assertNotIn('filter',cutoff_link)
        link_control=self._control_definition(primary,cutoff_link)
        switch,=[node['componentData']['data'] for node in link_control['componentsData']
                  if node['componentData']['type']=='Button']
        from mpc_extra_panels import FX_SWITCH_OFF, FX_SWITCH_ON
        self.assertEqual((switch['onImage'],switch['offImage'],switch['buttonId'],switch['numButtonsInGroup'],
                          switch['handleName']),(FX_SWITCH_ON,FX_SWITCH_OFF,1,1,'Data'))
        self.assertEqual([(action['onAction'],action['handler'],action['handleName'])
                          for action in link_control['actions']],[('Enter Pressed','Toggle Switch','Data')])
        self.assertFalse(any(node['componentData']['type']==f'ChoicePanel{byid["filterCutoffLink"]}' for node in root))
        left,top,width,height=mpc_filter_panels.COMMON_PANEL
        center=[slot for slot in primary['slots'] if left<=slot['x']<left+width]
        self.assertEqual([(self.params[slot['index']]['id'],slot['caption']) for slot in center],
                         [('filterBalance','Balance'),('filterSaturation','Saturation'),
                          ('filterRouting','Routing'),('filterKeytrackBase','Keyfollow Base'),('filterCutoffLink','Link')])
        lower_edge=top
        for slot in center:
            self.assertLessEqual(slot['x']+slot['w'],left+width)
            self.assertGreaterEqual(slot['y'],lower_edge)
            lower_edge=slot['y']+slot['h']
            index=slot['index']
            definition=self._control_definition(primary,slot)
            name,=[node['componentData']['data'] for node in definition['componentsData']
                   if node['componentData']['name']=='name']
            self.assertEqual(name['text'],slot['caption'])
            if slot['style']=='filterChoice':
                identity=self.params[index]['id']
                opened=f'Parameter {byid[f"ui.choice.{identity}.open"]}'
                actions=definition['actions']
                self.assertTrue(any(action['onAction']=='Mouse Down' and action['handleName']==opened
                                    for action in actions))
                self.assertFalse(any(action['handler']=='Q-Link' for action in actions))
                self.assertEqual(sum(node['componentData']['type']==f'ChoicePanel{index}' for node in root),1)
            elif slot['style']=='filterDetail':
                dial,=[node['componentData']['data'] for node in definition['componentsData']
                       if node['componentData']['type']=='Knob']
                if index==byid['filterBalance']:
                    param=self.params[index]
                    self.assertEqual((param['min'],param['default'],param['max'],param['scale'],param['unit']),
                                     (0,50,100,.01,''))
                    self.assertEqual(dial['polarity'],'BiPolar')
                    self.assertTrue(any(action['additionalData']=='knob bipolar' for action in definition['actions']))
                    readout,=[node['componentData']['data'] for node in definition['componentsData']
                              if node['componentData']['name']=='value']
                    self.assertEqual((readout['type'],readout['handleName']),('Value',f'Parameter {index}'))
                    from build_mpc_skin import value
                    for percent,label in ((0,'-64'),(50,'0'),(100*64/127,'0'),(100,'+63')):
                        self.assertEqual(value(dict(param,default=percent)),label)
                else:self.assertEqual(dial['polarity'],'UniPolar')
        self.assertLessEqual(lower_edge,top+height)
        for slot in primary['slots']:
            if slot not in center:
                self.assertTrue(slot['x']+slot['w']<=left or slot['x']>=left+width)
        expected=['filter1KeyTracking','filter2KeyTracking','filter1VelocityEnvelope','filter2VelocityEnvelope',
                  *mpc_filter_panels.FILTER_ENVELOPE_AMOUNT_CONTROLS,'filter1VelocityResonance','filter2VelocityResonance',
                  'resonanceQ','resonance2Q','filterBalance','filterKeytrackBase',
                  'cutoffHz','ui.filter2.cutoffOrOffset','ui.choice.filter1Mode.cursor','ui.choice.filter2Mode.cursor']
        self.assertEqual(self._native_screen_qlinks(tab),
                         {f'Q-Link {slot}':byid[identity] for slot,identity in enumerate(expected,1)})

    def test_native_tab_screen_q_links_cover_visible_oscillator_controls(self):
        self._require_native_tabs()
        import itertools
        import mpc_source_grid
        import mpc_source_panels
        routes={identity:(selector,targets,require_zero,inactive)
                for identity,selector,_,targets,require_zero,inactive in
                mpc_source_panels.native_q_link_routes()}

        def resolve(page,selection):
            names=[]
            for canonical in self._native_screen_qlinks(self._page_tab(page)).values():
                if canonical<0:continue
                identity=self.params[canonical]['id']
                if identity in routes:
                    selector,targets,require_zero,inactive=routes[identity]
                    mode=inactive if require_zero and selection[require_zero]!=0 else selection[selector]
                    if targets[mode]:names.append(targets[mode][0])
                else:names.append(identity)
            return names

        pages={page['title']:page for page in self.layout}
        paired=pages[NATIVE_OSC_PAGES[0]]
        for osc1,osc2 in itertools.product(range(8),repeat=2):
            visible=[self.params[slot['index']]['id'] for slot in paired['slots']
                     if slot.get('family') in (None,(osc1,osc2)[slot['source']])]
            self.assertNotIn('ti2WaveFmAmount',visible)
            self.assertNotIn('source1.wavetable.fmMode',visible)
            if osc2 in (5,7):visible.remove('grain1.detune')
            self.assertCountEqual(resolve(paired,{'source0.algorithm':osc1,'source1.algorithm':osc2}),
                                  visible,(osc1,osc2))
        third=pages[NATIVE_OSC_PAGES[2]]
        for mode in range(3):
            visible=[self.params[slot['index']]['id'] for slot in third['slots']
                     if slot.get('family') in (None,mode)]
            self.assertCountEqual(resolve(third,{mpc_source_grid.mode_id(2):mode}),visible,mode)
        common=pages[NATIVE_OSC_PAGES[1]]
        for osc1,osc2,osc3 in itertools.product(range(8),range(8),range(3)):
            visible=[]
            for slot in common['slots']:
                identity=self.params[slot['index']]['id']
                modes=slot.get('osc2_modes')
                if modes and not modes[0]<=osc2<=modes[1]:continue
                if identity=='oscillator3Level' and osc3!=2:continue
                if identity=='subWaveform' and osc1!=0:continue
                visible.append(identity)
            self.assertCountEqual(resolve(common,{'source0.algorithm':osc1,'source1.algorithm':osc2,
                                                  'oscillator3Mode':osc3}),visible,(osc1,osc2,osc3))

    def test_native_tab_filter_link_selects_direct_cutoff_or_offset(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(page for page in self.layout if page['kind']=='filterpanels')
        nodes=self._page_tab(page)['componentDefinition']['componentsData']
        for channel,identity in enumerate(('resonanceQ','resonance2Q')):
            index=byid[identity]
            resonance=next(slot for slot in page['slots'] if slot['index']==index)
            self.assertEqual(resonance['caption'],'RES')
            self.assertEqual(self.params[index]['unit'],'Q')
            definition=self._control_definition(page,resonance)
            value=next(child for child in definition['componentsData'] if child['componentData']['name']=='value')
            self.assertEqual(value['componentData']['data']['handleName'],f'WithSuffix[ Q]/Parameter {index}')
            effective=byid[f'visual.filter{channel}.q']
            readout=next(n for n in nodes if n['componentData']['name']=='Effective q'
                         and {'key':'Data','value':f'Parameter {effective}'} in n['handle remapping']['map'])
            self.assertEqual(readout['bounds']['acceptsHWFocus'],'No')
            self.assertTrue(self.params[effective]['readonly'])
        states={slot['link_state']:slot for slot in page['slots']
                if slot.get('filter')==1 and slot.get('link_state') is not None}
        self.assertEqual(set(states),{0,1})
        for linked,key,title in ((0,'cutoff2Hz','CUTOFF'),(1,'filter1.graph.offset','OFFSET')):
            with self.subTest(linked=linked):
                slot=states[linked];index=byid[key]
                self.assertEqual(slot['index'],index)
                self.assertNotIn('component_index',slot)
                bounds=' '.join(str(slot[axis]) for axis in ('x','y','w','h'))
                handle={'key':'Data','value':f'Parameter {index}'}
                matches=[node for node in nodes if node['bounds']['bounds']==bounds
                         and handle in node.get('handle remapping',{}).get('map',[])]
                self.assertEqual(len(matches),1)
                node=matches[0]
                gates=node['bounds']['additionalInvalidatingHandles']
                link=f'/Parameter {byid["filterCutoffLink"]}'
                self.assertEqual([gate for gate in gates if gate.endswith(link)],
                                 [f'IndexedEnabling/{linked}/2'+link])
                children=[child['componentData'] for child in self.defs[node['componentData']['type']]['componentsData']]
                self.assertEqual([child['data']['text'] for child in children if child['name']=='name'],[title])
                self.assertEqual([child['data']['handleName'] for child in children if child['type']=='Knob'],['Data'])

    def test_native_tab_filter_rows_use_available_controls_and_space(self):
        self._require_native_tabs()
        from itertools import product
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(p for p in self.layout if p['kind']=='filterpanels')
        nodes=self._page_tab(page)['componentDefinition']['componentsData']
        control_slots=[s for s in page['slots'] if s['style']=='filterDetail' and 'filter' in s]
        _,plot_top,_,plot_height=mpc_filter_panels.detail_plot_bounds(0,native_tabs=True)
        self.assertLess(plot_height,mpc_filter_panels.DETAIL_PLOT_HEIGHT)
        for slot in control_slots:
            channel=slot['filter']
            bounds=' '.join(str(slot[key]) for key in ('x','y','w','h'))
            handle={'key':'Data','value':f"Parameter {slot['index']}"}
            gates=[mpc_filter_panels.mode_gate(channel,slot['filter_modes'],byid)]
            if slot['link_state'] is not None:
                gates.append(f'IndexedEnabling/{slot["link_state"]}/2/Parameter {byid["filterCutoffLink"]}')
            if slot.get('linked_driver'):
                gates.append(mpc_filter_panels.mode_gate(1,mpc_filter_panels.ACTIVE_MODES,byid))
            matching=[node for node in nodes if node['bounds']['bounds']==bounds and
                      handle in node.get('handle remapping',{}).get('map',[]) and
                      set(node['bounds'].get('additionalInvalidatingHandles',[]))==set(gates)]
            self.assertEqual(len(matching),1,(slot,gates))
            self.assertGreaterEqual(slot['y'],plot_top+plot_height+36)
            definition=self.defs[matching[0]['componentData']['type']]
            dial,=[child for child in definition['componentsData'] if child['componentData']['type']=='Knob']
            _,_,width,height=map(int,dial['bounds']['bounds'].split())
            self.assertEqual(width,height)
            self.assertGreaterEqual(width,100)
            caption=next(child for child in definition['componentsData'] if child['componentData']['name']=='name')
            self.assertEqual(caption['componentData']['data']['text'],slot['caption'])
            self.assertGreater(caption['componentData']['data']['textStyle']['font']['height'],14)
        for mode1,mode2,linked in product(range(11),range(7),range(2)):
            modes=(mode1,mode2)
            for channel,mode in enumerate(modes):
                visible=[s for s in control_slots if s['filter']==channel and mode in s['filter_modes']
                         and s['link_state'] in (None,linked)
                         and (not s.get('linked_driver') or mode2!=mpc_filter_panels.BYPASS)]
                number=channel+1
                cutoff=('filter1.graph.offset' if linked else 'cutoff2Hz') if channel else 'cutoffHz'
                if mode==mpc_filter_panels.BYPASS:
                    expected=['cutoffHz'] if not channel and linked and mode2!=mpc_filter_panels.BYPASS else []
                else:
                    expected=[cutoff,'resonance2Q' if channel else 'resonanceQ',
                              mpc_filter_panels.FILTER_ENVELOPE_AMOUNT_CONTROLS[channel],
                              *(f'filter{number}{name}' for name in ('KeyTracking','VelocityEnvelope','VelocityResonance'))]
                    if not channel and mode in mpc_filter_panels.ANALOG_MODES:expected.append('oscillatorSectionGain')
                self.assertCountEqual([self.params[s['index']]['id'] for s in visible],expected,(mode1,mode2,linked))
                left=mpc_filter_panels.filter_panel_x(channel,native_tabs=True)
                knob_rows={}
                for slot in visible:
                    if slot['style']=='filterDetail':knob_rows.setdefault(slot['y'],[]).append(slot)
                for row in knob_rows.values():
                    row.sort(key=lambda slot:slot['x'])
                    self.assertLessEqual(len(row),4)
                    self.assertAlmostEqual(row[0]['x']+row[-1]['x']+row[-1]['w'],
                                           2*left+mpc_filter_panels.NATIVE_PANEL_WIDTH,delta=1)
                    self.assertTrue(all(a['x']+a['w']<=b['x'] for a,b in zip(row,row[1:])))

    def test_native_tab_source_filter_and_lfo_graphs_are_automatic(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}
        detail_points=mpc_graphics.filter_sample_points(True)
        self.assertEqual(detail_points[:133],tuple(range(0,265,2)))
        self.assertEqual(detail_points[132:],tuple(range(264,289)))
        preview_points=mpc_graphics.NATIVE_FILTER_PREVIEW_POINTS
        self.assertEqual(preview_points,(*range(0,216,12),*range(216,289,6)))
        self.assertLess(set(range(0,289,12)),set(preview_points))
        self.assertLess(set(preview_points),set(detail_points))
        filter_layers=[(None,'','',detail_points,52),
                       (0,'PreviewA',' preview A',preview_points,10),
                       (1,'PreviewB',' preview B',preview_points,10)]
        graph_pages={'PERFORMANCE':192,NATIVE_OSC_PAGES[0]:96,NATIVE_OSC_PAGES[2]:48,
                     'DUAL FILTERS':144,'LOW FREQUENCY OSCILLATORS':64}
        pages={page['title']:page for page in self.layout}
        for title,count in graph_pages.items():
            with self.subTest(page=title):
                page=pages[title]
                children=self._page_tab(page)['componentDefinition']['componentsData']
                self.assertFalse(any(node['componentData']['type'].startswith('NativeGraphRequest')
                                     for node in children))
                curves=[node for node in self._native_leaves(children)
                        if node['componentData']['type']=='Envelope' and node['componentData']['data']['envelopeType']=='Pitch'
                        and '_native_curve_cell' in node
                        and not node['componentData']['name'].startswith('Wavetable ')]
                self.assertEqual(len(curves),count)
                if title=='PERFORMANCE':
                    import mpc_main_panel as main
                    height=mpc_native_table_surface.MAIN_OVERVIEW.height
                    self.assertEqual(height,152)
                    self.assertEqual(main.PLOT_HEIGHT,58)
                    self.assertLess(215+height,main.PANEL_Y)
                    preview_open=f'IndexedEnabling/0/2/Parameter {byid["ui.presets.open"]}'
                    for node in curves:
                        name=node['componentData']['name']
                        match=re.fullmatch(r'Overview source (\d) scope (\d+) native envelope',name)
                        if match:
                            oscillator,point=map(int,match.groups())
                            self._assert_native_curve(node,self._curve_ids(mpc_graphics,'wave',oscillator-1,point,96))
                            self.assertEqual(node['_native_curve_cell']['bounds']['bounds'],
                                             f'{31+416*(oscillator-1)+4*point} 215 13 {height}')
                            if oscillator==3:
                                self.assertIn(f'RangedEnabling/1/2/3/Parameter {byid["oscillator3Mode"]}',
                                              node['bounds']['additionalInvalidatingHandles'])
                        else:
                            self.assertRegex(name,r'^Main Filter [12] curve \d+ native envelope$')
                            self._assert_native_curve(node,line_width=2)
                        self.assertIn(preview_open,node['bounds']['additionalInvalidatingHandles'])
                    frame=byid['visual.filter.frame']
                    for channel in range(2):
                        x=main.FILTER_X[channel]+10
                        for layer,bank in enumerate((None,0,1)):
                            kind=f'MainFilterResponse{channel}_{layer}'
                            plot=next(node for node in children if node['componentData']['type']==kind)
                            visible=mpc_filter_panels.response_viewport_height(main.PLOT_HEIGHT,main.FILTER_LINE_WIDTH)
                            self.assertEqual(plot['bounds']['bounds'],f'{x} {main.PLOT_Y} 241 {visible}')
                            self.assertIn(f'IndexedEnabling/{layer}/3/Parameter {frame}',
                                          plot['bounds']['additionalInvalidatingHandles'])
                            cells=self._native_leaves([plot])
                            self.assertEqual(len(cells),8)
                            for index,node in enumerate(cells):
                                first=36*index
                                if bank is None:
                                    expected=self._curve_ids(mpc_graphics,'filter',channel,first,288,12)
                                else:
                                    expected=[byid[mpc_graphics.native_filter_preview_key(bank,channel,point)]
                                              for point in range(first,first+37,12)]
                                self._assert_native_curve(node,expected,line_width=2)
                                self.assertEqual(node['_native_curve_cell']['bounds']['bounds'],
                                                 f'{x+30*index} {main.PLOT_Y} 31 {main.PLOT_HEIGHT}')
                    continue
                if title=='LOW FREQUENCY OSCILLATORS':
                    self.assertFalse(any(node['componentData']['type']=='XYPad' for node in children))
                    for channel in range(2):
                        identity=f'ui.lfo{channel}.waveform'
                        choices=self.params[byid[identity]]['choices']
                        self.assertEqual(choices[5:],['Sample & Glide']+[f'Spectral {n}' for n in range(3,65)])
                        self.assertEqual(self.params[byid[f'lfo{channel}.waveform']]['max'],4)
                        self.assertEqual(self.params[byid[f'ui.choice.{identity}.cursor']]['max'],67)
                        self.assertEqual(self.params[byid[f'ui.choice.{identity}.page']]['max'],6)
                        self.assertTrue(any(n['componentData']['type']==f'ChoicePanel{byid[identity]}' for n in children))
                        for point in range(0,96,3):
                            name=f'LFO {channel+1} line {point} native envelope'
                            node=next(node for node in curves if node['componentData']['name']==name)
                            self._assert_native_curve(node,self._curve_ids(mpc_graphics,'lfo',channel,point,96))
                            self.assertEqual(node['_native_curve_cell']['bounds']['bounds'],
                                             f'{37+628*channel+6*point} 142 19 192')
                            self.assertEqual(node['bounds'].get('additionalInvalidatingHandles',[]),[])
                    continue
                if page.get('source_ids'):
                    for osc in page['source_ids']:
                        backdrop,=[node for node in children if node['componentData']['name']==f'Source {osc+1} waveform backdrop']
                        plot_x,plot_y,plot_width,plot_height=map(int,backdrop['bounds']['bounds'].split())
                        if osc==2:
                            self.assertEqual((plot_x,plot_y,plot_width,plot_height),(36,136,776,212))
                        else:
                            self.assertEqual(plot_height,204)
                        step=8 if osc==2 else 6
                        left=plot_x+(plot_width-96*step)//2-1
                        source=[node for node in curves if node['componentData']['name'].startswith(f'Source {osc+1} scope ')]
                        for node,point in zip(source,mpc_native_curves.WAVEFORM_CELL_STARTS,strict=True):
                            self.assertEqual(node['componentData']['name'],f'Source {osc+1} scope {point} native envelope')
                            self._assert_native_curve(node,self._curve_ids(mpc_graphics,'wave',osc,point,96))
                            x,y,w,h=map(int,node['_native_curve_cell']['bounds']['bounds'].split())
                            self.assertEqual((x,y,w,h),(left+point*step,plot_y,3*step+1,plot_height))
                            self.assertLessEqual(x+w,plot_x+plot_width)
                            if osc==2:
                                self.assertIn(f'RangedEnabling/1/2/3/Parameter {byid["oscillator3Mode"]}',
                                              node['bounds']['additionalInvalidatingHandles'])
                    continue
                self.assertTrue(page['native_filter_curve'])
                self.assertFalse(any(node['componentData']['type']=='XYPad' for node in children))
                frame_index=byid['visual.filter.frame']
                frame=self.params[frame_index]
                self.assertEqual(frame['kind'],'choice')
                self.assertTrue(frame['readonly'])
                self.assertEqual((frame['min'],frame['max'],frame['default']),(0,2,0))
                self.assertEqual(frame['choices'],['Detail','Preview A','Preview B'])
                old_flag=byid['visual.filter.preview']
                bound_samples=set()
                for channel in range(2):
                    x,y,width,height=mpc_filter_panels.detail_plot_bounds(channel,native_tabs=True)
                    available=byid[f'visual.filter{channel}.available']
                    for layer,(bank,suffix,layer_label,points,cell_count) in enumerate(filter_layers):
                        kind=f'FilterResponse{suffix}{channel}'
                        plot=next(n for n in children if n['componentData']['type']==kind)
                        viewport=mpc_filter_panels.response_viewport_height(height,mpc_filter_panels.DETAIL_LINE_WIDTH)
                        self.assertEqual(plot['bounds']['bounds'],f'{x} {y} {width} {viewport}')
                        gates=plot['bounds']['additionalInvalidatingHandles']
                        self.assertIn(f'IndexedEnabling/1/2/Parameter {available}',gates)
                        self.assertEqual([gate for gate in gates if gate.endswith(f'/Parameter {frame_index}')],
                                         [f'IndexedEnabling/{layer}/3/Parameter {frame_index}'])
                        self.assertFalse(any(gate.endswith(f'/Parameter {old_flag}') for gate in gates))
                        plot_definition=self.defs[kind]
                        self.assertTrue(plot_definition['ignoreMousePresses'])
                        self.assertEqual(plot_definition['actions'],[])
                        layer_curves=[node for node in self._native_leaves([plot]) if node['componentData']['type']=='Envelope']
                        self.assertEqual(len(layer_curves),cell_count)
                        layer_samples=set()
                        last=x-1
                        layer_name=f'Filter {channel+1}{layer_label}'
                        for cell,curve in enumerate(layer_curves):
                            point=points[cell*3]
                            stride=points[cell*3+1]-point
                            self.assertEqual(curve['componentData']['name'],f'{layer_name} line {point} native envelope')
                            if bank is None:
                                expected=self._curve_ids(mpc_graphics,'filter',channel,point,mpc_graphics.FILTER_POINTS,stride)
                            else:
                                expected=[byid[mpc_graphics.native_filter_preview_key(bank,channel,sample)]
                                          for sample in points[cell*3:cell*3+4]]
                            self._assert_native_curve(curve,expected)
                            layer_samples.update(expected)
                            bounds=curve['_native_curve_cell']['bounds']['bounds']
                            left,top,span,cell_height=map(int,bounds.split())
                            self.assertEqual((left,top,cell_height),(last,y,height))
                            self.assertLessEqual(abs((left-x+1)-point*1.5),1.5)
                            last=left+span-1
                        self.assertEqual(last,x+431)  # End of the 432px axis, with the shared -1px origin.
                        self.assertEqual(len(layer_samples),len(points))
                        self.assertTrue(layer_samples.isdisjoint(bound_samples))
                        bound_samples.update(layer_samples)

    def test_native_tab_wavetable_stacks_share_readonly_samples_across_depth_views(self):
        self._require_native_tabs()
        byid={p['id']:index for index,p in enumerate(self.params)}
        reference_layers=mpc_graphics.NATIVE_TABLE_REFERENCE_LAYERS
        reference_points=mpc_graphics.NATIVE_TABLE_REFERENCE_POINTS
        active_layer=mpc_graphics.NATIVE_TABLE_LAYERS
        active_points=mpc_graphics.NATIVE_TABLE_POINTS
        self.assertEqual((reference_layers,reference_points,active_points),(17,7,25))
        self.assertEqual(mpc_native_table_surface.TABLE_PERIODS,2)
        self.assertLessEqual(reference_layers*reference_points,active_layer*active_points)
        raw_defs={item['key']:item['value'] for item in self.native_tui['componentDefinitions']['localComponentDefinitions']}
        browser=f'IndexedEnabling/0/2/Parameter {byid["ui.presets.open"]}'
        overview=next(page for page in self.layout if page.get('main_overview'))
        self.assertTrue(overview['native_overview_table_surface'])
        for osc in range(2):
            detail=next(page for page in self.layout if osc in page.get('source_ids',[]))
            for overview_mode,page,projection in (
                (False,detail,mpc_native_table_surface.editor_projection(osc)),
                (True,overview,mpc_native_table_surface.MAIN_OVERVIEW),
            ):
                with self.subTest(oscillator=osc+1,overview=overview_mode):
                    children=self._page_tab(page)['componentDefinition']['componentsData']
                    prefix=f'Overview source {osc+1} ' if overview_mode else f'Source {osc+1} '
                    name=f'{prefix}wavetable surface'
                    surface=next(node for node in children if node['componentData']['name']==name)
                    key=f'{mpc_native_table_surface.TABLE_COMPONENT}{projection.suffix}{osc}'
                    self.assertEqual(surface['componentData']['type'],key)
                    self.assertEqual(surface['handle remapping']['map'],
                                     [{'key':'Data','value':mpc_native_curves.FIXED_TIME}])
                    x,y,width,height=map(int,surface['bounds']['bounds'].split())
                    self.assertEqual((width,height),(projection.span,projection.height))
                    if overview_mode:
                        self.assertEqual((x,y,width,height),(32+416*osc,215,385,projection.height))
                    else:
                        backdrop,=[node for node in children if node['componentData']['name']==f'Source {osc+1} waveform backdrop']
                        left,top,plot_width,plot_height=map(int,backdrop['bounds']['bounds'].split())
                        self.assertEqual(x,left+(plot_width-projection.span)//2)
                        self.assertEqual(y,top)
                        self.assertLessEqual(y+height,top+plot_height)
                    mode=byid[f'source{osc}.algorithm']
                    available=byid[mpc_graphics.native_table_available_key(osc)]
                    single=byid[mpc_graphics.native_table_single_key(osc)]
                    mode_gate=f'RangedEnabling/2/7/8/Parameter {mode}'
                    gates=[mode_gate,f'IndexedEnabling/1/2/Parameter {available}']
                    if overview_mode:
                        gates.extend([browser,f'IndexedEnabling/0/2/Parameter {byid["ui.presets.categoriesOpen"]}'])
                    self.assertEqual(surface['bounds']['additionalInvalidatingHandles'],gates)
                    leafs=self.defs[key]['componentsData']
                    references=next(node for node in leafs if node['componentData']['name']=='Wavetable reference slices')
                    self.assertEqual(references['bounds']['additionalInvalidatingHandles'],[f'IndexedEnabling/0/2/Parameter {single}'])
                    labels=[node for node in leafs if node['componentData']['name']=='One wavetable frame']
                    self.assertEqual(len(labels),1)
                    self.assertEqual(labels[0]['componentData']['data']['text'],'ONE FRAME')
                    self.assertEqual(labels[0]['bounds']['additionalInvalidatingHandles'],[f'IndexedEnabling/1/2/Parameter {single}'])
                    self.assertTrue(any(node['componentData']['type']=='NativeGraphReadOnlyShield' for node in leafs))
                    focus=byid[mpc_graphics.native_table_focus_depth_key(osc)]
                    views=[(references,list(range(reference_layers)),None)]
                    focus_depths=tuple(index/8 for index in range(9))
                    self.assertEqual(mpc_native_table_surface.FOCUS_DEPTHS,focus_depths)
                    focus_groups=[node for node in leafs if node['componentData']['name'].startswith('Wavetable focus ')]
                    self.assertEqual([node['componentData']['name'] for node in focus_groups],
                                     [f'Wavetable focus {index}' for index in range(len(focus_depths))])
                    self.assertEqual(len({node['componentData']['type'] for node in focus_groups}),9)
                    for index,(group,depth) in enumerate(zip(focus_groups,focus_depths)):
                        self.assertEqual(group['bounds']['additionalInvalidatingHandles'],
                                         [f'IndexedEnabling/{index}/{len(focus_depths)}/Parameter {focus}'])
                        views.append((group,[None],depth))
                    total_cells=0
                    for group,rows,depth in views:
                        curves=self._native_leaves([group],(x,y))
                        expected_cells=0
                        for row in rows:
                            points,left,steps,colour=mpc_native_table_surface._trace(projection,row,depth)
                            period_width=3*sum(steps)
                            cells=len(steps)
                            self.assertLess(left+2*period_width,width)
                            for cell,step in enumerate(steps):
                                expected=[byid[mpc_graphics.native_table_reference_key(osc,row,point) if row is not None
                                               else mpc_graphics.native_table_key(osc,active_layer,point)]
                                          for point in points[3*cell:3*cell+4]]
                                pair=[curves[expected_cells+period*cells+cell] for period in range(2)]
                                first_key=pair[0]['_native_curve_cell']['componentData']['type']
                                for period,curve in enumerate(pair):
                                    self._assert_native_curve(curve,expected,line_width=2 if row is not None else 4)
                                    self.assertEqual(curve['componentData']['data']['lineColour'],colour)
                                    clip=curve['_native_curve_cell']
                                    self.assertEqual(clip['componentData']['type'],first_key)
                                    self.assertEqual(clip['bounds']['bounds'],
                                        f'{x+left+period*period_width+3*sum(steps[:cell])} {y} {3*step+1} {height}')
                                    raw=raw_defs[first_key]['componentsData'][0]['componentData']['data']
                                    remap={item['key']:item['value'] for item in clip['handle remapping']['map']}
                                    canonical=[f'Parameter {i}' for i in expected]
                                    self.assertEqual([remap.get(raw[key],raw[key]) for key in mpc_native_curves.LEVEL_KEYS],canonical+[canonical[-1]])
                            expected_cells+=2*cells
                        self.assertEqual(len(curves),expected_cells)
                        total_cells+=expected_cells
                    self.assertEqual(total_cells,140)
                    for layer in range(reference_layers):
                        position=layer/(reference_layers-1)
                        depth=focus_depths[int(position*8+.5)]
                        _,ref_left,ref_steps,_=mpc_native_table_surface._trace(projection,layer,None)
                        _,active_left,active_steps,_=mpc_native_table_surface._trace(projection,None,depth)
                        self.assertEqual(ref_left,active_left)
                        self.assertEqual(ref_steps,tuple(a+b for a,b in zip(active_steps[::2],active_steps[1::2])))
                    depth_count=mpc_dense_table_paths.DEFAULT_DEPTH_COUNT
                    for row in range(depth_count):
                        position=row/(depth_count-1)
                        depth=focus_depths[int(position*(len(focus_depths)-1)+.5)]
                        points,left,steps,_=mpc_native_table_surface._trace(projection,None,depth)
                        path_x=mpc_dense_table_paths._geometry(projection,position)
                        cell_x=[left]
                        for step in steps:
                            cell_x.extend([cell_x[-1]+offset*step for offset in (1,2,3)])
                        period_width=cell_x[-1]-left
                        self.assertEqual(len(path_x),2*len(points))
                        self.assertEqual(path_x,[2*(px+period*period_width)
                                                for period in range(2) for px in cell_x])
                    flat_name=f'Overview source {osc+1} scope ' if overview_mode else f'Source {osc+1} scope '
                    flat=[node for node in children if node['componentData']['name'].startswith(flat_name)]
                    self.assertEqual(len(flat),len(mpc_native_curves.WAVEFORM_CELL_STARTS))
                    for node in flat:
                        self.assertIn(f'RangedEnabling/0/1/8/Parameter {mode}',node['bounds']['additionalInvalidatingHandles'])

    def test_native_tab_compact_projection_keeps_bindings_and_action_overlays(self):
        self._require_native_tabs()
        sys.path.insert(0,str(Path(SDK or os.environ['MPC_PLUGIN_SDK'])/'tools'))
        try:
            import gen_ui as ui
            import mpc_host_parameters
        finally:
            sys.path.pop(0)
        tui=json.loads((PROJECT/'skins/TUI.json').read_text(),object_pairs_hook=ui.Obj)
        links=json.loads((PROJECT/'skins/Q-Links.json').read_text(),object_pairs_hook=ui.Obj)
        projected,mapping=mpc_host_parameters.project(ui,tui,links,self.params)
        page=json.loads(ui.dump_json(projected))['pageData']
        definitions={row['key']:row['value'] for row in page['componentDefinitions']['localComponentDefinitions']}
        screen=json.loads(ui.dump_json(links))['Screen Mode Q-Links']['map']
        arp_banks=[row for row in screen if row['Tab']==8]
        self.assertEqual([row['SubTab'] for row in arp_banks],[1,2])
        for bank,row in enumerate(arp_banks):
            self.assertEqual(row['Bank Direction'],'Row')
            self.assertEqual([self.params[mapping[row['Q-Links'][f'Q-Link {q}']]]['id']
                              for q in range(1,17)],
                             [f'ui.arp.velocity.{step}' for step in range(16*bank,16*(bank+1))])
        fx4,=[row for row in screen if (row['Tab'],row['SubTab'])==(6,4)]
        self.assertEqual(self.params[mapping[fx4['Q-Links']['Q-Link 14']]]['id'],'effects.filterBankType')
        by_id={parameter['id']:index for index,parameter in enumerate(self.params)}
        pending=mapping.index(by_id['ui.tiMatrix.clearPending'])
        command=mapping.index(by_id['ui.tiMatrix.clearCommand'])
        confirming=f'RangedEnabling/1/6/7/Parameter {pending}'
        matrix=next(tab['componentDefinition'] for tab in page['tabs'] if tab['tabName']=='MATRIX')
        dialog,=[node for node in matrix['componentsData']
                 if node['componentData']['name']=='Confirm clearing a matrix row']
        card,=definitions[dialog['componentData']['type']]['componentsData']
        for node in (dialog,card):
            self.assertEqual(node['bounds']['additionalInvalidatingHandles'],[confirming])
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':confirming}])
            self.assertEqual(node['bounds']['showWhenDataModelInvalid'],'Hide')
        buttons=[node for node in definitions[card['componentData']['type']]['componentsData']
                 if node['componentData']['type']=='Button']
        self.assertEqual([node['componentData']['data']['buttonId'] for node in buttons],[7,8])
        for node in buttons:
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {command}'}])
        for _,value in self.sdk_validation.walk(page):
            if isinstance(value,dict) and value.get('handler')=='Show Overlay':
                self.assertIn(value['additionalData'],definitions)
        for index in mpc_host_parameters.bindings(projected):
            self.assertGreaterEqual(mapping[index],0)
        published={self.params[index]['id'] for index in mapping if index>=0}
        self.assertTrue({'project.neonVoiceBatching','project.sharedUnisonFilter'}.isdisjoint(published))
        self.assertIn('project.engineWorkers',published)
        self.assertNotIn('project.engineWorkerCount',published)
        self.assertIn('visual.settings.voiceLimit',published)
        self.assertIn('visual.settings.voiceSteal',published)
        self.assertIn('visual.settings.audioIssue',published)
        health,=[slot for slot,index in enumerate(mapping)
                 if index>=0 and self.params[index]['id']=='visual.settings.health']
        settings=next(tab for tab in page['tabs'] if tab['tabName']=='SETTINGS 2')
        issue,=[slot for slot,index in enumerate(mapping)
                if index>=0 and self.params[index]['id']=='visual.settings.missedCallbacks']
        status,=[node for node in settings['componentDefinition']['componentsData']
                 if node['componentData']['name']=='Audio engine status']
        self.assertEqual(status['handle remapping']['map'],
                         [{'key':'Data','value':f'Parameter {issue}'}])
        lamps=[node for node in settings['componentDefinition']['componentsData']
               if node['componentData']['name'].startswith('Settings health light ')]
        self.assertEqual(len(lamps),4)
        self.assertEqual({lamp['componentData']['type'] for lamp in lamps},
                         {'VirionPanelFillff64d594','VirionPanelFillfff45365'})
        self.assertEqual([gate for lamp in lamps for gate in lamp['bounds'].get('additionalInvalidatingHandles',[])],
                         [f'RangedEnabling/1/2/4/Parameter {health}',f'RangedEnabling/2/3/4/Parameter {health}'])
        self.assertNotIn('browser.command',published)
        self.assertNotIn('ui.graphRequest.lfos',published)
        self.assertIn('ui.filter.settings',published)
        self.assertTrue({parameter['id'] for parameter in self.params
                         if parameter['id'].startswith('ui.filterCommon.link')} <= published)
        for channel in range(2):
            self.assertTrue({f'lfo{channel}.waveform',f'ui.lfo{channel}.waveform',mpc_graphics.end_key('lfo',channel)}<=published)
        self.assertFalse(any(identity.startswith('retired.parameter.') for identity in published))
        self.assertFalse(any(re.match(r'(?:ui\.choice\.)?mod\d+\.',identity) for identity in published))
        self.assertFalse(any(re.match(r'(?:ui\.choice\.)?matrix[0-5]\.',identity) for identity in published))
        self.assertNotIn('ui.matrix.native',published)
        for slot in range(6):
            for identity in (f'ui.tiMatrix.{slot}.{field}' for field in ('source','dest0','dest1','dest2')):
                self.assertTrue({identity,f'ui.choice.{identity}.open',f'ui.choice.{identity}.confirm'} <= published)
                self.assertNotIn(f'ui.choice.{identity}.page',published)
        self.assertNotIn('ui.tiMatrix.shared.pick',published)
        self.assertFalse(any(name.startswith('ChoicePanel') for name in definitions))
        shared=definitions['NativeSharedChoicePicker']
        rows=[node for node in shared['componentsData']
              if node['componentData']['name'].startswith('Option ')]
        self.assertEqual([node['componentData']['type'] for node in rows],['Label','Button']*10)
        for row,(label,button) in enumerate(zip(rows[::2],rows[1::2])):
            self.assertEqual(mapping[int(label['handle remapping']['map'][0]['value'].split()[-1])],
                             next(i for i,p in enumerate(self.params) if p['id']==f'ui.choice.shared.row{row}'))
            self.assertEqual(button['componentData']['data']['buttonId'],row+1)

        def mounted(scene,exclude=()):
            return sum(1+(mounted(definitions[node['componentData']['type']])
                           if node['componentData']['type'] in definitions else 0)
                       for node in scene['componentsData'] if node['componentData']['type'] not in exclude)
        for group,sub,limit,picker_count in (
                (1,0,1400,1),(1,1,160,1),(1,2,700,1),
                (2,0,800,1),(3,0,460,0),(3,1,460,0),(9,0,160,1),(9,1,100,0)):
            tab=next(t for t in page['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(group,sub))
            scene=tab['componentDefinition']
            self.assertEqual(sum(node['componentData']['type']=='NativeSharedChoicePicker'
                                 for node in scene['componentsData']),picker_count)
            header=('NativeHeaderMaster',)
            if (group,sub)==(9,0):
                dialogs=('SoftKnobRenameDialog','SoftDestinationPicker')
                self.assertLess(mounted(scene,exclude=header+dialogs),limit)
                # The same keypad plus the dialog's title, draft and Cancel.
                self.assertLessEqual(mounted(definitions['SoftKnobRenameDialog']),
                                     mounted(definitions['PresetSearchKeyboard'])+5)
                self.assertLessEqual(mounted(definitions['SoftDestinationPicker']),
                                     mounted(definitions['PresetSearchKeyboard'])+45)
            else:
                self.assertLess(mounted(scene,exclude=header),limit)
        for tab in (tab for tab in self.logical_pages if tab['fnKeyIndex']==1):
            row=next(row for row in screen if (row['Tab'],row['SubTab'])==(2,tab['fnKeySubIndex']+1))
            self.assertEqual({key:mapping[index] if index>=0 else -1 for key,index in row['Q-Links'].items()},
                             self._native_screen_qlinks(tab))
        self.assertLess(len(mapping),len(self.params))

    def _assert_projected_settings_views(self,page,physical):
        view=physical['visual.settings.view']
        parameter=next(p for p in self.params if p['id']=='visual.settings.view')
        self.assertEqual((parameter['default'],parameter['min'],parameter['max']),(0,0,8))
        self.assertTrue(parameter['readonly'])
        modes=set(range(9))
        definitions={row['key']:row['value']
                     for row in page['componentDefinitions']['localComponentDefinitions']}
        settings=next(tab['componentDefinition'] for tab in page['tabs'] if tab['tabName']=='SETTINGS')

        def handles_for(node):
            return {item['key']:item['value'] for item in node['handle remapping']['map']}

        def settings_modes(handle):
            *condition, source=handle.split('/')
            if source!=view or not condition:return modes
            modifier,*steps=condition
            if modifier=='IndexedEnabling':
                selected,count=map(int,steps)
                first=last=selected
            else:
                self.assertEqual(modifier,'RangedEnabling')
                first,last,count=map(int,steps)
            self.assertEqual(count,len(modes))
            return set(range(first,last+1))

        def gate_modes(node):
            bounds=node['bounds']
            result=modes.copy()
            for gate in bounds.get('additionalInvalidatingHandles',[]):
                result &= settings_modes(gate)
            if bounds['showWhenDataModelInvalid']=='Hide':
                result &= settings_modes(handles_for(node).get('Data',''))
            return result

        core=('ui.choice.keyMode.cursor','gain','pan','tiModulation.portamento',
              'tiModulation.bendUp','tiModulation.bendDown','tiModulation.benderScale')
        body={node['componentData']['name'] for identity in core
              for node in settings['componentsData'] if handles_for(node).get('Data')==physical[identity]}
        self.assertEqual(len(body),len(core))
        body.update(('Preset category 1','Preset category 2'))
        for slot in range(1,4):
            body.update((f'Soft Knob {slot} name',f'Rename Soft Knob {slot}',
                         f'Settings Soft Knob {slot}',f'Choose Soft Knob {slot} destination'))
        dialogs={
            'Soft Knob rename dialog':{1},
            'Soft Knob destination picker':{2,3},
            'Destination results':{2},
            'Soft Knob name keyboard':{1},
            'Destination keyboard':{3},
        }
        expected={name:{0} for name in body} | dialogs
        observed={}

        def visit(scene,ancestor_modes):
            for node in scene['componentsData']:
                component=node['componentData']
                name=component['name']
                visible_modes=ancestor_modes & gate_modes(node)
                if name in expected:
                    self.assertNotIn(name,observed)
                    observed[name]=visible_modes
                if name in dialogs:
                    # A parent gate alone cannot protect a nested keyboard.
                    # Check each modal's own primary Data binding separately.
                    self.assertEqual(node['bounds']['showWhenDataModelInvalid'],'Hide',name)
                    data=handles_for(node).get('Data','')
                    self.assertEqual(settings_modes(data),dialogs[name],name)
                    self.assertEqual(node['bounds']['additionalInvalidatingHandles'],[data],name)
                if component['type'] in definitions:
                    visit(definitions[component['type']],visible_modes)

        visit(settings,modes)
        self.assertEqual(observed,expected)
        options=next(row['value'] for row in page['replacementStrings'] if row['key']==view)
        self.assertEqual(options,parameter['choices'])

    def test_native_tab_grouped_projection_keeps_the_same_controls(self):
        self._require_native_tabs()
        sys.path.insert(0,str(Path(SDK or os.environ['MPC_PLUGIN_SDK'])/'tools'))
        try:
            import gen_ui as ui
            import mpc_host_parameters as host
            from mpc_parameter_catalog import BROWSER_CURRENT_CATEGORIES, CATEGORY_PICKER_SLOTS, group, host_name, GROUPS
        finally:
            sys.path.pop(0)

        def project(grouped):
            tui=json.loads((PROJECT/'skins/TUI.json').read_text(),object_pairs_hook=ui.Obj)
            links=json.loads((PROJECT/'skins/Q-Links.json').read_text(),object_pairs_hook=ui.Obj)
            tui,mapping=host.project(ui,tui,links,self.params,grouped=grouped)
            return tui,json.loads(ui.dump_json(links)),mapping

        def canonical_scene(value,mapping):
            if isinstance(value,ui.Obj):
                return ui.Obj([(key,canonical_scene(item,mapping)) for key,item in value])
            if isinstance(value,list):
                return [canonical_scene(item,mapping) for item in value]
            if isinstance(value,str):
                return host.HANDLE.sub(lambda match:f'Parameter {mapping[int(match[1])]}',value)
            return value

        def canonical_links(links,mapping):
            rows=[links['Program Mode Q-Links']]
            rows.extend(row['Q-Links'] for row in links['Screen Mode Q-Links']['map'])
            for row in rows:
                for key,index in row.items():
                    if index>=0:row[key]=mapping[index]
            return links

        old_tui,old_links,old_mapping=project(False)
        new_tui,new_links,new_mapping=project(True)
        projected_page=json.loads(ui.dump_json(new_tui))['pageData']
        projected=projected_page['tabs']
        self.assertEqual(set(new_mapping),set(old_mapping)-{-1})
        self.assertEqual(len(new_mapping),len(set(new_mapping)))
        self.assertEqual(new_mapping[0],0)
        self.assertNotEqual(new_mapping,[index for index in old_mapping if index>=0])
        main_nodes=next(tab for tab in projected if tab['tabName']=='MAIN')['componentDefinition']['componentsData']
        projected_defs={definition['key']:definition['value']
                        for definition in projected_page['componentDefinitions']['localComponentDefinitions']}
        physical={self.params[index]['id']:f'Parameter {host}' for host,index in enumerate(new_mapping)}
        self._assert_projected_settings_views(projected_page,physical)
        confirmations=[('BrowserCurrent','Mouse Down','ui.presets.open'),
                       ('BrowserCurrent','Enter Pressed','browser.confirm'),
                       ('PresetSelect','Mouse Down','browser.confirm'),
                       ('PresetSelect','Enter Pressed','browser.confirm')]
        for control,direction in (('Previous preset','previous'),('Next preset','next')):
            button,=[node for node in main_nodes if node['componentData']['name']==control]
            self.assertEqual(button['componentData']['type'],'Button')
            self.assertEqual(button['handle remapping']['map'],[{'key':'Data','value':physical[f'browser.{direction}']}])
        for row in range(7):
            confirmations.extend(((f'BrowserRow{row}','Double Click',f'browser.load.{row}'),
                                  (f'BrowserRow{row}','Enter Pressed','browser.confirm')))
        compact_1by4=json.loads(ui.dump_json(four_knob_links(json.loads(json.dumps(new_links),object_pairs_hook=ui.Obj))))
        for links in (new_links,compact_1by4):
            main,=[row for row in links['Screen Mode Q-Links']['map'] if (row['Tab'],row['SubTab'])==(1,1)]
            for component,event,command in confirmations:
                actions=[(action['handler'],action['handleName'])
                         for action in projected_defs[component]['actions'] if action['onAction']==event]
                self.assertEqual(actions,[('Toggle Switch',physical[command])],
                                 (component,event))
            for slot in range(1,4):
                screen=main['Q-Links'][f'Q-Link {slot}']
                node,=[node for node in main_nodes if node['componentData']['name']==f'Soft Knob {slot}']
                self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {screen}'}])
                self.assertEqual(links['Program Mode Q-Links'][f'Q-Link {slot}'],screen)
                self.assertEqual(self.params[new_mapping[screen]]['id'],f'ui.qlink.{7+slot}')
        self.assertEqual(ui.dump_json(canonical_scene(new_tui,new_mapping)),
                         ui.dump_json(canonical_scene(old_tui,old_mapping)))
        self.assertEqual(canonical_links(new_links,new_mapping),canonical_links(old_links,old_mapping))

        browser_ids={self.params[i]['id'] for i in new_mapping
                     if self.params[i]['id'].startswith(('browser.','ui.presets.','visual.browserRowCategory.',
                                                         'visual.browserCategorySelected.'))
                     or self.params[i]['id'] in CATEGORY_PICKER_SLOTS
                     or self.params[i]['id'] in {BROWSER_CURRENT_CATEGORIES,'visual.browserFavorite',
                                                 'visual.browserSelectionRow'}}
        expected_browser_ids={'browser.current','browser.count','browser.previous','browser.next','ui.presets.open',
                              'browser.favoritesFilter','visual.browserFavorite',
                              'browser.scroll','browser.searchCommand','browser.searchText',
                              'browser.categories','browser.categoryCommand','browser.categorySummary',
                              'ui.presets.searchOpen','ui.presets.categoriesOpen',
                              'browser.cursor','browser.confirm','browser.drag','visual.browserSelectionRow',
                              BROWSER_CURRENT_CATEGORIES}
        expected_browser_ids.update(f'browser.{kind}.{row}' for kind in ('row','load','select') for row in range(7))
        expected_browser_ids.update(f'visual.browserRowCategory.{row}' for row in range(7))
        expected_browser_ids.update(CATEGORY_PICKER_SLOTS)
        expected_browser_ids.update(f'visual.browserCategorySelected.{bit}' for bit in range(len(CATEGORY_PICKER_SLOTS),24))
        self.assertEqual(browser_ids,expected_browser_ids)
        for row in new_links['Screen Mode Q-Links']['map']:
            for index in row['Q-Links'].values():
                if index>=0:
                    self.assertNotIn(self.params[index]['id'],browser_ids)

        from mpc_eq_panel import LEGACY_BYPASS_KEYS
        from mpc_parameter_catalog import (ENVELOPE_FADE_LEVELS, FILTER_ENVELOPE_AMOUNT_CONTROLS, MATRIX_CLEAR_CONTROLS,
                                           MOD_ENVELOPE_SLOPES, SETTINGS_CATEGORY_LIST_SLOTS, SOFT_DESTINATION_NAVIGATION_SLOTS)
        appended={'browser.favoritesFilter','visual.browserFavorite','browser.cursor','browser.confirm',
                  'browser.previous','browser.next',
                  'browser.drag','visual.browserSelectionRow',*(f'browser.select.{row}' for row in range(7)),
                  'ui.softKnob.nameCommand','ui.softKnob.nameDraft','visual.settings.view',
                  'visual.filter0.response','visual.filter1.response',BROWSER_CURRENT_CATEGORIES,*LEGACY_BYPASS_KEYS[1:],
                  *FILTER_ENVELOPE_AMOUNT_CONTROLS,*MOD_ENVELOPE_SLOPES,*MATRIX_CLEAR_CONTROLS,
                  *ENVELOPE_FADE_LEVELS,
                  *(mpc_graphics.eq_path_key(i) for i in range(mpc_graphics.EQ_PATH_COUNT))}
        order=[(GROUPS.index(group(self.params[i])),i!=0,host_name(self.params[i]).casefold(),i)
               for i in new_mapping if self.params[i]['id'] not in appended and self.params[i]['id'] not in CATEGORY_PICKER_SLOTS
               and not self.params[i]['id'].startswith(('visual.browserRowCategory.','visual.browserCategorySelected.',
                                                       'ui.presetCategories.','ui.softDestinationPicker.','visual.eq.'))]
        self.assertEqual(order,sorted(order))
        params_by_id={parameter['id']:parameter for parameter in self.params}
        def picker_order(identities):
            return sorted(identities,key=lambda identity:host_name(params_by_id[identity]).casefold())
        additions=['browser.next','browser.previous','visual.settings.view',
                   'visual.filter0.response','visual.filter1.response',
                   'effects.eqHighEnabled','effects.eqLowEnabled','effects.eqMidEnabled',
                   *picker_order(SETTINGS_CATEGORY_LIST_SLOTS),*picker_order(SOFT_DESTINATION_NAVIGATION_SLOTS),
                   BROWSER_CURRENT_CATEGORIES,*FILTER_ENVELOPE_AMOUNT_CONTROLS,*MOD_ENVELOPE_SLOPES,
                   *MATRIX_CLEAR_CONTROLS,*picker_order(ENVELOPE_FADE_LEVELS),
                   *(mpc_graphics.eq_path_key(i) for i in range(mpc_graphics.EQ_PATH_COUNT))]
        self.assertEqual([self.params[i]['id'] for i in new_mapping[-len(additions):]],additions)
        actual={self.params[i]['id']:group(self.params[i]) for i in new_mapping}
        for identity,expected in {
            'oscillator3Level':'Osc','tiModulation.portamento':'Osc','amplitude.attack':'Env',
            'filterCutoffLink':'Filter','lfo0.rateHz':'LFO','ui.lfo1.waveform':'LFO',
            'ui.arp.velocity.0':'Arp','ui.choice.arpeggiator.mode.open':'Arp',
            'effects.frequencyShiftHz':'FX','ui.fx.details':'FX','ui.tiMatrix.0.source':'Matrix',
            'keyMode':'Settings','browser.categories':'Presets','visual.settings.health':'Editor',
            **dict.fromkeys(SOFT_DESTINATION_NAVIGATION_SLOTS,'Editor'),
        }.items():
            self.assertEqual(actual[identity],expected,identity)

    def test_native_tab_dense_wavetable_paths_fit_the_main_and_source_editor_projections(self):
        self._require_native_tabs()
        sys.path.insert(0,str(Path(SDK or os.environ['MPC_PLUGIN_SDK'])/'tools'))
        try:
            import gen_ui as ui
            import mpc_dense_skin
            from mpc_navigation import get
        finally:
            sys.path.pop(0)
        tui=json.loads((PROJECT/'skins/TUI.json').read_text(),object_pairs_hook=ui.Obj)
        depth_count=mpc_dense_table_paths.DEFAULT_DEPTH_COUNT
        self.assertEqual(depth_count,51)
        intervals=mpc_dense_table_paths.POINTS_PER_CYCLE-1
        samples=[[.5+.2*math.sin(math.tau*point/intervals) for point in range(intervals+1)]
                 for _ in range(depth_count)]
        tables=[None,samples]+[None]*(mpc_dense_table_paths.TABLE_COUNT-2)
        mpc_dense_skin.install(ui,tui,self.params,tables)
        page=get(tui,'pageData')
        definitions={get(entry,'key'):get(entry,'value')
                     for entry in get(get(page,'componentDefinitions'),'localComponentDefinitions')}
        replacements={get(entry,'key'):get(entry,'value') for entry in get(page,'replacementStrings')}
        byid={p['id']:i for i,p in enumerate(self.params)}
        handles=set()
        for osc in range(2):
            for overview,projection in ((True,mpc_native_table_surface.MAIN_OVERVIEW),
                                        (False,mpc_native_table_surface.editor_projection(osc))):
                self.assertEqual(projection.active_intervals,12)
                expected=mpc_dense_table_paths.encode_table_paths(tables,projection)[1]
                self.assertEqual(expected.count(' z'),depth_count)
                # Each drawn period must show a distinct sine peak. The old
                # six-interval grid joined two equal samples into a plateau.
                ribbon=expected.split(' z',1)[0].replace('m ','').replace(' l ',' ').split()
                levels=list(map(int,ribbon[1::2]))
                upper=levels[:len(levels)//2]
                self.assertEqual(upper.count(min(upper)),2)
                key=f'{mpc_native_table_surface.TABLE_COMPONENT}{projection.suffix}{osc}'
                surface=get(definitions[key],'componentsData')
                dense=next(node for node in surface
                           if get(get(node,'componentData'),'type')=='Path')
                groups=[get(get(node,'componentData'),'type') for node in surface
                        if get(get(node,'componentData'),'name').startswith('Wavetable focus ')]
                self.assertEqual(len(groups),9)
                self.assertEqual(sum(len(get(definitions[group],'componentsData')) for group in groups),72)
                self.assertEqual(get(get(dense,'bounds'),'bounds'),f'0 0 {projection.span} {projection.height}')
                handle=get(get(get(dense,'componentData'),'data'),'handleName')
                index=byid[mpc_graphics.native_table_path_key(osc,overview)]
                self.assertEqual(handle,f'Parameter {self.native_aliases.get(index,index)}')
                self.assertEqual(replacements[handle][0],'')
                self.assertEqual(replacements[handle][1],expected)
                handles.add(handle)
        self.assertEqual(len(handles),4)

    def test_native_tab_source_and_filter_dropdowns_target_canonical_parameters(self):
        self._require_native_tabs()
        import mpc_source_grid
        byid={p['id']:i for i,p in enumerate(self.params)}
        pages=[page for page in self.layout if page.get('source_ids') or page['kind']=='filterpanels']
        self.assertEqual({page['title'] for page in pages},
                         {NATIVE_OSC_PAGES[0],NATIVE_OSC_PAGES[2],'DUAL FILTERS'})
        selectors=self._native_dropdowns(pages)
        for page in pages:
            source=page.get('source_ids')
            keys=[(key,None) for key in ('filter1Mode','filter2Mode','filterRouting','filterSaturation')]
            if source:
                keys=[(mpc_source_grid.mode_id(osc),osc) for osc in source]
                keys.extend((f'wavetable{osc}.id',osc) for osc in source if osc<2)
            location=(page['function_key'],page['subtab'])
            root=self._page_tab(page)['componentDefinition']['componentsData']
            for key,osc in keys:
                with self.subTest(page=page['title'],parameter=key):
                    index=byid[key];handle=f'Parameter {index}'
                    matches=[selector for selector in selectors if
                             selector['tab']==location and selector['parameter']==index]
                    self.assertEqual(len(matches),1)
                    selector=matches[0]
                    value=[n['componentData']['data']['handleName'] for n in selector['definition']['componentsData']
                           if n['componentData']['type']=='Label' and n['componentData']['data']['type']=='Value']
                    self.assertEqual(value,['Data'])
                    if key in ('filter1Mode','filter2Mode'):
                        definition=selector['definition']
                        heading,=[node for node in definition['componentsData']
                                  if node['componentData']['name']=='filter']
                        body,=[node for node in definition['componentsData']
                               if node['componentData']['name']=='dropdown body']
                        left,_,width,_=map(int,heading['bounds']['bounds'].split())
                        self.assertEqual(int(body['bounds']['bounds'].split()[0]),left+width)
                        fill=self.defs[body['componentData']['type']]
                        for state in ('focussed','unfocussed'):
                            self.assertEqual(definition['backgroundData'][state]['colour'],'ff212225')
                            self.assertEqual(fill['backgroundData'][state]['colour'],'ff18191d')
                    if source:
                        self.assertIsNone(selector['wheel'])
                        if key!=mpc_source_grid.mode_id(osc):
                            self.assertIn(f'RangedEnabling/2/7/8/Parameter {byid[f"source{osc}.algorithm"]}',selector['conditions'])
                    panel=f'ChoicePanel{index}'
                    self.assertEqual(sum(n['componentData']['type']==panel for n in root),1)
                    rows=[n for n in self.defs[panel]['componentsData'] if n['componentData']['type']=='Button'
                          and n['componentData']['name'].startswith('Option ')
                          and not n['componentData']['name'].startswith('Option page ')]
                    choices=self.params[index].get('menuChoices',self.params[index].get('choices'))
                    if key=='oscillator3Mode':
                        self.assertEqual(choices,['Off','Slave','Classic'])
                    self.assertEqual([n['componentData']['name'].split(' | ',1)[1] for n in rows],choices)
                    for row in rows:
                        self.assertEqual(row['handle remapping']['map'],[{'key':'Data','value':handle}])


if __name__=='__main__':
    parser=argparse.ArgumentParser(add_help=False)
    parser.add_argument('--sdk',type=Path)
    parser.add_argument('--project',type=Path,default=PROJECT)
    parser.add_argument('--native-tabs',action='store_true')
    args,remaining=parser.parse_known_args()
    SDK=args.sdk;PROJECT=args.project;NATIVE_TABS=args.native_tabs
    focused=[f'MpcSkinTests.{name}' for name in dir(MpcSkinTests) if name.startswith('test_native_tab_')]
    unittest.main(argv=[sys.argv[0],*remaining],defaultTest=focused if NATIVE_TABS else None)
