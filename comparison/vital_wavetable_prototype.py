#!/usr/bin/env python3
"""Evaluate the bounded optional Vital wavetable adapter using original fixtures.

This consumer adapter declares Virion workloads and tolerances; DSP Lab owns
immutable source comparison, temporary artifacts, provenance and audio metrics.
The reference is Virion's scalar implementation, not Virus TI2 output.
"""
import argparse
import hashlib
import itertools
import json
import platform
from pathlib import Path
import shlex
import statistics
import subprocess

import numpy as np
from dsp_lab.cpp import cmake_dir, compare_git_revision, get_include, vital_include_flags
from dsp_lab.provenance import sha256, toolchain, write_json
from dsp_lab.waveform import compare
from dsp_lab.workspace import audio_workspace, run_case

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = '34b49b4435de35559450d39abbb654e7ffaaba6b'
PROBE = ROOT / 'tests/vital_wavetable_probe.cpp'
MAX_ABSOLUTE_ERROR = 2e-5


def correctness(binary, compiler):
    flags = ['-std=c++17', '-O2']
    if platform.system() == 'Darwin':
        sdk = Path(subprocess.check_output(['xcrun', '--show-sdk-path'], text=True).strip())
        flags += ['-isystem', str(sdk / 'usr/include/c++/v1')]
    defaults = []
    for contraction in ['compiler-default', 'off']:
        policy = flags + ([] if contraction == 'compiler-default' else ['-ffp-contract=off'])
        result = compare_git_revision(PROBE, ROOT, REFERENCE,
            source_paths=['include'], include_subdirs=['include'],
            extra_includes=[get_include()], compiler=compiler, flags=policy, timeout=180)
        result['fp_contract'] = contraction
        defaults.append(result)
        print('Scalar frozen-source comparison:', contraction, result['equal'], flush=True)
    cases = []
    for rate, block, mode, notes in itertools.product(
            [44100, 48000, 96000], [1, 128], ['wavetable', 'classic'], [1, 4]):
        arguments = [str(rate), str(block), mode, str(notes)]
        arrays = []
        hashes = []
        for backend in ['scalar', 'vital-float4']:
            result = run_case([binary, backend, *arguments], check=True,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
            audio = np.frombuffer(result.stdout, dtype=np.float32).reshape(-1, 2).astype(np.float64)
            if audio.shape != (8192, 2):
                raise ValueError('Unexpected render dimensions')
            arrays.append(audio)
            hashes.append(hashlib.sha256(result.stdout).hexdigest())
        maximum = float(np.max(np.abs(arrays[1] - arrays[0])))
        metrics = compare(arrays[0], arrays[1], rate, offset=0)
        cases.append({'rate': rate, 'block': block, 'mode': mode, 'notes': notes,
                      'max_absolute_error': maximum, 'passed': maximum <= MAX_ABSOLUTE_ERROR,
                      'scalar_output_sha256': hashes[0], 'vital_output_sha256': hashes[1],
                      'measurement': metrics})
    return {'default_comparisons': defaults, 'precision_cases': cases,
            'max_absolute_error_limit': MAX_ABSOLUTE_ERROR,
            'all_passed': all(r['equal'] for r in defaults) and all(r['passed'] for r in cases),
            'scope': 'Same-platform scalar compatibility and bounded original-fixture precision; no TI2 reference.'}


def timings(probe, benchmark, pairs):
    cases = []
    fixture_hashes = {}
    with audio_workspace() as scratch:
        run_case([probe, 'fixtures', scratch], check=True,
                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
        fixture_hashes = {path.name: sha256(path) for path in sorted(scratch.iterdir()) if path.is_file()}
        for mode, preset in [('wavetable', 'procedural-waves.virion'), ('classic', 'procedural-classic.virion')]:
            records = []
            for pair in range(pairs):
                order = ['scalar', 'vital-float4'] if pair % 2 == 0 else ['vital-float4', 'scalar']
                for backend in order:
                    argv = [benchmark, scratch / preset, '48000', '128', '4', '2', '1', '-',
                            scratch / 'procedural-waves.bin', scratch / 'procedural-classic.bin',
                            '--wavetable-backend', backend]
                    raw = run_case(argv, check=True, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, timeout=120)
                    result = json.loads(raw.stdout)
                    if result['wavetable_backend'] != backend or len(result['trials']) != 1:
                        raise ValueError('Unexpected benchmark profile/result')
                    records.append({'pair': pair, 'backend': backend, 'trial': result['trials'][0]})
                print('CPU pair complete:', mode, pair + 1, '/', pairs, flush=True)
            groups = {}
            for backend in ['scalar', 'vital-float4']:
                cpu = [r['trial']['cpu_seconds'] for r in records if r['backend'] == backend]
                wall = [r['trial']['wall_seconds'] for r in records if r['backend'] == backend]
                groups[backend] = {'median_cpu_seconds': statistics.median(cpu),
                    'cpu_range_seconds': [min(cpu), max(cpu)],
                    'median_wall_seconds': statistics.median(wall),
                    'wall_range_seconds': [min(wall), max(wall)]}
            reduction = 100 * (1 - groups['vital-float4']['median_cpu_seconds'] /
                               groups['scalar']['median_cpu_seconds'])
            cases.append({'mode': mode, 'records': records, 'summary': groups,
                          'median_cpu_reduction_percent': reduction,
                          'screening_threshold_met': reduction >= 5})
    return {'cases': cases, 'fixture_sha256': fixture_hashes,
            'pairs_per_case': pairs, 'rate': 48000, 'block': 128,
            'notes': 4, 'warmup_audio_seconds': 1, 'measured_audio_seconds': 2,
            'order': 'Alternating AB/BA', 'quiet_window_confirmed_by_caller': True,
            'scope': 'Native host CPU screening with slightly unequal float arithmetic; no MPC performance claim.'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--probe', type=Path, default=ROOT / 'build/vital-wavetable-probe')
    parser.add_argument('--benchmark', type=Path, default=ROOT / 'build/vital-benchmark')
    parser.add_argument('--compiler', default='c++')
    parser.add_argument('--vital-include', type=Path, required=True,
                        help='Explicit pinned Vital framework directory, checked before measurement')
    parser.add_argument('--build-flags', required=True,
                        help='Actual optional compiler flags used for these binaries, recorded as caller evidence')
    parser.add_argument('--build-log', type=Path,
                        help='Retained compiler invocation log for these binaries')
    parser.add_argument('--timings-only', action='store_true')
    parser.add_argument('--quiet-window-confirmed', action='store_true')
    parser.add_argument('--pairs', type=int, default=8)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('Choose a new output file to preserve previous measurements')
    if args.timings_only and not args.quiet_window_confirmed:
        parser.error('CPU timings require an explicitly coordinated quiet window')
    if args.pairs < 2 or args.pairs > 30 or args.pairs % 2:
        parser.error('Pairs must be an even count from 2 to 30')
    probe = args.probe.resolve()
    if not probe.is_file():
        parser.error('Build the optional probe before running this study')
    framework = args.vital_include.resolve()
    optional_flags = vital_include_flags(framework)
    build_flags = shlex.split(args.build_flags)
    if '-ffp-contract=off' not in build_flags or any(
            value.startswith('-ffp-contract=') and value != '-ffp-contract=off'
            for value in build_flags) or any(
            value in build_flags for value in ['-ffast-math', '-Ofast', '-fassociative-math',
                                               '-funsafe-math-optimizations']):
        parser.error('The declared optional recipe requires contraction off and no fast-math')
    files = ['include/virion/wavetable.hpp', 'include/virion/engine.hpp',
             'scripts/benchmark.cpp', 'tests/vital_wavetable_probe.cpp',
             'docs/research/vital-wavetable-protocol.md',
             'comparison/vital_wavetable_prototype.py', 'Makefile']
    report = {'schema': 'virion-vital-wavetable-prototype-v1', 'reference_commit': REFERENCE,
              'platform': platform.platform(), 'machine': platform.machine(),
              'dsp_lab': toolchain(), 'probe_sha256': sha256(probe),
              'dependency_sha256': {
                  'runtime_vital.hpp': sha256(get_include() / 'dsp_lab/runtime_vital.hpp'),
                  'vital-source-lock.json': sha256(cmake_dir() / 'vital-source-lock.json'),
                  'poly_values.h': sha256(framework / 'poly_values.h')},
              'optional_build': {'caller_recorded_flags': build_flags,
                  'validated_vital_include_flags': optional_flags,
                  'compiler': subprocess.check_output([args.compiler, '--version'], text=True).splitlines()[0]},
              'source_sha256': {name: sha256(ROOT / name) for name in files},
              'policy': 'No normalization, alignment, gain fitting or external/private resources.'}
    if args.build_log:
        build_log = args.build_log.resolve()
        report['optional_build']['compiler_log_sha256'] = sha256(build_log)
        report['optional_build']['compiler_invocations'] = [
            shlex.split(line) for line in build_log.read_text().splitlines()
            if '-o build/vital-wavetable-probe' in line or '-o build/vital-benchmark' in line]
    if args.timings_only:
        benchmark = args.benchmark.resolve()
        if not benchmark.is_file():
            parser.error('Build the optional benchmark before requesting CPU timings')
        report['benchmark_sha256'] = sha256(benchmark)
        report['timings'] = timings(probe, benchmark, args.pairs)
        passed = True  # A slower candidate remains a valid measured result.
    else:
        report['correctness'] = correctness(probe, args.compiler)
        passed = report['correctness']['all_passed']
    args.output.parent.mkdir(parents=True, exist_ok=True)
    write_json(args.output.resolve(), report)
    print('Report:', args.output, flush=True)
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
