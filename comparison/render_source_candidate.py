#!/usr/bin/env python3
"""Replay completed frozen source cells with a native candidate; never rerender originals."""
import argparse,hashlib,json,subprocess,time
from pathlib import Path
from compare import compare,read_wav
import source_isolation as c

def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def render(base,renderer,out,known,classic_keyfollow=None):
    resources=json.loads((base/'resources.json').read_text())
    for item in resources.values():
        if sha(Path(item['path']))!=item['sha256']:raise ValueError('Resource changed')
    added=0
    for number in range(4,101):
        worker=base/'campaign'/f'worker{number:03d}'
        if not (worker/'measurement.json').exists():continue
        for condition in ['base','alternate']:
            key=f'{number:03d}-{condition}'
            if key in known:continue
            case=worker/condition;probe=json.loads((case/'result.json').read_text());matched=case/'matched.syx';original=case/'original.wav'
            if sha(matched)!=probe['matched_sha256'] or sha(original)!=probe['reference_audio_sha256']:raise ValueError('Frozen source/original changed')
            events=case/'native.tsv'
            if sha(events)!=probe['native_events_sha256']:raise ValueError('Native events changed')
            target=out/(key+'.wav');command=[str(renderer),str(target),str(matched),str(events),str(c.RATE),str(c.FRAMES),str(c.BLOCK),*[resources[k]['path'] for k in ['arp','wavetable','classic']]]
            for name,flag in [('envelope','--ti2-envelopes'),('filter','--ti2-filters'),('ti2_waves','--ti2-waves'),('oscillator','--ti2-oscillators')]:command += [flag,resources[name]['path']]
            if classic_keyfollow is not None:command += ['--ti2-classic-keyfollow',str(classic_keyfollow)]
            with (out/(key+'.log')).open('w') as stream:subprocess.run(command,stdout=stream,stderr=stream,timeout=180,check=True)
            rate,x=read_wav(original);other,y=read_wav(target)
            if rate!=other or rate!=c.RATE or x.shape!=y.shape or len(x)!=c.FRAMES:raise ValueError('Candidate audio format differs')
            start,end=c.STEADY
            known[key]=dict(worker=number,condition=condition,source_sha256=sha(matched),wav_sha256=sha(target),baseline_wav_sha256=probe['native_audio_sha256'],baseline_pcm_unchanged=sha(target)==probe['native_audio_sha256'],baseline=probe['steady_metrics'],candidate=compare(x[start:end],y[start:end],rate))
            added+=1
            (out/'comparison.json').write_text(json.dumps(dict(renderer_sha256=sha(renderer),classic_keyfollow_override=classic_keyfollow,scope=c.SCOPE,offset_frames=0,normalization='none',completed=len(known),cases=known),indent=2,allow_nan=False)+'\n')
    return added

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--renderer',type=Path,required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--watch',action='store_true');parser.add_argument('--classic-keyfollow',type=int,choices=(0,1));args=parser.parse_args()
    base=args.base.resolve();out=args.output.resolve();out.mkdir(exist_ok=True,parents=True);path=out/'comparison.json';known={};renderer=args.renderer.resolve();digest=sha(renderer)
    if path.exists():
        old=json.loads(path.read_text())
        if old['renderer_sha256']!=digest or old.get('classic_keyfollow_override')!=args.classic_keyfollow:raise ValueError('Cannot resume with a different candidate/profile')
        known=old['cases']
    while True:
        if sha(renderer)!=digest:raise ValueError('Candidate binary changed')
        count=render(base,renderer,out,known,args.classic_keyfollow)
        if count:print(f'{len(known)}/194 frozen source cells replayed',flush=True)
        if not args.watch or len(known)==194:break
        time.sleep(5)
if __name__=='__main__':main()
