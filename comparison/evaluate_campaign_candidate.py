#!/usr/bin/env python3
"""Measure a frozen native candidate against all 100 completed campaign references.

Reuses only hashed fresh reference audio. No firmware, samples, audio or private
paths are embedded in the public report, and no fitting is applied.
"""
import argparse
import json
from pathlib import Path
import statistics
import subprocess

from compare import compare, read_wav
from experiment_campaign_v2 import ROOT, RESOURCES
from experiment_campaign import digest, downloads_firmware_provenance


def evaluate(campaign, renderer, filters, output, progress=True):
    provenance = downloads_firmware_provenance(ROOT/'private/ostirus/Access Virus TI.bin')
    binary_hash = digest(renderer)
    resources = {**RESOURCES, 'filter': filters}
    resource_hashes = {key: digest(path) for key, path in resources.items()}
    cases = []
    for index in range(201, 301):
        directory = campaign / f'c{index}'
        baseline = json.loads((directory/'result.json').read_text())
        if baseline['status'] != 'measured' or baseline['case']['id'] != f'c{index}':
            raise ValueError('Campaign is incomplete or has mismatched identities')
        calibration = baseline['reference_calibration']
        if not calibration['passed'] or calibration['reference_binary_sha256'] != baseline['reference_binary_sha256'] or calibration['firmware_sha256'] != provenance['firmware_sha256']:
            raise ValueError('Reference calibration/firmware differs')
        for name, key in [('probe.syx','source_sysex_sha256'), ('events.tsv','events_sha256'), ('reference.wav','reference_wav_sha256')]:
            if digest(directory/name) != baseline[key]:
                raise ValueError('Campaign source/event/audio hash differs: ' + f'c{index}')
        if any(baseline['resource_sha256'][key] != value for key, value in resource_hashes.items() if key != 'filter'):
            raise ValueError('Non-filter resources differ from the campaign')
        if cases and any(baseline[key] != cases[0][1][key] for key in ('native_binary_sha256','reference_binary_sha256','resource_sha256')):
            raise ValueError('Campaign mixes binary/resource baselines')
        cases.append((directory, baseline))
    output.mkdir(parents=True, exist_ok=True)
    report = {'format':1, 'firmware_provenance':provenance, 'reference_binary_sha256':cases[0][1]['reference_binary_sha256'],
              'reference_calibration':cases[0][1]['reference_calibration'],
              'baseline_native_binary_sha256':cases[0][1]['native_binary_sha256'], 'native_binary_sha256':binary_hash,
              'resource_sha256':resource_hashes, 'normalization':'none', 'offset_frames':0,
              'scope':'100 authored probes; distinct from full EDM-bank comparisons',
              'complete_sound_equivalence':False, 'patches':[]}
    for directory, baseline in cases:
        identity = baseline['case']['id']
        target = output / (identity+'.wav')
        if target.resolve() in [(directory/name).resolve() for name in ('reference.wav','probe.syx','events.tsv')]:
            raise ValueError('Candidate output would overwrite an input')
        command = [str(renderer.resolve()), str(target.resolve()), str((directory/'probe.syx').resolve()),
                   str((directory/'events.tsv').resolve()), str(baseline['rate']), str(baseline['frames']), str(baseline['block']),
                   *[str(resources[key].resolve()) for key in ('arpeggiator','wavetable','classic')],
                   '--ti2-envelopes', str(resources['envelope'].resolve()), '--ti2-filters', str(filters.resolve())]
        process = subprocess.run(command, capture_output=True, text=True)
        (output/(identity+'.log')).write_text(process.stdout+process.stderr)
        entry = {'id':identity, 'family':baseline['case']['family'], 'raw':baseline['case']['value'],
                 'source_sysex_sha256':baseline['source_sysex_sha256'], 'events_sha256':baseline['events_sha256'],
                 'reference_wav_sha256':baseline['reference_wav_sha256'], 'baseline':baseline['metrics'],
                 'status':'render_failed' if process.returncode else 'measured'}
        if not process.returncode:
            rate, reference_audio = read_wav(directory/'reference.wav')
            candidate_rate, audio = read_wav(target)
            if rate != candidate_rate or rate != baseline['rate'] or len(reference_audio) != baseline['frames']:
                raise ValueError('Candidate/reference format differs')
            entry.update(candidate=compare(reference_audio,audio,rate), wav_sha256=digest(target))
        else:
            entry['returncode'] = process.returncode
        report['patches'].append(entry)
        if progress:print(identity, entry['status'], flush=True)
    if digest(renderer) != binary_hash or any(digest(path) != resource_hashes[key] for key, path in resources.items()):
        raise ValueError('Candidate binary/resources changed during the run')
    measured = [p for p in report['patches'] if p['status']=='measured']
    summary = {'planned':100, 'measured':len(measured), 'failed':100-len(measured)}
    summary['spectral_improved'] = sum(p['candidate']['spectral_magnitude_rmse_db'] < p['baseline']['spectral_magnitude_rmse_db'] for p in measured
                                       if p['candidate']['spectral_magnitude_rmse_db'] is not None and p['baseline']['spectral_magnitude_rmse_db'] is not None)
    for variant in ('baseline','candidate'):
        summary[variant] = {}
        for key in ('spectral_magnitude_rmse_db','envelope_rmse','level_delta_db'):
            values = [p[variant][key] for p in measured if p[variant][key] is not None]
            summary[variant][key] = statistics.median(values) if values else None
        summary[variant]['clipped_patches'] = sum(p[variant]['candidate']['clipped_samples']>0 for p in measured)
        summary[variant]['silent_patches'] = sum(p[variant]['candidate']['silent'] for p in measured)
    report['summary'] = summary
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--campaign', type=Path, required=True)
    parser.add_argument('--renderer', type=Path, required=True)
    parser.add_argument('--filter-library', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    report = evaluate(args.campaign,args.renderer,args.filter_library,args.output)
    args.report.write_text(json.dumps(report,indent=2,allow_nan=False)+'\n')
    print(json.dumps(report['summary'],indent=2))
    if report['summary']['failed']:parser.exit(1,'Some candidate probes failed to render.\n')


if __name__ == '__main__':
    main()
