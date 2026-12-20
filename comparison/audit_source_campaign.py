#!/usr/bin/env python3
"""Audit actual worker receipts and independently recompute source interventions."""
import argparse,hashlib,json
from pathlib import Path
import numpy as np
from compare import read_wav
from reference_diagnostics import check_recorded_reference_log
import source_isolation as c

def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def names(value):
    if isinstance(value,str):return {value} if value.startswith('/root/') else set()
    if isinstance(value,dict):return set().union(*(names(v) for v in value.values())) if value else set()
    if isinstance(value,list):return set().union(*(names(v) for v in value)) if value else set()
    return set()

def audit(base):
    campaign=base/'campaign';freeze=json.loads((base/'freeze.json').read_text());errors=[];rows=[];identities={};paired=0
    if sha(Path(freeze['firmware']))!=freeze['firmware_sha256']:errors.append('Original firmware differs')
    for file,key in [('reference','reference_sha256'),('native-baseline','native_sha256'),('template.syx','template_sha256')]:
        if sha(base/file)!=freeze[key]:errors.append('Frozen input differs: '+file)
    for file,digest in freeze['harness_sha256'].items():
        if sha(base/'harness'/file)!=digest:errors.append('Frozen harness differs: '+file)
    for item in json.loads((base/'resources.json').read_text()).values():
        if sha(Path(item['path']))!=item['sha256']:errors.append('Frozen resource differs')
    roots={row['id']:row['actual_identity'] for row in json.loads((campaign/'bootstrap-spawns.json').read_text())+json.loads((campaign/'root-spawns.json').read_text())}
    resumes={row['id']:row for row in json.loads((campaign/'root-resumes.json').read_text())} if (campaign/'root-resumes.json').exists() else {}
    bootstrap={1:('worker001','result.json'),2:('worker002','recovery-result.json'),3:('worker003','result.json')}
    for number in range(1,101):
        row=dict(id=number,actual_identity=None,completed=False,paired_conditions=0)
        try:
            if number in bootstrap:
                folder,file=bootstrap[number];path=base/'bootstrap'/folder/file
                if not path.exists():rows.append(row);continue
                report=json.loads(path.read_text());actual=roots[number]
                if actual not in names(report):raise ValueError('Bootstrap identity absent from report')
                identities[number]=actual;row.update(actual_identity=actual,completed=True,report_sha256=sha(path),kind='bootstrap')
                rows.append(row);continue
            folder=campaign/f'worker{number:03d}';identity=folder/'identity.json'
            if not identity.exists():rows.append(row);continue
            identities[number]=json.loads(identity.read_text())['actual_identity'];actual=identities[number];row['actual_identity']=actual
            if number in roots:
                if actual!=roots[number]:raise ValueError('Root spawn receipt differs')
            elif number in resumes:
                if actual!=resumes[number]['actual_identity']:raise ValueError('Root resume receipt differs')
                rejected=json.loads((campaign/f'worker{number-2:03d}'/'successor.json').read_text())
                if names(rejected):raise ValueError('Resume duplicates a successful predecessor spawn')
            else:
                previous=campaign/f'worker{number-2:03d}'/'successor.json'
                if actual not in names(json.loads(previous.read_text())):raise ValueError('Actual predecessor receipt absent')
            report_path=folder/'report.json'
            if not report_path.exists():rows.append(row);continue
            report=json.loads(report_path.read_text());measurement=folder/'measurement.json';task=json.loads((folder/'task.json').read_text())
            if report['actual_identity']!=actual or not report['completed']:raise ValueError('Worker report identity/status differs')
            if sha(measurement)!=report['measurement_sha256']:raise ValueError('Measurement hash differs')
            if not (folder/'report.md').read_text().strip():raise ValueError('Human report empty')
            result=json.loads(measurement.read_text());audio={}
            if result['task_sha256']!=sha(folder/'task.json'):raise ValueError('Task hash differs')
            for condition in ['base','alternate']:
                path=folder/condition;probe=json.loads((path/'result.json').read_text());edits={int(k):v for k,v in task[condition].items()}
                for file,key in [('source.syx','source_sha256'),('matched.syx','matched_sha256'),('reference.tsv','reference_events_sha256'),('native.tsv','native_events_sha256'),('original.wav','reference_audio_sha256'),('native.wav','native_audio_sha256')]:
                    if sha(path/file)!=probe[key]:raise ValueError('Probe artifact hash differs: '+file)
                c.validate((path/'matched.syx').read_bytes(),edits)
                if (path/'reference.tsv').read_text()!=c.events(edits,task['note']):raise ValueError('Reference setter/note schedule differs')
                if (path/'native.tsv').read_text()!=c.native_events(task['note']):raise ValueError('Native note schedule differs')
                check_recorded_reference_log(path/'reference.log',probe['reference_log'])
                audio[condition]={}
                for kind,file in [('original','original.wav'),('native','native.wav')]:
                    rate,samples=read_wav(path/file)
                    if rate!=c.RATE or len(samples)!=c.FRAMES:raise ValueError('Sample format differs')
                    audio[condition][kind]=samples
            start,end=c.STEADY;interventions={}
            for kind in ['original','native']:
                a,b=audio['base'][kind],audio['alternate'][kind]
                changes=dict(changed_samples=int(np.count_nonzero(a!=b)),steady_changed_samples=int(np.count_nonzero(a[start:end]!=b[start:end])),maximum_absolute_error=float(np.max(np.abs(a-b))))
                if changes!=result['interventions'][kind]:raise ValueError('Independent PCM intervention differs')
                interventions[kind]=changes
            paired+=2;row.update(completed=True,paired_conditions=2,domain=task['domain'],source=task['source'],mode=task['mode'],note=task['note'],report_sha256=sha(report_path),measurement_sha256=sha(measurement),interventions=interventions,kind='paired source intervention')
        except Exception as error:errors.append(f'worker{number:03d}: {error}')
        rows.append(row)
    if len(set(identities.values()))!=len(identities):errors.append('Duplicate actual worker identity')
    return dict(scope=c.SCOPE,baseline=freeze['source_commit'],summary=dict(requested_workers=100,actual_unique_identities=len(set(identities.values())),completed_reports=sum(row['completed'] for row in rows),audited_paired_conditions=paired,errors=len(errors)),errors=errors,workers=rows)

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--require-complete',action='store_true');args=parser.parse_args();report=audit(args.base.resolve());args.output.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report['summary']))
    if report['errors'] or args.require_complete and report['summary']['completed_reports']!=100:raise SystemExit(1)
if __name__=='__main__':main()
