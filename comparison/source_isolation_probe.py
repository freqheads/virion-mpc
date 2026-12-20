#!/usr/bin/env python3
"""Frozen original/native source probe with full post-upgrade control readback."""
import argparse,hashlib,json,subprocess
from pathlib import Path
import numpy as np
from bank import decode_single
from compare import compare,read_wav
from reference_diagnostics import check_reference_log
import source_isolation as contract

def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def run(base,output,edits,note=69):
    base=Path(base).resolve();output=Path(output).resolve();output.mkdir(parents=True,exist_ok=True)
    freeze=json.loads((base/'freeze.json').read_text())
    for name,key in [('reference','reference_sha256'),('native-baseline','native_sha256')]:
        if sha(base/name)!=freeze[key]:raise ValueError('Frozen binary changed')
    template=base/'template.syx';original=template.read_bytes();name,_=decode_single(original)
    if sha(template)!=freeze['template_sha256']:raise ValueError('Frozen template changed')
    staged=output/'source.syx';staged.write_bytes(contract.stage(original,edits))
    events=output/'reference.tsv';events.write_text(contract.events(edits,note))
    native_events=output/'native.tsv';native_events.write_text(contract.native_events(note))
    ref=output/'original.wav';state=output/'state.syx';log=output/'reference.log'
    command=[str(base/'reference'),'render',str(Path(freeze['firmware']).resolve()),str(staged),str(events),str(contract.RATE),str(contract.FRAMES),str(contract.BLOCK),str(ref),str(state)]
    with log.open('w') as stream:result=subprocess.run(command,stdout=stream,stderr=stream,timeout=180)
    diagnostics=check_reference_log(log)
    if result.returncode and not(result.returncode==1 and 'Silent reference' in log.read_text()):raise RuntimeError('Original render failed')
    matched=output/'matched.syx';matched.write_bytes(contract.isolation.current_single(state.read_bytes(),name));raw=contract.validate(matched.read_bytes(),edits)
    resources=json.loads((base/'resources.json').read_text())
    for resource in resources.values():
        if sha(Path(resource['path']))!=resource['sha256']:raise ValueError('Frozen resource changed')
    target=output/'native.wav';cmd=[str(base/'native-baseline'),str(target),str(matched),str(native_events),str(contract.RATE),str(contract.FRAMES),str(contract.BLOCK),*[resources[key]['path'] for key in ['arp','wavetable','classic']]]
    for key,flag in [('envelope','--ti2-envelopes'),('filter','--ti2-filters'),('ti2_waves','--ti2-waves'),('oscillator','--ti2-oscillators')]:cmd += [flag,resources[key]['path']]
    with (output/'native.log').open('w') as stream:subprocess.run(cmd,stdout=stream,stderr=stream,timeout=180,check=True)
    rate,x=read_wav(ref);other,y=read_wav(target)
    if rate!=other or rate!=contract.RATE or x.shape!=y.shape or len(x)!=contract.FRAMES:raise ValueError('Audio format mismatch')
    start,end=contract.STEADY
    report=dict(scope=contract.SCOPE,note=note,edits=edits,source_commit=freeze['source_commit'],source_sha256=sha(staged),matched_sha256=sha(matched),reference_events_sha256=sha(events),native_events_sha256=sha(native_events),reference_audio_sha256=sha(ref),native_audio_sha256=sha(target),reference_log=diagnostics,
        all111_verified=True,source_controls_verified=len(contract.values(edits)),actual_edits={key:raw[key] for key in edits},full_metrics=compare(x,y,rate),steady_metrics=compare(x[start:end],y[start:end],rate),steady_exact_pcm=bool(np.array_equal(x[start:end],y[start:end])))
    (output/'result.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n');return report

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--note',type=int,default=69);parser.add_argument('--set',action='append',default=[]);args=parser.parse_args()
    edits={}
    for value in args.set:
        key,raw=map(int,value.split('='))
        if key in edits:raise ValueError('Duplicate source control')
        edits[key]=raw
    print(json.dumps(run(args.base,args.output,edits,args.note)['steady_metrics'],indent=2))
if __name__=='__main__':main()
