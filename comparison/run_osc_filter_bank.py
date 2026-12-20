#!/usr/bin/env python3
"""Matched oscillator/filter-only bank comparison, with actual program readback."""
import argparse
from concurrent.futures import ThreadPoolExecutor,as_completed
import hashlib,json,subprocess,traceback
from pathlib import Path
import numpy as np
from bank import decode_single,features
from compare import compare,read_wav
from reference_diagnostics import check_reference_log
import osc_filter_ablation as contract

def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def write_json(path,value):
    temporary=path.with_suffix(path.suffix+'.tmp');temporary.write_text(json.dumps(value,indent=2,allow_nan=False)+'\n');temporary.replace(path)
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for flag in ('bank','firmware','reference','native','resources','output'):ap.add_argument('--'+flag,type=Path,required=True)
    ap.add_argument('--native-commit',required=True,help='Explicit source commit used to build the frozen native renderer')
    ap.add_argument('--jobs',type=int,default=2);ap.add_argument('--limit',type=int,default=256)
    args=ap.parse_args();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    bank=json.loads((args.bank/'bank-manifest.json').read_text());resources=json.loads(args.resources.read_text())
    if len(bank['patches'])!=256:raise ValueError('Expected exactly256 bank entries')
    for resource in resources.values():
        if digest(Path(resource['path']))!=resource['sha256']:raise ValueError('Resource hash differs')
    ref_events=out/'reference-events.tsv';ref_events.write_text(contract.reference_events())
    native_events=out/'native-events.tsv';native_events.write_text(contract.native_events())
    report={'scope':'oscillator/filter-only, flat full-sustain gate, no FX/LFO/matrix/arp; not complete preset sound',
            'source_commit':subprocess.check_output(['git','rev-parse',args.native_commit],text=True).strip(),
            'firmware_sha256':digest(args.firmware),'reference_binary_sha256':digest(args.reference),'native_binary_sha256':digest(args.native),
            'bank_manifest_sha256':digest(args.bank/'bank-manifest.json'),'resources':resources,
            'sample_rate':contract.RATE,'frames':contract.FRAMES,'block':contract.BLOCK,'steady_frames':contract.STEADY,
            'events_sha256':{'reference':digest(ref_events),'native':digest(native_events)},
            'ablation_overrides':contract.OVERRIDES,'normalization':'none','candidate_offset_frames':0,
            'significance_thresholds':dict(spectral_rmse_db=contract.SIGNIFICANT_SPECTRAL_DB,absolute_level_delta_db=contract.SIGNIFICANT_LEVEL_DB),
            'patches':[]}
    def run(entry):
        identity=entry['id'];case=out/identity;case.mkdir(exist_ok=True)
        row={'id':identity,'name':entry['name'],'features':{k:entry[k] for k in ('oscillator_models','unison_raw','arp_mode_raw') if k in entry}}
        try:
            source=args.bank/entry['reference_sysex'];original=source.read_bytes()
            if digest(source)!=entry['edit_buffer_sha256']:raise ValueError('Source bank hash differs')
            staged=case/'ablated.syx';staged.write_bytes(contract.ablate(original));row.update(source_sha256=digest(source),staged_sha256=digest(staged))
            ref=case/'ostirus.wav';state=case/'readback-state.syx';log=case/'reference.log'
            command=[str(args.reference.resolve()),'render',str(args.firmware.resolve()),str(staged),str(ref_events),str(contract.RATE),str(contract.FRAMES),str(contract.BLOCK),str(ref),str(state)]
            with log.open('w') as f:result=subprocess.run(command,stdout=f,stderr=f,timeout=180)
            row['reference_log']=check_reference_log(log);row['reference_returncode']=result.returncode
            if result.returncode and not (result.returncode==1 and 'Silent reference' in log.read_text()):raise ValueError('Original render failed')
            current=contract.current_single(state.read_bytes(),entry['name']);raw=contract.validate_readback(current)
            matched=case/'matched.syx';matched.write_bytes(current);row['matched_sha256']=digest(matched)
            _,staged_raw=decode_single(staged.read_bytes());row['firmware_upgrade_changes']=[dict(offset=i,before=staged_raw[i],after=raw[i]) for i in range(512) if staged_raw[i]!=raw[i]]
            row['readback_controls_verified']=len(contract.OVERRIDES);row['matched_features']=features(raw)
            target=case/'virion.wav';command=[str(args.native.resolve()),str(target),str(matched),str(native_events),str(contract.RATE),str(contract.FRAMES),str(contract.BLOCK),*[resources[k]['path'] for k in ('arp','wavetable','classic')]]
            for key,flag in [('envelope','--ti2-envelopes'),('filter','--ti2-filters'),('ti2_waves','--ti2-waves'),('oscillator','--ti2-oscillators')]:command += [flag,resources[key]['path']]
            with (case/'native.log').open('w') as f:subprocess.run(command,stdout=f,stderr=f,check=True,timeout=180)
            rate,x=read_wav(ref);other,y=read_wav(target)
            if rate!=other or rate!=contract.RATE or len(x)!=contract.FRAMES or x.shape!=y.shape:raise ValueError('Output format differs')
            full=compare(x,y,rate,0);a,b=contract.STEADY;steady=compare(x[a:b],y[a:b],rate,0)
            row.update(status='measured',reference_wav_sha256=digest(ref),native_wav_sha256=digest(target),metrics=full,steady_metrics=steady,
                exact_pcm=bool(np.array_equal(x,y)),maximum_pcm_error=float(np.max(np.abs(x-y))))
            valid=not any(steady[k]['silent'] or steady[k]['clipped_samples'] for k in ('reference','candidate'))
            spectral=steady['spectral_magnitude_rmse_db'];level=steady['level_delta_db']
            row['unclipped_audible_comparison']=valid
            row['significant_difference']=bool(valid and ((spectral is not None and spectral>contract.SIGNIFICANT_SPECTRAL_DB) or abs(level)>contract.SIGNIFICANT_LEVEL_DB))
            row['inconclusive_silence_or_clipping']=not valid
        except Exception as error:
            row.update(status='failed',error=str(error));(case/'failure.txt').write_text(traceback.format_exc())
        write_json(case/'result.json',row);return row
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures=[pool.submit(run,entry) for entry in bank['patches'][:args.limit]]
        for future in as_completed(futures):
            row=future.result();report['patches'].append(row);report['patches'].sort(key=lambda p:p['id'])
            measured=[p for p in report['patches'] if p['status']=='measured'];valid=[p for p in measured if p['unclipped_audible_comparison']]
            report['summary']={'attempted':len(report['patches']),'measured':len(measured),'failed':len(report['patches'])-len(measured),'unclipped_audible':len(valid),'significant_differences':sum(p['significant_difference'] for p in measured),'exact_pcm':sum(p['exact_pcm'] for p in measured),'inconclusive_silence_or_clipping':sum(p['inconclusive_silence_or_clipping'] for p in measured)}
            if valid:
                report['summary'].update(steady_spectral_rmse_db_median=float(np.median([p['steady_metrics']['spectral_magnitude_rmse_db'] for p in valid])),absolute_level_delta_db_median=float(np.median([abs(p['steady_metrics']['level_delta_db']) for p in valid])))
            write_json(out/'comparison.json',report);print(row['id'],row['status'],report['summary'],flush=True)
    if report['summary']['failed']:raise SystemExit('Some cases failed; report includes every attempted case')
if __name__=='__main__':main()
