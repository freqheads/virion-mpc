#!/usr/bin/env python3
"""Bounded ablated source/filter intervention for independent campaign workers."""
import argparse,hashlib,json,subprocess
from pathlib import Path
from bank import decode_single
from compare import compare,read_wav
from reference_diagnostics import check_reference_log
import osc_filter_ablation as contract

def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def probe(base,source,out,changes):
    base=base.resolve();source=source.resolve();out=out.resolve();out.mkdir(parents=True,exist_ok=True)
    if len(changes)>32:raise ValueError('Too many probe edits')
    original=source.read_bytes();name,raw=decode_single(original);raw=bytearray(raw)
    for index,value in changes.items():
        if index in contract.OVERRIDES:raise ValueError('Probe would break ablation contract')
        if not 0<=index<512 or not 0<=value<128:raise ValueError('Invalid parameter edit')
        raw[index]=value
    staged=out/'source.syx';staged.write_bytes(contract.ablate(contract.encode(raw,original)))
    lines=contract.reference_events().splitlines()
    # Same setter schedule for base and intervention (including same-value controls).
    lines += [f'{32768+n*contract.BLOCK} parameter {index} {value}' for n,(index,value) in enumerate(sorted(changes.items()))]
    lines.sort(key=lambda row:int(row.split()[0]));events=out/'reference.tsv';events.write_text('\n'.join(lines)+'\n')
    native_events=out/'native.tsv';native_events.write_text(contract.native_events());state=out/'readback.syx';ref=out/'reference.wav';ref_log=out/'reference.log'
    command=[str(base/'reference'),'render',str(Path('private/ostirus/Access Virus TI.bin').resolve()),str(staged),str(events),str(contract.RATE),str(contract.FRAMES),str(contract.BLOCK),str(ref),str(state)]
    with ref_log.open('w') as log:result=subprocess.run(command,stdout=log,stderr=log,timeout=180)
    diagnostics=check_reference_log(ref_log)
    if result.returncode and not(result.returncode==1 and 'Silent reference' in ref_log.read_text()):raise RuntimeError('Original failed: '+str(result.returncode))
    matched=out/'matched.syx';matched.write_bytes(contract.current_single(state.read_bytes(),name));actual=contract.validate_readback(matched.read_bytes())
    if any(actual[index]!=value for index,value in changes.items()):raise ValueError('Original did not retain requested control edit')
    resources=json.loads((base/'resources.json').read_text());target=out/'native.wav'
    for resource in resources.values():
        if digest(Path(resource['path']))!=resource['sha256']:raise ValueError('Frozen resource mutated')
    command=[str(base/'native-baseline'),str(target),str(matched),str(native_events),str(contract.RATE),str(contract.FRAMES),str(contract.BLOCK),*[resources[k]['path'] for k in ('arp','wavetable','classic')]]
    for key,flag in [('envelope','--ti2-envelopes'),('filter','--ti2-filters'),('ti2_waves','--ti2-waves'),('oscillator','--ti2-oscillators')]:command += [flag,resources[key]['path']]
    with (out/'native.log').open('w') as log:subprocess.run(command,stdout=log,stderr=log,timeout=180,check=True)
    rate,x=read_wav(ref);other,y=read_wav(target)
    if rate!=other or rate!=contract.RATE or len(x)!=contract.FRAMES or x.shape!=y.shape:raise ValueError('Format mismatch')
    a,b=contract.STEADY
    report=dict(scope='controlled ablated intervention; no fitted gain/time/phase',source_sha256=digest(source),staged_sha256=digest(staged),matched_sha256=digest(matched),changes=changes,reference_log=diagnostics,
        readback_controls_verified=len(contract.OVERRIDES),reference_audio_sha256=digest(ref),native_audio_sha256=digest(target),metrics=compare(x,y,rate),steady_metrics=compare(x[a:b],y[a:b],rate))
    (out/'result.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n');return report

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--base',type=Path,required=True);ap.add_argument('--source',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);ap.add_argument('--set',action='append',default=[])
    args=ap.parse_args();changes={}
    for text in args.set:
        key,value=text.split('=');key=int(key);value=int(value)
        if key in changes:raise ValueError('Duplicate edit')
        changes[key]=value
    report=probe(args.base,args.source,args.output,changes);print(json.dumps(report['steady_metrics'],indent=2))
if __name__=='__main__':main()
