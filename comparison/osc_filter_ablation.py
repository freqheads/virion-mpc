#!/usr/bin/env python3
"""Documented osc/filter-only control contract; preserves source/model/filter bytes."""
from pathlib import Path
from bank import decode_single, edit_buffer

# Flat gate, neutral/disabled external modulators, effects and secondary input.
# Static oscillator FM/sync/unison/noise/sub/ring and filter saturation remain.
OVERRIDES = {
    1:0, 5:0, 29:64,30:64,44:0,45:0,
    54:0,55:0,56:0,57:64,58:0,59:0,60:127,61:127,62:64,63:0,
    64:0,65:0,66:0,94:0,
    **{i:64 for i in list(range(74,79))+list(range(86,91))},
    103:0,104:0,105:0,112:0,113:0,129:0,132:0,139:0,140:0,143:0,
    164:0,166:0,167:0,
    **{i:64 for i in [175,176,177,178,182,183,184,185,188,189]},
    # LFO1/2 user assignments are independent of their dedicated destination
    # depths above. Amount64 is bipolar neutral; destination0 disables routing.
    186:0,207:0,208:64,209:0,210:64,213:0,220:64,223:64,224:64,225:0,227:0,228:0,
    257:0,258:0,266:0,275:0,276:0,282:0,328:0,508:0,510:0,
}
MATRIX = [(192,193,194),(195,196,197),(195,198,199),(200,201,202),(200,203,204),(200,205,206),
          (231,232,233),(234,235,236),(237,238,239),(192,346,347),(192,348,349),(195,350,351),
          (231,352,353),(231,354,355),(234,356,357),(234,358,359),(237,360,361),(237,362,363)]
for source,destination,amount in MATRIX:
    OVERRIDES[source]=0;OVERRIDES[destination]=0;OVERRIDES[amount]=64

ISOLATION_PROTOCOL='neutral-user-lfo-and-input-ring-v2'

NOTE_ON=49152
NOTE_OFF=147456
FRAMES=196608
RATE=48000
BLOCK=256
STEADY=(73728,135168)
# Declare the practical investigation trigger before measuring the bank.
SIGNIFICANT_SPECTRAL_DB=3.0
SIGNIFICANT_LEVEL_DB=1.0

def encode(raw, template):
    decode_single(template)
    if len(raw)!=512 or any(v>127 for v in raw):raise ValueError('Invalid payload')
    out=bytearray(template[:9]);out.extend(raw[:256]);out.append(sum(out[5:])&127)
    out.extend(raw[256:]);out.append(sum(out[5:])&127);out.append(0xf7)
    return edit_buffer(out)

def ablate(message):
    _,raw=decode_single(message);raw=bytearray(raw)
    for index,value in OVERRIDES.items():raw[index]=value
    return encode(raw,message)

def reference_events():
    # One edit per block avoids filling the original MIDI/host-port queue.
    # Raw129 is a reserved legacy byte: clear the stored byte, never dispatch it.
    edits=[(i,v) for i,v in sorted(OVERRIDES.items()) if i!=129]
    controllers='0 wheel 0 0\n0 pressure 0 0\n0 sustain 0 0\n0 bend 0 0\n'
    return controllers+''.join(f'{n*BLOCK} parameter {index} {value}\n' for n,(index,value) in enumerate(edits))+f'{NOTE_ON} note_on 60 100\n{NOTE_OFF} note_off 60 0\n'

def native_events():
    return f'0 wheel 0 0\n0 pressure 0 0\n0 sustain 0 0\n0 bend 0 0\n{NOTE_ON} note_on 60 100\n{NOTE_OFF} note_off 60 0\n'

def current_single(state, name):
    choices=[];position=0
    while position<len(state):
        if state[position]!=0xf0:raise ValueError('Non-SysEx state byte')
        end=state.find(b'\xf7',position+1)
        if end<0:raise ValueError('Truncated state')
        item=state[position:end+1];position=end+1
        if len(item)==524 and item[6]==0x10:
            found,_=decode_single(item)
            if found==name and item[7]==0 and item[8]==0x40:choices.append(item)
    if len(choices)!=1:raise ValueError(f'Expected one current single, found {len(choices)}')
    return edit_buffer(choices[0])

def validate_readback(message):
    _,raw=decode_single(message)
    mismatches={i:dict(expected=v,actual=raw[i]) for i,v in OVERRIDES.items() if raw[i]!=v}
    if mismatches:raise ValueError(f'Ablation controls not retained: {mismatches}')
    return raw
