#!/usr/bin/env python3
"""Replay explicit frozen TI2 source cells with the opt-in SOURCE1 cycle law.

Virion owns the selected cells/controls and interpretation. DSP Lab supplies
external execution, scratch ownership, bounded jobs, WAV/metric/provenance APIs.
No original capture is run here; exact reference audio/readback files are reused.
"""
import argparse
import json
from pathlib import Path
import re

from dsp_lab.campaign import completed_cases
from dsp_lab.provenance import sha256,toolchain,write_json
from dsp_lab.workspace import run_case
from dsp_lab.waveform import compare,read_wav
import edm_source_isolation as source
from reference_diagnostics import check_reference_log
from ti2_phase_consistency import analyze


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--case-list',type=Path,required=True)
    parser.add_argument('--renderer',type=Path,required=True)
    parser.add_argument('--profile',type=int,choices=(0,1),required=True)
    parser.add_argument('--cycle-shapes',type=int,choices=(0,1),
                        help='Optional separate Saw/Pulse extension; requires --profile 1 when enabled')
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--jobs',type=int,default=3)
    args=parser.parse_args();renderer=args.renderer.resolve();output=args.output.resolve()
    if args.cycle_shapes==1 and args.profile!=1:
        parser.error('--cycle-shapes 1 requires --profile 1')
    shape_metadata={}if args.cycle_shapes is None else dict(cycle_shapes_profile=args.cycle_shapes)
    document=json.loads(args.case_list.read_text());cases=document['cases']
    keys=[case['key']for case in cases]
    if len(keys)!=len(set(keys))or any(not re.fullmatch(r'[A-Za-z0-9._-]+',key)for key in keys):
        raise ValueError('Unique TI2 case keys are required')
    output.mkdir(parents=True,exist_ok=False)
    binary_sha=sha256(renderer);list_sha=sha256(args.case_list)
    base=Path(document['base']);resources=json.loads((base/'resources.json').read_text())
    for item in resources.values():
        if sha256(item['path'])!=item['sha256']:raise ValueError('Resource changed')
    write_json(output/'inputs.json',dict(case_list_sha256=list_sha,renderer_sha256=binary_sha,
        adapter_sha256=sha256(__file__),profile=args.profile,resources=resources,dsp_lab=toolchain(),
        command_workspace='DSP Lab owned temporary cwd; all surviving inputs/outputs use absolute paths',
        reference_policy='Reused hash-verified original audio/readbacks; zero new original executions',
        normalization='none',offset_frames=0,**shape_metadata))

    def one(case):
        folder=Path(case['capture']).resolve();receipt=folder/'result.json'
        p=json.loads(receipt.read_text());command=list(p['native_command'])
        if '--ti2-classic-cycle-pitch'in command:
            raise ValueError('Expected the frozen pre-cycle native profile')
        for name,field in (('original.wav','reference_audio_sha256'),('native.wav','native_audio_sha256'),
                ('matched.syx','matched_sha256'),('source.syx','staged_sha256'),
                ('reference.tsv','reference_events_sha256'),('native.tsv','native_events_sha256')):
            if sha256(folder/name)!=p[field]:raise ValueError('Frozen cell artifact changed: '+str(folder/name))
        current=source.prior.isolation.current_single((folder/'state.syx').read_bytes(),p['name'])
        if current!=(folder/'matched.syx').read_bytes():raise ValueError('Current-program readback changed')
        raw=source.validate(current,(folder/'source.syx').read_bytes(),p['source'],
                            {int(key):value for key,value in p.get('edits',{}).items()})
        diagnostics=check_reference_log(folder/'reference.log')
        if diagnostics['emulator_faults']!=0:raise ValueError('Invalid original reference')
        if not p['keytracking_enabled']:raise ValueError('Keytracking must stay enabled')
        target=output/(case['key']+'.wav');log=output/(case['key']+'.log')
        command[0]=str(renderer);command[1]=str(target)
        command+=['--ti2-classic-cycle-pitch',str(args.profile)]
        if args.cycle_shapes is not None:
            command+=['--ti2-classic-cycle-shapes',str(args.cycle_shapes)]
        with log.open('w')as stream:
            process=run_case(command,stdout=stream,stderr=stream,timeout=180,check=False)
        row=dict(key=case['key'],id=p['id'],source=p['source'],mode=p['source_mode'],
            command=command,returncode=process.returncode,log_sha256=sha256(log),
            capture_receipt_sha256=sha256(receipt),reference_audio_sha256=p['reference_audio_sha256'],
            baseline_native_sha256=p['native_audio_sha256'],reference_diagnostics=diagnostics,
            reference_returncode_historical=p.get('reference_returncode'),reference_reused=True,
            status='render_failed'if process.returncode else'measured')
        if process.returncode:return row
        rate,reference=read_wav(folder/'original.wav');other,native=read_wav(target)
        if rate!=other or rate!=48000 or reference.shape!=native.shape or len(native)!=int(command[5]):
            raise ValueError('Candidate audio geometry differs')
        row.update(native_sha256=sha256(target),baseline_unchanged=sha256(target)==p['native_audio_sha256'],
            baseline_full=p['full_metrics'],candidate_full=compare(reference,native,rate),
            expected_scope_match=p['source']==1 and p['source_mode']==0 and
                (raw[17]==0 or (args.cycle_shapes==1 and raw[17]in(64,127)and raw[19]==0)))
        if 'phase_timing_recipe'in p:
            phase_path=Path(case['phase_analysis'])
            phase=json.loads(phase_path.read_text());carriers=[c['carrier_hz']for c in phase['channels']]
            result=analyze(reference,native,rate,p['phase_timing_recipe']['regions'],
                           carrier_hz_by_channel=carriers)
            phase_target=output/(case['key']+'-phase.json');write_json(phase_target,result)
            row.update(phase_sha256=sha256(phase_target),baseline_phase_sha256=sha256(phase_path),
                       pattern=p['phase_timing_recipe']['pattern'],carriers=carriers)
        row['default_compatibility_pass']=bool(args.profile or row['baseline_unchanged'])
        row['scope_compatibility_pass']=bool(not args.profile or row['expected_scope_match']or row['baseline_unchanged'])
        return row

    rows=[]
    for row in completed_cases(one,cases,jobs=args.jobs):
        rows.append(row);write_json(output/(row['key']+'.json'),row)
        if len(rows)%16==0 or len(rows)==len(cases):print(len(rows),'/',len(cases),flush=True)
    if sha256(renderer)!=binary_sha or sha256(args.case_list)!=list_sha:
        raise ValueError('Frozen candidate or case list changed')
    for item in resources.values():
        if sha256(item['path'])!=item['sha256']:raise ValueError('Resource changed during replay')
    summary=dict(planned=len(cases),measured=sum(r['status']=='measured'for r in rows),
        render_failures=sum(r['status']!='measured'for r in rows),
        changed=sum(not r.get('baseline_unchanged',False)for r in rows if r['status']=='measured'),
        compatibility_failures=sum(not r.get('default_compatibility_pass',False)or
            not r.get('scope_compatibility_pass',False)for r in rows if r['status']=='measured'))
    write_json(output/'summary.json',dict(summary=summary,profile=args.profile,renderer_sha256=binary_sha,
        case_list_sha256=list_sha,cases=sorted(rows,key=lambda r:r['key']),
        acceptance='Functional measurements and explicit scope/default invariants; no automatic sonic match verdict',**shape_metadata))
    print(json.dumps(summary),flush=True)
    if summary['render_failures']or summary['compatibility_failures']:
        parser.exit(1,'Candidate replay retains failures; inspect the report.\n')


if __name__=='__main__':main()
