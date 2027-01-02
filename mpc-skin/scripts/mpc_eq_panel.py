"""Native response display and direct manipulation for the three-band EQ."""

import math

from PIL import Image, ImageDraw
import mpc_graphics
import mpc_effects
import mpc_native_curves
from mpc_extra_panels import EDGE, MUTED, PANEL, WHITE
from mpc_navigation import get, put


GRAPH_MIN_HZ = 20
GRAPH_MAX_HZ = 20000
GRAPH_MAX_DB = 36
GRAPH_POINTS = mpc_graphics.EQ_RESPONSE_POINTS
GRAPH_X = 88
GRAPH_Y = 170
GRAPH_H = 218
GRAPH_STEP = 24
GRAPH_W = mpc_graphics.EQ_PATH_TILES * mpc_graphics.EQ_PATH_TILE_WIDTH + 1
BAND_SELECTOR = 'Local/3/eqBand'
BAND_BUTTONS = ((88, 101), (328, 101), (568, 101))
BAND_BUTTON_IMAGE = 'preset-key-112-60.png'
BAND_COLOURS = ('#ff647a', '#ffca68', '#8ed6e8')
BANDS = (('Low', 'LOW SHELF', 24, 344, (13, 14)),
         ('Mid', 'MID BELL', 380, 520, (9, 10, 11)),
         ('High', 'HIGH SHELF', 912, 344, (5, 6)))
BAND_PANEL_Y = 420
BAND_CONTROL_Y = 451
CONTROL_WIDTH = 168
CAPTION_HEIGHT = 28
CAPTION_SIZE = 23
DIAL_SIZE = 108
VALUE_Y = CAPTION_HEIGHT + DIAL_SIZE + 2
VALUE_HEIGHT = 28
VALUE_SIZE = 23
BAND_CONTROL_HEIGHT = VALUE_Y + VALUE_HEIGHT
BAND_CAPTION_SIZE = 20
LEGACY_BYPASS_KEYS = mpc_effects.LEGACY_EQ_BYPASS_KEYS
KEYS = ('effects.eqLowFrequencyHz', 'effects.eqLowGainDb',
        'effects.eqMidFrequencyHz', 'effects.eqMidGainDb', 'effects.eqMidQ',
        'effects.eqHighFrequencyHz', 'effects.eqHighGainDb')


def frequency_x(hz):
    position = math.log(hz / GRAPH_MIN_HZ) / math.log(GRAPH_MAX_HZ / GRAPH_MIN_HZ)
    return GRAPH_X + round((GRAPH_W - 1) * position)


def gain_y(db):
    return GRAPH_Y + mpc_native_curves.native_y(.5 + db / (2 * GRAPH_MAX_DB), GRAPH_H)


def band_keys(band):
    return f'effects.eq{band}FrequencyHz', f'effects.eq{band}GainDb'


def band_geometry(band, frequency, gain):
    if 'nativeEqualizerAxis' in frequency:
        # The gesture edits the original normalized seven-bit coordinates.
        # Hz positions are display extents, never an inverse DSP conversion.
        low, high = {'Low': (32, 458), 'Mid': (20, 20000), 'High': (1000, 20000)}[band]
        return frequency_x(low), frequency_x(high), int(gain_y(16)), int(gain_y(-16))
    return (frequency_x(frequency['min']), frequency_x(frequency['max']),
            int(gain_y(gain['max'])), int(gain_y(gain['min'])))


def puck_asset(band):
    return f'eq-puck-{band.lower()}.png'


def assets(out):
    for (band, *_), colour in zip(BANDS, BAND_COLOURS):
        image = Image.new('RGBA', (24, 24))
        ImageDraw.Draw(image).ellipse((2, 2, 21, 21), fill=colour, outline=WHITE, width=2)
        image.save(out / puck_asset(band), optimize=True)


def build(c):
    if c.page['kind'] != 'eq':
        return False

    d = c.draw
    ui = c.ui
    neutral = '#303338'
    d.panel((24, 88, 1256, BAND_PANEL_Y - 6), radius=8)
    d.rounded_rectangle((GRAPH_X, GRAPH_Y, GRAPH_X + GRAPH_W - 1, GRAPH_Y + GRAPH_H - 1),
                        radius=4, fill='#18191d', outline=EDGE)
    for hz in (20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000):
        x = frequency_x(hz)
        d.line((x, GRAPH_Y, x, GRAPH_Y + GRAPH_H - 1), fill=neutral)
        text = f'{hz // 1000}k' if hz >= 1000 else str(hz)
        align = 'lt' if hz == GRAPH_MIN_HZ else 'rt' if hz == GRAPH_MAX_HZ else 'mt'
        d.text((x, GRAPH_Y + GRAPH_H + 6), text, font=c.font(20), fill=MUTED, anchor=align)
    for db in (36, 24, 12, 0, -12, -24, -36):
        y = int(gain_y(db))
        d.line((GRAPH_X, y, GRAPH_X + GRAPH_W - 1, y), fill='#656970' if db == 0 else neutral)
        d.text((78, y), f'{db:+d} dB' if db else '0 dB', font=c.font(18), fill=MUTED, anchor='rm')
    d.text((816, 130), 'Select a band, then drag', font=c.font(20), fill=MUTED, anchor='lm')

    for segment in range(mpc_graphics.EQ_PATH_COUNT):
        tile = segment // mpc_graphics.EQ_PATH_SEGMENTS_PER_TILE
        x = GRAPH_X + tile * mpc_graphics.EQ_PATH_TILE_WIDTH
        index = c.byid[mpc_graphics.eq_path_key(segment)]
        data = ui.obj(('version', 1), ('handleName', f'Parameter {index}'), ('path', ''),
                      ('drawPath', False), ('colour', 'ffff304a'), ('opacity', 1.0))
        c.children.append(ui.entry(f'EQ response segment {segment + 1}', 'Path', data,
                                   f'{x} {GRAPH_Y} {mpc_graphics.EQ_PATH_TILE_WIDTH + 1} {GRAPH_H}',
                                   'No', 'Show', 'Always'))

    passive, editors = [], []
    for position, ((band, title, x, width, slots), colour) in enumerate(zip(BANDS, BAND_COLOURS)):
        select_x, select_y = BAND_BUTTONS[position]
        selector_bounds = f'{select_x} {select_y} 112 60'
        select_gate = f'IndexedEnabling/{position}/{len(BANDS)}/{BAND_SELECTOR}'
        tint = 'ff' + colour[1:]
        caption = f'EqBandCaption{band}'
        c.define(caption, [c.label('Caption', band.upper(), '0 0 112 60', BAND_CAPTION_SIZE, tint,
                                  align='horizontallyCentred verticallyCentred')], [], ignore_mouse=True)
        c.children.append(ui.entry(f'{band} edit caption', caption,
                                  ui.obj(('version', 1), ('handleName', 'Data')),
                                  selector_bounds, 'No', 'Show', 'Always'))
        active_marker = f'EqBandSelected{band}'
        c.define(active_marker, [], [], background=tint, ignore_mouse=True)
        c.children.append(ui.entry(f'{band} selected edit target', active_marker,
                                  ui.obj(('version', 1), ('handleName', 'Data')),
                                  f'{select_x + 12} {select_y + 51} 88 3', 'No', 'Hide', 'Always',
                                  remap=[('Data', BAND_SELECTOR)], invalidating=[select_gate]))
        # The translucent Button owns the entire hit area, including its caption.
        button = ui.button_data(BAND_BUTTON_IMAGE, BAND_BUTTON_IMAGE, position, len(BANDS))
        put(button, 'handleName', BAND_SELECTOR)
        c.children.append(ui.entry(f'Edit {band} band', 'Button', button,
                                  selector_bounds, 'Yes', 'Show', 'Always'))

        freq_key, gain_key = band_keys(band)
        freq = c.params[c.byid[freq_key]]
        gain = c.params[c.byid[gain_key]]
        left, right, top, bottom = band_geometry(band, freq, gain)
        for active, nodes, role in ((False, passive, 'marker'), (True, editors, 'editor')):
            axes = ui.obj(('version', 1), ('xPositionHandle', f'Parameter {c.byid[freq_key]}'),
                          ('yPositionHandle', f'Parameter {c.byid[gain_key]}'), ('image', puck_asset(band)))
            gates = []
            if active:
                gates.append(select_gate)
            nodes.append(ui.entry(f'{band} EQ {role}', 'XYPad', axes,
                                  f'{left} {top} {right - left + 1} {bottom - top + 1}',
                                  'No', 'Hide', 'Always', invalidating=gates))

        d.panel((x, BAND_PANEL_Y, x + width, 624), radius=8)
        d.text((x + width // 2, BAND_PANEL_Y + 16), title,
               font=c.font(BAND_CAPTION_SIZE, True), fill=WHITE, anchor='mm')
        keys = (freq_key, gain_key, 'effects.eqMidQ') if band == 'Mid' else (freq_key, gain_key)
        captions = ('Frequency', 'Gain', 'Q')[:len(keys)]
        cx = x + (width - CONTROL_WIDTH * len(keys)) // 2
        for key, caption, qlink in zip(keys, captions, slots, strict=True):
            index = c.byid[key]
            control = c.control(index, cx, BAND_CONTROL_Y, CONTROL_WIDTH, BAND_CONTROL_HEIGHT, 'eqDetail', caption)
            put(get(control, 'componentData'), 'name', f'{band} EQ {caption.title()}')
            c.children.append(control)
            c.slots.append(dict(index=index, x=cx, y=BAND_CONTROL_Y, w=CONTROL_WIDTH, h=BAND_CONTROL_HEIGHT,
                                style='eqDetail', caption=caption))
            c.mapping[f'Q-Link {qlink}'] = index
            cx += CONTROL_WIDTH
        c.rects.append(f'{x + 2} {BAND_CONTROL_Y - 4} {width - 4} {BAND_CONTROL_HEIGHT + 8}')

    # The bands overlap in frequency. Only the selected pad can catch a drag.
    c.children.extend(passive)
    c.children.append(mpc_native_curves.shield(ui, c.definitions, 'EQ passive marker shield',
                                             f'{GRAPH_X} {GRAPH_Y} {GRAPH_W} {GRAPH_H}'))
    c.children.extend(editors)
    return True


def render(c):
    d = c.draw
    if segments := c.actual.get('eq_curve'):
        for x0, y0, x1, y1 in segments:
            d.line((GRAPH_X+x0, GRAPH_Y+y0, GRAPH_X+x1, GRAPH_Y+y1), fill='#ff304a', width=2)
    else:
        response = [c.params[c.byid[f'visual.eq.{point}']]['default'] for point in range(GRAPH_POINTS)]
        points = [(GRAPH_X + point * GRAPH_STEP, GRAPH_Y + mpc_native_curves.native_y(level, GRAPH_H))
                  for point, level in enumerate(response)]
        d.line(points, fill='#ff304a', width=2)
    for position, ((band, _title, _panel_x, _width, _slots), colour) in enumerate(zip(BANDS, BAND_COLOURS)):
        x, y = BAND_BUTTONS[position]
        c.paste(c.image, BAND_BUTTON_IMAGE, x, y)
        d.text((x + 56, y + 30), band.upper(), font=c.font(BAND_CAPTION_SIZE), fill=colour, anchor='mm')
        if position == 0:
            d.rectangle((x + 12, y + 51, x + 99, y + 53), fill=colour)
    for position in (1, 2, 0):
        band = BANDS[position][0]
        freq_key, gain_key = band_keys(band)
        frequency, gain = c.params[c.byid[freq_key]], c.params[c.byid[gain_key]]
        if 'nativeEqualizerAxis' in frequency:
            left, right, top, bottom = band_geometry(band, frequency, gain)
            x = round(left + (right - left) * frequency['default'] / 127)
            y = round(bottom + (top - bottom) * gain['default'] / 127)
        else:
            x = frequency_x(frequency['default'])
            y = round(gain_y(gain['default']))
        c.paste(c.image, puck_asset(band), x - 12, y - 12)
