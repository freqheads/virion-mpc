"""Check deployable skin geometry, complete native bindings and asset sizes."""
from contextlib import ExitStack
import json
from pathlib import Path
import re
import sys
import unittest

from PIL import Image,ImageStat

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'


class MpcSkinTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.params=json.loads((PROJECT/'parameters.json').read_text())
        cls.layout=json.loads((PROJECT/'skin-layout.json').read_text())
        cls.tui=json.loads((PROJECT/'skins/TUI.json').read_text())['pageData']
        cls.qlinks=json.loads((PROJECT/'skins/Q-Links.json').read_text())
        cls.defs={d['key']:d['value'] for d in cls.tui['componentDefinitions']['localComponentDefinitions']}

    def _control_definition(self,page,slot):
        tab=next(tab for tab in self.tui['tabs'] if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
        bounds=' '.join(str(slot[key]) for key in ('x','y','w','h'))
        handle={'key':'Data','value':f'Parameter {slot["index"]}'}
        nodes=[node for node in tab['componentDefinition']['componentsData'] if node['bounds']['bounds']==bounds and handle in node.get('handle remapping',{}).get('map',[])]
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
                self.assertGreaterEqual(w,48);self.assertGreaterEqual(h,36 if slot['style'] in ('source.mode','source.tableSelector') else 48)
            with Image.open(PROJECT/'skins'/page['background']) as im:self.assertEqual(im.size,(1280,628))
        self.assertEqual(len(self.tui['tabs']),sum(not p.get('is_more') for p in self.layout))
        def components(value):
            if isinstance(value,dict):
                if 'componentData' in value:yield value['componentData']
                for child in value.values():yield from components(child)
            elif isinstance(value,list):
                for child in value:yield from components(child)
        self.assertFalse(any(component.get('name')=='Resource status' for component in components(self.tui)))
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        import mpc_skin_theme as theme
        main=next(page for page in self.layout if page['section']=='MAIN')
        with Image.open(PROJECT/'skins'/main['background']) as image:
            self.assertEqual(image.convert('RGB').crop((0,596,1280,628)).tobytes(),theme.surface().convert('RGB').crop((0,596,1280,628)).tobytes())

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
        def walk(v):
            if isinstance(v,dict):
                if v.get('componentData',{}).get('name','').startswith('Effect control '):nodes.append(v)
                for child in v.values():walk(child)
            elif isinstance(v,list):
                for child in v:walk(child)
        walk(self.tui)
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
            nodes=tab['componentDefinition']['componentsData']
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

    def test_native_size_images_and_frames_match_their_widgets(self):
        def walk(node):
            if isinstance(node,dict):
                if 'componentData' in node:
                    cd=node['componentData'];bounds=[float(v) for v in node['bounds']['bounds'].split()]
                    if cd['type']=='Knob' and 'filmStrip' in cd['data']:
                        data=cd['data']
                        with Image.open(PROJECT/'skins'/data['filmStrip']) as im:
                            self.assertEqual(im.width,bounds[2]);self.assertEqual(im.height/data['numFrames'],bounds[3])
                    elif cd['type']=='Image' and cd['data'].get('imageType')=='FilmStrip':
                        data=cd['data']
                        with Image.open(PROJECT/'skins'/data['image']) as im:
                            self.assertEqual(im.width,bounds[2]);self.assertEqual(im.height/data['numFrames'],bounds[3])
                    elif cd['type']=='Button':
                        for key in ['onImage','offImage']:
                            with Image.open(PROJECT/'skins'/cd['data'][key]) as im:self.assertEqual(im.size,tuple(bounds[2:]))
                for value in node.values():walk(value)
            elif isinstance(node,list):
                for value in node:walk(value)
        walk(self.tui)

    def test_choice_panels_have_labels_real_bindings_and_complete_pagination(self):
        panels={int(key.removeprefix('ChoicePanel')):definition for key,definition in self.defs.items() if key.startswith('ChoicePanel')}
        self.assertTrue(panels)
        for index,panel in panels.items():
            choices=self.params[index].get('menuChoices',self.params[index].get('choices',['Off','On']))
            rows=[n for n in panel['componentsData'] if n['componentData']['type']=='Button' and n['componentData']['name'].startswith('Option ') and not n['componentData']['name'].startswith('Option page ')]
            labels=[n['componentData']['name'].split(' | ',1)[1] for n in rows]
            self.assertFalse(any(n['componentData']['type']=='Label' and n['componentData']['name'].startswith('Option label ') for n in panel['componentsData']))
            self.assertEqual(labels,choices)
            self.assertEqual([n['componentData']['data']['buttonId'] for n in rows],list(range(len(choices))))
            for n in rows:
                self.assertEqual(n['componentData']['data']['numButtonsInGroup'],len(choices))
                self.assertEqual(n['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
                if len(choices)>10:self.assertIn('additionalInvalidatingHandles',n['bounds'])
        self.assertIn('menu overlay',self.defs)
        for key,definition in self.defs.items():
            for action in definition['actions']:
                if action['handler']=='Show Overlay' and action['additionalData']=='menu overlay':self.assertIn(key,('FilterMode0','FilterMode1'))
        for f in range(2):
            index=next(i for i,p in enumerate(self.params) if p['id']==f'filter{f+1}Mode')
            self.assertNotIn(index,panels)

    def test_choice_visibility_pages_and_done_share_real_parameter_handles(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        for tab in self.tui['tabs']:
            for node in tab['componentDefinition']['componentsData']:
                kind=node['componentData']['type']
                if not kind.startswith('ChoicePanel'):continue
                index=int(kind.removeprefix('ChoicePanel'));prefix='ui.choice.'+self.params[index]['id']
                opened=byid[prefix+'.open'];page=byid[prefix+'.page']
                self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {index}'}])
                self.assertEqual(node['bounds']['additionalInvalidatingHandles'],[f'IndexedEnabling/1/2/Parameter {opened}'])
                children=self.defs[kind]['componentsData']
                done=next(n for n in children if n['componentData']['name']=='Done')
                self.assertEqual(done['handle remapping']['map'],[{'key':'Data','value':f'Parameter {opened}'}])
                self.assertEqual(done['componentData']['type'],'Button')
                self.assertEqual(done['componentData']['data']['numButtonsInGroup'],1)
                for entry in children:
                    if entry['componentData']['name'].startswith('Option page '):
                        self.assertEqual(entry['handle remapping']['map'],[{'key':'Data','value':f'Parameter {page}'}])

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
        nodes=tab['componentDefinition']['componentsData']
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

    def test_filter_display_resolution_and_touch_geometry(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        page=next(p for p in self.layout if p['kind']=='filterpanels')
        tab=next(t for t in self.tui['tabs'] if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
        nodes=tab['componentDefinition']['componentsData']
        for f in range(2):
            definition=self.defs[f'FilterResponse{f}'];curve=definition['componentsData']
            self.assertTrue(definition['ignoreMousePresses'])
            self.assertEqual(definition['actions'],[])
            self.assertEqual(len(curve),288*2*4)
            self.assertTrue(all(n['componentData']['type']=='Image' for n in curve))
            self.assertTrue(all(n['componentData']['data']['image'].startswith('filter-detail-') for n in curve))
            self.assertTrue(all(n['bounds']['acceptsHWFocus']=='No' for n in curve))
            self.assertTrue(all(n['componentData']['data']['numFrames']==16384 for n in curve))
            self.assertEqual({tuple(map(int,n['bounds']['bounds'].split()))[1:] for n in curve},{(y,4,48) for y in (0,48,96,144)})
            root=next(n for n in nodes if n['componentData']['type']==f'FilterResponse{f}')
            self.assertEqual(root['bounds']['bounds'],f'{38+628*f} 144 576 192')
            self.assertEqual(root['bounds']['acceptsHWFocus'],'No')
            gate=f'Parameter {byid[f"visual.filter{f}.available"]}'
            self.assertIn(f'IndexedEnabling/1/2/{gate}',root['bounds']['additionalInvalidatingHandles'])
            unavailable=[n for n in nodes if n['componentData']['name']=='Unavailable filter model' and f'IndexedEnabling/0/2/{gate}' in n['bounds'].get('additionalInvalidatingHandles',[])]
            self.assertEqual(len(unavailable),1)
            # Main controls all lie above or below the response viewport.
            for slot in page['slots']:
                self.assertFalse(slot['x']<614+628*f and 38+628*f<slot['x']+slot['w'] and slot['y']<336 and 144<slot['y']+slot['h'])
        with Image.open(PROJECT/'skins'/page['background']) as background:
            self.assertEqual(background.convert('RGB').getpixel((338,223)),(98,102,110))
        def walk(v):
            if isinstance(v,dict):
                if v.get('componentData',{}).get('name','').endswith('cutoff resonance editor'):yield v
                for child in v.values():yield from walk(child)
            elif isinstance(v,list):
                for child in v:yield from walk(child)
        self.assertEqual(list(walk(self.tui)),[])
        self.assertNotIn('filter-touch.png',json.dumps(self.tui))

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
            views=[node for node in tab['componentDefinition']['componentsData'] if node['componentData']['type'].startswith(f'SourceTableDisplay{osc}Width')]
            self.assertEqual(len(views),6)
            for view in views:
                definition=self.defs[view['componentData']['type']]
                curves=[node for node in definition['componentsData'] if node['componentData']['type']=='Image']
                self.assertEqual(len(curves),64*2+1)
                overview=next(node for node in curves if node['componentData']['name']=='All wavetable frames')
                self.assertEqual(overview['componentData']['data']['numFrames'],100)
                width=int(view['bounds']['bounds'].split()[2])
                self.assertIn(width,(776,872,1064))
                self.assertEqual(overview['bounds']['bounds'],f'0 0 {width} 464')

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
            nodes=tab['componentDefinition']['componentsData']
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

    def test_osc_visualizations_have_room_and_gestures_match_their_surfaces(self):
        byid={param['id']:index for index,param in enumerate(self.params)}
        row_styles={'sourceRow','classicDual','classicShape','sourceFMMode'}
        checked_assets=set()
        for page in (page for page in self.layout if page['kind']=='sources' and page['source_ids']):
            tab=next(tab for tab in self.tui['tabs'] if (tab['fnKeyIndex'],tab['fnKeySubIndex'])==(page['function_key'],page['subtab']))
            nodes=tab['componentDefinition']['componentsData']
            osc=page['source_ids'][0]
            gesture=next(node for node in nodes if node['componentData']['name']=='Shape drag')
            classic_count=sum(slot['style'] in row_styles and slot.get('family') in (None,0) for slot in page['slots'])
            classic_width=1064 if classic_count<=4 else 872
            self.assertEqual(gesture['bounds']['bounds'],f'40 142 {classic_width} 464')
            self.assertEqual(gesture['componentData']['data']['filmStrip'],f'source-scan-touch-{classic_width}.png')
            self.assertIn(f'IndexedEnabling/0/8/Parameter {byid[f"source{osc}.algorithm"]}',gesture['bounds']['additionalInvalidatingHandles'])
            for family in (0,1):
                gate=f'IndexedEnabling/{family}/8/Parameter {byid[f"source{osc}.algorithm"]}'
                count=sum(slot['style'] in row_styles and slot.get('family') in (None,family) for slot in page['slots'])
                step=11 if count<=4 else 9
                scopes=[node for node in nodes if node['componentData']['type']=='Image' and node['componentData']['data'].get('image') in (f'wave-source-{step}-0.png',f'wave-source-{step}-1.png') and gate in node['bounds'].get('additionalInvalidatingHandles',[])]
                self.assertEqual(len(scopes),96*2*2)
                self.assertEqual({int(node['bounds']['bounds'].split()[0]) for node in scopes},{43+point*step for point in range(96)})
                self.assertEqual({int(node['bounds']['bounds'].split()[1]) for node in scopes},{154,362})
                self.assertTrue(all(node['bounds']['bounds'].split()[2:]==[str(step+2),'208'] for node in scopes))
            displays=[node for node in nodes if node['componentData']['type'].startswith(f'SourceTableDisplay{osc}Width')]
            self.assertEqual(len(displays),6)
            for family in range(2,8):
                count=sum(slot['style'] in row_styles and slot.get('family') in (None,family) for slot in page['slots'])
                width=1064 if count<=4 else 872 if count<=8 else 776
                gate=f'IndexedEnabling/{family}/8/Parameter {byid[f"source{osc}.algorithm"]}'
                view=next(node for node in displays if gate in node['bounds']['additionalInvalidatingHandles'])
                self.assertEqual(view['bounds']['bounds'],f'40 142 {width} 464')
                controls=[slot for slot in page['slots'] if slot['style'] in row_styles and slot.get('family') in (None,family)]
                self.assertTrue(all(slot['x']>40+width for slot in controls))
                self.assertEqual(view['handle remapping']['map'],[{'key':'Data','value':f'Parameter {byid[f"wavetable{osc}.position"]}'}])
                table=self.defs[view['componentData']['type']]['componentsData']
                hint=next(node for node in table if node['componentData']['name']=='Table scan hint')
                hint_y=float(hint['bounds']['bounds'].split()[1])
                self.assertEqual(hint_y,440)
                selected=[node for node in table if 'selected table' in node['componentData']['name']]
                self.assertEqual(len(selected),64*2)
                step,left={776:(11,36),872:(12,52),1064:(15,52)}[width]
                self.assertEqual({int(node['bounds']['bounds'].split()[0]) for node in selected},{left-1+point*step for point in range(64)})
                self.assertTrue(all(node['bounds']['bounds'].split()[1:]==['382',str(step+2),'48'] for node in selected))
                self.assertTrue(all(node['componentData']['data']['image']==f'table-source-selected-{step}.png' for node in selected))
                self.assertTrue(all(float(node['bounds']['bounds'].split()[1])+float(node['bounds']['bounds'].split()[3])<=hint_y for node in selected))
                scan=next(node for node in table if node['componentData']['name']=='Wavetable scan drag')
                self.assertIs(table[-1],scan)
                self.assertFalse(self.defs[view['componentData']['type']]['ignoreMousePresses'])
                self.assertEqual(scan['bounds']['bounds'],f'0 0 {width} 464')
                self.assertEqual(scan['componentData']['data']['numFrames'],1)
                touch=scan['componentData']['data']['filmStrip']
                if touch not in checked_assets:
                    with Image.open(PROJECT/'skins'/touch) as image:
                        self.assertEqual(image.size,(width,464));self.assertIsNone(image.getbbox())
                    checked_assets.add(touch)
                overview=next(node for node in table if node['componentData']['name']=='All wavetable frames')
                self.assertEqual(overview['componentData']['data']['image'],f'table-source-{width}.png')
                atlas=overview['componentData']['data']['image']
                if atlas not in checked_assets:
                    with Image.open(PROJECT/'skins'/atlas) as image:self.assertEqual(image.size,(width,464*100))
                    checked_assets.add(atlas)

    def test_selection_button_captions_cannot_intercept_touches(self):
        def rect(node):return tuple(float(n) for n in node['bounds']['bounds'].split())
        for key,panel in self.defs.items():
            if not key.startswith('ChoicePanel'):continue
            buttons=[n for n in panel['componentsData'] if n['componentData']['type']=='Button']
            labels=[n for n in panel['componentsData'] if n['componentData']['type']=='Label']
            for button in buttons:
                x,y,w,h=rect(button)
                for label in labels:
                    xx,yy,ww,hh=rect(label)
                    self.assertFalse(x<xx+ww and xx<x+w and y<yy+hh and yy<y+h)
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
        self.assertEqual({slot['y'] for slot in mixer},{500})
        self.assertEqual({slot['x'] for slot in mixer},{28+176*column for column in (0,1,2,3,5,6)})
        for slot in mixer:
            self.assertEqual((slot['w'],slot['h']),(168,110))
            self.assertGreater(slot['y'],476)
            definition=self._control_definition(page,slot)
            dials=[node for node in definition['componentsData'] if node['componentData']['type']=='Knob']
            self.assertEqual(len(dials),1)
            self.assertEqual(dials[0]['bounds']['bounds'],'52 22 64 64')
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
        nodes=tab['componentDefinition']['componentsData']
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
        scopes=[node for node in nodes if node['componentData']['type']=='Image' and node['componentData']['data'].get('image') in ('wave-overview-0.png','wave-overview-1.png')]
        self.assertEqual(len(scopes),3*96*2*2)
        self.assertEqual({float(node['bounds']['bounds'].split()[1]) for node in scopes},{154,312})
        self.assertTrue(all(float(node['bounds']['bounds'].split()[3])==158 for node in scopes))
        unison=next(i for i,param in enumerate(self.params) if param['id']=='unison')
        definition=self.defs[f'p{unison}-unisonHeader']
        self.assertTrue(any(node['componentData']['type']=='Knob' for node in definition['componentsData']))
        self.assertNotIn(f'ChoicePanel{unison}',self.defs)

    def _native_dropdowns(self):
        """Discover selectors from native actions, independent of layout metadata."""
        byid={p['id']:i for i,p in enumerate(self.params)}
        result=[]
        def resolve(handle,inherited):return inherited if handle=='Data' else handle
        def visit(nodes,inherited,origin,gates,tab,stack):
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
                            elif key=='BrowserCurrent' and identity=='ui.presets.open':targets.add(handle)
                if targets:
                    self.assertEqual(targets,{handle},(key,targets,handle))
                    self.assertIsNotNone(handle,key)
                    self.assertTrue(handle.startswith('Parameter '),key)
                    result.append(dict(component=key,parameter=int(handle.split()[-1]),bounds=absolute,conditions=set(conditions),node=node,definition=definition,tab=tab))
                visit(children,handle,absolute[:2],conditions,tab,stack|{key})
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
            self.assertEqual(native['node']['bounds']['acceptsHWFocus'],'Yes')
            for state in ('focussed','unfocussed'):
                self.assertIn(native['definition']['backgroundData'][state]['image'],{r['image'] for r in records})
        for record in expected:
            self.assertTrue(any(matches(n,record) for n in actual),('Styled dropdown lost its native binding',record))
        # All function-key pages and each independent More scene participate.
        self.assertEqual({n['tab'][0] for n in actual},set(range(6)))
        for page in (p for p in self.layout if p.get('is_more')):
            choice_ids={s['index'] for s in page['slots'] if self.params[s['index']]['kind']=='choice' or self.params[s['index']].get('menuChoices')}
            if choice_ids:self.assertTrue(page['dropdowns'],page['title'])

    def test_dropdown_backgrounds_fit_their_original_controls_and_caption_space(self):
        checked=set()
        for page in self.layout:
            for item in page.get('dropdowns',[]):
                token=(item['image'],item['w'],item['h'],tuple(item['body']))
                if token in checked:continue
                checked.add(token)
                self.assertTrue(item['image'].startswith('dropdown-'))
                x,y,w,h=item['body']
                self.assertGreaterEqual(x,0);self.assertGreaterEqual(y,0)
                self.assertGreater(w,0);self.assertGreater(h,0)
                self.assertLessEqual(x+w,item['w']);self.assertLessEqual(y+h,item['h'])
                with Image.open(PROJECT/'skins'/item['image']) as image:
                    self.assertEqual(image.mode,'RGBA')
                    self.assertEqual(image.size,(item['w'],item['h']))
                    alpha=image.getchannel('A')
                    box=alpha.getbbox();self.assertIsNotNone(box)
                    self.assertGreaterEqual(box[0],x);self.assertGreaterEqual(box[1],y)
                    self.assertLessEqual(box[2],x+w);self.assertLessEqual(box[3],y+h)
                    # Titles above the value body remain over the panel rather
                    # than acquiring an opaque rectangle from another widget.
                    if y:self.assertIsNone(alpha.crop((0,0,image.width,y)).getbbox())
        self.assertTrue(checked)

    def test_all_visible_rotary_and_fader_widgets_use_shared_material_assets(self):
        seen=set()
        def visit(value):
            if isinstance(value,dict):
                cd=value.get('componentData',{})
                if cd.get('type')=='Knob':
                    data=cd['data'];name=data['filmStrip'];seen.add(name)
                    if re.fullmatch(r'source-scan-touch-(776|872|1064)\.png',name):
                        self.assertEqual(data['numFrames'],1)
                        with Image.open(PROJECT/'skins'/name) as image:self.assertIsNone(image.getbbox())
                    else:
                        self.assertRegex(name,r'^(knob-(48|64|80|112|132)-(bi|uni)|fader-(100|128|190|268)|chip-fader)\.png$')
                        self.assertEqual(data['numFrames'],127)
                for child in value.values():visit(child)
            elif isinstance(value,list):
                for child in value:visit(child)
        visit(self.tui)
        self.assertIn('chip-fader.png',seen)
        self.assertTrue(any(name.startswith('knob-') for name in seen))

    def test_arp_faders_share_the_brushed_metal_cap_and_full_value_travel(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        import mpc_skin_theme as theme
        with Image.open(PROJECT/'skins/chip-fader.png') as image:
            self.assertEqual(image.size,(100,48*127))
            for frame in (0,63,126):
                actual=image.crop((0,frame*48,100,(frame+1)*48)).convert('RGBA')
                expected=Image.new('RGBA',(100,48));expected.alpha_composite(theme.fader(100,frame).resize((100,24),Image.Resampling.LANCZOS),(0,24))
                self.assertTrue(actual.tobytes()==expected.tobytes(),f'ARP fader frame {frame} differs from the shared material')
                self.assertIsNone(actual.getchannel('A').crop((0,0,100,24)).getbbox(),'The metal cap obscures the value readout')
            first=image.crop((0,0,100,48)).convert('RGB')
            last=image.crop((0,126*48,100,127*48)).convert('RGB')
            def brightness(frame,box):
                return sum(ImageStat.Stat(frame.crop(box)).mean)
            self.assertGreater(brightness(first,(6,28,24,44)),brightness(last,(6,28,24,44)))
            self.assertGreater(brightness(last,(76,28,94,44)),brightness(first,(76,28,94,44)))

    def test_perspective_overview_reads_every_resource_frame(self):
        sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
        import mpc_table_surface
        tables=mpc_table_surface.read_tables(PROJECT/'Content/ti-wavetables.vwt')
        if not tables:self.skipTest('Personal wavetable resource not present')
        self.assertEqual(len(tables),100)
        self.assertGreater(max(map(len,tables)),5)
        self.assertTrue(all(len(wave)==2048 for table in tables for wave in table))
        with Image.open(PROJECT/'skins/table-perspective.png') as image:self.assertEqual(image.size,(584,27200))

    def test_connected_line_atlases_join_at_extreme_slopes(self):
        # Reassemble shipped bands so horizontal joins and vertical seams are checked together.
        for name,step,height,bands in [('wave-wide.png',6,160,1),('wave-source-9.png',9,416,2),('wave-source-11.png',11,416,2),('wave-overview.png',4,316,2),('filter-line-red.png',6,236,1),('filter-detail-red.png',2,192,4),('filter-detail-grey.png',2,192,4),('lfo-line.png',6,192,1),('table-selected-wide.png',8,44,1),('table-source-selected-11.png',11,48,1),('table-source-selected-12.png',12,48,1),('table-source-selected-15.png',15,48,1)]:
            band_height=height//bands
            levels=128 if name.startswith('filter-detail-') else 64
            top=levels-1;middle=levels//2
            with ExitStack() as stack:
                files=[name.replace('.png',f'-{band}.png') if bands>1 else name for band in range(bands)]
                sources=[stack.enter_context(Image.open(PROJECT/'skins'/file)) for file in files]
                self.assertTrue(all(source.size==(step+2,band_height*levels*levels) for source in sources))
                for a,b,c in [(0,top,0),(top,0,top),(middle-2,middle-1,middle),(middle-1,middle-2,middle-3),(0,0,top),(top,top,0)]:
                    image=Image.new('RGBA',(step*2+2,height))
                    for offset,start,end in [(0,a,b),(step,b,c)]:
                        frame=start*levels+end
                        for band,source in enumerate(sources):
                            image.alpha_composite(source.crop((0,frame*band_height,step+2,(frame+1)*band_height)),(offset,band*band_height))
                    alpha=image.getchannel('A');pixels=alpha.load()
                    active={(x,y) for x in range(image.width) for y in range(height) if pixels[x,y]>=64}
                    self.assertTrue(active)
                    remaining=set(active);stack_pixels=[remaining.pop()]
                    while stack_pixels:
                        x,y=stack_pixels.pop()
                        for dx in (-1,0,1):
                            for dy in (-1,0,1):
                                point=(x+dx,y+dy)
                                if point in remaining:remaining.remove(point);stack_pixels.append(point)
                    self.assertFalse(remaining,(name,a,b,c,'disconnected line pixels'))
                if levels==128:
                    for level,expected_y in ((127,2),(75,79),(0,189)):
                        tile=Image.new('RGBA',(4,height));frame=level*levels+level
                        for band,source in enumerate(sources):tile.alpha_composite(source.crop((0,frame*band_height,4,(frame+1)*band_height)),(0,band*band_height))
                        alpha=tile.getchannel('A')
                        peak=max(range(height),key=lambda y:sum(alpha.getpixel((x,y)) for x in range(4)))
                        self.assertLessEqual(abs(peak-expected_y),1,(name,level,peak))

    def test_overlay_duplicate_version_keys_survive_generation(self):
        text=(PROJECT/'skins/TUI.json').read_text()
        self.assertRegex(text,r'"version": 2,\s*"version": 1,\s*"actions"')



if __name__=='__main__':unittest.main()
