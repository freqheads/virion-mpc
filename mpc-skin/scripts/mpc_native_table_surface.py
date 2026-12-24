"""Native wavetable stacks shared by the source editors and overview."""
from dataclasses import dataclass, replace

import mpc_extra_panels
import mpc_graphics as graphics
import mpc_native_curves

TABLE_REFERENCE_COMPONENT = 'NativeWavetableReferenceSlices'
TABLE_COMPONENT = 'NativeWavetableSurface'
TABLE_PERIODS = 2
TABLE_GUIDE_COLOUR = 'ff343c49'
TABLE_COLOURS = ('ff566172', 'ff5a6576', 'ff5f697b', 'ff646e80', 'ff697286',
                 'ff6e778a', 'ff737c90', 'ff788195', 'ff7d8599', 'ff818a9e',
                 'ff868ea2', 'ff8b93a6', 'ff9098ab', 'ff959caf', 'ff9aa1b3',
                 'ff9fa7b7', 'ffa3adbc')
ACTIVE_COLOUR = 'ffff304a'
FOCUS_DEPTHS = tuple(layer/(graphics.NATIVE_TABLE_REFERENCE_LAYERS-1)
                     for layer in range(graphics.NATIVE_TABLE_REFERENCE_LAYERS))


def focus_depth(position):
    # Match the focus selector sent by the plugin. Only x uses these layouts;
    # the samples and their vertical projection use the continuous position.
    intervals=len(FOCUS_DEPTHS)-1
    return FOCUS_DEPTHS[int(position*intervals+.5)]


@dataclass(frozen=True)
class Projection:
    suffix: str
    height: int
    step: int
    rear_width: int
    rear_offset: int
    active_stride: int
    caption_size: int

    @property
    def period_width(self):
        return (graphics.NATIVE_TABLE_POINTS-1)*self.step

    @property
    def span(self):
        return 1+TABLE_PERIODS*self.period_width

    @property
    def active_intervals(self):
        return (graphics.NATIVE_TABLE_POINTS-1)//self.active_stride

    def geometry(self, depth, intervals):
        left=round(self.rear_offset*(1-depth))
        average=(self.rear_width+(self.period_width-self.rear_width)*depth)/intervals
        steps=tuple(round((cell+1)*average)-round(cell*average) for cell in range(intervals//3))
        return left,steps

    def guides(self):
        for tick in range(2*TABLE_PERIODS+1):
            yield sorted(((self.rear_offset+tick*self.rear_width//2,.76),
                          (tick*self.period_width//2,.24)))


DETAIL=Projection('',416,15,264,144,2,18)
OVERVIEW=Projection('Overview',316,8,144,72,4,16)
MAIN_OVERVIEW=replace(OVERVIEW,height=144)


def overview_projection(height):
    if height==MAIN_OVERVIEW.height:return MAIN_OVERVIEW
    if height==OVERVIEW.height:return OVERVIEW
    raise ValueError(f'Unexpected wavetable overview height: {height}')


def _trace(projection,layer,focus_depth):
    reference=layer is not None
    stride=1 if reference else projection.active_stride
    count=graphics.NATIVE_TABLE_REFERENCE_POINTS if reference else graphics.NATIVE_TABLE_POINTS
    points=range(0,count,stride)
    depth=layer/(graphics.NATIVE_TABLE_REFERENCE_LAYERS-1) if reference else focus_depth
    left,steps=projection.geometry(depth,len(points)-1)
    return points,left,steps,TABLE_COLOURS[layer] if reference else ACTIVE_COLOUR


def _sample_key(osc,layer,point):
    if layer is not None:return graphics.native_table_reference_key(osc,layer,point)
    return graphics.native_table_key(osc,graphics.NATIVE_TABLE_LAYERS,point)


def build(c,osc,left,top,width,mode_gate,projection):
    ui=c.ui
    suffix=projection.suffix
    height=projection.height
    prefix=f'Overview source {osc+1} ' if suffix else ''
    plot_left=left+(width-projection.span)//2
    root_bounds=f'{plot_left} {top} {projection.span} {height}'
    bounds=f'0 0 {projection.span} {height}'
    available=c.byid[graphics.native_table_available_key(osc)]
    single=c.byid[graphics.native_table_single_key(osc)]
    focus=c.byid[graphics.native_table_focus_depth_key(osc)]
    visible=[mode_gate,f'IndexedEnabling/1/2/Parameter {available}']
    multiple=f'IndexedEnabling/0/2/Parameter {single}'
    one_frame=f'IndexedEnabling/1/2/Parameter {single}'

    def define_group(key,nodes):
        c.definitions.append(ui.obj(('key',key),('value',
            ui.component_definition([],nodes,'00000000',ignore_mouse=True))))

    def group_entry(name,key,area,gates):
        return ui.entry(name,key,ui.obj(('version',1),('handleName','Data')),
            area,'No','Show','Always',remap=[('Data',mpc_native_curves.FIXED_TIME)],invalidating=gates)

    focus_cells={}

    def curve_slice(layer,focus_depth=None):
        points,left,steps,colour=_trace(projection,layer,focus_depth)
        period_width=3*sum(steps)
        first_period=[];second_period=[]
        for cell,step in enumerate(steps):
            start=3*cell
            levels=[c.byid[_sample_key(osc,layer,i)] for i in points[start:start+4]]
            name=f'Wavetable {"active" if layer is None else layer} slice {points[start]}'
            cell_shape=(cell,step)
            key=focus_cells.get(cell_shape) if layer is None else None
            if key is None:
                first_period.append(mpc_native_curves.cell(ui,c.definitions,name,left,0,step,height,
                    levels,c.byid[graphics.TIME_KEY],colour,line_width=4 if layer is None else 2))
                key=next(value for field,value in c.definitions[-1] if field=='key')
                if layer is None:focus_cells[cell_shape]=key
            else:
                first_period.append(mpc_native_curves.place_cell(ui,name,key,left,0,step,height))
            second_period.append(mpc_native_curves.place_cell(ui,name,key,left+period_width,0,step,height))
            left+=3*step
        return first_period+second_period

    plot=[]
    for index,((guide_left,level1),(guide_right,level2)) in enumerate(projection.guides()):
        name=f'Wavetable phase guide {index}'
        if guide_left==guide_right:
            ys=[round(mpc_native_curves.native_y(level,height)) for level in (level1,level2)]
            guide=ui.entry(name,'Separator',
                ui.obj(('version',1),('colour',TABLE_GUIDE_COLOUR),('separatorType',0)),
                f'{guide_left} {min(ys)} 1 {abs(ys[1]-ys[0])+1}','No','Show','Always')
        else:
            levels=[mpc_native_curves.fixed(level1+(level2-level1)*third/3) for third in range(4)]
            guide=mpc_native_curves.cell(ui,c.definitions,name,guide_left,0,
                (guide_right-guide_left)//3,height,levels,c.byid[graphics.TIME_KEY],TABLE_GUIDE_COLOUR,line_width=1)
        mpc_extra_panels.when(guide,multiple,ui)
        plot.append(guide)
    reference_key=f'{TABLE_REFERENCE_COMPONENT}{suffix}{osc}'
    define_group(reference_key,[entry for layer in range(graphics.NATIVE_TABLE_REFERENCE_LAYERS) for entry in curve_slice(layer)])
    plot.append(group_entry('Wavetable reference slices',reference_key,bounds,[multiple]))
    for index,depth in enumerate(FOCUS_DEPTHS):
        active_key=f'NativeWavetableFocus{suffix}{osc}_{index}'
        define_group(active_key,curve_slice(None,depth))
        plot.append(group_entry(f'Wavetable focus {index}',active_key,bounds,
            [f'IndexedEnabling/{index}/{len(FOCUS_DEPTHS)}/Parameter {focus}']))
    caption=c.label('One wavetable frame','ONE FRAME',f'0 {height-24} 168 24',14,'ffaeb0b7')
    mpc_extra_panels.when(caption,one_frame,ui)
    plot.extend([caption,c.graph_shield('Read-only wavetable surface',bounds)])
    surface_key=f'{TABLE_COMPONENT}{suffix}{osc}'
    define_group(surface_key,plot)
    surface_name=f'{prefix}wavetable surface' if prefix else 'Wavetable surface'
    unavailable_name=f'{prefix}wavetable unavailable' if prefix else 'Wavetable unavailable'
    c.children.append(group_entry(surface_name,surface_key,root_bounds,visible))
    unavailable=c.label(unavailable_name,'WAVETABLE UNAVAILABLE',
        f'{left} {top+(height-36)//2} {width} 36',projection.caption_size,'ffaeb0b7',
        align='horizontallyCentred verticallyCentred')
    mpc_extra_panels.when(unavailable,mode_gate,ui)
    mpc_extra_panels.when(unavailable,f'IndexedEnabling/0/2/Parameter {available}',ui)
    c.children.append(unavailable)


def render(c,osc,left,top,width,projection):
    draw=c.draw
    height=projection.height
    available=c.params[c.byid[graphics.native_table_available_key(osc)]]['default']
    if available<.5:
        draw.text((left+width/2,top+height/2),'WAVETABLE UNAVAILABLE',
                  font=c.font(projection.caption_size),fill='#aeb0b7',anchor='mm')
        return
    plot_left=left+(width-projection.span)//2
    single=c.params[c.byid[graphics.native_table_single_key(osc)]]['default']>=.5
    if single:
        draw.text((plot_left,top+height-24),'ONE FRAME',font=c.font(14),fill='#aeb0b7')
    else:
        for guide in projection.guides():
            draw.line([(plot_left+x,top+mpc_native_curves.native_y(level,height))
                       for x,level in guide],fill='#'+TABLE_GUIDE_COLOUR[2:])
    focus=c.params[c.byid[graphics.native_table_focus_depth_key(osc)]]['default']
    layers=(None,) if single else (*range(graphics.NATIVE_TABLE_REFERENCE_LAYERS),None)
    for layer in layers:
        samples,x,steps,colour=_trace(projection,layer,focus)
        offsets=[0]
        for step in steps:
            for _ in range(3):offsets.append(offsets[-1]+step)
        levels=[c.params[c.byid[_sample_key(osc,layer,index)]]['default'] for index in samples]
        points=[(plot_left+x+period*offsets[-1]+offset,
                 top+mpc_native_curves.native_y(level,height))
                for period in range(TABLE_PERIODS) for offset,level in zip(offsets,levels)]
        draw.line(points,fill='#'+colour[2:],width=4 if layer is None else 2)
