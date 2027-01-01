#!/usr/bin/env python3
"""Check actual TI2 canonical cache workspace save/restore against original firmware execution."""
import argparse
import sys
import importlib.metadata
import json
import subprocess
import importlib.util
from pathlib import Path

from dsp_lab.cpp import get_include
from dsp_lab.provenance import sha256, write_json
from dsp_lab.workspace import audio_workspace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('firmware', 'original-source', 'original-build', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--ubsan', action='store_true')
    parser.add_argument('--asan', action='store_true', help='Also enable AddressSanitizer for the native contract')
    parser.add_argument('--force-interpreter', action='store_true', required=True)
    args = parser.parse_args()
    if args.output.exists():
        raise RuntimeError('Use a fresh receipt')
    root = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(root / 'research'))
    spec = importlib.util.spec_from_file_location('virion_reference_diagnostics', root / 'comparison/reference_diagnostics.py')
    diagnostics = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(diagnostics)
    frozen = sorted((root / 'include/virion').glob('*.hpp')) + [root / p for p in (
        'comparison/reference/canonical_cache_workspace_check.cpp',
        'comparison/reference/canonical_cache_source_check.cpp',
        'comparison/reference/canonical_cache_service_check.cpp',
        'tests/ti2_canonical_cache_service_test.cpp',
        'research/check_canonical_cache_workspace.py',
        'research/check_canonical_cache_source.py',
        'research/check_canonical_cache_service.py')]
    before = {str(p.relative_to(root)): sha256(p) for p in frozen}
    report = dict(scope='Original uncut P5FDFB cache workspace save/restore/restore, CPU-only and actual resource-owner/DMA aging:512 independent retained canonical banks, complete State and physical RAM, actual loader/synthetic twiddles, fragmented/exact-capacity allocation and CPU and large DMA-issuing expired resources; no inferred completion/IRQ or streaming claim',
                  source_sha256=before, runs=[], ubsan=args.ubsan, native_asan=args.asan)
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
            report['force_interpreter'] = args.force_interpreter
            if args.force_interpreter:
                cache = args.original_build / 'CMakeCache.txt'
                configuration = cache.read_text().splitlines()
                if 'DSP56K_FORCE_INTERPRETER:BOOL=ON' not in configuration or 'DSP56300_DEBUGGER:BOOL=OFF' not in configuration:
                    raise RuntimeError('Matching FORCE_INTERPRETER/debugger configuration required')
                report['reference_cmake_sha256'] = sha256(cache)
                provenance = args.original_build / 'provenance.json'
                report['reference_build_provenance_sha256'] = sha256(provenance)
                recorded = json.loads(provenance.read_text())['libraries_sha256']
                for library in libraries:
                    if sha256(library) != recorded[str(library.relative_to(args.original_build))]:
                        raise RuntimeError('Reference archive differs from interpreter build provenance')
            report['libraries_sha256'] = {str(p.relative_to(args.original_build)): sha256(p) for p in libraries}
            report['dependency_install'] = json.loads(importlib.metadata
                .distribution('freqheads-dsp-lab').read_text('direct_url.json'))
            flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
                     '-I' + str(root / 'include'), '-I' + str(root / 'tests'), '-I' + str(get_include()),
                     '-isystem', '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1']
            flags += ['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=all'] if args.ubsan else ['-O2']
            if args.force_interpreter:
                flags += ['-DDSP56K_FORCE_INTERPRETER']
            native_flags = [*flags, '-fsanitize=address'] if args.asan else flags
            original, native = scratch / 'original', scratch / 'native'
            commands = [
                ('original-build', ['c++', *flags, '-DDSP56300_DEBUGGER=0', '-DASMJIT_STATIC',
                                    '-isystem', cpu, '-isystem', cpu / 'asmjit/src',
                                    root / 'comparison/reference/canonical_cache_workspace_check.cpp',
                                    *libraries, '-lpthread', '-o', original]),
                ('original', [original, seed]),
                ('native-build', ['c++', *native_flags, root / 'tests/ti2_canonical_cache_service_test.cpp',
                                  root / 'tests/allocation_probe.cpp', '-o', native]),
                ('native', [native])
            ]
            for name, command in commands:
                result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=600)
                report['runs'].append(dict(name=name, command=list(map(str, command)),
                                           exit=result.returncode, stdout=result.stdout, stderr=result.stderr))
                print(name, result.returncode, result.stdout[-2000:], result.stderr[-2000:], flush=True)
                if result.returncode or result.stderr:
                    raise RuntimeError(name + ' failed')
                if name == 'original':
                    log = scratch / 'original.log'
                    log.write_text(result.stdout + result.stderr)
                    report['reference_diagnostics'] = diagnostics.check_reference_log(log)
                    if result.stdout.count('MMU based DSP memory setup successful') != 1 or 'fallback' in result.stdout.lower() or 'set_m@' in result.stdout or 'Configured multiple' in result.stdout:
                        raise RuntimeError('Genuine MMU mapping required')
            report['source_stable'] = before == {str(p.relative_to(root)): sha256(p) for p in frozen}
            if not report['source_stable']:
                raise RuntimeError('Source changed')
    finally:
        report['scratch_removed'] = not scratch.exists()
        args.output.parent.mkdir(parents=True, exist_ok=True)
        write_json(args.output, report)


if __name__ == '__main__':
    main()
