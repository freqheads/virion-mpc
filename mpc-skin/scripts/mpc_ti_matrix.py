"""Native editor and preview for one TI modulation matrix slot."""

from mpc_extra_panels import EDGE, MUTED, PANEL, RED, WHITE, when


SELECTOR_STYLE = 'dropdown'
AMOUNT_STYLE = 'amount'
EDIT_COLOUR = 'fff4f3ef'
ORIGINAL_COLOUR = 'ffaeb0b7'
TRACK_COLOUR = '#18191d'
RIGHT = 'right verticallyCentred'


def bounds(x, y, width, height):
    return f'{x} {y} {width} {height}'


def gate(index, available):
    return [f'IndexedEnabling/{int(available)}/2/Parameter {index}']


def slider(ui):
    return ui.obj(('version', 2), ('sliderType', 'ColourBar'), ('direction', 'Horizontal'),
                  ('backgroundColour', 'ff18191d'), ('outlineColour', 'ff62666e'),
                  ('valueColour', 'ffed2443'), ('isBipolar', True), ('handleName', 'Data'))


def build(c):
    if 'ti_matrix_slot' not in c.page:
        return False

    ui = c.ui
    slot = c.page['ti_matrix_slot']
    prefix = f'ui.tiMatrix.{slot}'

    def add_component(name, component, data, rect, index, gates, focus):
        c.children.append(ui.entry(name, component, data, bounds(*rect), focus,
                                   'Show', 'Always', remap=[('Data', f'Parameter {index}')],
                                   invalidating=gates))

    def selector(field, name, rect, qlink):
        identity = f'{prefix}.{field}'
        index = c.byid[identity]
        available = c.byid[identity + '.available']
        original = c.byid[identity + '.label']
        x, y, width, height = rect
        key = f'TIMatrix{slot}{field}'
        c.define(key, [
            c.label('value', None, bounds(14, 0, width - 68, height), 22, EDIT_COLOUR,
                    'Value', align='left verticallyCentred'),
            c.label('arrow', 'v', bounds(width - 42, 0, 28, height), 19, EDIT_COLOUR,
                    align='horizontallyCentred verticallyCentred'),
        ], [ui.action('Mouse Down', 'Q-Link', 'Data'),
            ui.action('Mouse Down', 'Show Overlay', 'Data', 'menu overlay'),
            ui.action('Enter Pressed', 'Show Overlay', 'Data', 'menu overlay')])
        add_component(name, key, ui.obj(('version', 1), ('handleName', 'Data')),
                      rect, index, gate(available, True), 'Yes')
        add_component(name + ' original value', 'Label',
                      ui.label_data('Value', ORIGINAL_COLOUR, 22, 'left verticallyCentred'),
                      (x + 14, y, width - 152, height), original, gate(available, False), 'No')
        unavailable = c.label(name + ' unavailable', 'UNAVAILABLE',
                              bounds(x + width - 124, y, 108, height), 13,
                              ORIGINAL_COLOUR, align=RIGHT)
        when(unavailable, gate(available, False)[0], ui)
        c.children.append(unavailable)
        c.mapping[f'Q-Link {qlink}'] = index
        c.slots.append(dict(index=index, x=x, y=y, w=width, h=height, style=SELECTOR_STYLE,
                            matrix_available=available, matrix_original=original))
        return available

    def amount(field, available, rect, qlink):
        identity = f'{prefix}.{field}'
        index = c.byid[identity]
        x, y, width, height = rect
        key = f'TIMatrix{slot}{field}'
        bar_width = width - 120
        bar_height = 24
        bar_y = (height - bar_height) // 2
        c.define(key, [
            ui.entry('amount', 'Slider', slider(ui), bounds(14, bar_y, bar_width, bar_height),
                     'No', 'Show', 'Always'),
            c.label('value', None, bounds(width - 90, 0, 72, height), 20, EDIT_COLOUR,
                    'Value', align=RIGHT),
        ], ui.control_actions('knob bipolar'))
        add_component('Modulation amount', key, ui.obj(('version', 1), ('handleName', 'Data')),
                      rect, index, gate(available, True), 'Yes')
        add_component('Original modulation amount', 'Label',
                      ui.label_data('Value', ORIGINAL_COLOUR, 20, RIGHT),
                      (x + width - 90, y, 72, height), index, gate(available, False), 'No')
        c.mapping[f'Q-Link {qlink}'] = index
        c.slots.append(dict(index=index, x=x, y=y, w=width, h=height, style=AMOUNT_STYLE,
                            matrix_available=available, bar_width=bar_width, bar_height=bar_height))

    def background(rect):
        x, y, width, height = rect
        c.draw.rounded_rectangle((x, y, x + width, y + height), radius=6,
                                 fill=TRACK_COLOUR, outline=EDGE)

    c.draw.rounded_rectangle((24, 88, 1256, 584), radius=8, fill=PANEL, outline=EDGE)
    c.draw.text((48, 119), 'SOURCE', font=c.font(17, True), fill=MUTED, anchor='lm')
    source_rect = (178, 101, 1054, 54)
    background(source_rect)
    selector('source', 'Modulation source', source_rect, 13)
    c.rects.append(bounds(172, 97, 1066, 62))
    c.draw.line((48, 176, 1232, 176), fill=EDGE)
    c.draw.text((104, 200), 'DESTINATION', font=c.font(17, True), fill=MUTED)
    c.draw.text((770, 200), 'AMOUNT', font=c.font(17, True), fill=MUTED)

    for leg in range(3):
        y = 230 + 110 * leg
        destination_rect = (104, y, 642, 72)
        amount_rect = (770, y, 462, 72)
        c.draw.text((62, y + 36), str(leg + 1), font=c.font(24, True), fill=MUTED, anchor='mm')
        background(destination_rect)
        background(amount_rect)
        available = selector(f'dest{leg}', f'Destination {leg + 1}', destination_rect, 9 - 4 * leg)
        amount(f'amount{leg}', available, amount_rect, 10 - 4 * leg)
        c.rects.append(bounds(98, y - 6, 1140, 84))
    return True


def render(c):
    """Paint matrix controls that aren't part of the shared dropdown preview."""
    if 'ti_matrix_slot' not in c.page:
        return

    for item in c.page['slots']:
        x, y, width, height = (item[key] for key in ('x', 'y', 'w', 'h'))
        available = c.params[item['matrix_available']]['default'] >= .5
        if item['style'] == SELECTOR_STYLE:
            if available:
                continue
            original = c.params[item['matrix_original']]
            if original.get('choices') or original.get('menuChoices'):
                c.draw.text((x + 14, y + height / 2), c.value(original), font=c.font(22),
                            fill=MUTED, anchor='lm')
            c.draw.text((x + width - 16, y + height / 2), 'UNAVAILABLE', font=c.font(13),
                        fill=MUTED, anchor='rm')
            continue

        parameter = c.params[item['index']]
        if available:
            bar_width, bar_height = item['bar_width'], item['bar_height']
            left, top = x + 14, y + (height - bar_height) // 2
            middle = left + (bar_width - 1) // 2
            position = left + round(c.norm(parameter) * (bar_width - 1))
            c.draw.rectangle((left, top, left + bar_width - 1, top + bar_height - 1),
                             outline='#62666e')
            c.draw.rectangle((min(middle, position), top + 2,
                              max(middle, position), top + bar_height - 3), fill=RED)
        c.draw.text((x + width - 18, y + height / 2), c.value(parameter), font=c.font(20),
                    fill=WHITE if available else MUTED, anchor='rm')
