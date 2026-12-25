#!/usr/bin/env python3
"""Apply Virion's predeclared note/buffer follow-up recipes, without retries.

The selection and VST arguments are instrument policy. DSP Lab supplies paired
order/statistics, provenance and disposable capture ownership. No audio is kept.
"""
import argparse
from fractions import Fraction
import itertools
import json
import math
import os
from pathlib import Path
import subprocess

from dsp_lab.benchmark import paired_order, summarize_pairs
from dsp_lab.provenance import bundle_hashes, sha256, write_json
from dsp_lab.workspace import audio_workspace


def selection(directories):
    rows = [json.loads(line) for directory in directories
            for line in (directory / 'rows.ndjson').read_text().splitlines()]
    keys = [(r['program'], r['requested_notes'], r['block']) for r in rows]
    expected = set(itertools.product(range(256), (1, 4, 8, 16), (32, 128)))
    if len(keys) != len(set(keys)) or set(keys) != expected:
        raise ValueError('Follow-up selection requires the complete unique PRIMARY screen')
    valid = [r for r in rows if not r['invalid']]

    def rank(row):
        clocks = [x['cpu_peak_percent_audio_budget']
                  for x in row['observer']['rows']
                  if x['role'] == 'audio_callback'
                  and x['cpu_peak_percent_audio_budget'] is not None]
        if not clocks or row['expected_frames'] <= 0:
            raise ValueError('Cannot rank a declared-valid row without clocks/delivery')
        return (-Fraction(row['missing_frames'], row['expected_frames']), -max(clocks),
                row['program'], row['requested_notes'], row['block'])

    chosen = []
    for row in sorted(valid, key=rank)[:6]:
        key = rank(row)
        chosen.append(dict(program=row['program'], requested_notes=row['requested_notes'],
                           block=row['block'], name=row['name'],
                           missing_fraction=str(-key[0]), callback_peak_budget_percent=-key[1]))
    # Frozen from the original investigator007 census, including stock ARP.
    ceiling = []
    for program in (86, 158):
        row = next(r for r in valid if r['program'] == program)
        if row['key_mode'] != 0 or row['unison_voices_per_note'] != 6:
            raise ValueError('Preselected high-Unison program did not read back')
        ceiling.append(dict(program=program, requested_notes=16, block=32, name=row['name']))
    return dict(worst_primary=chosen, high_unison=ceiling,
                invalid_primary=[dict(zip(('program', 'requested_notes', 'block'), key))
                    for key, row in zip(keys, rows) if row['invalid']])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--primary', type=Path, nargs='+', required=True)
    parser.add_argument('--screen-plan', type=Path, required=True)
    parser.add_argument('--screen-report', type=Path, required=True,
                        help='completed report from the current strict screen collector')
    parser.add_argument('--policy', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    plan = json.loads(args.screen_plan.read_text())
    policy = json.loads(args.policy.read_text())
    validated = json.loads(args.screen_report.read_text())
    evidence = {Path(p).resolve(): digest for p, digest in validated['evidence'].items()}
    if (validated['screen']['primary']['status'] != 'complete' or
        validated['screen']['primary']['cells'] != 2048 or
        validated['source_sha256'] != sha256(Path(__file__).with_name('mpc_polyphony_report.py')) or
        evidence.get(args.screen_plan.resolve()) != sha256(args.screen_plan)):
        raise ValueError('Follow-up selection requires the current strict PRIMARY validation')
    for directory in args.primary:
        for name in ('manifest.json', 'rows.ndjson', 'completion.json'):
            path = directory / name
            if evidence.get(path.resolve()) != sha256(path):
                raise ValueError('Screen input changed after strict validation: ' + str(path))
    # Do not silently reinterpret a later policy with this fixed recipe adapter.
    if (policy['worst_cells']['long_repeat']['seconds'] != 5 or
        policy['high_unison']['seconds'] != 10 or
        policy['clock_contrasts']['pairs'] != 3):
        raise ValueError('Unsupported change to the predeclared follow-up policy')
    selected = selection(args.primary)
    binary = Path(plan['variants']['candidate']['sdk']['binary'])
    expected_sha = plan['variants']['candidate']['sdk']['build']['binary_sha256']
    if sha256(binary) != expected_sha:
        raise ValueError('Changed screen binary')
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = dict(schema=1, source_sha256=sha256(Path(__file__)),
        policy_sha256=sha256(args.policy), plan_sha256=sha256(args.screen_plan),
        screen_report_sha256=sha256(args.screen_report),
        binary_sha256=expected_sha, selection=selected, long_repeats=[], clock_contrasts=[],
        primary_rows_sha256={str(p / 'rows.ndjson'): sha256(p / 'rows.ndjson')
                             for p in args.primary},
        retry_policy='none', device_claim=False,
        scope='Diagnostic-build process-interval CPU/wall and delivery; not shipping-build or worker-job CPU.')
    content = Path(plan['content'])
    report['content_sha256'] = bundle_hashes(content)
    write_json(output / 'results.json', report)
    with audio_workspace() as scratch:
        destination = scratch / 'Content'
        destination.mkdir()
        for resource in content.iterdir():
            if resource.suffix != '.profile':
                (destination / resource.name).symlink_to(resource, target_is_directory=resource.is_dir())
        environment = dict(os.environ, MPC_PLUGIN_FOLDER=str(scratch))
        environment.pop('VIRION_SYNC_HOST_TEST', None)

        def capture(case, frames, adaptive, instrumented):
            command = [str(binary), str(case['program']), str(case['requested_notes']),
                       str(case['block']), str(frames), '1', str(adaptive), '1', str(instrumented)]
            result = subprocess.run(command, env=environment, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
            observation = dict(command=command, exit=result.returncode, stderr=result.stderr)
            if result.returncode:
                return dict(observation, invalid=True, stdout=result.stdout)
            raw = json.loads(result.stdout)
            expected = (case['program'], case['requested_notes'], case['block'], frames,
                        44100, 1, adaptive, 1, instrumented)
            actual = tuple(raw[k] for k in ('readback_program', 'requested_notes', 'block',
                'frames', 'rate', 'worker', 'adaptive', 'paced', 'instrumented'))
            invalid = (actual != expected or raw['submitted'] != raw['completed'] or
                       raw['expected_frames'] != raw['delivered_frames'] + raw['missing_frames'])
            return dict(observation, invalid=invalid, raw=raw)

        for group, seconds, adaptive in (('worst_primary', 5, 1), ('high_unison', 10, 0)):
            for case in selected[group]:
                report['long_repeats'].append(dict(group=group, recipe=case,
                    observation=capture(case, 44100 * seconds, adaptive, 0)))
                write_json(output / 'results.json', report)
                print(f"long {group} {case['program']}", flush=True)
        for case in selected['worst_primary']:
            pairs, valid_pairs, mismatches = [], [], []
            entry = dict(recipe=case, pairs=pairs, mismatches=mismatches,
                         matched_work_claim=False, summary=None, status='in progress')
            report['clock_contrasts'].append(entry)
            for order in paired_order(3):
                pair = dict(order=order)
                pairs.append(pair)
                for label in order:
                    observation = capture(case, 22050, 1, int(label == 'reference'))
                    pair[label] = observation
                    write_json(output / 'results.json', report)
                if any(pair[label]['invalid'] for label in ('reference', 'candidate')):
                    mismatches.append(dict(pair=len(pairs) - 1, reason='invalid capture'))
                    continue
                a, b = (pair[label]['raw'] for label in ('reference', 'candidate'))
                gate_fields = ('latency', 'key_mode', 'arp_mode', 'unison_voices_per_note',
                    'sampled_peak_notes', 'sampled_final_notes', 'sampled_peak_synthesis_voices',
                    'sampled_final_synthesis_voices', 'submitted', 'completed', 'expected_frames',
                    'delivered_frames', 'missing_frames', 'missing_callbacks')
                changed = [key for key in gate_fields if a[key] != b[key]]
                if changed:
                    mismatches.append(dict(pair=len(pairs) - 1, fields=changed))
                if any(isinstance(raw.get(key), bool) or
                       not isinstance(raw.get(key), (int, float)) or
                       not math.isfinite(raw[key]) or raw[key] <= 0
                       for raw in (a, b) for key in
                       ('interval_process_wall_ns', 'interval_process_cpu_ns', 'total_host_frames')):
                    mismatches.append(dict(pair=len(pairs) - 1, reason='invalid process clocks/frame count'))
                    continue
                if any(type(raw['total_host_frames']) is not int for raw in (a, b)):
                    mismatches.append(dict(pair=len(pairs) - 1, reason='noninteger frame normalization'))
                    continue
                if a['total_host_frames'] != b['total_host_frames']:
                    mismatches.append(dict(pair=len(pairs) - 1, reason='unequal frame normalization'))
                    continue
                converted = dict(order=order)
                for label, raw in (('reference', a), ('candidate', b)):
                    converted[label] = dict(wall_seconds=raw['interval_process_wall_ns'] / 1e9,
                        cpu_seconds=raw['interval_process_cpu_ns'] / 1e9,
                        iterations=raw['total_host_frames'], warmup_iterations=0)
                valid_pairs.append(converted)
            entry.update(matched_work_claim=not mismatches, status='complete',
                         summary=summarize_pairs(valid_pairs) if len(valid_pairs) == len(pairs) else None,
                         summary_unavailable_reason=(None if len(valid_pairs) == len(pairs) else
                             'At least one invalid capture, clock or normalization; all raw pairs retained.'))
            write_json(output / 'results.json', report)
            print(f"clock {case['program']}", flush=True)
    return int(any(x['observation']['invalid'] for x in report['long_repeats']) or
               any(c['summary'] is None for c in report['clock_contrasts']) or
               any(any(p[label]['invalid'] for label in ('reference', 'candidate'))
                   for c in report['clock_contrasts'] for p in c['pairs']))


if __name__ == '__main__':
    raise SystemExit(main())
