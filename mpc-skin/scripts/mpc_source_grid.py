"""Enabled oscillator controls and responsive waveform/control geometry."""
import math

WIDTH, HEIGHT = 128, 110
PLOT_WIDTHS = (776,872,1064)
GRID_X = (1112, 976, 840)
GRID_Y = (142, 260, 378, 496)
SECTION_LEFT = (24, 440, 856)
SECTION_WIDTH = 400
SECTION_CONTROL_WIDTH = 96
SECTION_GRID_Y = (352, 438)
SECTION_CONTROL_HEIGHT = 84


def controls(osc,algorithm):
    def knob(key,caption):return (key,caption,'sourceRow')
    if algorithm==0:
        result=[(f'source{osc}.classic.shape','SHAPE','classicShape'),
                (f'source{osc}.classic.waveOrWidth','WAVE TYPE','classicDual')]
        if osc<2:result.append(knob(f'classic{osc}.keyFollow','KEY FOLLOW'))
    elif algorithm==1:
        result=[knob(f'hyper{osc}.{key}',caption) for key,caption in
                [('density','DENSITY'),('spread','SPREAD'),('sync','SYNC')]]
    else:
        result=[knob(f'wavetable{osc}.position','POSITION'),knob(f'wavetable{osc}.sharpness','INTERPOLATION')]
        if algorithm==3:
            result.extend([knob(f'wavePWM{osc}.width','PULSE WIDTH'),knob(f'wavePWM{osc}.detune','TABLE DETUNE')])
        if algorithm>=4:result.append(knob(f'grain{osc}.shift','FORMANT'))
        if algorithm in (5,7):
            result.extend([knob(f'grain{osc}.spread','SPREAD'),knob(f'grain{osc}.detune','TABLE DETUNE')])
        if osc==1:
            result.extend([knob('ti2WaveFmAmount','FM AMOUNT'),('source1.wavetable.fmMode','FM MODE','sourceFMMode')])
    result.append(knob(f'oscillator{osc+1}Semitones','SEMITONE'))
    if osc:result.append(knob('detuneCents' if osc==1 else 'oscillator3DetuneCents','DETUNE'))
    return result


def plot_geometry(osc,algorithm):
    count=len(controls(osc,algorithm))
    columns=math.ceil(count/4)
    return dict(
        columns=columns,
        width={1:1064,2:872,3:776}[columns],
        wave_step={1:11,2:9,3:8}[columns],
        table_step={1:15,2:12,3:11}[columns],
        table_left={1:52,2:52,3:36}[columns],
    )


def layout(osc,algorithm):
    active=controls(osc,algorithm);geometry=plot_geometry(osc,algorithm)
    # Anchor the right edge so that all modes can reuse the same native slots
    # while the waveform still expands when the mode needs fewer columns.
    columns = geometry['columns']
    positions = [(x, y) for x in reversed(GRID_X[:columns]) for y in GRID_Y]
    if osc == 1 and algorithm >= 2:
        positions.remove((GRID_X[0], GRID_Y[-1]))
        fm = next(control for control in active if control[2] == 'sourceFMMode')
        active.remove(fm)
        return [(*control, *pos) for control, pos in zip(active, positions)] + [(*fm, GRID_X[0], GRID_Y[-1])]
    return [(*control, *pos) for control, pos in zip(active, positions)]


def section_layout(osc,algorithm):
    """Lay out one of the three side-by-side native editors."""
    left=SECTION_LEFT[osc]+8
    positions=[(left+column*SECTION_CONTROL_WIDTH,y) for y in SECTION_GRID_Y for column in range(4)]
    shape=iter(positions[:4]+positions[6:])
    result=[]
    for key,title,style in controls(osc,algorithm):
        if title=='SEMITONE':
            position=positions[4]
        elif title=='DETUNE':
            position=positions[5]
        elif style=='sourceFMMode':
            continue
        else:
            position=next(shape)
        result.append((key,title,style,*position))
    return result


def shared_knobs(osc):
    """Physical slots with their continuous target and caption in each mode."""
    slots = {}
    for mode in range(8):
        for key, title, style, x, y in layout(osc, mode):
            if style == 'sourceFMMode':
                continue
            if style == 'classicShape':
                title = ''
            slots.setdefault((x, y), [None] * 8)[mode] = (key, title)
    return slots


def shared_id(osc,x,y):
    return f'ui.osc{osc+1}.knob.{GRID_X.index(x)*len(GRID_Y)+GRID_Y.index(y)+1}'


def knob_routes():
    for osc in range(3):
        for (x,y), targets in sorted(shared_knobs(osc).items()):
            # Only the Classic wave/width knob has an additional caption and
            # input meaning change without an oscillator type change.
            region = f'source{osc}.classic.pulseRegion' if any(
                entry and entry[0] == f'source{osc}.classic.waveOrWidth' for entry in targets) else None
            yield shared_id(osc,x,y), f'source{osc}.algorithm', region, targets
    yield 'ui.filter2.cutoffOrOffset', 'filterCutoffLink', None, [
        ('cutoff2Hz','CUTOFF'), ('filter1.graph.offset','OFFSET')]
