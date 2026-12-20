#!/usr/bin/env python3
"""Independently audit actual worker identities, handoffs and paired probe files."""
import argparse,hashlib,json
import numpy as np
from pathlib import Path
from bank import decode_single
from compare import read_wav
from reference_diagnostics import check_recorded_reference_log
import osc_filter_ablation as contract

def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def canonical(data):
 values=[v for v in data.values() if isinstance(v,str) and v.startswith('/root/')]
 if len(values)!=1:raise ValueError('Expected one actual canonical identity')
 return values[0]
def receipt_names(value):
 if isinstance(value,str):return [value] if value.startswith('/root/') else []
 if isinstance(value,dict):return sum((receipt_names(v) for v in value.values()),[])
 if isinstance(value,list):return sum((receipt_names(v) for v in value),[])
 return []
def audit(base):
 base=base.resolve();campaign=base/'campaign';baseline=json.loads((base/'baseline/comparison.json').read_text());errors=[];identities={};rows=[]
 for key,path in [('reference_binary_sha256',base/'reference'),('native_binary_sha256',base/'native-baseline')]:
  if digest(path)!=baseline[key]:errors.append('Frozen binary changed: '+key)
 for resource in baseline['resources'].values():
  if digest(Path(resource['path']))!=resource['sha256']:errors.append('Frozen resource changed')
 for n in range(1,101):
  folder=campaign/f'agent{n:03d}';identity=folder/'identity.json';report=folder/'report.json';row={'id':n,'spawned_identity':False,'completed_report':False,'validated_conditions':0}
  try:
   if identity.exists():
    data=json.loads(identity.read_text());name=canonical(data)
    if name in identities.values():raise ValueError('Duplicate canonical agent')
    identities[n]=name;row.update(spawned_identity=True,canonical_identity=name,identity_sha256=digest(identity))
   if not report.exists():rows.append(row);continue
   if not identity.exists():raise ValueError('Report without actual identity')
   json.loads(report.read_text())
   if not (folder/'report.md').read_text().strip():raise ValueError('Missing human-readable report')
   task=json.loads((folder/'task.json').read_text());source=Path(task['source']);_,original=decode_single(source.read_bytes());condition_rows=[];audio_conditions={}
   for condition in ['base','alternate']:
    path=folder/condition;result=path/'result.json';probe=json.loads(result.read_text());log=path/'reference.log';matched=path/'matched.syx';staged=path/'source.syx'
    check_recorded_reference_log(log,probe['reference_log']);_,actual=decode_single(matched.read_bytes())
    # Audit the frozen campaign protocol, including historical defects, rather
    # than silently applying a newer isolation contract to archived evidence.
    for key,value in baseline['ablation_overrides'].items():
     if actual[int(key)]!=value:raise ValueError('Frozen isolation control differs')
    for name,key in [('source.syx','staged_sha256'),('matched.syx','matched_sha256'),('reference.wav','reference_audio_sha256'),('native.wav','native_audio_sha256')]:
     if digest(path/name)!=probe[key]:raise ValueError('Probe file hash differs: '+name)
    if digest(source)!=probe['source_sha256']:raise ValueError('Probe source hash differs')
    changes={int(k):v for k,v in probe['changes'].items()}
    if task['field'] not in changes:raise ValueError('Assigned control not probed')
    if condition=='base' and changes[task['field']]!=original[task['field']]:raise ValueError('Baseline does not use actual source control')
    if any(actual[i]!=v for i,v in changes.items()):raise ValueError('Requested parameter not retained')
    if any(changes.get(int(i))!=v for i,v in task['common_edits'].items()):raise ValueError('Common edit missing')
    audio_conditions[condition]={}
    for wav in ['reference.wav','native.wav']:
     rate,audio=read_wav(path/wav)
     if rate!=contract.RATE or len(audio)!=contract.FRAMES:raise ValueError('Probe WAV format differs')
     audio_conditions[condition][wav]=audio
    condition_rows.append({'condition':condition,'field_value':changes[task['field']],'result_sha256':digest(result),'reference_log_sha256':probe['reference_log']['sha256'],'original_faults':0})
   if condition_rows[0]['field_value']==condition_rows[1]['field_value']:raise ValueError('No actual intervention')
   interventions={}
   a,b=contract.STEADY
   for kind,wav in [('original','reference.wav'),('native','native.wav')]:
    x=audio_conditions['base'][wav];y=audio_conditions['alternate'][wav]
    interventions[kind]={'full_changed_samples':int(np.count_nonzero(x!=y)),'steady_changed_samples':int(np.count_nonzero(x[a:b]!=y[a:b])),'maximum_absolute_error':float(np.max(np.abs(y-x)))}
   row.update(completed_report=True,report_sha256=digest(report),validated_conditions=2,conditions=condition_rows,independent_interventions=interventions)
  except Exception as error:errors.append(f'agent{n:03d}: {error}')
  rows.append(row)
 for n,name in identities.items():
  try:
   if n in (1,2):
    roots=json.loads((campaign/'root-spawns.json').read_text());expected=next(row['actual_identity'] for row in roots if row['id']==n)
    if expected!=name:raise ValueError('Root receipt mismatch')
   else:
    receipt=campaign/f'agent{n-2:03d}/successor.json'
    if name not in receipt_names(json.loads(receipt.read_text())):raise ValueError('Predecessor handoff mismatch')
  except Exception as error:errors.append(f'agent{n:03d} receipt: {error}')
 return {'scope':'actual identities and independent file/hash/readback/log audit, not a proof of every worker interpretation','summary':{'planned_tasks':100,'actual_unique_identities':len(identities),'completed_reports':sum(row['completed_report'] for row in rows),'validated_conditions':sum(row['validated_conditions'] for row in rows),'errors':len(errors)},'errors':errors,'workers':rows}
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--base',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--require-complete',action='store_true');args=p.parse_args();report=audit(args.base);args.output.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report['summary']));
 if report['errors'] or args.require_complete and report['summary']['completed_reports']!=100:raise SystemExit(1)
if __name__=='__main__':main()
