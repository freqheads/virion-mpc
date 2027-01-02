"""Check small panel bitmaps with crisp, anchored native captions."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image,ImageDraw,ImageFont

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
import mpc_skin_theme as theme
import mpc_static_panels as panels


def font(size,bold=False):
    candidates=[Path('/System/Library/Fonts/Supplemental')/('Arial Bold.ttf' if bold else 'Arial.ttf'),
                Path('/usr/share/fonts/truetype/dejavu')/('DejaVuSans-Bold.ttf' if bold else 'DejaVuSans.ttf')]
    for candidate in candidates:
        if candidate.exists():return ImageFont.truetype(str(candidate),size)
    return ImageFont.load_default(size=size)


class StaticPanelTests(unittest.TestCase):
    def test_default_panel_draw_retains_pil_text_behavior(self):
        actual=Image.new('RGB',(320,128),'#151515');expected=actual.copy()
        theme.PanelDraw(actual).text((160,64),'Virion',fill='#f4f3ef',font=font(24,True),
                                     anchor='mm',stroke_width=1,stroke_fill='#000000')
        ImageDraw.Draw(expected).text((160,64),'Virion',fill='#f4f3ef',font=font(24,True),
                                      anchor='mm',stroke_width=1,stroke_fill='#000000')
        self.assertEqual(actual.tobytes(),expected.tobytes())

    def test_capture_leaves_bitmap_untouched_and_replays_all_anchors_exactly(self):
        actual=Image.new('RGB',panels.PANEL_SIZE,'#151515');expected=actual.copy()
        untouched=actual.tobytes();records=[];capture=theme.PanelDraw(actual,native_text=records)
        original=ImageDraw.Draw(expected)
        anchors=[None,'la','ma','ra','lt','mt','rt','lm','mm','rm','ls','ms','rs','lb','mb','rb','ld','md','rd']
        for index,anchor in enumerate(anchors):
            xy=(100+220*(index%5),90+140*(index//5));bold=bool(index%2)
            arguments=dict(fill=(244,243,239),font=font(22,bold),anchor=anchor)
            capture.text(xy,'Fg12',**arguments);original.text(xy,'Fg12',**arguments)
        self.assertEqual(actual.tobytes(),untouched)
        self.assertEqual(len(records),len(anchors))
        self.assertEqual([record['anchor'] for record in records],anchors)
        self.assertEqual([record['bold'] for record in records],[bool(i%2) for i in range(len(anchors))])
        self.assertTrue(all(record['font_size']==22 and record['colour']=='fff4f3ef' for record in records))
        restored=json.loads(json.dumps(records))
        panels.render_text(actual,restored,font)
        self.assertEqual(actual.tobytes(),expected.tobytes())

    def test_native_label_geometry_keeps_original_ink_alignment(self):
        records=[];image=Image.new('RGB',panels.PANEL_SIZE)
        capture=theme.PanelDraw(image,native_text=records)
        for anchor in (None,'la','ma','ra','lm','mm','rm','ls','ms','rs'):
            capture.text((400,200),'Anchor',fill='#abc123',font=font(24),anchor=anchor)
        for record in records:
            with self.subTest(anchor=record['anchor']):
                (x,y,width,height),justification=panels.label_geometry(record)
                left,top,right,bottom=record['ink_bbox'];horizontal=(record['anchor'] or 'la')[0]
                if horizontal=='r':self.assertEqual(x+width,right);self.assertTrue(justification.startswith('right '))
                elif horizontal=='m':self.assertEqual(x+width/2,(left+right)/2);self.assertTrue(justification.startswith('horizontallyCentred '))
                else:self.assertEqual(x,left);self.assertTrue(justification.startswith('left '))
                self.assertEqual(y+height/2,(top+bottom)/2)
                self.assertGreaterEqual(width,right-left)
                self.assertGreaterEqual(height,record['font_size'])
                self.assertEqual(record['colour'],'ffabc123')

    def test_saved_native_bitmap_has_no_captions_and_preview_keeps_full_resolution(self):
        image=theme.surface();records=[]
        theme.PanelDraw(image,native_text=records).text((32,24),'CRISP TEXT',font=font(28,True),fill='#ffffff')
        original=image.tobytes();expected=image.copy();panels.render_text(expected,records,font)
        with tempfile.TemporaryDirectory() as directory:
            metadata=panels.save_panel(image,records,directory,'page-example.png',font)
            self.assertEqual(image.tobytes(),original)
            self.assertEqual(metadata['native_background'],'page-example-static.png')
            self.assertEqual(metadata['static_text'],records)
            with Image.open(Path(directory)/metadata['native_background']) as native:
                self.assertEqual(native.size,(640,314))
                self.assertEqual(native.tobytes(),image.resize((640,314),Image.Resampling.LANCZOS).tobytes())
            with Image.open(Path(directory)/metadata['background']) as preview:
                self.assertEqual(preview.size,(1280,628))
                self.assertEqual(preview.tobytes(),expected.tobytes())
        self.assertEqual(json.loads(json.dumps(metadata)),metadata)

    def test_unsupported_capture_styles_do_not_silently_bake_text(self):
        records=[];image=Image.new('RGB',panels.PANEL_SIZE)
        draw=theme.PanelDraw(image,native_text=records)
        with self.assertRaisesRegex(ValueError,'Unsupported native panel text'):
            draw.text((0,0),'Text',font=font(20),fill='#ffffff',stroke_width=1)
        self.assertEqual(records,[])

    def test_shape_capture_keeps_gallery_drawing_and_serializable_native_geometry(self):
        image=theme.surface();expected=image.copy();shapes=[]
        captured=theme.PanelDraw(image,native_shapes=shapes);original=theme.PanelDraw(expected)
        for draw in (captured,original):
            draw.rounded_rectangle((24,88,628,616),radius=8,fill='#212225',outline='#393b40')
            draw.rectangle((40,142,616,336),fill='#111317')
            draw.line((40,223,616,223),fill='#62666e',width=2)
            draw.line([(100,142),(100,336)],fill='#393b40')
        self.assertEqual(image.tobytes(),expected.tobytes())
        self.assertEqual([shape['kind'] for shape in shapes],['rectangle','rectangle','line','line'])
        self.assertEqual(shapes[0]['fill'],'ff212225')
        self.assertEqual(shapes[0]['radius'],8)
        self.assertEqual(json.loads(json.dumps(shapes)),shapes)

    def test_native_shape_panels_save_only_the_full_gallery_preview(self):
        image=theme.surface();shapes=[];text=[]
        draw=theme.PanelDraw(image,native_text=text,native_shapes=shapes)
        draw.rectangle((24,88,1256,616),fill='#212225')
        draw.text((26,18),'VIRION',fill='#ffffff',font=font(33,True))
        with tempfile.TemporaryDirectory() as directory:
            metadata=panels.save_panel(image,text,directory,'page-native.png',font,native_shapes=shapes)
            self.assertEqual(metadata['native_background'],'')
            self.assertEqual(metadata['static_shapes'],shapes)
            self.assertEqual([path.name for path in Path(directory).iterdir()],['page-native.png'])
            expected=panels.render_native_panel(shapes);panels.render_text(expected,text,font)
            with Image.open(Path(directory)/metadata['background']) as preview:
                self.assertEqual(preview.size,(1280,628))
                self.assertEqual(preview.tobytes(),expected.tobytes())
                self.assertEqual(preview.getpixel((30,100)),(33,34,37))

    def test_native_panel_preview_uses_exact_fill_and_separator_colors(self):
        records=[dict(kind='rectangle',xy=[24,88,628,616],fill='ff212225',outline='ff393b40',width=1,radius=8),
                 dict(kind='line',points=[[38,223],[614,223]],colour='ff62666e',width=1)]
        image=panels.render_native_panel(records)
        for point,colour in [((0,600),(20,21,23)),((0,0),(34,36,40)),((16,72),(96,97,100)),
                             ((100,100),(33,34,37)),((24,88),(57,59,64)),((100,223),(98,102,110))]:
            self.assertEqual(image.getpixel(point),colour)

    def test_editor_panels_share_the_oscillator_outline(self):
        layout=json.loads((PROJECT/'skin-layout.json').read_text())
        frame='ff'+theme.PANEL_OUTLINE.lstrip('#')
        panel_fills={'ff212225','ff1f2329','ff292e36'}
        for page in (page for page in layout if not page.get('native_hidden')):
            with self.subTest(page=page['title']):
                surfaces=[shape for shape in page['static_shapes'] if shape['kind']=='rectangle'
                          and (shape['fill'] in panel_fills or shape['outline']==frame)]
                self.assertTrue(surfaces)
                allowed={frame,'ff626a77'} if page['section']=='OSC' else {frame}
                self.assertTrue(all(shape['outline'] in allowed and shape['width']==1
                                    for shape in surfaces))

        main=next(page for page in layout if page.get('main_overview'))
        artwork=panels.render_native_panel(main['static_shapes'])
        for shape in main['static_shapes']:
            if shape['kind']=='rectangle' and shape['outline']==frame:
                left,top,right,bottom=shape['xy']
                for y in (top,bottom):
                    self.assertEqual(artwork.getpixel(((left+right)//2,y)),(81,89,102))

    def test_generated_native_pages_use_shapes_and_full_size_labels(self):
        layout=json.loads((PROJECT/'skin-layout.json').read_text())
        self.assertTrue(layout)
        self.assertTrue(all(page.get('native_background')=='' and 'static_text' in page and 'static_shapes' in page for page in layout))
        tui=json.loads((PROJECT/'skins/TUI.json').read_text())['pageData']
        definitions={entry['key']:entry['value'] for entry in tui['componentDefinitions']['localComponentDefinitions']}
        def entries(value):
            if isinstance(value,dict):
                if 'componentData' in value:yield value
                for child in value.values():yield from entries(child)
            elif isinstance(value,list):
                for child in value:yield from entries(child)
        nodes=list(entries(tui));native_backgrounds=[node for node in nodes if node['componentData']['name']=='Native panel background']
        self.assertTrue(native_backgrounds)
        for node in native_backgrounds:
            self.assertEqual(node['bounds']['bounds'],'0 0 1280 628')
            self.assertEqual(node['bounds']['showWhenDataModelInvalid'],'Show')
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
            self.assertTrue(node['componentData']['type'].startswith('VirionPanelFill'))
            self.assertEqual(node['handle remapping']['map'],[{'key':'Data','value':'Parameter 0'}])
            definition=definitions[node['componentData']['type']]
            self.assertEqual(definition['actions'],[])
            self.assertTrue(definition['ignoreMousePresses'])
            for state in ('focussed','unfocussed'):self.assertEqual(definition['backgroundData'][state]['image'],'')
        separators=[node for node in nodes if node['componentData']['type']=='Separator']
        self.assertTrue(separators)
        for node in separators:
            data=node['componentData']['data']
            self.assertEqual(list(data),['version','colour','separatorType'])
            self.assertEqual(type(data['separatorType']),int)
            self.assertIn(data['separatorType'],(0,1))
        labels=[node for node in nodes if node['componentData']['name'].startswith('Static panel text ')]
        self.assertTrue(labels)
        for node in labels:
            self.assertEqual(node['componentData']['type'],'Label')
            self.assertEqual(node['bounds']['showWhenDataModelInvalid'],'Show')
            self.assertEqual(node['bounds']['acceptsHWFocus'],'No')
            self.assertEqual(node['componentData']['data']['handleName'],panels.STATIC_TEXT_HANDLE)
        for tab in tui['tabs']:
            for state in ('focussed','unfocussed'):
                self.assertEqual(tab['componentDefinition']['backgroundData'][state]['image'],'')


if __name__=='__main__':unittest.main()
