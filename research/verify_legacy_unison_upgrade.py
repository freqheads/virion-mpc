#!/usr/bin/env python3
"""Check legacy unison field relocation against owned firmware's program export."""
import argparse,hashlib,json,subprocess,sys
from concurrent.futures import ThreadPoolExecutor,as_completed
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
import osc_filter_ablation as a
from bank import decode_single
from reference_diagnostics import check_reference_log

def main():
 p=argparse.ArgumentParser(description=__doc__)
 for flag in ['base','source','firmware','output']:p.add_argument('--'+flag,type=Path,required=True)
 args=p.parse_args();base=args.base.resolve();out=args.output.resolve();out.mkdir(exist_ok=True,parents=True);original=args.source.read_bytes();_,source=decode_single(original);events=out/'events.tsv';events.write_text(''.join(line+'\n' for line in a.reference_events().splitlines() if int(line.split()[0])<49408));rows=[]
 tasks=[(version,mode) for version in (9,10) for mode in range(8)]+[(version,mode) for version in (11,12) for mode in (0,3)]
 def run(task):
  version,mode=task;case=out/f'v{version}-oldmode{mode}';case.mkdir(exist_ok=True);raw=bytearray(source);raw[0]=version;raw[97:101]=bytes([mode,(mode*17)%128,127-mode*11,13+mode*9]);raw[504:508]=bytes([5,73,31,95]);staged=case/'source.syx';staged.write_bytes(a.ablate(a.encode(raw,original)));log=case/'reference.log';state=case/'state.syx';wav=case/'reference.wav'
  cmd=[str(base/'reference'),'render',str(args.firmware.resolve()),str(staged),str(events),'48000','49408','256',str(wav),str(state)]
  with log.open('w') as f:r=subprocess.run(cmd,stdout=f,stderr=f,timeout=180)
  diagnostics=check_reference_log(log)
  if r.returncode and not(r.returncode==1 and 'Silent reference' in log.read_text()):raise RuntimeError(case.name+' originalfailed: '+str(r.returncode))
  name,_=decode_single(staged.read_bytes());matched=a.current_single(state.read_bytes(),name);actual=a.validate_readback(matched);expected=list(raw[97:101] if version in (9,10) else raw[504:508]);observed=list(actual[504:508]);row={'version':version,'legacy_values':list(raw[97:101]),'conflicting_new_values':list(raw[504:508]),'expected':expected,'observed':observed,'exact':expected==observed,'reference_log':diagnostics,'source_sha256':hashlib.sha256(staged.read_bytes()).hexdigest(),'state_sha256':hashlib.sha256(state.read_bytes()).hexdigest(),'command':cmd,'scope':'actual upgraded stored program values, not unison audio equivalence'};(case/'result.json').write_text(json.dumps(row,indent=2)+'\n');return row
 with ThreadPoolExecutor(max_workers=2) as pool:
  for f in as_completed([pool.submit(run,t) for t in tasks]):
   row=f.result();rows.append(row);(out/'results.json').write_text(json.dumps({'cases':rows},indent=2)+'\n');print(row['version'],row['legacy_values'][0],row['exact'],flush=True)
 if len(rows)!=20 or not all(r['exact'] for r in rows):raise SystemExit('Original migration differs; do not promote a guessed relocation')
 print('PASS20controlledfirmwareupgrades/80storedwords, v9/v10movev11/v12preserve')
if __name__=='__main__':main()
