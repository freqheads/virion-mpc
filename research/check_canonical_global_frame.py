#!/usr/bin/env python3
"""Check native TI2 global frame preparation through pre-serial PC5633F."""
import argparse
import sys
import importlib.metadata
import json
import shutil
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
    parser.add_argument('--asan', action='store_true', help='Also run the native contract with AddressSanitizer')
    parser.add_argument('--force-interpreter', action='store_true', required=True)
    boundary = parser.add_mutually_exclusive_group()
    boundary.add_argument('--tape-saturation', action='store_true', help='Check Tape saturation control and processing on original and copied bodies')
    boundary.add_argument('--tape-color', action='store_true', help='Check Tape Color resonance on original and copied bodies')
    boundary.add_argument('--tape-color-coefficients', action='store_true', help='Check Tape Color coefficient driver and exact P5960E callback')
    boundary.add_argument('--tape-biquad', action='store_true', help='Check full-State ordinary biquad on original and copied bodies')
    boundary.add_argument('--tape-branch', action='store_true', help='Native P54DF3 relative threaded branch and copied code')
    boundary.add_argument('--tape-resonance', action='store_true', help='Native Tape P5ABDA resonance current-memory and copied graph contracts')
    boundary.add_argument('--tape-bandpass-coefficients', action='store_true', help='Native P595BD with Tape bandpass callback or genuine direct continuation')
    boundary.add_argument('--tape-color-filter', action='store_true', help='Native P596A1 color-filter vector register/history and copied graph contracts')
    boundary.add_argument('--tape-saturation-audio', action='store_true', help='Check native Tape saturation vector pipeline, conditional prescale and copied graph dispatch')
    boundary.add_argument('--tape-switch', action='store_true', help='Check native Tape retained switching and copied registry contracts')
    boundary.add_argument('--tape-saturation-controls', action='store_true', help='Check native Tape saturation controls with maintained P143 reuse')
    boundary.add_argument('--tape-gates', action='store_true', help='Check native Tape activity/skip/quiet nodes and copied-code registry contracts')
    boundary.add_argument('--tape-arithmetic', action='store_true', help='Check native Tape arithmetic/shift/bypass nodes and copied-code registry contracts')
    boundary.add_argument('--tape-scalars', action='store_true', help='Check native Tape scalar nodes, copied-code registry and native rollback/stack contracts')
    boundary.add_argument('--delay-construction', action='store_true', help='Check native delay allocation, clear, writer, fractional reader and capacity/clock/ratio nodes')
    boundary.add_argument('--source-clock-prefix', action='store_true',
                          help='Check the preceding P53840 through pre-global P5384B boundary')
    boundary.add_argument('--host-packet', action='store_true',
                          help='Check the packed P52275 host Single-preset descriptor and body')
    boundary.add_argument('--hdi08', action='store_true',
                          help='Check the stock X HDI08 register transactions and paced IRQ requests')
    boundary.add_argument('--hdi-interrupt', action='store_true',
                          help='Check stock HDI requests through the untouched RX60/TX62 bodies and RTI')
    boundary.add_argument('--board-prelude', action='store_true',
                          help='Check original combined stock board deadlines and IRQ ordering')
    boundary.add_argument('--joined-clock', action='store_true',
                          help='Check P53840 through P5633F with the real global call on the stack')
    boundary.add_argument('--post-serial-bridge', action='store_true',
                          help='Check the genuine post-serial return through pre-voice P0DE0')
    boundary.add_argument('--post-cache-bridge', action='store_true',
                          help='Check genuine cache return through the retained-program tail')
    boundary.add_argument('--wait-esai', action='store_true',
                          help='Check original P5525D wait, actual ESAI clocks and physical TX words')
    boundary.add_argument('--source-midi-frame', action='store_true', help='Native source-clock prefix with retained queued notes')
    boundary.add_argument('--source-midi-controls', action='store_true', help='Native source-clock prefix with retained queued controllers')
    boundary.add_argument('--joined-midi-clock', action='store_true', help='Native MIDI-aware source prefix and global frame')
    parser.add_argument('--host-packet-bank', type=Path, help='Local MIDI/SysEx bank for an authored Single replay')
    parser.add_argument('--host-packet-program', action='append', type=int, default=[],
                        help='Zero-based bank entry for the authored replay, may be supplied more than once')
    parser.add_argument('--host-packet-controls', action='store_true',
                        help='Run the synthetic packet controls before the authored programs')
    parser.add_argument('--host-packet-forced', action='store_true',
                        help='Replay the authored Single to the genuine 0x40 edit-buffer target')
    parser.add_argument('--host-packet-version', action='append', type=int, choices=range(13),
                        help='Derive a migration fixture by replacing only byte 0 of the validated v12 Single')
    args = parser.parse_args()
    if (args.host_packet_bank is not None or args.host_packet_program) and (
            not args.host_packet or args.host_packet_bank is None or not args.host_packet_program or
            any(index < 0 for index in args.host_packet_program)):
        parser.error('Authored replay needs --host-packet, --host-packet-bank and a nonnegative --host-packet-program')
    if args.host_packet_forced and not args.host_packet_program:
        parser.error('Forced edit-buffer replay requires an authored program')
    if args.host_packet_version and not args.host_packet_program:
        parser.error('Single migration replay requires an authored program')
    if args.output.exists():
        raise RuntimeError('Use a fresh receipt')
    root = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(root / 'research'))
    spec = importlib.util.spec_from_file_location('virion_reference_diagnostics', root / 'comparison/reference_diagnostics.py')
    diagnostics = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(diagnostics)
    comparison = ('tape_branch' if args.tape_branch else
                  'tape_resonance' if args.tape_resonance else
                  'tape_color_coefficients' if args.tape_bandpass_coefficients else
                  'tape_color_filter' if args.tape_color_filter else
                  'tape_saturation_audio' if args.tape_saturation_audio else
                  'tape_switch' if args.tape_switch else
                  'tape_saturation_controls' if args.tape_saturation_controls else
                  'tape_gates' if args.tape_gates else
                  'tape_arithmetic' if args.tape_arithmetic else
                  'tape_scalars' if args.tape_scalars or args.tape_saturation or args.tape_color or args.tape_color_coefficients or args.tape_biquad else
                  'delay_construction' if args.delay_construction else
                  'source_midi_frame' if args.source_midi_frame else
                  'source_midi_controls' if args.source_midi_controls else
                  'source_midi_global_frame' if args.joined_midi_clock else
                  'wait_esai' if args.wait_esai else
                  'board_prelude' if args.board_prelude else
                  'hdi08' if args.hdi08 else
                  'hdi_interrupt' if args.hdi_interrupt else
                  'host_packet' if args.host_packet else
                  'post_cache_frame' if args.post_cache_bridge else
                  'post_serial_frame' if args.post_serial_bridge else
                  'pre_serial_frame' if args.joined_clock else
                  'source_clock_frame' if args.source_clock_prefix else 'global_frame')
    reference_comparison = 'global_frame' if args.joined_clock else comparison
    reference_source = Path(f'comparison/reference/canonical_{reference_comparison}_check.cpp')
    native_source = None if args.wait_esai or args.host_packet or args.hdi08 or args.board_prelude else Path(f'tests/ti2_canonical_{comparison}_test.cpp')
    if args.tape_branch or args.tape_resonance or args.tape_bandpass_coefficients or args.tape_color_filter:
        native_source = Path('tests/ti2_canonical_tape_color_test.cpp') if args.tape_color_filter else None
    elif args.source_midi_controls:
        native_source = Path('tests/ti2_canonical_source_midi_frame_test.cpp')
    elif args.joined_midi_clock:
        native_source = Path('tests/ti2_canonical_source_midi_pre_serial_test.cpp')
    global_dependencies = Path('comparison/reference/canonical_global_reset_dependencies.hpp')
    scope = {
        'tape_branch': 'Native P54DF3 relative threaded branch, independent original/copied RAM/registers and graph dispatch, not ordinary playback',
        'tape_resonance': 'Native Tape P5ABDA resonance, independent original/copied RAM/registers and native graph/rollback contracts, not ordinary playback',
        'tape_color_coefficients': 'Native P595BD with Tape bandpass callback or direct continuation, independent original/copied RAM/registers and native graph/rollback contracts, not general callbacks or ordinary playback',
        'tape_color_filter': 'Native P596A1 vector full register/history processing, independent original/copied RAM/registers and native graph/rollback contracts, not ordinary playback',
        'tape_saturation_audio': 'Native Tape saturation vector pipeline and conditional prescale; original/copy independent RAM/registers, graph dispatch and native rollback/stack contracts, not ordinary playback',
        'tape_switch': 'Native Tape retained switch, original/copy independent RAM/registers, actual branch witnesses and native registry contracts, not ordinary playback',
        'tape_saturation_controls': 'Native Tape saturation controls with maintained P143 reuse, original/copy RAM/registers and native registry contracts, not ordinary playback',
        'tape_gates': 'Native Tape activity/skip/quiet nodes; original/copy independent RAM/registers and native registry contracts, not ordinary playback',
        'tape_arithmetic': 'Native Tape arithmetic/rounding/shift/bypass nodes; original/copy independent RAM/registers and native registry contracts, not ordinary playback',
        'tape_scalars': 'Native Tape lookup/coefficient/raw48 smoothing/phase RNG/oscillator/rate nodes; original/copy independent RAM/registers and native registry contracts, not ordinary playback',
        'delay_construction': 'Native delay allocation, clear, writer, fractional reader and capacity/clock/ratio nodes; original/copy RAM and register checks under controlled contexts, no ordinary playback claim',
        'source_midi_frame': 'Native P53840..P5384B with active retained notes,67 stride31 scenes x3retained visits; no IRQ timing or ordinary playback claim',
        'source_midi_controls': 'Native P53840..P5384B with active retained controllers,115 queued stride7 scenes x3visits; no IRQ timing or ordinary playback claim',
        'source_midi_global_frame': 'Native MIDI-aware P53840..P5633F join,132 original joined-clock scenes x3visits; active queued notes/controllers are separate cohorts; no serial completion or ordinary playback claim',
        'source_clock_frame': 'Native source clock frame through pre-global P5384B, no host playback',
        'host_packet': 'Actual P52275 packed host Single activation, migration, reply and receiver replay',
        'hdi08': 'Original 56362 HDI08 registers, bounded FIFO, and paced vector 60/62 publication',
        'hdi_interrupt': 'Live stock HDI request generation, RX60/TX62 dispatch and authentic RTI',
        'board_prelude': 'Original joint ESAI, DAX, HDI, timer and resource DMA prelude and IRQ publication',
        'global_frame': 'Native global frame preparation through genuine pre-serial PC5633F, no host playback',
        'pre_serial_frame': 'Native joined source clock and global frame P53840 through pre-serial P5633F, no host playback',
        'post_serial_frame': 'Native post-serial frame P5384D through pre-voice P0DE0, no host playback',
        'post_cache_frame': 'Native post-cache frame P5385B through pre-output P5385F, no host playback',
        'wait_esai': 'Native P5200A wait using real serial prelude, IRQs and physical ring-to-TX words',
    }[comparison]
    if args.tape_saturation:
        scope = 'Native Tape saturation control/audio, original/copy registers, RAM, pre-pass and physical aliases'
    if args.tape_color:
        scope = 'Native Tape Color resonance, original/copy registers, RAM and control aliases'
    if args.tape_color_coefficients:
        scope = 'Native Tape Color coefficient driver and P5960E callback, original/copy registers and RAM'
    if args.tape_biquad:
        scope = 'Native full-State ordinary biquad using the existing audio kernel, original/copy registers and RAM'
    report=dict(scope=scope,runs=[],ubsan=args.ubsan,native_asan=args.asan,
                driver_sha256=sha256(Path(__file__).resolve()))
    scratch=None
    try:
        with audio_workspace() as scratch:
            # Compile both sides from one frozen tree while independent frame
            # owners work in the shared checkout.
            source_root = scratch/'source'
            shutil.copytree(root/'include',source_root/'include')
            sources = [reference_source, Path('tests/allocation_probe.cpp'),
                       Path('tests/allocation_probe.hpp')]
            if native_source:
                sources.append(native_source)
            if reference_comparison in ('global_frame','source_midi_global_frame'):
                sources.append(global_dependencies)
            for file in sources:
                target=source_root/file
                target.parent.mkdir(parents=True,exist_ok=True)
                shutil.copyfile(root/file,target)
            before={str(p.relative_to(source_root)):sha256(p)
                    for p in sorted(source_root.rglob('*')) if p.is_file()}
            report['source_sha256']=before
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
            authored = []
            if args.host_packet_bank is not None:
                sys.path.insert(0, str(root / 'comparison'))
                from bank import decode_single, messages
                bank = args.host_packet_bank.resolve()
                raw = bank.read_bytes()
                messages_from_bank = list(messages(bank.name, raw))
                report['authored_presets'] = []
                report['authored_bank_sha256'] = sha256(bank)
                report['authored_forced_edit_buffer'] = args.host_packet_forced
                for index in args.host_packet_program:
                    if index >= len(messages_from_bank):
                        raise RuntimeError('Authored preset index is outside the bank')
                    name, payload = decode_single(messages_from_bank[index])
                    if payload[0] > 12:
                        raise RuntimeError('Authored replay requires a Single version no higher than 12')
                    if args.host_packet_version and payload[0] != 12:
                        raise RuntimeError('Derived migration fixtures require a version-12 Single')
                    for version in args.host_packet_version or [payload[0]]:
                        packed = scratch/f'authored-preset-{index}-v{version}'
                        packed.write_bytes(bytes([version]) + bytes(payload[1:]))
                        report['authored_presets'].append(dict(bank=str(bank), program=index, name=name,
                                                              source_version=payload[0], version=version,
                                                              payload_sha256=sha256(packed)))
                        authored.append(packed)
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
                backend = json.loads(provenance.read_text())
                if not backend['source_stable']:
                    raise RuntimeError('Reference source changed during its build')
                report['reference_source_sha256'] = backend['source_sha256']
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
            if args.hdi_interrupt:
                pin = 'a5805e7b7645f9d62a6ecd4030991bab52bf9edf'
                if report['dependency_install'].get('vcs_info', {}).get('commit_id') != pin:
                    raise RuntimeError('Pinned DSP Lab required for the stock HDI interrupt cohort')
                if backend['mode_probe']['stdout'] != 'PASS g_useJIT=false FORCE_INTERPRETER\n':
                    raise RuntimeError('Authenticated full-interpreter mode required for the stock HDI interrupt cohort')
            flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic',
                     '-I' + str(source_root / 'include'), '-I' + str(source_root / 'tests'), '-I' + str(get_include()),
                     '-isystem', '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1']
            flags += ['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=all'] if args.ubsan else ['-O2']
            if args.force_interpreter:
                flags += ['-DDSP56K_FORCE_INTERPRETER']
            native_flags=[*flags,'-fsanitize=address'] if args.asan else flags
            original,native = scratch/'original',scratch/'native'
            commands = [
                ('original-build', ['c++', *(native_flags if args.tape_branch or args.tape_resonance or args.tape_bandpass_coefficients or args.tape_color_filter or args.tape_saturation_audio or args.tape_switch or args.tape_saturation_controls or args.tape_gates or args.tape_arithmetic or args.tape_scalars or args.tape_saturation or args.tape_color or args.tape_color_coefficients or args.tape_biquad or args.delay_construction or args.wait_esai or args.board_prelude else flags),
                                    '-DDSP56300_DEBUGGER=0', '-DASMJIT_STATIC',
                                    '-isystem', cpu, '-isystem', cpu / 'asmjit/src',
                                    source_root/reference_source,
                                    *([source_root/'tests/allocation_probe.cpp'] if args.wait_esai else []),
                                    *libraries, '-lpthread', '-o', original]),
            ]
            if not authored or args.host_packet_controls:
                arguments = [] if args.hdi08 else [seed, *(['--joined-clock'] if args.joined_clock or args.joined_midi_clock else [])]
                if args.tape_saturation:
                    arguments.append('--saturation')
                if args.tape_color:
                    arguments.append('--color')
                if args.tape_color_coefficients:
                    arguments.append('--color-coefficients')
                if args.tape_biquad:
                    arguments.append('--biquad')
                commands.append(('original', [original, *arguments]))
            forced_mode = ['--forced-edit-buffer'] if args.host_packet_forced else []
            commands += [('authored-original', [original, seed, program, *forced_mode]) for program in authored]
            if native_source:
                commands += [
                    ('native-build', ['c++', *native_flags, source_root/native_source,
                                      source_root/'tests/allocation_probe.cpp','-o',native]),
                    ('native', [native])
                ]
            for name, command in commands:
                result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=1200 if args.tape_saturation_audio else 600)
                report['runs'].append(dict(name=name, command=list(map(str, command)),
                                           exit=result.returncode, stdout=result.stdout, stderr=result.stderr))
                print(name, result.returncode, result.stdout[-2000:], result.stderr[-2000:], flush=True)
                if result.returncode or result.stderr:
                    raise RuntimeError(name + ' failed')
                if name in ('original', 'authored-original'):
                    log = scratch / 'original.log'
                    log.write_text(result.stdout + result.stderr)
                    observed = diagnostics.check_reference_log(log)
                    if name == 'authored-original':
                        report.setdefault('authored_reference_diagnostics', []).append(observed)
                    else:
                        report['reference_diagnostics'] = observed
                    expected_mmu = {'wait_esai': 6, 'board_prelude': 2, 'hdi_interrupt': 40}.get(comparison, 1)
                    mmu = result.stdout.count('MMU based DSP memory setup successful')
                    if mmu != expected_mmu or 'fallback' in result.stdout.lower() or 'set_m@' in result.stdout or 'Configured multiple' in result.stdout:
                        raise RuntimeError('Genuine MMU mapping required')
                    if args.hdi_interrupt:
                        observed['mmu_mappings'] = mmu
            report['reference_source_stable'] = all(
                sha256(cpu / name) == wanted for name, wanted in backend['source_sha256'].items())
            report['reference_build_stable'] = (
                sha256(cache) == report['reference_cmake_sha256'] and
                sha256(provenance) == report['reference_build_provenance_sha256'] and
                all(sha256(p) == report['libraries_sha256'][str(p.relative_to(args.original_build))]
                    for p in libraries))
            if not report['reference_source_stable'] or not report['reference_build_stable']:
                raise RuntimeError('Reference changed during the comparison')
            report['source_stable'] = all(sha256(source_root/name)==digest for name,digest in before.items())
            if not report['source_stable']:
                raise RuntimeError('Source changed')
    finally:
        report['scratch_removed'] = scratch is None or not scratch.exists()
        args.output.parent.mkdir(parents=True, exist_ok=True)
        write_json(args.output, report)


if __name__ == '__main__':
    main()
