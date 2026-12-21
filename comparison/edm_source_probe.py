#!/usr/bin/env python3
"""Original/native EDM-source comparison, with required keytracking profile enabled."""
import argparse,hashlib,json,re,subprocess
from pathlib import Path
from bank import decode_single
from compare import compare,read_wav
from reference_diagnostics import check_reference_log
import edm_source_isolation as c

def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def native_profile_arguments(freeze):
    """Use declared TI2 instance profiles without changing archived defaults."""
    arguments=freeze.get('native_profile',['--ti2-classic-keyfollow','1'])
    allowed={'--ti2-classic-keyfollow','--ti2-classic-pitch','--ti2-fine-base','--ti2-high-fine-pitch','--ti2-resident-wave'}
    if not isinstance(arguments,list) or not arguments or len(arguments)%2:
        raise ValueError('Invalid frozen native source profile')
    selected={}
    for flag,value in zip(arguments[::2],arguments[1::2]):
        if not isinstance(flag,str) or flag not in allowed or flag in selected or type(value) is not str or value not in ('0','1'):
            raise ValueError('Invalid or duplicate frozen native source profile argument')
        selected[flag]=value
    if selected.get('--ti2-classic-keyfollow')!='1':
        raise ValueError('EDM source comparisons require native keytracking enabled')
    if selected.get('--ti2-fine-base')=='1' and selected.get('--ti2-classic-pitch')!='1':
        raise ValueError('Static OSC2 fine base requires classic pitch enabled')
    return list(arguments)

def run(base,identity,source,out,note=69,edits=None):
    base=Path(base).resolve();out=Path(out).resolve();out.mkdir(parents=True,exist_ok=True);edits=edits or {}
    if not re.fullmatch(r'bank\d{2}-patch\d{3}',identity):raise ValueError('Invalid EDM identity')
    freeze=json.loads((base/'freeze.json').read_text());inventory=json.loads((base/'inventory.json').read_text())
    native_profile=native_profile_arguments(freeze)
    row=next(p for p in inventory['sources'] if p['preset_id']==identity and p['source']==source)
    for name,key in [('reference','reference_sha256'),('native-baseline','native_sha256')]:
        if sha(base/name)!=freeze[key]:raise ValueError('Frozen binary changed')
    firmware=Path(freeze['firmware'])
    if sha(firmware)!=freeze['firmware_sha256']:raise ValueError('Firmware changed')
    template=base/'presets'/(identity+'.syx');original=base/'original-presets'/(identity+'.syx')
    if sha(template)!=row['matched_sha256'] or sha(original)!=row['original_editbuffer_sha256']:raise ValueError('EDM provenance changed')
    message=template.read_bytes();name,_=decode_single(message);staged=out/'source.syx';staged.write_bytes(c.stage(message,source,edits))
    events=out/'reference.tsv';events.write_text(c.events(message,source,note,edits));native_events=out/'native.tsv';native_events.write_text(c.native_events(note))
    target=out/'original.wav';state=out/'state.syx';log=out/'reference.log'
    command=[str(base/'reference'),'render',str(firmware),str(staged),str(events),str(c.RATE),str(c.FRAMES),str(c.BLOCK),str(target),str(state)]
    with log.open('w') as stream:result=subprocess.run(command,stdout=stream,stderr=stream,timeout=180)
    diagnostics=check_reference_log(log)
    if result.returncode and not(result.returncode==1 and 'Silent reference' in log.read_text()):raise RuntimeError('Original failed')
    matched=out/'matched.syx';matched.write_bytes(c.prior.isolation.current_single(state.read_bytes(),name));actual=c.validate(matched.read_bytes(),message,source,edits)
    resources=json.loads((base/'resources.json').read_text())
    for item in resources.values():
        if sha(Path(item['path']))!=item['sha256']:raise ValueError('Frozen resource changed')
    native=out/'native.wav';cmd=[str(base/'native-baseline'),str(native),str(matched),str(native_events),str(c.RATE),str(c.FRAMES),str(c.BLOCK),*[resources[k]['path'] for k in ['arp','wavetable','classic']]]
    for key,flag in [('envelope','--ti2-envelopes'),('filter','--ti2-filters'),('ti2_waves','--ti2-waves'),('oscillator','--ti2-oscillators')]:cmd += [flag,resources[key]['path']]
    cmd+=native_profile
    with (out/'native.log').open('w') as stream:subprocess.run(cmd,stdout=stream,stderr=stream,timeout=180,check=True)
    rate,x=read_wav(target);other,y=read_wav(native)
    if rate!=other or rate!=c.RATE or x.shape!=y.shape or len(x)!=c.FRAMES:raise ValueError('Audio format differs')
    start,end=c.STEADY
    report=dict(scope=c.SCOPE,id=identity,name=name,source=source,source_mode=actual[c.SOURCE[source-1]['type']],note=note,edits=edits,keytracking_enabled=True,native_profile=native_profile,native_command=cmd,reference_command=command,
        original_edm_sha256=row['original_editbuffer_sha256'],upgraded_edm_sha256=row['matched_sha256'],staged_sha256=sha(staged),matched_sha256=sha(matched),reference_events_sha256=sha(events),native_events_sha256=sha(native_events),reference_audio_sha256=sha(target),native_audio_sha256=sha(native),reference_log=diagnostics,
        isolation_protocol=c.prior.isolation.ISOLATION_PROTOCOL,verified_isolation_controls=len(c.prior.isolation.OVERRIDES),verified_source_controls=len(c.controls(message,source,edits)),preserved_source_values={key:actual[int(key)] for key in row['selected_source_values'] if int(key) in c.controls(message,source,edits)},full_metrics=compare(x,y,rate),steady_metrics=compare(x[start:end],y[start:end],rate))
    (out/'result.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n');return report

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--preset',required=True);parser.add_argument('--source',type=int,choices=(1,2),required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--note',type=int,default=69);parser.add_argument('--set',action='append',default=[]);args=parser.parse_args();edits={}
    for item in args.set:
        key,value=map(int,item.split('='))
        if key in edits:raise ValueError('Duplicate edit')
        edits[key]=value
    print(json.dumps(run(args.base,args.preset,args.source,args.output,args.note,edits)['steady_metrics'],indent=2))
if __name__=='__main__':main()
