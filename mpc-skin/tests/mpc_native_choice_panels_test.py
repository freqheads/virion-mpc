"""Check shared choice art, native radio buttons and transparent text layers."""
import json
import math
from pathlib import Path
import sys
import unittest

from PIL import Image
from mpc_choice_test_support import choice_panel_children

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
import mpc_choice_panels
import mpc_graphics
import mpc_static_panels


class NativeChoicePanelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tui=json.loads((PROJECT/'skins/TUI.json').read_text())['pageData']
        cls.params=json.loads((PROJECT/'parameters.json').read_text())
        layout=json.loads((PROJECT/'skin-layout.json').read_text())
        cls.native_tables=any(page.get('native_source_viewport') for page in layout)
        cls.aliases=mpc_graphics.native_mpc_parameter_aliases(cls.params) if cls.native_tables else {}
        cls.byid={parameter['id']:index for index,parameter in enumerate(cls.params)}
        cls.definitions={item['key']:item['value'] for item in cls.tui['componentDefinitions']['localComponentDefinitions']}
        cls.panels={int(key.removeprefix('ChoicePanel')):value
                    for key,value in cls.definitions.items() if key.startswith('ChoicePanel')}

    def test_shared_art_keeps_native_selection_paging_and_close_bindings(self):
        self.assertTrue(self.panels)
        referenced={}
        for index,panel in self.panels.items():
            parameter=self.params[index]
            choices=parameter.get('menuChoices',parameter.get('choices',['Off','On']))
            count=math.ceil(len(choices)/mpc_choice_panels.PAGE_SIZE)
            page_width=min(100,(1200-12*(count-1))//count)
            opened=self.byid['ui.choice.'+parameter['id']+'.open']
            page=self.byid['ui.choice.'+parameter['id']+'.page']
            buttons=[node for node in choice_panel_children(panel,self.definitions) if node['componentData']['type']=='Button']
            options=[];page_buttons=[]
            for node in buttons:
                name=node['componentData']['name'];data=node['componentData']['data']
                if name=='Close':
                    style='close';target=opened;button_id=1;group=1;size=(64,64)
                elif name.startswith('Option page '):
                    style='page' if page_width==100 else f'page-{page_width}'
                    target=page;button_id=int(name.split()[-1])-1;group=count;size=(page_width,48)
                    page_buttons.append(button_id)
                else:
                    style='row';target=index;button_id=int(name.split(' | ',1)[0].split()[-1]);group=parameter.get('menuValueCount',len(choices));size=(592,72)
                    options.append((button_id,name.split(' | ',1)[1]))
                with self.subTest(parameter=parameter['id'],button=name):
                    self.assertEqual((data['buttonId'],data['numButtonsInGroup']),(button_id,group))
                    self.assertEqual(data['gestureBehaviour'],'Instant')
                    host_index=self.aliases.get(target,target)
                    self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':f'Parameter {host_index}'}])
                    self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
                    self.assertEqual(tuple(map(int,node['bounds']['bounds'].split()[2:])),size)
                    if name=='Close':self.assertEqual(node['bounds']['bounds'],'1176 12 64 64')
                    elif name.startswith('Option page '):
                        self.assertEqual(node['bounds']['bounds'],f'{40+(page_width+12)*button_id} 560 {page_width} 48')
                        x,y,w,h=map(int,node['bounds']['bounds'].split())
                        self.assertGreaterEqual(x,40);self.assertLessEqual(x+w,1240)
                        self.assertLessEqual(y+h,628)
                    for state in ('on','off'):
                        filename=f'choice-{style}-{state}.png'
                        self.assertEqual(data[state+'Image'],filename)
                        self.assertEqual(referenced.setdefault(filename,size),size)
            self.assertEqual(options,list(enumerate(choices)))
            self.assertEqual(page_buttons,list(range(count)) if count>1 else [])
            self.assertEqual(sum(node['componentData']['name']=='Close' for node in buttons),1)
        self.assertTrue({'choice-row-on.png','choice-row-off.png','choice-close-on.png','choice-close-off.png'}<=set(referenced))
        for filename,size in referenced.items():
            with Image.open(PROJECT/'skins'/filename) as image:
                self.assertEqual(image.size,size)
                self.assertEqual(image.mode,'RGBA')
                alpha=image.getchannel('A')
                self.assertGreater(alpha.getextrema()[0],0)
                self.assertLessEqual(alpha.crop((4,4,image.width-4,image.height-4)).getextrema()[1],16)

    def test_native_captions_follow_button_visibility_and_pass_touches_through(self):
        checked=0
        for index,panel in self.panels.items():
            nodes=choice_panel_children(panel,self.definitions)
            inline_options=self.native_tables and self.params[index]['id'] in {f'wavetable{i}.id' for i in range(3)}
            if inline_options:
                choices=self.params[index]['menuChoices']
                self.assertEqual(len(nodes),4+3*len(choices)+2*math.ceil(len(choices)/mpc_choice_panels.PAGE_SIZE))
                self.assertEqual(sum(node['componentData']['name'].endswith(' browse marker') for node in nodes),len(choices))
                self.assertFalse(any(node['componentData']['name'].endswith(' browse highlight') for node in nodes))
            for button in (node for node in nodes if node['componentData']['type']=='Button'):
                name=button['componentData']['name']
                matches=[node for node in nodes if node['componentData']['name']==name+' caption']
                with self.subTest(parameter=self.params[index]['id'],button=name):
                    self.assertEqual(len(matches),1)
                    caption=matches[0];checked+=1
                    self.assertLess(nodes.index(caption),nodes.index(button))
                    self.assertEqual(caption['bounds'].get('additionalInvalidatingHandles',[]),
                                     button['bounds'].get('additionalInvalidatingHandles',[]))
                    self.assertEqual(caption['bounds']['showWhenDataModelInvalid'],'Show')
                    self.assertEqual(caption['bounds']['acceptsHWFocus'],'No')
                    if inline_options and name!='Close':
                        x,y,w,h=map(int,button['bounds']['bounds'].split())
                        padding=0 if name.startswith('Option page ') else 18
                        self.assertEqual(caption['bounds']['bounds'],f'{x+padding} {y} {w-2*padding} {h}')
                        child=caption
                    else:
                        self.assertEqual(caption['bounds']['bounds'],button['bounds']['bounds'])
                        definition=self.definitions[caption['componentData']['type']]
                        self.assertTrue(definition['ignoreMousePresses'])
                        self.assertEqual(definition['actions'],[])
                        for state in ('focussed','unfocussed'):
                            self.assertEqual(definition['backgroundData'][state]['colour'],'00000000')
                            self.assertEqual(definition['backgroundData'][state]['image'],'')
                        self.assertEqual(len(definition['componentsData']),1)
                        child=definition['componentsData'][0]
                    data=child['componentData']['data']
                    self.assertEqual(child['componentData']['type'],'Label')
                    self.assertEqual(data['type'],'Text')
                    self.assertEqual(data['handleName'],mpc_static_panels.STATIC_TEXT_HANDLE)
                    self.assertEqual(list(data),['version','textStyle','type','handleName','text'])
                    self.assertEqual(child['bounds']['showWhenDataModelInvalid'],'Show')
                    self.assertEqual(child['bounds']['acceptsHWFocus'],'No')
                    text='×' if name=='Close' else name.split()[-1] if name.startswith('Option page ') else name.split(' | ',1)[1]
                    self.assertEqual(data['text'],text)
                    expected_size=32 if name=='Close' else 21 if name.startswith('Option page ') else 23
                    self.assertEqual(data['textStyle']['font']['height'],expected_size)
        self.assertGreater(checked,0)

    def test_shared_flat_button_art_preserves_readability_and_the_full_hit_rectangle(self):
        for size in ((592,72),(100,48),(81,48),(64,64)):
            for selected in (False,True):
                with self.subTest(size=size,selected=selected):
                    image=mpc_choice_panels.button_art(size,selected)
                    alpha=image.getchannel('A')
                    self.assertGreater(alpha.getextrema()[0],0)
                    self.assertLessEqual(alpha.crop((4,4,size[0]-4,size[1]-4)).getextrema()[1],16)
                    self.assertGreater(alpha.getpixel((1,1)),200)
                    caption=Image.new('RGBA',size,'#f4f3ef');caption.alpha_composite(image)
                    self.assertGreaterEqual(min(caption.getpixel((size[0]//2,size[1]//2))[:3]),230)

    def test_popup_instructions_and_filter_titles_describe_the_native_controls(self):
        for index,panel in self.panels.items():
            children=panel['componentsData']
            instruction=next(node for node in children if node['componentData']['name']=='instruction')
            self.assertEqual(instruction['componentData']['data']['text'],'TURN WHEEL TO BROWSE · PRESS TO APPLY · TAP AN OPTION TO APPLY')
            self.assertFalse(any(node['componentData']['name'] in ('Done','Done caption') for node in children))
            identity=self.params[index]['id']
            if identity in ('filter1Mode','filter2Mode'):
                title=next(node for node in children if node['componentData']['name']=='title')
                self.assertEqual(title['componentData']['data']['text'],
                                 'FILTER 1 MODE' if identity=='filter1Mode' else 'FILTER 2 MODE')

    def test_modulation_routes_share_options_and_amounts(self):
        bodies={key for key in self.definitions if key.startswith('ModulationChoiceOptions')}
        def handle(identity):
            index=self.byid[identity]
            return f'Parameter {self.aliases.get(index,index)}'

        dedicated=any(self.params[index]['id'].startswith('ui.tiMatrix.') for index in self.panels)
        if dedicated:
            groups=[[f'ui.tiMatrix.{slot}.source' for slot in range(6)],
                    [f'ui.tiMatrix.{slot}.dest{leg}' for slot in range(6) for leg in range(3)]]
            amounts_expected=[handle(f'ui.tiMatrix.{slot}.amount{leg}')
                              for slot in range(6) for leg in range(3)]
        else:
            groups=[[f'mod{route}.{field}' for route in range(32)] for field in ('source','destination')]
            amounts_expected=[handle(f'mod{route}.amount') for route in range(32)]
        typed=any(self.params[index]['id'].startswith('matrix') for index in self.panels)
        if typed:
            groups.extend([[f'matrix{slot}.source' for slot in range(6)],
                           [f'matrix{slot}.target{leg}.destination' for slot in range(6) for leg in range(3)]])
            amounts_expected.extend(handle(f'matrix{slot}.target{leg}.amount')
                                    for slot in range(6) for leg in range(3))
        used_bodies=set()
        for group in groups:
            used=set()
            for identity in group:
                panel=self.panels[self.byid[identity]]
                options=[node for node in panel['componentsData'] if node['componentData']['type'] in bodies]
                self.assertEqual(len(options),1)
                used.add(options[0]['componentData']['type'])
                target=next(pair['value'] for pair in options[0]['handle remapping']['map']
                            if pair['key']=='ChoiceValue')
                self.assertEqual(target,handle(identity))
            self.assertEqual(len(used),1)
            used_bodies.update(used)
        self.assertEqual(bodies,used_bodies)

        scenes=[tab['componentDefinition'] for tab in self.tui['tabs']]+list(self.definitions.values())
        amount_types={'ModulationDepth','ModulationAmount','MatrixDepth'}
        amounts=[node for scene in scenes for node in scene['componentsData']
                 if node['componentData']['name']=='Modulation amount' or
                    node['componentData']['type'].split('--')[-1] in amount_types]
        amount_targets=[next(pair['value'] for pair in node['handle remapping']['map']
                             if pair['key']=='Data') for node in amounts]
        self.assertCountEqual(amount_targets,amounts_expected)

    def test_no_caption_specific_png_is_referenced(self):
        def image_names(value):
            if isinstance(value,dict):
                for key,child in value.items():
                    if key in ('image','onImage','offImage','filmStrip') and isinstance(child,str):yield child
                    yield from image_names(child)
            elif isinstance(value,list):
                for child in value:yield from image_names(child)
        self.assertFalse(any(name.startswith('choice-caption-') for name in image_names(self.tui)))


if __name__=='__main__':unittest.main()
