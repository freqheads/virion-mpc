"""Fixed oscillator controls with native, noninteractive inactive views."""
from PIL import Image, ImageEnhance
import mpc_extra_panels
import mpc_skin_theme as theme

LEFT, TOP, COLUMN_STEP, ROW_STEP, WIDTH, HEIGHT = 648, 142, 144, 110, 136, 110
ALL = tuple(range(8))
TABLE = tuple(range(2,8))
DIM = '#73767c'


def cells(osc):
    def variant(key,caption,active,style='sourceRow',show=ALL):
        return dict(key=key,caption=caption,active=tuple(active),style=style,show=tuple(show))
    result=[
        dict(row=0,col=0,variants=[variant(f'source{osc}.classic.shape','SHAPE',(0,),'classicShape')]),
        dict(row=0,col=1,variants=[variant(f'source{osc}.classic.waveOrWidth','WAVE TYPE',(0,),'classicDual')]),
        dict(row=0,col=2,variants=[variant(f'hyper{osc}.density','DENSITY',(1,))]),
        dict(row=0,col=3,variants=[variant(f'hyper{osc}.spread','SPREAD',(1,),show=(0,1,2,3)),variant(f'grain{osc}.spread','SPREAD',(5,7),show=(4,5,6,7))]),
        dict(row=1,col=0,variants=[variant(f'wavetable{osc}.position','POSITION',TABLE)]),
        dict(row=1,col=1,variants=[variant(f'wavetable{osc}.sharpness','INTERPOLATION',TABLE)]),
        dict(row=1,col=2,variants=[variant(f'grain{osc}.shift','FORMANT',(4,5,6,7))]),
        dict(row=1,col=3,variants=[variant(f'wavePWM{osc}.width','PULSE WIDTH',(3,))]),
        dict(row=2,col=0,variants=[variant(f'wavePWM{osc}.detune','TABLE DETUNE',(3,),show=(0,1,2,3)),variant(f'grain{osc}.detune','TABLE DETUNE',(5,7),show=(4,5,6,7))]),
        dict(row=2,col=1,variants=[variant(f'hyper{osc}.sync','SYNC',(1,))]),
        dict(row=3,col=0,variants=[variant(f'oscillator{osc+1}Semitones','SEMITONE',ALL)]),
    ]
    if osc<2:result.append(dict(row=2,col=2,variants=[variant(f'classic{osc}.keyFollow','KEY FOLLOW',(0,))]))
    if osc:result.append(dict(row=3,col=1,variants=[variant('detuneCents' if osc==1 else 'oscillator3DetuneCents','DETUNE',ALL)]))
    if osc==1:
        result.extend([
            dict(row=2,col=3,variants=[variant('ti2WaveFmAmount','FM AMOUNT',TABLE)]),
            dict(row=3,col=3,variants=[variant('source1.wavetable.fmMode','FM MODE',TABLE,'sourceFMMode')]),
        ])
    return sorted(result,key=lambda cell:(cell['row'],cell['col']))


def layout(osc,algorithm):
    return [(item['key'],item['caption'],item['style'],LEFT+COLUMN_STEP*cell['col'],TOP+ROW_STEP*cell['row'])
            for cell in cells(osc) for item in cell['variants'] if algorithm in item['active']]


def assets(out):
    for bipolar in (False,True):
        strip=Image.new('RGBA',(64,64*127))
        for frame in range(127):
            tile=ImageEnhance.Color(theme.knob(64,bipolar,frame)).enhance(0)
            tile=ImageEnhance.Brightness(tile).enhance(.38)
            strip.paste(tile,(0,frame*64))
        strip.save(out/f'knob-64-{"bi" if bipolar else "uni"}-disabled.png')
    ImageEnhance.Brightness(theme.dropdown_art((WIDTH,48))).enhance(.45).save(out/'source-fm-disabled.png')
    ImageEnhance.Brightness(theme.dropdown_art((592,36))).enhance(.45).save(out/'source-table-disabled.png')
    for name in ('spectral','sawtooth','pulse'):
        icon=Image.open(out/f'classic-shape-{name}.png').convert('RGBA')
        icon=ImageEnhance.Color(icon).enhance(0)
        ImageEnhance.Brightness(icon).enhance(.45).save(out/f'classic-shape-{name}-disabled.png')


def _family(ui,b,osc,algorithm,node):
    mpc_extra_panels.when(node,f'IndexedEnabling/{algorithm}/8/Parameter {b[f"source{osc}.algorithm"]}',ui)


def build_table_header(c,osc):
    ui=c.ui;key=f'InactiveSource{osc}TableSelector'
    kids=[
        ui.entry('inactive wavetable face','Image',ui.obj(('version',2),('imageType','Regular'),('image','source-table-disabled.png')),'0 0 592 36','No','Show','Always'),
        c.label('inactive wavetable caption','WAVETABLE','12 0 140 36',14,'ff73767c'),
        c.label('inactive wavetable value',None,'160 0 380 36',20,'ff73767c','Value'),
        c.label('inactive wavetable arrow','v','556 0 24 36',19,'ff73767c'),
    ]
    c.definitions.append(ui.obj(('key',key),('value',ui.component_definition([],kids,'00000000',ignore_mouse=True))))
    for algorithm in (0,1):
        node=ui.entry(f'Inactive source {osc+1} wavetable',key,ui.obj(('version',1),('handleName','Data')),'648 92 592 36','No','Hide','Always',remap=[('Data',f'Parameter {c.byid[f"wavetable{osc}.id"]}')])
        _family(ui,c.byid,osc,algorithm,node);c.children.append(node)


def render_table_header(c,osc):
    c.paste(c.image,'source-table-disabled.png',648,92)
    c.draw.text((660,110),'WAVETABLE',font=c.font(14),fill=DIM,anchor='lm')
    c.draw.text((808,110),c.value(c.params[c.byid[f'wavetable{osc}.id']]),font=c.font(20),fill=DIM,anchor='lm')
    c.draw.text((1204,110),'v',font=c.font(19),fill=DIM,anchor='lm')


def build_disabled(c,osc):
    ui=c.ui;b=c.byid
    for cell in cells(osc):
        x=LEFT+COLUMN_STEP*cell['col'];y=TOP+ROW_STEP*cell['row']
        for variant_index,item in enumerate(cell['variants']):
            inactive=tuple(algorithm for algorithm in item['show'] if algorithm not in item['active'])
            if not inactive:continue
            index=b[item['key']];parameter=c.params[index];style=item['style']
            key=f'InactiveSource{osc}Cell{cell["row"]}{cell["col"]}Variant{variant_index}'
            kids=[]
            if style=='classicDual':
                for selected,text in ((0,'WAVE TYPE'),(1,'PULSE WIDTH')):
                    caption=c.label('inactive name',text,f'0 0 {WIDTH} 22',14,'ff73767c',align='horizontallyCentred verticallyCentred')
                    mpc_extra_panels.when(caption,f'IndexedEnabling/{selected}/2/Parameter {b[f"source{osc}.classic.pulseRegion"]}',ui)
                    kids.append(caption)
            elif style!='classicShape':
                kids.append(c.label('inactive name',item['caption'],f'0 0 {WIDTH} 22',14,'ff73767c',align='horizontallyCentred verticallyCentred'))
            if style=='sourceFMMode':
                kids.extend([
                    ui.entry('inactive selector face','Image',ui.obj(('version',2),('imageType','Regular'),('image','source-fm-disabled.png')),f'0 30 {WIDTH} 48','No','Show','Always'),
                    c.label('inactive selector value',None,f'12 30 {WIDTH-52} 48',16,'ff73767c','Value'),
                    c.label('inactive selector arrow','v',f'{WIDTH-28} 30 20 48',18,'ff73767c'),
                ])
            else:
                filename=f'knob-64-{"bi" if parameter["min"]<0 else "uni"}-disabled.png'
                kids.extend([
                    ui.entry('inactive dial','Image',ui.obj(('version',2),('imageType','FilmStrip'),('image',filename),('numFrames',127),('handleName','Data')),f'{(WIDTH-64)//2} 22 64 64','No','Show','Always'),
                    c.label('inactive value',None,f'0 82 {WIDTH} 18',18,'ff73767c','Value',align='horizontallyCentred verticallyCentred',unit=parameter['unit']),
                ])
            c.definitions.append(ui.obj(('key',key),('value',ui.component_definition([],kids,'00000000',ignore_mouse=True))))
            for algorithm in inactive:
                node=ui.entry('Inactive '+item['caption'],key,ui.obj(('version',1),('handleName','Data')),f'{x} {y} {WIDTH} {HEIGHT}','No','Hide','Always',remap=[('Data',f'Parameter {index}')])
                _family(ui,b,osc,algorithm,node)
                c.children.append(node)
    center=LEFT+WIDTH//2
    for algorithm in ALL:
        for name,x,y in [('spectral',center-56,TOP+84),('sawtooth',center-12,TOP+2),('pulse',center+32,TOP+84)]:
            filename=f'classic-shape-{name}'+('' if algorithm==0 else '-disabled')+'.png'
            node=ui.entry('Classic '+name+' endpoint','Image',ui.obj(('version',2),('imageType','Regular'),('image',filename)),f'{x} {y} 24 16','No','Show','Always')
            _family(ui,b,osc,algorithm,node);c.children.append(node)


def render_disabled(c,osc,algorithm):
    for cell in cells(osc):
        item=next(item for item in cell['variants'] if algorithm in item['show'])
        if algorithm in item['active']:continue
        x=LEFT+COLUMN_STEP*cell['col'];y=TOP+ROW_STEP*cell['row']
        parameter=c.params[c.byid[item['key']]];style=item['style'];caption=item['caption']
        if style=='classicDual':caption='PULSE WIDTH' if c.params[c.byid[f'source{osc}.classic.pulseRegion']]['default']>=.5 else 'WAVE TYPE'
        if style!='classicShape':c.draw.text((x+WIDTH/2,y+11),caption,font=c.font(14),fill=DIM,anchor='mm')
        if style=='sourceFMMode':
            c.paste(c.image,'source-fm-disabled.png',x,y+30)
            c.draw.text((x+12,y+54),c.value(parameter),font=c.font(16),fill=DIM,anchor='lm')
            c.draw.text((x+WIDTH-28,y+54),'v',font=c.font(18),fill=DIM,anchor='lm')
        else:
            c.paste(c.image,f'knob-64-{"bi" if parameter["min"]<0 else "uni"}-disabled.png',x+(WIDTH-64)//2,y+22,c.norm(parameter))
            c.draw.text((x+WIDTH/2,y+91),c.value(parameter),font=c.font(18),fill=DIM,anchor='mm')
    center=LEFT+WIDTH//2
    for name,x,y in [('spectral',center-56,TOP+84),('sawtooth',center-12,TOP+2),('pulse',center+32,TOP+84)]:
        c.paste(c.image,f'classic-shape-{name}'+('' if algorithm==0 else '-disabled')+'.png',x,y)
