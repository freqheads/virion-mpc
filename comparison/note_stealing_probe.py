#!/usr/bin/env python3
"""TI2-specific note-pressure recipes composed with DSP Lab capture/metrics."""
import argparse
import json
from pathlib import Path

import numpy as np
from dsp_lab.metrics import harmonic_levels, harmonic_components
from dsp_lab.provenance import sha256, toolchain, write_json
from dsp_lab.waveform import read_wav, stats
from dsp_lab.workspace import audio_workspace, run_case

from bank import decode_single
from calibrate_reference import calibrate, sine_patch
from osc_filter_ablation import OVERRIDES, encode, current_single
from reference_diagnostics import check_reference_log
from source_isolation import FIXED

RATE=48000
START=65536
STEP=12000
NOTES=list(range(60,123,2))


def fixture(source_level=16, unison=8, velocity_depth=127):
    template=sine_patch()
    _,raw=decode_single(template)
    raw=bytearray(raw)
    controls=OVERRIDES | FIXED | {0:12,36:source_level,63:100,91:64,188:velocity_depth,
                                504:unison-1,505:0,506:0,507:0}
    for key,value in controls.items():raw[key]=value
    raw[240:250]=b'StealProbe'
    return encode(raw,template),controls


def setters(controls,block):
    return [(n*block,'parameter',key,value) for n,(key,value) in enumerate(
        (item for item in sorted(controls.items()) if item[0] not in (0,129)))]


def capture(args,identity,notes,*,source_level=16,unison=8,extra=None,slots=None,return_audio=False):
    if (args.output/(identity+'.json')).exists():raise FileExistsError(identity)
    message,controls=fixture(source_level,unison)
    sequence=setters(controls,args.setter_step)+[(0,'wheel',0,0),(0,'pressure',0,0),
                                          (0,'sustain',0,0),(0,'bend',0,0)]
    sequence += [(START+i*STEP,'note_on',note,velocity) for i,(note,velocity) in enumerate(notes)]
    if extra:sequence+=extra
    slots=slots or len(notes)+2
    frames=START+slots*STEP
    sequence.sort(key=lambda row:row[0])
    with audio_workspace() as scratch:
        patch=scratch/'patch.syx';patch.write_bytes(message)
        events=scratch/'events.tsv';events.write_text(''.join(f'{f} {k} {n} {v}\n' for f,k,n,v in sequence))
        wav=scratch/'output.wav';readback=scratch/'readback.syx';log=scratch/'reference.log'
        command=[str(args.renderer),'render',str(args.firmware),str(patch),str(events),
                 str(RATE),str(frames),str(args.block),str(wav),str(readback)]
        with log.open('w') as stream:
            result=run_case(command,stdout=stream,stderr=stream,timeout=300,check=False)
        text=log.read_text()
        if result.returncode:
            write_json(args.output/(identity+'-failure.json'),{'id':identity,'returncode':result.returncode,'log':text})
            raise RuntimeError(f'{identity}: reference exited {result.returncode}')
        diagnostics=check_reference_log(log,require_mmu=True)
        _,expected=decode_single(message)
        _,actual=decode_single(current_single(readback.read_bytes(),'StealProbe'))
        mismatches={str(i):{'expected':a,'actual':b} for i,(a,b) in enumerate(zip(expected,actual)) if a!=b}
        if mismatches:
            write_json(args.output/(identity+'-failure.json'),{'id':identity,'mismatches':mismatches,'log':text})
            raise RuntimeError(f'{identity}: current-program readback differs')
        rate,audio=read_wav(wav)
        if rate!=RATE or len(audio)!=frames:raise ValueError('Reference audio geometry differs')
        audio_stats=stats(audio)
        if np.max(np.abs(audio))>=1-2**-23:raise ValueError('Clipped reference')
        windows=[]
        for step in range(slots):
            stop=START+(step+1)*STEP-256
            start=stop-4800
            values=[]
            for note,_ in notes:
                hz=440*2**((note-69)/12)*args.tuning_ratio
                values.append([harmonic_levels(audio,hz,RATE,start_frame=start,stop_frame=stop,
                    max_harmonics=1,channel=channel)[0] for channel in range(2)])
            windows.append({'start':start,'stop':stop,'levels_db':values})
        report={'id':identity,'reference_sha256':sha256(args.renderer),'firmware_sha256':sha256(args.firmware),
                'patch_sha256':sha256(patch),'events_sha256':sha256(events),'audio_sha256':sha256(wav),
                'experiment_script_sha256':sha256(Path(__file__)),'setter_spacing_frames':args.setter_step,
                'readback_sha256':sha256(readback),'program_bytes_checked':512,'readback_mismatches':mismatches,
                'controls':controls,'events':sequence,'rate':RATE,'block':args.block,'frames':frames,
                'notes':notes,'source_level':source_level,'unison':unison,'stats':audio_stats,
                'diagnostics':diagnostics,'handover_notices':[s for s in text.splitlines() if 'handover' in s.lower()],
                'profile_receipts':[json.loads(s.split(' ',1)[1]) for s in text.splitlines() if s.startswith('VIRION_HANDOVER_PROFILE ')],
                'amp_trace_receipts':[json.loads(s.split(' ',1)[1]) for s in text.splitlines() if s.startswith('VIRION_AMP_TRACE ')],
                'windows':windows,'audio_retained':False,
                'scope':'handover-restored emulated counterfactual' if 'handover_restored_counterfactual' in text else 'OsTIrus TI2; upstream note handover disabled'}
        write_json(args.output/(identity+'.json'),report)
        return (report,audio) if return_audio else report


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--renderer',type=Path,required=True)
    parser.add_argument('--firmware',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--mode',choices=['calibrate','pilot','selection','unison-controls','handover','transitions','transitions-fixed','refine','restored-selection','reverse-control','release-ranking','restored-release-ranking'],required=True)
    parser.add_argument('--block',type=int,default=256)
    parser.add_argument('--setter-step',type=int,default=256)
    args=parser.parse_args()
    args.renderer=args.renderer.resolve();args.firmware=args.firmware.resolve();args.output=args.output.resolve()
    args.output.mkdir(parents=True,exist_ok=True)
    if args.mode=='calibrate':
        with audio_workspace() as scratch:
            report=calibrate(args.renderer,args.firmware,scratch/'calibration',require_mmu=True)
            report['profile_receipts']=[json.loads(s.split(' ',1)[1])
                for log in sorted((scratch/'calibration').glob('*.log')) for s in log.read_text().splitlines()
                if s.startswith('VIRION_HANDOVER_PROFILE ')]
            report['dsp_lab']=toolchain()
            report['audio_retained']=False
            write_json(args.output/'calibration.json',report)
        print('PASS: fresh tuning calibration, two MMU mappings and zero DSP faults',flush=True)
        return
    calibration=json.loads((args.output/'calibration.json').read_text())
    assert calibration['passed'] and calibration['reference_binary_sha256']==sha256(args.renderer)
    assert calibration['firmware_sha256']==sha256(args.firmware)
    args.tuning_ratio=next(c['measured_hz'] for c in calibration['checks'] if c['rate']==RATE)/440
    if args.mode in ('release-ranking','restored-release-ranking'):
        restored=args.mode=='restored-release-ranking'
        count=17 if restored else 9
        left,right=72,90 if restored else 74
        trigger=START+(count-1)*STEP
        cases=[]
        for quiet in (left,right):
            for reverse_off in (False,True):
                order=[right,left] if reverse_off else [left,right]
                cases.append((f'quiet{quiet}-order'+('reverse' if reverse_off else 'forward'),quiet,
                              [(trigger-512,'note_off',n,0) for n in order]))
        for earlier in (left,right):
            later=left+right-earlier
            cases.append((f'earlier-release{earlier}',None,[(trigger-4096,'note_off',earlier,0),(trigger-512,'note_off',later,0)]))
        for name,quiet,extra in cases:
            for repeat in (1,2):
                for pressure in (False,True):
                    identity=f'{args.mode}-{name}-'+('pressure' if pressure else 'control')+f'-repeat{repeat}'
                    print('START',identity,flush=True)
                    notes=[(n,40 if n==quiet else 100) for n in NOTES[:count if pressure else count-1]]
                    capture(args,identity,notes,extra=extra,slots=max(12,count+3))
                    print('DONE',identity,flush=True)
        return
    if args.mode=='reverse-control':
        for repeat in (1,2):
            capture(args,f'selection-reverse-control-repeat{repeat}',[(n,100) for n in list(reversed(NOTES[:9]))[:8]],slots=12)
        return
    if args.mode=='restored-selection':
        forward=NOTES[:17];reverse=list(reversed(forward));trigger=START+16*STEP
        cases=[('control8',forward[:8],[],12),('control16',forward[:16],[],20),
               ('pressure17',forward,[],20),('reverse-control16',reverse[:16],[],20),('reverse17',reverse,[],20)]
        for note in (72,90):
            off=[(trigger-64,'note_off',note,0)]
            cases += [(f'release{note}-control16',forward[:16],off,20),(f'release{note}-pressure17',forward,off,20)]
        pedal=[(trigger-512,'sustain',0,1),(trigger-64,'note_off',72,0)]
        cases += [('pedal72-control16',forward[:16],pedal,20),('pedal72-pressure17',forward,pedal,20)]
        for name,notes,extra,slots in cases:
            for repeat in (1,2):
                identity=f'restored-{name}-repeat{repeat}'
                print('START',identity,flush=True)
                capture(args,identity,[(n,100) for n in notes],extra=extra,slots=slots)
                print('DONE',identity,flush=True)
        return
    if args.mode in ('transitions','transitions-fixed','refine'):
        hz=440*2**((36-69)/12)*args.tuning_ratio
        offsets=[round(RATE/hz*phase/4) for phase in range(4)]
        for phase,offset in enumerate(offsets):
            if args.mode=='refine' and phase not in (0,2):continue
            trigger=START+8*STEP+offset
            arrays={};reports={}
            for velocity in (100,40):
                notes=[(36,velocity)]+[(note,100) for note in NOTES[:7]]
                for overload in (False,True):
                    key=f'v{velocity}-'+('overload' if overload else 'control')
                    prefix='refinement' if args.mode=='refine' else 'fixed-setters-transition' if args.mode=='transitions-fixed' else 'transition'
                    identity=prefix+f'-b{args.block}-p{phase}-'+key
                    print('START',identity,flush=True)
                    report,audio=capture(args,identity,notes,source_level=8,slots=12,return_audio=True,
                        extra=[(trigger,'note_on',74,16)] if overload else [])
                    arrays[key]=audio;reports[key]=report
            assert np.array_equal(arrays['v100-overload'][:trigger],arrays['v100-control'][:trigger])
            assert np.array_equal(arrays['v40-overload'][:trigger],arrays['v40-control'][:trigger])
            baseline=arrays['v100-control']-arrays['v40-control']
            treated=arrays['v100-overload']-arrays['v40-overload']
            loss=baseline-treated
            before=(trigger-4096,trigger);after=(trigger+2048,trigger+4096)
            pre_peak=np.max(np.abs(baseline[before[0]:before[1]]),axis=0)
            indices=np.flatnonzero(np.max(np.abs(loss[trigger:trigger+4096]),axis=1)>2e-6)
            onset=int(indices[0]) if len(indices) else None
            ratios=[]
            for channel in (0,1):
                original=harmonic_components(baseline,hz,RATE,start_frame=after[0],stop_frame=after[1],max_harmonics=1,channel=channel)[0]
                changed=harmonic_components(treated,hz,RATE,start_frame=after[0],stop_frame=after[1],max_harmonics=1,channel=channel)[0]
                ratios.append(float(abs(changed)/abs(original)))
            result={'block':args.block,'phase_quarter':phase,'event_offset':offset,'trigger':trigger,'victim_note':36,
                'method':'Raw paired difference-of-differences across victim velocities100/40 and matched no-extra controls; no gain/delay fitting',
                'preevent_audio_exact':True,'onset_threshold_absolute':2e-6,'first_loss_offset_frames':onset,
                'baseline_fraction_at_first_loss':None if onset is None else (np.abs(baseline[trigger+onset])/pre_peak).tolist(),
                'victim_carrier_ratio_42_to85ms':ratios,
                'window_peak_changes':[{'relative_start':a,'relative_stop':b,'peak':float(np.max(np.abs(loss[trigger+a:trigger+b])))}
                    for a,b in [(-4096,0),(0,32),(32,64),(64,128),(128,256),(256,512),(512,1024),(1024,2048),(2048,4096)]],
                'capture_hashes':{k:v['audio_sha256'] for k,v in reports.items()},'audio_retained':False,
                'interpretation_limit':'Output differential is not a direct allocator or fade-kernel trace; shared nonlinear/cadence effects may contribute.'}
            if args.mode=='refine':
                result['original_audio_hashes_exact']=all(v['audio_sha256']==json.loads((args.output/f'transition-b{args.block}-p{phase}-{k}.json').read_text())['audio_sha256'] for k,v in reports.items())
                assert result['original_audio_hashes_exact']
                result['near_onset_windows']=[]
                for a,b in [(-16,0),(0,1),(0,4),(4,8),(8,16),(16,32),(32,64),(64,128),(128,256),(256,512)]:
                    values=loss[trigger+onset+a:trigger+onset+b]
                    result['near_onset_windows'].append({'relative_start':a,'relative_stop':b,
                        'peak_loss':float(np.max(np.abs(values))),
                        'peak_adjacent_loss_step':float(np.max(np.abs(np.diff(values,axis=0)))) if len(values)>1 else None})
                result['baseline_pre_peak']=pre_peak.tolist()
            write_json(args.output/f'{args.mode}-summary-b{args.block}-p{phase}.json',result)
            print('DONE phase',phase,'onset',onset,'baseline_fraction',result['baseline_fraction_at_first_loss'],flush=True)
        return
    if args.mode=='handover':
        for count in (9,20):
            for repeat in range(2):
                identity=f'handover-pressure{count}-repeat{repeat+1}'
                print('START',identity,flush=True)
                report=capture(args,identity,[(note,100) for note in NOTES[:count]],slots=max(12,count+2))
                print('DONE',identity,'peak dBFS',report['stats']['peak_dbfs'],flush=True)
        return
    if args.mode=='unison-controls':
        for unison in (1,4):
            for repeat in range(2):
                identity=f'unison{unison}-pressure20-repeat{repeat+1}'
                print('START',identity,flush=True)
                report=capture(args,identity,[(note,100) for note in NOTES[:20]],unison=unison)
                print('DONE',identity,'peak dBFS',report['stats']['peak_dbfs'],flush=True)
        return
    if args.mode=='selection':
        notes=NOTES[:9];trigger=START+8*STEP
        cases=[('no-extra-control',[(n,100) for n in notes[:8]],[]),
               ('age-forward',[(n,100) for n in notes],[]),
               ('age-reverse',[(n,100) for n in reversed(notes)],[]),
               ('old-quiet',[(n,40 if i==0 else 100) for i,n in enumerate(notes)],[]),
               ('young-quiet',[(n,40 if i==7 else 100) for i,n in enumerate(notes)],[]),
               ('young-release',[(n,100) for n in notes],[(trigger-64,'note_off',notes[7],0)]),
               ('young-pedal',[(n,100) for n in notes],[(trigger-512,'sustain',0,1),(trigger-64,'note_off',notes[7],0)]),
               ('release-control',[(n,100) for n in notes[:8]],[(trigger-64,'note_off',notes[7],0)])]
        for name,sequence,extra in cases:
            for repeat in range(2):
                identity=f'selection-{name}-repeat{repeat+1}'
                print('START',identity,flush=True)
                report=capture(args,identity,sequence,extra=extra,slots=12)
                print('DONE',identity,'peak dBFS',report['stats']['peak_dbfs'],flush=True)
        return
    for level in (16,8):
        for repeat in range(2):
            identity=f'pressure-source{level}-repeat{repeat+1}'
            print('START',identity,flush=True)
            report=capture(args,identity,[(note,100) for note in NOTES],source_level=level)
            print('DONE',identity,'peak dBFS',report['stats']['peak_dbfs'],flush=True)


if __name__=='__main__':main()
