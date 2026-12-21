"""Enabled oscillator controls and responsive waveform/control geometry."""
import math

WIDTH, HEIGHT = 128, 110
PLOT_WIDTHS = (776,872,1064)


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
        control_left={1:1120,2:952,3:840}[columns],
        control_step={1:0,2:144,3:136}[columns],
    )


def layout(osc,algorithm):
    active=controls(osc,algorithm);geometry=plot_geometry(osc,algorithm)
    ys={1:(307,),2:(230,350),3:(142,307,472)}.get(len(active),(142,252,362,472))
    return [(key,caption,style,geometry['control_left']+geometry['control_step']*(position//4),ys[position%4])
            for position,(key,caption,style) in enumerate(active)]
