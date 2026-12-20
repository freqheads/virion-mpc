"""Single audible source through fully open LPF1; never a physical bypass claim."""
import osc_filter_ablation as isolation
from bank import decode_single

RATE=48000
BLOCK=256
FRAMES=163840
NOTE_ON=65536
NOTE_OFF=131072
STEADY=(90112,122880)
FIXED={
    10:64,17:0,18:64,19:0,20:64,21:96,22:0,23:64,24:0,25:64,26:0,27:0,28:0,
    31:96,33:0,34:0,35:0,36:64,37:0,40:127,41:127,42:0,43:0,
    46:64,47:64,48:0,49:0,50:0,51:0,52:0,53:0,91:80,93:64,
    160:0,162:0,163:1,169:0,170:0,282:0,286:0,291:0,
    293:64,298:64,299:0,300:0,313:64,318:64,319:0,320:0,
    504:0,505:0,506:0,507:0,
}
SOURCE=[dict(type=286,shape=17,wave=19,width=18,coarse=20,keyfollow=21,spread=293,shift=298,detune=299,sharpness=300),
        dict(type=291,shape=22,wave=24,width=23,coarse=25,keyfollow=31,spread=313,shift=318,detune=319,sharpness=320)]
SCOPE='One audible oscillator; LPF1 cutoff127/resonance0/type0, serial balance0 excludes F2 output. Residual F1, VCA, pan/master and fixed source mixer remain. No fitted gain, pitch, phase or time.'

def values(edits):
    result=FIXED|edits
    for key,value in result.items():
        if not isinstance(key,int) or not 0<=key<512 or not isinstance(value,int) or not 0<=value<128:raise ValueError('Invalid raw source control')
        if key in isolation.OVERRIDES and value!=isolation.OVERRIDES[key]:raise ValueError('Mandatory FX/modulation isolation violated')
    for key in [27,28,34,37,40,42,48,49,50,51,53,169,282,504]:
        if result[key]!=FIXED[key]:raise ValueError('Near-bypass/source-isolation invariant violated')
    if result[33] not in (0,127):raise ValueError('Choose one audible source endpoint')
    return result

def stage(template,edits):
    _,raw=decode_single(template);raw=bytearray(raw)
    for key,value in values(edits).items():raw[key]=value
    return isolation.ablate(isolation.encode(raw,template))

def events(edits,note=69):
    if not 0<=note<=127:raise ValueError('Invalid note')
    rows=[line for line in isolation.reference_events().splitlines() if ' note_' not in line]
    controls=values(edits)
    if 32768+len(controls)*BLOCK>=NOTE_ON:raise ValueError('Source edit schedule overlaps note')
    rows += [f'{32768+n*BLOCK} parameter {key} {value}' for n,(key,value) in enumerate(sorted(controls.items()))]
    rows += [f'{NOTE_ON} note_on {note} 100',f'{NOTE_OFF} note_off {note} 0']
    return '\n'.join(sorted(rows,key=lambda row:int(row.split()[0])))+'\n'

def native_events(note=69):
    return '0 wheel 0 0\n0 pressure 0 0\n0 sustain 0 0\n0 bend 0 0\n'+f'{NOTE_ON} note_on {note} 100\n{NOTE_OFF} note_off {note} 0\n'

def validate(message,edits):
    raw=isolation.validate_readback(message)
    for key,value in values(edits).items():
        if raw[key]!=value:raise ValueError(f'Source control {key}: requested{value}, actual{raw[key]}')
    return raw
