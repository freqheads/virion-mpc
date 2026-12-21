"""Check the actual single-tab navigator, page ownership and Q-Link routing."""
import json
from pathlib import Path
import re
import unittest

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'


class NavigationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tui=json.loads((PROJECT/'skins/TUI.json').read_text())['pageData']
        cls.layout=json.loads((PROJECT/'skin-layout.json').read_text())
        cls.parameters=json.loads((PROJECT/'parameters.json').read_text())
        cls.byid={parameter['id']:index for index,parameter in enumerate(cls.parameters)}
        cls.definitions={item['key']:item['value'] for item in cls.tui['componentDefinitions']['localComponentDefinitions']}
        cls.page_handle=f'Parameter {cls.byid["ui.page"]}'
        cls.open_handle=f'Parameter {cls.byid["ui.nav.open"]}'

    def test_one_native_tab_has_exclusive_page_and_picker_roots(self):
        self.assertEqual(len(self.tui['tabs']),1)
        root=self.tui['tabs'][0]
        self.assertEqual((root['tabName'],root['fnKeyIndex'],root['fnKeySubIndex']),('VIRION',0,0))
        self.assertEqual(root['qlinkBoundsData'],[])
        pages=root['componentDefinition']['componentsData']
        self.assertEqual(len(pages),25)
        self.assertEqual([page['page_id'] for page in self.layout],list(range(23)))
        for index,(node,page) in enumerate(zip(pages,self.layout)):
            self.assertEqual(node['componentData']['type'],page['navigation_component'])
            self.assertEqual(node['bounds']['bounds'],'0 0 1280 628')
            self.assertEqual(node['bounds']['additionalInvalidatingHandles'],[
                f'IndexedEnabling/{index}/23/{self.page_handle}',
                f'IndexedEnabling/0/2/{self.open_handle}'])
        self.assertEqual(pages[-2]['componentData']['type'],'NavigationPicker')
        self.assertEqual(pages[-2]['bounds']['additionalInvalidatingHandles'],
                         [f'IndexedEnabling/1/2/{self.open_handle}'])
        self.assertEqual(pages[-1]['componentData']['name'],'Loaded runtime version')
        self.assertEqual(pages[-1]['handle remapping']['map'],
                         [{'key':'Data','value':f'Parameter {self.byid["visual.frame"]}'}])
        self.assertNotIn(f'Parameter {self.byid["visual.frame"]}',
                         [item['key'] for item in self.tui['replacementStrings']])

    def test_all_page_buttons_write_the_page_and_close_is_separate(self):
        children=self.definitions['NavigationPicker']['componentsData']
        buttons=[node for node in children if node['componentData']['type']=='Button']
        destinations=[node for node in buttons if node['componentData']['name'].startswith('Navigate page ')]
        self.assertEqual(len(destinations),44)
        for node in destinations:
            index=int(node['componentData']['name'].split()[2])
            data=node['componentData']['data']
            self.assertEqual((data['buttonId'],data['numButtonsInGroup']),(index,23))
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':self.page_handle}])
            x,y,w,h=map(int,node['bounds']['bounds'].split())
            self.assertTrue(0<=x<x+w<=1280 and 0<=y<y+h<=628)
            caption=next(child for child in children
                         if child['componentData']['name']==f'Navigate page {index} caption')
            self.assertEqual(caption['componentData']['data']['text'],self.parameters[self.byid['ui.page']]['choices'][index])
            self.assertEqual(caption['bounds']['bounds'],node['bounds']['bounds'])
        close=next(node for node in buttons if node['componentData']['name']=='Close navigation')
        self.assertEqual(close['handle remapping']['map'],[{'key':'Data','value':self.open_handle}])
        version=next(node for node in children if node['componentData']['name']=='Runtime version')
        self.assertEqual(version['componentData']['data']['type'],'Value')
        self.assertEqual(version['handle remapping']['map'],
                         [{'key':'Data','value':f'Parameter {self.byid["visual.frame"]}'}])

    def test_current_page_selection_closes_without_a_same_value_write(self):
        children=self.definitions['NavigationPicker']['componentsData']
        current=[node for node in children if node['componentData']['name'].startswith('Close current page ')]
        self.assertEqual(len(current),23)
        for index,node in enumerate(current):
            data=node['componentData']['data']
            self.assertEqual((data['buttonId'],data['numButtonsInGroup']),(1,1))
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':self.open_handle}])
            self.assertEqual(node['bounds']['additionalInvalidatingHandles'],
                             [f'IndexedEnabling/{index}/23/{self.page_handle}'])
        radio=[node for node in children if node['componentData']['type']=='Button'
               and node['componentData']['name'].startswith('Navigate page ')]
        for selected in range(23):
            for destination in range(23):
                available=[]
                for node in radio:
                    if node['componentData']['data']['buttonId']!=destination:continue
                    gate=node['bounds']['additionalInvalidatingHandles'][0]
                    match=re.fullmatch(r'RangedEnabling/(\d+)/(\d+)/23/'+re.escape(self.page_handle),gate)
                    self.assertIsNotNone(match)
                    if int(match[1])<=selected<=int(match[2]):available.append(node)
                self.assertEqual(len(available),int(selected!=destination))

    def test_more_back_and_pages_buttons_preserve_existing_controls(self):
        links={1:('MORE  >',5),3:('MORE  >',5),6:('MORE  >',7),8:('MORE  >',9),
               20:('MORE  >',21),5:('<  BACK',1),7:('<  BACK',6),9:('<  BACK',8),21:('<  BACK',20)}
        for page in self.layout:
            children=self.definitions[page['navigation_component']]['componentsData']
            pages=next(node for node in children if node['componentData']['name']=='PAGES')
            self.assertEqual(pages['handle remapping']['map'],[{'key':'Data','value':self.open_handle}])
            expected_x=566 if page['page_id'] in (19,20) else 902
            self.assertEqual(pages['bounds']['bounds'],f'{expected_x} 12 150 48')
            if page['page_id'] not in links:continue
            name,destination=links[page['page_id']]
            link=next(node for node in children if node['componentData']['name']==name)
            self.assertEqual(link['componentData']['data']['buttonId'],destination)
            self.assertEqual(link['handle remapping']['map'],[{'key':'Data','value':self.page_handle}])

    def test_proxy_header_matches_the_original_page_assignments(self):
        qlinks=json.loads((PROJECT/'skins/Q-Links.json').read_text())['Screen Mode Q-Links']['map']
        self.assertEqual(len(qlinks),1)
        proxies=[self.byid[f'ui.qlink.{slot}'] for slot in range(16)]
        self.assertEqual(list(qlinks[0]['Q-Links'].values()),proxies)
        self.assertEqual(qlinks[0]['Bank Direction'],'RowTopDown')
        header=(PROJECT/'src/Navigation.hpp').read_text()
        rows=[list(map(int,row.split(','))) for row in re.findall(r'^    \{\{([\d,\-]+)\}\},',header,re.M)]
        self.assertEqual(rows,[page['qlink_targets'] for page in self.layout])
        self.assertEqual(len(rows),23)
        for page in self.layout:
            self.assertTrue({target for target in page['qlink_targets'] if target>=0}
                            <= {slot['index'] for slot in page['slots']})

    def test_q_link_actions_use_proxies_without_rebinding_controls(self):
        proxy_indices={self.byid[f'ui.qlink.{slot}']:slot for slot in range(16)}
        checked=[]
        def visit(key,page,inherited=None,stack=frozenset()):
            self.assertNotIn(key,stack)
            definition=self.definitions[key]
            for action in definition['actions']:
                if action['handler']!='Q-Link':continue
                match=re.fullmatch(r'Parameter (\d+)',action['handleName'])
                if not match or int(match[1]) not in proxy_indices:continue
                slot=proxy_indices[int(match[1])]
                self.assertEqual(inherited,f'Parameter {page["qlink_targets"][slot]}')
                checked.append((page['page_id'],slot))
            for node in definition['componentsData']:
                child=node['componentData'];data=child['data']
                if child['type'] in self.definitions:
                    remap={item['key']:item['value'] for item in node['handle remapping']['map']}
                    handle=remap.get('Data',inherited)
                    if handle=='Data':handle=inherited
                    visit(child['type'],page,handle,stack|{key})
                elif data.get('handleName','').startswith('Parameter '):
                    self.assertNotIn(int(data['handleName'].split()[-1]),proxy_indices)
        for page in self.layout:visit(page['navigation_component'],page)
        self.assertGreater(len(checked),100)

    def test_graph_shields_are_transparent_nonediting_and_above_curves(self):
        shield=self.definitions['NativeGraphReadOnlyShield']
        self.assertEqual(shield['componentsData'],[])
        self.assertEqual(shield['actions'],[])
        self.assertFalse(shield['ignoreMousePresses'])
        for state in ('focussed','unfocussed'):
            self.assertEqual(shield['backgroundData'][state]['colour'],'00000000')
        shields=[]
        for key in ('NavigationPage1','NavigationPage2','NavigationPage3','NavigationPage4',
                    'NavigationPage10','FilterResponse0','FilterResponse1'):
            nodes=self.definitions[key]['componentsData']
            for index,node in enumerate(nodes):
                if node['componentData']['type']!='NativeGraphReadOnlyShield':continue
                shields.append(node)
                self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
                self.assertTrue(node['handle remapping']['map'][0]['value'].startswith('Fixed/'))
                self.assertTrue(any(previous['componentData']['type'].startswith('NativeCurveCell')
                                    for previous in nodes[:index]))
        self.assertEqual(len(shields),13)


if __name__=='__main__':unittest.main()
