#!/usr/bin/env python3
"""Current-kernel repeat of 100 isolated TI2 probes with immutable native renderer.

Audio, firmware, tables and worker analyses remain private. Each case verifies its
source/reference provenance and renders both engines anew. Native rendering uses
both recovered envelope and filter resources.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import statistics
import subprocess

from experiment_campaign import ROOT, cases, digest, downloads_firmware_provenance, inspect_audio
from compare import compare, read_wav

OUTPUT = ROOT / 'private/edm-experiments-v2'
RESOURCES = {
    'arpeggiator': ROOT / 'private/ti2-arpeggiator.patterns',
    'wavetable': ROOT / 'private/virus-wave-library/ti-wavetables.vwt',
    'classic': ROOT / 'private/virus-wave-library/classic-waveforms.vcw',
    'envelope': ROOT / 'private/kernel-integration/ti2-envelope-v2.tables',
    'filter': ROOT / 'private/filter-integration/ti2-filter-v2.tables',
}


def reference_configuration(root=ROOT, environ=None):
    """Resolve local reference tools, with explicit overrides for linked checkouts."""
    env = os.environ if environ is None else environ
    local_reference = root / 'build/reference/ti2-reference'
    source = root if local_reference.is_file() else (root / 'private/gearmulator').resolve().parent.parent
    source = Path(env.get('VIRION_REFERENCE_ROOT', str(source))).expanduser()
    local_calibration = root / 'build/volume-calibration/volume-curve.json'
    default_calibration = local_calibration if 'VIRION_REFERENCE_ROOT' not in env and local_calibration.is_file() else source / 'build/volume-calibration/volume-curve.json'
    reference = Path(env.get('VIRION_REFERENCE_RENDERER', str(source / 'build/reference/ti2-reference'))).expanduser()
    calibration = Path(env.get('VIRION_REFERENCE_CALIBRATION', str(default_calibration))).expanduser()
    return reference, calibration


def case_index(identity):
    if len(identity) != 4 or identity[0] != 'c' or not identity[1:].isdigit():
        raise ValueError('Expected c201 through c300')
    index = int(identity[1:]) - 201
    if not 0 <= index < 100:
        raise ValueError('Expected c201 through c300')
    return index


def run_case(identity, output=OUTPUT):
    index = case_index(identity)
    baseline = json.loads((output / 'baseline.json').read_text())
    native = output / 'binaries/render-sequence'
    if digest(native) != baseline['native_binary_sha256']:
        raise ValueError('Frozen native renderer differs from baseline manifest')
    old_case = cases()[index]
    prior = ROOT / 'private/edm-experiments' / old_case['id']
    old = json.loads((prior / 'result.json').read_text())
    reference, calibration_path = reference_configuration()
    firmware = ROOT / 'private/ostirus/Access Virus TI.bin'
    calibration = json.loads(calibration_path.read_text())['calibration']
    provenance = downloads_firmware_provenance(firmware)
    if not calibration['passed']:
        raise ValueError('Reference calibration failed')
    if calibration['reference_binary_sha256'] != digest(reference) or calibration['firmware_sha256'] != digest(firmware):
        raise ValueError('Current reference does not match calibration')
    if old['source_sysex_sha256'] != digest(prior / 'probe.syx') or old['events_sha256'] != digest(prior / 'events.tsv'):
        raise ValueError('Previous fixture hashes differ')
    if old['reference_binary_sha256'] != digest(reference) or old['firmware_sha256'] != digest(firmware):
        raise ValueError('Previous reference does not match calibrated binary/firmware')
    directory = output / identity
    directory.mkdir(parents=True, exist_ok=True)
    for name in ['probe.syx', 'events.tsv']:
        shutil.copyfile(prior / name, directory / name)
    reference_command = [str(reference), 'render', str(firmware), str(directory / 'probe.syx'),
                         str(directory / 'events.tsv'), '48000', '144000', '256', str(directory / 'reference.wav')]
    reference_process = subprocess.run(reference_command, cwd=ROOT, capture_output=True, text=True)
    (directory / 'reference.log').write_text(reference_process.stdout + reference_process.stderr)
    if reference_process.returncode:
        raise RuntimeError('Fresh reference render failed: ' + reference_process.stderr[-1000:])
    rate, reference_audio = read_wav(directory / 'reference.wav')
    if rate != 48000 or len(reference_audio) != 144000:
        raise ValueError('Reference audio format differs')
    command = [str(native), str(directory / 'native.wav'), str(directory / 'probe.syx'), str(directory / 'events.tsv'),
               '48000', '144000', '256', str(RESOURCES['arpeggiator']), str(RESOURCES['wavetable']), str(RESOURCES['classic']),
               '--ti2-envelopes', str(RESOURCES['envelope']), '--ti2-filters', str(RESOURCES['filter'])]
    process = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    (directory / 'native.log').write_text(process.stdout + process.stderr)
    report = {
        'format': 2, 'case': {**old_case, 'id': identity, 'original_case_id': old_case['id']},
        'status': 'native_render_failed' if process.returncode else 'measured',
        'native_returncode': process.returncode, 'native_binary_sha256': digest(native),
        'reference_binary_sha256': digest(reference), 'firmware_provenance': provenance,
        'source_sysex_sha256': digest(directory / 'probe.syx'), 'events_sha256': digest(directory / 'events.tsv'),
        'reference_wav_sha256': digest(directory / 'reference.wav'),
        'reference_reuse': False,
        'reference_matches_previous_wav': digest(directory / 'reference.wav') == digest(prior / 'reference.wav'),
        'previous_native_binary_sha256': old['native_binary_sha256'],
        'resource_sha256': {key: digest(value) for key, value in RESOURCES.items()},
        'reference_calibration': calibration, 'rate': 48000, 'frames': 144000, 'block': 256,
        'normalization': 'none', 'candidate_offset_frames': 0, 'sound_equivalence': 'not_established',
        'native_diagnostics': process.stderr.splitlines(), 'previous_metrics': old['metrics'],
    }
    if not process.returncode:
        native_rate, native_audio = read_wav(directory / 'native.wav')
        if native_rate != 48000 or len(native_audio) != 144000:
            raise ValueError('Native audio format differs')
        report['native_wav_sha256'] = digest(directory / 'native.wav')
        report['metrics'] = compare(reference_audio, native_audio, rate)
        report['native_audio_diagnostics'] = inspect_audio(native_audio, rate)
    temporary = directory / 'result.json.tmp'
    temporary.write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
    temporary.replace(directory / 'result.json')
    return report


def summarize(output=OUTPUT):
    baseline = json.loads((output / 'baseline.json').read_text())
    ledger = json.loads((output / 'coordinator-ledger.json').read_text())['entries']
    results = []
    for entry in ledger:
        directory = output / entry['id']
        result_path = directory / 'result.json'
        if not result_path.exists():
            continue
        result = json.loads(result_path.read_text())
        analysis = directory / 'analysis.md'
        results.append({
            'id': entry['id'], 'worker_task': entry['task'],
            'analysis_completed': analysis.exists(),
            'analysis_sha256': digest(analysis) if analysis.exists() else None,
            **{key: result[key] for key in ['case', 'status', 'source_sysex_sha256', 'events_sha256',
               'reference_wav_sha256', 'native_wav_sha256', 'native_binary_sha256', 'reference_binary_sha256', 'resource_sha256',
               'reference_reuse', 'reference_matches_previous_wav', 'previous_native_binary_sha256', 'metrics', 'previous_metrics'] if key in result},
        })
    if len({entry['task'] for entry in ledger}) != len(ledger):
        raise ValueError('Worker assignments are not distinct')
    measured = [result for result in results if result['status'] == 'measured']
    native_hash = digest(output / 'binaries/render-sequence')
    if native_hash != baseline['native_binary_sha256'] or any(result['native_binary_sha256'] != native_hash for result in results):
        raise ValueError('Frozen native renderer changed during the campaign')
    if len({result['reference_binary_sha256'] for result in results}) > 1:
        raise ValueError('Reference renderer changed during the campaign')
    if len({json.dumps(result['resource_sha256'], sort_keys=True) for result in results}) > 1:
        raise ValueError('Native resources changed during the campaign')
    report = {
        'format': 2, 'requested_workers': 100, 'assigned_workers': len(ledger),
        'completed_workers': sum(result['analysis_completed'] for result in results),
        'measured_cases': len(measured), 'native_source_commit': baseline['source_commit'],
        'native_binary_sha256': digest(output / 'binaries/render-sequence'),
        'reference_firmware_provenance': downloads_firmware_provenance(ROOT / 'private/ostirus/Access Virus TI.bin'),
        'rate': 48000, 'frames_per_case': 144000, 'block': 256, 'normalization': 'none', 'offset_frames': 0,
        'sound_equivalence': 'not_established', 'full_EDM_bank_validation': False,
        'scope': '100 authored single-parameter probes of frozen recovered-envelope/filter native baseline; ongoing engine changes excluded',
        'reference_audio_reused': False,
        'limitations': [
            '100 probes do not establish complete equivalence for 256 EDM presets',
            'The frozen renderer predates any engine changes made during this campaign',
            'Worker firmware evidence reviews build on prior captured instruction/data-flow findings',
            'No CPU benchmarking is performed during concurrent DSP work',
        ], 'results': results,
    }
    if measured:
        report['summary'] = {
            'spectral_improved_vs_previous_probe': sum(r['metrics']['spectral_magnitude_rmse_db'] < r['previous_metrics']['spectral_magnitude_rmse_db'] for r in measured),
            'reference_silent': sum(r['metrics']['reference']['silent'] for r in measured),
            'native_silent': sum(r['metrics']['candidate']['silent'] for r in measured),
            'reference_clipped_cases': sum(r['metrics']['reference']['clipped_samples'] > 0 for r in measured),
            'native_clipped_cases': sum(r['metrics']['candidate']['clipped_samples'] > 0 for r in measured),
            'median_previous_spectral_rmse_db': statistics.median(r['previous_metrics']['spectral_magnitude_rmse_db'] for r in measured),
            'median_current_spectral_rmse_db': statistics.median(r['metrics']['spectral_magnitude_rmse_db'] for r in measured),
        }
    groups = {}
    for result in measured:
        groups.setdefault(result['native_wav_sha256'], []).append(result)
    report['native_audio_collisions_with_distinct_references'] = [
        {'cases': [r['id'] for r in group],
         'families': sorted({r['case']['family'] for r in group}),
         'native_wav_sha256': native_hash,
         'distinct_reference_wavs': len({r['reference_wav_sha256'] for r in group})}
        for native_hash, group in groups.items()
        if len(group) > 1 and len({r['reference_wav_sha256'] for r in group}) > 1
    ]
    public = ROOT / 'docs/research/edm-experiment-campaign-v2.json'
    public.write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
    lines = ['# Recovered-kernel DSP experiment campaign', '',
        f"Completed {report['completed_workers']} of 100 requested independent worker agents; {len(measured)} probes measured.", '',
        'Each worker rerenders a distinct authored probe through the frozen native engine and calibrated TI2 reference, using the user’s Downloads firmware. Both recovered envelope and filter resources are enabled. No gain, pitch, phase or time fitting is applied.', '',
        'This campaign measures the committed all-filter baseline before concurrent native DSP changes. It does not validate complete EDM-patch equivalence. Worker reviews reference earlier firmware instruction/data-flow evidence and inspect the preserved native baseline source.', '',
        'See [numeric results and worker ledger](edm-experiment-campaign-v2.json). Firmware, recovered tables, samples and rendered audio remain private.', '']
    if measured:
        summary = report['summary']
        lines += [f"Median spectral magnitude RMSE: {summary['median_previous_spectral_rmse_db']:.3f} → {summary['median_current_spectral_rmse_db']:.3f} dB. {summary['spectral_improved_vs_previous_probe']} of {len(measured)} probes improve on that metric. These values do not imply waveform or full-device parity.", '']
    lines += ['| Worker | Family | Raw | Spectral RMSE (dB) | Level delta (dB) |', '| --- | --- | ---: | ---: | ---: |']
    for result in measured:
        case = result['case']; metrics = result['metrics']
        lines.append(f"| {result['id']} | {case['family']} | {case['value']} | {metrics['spectral_magnitude_rmse_db']:.3f} | {metrics['level_delta_db']:.3f} |")
    (ROOT / 'docs/research/edm-experiment-campaign-v2.md').write_text('\n'.join(lines) + '\n')
    print(json.dumps({key: report[key] for key in ['assigned_workers', 'completed_workers', 'measured_cases']}, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('identity')
    args = parser.parse_args()
    if args.identity == 'summary':
        summarize()
        return
    report = run_case(args.identity)
    print(json.dumps({key: report[key] for key in ['case', 'status', 'metrics'] if key in report}, indent=2))


if __name__ == '__main__':
    main()
