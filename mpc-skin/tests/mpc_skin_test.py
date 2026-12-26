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
sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
import mpc_native_curves
import mpc_graphics
import mpc_dense_table_paths
import mpc_native_table_surface


class MpcSkinTests(unittest.TestCase):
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
                for page in cls.layout if not page.get('is_more')]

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
        nodes=[node for node in self._graphic_children(tab['componentDefinition']['componentsData']) if node['bounds']['bounds']==bounds and handle in node.get('handle remapping',{}).get('map',[])]
        self.assertEqual(len(nodes),1,(page['title'],self.params[slot['index']]['id'],bounds))
        return self.defs[nodes[0]['componentData']['type']]

    def test_every_parameter_has_a_touch_control_and_unique_stable_identity(self):
        from build_mpc_skin import LEGACY_ENVELOPE_FIELDS
        seen={0}|{i for i,p in enumerate(self.params) if p.get('readonly') or p['id'] in LEGACY_ENVELOPE_FIELDS}
        for page in self.layout:
            seen.update(slot['index'] for slot in page['slots'])
            for slot in page['slots']:seen.update(slot.get('targets',[]))
        self.assertEqual(seen,set(range(len(self.params))))
        self.assertEqual(len({p['id'] for p in self.params}),len(self.params))
        fields={p['field'] for p in self.params if 'field' in p}
        generated=(PROJECT/'src/Parameters.hpp').read_text()
        native_count=int(re.search(r'constexpr int kNativeFieldCount=(\d+);',generated)[1])
        self.assertEqual(len(fields),native_count)
        for key in ['ti2PitchControls','ti2CoarseRaw0','ti2KeyfollowRaw1','ti2ClassicCoupled','grain1.mode','hyper0.enabled']:
            param=next(p for p in self.params if p['id']==key)
            self.assertTrue(param['readonly'],key)
        for n in range(32):
            for field in ['source','destination','amount']:self.assertIn(f'mod{n}.{field}',fields)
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
        self.assertEqual(len(self.logical_pages),sum(not p.get('is_more') for p in self.layout))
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
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_extra_panels import FX_STAGES
        pages=[p for p in self.layout if p['section']=='FX' and not p.get('is_more')]
        self.assertEqual([p['title'] for p in pages],['STEP 1 / 2','STEP 2 / 2'])
        self.assertEqual([p['logical_subtab'] for p in pages],[0,1])
        self.assertEqual([[g[0] for g in stage] for stage in FX_STAGES],
                         [['REVERB','DELAY','CHORUS'],['DISTORTION & ANALOG COLORATION','ATOMIZER','EQ']])
        for page,groups in zip(pages,FX_STAGES):
            ids={self.params[s['index']]['id'] for s in page['slots']}
            self.assertEqual(ids,{'effects.expanded'}|{'effects.'+key for _,keys in groups for key in keys})
            self.assertEqual(sum(s['style']=='fxenable' for s in page['slots']),1)
            self.assertEqual(len([s for s in page['slots'] if s['style']=='fxheader']),3 if page['fx_stage']==0 else 2)
        fx_ids={self.params[s['index']]['id'] for p in self.layout if p['section']=='FX' for s in p['slots']}
        self.assertEqual(fx_ids,{p['id'] for p in self.params if p['id'].startswith('effects.')})
        detail=next(p for p in self.layout if p['title']=='FX FILTER BANK')
        self.assertTrue(detail['is_more'])
        native=[t for t in self.logical_pages if t['fnKeyIndex']==4]
        self.assertEqual([t['fnKeySubIndex'] for t in native],[0,1])
        more=next(n for n in native[1]['componentDefinition']['componentsData']
                  if n['componentData']['name']=='MORE  >')
        self.assertEqual(more['componentData']['data']['buttonId'],detail['page_id'])

    def test_fx_type_headers_and_adaptive_native_visibility(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_effects import visible,visibility_handle
        byid={p['id']:i for i,p in enumerate(self.params)}
        pages=[p for p in self.layout if p['section']=='FX']
        headers={self.params[s['index']]['id']:s for p in pages for s in p['slots'] if s['style']=='fxheader'}
        self.assertEqual(set(headers),{'effects.'+name for name in ['reverbType','delayType','chorusType','distortionType','atomizerMode','filterBankType']})
        self.assertTrue(all(s['y']==91 and s['h']==48 for s in headers.values()))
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
            return set(ids)
        for kind in range(4):
            for sync in (0,1):
                ids=active('STEP 1 / 2',delayType=kind,delaySync=sync,chorusType=4,reverbMode=2,reverbSync=sync)
                self.assertEqual('tapeLeftClock' in ids,kind==1)
                self.assertEqual('tapeRightClock' in ids,kind==1)
                self.assertEqual('tapeRatio' in ids,kind>=2)
                self.assertEqual('delayMode' in ids,kind==0)
                self.assertEqual('delaySeconds' in ids,kind!=1 and sync==0)
                self.assertEqual('delayBeats' in ids,kind!=1 and sync==1)
                self.assertEqual('reverbPredelayMs' in ids,sync==0)
                self.assertEqual('reverbBeats' in ids,sync==1)
        for kind in range(7):
            ids=active('STEP 1 / 2',chorusType=kind)
            self.assertEqual('chorusRateHz' in ids,kind!=0)
            self.assertEqual('chorusBalance' in ids,kind==4)
            self.assertEqual('chorusCrossoverHz' in ids,kind==4)
        for mode in range(4):
            ids=active('STEP 1 / 2',reverbMode=mode)
            self.assertEqual('reverbMix' in ids,mode!=0)
            self.assertEqual('reverbFeedback' in ids,mode>=2)
        for kind in range(26):
            ids=active('STEP 2 / 2',distortionType=kind,atomizerMode=0)
            self.assertEqual('drive' in ids,kind!=0)
            self.assertNotIn('atomizerMix',ids)
            for character in range(9):
                ids=active('STEP 2 / 2',distortionType=kind,characterType=character)
                self.assertEqual('characterTuneHz' in ids,character in (0,7,8))
                self.assertEqual('characterAmount' in ids,character in (0,7,8))
        for kind in range(1,17):self.assertIn('atomizerMix',active('STEP 2 / 2',atomizerMode=kind))
        for kind in range(12):
            ids=active('FX FILTER BANK',filterBankType=kind)
            self.assertEqual('frequencyShiftHz' in ids,kind==2)
            self.assertEqual('vowelMorph' in ids,kind==3)
            self.assertEqual('combNote' in ids,kind==4)
            self.assertEqual('filterBankShapeL' in ids,5<=kind<=8)
            self.assertEqual('filterBankSlope' in ids,kind>=9)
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

    def test_fx_selectors_cover_native_ranges_and_recovered_presets(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_effects import CHOICES, specifications
        params={p['id']:p for p in self.params}
        for name,choices in CHOICES.items():
            parameter=params['effects.'+name];spec=specifications()[name]
            self.assertEqual(parameter.get('menuChoices',parameter.get('choices')),choices,name)
            self.assertEqual(len(choices),int(spec['high']-spec['low'])+1,name)
            self.assertEqual(parameter['min'],spec['low'],name)
            self.assertEqual(parameter['max'],spec['high'],name)
        self.assertEqual(CHOICES['reverbType'],['Ambience','Small Room','Large Room','Hall'])
        self.assertEqual(len(CHOICES['distortionType']),26)
        self.assertEqual(len(CHOICES['delayMode']),23)
        self.assertEqual(len(CHOICES['filterBankType']),12)
        for name in ['eqLowGainDb','eqMidGainDb','eqHighGainDb']:
            self.assertEqual((params['effects.'+name]['min'],params['effects.'+name]['max']),(-24,24))
        self.assertEqual(params['effects.atomizerTranspose']['unit'],'st')
        self.assertEqual(params['effects.frequencyShiftHz']['min'],-20000)

    def test_all_fx_bypass_buttons_bind_persistent_native_controls(self):
        names=['distortion','filterBank','character','eq','chorus','phaser','delay','reverb','atomizer']
        params={p['id']:p for p in self.params}
        slots={self.params[s['index']]['id']:s for page in self.layout if page['section']=='FX' for s in page['slots']}
        for name in names:
            key='effects.'+name+'Enabled'
            self.assertIn(key,slots)
            self.assertEqual(params[key]['field'],key)
            self.assertEqual(params[key]['kind'],'bool')
            self.assertEqual(params[key]['default'],1)
            self.assertEqual((params[key]['min'],params[key]['max']),(0,1))
            self.assertEqual(slots[key]['style'],'fxmini')

    def test_legacy_filter_and_mod_views_keep_their_page_targets(self):
        self.assertFalse(NATIVE_TABS)
        pages={p['title']:p for p in self.layout}
        for title,position in [('DUAL FILTERS',(2,0)),('FOUR ENVELOPES',(3,0)),
                               ('LOW FREQUENCY OSCILLATORS',(3,1))]:
            page=pages[title]
            self.assertEqual((page['logical_function_key'],page['logical_subtab']),position)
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
                # Preset rows retain one shared flat face; it is chrome,
                # independent of every waveform/filter/LFO display.
                max_width=400 if cd['name']=='cell background' else 64
                if cd['name']=='cell background':
                    self.assertEqual(data['image'],'browser-cell.png')
                    self.assertEqual(bounds[2:],(400,48))
                self.assertLessEqual(bounds[2],max_width)
                self.assertLessEqual(bounds[3],48)
                with Image.open(PROJECT/'skins'/data['image']) as image:
                    self.assertLessEqual(image.width,max_width);self.assertLessEqual(image.height,48)
            elif cd['type']=='Button':
                buttons+=1
                for key in ('onImage','offImage'):
                    with Image.open(PROJECT/'skins'/data[key]) as image:self.assertEqual(image.size,bounds[2:])
            elif cd['type']=='Slider':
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
            self.assertEqual([n['componentData']['data']['buttonId'] for n in rows],list(range(len(choices))))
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
                    original,focus=definition['componentsData']
                    self.assertTrue(original['componentData']['type'].startswith('WheelOriginal'))
                    self.assertEqual(original['handle remapping']['map'],[{'key':'Data','value':actual}])
                    self.assertEqual(focus['componentData']['type'],'Focus')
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
        byid={p['id']:i for i,p in enumerate(self.params)}
        pages=[t for t in self.logical_pages if t['tabName'].startswith('ARP')]
        bank_size,height=(16,256) if NATIVE_TABS else (32,112)
        self.assertEqual(len(pages),32//bank_size)
        editor=self.defs['ArpStepEditor']
        template=[node for node in editor['componentsData'] if node['componentData']['type']!='Focus']
        self.assertEqual([n['componentData']['type'] for n in template],['XYPad','Label','Label'] if NATIVE_TABS else ['XYPad','Label'])
        pad,readout=template[:2]
        self.assertEqual(pad['bounds']['bounds'],f'0 0 72 {height}')
        self.assertEqual(readout['bounds']['bounds'],f'0 {height} {36 if NATIVE_TABS else 72} 18')
        if NATIVE_TABS:
            display=template[2]['componentData']['data']
            self.assertEqual((display['type'],display['handleName']),('Value','Data'))
        for bank,arp in enumerate(pages):
            nodes=arp['componentDefinition']['componentsData']
            editors=[n for n in nodes if n['componentData']['type']=='ArpStepEditor']
            self.assertEqual(len(editors),bank_size)
            for step,node in enumerate(editors,bank*bank_size):
                x=28+76*(step%16);y=208 if NATIVE_TABS else 208+194*(step//16)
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
        self.assertEqual([tab['tabName'] for tab in tabs],['ARP1-16','ARP17-32'])
        rows=[row for row in self.native_qlinks['Screen Mode Q-Links']['map']
              if row['Tab']==4 and row['SubTab'] in (4,5)]
        self.assertEqual([row['SubTab'] for row in rows],[4,5])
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
            extra={'filter1.graph.offset','filterCutoffLink'} if f else {'analogDriveRaw'}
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
            self.assertEqual(root['bounds']['bounds'],f'{38+628*f} 144 576 192')
            self.assertEqual(root['bounds']['acceptsHWFocus'],'No')
            gate=f'Parameter {byid[f"visual.filter{f}.available"]}'
            self.assertIn(f'IndexedEnabling/1/2/{gate}',root['bounds']['additionalInvalidatingHandles'])
            unavailable=[n for n in nodes if n['componentData']['name']=='Unavailable filter model' and f'IndexedEnabling/0/2/{gate}' in n['bounds'].get('additionalInvalidatingHandles',[])]
            self.assertEqual(len(unavailable),1)
            for slot in page['slots']:
                self.assertFalse(slot['x']<614+628*f and 38+628*f<slot['x']+slot['w'] and slot['y']<336 and 144<slot['y']+slot['h'])
        import mpc_native_curves
        zero_y=144+math.floor(mpc_native_curves.native_y((0-graphics.FILTER_DB_MIN)/(graphics.FILTER_DB_MAX-graphics.FILTER_DB_MIN),192))
        zero_db=[shape for shape in page['static_shapes'] if shape['kind']=='line' and shape['colour']=='ff62666e' and all(p[1]==zero_y for p in shape['points'])]
        self.assertEqual(len(zero_db),2)
        self.assertFalse(any(n['componentData']['name'].endswith('cutoff resonance editor') for n in self._components()))
        self.assertNotIn('filter-touch.png',self._image_references())

    def test_main_has_both_filter_pairs_and_browser_uses_three_columns(self):
        main=next(p for p in self.layout if p['section']=='MAIN')
        byid={p['id']:i for i,p in enumerate(self.params)}
        knobs={s['index'] for s in main['slots'] if s['style']=='mainfilter'}
        self.assertEqual(knobs,{byid[k] for k in ['cutoffHz','resonanceQ','cutoff2Hz','resonance2Q']})
        self.assertEqual(sum(s['style']=='macro' for s in main['slots']),8)
        rows=[s for s in main['slots'] if self.params[s['index']]['id'].startswith('browser.load.')]
        self.assertEqual(len(rows),21)
        self.assertEqual(len({s['x'] for s in rows}),3)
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
        self.assertTrue({f'wavetable{osc}.interpolate' for osc in range(3)}<=more_ids)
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
            if osc==1:
                for family in range(2,8):expected[family].update({'ti2WaveFmAmount','source1.wavetable.fmMode'})
            for family in range(8):
                controls={self.params[slot['index']]['id'] for slot in source['slots'] if slot.get('family')==family and slot['style'] in ('sourceRow','classicShape','classicDual','sourceFMMode')}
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
                            self.assertEqual(f'wavetable{osc}.sharpness' in source_ids,family>=2)
                            self.assertEqual('ti2WaveFmAmount' in source_ids,osc==1 and family>=2)
                            self.assertEqual('source1.wavetable.fmMode' in source_ids,osc==1 and family>=2)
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
                self.assertEqual(len(matching),1,(page['title'],self.params[slot['index']]['id'],bounds))
                gates=matching[0]['bounds'].get('additionalInvalidatingHandles',[])
                if slot['style'] in ('source.tableSelector','sourceFMMode'):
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
                self.assertEqual(f'NonZero/Parameter {caption}' in gates,active<8)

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
                    self.assertEqual(slot['caption'],caption)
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
        row_styles={'sourceRow','classicDual','classicShape','sourceFMMode'}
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
                columns={1:[1112],2:[976,1112],3:[840,976,1112]}[(count+3)//4]
                positions=[(x,y) for x in columns for y in (142,260,378,496)]
                if osc==1 and family>=2:
                    positions.remove((1112,496))
                    expected=set(positions[:count-1])|{(1112,496)}
                else:expected=set(positions[:count])
                self.assertEqual({(slot['x'],slot['y']) for slot in controls},expected)
                self.assertEqual(count,len(expected))
                for slot in controls:
                    self.assertEqual((slot['w'],slot['h']),(128,110))
                    definition=self._control_definition(page,slot)
                    self.assertFalse(definition['ignoreMousePresses'])
                    if slot['style']=='sourceFMMode':
                        bodies=[node for node in definition['componentsData'] if node['componentData']['type'] in self.defs]
                        self.assertEqual(len(bodies),1)
                        self.assertEqual(bodies[0]['bounds']['bounds'],'0 30 128 48')
                        self.assertEqual(self.params[slot['index']]['choices'],['Frequency','Phase'])
                        self.assertIn(f'ChoicePanel{slot["index"]}',self.defs)
                        continue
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
        row_styles={'sourceRow','classicDual','classicShape','sourceFMMode'}
        expected_aliases=[[0,0,0,1,0,1,0,1],[1,1,1,1,1,2,1,2],[0,1,0,1,1,1,1,1]]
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
            self.assertEqual(len(scopes),len(backdrops)*32)
            for family,layout_alias in enumerate(expected_aliases[osc]):
                controls=[s for s in page['slots'] if s['style'] in row_styles and s.get('family') in (None,family)]
                self.assertEqual((len(controls)+3)//4-1,layout_alias)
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
                self.assertEqual(len(active),32)
                for point in range(0,96,3):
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
        self.assertEqual(len(scopes),3*32)
        for osc in range(3):
            for point in range(0,96,3):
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
        self.assertEqual(len(switches),2)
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
                    self.assertEqual(len(active),int(first_mode==0 and second_mode!=1))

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
                if is_selector:
                    for action in definition['actions']:
                        target=resolve(action['handleName'],handle)
                        if action['handler']=='Show Overlay' and action['additionalData']=='menu overlay':
                            targets.add(target)
                        elif action['handler']=='Toggle Switch' and target and target.startswith('Parameter '):
                            identity=self.params[int(target.split()[-1])]['id']
                            if identity.startswith('ui.choice.') and identity.endswith('.open'):
                                targets.add(f'Parameter {byid[identity[len("ui.choice."):-len(".open")]]}')
                            elif original_key=='BrowserCurrent' and identity=='ui.presets.open':targets.add(handle)
                if targets:
                    self.assertEqual(targets,{handle},(key,targets,handle))
                    self.assertIsNotNone(handle,key)
                    self.assertTrue(handle.startswith('Parameter '),key)
                    result.append(dict(component=original_key,parameter=int(handle.split()[-1]),bounds=absolute,conditions=set(conditions),node=node,definition=definition,tab=tab,wheel=focus_owner))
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
        # All function-key pages and each independent More scene participate.
        self.assertEqual({n['tab'][0] for n in actual},set(range(6)))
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
        nodes=arp['componentDefinition']['componentsData'];settings=[n for n in nodes if n['componentData']['name']=='Arp setting']
        numeric=0
        for setting in settings:
            index=int(setting['handle remapping']['map'][0]['value'].split()[-1]);parameter=self.params[index]
            if parameter['kind'] in ('choice','bool') or parameter.get('menuChoices'):continue
            numeric+=1;children=self.defs[setting['componentData']['type']]['componentsData']
            bar=next(n for n in children if n['componentData']['type']=='Slider')
            value=next(n for n in children if n['componentData']['name']=='value')
            self.assertEqual(bar['bounds']['bounds'],'6 46 100 24')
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
                cells.sort(key=lambda item:item[0]);self.assertEqual([p for p,n in cells],list(range(0,points,3)))
                for (_,a),(_,b) in zip(cells,cells[1:]):
                    ar=tuple(map(float,a['_native_curve_cell']['bounds']['bounds'].split()))
                    br=tuple(map(float,b['_native_curve_cell']['bounds']['bounds'].split()))
                    self.assertEqual(ar[0]+ar[2]-1,br[0],'Adjacent native clips share exactly one pixel column')
                    self.assertEqual(ar[1:],br[1:])
                    self.assertEqual(a['componentData']['data']['pitchEnvelopeSustainHandle'],b['componentData']['data']['pitchEnvelopeLevel1Handle'])
        self.assertGreater(count,0)
        forbidden=('wave-line','wave-wide','wave-source','wave-overview','filter-line','filter-detail','filter-red','filter-grey','lfo-line','table-line','table-source','table-selected','table-perspective','source-scan-touch')
        self.assertFalse({name for name in self._image_references() if name.startswith(forbidden)})

    def test_signal_views_use_native_geometry_and_four_bound_editable_envelopes(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        envelope=next(t for t in self.logical_pages if t['fnKeyIndex']==3 and t['fnKeySubIndex']==0)
        widgets=[n for n in self._native_leaves(envelope['componentDefinition']['componentsData']) if n['componentData']['type']=='Envelope']
        self.assertEqual(len(widgets),4)
        for node,prefix in zip(widgets,('amplitude','filterEnvelope','modEnvelope0','modEnvelope1')):
            data=node['componentData']['data'];self.assertEqual(data['envelopeType'],'ADSR')
            self.assertEqual(data['lineWidth'],5)
            for stage in ('attack','decay','sustain','release'):self.assertEqual(data[stage+'Handle'],f'Parameter {byid[prefix+"."+stage]}')
        lfo=next(t for t in self.logical_pages if t['fnKeyIndex']==3 and t['fnKeySubIndex']==1)
        curves=[n for n in self._native_leaves(lfo['componentDefinition']['componentsData']) if n['componentData']['type']=='Envelope' and n['componentData']['data']['envelopeType']=='Pitch']
        self.assertEqual(len(curves),2*32)
        self.assertTrue(all(tuple(map(float,n['_native_curve_cell']['bounds']['bounds'].split()))[2:]==(19,192) for n in curves))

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
            envelope,=visual_instance_children(node,self.defs)
            self.assertEqual(envelope['componentData']['data']['scaleColour'],'00000000')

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

    def test_native_tab_sections_keep_filters_independent_and_settings_last(self):
        self._require_native_tabs()
        import mpc_navigation
        self.assertEqual(mpc_navigation.FUNCTION_KEYS,('MAIN','OSC','FILTER','MOD','FX','ARP'))
        self.assertEqual([mpc_navigation.function_section(section) for section in ('FILTER','ENV','LFO')],
                         ['FILTER','MOD','MOD'])
        self.assertEqual(mpc_navigation.NATIVE_FUNCTION_KEYS,
                         ('MAIN','OSC','FILTER','MATRIX','FX','SETTINGS'))
        expected=[('MAIN',0,0),('OSC',1,0),('OSC COMMON',1,1),
                  ('FILTER',2,0),('FILTER COMMON',2,1),
                  ('ENV',3,0),('LFO',3,1),('MATRIX',3,2),('ARP1-16',3,3),('ARP17-32',3,4),
                  ('FX',4,0),('STEP 2 / 2',4,1),
                  ('SETTINGS',5,0)]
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

    def test_native_tab_patch_and_master_use_separate_bindings(self):
        self._require_native_tabs()
        byid={param['id']:index for index,param in enumerate(self.params)}
        controls={key:byid[key] for key in ('gain','project.masterVolume')}
        self.assertEqual(controls['gain'],0)
        patch=self.params[0]
        self.assertEqual((patch['name'],patch['field']),('Patch','gain'))
        master=self.params[controls['project.masterVolume']]
        self.assertEqual((master['min'],master['default'],master['max']), (0,92,127))
        self.assertEqual(master['maximumDb'],12)
        self.assertNotIn('field',master)
        page=next(page for page in self.layout if page['kind']=='settings')
        slots={slot['index']:slot for slot in page['slots']}
        for key,caption in [('gain','PATCH GAIN'),('project.masterVolume','MASTER VOLUME')]:
            index=controls[key]
            definition=self._control_definition(page,slots[index])
            name,=[node for node in definition['componentsData'] if node['componentData']['name']=='name']
            self.assertEqual(name['componentData']['data']['text'],caption)
        for tab in self.logical_pages:
            if tab['tabName']=='SETTINGS':continue
            types={node['componentData']['type'] for node in tab['componentDefinition']['componentsData']}
            self.assertTrue({*(f'p{index}-mixerMain' for index in controls.values()),
                             'HeaderPatch','HeaderMaster'}.isdisjoint(types))

    def test_native_tab_settings_complexity_and_capacity_are_readonly(self):
        self._require_native_tabs()
        page=next(page for page in self.layout if page['kind']=='settings')
        native_tab=next(tab for tab in self.native_tui['tabs']
                        if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
        nodes=native_tab['componentDefinition']['componentsData']
        by_name={node['componentData']['name']:node for node in nodes}
        names={'visual.patchComplexity':'Patch complexity level',
               'visual.patchCapacity':'Patch reference capacity',
               'visual.patchNoteLimit':'Patch note limit',
               'visual.patchFx':'Patch global effects'}
        targets=set(self._native_screen_qlinks(native_tab).values())
        for identity,name in names.items():
            index=next(i for i,p in enumerate(self.params) if p['id']==identity)
            parameter=self.params[index]
            self.assertTrue(parameter['readonly'])
            self.assertNotIn(index,targets)
            node=by_name[name]
            self.assertEqual(node['componentData']['data']['type'],'Value')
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

    def test_native_tab_settings_health_lights_are_independent_and_readonly(self):
        self._require_native_tabs()
        page=next(page for page in self.layout if page['kind']=='settings')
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
        for title,red_states in (('AUDIO ENGINE',{1,2}),('VOICE STEAL',{2,3})):
            label=nodes[title+' status']
            self.assertEqual(label['componentData']['data']['text'],title)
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
                    self.assertLessEqual(y+h,72)
                    self.assertEqual((w,h),(14,14))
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
        self.assertEqual((tab['tabName'],tab['fnKeyIndex'],tab['fnKeySubIndex']),('SETTINGS',5,0))
        slots={self.params[slot['index']]['id']:slot for slot in page['slots']}
        self.assertIn('keyMode',slots)
        self.assertIn(f'ChoicePanel{byid["keyMode"]}',self.defs)
        self.assertEqual(self.params[byid['keyMode']]['choices'],
                         ['Poly','Mono 1','Mono 2','Mono 3 (Legato)','Mono 4 (Legato)','Hold'])
        glide=self.params[byid['tiModulation.portamento']]
        self.assertFalse(glide.get('readonly',False))
        self.assertEqual((glide['min'],glide['max'],glide['menuChoices'][0]),(0,127,'Off'))
        definition=self._control_definition(page,slots['tiModulation.portamento'])
        self.assertTrue(any(child['componentData']['type']=='Knob' for child in definition['componentsData']))
        self.assertNotIn(f'ChoicePanel{byid["tiModulation.portamento"]}',self.defs)
        links=self._native_screen_qlinks(tab)
        self.assertEqual([links[f'Q-Link {n}'] for n in (9,10,13,14)],
                         [byid[key] for key in ('gain','project.masterVolume','keyMode','tiModulation.portamento')])
        envelope=next(page for page in self.layout if page['kind']=='envelopepanels')
        self.assertEqual(len(envelope['slots']),18)
        self.assertTrue({byid[key] for key in ('ui.voice.mono','keyMode','tiModulation.portamento')}.isdisjoint(
            slot['index'] for slot in envelope['slots']))
        self.assertFalse(any(slot['index']==byid['ui.voice.mono'] for page in self.layout for slot in page['slots']))
        amp={self.params[slot['index']]['id']:slot for slot in envelope['slots'] if slot['x']<628 and slot['y']<340}
        self.assertEqual(set(amp),{'amplitude.attack','amplitude.decay','amplitude.sustain','amplitude.release',
                                   'amplitudeVelocityAmount','ti2Amplitude3'})
        for identity in ('amplitudeVelocityAmount','ti2Amplitude3'):
            definition=self._control_definition(envelope,amp[identity])
            self.assertTrue(any(node['componentData']['type']=='Knob' for node in definition['componentsData']))
        detail=next(page for page in self.layout if page['title']=='AMPLITUDE DETAIL')
        self.assertTrue(detail['native_hidden'])
        self.assertNotIn('NativeMoreScene9',self.defs)

    def test_native_tab_settings_has_project_engine_controls(self):
        self._require_native_tabs()
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        page=next(page for page in self.layout if page['kind']=='settings')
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
        index=byid['project.engineWorkerCount']
        handle=f'Parameter {index}'
        self.assertEqual(self.params[index]['choices'],['1','2','4'])
        for choice,workers in enumerate((1,2,4)):
            node=next(node for node in children if node['componentData']['name']==f'Engine workers {workers}')
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':handle}])
            data=node['componentData']['data']
            self.assertEqual((data['buttonId'],data['numButtonsInGroup']),(choice,3))
        visible={slot['index'] for page in self.layout for slot in page['slots']}
        for identity in ('project.neonVoiceBatching','project.sharedUnisonFilter'):
            self.assertNotIn(byid[identity],visible)
            self.assertEqual(self.params[byid[identity]]['default'],1)

    def test_native_tab_main_has_overview_soft_knobs_and_filter_controls(self):
        self._require_native_tabs()
        byid={param['id']:index for index,param in enumerate(self.params)}
        page=next(page for page in self.layout if page.get('main_overview'))
        self.assertEqual((page['kind'],page['section']),('performance','MAIN'))
        tab=self._page_tab(page)
        self.assertEqual((tab['fnKeyIndex'],tab['fnKeySubIndex']),(0,0))
        children=tab['componentDefinition']['componentsData']
        self.assertEqual({n['componentData']['name'] for n in children
                          if n['componentData']['name'].endswith('wavetable surface')},
                         {f'Overview source {osc} wavetable surface' for osc in (1,2,3)})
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
            available=f'Parameter {byid[f"ui.qlink.{12+index}"]}'
            readout=f'Parameter {byid[f"ui.qlink.{4+index}"]}'
            node=next(n for n in children if n['componentData']['name']==f'Soft Knob {index+1}')
            self.assertEqual(qlinks[f'Q-Link {9+index}'],dial)
            physical=program_qlinks[f'Q-Link {index+1}']
            self.assertEqual(aliases.get(physical,physical),dial)
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {dial}'}])
            self.assertCountEqual(node['bounds']['additionalInvalidatingHandles'],
                                  [browser,f'IndexedEnabling/1/2/{available}'])
            caption_node=next(n for n in children if n['componentData']['name']=='Soft knob assignment'
                              and n['componentData']['data']['handleName']==caption)
            readout_node=next(n for n in children if n['componentData']['name']=='Soft knob value'
                               and {'key':'Data','value':readout} in n['handle remapping']['map'])
            self.assertEqual(caption_node['componentData']['data']['type'],'Value')
            selector=next(n for n in children if n['componentData']['name']==f'Wheel selector: Soft Knob {index+1} label')
            identity=f'tiModulation.softName{index}'
            target=byid[identity]
            names=self.params[target]['menuChoices']
            self.assertEqual((len(names),names[0],names[36],names[-1]),
                             (88,'Auto (assignment)','Mix','Speaker'))
            self.assertIn(f'IndexedEnabling/1/2/Parameter {byid["tiModulation.enabled"]}',
                          selector['bounds']['additionalInvalidatingHandles'])
            self.assertEqual(selector['handle remapping']['map'],
                             [{'key':'Data','value':f'Parameter {byid["ui.choice."+identity+".cursor"]}'}])
            trigger=self.defs[selector['componentData']['type']]['componentsData'][0]
            trigger_def=self.defs[trigger['componentData']['type']]
            self.assertEqual(trigger_def['actions'],[{'version':1,'onAction':'Mouse Down','handler':'Toggle Switch',
                             'handleName':f'Parameter {byid["ui.choice."+identity+".open"]}','additionalData':''}])
            self.assertEqual(trigger_def['componentsData'][0]['componentData']['data']['handleName'],caption)
            choice_panel=self.defs[f'ChoicePanel{target}']
            self.assertTrue(any(n['componentData']['type'].startswith('SoftKnobChoiceOptions')
                                for n in choice_panel['componentsData']))
            for label in (caption_node,readout_node):
                self.assertEqual(label['bounds']['acceptsHWFocus'],'No')
                self.assertIn(browser,label['bounds']['additionalInvalidatingHandles'])
        self.assertEqual([qlinks[f'Q-Link {n}'] for n in range(13,17)],
                         [byid[key] for key in ('cutoffHz','resonanceQ','ui.filter2.cutoffOrOffset','resonance2Q')])
        filters={self.params[slot['index']]['id']:slot for slot in page['slots'] if slot['style']=='mainCompact'}
        self.assertEqual(set(filters),{'cutoffHz','resonanceQ','cutoff2Hz','resonance2Q','filter1.graph.offset'})
        self.assertEqual(filters['cutoff2Hz']['link_state'],0)
        self.assertEqual(filters['filter1.graph.offset']['link_state'],1)
        for key in ('cutoff2Hz','filter1.graph.offset'):
            self.assertEqual(filters[key]['component_index'],byid['ui.filter2.cutoffOrOffset'])
        for key in ('resonanceQ','resonance2Q'):
            param=self.params[byid[key]]
            self.assertEqual((param['min'],param['max'],param['unit']),(.5,10,'Q'))
        for title,prefix in [('AMP ENVELOPE','amplitude'),('FILTER ENVELOPE','filterEnvelope')]:
            node=next(n for n in children if n['componentData']['name']==title)
            self.assertTrue(node['componentData']['type'].startswith('SharedADSREnvelope'))
            data=visual_instance_children(node,self.defs)[0]['componentData']['data']
            self.assertEqual(data['envelopeType'],'ADSR')
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
            self.assertIn(browser,node['bounds']['additionalInvalidatingHandles'])
            for stage in ('attack','decay','sustain','release'):
                self.assertEqual(data[stage+'Handle'],f'Parameter {byid[prefix+"."+stage]}')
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

        for key in (f'p{byid["gain"]}-mixerMain',f'p{byid["project.masterVolume"]}-mixerMain',
                    'TISoftKnob0','SourceMode0','SourceTableSelector0','SourceFMHeader',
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
        for identity in ('cutoff2Hz','filter1.graph.offset'):
            definition=self.defs[f'p{byid[identity]}-filtermini']
            outline(definition)
            action=next(item for item in definition['actions'] if item['handler']=='Q-Link')
            self.assertEqual(action['handleName'],f'Parameter {index}')

    def test_native_tab_osc_section_mounts_common_separately_from_the_three_editors(self):
        self._require_native_tabs()
        byid={param['id']:index for index,param in enumerate(self.params)}
        registered=[tab for tab in self.logical_pages if tab['fnKeyIndex']==1]
        self.assertEqual([(tab['tabName'],tab['fnKeySubIndex']) for tab in registered],
                         [('OSC',0),('OSC COMMON',1)])
        page=next(page for page in self.layout if page.get('combined_sources'))
        self.assertEqual((page['title'],page['source_ids'],page['page_id']),('OSCILLATORS',[0,1,2],2))
        self.assertEqual(self._page_tab(page),registered[0])
        reserved=[(p['title'],p['page_id']) for p in self.layout
                  if p['section']=='OSC' and p.get('native_hidden')]
        self.assertEqual(reserved,[('OSC MIX',1),('OSC 2',3),('OSC 3',4)])
        self.assertFalse(any(tab['tabName']=='OSC MIX' for tab in self.logical_pages))
        common=next(page for page in self.layout if page['title']=='OSC COMMON')
        self.assertEqual(common['page_id'],5)
        self.assertFalse(common['is_more'])
        self.assertFalse(page.get('has_more',False))
        self.assertEqual(self._page_tab(common),registered[1])
        self.assertIn('oscillatorSectionGain',{self.params[slot['index']]['id'] for slot in common['slots']})
        controls=registered[0]['componentDefinition']['componentsData']
        names={node['componentData']['name'] for node in controls}
        self.assertTrue({'MORE  >','OSC COMMON'}.isdisjoint(names))
        self.assertNotIn('NativeMoreScene5',self.defs)
        alias_to_index={alias:index for index,alias in self.native_aliases.items()}
        qlink_row=next(row for row in self.native_qlinks['Screen Mode Q-Links']['map']
                       if (row['Tab'],row['SubTab'])==(2,1))
        self.assertEqual(qlink_row['Bank Direction'],'Column')
        links={key:alias_to_index.get(index,index) for key,index in qlink_row['Q-Links'].items()}
        self.assertEqual(page['bank_direction'],'Column')
        for osc,detune in enumerate((None,'detuneCents','oscillator3DetuneCents')):
            self.assertTrue({f'Source {osc+1} type',f'Source {osc+1} wavetable'}<=names)
            expected=[byid[f'source{osc}.algorithm'],byid[f'oscillator{osc+1}Semitones'],
                      byid[detune] if detune else byid['noiseLevel']]
            self.assertEqual([links[f'Q-Link {n+osc}'] for n in (13,9,5)],expected)
        self.assertEqual(links['Q-Link 16'],byid['unison'])
        mixer_parameters=('oscillatorMix','oscillator12Level','oscillator3Level','subLevel','noiseLevel','ringModLevel')
        self.assertEqual([links[f'Q-Link {slot}'] for slot in (1,2,3,4,5,8)],
                         [byid[key] for key in mixer_parameters])

    def _assert_source_control_children_fit(self,children,width,height):
        for child in children:
            x,y,w,h=map(float,child['bounds']['bounds'].split())
            self.assertGreaterEqual(min(x,y),0)
            self.assertLessEqual(x+w,width)
            self.assertLessEqual(y+h,height)

    def test_native_tab_osc_mixer_is_one_bound_row_under_the_editors(self):
        self._require_native_tabs()
        page=next(page for page in self.layout if page.get('combined_sources'))
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        keys=('oscillatorMix','oscillator12Level','oscillator3Level','subLevel',
              'subWaveform','noiseLevel','ringModLevel')
        indices=[byid[key] for key in keys]
        mixer=sorted((slot for slot in page['slots'] if slot['index'] in indices),key=lambda slot:slot['x'])
        self.assertEqual([slot['index'] for slot in mixer],indices)
        self.assertEqual({(slot['y'],slot['h']) for slot in mixer},{(530,88)})
        for first,second in zip(mixer,mixer[1:]):
            self.assertLessEqual(first['x']+first['w'],second['x'])
        for slot in mixer:
            if slot['index']==byid['subWaveform']:continue
            self.assertEqual(slot['style'],'sourceRow')
            children=self._control_definition(page,slot)['componentsData']
            self._assert_source_control_children_fit(children,slot['w'],slot['h'])
            dials=[child['componentData']['data'] for child in children if child['componentData']['type']=='Knob']
            self.assertEqual([dial['handleName'] for dial in dials],['Data'])

        sub_index=byid['subWaveform']
        self.assertEqual(mixer[4]['style'],'subWaveSwitch')
        self.assertNotIn(f'ChoicePanel{sub_index}',self.defs)
        children=self._page_tab(page)['componentDefinition']['componentsData']
        switches=[node for node in children if node['componentData']['name']=='Sub waveform']
        self.assertEqual(len(switches),2)
        first=byid['source0.algorithm']
        second=byid['source1.algorithm']
        details=byid['ui.osc.details']
        second_ranges=[]
        for node in switches:
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {sub_index}'}])
            gates=node['bounds']['additionalInvalidatingHandles']
            self.assertEqual(len(gates),2)
            self.assertIn(f'IndexedEnabling/0/8/Parameter {first}',gates)
            self.assertFalse(any(gate.endswith(f'/Parameter {details}') for gate in gates))
            second_ranges.extend(gate for gate in gates if gate.endswith(f'/Parameter {second}'))
        self.assertCountEqual(second_ranges,[f'IndexedEnabling/0/8/Parameter {second}',
                                            f'RangedEnabling/2/7/8/Parameter {second}'])

    def test_native_tab_mod_matrix_has_six_slots_with_three_routes_each(self):
        self._require_native_tabs()
        byid={param['id']:index for index,param in enumerate(self.params)}
        page,=[page for page in self.layout if page['kind']=='tiMatrix']
        modulation_tabs=[tab for tab in self.logical_pages if tab['fnKeyIndex']==3]
        self.assertEqual([(tab['tabName'],tab['fnKeySubIndex']) for tab in modulation_tabs],
                         [('ENV',0),('LFO',1),('MATRIX',2),('ARP1-16',3),('ARP17-32',4)])
        pages_by_title={entry['title']:entry for entry in self.layout}
        envelope=pages_by_title['FOUR ENVELOPES']
        lfo=pages_by_title['LOW FREQUENCY OSCILLATORS']
        self.assertEqual([self._page_tab(entry) for entry in (envelope,lfo,page)],modulation_tabs[:3])
        self.assertTrue(pages_by_title['AMPLITUDE DETAIL']['native_hidden'])
        self.assertEqual(len(self._native_screen_qlinks(modulation_tabs[0])),16)
        self.assertEqual(len(self._native_screen_qlinks(modulation_tabs[1])),16)
        tab=modulation_tabs[2]
        hidden=[entry['page_id'] for entry in self.layout if entry['section']=='MATRIX' and entry.get('native_hidden')]
        self.assertEqual(hidden,[9,*range(12,19)])
        slots={self.params[control['index']]['id']:control for control in page['slots']}
        expected=set()
        for slot in range(6):
            raw=f'ui.tiMatrix.{slot}.'
            native=f'matrix{slot}.'
            expected.update([raw+'source',native+'source'])
            for leg in range(3):
                expected.update([raw+f'dest{leg}',raw+f'amount{leg}',
                                 native+f'target{leg}.destination',native+f'target{leg}.amount'])
        self.assertEqual(set(slots),expected)
        self.assertEqual({slot['y'] for slot in slots.values()},set(range(125,506,76)))
        links=self._native_screen_qlinks(tab)
        self.assertEqual([links[f'Q-Link {n}'] for n in range(1,17)],
                         [byid[f'ui.matrix.qlink{n}'] for n in range(16)])
        selectors={entry['parameter']:entry for entry in self._native_dropdowns([page])}
        self.assertEqual(set(selectors),{control['index'] for control in slots.values()
                                         if control['style']=='modSelect'})
        for identity,control in slots.items():
            if control['style']=='modSelect' and not control['matrix_native']:
                available=byid[identity+'.available']
                self.assertIn(f'IndexedEnabling/1/2/Parameter {available}',
                              selectors[control['index']]['conditions'])

    def test_native_tab_handles_fit_the_mpc_parameter_range(self):
        self._require_native_tabs()
        limit=mpc_graphics.NATIVE_MPC_PARAMETER_LIMIT
        self.assertEqual(limit,4096)
        aliases=self.native_aliases
        self.assertEqual(list(aliases),list(range(limit,len(self.params))))
        self.assertEqual(len(aliases),len(set(aliases.values())))
        retired=set(mpc_graphics.bank_keys(1))
        self.assertTrue(all(index<limit and self.params[index]['id'] in retired for index in aliases.values()))
        used={int(match) for _,value in self.sdk_validation.walk(self.native_tui) if isinstance(value,str)
              for match in re.findall(r'\bParameter (\d+)\b',value)}
        self.assertTrue(used)
        self.assertLess(max(used),limit)
        for layout in self.native_qlinks['Screen Mode Q-Links']['map']:
            self.assertTrue(all(-1<=index<limit for index in layout['Q-Links'].values()))
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        for key in ('source0.algorithm','ui.choice.source0.algorithm.open','visual.curve.wave.0.end',
                    'visual.filter0.available','filterCutoffLink','visual.filter.frame'):
            self.assertIn(aliases[byid[key]],used,key)
        self.assertNotIn(aliases[byid['visual.filter.preview']],used)
        for bank in range(2):
            for channel in range(2):
                for point in mpc_graphics.NATIVE_FILTER_PREVIEW_PARAMETER_POINTS:
                    key=mpc_graphics.native_filter_preview_key(bank,channel,point)
                    self.assertEqual(aliases[byid[key]] in used,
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
                self.assertIn(aliases.get(index,index),used,key)

    def test_native_tab_oscillator_knobs_bind_directly_in_every_mode(self):
        self._require_native_tabs()
        import mpc_source_grid
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(page for page in self.layout if page.get('combined_sources'))
        nodes=self._page_tab(page)['componentDefinition']['componentsData']
        more=f'IndexedEnabling/0/2/Parameter {byid["ui.osc.details"]}'
        algorithms=tuple(f'/Parameter {byid[f"source{osc}.algorithm"]}' for osc in range(3))
        for osc,algorithm in enumerate(algorithms):
            section=mpc_source_grid.SECTION_LEFT[osc]
            layout=[mpc_source_grid.section_layout(osc,mode) for mode in range(8)]
            indices={byid[key] for controls in layout for key,_,_,_,_ in controls}
            bindings=[]
            for node in nodes:
                kind=node['componentData']['type']
                self.assertFalse(kind.endswith('-sharedKnob'))
                match=re.match(r'^p(\d+)-(sourceRow|classicShape|classicDual|sourceFMMode)(?:-|$)',kind)
                if not match:
                    continue
                index=int(match[1]);style=match[2]
                if index not in indices:
                    continue
                self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
                x,y,w,h=map(int,node['bounds']['bounds'].split())
                self.assertEqual((w,h),(mpc_source_grid.SECTION_CONTROL_WIDTH,84))
                self.assertTrue(section<=x<x+w<=section+mpc_source_grid.SECTION_WIDTH)
                self.assertIn(y,(352,438))
                self.assertLessEqual(y+h,530)
                visibility=node['bounds'].get('additionalInvalidatingHandles',[])
                self.assertNotIn(more,visibility)
                gates=[gate for gate in visibility if gate.endswith(algorithms)]
                self.assertTrue(all(gate.endswith(algorithm) for gate in gates))
                self.assertLessEqual(len(gates),1)
                minimum,maximum=0,7
                if gates:
                    indexed=re.fullmatch(r'IndexedEnabling/(\d+)/8/Parameter \d+',gates[0])
                    if indexed:
                        minimum=maximum=int(indexed[1])
                    else:
                        ranged=re.fullmatch(r'RangedEnabling/(\d+)/(\d+)/8/Parameter \d+',gates[0])
                        self.assertIsNotNone(ranged,gates[0])
                        minimum,maximum=map(int,ranged.groups())
                children=self.defs[kind]['componentsData']
                self._assert_source_control_children_fit(children,w,h)
                if style!='sourceFMMode':
                    dials=[child['componentData']['data'] for child in children
                           if child['componentData']['type']=='Knob']
                    self.assertEqual([(dial['knobType'],dial['handleName']) for dial in dials],
                                     [('GenericNoLabel','Data')])
                if style=='classicDual':
                    region=byid[f'source{osc}.classic.pulseRegion']
                    captions={child['componentData']['data']['text']:child['bounds']['additionalInvalidatingHandles']
                              for child in children if child['componentData']['name'].startswith('name ')}
                    self.assertEqual(captions,{text:[f'IndexedEnabling/{state}/2/Parameter {region}']
                                               for state,text in enumerate(('WAVE TYPE','PULSE WIDTH'))})
                bindings.append((index,style,x,y,minimum,maximum))
            for mode in range(8):
                with self.subTest(oscillator=osc+1,mode=mode):
                    active=[(index,style,x,y) for index,style,x,y,lo,hi in bindings if lo<=mode<=hi]
                    expected=[(byid[key],style,x,y) for key,_,style,x,y in layout[mode]]
                    slots=[(slot['index'],slot['style'],slot['x'],slot['y']) for slot in page['slots']
                           if slot.get('source')==osc and slot.get('family')==mode
                           and slot['style'] not in ('source.tableSelector','source.fmSelector')]
                    self.assertEqual(len({(x,y) for _,_,x,y in active}),len(active))
                    self.assertEqual({y for _,_,_,y in active},set(mpc_source_grid.SECTION_GRID_Y))
                    self.assertCountEqual(active,expected)
                    self.assertCountEqual(slots,expected)

    def test_native_tab_filter_common_mounts_as_its_own_step(self):
        self._require_native_tabs()
        import mpc_filter_panels
        pages={page['title']:page for page in self.layout}
        primary,common=(pages[title] for title in ('DUAL FILTERS','FILTER COMMON'))
        self.assertEqual((primary['section'],primary['function_key'],primary['subtab'],primary['page_id']),
                         ('FILTER',2,0,6))
        self.assertEqual((common['section'],common['function_key'],common['subtab'],common['page_id']),
                         ('FILTER',2,1,7))
        self.assertFalse(primary.get('has_more',False))
        self.assertFalse(common['is_more'])
        tabs=[tab for tab in self.logical_pages if tab['fnKeyIndex']==2]
        self.assertEqual([(tab['tabName'],tab['fnKeySubIndex']) for tab in tabs],
                         [('FILTER',0),('FILTER COMMON',1)])
        self.assertEqual([self._page_tab(page) for page in (primary,common)],tabs)
        self.assertNotIn('NativeMoreScene7',self.defs)
        root=tabs[0]['componentDefinition']['componentsData']
        self.assertFalse(any(node['componentData']['name'] in ('FILTER COMMON','MORE  >')
                             for node in root))
        states={node['componentData']['type'] for node in tabs[1]['componentDefinition']['componentsData']
                if node['componentData']['type'].startswith('FilterSettingsState')}
        self.assertEqual(states,{f'FilterSettingsState{index}' for index in range(3)})
        self.assertEqual({self.params[slot['index']]['id'] for slot in common['slots']},
                         {pair[0] for group in mpc_filter_panels.GROUPS for pair in group if pair})
        byid={parameter['id']:index for index,parameter in enumerate(self.params)}
        expected=['filter1KeyTracking','filter2KeyTracking',None,None,
                  'filter1EnvelopeOctaves','filter2EnvelopeOctaves',None,None,
                  'resonanceQ','resonance2Q',None,None,
                  'cutoffHz','ui.filter2.cutoffOrOffset','filter1Mode','filter2Mode']
        self.assertEqual(self._native_screen_qlinks(tabs[0]),
                         {f'Q-Link {slot}':byid[identity] if identity else -1
                          for slot,identity in enumerate(expected,1)})
        self.assertEqual(self._native_screen_qlinks(tabs[1]),
                         {f'Q-Link {slot}':-1 for slot in range(1,17)})

    def test_native_tab_filter_link_selects_direct_cutoff_or_offset(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(page for page in self.layout if page['kind']=='filterpanels')
        nodes=self._page_tab(page)['componentDefinition']['componentsData']
        for channel,identity in enumerate(('resonanceQ','resonance2Q')):
            index=byid[identity]
            resonance=next(slot for slot in page['slots'] if slot['index']==index)
            self.assertEqual(resonance['caption'],'RESONANCE')
            self.assertEqual(self.params[index]['unit'],'Q')
            definition=self._control_definition(page,resonance)
            value=next(child for child in definition['componentsData'] if child['componentData']['name']=='value')
            self.assertEqual(value['componentData']['data']['handleName'],'WithSuffix[ Q]/Data')
            effective=byid[f'visual.filter{channel}.q']
            readout=next(n for n in nodes if n['componentData']['name']=='Effective q'
                         and {'key':'Data','value':f'Parameter {effective}'} in n['handle remapping']['map'])
            self.assertEqual(readout['bounds']['acceptsHWFocus'],'No')
            self.assertTrue(self.params[effective]['readonly'])
        states={slot['link_state']:slot for slot in page['slots'] if slot.get('link_state') is not None}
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
        graph_pages={'PERFORMANCE':144,'OSCILLATORS':96,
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
                        and not node['componentData']['name'].startswith('Wavetable ')]
                self.assertEqual(len(curves),count)
                if title=='PERFORMANCE':
                    preview_open=f'IndexedEnabling/0/2/Parameter {byid["ui.presets.open"]}'
                    for node in curves:
                        name=node['componentData']['name']
                        match=re.fullmatch(r'Overview source (\d) scope (\d+) native envelope',name)
                        if match:
                            oscillator,point=map(int,match.groups())
                            self._assert_native_curve(node,self._curve_ids(mpc_graphics,'wave',oscillator-1,point,96))
                            self.assertEqual(node['_native_curve_cell']['bounds']['bounds'],
                                             f'{31+416*(oscillator-1)+4*point} 200 13 240')
                        else:
                            self.assertRegex(name,r'^Main Filter [12] curve \d+ native envelope$')
                            self._assert_native_curve(node,line_width=2)
                        self.assertIn(preview_open,node['bounds']['additionalInvalidatingHandles'])
                    frame=byid['visual.filter.frame']
                    for channel in range(2):
                        x=366+270*channel
                        for layer,bank in enumerate((None,0,1)):
                            kind=f'MainFilterResponse{channel}_{layer}'
                            plot=next(node for node in children if node['componentData']['type']==kind)
                            self.assertEqual(plot['bounds']['bounds'],f'{x} 493 241 55')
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
                                                 f'{x+30*index} 493 31 55')
                    continue
                if title=='LOW FREQUENCY OSCILLATORS':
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
                if title!='DUAL FILTERS':
                    for curve in curves:self._assert_native_curve(curve)
                    continue
                self.assertTrue(page['native_filter_curve'])
                frame_index=byid['visual.filter.frame']
                frame=self.params[frame_index]
                self.assertEqual(frame['kind'],'choice')
                self.assertTrue(frame['readonly'])
                self.assertEqual((frame['min'],frame['max'],frame['default']),(0,2,0))
                self.assertEqual(frame['choices'],['Detail','Preview A','Preview B'])
                old_flag=byid['visual.filter.preview']
                bound_samples=set()
                for channel in range(2):
                    x=38+628*channel
                    available=byid[f'visual.filter{channel}.available']
                    for layer,(bank,suffix,layer_label,points,cell_count) in enumerate(filter_layers):
                        kind=f'FilterResponse{suffix}{channel}'
                        plot=next(n for n in children if n['componentData']['type']==kind)
                        self.assertEqual(plot['bounds']['bounds'],f'{x} 144 576 192')
                        gates=plot['bounds']['additionalInvalidatingHandles']
                        self.assertIn(f'IndexedEnabling/1/2/Parameter {available}',gates)
                        self.assertEqual([gate for gate in gates if gate.endswith(f'/Parameter {frame_index}')],
                                         [f'IndexedEnabling/{layer}/3/Parameter {frame_index}'])
                        self.assertFalse(any(gate.endswith(f'/Parameter {old_flag}') for gate in gates))
                        layer_curves=[node for node in self._native_leaves([plot]) if node['componentData']['type']=='Envelope']
                        self.assertEqual(len(layer_curves),cell_count)
                        layer_samples=set()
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
                            self.assertEqual(bounds,f'{x+2*point-1} 144 {6*stride+1} 192')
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
        detail=next(page for page in self.layout if page.get('combined_sources'))
        overview=next(page for page in self.layout if page.get('main_overview'))
        self.assertTrue(overview['native_overview_table_surface'])
        for osc in range(3):
            for overview_mode,page,projection in (
                (False,detail,mpc_native_table_surface.OSC_EDITOR),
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
                    self.assertEqual((x,y,width,height),
                                     (32+416*osc,200,385,240) if overview_mode else (31+416*osc,144,385,204))
                    mode=byid[f'source{osc}.algorithm']
                    available=byid[mpc_graphics.native_table_available_key(osc)]
                    single=byid[mpc_graphics.native_table_single_key(osc)]
                    mode_gate=f'RangedEnabling/2/7/8/Parameter {mode}'
                    gates=[mode_gate,f'IndexedEnabling/1/2/Parameter {available}']
                    if overview_mode:
                        gates.append(browser)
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
                    self.assertEqual(total_cells,104)
                    for layer in range(reference_layers):
                        position=layer/(reference_layers-1)
                        depth=focus_depths[int(position*8+.5)]
                        _,ref_left,ref_steps,_=mpc_native_table_surface._trace(projection,layer,None)
                        _,active_left,active_steps,_=mpc_native_table_surface._trace(projection,None,depth)
                        self.assertEqual((ref_left,ref_steps),(active_left,active_steps))
                    for row in range(mpc_dense_table_paths.DEPTH_COUNT):
                        position=row/(mpc_dense_table_paths.DEPTH_COUNT-1)
                        depth=focus_depths[int(position*(len(focus_depths)-1)+.5)]
                        points,left,steps,_=mpc_native_table_surface._trace(projection,None,depth)
                        path_x,_,_=mpc_dense_table_paths._geometry(projection,position)
                        cell_x=[left]
                        for step in steps:
                            cell_x.extend([cell_x[-1]+offset*step for offset in (1,2,3)])
                        period_width=cell_x[-1]-left
                        self.assertEqual(len(path_x),2*len(points))
                        self.assertEqual(path_x,[2*(px+period*period_width)
                                                for period in range(2) for px in cell_x])
                    flat_name=f'Overview source {osc+1} scope ' if overview_mode else f'Source {osc+1} scope '
                    flat=[node for node in children if node['componentData']['name'].startswith(flat_name)]
                    self.assertEqual(len(flat),32)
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
        arp_banks=[row for row in screen if row['Tab']==4 and row['SubTab'] in (4,5)]
        self.assertEqual([row['SubTab'] for row in arp_banks],[4,5])
        for bank,row in enumerate(arp_banks):
            self.assertEqual(row['Bank Direction'],'Row')
            self.assertEqual([self.params[mapping[row['Q-Links'][f'Q-Link {q}']]]['id']
                              for q in range(1,17)],
                             [f'ui.arp.velocity.{step}' for step in range(16*bank,16*(bank+1))])
        for _,value in self.sdk_validation.walk(page):
            if isinstance(value,dict) and value.get('handler')=='Show Overlay':
                self.assertIn(value['additionalData'],definitions)
        for index in mpc_host_parameters.bindings(projected):
            self.assertGreaterEqual(mapping[index],0)
        published={self.params[index]['id'] for index in mapping if index>=0}
        self.assertTrue({'project.neonVoiceBatching','project.sharedUnisonFilter'}.isdisjoint(published))
        self.assertIn('project.engineWorkerCount',published)
        health,=[slot for slot,index in enumerate(mapping)
                 if index>=0 and self.params[index]['id']=='visual.settings.health']
        settings=next(tab for tab in page['tabs'] if tab['tabName']=='SETTINGS')
        lamps=[node for node in settings['componentDefinition']['componentsData']
               if node['componentData']['name'].startswith('Settings health light ')]
        self.assertEqual(len(lamps),4)
        self.assertEqual({lamp['componentData']['type'] for lamp in lamps},
                         {'VirionPanelFillff64d594','VirionPanelFillfff45365'})
        self.assertEqual([gate for lamp in lamps for gate in lamp['bounds'].get('additionalInvalidatingHandles',[])],
                         [f'RangedEnabling/1/2/4/Parameter {health}',f'RangedEnabling/2/3/4/Parameter {health}'])
        self.assertNotIn('browser.command',published)
        self.assertNotIn('ui.graphRequest.lfos',published)
        for channel in range(2):
            self.assertTrue({f'lfo{channel}.waveform',f'ui.lfo{channel}.waveform',mpc_graphics.end_key('lfo',channel)}<=published)
        self.assertTrue({'browser.previous','browser.next','mod0.source','mod31.destination'} <= published)
        self.assertTrue({f'browser.load.{row}' for row in range(21)} <= published)
        for slot in range(6):
            for identity in [f'ui.tiMatrix.{slot}.{field}' for field in ('source','dest0','dest1','dest2')]+[
                             f'matrix{slot}.source',*(f'matrix{slot}.target{leg}.destination' for leg in range(3))]:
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

        def mounted(scene):
            return sum(1+(mounted(definitions[node['componentData']['type']])
                           if node['componentData']['type'] in definitions else 0)
                       for node in scene['componentsData'])
        for group,sub,limit,picker_count in ((3,0,460,0),(1,0,1800,1),(2,0,800,1),(5,0,100,1)):
            tab=next(t for t in page['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(group,sub))
            scene=tab['componentDefinition']
            self.assertEqual(sum(node['componentData']['type']=='NativeSharedChoicePicker'
                                 for node in scene['componentsData']),picker_count)
            self.assertLess(mounted(scene),limit)
        self.assertLess(len(mapping),len(self.params))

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
        samples=[[((point%4)-1.5)/1.5 for point in range(mpc_dense_table_paths.POINTS_PER_CYCLE)]
                 for _ in range(mpc_dense_table_paths.DEPTH_COUNT)]
        tables=[samples]+[None]*(mpc_dense_table_paths.TABLE_COUNT-1)
        mpc_dense_skin.install(ui,tui,self.params,tables)
        page=get(tui,'pageData')
        definitions={get(entry,'key'):get(entry,'value')
                     for entry in get(get(page,'componentDefinitions'),'localComponentDefinitions')}
        replacements={get(entry,'key'):get(entry,'value') for entry in get(page,'replacementStrings')}
        byid={p['id']:i for i,p in enumerate(self.params)}
        handles=set()
        for overview,projection in ((True,mpc_native_table_surface.MAIN_OVERVIEW),
                                    (False,mpc_native_table_surface.OSC_EDITOR)):
            expected=mpc_dense_table_paths.encode_table_paths(tables,projection)[0]
            self.assertEqual(expected.count(' z'),100)
            for osc in range(3):
                key=f'{mpc_native_table_surface.TABLE_COMPONENT}{projection.suffix}{osc}'
                surface=get(definitions[key],'componentsData')
                dense=next(node for node in surface
                           if get(get(node,'componentData'),'type')=='Path')
                groups=[get(get(node,'componentData'),'type') for node in surface
                        if get(get(node,'componentData'),'name').startswith('Wavetable focus ')]
                self.assertEqual(len(groups),9)
                self.assertEqual(sum(len(get(definitions[group],'componentsData')) for group in groups),36)
                self.assertEqual(get(get(dense,'bounds'),'bounds'),f'0 0 385 {projection.height}')
                handle=get(get(get(dense,'componentData'),'data'),'handleName')
                index=byid[mpc_graphics.native_table_path_key(osc,overview)]
                self.assertEqual(handle,f'Parameter {self.native_aliases.get(index,index)}')
                self.assertEqual(replacements[handle][0],expected)
                handles.add(handle)
        self.assertEqual(len(handles),6)

    def test_native_tab_source_and_filter_dropdowns_target_canonical_parameters(self):
        self._require_native_tabs()
        byid={p['id']:i for i,p in enumerate(self.params)}
        pages=[page for page in self.layout if page.get('source_ids') or page['kind']=='filterpanels']
        self.assertEqual({page['title'] for page in pages},{'OSCILLATORS','DUAL FILTERS'})
        selectors=self._native_dropdowns(pages)
        for page in pages:
            source=page.get('source_ids')
            keys=[(f'filter{i}Mode',None) for i in (1,2)]
            if source:
                keys=[(key,osc) for osc in source for key in (f'source{osc}.algorithm',f'wavetable{osc}.id')]
                keys.append(('source1.wavetable.fmMode',1))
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
                    if source:
                        self.assertIsNone(selector['wheel'])
                        if key!=f'source{osc}.algorithm':
                            self.assertIn(f'RangedEnabling/2/7/8/Parameter {byid[f"source{osc}.algorithm"]}',selector['conditions'])
                        if key=='source1.wavetable.fmMode':
                            slot=next(s for s in page['slots'] if s['style']=='source.fmSelector')
                            table=next(s for s in page['slots'] if s['style']=='source.tableSelector' and s['source']==1)
                            self.assertEqual(slot['y'],table['y'])
                            self.assertLessEqual(table['x']+table['w'],slot['x'])
                    panel=f'ChoicePanel{index}'
                    self.assertEqual(sum(n['componentData']['type']==panel for n in root),1)
                    rows=[n for n in self.defs[panel]['componentsData'] if n['componentData']['type']=='Button'
                          and n['componentData']['name'].startswith('Option ')
                          and not n['componentData']['name'].startswith('Option page ')]
                    choices=self.params[index].get('menuChoices',self.params[index].get('choices'))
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
