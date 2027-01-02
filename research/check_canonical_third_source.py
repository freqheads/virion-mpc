#!/usr/bin/env python3
"""Check canonical TI2 third-oscillator source-add vector against original firmware execution."""
import argparse
import importlib.metadata
import json
import subprocess
import sys
from pathlib import Path

from dsp_lab.cpp import get_include
from dsp_lab.provenance import sha256, write_json
from dsp_lab.workspace import audio_workspace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('firmware', 'original-source', 'original-build', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--ubsan', action='store_true')
    parser.add_argument('--retained-selector64', action='store_true',
                        help='Also compare four selector-64 visits on one retained native RAM owner')
    args = parser.parse_args()
    args.original_build = args.original_build.resolve(strict=True)
    args.original_source = args.original_source.resolve(strict=True)
    if args.output.exists():
        raise RuntimeError('Use a fresh receipt')
    root = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(root / 'comparison'))
    from reference_diagnostics import check_reference_log
    frozen = [root / 'Makefile', root / 'comparison/reference_diagnostics.py', *sorted((root / 'include/virion').glob('*.hpp')),
              root / 'comparison/reference/canonical_third_source_check.cpp',
              root / 'tests/ti2_canonical_third_source_test.cpp', Path(__file__).resolve(),
              root / 'research/extract_effect_presets.py']
    before = {str(p.relative_to(root)): sha256(p) for p in frozen}
    report = dict(scope='P4F946/P4F92B canonical third oscillator, current source-add vector and state; no normal renderer activation claim',
                  source_sha256=before, runs=[], ubsan=args.ubsan)
    if args.retained_selector64:
        report['retained_fixture'] = (
            'Four consecutive Slave visits, one comparison-only physical RAM initialization per scene, '
            'and directed alias edits at actual interpolation reads'
        )
    scratch = None
    try:
        with audio_workspace() as scratch:
            from extract_effect_presets import extract
            _, _, memory, origin = extract(args.firmware.read_bytes())
            if origin['firmware_sha256'] != '8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a':
                raise RuntimeError('Unknown firmware')
            report.update(origin)
            seed = scratch / 'seed'
            with seed.open('w') as stream:
                for area, name in ((0, 'EXTERNAL'), (0, 'P'), (1, 'X'), (2, 'Y')):
                    for address, value in memory[name].items():
                        stream.write(f'{area:x} {address:x} {value:x}\n')
            report['seed_sha256'] = sha256(seed)
            cpu = args.original_source / 'source/cpu/dsp56300/source'
            libs = args.original_build / 'dsp'
            libraries = [libs / p for p in ('dsp56kEmu/libdsp56kEmu.a',
                                            'dsp56kBase/libdsp56kBase.a', 'asmjit/libasmjit.a')]
            report['libraries_sha256'] = {str(p.relative_to(args.original_build)): sha256(p) for p in libraries}
            report['dependency_install'] = json.loads(importlib.metadata
                .distribution('freqheads-dsp-lab').read_text('direct_url.json'))
            interpreter = []
            if args.retained_selector64:
                provenance = args.original_build / 'provenance.json'
                backend = json.loads(provenance.read_text())
                if (not backend.get('source_stable')
                        or backend['mode_probe']['stdout'] != 'PASS g_useJIT=false FORCE_INTERPRETER\n'
                        or backend['libraries_sha256'] != report['libraries_sha256']
                        or any(sha256(cpu / name) != digest for name, digest in backend['source_sha256'].items())):
                    raise RuntimeError('Use matching authenticated FORCE_INTERPRETER archives')
                if report['dependency_install'].get('vcs_info', {}).get('commit_id') != 'a5805e7b7645f9d62a6ecd4030991bab52bf9edf':
                    raise RuntimeError('Use the pinned DSP Lab package')
                report['reference_provenance_sha256'] = sha256(provenance)
                interpreter.append('-DDSP56K_FORCE_INTERPRETER')
            flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
                     '-I' + str(root / 'include'), '-I' + str(get_include()),
                     '-isystem', '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1']
            flags += ['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=all'] if args.ubsan else ['-O2']
            original, native = scratch / 'original', scratch / 'native'
            commands = [
                ('original-build', ['c++', *flags, *interpreter, '-DDSP56300_DEBUGGER=0', '-DASMJIT_STATIC',
                                    '-isystem', cpu, '-isystem', cpu / 'asmjit/src',
                                    root / 'comparison/reference/canonical_third_source_check.cpp',
                                    *libraries, '-lpthread', '-o', original]),
                ('original', [original, seed]),
                ('native-build', ['c++', *flags, root / 'tests/ti2_canonical_third_source_test.cpp',
                                  root / 'tests/allocation_probe.cpp', '-o', native]),
                ('native', [native])]
            if args.retained_selector64:
                commands.insert(2, ('original-retained-selector64', [original, seed, '--retained-selector64']))
            for name, command in commands:
                try:
                    result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=600)
                except subprocess.TimeoutExpired as failure:
                    def decoded(value):
                        return value.decode(errors='replace') if isinstance(value, bytes) else value
                    report['runs'].append(dict(name=name, command=list(map(str, command)),
                                               timeout_seconds=600, stdout=decoded(failure.stdout),
                                               stderr=decoded(failure.stderr)))
                    raise
                report['runs'].append(dict(name=name, command=list(map(str, command)),
                                           exit=result.returncode, stdout=result.stdout, stderr=result.stderr))
                if name.endswith('-build') and result.returncode == 0:
                    report.setdefault('binary_sha256', {})[name] = sha256(Path(command[command.index('-o') + 1]))
                print(name, result.returncode, result.stdout[-2000:], result.stderr[-2000:], flush=True)
                if result.returncode or result.stderr:
                    raise RuntimeError(name + ' failed')
                if name.startswith('original') and not name.endswith('-build'):
                    log = scratch / 'reference.log'
                    log.write_text(result.stdout + result.stderr)
                    diagnostics = check_reference_log(log)
                    if result.stdout.count('MMU based DSP memory setup successful') != 1 or 'fallback' in result.stdout.lower():
                        raise RuntimeError('Genuine MMU mapping required')
                    if name == 'original':
                        report['reference_diagnostics'] = diagnostics
                    else:
                        report['retained_reference_diagnostics'] = diagnostics
            report['source_stable'] = before == {str(p.relative_to(root)): sha256(p) for p in frozen}
            if not report['source_stable']:
                raise RuntimeError('Source changed')
    finally:
        report['scratch_removed'] = scratch is None or not scratch.exists()
        args.output.parent.mkdir(parents=True, exist_ok=True)
        write_json(args.output, report)


if __name__ == '__main__':
    main()
