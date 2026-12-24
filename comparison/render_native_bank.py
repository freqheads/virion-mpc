#!/usr/bin/env python3
"""Render imported native patches against an existing, hashed TI2 reference set.

Uses the same staged SysEx and MIDI event fixture. No level, latency or pitch
fitting is applied. Reports are measurements, never automatic parity claims.
"""

from dsp_lab.provenance import sha256
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

from compare import compare, read_wav
from reference_diagnostics import check_recorded_reference_log
from bank import decode_single


def render(args):
    reference = json.loads(args.reference.read_text())
    bank = json.loads((args.bank / 'bank-manifest.json').read_text())
    if reference['archive_sha256'] != bank['archive_sha256']:
        raise ValueError('Native and reference bank archive hashes differ')
    calibration=reference.get('calibration',{})
    if not calibration.get('passed') or calibration.get('reference_binary_sha256')!=reference['reference_binary_sha256'] or calibration.get('firmware_sha256')!=reference['firmware_sha256']:
        raise ValueError('Reference lacks matching pitch calibration; regenerate it with render_bank.py')
    catalog = {p['id']: p for p in bank['patches']}
    fixtures = args.reference.parent
    for check in calibration.get('checks',[]):
        if 'reference_log' in check:
            rate=check.get('rate')
            if rate not in (44100,48000):raise ValueError('Invalid calibrated reference log rate')
            check_recorded_reference_log(fixtures/'calibration'/f'sine-{rate}.log',check['reference_log'])
    events = fixtures / 'edm-probe.tsv'
    expected_events = reference.get('events_sha256')
    if not expected_events or sha256(events) != expected_events:
        raise ValueError('Reference event fixture hash differs')
    args.output.mkdir(parents=True, exist_ok=True)
    resource_args = [str(p.resolve()) if p else '-' for p in
                     (args.arp_library, args.wavetable_library, args.classic_library)]
    report = {
        'format': 1, 'reference_manifest_sha256': sha256(args.reference),
        'reference_firmware_sha256': reference['firmware_sha256'],
        'reference_binary_sha256': reference['reference_binary_sha256'],
        'reference_calibration': calibration,
        'native_binary_sha256': sha256(args.renderer),
        'archive_sha256': reference['archive_sha256'], 'events_sha256': sha256(events),
        'events_provenance': 'recorded_by_reference_renderer',
        'resource_sha256': {name: sha256(path) for name, path in [
            ('arp', args.arp_library), ('wavetable', args.wavetable_library),
            ('classic', args.classic_library), ('envelope', args.envelope_library), ('filter', args.filter_library),
            ('effects',getattr(args,'effect_library',None)),
            ('ti2_waves',getattr(args,'ti2_wave_library',None)),('oscillator',getattr(args,'oscillator_library',None))] if path},
        'experimental_filter_envelope_override':getattr(args,'filter_envelope',None),
        'experimental_effect_sends_override':getattr(args,'effect_sends',None),
        'experimental_effect_research_models_override':getattr(args,'effect_research_models',None),
        'experimental_section_gain_override':getattr(args,'section_gain',None),
        'experimental_classic_keyfollow_override':getattr(args,'classic_keyfollow',None),
        'experimental_paired_filters_override':getattr(args,'paired_filters',None),
        'normalization': 'none', 'candidate_offset_frames': args.offset_frames,
        'native_preset_override': bool(getattr(args, 'native_preset_directory', None)),
        'status': 'native_partial_mapping_not_sound_equivalent', 'patches': []}
    for patch in reference['patches']:
        identity = patch['id']
        if not re.fullmatch(r'bank\d+-patch\d+', identity):
            raise ValueError('Invalid reference patch identity')
        if 'reference_log' in patch:
            check_recorded_reference_log(fixtures/f'{identity}.log',patch['reference_log'])
        source = args.bank / catalog[identity]['reference_sysex']
        if sha256(source) != patch['edit_buffer_sha256']:
            raise ValueError(f'Source patch hash differs: {identity}')
        original = fixtures / patch['wav']
        if sha256(original) != patch['wav_sha256']:
            raise ValueError(f'Reference audio hash differs: {identity}')
        native_source = source
        preset_directory = getattr(args, 'native_preset_directory', None)
        if preset_directory:
            native_source = preset_directory / f'{identity}.virion'
            if not native_source.is_file():
                raise ValueError(f'Missing explicit native preset override: {identity}')
        target = args.output / f'{identity}-virion.wav'
        if target.resolve() in (source.resolve(), native_source.resolve(), original.resolve(), events.resolve()):
            raise ValueError('Candidate output would overwrite an input')
        command = [str(args.renderer.resolve()), str(target.resolve()), str(native_source.resolve()),
                   str(events.resolve()), str(reference['rate']), str(reference['frames']),
                   str(reference['block']), *resource_args]
        if getattr(args,'ti2_wave_library',None):command += ['--ti2-waves',str(args.ti2_wave_library.resolve())]
        if getattr(args,'oscillator_library',None):command += ['--ti2-oscillators',str(args.oscillator_library.resolve())]
        if args.filter_library:command += ['--ti2-filters',str(args.filter_library.resolve())]
        if args.envelope_library:command += ['--ti2-envelopes',str(args.envelope_library.resolve())]
        if getattr(args,'effect_library',None):command += ['--ti2-effects',str(args.effect_library.resolve())]
        if getattr(args,'filter_envelope',None) is not None:command += ['--ti2-filter-envelope',str(args.filter_envelope)]
        if getattr(args,'effect_sends',None) is not None:command += ['--ti2-effect-sends',str(args.effect_sends)]
        if getattr(args,'effect_research_models',None) is not None:command += ['--ti2-effect-research-models',str(args.effect_research_models)]
        if getattr(args,'section_gain',None) is not None:command += ['--ti2-section-gain',str(args.section_gain)]
        if getattr(args,'classic_keyfollow',None) is not None:command += ['--ti2-classic-keyfollow',str(args.classic_keyfollow)]
        if getattr(args,'paired_filters',None) is not None:command += ['--paired-filters',str(args.paired_filters)]
        if preset_directory:
            _, raw = decode_single(source.read_bytes())
            source_tempo = 63 + raw[144]
            command += ['--tempo', str(source_tempo)]
        rendered = subprocess.run(command, capture_output=True, text=True)
        (args.output / f'{identity}.log').write_text(rendered.stdout + rendered.stderr)
        entry = {'id': identity, 'name': patch['name'],
                 'source_sysex_sha256': sha256(source), 'command': command,
                 'import_warnings': rendered.stderr.splitlines(),
                 'native_playback': 'pending_validation'}
        if preset_directory:
            entry['source_host_tempo_bpm'] = source_tempo
            entry['native_preset_sha256'] = sha256(native_source)
            entry['native_preset_path'] = str(native_source.resolve())
        if rendered.returncode:
            entry.update(status='render_failed', returncode=rendered.returncode)
        else:
            rate, ref_audio = read_wav(original)
            other_rate, native_audio = read_wav(target)
            if rate != other_rate or rate != reference['rate'] or len(ref_audio) != reference['frames'] or len(native_audio) != len(ref_audio):
                raise ValueError(f'Audio rate/length mismatch: {identity}')
            entry.update(status='measured', wav=target.name, wav_sha256=sha256(target),
                         metrics=compare(ref_audio, native_audio, rate, args.offset_frames))
        report['patches'].append(entry)
        (args.output / 'native-comparison.json').write_text(
            json.dumps(report, indent=2, allow_nan=False) + '\n')
        print(f"{identity} {patch['name']}: {entry['status']}", flush=True)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', required=True, type=Path)
    parser.add_argument('--bank', required=True, type=Path)
    parser.add_argument('--renderer', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--arp-library', type=Path)
    parser.add_argument('--wavetable-library', type=Path)
    parser.add_argument('--classic-library', type=Path)
    parser.add_argument('--filter-library', type=Path)
    parser.add_argument('--effect-library', type=Path)
    parser.add_argument('--envelope-library', type=Path)
    parser.add_argument('--filter-envelope',type=int,choices=(0,1),help='Explicit experimental raw filter-envelope override; default preserves preset mode')
    parser.add_argument('--effect-sends',type=int,choices=(0,1),help='Override effect Send weights (0 disables all, 1 includes expanded effects); default enables ordinary imported Classic Delay only with its resource')
    parser.add_argument('--effect-research-models',type=int,choices=(0,1),help='Explicit broader legacy FX research profile; default off, not a full-bank fidelity qualification')
    parser.add_argument('--ti2-wave-library', type=Path)
    parser.add_argument('--oscillator-library', type=Path)
    parser.add_argument('--section-gain',type=int,choices=(0,1),help='Experimental recovered source-section gain; default off, requires envelope resource')
    parser.add_argument('--classic-keyfollow',type=int,choices=(0,1),help='Experimental generic-classic keyfollow consumer; default off')
    parser.add_argument('--paired-filters',type=int,choices=(0,1),help='Explicit setup-only paired-filter processing; architecture/filter/Unison guards remain')
    parser.add_argument('--native-preset-directory', type=Path,
                        help='Explicit experimental .virion overrides, each separately hashed; original source/ref hashes remain checked')
    parser.add_argument('--offset-frames', type=int, default=0)
    args = parser.parse_args()
    if args.filter_envelope==1 and not args.envelope_library:parser.error('--filter-envelope 1 requires --envelope-library')
    if args.effect_sends==1 and not args.envelope_library:parser.error('--effect-sends 1 requires --envelope-library')
    if args.section_gain==1 and not args.envelope_library:parser.error('--section-gain 1 requires --envelope-library')
    report = render(args)
    if any(p['status'] != 'measured' for p in report['patches']):
        parser.exit(1, 'Some native patches failed to render; see native-comparison.json\n')


if __name__ == '__main__':
    main()
