#!/usr/bin/env python3
"""Check actual TI2 graph construction and native gain or Tape program processing."""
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
    parser.add_argument('--program-frame', action='store_true', help='Join original E04/E65 supervisor prefix and return around the compiled native FX graph')
    parser.add_argument('--tape-program', choices=('grouped', 'interleaved', 'wet-tail', 'wet-tail-large'),
                        help='Use the actual Tape workspace, constructors, storage and retained E04/E65 graph; implies --program-frame')
    parser.add_argument('--force-interpreter', action='store_true', help='Use the qualified matching FORCE_INTERPRETER archives')
    args = parser.parse_args()
    if args.tape_program == 'wet-tail-large' and not args.force_interpreter:
        parser.error('--tape-program wet-tail-large requires --force-interpreter')
    if args.tape_program:
        args.program_frame = True
    if args.output.exists():
        raise RuntimeError('Use a fresh receipt')
    root = Path(__file__).resolve().parents[1]
    reference_source = root / ('comparison/reference/canonical_tape_program_fx_check.cpp'
                               if args.tape_program else 'comparison/reference/canonical_compiled_fx_check.cpp')
    frozen = [root / p for p in (
        'include/virion/engine.hpp',
        'include/virion/ti2_canonical_graph_construction.hpp',
        'include/virion/ti2_program_context.hpp',
        'include/virion/ti2_canonical_allocation.hpp',
        'include/virion/ti2_descriptor_compiler.hpp',
        'include/virion/ti2_source_bindings.hpp',
        'include/virion/ti2_source_binding_resources.hpp',
        'include/virion/ti2_program_code_relocation.hpp',
        'include/virion/ti2_canonical_linked_shrink.hpp',
        'include/virion/ti2_canonical_registers.hpp',
        'comparison/reference/canonical_compiled_fx_check.cpp',
        'tests/ti2_canonical_compiled_fx_test.cpp',
        'research/check_canonical_compiled_fx.py')]
    frozen += [p for p in sorted((root / 'include/virion').glob('*.hpp')) if p not in frozen]
    frozen += [root / 'tests/ti2_canonical_program_fx_test.cpp']
    if args.tape_program:
        frozen += [reference_source]
    frozen += [root / 'comparison/reference_diagnostics.py']
    before = {str(p.relative_to(root)): sha256(p) for p in frozen}
    report = dict(scope='Uncut P5513D/P55177 allocation/emission/relocation/shrink then native compiled-manifest gain processing, all three graph roles, actual aliases/code-cache placement/misses; not full MAIN/preset/stream playback',
                  source_sha256=before, runs=[], ubsan=args.ubsan)
    report['program_frame'] = args.program_frame
    if args.program_frame:
        report['scope'] = 'Uncut5513D/55177 construction then original E04/E65 supervisor prefix/geometry, compiled native gain and cost/RTS; four retained frames per constructed control/audio graph, independent full P/X/Y; not complete MAIN/preset/stream playback'
    if args.tape_program:
        report['tape_program'] = args.tape_program
        report['scope'] = ('Actual Tape workspace551CC, construction5513D/55177, census55196/551A2, '
                           'physical storage551AA/551C2 and retained E04/E65 native graphs; '
                           + args.tape_program + ' visits on independent physical banks with explicit caller inputs; '
                           'not continuous startup, ordinary playback activation or full-preset parity')
        if args.tape_program == 'wet-tail-large':
            report['large_tail_caller'] = dict(appended_frames=[256, 512],
                upstream_clock_y53ec4=0x1000, frame_journal_capacity=16384,
                first_six_scenes_and_rng_draws_preserved=True)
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
            from extract_source_bindings import recover
            resource, metadata = recover(memory)
            bindings = scratch / 'bindings'
            bindings.write_bytes(resource)
            report['source_binding_resource'] = metadata
            cpu = args.original_source / 'source/cpu/dsp56300/source'
            libs = args.original_build / 'dsp'
            libraries = [libs / p for p in ('dsp56kEmu/libdsp56kEmu.a',
                                            'dsp56kBase/libdsp56kBase.a', 'asmjit/libasmjit.a')]
            report['libraries_sha256'] = {str(p.relative_to(args.original_build)): sha256(p) for p in libraries}
            report['reference_backend'] = 'matching_FORCE_INTERPRETER' if args.force_interpreter else 'historical_manual_interpreter_quiet_cohort'
            if args.force_interpreter:
                backend_path = args.original_build / 'provenance.json'
                backend = json.loads(backend_path.read_text())
                if not (backend['source_stable'] and backend['mode_probe']['stdout'] == 'PASS g_useJIT=false FORCE_INTERPRETER\n' and backend['libraries_sha256'] == report['libraries_sha256']):
                    raise RuntimeError('Use matching qualified debug0 interpreter archives')
                if any(not (cpu / name).is_file() or sha256(cpu / name) != wanted for name, wanted in backend['source_sha256'].items()):
                    raise RuntimeError('Reference source/header mismatch')
                report['reference_provenance_sha256'] = sha256(backend_path)

            report['dependency_install'] = json.loads(importlib.metadata
                .distribution('freqheads-dsp-lab').read_text('direct_url.json'))
            flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
                     '-I' + str(root / 'include'), '-I' + str(get_include()),
                     '-isystem', '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1']
            if args.force_interpreter: flags += ['-DDSP56K_FORCE_INTERPRETER']
            flags += ['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=all'] if args.ubsan else ['-O2']
            if args.program_frame: flags += ['-DVIRION_COMPILED_FX_PROGRAM_FRAME']
            if args.tape_program in ('interleaved', 'wet-tail', 'wet-tail-large'):
                flags += ['-DVIRION_TAPE_INTERLEAVED']
            if args.tape_program in ('wet-tail', 'wet-tail-large'):
                flags += ['-DVIRION_TAPE_WET_TAIL']
            if args.tape_program == 'wet-tail-large':
                flags += ['-DVIRION_TAPE_LARGE_TAIL']
            native_test = 'ti2_canonical_program_fx' if args.program_frame else 'ti2_canonical_compiled_fx'
            original, native = scratch / 'original', scratch / 'native'
            commands = [
                ('original-build', ['c++', *flags, '-DDSP56300_DEBUGGER=0', '-DASMJIT_STATIC',
                                    '-isystem', cpu, '-isystem', cpu / 'asmjit/src',
                                    reference_source,
                                    *libraries, '-lpthread', '-o', original]),
                ('original', [original, seed, bindings]),
                ('native-build', ['c++', *flags, root / ('tests/' + native_test + '_test.cpp'),
                                  root / 'tests/allocation_probe.cpp', '-o', native]),
                ('native', [native, bindings])]
            for name, command in commands:
                result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=600)
                report['runs'].append(dict(name=name, command=list(map(str, command)),
                                           exit=result.returncode, stdout=result.stdout, stderr=result.stderr))
                print(name, result.returncode, result.stdout[-2000:], result.stderr[-2000:], flush=True)
                if result.returncode or result.stderr:
                    raise RuntimeError(name + ' failed')
                if name == 'original':
                    sys.path.insert(0, str(root / 'comparison'))
                    from reference_diagnostics import check_reference_log
                    log = scratch / 'original.log'
                    log.write_text(result.stdout + result.stderr)
                    report['reference_diagnostics'] = check_reference_log(log)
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
