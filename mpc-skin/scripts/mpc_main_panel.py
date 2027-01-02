"""Native Main-page oscillator, filter, envelope and TI Soft Knob sections."""
import mpc_extra_panels
import mpc_browser_preview
import mpc_filter_panels
import mpc_graphics as graphics
import mpc_native_curves
import mpc_osc_overview
from mpc_parameter_catalog import ENVELOPE_SLOPES


FILTER_POINTS = range(0, graphics.FILTER_POINTS + 1, 12)
PANEL_Y = 382
PANEL_BOTTOM = 623
PLOT_WIDTH = 241
PLOT_HEIGHT = 58
FILTER_LINE_WIDTH = 2
PLOT_Y = PANEL_Y + 32
FILTER_X = (416, 686)
FILTER_TYPE_RIGHT = 252
FILTER_TYPE_WIDTH = 127
FILTER_TYPE_SIZE = 16
KNOB_LABEL_HEIGHT = 32
KNOB_LABEL_SIZE = 26
KNOB_VALUE_GAP = 2
KNOB_VALUE_HEIGHT = 30
KNOB_VALUE_SIZE = 26
FILTER_KNOB_DIAMETER = 80
FILTER_KNOB_VALUE_Y = KNOB_LABEL_HEIGHT + FILTER_KNOB_DIAMETER + KNOB_VALUE_GAP
FILTER_CONTROL_Y = PLOT_Y + PLOT_HEIGHT + 2
FILTER_CONTROL_WIDTH = 130
FILTER_CONTROL_HEIGHT = FILTER_KNOB_VALUE_Y + KNOB_VALUE_HEIGHT
ENV_X = 956
ENV_WIDTH = 300
ENV_PANEL_STEP = 122
ENV_PLOT_INSET = 38
ENV_PLOT_HEIGHT = 70
SOFT_X = 24
SOFT_WIDTH = 382
SOFT_LABEL_WIDTH = 120
SOFT_KNOB_DIAMETER = 104
SOFT_VALUE_Y = PANEL_BOTTOM - KNOB_VALUE_HEIGHT - 16
SOFT_DIAL_Y = SOFT_VALUE_Y - SOFT_KNOB_DIAMETER - 6
SOFT_NAME_Y = SOFT_DIAL_Y - KNOB_LABEL_HEIGHT - 12
SOFT_NAME_SIZE = 20
SUSTAIN_PREVIEW_COLOUR = '#ff9aab'


def soft_knob_x(slot):
    return SOFT_X+(SOFT_WIDTH-3*SOFT_LABEL_WIDTH)//2+SOFT_LABEL_WIDTH*slot


def envelope_preview_points(bounds, stages, slope=64):
    """Draw the sustain and fade levels over an illustrative time scale."""
    left,top,width,height=bounds
    attack,decay,sustain,release=stages
    endpoint=(sustain * (slope / 64) if slope < 64 else
              sustain + (1 - sustain) * ((slope - 64) / 63))
    durations=(max(.04,attack),max(.04,decay),.5,max(.04,release))
    levels=(0,1,sustain,endpoint,0)
    positions=[0]
    for duration in durations:positions.append(positions[-1]+duration)
    return [(left+2+round((width-4)*time/positions[-1]),
             top+height-3-round(level*(height-6))) for time,level in zip(positions,levels)]


def envelope_preview_trace(points):
    """Draw a straight Attack and Fade with native quadratic Decay and Release."""
    def decay_arc(start, end):
        for sample in range(1,17):
            t=sample/16
            yield (start[0]+(end[0]-start[0])*t*t,
                   end[1]+(start[1]-end[1])*(1-t)*(1-t))

    start,peak,sustain,fade,end=points
    return [start,peak,*decay_arc(peak,sustain),fade,*decay_arc(fade,end)]


def envelope_data(ui, handles, *, read_only=False):
    # Use the native fade stage to connect sustain to release. Pitch inserts
    # a separate hold at the final pitch level before it draws the release.
    return ui.obj(
        ('version', 1), ('envelopeType', 'ADSFR'),
        ('envelopeStyle', 'WithoutHeader'), ('envelopeName', ''),
        ('backgroundColour', 'ff111213'), ('scaleColour', '00000000'),
        ('lineColour', 'ffed2443'), ('fillColour', '35ed2443'), ('highlightColour', 'ffffffff'),
        ('lineWidth', 2 if read_only else 5), ('handleWidth', 1 if read_only else 24),
        ('handleHeight', 1 if read_only else 24), ('handleShape', 'Circle'),
        ('handleLineWidth', 0 if read_only else 2), ('handleLineColour', 'ffffffff'),
        ('handleFillColour', '00000000' if read_only else 'ff212225'),
        ('handleTextColour', '00000000' if read_only else 'ffffffff'),
        ('handleLineWidthOnPressed', 2), ('handleLineColourOnPressed', 'ffffffff'),
        ('handleFillColourOnPressed', 'ffed2443'), ('handleTextColourOnPressed', 'ffffffff'),
        ('handleArrowLineColourOnPressed', 'ffffffff'), ('handleArrowFillColourOnPressed', 'ffed2443'),
        ('attackHandle',handles['attack']), ('decayHandle',handles['decay']),
        ('sustainHandle',handles['sustain']), ('fadeHandle',handles['fade']),
        ('releaseHandle',handles['release']),
        ('attackShapeHandle',mpc_native_curves.fixed(.5)),
        ('decayShapeHandle','Invalid'), ('releaseShapeHandle','Invalid'),
        ('forceHideShapeHandles',True), ('forceCurveShape',.5), ('curveType','Quadratic'))


def envelope_component(ui,definitions,byid,prefix,title,bounds,*,read_only=False):
    """Mount a shared native envelope bound to the bipolar sustain slope."""
    _,_,width,height=map(int,bounds.split())
    stages=('attack','decay','sustain','fade','release')
    key=f'SharedADSREnvelope_{int(read_only)}_Fade'
    handles={stage:'Envelope'+stage.title() for stage in stages}
    if not any(next(value for field,value in item if field=='key')==key for item in definitions):
        data=envelope_data(ui,handles,read_only=read_only)
        # Keep the native drawing mounted throughout the entire slope range.
        node=ui.entry('Shared envelope','Envelope',data,f'0 0 {width} {height}','No','Show','Always')
        area=next(value for field,value in node if field=='bounds')
        area[:]=ui.Obj([(field,'Relative' if field=='boundsType' else value)
                       for field,value in area if field!='bounds']+
                      [('relativeBounds','0, 0, parent.width, parent.height')])
        definitions.append(ui.obj(('key',key),('value',ui.component_definition([], [node], '00000000',ignore_mouse=read_only))))
    remap=[('Data',mpc_native_curves.FIXED_TIME)]
    for stage in stages:
        identity=ENVELOPE_SLOPES[prefix] if stage=='fade' else f'{prefix}.{stage}'
        remap.append((handles[stage],f'Parameter {byid[identity]}'))
    return ui.entry(title,key,ui.obj(('version',1),('handleName','Data')),bounds,'No','Show','Always',remap=remap)


def build(c, *, native_tabs):
    b = c.byid
    ui = c.ui
    d = c.draw
    start = len(c.children)
    mpc_osc_overview.build(c, native_tables=True)

    def panel(x, width, title):
        d.panel((x, PANEL_Y, x + width, PANEL_BOTTOM), radius=6)
        d.text((x + 12, PANEL_Y + 16), title, font=c.font(22, True), fill='#f4f3ef', anchor='lm')

    panel(SOFT_X, SOFT_WIDTH, 'SOFT KNOBS')
    first_soft_qlink = 1 if native_tabs else 9
    soft_dials = []
    for slot in range(3):
        dial = b[f'ui.qlink.{8 + slot}']
        caption = b[f'ui.qlink.{slot}']
        key = f'TISoftKnob{slot}'
        # Reuse the old page-proxy handles for the dial, caption and readout.
        x = soft_knob_x(slot)
        d.rounded_rectangle((x + 1, SOFT_NAME_Y, x + SOFT_LABEL_WIDTH - 2, SOFT_NAME_Y + KNOB_LABEL_HEIGHT - 1),
                            radius=3, fill='#2b2d32')
        caption_style=dict(kind='Value',align='horizontallyCentred verticallyCentred')
        c.children.append(c.label(f'Soft Knob {slot + 1} label', None,
                                  f'{x} {SOFT_NAME_Y} {SOFT_LABEL_WIDTH} {KNOB_LABEL_HEIGHT}',
                                  SOFT_NAME_SIZE, 'fff4f3ef', value_parameter=caption, **caption_style))
        rotary = ui.entry('Soft knob', 'Knob', ui.knob_filmstrip_data('knob-112-uni.png', 127),
                          f'{(SOFT_LABEL_WIDTH-SOFT_KNOB_DIAMETER)//2} 0 {SOFT_KNOB_DIAMETER} {SOFT_KNOB_DIAMETER}',
                          'No', 'Show', 'Always')
        readout = c.label(f'Soft Knob {slot + 1} value', None,
                          f'{x} {SOFT_VALUE_Y} {SOFT_LABEL_WIDTH} {KNOB_VALUE_HEIGHT}', KNOB_VALUE_SIZE,
                          'fff4f3ef', value_parameter=b[f'ui.qlink.{4 + slot}'], **caption_style)
        c.define(key, [rotary], ui.control_actions('knob overlay'))
        c.children.append(readout)
        dial_entry = ui.entry(f'Soft Knob {slot + 1}', key, ui.obj(('version', 1), ('handleName', 'Data')),
            f'{x} {SOFT_DIAL_Y} {SOFT_LABEL_WIDTH} {SOFT_KNOB_DIAMETER}',
            'Yes', 'Hide', 'Always', remap=[('Data', f'Parameter {dial}')])
        c.children.append(dial_entry)
        soft_dials.append(dial_entry)
        c.mapping[f'Q-Link {first_soft_qlink + slot}'] = dial

    for f, x in enumerate(FILTER_X):
        panel(x, 260, f'FILTER {f + 1}')
        mode = b[f'filter{f + 1}Mode']
        c.children.append(c.label(f'Filter {f + 1} type', None,
            f'{x + FILTER_TYPE_RIGHT - FILTER_TYPE_WIDTH} {PANEL_Y} {FILTER_TYPE_WIDTH} 32',
            FILTER_TYPE_SIZE, 'ffaeb0b7', kind='Value', align='right verticallyCentred', value_parameter=mode))
        graph_x = x + 10
        d.rounded_rectangle((graph_x, PLOT_Y, graph_x + PLOT_WIDTH, PLOT_Y + PLOT_HEIGHT),
                            radius=3, fill='#18191d')
        visible_height = mpc_filter_panels.response_viewport_height(PLOT_HEIGHT, FILTER_LINE_WIDTH)
        for layer, bank in enumerate((None, 0, 1)):
            curves = []
            for point in FILTER_POINTS[::3][:-1]:
                # Same visible snapshot bank as the large Filters page.
                levels = [b[graphics.native_filter_preview_key(bank, f, p)] if bank is not None else
                          b[graphics.key(0, 'filter', f, p) if p < graphics.FILTER_POINTS else
                            graphics.end_key('filter', f)]
                          for p in range(point, point + 37, 12)]
                colour = 'ff' + mpc_filter_panels.RESPONSE_COLOURS[f][1:]
                curves.append(mpc_native_curves.cell(ui, c.definitions, f'Main Filter {f + 1} curve {point}',
                    point * 5 // 6, 0, 10, PLOT_HEIGHT, levels, b[graphics.TIME_KEY], colour,
                    line_width=FILTER_LINE_WIDTH))
            key = f'MainFilterResponse{f}_{layer}'
            available = b[f'visual.filter{f}.available']
            c.definitions.append(ui.obj(('key', key), ('value',
                ui.component_definition([], curves, '00000000', ignore_mouse=True))))
            c.children.append(ui.entry(f'Main Filter {f + 1} response', key, ui.obj(('version', 1), ('handleName', 'Data')),
                f'{graph_x} {PLOT_Y} {PLOT_WIDTH} {visible_height}', 'No', 'Show', 'Always',
                invalidating=[f'IndexedEnabling/1/2/Parameter {available}',
                              f'IndexedEnabling/{layer}/3/Parameter {b["visual.filter.frame"]}']))
        for col, (identity, title) in enumerate((
            ('cutoff2Hz' if f else 'cutoffHz', 'CUTOFF'),
            ('resonance2Q' if f else 'resonanceQ', 'RES'),
        )):
            index = b[identity]
            xx = x + FILTER_CONTROL_WIDTH * col
            bounds = (xx, FILTER_CONTROL_Y, FILTER_CONTROL_WIDTH, FILTER_CONTROL_HEIGHT)
            if f and col == 0:
                proxy = b['ui.filter2.cutoffOrOffset']
                caption = b['ui.filter2.cutoffOrOffset.caption']
                c.children.append(c.control(proxy, *bounds, 'mainCompactShared', caption))
                for target, title, linked in ((index, 'CUTOFF', 0), (b['filter1.graph.offset'], 'OFFSET', 1)):
                    c.slots.append(dict(index=target, x=xx, y=FILTER_CONTROL_Y,
                                        w=FILTER_CONTROL_WIDTH, h=FILTER_CONTROL_HEIGHT, style='mainCompact',
                                        caption=title, link_state=linked, component_index=proxy))
                index = proxy
            else:
                c.children.append(c.control(index, *bounds, 'mainCompact', title))
                c.slots.append(dict(index=index, x=xx, y=FILTER_CONTROL_Y,
                                    w=FILTER_CONTROL_WIDTH, h=FILTER_CONTROL_HEIGHT, style='mainCompact', caption=title))
            c.mapping[f'Q-Link {13 + 2 * f + col}'] = index

    for row, (prefix, title) in enumerate((('amplitude', 'AMP ENVELOPE'), ('filterEnvelope', 'FILTER ENVELOPE'))):
        top = PANEL_Y + ENV_PANEL_STEP * row
        d.panel((ENV_X, top, ENV_X + ENV_WIDTH, top + ENV_PANEL_STEP - 6), radius=6)
        d.text((ENV_X + 12, top + 16), title, font=c.font(21, True), fill='#f4f3ef', anchor='lm')
        bounds = f'{ENV_X + 10} {top + ENV_PLOT_INSET} {ENV_WIDTH - 20} {ENV_PLOT_HEIGHT}'
        c.children.append(envelope_component(ui,c.definitions,b,prefix,title,bounds,read_only=True))
        c.children.append(c.graph_shield(title + ' read only', bounds))

    # The opaque list covers the dials, but its bank action still needs their
    # real bindings. An unassigned Soft Knob remains a no-op in the adapter.
    overlays=('ui.presets.open','ui.presets.categoriesOpen')
    for node in c.children[start:]:
        if node not in soft_dials:
            for overlay in overlays:
                mpc_extra_panels.when(node,f'IndexedEnabling/0/2/Parameter {b[overlay]}',ui)
    if native_tabs:
        # Start MAIN's hardware focus order with its fixed Q-Link controls,
        # including when the host recreates the page after a preset refresh.
        for dial in soft_dials:
            c.children.remove(dial)
        c.children[:0] = soft_dials
    mpc_extra_panels.browser(c)


def render(c):
    mpc_browser_preview.render_category_trigger(c)
    for _,command,x,_ in mpc_extra_panels.PRESET_STEPPERS:
        c.paste(c.image,f'preset-step-{command}.png',x,88)
    favorite=c.params[c.byid['visual.browserFavorite']]['default']>=.5
    c.paste(c.image,mpc_extra_panels.preset_favorite_face(favorite),mpc_extra_panels.PRESET_FAVORITE_X,88)
    mpc_osc_overview.render(c)
    for f, x in enumerate(FILTER_X):
        mode = c.params[c.byid[f'filter{f + 1}Mode']]
        c.draw.text((x + FILTER_TYPE_RIGHT, PANEL_Y + 16), c.value(mode),
                    font=c.font(FILTER_TYPE_SIZE), fill='#aeb0b7', anchor='rm')
        if not c.params[c.byid[f'visual.filter{f}.available']]['default']:
            continue
        samples = []
        for point in FILTER_POINTS:
            identity = (graphics.key(0, 'filter', f, point) if point < graphics.FILTER_POINTS
                        else graphics.end_key('filter', f))
            level = c.norm(c.params[c.byid[identity]])
            samples.append((point * 5 // 6, level))
        mpc_filter_panels.render_response(c.image, x + 10, PLOT_Y, PLOT_WIDTH, PLOT_HEIGHT,
            samples, mpc_filter_panels.RESPONSE_COLOURS[f], FILTER_LINE_WIDTH)
    for row, prefix in enumerate(('amplitude', 'filterEnvelope')):
        top = PANEL_Y + ENV_PANEL_STEP * row + ENV_PLOT_INSET
        left, width, height = ENV_X + 10, ENV_WIDTH - 20, ENV_PLOT_HEIGHT
        c.draw.rectangle((left, top, left + width, top + height), fill='#111213')
        attack, decay, sustain, release = [c.norm(c.params[c.byid[f'{prefix}.{stage}']])
                                          for stage in ('attack', 'decay', 'sustain', 'release')]
        slope=round(c.params[c.byid[ENVELOPE_SLOPES[prefix]]]['default'])
        points=envelope_preview_points((left,top,width,height),(attack,decay,sustain,release),slope)
        held=points[2:4]
        trace=envelope_preview_trace(points)
        c.draw.polygon(trace, fill='#45202b')
        c.draw.line(trace, fill='#ed2443', width=2)
        c.draw.line(held, fill=SUSTAIN_PREVIEW_COLOUR, width=2)
    for slot in range(3):
        assignment = c.actual.get('soft_knobs', [])
        current = assignment[slot] if slot < len(assignment) else {}
        x = soft_knob_x(slot) + SOFT_LABEL_WIDTH//2
        name_font = c.font(SOFT_NAME_SIZE)
        name = current.get('label', 'Off')
        while c.draw.textlength(name, font=name_font) > SOFT_LABEL_WIDTH - 4:
            name = name[:-2] + '…'
        c.draw.text((x, SOFT_NAME_Y + KNOB_LABEL_HEIGHT/2), name, font=name_font, fill='#f4f3ef', anchor='mm')
        c.paste(c.image, f'knob-{SOFT_KNOB_DIAMETER}-uni.png', x - SOFT_KNOB_DIAMETER//2, SOFT_DIAL_Y,
                current.get('normal', 0) if current.get('available') else 0)
        c.draw.text((x, SOFT_VALUE_Y + KNOB_VALUE_HEIGHT/2), current.get('value', ''), font=c.font(KNOB_VALUE_SIZE),
                    fill='#f4f3ef', anchor='mm')
