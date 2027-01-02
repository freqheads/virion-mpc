"""Oscillator editor sections and the mixer."""
from PIL import Image, ImageDraw
import math
import mpc_classic_shape_icons
import mpc_extra_panels
import mpc_osc_overview
import mpc_source_grid
import mpc_native_table_surface
import mpc_native_curves

PLOT_LEFT, PLOT_TOP = 40, 142
PLOT_WIDTHS, PLOT_HEIGHT = mpc_source_grid.PLOT_WIDTHS, 464
SCOPE_LEFT, SCOPE_TOP, SCOPE_HEIGHT = 44, 154, 416
CAPTION_TOP = 440
CONTROL_WIDTH, CONTROL_HEIGHT = mpc_source_grid.WIDTH, mpc_source_grid.HEIGHT
NATIVE_DETAIL_WIDTH, NATIVE_DETAIL_STEP, NATIVE_CONTROL_WIDTH = 892, 9, 144
OSC3_PLOT = (36, 136, 776, 212)
OSC3_PANEL_BOTTOM = 492
OSC3_WAVE_STEP = 8
PAIRED_WAVE_STEP = 6
PAIRED_CONTROL_BOTTOM = 618
OSC_PANEL_COLOUR = '#212225'
OSC3_PANEL_COLOUR = '#1f2329'
OSC_LABEL_SIZE = 22
OSC_LABEL_HEIGHT = 24
OSC_VALUE_SIZE = 22
OSC_VALUE_HEIGHT = 26
OSC_MODE_VALUE_X = 91
OSC_TABLE_VALUE_X = 86
OSC_PICKER_LABEL_SIZE = 20
OSC_MODE_VALUE_SIZE = 19
OSC_TABLE_VALUE_SIZE = 21
OSC_TITLES = ('Oscillators 1 + 2', 'Common / FM / Mixer', 'Osc 3 / Unison / Noise / Punch')
PAIRED_SLOT_ORDER = ((13,15,9,1,2,3,4,7), (14,15,10,6,1,2,3,4))
COMMON_CONTROLS = (
    ('oscillatorSync','OSC 1 + 2 SYNC',10),
    ('tiModulation.filterOsc2PitchDepth','FILTER ENV',9),
    ('ti2OscInitPhase','PHASE INIT',11),
    ('tiModulation.pulseWidthVelocity','PW VEL',12),
)
FM_DEPTHS = (('tiModulation.filterFmDepth','FM FILT ENV',14),('tiModulation.velocityFmDepth','FM VEL',15))
FM_MODE_VALUE_X = 96
FM_VARIANTS = (
    ((0,0),'tiModulation.classicFmAmount','FM',16,'sourceRow'),
    ((0,0),'tiModulation.classicFmSource','FM MODE',7,'sourceFMMode'),
    ((1,1),'hyper1.sync','X-SYNC',16,'sourceRow'),
    ((2,7),'ti2WaveFmAmount','FM',16,'sourceRow'),
    ((2,7),'source1.wavetable.fmMode','FM MODE',7,'sourceFMMode'),
)
OSC_COMMON = (
    *(key for key,_,_ in COMMON_CONTROLS),
    *(key for key,_,_ in FM_DEPTHS),
    *(key for _,key,_,_,_ in FM_VARIANTS),
)
UNISON_CONTROLS = (
    ('unison','UNISON MODE',16), ('unisonDetuneCents','DETUNE',9),
    ('unisonStereoSpread','PAN SPREAD',10), ('unisonPhaseSpread','PHASE SPREAD',13),
    ('tiModulation.unisonLfoPhase','LFO PHASE',6),
)
NOISE_CONTROLS = (('noiseLevel','VOLUME',5), ('tiModulation.noiseColor','COLOR',12))
PUNCH_CONTROL = ('tiModulation.punch','INTENSITY',14)
OSC3_SECTION_KEYS = (
    *(key for key,_,_ in UNISON_CONTROLS),
    *(key for key,_,_ in NOISE_CONTROLS),
    PUNCH_CONTROL[0],
)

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
    if osc in (1,2):keys.append('detuneCents' if osc==1 else 'oscillator3DetuneCents')
    return keys


def osc3_keys():
    return [mpc_source_grid.OSC3_MODE_ID,
            *(key for key,_,_ in mpc_source_grid.controls(2,0))]


def source_controls(osc,algorithm):
    """Return shaping controls followed by the common tuning controls."""
    controls=[(key,title,style) for key,title,style,_,_ in source_control_layout(osc,algorithm)]
    tuning=mpc_source_grid.tuning_keys(osc)
    return ([control for control in controls if control[0] not in tuning],
            [control for control in controls if control[0] in tuning])


def source_control_layout(osc,algorithm,*,combined=False):
    if not combined:
        return mpc_source_grid.layout(osc,algorithm)
    positions=iter((x,y) for y in (150,254) for x in (532,628,724))
    tuning=dict(zip(mpc_source_grid.tuning_keys(osc),((170,374),(286,374))))
    return [(key,title,style,*(tuning[key] if key in tuning else next(positions)))
            for key,title,style in mpc_source_grid.controls(osc,algorithm)]


def native_source_control_layout(osc,algorithm,*,compact=False):
    if compact:
        return source_control_layout(osc,algorithm,combined=True)
    positions=iter((x,y) for y in (142,260,378) for x in (948,1096))
    tuning=dict(zip(mpc_source_grid.tuning_keys(osc),((948,496),(1096,496))))
    return [(key,title,style,*(tuning[key] if key in tuning else next(positions)))
            for key,title,style in mpc_source_grid.controls(osc,algorithm)]


def source_q_link(osc,x,y):
    if osc==2:
        return {(532,150):1,(628,150):2,(170,374):11,(286,374):7}[x,y]
    if y==496:
        return 9+osc if x==948 else 5+osc
    return {(948,142):1,(1096,142):2,(948,260):3,(1096,260):4,
            (948,378):7,(1096,378):8}[x,y]


def osc_link_id(osc,slot):
    return f'ui.osc{osc+1}.link{slot}'


def common_link_id(slot):
    return f'ui.oscCommon.link{slot}'


def paired_panel_left(osc):
    return 24+628*osc


def paired_plot(osc):
    return paired_panel_left(osc)+12,140,580,mpc_native_table_surface.editor_projection(osc).height


def row_bounds(left, width, top, height, count):
    edges = [left + width*i//count for i in range(count+1)]
    return [(start+4, top, end-start-8, height) for start, end in zip(edges, edges[1:])]


def wavetable_tuning_row(upper, lower, tuning_count):
    above = [x + w/2 for x, _, w, _ in upper]
    middle = (above[0] + above[-1])/2
    gaps = [(left + right)/2 for left, right in zip(above, above[1:])]
    table_controls = len(lower) - tuning_count
    control_width = upper[0][2]  # Position occupies one of the four standard cells.
    if table_controls:
        # A separate table Detune already occupies the left of this row.
        centers = gaps[-tuning_count:]
    elif tuning_count == 1:
        centers = [middle]
    elif len(gaps) == 1:
        # Position and Interp offer only one gap. Group the tuning pair there.
        half_cell = (control_width+8)/2
        centers = [middle-half_cell, middle+half_cell]
    else:
        centers = [gaps[0], gaps[-1]]

    tuning = lower[table_controls:]
    if all(abs(x+w/2-center)<=.5 for (x, _, w, _), center in zip(tuning, centers, strict=True)):
        return lower
    return lower[:table_controls] + [(round(center-control_width/2), y, control_width, h)
                                    for (_, y, _, h), center in zip(tuning, centers, strict=True)]


def source_control_bounds(osc, algorithm, controls, *, paired, combined, native):
    if combined:
        left, plot_top, width, plot_height = OSC3_PLOT
        top = plot_top + plot_height + 2
        return row_bounds(left,width,top,OSC3_PANEL_BOTTOM-top,len(controls))
    if paired:
        left, plot_top, width, plot_height = paired_plot(osc)
        top = plot_top + plot_height + 4
        if algorithm>=2 or len(controls)>4:
            # Match PWM's four upper cells in the complex modes. Their extra
            # Detune control sits with the other tuning controls below.
            tuning_count = len(mpc_source_grid.tuning_keys(osc))
            first_row = (min(4,len(controls)-tuning_count)
                         if algorithm>=2 else (len(controls)+1)//2)
            gap = 2
            height = (PAIRED_CONTROL_BOTTOM-top-gap)//2
            upper = row_bounds(left,width,top,height,first_row)
            lower = row_bounds(left,width,top+height+gap,height,len(controls)-first_row)
            if algorithm>=2:
                position_x, _, position_width, _ = row_bounds(left,width,top,height,4)[0]
                if algorithm==2:
                    # Mirror the actual dial centers, including the pixel
                    # rounding of the unequal control widths.
                    interp_x, _, interp_width, _ = upper[1]
                    interp_center = interp_x + oscillator_dial_center_offset(interp_width,height)
                    position_center = 2*left+width-interp_center
                    position_x = round(position_center-oscillator_dial_center_offset(position_width,height))
                upper[0] = (position_x,top,position_width,height)
                lower = wavetable_tuning_row(upper, lower, tuning_count)
            return upper + lower
        height = 154
        return row_bounds(left,width,(top+PAIRED_CONTROL_BOTTOM-height)//2,height,len(controls))
    width=NATIVE_CONTROL_WIDTH if native else CONTROL_WIDTH
    return [(x,y,width,CONTROL_HEIGHT) for _,_,_,x,y in controls]


def oscillator_dial_geometry(width,height):
    value_top=height-OSC_VALUE_HEIGHT
    diameter=min(96,width-4,value_top-OSC_LABEL_HEIGHT-1)
    return OSC_LABEL_HEIGHT,diameter,value_top,OSC_VALUE_HEIGHT


def oscillator_dial_center_offset(width,height):
    _,diameter,_,_=oscillator_dial_geometry(width,height)
    return (width-diameter)//2 + diameter/2


def classic_shape_geometry(width, height, *, oscillator_dial=False, native_tabs=False):
    if oscillator_dial:
        return (*oscillator_dial_geometry(width, height), 80)
    filmstrip_size, dial_y, value_y = (48, 18, 66) if height < 100 else (64, 22, 82)
    value_height = 22 if native_tabs else 18
    value_y = min(value_y, height - value_height)
    diameter = min(filmstrip_size, value_y - dial_y - 2) if native_tabs else filmstrip_size
    return dial_y, diameter, value_y, value_height, filmstrip_size


def set_source_link(c,osc,slot,index,*,paired):
    if paired:
        slots=PAIRED_SLOT_ORDER[osc]
        if slot not in slots:return
        slot=8*osc+slots.index(slot)+1
    c.mapping[f'Q-Link {slot}']=index


def native_q_link_routes():
    for osc in range(3):
        compact=osc==2
        modes=3 if compact else 8
        slots={}
        for mode in ((mpc_source_grid.OSC3_CLASSIC,) if compact else range(modes)):
            for key,title,_,x,y in native_source_control_layout(osc,0 if compact else mode,compact=compact):
                if not compact and y==496:continue  # Tuning is always visible here.
                slots.setdefault(source_q_link(osc,x,y),[None]*modes)[mode]=(key,title)
        if not compact:
            slots[15]=[None,None]+[(f'wavetable{osc}.id','WAVETABLE')]*6
        for slot,targets in sorted(slots.items()):
            region=f'source{osc}.classic.pulseRegion' if any(
                target and target[0]==f'source{osc}.classic.waveOrWidth' for target in targets) else None
            yield osc_link_id(osc,slot),mpc_source_grid.mode_id(osc),region,targets,None,-1
    for slot in (16,7):
        targets=[None]*8
        for (low,high),key,caption,link,_ in FM_VARIANTS:
            if link==slot:targets[low:high+1]=[(key,caption)]*(high-low+1)
        yield common_link_id(slot),'source1.algorithm',None,targets,None,-1
    yield common_link_id(3),mpc_source_grid.OSC3_MODE_ID,None,[None,None,('oscillator3Level','OSC 3')],None,-1
    sub=('subWaveform','SUB SHAPE')
    yield common_link_id(5),'source0.algorithm',None,[sub]+[None]*7,None,-1


def source_plot_geometry(osc,algorithm,*,fixed=False):
    if fixed:
        return dict(columns=2,width=NATIVE_DETAIL_WIDTH,wave_step=NATIVE_DETAIL_STEP)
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


def selector_bounds(osc,combined,*,paired=False):
    if paired:
        left=paired_panel_left(osc)+12
        return (left,95,376,32),(left+384,95,196,32)
    if combined:
        return (36,91,776,32),(440,91,372,32)
    return (28,92,592,36),(648,92,592,36)


def build_selectors(c,osc,combined,native_tabs,*,paired=False):
    ui=c.ui;b=c.byid
    osc3=native_tabs and osc==2
    family=b[mpc_source_grid.mode_id(osc) if native_tabs else f'source{osc}.algorithm']
    selector=f'SourceMode{osc}'
    table_selector=f'SourceTableSelector{osc}'
    panel_colour=OSC3_PANEL_COLOUR if combined else OSC_PANEL_COLOUR
    caption_background='ff'+panel_colour[1:]
    mode_bounds,table_bounds=selector_bounds(osc,combined,paired=paired)
    table_width=table_bounds[2]
    menu_actions=[ui.action(event,'Show Overlay','Data','menu overlay')
                  for event in ('Mouse Down','Enter Pressed')]
    mode_actions=[ui.action('Mouse Down','Q-Link','Data'),*menu_actions] if native_tabs else menu_actions
    table_link=b[osc_link_id(osc,15)] if native_tabs and not osc3 else None
    table_actions=[ui.action('Mouse Down','Q-Link',f'Parameter {table_link}'),*menu_actions] if table_link is not None else menu_actions
    if combined or paired:
        mode_width=mode_bounds[2]
        c.define(selector,[c.label('osc',f'OSC {osc+1}','10 0 76 32',OSC_PICKER_LABEL_SIZE,'fff4f3ef'),
            c.label('value',None,f'{OSC_MODE_VALUE_X} 0 {mode_width-OSC_MODE_VALUE_X-32} 32',
                    OSC_MODE_VALUE_SIZE if paired else OSC_LABEL_SIZE,'fff4f3ef','Value'),
            c.label('arrow','v',f'{mode_width-24} 0 20 32',OSC_PICKER_LABEL_SIZE,'fff4f3ef')],
            mode_actions,background=caption_background)
    else:
        c.define(selector,[c.label('osc',f'OSC {osc+1}','12 0 100 36',20,'fff4f3ef'),
            c.label('type','TYPE','132 0 64 36',14,'ffaeb0b7'),
            c.label('value',None,'220 0 320 36',20,'fff4f3ef','Value'),
            c.label('arrow','v','556 0 24 36',19,'fff4f3ef')],mode_actions,background=caption_background)
    x,y,width,height=mode_bounds
    c.children.append(ui.entry(f'Source {osc+1} type',selector,ui.obj(('version',1),('handleName','Data')),
        ' '.join(map(str,mode_bounds)),'Yes','Show','Always',remap=[('Data',f'Parameter {family}')]))
    slot=dict(index=family,x=x,y=y,w=width,h=height,style='source.mode',source=osc)
    if not osc3:
        slot['targets']=[b[k] for k in (f'oscillator{osc+1}',f'source{osc}.waveform',f'source{osc}.type')]
    c.slots.append(slot)
    if osc3:return

    if combined or paired:
        c.define(table_selector,[c.label('caption','TABLE','10 0 72 32',OSC_PICKER_LABEL_SIZE,'ffaeb0b7'),
            c.label('value',None,f'{OSC_TABLE_VALUE_X} 0 {table_width-OSC_TABLE_VALUE_X-32} 32',
                    OSC_TABLE_VALUE_SIZE,'fff4f3ef','Value'),
            c.label('arrow','v',f'{table_width-24} 0 20 32',OSC_PICKER_LABEL_SIZE,'fff4f3ef')],
            table_actions,background=caption_background)
    else:
        c.define(table_selector,[c.label('caption','WAVETABLE','12 0 140 36',14,'ffaeb0b7'),
            c.label('value',None,f'160 0 {table_width-204} 36',20,'fff4f3ef','Value'),
            c.label('arrow','v',f'{table_width-36} 0 24 36',19,'fff4f3ef')],table_actions,background=caption_background)
    table=b[f'wavetable{osc}.id']
    table_gate=f'RangedEnabling/2/7/8/Parameter {family}'
    if table_link is not None:set_source_link(c,osc,15,table_link,paired=paired)
    node=ui.entry(f'Source {osc+1} wavetable',table_selector,ui.obj(('version',1),('handleName','Data')),
        ' '.join(map(str,table_bounds)),'Yes','Show','Always',remap=[('Data',f'Parameter {table}')])
    mpc_extra_panels.when(node,table_gate,ui)
    c.children.append(node)
    x,y,w,h=table_bounds
    for selected in range(2,8):
        c.slots.append(dict(index=table,x=x,y=y,w=w,h=h,style='source.tableSelector',
                            source=osc,family=selected,caption='WAVETABLE'))


def build(c,*,native_tabs=False):
    if c.page['kind']=='oscCommon':
        build_common(c)
        return True
    if c.page['kind']!='sources':return False
    if native_tabs:c.page['native_source_viewport']=True
    combined=native_tabs and c.page['source_ids']==[2]
    paired=native_tabs and c.page['source_ids']==[0,1]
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
        osc3=native_tabs and osc==2
        coarse=b[f'oscillator{osc+1}Semitones']
        family=b[mpc_source_grid.mode_id(osc) if native_tabs else f'source{osc}.algorithm']
        mode_count=3 if osc3 else 8
        classic=mpc_source_grid.OSC3_CLASSIC if osc3 else 0
        waveform_min,waveform_max=(mpc_source_grid.OSC3_SLAVE,mpc_source_grid.OSC3_CLASSIC) if osc3 else (0,1)
        waveform_gate=f'RangedEnabling/{waveform_min}/{waveform_max}/{mode_count}/Parameter {family}'
        table_gate=None if osc3 else f'RangedEnabling/2/7/8/Parameter {family}'
        if combined:
            d.panel((24,80,824,OSC3_PANEL_BOTTOM),fill=OSC3_PANEL_COLOUR)
            plot_left,plot_top,plot_width,plot_height=OSC3_PLOT
            scope_top,scope_height=plot_top,plot_height
            grid_rows=(4,plot_height//2,plot_height-5)
            layouts={0:dict(width=plot_width,wave_step=OSC3_WAVE_STEP)}
        elif paired:
            panel_left=paired_panel_left(osc)
            d.panel((panel_left,80,panel_left+604,620),fill=OSC_PANEL_COLOUR)
            plot_left,plot_top,plot_width,plot_height=paired_plot(osc)
            scope_top,scope_height=plot_top,plot_height
            grid_rows=(4,plot_height//2,plot_height-5)
            layouts={0:dict(width=plot_width,wave_step=PAIRED_WAVE_STEP)}
        else:
            d.panel((24,88,1256,616),fill=OSC_PANEL_COLOUR)
            plot_left,plot_top,plot_height=PLOT_LEFT,PLOT_TOP,PLOT_HEIGHT
            scope_top,scope_height=SCOPE_TOP,SCOPE_HEIGHT
            grid_rows=(12,220,428)
        build_selectors(c,osc,combined,native_tabs,paired=paired)
        if native_tabs and not (combined or paired):
            geometry=source_plot_geometry(osc,0,fixed=True)
            layouts={geometry['columns']:geometry}
        elif not native_tabs:
            layouts={mpc_source_grid.plot_geometry(osc,selected)['columns']:mpc_source_grid.plot_geometry(osc,selected) for selected in range(8)}
        for columns,geometry in sorted(layouts.items()):
            width=geometry['width']
            scope_left=plot_left+(width-96*geometry['wave_step'])//2 if native_tabs else plot_left+4
            layout_gate=None if native_tabs else f'IndexedEnabling/{columns-1}/3/Parameter {b[f"source{osc}.ui.layout"]}'
            backdrop_name=f'Source {osc+1} waveform backdrop' if native_tabs else 'Source waveform backdrop'
            node=ui.entry(backdrop_name,backdrop(width,grid_rows),ui.obj(('version',1),('handleName','Data')),f'{plot_left} {plot_top} {width} {plot_height}','No','Show','Always',remap=[('Data','Parameter 0')])
            if layout_gate:mpc_extra_panels.when(node,layout_gate,ui)
            c.children.append(node)
            for point in mpc_native_curves.WAVEFORM_CELL_STARTS:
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
            captions=[] if combined or paired else [('Waveform caption','WAVEFORM PREVIEW',waveform_gate)]
            if not native_tabs:captions.append(('Reference wave caption','REFERENCE WAVE',table_gate))
            for name,text,gate in captions:
                caption=c.label(name,text,f'{PLOT_LEFT+12} {PLOT_TOP+CAPTION_TOP} {width-24} 24',14,'ffaeb0b7')
                if layout_gate:mpc_extra_panels.when(caption,layout_gate,ui)
                mpc_extra_panels.when(caption,gate,ui)
                c.children.append(caption)
            if native_tabs and not osc3:
                mpc_native_table_surface.build(c,osc,plot_left,scope_top,width,table_gate,
                    mpc_native_table_surface.editor_projection(osc),
                    name_prefix=f'Source {osc+1} ')
        control_layouts={}
        for selected in ((classic,) if osc3 else range(mode_count)):
            algorithm=0 if osc3 else selected
            control_layouts[selected]=(native_source_control_layout(osc,algorithm,compact=combined)
                                       if native_tabs else source_control_layout(osc,algorithm))
        bounds_by_mode={selected:source_control_bounds(osc,selected,controls,
            paired=paired,combined=combined,native=native_tabs)
            for selected,controls in control_layouts.items()}
        if native_tabs:
            # Keep the logical Q-Link slots independent of screen placement.
            # Native tabs can mount directly onto the sound parameters. Reuse
            # each control definition and only vary its placement or mode gate.
            placements={}
            for selected,controls in control_layouts.items():
                for control,bounds in zip(controls,bounds_by_mode[selected],strict=True):
                    param,title,style,x,y=control
                    slot=source_q_link(osc,x,y)
                    placements.setdefault((param,title,style,slot,bounds),[]).append(selected)
            for (param,title,style,slot,bounds),modes in placements.items():
                link=b.get(osc_link_id(osc,slot),b[param])
                set_source_link(c,osc,slot,link,paired=paired)
                for minimum,maximum in mode_ranges(modes):
                    node=c.control(b[param],*bounds,style,title,
                                   qlink=link if link!=b[param] else None,
                                   oscillator_dial=paired or combined)
                    if osc3:
                        mpc_osc_overview.mount_osc3_knob(c,node,b[param],title)
                        continue
                    if (minimum,maximum)!=(0,mode_count-1):
                        gate=(f'IndexedEnabling/{minimum}/{mode_count}/Parameter {family}' if minimum==maximum
                              else f'RangedEnabling/{minimum}/{maximum}/{mode_count}/Parameter {family}')
                        mpc_extra_panels.when(node,gate,ui)
                    c.children.append(node)
        else:
            for (xx,yy),targets in mpc_source_grid.shared_knobs(osc).items():
                identity=mpc_source_grid.shared_id(osc,xx,yy)
                caption=b[identity+'.caption']
                if any(target and target[0]=='wavetable2.sharpness' for target in targets):
                    # Keep the old shared binding for state and mask its OSC3
                    # interpolation modes from the single-root research skin.
                    modes=[mode for mode,target in enumerate(targets)
                           if target and target[0]!='wavetable2.sharpness']
                    gates=[f'RangedEnabling/{low}/{high}/{mode_count}/Parameter {family}'
                           for low,high in mode_ranges(modes)]
                else:
                    gates=[None if all(targets) else f'NonZero/Parameter {caption}']
                for gate in gates:
                    node=c.control(b[identity],xx,yy,CONTROL_WIDTH,CONTROL_HEIGHT,'sharedKnob',caption)
                    if gate:mpc_extra_panels.when(node,gate,ui)
                    c.children.append(node)
        for selected,controls in control_layouts.items():
            for control,bounds in zip(controls,bounds_by_mode[selected],strict=True):
                param,title,style,logical_x,logical_y=control
                if param=='wavetable2.sharpness':continue
                x,y,w,h=bounds
                slot=dict(index=b[param],x=x,y=y,w=w,h=h,style=style,source=osc,
                          caption=title,family=selected)
                if paired or combined:slot['oscillator_dial']=True
                if not native_tabs:
                    slot['component_index']=b[mpc_source_grid.shared_id(osc,logical_x,logical_y)]
                c.slots.append(slot)
                targets=[]
                if param==f'source{osc}.classic.shape':targets=[b[f'classic{osc}.shape']]
                elif param==f'source{osc}.classic.waveOrWidth':
                    width_keys=('pulseWidth','pulseWidth2') if osc3 else ('pulseWidth2' if osc==1 else 'pulseWidth',)
                    targets=[b[f'classic{osc}.id'],b[f'classic{osc}.blend'],*(b[key] for key in width_keys)]
                elif selected>=4:
                    legacy={f'wavetable{osc}.position':'index',f'grain{osc}.shift':'shift',f'grain{osc}.spread':'spread'}.get(param)
                    if legacy:targets=[b[f'source{osc}.grain.{legacy}']]
                if targets:c.slots[-1]['targets']=targets
        shape_bounds=bounds_by_mode[classic][0]
        for name,xx,yy in shape_icons(*shape_bounds,oscillator_dial=paired or combined,native_tabs=native_tabs):
            if native_tabs:
                kind,data='Path',mpc_classic_shape_icons.native_data(ui,name)
            else:
                kind,data='Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),
                                         ('image',f'classic-shape-{name}.png'))
            node=ui.entry('Classic '+name+' endpoint',kind,data,
                          f'{xx} {yy} {mpc_classic_shape_icons.ICON_WIDTH} {mpc_classic_shape_icons.ICON_HEIGHT}',
                          'No','Show','Always')
            mpc_extra_panels.when(node,f'IndexedEnabling/{classic}/{mode_count}/Parameter {family}',ui)
            c.children.append(node)
        if not native_tabs:
            c.mapping['Q-Link 13']=coarse
            if osc:c.mapping['Q-Link 14']=b['detuneCents' if osc==1 else 'oscillator3DetuneCents']
        set_source_link(c,osc,13+osc if native_tabs else 1,family,paired=paired)
    if combined:
        build_unison(c)
        build_noise_and_punch(c)
    elif c.page['mixer']:
        mpc_osc_overview.build(c,native_tables=native_tabs)
    if not native_tabs:
        unison=b['unison']
        c.children.append(c.control(unison,496,12,232,48,'unisonHeader','UNISON'))
        c.slots.append(dict(index=unison,x=496,y=12,w=232,h=48,style='unisonHeader',caption='UNISON'))
        c.mapping['Q-Link 8']=unison
    return True


def panel_control(c,key,title,link,x,y,w,h,*,style='sourceRow',osc2_modes=None,link_id=None):
    index=c.byid[key]
    qlink=c.byid[link_id] if link_id else None
    oscillator_dial=style=='sourceRow'
    node=c.control(index,x,y,w,h,style,title,flat_readout=c.page['kind']=='oscCommon',qlink=qlink,
                   oscillator_dial=oscillator_dial)
    if osc2_modes is not None:
        low,high=osc2_modes
        selector=f'Parameter {c.byid["source1.algorithm"]}'
        gate=(f'IndexedEnabling/{low}/8/{selector}' if low==high else
              f'RangedEnabling/{low}/{high}/8/{selector}')
        mpc_extra_panels.when(node,gate,c.ui)
    c.children.append(node)
    c.slots.append(dict(index=index,x=x,y=y,w=w,h=h,style=style,caption=title,osc2_modes=osc2_modes,
                        oscillator_dial=oscillator_dial))
    if link is not None:
        c.mapping[f'Q-Link {link}']=index if qlink is None else qlink


def build_common(c):
    c.draw.panel((24,90,704,412),radius=7)
    c.draw.panel((720,90,1256,412),radius=7)
    for left,title in ((24,'OSCILLATOR COMMON'),(720,'FM')):
        c.draw.text((left+16,105),title,font=c.font(22,True),fill='#f4f3ef')
    positions=row_bounds(36,656,144,130,2)+row_bounds(36,656,277,130,2)
    for (key,caption,link),bounds in zip(COMMON_CONTROLS,positions,strict=True):
        panel_control(c,key,caption,link,*bounds)
    fm_sync,=row_bounds(732,512,144,130,1)
    fm_amount,=row_bounds(732,512,150,126,1)
    fm_mode=(904,98,340,42)
    for modes,key,caption,link,style in FM_VARIANTS:
        if style=='sourceFMMode':
            bounds,caption=fm_mode,'Mode'
        elif key=='hyper1.sync':
            bounds=fm_sync
        else:
            bounds=fm_amount
        panel_control(c,key,caption,link,*bounds,style=style,
                      osc2_modes=modes,link_id=common_link_id(link))
    for (key,caption,link),bounds in zip(FM_DEPTHS,row_bounds(732,512,277,130,2),strict=True):
        panel_control(c,key,caption,link,*bounds)
    mpc_osc_overview.build_mixer(c,compact=True,section_gain=True,
                                 mode_links={3:c.byid[common_link_id(3)],5:c.byid[common_link_id(5)]})


def build_unison(c):
    c.draw.panel((840,80,1256,486),radius=7)
    c.draw.text((856,93),'UNISON',font=c.font(20,True),fill='#f4f3ef')
    positions=(row_bounds(852,392,124,116,2)+row_bounds(852,392,244,116,2)+
               row_bounds(852,392,364,116,1))
    for control,bounds in zip(UNISON_CONTROLS,positions,strict=True):
        panel_control(c,*control,*bounds)


def build_noise_and_punch(c):
    for left,right,title in ((24,824,'NOISE'),(840,1256,'PUNCH')):
        c.draw.panel((left,496,right,624),radius=6,fill='#292e36',outline='#626a77')
        c.draw.text((left+16,502),title,font=c.font(18,True),fill='#f4f3ef')
    for control,bounds in zip(NOISE_CONTROLS,row_bounds(36,776,522,100,2),strict=True):
        panel_control(c,*control,*bounds)
    panel_control(c,*PUNCH_CONTROL,*row_bounds(852,392,522,100,1)[0])


def render(c):
    if c.page['kind']=='oscCommon':
        mpc_osc_overview.render_mixer(c,compact=True,section_gain=True)
        return
    if c.page['kind']!='sources':return
    d=c.draw;im=c.image;b=c.byid;params=c.params
    native=c.page.get('native_source_viewport',False)
    combined=native and c.page['source_ids']==[2]
    paired=native and c.page['source_ids']==[0,1]
    for osc in c.page['source_ids']:
        osc3=native and osc==2
        mode_param=params[b[mpc_source_grid.mode_id(osc) if native else f'source{osc}.algorithm']]
        family=round(mode_param['default'])
        classic=mpc_source_grid.OSC3_CLASSIC if osc3 else 0
        waveform_visible=not osc3 or family!=mpc_source_grid.OSC3_OFF
        is_table=not osc3 and family>=2
        if combined or paired:
            left,top,width,height=OSC3_PLOT if combined else paired_plot(osc)
            d.rectangle((left,top,left+width-1,top+height-1),fill='#111317')
            for row in (4,height//2,height-5):
                d.line((left+4,top+row,left+width-4,top+row),fill='#2f3337')
            if is_table:
                mpc_native_table_surface.render(c,osc,left,top,width,mpc_native_table_surface.editor_projection(osc))
            elif waveform_visible:
                step=OSC3_WAVE_STEP if combined else PAIRED_WAVE_STEP
                scope_left=left+(width-96*step)//2
                for point in range(96):
                    c.line_preview(im,f'wave-source-{step}.png',scope_left+point*step,top,height,'wave',osc,point)
            for slot in c.page['slots']:
                style=slot['style']
                if (slot.get('source')!=osc or style not in ('source.mode','source.tableSelector')
                        or slot.get('family',family)!=family):
                    continue
                x,y,w,h=(slot[key] for key in ('x','y','w','h'))
                if style=='source.mode':
                    title,offset=f'OSC {osc+1}',OSC_MODE_VALUE_X
                    value_size=OSC_MODE_VALUE_SIZE if paired else OSC_LABEL_SIZE
                else:
                    title,offset,value_size='TABLE',OSC_TABLE_VALUE_X,OSC_TABLE_VALUE_SIZE
                bold=style=='source.mode'
                size=c.label_size(OSC_PICKER_LABEL_SIZE,76 if bold else 72,h,title,bold)
                d.text((x+10,y+h/2),title,font=c.font_exact(size,bold),fill='#f4f3ef' if bold else '#aeb0b7',anchor='lm')
                d.text((x+offset,y+h/2),c.value(params[slot['index']]),font=c.font(value_size),fill='#f4f3ef',anchor='lm')
                d.text((x+w-24,y+h/2),'v',font=c.font(OSC_PICKER_LABEL_SIZE),fill='#f4f3ef',anchor='lm')
            if family==classic:
                render_shape_icons(c,osc,classic)
            continue
        geometry=source_plot_geometry(osc,0 if osc3 else family,fixed=native);width=geometry['width']
        d.rectangle((PLOT_LEFT,PLOT_TOP,PLOT_LEFT+width-1,PLOT_TOP+PLOT_HEIGHT-1),fill='#111317')
        for row in (12,220,428):d.line((PLOT_LEFT+4,PLOT_TOP+row,PLOT_LEFT+width-4,PLOT_TOP+row),fill='#2f3337')
        d.text((40,110),f'OSC {osc+1}',font=c.font(20,True),fill='#f4f3ef',anchor='lm');d.text((160,110),'TYPE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((248,110),c.value(mode_param),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((584,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if is_table:
            d.text((660,110),'WAVETABLE',font=c.font(14),fill='#aeb0b7',anchor='lm');d.text((808,110),c.value(params[b[f'wavetable{osc}.id']]),font=c.font(20),fill='#f4f3ef',anchor='lm');d.text((1204,110),'v',font=c.font(19),fill='#f4f3ef',anchor='lm')
        if is_table and native:
            mpc_native_table_surface.render(c,osc,PLOT_LEFT,SCOPE_TOP,width,mpc_native_table_surface.editor_projection(osc))
        elif waveform_visible:
            step=geometry['wave_step']
            scope_left=PLOT_LEFT+(width-96*step)//2 if native else SCOPE_LEFT
            for point in range(96):c.line_preview(im,f'wave-source-{step}.png',scope_left+point*step,SCOPE_TOP,SCOPE_HEIGHT,'wave',osc,point)
            d.text((PLOT_LEFT+12,PLOT_TOP+CAPTION_TOP+8),'REFERENCE WAVE' if is_table else 'WAVEFORM PREVIEW',font=c.font(14),fill='#aeb0b7')
        if family==classic:render_shape_icons(c,osc,classic)
    if c.page['mixer']:
        mpc_osc_overview.render(c)


def render_shape_icons(c,osc,classic):
    shape=next(slot for slot in c.page['slots'] if slot.get('source')==osc and
               slot.get('family')==classic and slot['style']=='classicShape')
    bounds=(shape[key] for key in ('x','y','w','h'))
    for name,x,y in shape_icons(*bounds,oscillator_dial=shape.get('oscillator_dial',False),
                               native_tabs=c.page.get('native_source_viewport',False)):
        c.paste(c.image,f'classic-shape-{name}.png',x,y)


def shape_icons(x, y, width, height, *, oscillator_dial=False, native_tabs=False):
    dial_y, diameter, *_ = classic_shape_geometry(width, height, oscillator_dial=oscillator_dial,
                                                native_tabs=native_tabs)
    return mpc_classic_shape_icons.positions(x + (width - diameter) // 2, y + dial_y, diameter)
