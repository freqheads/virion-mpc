#!/usr/bin/env python3
"""Audit the fresh main-based100-investigator,194-condition EDM source campaign."""
import argparse
import json
from collections import Counter
from pathlib import Path

from bank import decode_single
from report_edm_source_campaign import audit_cell, digest, load, metrics, workers


def pitch_profile_results(base):
    main = load(base / 'main-rebuild-confirmation' / 'comparison.json')['cases']
    off = load(base / 'highfine-bank-off' / 'comparison.json')['cases']
    on = load(base / 'highfine-bank-on' / 'comparison.json')['cases']
    if len(main) != 512 or set(main) != set(off) or set(main) != set(on):
        raise ValueError('Incomplete high-fine bank trial')
    for group, rows in [('highfine-bank-off',off), ('highfine-bank-on',on)]:
        for key, row in rows.items():
            if digest(base / group / (key + '.wav')) != row['wav_sha256']:
                raise ValueError('High-fine bank WAV changed')
    if not all(off[key]['wav_sha256'] == row['wav_sha256'] for key, row in main.items()):
        raise ValueError('Default-OFF bank compatibility regression')
    changed = [dict(id=key, before=main[key]['candidate']['spectral_magnitude_rmse_db'],
                    after=row['candidate']['spectral_magnitude_rmse_db'])
               for key, row in on.items() if row['wav_sha256'] != main[key]['wav_sha256']]
    result = dict(default_off_byte_identical=512, changed_source_cells=changed,
                  baseline=metrics([r['candidate'] for r in main.values()]),
                  enabled=metrics([r['candidate'] for r in on.values()]),
                  new_clipped_cells=[key for key,row in on.items()
                                     if row['candidate_full']['candidate']['clipped_samples'] and
                                     not main[key]['candidate_full']['candidate']['clipped_samples']],
                  prototype_freeze=load(base / 'highfine-freeze.json'),
                  final_public_controls=load(base / 'final-public-audio-proof.json'))
    trials = {}
    for group in ['highfine-campaign-on', 'prototype-campaign-on']:
        path = base / group / 'comparison.json'
        data = load(path)
        expected = {f'{n:03d}-{c}' for n in range(4,101) for c in ['base','alternate']}
        if set(data['cases']) != expected:
            raise ValueError('Incomplete194-condition candidate trial')
        rows = data['cases']
        changes = []
        new_clips = []
        for key,row in rows.items():
            number, condition = key.split('-')
            original = load(base / 'campaign' / ('worker'+number) / condition / 'result.json')
            if row['baseline'] != original['steady_metrics'] or row['source_sha256'] != original['matched_sha256']:
                raise ValueError('Candidate used different source/metrics')
            if digest(base / group / (key+'.wav')) != row['wav_sha256']:
                raise ValueError('Candidate counterfactual WAV changed')
            if row['candidate_full']['candidate']['clipped_samples'] and not original['full_metrics']['candidate']['clipped_samples']:
                new_clips.append(key)
            if not row['baseline_unchanged']:
                changes.append(dict(id=key,before=row['baseline']['spectral_magnitude_rmse_db'],after=row['candidate']['spectral_magnitude_rmse_db']))
        restored = []
        for n in range(4,101):
            response = load(base / 'campaign' / f'worker{n:03d}' / 'measurement.json')['interventions']
            if response['original']['changed_samples'] and not response['native']['changed_samples']:
                if rows[f'{n:03d}-base']['wav_sha256'] != rows[f'{n:03d}-alternate']['wav_sha256']:
                    restored.append(n)
        trials[group] = dict(conditions=194, aggregate_sha256=digest(path),
                             baseline=metrics([r['baseline'] for r in rows.values()]),
                             enabled=metrics([r['candidate'] for r in rows.values()]),
                             changed_conditions=changes,new_clipped_cells=new_clips,
                             restored_native_responses=restored)
    result['paired_trials'] = trials
    return result


def report(base, complete=True):
    freeze = load(base / 'freeze.json')
    for name, field in [('reference','reference_sha256'), ('native-baseline','native_sha256')]:
        if digest(base / name) != freeze[field]:
            raise ValueError('Frozen renderer changed')
    if digest(Path(freeze['firmware'])) != freeze['firmware_sha256']:
        raise ValueError('Frozen firmware changed')
    resources = load(base / 'resources.json')
    for value in resources.values():
        if digest(Path(value['path'])) != value['sha256']:
            raise ValueError('Frozen resource changed')
    ledger = workers(base, complete)
    rows = []
    nulls = Counter()
    for number in range(4, 101):
        folder = base / 'campaign' / f'worker{number:03d}'
        if not (folder / 'report.json').exists():
            continue
        task = load(folder / 'task.json')
        measured = load(folder / 'measurement.json')
        conditions = {}
        payloads = {}
        schedules = []
        for condition, edits_key in [('base','base_edits'), ('alternate','alternate_edits')]:
            receipt, _ = audit_cell(folder / condition)
            _, payloads[condition] = decode_single((folder / condition / 'matched.syx').read_bytes())
            # Same event timing/address schedule; only declared values differ.
            schedules.append([line.split()[:3] for line in (folder / condition / 'reference.tsv').read_text().splitlines()
                              if ' parameter ' in line])
            if receipt['edits'] != task[edits_key]:
                raise ValueError('Unplanned intervention')
            conditions[condition] = dict(note=receipt['note'], edits=receipt['edits'],
                                         steady_metrics=receipt['steady_metrics'], full_metrics=receipt['full_metrics'],
                                         reference_audio_sha256=receipt['reference_audio_sha256'],
                                         native_audio_sha256=receipt['native_audio_sha256'])
        if schedules[0] != schedules[1]:
            raise ValueError('Setter timing/address confound')
        allowed = {int(k) for k in task['alternate_edits']} | {int(k) for k in task['base_edits']}
        undeclared = [i for i, (a,b) in enumerate(zip(payloads['base'], payloads['alternate'])) if a != b and i not in allowed]
        if undeclared:
            raise ValueError(f'Undeclared current-program differences for{number}: {undeclared}')
        for payload in payloads.values():
            if any(payload[k] for k in (504,505,506,507)):
                raise ValueError('Not a singleton source test')
        original = bool(measured['interventions']['original']['changed_samples'])
        native = bool(measured['interventions']['native']['changed_samples'])
        label = ('both_respond' if native else 'original_only') if original else ('native_only' if native else 'both_null')
        nulls[label] += 1
        rows.append(dict(id=number, preset=task['preset_id'], source=task['source'], mode=task['mode'],
                         question=task['question'], response=label, conditions=conditions))
    result = dict(scope='Fresh source-preserving EDM counterfactuals from main; LPF1max/res0, serialbalance0, singleton;111Off+54readbacks; keytrackingON; no normalization/fits/physical-bypass claim',
                baseline=freeze, resource_hashes={k:v['sha256'] for k,v in resources.items()},
                selection=load(base / 'campaign' / 'plan.json')['selection'],
                plan_sha256=digest(base / 'campaign' / 'plan.json'),
                investigator_ledger=ledger, paired_conditions=2*len(rows),
                mode_counts=dict(Counter(r['mode'] for r in rows)), response_counts=dict(nulls),
                steady_metrics=metrics([c['steady_metrics'] for r in rows for c in r['conditions'].values()]),
                full_metrics=metrics([c['full_metrics'] for r in rows for c in r['conditions'].values()]),
                cases=rows)
    if complete:
        result['high_fine_profile'] = pitch_profile_results(base)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--allow-incomplete', action='store_true')
    args = parser.parse_args()
    result = report(args.base.resolve(), not args.allow_incomplete)
    args.output.write_text(json.dumps(result, indent=2, allow_nan=False) + '\n')
    print(json.dumps(dict(actual=result['investigator_ledger']['actual_unique_completed'],
                          conditions=result['paired_conditions'], responses=result['response_counts'])))


if __name__ == '__main__':
    main()
