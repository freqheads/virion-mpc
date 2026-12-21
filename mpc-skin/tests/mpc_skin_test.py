"""Check the native skin; pass --sdk or set MPC_PLUGIN_SDK for SDK validation."""
import argparse
import copy
import importlib.util
import json
import math
import os
from pathlib import Path
import re
import sys
import unittest

from PIL import Image

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
SDK=None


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
        cls.defs={d['key']:d['value'] for d in cls.tui['componentDefinitions']['localComponentDefinitions']}

    def _components(self):
        return [value for _,value in self.sdk_validation.walk(self.tui)
                if isinstance(value,dict) and 'componentData' in value]

    def _image_references(self):
        image_keys=('/filmStrip','/image','/onImage','/offImage','/foregroundImage',
                    '/backgroundImage','/thumbImage','/revealedImage','/inactiveImage','/peakImage','/rmsImage')
        return {value for path,value in self.sdk_validation.walk(self.tui)
                if isinstance(value,str) and value and path.endswith(image_keys)}

    def _assert_native_curve(self,node,expected=None):
        self.assertEqual(node['componentData']['type'],'Envelope')
        data=node['componentData']['data']
        self.assertEqual(data['version'],1)
        self.assertEqual(data['envelopeType'],'Pitch')
        self.assertEqual(data['envelopeStyle'],'WithoutHeader')
        self.assertEqual((data['handleWidth'],data['handleHeight']),(1,1),'Zero means native AUTO sizing')
        self.assertEqual(data['lineWidth'],4)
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
            self.assertEqual(data[key],f'Parameter {time}')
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

    def _curve_ids(self,graphics,kind,channel,start,count):
        byid={v['id']:i for i,v in enumerate(self.params)}
        return [byid[graphics.key(0,kind,channel,i)] if i<count else byid[graphics.end_key(kind,channel)] for i in range(start,start+4)]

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
            elif kind.startswith('NativeCurveCell'):
                children=self._graphic_children(self.defs[kind]['componentsData'],(x,y),handles)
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
        return re.sub(r'^WheelOriginal\d+--','',key)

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
                children=self._native_leaves(self.defs[kind]['componentsData'],(x,y),handles,stack|{kind})
                if kind.startswith('NativeCurveCell'):
                    for child in children:child['_native_curve_cell']=node
                result.extend(children)
            else:result.append(node)
        return result

    def _control_definition(self,page,slot):
        tab=next(tab for tab in self.tui['tabs'] if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
        bounds=' '.join(str(slot[key]) for key in ('x','y','w','h'))
        handle={'key':'Data','value':f'Parameter {slot["index"]}'}
        nodes=[node for node in self._graphic_children(tab['componentDefinition']['componentsData']) if node['bounds']['bounds']==bounds and handle in node.get('handle remapping',{}).get('map',[])]
        if slot.get('family') is not None:
            index=next(index for index,param in enumerate(self.params) if param['id']==f'source{slot["source"]}.algorithm')
            gate=f'IndexedEnabling/{slot["family"]}/8/Parameter {index}'
            nodes=[node for node in nodes if gate in node['bounds'].get('additionalInvalidatingHandles',[])]
        self.assertEqual(len(nodes),1,(page['title'],self.params[slot['index']]['id'],bounds))
        return self.defs[nodes[0]['componentData']['type']]

    def test_every_parameter_has_a_touch_control_and_unique_stable_identity(self):
        seen={0}|{i for i,p in enumerate(self.params) if p.get('readonly')}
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
            self.assertLess(page['subtab'],8)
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
        self.assertEqual(len(self.tui['tabs']),sum(not p.get('is_more') for p in self.layout))
        self.assertFalse(any(n['componentData']['name']=='Resource status' for n in self._components()))
        main=next(t for t in self.tui['tabs'] if t['fnKeyIndex']==0)
        background=next(n for n in main['componentDefinition']['componentsData'] if n['componentData']['name']=='Native panel background')
        self.assertEqual(background['bounds']['bounds'],'0 0 1280 628')
        self.assertEqual(background['bounds']['acceptsHWFocus'],'No')
        definition=self.defs[background['componentData']['type']]
        self.assertTrue(definition['ignoreMousePresses'])
        for state in ('focussed','unfocussed'):
            self.assertEqual(definition['backgroundData'][state],{'version':1,'colour':'ff141517','image':''})
        self.assertTrue(any(n['componentData']['type']=='Label' and n['componentData']['data'].get('text')=='VIRION' for n in main['componentDefinition']['componentsData']))

    def test_all_parameter_controls_have_matching_qlinks(self):
        entries=self.qlinks['Screen Mode Q-Links']['map']
        maps={(q['Tab']-1,q['SubTab']-1):q for q in entries}
        for page in self.layout:
            if page.get('is_more'):continue
            q=maps[page['function_key'],page['subtab']]
            self.assertEqual(q['Bank Direction'],page['bank_direction'])
            mapped={i for i in q['Q-Links'].values() if i>=0}
            touch={s['index'] for s in page['slots']}
            self.assertTrue(mapped<=touch)
            if page['section'] not in ('MAIN','FX','ARP') and page['kind'] not in ('sources','filterpanels') and not page.get('table3d'):self.assertEqual(mapped,touch)

    def test_fx_has_two_stages_with_every_effect_control_reachable(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_extra_panels import FX_STAGES
        pages=[p for p in self.layout if p['section']=='FX' and not p.get('is_more')]
        self.assertEqual([p['title'] for p in pages],['STEP 1 / 2','STEP 2 / 2'])
        self.assertEqual([p['subtab'] for p in pages],[0,1])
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
        native=[t for t in self.tui['tabs'] if t['fnKeyIndex']==4]
        self.assertEqual([t['fnKeySubIndex'] for t in native],[0,1])
        self.assertTrue(any(n['componentData']['name']=='More settings' for n in native[1]['componentDefinition']['componentsData']))

    def test_fx_type_headers_and_adaptive_native_visibility(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        from mpc_effects import visible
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
            tab=next(t for t in self.tui['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
            children=tab['componentDefinition']['componentsData']
            if page.get('is_more'):
                scene=next(n for n in children if n['componentData']['name']=='More settings')
                children=self.defs[scene['componentData']['type']]['componentsData']
            nodes.extend(n for n in self._graphic_children(children) if n['componentData']['name'].startswith('Effect control '))
        from collections import Counter
        effect_handles={f'Parameter {i}' for key,i in byid.items() if key.startswith('effects.')}
        actual=Counter()
        for node in nodes:
            handle=node['handle remapping']['map'][0]['value']
            handles=node['bounds'].get('additionalInvalidatingHandles',[])
            predicates=tuple(sorted(h for h in handles if h.startswith('IndexedEnabling/') and '/'.join(h.split('/')[3:]) in effect_handles))
            actual[handle,node['bounds']['bounds'],predicates]+=1
        expected=Counter()
        for page in pages:
            for slot in page['slots']:
                if slot['style']!='fxmini':continue
                predicates=tuple(sorted(f'IndexedEnabling/{values[0]}/{count}/Parameter {byid["effects."+name]}' for name,values,count in slot.get('fx_conditions',[])))
                bounds=' '.join(str(slot[k]) for k in ('x','y','w','h'))
                expected[f'Parameter {slot["index"]}',bounds,predicates]+=1
        self.assertEqual(actual,expected)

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

    def test_filter_envelope_lfo_share_exactly_three_native_states(self):
        pages=[p for p in self.layout if p['section']=='SHAPE' and not p.get('is_more')]
        self.assertEqual([p['state_name'] for p in pages],['FILTER','ENVELOPE','LFO'])
        self.assertEqual([p['subtab'] for p in pages],[0,1,2])
        self.assertEqual({p['function_key'] for p in pages},{2})
        tabs=[t for t in self.tui['tabs'] if t['fnKeyIndex']==2]
        self.assertEqual([t['fnKeySubIndex'] for t in tabs],[0,1,2])
        self.assertEqual(len(self.qlinks['Screen Mode Q-Links']['map']),len(self.tui['tabs']))
        for detail_index,tab in enumerate(tabs[:2]):
            nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
            scene=next(n for n in nodes if n['componentData']['name']=='More settings')
            handle=next(i for i,p in enumerate(self.params) if p['id']==('ui.filter.details' if detail_index==0 else 'ui.envelope.details'))
            self.assertIn(f'IndexedEnabling/1/2/Parameter {handle}',scene['bounds']['additionalInvalidatingHandles'])
            self.assertEqual(scene['bounds']['showWhenDataModelInvalid'],'Hide')
            detail=self.defs[scene['componentData']['type']]
            self.assertTrue(any(n['componentData']['name']=='More background' for n in detail['componentsData']))
            self.assertEqual(sum(n['componentData']['name'] in ('MORE  >','<  BACK') for n in nodes),2)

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
        for tab in self.tui['tabs']:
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
            choices=self.params[index].get('menuChoices',self.params[index].get('choices',['Off','On']))
            rows=[n for n in panel['componentsData'] if n['componentData']['type']=='Button' and n['componentData']['name'].startswith('Option ') and not n['componentData']['name'].startswith('Option page ')]
            self.assertEqual([n['componentData']['name'].split(' | ',1)[1] for n in rows],choices)
            self.assertEqual([n['componentData']['data']['buttonId'] for n in rows],list(range(len(choices))))
            for option,(row,text) in enumerate(zip(rows,choices)):
                self.assertEqual(row['componentData']['data']['numButtonsInGroup'],len(choices))
                self.assertEqual(row['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
                self.assertEqual((row['componentData']['data']['onImage'],row['componentData']['data']['offImage']),('choice-row-on.png','choice-row-off.png'))
                caption=next(n for n in panel['componentsData'] if n['componentData']['name']==row['componentData']['name']+' caption')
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
        for tab in self.tui['tabs']:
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
                children=self.defs[kind]['componentsData']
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
                                self.assertEqual(resolve(component['data']['handleName'],bound),actual)
                            if kind in self.defs:
                                self.assertNotIn(kind,seen)
                                for action in self.defs[kind]['actions']:
                                    self.assertNotEqual(resolve(action['handleName'],bound),handle)
                                inspect(self.defs[kind]['componentsData'],bound,seen|{kind})
                    inspect([original],handle,set())
                visit(definition['componentsData'],handle,stack|{key})
        for tab in self.tui['tabs']:visit(tab['componentDefinition']['componentsData'],None,set())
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
            nodes=panel['componentsData'];count=math.ceil(len(choices)/10)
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

    def test_all_arp_step_editors_use_right_and_up_as_increasing_axes(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        arp=next(t for t in self.tui['tabs'] if t['fnKeyIndex']==5)
        editors=[n for n in arp['componentDefinition']['componentsData'] if n['componentData']['type']=='XYPad']
        self.assertEqual(len(editors),32)
        for step,node in enumerate(editors):
            data=node['componentData']['data']
            self.assertEqual(data['xPositionHandle'],f'Parameter {byid[f"arpStep{step}.length"]}')
            self.assertEqual(data['yPositionHandle'],f'Parameter {byid[f"arpStep{step}.velocity"]}')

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
        tab=next(t for t in self.tui['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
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
                matches=[n for n in nodes if n['bounds']['bounds']==bounds and {'key':'Data','value':f'Parameter {slot["index"]}'} in n.get('handle remapping',{}).get('map',[])]
                self.assertEqual(len(matches),1)
                gates=matches[0]['bounds'].get('additionalInvalidatingHandles',[])
                if slot['link_state'] is not None:self.assertIn(f'IndexedEnabling/{slot["link_state"]}/2/Parameter {byid["filterCutoffLink"]}',gates)
                if slot['filter_modes'] is not None:
                    self.assertEqual(slot['filter_modes'],[7,8,9,10])
                    self.assertIn(f'RangedEnabling/7/10/11/Parameter {byid["filter1Mode"]}',gates)
                if self.params[slot['index']]['id']=='filter1.graph.offset':self.assertIn(byid['filter2OffsetSemitones'],slot['targets'])
            for linked in (0,1):
                active=[s for s in controls if s['link_state'] in (None,linked)]
                for i,a in enumerate(active):
                    for b in active[i+1:]:
                        self.assertFalse(a['x']<b['x']+b['w'] and b['x']<a['x']+a['w'] and a['y']<b['y']+b['h'] and b['y']<a['y']+a['h'])
        offset=self.params[byid['filter1.graph.offset']]
        legacy=self.params[byid['filter2OffsetSemitones']]
        self.assertEqual((offset['min'],offset['max']),(-64,63))
        self.assertEqual((legacy['min'],legacy['max']),(-96,96))

    def test_filter_runtime_resolution_and_read_only_viewports(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'));import mpc_graphics as graphics
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(p for p in self.layout if p['kind']=='filterpanels')
        tab=next(t for t in self.tui['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
        nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
        for f in range(2):
            definition=self.defs[f'FilterResponse{f}'];curve=self._graphic_children(definition['componentsData'])
            self.assertTrue(definition['ignoreMousePresses']);self.assertEqual(definition['actions'],[])
            self.assertEqual(len(curve),96)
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
        tabs=[t for t in self.tui['tabs'] if t['fnKeyIndex']==1]
        self.assertEqual([t['fnKeySubIndex'] for t in tabs],[0,1,2,3])
        self.assertEqual([t['tabName'] for t in tabs],['OSC MIX','OSC 1','OSC 2','OSC 3'])
        sources=[p for p in self.layout if p['kind']=='sources']
        self.assertEqual([p['source_ids'] for p in sources],[[],[0],[1],[2]])
        self.assertEqual([p['mixer'] for p in sources],[True,False,False,False])
        self.assertEqual([p['title'] for p in sources],['OSC MIX','OSC 1','OSC 2','OSC 3'])
        self.assertFalse(any(p['title']=='WAVETABLES' for p in self.layout))
        more=next(p for p in self.layout if p['title']=='OSC COMMON')
        self.assertTrue(more['is_more']);self.assertEqual(more['subtab'],0)
        semitone=next(index for index,param in enumerate(self.params) if param['id']=='oscillator2Semitones')
        self.assertIn(semitone,{slot['index'] for slot in more['slots']})
        more_ids={self.params[slot['index']]['id'] for slot in more['slots']}
        self.assertTrue({f'wavetable{osc}.interpolate' for osc in range(3)}<=more_ids)
        self.assertFalse({f'classic{osc}.blend' for osc in range(3)} & more_ids)
        handle=next(index for index,param in enumerate(self.params) if param['id']=='ui.osc.details')
        scenes=[]
        for title in ('OSC MIX','OSC 2'):
            page=next(page for page in sources if page['title']==title)
            tab=next(tab for tab in tabs if tab['fnKeySubIndex']==page['subtab'])
            children=tab['componentDefinition']['componentsData']
            scene=next(node for node in children if node['componentData']['name']=='More settings')
            scenes.append(scene['componentData']['type'])
            self.assertIn(f'IndexedEnabling/1/2/Parameter {handle}',scene['bounds']['additionalInvalidatingHandles'])
            self.assertTrue(any(node['componentData']['name']=='MORE  >' for node in children))
            self.assertTrue(any(node['componentData']['name']=='<  BACK' for node in children))
            self.assertFalse(tab['qlinkBoundsData'])
        self.assertEqual(len(set(scenes)),1)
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
            tab=next(tab for tab in self.tui['tabs'] if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(source['function_key'],source['subtab']))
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
        source_handles={f'Parameter {byid[key]}' for osc in range(3)
                        for key in (f'oscillator{osc+1}',f'source{osc}.type',f'source{osc}.algorithm',f'source{osc}.classic.pulseRegion')}
        for page in (p for p in self.layout if p['kind']=='sources'):
            tab=next(t for t in self.tui['tabs']
                     if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
            nodes=self._graphic_children(tab['componentDefinition']['componentsData'])
            for slot in page['slots']:
                bounds=' '.join(str(slot[k]) for k in ('x','y','w','h'))
                handle=f'Parameter {slot["index"]}'
                if slot['style']=='subWaveSwitch':
                    copies=[node for node in nodes if node['bounds']['bounds']==bounds and {'key':'Data','value':handle} in node.get('handle remapping',{}).get('map',[])]
                    self.assertEqual(len(copies),7)
                    actual={frozenset(gate for gate in node['bounds'].get('additionalInvalidatingHandles',[]) if gate.startswith('IndexedEnabling/') and '/'.join(gate.split('/')[3:]) in source_handles) for node in copies}
                    expected={frozenset({f'IndexedEnabling/0/8/Parameter {byid["source0.algorithm"]}',f'IndexedEnabling/{family}/8/Parameter {byid["source1.algorithm"]}'}) for family in (0,2,3,4,5,6,7)}
                    self.assertEqual(actual,expected)
                    continue
                expected=set()
                if slot.get('family') is not None:
                    family_handle=byid[f'source{slot["source"]}.algorithm']
                    expected.add(f'IndexedEnabling/{slot["family"]}/8/Parameter {family_handle}')
                if slot.get('mode') is not None:
                    mode_handle=byid[f'oscillator{slot["source"]+1}']
                    expected.add(f'IndexedEnabling/{slot["mode"]}/6/Parameter {mode_handle}')
                if slot.get('region') is not None:
                    expected.add(f'IndexedEnabling/{slot["region"]}/2/Parameter {byid[f"source{slot["source"]}.classic.pulseRegion"]}')
                matching=[]
                for node in nodes:
                    if node['bounds']['bounds']!=bounds:continue
                    if {'key':'Data','value':handle} not in node.get('handle remapping',{}).get('map',[]):continue
                    predicates={h for h in node['bounds'].get('additionalInvalidatingHandles',[])
                                if h.startswith('IndexedEnabling/') and '/'.join(h.split('/')[3:]) in source_handles}
                    if predicates==expected:matching.append(node)
                self.assertEqual(len(matching),1,(page['title'],self.params[slot['index']]['id'],bounds,expected))
                if slot['style'] in ('sourceRow','sourceFMMode') and slot.get('caption') is not None:
                    definition=self.defs[matching[0]['componentData']['type']]
                    captions=[node['componentData']['data']['text'] for node in definition['componentsData'] if node['componentData']['type']=='Label' and node['componentData']['name']=='name']
                    self.assertEqual(captions,[slot['caption']])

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
            definition=self.defs[f'p{dual["index"]}-classicDual']
            names=[n for n in definition['componentsData'] if n['componentData']['name'].startswith('name ')]
            self.assertEqual([n['componentData']['data']['text'] for n in names],['WAVE TYPE','PULSE WIDTH'])
            for region,node in enumerate(names):
                self.assertIn(f'IndexedEnabling/{region}/2/Parameter {byid[f"source{osc}.classic.pulseRegion"]}',node['bounds']['additionalInvalidatingHandles'])
            self.assertEqual(self.params[shape['index']]['unit'],'%')
            shape_labels=[n['componentData']['data'].get('text','') for n in self.defs[f'p{shape["index"]}-classicShape']['componentsData'] if n['componentData']['type']=='Label']
            self.assertNotIn('SHAPE',shape_labels)

    def test_tuning_sits_beside_the_waveform_and_osc3_width_remains_shared(self):
        sources=[p for p in self.layout if p['kind']=='sources']
        maps={(q['Tab']-1,q['SubTab']-1):q['Q-Links']
              for q in self.qlinks['Screen Mode Q-Links']['map']}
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
                    self.assertIn(slot['index'],maps[source['function_key'],source['subtab']].values())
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
            tab=next(t for t in self.tui['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
            scene=next(n for n in tab['componentDefinition']['componentsData'] if n['componentData']['name']=='More settings')
            children=self._graphic_children(self.defs[scene['componentData']['type']]['componentsData'])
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
            tab=next(tab for tab in self.tui['tabs'] if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
            self.assertFalse(any(node['componentData']['type'].startswith('InactiveSource') for node in tab['componentDefinition']['componentsData']))
            for family in range(8):
                controls=[slot for slot in page['slots'] if slot['style'] in row_styles and slot.get('family') in (None,family)]
                count=len(controls)
                self.assertGreaterEqual(count,3);self.assertLessEqual(count,9)
                columns={1:[1120],2:[952,1096],3:[840,976,1112]}[(count+3)//4]
                positions=[142,319,496] if count==3 else [142,260,378,496]
                expected={(columns[index//4],positions[index%4]) for index in range(count)}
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
            tab=next(t for t in self.tui['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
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
            buttons=[n for n in panel['componentsData'] if n['componentData']['type']=='Button']
            direct_labels=[n for n in panel['componentsData'] if n['componentData']['type']=='Label']
            for button in buttons:
                x,y,w,h=rect(button)
                for label in direct_labels:
                    xx,yy,ww,hh=rect(label)
                    self.assertFalse(x<xx+ww and xx<x+w and y<yy+hh and yy<y+h)
                caption=next(n for n in panel['componentsData'] if n['componentData']['name']==button['componentData']['name']+' caption')
                self.assertEqual(rect(caption),rect(button))
                self.assertLess(panel['componentsData'].index(caption),panel['componentsData'].index(button),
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
                    self.assertEqual(label['componentData']['data']['handleName'],'Invalid')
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
        q=next(q for q in self.qlinks['Screen Mode Q-Links']['map']
               if (q['Tab']-1,q['SubTab']-1)==(page['function_key'],page['subtab']))
        self.assertTrue({slot['index'] for slot in mixer}<=set(q['Q-Links'].values()))
        sub_wave=next(slot for slot in page['slots'] if self.params[slot['index']]['id']=='subWaveform')
        self.assertEqual(sub_wave['style'],'subWaveSwitch')
        self.assertEqual((sub_wave['x'],sub_wave['y'],sub_wave['w'],sub_wave['h']),(732,500,168,110))
        self.assertNotIn(sub_wave['index'],q['Q-Links'].values())
        self.assertNotIn(f'ChoicePanel{sub_wave["index"]}',self.defs)
        self.assertEqual({self.params[slot['index']]['id'] for slot in page['slots']},ids|{'subWaveform','unison'})
        tab=next(tab for tab in self.tui['tabs'] if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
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
            self.assertEqual(len(tables),6)
            for family,node in zip(range(2,8),tables):
                self.assertEqual(node['componentData']['type'],'Label')
                self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {byid[f"wavetable{osc}.id"]}'}])
                self.assertIn(f'IndexedEnabling/{family}/8/Parameter {byid[f"source{osc}.algorithm"]}',node['bounds']['additionalInvalidatingHandles'])
                self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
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

    def _native_dropdowns(self):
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
                focus_owner=(node,definition) if key.startswith('WheelSelector') else wheel
                original_key=self._selector_key(key)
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
        for tab in self.tui['tabs']:
            visit(tab['componentDefinition']['componentsData'],None,(0,0),[],(tab['fnKeyIndex'],tab['fnKeySubIndex']),set())
        return result

    def test_every_native_dropdown_uses_shared_chrome_including_more_scenes(self):
        actual=self._native_dropdowns();self.assertTrue(actual)
        expected=[]
        for page in self.layout:
            for item in page.get('dropdowns',[]):
                expected.append(dict(item,tab=(page['function_key'],page['subtab'])))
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
                self.assertEqual(len(fills),1)
                self.assertEqual(fills[0]['componentData']['type'],'NativeDropdownBody')
                self.assertEqual(fills[0]['bounds']['bounds'],' '.join(map(str,item['body'])))
                self.assertEqual(fills[0]['bounds']['acceptsHWFocus'],'No')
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
        byid={p['id']:i for i,p in enumerate(self.params)}
        arp=next(t for t in self.tui['tabs'] if t['fnKeyIndex']==5)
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
        bars=[n for n in nodes if n['componentData']['name'].startswith('Step ') and ' velocity display ' in n['componentData']['name']]
        self.assertEqual(len(bars),32*2)
        for step in range(32):
            x=28+76*(step%16);y=208+194*(step//16)
            velocity=self.params[byid[f'arpStep{step}.velocity']]
            self.assertEqual((velocity['min'],velocity['max']),(0,127))
            for state in (0,1):
                bar=next(n for n in bars if n['componentData']['name']==f'Step {step+1} velocity display {state}')
                self.assertEqual(bar['componentData']['type'],'Slider')
                self.assertEqual(bar['componentData']['data']['sliderType'],'ColourBar')
                self.assertEqual(bar['componentData']['data']['direction'],'Vertical')
                self.assertEqual(bar['componentData']['data']['handleName'],f'Parameter {byid[f"arpStep{step}.velocity"]}')
                self.assertEqual(bar['bounds']['bounds'],f'{x} {y+48} 72 112')
                self.assertEqual(bar['bounds']['additionalInvalidatingHandles'],[f'IndexedEnabling/{state}/2/Parameter {byid[f"arpStep{step}.enabled"]}'])

    def test_wavetable_resource_inventory_remains_complete_without_raster_previews(self):
        self.assertFalse(any(name.startswith(('table-source-','table-perspective')) for name in self._image_references()))
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'));import mpc_table_surface
        tables=mpc_table_surface.read_tables(PROJECT/'Content/ti-wavetables.vwt')
        if not tables:self.skipTest('Personal wavetable resource not present')
        self.assertEqual(len(tables),100);self.assertGreater(max(map(len,tables)),5)
        self.assertTrue(all(len(wave)==2048 for table in tables for wave in table))

    def test_native_curve_groups_share_endpoint_handles_and_pixel_columns(self):
        from collections import defaultdict
        count=0
        for tab in self.tui['tabs']:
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
        envelope=next(t for t in self.tui['tabs'] if t['fnKeyIndex']==2 and t['fnKeySubIndex']==1)
        widgets=[n for n in self._native_leaves(envelope['componentDefinition']['componentsData']) if n['componentData']['type']=='Envelope']
        self.assertEqual(len(widgets),4)
        for node,prefix in zip(widgets,('amplitude','filterEnvelope','modEnvelope0','modEnvelope1')):
            data=node['componentData']['data'];self.assertEqual(data['envelopeType'],'ADSR')
            self.assertEqual(data['lineWidth'],5)
            for stage in ('attack','decay','sustain','release'):self.assertEqual(data[stage+'Handle'],f'Parameter {byid[prefix+"."+stage]}')
        lfo=next(t for t in self.tui['tabs'] if t['fnKeyIndex']==2 and t['fnKeySubIndex']==2)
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
        for tab in self.tui['tabs']:
            for node in self._native_leaves(tab['componentDefinition']['componentsData']):
                self.assertNotIn(node['componentData']['type'],('Path','Plotter'))
                if node['componentData']['type']=='Envelope' and node['componentData']['data']['envelopeType']=='Pitch':native_curves+=1
        self.assertGreater(native_curves,0)
        print(f'Native skin: {len(refs)} referenced PNGs, {decoded:,} decoded bytes; '
              f'{native_curves} direct curve widgets, no per-Path bitmap caches. '
              f'Native wrapper estimate {native_curves*18320:,} bytes excludes child objects and actual host RAM.')

    def test_overlay_duplicate_version_keys_survive_generation(self):
        text=(PROJECT/'skins/TUI.json').read_text()
        self.assertRegex(text,r'"version": 2,\s*"version": 1,\s*"actions"')



if __name__=='__main__':
    parser=argparse.ArgumentParser(add_help=False)
    parser.add_argument('--sdk',type=Path)
    args,remaining=parser.parse_known_args()
    SDK=args.sdk
    unittest.main(argv=[sys.argv[0],*remaining])
