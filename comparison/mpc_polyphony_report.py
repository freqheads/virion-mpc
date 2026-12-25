#!/usr/bin/env python3
"""Report Virion's declared CPU pairs and complete 256-program buffer screen.

DSP Lab already calculated the paired statistics. This adapter binds those
statistics and raw delivery observations to Virion's requested-note recipes.
"""
import argparse
import csv
import itertools
import json
import statistics
from pathlib import Path

from dsp_lab.provenance import sha256, write_json


def table(path, rows):
    with path.open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--native', type=Path, required=True)
    parser.add_argument('--primary', type=Path, nargs='*', default=[])
    parser.add_argument('--uncapped', type=Path, nargs='*', default=[])
    parser.add_argument('--screen-plan', type=Path,
                        help='frozen plan binding screen binary, source and recipe; required with screen directories')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = dict(schema=1, source_sha256=sha256(Path(__file__)),
                  device_claim=False, pairs={}, screen={}, evidence={})
    if (args.primary or args.uncapped) and not args.screen_plan:
        raise ValueError('Screen reporting requires its frozen --screen-plan')
    screen_plan = json.loads(args.screen_plan.read_text()) if args.screen_plan else None
    expected_content = None
    if screen_plan:
        report['evidence'][str(args.screen_plan)] = sha256(args.screen_plan)
        expected_build = screen_plan['variants']['candidate']['sdk']['build']
        sdk_pairs = json.loads((args.sdk / 'pairs.json').read_text())
        expected_content = {name: digest for name, digest in sdk_pairs['content_sha256'].items()
                            if not name.endswith('.profile')}
    for kind in ('sdk', 'native'):
        source = getattr(args, kind) / 'pairs.json'
        data = json.loads(source.read_text())
        key = lambda value: json.dumps(value, sort_keys=True, separators=(',', ':'))
        expected_recipes = {key(value) for value in data['prospective_cases']}
        actual_recipes = [key(value['recipe']) for value in data['cases'].values()]
        if (len(expected_recipes) != len(data['prospective_cases']) or
            len(set(actual_recipes)) != len(actual_recipes) or
            set(actual_recipes) != expected_recipes):
            raise ValueError('Missing, duplicate or unexpected paired recipe: ' + kind)
        rows = []
        for case in data['cases'].values():
            expected_pairs = 3 if kind == 'sdk' else 5
            if (case['summary']['pair_count'] != expected_pairs or
                len(case['summary']['pairs']) != expected_pairs):
                raise ValueError('Incomplete paired repetitions: ' + kind)
            stats = case['summary']['statistics']['cpu']
            rows.append(dict(recipe=json.dumps(case['recipe'], sort_keys=True),
                pairs=case['summary']['pair_count'],
                reference_cpu_seconds_per_frame=stats['reference_seconds_per_iteration']['median'],
                candidate_cpu_seconds_per_frame=stats['candidate_seconds_per_iteration']['median'],
                reduction_percent_min=stats['reduction_percent']['minimum'],
                reduction_percent_median=stats['reduction_percent']['median'],
                reduction_percent_max=stats['reduction_percent']['maximum']))
        if len(rows) != len(data['prospective_cases']):
            raise ValueError('Incomplete paired cohort: ' + kind)
        reductions = [row['reduction_percent_median'] for row in rows]
        report['pairs'][kind] = dict(cases=len(rows),
            median_of_case_median_reductions_percent=statistics.median(reductions),
            cases_positive=sum(value > 0 for value in reductions),
            cases_negative=sum(value < 0 for value in reductions),
            minimum_case_median=min(reductions), maximum_case_median=max(reductions),
            clock_scope=data['cpu_clock_scope'], aggregate_is_not_total_cpu_reduction=True)
        report['evidence'][str(source)] = sha256(source)
        table(output / (kind + '-pairs.csv'), rows)
        raw_pairs = []
        for case in data['cases'].values():
            for pair in case['summary']['pairs']:
                for variant in ('reference', 'candidate'):
                    sample = pair[variant]
                    raw_pairs.append(dict(recipe=json.dumps(case['recipe'], sort_keys=True),
                        pair=pair['pair_index'], order=json.dumps(pair['metadata']['order']),
                        variant=variant, cpu_seconds=sample['cpu_seconds'],
                        wall_seconds=sample['wall_seconds'], frames=sample['iterations'],
                        warmup_frames=sample['warmup_iterations']))
        table(output / (kind + '-raw-pairs.csv'), raw_pairs)
    for label, directories, note_counts in (
        ('primary', args.primary, (1, 4, 8, 16)),
        ('uncapped', args.uncapped, (16,)),
    ):
        if not directories:
            report['screen'][label] = dict(status='not supplied')
            continue
        expected = set(itertools.product(range(256), note_counts, (32, 128)))
        seen, cells = set(), []
        for directory in directories:
            manifest = json.loads((directory / 'manifest.json').read_text())
            declared = screen_plan['screen'][label]
            arguments = manifest['arguments']
            if (manifest['binary_sha256'] != expected_build['binary_sha256'] or
                manifest['build']['binary_sha256'] != expected_build['binary_sha256'] or
                manifest['build']['source_sha256'] != expected_build['source_sha256'] or
                manifest['build']['sources_sha256'] != expected_build['sources_sha256'] or
                manifest['content_sha256'] != expected_content or
                manifest['scope']['rate'] != declared['rate'] or
                any(arguments[name] != declared[name] for name in (
                    'worker', 'adaptive', 'instrumented', 'frames')) or
                arguments['paced'] != 1):
                raise ValueError('Changed screen binary/resources/source/recipe: ' + str(directory))
            for name in expected_build['sources_sha256']:
                if manifest['source_sha256'].get(name) != expected_build['sources_sha256'][name]:
                    raise ValueError('Changed production source during screen: ' + name)
            for name in ('manifest.json', 'rows.ndjson', 'completion.json'):
                source = directory / name
                report['evidence'][str(source)] = sha256(source)
            local_rows = [json.loads(line) for line in
                          (directory / 'rows.ndjson').read_text().splitlines()]
            local_keys = [(r['program'], r['requested_notes'], r['block']) for r in local_rows]
            manifest_keys = [(r['program'], r['requested_notes'], r['block'])
                             for r in manifest['cells']]
            if (len(local_keys) != len(set(local_keys)) or
                len(manifest_keys) != len(set(manifest_keys)) or
                set(local_keys) != set(manifest_keys)):
                raise ValueError('Screen rows disagree with declared manifest cells: ' + str(directory))
            completed = [r for r in local_rows if not r['invalid']]
            expected_completion = dict(cells=len(local_rows), completed=len(completed),
                invalid=len(local_rows) - len(completed),
                missing_worker_output=sum(bool(r['missing_frames']) for r in completed),
                scheduled_deadline_overrun=sum(bool(r['scheduled_exits_after_deadline'])
                                              for r in completed))
            for output_key, observer_key in (('callback_wall_overrun', 'wall_deadline_overruns'),
                                              ('callback_cpu_overrun', 'cpu_budget_overruns')):
                expected_completion[output_key] = sum(any(x[observer_key] for x in
                    r['observer']['rows'] if x['role'] == 'audio_callback') for r in completed)
            if json.loads((directory / 'completion.json').read_text()) != expected_completion:
                raise ValueError('Screen completion receipt disagrees with rows: ' + str(directory))
            for raw in local_rows:
                key = (raw['program'], raw['requested_notes'], raw['block'])
                if key in seen or key not in expected:
                    raise ValueError('Duplicate/unexpected screen cell: ' + str(key))
                seen.add(key)
                if not raw['invalid'] and (
                    (raw['rate'], raw['frames'], raw['worker'], raw['adaptive'],
                     raw['paced'], raw['instrumented']) !=
                    (declared['rate'], declared['frames'], declared['worker'],
                     declared['adaptive'], 1, declared['instrumented']) or
                    raw['readback_program'] != key[0] or
                    raw['submitted'] != raw['completed'] or
                    raw['expected_frames'] != raw['delivered_frames'] + raw['missing_frames']):
                    raise ValueError('Invalid declared-valid screen row: ' + str(key))
                callback = [row for row in raw.get('observer', {}).get('rows', [])
                            if row['role'] == 'audio_callback']
                if not raw['invalid'] and (raw['submitted'] <= 0 or not callback or
                    any(row['samples'] <= 0 or row['cpu_valid_samples'] != row['samples'] or
                        row['wall_valid_samples'] != row['samples'] for row in callback) or
                    any(raw['observer'][key] for key in
                        ('audio_records_dropped', 'invalid_context_records', 'report_errors'))):
                    raise ValueError('Missing worker or callback-clock coverage: ' + str(key))
                cells.append(dict(program=key[0], name=raw.get('name', ''),
                    requested_notes=key[1], block=key[2], invalid=raw['invalid'],
                    unison=raw.get('unison_voices_per_note'), key_mode=raw.get('key_mode'),
                    arp_mode=raw.get('arp_mode'), note_budget=raw.get('note_budget'),
                    peak_notes=raw.get('sampled_peak_notes'),
                    peak_synthesis_voices=raw.get('sampled_peak_synthesis_voices'),
                    expected_frames=raw.get('expected_frames'),
                    missing_frames=raw.get('missing_frames'),
                    missing_callbacks=raw.get('missing_callbacks'),
                    callback_wall_overruns=sum(row['wall_deadline_overruns'] for row in callback),
                    callback_cpu_overruns=sum(row['cpu_budget_overruns'] for row in callback),
                    max_callback_cpu_budget_percent=max(
                        (row['cpu_peak_percent_audio_budget'] for row in callback
                         if row['cpu_peak_percent_audio_budget'] is not None), default=None),
                    max_callback_wall_budget_percent=max(
                        (row['wall_peak_percent_audio_budget'] for row in callback
                         if row['wall_peak_percent_audio_budget'] is not None), default=None),
                    scheduled_exits_after_deadline=raw.get('scheduled_exits_after_deadline'),
                    process_cpu_ns=raw.get('interval_process_cpu_ns'),
                    process_wall_ns=raw.get('interval_process_wall_ns'),
                    process_one_core_percent=(100 * raw['interval_process_cpu_ns'] /
                        raw['interval_process_wall_ns'] if raw.get('interval_process_cpu_ns') is not None
                        and raw.get('interval_process_wall_ns') else None),
                    zero_blocks=raw.get('zero_blocks')))
        if seen != expected:
            raise ValueError('Incomplete ' + label + ' screen; missing ' + str(len(expected - seen)))
        cells.sort(key=lambda row: (row['program'], row['requested_notes'], row['block']))
        valid = [row for row in cells if not row['invalid']]
        report['screen'][label] = dict(status='complete', cells=len(cells),
            invalid=len(cells) - len(valid),
            cells_with_missing_output=sum(bool(row['missing_frames']) for row in valid),
            programs_with_missing_output=sorted({row['program'] for row in valid if row['missing_frames']}),
            cells_with_callback_wall_overrun=sum(bool(row['callback_wall_overruns']) for row in valid),
            cells_with_callback_cpu_overrun=sum(bool(row['callback_cpu_overruns']) for row in valid),
            cells_with_scheduled_late_exit=sum(bool(row['scheduled_exits_after_deadline']) for row in valid),
            missing_frames=sum(row['missing_frames'] for row in valid),
            expected_frames=sum(row['expected_frames'] for row in valid),
            interpretation='Late starts/exits and natural silence alone do not establish missing audio; invalid cases remain invalid.')
        table(output / (label + '-cells.csv'), cells)
        programs = []
        for program in range(256):
            selected = [row for row in cells if row['program'] == program]
            usable = [row for row in selected if not row['invalid']]
            programs.append(dict(program=program, name=next(
                (row['name'] for row in selected if row['name']), ''),
                cells=len(selected), invalid=len(selected) - len(usable),
                cells_with_missing_output=sum(bool(row['missing_frames']) for row in usable),
                missing_frames=sum(row['missing_frames'] for row in usable),
                expected_frames=sum(row['expected_frames'] for row in usable),
                max_sampled_notes=max((row['peak_notes'] for row in usable), default=None),
                max_sampled_synthesis_voices=max(
                    (row['peak_synthesis_voices'] for row in usable), default=None),
                max_process_one_core_percent=max(
                    (row['process_one_core_percent'] for row in usable
                     if row['process_one_core_percent'] is not None), default=None),
                callback_cpu_overruns=sum(row['callback_cpu_overruns'] for row in usable),
                callback_wall_overruns=sum(row['callback_wall_overruns'] for row in usable)))
        table(output / (label + '-programs.csv'), programs)
    write_json(output / 'summary.json', report)
    print(json.dumps({'pairs': report['pairs'], 'screen': report['screen']}, indent=2))


if __name__ == '__main__':
    main()
