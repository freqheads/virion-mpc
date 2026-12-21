"""Full-page source editors and a separate oscillator mixer."""
from PIL import Image, ImageDraw
import math
import mpc_extra_panels
import mpc_skin_theme as theme
import mpc_table_surface

PLOT_LEFT, PLOT_TOP = 40, 150
PLOT_WIDTH, PLOT_HEIGHT = 584, 400
DETAIL_TOP, TUNING_TOP = 190, 366
SCOPE_LEFT, SCOPE_TOP, SCOPE_HEIGHT = 44, 214, 244
TABLE_WAVE_LEFT, TABLE_WAVE_TOP, TABLE_WAVE_HEIGHT = 36, 318, 48
TABLE_HINT_TOP = 374
CONTROL_LEFT, CONTROL_STEP, CONTROL_WIDTH, CONTROL_HEIGHT = 648, 144, 136, 110
MIXER_LEFT, MIXER_STEP, MIXER_WIDTH = 40, 304, 288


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
                             source_height=PLOT_HEIGHT,source_width=PLOT_WIDTH)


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
    for osc in c.page['source_ids']:
        mode=b[f'oscillator{osc+1}'];coarse=b[f'oscillator{osc+1}Semitones'];family=b[f'source{osc}.type']
        d.rounded_rectangle((24,88,1256,592),radius=7,fill='#212225')
        d.rounded_rectangle((28,92,620,128),radius=4,fill='#18191d')
        selector=f'SourceMode{osc}'
        menu_actions=[ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')]
        c.define(selector,[c.label('osc',f'OSC {osc+1}','12 0 100 36',20,'fff4f3ef'),c.label('type','TYPE','132 0 64 36',14,'ffaeb0b7'),c.label('value',None,'220 0 320 36',20,'fff4f3ef','Value'),c.label('arrow','v','556 0 24 36',19,'fff4f3ef')],menu_actions)
        c.children.append(ui.entry(f'Source {osc+1} type',selector,ui.obj(('version',1),('handleName','Data')),'28 92 592 36','Yes','Show','Always',remap=[('Data',f'Parameter {family}')]))
        c.slots.append(dict(index=family,targets=[mode,b[f'source{osc}.waveform']],x=28,y=92,w=592,h=36,style='source.mode',source=osc))
        table_selector=f'SourceTableSelector{osc}'
        c.define(table_selector,[c.label('caption','WAVETABLE','12 0 140 36',14,'ffaeb0b7'),c.label('value',None,'160 0 380 36',20,'fff4f3ef','Value'),c.label('arrow','v','556 0 24 36',19,'fff4f3ef')],menu_actions)
        for selected in (1,2,3):
            node=ui.entry(f'Source {osc+1} wavetable',table_selector,ui.obj(('version',1),('handleName','Data')),'648 92 592 36','Yes','Show','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.id"]}')])
            for handle in conditions(osc,family=selected):mpc_extra_panels.when(node,handle,ui)
            c.children.append(node)
            c.slots.append(dict(index=b[f'wavetable{osc}.id'],x=648,y=92,w=592,h=36,style='source.tableSelector',source=osc,family=selected,caption='WAVETABLE'))
        d.rounded_rectangle((PLOT_LEFT,PLOT_TOP,PLOT_LEFT+PLOT_WIDTH,PLOT_TOP+PLOT_HEIGHT),radius=4,fill='#111317')
        for yy in (SCOPE_TOP,SCOPE_TOP+SCOPE_HEIGHT//2,SCOPE_TOP+SCOPE_HEIGHT):d.line((SCOPE_LEFT,yy,SCOPE_LEFT+576,yy),fill='#2f3337')
        d.text((PLOT_LEFT+16,PLOT_TOP+4),'C4 REFERENCE',font=c.font(12),fill='#92999f')
        for point in range(96):c.children.extend(c.line_segment(f'Source {osc+1} scope {point}','wave-source.png',SCOPE_LEFT+point*6,SCOPE_TOP,6,SCOPE_HEIGHT,'wave',osc,point))
        window=c.label('scope window',None,f'{PLOT_LEFT+PLOT_WIDTH-94} {PLOT_TOP+2} 82 24',14,'ffb8bac0','Value',align='right',unit='ms')
        remap=next(v for k,v in window if k=='handle remapping');remap[:]=ui.obj(('version',1),('map',[ui.obj(('key','Data'),('value',f'Parameter {b[f"visual.scope.{osc}.window"]}'))]))
        c.children.append(window)
        hint('Shape drag hint','DRAG HORIZONTALLY: SHAPE',PLOT_LEFT+12,PLOT_TOP+TABLE_HINT_TOP,560,osc,family=0)
        c.children.append(ui.entry('Shape drag','Knob',ui.knob_filmstrip_data('source-scan-touch.png',1,'Horizontal'),f'{PLOT_LEFT} {PLOT_TOP} {PLOT_WIDTH} {PLOT_HEIGHT}','No','Hide','Always',remap=[('Data',f'Parameter {b[f"source{osc}.classic.shape"]}')],invalidating=conditions(osc,family=0)))
        table=[ui.entry('All wavetable frames','Image',ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image','table-source.png'),('numFrames',100),('handleName',f'Parameter {b[f"wavetable{osc}.id"]}')),f'0 0 {PLOT_WIDTH} {PLOT_HEIGHT}','No','Show','Always')]
        for point in range(64):table.extend(c.line_segment(f'Source {osc+1} selected table {point}','table-source-selected.png',TABLE_WAVE_LEFT+point*8,TABLE_WAVE_TOP,8,TABLE_WAVE_HEIGHT,'table',osc,point,5))
        table.append(c.label('Table scan hint','REFERENCE WAVE / DRAG: SCAN / INDEX',f'12 {TABLE_HINT_TOP} 560 24',14,'ffaeb0b7'))
        table.append(ui.entry('Wavetable scan drag','Knob',ui.knob_filmstrip_data('source-scan-touch.png',1,'Horizontal'),f'0 0 {PLOT_WIDTH} {PLOT_HEIGHT}','No','Show','Always',remap=[('Data','Data')]))
        key=f'SourceTableDisplay{osc}';c.define(key,table,[])
        for selected in (1,2,3):
            c.children.append(ui.entry('Source wavetable display',key,ui.obj(('version',1),('handleName','Data')),f'{PLOT_LEFT} {PLOT_TOP} {PLOT_WIDTH} {PLOT_HEIGHT}','Children','Hide','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.position" if selected==1 else f"source{osc}.grain.index"]}')],invalidating=conditions(osc,family=selected)))
        add(b[f'source{osc}.classic.shape'],CONTROL_LEFT,DETAIL_TOP,CONTROL_WIDTH,CONTROL_HEIGHT,'classicShape',osc=osc,caption='SHAPE',family=0)
        c.slots[-1]['targets']=[b[f'classic{osc}.shape']]
        add(b[f'source{osc}.classic.waveOrWidth'],CONTROL_LEFT+CONTROL_STEP,DETAIL_TOP,CONTROL_WIDTH,CONTROL_HEIGHT,'classicDual',osc=osc,caption='WAVE TYPE',family=0)
        c.slots[-1]['targets']=[b[f'classic{osc}.id'],b['pulseWidth2' if osc==1 else 'pulseWidth']]
        if osc<2:add(b[f'classic{osc}.keyFollow'],CONTROL_LEFT+2*CONTROL_STEP,DETAIL_TOP,CONTROL_WIDTH,CONTROL_HEIGHT,'sourceRow',osc=osc,caption='KEY FOLLOW',family=0)
        shape_center=CONTROL_LEFT+CONTROL_WIDTH//2
        for name,xx,yy in [('Spectral',shape_center-56,DETAIL_TOP+86),('Sawtooth',shape_center-12,DETAIL_TOP+2),('Pulse',shape_center+32,DETAIL_TOP+86)]:
            filename='classic-shape-'+name.lower()+'.png'
            node=ui.entry('Classic '+name+' icon','Image',ui.obj(('version',2),('imageType','Regular'),('image',filename)),f'{xx} {yy} 24 16','No','Show','Always')
            for handle in conditions(osc,family=0):mpc_extra_panels.when(node,handle,ui)
            c.children.append(node)
        for pos,(param,title) in enumerate([(f'wavetable{osc}.position','SCAN'),(f'wavetable{osc}.interpolate','SMOOTH')]):
            add(b[param],CONTROL_LEFT+CONTROL_STEP*pos,DETAIL_TOP,CONTROL_WIDTH,CONTROL_HEIGHT,'sourceRow',osc=osc,caption=title,family=1)
        for selected in (2,3):
            detail=[(f'source{osc}.grain.index','INDEX'),(f'source{osc}.grain.shift','FORMANT'),(f'source{osc}.grain.spread','SPREAD')]
            for pos,(param,title) in enumerate(detail):add(b[param],CONTROL_LEFT+CONTROL_STEP*pos,DETAIL_TOP,CONTROL_WIDTH,CONTROL_HEIGHT,'sourceRow',osc=osc,caption=title,family=selected)
        add(coarse,CONTROL_LEFT,TUNING_TOP,CONTROL_WIDTH,CONTROL_HEIGHT,'sourceRow',osc=osc,caption='SEMITONE')
        c.mapping['Q-Link 13']=coarse
        if osc:
            fine=b['detuneCents' if osc==1 else 'oscillator3DetuneCents']
            add(fine,CONTROL_LEFT+CONTROL_STEP,TUNING_TOP,CONTROL_WIDTH,CONTROL_HEIGHT,'sourceRow',osc=osc,caption='DETUNE')
            c.mapping['Q-Link 14']=fine
        c.mapping['Q-Link 1']=family
        c.mapping['Q-Link 5']=b[f'source{osc}.classic.shape']
        c.mapping['Q-Link 9']=b[f'source{osc}.classic.waveOrWidth']
        if osc<2:c.mapping['Q-Link 6']=b[f'classic{osc}.keyFollow']
    if c.page['mixer']:
        d.rounded_rectangle((24,88,1256,592),radius=7,fill='#212225')
        d.text((48,106),'OSCILLATOR MIXER',font=c.font(20,True),fill='#f4f3ef')
        controls=[('oscillatorMix','OSC 1 / 2 BALANCE','mixerMain'),('oscillatorSectionGain','SECTION VOLUME','mixer'),('oscillator3Level','OSC 3','mixer'),('subLevel','SUB','mixer'),('noiseLevel','NOISE','mixer'),('ringModLevel','RING MOD','mixer')]
        for pos,(key,title,style) in enumerate(controls):
            row,col=divmod(pos,4);xx=MIXER_LEFT+MIXER_STEP*col;yy=168+202*row
            d.rounded_rectangle((xx,yy,xx+MIXER_WIDTH,yy+174),radius=5,fill='#18191d')
            add(b[key],xx,yy,MIXER_WIDTH,174,style,caption=title)
        d.text((184,294),'OSC 1  <  CENTER  >  OSC 2',font=c.font(13),fill='#aeb0b7',anchor='mm')
        d.text((488,294),'64 = UNITY GAIN',font=c.font(13),fill='#aeb0b7',anchor='mm')
        d.rounded_rectangle((648,370,936,544),radius=5,fill='#18191d')
        add(b['subWaveform'],648,420,280,48,'mixerSelect',caption='SUB WAVE')
        c.mapping['Q-Link 4']=b['subWaveform']
        for q,key in [(14,'oscillatorMix'),(10,'oscillatorSectionGain'),(15,'oscillator3Level'),(11,'subLevel'),(7,'noiseLevel'),(3,'ringModLevel')]:c.mapping[f'Q-Link {q}']=b[key]
    add(b['unison'],496,12,232,48,'unisonHeader',caption='UNISON');c.mapping['Q-Link 8']=b['unison']
    return True


def render(c):
    if c.page['kind']!='sources':return
    d=c.draw;im=c.image;b=c.byid;params=c.params
    for osc in c.page['source_ids']:
        family=round(params[b[f'source{osc}.type']]['default'])
        d.text((40,110),f'OSC {osc+1}',font=c.font(20,True),fill='#f4f3ef',anchor='lm');d.text((160,110),'TYPE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((248,110),c.value(params[b[f'source{osc}.type']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((584,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if family>=1:
            d.text((660,110),'WAVETABLE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((808,110),c.value(params[b[f'wavetable{osc}.id']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((1204,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
            c.paste(im,'table-source.png',PLOT_LEFT,PLOT_TOP,c.norm(params[b[f'wavetable{osc}.id']]),PLOT_HEIGHT,100)
            for point in range(64):c.line_preview(im,'table-source-selected.png',PLOT_LEFT+TABLE_WAVE_LEFT+point*8,PLOT_TOP+TABLE_WAVE_TOP,TABLE_WAVE_HEIGHT,'table',osc,point,5)
            d.text((PLOT_LEFT+12,PLOT_TOP+TABLE_HINT_TOP+8),'REFERENCE WAVE / DRAG: SCAN / INDEX',font=c.font(14),fill='#aeb0b7')
        else:
            for point in range(96):c.line_preview(im,'wave-source.png',SCOPE_LEFT+point*6,SCOPE_TOP,SCOPE_HEIGHT,'wave',osc,point)
            d.text((PLOT_LEFT+PLOT_WIDTH-12,PLOT_TOP+14),c.value(params[b[f'visual.scope.{osc}.window']]),font=c.font(14),fill='#b8bac0',anchor='ra')
            d.text((PLOT_LEFT+12,PLOT_TOP+TABLE_HINT_TOP+8),'DRAG HORIZONTALLY: SHAPE',font=c.font(14),fill='#aeb0b7')
            shape_center=CONTROL_LEFT+CONTROL_WIDTH//2
            for name,xx,yy in [('spectral',shape_center-56,DETAIL_TOP+86),('sawtooth',shape_center-12,DETAIL_TOP+2),('pulse',shape_center+32,DETAIL_TOP+86)]:
                c.paste(im,'classic-shape-'+name+'.png',xx,yy)
