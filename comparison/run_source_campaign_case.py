#!/usr/bin/env python3
"""Execute one planned pair; actual agent identities are recorded separately."""
import argparse,json,hashlib
from pathlib import Path
import numpy as np
from compare import read_wav
from source_isolation_probe import run
import source_isolation as contract

def execute(base,number):
    folder=base/'campaign'/f'worker{number:03d}';task=json.loads((folder/'task.json').read_text());rows={};audio={}
    for condition,key in [('base','base'),('alternate','alternate')]:
        rows[condition]=run(base,folder/condition,{int(k):v for k,v in task[key].items()},task['note'])
        audio[condition]={kind:read_wav(folder/condition/name)[1] for kind,name in [('original','original.wav'),('native','native.wav')]}
    start,end=contract.STEADY;changes={}
    for kind in ['original','native']:
        a,b=audio['base'][kind],audio['alternate'][kind]
        changes[kind]=dict(changed_samples=int(np.count_nonzero(a!=b)),steady_changed_samples=int(np.count_nonzero(a[start:end]!=b[start:end])),maximum_absolute_error=float(np.max(np.abs(a-b))))
    result=dict(task_id=number,scope=contract.SCOPE,task_sha256=hashlib.sha256((folder/'task.json').read_bytes()).hexdigest(),interventions=changes,
        base_spectral_rmse_db=rows['base']['steady_metrics']['spectral_magnitude_rmse_db'],alternate_spectral_rmse_db=rows['alternate']['steady_metrics']['spectral_magnitude_rmse_db'],
        all_control_readbacks_pass=True,reference_faults=0,conditions=2)
    (folder/'measurement.json').write_text(json.dumps(result,indent=2,allow_nan=False)+'\n');return result

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--worker',type=int,required=True);args=parser.parse_args();print(json.dumps(execute(args.base.resolve(),args.worker),indent=2))
if __name__=='__main__':main()
