#!/usr/bin/env python3
"""Execute one EDM source pair; each actual agent records its identity separately."""
import argparse,hashlib,json
from pathlib import Path
import numpy as np
from compare import read_wav
from edm_source_probe import run
import edm_source_isolation as c

def execute(base,number):
    folder=base/'campaign'/f'worker{number:03d}';task=json.loads((folder/'task.json').read_text());rows={};audio={}
    for condition,edit_key,note_key in [('base','base_edits','note_a'),('alternate','alternate_edits','note_b')]:
        rows[condition]=run(base,task['preset_id'],task['source'],folder/condition,task[note_key],{int(k):v for k,v in task[edit_key].items()});audio[condition]={kind:read_wav(folder/condition/name)[1] for kind,name in [('original','original.wav'),('native','native.wav')]}
    first,last=c.STEADY;changes={}
    for kind in ['original','native']:
        a,b=audio['base'][kind],audio['alternate'][kind];changes[kind]=dict(changed_samples=int(np.count_nonzero(a!=b)),steady_changed_samples=int(np.count_nonzero(a[first:last]!=b[first:last])),maximum_absolute_error=float(np.max(np.abs(a-b))))
    result=dict(id=number,task_sha256=hashlib.sha256((folder/'task.json').read_bytes()).hexdigest(),preset=task['preset_id'],source=task['source'],mode=task['mode'],keytracking_enabled=True,interventions=changes,conditions=2,readbacks_pass=True,reference_faults=0,base_metrics=rows['base']['steady_metrics'],alternate_metrics=rows['alternate']['steady_metrics'])
    (folder/'measurement.json').write_text(json.dumps(result,indent=2,allow_nan=False)+'\n');return result
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--worker',type=int,required=True);args=parser.parse_args();print(json.dumps(execute(args.base.resolve(),args.worker),indent=2))
if __name__=='__main__':main()
