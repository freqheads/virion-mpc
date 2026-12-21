#!/usr/bin/env python3
"""Run a frozen TI2 round6 silent-gap source assignment.

The device adapter owns capture, controls and event encoding. DSP Lab owns
provenance, WAV I/O and measurements. This module adds only the predeclared
TI2 source-history policy; it never aligns, normalizes or selects tolerances.
"""
import argparse
import json
from pathlib import Path
import sys


def control_receipt(folder,template,slot,source,sha256):
    from bank import decode_single
    from reference_diagnostics import check_reference_log
    folder=Path(folder)
    name,_=decode_single(template)
    current=source.prior.isolation.current_single((folder/'state.syx').read_bytes(),name)
    if current!=(folder/'matched.syx').read_bytes():
        raise ValueError('Executed current-program readback differs from matched program')
    actual=source.validate(current,template,slot['source'],{})
    neutral=source.prior.isolation.OVERRIDES
    controls=source.controls(template,slot['source'],{})
    setters=[line.split()for line in (folder/'reference.tsv').read_text().splitlines()
             if ' parameter 'in line]
    if (len(neutral)!=116 or len(controls)!=54 or len(setters)!=169 or
            any(row[2]=='129'for row in setters)or actual[282]!=0):
        raise ValueError('Unexpected round6 source isolation/readback protocol')
    return dict(neutral_readback={str(k):actual[k]for k in neutral},
        source_shared_readback={str(k):actual[k]for k in controls},
        parameter_schedule=[[int(row[0]),int(row[2])]for row in setters],
        setter_count=len(setters),state_sha256=sha256(folder/'state.syx'),
        diagnostics=check_reference_log(folder/'reference.log'))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assignment',type=Path,required=True)
    parser.add_argument('--assignment-sha256',required=True)
    parser.add_argument('--stage',choices=('audit','capture','analyze'),required=True)
    parser.add_argument('--readiness',type=Path)
    parser.add_argument('--readiness-sha256')
    args=parser.parse_args()
    assignment=json.loads(args.assignment.read_text())
    binding=assignment['binding'];base=Path(binding['base'])
    # Explicit immutable Virion adapter capsule, never a DSP Lab fallback.
    sys.path.insert(0,binding['import_only'])
    from dsp_lab.provenance import sha256,toolchain,write_json
    from dsp_lab.waveform import compare,read_wav,stats
    import edm_phase_timing as timing
    import edm_source_isolation as source
    if sha256(args.assignment)!=args.assignment_sha256:
        raise ValueError('Assignment changed')
    output=Path(assignment['private_output']);output.mkdir(parents=True,exist_ok=True)
    shared=json.loads(Path(binding['input_manifest']).read_text())
    if sha256(binding['input_manifest'])!=binding['input_manifest_sha256']:
        raise ValueError('Frozen input manifest changed')
    for name,digest in shared['files'].items():
        if sha256(name)!=digest:raise ValueError('Frozen input changed: '+name)
    if args.stage=='capture':
        if args.readiness is None or args.readiness_sha256 is None:
            raise ValueError('Root readiness receipt and digest required before a new original capture')
        if sha256(args.readiness)!=args.readiness_sha256:
            raise ValueError('Readiness receipt changed')
        ready=json.loads(args.readiness.read_text())
        if (ready.get('captures_allowed')is not True or
                ready.get('assignment_sha256s',{}).get(assignment['actual_identity'])!=args.assignment_sha256):
            raise ValueError('Root has not authorized this frozen source assignment')
    slots={(s['preset_id'],s['source']):s for s in assignment['source_slots']}
    audit_path=output/'shard-input-audit.json'
    baseline={}
    for key,slot in slots.items():
        old=slot['baseline'];folder=Path(old['capture'])
        for name,digest in old['files'].items():
            if sha256(name)!=digest:raise ValueError('Reused baseline artifact changed: '+name)
        template=(base/'presets'/(slot['preset_id']+'.syx')).read_bytes()
        receipt=json.loads((folder/'result.json').read_text())
        if (receipt['phase_timing_recipe']!=json.loads(json.dumps(timing.recipe()))or
                receipt['reference_returncode']not in (0,1)or receipt['native_returncode']!=0):
            raise ValueError('Expected qualified released-three-note original baseline')
        controls=control_receipt(folder,template,slot,source,sha256)
        phase=json.loads(Path(old['phase_analysis']).read_text())
        baseline[key]=dict(slot=slot,controls=controls,carriers=[c['carrier_hz']for c in phase['channels']])
    if not audit_path.exists():
        write_json(audit_path,dict(actual_identity=assignment['actual_identity'],
            assignment_sha256=args.assignment_sha256,script_sha256=sha256(__file__),
            input_manifest_sha256=binding['input_manifest_sha256'],dsp_lab=toolchain(),
            baselines=[dict(preset_id=k[0],source=k[1],control_receipt=v['controls'],
                reference_reused=True,native_reused=True,scope='Qualified R5 released original and compatible v3 cycle1 native; zero new baseline executions')
                for k,v in baseline.items()]))
    elif json.loads(audit_path.read_text())['assignment_sha256']!=args.assignment_sha256:
        raise ValueError('Output belongs to a different assignment')
    if args.stage=='audit':
        print('AUDIT',len(slots),'qualified released baselines; no new captures',flush=True);return

    attempts_path=output/'shard-capture-attempts.json'
    cases=assignment['fresh_contrast_conditions']
    if args.stage=='capture':
        if attempts_path.exists():raise ValueError('Fresh capture attempts required; retain failed attempts')
        attempts=[]
        for ordinal,case in enumerate(cases,1):
            key=(case['id'],case['source']);slot=slots[key]
            folder=output/f"contrast-{case['id']}-osc{case['source']}-{case['pattern']}"
            if folder.exists():raise ValueError('Fresh capture directory required')
            attempt=dict(case=case,output=str(folder),status='running')
            attempts.append(attempt);write_json(attempts_path,attempts)
            print('CAPTURE',ordinal,len(cases),folder.name,flush=True)
            try:
                result=timing.capture(base,case['id'],case['source'],folder,note=69,pattern=case['pattern'])
                template=(base/'presets'/(case['id']+'.syx')).read_bytes()
                receipt=control_receipt(folder,template,slot,source,sha256)
                if receipt['parameter_schedule']!=baseline[key]['controls']['parameter_schedule']:
                    raise ValueError('Setter times or addresses changed from released baseline')
                write_json(folder/'control-audit.json',receipt)
                attempt.update(status='completed',reference_returncode=result['reference_returncode'],
                    native_returncode=result['native_returncode'],result_sha256=sha256(folder/'result.json'),
                    reference_command=result['reference_command'],native_command=result['native_command'])
            except Exception as error:
                attempt.update(status='failed',error=repr(error));write_json(attempts_path,attempts);raise
            write_json(attempts_path,attempts)
        print('CAPTURE COMPLETE',len(attempts),flush=True);return

    import dsp_lab.metrics
    import numpy as np
    from ti2_phase_consistency import analyze
    phase_environment=json.loads(Path(binding['phase_environment']).read_text())
    if sha256(dsp_lab.metrics.__file__)!=phase_environment['metrics_module_sha256']:
        raise ValueError('Use the frozen175932 phase-analysis interpreter')
    attempts=json.loads(attempts_path.read_text())
    if len(attempts)!=len(cases)or any(a['status']!='completed'for a in attempts):
        raise ValueError('Incomplete captures retained; no silent exclusions')
    rows=[];audio={}
    for key,value in baseline.items():
        old=value['slot']['baseline'];rate,original=read_wav(Path(old['capture'])/'original.wav')
        other,native=read_wav(old['native_audio'])
        if rate!=other or rate!=48000 or original.shape!=native.shape or len(original)!=timing.FRAMES:
            raise ValueError('Reused baseline geometry differs')
        audio[key]=(original,native)
        phase=analyze(original,native,rate,timing.REGIONS,carrier_hz_by_channel=value['carriers'])
        path=output/f'baseline-{key[0]}-osc{key[1]}-phase.json'
        if path.exists():raise ValueError('Fresh baseline analysis required')
        write_json(path,phase)
    for attempt in attempts:
        case=attempt['case'];key=(case['id'],case['source']);folder=Path(attempt['output'])
        if sha256(folder/'result.json')!=attempt['result_sha256']:raise ValueError('Capture receipt changed')
        capture=json.loads((folder/'result.json').read_text());settings=capture['phase_timing_recipe']
        rate,original=read_wav(folder/'original.wav');other,native=read_wav(folder/'native.wav')
        if rate!=other:raise ValueError('Audio rates differ')
        phase=analyze(original,native,rate,settings['regions'],carrier_hz_by_channel=baseline[key]['carriers'])
        path=folder/'phase-analysis.json'
        if path.exists():raise ValueError('Fresh phase analysis required')
        write_json(path,phase)
        paired={};base_audio=audio[key]
        for engine,prior,current in [('reference',base_audio[0],original),('native',base_audio[1],native)]:
            regions=[]
            for ordinal,((a,b),(c,d))in enumerate(zip(timing.REGIONS,settings['regions'])):
                regions.append(dict(note_ordinal=ordinal,baseline_region=[a,b],contrast_region=[c,d],
                    exact_pcm_null=bool(np.array_equal(prior[a:b],current[c:d])),
                    comparison=compare(prior[a:b],current[c:d],rate)))
            paired[engine]=dict(first_held_causal_null=regions[0]['exact_pcm_null'],held_regions=regions)
        rows.append(dict(case=case,output=str(folder),phase_sha256=sha256(path),
            full_stats=dict(reference=stats(original),native=stats(native)),
            paired_history=paired,carriers=baseline[key]['carriers']))
        print('ANALYZE',folder.name,flush=True)
    write_json(output/'shard-functional-measurements.json',dict(actual_identity=assignment['actual_identity'],
        assignment_sha256=args.assignment_sha256,script_sha256=sha256(__file__),dsp_lab=toolchain(),
        metrics_sha256=sha256(dsp_lab.metrics.__file__),measurements=rows,
        scope='Reused512released originals/compatible native baselines across all shards; fresh gap+1/+64 pairs; fixed primary second-note carriers; first-held same-engine null diagnostic only; no fits or automatic fidelity verdict'))
    print('ANALYSIS COMPLETE',len(rows),flush=True)


if __name__=='__main__':main()
