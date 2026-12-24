"""Oscillator editor sections and the mixer."""
from PIL import Image, ImageDraw
import math
import mpc_extra_panels
import mpc_osc_overview
import mpc_source_grid
import mpc_native_table_surface

PLOT_LEFT, PLOT_TOP = 40, 142
PLOT_WIDTHS, PLOT_HEIGHT = mpc_source_grid.PLOT_WIDTHS, 464
SCOPE_LEFT, SCOPE_TOP, SCOPE_HEIGHT = 44, 154, 416
CAPTION_TOP = 440
CONTROL_WIDTH, CONTROL_HEIGHT = mpc_source_grid.WIDTH, mpc_source_grid.HEIGHT
SECTION_PLOT_TOP = 144
SECTION_PLOT_HEIGHT = mpc_native_table_surface.OSC_EDITOR.height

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


def source_control_layout(osc,algorithm,*,combined=False):
    layout=mpc_source_grid.section_layout if combined else mpc_source_grid.layout
    return layout(osc,algorithm)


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


def assets(out,font):
    mpc_osc_overview.assets(out)
    for name,points in [
        ('spectral',[(i/2,4-4*math.sin(i*math.pi/12)) for i in range(25)]),
        ('sawtooth',[(0,8),(6,0),(6,8),(12,0),(12,8)]),
        ('pulse',[(0,8),(0,0),(6,0),(6,8),(12,8)])]:
        icon=Image.new('RGBA',(24,16));ImageDraw.Draw(icon).line([(round(x*23/12),round(y*15/8)) for x,y in points],fill='#dc7888',width=2)
        icon.save(out/('classic-shape-'+name+'.png'))


def selector_bounds(osc,combined):
    if combined:
        x=mpc_source_grid.SECTION_LEFT[osc]+4
        return (x,76,392,32),(x,110,200 if osc==1 else 392,32)
    return (28,92,592,36),(648,92,592,36)


def build_selectors(c,osc,combined):
    ui=c.ui;b=c.byid
    family=b[f'source{osc}.algorithm']
    table=b[f'wavetable{osc}.id']
    selector=f'SourceMode{osc}'
    table_selector=f'SourceTableSelector{osc}'
    mode_bounds,table_bounds=selector_bounds(osc,combined)
    table_width=table_bounds[2]
    menu_actions=[ui.action(event,'Show Overlay','Data','menu overlay')
                  for event in ('Mouse Down','Enter Pressed')]
    if combined:
        mode_actions=[ui.action('Mouse Down','Q-Link','Data'),*menu_actions]
        c.define(selector,[c.label('osc',f'OSC {osc+1}','10 0 66 32',19,'fff4f3ef'),
            c.label('type','TYPE','86 0 48 32',13,'ffaeb0b7'),
            c.label('value',None,'144 0 218 32',17,'fff4f3ef','Value'),
            c.label('arrow','v','368 0 20 32',16,'fff4f3ef')],mode_actions)
        c.define(table_selector,[c.label('caption','WAVETABLE','10 0 82 32',13,'ffaeb0b7'),
            c.label('value',None,f'98 0 {table_width-134} 32',16,'fff4f3ef','Value'),
            c.label('arrow','v',f'{table_width-24} 0 20 32',16,'fff4f3ef')],menu_actions)
    else:
        c.define(selector,[c.label('osc',f'OSC {osc+1}','12 0 100 36',20,'fff4f3ef'),
            c.label('type','TYPE','132 0 64 36',14,'ffaeb0b7'),
            c.label('value',None,'220 0 320 36',20,'fff4f3ef','Value'),
            c.label('arrow','v','556 0 24 36',19,'fff4f3ef')],menu_actions)
        c.define(table_selector,[c.label('caption','WAVETABLE','12 0 140 36',14,'ffaeb0b7'),
            c.label('value',None,'160 0 380 36',20,'fff4f3ef','Value'),
            c.label('arrow','v','556 0 24 36',19,'fff4f3ef')],menu_actions)
    x,y,width,height=mode_bounds
    c.draw.rounded_rectangle((x,y,x+width,y+height),radius=4,fill='#2b3139' if combined else '#18191d')
    for label,component,index,area in [('type',selector,family,mode_bounds),
                                       ('wavetable',table_selector,table,table_bounds)]:
        node=ui.entry(f'Source {osc+1} {label}',component,ui.obj(('version',1),('handleName','Data')),
            ' '.join(map(str,area)),'Yes','Show','Always',remap=[('Data',f'Parameter {index}')])
        x,y,w,h=area
        if label=='wavetable':
            mpc_extra_panels.when(node,f'RangedEnabling/2/7/8/Parameter {family}',ui)
            for selected in range(2,8):
                c.slots.append(dict(index=index,x=x,y=y,w=w,h=h,style='source.tableSelector',
                                    source=osc,family=selected,caption='WAVETABLE'))
        else:
            targets=[b[k] for k in (f'oscillator{osc+1}',f'source{osc}.waveform',f'source{osc}.type')]
            c.slots.append(dict(index=index,targets=targets,x=x,y=y,w=w,h=h,style='source.mode',source=osc))
        c.children.append(node)
    if combined and osc==1:
        fm=b['source1.wavetable.fmMode']
        selector='SourceFMHeader'
        c.define(selector,[c.label('caption','FM MODE','8 0 62 32',12,'ffaeb0b7'),
            c.label('value',None,'72 0 76 32',15,'fff4f3ef','Value'),
            c.label('arrow','v','160 0 20 32',16,'fff4f3ef')],menu_actions)
        x,y,w,h=table_bounds
        x+=w+8
        w=184
        gate=f'RangedEnabling/2/7/8/Parameter {family}'
        node=ui.entry('Source 2 FM mode',selector,ui.obj(('version',1),('handleName','Data')),
                      f'{x} {y} {w} {h}','Yes','Show','Always',remap=[('Data',f'Parameter {fm}')])
        mpc_extra_panels.when(node,gate,ui)
        c.children.append(node)
        for selected in range(2,8):
            c.slots.append(dict(index=fm,x=x,y=y,w=w,h=h,style='source.fmSelector',
                                source=osc,family=selected,caption='FM MODE'))


def build(c,*,native_tabs=False):
    if c.page['kind']!='sources':return False
    if native_tabs:c.page['native_source_viewport']=True
    combined=c.page.get('combined_sources',False)
    control_width=mpc_source_grid.SECTION_CONTROL_WIDTH if combined else CONTROL_WIDTH
    control_height=mpc_source_grid.SECTION_CONTROL_HEIGHT if combined else CONTROL_HEIGHT
    ui=c.ui;b=c.byid;d=c.draw
    def backdrop(width,rows):
        key=f'SourcePlotWidth{width}'
        if not any(next(value for name,value in definition if name=='key')==key for definition in c.definitions):
            grids=[ui.entry(f'Source grid {row}','Separator',
                   ui.obj(('version',1),('colour','ff2f3337'),('separatorType',1)),
                   f'4 {row} {width-8} 1','No','Show','Always') for row in rows]
            c.definitions.append(ui.obj(('key',key),('value',ui.component_definition([],grids,'ff111317',ignore_mouse=True))))
        return key
    for osc in c.page['source_ids']:
        coarse=b[f'oscillator{osc+1}Semitones'];family=b[f'source{osc}.algorithm']
        table_gate=f'RangedEnabling/2/7/8/Parameter {family}'
        if combined:
            left=mpc_source_grid.SECTION_LEFT[osc]
            right=left+mpc_source_grid.SECTION_WIDTH
            d.rounded_rectangle((left,72,right,524),radius=7,fill='#1f2329',outline='#515966')
            plot_left,plot_top,plot_height=left+4,SECTION_PLOT_TOP,SECTION_PLOT_HEIGHT
            separator=plot_top+plot_height+2
            d.line((left+8,separator,right-8,separator),fill='#3d444f')
            scope_top,scope_height=plot_top,plot_height
            grid_rows=(4,plot_height//2,plot_height-5)
            layouts={0:dict(width=392,wave_step=4)}
        else:
            d.rounded_rectangle((24,88,1256,616),radius=7,fill='#212225')
            plot_left,plot_top,plot_height=PLOT_LEFT,PLOT_TOP,PLOT_HEIGHT
            scope_top,scope_height=SCOPE_TOP,SCOPE_HEIGHT
            grid_rows=(12,220,428)
        build_selectors(c,osc,combined)
        if native_tabs and not combined:
            geometry=source_plot_geometry(osc,0,fixed=True)
            layouts={geometry['columns']:geometry}
        elif not native_tabs:
            layouts={mpc_source_grid.plot_geometry(osc,selected)['columns']:mpc_source_grid.plot_geometry(osc,selected) for selected in range(8)}
        scope_left=plot_left+4
        for columns,geometry in sorted(layouts.items()):
            width=geometry['width']
            layout_gate=None if native_tabs else f'IndexedEnabling/{columns-1}/3/Parameter {b[f"source{osc}.ui.layout"]}'
            waveform_gate=f'RangedEnabling/0/1/8/Parameter {family}'
            node=ui.entry('Source waveform backdrop',backdrop(width,grid_rows),ui.obj(('version',1),('handleName','Data')),f'{plot_left} {plot_top} {width} {plot_height}','No','Show','Always',remap=[('Data','Parameter 0')])
            if layout_gate:mpc_extra_panels.when(node,layout_gate,ui)
            c.children.append(node)
            for point in range(0,96,3):
                segments=c.line_segment(f'Source {osc+1} scope {point}',f'wave-source-{geometry["wave_step"]}.png',scope_left+point*geometry['wave_step'],scope_top,geometry['wave_step'],scope_height,'wave',osc,point)
                for segment in segments:
                    if layout_gate:mpc_extra_panels.when(segment,layout_gate,ui)
                    if native_tabs:mpc_extra_panels.when(segment,waveform_gate,ui)
                c.children.extend(segments)
            shield=c.graph_shield(f'Source {osc+1} readonly waveform',
                f'{scope_left-1} {scope_top} {96*geometry["wave_step"]+1} {scope_height}')
            if layout_gate:mpc_extra_panels.when(shield,layout_gate,ui)
            if native_tabs:mpc_extra_panels.when(shield,waveform_gate,ui)
            c.children.append(shield)
            captions=[] if combined else [('Waveform caption','WAVEFORM PREVIEW',0,1)]
            if not native_tabs:captions.append(('Reference wave caption','REFERENCE WAVE',2,7))
            for name,text,minimum,maximum in captions:
                caption=c.label(name,text,f'{PLOT_LEFT+12} {PLOT_TOP+CAPTION_TOP} {width-24} 24',14,'ffaeb0b7')
                if layout_gate:mpc_extra_panels.when(caption,layout_gate,ui)
                mpc_extra_panels.when(caption,f'RangedEnabling/{minimum}/{maximum}/8/Parameter {family}',ui)
                c.children.append(caption)
            if native_tabs:
                mpc_native_table_surface.build(c,osc,plot_left,scope_top,width,table_gate,
                    mpc_native_table_surface.OSC_EDITOR if combined else mpc_native_table_surface.DETAIL,
                    name_prefix=f'Source {osc+1} ' if combined else None)
        control_layouts=[source_control_layout(osc,selected,combined=combined) for selected in range(8)]
        if native_tabs:
            # Native tabs can mount directly onto the sound parameters. Reuse
            # each control definition and only vary its placement or mode gate.
            placements={}
            for selected,controls in enumerate(control_layouts):
                for placement in controls:
                    placements.setdefault(placement,[]).append(selected)
            for (param,title,style,xx,yy),modes in placements.items():
                for minimum,maximum in mode_ranges(modes):
                    node=c.control(b[param],xx,yy,control_width,control_height,style,title)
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
                slot=dict(index=b[param],x=xx,y=yy,w=control_width,h=control_height,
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
        shape_x,shape_y=control_layouts[0][0][3:]
        for name,xx,yy in shape_icons(shape_x,shape_y,control_width,combined=combined):
            node=ui.entry('Classic '+name+' endpoint','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image',f'classic-shape-{name}.png')),f'{xx} {yy} 24 16','No','Show','Always')
            mpc_extra_panels.when(node,f'IndexedEnabling/0/8/Parameter {family}',ui)
            c.children.append(node)
        c.mapping[f'Q-Link {9+osc if combined else 13}']=coarse
        if osc:
            fine=b['detuneCents' if osc==1 else 'oscillator3DetuneCents']
            c.mapping[f'Q-Link {5+osc if combined else 14}']=fine
        c.mapping[f'Q-Link {13+osc if combined else 1}']=family
    if combined:
        mpc_osc_overview.build_mixer(c,compact=True)
    elif c.page['mixer']:
        mpc_osc_overview.build(c,native_tables=native_tabs)
    unison=b['unison']
    c.children.append(c.control(unison,496,12,232,48,'unisonHeader','UNISON'))
    c.slots.append(dict(index=unison,x=496,y=12,w=232,h=48,style='unisonHeader',caption='UNISON'))
    c.mapping[f'Q-Link {16 if combined else 8}']=unison
    return True


def render(c):
    if c.page['kind']!='sources':return
    d=c.draw;im=c.image;b=c.byid;params=c.params
    combined=c.page.get('combined_sources',False)
    for osc in c.page['source_ids']:
        family=round(params[b[f'source{osc}.algorithm']]['default'])
        if combined:
            left=mpc_source_grid.SECTION_LEFT[osc]+4
            top=SECTION_PLOT_TOP
            height=SECTION_PLOT_HEIGHT
            width=392
            d.rectangle((left,top,left+width-1,top+height-1),fill='#111317')
            for row in (4,height//2,height-5):
                d.line((left+4,top+row,left+width-4,top+row),fill='#2f3337')
            if family>=2:
                mpc_native_table_surface.render(c,osc,left,top,width,mpc_native_table_surface.OSC_EDITOR)
            else:
                for point in range(96):
                    c.line_preview(im,'wave-source-4.png',left+4+point*4,top,height,'wave',osc,point)
            if family==0:
                render_shape_icons(c,osc,combined=True)
            continue
        geometry=source_plot_geometry(osc,family,fixed=c.page.get('native_source_viewport',False));width=geometry['width']
        d.rectangle((PLOT_LEFT,PLOT_TOP,PLOT_LEFT+width-1,PLOT_TOP+PLOT_HEIGHT-1),fill='#111317')
        for row in (12,220,428):d.line((PLOT_LEFT+4,PLOT_TOP+row,PLOT_LEFT+width-4,PLOT_TOP+row),fill='#2f3337')
        d.text((40,110),f'OSC {osc+1}',font=c.font(20,True),fill='#f4f3ef',anchor='lm');d.text((160,110),'TYPE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((248,110),c.value(params[b[f'source{osc}.algorithm']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((584,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if family>=2:
            d.text((660,110),'WAVETABLE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((808,110),c.value(params[b[f'wavetable{osc}.id']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((1204,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if family>=2 and c.page.get('native_source_viewport',False):
            mpc_native_table_surface.render(c,osc,PLOT_LEFT,SCOPE_TOP,width,mpc_native_table_surface.DETAIL)
        else:
            for point in range(96):c.line_preview(im,f'wave-source-{geometry["wave_step"]}.png',SCOPE_LEFT+point*geometry['wave_step'],SCOPE_TOP,SCOPE_HEIGHT,'wave',osc,point)
            d.text((PLOT_LEFT+12,PLOT_TOP+CAPTION_TOP+8),'REFERENCE WAVE' if family>=2 else 'WAVEFORM PREVIEW',font=c.font(14),fill='#aeb0b7')
        if family==0:render_shape_icons(c,osc)
    if combined:
        mpc_osc_overview.render_mixer(c,compact=True)
    elif c.page['mixer']:
        mpc_osc_overview.render(c)


def render_shape_icons(c,osc,*,combined=False):
    shape_x,shape_y=source_control_layout(osc,0,combined=combined)[0][3:]
    width=mpc_source_grid.SECTION_CONTROL_WIDTH if combined else CONTROL_WIDTH
    for name,xx,yy in shape_icons(shape_x,shape_y,width,combined=combined):
        c.paste(c.image,f'classic-shape-{name}.png',xx,yy)


def shape_icons(x,y,width,*,combined=False):
    center=x+width//2
    edge=min(width//2,56)
    bottom=y+(66 if combined else 84)
    return [('spectral',center-edge,bottom),('sawtooth',center-12,y+2),
            ('pulse',center+edge-24,bottom)]
