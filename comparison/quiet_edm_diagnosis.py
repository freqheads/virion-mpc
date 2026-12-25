#!/usr/bin/env python3
"""Current-cohort EDM level diagnosis; Virion recipes over DSP Lab primitives.

Bank mode compares imported c1d620 with the previously qualified full-bank
reference. Causal mode freshly renders matched BodyROX control interventions,
requiring full version12 readback and two fault-free original MMU mappings.
No fitted gain/time, normalization, production edits, or retained scratch audio.
"""
import argparse
import json
import platform
import re
import difflib
from pathlib import Path
import subprocess
import tarfile

import numpy as np
from dsp_lab.audio import read_stereo
from dsp_lab.cpp import get_include
from dsp_lab.metrics import db, rms
from dsp_lab.metrics import harmonic_levels
from dsp_lab.provenance import sha256, toolchain, write_json
from dsp_lab.workspace import audio_workspace

from bank import messages, decode_single, edit_buffer
from osc_filter_ablation import current_single, encode, OVERRIDES
from reference_diagnostics import check_recorded_reference_log, check_reference_log
REVISION = 'c1d620c946632591e17cf719e772c882b25707c9'
PIN = 'f0ea53cee4b6d337cccb13ffe4402716fb00cd16'
import edm_source_isolation
from calibrate_reference import frequency

RESOURCES = ['ti2-oscillators.tables', 'ti2-waves.t2w', 'ti2-envelope.tables',
             'ti2-filter.tables', 'ti2-arpeggiator.patterns', 'classic-waveforms.vcw',
             'ti-wavetables.vwt', 'ti2-effect-presets.tables']


def metrics(audio, regions):
    result = {}
    for key, (begin, end) in regions.items():
        part = audio[begin:end]
        result[key] = {'rms_dbfs': float(db(rms(part))),
                       'peak_dbfs': float(db(np.max(np.abs(part)))),
                       'clipped_samples': int(np.count_nonzero(np.abs(part) >= 1-2**-23))}
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--source-root', type=Path, required=True)
    ap.add_argument('--revision', default=REVISION)
    ap.add_argument('--baseline-report', type=Path)
    ap.add_argument('--source-sum', choices=['current','additive'], default='current',
                    help='diagnostic exported-source intervention only; never edits production headers')
    ap.add_argument('--unison-sum', choices=['current','additive'], default='current',
                    help='diagnostic removal of lane averaging; pan profile stays independently selectable')
    ap.add_argument('--content', type=Path, required=True)
    ap.add_argument('--reference', type=Path, required=True)
    ap.add_argument('--firmware', type=Path)
    ap.add_argument('--reference-binary', type=Path)
    ap.add_argument('--phase', choices=['bank', 'causal', 'sources', 'corroborate', 'mixer', 'eq', 'coherent', 'third_delta'], required=True)
    ap.add_argument('--note',type=int,default=60,choices=range(128))
    ap.add_argument('--identity', default='bank02-patch053')
    ap.add_argument('--monitor-volume', type=int)
    ap.add_argument('--source-volume',type=int,choices=range(128),
                    help='matched actual raw36 intervention to test upstream bus headroom')
    ap.add_argument('--control',action='append',default=[],metavar='RAW=VALUE',
                    help='additional explicit TI control intervention, applied identically to both engines')
    ap.add_argument('--limit', type=int, default=256)
    ap.add_argument('--output', type=Path, required=True)
    args = ap.parse_args()
    output = args.output.resolve()
    extra_controls={}
    for item in args.control:
        key,value=map(int,item.split('='));assert 0<=key<512 and 0<=value<128
        extra_controls[key]=value
    assert toolchain()['source_commit'] == PIN
    manifest = json.loads(args.reference.read_text())
    refs = args.reference.parent
    assert manifest['calibration']['passed']
    for key in ['firmware_sha256', 'reference_binary_sha256']:
        assert manifest[key] == manifest['calibration'][key]
    for check in manifest['calibration']['checks']:
        check_recorded_reference_log(refs/'calibration'/f"sine-{check['rate']}.log", check['reference_log'])
    baseline = json.loads(args.baseline_report.read_text()) if args.baseline_report else None
    baseline_cases = {x['id']:x for x in baseline['cases']} if baseline else {}
    report = {'revision': args.revision, 'phase': args.phase, 'dsp_lab': toolchain(),
              'additional_raw_controls':extra_controls,
              'reference_manifest_sha256': sha256(args.reference),
              'reference_calibration': manifest['calibration'],
              'resource_sha256': {n: sha256(args.content/n) for n in RESOURCES},
              'objective': 'Diagnose actual-preset low level, not establish general sound parity',
              'policy': 'Offset0, no fitting/normalization; direct Engine Master1; shared-unison-filter1; default profiles unless named; PCM24; no SRC/GUI',
              'acceptance': 'Exploratory causal contrasts, no automatic profile promotion; exact full512 v12 readback for new original captures; preserve clipping/silence',
              'cases': []}
    if baseline:
        report['baseline_report_sha256'] = sha256(args.baseline_report)
    banks = {}
    for b in [1, 2]:
        path = args.content/'Presets'/f'EDM-Soundbank-{b}.mid'
        banks[b] = list(messages(path.name, path.read_bytes()))
    try:
        with audio_workspace() as work:
            src = work/'src'; src.mkdir()
            archive = work/'source.tar'
            with archive.open('wb') as stream:
                subprocess.run(['git','-C',str(args.source_root),'archive',args.revision,'include',
                                'scripts/patch_files.hpp','scripts/render_sequence.cpp','scripts/preset_tool.cpp'],
                               stdout=stream,check=True)
            with tarfile.open(archive) as tar:
                tar.extractall(src,filter='data')
            report['source_archive_sha256'] = sha256(archive)
            engine_file=src/'include/virion/engine.hpp'
            engine_before=engine_file.read_text();engine_after=engine_before
            if args.source_sum=='additive':
                engine_after,count=re.subn(r'const auto dryReciprocal =.*?;',
                    'const double dryReciprocal = 1.0;',engine_after,flags=re.S)
                assert count==2,count
            if args.unison_sum=='additive':
                assert engine_after.count('const auto unisonDivisor = patch_.ti2UnisonMix ? 1 : count;')==1
                assert engine_after.count('/ (patch_.ti2UnisonMix?1:count)')==1
                engine_after=engine_after.replace('const auto unisonDivisor = patch_.ti2UnisonMix ? 1 : count;',
                                                  'const auto unisonDivisor = 1;')
                engine_after=engine_after.replace('/ (patch_.ti2UnisonMix?1:count)','/ 1')
            if engine_after!=engine_before:
                engine_file.write_text(engine_after)
                report['diagnostic_topology_patch']=''.join(difflib.unified_diff(engine_before.splitlines(True),
                    engine_after.splitlines(True),fromfile='a/include/virion/engine.hpp',tofile='b/include/virion/engine.hpp'))
            renderer_source = src/'scripts/render_sequence.cpp'
            original = renderer_source.read_text()
            needle = 'virion::Engine engine(static_cast<double>(rate));'
            assert original.count(needle) == 1
            # Expose the actual MPC policy only; all existing DSP is unchanged.
            renderer_source.write_text(original.replace(needle,needle+'\n        if(!engine.setSharedUnisonFilter(true))throw std::runtime_error("Shared filter failed");'))
            flags = ['-O2','-std=c++17','-I'+str(src/'include'),'-I'+str(get_include())]
            if platform.system() == 'Darwin':
                sdk = subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip()
                flags += ['-isystem',str(Path(sdk)/'usr/include/c++/v1')]
            binaries = {}
            for name, source in [('render',renderer_source),('preset',src/'scripts/preset_tool.cpp')]:
                binary = work/name
                command = ['c++',*flags,str(source),'-o',str(binary)]
                subprocess.run(command,check=True,capture_output=True,text=True,timeout=180)
                binaries[name] = binary
            report['binaries_sha256'] = {k:sha256(v) for k,v in binaries.items()}
            report['compiler'] = subprocess.check_output(['c++','--version'],text=True).strip()
            options = [str(args.content/n) for n in ['ti2-arpeggiator.patterns','ti-wavetables.vwt','classic-waveforms.vcw']]
            for flag, name in zip(['oscillators','waves','envelopes','filters','effects'],
                                  ['ti2-oscillators.tables','ti2-waves.t2w','ti2-envelope.tables','ti2-filter.tables','ti2-effect-presets.tables']):
                options += ['--ti2-'+flag,str(args.content/name)]

            def native(message, events, frames, tempo, overrides=None):
                syx = work/'input.syx'; syx.write_bytes(message)
                preset = work/'input.virion'
                subprocess.run([str(binaries['preset']),'convert-virus',str(syx),'0',str(preset)],check=True,capture_output=True)
                rows = dict(x.split(maxsplit=1) for x in preset.read_text().splitlines()[1:] if x.strip())
                settings = {**rows,**(overrides or {})}
                preset.write_text('VirionPatch 3\n'+''.join(f'{k} {v}\n' for k,v in settings.items()))
                target = work/'native.wav'
                subprocess.run([str(binaries['render']),str(target),str(preset),str(events),'48000',str(frames),'256',*options,'--tempo',str(tempo)],
                               check=True,capture_output=True,timeout=120)
                audio = read_stereo(target,48000)
                digest = sha256(target); target.unlink()
                return audio, digest, rows

            if args.phase == 'bank':
                events = refs/'edm-probe.tsv'
                assert sha256(events) == manifest['events_sha256']
                regions = {'whole':(0,288000),'attack':(24000,36000),'sustain':(48000,168000),'release':(168000,216000)}
                report['geometry'] = {'rate':48000,'frames':288000,'block':256,'events_sha256':sha256(events),'regions':regions}
                for entry in manifest['patches'][:args.limit]:
                    identity = entry['id']; b = int(identity[4:6]); i = entry['index']
                    message = banks[b][i]; name, raw = decode_single(message)
                    assert name == entry['name'] and sha256_bytes(message) == entry['source_sha256']
                    target = refs/entry['wav']; assert sha256(target) == entry['wav_sha256']
                    check_recorded_reference_log(refs/f'{identity}.log',entry['reference_log'])
                    state = refs/f'{identity}-state.syx'
                    assert sha256(state) == entry['state_sha256']
                    live = current_single(state.read_bytes(),name)
                    assert sha256_bytes(live) == entry['expected_version12_sha256']
                    reference = read_stereo(target,48000)
                    audio, digest, rows = native(message,events,288000,63+raw[144])
                    row = {'id':identity,'name':name,'raw_volume':raw[91],'unison':rows.get('unison'),
                           'filter_saturation_raw49':raw[49],'filter1_raw51':raw[51],
                           'filter_balance':rows.get('filterBalance'),'cutoff2_hz':rows.get('cutoff2Hz'),
                           'source_sha256':sha256_bytes(message),'reference_wav_sha256':entry['wav_sha256'],
                           'reference_state_sha256':entry['state_sha256'],
                           'reference':metrics(reference,regions),'native':metrics(audio,regions),'native_wav_sha256':digest}
                    if int(rows.get('unison','1')) > 1:
                        audio, digest, _ = native(message,events,288000,63+raw[144],{'ti2UnisonMix':'1'})
                        row['experimental_unison'] = metrics(audio,regions); row['unison_wav_sha256'] = digest
                    if identity in baseline_cases:
                        old = baseline_cases[identity]
                        row['baseline_wav_exact'] = row['native_wav_sha256'] == old['native_wav_sha256']
                        row['change_from_baseline_db'] = row['native']['whole']['rms_dbfs']-old['native']['whole']['rms_dbfs']
                        row['baseline_level_delta_db'] = old['native']['whole']['rms_dbfs']-old['reference']['whole']['rms_dbfs']
                    report['cases'].append(row)
                    write_json(output,report)
                    print(f"BANK {identity} {name}: {row['native']['whole']['rms_dbfs']-row['reference']['whole']['rms_dbfs']:.2f} dB",flush=True)
            else:
                assert sha256(args.reference_binary) == manifest['reference_binary_sha256']
                assert sha256(args.firmware) == manifest['firmware_sha256']
                report['reference_binary_sha256'] = sha256(args.reference_binary)
                report['firmware_sha256'] = sha256(args.firmware)
                # Use independently upgraded, live-verified version12 program,
                # avoiding assumptions about legacy firmware migration.
                entry = next(x for x in manifest['patches'] if x['id']==args.identity)
                state = refs/(args.identity+'-state.syx'); assert sha256(state)==entry['state_sha256']
                template = current_single(state.read_bytes(),entry['name'])
                report['identity'],report['name'] = args.identity,entry['name']
                assert sha256_bytes(template)==entry['expected_version12_sha256']
                _, original_raw = decode_single(template); assert original_raw[0]==12
                # Fixed monitor interventions change actual controls on both
                # engines, never normalize their returned audio.
                flat = {59:0,60:127,61:127,62:64,63:0}
                open_filter = {40:127,41:127,42:0,43:0,44:0,45:0,46:64,47:64,
                               48:0,49:0,51:0,52:0,53:0}
                cases = {'full':{},'saturation_off':{49:0},'single_lane':{504:0},
                         'single_saturation_off':{504:0,49:0},'flat_amp':flat,
                         'open_filters_keep_saturation':{**open_filter,49:original_raw[49]},
                         'open_filters':open_filter,'single_flat_open':{504:0,**flat,**open_filter},
                         'unison_flat_open':{**flat,**open_filter}}
                if args.phase == 'sources':
                    cases = {'full':{},'saturation_off':{49:0},'single_full':{504:0}, 'single_flat':{504:0,**flat},
                             'single_open':{504:0,**open_filter},
                             'single_flat_open':{504:0,**flat,**open_filter},
                             'single_flat_open_osc3_off':{504:0,**flat,**open_filter,169:0,170:0},
                             'unison_flat_open':{**flat,**open_filter},
                             'single_flat_env0':{504:0,**flat,44:0,45:0},
                             'single_flat_env0_linkoff':{504:0,**flat,44:0,45:0,160:0},
                             'single_flat_env0_linkoff_sat0':{504:0,**flat,44:0,45:0,160:0,49:0},
                             'source1_endpoint':{},'source2_endpoint':{}}
                if args.phase == 'corroborate':
                    cases = {'full':{},'single_lane':{504:0},'saturation_off':{49:0},
                             'single_flat_open':{504:0,**flat,**open_filter}}
                if args.phase == 'mixer':
                    monitor = {504:0,**flat,40:127,41:127,42:0,43:0,44:0,45:0,160:0}
                    cases = {'single_flat_open_F2':monitor,
                             'single_flat_open_F2_osc3off':{**monitor,169:0,170:0},
                             'single_flat_open_F2_sync_off':{**monitor,28:0},
                             'single_flat_open_F2_osc3off_sync_off':{**monitor,169:0,170:0,28:0},
                             'single_flat_open_F2_main_section0':{**monitor,36:0},
                             'single_flat_open_F2_main_section64':{**monitor,36:64},
                             'single_flat_open_F2_osc3volume127':{**monitor,170:127},
                             'single_flat_open_F2_neutralmod':{**OVERRIDES,**monitor},
                             'single_flat_open_F2_osc3off_neutralmod':{**OVERRIDES,**monitor,169:0,170:0}}
                if args.phase == 'eq':
                    cases = {'full':{},'flat_eq':{220:64,223:64,224:64},
                             'single':{504:0},'single_flat_eq':{504:0,220:64,223:64,224:64}}
                if args.phase == 'coherent':
                    assert original_raw[163]!=0,'Only actual fixed-phase programs belong in this cohort'
                    cases={f'lanes_{n}':{504:n-1,505:0} for n in range(1,7)}
                    report['response_acceptance']='Unclipped per-engine lane-count RMS gain relative to its own singleton must agree within1dB; not full-patch sound parity.'
                if args.phase == 'third_delta':
                    cases={'full':{504:0},'third_zero':{504:0,170:0}}
                    report['delta_scope']='Unfitted subtraction with OSC3 selector retained; diagnostic component isolation, not proof of primary-source independence.'
                report['monitor_volume_raw91'] = args.monitor_volume
                report['source_volume_raw36'] = args.source_volume
                events = work/'events.tsv'
                events.write_text(f'49152 note_on {args.note} 100\n98304 note_off {args.note} 0\n')
                regions = {'gate':(49152,98304),'attack':(49152,58752),'held':(58752,98304),'tail':(98304,147456)}
                report['geometry'] = {'rate':48000,'frames':147456,'block':256,'events':events.read_text(),'regions':regions}
                report['interventions'] = cases
                delta_audio={}
                for label, edits in cases.items():
                    current_template = template
                    if label.startswith('source'):
                        current_template = edm_source_isolation.stage(template,int(label[6]))
                    _,current_raw = decode_single(current_template)
                    raw = bytearray(current_raw)
                    for key,value in edits.items(): raw[key] = value
                    if args.monitor_volume is not None:
                        assert 0 <= args.monitor_volume <= 127
                        raw[91] = args.monitor_volume
                    if args.source_volume is not None:raw[36]=args.source_volume
                    for key,value in extra_controls.items():raw[key]=value
                    message = encode(raw,current_template)
                    syx = work/'reference-input.syx'; syx.write_bytes(message)
                    wav, log, readback = work/'reference.wav',work/'reference.log',work/'readback.syx'
                    command = [str(args.reference_binary),'render',str(args.firmware),str(syx),str(events),'48000','147456','256',str(wav),str(readback)]
                    with log.open('w') as stream:
                        subprocess.run(command,check=True,stdout=stream,stderr=stream,timeout=300)
                    report['last_reference_diagnostics_notices'] = [line for line in log.read_text(errors='replace').splitlines()
                        if any(word in line.lower() for word in ['mmu','fallback','error','illegal','shared','memory'])][:30]
                    diagnostics = check_reference_log(log,require_mmu=True)
                    live = current_single(readback.read_bytes(),entry['name'])
                    _,actual = decode_single(live)
                    mismatches = {str(i):[a,b] for i,(a,b) in enumerate(zip(raw,actual)) if a!=b}
                    if mismatches: raise ValueError(f'{label} readback mismatch: {mismatches}')
                    reference = read_stereo(wav,48000)
                    if args.phase=='third_delta':delta_audio[(label,'reference')]=reference.copy()
                    row = {'id':label,'source_sha256':sha256(syx),'reference_wav_sha256':sha256(wav),
                           'readback_sha256':sha256(readback),'all512_readback_match':True,'reference_log':diagnostics,
                           'reference':metrics(reference,regions)}
                    for key, overrides in [('native',{}),('experimental_unison',{'ti2UnisonMix':'1'})]:
                        audio,digest,rows = native(message,events,147456,63+raw[144],overrides)
                        row[key] = metrics(audio,regions);row[key+'_wav_sha256'] = digest
                        if args.phase=='third_delta' and key=='native':delta_audio[(label,'native')]=audio.copy()
                        if key == 'native':
                            row['imported'] = {k:rows.get(k) for k in ['gain','unison','oscillator3Level','oscillator3',
                                'oscillatorSectionGain','ti2ClassicFilters','ti2ParallelMix','filterBalance','cutoffHz',
                                'cutoff2Hz','filter1EnvelopeOctaves','filter2EnvelopeOctaves','amplitude.sustain',
                                'effects.eqLowGainDb','effects.eqMidGainDb','effects.eqHighGainDb',
                                'tiModulation.softDestination0']}
                    if args.phase == 'eq':
                        # Native diagnostic only: an unassigned soft control
                        # destination admits the existing EQ module, without
                        # changing gains or enabling other research models.
                        for key,overrides in [('native_eq_only',{'tiModulation.softDestination0':'112'}),
                            ('native_eq_and_unison',{'tiModulation.softDestination0':'112','ti2UnisonMix':'1'}),
                            ('native_eq_aligned',{'tiModulation.softDestination0':'112','unisonPhaseSpread':'0'}),
                            ('native_eq_aligned_unison',{'tiModulation.softDestination0':'112','unisonPhaseSpread':'0','ti2UnisonMix':'1'})]:
                            audio,digest,_ = native(message,events,147456,63+raw[144],overrides)
                            row[key] = metrics(audio,regions);row[key+'_wav_sha256'] = digest
                    if label == 'full':
                        original_message = banks[int(args.identity[4:6])][entry['index']]
                        if args.monitor_volume is None:
                            audio,digest,_ = native(original_message,events,147456,63+raw[144])
                            row['legacy_import_native'] = metrics(audio,regions)
                            row['legacy_import_native_wav_sha256'] = digest
                    if label in ['full','single_full','single_flat']:
                        audio,digest,_ = native(message,events,147456,63+raw[144],
                            {'ti2ClassicFilters':'1','ti2ParallelMix':'1'})
                        row['forced_recovered_filters'] = metrics(audio,regions)
                        row['forced_recovered_filters_wav_sha256'] = digest
                    report['cases'].append(row); write_json(output,report)
                    for path in [wav,log,readback]:path.unlink()
                    print(f"CAUSAL {label}: native-ref {row['native']['gate']['rms_dbfs']-row['reference']['gate']['rms_dbfs']:.2f} dB",flush=True)
                if args.phase=='third_delta':
                    report['third_component']={}
                    expected=440*2**((args.note+int(original_raw[171])-64+int(original_raw[93])-64-69)/12)
                    for key in ['reference','native']:
                        component=delta_audio[('full',key)]-delta_audio[('third_zero',key)]
                        report['third_component'][key]={'expected_frequency_hz':expected,
                            'dominant_frequency_hz':frequency(component[58752:98304,0],48000),
                            'harmonics_at_expected_hz':harmonic_levels(component,expected,48000,start_frame=58752,stop_frame=98304,max_harmonics=10),
                            'metrics':metrics(component,regions)}
            report['cleanup'] = 'DSP Lab-owned workspace removed; no generated audio, presets, binaries or snapshots retained.'
        report['cleanup_verified'] = not work.exists()
        write_json(output,report)
    except Exception as error:
        report['failure'] = str(error)
        report['cleanup_verified'] = not work.exists() if 'work' in locals() else True
        if isinstance(error,subprocess.CalledProcessError):
            report['stderr'] = str(error.stderr)
        write_json(output,report)
        raise


def sha256_bytes(data):
    from hashlib import sha256 as digest
    return digest(data).hexdigest()


if __name__ == '__main__':
    main()
