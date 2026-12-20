#!/usr/bin/env python3
"""Check original Character type versus Off with amount zero; private inputs only."""
import argparse,json,subprocess,sys
from pathlib import Path
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
import osc_filter_ablation as c
from bank import decode_single
from compare import read_wav,compare
from reference_diagnostics import check_reference_log
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--base',type=Path,required=True,help='Frozen reference binary and historical baseline/matched.syx files')
parser.add_argument('--firmware',type=Path,required=True)
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args();base=args.base.resolve()
out=args.output.resolve();out.mkdir(exist_ok=True,parents=True)
selected={}
for source in sorted((base/'baseline').glob('bank*/matched.syx')):
    _,raw=decode_single(source.read_bytes())
    if raw[282] and raw[282] not in selected:selected[raw[282]]=source
rows=[]
for kind,source in sorted(selected.items()):
    name,raw=decode_single(source.read_bytes());waves=[];logs=[]
    for value in (kind,0):
        case=out/f'type{kind}-value{value}';case.mkdir(exist_ok=True)
        payload=bytearray(raw);payload[282]=value
        # Reproduce the historical contract specifically to test its defect.
        for index,neutral in c.OVERRIDES.items():
            if index!=282:payload[index]=neutral
        staged=case/'source.syx';staged.write_bytes(c.encode(payload,source.read_bytes()))
        events=case/'events.tsv'
        lines=[line for line in c.reference_events().splitlines() if line.split()[1:3]!=['parameter','282']]+[f'32768 parameter 282 {value}']
        events.write_text('\n'.join(sorted(lines,key=lambda row:int(row.split()[0])))+'\n')
        wave=case/'reference.wav';state=case/'state.syx';log=case/'reference.log'
        with log.open('w') as stream:
            subprocess.run([str(base/'reference'),'render',str(args.firmware.resolve()),str(staged),str(events),str(c.RATE),str(c.FRAMES),str(c.BLOCK),str(wave),str(state)],stdout=stream,stderr=stream,timeout=180,check=True)
        logs.append(check_reference_log(log))
        _,actual=decode_single(c.current_single(state.read_bytes(),name))
        assert all(actual[index]==neutral for index,neutral in c.OVERRIDES.items() if index!=282)
        assert actual[225]==0 and actual[282]==value
        rate,audio=read_wav(wave);assert rate==c.RATE and len(audio)==c.FRAMES
        waves.append(audio)
    a,b=c.STEADY
    row=dict(type=kind,preset=source.parent.name,amount_raw=0,exact_pcm=bool(np.array_equal(*waves)),steady_exact_pcm=bool(np.array_equal(waves[0][a:b],waves[1][a:b])),maximum_pcm_error=float(np.max(np.abs(waves[0]-waves[1]))),metrics=compare(waves[0][a:b],waves[1][a:b],c.RATE),logs=logs)
    rows.append(row);print(kind,row['exact_pcm'],row['steady_exact_pcm'],flush=True)
report=dict(scope='Original Character type versus Off with raw225=0; same setter timing, all110 isolation controls read back',cases=rows)
(out/'result.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n')
if not rows:raise SystemExit('No nonzero Character types in supplied baseline')
print('Non-null steady Character types:',[row['type'] for row in rows if not row['steady_exact_pcm']])
