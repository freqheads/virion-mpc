"""Encode native MPC Path reference surfaces from sampled wavetable frames."""
import math

from mpc_native_curves import native_y


TABLE_COUNT = 100
DEPTH_COUNT = 100
POINTS_PER_CYCLE = 13
PERIODS = 2
CACHE_SCALE = 2


def _remove_collinear(points):
    """Drop only vertices whose removal leaves the same rounded geometry."""
    result = []
    for point in points:
        if result and point == result[-1]:
            continue
        while len(result) >= 2:
            start, middle = result[-2:]
            incoming_x, incoming_y = middle[0] - start[0], middle[1] - start[1]
            outgoing_x, outgoing_y = point[0] - middle[0], point[1] - middle[1]
            if incoming_x*outgoing_y != incoming_y*outgoing_x:
                break
            if incoming_x*outgoing_x + incoming_y*outgoing_y < 0:
                break
            result.pop()
        result.append(point)
    return result


def _geometry(projection, depth):
    width = projection.rear_width + (projection.period_width - projection.rear_width)*depth
    left = projection.rear_offset*(1 - depth)
    maximum_x = CACHE_SCALE*projection.span - 1
    intervals = POINTS_PER_CYCLE - 1
    phases = [period + step/intervals for period in range(PERIODS)
              for step in range(0,POINTS_PER_CYCLE,projection.active_stride)]
    coordinates = [
        min(maximum_x, max(0, round(CACHE_SCALE*(left + width*phase)))) for phase in phases
    ]
    center = .76 - .52*depth
    amplitude = .11 + .06*depth
    return coordinates, center, amplitude


def _ribbon(samples, geometry, height, stride):
    if len(samples) != POINTS_PER_CYCLE:
        raise ValueError(f'Expected {POINTS_PER_CYCLE} samples including the cycle endpoint')
    x, center, amplitude = geometry
    maximum_y = CACHE_SCALE*height - 1
    y = []
    for sample in samples[::stride]:
        if not math.isfinite(sample):
            raise ValueError('Wavetable reference samples must be finite')
        level = center + amplitude*min(1., max(-1., sample))
        y.append(round(CACHE_SCALE*native_y(level, height)))
    # Both cycle endpoints are supplied. Keep a vertical join at the repeat
    # if those two levels differ, and remove an exactly shared vertex.
    line = _remove_collinear(zip(x, y*PERIODS))
    upper = [f'{px} {max(0, py-1)}' for px, py in line]
    lower = [f'{px} {min(maximum_y, py+1)}' for px, py in reversed(line)]
    # Repeated pairs after one l command are accepted by the MPC renderer.
    # A one-logical-pixel ribbon works with Path's native filled geometry.
    return 'm ' + upper[0] + ' l ' + ' '.join(upper[1:] + lower) + ' z'


def encode_table_paths(samples, projection):
    """Return 100 Path strings, each with 100 reference depths over two cycles.

    Input samples are ordered by table, normalized depth and oscillator phase.
    Each phase row has 13 finite amplitudes including its endpoint. The existing
    source projection supplies the logical viewport and near/far period widths.
    """
    if len(samples) != TABLE_COUNT:
        raise ValueError(f'Expected {TABLE_COUNT} tables')
    geometries = [_geometry(projection, row/(DEPTH_COUNT-1)) for row in range(DEPTH_COUNT)]
    paths = []
    for table in samples:
        if table is None:
            paths.append('')
            continue
        if len(table) != DEPTH_COUNT:
            raise ValueError(f'Expected {DEPTH_COUNT} reference depths per table')
        paths.append(' '.join(
            _ribbon(row, geometry, projection.height, projection.active_stride)
            for row, geometry in zip(table, geometries)
        ))
    return paths
