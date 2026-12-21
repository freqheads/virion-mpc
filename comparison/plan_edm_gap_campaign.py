#!/usr/bin/env python3
"""Freeze Virion round6 gap-history assignments from R5's score-free slots.

This is TI2 fixture/ownership policy. DSP Lab supplies hashes and atomic JSON.
No investigator is launched or counted and no renderer is executed here.
"""
import argparse
from collections import Counter
from datetime import datetime,timezone
import json
from pathlib import Path
import shutil
import sys


PROFILE=['--ti2-classic-keyfollow','1','--ti2-classic-pitch','1',
         '--ti2-high-fine-pitch','1','--ti2-fine-base','1',
         '--ti2-resident-wave','0','--ti2-classic-cycle-pitch','1']


def source_shard_groups(prior):
    """Retain all previous frozen ownership groups; never inspect scores."""
    shards=prior['shards']
    if [s['investigator']for s in shards]!=list(range(11,99)):
        raise ValueError('Expected88 ordered prior source shards011..098')
    groups=[[(identity,int(source))for identity,source in s['source_slots']]for s in shards]
    flat=[slot for group in groups for slot in group]
    if (len(flat)!=512 or len(set(flat))!=512 or
            Counter(map(len,groups))!=Counter({6:72,5:16})or
            any(source not in (1,2)for _,source in flat)):
        raise ValueError('Expected disjoint512source slots in72six+16five groups')
    return groups


def main():
    from dsp_lab.provenance import sha256,toolchain,write_json
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root',type=Path,required=True)
    parser.add_argument('--round5',type=Path,required=True)
    parser.add_argument('--compatibility-receipt',type=Path,required=True)
    args=parser.parse_args();root=args.root.absolute();prior_root=args.round5.absolute()
    campaign=root/'private/ti2-functional-phase-round6';base=campaign/'frozen-main40e'
    prior=prior_root/'private/ti2-functional-phase-round5';old=prior/'frozen-main18c'
    compatibility=json.loads(args.compatibility_receipt.read_text())
    if (compatibility['status']!='PASS_BINARY_AND_ALL_TRANSITIVE_SOURCE_BYTE_IDENTICAL'or
            sha256(compatibility['renderer'])!=compatibility['renderer_sha256']):
        raise ValueError('Root binary/source compatibility proof required')
    plan_path=prior/'source-shard-assignments-frozen-v1.json'
    groups=source_shard_groups(json.loads(plan_path.read_text()))
    cases_path=prior/'root-cycle-timing600-cases-v1.json'
    cases=json.loads(cases_path.read_text())['cases']
    v3=prior/'cycle-pitch-joint-main742-v3'
    v3_summary_path=v3/'timing600-on/summary.json'
    v3_summary=json.loads(v3_summary_path.read_text())
    if (v3_summary['renderer_sha256']!=compatibility['renderer_sha256']or
            v3_summary['summary']['render_failures']or v3_summary['summary']['compatibility_failures']):
        raise ValueError('Qualified prior native replay required')
    replay={r['key']:r for r in v3_summary['cases']}
    inventory=json.loads((old/'inventory.json').read_text())
    sources={(s['preset_id'],s['source']):s for s in inventory['sources']}
    if set(sources)!=set(slot for group in groups for slot in group):
        raise ValueError('Prior assignments do not cover the canonical inventory')
    sys.path.insert(0,str(root/'comparison'))
    import edm_phase_timing as timing
    import edm_source_isolation as source
    from run_edm_gap_shard import control_receipt
    baselines={};baseline_audit=[]
    for cell in cases:
        folder=Path(cell['capture']);receipt_path=folder/'result.json'
        receipt=json.loads(receipt_path.read_text())
        if receipt['phase_timing_recipe']['pattern']!='released':continue
        key=(receipt['id'],receipt['source']);row=replay[cell['key']]
        if key in baselines:raise ValueError('Duplicate released-history baseline')
        if (receipt['phase_timing_recipe']!=json.loads(json.dumps(timing.recipe()))or
                row['capture_receipt_sha256']!=sha256(receipt_path)or
                row['reference_audio_sha256']!=receipt['reference_audio_sha256']or
                row['status']!='measured'or row['returncode']!=0 or
                row['command'][-len(PROFILE):]!=PROFILE):
            raise ValueError('Prior released receipt/profile changed')
        template=(old/'presets'/(key[0]+'.syx')).read_bytes()
        controls=control_receipt(folder,template,sources[key],source,sha256)
        files={}
        for filename,field in [('original.wav','reference_audio_sha256'),('native.wav','native_audio_sha256'),
                ('matched.syx','matched_sha256'),('source.syx','staged_sha256'),
                ('reference.tsv','reference_events_sha256'),('native.tsv','native_events_sha256')]:
            path=folder/filename
            if sha256(path)!=receipt[field]:raise ValueError('Prior capture bytes changed: '+str(path))
            files[str(path)]=receipt[field]
        for filename in ('result.json','state.syx','reference.log'):
            path=folder/filename;files[str(path)]=sha256(path)
        phase=Path(cell['phase_analysis']);native=Path(row['command'][1])
        if sha256(phase)!=row['baseline_phase_sha256']or sha256(native)!=row['native_sha256']:
            raise ValueError('Prior phase/native replay changed')
        files.update({str(phase):sha256(phase),str(native):sha256(native),
                      str(v3/'timing600-on'/(cell['key']+'.json')):sha256(v3/'timing600-on'/(cell['key']+'.json'))})
        baselines[key]=dict(capture=str(folder),phase_analysis=str(phase),native_audio=str(native),
            reference_reused=True,native_reused=True,reference_new_executions=0,native_new_executions=0,
            native_profile=PROFILE,prior_replay_key=cell['key'],files=files)
        baseline_audit.append(dict(preset_id=key[0],source=key[1],capture=str(folder),
            reference_audio_sha256=receipt['reference_audio_sha256'],native_audio_sha256=row['native_sha256'],
            reference_returncode=receipt['reference_returncode'],native_replay_returncode=row['returncode'],
            control_receipt=controls))
    if len(baselines)!=512:raise ValueError('Expected512qualified released-history baselines')
    # Everything below creates a new capsule; old inputs and symlink targets remain untouched.
    base.mkdir(exist_ok=False)
    for name in ('presets','original-presets'):(base/name).symlink_to(old/name,target_is_directory=True)
    shutil.copy2(old/'reference',base/'reference')
    shutil.copy2(compatibility['renderer'],base/'native-baseline')
    for name in ('resources.json','inventory.json'):shutil.copy2(old/name,base/name)
    harness=base/'harness';harness.mkdir()
    for path in sorted((root/'comparison').glob('*.py')):shutil.copy2(path,harness/path.name)
    prior_freeze=json.loads((old/'freeze.json').read_text())
    capture_python=str(old/'published69-venv/bin/python')
    analysis_python=str(old/'research-venv/bin/python')
    phase_environment=campaign/'phase-environment.json'
    shutil.copy2(prior/'phase-environment-v1.json',phase_environment)
    environments=campaign/'frozen-environments.json'
    environment_files={}
    for interpreter,pin in [(capture_python,'69c7bc282a66d4b912612fa9d1f7cc004d540882'),
                            (analysis_python,'175932ecf546e1ef00920d29fcc5e63c9aa1ef68')]:
        # Preserve exact venv paths, including interpreter symlinks. Hashing reads
        # bytes but never resolves a path into a different environment command.
        venv=Path(interpreter).parent.parent
        paths=[Path(interpreter),venv/'pyvenv.cfg']
        packages=list((venv/'lib').glob('python*/site-packages'))
        if len(packages)!=1:raise ValueError('Unexpected frozen interpreter layout')
        package=packages[0]
        paths+=sorted((package/'dsp_lab').rglob('*.py'))
        for metadata in package.glob('*.dist-info'):
            paths += [metadata/name for name in ('METADATA','RECORD','direct_url.json')if (metadata/name).is_file()]
        environment_files[interpreter]=dict(expected_dsp_lab_pin=pin,
            files={str(path):sha256(path)for path in paths})
    write_json(environments,dict(environments=environment_files,
        policy='Read-only frozen R5 environments; no symlink resolution, install or package mutation'))
    policy=campaign/'phase-policy.json'
    policy_data=json.loads((prior/'phase-policy-v1.json').read_text())
    policy_data.update(source_fixture='released-three-note-first-gap-v1',patterns=['first_gap_plus1','first_gap_plus64'],
        baseline='Qualified R5 released512 originals and compatible v3 cycle1 native replays explicitly reused',
        causal_null='First held region remains unchanged before all interventions; same-engine PCM null diagnostic, never cross-engine bitmatch requirement',
        repeatability='Original repeat-null failures must remain reported; root expert004 qualifies interpretation')
    write_json(policy,policy_data)
    freeze=dict(round=6,source_commit=compatibility['current_main'],
        reference_sha256=sha256(base/'reference'),native_sha256=sha256(base/'native-baseline'),
        firmware=prior_freeze['firmware'],firmware_sha256=prior_freeze['firmware_sha256'],
        native_profile=PROFILE,native_required_arguments=PROFILE,
        source_slots=512,fresh_contrast_pairs=1024,reused_released_originals=512,reused_released_native=512,
        geometry=dict(rate=48000,block=256,frames=278528,onsets=list(timing.ONSETS),gate=49152),
        source_protocol=dict(neutral_controls=116,source_shared_controls=54,setters=169,character282=0),
        root_compatibility_receipt=str(args.compatibility_receipt),root_compatibility_sha256=sha256(args.compatibility_receipt),
        prior_freeze_sha256=sha256(old/'freeze.json'),prior_source_assignments_sha256=sha256(plan_path),
        prior_v3_summary_sha256=sha256(v3_summary_path),prior_v3_cases_sha256=sha256(cases_path),
        shipping_defaults='Unchanged; all instance research profiles opt-in',
        reuse_claim='ZERO new baseline original/native executions; only gap contrasts will be fresh',
        normalization='none',alignment='none',offset_frames=0,acceptance='Functional measurements, no automatic sonic threshold')
    write_json(base/'freeze.json',freeze)
    write_json(campaign/'baseline512-reuse-audit.json',dict(count=512,rows=baseline_audit,
        root_compatibility_sha256=sha256(args.compatibility_receipt),reference_new_executions=0,native_new_executions=0))
    resources=json.loads((base/'resources.json').read_text())
    files={str(p):sha256(p)for p in sorted(harness.glob('*.py'))}
    for path in (base/'freeze.json',base/'reference',base/'native-baseline',base/'resources.json',base/'inventory.json',
            args.compatibility_receipt,phase_environment,environments,policy,plan_path,cases_path,v3_summary_path,
            root/'requirements-dsp-lab.txt',root/'requirements-dsp-lab-phase.txt',
            root/'docs/research/ti2-functional-phase-round6-protocol.md',root/'tests/edm_phase_timing_test.py'):
        files[str(path)]=sha256(path)
    for environment in environment_files.values():files.update(environment['files'])
    files[freeze['firmware']]=freeze['firmware_sha256']
    for item in resources.values():
        if sha256(item['path'])!=item['sha256']:raise ValueError('Resource changed')
        files[item['path']]=item['sha256']
    for key,slot in sources.items():
        for subdir,field in [('presets','matched_sha256'),('original-presets','original_editbuffer_sha256')]:
            path=base/subdir/(key[0]+'.syx')
            if sha256(path)!=slot[field]:raise ValueError('Preset provenance changed')
            files[str(path)]=slot[field]
    manifest=campaign/'frozen-inputs.json'
    write_json(manifest,dict(files=files,capture_python=capture_python,analysis_python=analysis_python,
        dsp_lab_capture_pin='69c7bc282a66d4b912612fa9d1f7cc004d540882',
        dsp_lab_analysis_pin='175932ecf546e1ef00920d29fcc5e63c9aa1ef68',capture_toolchain=toolchain(),
        environment_policy='Use exact existing interpreter paths, never resolve symlinks or mutate environments; PYTHONDONTWRITEBYTECODE=1',
        baseline512_reuse_audit=str(campaign/'baseline512-reuse-audit.json'),
        baseline512_reuse_audit_sha256=sha256(campaign/'baseline512-reuse-audit.json')))
    binding=dict(base=str(base),freeze_sha256=sha256(base/'freeze.json'),import_only=str(harness),
        input_manifest=str(manifest),input_manifest_sha256=sha256(manifest),phase_environment=str(phase_environment),
        capture_python=capture_python,analysis_python=analysis_python,runner=str(harness/'run_edm_gap_shard.py'))
    stamp=datetime.now(timezone.utc).isoformat();tasks=[]
    for investigator,group in zip(range(11,99),groups):
        task_name=f'r6_{investigator:03d}_source_shard';identity='/root/r6_001_coordinator/'+task_name
        output=campaign/f'worker{investigator:03d}';output.mkdir(exist_ok=False)
        assignment=output/'assignment.json'
        fresh=[dict(id=preset,source=selected,note=69,pattern=pattern,edits={})
            for preset,selected in group for pattern in ('first_gap_plus1','first_gap_plus64')]
        source_slots=[{**sources[key],'baseline':baselines[key]}for key in group]
        write_json(assignment,dict(investigator=investigator,actual_identity=identity,task_name=task_name,
            frozen_utc=stamp,frozen_before_actual_launch=True,role='Disjoint gap-history source shard',
            binding=binding,private_output=str(output),source_slots=source_slots,
            fresh_contrast_conditions=fresh,fresh_original_native_pairs=len(fresh),
            reused_baseline_pairs=len(group),new_baseline_executions=0,
            question='Does extending only the first silent gap by1/64frames change later within-generator timing/phase/periodicity?',
            capture_obligation='Execute EVERY assigned fresh gap condition; preserve errors/nonrepeatable nulls and all undefined/low-level/clipped measurements',
            original_policy='Validate executed116neutral+54source readbacks including282Off and169identical setter times/addresses; LPF1/VCA/output remain practical near-bypass',
            analysis_policy='Use frozen175 interpreter; baseline second-target-note carriers fixed across both engines/all notes/all contrasts; no fitted gain/time/phase/pitch',
            interpretation='Constant cross-engine offsets and different random sequences allowed; first-held same-engine causal null is diagnostic only; no invented clock/seeds/tolerances',
            ownership='Own private worker output only; no Engine/Patch/UI/oldcapsule/env/asset/reference/symlinktarget edits; no CPU/hardware/Git writes',
            finish='Write result.json with actual_identity, jobs_remaining0, scalar findings, actual counts and flat absolute artifact hashes; return path+SHA; plans/reruns never add identities'))
        tasks.append(dict(investigator=investigator,actual_identity=identity,task_name=task_name,
            assignment=str(assignment),assignment_sha256=sha256(assignment),source_slots=[list(k)for k in group],
            reused_baseline_count=len(group),fresh_pair_count=len(fresh),state='UNLAUNCHED'))
    tasks_path=campaign/'source-shard-assignments-frozen-v1.json'
    write_json(tasks_path,dict(round=6,frozen_utc=stamp,status='88TASKSFROZEN_NONECOUNTED_UNTILLAUNCH',
        binding=binding,prior_source_plan_sha256=sha256(plan_path),shards=tasks,
        disjoint_sources=512,reused_baselines=512,fresh_pairs=1024,actual_agent_count_contribution_until_launch=0))
    write_json(campaign/'readiness-prepared.json',dict(status='PREPARED_AWAITING_ROOT_ACK',captures_allowed=False,
        assignment_manifest=str(tasks_path),assignment_manifest_sha256=sha256(tasks_path),
        input_manifest=str(manifest),input_manifest_sha256=sha256(manifest),baseline_reuse_audit_sha256=sha256(campaign/'baseline512-reuse-audit.json'),
        mechanism_repeatability='Root expert004 owns original repeatability qualification; failed nulls remain reported',
        scope='All source tasks/fixtures/inputs frozen before first fresh contrast; no investigator launched here'))
    print('PREPARED',tasks_path,sha256(tasks_path),flush=True)


if __name__=='__main__':main()
