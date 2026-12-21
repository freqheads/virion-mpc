"""Check deployable skin geometry, complete native bindings and asset sizes."""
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
            if page['section'] not in ('MAIN','FX','ARP') and page['kind']!='sources' and not page.get('table3d'):self.assertEqual(mapped,touch)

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
        for value in coverage['controls'].values():self.assertIn(value['parameter'],ids & touch)
        self.assertTrue(all(len(self.defs[f'FilterSettingsState{i}']['componentsData'])>1 for i in range(3)))

    def test_filter_display_resolution_and_touch_geometry(self):
        for f in range(2):
            curve=self.defs[f'FilterResponse{f}']['componentsData']
            self.assertEqual(len(curve),288*2*4)
            self.assertTrue(all(n['componentData']['data']['image'].startswith('filter-detail-') for n in curve))
        def walk(v):
            if isinstance(v,dict):
                if v.get('componentData',{}).get('name','').endswith('cutoff resonance editor'):yield v
                for child in v.values():yield from walk(child)
            elif isinstance(v,list):
                for child in v:yield from walk(child)
        pads=list(walk(self.tui))
        self.assertEqual(len(pads),2)
        self.assertTrue(all(n['componentData']['data']['image']=='filter-touch.png' for n in pads))
        with Image.open(PROJECT/'skins/filter-touch.png') as im:self.assertIsNone(im.getbbox())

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

    def test_four_osc_states_each_have_one_source_or_the_mixer(self):
        tabs=[t for t in self.tui['tabs'] if t['fnKeyIndex']==1]
        self.assertEqual([t['fnKeySubIndex'] for t in tabs],[0,1,2,3])
        self.assertEqual([t['tabName'] for t in tabs],['OSC 1','OSC 2','OSC 3','OSC MIX'])
        sources=[p for p in self.layout if p['kind']=='sources']
        self.assertEqual([p['source_ids'] for p in sources],[[0],[1],[2],[]])
        self.assertEqual([p['mixer'] for p in sources],[False,False,False,True])
        self.assertEqual([p['title'] for p in sources],['OSC 1','OSC 2','OSC 3','OSC MIX'])
        self.assertFalse(any(p['title']=='WAVETABLES' for p in self.layout))
        more=next(p for p in self.layout if p['title']=='OSC COMMON')
        self.assertTrue(more['is_more']);self.assertEqual(more['subtab'],3)
        ids={self.params[s['index']]['id'] for p in sources for s in p['slots']}
        for osc in range(3):
            source=next(p for p in sources if osc in p['source_ids'])
            self.assertIn(f'source{osc}.type',ids)
            self.assertNotIn(f'source{osc}.waveform',ids)
            selector=next(s for s in source['slots'] if s['style']=='source.mode')
            self.assertIn(next(i for i,p in enumerate(self.params) if p['id']==f'source{osc}.waveform'),selector['targets'])
            types=next(p for p in self.params if p['id']==f'source{osc}.type')
            self.assertEqual(types['choices'],['Classic Oscillator','Wavetable','Grain Simple','Grain Complex'])
            table_selectors=[slot for slot in source['slots'] if slot['style']=='source.tableSelector']
            self.assertEqual({slot['family'] for slot in table_selectors},{1,2,3})
            self.assertTrue(all(self.params[slot['index']]['id']==f'wavetable{osc}.id' for slot in table_selectors))
            self.assertTrue(all((slot['x'],slot['y'],slot['w'],slot['h'])==(648,92,592,36) for slot in table_selectors))
            self.assertFalse(any(slot['style']=='sourceRow' and self.params[slot['index']]['id']==f'wavetable{osc}.id' for slot in source['slots']))
            for mode in (2,3):
                grain={self.params[s['index']]['id'] for s in source['slots'] if s.get('source')==osc and s.get('family')==mode}
                self.assertEqual(grain,{f'wavetable{osc}.id',f'source{osc}.grain.index',f'source{osc}.grain.shift',f'source{osc}.grain.spread'})
            for suffix in ['id','position','interpolate']:self.assertIn(f'wavetable{osc}.{suffix}',ids)
            smooth=next(s for s in source['slots'] if self.params[s['index']]['id']==f'wavetable{osc}.interpolate')
            self.assertGreaterEqual(smooth['x'],648)
            self.assertEqual(smooth['family'],1)
            for slot in source['slots']:
                if slot.get('source')==osc and self.params[slot['index']]['id']==f'wavetable{osc}.id':self.assertIn(slot['family'],(1,2,3))
            definition=self.defs[f'SourceTableDisplay{osc}']
            curves=[n for n in definition['componentsData'] if n['componentData']['type']=='Image']
            self.assertEqual(len(curves),64*2+1)
            overview=next(n for n in curves if n['componentData']['name']=='All wavetable frames')
            self.assertEqual(overview['componentData']['data']['numFrames'],100)
            self.assertEqual(overview['bounds']['bounds'],'0 0 584 400')

    def test_osc_controls_stay_distinct_and_reachable_for_every_source_mode(self):
        sources=[p for p in self.layout if p['kind']=='sources']
        for page in sources:
            for family in range(4):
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
                            self.assertEqual(f'wavetable{osc}.position' in source_ids,family==1)
                            self.assertEqual(f'wavetable{osc}.interpolate' in source_ids,family==1)
                            self.assertEqual(f'source{osc}.grain.index' in source_ids,family in (2,3))
                            if osc in (1,2):
                                self.assertIn('detuneCents' if osc==1 else 'oscillator3DetuneCents',source_ids)

    def test_osc_native_visibility_and_bindings_match_the_layout(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        source_handles={f'Parameter {byid[key]}' for osc in range(3)
                        for key in (f'oscillator{osc+1}',f'source{osc}.type',f'source{osc}.classic.pulseRegion')}
        for page in (p for p in self.layout if p['kind']=='sources'):
            tab=next(t for t in self.tui['tabs']
                     if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
            nodes=tab['componentDefinition']['componentsData']
            for slot in page['slots']:
                bounds=' '.join(str(slot[k]) for k in ('x','y','w','h'))
                handle=f'Parameter {slot["index"]}'
                expected=set()
                if slot.get('family') is not None:
                    family_handle=byid[f'source{slot["source"]}.type']
                    expected.add(f'IndexedEnabling/{slot["family"]}/4/Parameter {family_handle}')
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

    def test_classic_dual_control_and_centered_shape(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        for osc in range(3):
            page=next(p for p in self.layout if p['kind']=='sources' and osc in p['source_ids'])
            slots={self.params[s['index']]['id']:s for s in page['slots'] if s.get('source')==osc}
            dual=slots[f'source{osc}.classic.waveOrWidth']
            self.assertEqual(dual['caption'],'WAVE TYPE')
            self.assertEqual(dual['style'],'classicDual')
            self.assertIn(byid[f'classic{osc}.id'],dual['targets'])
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
            for key,caption in tuning:
                slot=next(s for s in source['slots'] if self.params[s['index']]['id']==key)
                self.assertIsNone(slot.get('mode'));self.assertIsNone(slot.get('family'))
                self.assertEqual(slot['y'],366);self.assertGreaterEqual(slot['x'],648);self.assertEqual(slot['caption'],caption)
                self.assertIn(slot['index'],maps[source['function_key'],source['subtab']].values())
        osc3=next(p for p in sources if 2 in p['source_ids'])
        dual=next(s for s in osc3['slots'] if self.params[s['index']]['id']=='source2.classic.waveOrWidth')
        self.assertIn(byid['pulseWidth'],dual['targets'])
        self.assertFalse(any(p['id']=='pulseWidth3' for p in self.params))

    def test_each_oscillator_reserves_two_rows_of_four_equal_knobs_beside_the_waveform(self):
        row_styles={'sourceRow','classicDual','classicShape'}
        columns={648,792,936,1080}
        for page in (p for p in self.layout if p['kind']=='sources' and not p['mixer']):
            controls=[s for s in page['slots'] if s['style'] in row_styles]
            self.assertTrue(controls)
            for slot in controls:
                self.assertIn(slot['x'],columns);self.assertIn(slot['y'],{190,366})
                self.assertEqual((slot['w'],slot['h']),(136,110))
                definition=self.defs[f'p{slot["index"]}-{slot["style"]}']
                dials=[n for n in definition['componentsData'] if n['componentData']['type']=='Knob']
                if self.params[slot['index']]['kind']=='bool':continue
                self.assertEqual(len(dials),1)
                self.assertEqual(dials[0]['bounds']['bounds'],'36 22 64 64')
            shape=next(s for s in controls if s['style']=='classicShape')
            dual=next(s for s in controls if s['style']=='classicDual')
            self.assertEqual(dual['x']-shape['x'],144)
            self.assertEqual(dual['y'],shape['y'])
            self.assertFalse(any(s.get('mode') is not None for s in controls))

    def test_osc_visualizations_have_room_and_gestures_match_their_surfaces(self):
        byid={p['id']:i for i,p in enumerate(self.params)}
        for page in (p for p in self.layout if p['kind']=='sources'):
            tab=next(t for t in self.tui['tabs']
                     if (t['fnKeyIndex'],t['fnKeySubIndex'])==(page['function_key'],page['subtab']))
            nodes=tab['componentDefinition']['componentsData']
            for osc in page['source_ids']:
                displays=[n for n in nodes if n['componentData']['type']==f'SourceTableDisplay{osc}']
                self.assertEqual(len(displays),3)
                self.assertTrue(all(n['bounds']['bounds'].split()[1:]==['150','584','400'] for n in displays))
                plot_right=40+584
                for slot in page['slots']:
                    if slot.get('source')!=osc:continue
                    if slot['style'] in ('sourceRow','classicShape','classicDual'):self.assertGreater(slot['x'],plot_right)
                targets={n['handle remapping']['map'][0]['value'] for n in displays}
                self.assertEqual(targets,{f'Parameter {byid[f"wavetable{osc}.position"]}',
                                          f'Parameter {byid[f"source{osc}.grain.index"]}'})
                table=self.defs[f'SourceTableDisplay{osc}']['componentsData']
                hint=next(n for n in table if n['componentData']['name']=='Table scan hint')
                hint_y=float(hint['bounds']['bounds'].split()[1])
                selected=[n for n in table if 'selected table' in n['componentData']['name']]
                self.assertTrue(selected)
                for node in selected:
                    _,y,_,height=map(float,node['bounds']['bounds'].split())
                    self.assertLessEqual(y+height,hint_y)
                scan=next(n for n in table if n['componentData']['name']=='Wavetable scan drag')
                # The transparent editor must sit above artwork and captions.
                self.assertIs(table[-1],scan)
                self.assertEqual(self.defs[f'SourceTableDisplay{osc}']['ignoreMousePresses'],False)
                self.assertEqual(scan['bounds']['bounds'],'0 0 584 400')
                self.assertEqual(scan['componentData']['data']['numFrames'],1)
                with Image.open(PROJECT/'skins'/scan['componentData']['data']['filmStrip']) as image:
                    self.assertEqual(image.size,(584,400));self.assertIsNone(image.getbbox())
                overview=next(n for n in table if n['componentData']['name']=='All wavetable frames')
                with Image.open(PROJECT/'skins'/overview['componentData']['data']['image']) as image:
                    self.assertEqual(image.size,(584,400*100))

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

    def test_mixer_matches_ti_control_set_and_unison_is_a_knob(self):
        source=next(p for p in self.layout if p['kind']=='sources' and p['mixer'])
        self.assertEqual(source['source_ids'],[])
        mixer=[s for s in source['slots'] if s['style'] in ('mixer','mixerMain')]
        controls={self.params[s['index']]['id'] for s in mixer}
        self.assertEqual(controls,{'oscillatorMix','oscillatorSectionGain','oscillator3Level','subLevel','noiseLevel','ringModLevel'})
        byid={self.params[s['index']]['id']:s for s in mixer}
        self.assertEqual(byid['oscillatorMix']['style'],'mixerMain')
        self.assertEqual(byid['oscillatorMix']['y'],byid['oscillatorSectionGain']['y'])
        self.assertEqual(byid['oscillatorSectionGain']['x']-byid['oscillatorMix']['x'],304)
        self.assertEqual({s['y'] for s in mixer},{168,370})
        self.assertEqual({s['x'] for s in mixer},{40,344,648,952})
        for slot in mixer:
            self.assertEqual((slot['w'],slot['h']),(288,174))
            definition=self.defs[f'p{slot["index"]}-{slot["style"]}']
            self.assertTrue(any(n['componentData']['type']=='Knob' for n in definition['componentsData']))
        q=next(q for q in self.qlinks['Screen Mode Q-Links']['map']
               if (q['Tab']-1,q['SubTab']-1)==(source['function_key'],source['subtab']))
        self.assertTrue({s['index'] for s in mixer}<=set(q['Q-Links'].values()))
        sub_wave=next(s for s in source['slots'] if self.params[s['index']]['id']=='subWaveform')
        self.assertEqual(sub_wave['style'],'mixerSelect')
        self.assertEqual((sub_wave['x'],sub_wave['y'],sub_wave['w'],sub_wave['h']),(648,420,280,48))
        self.assertEqual(q['Q-Links']['Q-Link 4'],sub_wave['index'])
        self.assertIn(f'ChoicePanel{sub_wave["index"]}',self.defs)
        unison=next(i for i,p in enumerate(self.params) if p['id']=='unison')
        definition=self.defs[f'p{unison}-unisonHeader']
        self.assertTrue(any(n['componentData']['type']=='Knob' for n in definition['componentsData']))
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
                    if name=='source-scan-touch.png':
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
        # Test the exact shipped pixels, including the two overlapping columns.
        for name,step,height in [('wave-wide.png',6,160),('wave-source.png',6,244),('filter-line-red.png',6,236),('lfo-line.png',6,192),('table-selected-wide.png',8,44),('table-source-selected.png',8,48)]:
            with Image.open(PROJECT/'skins'/name) as source:
                for a,b,c in [(0,63,0),(63,0,63),(30,31,32),(31,30,29),(0,0,63),(63,63,0)]:
                    image=Image.new('RGBA',(step*2+2,height))
                    for offset,start,end in [(0,a,b),(step,b,c)]:
                        frame=start*64+end
                        image.alpha_composite(source.crop((0,frame*height,step+2,(frame+1)*height)),(offset,0))
                    alpha=image.getchannel('A');pixels=alpha.load()
                    active={(x,y) for x in range(image.width) for y in range(height) if pixels[x,y]>=64}
                    self.assertTrue(active)
                    remaining=set(active);stack=[remaining.pop()]
                    while stack:
                        x,y=stack.pop()
                        for dx in (-1,0,1):
                            for dy in (-1,0,1):
                                point=(x+dx,y+dy)
                                if point in remaining:remaining.remove(point);stack.append(point)
                    self.assertFalse(remaining,(name,a,b,c,'disconnected line pixels'))

    def test_overlay_duplicate_version_keys_survive_generation(self):
        text=(PROJECT/'skins/TUI.json').read_text()
        self.assertRegex(text,r'"version": 2,\s*"version": 1,\s*"actions"')



if __name__=='__main__':unittest.main()
