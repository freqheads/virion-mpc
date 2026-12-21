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
    allowed={'--ti2-classic-keyfollow','--ti2-classic-pitch','--ti2-classic-cycle-pitch','--ti2-fine-base','--ti2-high-fine-pitch','--ti2-resident-wave'}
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
    if selected.get('--ti2-classic-cycle-pitch')=='1' and selected.get('--ti2-classic-pitch')!='1':
        raise ValueError('SOURCE1 cycle pitch requires classic pitch enabled')
    return list(arguments)

def note_schedule_scripts(message,source,note,edits,scheduled_notes,frames,steady_region):
    """Bind an explicit note history to the unchanged TI2 setter protocol.

    TI2 and native TSV syntax and startup controllers belong to this device
    adapter. Shared MIDI encoding validates the messages. No samples, latency
    or phase are adjusted. The caller owns whether voices overlap.
    """
    reference=c.events(message,source,note,edits)
    native=c.native_events(note)
    if type(frames) is not int or not 1024<=frames<=c.RATE*600:
        raise ValueError('Invalid TI2 capture frame count')
    if (not isinstance(steady_region,(tuple,list)) or len(steady_region)!=2 or
            any(type(v) is not int for v in steady_region) or
            not 0<=steady_region[0]<steady_region[1]<=frames or
            steady_region[1]-steady_region[0]<1024):
        raise ValueError('Invalid declared TI2 steady region')
    if scheduled_notes is None:
        return reference,native
    from dsp_lab.midi import encode_event
    if not isinstance(scheduled_notes,(list,tuple)) or not scheduled_notes:
        raise ValueError('An explicit note schedule cannot be empty')
    setters=[line for line in reference.splitlines() if ' note_' not in line]
    latest_setter=max(int(line.split()[0]) for line in setters)
    messages=[];previous=-1
    for event in scheduled_notes:
        if not isinstance(event,(tuple,list)) or len(event)!=4:
            raise ValueError('Expected frame, note_on/note_off, MIDI note, velocity')
        frame,kind,key,velocity=event
        if (type(frame) is not int or not latest_setter<frame<frames or frame<previous or
                kind not in ('note_on','note_off') or type(key) is not int or type(velocity) is not int):
            raise ValueError('Invalid TI2 note schedule or overlap with source setters')
        # No bends are sent here; the explicit range is required by the shared encoder.
        encode_event(kind,key,velocity,bend_range_semitones=2)
        messages.append(f'{frame} {kind} {key} {velocity}');previous=frame
    reference='\n'.join(sorted(setters+messages,key=lambda row:int(row.split()[0])))+'\n'
    controllers=[line for line in native.splitlines() if ' note_' not in line]
    native='\n'.join(controllers+messages)+'\n'
    return reference,native


def run(base,identity,source,out,note=69,edits=None,*,scheduled_notes=None,frames=None,steady_region=None):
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
    message=template.read_bytes();name,_=decode_single(message)
    frames=c.FRAMES if frames is None else frames
    steady_region=c.STEADY if steady_region is None else steady_region
    reference_script,native_script=note_schedule_scripts(message,source,note,edits,scheduled_notes,frames,steady_region)
    staged=out/'source.syx';staged.write_bytes(c.stage(message,source,edits))
    events=out/'reference.tsv';events.write_text(reference_script);native_events=out/'native.tsv';native_events.write_text(native_script)
    target=out/'original.wav';state=out/'state.syx';log=out/'reference.log'
    command=[str(base/'reference'),'render',str(firmware),str(staged),str(events),str(c.RATE),str(frames),str(c.BLOCK),str(target),str(state)]
    with log.open('w') as stream:result=subprocess.run(command,stdout=stream,stderr=stream,timeout=180)
    diagnostics=check_reference_log(log)
    if result.returncode and not(result.returncode==1 and 'Silent reference' in log.read_text()):raise RuntimeError('Original failed')
    matched=out/'matched.syx';matched.write_bytes(c.prior.isolation.current_single(state.read_bytes(),name));actual=c.validate(matched.read_bytes(),message,source,edits)
    resources=json.loads((base/'resources.json').read_text())
    for item in resources.values():
        if sha(Path(item['path']))!=item['sha256']:raise ValueError('Frozen resource changed')
    native=out/'native.wav';cmd=[str(base/'native-baseline'),str(native),str(matched),str(native_events),str(c.RATE),str(frames),str(c.BLOCK),*[resources[k]['path'] for k in ['arp','wavetable','classic']]]
    for key,flag in [('envelope','--ti2-envelopes'),('filter','--ti2-filters'),('ti2_waves','--ti2-waves'),('oscillator','--ti2-oscillators')]:cmd += [flag,resources[key]['path']]
    cmd+=native_profile
    with (out/'native.log').open('w') as stream:native_process=subprocess.run(cmd,stdout=stream,stderr=stream,timeout=180,check=True)
    rate,x=read_wav(target);other,y=read_wav(native)
    if rate!=other or rate!=c.RATE or x.shape!=y.shape or len(x)!=frames:raise ValueError('Audio format differs')
    start,end=steady_region
    report=dict(scope=c.SCOPE,id=identity,name=name,source=source,source_mode=actual[c.SOURCE[source-1]['type']],note=note,edits=edits,keytracking_enabled=True,native_profile=native_profile,native_command=cmd,reference_command=command,
        original_edm_sha256=row['original_editbuffer_sha256'],upgraded_edm_sha256=row['matched_sha256'],staged_sha256=sha(staged),matched_sha256=sha(matched),reference_events_sha256=sha(events),native_events_sha256=sha(native_events),reference_audio_sha256=sha(target),native_audio_sha256=sha(native),reference_log=diagnostics,
        reference_returncode=result.returncode,native_returncode=native_process.returncode,
        isolation_protocol=c.prior.isolation.ISOLATION_PROTOCOL,verified_isolation_controls=len(c.prior.isolation.OVERRIDES),verified_source_controls=len(c.controls(message,source,edits)),preserved_source_values={key:actual[int(key)] for key in row['selected_source_values'] if int(key) in c.controls(message,source,edits)},full_metrics=compare(x,y,rate),steady_metrics=compare(x[start:end],y[start:end],rate))
    if scheduled_notes is not None:
        report['scheduled_note_capture']=dict(frames=frames,block=c.BLOCK,rate=c.RATE,
            events=[list(event) for event in scheduled_notes],steady_region=list(steady_region),
            scope='Explicit note history; unchanged TI2 source/processor setter schedule; raw output offset0')
    (out/'result.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n');return report

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--preset',required=True);parser.add_argument('--source',type=int,choices=(1,2),required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--note',type=int,default=69);parser.add_argument('--set',action='append',default=[]);args=parser.parse_args();edits={}
    for item in args.set:
        key,value=map(int,item.split('='))
        if key in edits:raise ValueError('Duplicate edit')
        edits[key]=value
    print(json.dumps(run(args.base,args.preset,args.source,args.output,args.note,edits)['steady_metrics'],indent=2))
if __name__=='__main__':main()
