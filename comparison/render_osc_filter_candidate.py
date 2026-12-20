#!/usr/bin/env python3
"""Rerender a frozen ablated bank with one native candidate; never refit audio."""
import argparse,json,subprocess,hashlib
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor,as_completed
import numpy as np
from compare import compare,read_wav
from bank import decode_single
from reference_diagnostics import check_recorded_reference_log
import osc_filter_ablation as contract

def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 ap=argparse.ArgumentParser(description=__doc__)
 for flag in ['base','renderer','output']:ap.add_argument('--'+flag,type=Path,required=True)
 ap.add_argument('--section-gain',type=int,choices=(0,1))
 ap.add_argument('--unison-2-to-4',action='store_true',help='Explicit experimental recovered unison taper/pan profile for imported counts2..4 only')
 ap.add_argument('--preset-tool',type=Path,default=Path('build/preset-tool'))
 ap.add_argument('--jobs',type=int,default=2);args=ap.parse_args();base=args.base.resolve();out=args.output.resolve();out.mkdir(exist_ok=True,parents=True)
 original=json.loads((base/'baseline/comparison.json').read_text());resources=original['resources']
 for r in resources.values():
  if digest(Path(r['path']))!=r['sha256']:raise ValueError('Resource changed')
 for name in ['reference','native']:
  if digest(base/'baseline'/f'{name}-events.tsv')!=original['events_sha256'][name]:raise ValueError('Event fixture changed')
 report={'baseline_report_sha256':digest(base/'baseline/comparison.json'),'renderer_sha256':digest(args.renderer),'offset_frames':0,'normalization':'none','section_gain_override':args.section_gain,'unison_2_to_4':args.unison_2_to_4,'patches':[]}
 def render(row):
  identity=row['id'];case=base/'baseline'/identity;matched=case/'matched.syx';ref=case/'ostirus.wav';log=case/'reference.log'
  if digest(matched)!=row['matched_sha256'] or digest(ref)!=row['reference_wav_sha256']:raise ValueError('Baseline mutated')
  check_recorded_reference_log(log,row['reference_log']);contract.validate_readback(matched.read_bytes())
  native_source=matched;_,raw=decode_single(matched.read_bytes());unison_enabled=args.unison_2_to_4 and raw[504] in (1,2,3)
  if unison_enabled:
   native_source=out/f'{identity}.virion'
   with (out/f'{identity}-convert.log').open('w') as conversion_log:subprocess.run([str(args.preset_tool.resolve()),'convert-virus',str(matched),'0',str(native_source)],stdout=conversion_log,stderr=conversion_log,check=True)
   document=native_source.read_text()
   if document.count('ti2UnisonMix 0\n')!=1:raise ValueError('Unexpected existing unison profile')
   native_source.write_text(document.replace('ti2UnisonMix 0\n','ti2UnisonMix 1\n'))
  target=out/f'{identity}.wav';cmd=[str(args.renderer.resolve()),str(target),str(native_source),str(base/'baseline/native-events.tsv'),str(contract.RATE),str(contract.FRAMES),str(contract.BLOCK),*[resources[k]['path'] for k in ['arp','wavetable','classic']]]
  if unison_enabled:cmd += ['--tempo',str(63+raw[144])]
  if args.section_gain is not None:cmd += ['--ti2-section-gain',str(args.section_gain)]
  for key,flag in [('envelope','--ti2-envelopes'),('filter','--ti2-filters'),('ti2_waves','--ti2-waves'),('oscillator','--ti2-oscillators')]:cmd += [flag,resources[key]['path']]
  with (out/f'{identity}.log').open('w') as f:subprocess.run(cmd,stdout=f,stderr=f,check=True,timeout=180)
  rate,x=read_wav(ref);other,y=read_wav(target)
  if rate!=other or x.shape!=y.shape or len(x)!=contract.FRAMES:raise ValueError('Output shape changed')
  a,b=contract.STEADY;metrics=compare(x,y,rate);steady=compare(x[a:b],y[a:b],rate)
  return {'id':identity,'name':row['name'],'metrics':metrics,'steady_metrics':steady,'wav_sha256':digest(target),'byte_identical_baseline':target.read_bytes()==(case/'virion.wav').read_bytes(),'exact_pcm':bool(np.array_equal(x,y)),'experimental_unison_enabled':unison_enabled,'native_source_sha256':digest(native_source),'explicit_host_tempo':63+raw[144] if unison_enabled else None}
 with ThreadPoolExecutor(max_workers=args.jobs) as pool:
  for future in as_completed([pool.submit(render,row) for row in original['patches']]):
   row=future.result();report['patches'].append(row);report['patches'].sort(key=lambda p:p['id']);(out/'comparison.json').write_text(json.dumps(report,indent=2)+'\n')
   if len(report['patches'])%32==0:print(len(report['patches']),'measured',flush=True)
 print('PASS256 candidate renders; comparisons not automatic promotion',flush=True)
if __name__=='__main__':main()
