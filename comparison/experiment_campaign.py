#!/usr/bin/env python3
"""Reproducible isolated TI2/native DSP experiments; private audio stays local.

The hundred cases are twenty parameter families with five settings each. Worker
agents own separate case directories. No shared engine changes or CPU timing
occur during the campaign. Matching metrics never imply full sound equivalence.
"""

from dsp_lab.provenance import sha256 as digest
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from zipfile import ZipFile

import numpy as np

from bank import decode_single
from calibrate_reference import frequency, sine_patch
from compare import compare, read_wav

ROOT=Path(__file__).resolve().parents[1]


def cases():
    families=[
        ('filter_cutoff',40,[16,40,64,96,127],{}),
        ('filter_resonance',42,[0,24,64,96,127],{40:64}),
        ('amp_attack',59,[0,16,32,64,96],{}),
        ('amp_decay',60,[0,16,32,64,96],{61:16}),
        ('amp_release',63,[0,16,32,64,96],{}),
        ('amp_sustain',61,[0,32,64,96,127],{60:32}),
        ('classic_morph',17,[0,32,64,96,127],{19:2}),
        ('classic_spectral_wave',19,[0,1,2,31,63],{17:0}),
        ('wavetable_identity',19,[1,15,31,63,99],{286:2,17:64,300:127}),
        ('wavetable_position',17,[0,32,64,96,127],{286:2,19:1,300:127}),
        ('hypersaw_density',17,[0,32,64,96,127],{286:1,18:64}),
        ('hypersaw_detune',18,[0,32,64,96,127],{286:1,17:127}),
        ('advanced_oscillator_mode',286,[3,4,5,6,7],{19:1,17:64,300:127}),
        ('oscillator_detune',26,[0,16,32,64,127],{33:127}),
        ('unison',504,[0,1,2,4,7],{505:64,506:127}),
        ('hard_sync',25,[52,57,64,71,76],{17:64,22:64,33:127,28:1}),
        ('lfo_pitch_rate',67,[0,32,64,96,127],{68:0,74:76,75:76}),
        ('chorus_mix',105,[0,32,64,96,127],{17:64,103:1,106:64,107:64}),
        ('delay_send',113,[0,32,64,96,127],{17:64,112:1,114:64,115:64}),
        ('reverb_send',258,[0,32,64,96,127],{17:64,257:1,260:64,261:64})]
    result=[]
    for family,parameter,values,setup in families:
        for value in values:
            result.append({'id':f'e{len(result)+1:03d}','family':family,
                'parameter':parameter,'value':value,
                'mutations':{str(k):v for k,v in {**setup,parameter:value}.items()},
                'hypothesis':f'Native import and DSP reproduce TI2 {family} at raw {value}',
                'status':'planned'})
    return result


def downloads_firmware_provenance(firmware):
    archive=Path.home()/'Downloads/Access-Virus-Ti.zip'
    with ZipFile(archive) as source:
        members=[n for n in source.namelist() if Path(n).name=='Access Virus TI.bin' and not n.startswith('__MACOSX/')]
        if len(members)!=1:raise ValueError('Expected one firmware image in Downloads archive')
        image=source.read(members[0])
    firmware_hash=hashlib.sha256(image).hexdigest()
    if firmware_hash!=digest(firmware):raise ValueError('Reference image differs from Downloads firmware')
    return {'source_archive':archive.name,'archive_sha256':digest(archive),'member':members[0],
        'firmware_sha256':firmware_hash,'bytes':len(image),'reference_model':'TI2',
        'exact_match_to_downloads':True}


def encode(parameters):
    message=bytearray([0xf0,0,0x20,0x33,1,0x10,0x10,0,0x40])+parameters[:256]
    message.append(sum(message[5:])&127);message+=parameters[256:]
    message.append(sum(message[5:])&127);message.append(0xf7)
    return message


def inspect_audio(audio,rate):
    active=audio[rate:rate*2,0]
    result={}
    try:result['strongest_frequency_hz']=frequency(active,rate)
    except ValueError:result['strongest_frequency_hz']=None
    size=480
    envelope=np.sqrt(np.mean(audio[:len(audio)//size*size].reshape(-1,size,2)**2,axis=(1,2)))
    peak=float(np.max(envelope));above=np.flatnonzero(envelope>peak*.1)
    result['first_10percent_peak_rms_window_frame']=int(above[0]*size) if len(above) and peak>1e-8 else None
    result['rms_per_half_second']=[float(np.sqrt(np.mean(audio[start:start+rate//2]**2))) for start in range(0,len(audio),rate//2)]
    return result


def run_case(identity,output):
    case=next((c for c in cases() if c['id']==identity),None)
    if case is None:raise ValueError('Unknown experiment ID')
    directory=output/identity;directory.mkdir(parents=True,exist_ok=True)
    _,original=decode_single(sine_patch());parameters=bytearray(original)
    # Headroom for high resonance; filter 1 is isolated at the parallel balance
    # endpoint, with neutral key tracking, fully sustained velocity-independent amp.
    parameters[91]=64;parameters[48]=0
    for offset,value in case['mutations'].items():parameters[int(offset)]=value
    parameters[240:250]=f'Probe {identity}'.ljust(10).encode('ascii')
    patch=directory/'probe.syx';patch.write_bytes(encode(parameters))
    events=directory/'events.tsv';events.write_text('24000 note_on 69 100\n96000 note_off 69 0\n')
    native=ROOT/'build/render-sequence';reference=ROOT/'build/reference/ti2-reference'
    firmware=ROOT/'private/ostirus/Access Virus TI.bin'
    provenance=downloads_firmware_provenance(firmware)
    calibration_path=ROOT/'build/volume-calibration/volume-curve.json'
    calibration=json.loads(calibration_path.read_text())['calibration']
    if not calibration['passed'] or calibration['reference_binary_sha256']!=digest(reference) or calibration['firmware_sha256']!=digest(firmware):
        raise ValueError('Calibrate the current TI2 binary/firmware before experiments')
    report={'format':1,'case':case,'status':'running','source_sysex_sha256':digest(patch),
        'native_binary_sha256':digest(native),'reference_binary_sha256':digest(reference),
        'firmware_sha256':digest(firmware),'reference_calibration':calibration,
        'firmware_provenance':provenance,
        'rate':48000,'frames':144000,'block':256,'events_sha256':digest(events),
        'normalization':'none','candidate_offset_frames':0,'sound_equivalence':'not_established'}
    commands={
        'reference':[str(reference),'render',str(firmware),str(patch.resolve()),str(events.resolve()),'48000','144000','256',str((directory/'reference.wav').resolve())],
        'native':[str(native),str((directory/'native.wav').resolve()),str(patch.resolve()),str(events.resolve()),'48000','144000','256',
            str(ROOT/'private/ti2-arpeggiator.patterns'),str(ROOT/'private/virus-wave-library/ti-wavetables.vwt'),str(ROOT/'private/virus-wave-library/classic-waveforms.vcw')]}
    for label,command in commands.items():
        process=subprocess.run(command,capture_output=True,text=True,cwd=ROOT)
        (directory/f'{label}.log').write_text(process.stdout+process.stderr)
        report[label+'_returncode']=process.returncode
        if label=='native':report['native_diagnostics']=process.stderr.splitlines()
        if process.returncode:
            report['status']=label+'_render_failed'
            (directory/'result.json').write_text(json.dumps(report,indent=2)+'\n')
            return report
    reference_rate,reference_audio=read_wav(directory/'reference.wav')
    rate,native_audio=read_wav(directory/'native.wav')
    if reference_rate!=48000 or rate!=48000 or len(reference_audio)!=144000 or len(native_audio)!=144000:
        raise ValueError('Experiment audio format differs')
    report['metrics']=compare(reference_audio,native_audio,rate)
    report['reference_diagnostics']=inspect_audio(reference_audio,rate)
    report['native_audio_diagnostics']=inspect_audio(native_audio,rate)
    report['status']='measured'
    (directory/'result.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n')
    return report


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=['plan','run','collect','summary'])
    parser.add_argument('identity',nargs='?')
    parser.add_argument('--output',type=Path,default=ROOT/'private/edm-experiments')
    parser.add_argument('--summary-file',type=Path)
    args=parser.parse_args();args.output.mkdir(parents=True,exist_ok=True)
    if args.action=='plan':
        plan={'format':1,'total':100,'concurrency_limit_including_coordinator':4,'cases':cases()}
        (args.output/'plan.json').write_text(json.dumps(plan,indent=2)+'\n')
        print('Planned 100 isolated DSP experiments')
    elif args.action=='run':
        result=run_case(args.identity,args.output)
        print(json.dumps({k:v for k,v in result.items() if k in ['case','status','metrics','reference_diagnostics','native_audio_diagnostics']},indent=2))
    else:
        results=[]
        for case in cases():
            path=args.output/case['id']/'result.json'
            if path.exists():results.append(json.loads(path.read_text()))
        provenance=downloads_firmware_provenance(ROOT/'private/ostirus/Access Virus TI.bin')
        for result in results:
            if result['firmware_sha256']!=provenance['firmware_sha256']:raise ValueError('Experiment used different firmware')
            result['firmware_provenance']=provenance
        report={'format':1,'planned':100,'completed':len(results),'results':results,
            'firmware_provenance':provenance,'sound_equivalence':'not_established'}
        (args.output/'campaign-results.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n')
        print(f'Collected {len(results)}/100 experiments')
        if args.action=='summary':
            if not args.summary_file:parser.error('summary requires --summary-file')
            ledger=json.loads((args.output/'coordinator-ledger.json').read_text())['entries']
            expected={case['id'] for case in cases()}
            if {r['case']['id'] for r in results}!=expected or {a['id'] for a in ledger}!=expected:
                raise ValueError('All 100 cases must have results and distinct agent assignments')
            if len({a['task'] for a in ledger})!=100 or not all((args.output/a['id']/'analysis.md').is_file() for a in ledger):
                raise ValueError('All 100 distinct workers must have written their analyses')
            native_hashes={r['native_binary_sha256'] for r in results}
            reference_hashes={r['reference_binary_sha256'] for r in results}
            if len(native_hashes)!=1 or len(reference_hashes)!=1:raise ValueError('Campaign render binaries changed')
            metrics=['snr_db','correlation','level_delta_db','spectral_magnitude_rmse_db','envelope_rmse','residual_rms_dbfs']
            slim=[];payloads=set()
            for r in results:
                source=args.output/r['case']['id']/'probe.syx'
                if digest(source)!=r['source_sysex_sha256']:raise ValueError('Experiment source patch changed')
                _,payload=decode_single(source.read_bytes());payloads.add(hashlib.sha256(payload[:240]+bytes(10)+payload[250:]).hexdigest())
                entry={key:r['case'][key] for key in ['id','family','parameter','value','mutations']}
                entry.update(status=r['status'],source_sysex_sha256=r['source_sysex_sha256'],
                    native_unimplemented_mode_fallback=any('Unsupported oscillator mode' in s for s in r.get('native_diagnostics',[])))
                if r['status']=='measured':
                    entry['metrics']={key:r['metrics'][key] for key in metrics}
                    entry['reference_audio']=r['metrics']['reference'];entry['native_audio']=r['metrics']['candidate']
                    entry['reference_diagnostics']=r['reference_diagnostics'];entry['native_diagnostics']=r['native_audio_diagnostics']
                slim.append(entry)
            summary={'format':1,'requested_experiments':100,'completed_experiments':100,'distinct_worker_agents':100,
                'peak_worker_concurrency_limit':3,'family_count':20,'points_per_family':5,
                'stimulus':'authored isolated probes complementing existing 12 actual EDM-patch comparisons',
                'distinct_control_payloads_excluding_name':len(payloads),
                'replication_note':'Some family baselines intentionally share the same control payload',
                'baseline_native_source_commit':'6b74d0a','native_binary_sha256':next(iter(native_hashes)),
                'reference_binary_sha256':next(iter(reference_hashes)),'firmware_provenance':provenance,
                'normalization':'none','candidate_offset_frames':0,'rate':48000,'frames':144000,'block':256,
                'scope':'numeric measurements plus case-private firmware-instruction/data-flow reviews; not full EDM sound equivalence',
                'native_sound_equivalence':False,'cpu_benchmarks_in_parallel':False,
                'workers':[{'id':a['id'],'task':a['task'],'analysis_completed':True} for a in ledger],
                'results':slim}
            args.summary_file.parent.mkdir(parents=True,exist_ok=True)
            args.summary_file.write_text(json.dumps(summary,indent=2,allow_nan=False)+'\n')
            print('Wrote complete 100-worker numeric campaign summary; private firmware/audio excluded')


if __name__=='__main__':main()
