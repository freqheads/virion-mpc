#!/usr/bin/env python3
"""Audit frozen EDM source receipts; report actual agents separately from plans."""
import argparse
import hashlib
import json
import statistics
from pathlib import Path

import edm_source_isolation as isolation
from reference_diagnostics import check_reference_log


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load(path):
    return json.loads(path.read_text())


def median(values):
    values = [v for v in values if v is not None]
    return statistics.median(values) if values else None


def metrics(rows):
    return {
        'cases': len(rows),
        'spectral_defined_cases': sum(r['spectral_magnitude_rmse_db'] is not None for r in rows),
        'spectral_rmse_median_db': median(r['spectral_magnitude_rmse_db'] for r in rows),
        'envelope_rmse_median': median(r['envelope_rmse'] for r in rows),
        'level_delta_median_db': median(r['level_delta_db'] for r in rows),
        'reference_silent_cases': sum(r['reference']['silent'] for r in rows),
        'native_silent_cases': sum(r['candidate']['silent'] for r in rows),
        'reference_clipped_cases': sum(r['reference']['clipped_samples'] > 0 for r in rows),
        'native_clipped_cases': sum(r['candidate']['clipped_samples'] > 0 for r in rows),
    }


def audit_cell(case):
    receipt = load(case / 'result.json')
    if not receipt['keytracking_enabled'] or receipt['native_command'][-2:] != ['--ti2-classic-keyfollow', '1']:
        raise ValueError(f'Keytracking OFF: {case}')
    if receipt['verified_isolation_controls'] != 111 or receipt['verified_source_controls'] != 54:
        raise ValueError(f'Incomplete readback: {case}')
    for name, key in [('matched.syx', 'matched_sha256'), ('original.wav', 'reference_audio_sha256'),
                      ('native.wav', 'native_audio_sha256'), ('reference.tsv', 'reference_events_sha256'),
                      ('native.tsv', 'native_events_sha256')]:
        if digest(case / name) != receipt[key]:
            raise ValueError(f'Frozen artifact changed: {case / name}')
    diagnostics = check_reference_log(case / 'reference.log')
    template = case.parents[1] / 'presets' / (receipt['id'] + '.syx')
    # Campaign cells have an extra worker directory.
    if not template.exists():
        template = case.parents[2] / 'presets' / (receipt['id'] + '.syx')
    isolation.validate((case / 'matched.syx').read_bytes(), template.read_bytes(),
                       receipt['source'], {int(k): v for k, v in receipt['edits'].items()})
    return receipt, diagnostics


def bank(base, group):
    path = base / group / 'comparison.json'
    rows = load(path)['cases']
    if len(rows) != 512 or len({(r['id'], r['source']) for r in rows}) != 512:
        raise ValueError(f'Incomplete or duplicate bank: {group}')
    for row in rows:
        case = base / group / f"{row['id']}-osc{row['source']}"
        receipt, _ = audit_cell(case)
        expected = {k: v for k, v in row.items() if k != 'status'}
        if group == 'neutral-monitor':
            if row['scope'] != load(base / group / 'policy.json')['scope']:
                raise ValueError('Unknown monitor scope')
            expected['scope'] = isolation.SCOPE
            if receipt['edits'] != {'10':64, '36':64, '91':64}:
                raise ValueError('Monitor controls differ')
        if receipt != expected:
            raise ValueError(f'Aggregate receipt mismatch: {case}')
    candidate_path = base / ('candidate-' + group) / 'comparison.json'
    candidate = load(candidate_path)
    if candidate['completed'] != 512 or not candidate['keytracking_enabled']:
        raise ValueError('Incomplete candidate')
    if candidate['renderer_sha256'] != load(base / 'candidate-freeze.json')['renderer_sha256']:
        raise ValueError('Candidate binary/profile differs')
    changes = []
    new_clips = []
    for key, row in candidate['cases'].items():
        original = load(base / group / key / 'result.json')
        if row['baseline'] != original['steady_metrics'] or row['source_sha256'] != original['matched_sha256']:
            raise ValueError('Candidate used different baseline')
        if digest(base / ('candidate-' + group) / (key + '.wav')) != row['wav_sha256']:
            raise ValueError('Candidate audio changed')
        if not row['baseline_unchanged']:
            changes.append(dict(id=key, before=row['baseline']['spectral_magnitude_rmse_db'],
                                after=row['candidate']['spectral_magnitude_rmse_db']))
        if row['candidate_full']['candidate']['clipped_samples'] and not original['full_metrics']['candidate']['clipped_samples']:
            new_clips.append(key)
    return dict(aggregate_sha256=digest(path), candidate_aggregate_sha256=digest(candidate_path),
                baseline=metrics([r['steady_metrics'] for r in rows]),
                candidate=metrics([r['candidate'] for r in candidate['cases'].values()]),
                full_baseline=metrics([r['full_metrics'] for r in rows]),
                full_candidate=metrics([r['candidate_full'] for r in candidate['cases'].values()]),
                candidate_changed_cells=changes, new_clipped_cells=new_clips,
                per_mode={str(mode):metrics([r['steady_metrics'] for r in rows if r['source_mode'] == mode])
                          for mode in sorted({r['source_mode'] for r in rows})})


def workers(base, require_complete):
    rows = []
    identities = set()
    for number in range(1, 101):
        folder = base / ('bootstrap' if number <= 3 else 'campaign') / f'worker{number:03d}'
        identity_path = folder / 'identity.json'
        report_path = folder / ('result.json' if number <= 3 else 'report.json')
        # Bootstrap002 records its actual identity in its completed result,
        # rather than a second identity-only file. Do not fabricate a receipt.
        if number <= 3 and not identity_path.exists():
            identity_path = report_path
        if not identity_path.exists() or not report_path.exists():
            if require_complete:
                raise ValueError(f'Missing actual agent/report {number}')
            continue
        identity_receipt = load(identity_path)
        identity = (identity_receipt.get('actual_identity') or
                    identity_receipt.get('canonical_identity') or identity_receipt.get('identity'))
        if not isinstance(identity, str) or not identity.startswith('/root/'):
            raise ValueError(f'Missing actual identity {number}')
        if identity in identities:
            raise ValueError('Repeated agent identity')
        identities.add(identity)
        item = dict(id=number, actual_identity=identity, report_sha256=digest(report_path),
                    identity_receipt=identity_path.name)
        if number > 3:
            measured = load(folder / 'measurement.json')
            if not measured['keytracking_enabled'] or not measured['readbacks_pass'] or measured['reference_faults']:
                raise ValueError(f'Failed worker {number}')
            if measured['task_sha256'] != digest(folder / 'task.json'):
                raise ValueError('Task changed')
            report = load(report_path)
            if report.get('actual_identity') != identity or report.get('id') != number or not report.get('completed'):
                raise ValueError('Worker completion/identity mismatch')
            if report.get('measurement_sha256') != digest(folder / 'measurement.json'):
                raise ValueError('Worker report measurement hash mismatch')
            for condition in ['base', 'alternate']:
                audit_cell(folder / condition)
            item.update(measurement_sha256=digest(folder / 'measurement.json'),
                        interventions=measured['interventions'], source=measured['source'], mode=measured['mode'])
        rows.append(item)
    return dict(requested=100, actual_unique_completed=len(rows),
                paired_conditions=2*sum(r['id'] > 3 for r in rows), workers=rows)


def candidate_interventions(base):
    path = base / 'candidate-campaign' / 'comparison.json'
    data = load(path)
    expected = {f'{number:03d}-{condition}' for number in range(4, 101)
                for condition in ['base', 'alternate']}
    if set(data['cases']) != expected or data['completed'] != 194:
        raise ValueError('Incomplete candidate intervention replay')
    if data['renderer_sha256'] != load(base / 'candidate-freeze.json')['renderer_sha256']:
        raise ValueError('Wrong candidate replay binary')
    changes = []
    improved = regressed = 0
    new_clips = []
    for key, row in data['cases'].items():
        number, condition = key.split('-')
        receipt = load(base / 'campaign' / ('worker' + number) / condition / 'result.json')
        if row['source_sha256'] != receipt['matched_sha256'] or row['baseline'] != receipt['steady_metrics']:
            raise ValueError('Counterfactual baseline differs')
        if not row['keytracking_enabled'] or row['command'][-2:] != ['--ti2-classic-keyfollow', '1']:
            raise ValueError('Counterfactual keytracking disabled')
        if digest(base / 'candidate-campaign' / (key + '.wav')) != row['wav_sha256']:
            raise ValueError('Candidate counterfactual changed')
        if row['candidate_full']['candidate']['clipped_samples'] and not receipt['full_metrics']['candidate']['clipped_samples']:
            new_clips.append(key)
        before, after = row['baseline']['spectral_magnitude_rmse_db'], row['candidate']['spectral_magnitude_rmse_db']
        if not row['baseline_unchanged']:
            changes.append(dict(id=key, before=before, after=after))
            if before is not None and after is not None:
                improved += after < before
                regressed += after > before
    restored = []
    for number in range(4, 101):
        measured = load(base / 'campaign' / f'worker{number:03d}' / 'measurement.json')
        if measured['interventions']['original']['changed_samples'] and not measured['interventions']['native']['changed_samples']:
            a, b = [data['cases'][f'{number:03d}-{condition}']['wav_sha256']
                    for condition in ['base', 'alternate']]
            if a != b:
                restored.append(number)
    return dict(aggregate_sha256=digest(path), conditions=194,
                baseline=metrics([r['baseline'] for r in data['cases'].values()]),
                candidate=metrics([r['candidate'] for r in data['cases'].values()]),
                changed_cells=changes, improved_cells=improved, regressed_cells=regressed,
                previously_missing_native_responses_restored=restored,
                new_clipped_cells=new_clips)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--allow-incomplete-workers', action='store_true')
    args = parser.parse_args()
    base = args.base.resolve()
    freeze = load(base / 'freeze.json')
    for path, expected in [(base / 'reference', freeze['reference_sha256']),
                           (base / 'native-baseline', freeze['native_sha256']),
                           (Path(freeze['firmware']), freeze['firmware_sha256']),
                           (base / 'native-candidate', load(base / 'candidate-freeze.json')['renderer_sha256'])]:
        if digest(path) != expected:
            raise ValueError(f'Frozen binary changed: {path.name}')
    resources = load(base / 'resources.json')
    for resource in resources.values():
        if digest(Path(resource['path'])) != resource['sha256']:
            raise ValueError('Frozen resource changed')
    result = dict(scope=isolation.SCOPE, freeze=freeze,
                  resource_hashes={k:v['sha256'] for k,v in resources.items()},
                  normalization='none', offset_frames=0,
                  primary=bank(base, 'baseline'), neutral_monitor=bank(base, 'neutral-monitor'),
                  campaign=workers(base, not args.allow_incomplete_workers))
    if not args.allow_incomplete_workers:
        result['candidate_interventions'] = candidate_interventions(base)
    args.output.write_text(json.dumps(result, indent=2, allow_nan=False) + '\n')
    print(json.dumps({k: v for k, v in result['campaign'].items() if k != 'workers'}))


if __name__ == '__main__':
    main()
