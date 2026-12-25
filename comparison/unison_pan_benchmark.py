#!/usr/bin/env python3
"""Serial native Virion pan-cache study using existing benchmark CLI output.

Build both executables with the consumer's pinned runtime headers first. This
adapter needs DSP Lab's benchmark summary API (separate experiment tooling);
it does not change the runtime dependency or compile while timing.
"""
import argparse
import json
import platform
import subprocess
from pathlib import Path
import dsp_lab.benchmark as shared_benchmark
from dsp_lab.benchmark import paired_order, summarize_pairs
from dsp_lab.provenance import sha256, toolchain, write_json

REFERENCE = 'e0e1f40265acdbc54b68ea750759ecac7f18894d'

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference-binary', type=Path, required=True)
    parser.add_argument('--candidate-binary', type=Path, required=True)
    parser.add_argument('--presets', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--pairs', type=int, default=5)
    parser.add_argument('--seconds', type=int, default=10)
    args = parser.parse_args()
    binaries = {'reference': args.reference_binary.resolve(strict=True),
                'candidate': args.candidate_binary.resolve(strict=True)}
    root = Path(__file__).resolve().parents[1]
    oracle_path = root / 'docs/validation/unison-pan-exact.json'
    oracle = json.loads(oracle_path.read_text())
    report = {'reference_commit': REFERENCE, 'platform': platform.platform(),
        'machine': platform.machine(), 'dsp_lab_tools': toolchain(),
        'benchmark_summary_sha256': sha256(Path(shared_benchmark.__file__)),
        'benchmark_source_sha256': sha256(root / 'scripts/benchmark.cpp'),
        'patch_loader_sha256': sha256(root / 'scripts/patch_files.hpp'),
        'candidate_sources_sha256': {str(p.relative_to(root)): sha256(p)
            for p in sorted((root / 'include/virion').glob('*.hpp'))},
        'binary_sha256': {k: sha256(v) for k, v in binaries.items()},
        'runtime_pin': '567bd58a2ed590b79abbea3cfca752ad74a2e2ac',
        'cpu_clock': 'legacy benchmark std::clock / CLOCKS_PER_SEC',
        'scope': 'Direct Engine; 16 held notes starting at MIDI48, velocity100; '
            '48000Hz, block128, 1s sounding warmup; no host/SRC/GUI; '
            'shared filter and adaptive polyphony explicitly off; scalar dispatch; '
            'two generic saw sources, bypass filters, effects dry; '
            'm0=static, m1=key-dependent per-note pan, m2=LFO pan',
        'cases': {}}
    if not oracle['equal'] or oracle['candidate_sources_sha256'] != report['candidate_sources_sha256']:
        raise ValueError('Run the exact PCM oracle against the current headers first')
    report['oracle_sha256'] = sha256(oracle_path)
    for lanes in (1, 8):
        for modulation in (0, 1, 2):
            case = f'u{lanes}-r0-m{modulation}'
            preset = (args.presets / (case + '.virion')).resolve(strict=True)
            pairs = []
            for order in paired_order(args.pairs):
                pair = {'order': order}
                for variant in order:
                    command = [str(binaries[variant]), str(preset), '48000', '128',
                        '16', str(args.seconds), '1', '--shared-filter', '0',
                        '--adaptive-polyphony', '0']
                    raw = json.loads(subprocess.check_output(command, text=True))
                    trial = raw['trials'][0]
                    if trial['active_voices'] != 16:
                        raise ValueError('Voice count changed in ' + case)
                    pair[variant] = {**trial, 'iterations': 48000 * args.seconds,
                        'warmup_iterations': 48000, 'command': command}
                if pair['reference']['checksum'] != pair['candidate']['checksum']:
                    raise ValueError('Benchmark checksum changed in ' + case)
                pairs.append(pair)
            report['cases'][case] = {'preset_sha256': sha256(preset),
                **summarize_pairs(pairs)}
            write_json(args.output.resolve(), report)
            cpu = report['cases'][case]['statistics']['cpu']['reduction_percent']
            print(case, cpu, flush=True)
    reductions = {k: v['statistics']['cpu']['reduction_percent']['median']
                  for k, v in report['cases'].items()}
    report['acceptance'] = {'static_unison8_at_least_2_percent': reductions['u8-r0-m0'] >= 2,
        'no_case_regresses_more_than_3_percent': all(v >= -3 for v in reductions.values())}
    report['accepted'] = all(report['acceptance'].values())
    write_json(args.output.resolve(), report)
    print('ACCEPT' if report['accepted'] else 'REJECT', report['acceptance'], flush=True)
    return 0 if report['accepted'] else 1

if __name__ == '__main__':
    raise SystemExit(main())
