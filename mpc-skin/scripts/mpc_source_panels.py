"""Consistent source editors and a grouped mixer across the two OSC states."""
from PIL import Image, ImageDraw
import math
import mpc_extra_panels
import mpc_skin_theme as theme
import mpc_table_surface

PLOT_WIDTH, PLOT_HEIGHT = 584, 224
PLOT_TOP, DETAIL_TOP = 234, 472
SCOPE_TOP, SCOPE_HEIGHT = 264, 160
TABLE_WAVE_TOP, TABLE_WAVE_HEIGHT = 142, 48
TABLE_HINT_TOP = 198


def source_keys(osc):
    keys=[f'oscillator{osc+1}',f'oscillator{osc+1}Semitones',
          f'wavetable{osc}.id',f'wavetable{osc}.position',f'wavetable{osc}.interpolate',
          f'classic{osc}.id',f'classic{osc}.shape',f'source{osc}.classic.shape',f'source{osc}.classic.waveOrWidth',f'source{osc}.type',f'source{osc}.waveform']+[f'source{osc}.grain.{key}' for key in ('index','shift','spread')]
    # Sources 1 and 3 intentionally share width in the engine.
    keys.append('pulseWidth2' if osc==1 else 'pulseWidth')
    if osc<2:keys.append(f'classic{osc}.keyFollow')
    if osc in (1,2):keys.append('detuneCents' if osc==1 else 'oscillator3DetuneCents')
    return keys


def assets(out,font):
    for name,points in [
        ('spectral',[(i/2,4-4*math.sin(i*math.pi/12)) for i in range(25)]),
        ('sawtooth',[(0,8),(6,0),(6,8),(12,0),(12,8)]),
        ('pulse',[(0,8),(0,0),(6,0),(6,8),(12,8)])]:
        icon=Image.new('RGBA',(24,16));ImageDraw.Draw(icon).line([(round(x*23/12),round(y*15/8)) for x,y in points],fill='#dc7888',width=2)
        icon.save(out/('classic-shape-'+name+'.png'))
    for width in (144,176,280):
        theme.dropdown_art((width,52 if width==176 else 76)).save(out/f'source-menu-{width}.png')
    Image.new('RGBA',(PLOT_WIDTH,PLOT_HEIGHT)).save(out/'source-scan-touch.png')
    # Draw at the actual source-view size, with distinct overview, reference
    # waveform and hint bands. Do not shrink the complete legacy atlas.
    mpc_table_surface.assets(out,out.parent/'Content/ti-wavetables.vwt',font,
                             source_height=PLOT_HEIGHT)


def build(c):
    if c.page['kind']!='sources':return False
    ui=c.ui;b=c.byid;d=c.draw
    def conditions(osc,mode=None,family=None):
        handles=[]
        if mode is not None:handles.append(f'IndexedEnabling/{mode}/6/Parameter {b[f"oscillator{osc+1}"]}')
        if family is not None:handles.append(f'IndexedEnabling/{family}/4/Parameter {b[f"source{osc}.type"]}')
        return handles
    def add(index,x,y,w,h,style,mode=None,osc=None,caption=None,family=None,region=None):
        node=c.control(index,x,y,w,h,style,caption)
        for handle in conditions(osc,mode,family):mpc_extra_panels.when(node,handle,ui)
        if region is not None:mpc_extra_panels.when(node,f'IndexedEnabling/{region}/2/Parameter {b[f"source{osc}.classic.pulseRegion"]}',ui)
        c.children.append(node)
        c.slots.append(dict(index=index,x=x,y=y,w=w,h=h,style=style,source=osc,mode=mode,family=family,caption=caption,region=region))
    def hint(name,text,x,y,w=560,osc=None,mode=None,family=None,size=14):
        node=c.label(name,text,f'{x} {y} {w} 24',size,'ffaeb0b7')
        for handle in conditions(osc,mode,family):mpc_extra_panels.when(node,handle,ui)
        c.children.append(node)
    for col,osc in enumerate(c.page['source_ids']):
        x=24+632*col;mode=b[f'oscillator{osc+1}'];coarse=b[f'oscillator{osc+1}Semitones'];family=b[f'source{osc}.type']
        d.rounded_rectangle((x,88,x+600,592),radius=7,fill='#212225')
        d.rounded_rectangle((x+4,92,x+596,140),radius=4,fill='#18191d')
        selector=f'SourceMode{osc}'
        c.define(selector,[c.label('osc',f'OSC {osc+1}','12 0 116 48',21,'fff4f3ef'),c.label('value',None,'196 0 342 48',22,'fff4f3ef','Value'),c.label('arrow','v','556 0 24 48',19,'fff4f3ef')],[ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')])
        c.children.append(ui.entry(f'Source {osc+1} mode',selector,ui.obj(('version',1),('handleName','Data')),f'{x+4} 92 592 48','Yes','Show','Always',remap=[('Data',f'Parameter {family}')]))
        c.slots.append(dict(index=family,targets=[mode],x=x+4,y=92,w=592,h=48,style='source.mode',source=osc))
        add(coarse,x+12,150,176,76,'sourceTune',osc=osc,caption='SEMITONE')
        if osc:
            fine=b['detuneCents' if osc==1 else 'oscillator3DetuneCents']
            add(fine,x+208,150,176,76,'sourceTune',osc=osc,caption='DETUNE')
            c.mapping[f'Q-Link {10 if osc==1 else 9}']=fine
        else:
            d.text((x+232,164),'PITCH REFERENCE',font=c.font(14,True),fill='#aeb0b7')
            d.text((x+232,188),'OSC 2 / 3 detune',font=c.font(15),fill='#f4f3ef')
        add(b[f'source{osc}.waveform'],x+404,150,176,76,'sourceTune',osc=osc,caption='MODE',family=0)
        for selected,title in [(1,'TABLE + SCAN'),(2,'GRAIN SIMPLE'),(3,'GRAIN COMPLEX')]:
            hint('Source editing context',title,x+420,174,160,osc,family=selected)
        d.rounded_rectangle((x+8,PLOT_TOP,x+592,PLOT_TOP+PLOT_HEIGHT),radius=4,fill='#111317')
        for yy in (SCOPE_TOP,SCOPE_TOP+SCOPE_HEIGHT//2,SCOPE_TOP+SCOPE_HEIGHT):d.line((x+12,yy,x+588,yy),fill='#2f3337')
        d.text((x+20,PLOT_TOP+4),'C4 REFERENCE',font=c.font(12),fill='#92999f')
        for point in range(96):c.children.extend(c.line_segment(f'Source {osc+1} scope {point}','wave-source.png',x+12+point*6,SCOPE_TOP,6,SCOPE_HEIGHT,'wave',osc,point))
        window=c.label('scope window',None,f'{x+490} {PLOT_TOP+2} 82 24',14,'ffb8bac0','Value',align='right',unit='ms')
        remap=next(v for k,v in window if k=='handle remapping');remap[:]=ui.obj(('version',1),('map',[ui.obj(('key','Data'),('value',f'Parameter {b[f"visual.scope.{osc}.window"]}'))]))
        c.children.append(window)
        for selected,key,text in [(2,'pulseWidth2' if osc==1 else 'pulseWidth','DRAG HORIZONTALLY: PULSE WIDTH'),(5,f'source{osc}.classic.shape','DRAG HORIZONTALLY: SHAPE')]:
            hint('Shape drag hint',text,x+20,PLOT_TOP+TABLE_HINT_TOP,osc=osc,mode=selected,family=0)
            c.children.append(ui.entry('Shape drag','Knob',ui.knob_filmstrip_data('source-scan-touch.png',1,'Horizontal'),f'{x+8} {PLOT_TOP} {PLOT_WIDTH} {PLOT_HEIGHT}','No','Hide','Always',remap=[('Data',f'Parameter {b[key]}')],invalidating=conditions(osc,selected,0)))
        for selected in (0,1,3,4):hint('Wave display hint','WAVEFORM PREVIEW',x+20,PLOT_TOP+TABLE_HINT_TOP,osc=osc,mode=selected,family=0)
        table=[ui.entry('All wavetable frames','Image',ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image','table-source.png'),('numFrames',100),('handleName',f'Parameter {b[f"wavetable{osc}.id"]}')),f'0 0 {PLOT_WIDTH} {PLOT_HEIGHT}','No','Show','Always')]
        for point in range(64):table.extend(c.line_segment(f'Source {osc+1} selected table {point}','table-source-selected.png',36+point*8,TABLE_WAVE_TOP,8,TABLE_WAVE_HEIGHT,'table',osc,point,5))
        table.append(c.label('Table scan hint','REFERENCE WAVE / DRAG: SCAN / INDEX',f'12 {TABLE_HINT_TOP} 560 24',14,'ffaeb0b7'))
        table.append(ui.entry('Wavetable scan drag','Knob',ui.knob_filmstrip_data('source-scan-touch.png',1,'Horizontal'),f'0 0 {PLOT_WIDTH} {PLOT_HEIGHT}','No','Show','Always',remap=[('Data','Data')]))
        key=f'SourceTableDisplay{osc}';c.define(key,table,[])
        for selected in (1,2,3):
            c.children.append(ui.entry('Source wavetable display',key,ui.obj(('version',1),('handleName','Data')),f'{x+8} {PLOT_TOP} {PLOT_WIDTH} {PLOT_HEIGHT}','Children','Hide','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.position" if selected==1 else f"source{osc}.grain.index"]}')],invalidating=conditions(osc,family=selected)))
        width_title='WIDTH' if osc==1 else 'OSC 1/3 WIDTH'
        add(b['pulseWidth2' if osc==1 else 'pulseWidth'],x+12,DETAIL_TOP,144,100,'source',mode=2,osc=osc,caption=width_title,family=0)
        hint('Width sharing hint','Width is shared by OSC 1 and OSC 3.' if osc!=1 else 'Drag the display or turn WIDTH.',x+172,DETAIL_TOP+34,400,osc,mode=2,family=0)
        add(b[f'source{osc}.classic.waveOrWidth'],x+244,DETAIL_TOP,104,100,'classicDual',mode=5,osc=osc,caption='WAVE SELECT / PW',family=0)
        c.slots[-1]['targets']=[b[f'classic{osc}.id'],b['pulseWidth2' if osc==1 else 'pulseWidth']]
        add(b[f'source{osc}.classic.shape'],x+64,DETAIL_TOP-12,176,132,'classicShape',mode=5,osc=osc,caption='SHAPE',family=0)
        c.slots[-1]['targets']=[b[f'classic{osc}.shape']]
        if osc<2:add(b[f'classic{osc}.keyFollow'],x+352,DETAIL_TOP,176,100,'source',mode=5,osc=osc,caption='KEY FOLLOW',family=0)
        for name,xx,yy in [('Spectral',x+94,DETAIL_TOP+88),('Sawtooth',x+140,DETAIL_TOP-4),('Pulse',x+186,DETAIL_TOP+88)]:
            filename='classic-shape-'+name.lower()+'.png'
            node=ui.entry('Classic '+name+' icon','Image',ui.obj(('version',2),('imageType','Regular'),('image',filename)),f'{xx} {yy} 24 16','No','Show','Always')
            for handle in conditions(osc,5,0):mpc_extra_panels.when(node,handle,ui)
            c.children.append(node)
        for selected in (0,1,3,4):
            hint('Basic waveform context','TUNE ABOVE  /  CHOOSE A WAVEFORM',x+20,DETAIL_TOP+12,osc=osc,mode=selected,family=0,size=16)
            hint('Basic waveform shape tip','Pulse and Classic reveal additional shaping controls.',x+20,DETAIL_TOP+44,osc=osc,mode=selected,family=0)
        add(b[f'wavetable{osc}.id'],x+12,DETAIL_TOP,280,100,'sourceWide',osc=osc,caption='WAVETABLE',family=1)
        add(b[f'wavetable{osc}.position'],x+300,DETAIL_TOP,144,100,'source',osc=osc,caption='SCAN',family=1)
        add(b[f'wavetable{osc}.interpolate'],x+444,DETAIL_TOP,144,100,'source',osc=osc,caption='SMOOTH',family=1)
        for selected in (2,3):
            detail=[(f'wavetable{osc}.id','TABLE'),(f'source{osc}.grain.index','INDEX'),(f'source{osc}.grain.shift','FORMANT'),(f'source{osc}.grain.spread','SPREAD')]
            for pos,(param,title) in enumerate(detail):add(b[param],x+12+144*pos,DETAIL_TOP,144,100,'source',osc=osc,caption=title,family=selected)
        c.mapping[f'Q-Link {13+col}']=coarse;c.mapping[f'Q-Link {5+col}']=family
        c.mapping[f'Q-Link {1+col}']=b[f'source{osc}.waveform']
    if c.page['mixer']:
        d.rounded_rectangle((656,88,1256,584),radius=7,fill='#212225')
        d.text((680,106),'OSCILLATOR MIXER',font=c.font(20,True),fill='#f4f3ef')
        for pos,(key,title) in enumerate([('oscillatorMix','OSC 1 / 2 BALANCE'),('oscillatorSectionGain','SECTION VOLUME')]):
            xx=668+292*pos
            d.rounded_rectangle((xx,150,xx+280,280),radius=5,fill='#18191d')
            add(b[key],xx,154,280,124,'mixerMain',caption=title)
        d.text((694,286),'OSC 1     <     CENTER     >     OSC 2',font=c.font(13),fill='#aeb0b7')
        d.text((982,286),'64 = UNITY GAIN',font=c.font(13),fill='#aeb0b7')
        d.line((680,316,1232,316),fill='#55575a')
        d.text((680,322),'SOURCE LEVELS',font=c.font(14,True),fill='#aeb0b7')
        d.text((1084,322),'LEVELS  0 - 127',font=c.font(14),fill='#aeb0b7')
        for pos,(key,title) in enumerate([('oscillator3Level','OSC 3'),('subLevel','SUB'),('noiseLevel','NOISE'),('ringModLevel','RING MOD')]):
            xx=668+144*pos
            d.rounded_rectangle((xx,348,xx+132,488),radius=5,fill='#18191d')
            add(b[key],xx,352,132,132,'mixer',caption=title)
        d.rounded_rectangle((680,506,960,554),radius=5,fill='#18191d')
        add(b['subWaveform'],680,506,280,48,'mixerSelect',caption='SUB WAVE')
        d.text((982,520),'Tap to focus / Drag to adjust',font=c.font(14),fill='#aeb0b7')
        c.mapping['Q-Link 4']=b['subWaveform']
        for q,key in [(14,'oscillatorMix'),(10,'oscillatorSectionGain'),(15,'oscillator3Level'),(11,'subLevel'),(7,'noiseLevel'),(3,'ringModLevel')]:c.mapping[f'Q-Link {q}']=b[key]
    add(b['unison'],496,12,232,48,'unisonHeader',caption='UNISON');c.mapping['Q-Link 8']=b['unison']
    return True


def render(c):
    if c.page['kind']!='sources':return
    d=c.draw;im=c.image;b=c.byid;params=c.params
    for col,osc in enumerate(c.page['source_ids']):
        x=24+632*col;family=round(params[b[f'source{osc}.type']]['default']);mode=round(params[b[f'oscillator{osc+1}']]['default'])
        d.text((x+16,106),f'OSC {osc+1}',font=c.font(21,True),fill='#f4f3ef');d.text((x+200,105),c.value(params[b[f'source{osc}.type']]),font=c.font(22),fill='#f4f3ef');d.text((x+560,106),'v',font=c.font(19),fill='#f4f3ef')
        if family>=1:
            d.text((x+420,180),['','TABLE + SCAN','GRAIN SIMPLE','GRAIN COMPLEX'][family],font=c.font(14),fill='#aeb0b7')
            c.paste(im,'table-source.png',x+8,PLOT_TOP,c.norm(params[b[f'wavetable{osc}.id']]),PLOT_HEIGHT,100)
            for point in range(64):c.line_preview(im,'table-source-selected.png',x+44+point*8,PLOT_TOP+TABLE_WAVE_TOP,TABLE_WAVE_HEIGHT,'table',osc,point,5)
            d.text((x+20,PLOT_TOP+TABLE_HINT_TOP+8),'REFERENCE WAVE / DRAG: SCAN / INDEX',font=c.font(14),fill='#aeb0b7')
        else:
            for point in range(96):c.line_preview(im,'wave-source.png',x+12+point*6,SCOPE_TOP,SCOPE_HEIGHT,'wave',osc,point)
            d.text((x+572,PLOT_TOP+14),c.value(params[b[f'visual.scope.{osc}.window']]),font=c.font(14),fill='#b8bac0',anchor='ra')
            text='DRAG HORIZONTALLY: PULSE WIDTH' if mode==2 else 'DRAG HORIZONTALLY: SHAPE' if mode==5 else 'WAVEFORM PREVIEW'
            d.text((x+20,PLOT_TOP+TABLE_HINT_TOP+8),text,font=c.font(14),fill='#aeb0b7')
            if mode==2:d.text((x+172,DETAIL_TOP+42),'Width is shared by OSC 1 and OSC 3.' if osc!=1 else 'Drag the display or turn WIDTH.',font=c.font(14),fill='#aeb0b7')
            elif mode!=5:
                d.text((x+20,DETAIL_TOP+20),'TUNE ABOVE  /  CHOOSE A WAVEFORM',font=c.font(16),fill='#aeb0b7')
                d.text((x+20,DETAIL_TOP+52),'Pulse and Classic reveal additional shaping controls.',font=c.font(14),fill='#aeb0b7')

            if mode==5:
                for name,xx,yy in [('spectral',x+94,DETAIL_TOP+88),('sawtooth',x+140,DETAIL_TOP-4),('pulse',x+186,DETAIL_TOP+88)]:
                    c.paste(im,'classic-shape-'+name+'.png',xx,yy)
