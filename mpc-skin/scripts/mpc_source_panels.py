"""Full-page source editors and a separate oscillator mixer."""
from PIL import Image, ImageDraw
from itertools import accumulate
import math
import mpc_extra_panels
import mpc_graphics as graphics
import mpc_native_curves
import mpc_osc_overview
import mpc_source_grid

PLOT_LEFT, PLOT_TOP = 40, 142
PLOT_WIDTHS, PLOT_HEIGHT = mpc_source_grid.PLOT_WIDTHS, 464
SCOPE_LEFT, SCOPE_TOP, SCOPE_HEIGHT = 44, 154, 416
CAPTION_TOP = 440
CONTROL_WIDTH, CONTROL_HEIGHT = mpc_source_grid.WIDTH, mpc_source_grid.HEIGHT
TABLE_COMPONENT = 'NativeWavetableSurface'
TABLE_REFERENCE_COMPONENT = 'NativeWavetableReferenceSlices'
TABLE_PERIODS = 2
TABLE_FRONT_STEP = 15
TABLE_REAR_STEP = 11
TABLE_REAR_OFFSET = 144
TABLE_GUIDE_COLOUR = 'ff343c49'
TABLE_COLOURS = ('ff566172', 'ff606c7f', 'ff6a7689', 'ff737f92', 'ff7c889a',
                 'ff8591a2', 'ff8f9aab', 'ff99a4b3', 'ffa3adbc', 'ffff304a')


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


def source_plot_geometry(osc,algorithm,*,fixed=False):
    if fixed:
        return max((mpc_source_grid.plot_geometry(osc,mode) for mode in range(8)),
                   key=lambda geometry:geometry['columns'])
    return mpc_source_grid.plot_geometry(osc,algorithm)


def mode_ranges(modes):
    """Disjoint ranges let native visibility follow the canonical algorithm."""
    ranges=[]
    for mode in modes:
        if ranges and ranges[-1][1]+1==mode:ranges[-1]=(ranges[-1][0],mode)
        else:ranges.append((mode,mode))
    return ranges


def table_left(plot_width):
    front_width=TABLE_PERIODS*(graphics.NATIVE_TABLE_POINTS-1)*TABLE_FRONT_STEP
    return PLOT_LEFT+(plot_width-1-front_width)//2


def table_depth_geometry(depth):
    intervals=graphics.NATIVE_TABLE_LAYERS-1
    x=TABLE_REAR_OFFSET*(intervals-depth)//intervals
    # Alternate integer cell widths where a depth projects onto half-pixel
    # spacing. The left and right edges still advance evenly with depth.
    doubled_step=2*TABLE_REAR_STEP+2*(TABLE_FRONT_STEP-TABLE_REAR_STEP)*depth//intervals
    step,half=divmod(doubled_step,2)
    cells=(graphics.NATIVE_TABLE_POINTS-1)//3
    return x,tuple(step+half*(cell%2) for cell in range(cells))


def table_depth_guides():
    """Draw the depth axis at each half-cycle boundary."""
    rear_x,rear_steps=table_depth_geometry(0)
    front_x,front_steps=table_depth_geometry(graphics.NATIVE_TABLE_LAYERS-1)
    for half_cycle in range(2*TABLE_PERIODS+1):
        yield sorted(((rear_x+half_cycle*3*sum(rear_steps)//2,.76),
                      (front_x+half_cycle*3*sum(front_steps)//2,.24)))


def table_sample_handle(layer,point):
    return f'TableSample{layer}_{point}'


def add_table_surface(c,osc,width,mode_gate):
    ui=c.ui
    active=graphics.NATIVE_TABLE_LAYERS
    depths=range(active)
    points=range(graphics.NATIVE_TABLE_POINTS)
    span=1+TABLE_PERIODS*(len(points)-1)*TABLE_FRONT_STEP
    bounds=f'0 0 {span} {SCOPE_HEIGHT}'
    if not any(('key',TABLE_COMPONENT) in definition for definition in c.definitions):
        def curve_slice(depth,layer):
            x,steps=table_depth_geometry(depth)
            focused=layer==active
            cells=[]
            offsets=tuple(accumulate((3*step for step in steps),initial=0))
            for cell,step in enumerate(steps):
                point=3*cell
                levels=[table_sample_handle(layer,i) for i in range(point,point+4)]
                cells.append(mpc_native_curves.cell(
                    ui,c.definitions,f'Wavetable {"active" if focused else layer} slice {point}',
                    offsets[cell],0,step,SCOPE_HEIGHT,levels,c.byid[graphics.TIME_KEY],
                    TABLE_COLOURS[layer],line_width=4 if focused else 2))
            key=f'NativeWavetablePeriod{layer}_{depth}'
            c.definitions.append(ui.obj(('key',key),('value',
                ui.component_definition([],cells,'00000000',ignore_mouse=True))))
            width=offsets[-1]
            return [ui.entry(f'Wavetable period {period+1}',key,ui.obj(('version',1),('handleName','Data')),
                f'{x+period*width} 0 {width+1} {SCOPE_HEIGHT}','No','Show','Always')
                for period in range(TABLE_PERIODS)]

        reference=[]
        for index,((left,level1),(right,level2)) in enumerate(table_depth_guides()):
            name=f'Wavetable phase guide {index}'
            if left==right:
                ys=[round(mpc_native_curves.native_y(level,SCOPE_HEIGHT)) for level in (level1,level2)]
                reference.append(ui.entry(name,'Separator',
                    ui.obj(('version',1),('colour',TABLE_GUIDE_COLOUR),('separatorType',0)),
                    f'{left} {min(ys)} 1 {abs(ys[1]-ys[0])+1}','No','Show','Always'))
            else:
                levels=[mpc_native_curves.fixed(level1+(level2-level1)*third/3) for third in range(4)]
                reference.append(mpc_native_curves.cell(ui,c.definitions,name,left,0,
                    (right-left)//3,SCOPE_HEIGHT,levels,c.byid[graphics.TIME_KEY],
                    TABLE_GUIDE_COLOUR,line_width=1))
        for depth in depths:reference.extend(curve_slice(depth,depth))
        c.definitions.append(ui.obj(('key',TABLE_REFERENCE_COMPONENT),('value',
            ui.component_definition([],reference,'00000000',ignore_mouse=True))))
        curves=[ui.entry('Wavetable reference slices',TABLE_REFERENCE_COMPONENT,
            ui.obj(('version',1),('handleName','Data')),bounds,'No','Show','Always',
            invalidating=['IndexedEnabling/0/2/TableSingle'])]
        for depth in depths:
            key=f'NativeWavetableActiveDepth{depth}'
            c.definitions.append(ui.obj(('key',key),('value',
                ui.component_definition([],curve_slice(depth,active),'00000000',ignore_mouse=True))))
            curves.append(ui.entry(f'Wavetable active depth {depth}',key,
                ui.obj(('version',1),('handleName','Data')),bounds,'No','Show','Always',
                invalidating=['IndexedEnabling/0/2/TableSingle',f'IndexedEnabling/{depth}/{active}/TablePosition']))
        curves.append(ui.entry('Wavetable one-frame trace',f'NativeWavetableActiveDepth{active//2}',
            ui.obj(('version',1),('handleName','Data')),bounds,'No','Show','Always',
            invalidating=['IndexedEnabling/1/2/TableSingle']))
        single=c.label('One wavetable frame','ONE FRAME',f'0 {SCOPE_HEIGHT-24} 168 24',14,'ffaeb0b7')
        mpc_extra_panels.when(single,'IndexedEnabling/1/2/TableSingle',ui)
        curves.extend([single,c.graph_shield('Read-only wavetable surface',bounds)])
        c.definitions.append(ui.obj(('key',TABLE_COMPONENT),('value',
            ui.component_definition([],curves,'00000000',ignore_mouse=True))))
    available=c.byid[graphics.native_table_available_key(osc)]
    single=c.byid[graphics.native_table_single_key(osc)]
    position=c.byid[f'wavetable{osc}.position']
    handles=[('Data',f'Parameter {available}'),('TableSingle',f'Parameter {single}'),
             ('TablePosition',f'Parameter {position}')]
    for layer in range(active+1):
        for point in points:
            index=c.byid[graphics.native_table_key(osc,layer,point)]
            handles.append((table_sample_handle(layer,point),f'Parameter {index}'))
    c.children.append(ui.entry('Wavetable surface',TABLE_COMPONENT,ui.obj(('version',1),('handleName','Data')),
        f'{table_left(width)} {SCOPE_TOP} {span} {SCOPE_HEIGHT}','No','Show','Always',remap=handles,
        invalidating=[mode_gate,f'IndexedEnabling/1/2/Parameter {available}']))
    unavailable=c.label('Wavetable unavailable','WAVETABLE UNAVAILABLE',
        f'{PLOT_LEFT} {SCOPE_TOP+(SCOPE_HEIGHT-36)//2} {width} 36',18,'ffaeb0b7',
        align='horizontallyCentred verticallyCentred')
    mpc_extra_panels.when(unavailable,mode_gate,ui)
    mpc_extra_panels.when(unavailable,f'IndexedEnabling/0/2/Parameter {available}',ui)
    c.children.append(unavailable)


def assets(out,font):
    mpc_osc_overview.assets(out)
    for name,points in [
        ('spectral',[(i/2,4-4*math.sin(i*math.pi/12)) for i in range(25)]),
        ('sawtooth',[(0,8),(6,0),(6,8),(12,0),(12,8)]),
        ('pulse',[(0,8),(0,0),(6,0),(6,8),(12,8)])]:
        icon=Image.new('RGBA',(24,16));ImageDraw.Draw(icon).line([(round(x*23/12),round(y*15/8)) for x,y in points],fill='#dc7888',width=2)
        icon.save(out/('classic-shape-'+name+'.png'))


def build(c,*,native_tabs=False):
    if c.page['kind']!='sources':return False
    if native_tabs:c.page['native_source_viewport']=True
    ui=c.ui;b=c.byid;d=c.draw
    def backdrop(width):
        key=f'SourcePlotWidth{width}'
        if not any(next(value for name,value in definition if name=='key')==key for definition in c.definitions):
            grids=[ui.entry(f'Source grid {row}','Separator',
                   ui.obj(('version',1),('colour','ff2f3337'),('separatorType',1)),
                   f'4 {row} {width-8} 1','No','Show','Always') for row in (12,220,428)]
            c.definitions.append(ui.obj(('key',key),('value',ui.component_definition([],grids,'ff111317',ignore_mouse=True))))
        return key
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
        node=ui.entry(f'Source {osc+1} wavetable',table_selector,ui.obj(('version',1),('handleName','Data')),'648 92 592 36','Yes','Show','Always',remap=[('Data',f'Parameter {b[f"wavetable{osc}.id"]}')])
        table_gate=f'RangedEnabling/2/7/8/Parameter {family}'
        mpc_extra_panels.when(node,table_gate,ui)
        c.children.append(node)
        for selected in range(2,8):
            c.slots.append(dict(index=b[f'wavetable{osc}.id'],x=648,y=92,w=592,h=36,style='source.tableSelector',source=osc,family=selected,caption='WAVETABLE'))
        if native_tabs:
            geometry=source_plot_geometry(osc,0,fixed=True)
            layouts={geometry['columns']:geometry}
        else:
            layouts={mpc_source_grid.plot_geometry(osc,selected)['columns']:mpc_source_grid.plot_geometry(osc,selected) for selected in range(8)}
        for columns,geometry in sorted(layouts.items()):
            width=geometry['width']
            layout_gate=None if native_tabs else f'IndexedEnabling/{columns-1}/3/Parameter {b[f"source{osc}.ui.layout"]}'
            waveform_gate=f'RangedEnabling/0/1/8/Parameter {family}'
            node=ui.entry('Source waveform backdrop',backdrop(width),ui.obj(('version',1),('handleName','Data')),f'{PLOT_LEFT} {PLOT_TOP} {width} {PLOT_HEIGHT}','No','Show','Always',remap=[('Data','Parameter 0')])
            if layout_gate:mpc_extra_panels.when(node,layout_gate,ui)
            c.children.append(node)
            for point in range(0,96,3):
                segments=c.line_segment(f'Source {osc+1} scope {point}',f'wave-source-{geometry["wave_step"]}.png',SCOPE_LEFT+point*geometry['wave_step'],SCOPE_TOP,geometry['wave_step'],SCOPE_HEIGHT,'wave',osc,point)
                for segment in segments:
                    if layout_gate:mpc_extra_panels.when(segment,layout_gate,ui)
                    if native_tabs:mpc_extra_panels.when(segment,waveform_gate,ui)
                c.children.extend(segments)
            shield=c.graph_shield(f'Source {osc+1} readonly waveform',
                f'{SCOPE_LEFT-1} {SCOPE_TOP} {96*geometry["wave_step"]+1} {SCOPE_HEIGHT}')
            if layout_gate:mpc_extra_panels.when(shield,layout_gate,ui)
            if native_tabs:mpc_extra_panels.when(shield,waveform_gate,ui)
            c.children.append(shield)
            captions=[('Waveform caption','WAVEFORM PREVIEW',0,1)]
            if not native_tabs:captions.append(('Reference wave caption','REFERENCE WAVE',2,7))
            for name,text,minimum,maximum in captions:
                caption=c.label(name,text,f'{PLOT_LEFT+12} {PLOT_TOP+CAPTION_TOP} {width-24} 24',14,'ffaeb0b7')
                if layout_gate:mpc_extra_panels.when(caption,layout_gate,ui)
                mpc_extra_panels.when(caption,f'RangedEnabling/{minimum}/{maximum}/8/Parameter {family}',ui)
                c.children.append(caption)
            if native_tabs:add_table_surface(c,osc,width,table_gate)
        control_layouts=[source_control_layout(osc,selected) for selected in range(8)]
        if native_tabs:
            # Native tabs can mount directly onto the sound parameters. Reuse
            # each control definition and only vary its placement or mode gate.
            placements={}
            for selected,controls in enumerate(control_layouts):
                for placement in controls:
                    placements.setdefault(placement,[]).append(selected)
            for (param,title,style,xx,yy),modes in placements.items():
                for minimum,maximum in mode_ranges(modes):
                    node=c.control(b[param],xx,yy,CONTROL_WIDTH,CONTROL_HEIGHT,style,title)
                    if (minimum,maximum)!=(0,7):
                        gate=(f'IndexedEnabling/{minimum}/8/Parameter {family}' if minimum==maximum
                              else f'RangedEnabling/{minimum}/{maximum}/8/Parameter {family}')
                        mpc_extra_panels.when(node,gate,ui)
                    c.children.append(node)
        else:
            for (xx,yy),targets in mpc_source_grid.shared_knobs(osc).items():
                identity=mpc_source_grid.shared_id(osc,xx,yy)
                caption=b[identity+'.caption']
                node=c.control(b[identity],xx,yy,CONTROL_WIDTH,CONTROL_HEIGHT,'sharedKnob',caption)
                if not all(targets):mpc_extra_panels.when(node,f'NonZero/Parameter {caption}',ui)
                c.children.append(node)
            if osc==1:
                param,title,style,xx,yy=control_layouts[2][-1]
                node=c.control(b[param],xx,yy,CONTROL_WIDTH,CONTROL_HEIGHT,style,title)
                mpc_extra_panels.when(node,table_gate,ui)
                c.children.append(node)
        for selected,controls in enumerate(control_layouts):
            for param,title,style,xx,yy in controls:
                slot=dict(index=b[param],x=xx,y=yy,w=CONTROL_WIDTH,h=CONTROL_HEIGHT,
                          style=style,source=osc,caption=title,family=selected)
                if not native_tabs:
                    slot['component_index']=b[param] if style=='sourceFMMode' else b[mpc_source_grid.shared_id(osc,xx,yy)]
                c.slots.append(slot)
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
            mpc_extra_panels.when(node,f'IndexedEnabling/0/8/Parameter {family}',ui)
            c.children.append(node)
        c.mapping['Q-Link 13']=coarse
        if osc:
            fine=b['detuneCents' if osc==1 else 'oscillator3DetuneCents']
            c.mapping['Q-Link 14']=fine
        c.mapping['Q-Link 1']=family
    if c.page['mixer']:mpc_osc_overview.build(c)
    unison=b['unison']
    c.children.append(c.control(unison,496,12,232,48,'unisonHeader','UNISON'))
    c.slots.append(dict(index=unison,x=496,y=12,w=232,h=48,style='unisonHeader',caption='UNISON'))
    c.mapping['Q-Link 8']=unison
    return True


def render_table_surface(c,osc,width):
    draw=c.draw
    available=c.params[c.byid[graphics.native_table_available_key(osc)]]['default']
    if available<.5:
        draw.text((PLOT_LEFT+width/2,SCOPE_TOP+SCOPE_HEIGHT/2),'WAVETABLE UNAVAILABLE',
                  font=c.font(18),fill='#aeb0b7',anchor='mm')
        return
    left=table_left(width)
    active=graphics.NATIVE_TABLE_LAYERS
    single=c.params[c.byid[graphics.native_table_single_key(osc)]]['default']>=.5
    position=c.norm(c.params[c.byid[f'wavetable{osc}.position']])
    selected_depth=min(active-1,max(0,int(position*(active-1)+.5)))
    if single:
        draw.text((left,SCOPE_TOP+SCOPE_HEIGHT-24),'ONE FRAME',font=c.font(14),fill='#aeb0b7')
        selected_depth=active//2
    else:
        for guide in table_depth_guides():
            draw.line([(left+x,SCOPE_TOP+mpc_native_curves.native_y(level,SCOPE_HEIGHT))
                       for x,level in guide],fill='#'+TABLE_GUIDE_COLOUR[2:])
    for layer in range(active if single else 0,active+1):
        x,steps=table_depth_geometry(selected_depth if layer==active else layer)
        offsets=tuple(accumulate((step for step in steps for _ in range(3)),initial=0))
        period_width=offsets[-1]
        points=[]
        for period in range(TABLE_PERIODS):
            for point,offset in enumerate(offsets):
                value=c.params[c.byid[graphics.native_table_key(osc,layer,point)]]['default']
                points.append((left+x+period*period_width+offset,
                               SCOPE_TOP+mpc_native_curves.native_y(value,SCOPE_HEIGHT)))
        draw.line(points,fill='#'+TABLE_COLOURS[layer][2:],
                  width=4 if layer==active else 2)


def render(c):
    if c.page['kind']!='sources':return
    d=c.draw;im=c.image;b=c.byid;params=c.params
    for osc in c.page['source_ids']:
        family=round(params[b[f'source{osc}.algorithm']]['default'])
        geometry=source_plot_geometry(osc,family,fixed=c.page.get('native_source_viewport',False));width=geometry['width']
        d.rectangle((PLOT_LEFT,PLOT_TOP,PLOT_LEFT+width-1,PLOT_TOP+PLOT_HEIGHT-1),fill='#111317')
        for row in (12,220,428):d.line((PLOT_LEFT+4,PLOT_TOP+row,PLOT_LEFT+width-4,PLOT_TOP+row),fill='#2f3337')
        d.text((40,110),f'OSC {osc+1}',font=c.font(20,True),fill='#f4f3ef',anchor='lm');d.text((160,110),'TYPE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((248,110),c.value(params[b[f'source{osc}.algorithm']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((584,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if family>=2:
            d.text((660,110),'WAVETABLE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((808,110),c.value(params[b[f'wavetable{osc}.id']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((1204,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if family>=2 and c.page.get('native_source_viewport',False):
            render_table_surface(c,osc,width)
        else:
            for point in range(96):c.line_preview(im,f'wave-source-{geometry["wave_step"]}.png',SCOPE_LEFT+point*geometry['wave_step'],SCOPE_TOP,SCOPE_HEIGHT,'wave',osc,point)
            d.text((PLOT_LEFT+12,PLOT_TOP+CAPTION_TOP+8),'REFERENCE WAVE' if family>=2 else 'WAVEFORM PREVIEW',font=c.font(14),fill='#aeb0b7')
        if family==0:
            shape_x,shape_y=source_control_layout(osc,0)[0][3:];center=shape_x+CONTROL_WIDTH//2
            for name,xx,yy in [('spectral',center-56,shape_y+84),('sawtooth',center-12,shape_y+2),('pulse',center+32,shape_y+84)]:
                c.paste(im,f'classic-shape-{name}.png',xx,yy)
    if c.page['mixer']:mpc_osc_overview.render(c)
