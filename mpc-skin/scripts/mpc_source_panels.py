"""Two OSC substates: enlarged sources 1/2, then source 3 and the TI mixer."""
from PIL import Image,ImageDraw
import mpc_extra_panels
import mpc_skin_theme as theme
import mpc_table_surface


def source_keys(osc):
    keys=[f'oscillator{osc+1}',f'oscillator{osc+1}Semitones',
          f'wavetable{osc}.id',f'wavetable{osc}.position',f'wavetable{osc}.interpolate',
          f'classic{osc}.id',f'classic{osc}.shape',f'source{osc}.type',f'source{osc}.waveform']+[f'source{osc}.grain.{key}' for key in ('index','shift','spread')]
    if osc in (0,1):keys.append('pulseWidth' if osc==0 else 'pulseWidth2')
    if osc in (1,2):keys.append('detuneCents' if osc==1 else 'oscillator3DetuneCents')
    return keys


def assets(out,font):
    theme.switch_art((88,74),False).save(out/'source-menu-background.png')
    Image.new('RGBA',(584,272)).save(out/'source-scan-touch.png')
    for on in (False,True):
        im=theme.switch_art((64,48),on);ImageDraw.Draw(im).text((32,24),'SMOOTH',font=font(11,True),fill='#f4f3ef',anchor='mm');im.save(out/f'source-smooth-{"on" if on else "off"}.png')
    mpc_table_surface.assets(out,out.parent/'Content/ti-wavetables.vwt',font)


def build(c):
    if c.page['kind']!='sources':return False
    ui=c.ui;b=c.byid;d=c.draw
    def add(index,x,y,w,h,style,mode=None,osc=None,caption=None,family=None):
        node=c.control(index,x,y,w,h,style,caption)
        if mode is not None:mpc_extra_panels.when(node,f'IndexedEnabling/{mode}/6/Parameter {b[f"oscillator{osc+1}"]}',ui)
        if family is not None:mpc_extra_panels.when(node,f'IndexedEnabling/{family}/4/Parameter {b[f"source{osc}.type"]}',ui)
        c.children.append(node)
        c.slots.append(dict(index=index,x=x,y=y,w=w,h=h,style=style,source=osc,mode=mode,family=family,caption=caption))
    for col,osc in enumerate(c.page['source_ids']):
        x=24+632*col;mode=b[f'oscillator{osc+1}'];coarse=b[f'oscillator{osc+1}Semitones'];family=b[f'source{osc}.type']
        d.rounded_rectangle((x,88,x+600,568),radius=7,fill='#212225')
        d.rounded_rectangle((x+4,92,x+596,140),radius=4,fill='#18191d')
        d.rounded_rectangle((x+8,148,x+592,420),radius=4,fill='#111317')
        d.line((x+12,270,x+588,270),fill='#2f3337')
        d.text((x+20,400),'C4 REFERENCE',font=c.font(11),fill='#92999f')
        selector=f'SourceMode{osc}'
        c.define(selector,[c.label('osc',f'OSC {osc+1} TYPE','10 0 118 48',17,'fff4f3ef'),c.label('value',None,'144 0 260 48',21,'fff4f3ef','Value'),c.label('arrow','v','420 0 22 48',17,'fff4f3ef')],[ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')])
        c.children.append(ui.entry(f'Source {osc+1} mode',selector,ui.obj(('version',1),('handleName','Data')),f'{x+4} 92 450 48','Yes','Show','Always',remap=[('Data',f'Parameter {family}')]))
        c.slots.append(dict(index=family,targets=[mode],x=x+4,y=92,w=450,h=48,style='source.mode',source=osc))
        for point in range(96):c.children.extend(c.line_segment(f'Source {osc+1} scope {point}','wave-wide.png',x+12+point*6,190,6,160,'wave',osc,point))
        window=c.label('scope window',None,f'{x+490} 390 82 28',14,'ffb8bac0','Value',align='right',unit='ms')
        remap=next(v for k,v in window if k=='handle remapping');remap[:]=ui.obj(('version',1),('map',[ui.obj(('key','Data'),('value',f'Parameter {b[f"visual.scope.{osc}.window"]}'))]))
        c.children.append(window)
        for selected,key in [(2,'pulseWidth2' if osc==1 else 'pulseWidth'),(5,f'classic{osc}.shape')]:
            c.children.append(ui.entry('Shape drag','Knob',ui.knob_filmstrip_data('source-scan-touch.png',1,'Horizontal'),f'{x+8} 148 584 272','No','Hide','Always',remap=[('Data',f'Parameter {b[key]}')],invalidating=[f'IndexedEnabling/{selected}/6/Parameter {mode}',f'IndexedEnabling/0/4/Parameter {family}']))
        table=[ui.entry('All wavetable frames','Image',ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image','table-perspective.png'),('numFrames',100),('handleName',f'Parameter {b[f"wavetable{osc}.id"]}')),'0 0 584 272','No','Show','Always')]
        for point in range(64):table.extend(c.line_segment(f'Source {osc+1} selected table {point}','table-selected-wide.png',36+point*8,210,8,44,'table',osc,point,5))
        table.append(ui.entry('Wavetable scan drag','Knob',ui.knob_filmstrip_data('source-scan-touch.png',1,'Horizontal'),'0 0 584 272','No','Show','Always',remap=[('Data','Data')]))
        key=f'SourceTableDisplay{osc}';c.define(key,table,[])
        for selected in (1,2,3):
            c.children.append(ui.entry('Source wavetable display',key,ui.obj(('version',1),('handleName','Data')),f'{x+8} 148 584 272','Children','Hide','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.position" if selected==1 else f"source{osc}.grain.index"]}')],invalidating=[f'IndexedEnabling/{selected}/4/Parameter {family}']))
        c.children.append(ui.entry('Wavetable interpolation','Button',ui.button_data('source-smooth-on.png','source-smooth-off.png',1,1),f'{x+380} 470 64 48','Yes','Hide','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.interpolate"]}')],invalidating=[f'IndexedEnabling/1/4/Parameter {family}']))
        c.slots.append(dict(index=b[f'wavetable{osc}.interpolate'],x=x+380,y=470,w=64,h=48,style='source.smooth',source=osc,family=1))
        add(coarse,x+16,444,88,100,'source',osc=osc,caption='COARSE')
        add(b[f'source{osc}.waveform'],x+132,444,88,100,'source',osc=osc,caption='WAVEFORM',family=0)
        for selected in range(6):
            detail=[]
            if selected==5:detail=[(f'classic{osc}.id','WAVE'),(f'classic{osc}.shape','SHAPE')]
            elif selected==2:detail=[('pulseWidth2' if osc==1 else 'pulseWidth','WIDTH')]
            for pos,(param,title) in enumerate(detail):add(b[param],x+248+116*pos,444,88,100,'source',mode=selected,osc=osc,caption=title,family=0)
        for selected in (1,2,3):
            detail=[(f'wavetable{osc}.id','TABLE'),(f'wavetable{osc}.position','SCAN')] if selected==1 else [(f'wavetable{osc}.id','TABLE'),(f'source{osc}.grain.index','INDEX'),(f'source{osc}.grain.shift','FORMANT SHIFT'),(f'source{osc}.grain.spread','SPREAD')]
            for pos,(param,title) in enumerate(detail):add(b[param],x+132+116*pos,444,88,100,'source',osc=osc,caption=title,family=selected)
        c.mapping[f'Q-Link {13+col}']=coarse;c.mapping[f'Q-Link {5+col}']=family
    if c.page['mixer']:
        d.rounded_rectangle((656,88,1256,568),radius=7,fill='#212225')
        d.text((680,106),'MIXER',font=c.font(20,True),fill='#f4f3ef')
        mixer=[('oscillatorMix','OSC 1/2 BALANCE'),('oscillatorSectionGain','OSC SECTION VOLUME'),('oscillator3Level','OSC 3 VOLUME'),('subLevel','SUB VOLUME'),('noiseLevel','NOISE VOLUME'),('ringModLevel','RING MOD VOLUME')]
        for pos,(key,title) in enumerate(mixer):add(b[key],680+288*(pos%2),154+132*(pos//2),192,104,'mixer',caption=title)
        for q,key in [(1,'oscillatorMix'),(2,'oscillatorSectionGain'),(3,'subLevel'),(4,'noiseLevel'),(12,'ringModLevel'),(16,'oscillator3Level')]:c.mapping[f'Q-Link {q}']=b[key]
    add(b['unison'],496,12,232,48,'unisonHeader',caption='UNISON');c.mapping['Q-Link 8']=b['unison']
    return True


def render(c):
    if c.page['kind']!='sources':return
    d=c.draw;im=c.image;b=c.byid;params=c.params
    for col,osc in enumerate(c.page['source_ids']):
        x=24+632*col;family=round(params[b[f'source{osc}.type']]['default'])
        d.text((x+14,107),f'OSC {osc+1} TYPE',font=c.font(17,True),fill='#f4f3ef');d.text((x+148,105),c.value(params[b[f'source{osc}.type']]),font=c.font(21),fill='#f4f3ef');d.text((x+424,107),'v',font=c.font(17),fill='#f4f3ef')
        if family>=1:
            c.paste(im,'table-perspective.png',x+8,148,c.norm(params[b[f'wavetable{osc}.id']]),272,100)
            for point in range(64):c.line_preview(im,'table-selected-wide.png',x+44+point*8,358,44,'table',osc,point,5)
            if family==1:c.paste(im,'source-smooth-on.png' if params[b[f'wavetable{osc}.interpolate']]['default'] else 'source-smooth-off.png',x+380,470)
        else:
            for point in range(96):c.line_preview(im,'wave-wide.png',x+12+point*6,190,160,'wave',osc,point)
            d.text((x+572,402),c.value(params[b[f'visual.scope.{osc}.window']]),font=c.font(14),fill='#b8bac0',anchor='ra')
