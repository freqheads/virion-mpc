"""Virion recipes and acceptance around DSP Lab's maintained paired/workspace APIs.

Default mode is untimed lockstep sound qualification. A caller may explicitly
select paced only after externally coordinating a fresh quiet window.
"""
import argparse
import csv
import gzip
import itertools
import json
import os
from pathlib import Path
import subprocess

from dsp_lab.benchmark import paired_order, summarize_pairs
from dsp_lab.provenance import bundle_hashes, sha256, toolchain, write_json
from dsp_lab.workspace import audio_workspace, run_case


def cases_for(plan):
    if 'cases' in plan:
        return plan['cases']
    screen = plan['first_screen']
    return [dict(scenario=scenario, unison=unison, notes=screen['notes_requested'],
                 rate=screen['sample_rate'], delivered=screen['delivered_block'],
                 configured=screen['configured_block'], callbacks=screen['main_callbacks'],
                 warmup=screen['warmup_callbacks'], adaptive=screen['adaptive_polyphony'],
                 workers=screen['engine_workers'], pattern=screen['pattern'])
            for scenario, unison in itertools.product(screen['scenarios'], screen['unison'])]


def record_case(binary, case, mode, output, stem, environment):
    with audio_workspace() as scratch:
        rows_path, pcm_path = scratch / 'rows.csv', scratch / 'audio.f32'
        command = [str(binary), case['scenario'], *[str(case[key]) for key in
                   ('rate', 'delivered', 'configured', 'unison', 'notes', 'callbacks',
                    'warmup', 'adaptive', 'workers')], mode, case['pattern'],
                   str(rows_path), str(pcm_path)]
        completed = run_case(command, env=environment, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True, timeout=120, check=False)
        result = dict(command=command, exit_code=completed.returncode,
                      stdout=completed.stdout, stderr=completed.stderr)
        # Save failure evidence before interpreting any output; no retry.
        write_json(output / (stem + '.json'), result)
        if completed.returncode:
            raise RuntimeError('Probe failed: ' + stem)
        raw = json.loads(completed.stdout)
        rows = list(csv.DictReader(rows_path.open()))
        result.update(raw=raw, pcm_sha256=sha256(pcm_path),
                      pcm_bytes=pcm_path.stat().st_size, csv_sha256=sha256(rows_path))
        with gzip.open(output / (stem + '.csv.gz'), 'wt') as retained:
            retained.write(rows_path.read_text())
        write_json(output / (stem + '.json'), result)
        assert len(rows) == case['callbacks'] + case['warmup']
        assert raw['native_resources_loaded'] and raw['peak'] > 1e-8
        assert raw['audible_unison_final'] == case['unison']
        assert raw['adaptive'] == case['adaptive'] and raw['workers'] == case['workers']
        assert raw['delivered_block'] == case['delivered'] and raw['configured_block'] == case['configured']
        assert raw['worker_final']['submitted'] == raw['worker_final']['completed']
        assert raw['worker_final']['expected_frames'] == (
            raw['worker_final']['delivered_frames'] + raw['worker_final']['missing_frames'])
        assert result['pcm_bytes'] == len(rows) * case['delivered'] * 2 * 4
        return result, rows


def equality_fields(result):
    raw = result['raw']
    return ({key: raw[key] for key in ('audible_unison_final', 'latency_reported',
             'canonical_parameters', 'advertised_parameters', 'note_limit_per_bank', 'active_banks',
             'shared_unison_filter_policy', 'native_neon_policy')}
            | {key: raw['worker_final'][key] for key in ('peak_active_notes', 'final_active_notes',
                'peak_synthesis_voices', 'final_synthesis_voices', 'requests_with_voice_steals')})


def callback_sample(case, result, rows):
    main = [row for row in rows if int(row['main'])]
    assert len(main) == case['callbacks']
    assert all(int(row['wall_valid']) and int(row['cpu_valid']) for row in main)
    # Main includes first note and all edit/retrigger callbacks. No sample or
    # outlier is removed. The three phases are separate descriptions only.
    phases = {}
    for name, group in (
        ('silent_warmup', [row for row in rows if not int(row['main'])]),
        ('first16_main_callbacks', main[:16]), ('remaining_main_callbacks', main[16:])):
        if not group:
            continue
        phases[name] = dict(callbacks=len(group),
            execution_overruns=sum(int(row['wall_ns']) * case['rate'] > case['delivered'] * 1000000000 for row in group),
            finish_deadline_misses=sum(int(row['finish_ns']) > int(row['deadline_ns']) for row in group),
            releases_after_deadline=sum(int(row['wake_ns']) > int(row['deadline_ns']) for row in group),
            max_wake_lateness_ns=max(int(row['wake_ns']) - int(row['scheduled_ns']) for row in group),
            max_callback_wall_ns=max(int(row['wall_ns']) for row in group),
            max_callback_cpu_ns=max(int(row['cpu_ns']) for row in group),
            missing_frames=sum(int(row['missing']) for row in group),
            missing_callbacks=sum(int(row['missing_callbacks']) for row in group),
            callback_rescued_blocks=sum(int(row['rescued_blocks']) for row in group))
    return dict(wall_seconds=sum(int(row['wall_ns']) for row in main) / 1e9,
                cpu_seconds=sum(int(row['cpu_ns']) for row in main) / 1e9,
                iterations=len(main) * case['delivered'],
                warmup_iterations=case['warmup'] * case['delivered'],
                phases=phases, whole_process_stream=dict(
                    wall_ns=result['raw']['process_wall_ns'], cpu_ns=result['raw']['process_cpu_ns'],
                    cpu_valid=result['raw']['process_cpu_valid']),
                raw=result['raw'], pcm_sha256=result['pcm_sha256'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plan', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--mode', choices=('qualify', 'paced'), default='qualify')
    parser.add_argument('--oracle', type=Path)
    parser.add_argument('--case-start', type=int, default=0,
                        help='first frozen case ordinal for a paced batch')
    parser.add_argument('--case-stop', type=int,
                        help='exclusive final frozen ordinal; sound qualification always covers all cases')
    args = parser.parse_args()
    plan = json.loads(args.plan.read_text())
    cases = cases_for(plan)
    stop = len(cases) if args.case_stop is None else args.case_stop
    if not 0 <= args.case_start < stop <= len(cases):
        parser.error('case range must be nonempty and inside the frozen cohort')
    if args.mode == 'qualify' and (args.case_start != 0 or stop != len(cases)):
        parser.error('sound qualification must cover the entire frozen cohort')
    variants = {}
    for label in ('reference', 'candidate'):
        entry = plan['variants'][label]
        binary = Path(entry['binary']).resolve(strict=True)
        build_path = Path(entry['build']).resolve(strict=True)
        build = json.loads(build_path.read_text())
        assert build['build_exit_code'] == 0 and build['source_quiescent_at_boundaries']
        assert sha256(binary) == build['binary_sha256']
        variants[label] = dict(binary=str(binary), binary_sha256=sha256(binary),
                               build=str(build_path), build_sha256=sha256(build_path))
    if args.mode == 'paced':
        if not args.oracle:
            parser.error('paced mode requires the completed exact same-plan qualification --oracle')
        oracle = json.loads(args.oracle.read_text())
        assert oracle['mode'] == 'qualify' and oracle['passed']
        assert oracle['plan_sha256'] == sha256(args.plan) and oracle['variants'] == variants
        assert [item['recipe'] for item in oracle['cases']] == cases
    plugin = Path(plan['content_plugin_folder']).resolve(strict=True)
    resources = bundle_hashes(plugin / 'Content')
    manifest = json.loads(Path(plan['resource_manifest']).read_text())
    assert resources == {key: value['sha256'] for key, value in manifest['files'].items()}
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    environment = dict(os.environ, MPC_PLUGIN_FOLDER=str(plugin))
    environment.pop('VIRION_SYNC_HOST_TEST', None)
    report = dict(schema=1, mode=args.mode, plan_sha256=sha256(args.plan),
                  source_sha256=sha256(Path(__file__)), tools=toolchain(), variants=variants,
                  resources=resources, cases=[], passed=False,
                  filtering='no callback/outcome filtering; explicit consecutive batch ordinals', retry_policy='none',
                  frozen_cohort_cases=len(cases),
                  batch_case_ordinals=list(range(args.case_start, stop)),
                  note='Instrumented real SDK wrapper on Mac; no hardware qualification. '
                       'No constant-time or queue-latency claim; retain all callback rows.')
    write_json(output / 'run.json', report)
    for ordinal, case in enumerate(cases):
        if not args.case_start <= ordinal < stop:
            continue
        record = dict(ordinal=ordinal, recipe=case, pairs=[])
        report['cases'].append(record)
        for pair_index, order in enumerate(paired_order(
                plan['first_screen']['paired_repeats'] if args.mode == 'paced' else 1)):
            pair = dict(order=list(order))
            for label in order:
                stem = f'case{ordinal:03d}-pair{pair_index:02d}-{label}'
                result, rows = record_case(Path(variants[label]['binary']), case,
                                           args.mode, output, stem, environment)
                if args.mode == 'qualify':
                    assert result['raw']['worker_final']['missing_frames'] == 0
                    pair[label] = dict(pcm_sha256=result['pcm_sha256'],
                                       equality_fields=equality_fields(result), raw=result['raw'])
                else:
                    pair[label] = callback_sample(case, result, rows)
            if args.mode == 'qualify':
                record['equal'] = (pair['reference']['pcm_sha256'] == pair['candidate']['pcm_sha256']
                    and pair['reference']['equality_fields'] == pair['candidate']['equality_fields'])
                record['pairs'].append(pair)
                write_json(output / 'run.json', report)
                assert record['equal'], 'Sound, latency or occupancy changed: investigate before timing'
            else:
                # Missing audio/delay are outcomes. Initial admission, counts,
                # steals and policies may not change to create a CPU win.
                equal = equality_fields({'raw': pair['reference']['raw']}) == equality_fields({'raw': pair['candidate']['raw']})
                pair['equal_admission'] = equal
                record['pairs'].append(pair)
                write_json(output / 'run.json', report)
                assert equal, 'Admitted workload changed; retain evidence and investigate'
        if args.mode == 'paced':
            record['callback_timing'] = summarize_pairs(record['pairs'])
        write_json(output / 'run.json', report)
        print(f'{args.mode} {ordinal + 1}/{len(cases)}', flush=True)
    assert bundle_hashes(plugin / 'Content') == resources
    assert all(sha256(entry['binary']) == entry['binary_sha256'] for entry in variants.values())
    report.update(passed=True, generated_audio_cleaned=True)
    write_json(output / 'run.json', report)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
