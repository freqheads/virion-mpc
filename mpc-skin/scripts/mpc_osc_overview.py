"""Read-only source summaries above the oscillator section mixer."""
from PIL import ImageDraw, ImageEnhance
import mpc_extra_panels
import mpc_skin_theme as theme
import mpc_native_table_surface


def assets(out):
    for name in ("square","triangle"):
        for selected in (False,True,None):
            im=theme.dropdown_art((64,48));d=ImageDraw.Draw(im)
            colour="#ff304a" if selected else "#b8bac0"
            if selected:d.rounded_rectangle((1,1,62,46),radius=4,outline=colour,width=2)
            points=[(12,34),(12,14),(32,14),(32,34),(52,34)] if name=="square" else [(12,34),(22,14),(42,34),(52,14)]
            d.line(points,fill=colour,width=3)
            if selected is None:im=ImageEnhance.Brightness(im).enhance(.45)
            suffix="-disabled.png" if selected is None else "-on.png" if selected else "-off.png"
            im.save(out/("sub-"+name+suffix))


def build(c,*,native_tables=False):
    ui=c.ui;b=c.byid;d=c.draw
    if native_tables:c.page['native_overview_table_surface']=True
    def value_label(name,index,bounds,size=18,gate=None):
        node=c.label(name,None,bounds,size,'fff4f3ef','Value')
        remap=next(v for k,v in node if k=='handle remapping')
        remap[:]=ui.obj(('version',1),('map',[ui.obj(('key','Data'),('value',f'Parameter {index}'))]))
        if gate is not None:mpc_extra_panels.when(node,gate,ui)
        c.children.append(node)
    for osc in range(3):
        x=24+416*osc
        d.rounded_rectangle((x,88,x+400,476),radius=6,fill='#212225')
        d.text((x+12,102),f'OSC {osc+1}',font=c.font(20,True),fill='#f4f3ef')
        value_label(f'Overview source {osc+1} type',b[f'source{osc}.algorithm'],f'{x+108} 98 280 28')
        # All table families share the same caption, binding and geometry.
        mode=b[f'source{osc}.algorithm']
        table_gate=f'RangedEnabling/2/7/8/Parameter {mode}'
        caption=c.label(f'Overview source {osc+1} wavetable caption','WAVETABLE',f'{x+12} 128 110 20',12,'ffaeb0b7')
        mpc_extra_panels.when(caption,table_gate,ui)
        c.children.append(caption)
        value_label(f'Overview source {osc+1} wavetable',b[f'wavetable{osc}.id'],f'{x+128} 128 260 20',16,table_gate)
        d.rounded_rectangle((x+4,150,x+396,474),radius=4,fill='#111317')
        for yy in (154,312,470):d.line((x+8,yy,x+392,yy),fill='#2f3337')
        wave_nodes=[]
        for point in range(96):
            wave_nodes.extend(c.line_segment(f'Overview source {osc+1} scope {point}',
                'wave-overview.png',x+8+point*4,154,4,316,'wave',osc,point))
        wave_nodes.append(c.graph_shield(f'Overview source {osc+1} readonly waveform',f'{x+7} 154 385 316'))
        if native_tables:
            for node in wave_nodes:mpc_extra_panels.when(node,f'RangedEnabling/0/1/8/Parameter {mode}',ui)
        c.children.extend(wave_nodes)
        if native_tables:
            mpc_native_table_surface.build(c,osc,x+8,154,385,table_gate,mpc_native_table_surface.OVERVIEW)
    d.rounded_rectangle((24,488,1256,616),radius=6,fill='#212225')
    controls=[(0,'oscillatorMix','OSC 1/2 BAL'),(1,'oscillator12Level','OSC 1+2 VOL'),(2,'oscillator3Level','OSC 3'),(3,'subLevel','SUB'),(5,'noiseLevel','NOISE'),(6,'ringModLevel','RING MOD')]
    for col,key,title in controls:
        c.children.append(c.control(b[key],28+176*col,490,168,124,'sourceRow',title))
        c.slots.append(dict(index=b[key],x=28+176*col,y=490,w=168,h=124,style='sourceRow',caption=title,source=None,family=None))
        c.mapping[f'Q-Link {9+col}']=b[key]
    d.text((816,501),'SUB Shape',font=c.font(16),fill='#f4f3ef',anchor='mm')
    buttons=[]
    for option,name,xx in [(1,'square',16),(2,'triangle',88)]:
        buttons.append(ui.entry('Sub '+name,'Button',ui.button_data('sub-'+name+'-on.png','sub-'+name+'-off.png',option,3),f'{xx} 30 64 48','Yes','Show','Always'))
    c.define('SubWaveSwitch',buttons,[])
    for name,xx in [('square',748),('triangle',820)]:
        c.children.append(ui.entry('Disabled sub '+name,'Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image','sub-'+name+'-disabled.png')),f'{xx} 530 64 48','No','Show','Always'))
    # OSC2 HyperSaw alone disables the Classic sub-shape choices. Its allowed
    # families are two disjoint ranges; each needs only one native switch.
    for second_gate in (f'IndexedEnabling/0/8/Parameter {b["source1.algorithm"]}',
                        f'RangedEnabling/2/7/8/Parameter {b["source1.algorithm"]}'):
        gates=[f'IndexedEnabling/0/8/Parameter {b["source0.algorithm"]}',second_gate]
        c.children.append(ui.entry('Sub waveform','SubWaveSwitch',ui.obj(('version',1),('handleName','Data')),'732 500 168 110','Children','Hide','Always',remap=[('Data',f'Parameter {b["subWaveform"]}')],invalidating=gates))
    c.slots.append(dict(index=b['subWaveform'],x=732,y=500,w=168,h=110,style='subWaveSwitch',caption=None,source=None,family=None))


def render(c):
    d=c.draw;b=c.byid;params=c.params;im=c.image
    for osc in range(3):
        x=24+416*osc;family=round(params[b[f'source{osc}.algorithm']]['default'])
        d.text((x+108,112),c.value(params[b[f'source{osc}.algorithm']]),font=c.font(18),fill='#f4f3ef',anchor='lm')
        if family>=2:
            d.text((x+12,138),'WAVETABLE',font=c.font(12),fill='#aeb0b7',anchor='lm')
            d.text((x+128,138),c.value(params[b[f'wavetable{osc}.id']]),font=c.font(16),fill='#f4f3ef',anchor='lm')
        if family>=2 and c.page.get('native_overview_table_surface',False):
            mpc_native_table_surface.render(c,osc,x+8,154,385,mpc_native_table_surface.OVERVIEW)
        else:
            for point in range(96):c.line_preview(im,'wave-overview.png',x+8+point*4,154,316,'wave',osc,point)
    selected=round(params[b['subWaveform']]['default'])
    enabled=round(params[b['source0.algorithm']]['default'])==0 and round(params[b['source1.algorithm']]['default'])!=1
    for option,name,xx in [(1,'square',748),(2,'triangle',820)]:
        suffix='-disabled.png' if not enabled else '-on.png' if selected==option else '-off.png'
        c.paste(im,'sub-'+name+suffix,xx,530)
