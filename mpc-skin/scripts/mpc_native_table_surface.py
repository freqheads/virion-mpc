"""Native perspective curves shared by the source editors and OSC Mix."""
from dataclasses import dataclass
from itertools import accumulate

import mpc_extra_panels
import mpc_graphics as graphics
import mpc_native_curves

TABLE_REFERENCE_COMPONENT = 'NativeWavetableReferenceSlices'
TABLE_GUIDE_COMPONENT = 'NativeWavetableGuide'
TABLE_COMPONENT = 'NativeWavetableSurface'
TABLE_PERIODS = 2
TABLE_GUIDE_COLOUR = 'ff343c49'
TABLE_COLOURS = ('ff566172', 'ff606c7f', 'ff6a7689', 'ff737f92', 'ff7c889a',
                 'ff8591a2', 'ff8f9aab', 'ff99a4b3', 'ffa3adbc', 'ffff304a')


@dataclass(frozen=True)
class Projection:
    suffix: str
    height: int
    front_step: int
    rear_step: int
    rear_offset: int
    point_stride: int
    reference_layers: tuple[int, ...]
    caption_size: int

    @property
    def intervals(self):
        return (graphics.NATIVE_TABLE_POINTS-1)//self.point_stride

    @property
    def span(self):
        return 1+TABLE_PERIODS*self.intervals*self.front_step

    def depth_geometry(self,depth):
        intervals=graphics.NATIVE_TABLE_LAYERS-1
        x=self.rear_offset*(intervals-depth)//intervals
        # Alternate integer cell widths where a depth projects onto half-pixel
        # spacing. The left and right edges still advance evenly with depth.
        doubled_step=2*self.rear_step+2*(self.front_step-self.rear_step)*depth//intervals
        step,half=divmod(doubled_step,2)
        return x,tuple(step+half*(cell%2) for cell in range(self.intervals//3))

    def guides(self):
        """Draw the depth axis at each half-cycle boundary."""
        rear_x,rear_steps=self.depth_geometry(0)
        front_x,front_steps=self.depth_geometry(graphics.NATIVE_TABLE_LAYERS-1)
        for half_cycle in range(2*TABLE_PERIODS+1):
            yield sorted(((rear_x+half_cycle*3*sum(rear_steps)//2,.76),
                          (front_x+half_cycle*3*sum(front_steps)//2,.24)))


DETAIL=Projection('',416,15,11,144,1,tuple(range(graphics.NATIVE_TABLE_LAYERS)),18)
OVERVIEW=Projection('Overview',316,16,12,72,2,tuple(range(0,graphics.NATIVE_TABLE_LAYERS,2)),16)


def build(c,osc,left,top,width,mode_gate,projection):
    ui=c.ui
    active=graphics.NATIVE_TABLE_LAYERS
    height=projection.height
    stride=projection.point_stride
    suffix=projection.suffix
    prefix=f'Overview source {osc+1} ' if suffix else ''
    plot_left=left+(width-projection.span)//2
    root_bounds=f'{plot_left} {top} {projection.span} {height}'
    bounds=f'0 0 {projection.span} {height}'
    available=c.byid[graphics.native_table_available_key(osc)]
    single=c.byid[graphics.native_table_single_key(osc)]
    position=c.byid[f'wavetable{osc}.position']
    visible=[mode_gate,f'IndexedEnabling/1/2/Parameter {available}']
    multiple=f'IndexedEnabling/0/2/Parameter {single}'
    one_frame=f'IndexedEnabling/1/2/Parameter {single}'
    plot=[]

    def define_group(key,nodes):
        c.definitions.append(ui.obj(('key',key),('value',
            ui.component_definition([],nodes,'00000000',ignore_mouse=True))))

    def group_entry(name,key,area,gates):
        return ui.entry(name,key,ui.obj(('version',1),('handleName','Data')),
            area,'No','Show','Always',remap=[('Data',mpc_native_curves.FIXED_TIME)],invalidating=gates)

    # MPC builds the Envelope handles reliably from direct Parameter IDs.
    # Reuse each cell's native definition in both periods; bind its levels
    # once to this oscillator's display parameters.
    active_cells={}
    def curve_slice(depth,layer):
        x,steps=projection.depth_geometry(depth)
        focused=layer==active
        offsets=tuple(accumulate((3*step for step in steps),initial=0))
        first_period=[];second_period=[]
        for cell,step in enumerate(steps):
            point=3*cell
            levels=[c.byid[graphics.native_table_key(osc,layer,i*stride)] for i in range(point,point+4)]
            name=f'Wavetable {"active" if focused else layer} slice {point}'
            left=x+offsets[cell]
            key=active_cells.get((point,step)) if focused else None
            if key is None:
                first=mpc_native_curves.cell(ui,c.definitions,name,left,0,step,height,
                    levels,c.byid[graphics.TIME_KEY],TABLE_COLOURS[layer],line_width=4 if focused else 2)
                key=next(value for field,value in c.definitions[-1] if field=='key')
                if focused:active_cells[point,step]=key
            else:
                first=mpc_native_curves.place_cell(ui,name,key,left,0,step,height)
            first_period.append(first)
            second_period.append(mpc_native_curves.place_cell(ui,name,key,left+offsets[-1],0,step,height))
        return first_period+second_period

    guide_key=f'{TABLE_GUIDE_COMPONENT}{suffix}'
    if not any(('key',guide_key) in definition for definition in c.definitions):
        guides=[]
        for index,((guide_left,level1),(right,level2)) in enumerate(projection.guides()):
            name=f'Wavetable phase guide {index}'
            if guide_left==right:
                ys=[round(mpc_native_curves.native_y(level,height)) for level in (level1,level2)]
                guides.append(ui.entry(name,'Separator',
                    ui.obj(('version',1),('colour',TABLE_GUIDE_COLOUR),('separatorType',0)),
                    f'{guide_left} {min(ys)} 1 {abs(ys[1]-ys[0])+1}','No','Show','Always'))
            else:
                levels=[mpc_native_curves.fixed(level1+(level2-level1)*third/3) for third in range(4)]
                guides.append(mpc_native_curves.cell(ui,c.definitions,name,guide_left,0,
                    (right-guide_left)//3,height,levels,c.byid[graphics.TIME_KEY],
                    TABLE_GUIDE_COLOUR,line_width=1))
        define_group(guide_key,guides)
    plot.append(group_entry('Wavetable phase guides',guide_key,bounds,[multiple]))
    reference_key=f'{TABLE_REFERENCE_COMPONENT}{suffix}{osc}'
    define_group(reference_key,[entry for depth in projection.reference_layers for entry in curve_slice(depth,depth)])
    plot.append(group_entry('Wavetable reference slices',reference_key,bounds,[multiple]))
    for depth in range(active):
        active_key=f'NativeWavetableActiveDepth{suffix}{osc}_{depth}'
        define_group(active_key,curve_slice(depth,active))
        plot.append(group_entry(f'Wavetable active depth {depth}',active_key,bounds,
            [multiple,f'IndexedEnabling/{depth}/{active}/Parameter {position}']))
    plot.append(group_entry('Wavetable one-frame trace',f'NativeWavetableActiveDepth{suffix}{osc}_{active//2}',bounds,[one_frame]))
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
    active=graphics.NATIVE_TABLE_LAYERS
    single=c.params[c.byid[graphics.native_table_single_key(osc)]]['default']>=.5
    position=c.norm(c.params[c.byid[f'wavetable{osc}.position']])
    selected_depth=min(active-1,max(0,int(position*(active-1)+.5)))
    if single:
        draw.text((plot_left,top+height-24),'ONE FRAME',font=c.font(14),fill='#aeb0b7')
        selected_depth=active//2
    else:
        for guide in projection.guides():
            draw.line([(plot_left+x,top+mpc_native_curves.native_y(level,height))
                       for x,level in guide],fill='#'+TABLE_GUIDE_COLOUR[2:])
    layers=(active,) if single else (*projection.reference_layers,active)
    for layer in layers:
        x,steps=projection.depth_geometry(selected_depth if layer==active else layer)
        offsets=tuple(accumulate((step for step in steps for _ in range(3)),initial=0))
        period_width=offsets[-1]
        points=[]
        for period in range(TABLE_PERIODS):
            for point,offset in enumerate(offsets):
                index=c.byid[graphics.native_table_key(osc,layer,point*projection.point_stride)]
                value=c.params[index]['default']
                points.append((plot_left+x+period*period_width+offset,
                               top+mpc_native_curves.native_y(value,height)))
        draw.line(points,fill='#'+TABLE_COLOURS[layer][2:],
                  width=4 if layer==active else 2)
