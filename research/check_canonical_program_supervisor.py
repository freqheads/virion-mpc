#!/usr/bin/env python3
"""Check actual TI2 canonical program supervisor against original firmware execution."""
import argparse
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
    parser.add_argument('--force-interpreter', action='store_true')
    component_group = parser.add_mutually_exclusive_group()
    component_group.add_argument('--special-audio', action='store_true',
                                 help='Check uncut special audio owners and their E65 dispatch')
    component_group.add_argument('--buffer-owner', action='store_true',
                                 help='Check original source-buffer ownership and swap calls')
    component_group.add_argument('--cache-workspace', action='store_true',
                                 help='Check joined cache preparation, restore, budget and aging frontiers')
    component_group.add_argument('--cache-service', action='store_true',
                                 help='Check staged cache CPU/resource/FFT composition and genuine DMA events')
    cache_cohort = parser.add_mutually_exclusive_group()
    cache_cohort.add_argument('--partial-cache-reads', action='store_true',
                              help='Run the bounded native/original sampler comparison after an authored cache pause')
    cache_cohort.add_argument('--active-fft-esai', action='store_true',
                              help='Observe a real original ESAI interrupt during a cache FFT using debugger-on archives')
    cache_cohort.add_argument('--entry-fft-esai', action='store_true',
                              help='Check live cache continuity through the first change from 64-point geometry')
    cache_cohort.add_argument('--cache-first-band', action='store_true',
                              help='Compare first-band entry, timing and stores for authored cache geometries')
    component_group.add_argument('--quality', action='store_true',
                                 help='Check native quality/profile bodies and supervisor dispatch with actual code cells')
    component_group.add_argument('--retained-tail', action='store_true',
                                 help='Check retained-program tail, extra work and joined physical initialization')
    component_group.add_argument('--program-cleanup', action='store_true',
                                 help='Check cleanup CPU bodies, synchronous small frees and inactive DMA-stop commands')
    component_group.add_argument('--input-frame', action='store_true',
                                 help='Check original two-buffer input mixer composition and descriptor addressing')
    component_group.add_argument('--builder-budget', action='store_true',
                                 help='Check native builder countdown/budget prefixes through actual phase dispatch')
    component_group.add_argument('--builder-workspace', action='store_true',
                                 help='Check original builder pool initialization/reset and actual high allocations')
    component_group.add_argument('--builder-release', action='store_true',
                                 help='Check staged builder pool release with genuine DMA events and CPU reclamation')
    component_group.add_argument('--graph-storage', action='store_true',
                                 help='Check full graph-storage CPU bodies and four builder storage phases')
    component_group.add_argument('--program-builder', action='store_true',
                                 help='Check staged builder phase composition, actual source construction and queued release')
    component_group.add_argument('--output-frame', action='store_true',
                                 help='Check original descriptor output epoch, limited transfers and nonlinear/double paths')
    component_group.add_argument('--wait-epoch', action='store_true',
                                 help='Check staged output/wait/retire/reader CPU flow with explicit peripheral observations')
    component_group.add_argument('--esai-irq', action='store_true',
                                 help='Check native ESAI handler CPU bodies against concrete RX/TX/DAX devices and actual RTI frames')
    component_group.add_argument('--audio-peripherals', action='store_true',
                                 help='Check combined native ESAI/DAX clock, frame and request order plus retained X-sync IRQ return')
    args = parser.parse_args()
    if (args.esai_irq or args.audio_peripherals) and not args.force_interpreter:
        parser.error('--esai-irq/--audio-peripherals require the provenance-verified --force-interpreter build')
    if args.partial_cache_reads and (not args.cache_service or not args.force_interpreter):
        parser.error('--partial-cache-reads requires --cache-service and --force-interpreter')
    if args.active_fft_esai and (not args.cache_service or not args.force_interpreter):
        parser.error('--active-fft-esai requires --cache-service and --force-interpreter')
    if args.entry_fft_esai and (not args.cache_service or not args.force_interpreter):
        parser.error('--entry-fft-esai requires --cache-service and --force-interpreter')
    if args.cache_first_band and (not args.cache_service or not args.force_interpreter):
        parser.error('--cache-first-band requires --cache-service and --force-interpreter')
    debugger = args.active_fft_esai or args.entry_fft_esai or args.cache_first_band
    if args.output.exists():
        raise RuntimeError('Use a fresh receipt')
    root = Path(__file__).resolve().parents[1]
    spec = importlib.util.spec_from_file_location('virion_reference_diagnostics', root / 'comparison/reference_diagnostics.py')
    diagnostics = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(diagnostics)
    component = ('audio_peripherals' if args.audio_peripherals else 'esai_irq' if args.esai_irq else 'wait_epoch' if args.wait_epoch else 'output_frame' if args.output_frame else 'program_builder' if args.program_builder else 'graph_storage' if args.graph_storage else 'builder_release' if args.builder_release else 'builder_workspace' if args.builder_workspace else 'builder_budget' if args.builder_budget else 'input_frame' if args.input_frame else 'program_cleanup' if args.program_cleanup else 'retained_tail' if args.retained_tail else 'quality' if args.quality else 'cache_service' if args.cache_service else 'cache_workspace' if args.cache_workspace else 'buffer_owner' if args.buffer_owner
                 else 'special_audio' if args.special_audio else 'program_supervisor')
    native_component = 'builder_workspace' if args.builder_release else component
    frozen = [root / p for p in (
        'include/virion/ti2_canonical_program_supervisor.hpp',
        'include/virion/ti2_canonical_special_audio.hpp',
        'include/virion/ti2_canonical_pending_activation.hpp',
        'include/virion/ti2_canonical_buffer_owner.hpp',
        'include/virion/ti2_canonical_cache_workspace.hpp',
        'include/virion/ti2_canonical_cache_resources.hpp',
        'include/virion/ti2_canonical_cache_service.hpp',
        'include/virion/ti2_canonical_cache_frame_timing.hpp',
        'include/virion/ti2_canonical_quality.hpp',
        'include/virion/ti2_canonical_resources.hpp',
        'include/virion/ti2_wave_cache_service.hpp',
        'include/virion/ti2_wave_cache_producer.hpp',
        'include/virion/ti2_wave_cache_fft.hpp',
        'include/virion/ti2_resource_completion.hpp',
        'include/virion/ti2_program_context.hpp',
        'include/virion/ti2_canonical_allocation.hpp',
        'include/virion/ti2_canonical_program_context.hpp',
        'include/virion/ti2_canonical_clock.hpp',
        'include/virion/ti2_canonical_budget_primitives.hpp',
        'include/virion/ti2_canonical_geometry.hpp',
        'include/virion/ti2_canonical_activation.hpp',
        'include/virion/ti2_canonical_part_context.hpp',
        'include/virion/ti2_canonical_bus.hpp',
        'include/virion/ti2_canonical_frame_service.hpp',
        'include/virion/ti2_canonical_retirement.hpp',
        'include/virion/ti2_canonical_frontpanel.hpp',
        'include/virion/ti2_canonical_held_note.hpp',
        'include/virion/ti2_canonical_resource_release.hpp',
        'include/virion/ti2_canonical_linked_shrink.hpp',
        'include/virion/ti2_canonical_registers.hpp',
        'comparison/reference/canonical_program_supervisor_check.cpp',
        'tests/ti2_canonical_program_supervisor_test.cpp',
        'tests/ti2_canonical_work_transition_test.cpp',
        'tests/ti2_canonical_alternate_voice_test.cpp',
        'tests/ti2_canonical_pending_activation_test.cpp',
        'tests/ti2_canonical_cache_workspace_test.cpp',
        'tests/ti2_canonical_cache_resources_test.cpp',
        'tests/ti2_canonical_cache_service_test.cpp',
        'tests/allocation_probe.cpp',
        'tests/allocation_probe.hpp',
        'research/check_canonical_program_supervisor.py')]
    if component != 'program_supervisor':
        frozen += [root / ('comparison/reference/canonical_' + component + '_check.cpp'),
                   root / ('tests/ti2_canonical_' + native_component + '_test.cpp')]
    if args.cache_first_band:
        frozen += [root / 'comparison/reference/wave_cache_frame_check.cpp']
    frozen += sorted((root / 'include/virion').glob('*.hpp'))
    before = {str(p.relative_to(root)): sha256(p) for p in frozen}
    scope = ('Native joined ESAI/DAX audio section versus concrete original peripherals with explicit component counter histories, real frame words/callback/request order and one actual retained X-sync IRQ through RTI; not ordinary CPU timing, complete main loop, two-DSP board or automatic Engine streaming'
             if args.audio_peripherals else 'Native ESAI handler CPU bodies with declared concrete RX snapshots, actual ESAI/DAX TX capture, ordered peripheral writes and actual caller/RTI frame; not clock/event/IRQ admission or ordinary Engine activation'
             if args.esai_irq else 'Native53865/55257/55259/55253 load/clear/output composition with declared ESAI status samples and retained-peak interventions; not an SSI clock/IRQ owner, full main loop or ordinary Engine activation'
             if args.wait_epoch else 'Native552AF descriptor output epoch in ordinary unscaled56 mode with actual limited-transfer decision, nonlinear/double paths and ring addressing; not full main loop or ordinary Engine activation'
             if args.output_frame else 'Native staged550AA builder composition in declared caller/control fixtures with all eight actual source templates and code relocation, held IRQs and actual R7; not full main-loop or ordinary Engine activation'
             if args.program_builder else 'Native graph census/physical/global CPU bodies and four builder storage phases with actual canonical handlers/resources; not complete builder or ordinary Engine activation'
             if args.graph_storage else 'Native builder initialization and staged55222 release with actual DMA IRQs and complementary journal/manager CPU reclamation; not complete builder or ordinary Engine activation'
             if args.builder_release else 'Native builder workspace initialization/reset with actual high allocations and full CPU/RAM comparison; not complete builder or ordinary Engine activation'
             if args.builder_workspace else 'Native builder countdown/budget CPU prefixes through sharedRTS or selectedJMP boundary; not phase execution, complete550AA or ordinary Engine activation'
             if args.builder_budget else 'Native original two-buffer input-frame mixer and55435 descriptor with caller modifiers and actual retained resources/histories; not complete main-loop or ordinary Engine activation'
             if args.input_frame else 'Native cleanup CPU bodies and supervisor dispatch with small synchronous list frees, empty deferred chains and inactive DMA-control commands; not complete asynchronous ownership or Engine activation'
             if args.program_cleanup else 'Native retained-program tail, extra-work allocation/scheduling and joined physical initialization with actual caller SSH/LA, full physical P/X/Y and registers in declared ordinary-mode fixtures; not complete supervisor or Engine activation'
             if args.retained_tail else 'Native quality/profile/oscillator bodies and supervisor dispatch in declared ordinary-mode fixtures, full physical P/X/Y and registers with actual code-source words; not complete supervisor or Engine activation'
             if args.quality else 'Staged native5FBAB CPU/resource/FFT composition in declared ordinary-mode fixtures, full physical memory/registers, actual R7 observations and genuine DMA events; not ordinary Engine activation or complete control mapping'
             if args.cache_service else 'Uncut P53E34/P53E14 and E65 special audio dispatch, full physical RAM and register comparison; no full frame, ordinary streaming or hardware timing claim'
             if args.special_audio else 'Uncut P5CC42/P5CC9F source-buffer selection, ownership and copies, full physical RAM and register comparison; no full frame or hardware timing claim'
             if args.buffer_owner else 'Original P5FDFB/P5FDB1, joined P5FC2A preparation, restore-to-resource, entry/frame budget and aging through authentic continuations, full physical RAM and registers; not complete5FBAB or ordinary streaming'
             if args.cache_workspace else 'Uncut supervisor helpers including work transitions, linked graph allocation, alternate voice scheduling, pending activation and actual empty graphs; DE0body declared stop at53859 before tail, no full frame/dynamic node or async timing claim')
    report = dict(scope=scope, compiler_version=subprocess.check_output(['c++', '--version'], text=True),
                  source_sha256=before, runs=[], ubsan=args.ubsan)
    if args.partial_cache_reads:
        report['scope'] = ('Original and native cache and sampler on retained RAM after an authored one-frame budget '
                           'pause and resume, compared with uninterrupted decoding. No hardware deadline claim.')
    if args.active_fft_esai:
        report['scope'] = ('Real original ESAI deadline and X-sync IRQ during a prepared cache FFT, with a declared '
                           'component clock restart and independent clock-disabled content control.')
    if args.entry_fft_esai:
        report['scope'] = ('Original and native cache from frame entry through the last contiguous 64-point band. '
                           'Uses actual ESAI preludes and one X-sync IRQ, a declared '
                           'frame-entry restart and a separate clock-disabled control.')
    if args.cache_first_band:
        report['scope'] = ('Exact first-band cache RAM/register boundaries and interval timing on all four authored '
                           'geometries, followed by the full-frame comparison with audio clock disabled.')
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
            original_args = [seed]
            if args.partial_cache_reads:
                original_args.append('partial-cache-reads')
            if args.active_fft_esai:
                original_args.append('active-fft-esai')
            if args.entry_fft_esai:
                original_args.append('entry-fft-esai')
            if args.program_builder:
                from extract_source_bindings import recover
                resource, metadata = recover(memory)
                bindings = scratch / 'bindings'
                bindings.write_bytes(resource)
                report['source_binding_resource'] = metadata
                original_args.append(bindings)
            cpu = args.original_source / 'source/cpu/dsp56300/source'
            libs = args.original_build / 'dsp'
            libraries = [libs / p for p in ('dsp56kEmu/libdsp56kEmu.a',
                                            'dsp56kBase/libdsp56kBase.a', 'asmjit/libasmjit.a')]
            report['force_interpreter'] = args.force_interpreter
            if args.force_interpreter:
                provenance = args.original_build / 'provenance.json'
                report['reference_build_provenance_sha256'] = sha256(provenance)
                backend = json.loads(provenance.read_text())
                if not backend['source_stable']:
                    raise RuntimeError('Reference source changed during its build')
                if debugger and 'FORCE_INTERPRETER DSP56300_DEBUGGER=1' not in backend['mode_probe']['stdout']:
                    raise RuntimeError('Active FFT observer requires qualified debugger-on FORCE_INTERPRETER archives')
                for name, wanted in backend['source_sha256'].items():
                    if sha256(cpu / name) != wanted:
                        raise RuntimeError('Reference source/header differs from build provenance')
                recorded = backend['libraries_sha256']
                for library in libraries:
                    if sha256(library) != recorded[str(library.relative_to(args.original_build))]:
                        raise RuntimeError('Reference archive differs from interpreter build provenance')
            report['libraries_sha256'] = {str(p.relative_to(args.original_build)): sha256(p) for p in libraries}
            report['dependency_install'] = json.loads(importlib.metadata
                .distribution('freqheads-dsp-lab').read_text('direct_url.json'))
            flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
                     '-I' + str(root / 'include'), '-I' + str(get_include()),
                     '-isystem', '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1']
            flags += ['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=all'] if args.ubsan else ['-O2']
            if args.force_interpreter:
                flags += ['-DDSP56K_FORCE_INTERPRETER']
            original, native = scratch / 'original', scratch / 'native'
            original_sources = [root / ('comparison/reference/canonical_' + component + '_check.cpp')]
            if args.cache_first_band:
                original_sources = [root / 'comparison/reference/wave_cache_frame_check.cpp']
            if args.cache_service or args.retained_tail or args.builder_release or args.graph_storage or args.program_builder or args.output_frame or args.wait_epoch or args.esai_irq:
                original_sources.append(root / 'tests/allocation_probe.cpp')
            commands = [
                ('original-build', ['c++', *flags, '-DDSP56300_DEBUGGER=' + str(int(debugger)), '-DASMJIT_STATIC',
                                    '-isystem', cpu, '-isystem', cpu / 'asmjit/src',
                                    *original_sources,
                                    *libraries, '-lpthread', '-o', original]),
                ('original', [original, *original_args]),
                ('native-build', ['c++', *flags, root / ('tests/ti2_canonical_' + native_component + '_test.cpp'),
                                  root / 'tests/allocation_probe.cpp', '-o', native]),
                ('native', [native])]
            if component == 'program_supervisor':
                work = scratch / 'native-work-transition'
                commands += [
                    ('native-work-build', ['c++', *flags, root / 'tests/ti2_canonical_work_transition_test.cpp',
                                           root / 'tests/allocation_probe.cpp', '-o', work]),
                    ('native-work', [work])]
                alternate = scratch / 'native-alternate-voice'
                commands += [
                    ('native-alternate-build', ['c++', *flags, root / 'tests/ti2_canonical_alternate_voice_test.cpp',
                                                root / 'tests/allocation_probe.cpp', '-o', alternate]),
                    ('native-alternate', [alternate])]
                pending = scratch / 'native-pending-activation'
                commands += [
                    ('native-pending-build', ['c++', *flags, root / 'tests/ti2_canonical_pending_activation_test.cpp',
                                              root / 'tests/allocation_probe.cpp', '-o', pending]),
                    ('native-pending', [pending])]
                cache = scratch / 'native-cache-workspace'
                commands += [
                    ('native-cache-build', ['c++', *flags, root / 'tests/ti2_canonical_cache_workspace_test.cpp',
                                            root / 'tests/allocation_probe.cpp', '-o', cache]),
                    ('native-cache', [cache])]
                for suffix in ('resources', 'service'):
                    executable = scratch / ('native-cache-' + suffix)
                    commands += [
                        ('native-cache-' + suffix + '-build', ['c++', *flags,
                         root / ('tests/ti2_canonical_cache_' + suffix + '_test.cpp'),
                         root / 'tests/allocation_probe.cpp', '-o', executable]),
                        ('native-cache-' + suffix, [executable])]
            for name, command in commands:
                timeout = 1200 if args.cache_service and name == 'original' else 600
                result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=timeout)
                report['runs'].append(dict(name=name, command=list(map(str, command)),
                                           exit=result.returncode, stdout=result.stdout, stderr=result.stderr))
                print(name, result.returncode, result.stdout[-2000:], result.stderr[-2000:], flush=True)
                if result.returncode or result.stderr:
                    raise RuntimeError(name + ' failed')
                if name == 'original':
                    log = scratch / 'original.log'
                    log.write_text(result.stdout + result.stderr)
                    report['reference_diagnostics'] = diagnostics.check_reference_log(log)
                    # The joined audio cohort deliberately constructs sixteen
                    # independent original devices, one per fixture. Every
                    # construction must report its genuine MMU mapping.
                    expected_mmu_mappings = 16 if args.audio_peripherals else 1
                    if result.stdout.count('MMU based DSP memory setup successful') != expected_mmu_mappings or 'fallback' in result.stdout.lower() or 'set_m@' in result.stdout or 'Configured multiple' in result.stdout:
                        raise RuntimeError('Genuine MMU mapping required')
                    report['reference_mmu_mappings'] = expected_mmu_mappings
            report['source_stable'] = before == {str(p.relative_to(root)): sha256(p) for p in frozen}
            if not report['source_stable']:
                raise RuntimeError('Source changed')
    finally:
        report['scratch_removed'] = not scratch.exists()
        args.output.parent.mkdir(parents=True, exist_ok=True)
        write_json(args.output, report)


if __name__ == '__main__':
    main()
