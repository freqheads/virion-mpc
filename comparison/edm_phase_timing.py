"""Actual-EDM released-note histories for functional TI2 generator timing.

This module owns the Virion/TI2 fixture policy, not transport or DSP metrics.
The three off-grid onsets exercise different positions relative to 16/64
without assuming either is an original physical update clock.
"""
from edm_source_probe import run

FRAMES=278528
ONSETS=(65543,131096,196649)
GATE=49152
REGIONS=tuple((on+8192,on+40960) for on in ONSETS)
PATTERNS=('released','shift17','shift63','first_gate_plus1','first_note57','first_note81',
          'first_gap_plus1','first_gap_plus64')


def recipe(note=69,pattern='released'):
    if type(note) is not int or not 0<=note<=127 or pattern not in PATTERNS:
        raise ValueError('Unknown TI2 timing recipe or invalid MIDI note')
    shift={'shift17':17,'shift63':63}.get(pattern,0)
    events=[];regions=[]
    for i,on in enumerate(ONSETS):
        on+=shift
        # Keep the first gate and both later inter-note distances unchanged.
        # Only the silence after the first release is longer; setters never move.
        if i>0:
            on+={'first_gap_plus1':1,'first_gap_plus64':64}.get(pattern,0)
        key=57 if i==0 and pattern=='first_note57' else 81 if i==0 and pattern=='first_note81' else note
        off=on+GATE+(1 if i==0 and pattern=='first_gate_plus1' else 0)
        events.extend([(on,'note_on',key,100),(off,'note_off',key,0)])
        regions.append((on+8192,on+40960))
    return dict(pattern=pattern,note=note,frames=FRAMES,events=events,regions=regions,
                objective='Within-generator timing, phase increments and periodicity; constant cross-engine phase offset allowed')


def capture(base,identity,source,out,*,note=69,pattern='released',edits=None):
    settings=recipe(note,pattern)
    result=run(base,identity,source,out,note,edits=edits,scheduled_notes=settings['events'],
               frames=settings['frames'],steady_region=settings['regions'][0])
    # The raw full/first-window metrics remain separate from functional timing.
    result['phase_timing_recipe']=settings
    from pathlib import Path
    from dsp_lab.provenance import write_json
    write_json(Path(out)/'result.json',result)
    return result
