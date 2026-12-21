"""EDM-derived endpoint source isolation with source identity and tuning retained."""
import source_isolation as prior
from bank import decode_single

RATE=prior.RATE;BLOCK=prior.BLOCK;FRAMES=prior.FRAMES
NOTE_ON=prior.NOTE_ON;NOTE_OFF=prior.NOTE_OFF;STEADY=prior.STEADY
SOURCE=prior.SOURCE
SHARED=(10,36,91,93,144,163)
SCOPE=f'Actual EDM primary source through LPF1 cutoff127/res0; {len(prior.isolation.OVERRIDES)} neutralized FX/LFO/matrix/env controls including LFO1/2 user assignments, flat amp gate. Selected source model/wave/shape/tuning/local controls and preset static gain/pan retained. Other sources muted. Native keyfollow explicitly ON; residual filter/VCA/mixer remain; no fitted gain/pitch/phase/time.'

def controls(message,source,edits=None):
    if source not in (1,2):raise ValueError('Choose primary source1 or2')
    _,raw=decode_single(message);keys=set(SOURCE[source-1].values())|set(SHARED)
    if source==2:keys.add(26)
    values=dict(prior.FIXED)
    for key in keys:values[key]=raw[key]
    values[33]=127 if source==2 else 0
    for key,value in (edits or {}).items():
        if key not in keys or key==SOURCE[source-1]['type']:raise ValueError('Only declared source controls may be intervened; preserve EDM source model')
        values[key]=value
    return prior.values(values)

def stage(message,source,edits=None):return prior.stage(message,controls(message,source,edits))
def events(message,source,note=69,edits=None):return prior.events(controls(message,source,edits),note)
def native_events(note=69):return prior.native_events(note)
def validate(current,message,source,edits=None):
    raw=prior.isolation.validate_readback(current)
    for key,value in controls(message,source,edits).items():
        if raw[key]!=value:raise ValueError(f'EDM source control{key} requested{value}, actual{raw[key]}')
    return raw
