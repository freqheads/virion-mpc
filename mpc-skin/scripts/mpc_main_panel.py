"""Native Main-page oscillator, filter, envelope and TI Soft Knob sections."""
from copy import deepcopy

import mpc_extra_panels
import mpc_graphics as graphics
import mpc_native_curves
import mpc_osc_overview


FILTER_POINTS = range(0, graphics.FILTER_POINTS + 1, 12)
PLOT_WIDTH = 241
PLOT_HEIGHT = 55
PLOT_Y = 493
FILTER_X = (356, 626)
ENV_X = 896
ENV_WIDTH = 360
PANEL_Y = 457


def envelope_data(ui, byid, prefix, title, *, read_only=False, handles=None):
    env = ui.obj(
        ('version', 1), ('envelopeType', 'ADSR'), ('envelopeStyle', 'WithoutHeader'),
        ('envelopeName', title), ('backgroundColour', 'ff111213'), ('scaleColour', 'ff393b40'),
        ('lineColour', 'ffed2443'), ('fillColour', '35ed2443'), ('highlightColour', 'ffffffff'),
        ('lineWidth', 2 if read_only else 5), ('handleWidth', 1 if read_only else 24),
        ('handleHeight', 1 if read_only else 24), ('handleShape', 'Circle'),
        ('handleLineWidth', 0 if read_only else 2), ('handleLineColour', 'ffffffff'),
        ('handleFillColour', '00000000' if read_only else 'ff212225'),
        ('handleTextColour', '00000000' if read_only else 'ffffffff'),
        ('handleLineWidthOnPressed', 2), ('handleLineColourOnPressed', 'ffffffff'),
        ('handleFillColourOnPressed', 'ffed2443'), ('handleTextColourOnPressed', 'ffffffff'),
        ('handleArrowLineColourOnPressed', 'ffffffff'), ('handleArrowFillColourOnPressed', 'ffed2443'))
    for stage in ('attack', 'decay', 'sustain', 'release'):
        env.append((stage + 'Handle', handles[stage] if handles else f'Parameter {byid[prefix + "." + stage]}'))
    for stage in ('attack', 'decay', 'release'):
        env.append((stage + 'ShapeHandle', 'Invalid'))
    env.extend([('forceHideShapeHandles', True), ('forceCurveShape', .5), ('curveType', 'Quadratic')])
    return env


def envelope_component(ui,definitions,byid,prefix,title,bounds,*,read_only=False):
    """The same bound ADSR drawing on Main and ENV, with placement-only bindings."""
    _,_,width,height=map(int,bounds.split())
    key=f'SharedADSREnvelope_{int(read_only)}'
    stages=('attack','decay','sustain','release')
    handles={stage:'Envelope'+stage.title() for stage in stages}
    if not any(next(value for field,value in item if field=='key')==key for item in definitions):
        data=envelope_data(ui,byid,prefix,'',read_only=read_only,handles=handles)
        node=ui.entry('Shared ADSR envelope','Envelope',data,f'0 0 {width} {height}','No','Show','Always')
        area=next(value for field,value in node if field=='bounds')
        area[:]=ui.Obj([(field,'Relative' if field=='boundsType' else value)
                       for field,value in area if field!='bounds']+
                      [('relativeBounds','0, 0, parent.width, parent.height')])
        definitions.append(ui.obj(('key',key),('value',ui.component_definition([], [node], '00000000',ignore_mouse=True))))
    remap=[('Data',mpc_native_curves.FIXED_TIME)]+[(handles[stage],f'Parameter {byid[prefix+"."+stage]}') for stage in stages]
    return ui.entry(title,key,ui.obj(('version',1),('handleName','Data')),bounds,'No','Show','Always',remap=remap)


def build(c):
    b = c.byid
    ui = c.ui
    d = c.draw
    start = len(c.children)
    mpc_osc_overview.build(c, native_tables=True)

    def panel(x, width, title):
        d.rounded_rectangle((x, PANEL_Y, x + width, 618), radius=6, fill='#212225')
        d.text((x + 12, PANEL_Y + 10), title, font=c.font(15, True), fill='#f4f3ef')

    panel(24, 322, 'SOFT KNOBS')
    d.text((174, PANEL_Y + 12), 'Tap name to edit', font=c.font(13), fill='#aeb0b7')
    labels_enabled=f'Parameter {b["tiModulation.enabled"]}'
    for slot in range(3):
        dial = b[f'ui.qlink.{8 + slot}']
        caption = b[f'ui.qlink.{slot}']
        available = b[f'ui.qlink.{12 + slot}']
        key = f'TISoftKnob{slot}'
        # Reuse the old page-proxy handles for the dial, caption and readout.
        x = 32 + 102 * slot
        d.rounded_rectangle((x + 1, 481, x + 100, 506), radius=3, fill='#2b2d32')
        caption_style=dict(kind='Value',align='horizontallyCentred verticallyCentred')
        name = c.label('Soft knob assignment', None, '0 0 102 26', 13, 'fff4f3ef', **caption_style)
        data = next(value for field, value in next(v for k, v in name if k == 'componentData') if field == 'data')
        data[:] = ui.Obj([(field, f'Parameter {caption}' if field == 'handleName' else value)
                          for field, value in data])
        selector=f'TISoftKnobLabel{slot}'
        c.define(selector,[name],[ui.action('Mouse Down','Show Overlay','Data','menu overlay')])
        name_index=b[f'tiModulation.softName{slot}']
        c.children.append(ui.entry(f'Soft Knob {slot + 1} label',selector,
            ui.obj(('version',1),('handleName','Data')),f'{x} 481 102 26','Yes','Hide','Always',
            remap=[('Data',f'Parameter {name_index}')],invalidating=[f'IndexedEnabling/1/2/{labels_enabled}']))
        c.children.append(ui.entry('Soft knob assignment','Label',deepcopy(data),f'{x} 481 102 26','No','Hide','Always',
            invalidating=[f'IndexedEnabling/0/2/{labels_enabled}']))
        rotary = ui.entry('Soft knob', 'Knob', ui.knob_filmstrip_data('knob-64-uni.png', 127),
                          '19 3 64 64', 'No', 'Show', 'Always')
        readout = c.label('Soft knob value', None, f'{x} 581 102 24', 14,
                          'ffaeb0b7', **caption_style)
        c.define(key, [rotary], ui.control_actions('knob overlay'))
        remap = next(v for k, v in readout if k == 'handle remapping')
        remap[:] = ui.obj(('version', 1), ('map', [ui.obj(('key', 'Data'),
            ('value', f'Parameter {b[f"ui.qlink.{4 + slot}"]}'))]))
        c.children.append(readout)
        c.children.append(ui.entry(f'Soft Knob {slot + 1}', key, ui.obj(('version', 1), ('handleName', 'Data')),
            f'{x} 507 102 73', 'Yes', 'Hide', 'Always', remap=[('Data', f'Parameter {dial}')],
            invalidating=[f'IndexedEnabling/1/2/Parameter {available}']))
        c.children.append(ui.entry(f'Inactive Soft Knob {slot + 1}', 'Knob',
            ui.knob_filmstrip_data('knob-64-uni.png', 127), f'{x + 19} 510 64 64', 'No', 'Hide', 'Always',
            remap=[('Data', mpc_native_curves.fixed(0))],
            invalidating=[f'IndexedEnabling/0/2/Parameter {available}']))
        c.mapping[f'Q-Link {9 + slot}'] = dial

    for f, x in enumerate(FILTER_X):
        panel(x, 260, f'FILTER {f + 1}')
        graph_x = x + 10
        d.rounded_rectangle((graph_x, PLOT_Y, graph_x + PLOT_WIDTH, PLOT_Y + PLOT_HEIGHT),
                            radius=3, fill='#18191d')
        for fraction in (.25, .5, .75):
            gx = graph_x + round(fraction * PLOT_WIDTH)
            d.line((gx, PLOT_Y + 1, gx, PLOT_Y + PLOT_HEIGHT - 1), fill='#393b40')
        zero_db = -graphics.FILTER_DB_MIN / (graphics.FILTER_DB_MAX - graphics.FILTER_DB_MIN)
        yy = PLOT_Y + round(mpc_native_curves.native_y(zero_db, PLOT_HEIGHT))
        d.line((graph_x, yy, graph_x + PLOT_WIDTH, yy), fill='#62666e')
        for layer, bank in enumerate((None, 0, 1)):
            curves = []
            for point in FILTER_POINTS[::3][:-1]:
                # Same visible snapshot bank as the large Filters page.
                levels = [b[graphics.native_filter_preview_key(bank, f, p)] if bank is not None else
                          b[graphics.key(0, 'filter', f, p) if p < graphics.FILTER_POINTS else
                            graphics.end_key('filter', f)]
                          for p in range(point, point + 37, 12)]
                colour = 'ffff304a' if f == 0 else 'ffd5d8dc'
                curves.append(mpc_native_curves.cell(ui, c.definitions, f'Main Filter {f + 1} curve {point}',
                    point * 5 // 6, 0, 10, PLOT_HEIGHT, levels, b[graphics.TIME_KEY], colour, line_width=2))
            key = f'MainFilterResponse{f}_{layer}'
            available = b[f'visual.filter{f}.available']
            c.definitions.append(ui.obj(('key', key), ('value',
                ui.component_definition([], curves, '00000000', ignore_mouse=True))))
            c.children.append(ui.entry(f'Main Filter {f + 1} response', key, ui.obj(('version', 1), ('handleName', 'Data')),
                f'{graph_x} {PLOT_Y} {PLOT_WIDTH} {PLOT_HEIGHT}', 'No', 'Show', 'Always',
                invalidating=[f'IndexedEnabling/1/2/Parameter {available}',
                              f'IndexedEnabling/{layer}/3/Parameter {b["visual.filter.frame"]}']))
        for col, (identity, title) in enumerate((
            ('cutoff2Hz' if f else 'cutoffHz', 'CUTOFF'),
            ('resonance2Q' if f else 'resonanceQ', 'RESONANCE'),
        )):
            index = b[identity]
            xx = x + 8 + 122 * col
            if f and col == 0:
                proxy = b['ui.filter2.cutoffOrOffset']
                caption = b['ui.filter2.cutoffOrOffset.caption']
                c.children.append(c.control(proxy, xx, 554, 120, 59, 'mainCompactShared', caption))
                for target, title, linked in ((index, 'CUTOFF', 0), (b['filter1.graph.offset'], 'OFFSET', 1)):
                    c.slots.append(dict(index=target, x=xx, y=554, w=120, h=59, style='mainCompact',
                                        caption=title, link_state=linked, component_index=proxy))
                index = proxy
            else:
                c.children.append(c.control(index, xx, 554, 120, 59, 'mainCompact', title))
                c.slots.append(dict(index=index, x=xx, y=554, w=120, h=59, style='mainCompact', caption=title))
            c.mapping[f'Q-Link {13 + 2 * f + col}'] = index

    for row, (prefix, title) in enumerate((('amplitude', 'AMP ENVELOPE'), ('filterEnvelope', 'FILTER ENVELOPE'))):
        top = PANEL_Y + 82 * row
        d.rounded_rectangle((ENV_X, top, ENV_X + ENV_WIDTH, top + 79), radius=6, fill='#212225')
        d.text((ENV_X + 12, top + 6), title, font=c.font(13, True), fill='#f4f3ef')
        bounds = f'{ENV_X + 10} {top + 25} {ENV_WIDTH - 20} 46'
        c.children.append(envelope_component(ui,c.definitions,b,prefix,title,bounds,read_only=True))
        c.children.append(c.graph_shield(title + ' read only', bounds))

    # The preset list overlays all Main controls below the browser header.
    reopen = f'IndexedEnabling/0/2/Parameter {b["ui.presets.open"]}'
    for node in c.children[start:]:
        mpc_extra_panels.when(node, reopen, ui)
    mpc_extra_panels.browser(c)


def render(c):
    mpc_osc_overview.render(c)
    for f, x in enumerate(FILTER_X):
        if not c.params[c.byid[f'visual.filter{f}.available']]['default']:
            continue
        points = []
        for point in FILTER_POINTS:
            identity = (graphics.key(0, 'filter', f, point) if point < graphics.FILTER_POINTS
                        else graphics.end_key('filter', f))
            level = c.norm(c.params[c.byid[identity]])
            points.append((x + 10 + point * 5 // 6, PLOT_Y + mpc_native_curves.native_y(level, PLOT_HEIGHT)))
        c.draw.line(points, fill='#ff304a' if f == 0 else '#d5d8dc', width=2)
    for row, prefix in enumerate(('amplitude', 'filterEnvelope')):
        top = PANEL_Y + 82 * row + 25
        left, width, height = ENV_X + 10, ENV_WIDTH - 20, 46
        c.draw.rectangle((left, top, left + width, top + height), fill='#111213')
        attack, decay, sustain, release = [c.norm(c.params[c.byid[f'{prefix}.{stage}']])
                                          for stage in ('attack', 'decay', 'sustain', 'release')]
        a = left + 4 + round(attack * width / 4)
        decay_end = a + round(decay * width / 4) + 8
        release_start = left + width - round(release * width / 4) - 12
        sustain_y = top + height - 3 - round(sustain * (height - 6))
        floor = top + height - 2
        points = [(left + 2, floor), (a, top + 3), (decay_end, sustain_y),
                  (release_start, sustain_y), (left + width - 2, floor)]
        c.draw.polygon(points, fill='#45202b')
        c.draw.line(points, fill='#ed2443', width=2)
    for slot in range(3):
        assignment = c.actual.get('soft_knobs', [])
        current = assignment[slot] if slot < len(assignment) else {}
        x = 83 + 102 * slot
        c.draw.text((x, 494), current.get('label', 'Off'), font=c.font(14), fill='#f4f3ef', anchor='mm')
        c.paste(c.image, 'knob-64-uni.png', x - 32, 510,
                current.get('normal', 0) if current.get('available') else 0)
        c.draw.text((x, 593), current.get('value', ''), font=c.font(13), fill='#aeb0b7', anchor='mm')
