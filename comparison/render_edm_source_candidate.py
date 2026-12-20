#!/usr/bin/env python3
"""Replay frozen EDM-source cells; both baseline and candidate keytracking stay ON."""
import argparse,hashlib,json,subprocess,time
from concurrent.futures import ThreadPoolExecutor,as_completed
from pathlib import Path
from compare import compare,read_wav
import edm_source_isolation as c

def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def cells(base,group):
    if group in ['baseline','neutral-monitor']:
        path=base/group/'comparison.json'
        if not path.exists():return []
        bank=json.loads(path.read_text());return [(f"{row['id']}-osc{row['source']}",base/group/f"{row['id']}-osc{row['source']}") for row in bank['cases'] if row.get('status','measured')=='measured']
    result=[]
    for number in range(4,101):
        folder=base/'campaign'/f'worker{number:03d}'
        if (folder/'measurement.json').exists():
            result += [(f'{number:03d}-{condition}',folder/condition) for condition in ['base','alternate']]
    return result

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--renderer',type=Path,required=True);parser.add_argument('--group',choices=('baseline','neutral-monitor','campaign'),required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--jobs',type=int,default=3);parser.add_argument('--watch',action='store_true');args=parser.parse_args();base=args.base.resolve();renderer=args.renderer.resolve();out=args.output.resolve();out.mkdir(exist_ok=True,parents=True);path=out/'comparison.json';digest=sha(renderer);known={}
    for item in json.loads((base/'resources.json').read_text()).values():
        if sha(Path(item['path']))!=item['sha256']:raise ValueError('Resource changed')
    if path.exists():
        prior=json.loads(path.read_text())
        if prior['renderer_sha256']!=digest or prior['group']!=args.group:raise ValueError('Different candidate/profile cannot resume')
        known=prior['cases']
    def one(key,case):
        p=json.loads((case/'result.json').read_text());cmd=p['native_command'][:]
        if not p['keytracking_enabled'] or cmd[-2:]!=['--ti2-classic-keyfollow','1']:raise ValueError('Baseline keytracking was not ON')
        for file,field in [('matched.syx','matched_sha256'),('native.tsv','native_events_sha256'),('original.wav','reference_audio_sha256'),('native.wav','native_audio_sha256')]:
            if sha(case/file)!=p[field]:raise ValueError('Frozen cell mutated')
        output=out/(key+'.wav');cmd[0]=str(renderer);cmd[1]=str(output)
        with (out/(key+'.log')).open('w') as stream:subprocess.run(cmd,stdout=stream,stderr=stream,timeout=180,check=True)
        rate,x=read_wav(case/'original.wav');other,y=read_wav(output)
        if rate!=other or rate!=c.RATE or x.shape!=y.shape or len(x)!=c.FRAMES:raise ValueError('Candidate format differs')
        a,b=c.STEADY
        return key,dict(id=p['id'],source=p['source'],mode=p['source_mode'],note=p['note'],keytracking_enabled=True,command=cmd,source_sha256=p['matched_sha256'],wav_sha256=sha(output),baseline_wav_sha256=p['native_audio_sha256'],baseline_unchanged=sha(output)==p['native_audio_sha256'],baseline=p['steady_metrics'],candidate=compare(x[a:b],y[a:b],rate),candidate_full=compare(x,y,rate))
    expected=194 if args.group=='campaign' else 512
    while True:
        if sha(renderer)!=digest:raise ValueError('Candidate binary changed')
        missing=[(key,case) for key,case in cells(base,args.group) if key not in known]
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            for future in as_completed([pool.submit(one,key,case) for key,case in missing]):
                key,row=future.result();known[key]=row;tmp=out/'comparison.tmp';tmp.write_text(json.dumps(dict(renderer_sha256=digest,group=args.group,keytracking_enabled=True,normalization='none',offset_frames=0,completed=len(known),cases=known),indent=2,allow_nan=False)+'\n');tmp.replace(path)
                if len(known)%32==0:print(len(known),'/',expected,flush=True)
        if not args.watch or len(known)==expected:break
        time.sleep(5)
if __name__=='__main__':main()
