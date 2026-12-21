"""Full-page source editors and a separate oscillator mixer."""
from PIL import Image, ImageDraw
import math
import mpc_extra_panels
import mpc_skin_theme as theme
import mpc_table_surface
import mpc_osc_overview
import mpc_source_grid

PLOT_LEFT, PLOT_TOP = 40, 142
PLOT_WIDTHS, PLOT_HEIGHT = mpc_source_grid.PLOT_WIDTHS, 464
SCOPE_LEFT, SCOPE_TOP, SCOPE_HEIGHT = 44, 154, 416
TABLE_WAVE_TOP, TABLE_WAVE_HEIGHT = 382, 48
TABLE_HINT_TOP = 440
CONTROL_WIDTH, CONTROL_HEIGHT = mpc_source_grid.WIDTH, mpc_source_grid.HEIGHT


def source_keys(osc):
    keys=[f'oscillator{osc+1}',f'oscillator{osc+1}Semitones',
          f'wavetable{osc}.id',f'wavetable{osc}.position',f'wavetable{osc}.sharpness',
          f'classic{osc}.id',f'classic{osc}.shape',f'classic{osc}.blend',f'source{osc}.classic.shape',f'source{osc}.classic.waveOrWidth',f'source{osc}.algorithm',f'source{osc}.type',f'source{osc}.waveform']+[f'source{osc}.grain.{key}' for key in ('index','shift','spread')]
    keys += [f'hyper{osc}.{key}' for key in ('density','spread','sync')]
    keys += [f'wavePWM{osc}.{key}' for key in ('width','detune')]
    keys += [f'grain{osc}.{key}' for key in ('shift','spread','detune')]
    # Sources 1 and 3 intentionally share width in the engine.
    keys.append('pulseWidth2' if osc==1 else 'pulseWidth')
    if osc<2:keys.append(f'classic{osc}.keyFollow')
    if osc==1:keys.extend(['ti2WaveFmAmount','source1.wavetable.fmMode'])
    if osc in (1,2):keys.append('detuneCents' if osc==1 else 'oscillator3DetuneCents')
    return keys


def source_controls(osc,algorithm):
    """Return shaping controls followed by the common tuning controls."""
    controls=[(key,title,style) for key,title,style,_,_ in source_control_layout(osc,algorithm)]
    return ([control for control in controls if control[1] not in ('SEMITONE','DETUNE')],
            [control for control in controls if control[1] in ('SEMITONE','DETUNE')])


def source_control_layout(osc,algorithm):
    return mpc_source_grid.layout(osc,algorithm)


def assets(out,font):
    mpc_osc_overview.assets(out)
    for name,points in [
        ('spectral',[(i/2,4-4*math.sin(i*math.pi/12)) for i in range(25)]),
        ('sawtooth',[(0,8),(6,0),(6,8),(12,0),(12,8)]),
        ('pulse',[(0,8),(0,0),(6,0),(6,8),(12,8)])]:
        icon=Image.new('RGBA',(24,16));ImageDraw.Draw(icon).line([(round(x*23/12),round(y*15/8)) for x,y in points],fill='#dc7888',width=2)
        icon.save(out/('classic-shape-'+name+'.png'))
    for width in (144,176,280):
        theme.dropdown_art((width,52 if width==176 else 76)).save(out/f'source-menu-{width}.png')
    for width in PLOT_WIDTHS:
        Image.new('RGBA',(width,PLOT_HEIGHT)).save(out/f'source-scan-touch-{width}.png')
        plot=Image.new('RGB',(width,PLOT_HEIGHT),'#111317');draw=ImageDraw.Draw(plot)
        for yy in (12,220,428):draw.line((4,yy,width-4,yy),fill='#2f3337')
        plot.save(out/f'source-plot-{width}.png')
    # Draw at the actual source-view size, with distinct overview, reference
    # waveform and hint bands. Do not shrink the complete legacy atlas.
    mpc_table_surface.assets(out,out.parent/'Content/ti-wavetables.vwt',font,
                             source_height=PLOT_HEIGHT,source_widths=PLOT_WIDTHS)


def build(c):
    if c.page['kind']!='sources':return False
    ui=c.ui;b=c.byid;d=c.draw
    def conditions(osc,mode=None,family=None):
        handles=[]
        if mode is not None:handles.append(f'IndexedEnabling/{mode}/6/Parameter {b[f"oscillator{osc+1}"]}')
        if family is not None:handles.append(f'IndexedEnabling/{family}/8/Parameter {b[f"source{osc}.algorithm"]}')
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
        mode=b[f'oscillator{osc+1}'];coarse=b[f'oscillator{osc+1}Semitones'];family=b[f'source{osc}.algorithm']
        d.rounded_rectangle((24,88,1256,616),radius=7,fill='#212225')
        d.rounded_rectangle((28,92,620,128),radius=4,fill='#18191d')
        selector=f'SourceMode{osc}'
        menu_actions=[ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')]
        c.define(selector,[c.label('osc',f'OSC {osc+1}','12 0 100 36',20,'fff4f3ef'),c.label('type','TYPE','132 0 64 36',14,'ffaeb0b7'),c.label('value',None,'220 0 320 36',20,'fff4f3ef','Value'),c.label('arrow','v','556 0 24 36',19,'fff4f3ef')],menu_actions)
        c.children.append(ui.entry(f'Source {osc+1} type',selector,ui.obj(('version',1),('handleName','Data')),'28 92 592 36','Yes','Show','Always',remap=[('Data',f'Parameter {family}')]))
        c.slots.append(dict(index=family,targets=[mode,b[f'source{osc}.waveform'],b[f'source{osc}.type']],x=28,y=92,w=592,h=36,style='source.mode',source=osc))
        table_selector=f'SourceTableSelector{osc}'
        c.define(table_selector,[c.label('caption','WAVETABLE','12 0 140 36',14,'ffaeb0b7'),c.label('value',None,'160 0 380 36',20,'fff4f3ef','Value'),c.label('arrow','v','556 0 24 36',19,'fff4f3ef')],menu_actions)
        for selected in range(2,8):
            node=ui.entry(f'Source {osc+1} wavetable',table_selector,ui.obj(('version',1),('handleName','Data')),'648 92 592 36','Yes','Show','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.id"]}')])
            for handle in conditions(osc,family=selected):mpc_extra_panels.when(node,handle,ui)
            c.children.append(node)
            c.slots.append(dict(index=b[f'wavetable{osc}.id'],x=648,y=92,w=592,h=36,style='source.tableSelector',source=osc,family=selected,caption='WAVETABLE'))
        for selected in range(8):
            geometry=mpc_source_grid.plot_geometry(osc,selected);width=geometry['width']
            node=ui.entry('Source waveform backdrop','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image',f'source-plot-{width}.png')),f'{PLOT_LEFT} {PLOT_TOP} {width} {PLOT_HEIGHT}','No','Show','Always')
            for handle in conditions(osc,family=selected):mpc_extra_panels.when(node,handle,ui)
            c.children.append(node)
        for selected in (0,1):
            geometry=mpc_source_grid.plot_geometry(osc,selected)
            for point in range(96):
                segments=c.line_segment(f'Source {osc+1} scope {point}',f'wave-source-{geometry["wave_step"]}.png',SCOPE_LEFT+point*geometry['wave_step'],SCOPE_TOP,geometry['wave_step'],SCOPE_HEIGHT,'wave',osc,point)
                for segment in segments:
                    for handle in conditions(osc,family=selected):mpc_extra_panels.when(segment,handle,ui)
                c.children.extend(segments)
        classic_width=mpc_source_grid.plot_geometry(osc,0)['width']
        hint('Shape drag hint','DRAG HORIZONTALLY: SHAPE',PLOT_LEFT+12,PLOT_TOP+TABLE_HINT_TOP,classic_width-24,osc,family=0)
        hyper_width=mpc_source_grid.plot_geometry(osc,1)['width']
        hint('HyperSaw display hint','WAVEFORM PREVIEW',PLOT_LEFT+12,PLOT_TOP+TABLE_HINT_TOP,hyper_width-24,osc,family=1)
        c.children.append(ui.entry('Shape drag','Knob',ui.knob_filmstrip_data(f'source-scan-touch-{classic_width}.png',1,'Horizontal'),f'{PLOT_LEFT} {PLOT_TOP} {classic_width} {PLOT_HEIGHT}','No','Hide','Always',remap=[('Data',f'Parameter {b[f"source{osc}.classic.shape"]}')],invalidating=conditions(osc,family=0)))
        table_geometries={mpc_source_grid.plot_geometry(osc,selected)['width']:mpc_source_grid.plot_geometry(osc,selected) for selected in range(2,8)}
        for width,geometry in table_geometries.items():
            step=geometry['table_step'];left=geometry['table_left']
            table=[ui.entry('All wavetable frames','Image',ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image',f'table-source-{width}.png'),('numFrames',100),('handleName',f'Parameter {b[f"wavetable{osc}.id"]}')),f'0 0 {width} {PLOT_HEIGHT}','No','Show','Always')]
            for point in range(64):table.extend(c.line_segment(f'Source {osc+1} selected table {point}',f'table-source-selected-{step}.png',left+point*step,TABLE_WAVE_TOP,step,TABLE_WAVE_HEIGHT,'table',osc,point,5))
            table.append(c.label('Table scan hint','REFERENCE WAVE / DRAG: SCAN / INDEX',f'12 {TABLE_HINT_TOP} {width-24} 24',14,'ffaeb0b7'))
            table.append(ui.entry('Wavetable scan drag','Knob',ui.knob_filmstrip_data(f'source-scan-touch-{width}.png',1,'Horizontal'),f'0 0 {width} {PLOT_HEIGHT}','No','Show','Always',remap=[('Data','Data')]))
            c.define(f'SourceTableDisplay{osc}Width{width}',table,[])
        for selected in range(2,8):
            width=mpc_source_grid.plot_geometry(osc,selected)['width']
            c.children.append(ui.entry('Source wavetable display',f'SourceTableDisplay{osc}Width{width}',ui.obj(('version',1),('handleName','Data')),f'{PLOT_LEFT} {PLOT_TOP} {width} {PLOT_HEIGHT}','Children','Hide','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.position"]}')],invalidating=conditions(osc,family=selected)))
        for selected in range(8):
            for param,title,style,xx,yy in source_control_layout(osc,selected):
                add(b[param],xx,yy,CONTROL_WIDTH,CONTROL_HEIGHT,style,osc=osc,caption=title,family=selected)
                targets=[]
                if param==f'source{osc}.classic.shape':targets=[b[f'classic{osc}.shape']]
                elif param==f'source{osc}.classic.waveOrWidth':targets=[b[f'classic{osc}.id'],b[f'classic{osc}.blend'],b['pulseWidth2' if osc==1 else 'pulseWidth']]
                elif param=='source1.wavetable.fmMode':targets=[b['ti2WaveFmMode']]
                elif selected>=4:
                    legacy={f'wavetable{osc}.position':'index',f'grain{osc}.shift':'shift',f'grain{osc}.spread':'spread'}.get(param)
                    if legacy:targets=[b[f'source{osc}.grain.{legacy}']]
                if targets:c.slots[-1]['targets']=targets
        shape_x,shape_y=source_control_layout(osc,0)[0][3:]
        center=shape_x+CONTROL_WIDTH//2
        for name,xx,yy in [('spectral',center-56,shape_y+84),('sawtooth',center-12,shape_y+2),('pulse',center+32,shape_y+84)]:
            node=ui.entry('Classic '+name+' endpoint','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image',f'classic-shape-{name}.png')),f'{xx} {yy} 24 16','No','Show','Always')
            for handle in conditions(osc,family=0):mpc_extra_panels.when(node,handle,ui)
            c.children.append(node)
        c.mapping['Q-Link 13']=coarse
        if osc:
            fine=b['detuneCents' if osc==1 else 'oscillator3DetuneCents']
            c.mapping['Q-Link 14']=fine
        c.mapping['Q-Link 1']=family
    if c.page['mixer']:mpc_osc_overview.build(c)
    add(b['unison'],496,12,232,48,'unisonHeader',caption='UNISON');c.mapping['Q-Link 8']=b['unison']
    return True


def render(c):
    if c.page['kind']!='sources':return
    d=c.draw;im=c.image;b=c.byid;params=c.params
    for osc in c.page['source_ids']:
        family=round(params[b[f'source{osc}.algorithm']]['default'])
        geometry=mpc_source_grid.plot_geometry(osc,family);width=geometry['width']
        c.paste(im,f'source-plot-{width}.png',PLOT_LEFT,PLOT_TOP)
        d.text((40,110),f'OSC {osc+1}',font=c.font(20,True),fill='#f4f3ef',anchor='lm');d.text((160,110),'TYPE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((248,110),c.value(params[b[f'source{osc}.algorithm']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((584,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if family>=2:
            d.text((660,110),'WAVETABLE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((808,110),c.value(params[b[f'wavetable{osc}.id']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((1204,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
            c.paste(im,f'table-source-{width}.png',PLOT_LEFT,PLOT_TOP,c.norm(params[b[f'wavetable{osc}.id']]),PLOT_HEIGHT,100)
            step=geometry['table_step']
            for point in range(64):c.line_preview(im,f'table-source-selected-{step}.png',PLOT_LEFT+geometry['table_left']+point*step,PLOT_TOP+TABLE_WAVE_TOP,TABLE_WAVE_HEIGHT,'table',osc,point,5)
            d.text((PLOT_LEFT+12,PLOT_TOP+TABLE_HINT_TOP+8),'REFERENCE WAVE / DRAG: SCAN / INDEX',font=c.font(14),fill='#aeb0b7')
        else:
            for point in range(96):c.line_preview(im,f'wave-source-{geometry["wave_step"]}.png',SCOPE_LEFT+point*geometry['wave_step'],SCOPE_TOP,SCOPE_HEIGHT,'wave',osc,point)
            d.text((PLOT_LEFT+12,PLOT_TOP+TABLE_HINT_TOP+8),'DRAG HORIZONTALLY: SHAPE' if family==0 else 'WAVEFORM PREVIEW',font=c.font(14),fill='#aeb0b7')
            if family==0:
                shape_x,shape_y=source_control_layout(osc,0)[0][3:];center=shape_x+CONTROL_WIDTH//2
                for name,xx,yy in [('spectral',center-56,shape_y+84),('sawtooth',center-12,shape_y+2),('pulse',center+32,shape_y+84)]:
                    c.paste(im,f'classic-shape-{name}.png',xx,yy)
    if c.page['mixer']:mpc_osc_overview.render(c)
