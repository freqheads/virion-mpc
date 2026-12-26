"""Summarize Virion's declared callback outcomes after a paced window ends.

No host or timer is started. DSP Lab preserves paired callback timings;
standard-library quantiles describe every retained callback in each phase.
"""
import argparse
import csv
import gzip
import json
from pathlib import Path
import statistics

from dsp_lab.benchmark import summarize_pairs
from dsp_lab.provenance import sha256, toolchain, write_json


def callback_distribution(rows, field, valid):
    invalid = sum(not int(row[valid]) for row in rows)
    result = dict(samples=len(rows), invalid=invalid, units='nanoseconds',
                  quantile_policy='Python statistics.quantiles inclusive; no filtering')
    if not rows or invalid:
        result.update(mean=None, minimum=None, maximum=None, p50=None, p95=None, p99=None, p999=None)
        return result
    values = [int(row[field]) for row in rows]
    cut = statistics.quantiles(values, n=1000, method='inclusive') if len(values) > 1 else [values[0]] * 999
    result.update(mean=statistics.fmean(values), minimum=min(values), maximum=max(values),
                  p50=statistics.median(values), p95=cut[949], p99=cut[989], p999=cut[998])
    return result


def phase_outcomes(rows, recipe):
    if not rows:
        return dict(callbacks=0)
    return dict(callbacks=len(rows),
        callback_wall=callback_distribution(rows, 'wall_ns', 'wall_valid'),
        callback_thread_cpu=callback_distribution(rows, 'cpu_ns', 'cpu_valid'),
        execution_overruns=sum(int(row['wall_ns']) * recipe['rate'] > recipe['delivered'] * 1000000000 for row in rows),
        finish_deadline_misses=sum(int(row['finish_ns']) > int(row['deadline_ns']) for row in rows),
        releases_after_deadline=sum(int(row['wake_ns']) > int(row['deadline_ns']) for row in rows),
        max_wake_lateness_ns=max(int(row['wake_ns']) - int(row['scheduled_ns']) for row in rows),
        missing_callbacks=sum(int(row['missing_callbacks']) for row in rows),
        missing_frames=sum(int(row['missing']) for row in rows),
        expected_frames=sum(int(row['expected']) for row in rows),
        delivered_frames=sum(int(row['delivered']) for row in rows),
        callback_rescued_blocks=sum(int(row['rescued_blocks']) for row in rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--results', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('output already exists; preserve the prior result')
    directory = args.results.resolve(strict=True)
    run_path = directory / 'run.json'
    run = json.loads(run_path.read_text())
    if run['mode'] != 'paced':
        parser.error('only paced outcomes have deadline meaning')
    report = dict(schema=1, tools=toolchain(), source_sha256=sha256(Path(__file__)),
                  run_sha256=sha256(run_path), run_complete=run['passed'],
                  completion_scope='selected declared batch; audit full cohort separately',
                  frozen_cohort_cases=run.get('frozen_cohort_cases', len(run['cases'])),
                  batch_case_ordinals=run.get('batch_case_ordinals', [c['ordinal'] for c in run['cases']]),
                  plan_sha256=run['plan_sha256'], variants=run['variants'],
                  cases=[], traces={}, filtering='none', retry_policy='none',
                  limits=('Host-only instrumented SDK observations. Missing frames and worker render '
                          'nanoseconds are separate from callback-thread time. Wake lateness includes '
                          'host scheduling. No hardware guarantee or exact queue-wait measurement.'))
    for case in run['cases']:
        recipe = case['recipe']
        record = dict(ordinal=case['ordinal'], recipe=recipe, pairs=[])
        for index, pair in enumerate(case['pairs']):
            observation = dict(index=index, order=pair['order'])
            for label in ('reference', 'candidate'):
                trace = directory / f'case{case["ordinal"]:03d}-pair{index:02d}-{label}.csv.gz'
                report['traces'][trace.name] = sha256(trace)
                with gzip.open(trace, 'rt') as stream:
                    rows = list(csv.DictReader(stream))
                assert len(rows) == recipe['callbacks'] + recipe['warmup']
                main_rows = [row for row in rows if int(row['main'])]
                raw = pair[label]['raw']
                worker = raw['worker_final']
                observation[label] = dict(
                    all_callbacks=phase_outcomes(rows, recipe),
                    main=phase_outcomes(main_rows, recipe),
                    silent_warmup=phase_outcomes([row for row in rows if not int(row['main'])], recipe),
                    first16_main=phase_outcomes(main_rows[:16], recipe),
                    remaining_main=phase_outcomes(main_rows[16:], recipe),
                    worker_final=worker, worker_before_main_best_effort=raw['worker_before_main'],
                    worker_render_ns_per_submitted_request=(worker['worker_render_ns'] / worker['submitted'] if worker['submitted'] else None),
                    latency_reported=raw['latency_reported'],
                    actual_final_playback_delay=worker['playback_delay'],
                    policies={key: raw[key] for key in ('adaptive', 'workers', 'shared_unison_filter_policy', 'native_neon_policy')},
                    note_limit_per_bank=raw['note_limit_per_bank'], active_banks=raw['active_banks'],
                    audible_unison=raw['audible_unison_final'], peak=raw['peak'],
                    whole_process_stream=pair[label]['whole_process_stream'])
            a, b = observation['reference'], observation['candidate']
            reference_render = a['worker_final']['worker_render_ns']
            candidate_render = b['worker_final']['worker_render_ns']
            observation['candidate_minus_reference'] = dict(
                worker_render_ns=candidate_render-reference_render,
                worker_render_reduction_percent=(100 * (1-candidate_render/reference_render) if reference_render else None),
                main_missing_callbacks=b['main']['missing_callbacks']-a['main']['missing_callbacks'],
                main_missing_frames=b['main']['missing_frames']-a['main']['missing_frames'],
                main_execution_overruns=b['main']['execution_overruns']-a['main']['execution_overruns'],
                main_finish_deadline_misses=b['main']['finish_deadline_misses']-a['main']['finish_deadline_misses'],
                main_releases_after_deadline=b['main']['releases_after_deadline']-a['main']['releases_after_deadline'])
            record['pairs'].append(observation)
        if record['pairs']:
            # Recompute through the maintained API; retain every raw timing pair
            # and the integer worker/delivery outcomes above without fitting.
            record['callback_timing'] = summarize_pairs(case['pairs'])
        report['cases'].append(record)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    write_json(args.output, report)
    print(json.dumps(dict(cases=len(report['cases']), complete=report['run_complete'], output=str(args.output))))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
