"""Read-only categories for the active patch on Settings."""

from mpc_picker_primitives import value_label

BAND = (24, 316, 1232, 38)
CAPTION_WIDTH = 178
CAPTION_SIZE = 22
VALUE_SIZE = 28
PADDING = 16
LABEL_GAP = 12
CAPTION_COLOUR = 'ffb8bac0'


def _fields():
    left, top, width, height = BAND
    column_width = width // 2
    for slot in range(2):
        x = left + slot * column_width + PADDING
        value_x = x + CAPTION_WIDTH + LABEL_GAP
        value_width = column_width - 2 * PADDING - CAPTION_WIDTH - LABEL_GAP
        yield slot, (x, top, CAPTION_WIDTH, height), (value_x, top, value_width, height)


def build(c):
    x, y, width, height = BAND
    c.draw.panel((x, y, x+width-1, y+height-1), radius=0)
    middle = x + width // 2
    c.draw.line((middle, y+8, middle, y+height-9), fill='#494b51', width=1)
    for slot, caption, value in _fields():
        number = slot + 1
        c.children.append(c.label(f'Preset category {number} caption', f'CATEGORY {number}',
                                  ' '.join(map(str, caption)), CAPTION_SIZE, CAPTION_COLOUR,
                                  align='left verticallyCentred', bold=True))
        handle = f'Parameter {c.byid[f"ui.presetCategories.slot{slot}"]}'
        c.children.append(value_label(c.ui, f'Preset category {number}', handle,
                                      ' '.join(map(str, value)), VALUE_SIZE))


def render(c):
    for slot, (x, y, _, height), (value_x, _, _, _) in _fields():
        caption = f'CATEGORY {slot+1}'
        c.draw.text((x, y+height/2), caption, font=c.font(CAPTION_SIZE, True),
                    fill='#'+CAPTION_COLOUR[2:], anchor='lm')
        c.draw.text((value_x, y+height/2), 'Uncategorized', font=c.font_exact(VALUE_SIZE),
                    fill='#f4f3ef', anchor='lm')
