#!/usr/bin/env python3
"""Freeze97 actual-EDM source counterfactuals after3 real bootstrap investigators."""
import argparse,json
from pathlib import Path
import edm_source_isolation as c

def make_tasks(base):
    proposal=json.loads((base/'bootstrap/worker001/proposed-plan.json').read_text());tasks=[]
    for index,entry in enumerate(proposal['cases']):
        number=index+4;slot=entry['source'];keys=c.SOURCE[slot-1];message=(base/'presets'/(entry['preset_id']+'.syx')).read_bytes();raw=c.controls(message,slot);kind=index%5;edits={};note_a=note_b=69
        if raw[36]==0 or raw[91]==0:
            edits={k:64 for k in [36,91] if raw[k]==0};question='Does an actual muted EDM source retain an original low-level residual, and what happens when its zero level is raised? No seed/gain fitting.'
        elif kind==0:
            note_a,note_b=60,72;question='Does the actual EDM source retain its keyboard/pitch/initialization behavior across an octave with all modulation and effects disabled?'
        elif kind==1:
            field=keys['coarse'];edits={field:raw[field]+12 if raw[field]<=100 else raw[field]-12};question='Does the retained EDM source coarse-pitch intervention reach the original/native source handoff? Inspect stored pitch versus generic fallback.'
        elif kind==2:
            field=keys['width'] if entry['mode'] in [0,3] else keys['shape'] if entry['mode'] in [1,2] else keys['shift'];edits={field:(raw[field]+32)%128};question='Does the actual source waveform/PWM/density/grain-center control reach both renderers and the expected mode-specific consumer?'
        elif kind==3:
            field=keys['keyfollow'];edits={field:64 if raw[field]!=64 else 96};note_a=note_b=84;question='With original EDM fine tuning retained, does source keytracking reach generic or exact prepared pitch? Both baseline and candidate must enable the new keytracking profile.'
        else:
            field=keys['wave'] if entry['mode']==0 else keys['width'] if entry['mode']==1 else keys['sharpness'] if entry['mode']==2 else keys['detune'] if entry['mode']==3 else keys['spread'];value=(raw[field]+1)%64 if entry['mode']==0 else 127 if raw[field]!=127 else 0;edits={field:value};question='Does this model-specific source dependency exist or intentionally remain inactive? Do not infer waveform equivalence from a non-null response.'
        c.controls(message,slot,edits)
        task=dict(id=number,successor=number+2 if number<99 else None,preset_id=entry['preset_id'],name=entry['name'],source=slot,mode=entry['mode'],matched_sha256=entry['matched_sha256'],original_editbuffer_sha256=entry['original_editbuffer_sha256'],note_a=note_a,note_b=note_b,base_edits={},alternate_edits=edits,question=question,edm_source_values=entry['selected_source_values'],keytracking_enabled=True)
        tasks.append(task)
    assert len(tasks)==97 and len({(row['preset_id'],row['source']) for row in tasks})==97
    return tasks

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);args=parser.parse_args();base=args.base.resolve();out=base/'campaign';out.mkdir(exist_ok=True);tasks=make_tasks(base)
    for task in tasks:
        folder=out/f"worker{task['id']:03d}";folder.mkdir(exist_ok=True);(folder/'task.json').write_text(json.dumps(task,indent=2)+'\n')
    (out/'plan.json').write_text(json.dumps(dict(bootstrap=3,paired_workers=97,total_requested=100,plans_are_not_agents=True,tasks=tasks),indent=2)+'\n');print('97unique EDM source-slot plans; not spawned agents')
if __name__=='__main__':main()
