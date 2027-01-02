#!/usr/bin/env python3
"""Compare actual TI2 P565BA master and relocated work records."""

import argparse
import importlib.metadata
import json
import shutil
import subprocess
import sys
from pathlib import Path

from dsp_lab.cpp import get_include
from dsp_lab.provenance import sha256, write_json
from dsp_lab.workspace import audio_workspace

from extract_effect_presets import extract, require
from extract_source_bindings import recover


FIRMWARE = '8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a'
DSP_LAB = 'a5805e7b7645f9d62a6ecd4030991bab52bf9edf'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('firmware', 'original-source', 'original-build', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    build_mode = parser.add_mutually_exclusive_group()
    build_mode.add_argument('--ubsan', action='store_true')
    build_mode.add_argument('--unoptimized', action='store_true', help='Run a bounded diagnostic build at O0')
    target = parser.add_mutually_exclusive_group()
    target.add_argument('--gates', action='store_true', help='Qualify individual P565BA threaded work gates')
    target.add_argument('--engine', action='store_true', help='Also compare the joined Engine work call')
    target.add_argument('--tempo', action='store_true', help='Check live tempo selector arithmetic and retirement')
    target.add_argument('--physical-source-owner', action='store_true',
                        help='Compare retained source and gain through the canonical physical RAM owner')
    engine_cohort = parser.add_mutually_exclusive_group()
    engine_cohort.add_argument('--transition', action='store_true',
                               help='Begin the Engine check before original P543D0')
    engine_cohort.add_argument('--dual-wavetable', action='store_true',
                               help='Compare two actual resident Wavetable sources')
    engine_cohort.add_argument('--voice-schedule',
                               choices=('ordinary', 'alternate', 'program', 'main-program',
                                        'main-tail-program', 'main-insert-program', 'main-bus-program',
                                        'main-primary-program', 'cache-primary-program', 'cache-primary-waits-program',
                                        'cache-primary-retire-program', 'cache-primary-cycle-program',
                                        'cache-primary-cycle-input-program', 'ring-marker-scan',
                                        'main-raw511-program', 'main-live-fx-program',
                                        'hypersaw-program',
                                        'cache-program', 'ring-program', 'alternate-source-program', 'split-source-program', 'advanced',
                                        'retained', 'retained-extra', 'primary', 'all'),
                               help='Compare two retained voices through the original scheduler and cache paths')
    args = parser.parse_args()
    args.original_build = args.original_build.resolve(strict=True)
    args.original_source = args.original_source.resolve(strict=True)
    require(args.engine or not (args.transition or args.dual_wavetable or args.voice_schedule),
            'The transition, dual-Wavetable and voice-schedule cohorts require --engine')
    require(not args.output.exists(), 'Use a fresh private receipt')
    root = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(root / 'comparison'))
    from reference_diagnostics import check_reference_log

    source = root / 'comparison/reference' / (
        'canonical_work_gates_check.cpp' if args.gates else
        'canonical_tempo_frame_check.cpp' if args.tempo else 'canonical_compiled_work_check.cpp'
    )
    allocation_probe = args.gates or args.physical_source_owner
    support = [root / 'tests/allocation_probe.cpp'] if allocation_probe else []
    includes = Path(get_include())
    python_sources = [Path(__file__), root / 'research/extract_effect_presets.py',
                      root / 'research/extract_source_bindings.py',
                      root / 'comparison/reference_diagnostics.py']
    if args.engine:
        python_sources.extend(root / 'research' / name for name in (
            'extract_primary_control_receivers.py', 'extract_lfo_control.py',
            'extract_part_control.py', 'extract_noise_color.py', 'extract_matrix_word_resources.py'
        ))
    cpp_sources = [source, *support]
    if allocation_probe:
        cpp_sources.append(root / 'tests/allocation_probe.hpp')
    hashes = {str(path.relative_to(root)): sha256(path) for path in python_sources}
    scope = ('Actual P54DF3/P54E0B/P54E6E/P54EAC gate bodies' if args.gates else
             'P5513D through physical binding and P543D0 relocation of actual P565BA work records')
    fixture = ('Controlled constructor records and divergent actual successor PCs' if args.gates else
               'Classic first, Wavetable second; local control and ready allocator state')
    if args.dual_wavetable:
        fixture = 'Two Wavetable sources use original resident ROM0; local PART state'
    if args.voice_schedule:
        fixture = f'Two retained voices across two original visits per {args.voice_schedule} scheduler'
    if args.tempo:
        scope = 'Actual P53842 call through live tempo selector return at P53107'
        fixture = 'Authored phase and rate controls, three internal selectors, quiet board'
    if args.physical_source_owner:
        scope = 'Relocated Classic/Wavetable and gain through one retained physical RAM image'
        fixture = 'Standard reference control plus comparison-only RAM owner, two authored graph arms and a late absent ROM sample'
    report = dict(scope=scope, fixture=fixture, source_sha256=hashes, runs=[], ubsan=args.ubsan,
                  unoptimized=args.unoptimized)
    report['joined_engine'] = args.engine
    report['starts_before_live_copy'] = args.transition
    scratch = None
    try:
        dependency = json.loads(importlib.metadata.distribution('freqheads-dsp-lab')
                                .read_text('direct_url.json'))
        require(dependency.get('vcs_info', {}).get('commit_id') == DSP_LAB,
                'Use the DSP Lab revision pinned by requirements-dsp-lab.txt')
        report['dependency_install'] = dependency
        report['shared_headers_sha256'] = {
            name: sha256(includes / 'dsp_lab' / name)
            for name in ('runtime_integer.hpp', 'runtime_memory.hpp', 'words.hpp')
        }
        cpu = args.original_source / 'source/cpu/dsp56300/source'
        names = ('dsp/dsp56kEmu/libdsp56kEmu.a', 'dsp/dsp56kBase/libdsp56kBase.a',
                 'dsp/asmjit/libasmjit.a')
        libraries = [args.original_build / name for name in names]
        report['libraries_sha256'] = dict(zip(names, map(sha256, libraries)))
        provenance = args.original_build / 'provenance.json'
        backend = json.loads(provenance.read_text())
        require(backend['source_stable'] and backend['libraries_sha256'] == report['libraries_sha256']
                and backend['mode_probe']['stdout'] == 'PASS g_useJIT=false FORCE_INTERPRETER\n',
                'Use qualified debugger-off FORCE_INTERPRETER archives')
        require(all(sha256(cpu / name) == wanted for name, wanted in backend['source_sha256'].items()),
                'Reference source/header mismatch')
        report['reference_provenance_sha256'] = sha256(provenance)
        report['reference_backend'] = 'matching_debugger_off_FORCE_INTERPRETER'
        with audio_workspace() as scratch:
            # Other owners may change live headers while the interpreter runs.
            # Compile only from the exact snapshot hashed in this receipt.
            snapshot = scratch / 'source'
            shutil.copytree(root / 'include', snapshot / 'include')
            for path in cpp_sources:
                frozen = snapshot / path.relative_to(root)
                frozen.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, frozen)
            cpp_hashes = {str(path.relative_to(snapshot)): sha256(path)
                          for path in sorted(snapshot.rglob('*')) if path.is_file()}
            report['source_sha256'] = {**hashes, **cpp_hashes}
            require(sha256(args.firmware) == FIRMWARE, 'Unknown firmware')
            _, _, memory, origin = extract(args.firmware.read_bytes())
            report.update(origin)
            seed = scratch / 'loader'
            with seed.open('w') as stream:
                for area, name in ((0, 'EXTERNAL'), (0, 'P'), (1, 'X'), (2, 'Y')):
                    for address, value in memory[name].items():
                        stream.write(f'{area:x} {address:x} {value:x}\n')
            report['seed_sha256'] = sha256(seed)
            extra = []
            if not (args.gates or args.tempo):
                bindings = scratch / 'source-bindings'
                data, meta = recover(memory)
                bindings.write_bytes(data)
                report['bindings_sha256'] = sha256(bindings)
                report['bindings_provenance'] = meta
                extra.append(bindings)
            if args.engine:
                # Same original control resources as check_canonical_voice_graph.py.
                from extract_primary_control_receivers import recover as primary_resource
                from extract_lfo_control import recover as lfo_resource
                from extract_part_control import recover as envelope_resource
                from extract_noise_color import recover as noise_resource
                from extract_matrix_word_resources import resource as matrix_resource
                primary, metadata = primary_resource(memory)
                lfo, lfo_metadata = lfo_resource(memory)
                envelope, _, envelope_metadata = envelope_resource(memory)
                require(metadata == lfo_metadata == envelope_metadata, 'Control resource metadata differ')
                report['engine_resources_sha256'] = {}
                for name, data in (('primary', primary), ('metadata', metadata), ('lfo', lfo),
                                   ('envelope', envelope), ('noise', noise_resource(memory)[0]),
                                   ('matrix', matrix_resource(memory))):
                    path = scratch / name
                    path.write_bytes(data)
                    report['engine_resources_sha256'][name] = sha256(path)
                    extra.append(path)
            if args.transition:
                extra.append('transition')
            if args.dual_wavetable:
                extra.append('dual-wavetable')
            advanced = tuple(f'model-{model}' for model in range(2, 8))
            primary = ('main-primary-program', 'cache-primary-program', 'cache-primary-waits-program',
                       'cache-primary-retire-program', 'cache-primary-cycle-program')
            schedules = ()
            if args.voice_schedule == 'all':
                schedules = ('ordinary', 'alternate', 'program', 'main-program', 'hypersaw-program',
                             'cache-program', 'ring-program', 'alternate-source-program',
                             'split-source-program', 'main-tail-program', 'main-insert-program',
                             'main-bus-program', 'main-raw511-program', 'main-live-fx-program',
                             *primary, 'retained', 'retained-extra', *advanced)
            elif args.voice_schedule == 'advanced':
                schedules = advanced
            elif args.voice_schedule == 'ring-marker-scan':
                schedules = ('cache-primary-cycle-input-marker-program', 'cache-primary-cycle-input-program')
            elif args.voice_schedule == 'primary':
                schedules = primary
            variants = [[f'schedule-{mode}'] for mode in schedules] if schedules else [
                [f'schedule-{args.voice_schedule}'] if args.voice_schedule else []
            ]
            if args.physical_source_owner:
                variants.append(['physical-source-owner'])
            flags = ['-O0' if args.unoptimized else '-O2']
            if args.ubsan:
                flags = ['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=all']
            if args.engine:
                flags.append('-DVIRION_COMPILED_WORK_ENGINE')
            if args.physical_source_owner:
                flags.append('-DVIRION_PHYSICAL_SOURCE_OWNER_CHECK')
            binary = scratch / 'check'
            commands = [
                ('build', ['c++', *flags, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
                           '-I' + str(snapshot / 'include'), '-I' + str(includes),
                           '-isystem', '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1',
                           '-DDSP56K_FORCE_INTERPRETER', '-DDSP56300_DEBUGGER=0', '-DASMJIT_STATIC',
                           '-isystem', cpu, '-isystem', cpu / 'asmjit/src',
                           snapshot / source.relative_to(root),
                           *(snapshot / path.relative_to(root) for path in support),
                           *libraries, '-lpthread', '-o', binary])
            ]
            for variant in variants:
                name = f'original-{variant[0]}' if variant else 'original'
                commands.append((name, [binary, seed, *extra, *variant]))
            for name, command in commands:
                command = list(map(str, command))
                try:
                    result = subprocess.run(command, cwd=scratch, capture_output=True, text=True, timeout=240)
                except subprocess.TimeoutExpired as error:
                    report['runs'].append(dict(name=name, command=command, timeout=error.timeout,
                                               stdout=(error.stdout or b'').decode(errors='replace'),
                                               stderr=(error.stderr or b'').decode(errors='replace')))
                    raise
                report['runs'].append(dict(name=name, command=command, exit=result.returncode,
                                           stdout=result.stdout, stderr=result.stderr))
                require(result.returncode == 0 and not result.stderr, name + ' failed; see private receipt')
                if name == 'build':
                    report['binary_sha256'] = sha256(binary)
                else:
                    log = scratch / 'reference.log'
                    log.write_text(result.stdout)
                    diagnostics = check_reference_log(log)
                    require(result.stdout.count('MMU based DSP memory setup successful') == 1
                            and 'fallback' not in result.stdout.lower(), 'Genuine MMU required')
                    diagnostics['mmu_mappings'] = 1
                    if args.physical_source_owner:
                        report.setdefault('physical_source_diagnostics', {})[name] = diagnostics
                    elif schedules:
                        report.setdefault('schedule_diagnostics', {})[name] = diagnostics
                    else:
                        report['diagnostics'] = diagnostics
                    for line in result.stdout.splitlines():
                        if line.startswith(('PASS ', 'node ', 'source ', 'mixer ')):
                            print(line, flush=True)
            report['source_stable'] = all(sha256(root / name) == value
                                          for name, value in hashes.items()) and all(
                sha256(snapshot / name) == value for name, value in cpp_hashes.items())
            require(report['source_stable'], 'Source changed during the run')
    finally:
        report['scratch_removed'] = scratch is None or not scratch.exists()
        args.output.parent.mkdir(parents=True, exist_ok=True)
        write_json(args.output, report)


if __name__ == '__main__':
    main()
