"""Native Path artwork for the oscillator Shape endpoint icons."""

from math import sqrt

ICON_WIDTH, ICON_HEIGHT = 24, 16


def positions(dial_x, dial_y, diameter):
    """Place the three icon centers 120 degrees apart on the same circle."""
    center_x = dial_x + diameter / 2
    center_y = dial_y + diameter / 2
    radius = diameter / 2 + ICON_HEIGHT
    side_x = radius * sqrt(3) / 2
    side_y = radius / 2
    return [(name, round(center_x + dx - ICON_WIDTH / 2), round(center_y + dy - ICON_HEIGHT / 2))
            for name, dx, dy in (('spectral', -side_x, side_y), ('sawtooth', 0, -radius),
                                 ('pulse', side_x, side_y))]


# Path coordinates are in half-pixels in the existing 24 x 16 icon bounds.
PATHS = {
    'spectral': (
        'm 2 14 c 10 14 10 2 20 2 c 30 2 30 26 38 26 c 42 26 44 20 46 14 '
        'l 46 20 c 44 26 42 30 38 30 c 28 30 28 6 20 6 c 12 6 12 18 2 18 z'
    ),
    'sawtooth': 'm 2 26 l 22 2 24 2 24 24 44 2 46 2 46 30 42 30 42 10 22 30 20 30 20 10 2 30 z',
    'pulse': 'm 2 30 l 2 2 26 2 26 26 46 26 46 30 22 30 22 6 6 6 6 30 z',
}


def native_data(ui, shape):
    # Use the closed Fixed display string supported by the MPC Path renderer.
    handle = ('Fixed/displayRange 0 1 valueRange 0 1 fineIncrement 0.01 '
              f"coarseIncrement 0.1 defaultValue 1 displayString '{PATHS[shape]}' name 'Shape icon' value 1")
    return ui.obj(('version', 1), ('handleName', handle), ('path', ''),
                  ('drawPath', False), ('colour', 'ffdc7888'), ('opacity', 1.0))
