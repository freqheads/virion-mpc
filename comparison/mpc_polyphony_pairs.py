#!/usr/bin/env python3
"""Predeclared Virion stock-SDK and authored-Unison CPU comparisons.

DSP Lab supplies AB/BA order, raw-pair statistics, provenance and scratch
ownership. This file owns only Virion recipes, API mapping and acceptance.
"""
import argparse
import itertools
import json
import os
import subprocess
from pathlib import Path

from dsp_lab.benchmark import paired_order, summarize_pairs
from dsp_lab.provenance import bundle_hashes, sha256, toolchain, write_json
from dsp_lab.workspace import audio_workspace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plan', type=Path, required=True)
    parser.add_argument('--kind', choices=('sdk', 'native'), required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    plan = json.loads(args.plan.read_text())
    if not plan['oracle']['equal']:
        raise ValueError('The frozen audio gate must pass before CPU comparison')
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    kind = args.kind
    variants = plan['variants']
    for label, variant in variants.items():
        binary = Path(variant[kind]['binary'])
        if sha256(binary) != variant[kind]['build']['binary_sha256']:
            raise ValueError('Changed benchmark binary: ' + label)
    report = dict(schema=1, kind=kind, plan_sha256=sha256(args.plan), tools=toolchain(),
                  source_sha256=sha256(Path(__file__)), cases={},
                  content_sha256=bundle_hashes(Path(plan['content'])),
                  filtering='none', retry_policy='none', device_claim=False,
                  sound_gates=plan['oracle'],
                  cpu_clock_scope=('callback thread; warmup callbacks excluded by callback-start phase'
                                   if kind == 'sdk' else 'whole process std::clock; standalone Engine, 1s warmup excluded'))
    if kind == 'sdk':
        cases = [dict(program=program, requested_notes=notes)
                 for program, notes in itertools.product(plan['sdk_pair_programs'], (4, 16))]
    else:
        cases = [dict(preset=preset, unison=unison, requested_notes=notes)
                 for preset, unison, notes in itertools.product(('init', 'brass', 'motion'), (1, 8), (1, 16))]
    report['prospective_cases'] = cases
    write_json(output / 'pairs.json', report)
    with audio_workspace() as scratch:
        content = scratch / 'Content'
        content.mkdir()
        for resource in Path(plan['content']).iterdir():
            if resource.suffix != '.profile':
                (content / resource.name).symlink_to(resource, target_is_directory=resource.is_dir())
        environment = dict(os.environ, MPC_PLUGIN_FOLDER=str(scratch))
        environment.pop('VIRION_SYNC_HOST_TEST', None)
        for ordinal, case in enumerate(cases):
            pairs = []
            for order in paired_order(3 if kind == 'sdk' else 5):
                pair = {'order': order}
                for label in order:
                    binary = variants[label][kind]['binary']
                    if kind == 'sdk':
                        command = [binary, str(case['program']), str(case['requested_notes']),
                                   '128', '44100', '0', '0', '0', '1']
                    else:
                        command = [binary, case['preset'], '48000', '128', str(case['requested_notes']),
                                   '3', '1', '--shared-filter', '1', '--adaptive-polyphony', '0',
                                   '--unison', str(case['unison'])]
                    completed = subprocess.run(command, env=environment, text=True,
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
                    if completed.returncode:
                        write_json(output / 'failed-call.json', dict(case=case, label=label,
                            command=command, exit=completed.returncode, stdout=completed.stdout, stderr=completed.stderr))
                        raise RuntimeError('Benchmark call failed; retained failed-call.json')
                    raw = json.loads(completed.stdout)
                    if kind == 'sdk':
                        if raw['submitted'] or raw['worker'] or raw['adaptive'] or raw['readback_program'] != case['program']:
                            raise ValueError('SDK comparison admission/worker/readback changed')
                        clocks = [row for row in raw['observer']['rows']
                                  if row['role'] == 'audio_callback' and row['context'] != 'warmup']
                        if any(row['cpu_valid_samples'] != row['samples'] or row['wall_valid_samples'] != row['samples'] for row in clocks):
                            raise ValueError('Missing callback clock samples')
                        sample = dict(wall_seconds=sum(row['wall_mean_us'] * row['samples'] for row in clocks) / 1e6,
                            cpu_seconds=sum(row['cpu_mean_us'] * row['samples'] for row in clocks) / 1e6,
                            iterations=sum(row['frames'] for row in clocks),
                            warmup_iterations=raw['total_host_frames'] - sum(row['frames'] for row in clocks), raw=raw)
                    else:
                        if raw['unison_lanes_per_note'] != case['unison'] or raw['requested_notes'] != case['requested_notes']:
                            raise ValueError('Authored Unison/notes did not read back')
                        sample = {**raw['trials'][0], 'iterations': 48000 * 3, 'warmup_iterations': 48000, 'raw': raw}
                    pair[label] = sample
                a, b = pair['reference'], pair['candidate']
                if kind == 'sdk':
                    equal = all(a['raw'][key] == b['raw'][key] for key in (
                        'sampled_peak_notes', 'sampled_final_notes', 'sampled_peak_synthesis_voices',
                        'sampled_final_synthesis_voices', 'key_mode', 'arp_mode', 'unison_voices_per_note', 'latency'))
                else:
                    equal = all(a[key] == b[key] for key in ('active_notes', 'active_synthesis_voices', 'checksum'))
                if not equal:
                    write_json(output / 'failed-pair.json', dict(case=case, pair=pair))
                    raise ValueError('Audio checksum or occupancy changed; investigate before claiming speedup')
                pairs.append(pair)
            report['cases'][str(ordinal)] = dict(recipe=case, summary=summarize_pairs(pairs))
            write_json(output / 'pairs.json', report)
            print(f"{kind} {ordinal + 1}/{len(cases)}", flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
