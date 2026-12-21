#!/usr/bin/env python3
"""Apply a frozen Virion round5 source assignment using its explicit capsule.

TI2 controls, recipes and interpretation belong here; capture and analysis use
the existing adapters and DSP Lab. Investigators still own their conclusions
and final identity/result receipts. No retry or threshold is selected here.
"""
import argparse
import json
from pathlib import Path
import sys


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assignment',type=Path,required=True)
    parser.add_argument('--assignment-sha256',required=True)
    parser.add_argument('--stage',choices=('audit','capture','analyze'),required=True)
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    assignment=json.loads(args.assignment.read_text())
    binding=assignment['binding'];base=Path(binding['base'])
    output=args.output or Path(assignment['private_output'])
    output.mkdir(parents=True,exist_ok=True)
    # Explicit immutable Virion capsule, never a fallback DSP Lab import.
    sys.path.insert(0,binding['import_only'])
    from dsp_lab.provenance import sha256,toolchain,write_json
    from dsp_lab.waveform import read_wav,stats
    import edm_phase_timing as timing
    import edm_source_isolation as source
    from reference_diagnostics import check_reference_log
    if sha256(args.assignment)!=args.assignment_sha256:
        raise ValueError('Assignment changed')

    def control_receipt(folder,slot,edits=None):
        template=(base/'presets'/(slot['preset_id']+'.syx')).read_bytes()
        from bank import decode_single
        name,_=decode_single(template)
        current=source.prior.isolation.current_single((folder/'state.syx').read_bytes(),name)
        if current!=(folder/'matched.syx').read_bytes():
            raise ValueError('Executed readback differs from matched program')
        actual=source.validate(current,template,slot['source'],edits)
        neutral=source.prior.isolation.OVERRIDES
        controls=source.controls(template,slot['source'],edits)
        setters=[line.split()for line in (folder/'reference.tsv').read_text().splitlines()
                 if ' parameter 'in line]
        if len(neutral)!=116 or len(controls)!=54 or len(setters)!=169 or any(row[2]=='129'for row in setters):
            raise ValueError('Unexpected round5 source protocol')
        return dict(neutral_readback={str(k):actual[k]for k in neutral},
            source_shared_readback={str(k):actual[k]for k in controls},
            parameter_schedule=[[int(row[0]),int(row[2])]for row in setters],
            setter_count=len(setters),state_sha256=sha256(folder/'state.syx'),
            diagnostics=check_reference_log(folder/'reference.log'))

    cases=[('primary',case)for case in assignment['fresh_primary_conditions']]
    cases += [('contrast',case)for case in assignment['fresh_contrast_conditions']]
    slots={(s['preset_id'],s['source']):s for s in assignment['source_slots']}
    if args.stage in ('audit','capture'):
        audit_path=output/'shard-input-audit.json'
        if audit_path.exists():
            raise ValueError('Use fresh assignment output; retain earlier attempts')
        expected={base/'freeze.json':binding['freeze_sha256'],
            base.parent/'readiness.json':binding['readiness_sha256'],
            Path(binding['adapter_manifest']):binding['adapter_manifest_sha256'],
            Path(binding['phase_policy']):binding['phase_policy_sha256'],
            Path(binding['phase_environment']):binding['phase_environment_sha256']}
        capsule=json.loads(Path(binding['adapter_manifest']).read_text())
        expected.update({Path(binding['import_only'])/name:digest for name,digest in capsule['files'].items()})
        freeze=json.loads((base/'freeze.json').read_text())
        expected.update({base/'reference':freeze['reference_sha256'],
            base/'native-baseline':freeze['native_sha256'],Path(freeze['firmware']):freeze['firmware_sha256']})
        resources=json.loads((base/'resources.json').read_text())
        expected.update({Path(value['path']):value['sha256']for value in resources.values()})
        for slot in slots.values():
            expected[base/'presets'/(slot['preset_id']+'.syx')]=slot['matched_sha256']
            expected[base/'original-presets'/(slot['preset_id']+'.syx')]=slot['original_editbuffer_sha256']
        for path,digest in expected.items():
            if sha256(path)!=digest:raise ValueError('Frozen input changed: '+str(path))
        baseline=json.loads((base/'baseline/comparison.json').read_text())['cases']
        baseline_rows=[]
        for key,slot in slots.items():
            identity=f'{key[0]}-osc{key[1]}'
            folder=base/'baseline'/identity
            receipt=json.loads((folder/'result.json').read_text())
            if receipt!=baseline[identity] or not receipt['reference_reused'] or not receipt['native_fresh_round5']:
                raise ValueError('Unexpected reused-original/fresh-native baseline receipt')
            if not receipt['static_trial_byte_compatibility'] or receipt['native_profile']!=freeze['native_profile']:
                raise ValueError('Baseline native profile changed')
            for field,filename in (('reference_audio_sha256','original.wav'),('native_audio_sha256','native.wav'),
                    ('matched_sha256','matched.syx'),('staged_sha256','source.syx'),
                    ('reference_events_sha256','reference.tsv'),('native_events_sha256','native.tsv')):
                if sha256(folder/filename)!=receipt[field]:raise ValueError('Baseline artifact changed')
            baseline_rows.append(dict(key=identity,receipt_sha256=sha256(folder/'result.json'),
                control_receipt=control_receipt(folder,slot),original_reused=True,native_fresh_round5=True))
        write_json(audit_path,dict(actual_identity=assignment['actual_identity'],
            assignment_sha256=args.assignment_sha256,script_sha256=sha256(__file__),
            dsp_lab=toolchain(),frozen_inputs={str(k):v for k,v in expected.items()},
            baseline=baseline_rows,baseline_scope='Historical single-note originals reused; not new timing captures'))
        print('AUDIT',len(slots),'source baselines; all frozen inputs unchanged',flush=True)
    if args.stage=='audit':return
    attempts_path=output/'shard-capture-attempts.json'
    if args.stage=='capture':
        if attempts_path.exists():raise ValueError('Fresh capture attempts required')
        attempts=[];schedule=None
        for ordinal,(kind,case)in enumerate(cases,1):
            folder=output/f"{kind}-{case['id']}-osc{case['source']}-{case['pattern']}"
            if folder.exists():raise ValueError('Fresh capture directory required')
            attempt=dict(kind=kind,case=case,output=str(folder),status='running')
            attempts.append(attempt);write_json(attempts_path,attempts)
            print('CAPTURE',ordinal,len(cases),folder.name,flush=True)
            try:
                result=timing.capture(base,case['id'],case['source'],folder,note=case['note'],
                                      pattern=case['pattern'],edits=case['edits'])
                receipt=control_receipt(folder,slots[(case['id'],case['source'])],case['edits'])
                if schedule is None:schedule=receipt['parameter_schedule']
                if receipt['parameter_schedule']!=schedule:raise ValueError('Source setter schedule changed')
                write_json(folder/'control-audit.json',receipt)
                attempt.update(status='completed',reference_returncode=result['reference_returncode'],
                    native_returncode=result['native_returncode'],result_sha256=sha256(folder/'result.json'),
                    reference_command=result['reference_command'],native_command=result['native_command'])
            except Exception as error:
                attempt.update(status='failed',error=repr(error))
                write_json(attempts_path,attempts)
                raise
            write_json(attempts_path,attempts)
        print('CAPTURE COMPLETE',len(attempts),flush=True)
        return

    from ti2_phase_consistency import analyze
    import dsp_lab.metrics
    environment=json.loads(Path(binding['phase_environment']).read_text())
    if sha256(dsp_lab.metrics.__file__)!=environment['metrics_module_sha256']:
        raise ValueError('Phase metric implementation changed')
    attempts=json.loads(attempts_path.read_text())
    if len(attempts)!=len(cases)or any(a['status']!='completed'for a in attempts):
        raise ValueError('Incomplete captures retained; no silent exclusions')
    primary={};rows=[]
    for attempt in attempts:
        folder=Path(attempt['output']);case=attempt['case'];key=(case['id'],case['source'])
        capture=json.loads((folder/'result.json').read_text())
        if sha256(folder/'result.json')!=attempt['result_sha256']:raise ValueError('Capture receipt changed')
        rate,reference=read_wav(folder/'original.wav');other,native=read_wav(folder/'native.wav')
        if rate!=other:raise ValueError('Audio rates differ')
        kwargs={}
        if attempt['kind']=='contrast':
            kwargs['carrier_hz_by_channel']=[c['carrier_hz']for c in primary[key]['channels']]
        phase=analyze(reference,native,rate,capture['phase_timing_recipe']['regions'],**kwargs)
        path=folder/'phase-analysis.json'
        if path.exists():raise ValueError('Fresh phase analysis required')
        write_json(path,phase)
        if attempt['kind']=='primary':primary[key]=phase
        scalar=dict(kind=attempt['kind'],case=case,output=str(folder),phase_sha256=sha256(path),
            full_stats=dict(reference=stats(reference),native=stats(native)),channels=[])
        for channel in phase['channels']:
            c=dict(channel=channel['channel'],carrier_hz=channel['carrier_hz'],notes=[])
            for note in channel['notes']:
                n=dict(note_ordinal=note['note_ordinal'])
                for engine in ('reference','native'):
                    value=note[engine]
                    n[engine]={k:value[k]for k in ('dominant_component','conditional_rate_summary_hz',
                        'conditional_period_summary_frames','valid_rate_rows','undefined_rate_rows')}
                c['notes'].append(n)
            scalar['channels'].append(c)
        rows.append(scalar)
        print('ANALYZE',folder.name,flush=True)
    write_json(output/'shard-functional-measurements.json',dict(actual_identity=assignment['actual_identity'],
        assignment_sha256=args.assignment_sha256,script_sha256=sha256(__file__),dsp_lab=toolchain(),
        metrics_sha256=sha256(dsp_lab.metrics.__file__),measurements=rows,
        scope='All3 held regions/both channels; primary second-note carriers reused; no fitting/automatic fidelity verdict'))
    print('ANALYSIS COMPLETE',len(rows),flush=True)


if __name__=='__main__':main()
