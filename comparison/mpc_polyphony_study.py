#!/usr/bin/env python3
"""Virion's prospective 256-program SDK note/buffer screen.

This adapter selects the instrument-specific cells. DSP Lab owns temporary
workspaces, provenance, clock statistics and absolute callback pacing. The
compiled host creates a fresh real VST instance for each cell; no media is kept.
"""
import argparse
import itertools
import json
import os
import platform
import subprocess
from pathlib import Path

from dsp_lab.provenance import bundle_hashes, sha256, toolchain, write_json
from dsp_lab.workspace import audio_workspace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--build-metadata', type=Path,
                        help='frozen compiler argv, binary and external-header hashes; required for paced observations')
    parser.add_argument('--content', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--programs', default=','.join(map(str, range(256))))
    parser.add_argument('--notes', default='1,4,8,16')
    parser.add_argument('--blocks', default='32,128')
    parser.add_argument('--frames', type=int, default=22050)
    parser.add_argument('--worker', type=int, choices=(0, 1), default=1)
    parser.add_argument('--adaptive', type=int, choices=(0, 1), default=1)
    parser.add_argument('--paced', type=int, choices=(0, 1), default=1)
    parser.add_argument('--instrumented', type=int, choices=(0, 1), default=1)
    parser.add_argument('--label', required=True)
    args = parser.parse_args()
    binary = args.binary.resolve(strict=True)
    content = args.content.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    build = json.loads(args.build_metadata.read_text()) if args.build_metadata else None
    if args.paced and build is None:
        raise ValueError('Paced measurements require frozen build metadata')
    if build and build['binary_sha256'] != sha256(binary):
        raise ValueError('Binary does not match its build receipt')
    programs = [int(value) for value in args.programs.split(',')]
    notes = [int(value) for value in args.notes.split(',')]
    blocks = [int(value) for value in args.blocks.split(',')]
    if (not programs or len(set(programs)) != len(programs)
            or any(not 0 <= value < 256 for value in programs)
            or not notes or any(not 1 <= value <= 16 for value in notes)
            or not blocks or any(not 1 <= value <= 512 for value in blocks)
            or not 4410 <= args.frames <= 44100 * 60):
        raise ValueError('Invalid Virion screen cells')
    cells = list(itertools.product(programs, notes, blocks))
    root = Path(__file__).resolve().parents[1]
    sources = sorted((root / 'include/virion').glob('*.hpp'))
    sources += sorted((root / 'mpc/Virion/src').glob('*.hpp'))
    sources += [root / 'mpc/Virion/src/Virion.cpp',
                root / 'comparison/mpc_polyphony_study.cpp', Path(__file__).resolve()]
    manifest = dict(schema=1, label=args.label, purpose='short desktop SDK buffer screen',
        source_commit=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
        source_status=subprocess.check_output(['git', 'status', '--porcelain'], cwd=root, text=True),
        platform=platform.platform(), machine=platform.machine(), tools=toolchain(),
        binary_sha256=sha256(binary), build=build,
        content_sha256={name: digest for name, digest in bundle_hashes(content).items()
                        if not name.endswith('.profile')},
        omitted_profiles=sorted(path.name for path in content.glob('*.profile')),
        source_sha256={str(path.relative_to(root)): sha256(path) for path in sources},
        runtime_pin=(root / 'requirements-dsp-lab.txt').read_text(),
        arguments={key: str(value) if isinstance(value, Path) else value for key, value in vars(args).items()},
        cells=[dict(program=p, requested_notes=n, block=b) for p, n, b in cells],
        scope=dict(rate=44100, tempo=120, fresh_instance=True, unchanged_preset_unison=True,
            unchanged_key_mode_and_arp=True, final_latency_drain=True,
            wait_between_paced_callbacks=False, boundary_sampled_note_counts=True,
            audio_kept=False, device_or_MPC_buffer_claim=False),
        interpretation=[
            'Requested keys, admitted polyphonic notes and Unison synthesis voices are separate.',
            'Start lateness greater than zero is not alone a buffer failure.',
            'Callback execution, callback CPU budget, scheduled deadline and missing worker output are separate.',
            'Natural silence and zero_blocks are not a dropout oracle.',
            'Observer phase labels use callback start; boundary-straddling callbacks can span phases.',
            'Process interval clocks exclude final quiescence; observer JSON interval also includes calibration/grace.',
            'Whole-process CPU includes the worker, visual worker, host and diagnostics.',
            'Request-boundary note peaks can miss a shorter intra-request peak.',
            'A short desktop observation is not a guarantee for other runs or MPC hardware.'
        ])
    write_json(output / 'manifest.json', manifest)
    counts = dict(cells=len(cells), completed=0, invalid=0, missing_worker_output=0,
                  callback_wall_overrun=0, callback_cpu_overrun=0, scheduled_deadline_overrun=0)
    with audio_workspace() as scratch, (output / 'rows.ndjson').open('w') as rows:
        destination = scratch / 'Content'
        destination.mkdir()
        for resource in content.iterdir():
            # Previous release's host-count and path profiles cannot describe
            # the current append-only schema. The banks/resources stay exact.
            if resource.suffix != '.profile':
                (destination / resource.name).symlink_to(resource, target_is_directory=resource.is_dir())
        environment = dict(os.environ, MPC_PLUGIN_FOLDER=str(scratch))
        environment.pop('VIRION_SYNC_HOST_TEST', None)
        for ordinal, (program, requested, block) in enumerate(cells):
            command = [str(binary), str(program), str(requested), str(block), str(args.frames),
                       str(args.worker), str(args.adaptive), str(args.paced), str(args.instrumented)]
            completed = subprocess.run(command, env=environment, text=True,
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
            if completed.returncode:
                row = dict(ordinal=ordinal, program=program, requested_notes=requested,
                           block=block, invalid=True, exit=completed.returncode,
                           stdout=completed.stdout, stderr=completed.stderr)
                counts['invalid'] += 1
            else:
                row = json.loads(completed.stdout)
                row.update(ordinal=ordinal, invalid=False)
                failures = []
                if row['readback_program'] != program or row['submitted'] != row['completed']:
                    failures.append('program readback/quiescent completion')
                if row['expected_frames'] != row['delivered_frames'] + row['missing_frames']:
                    failures.append('delivery partition')
                if (row['worker'], row['adaptive'], row['paced'], row['instrumented'],
                    row['requested_notes'], row['block'], row['rate'], row['frames']) != (
                    args.worker, args.adaptive, args.paced, args.instrumented,
                    requested, block, 44100, args.frames):
                    failures.append('requested recipe readback')
                callback = [entry for entry in row['observer']['rows']
                            if entry['role'] == 'audio_callback']
                if args.instrumented and (not callback or any(
                    entry['cpu_valid_samples'] != entry['samples'] or
                    entry['wall_valid_samples'] != entry['samples'] for entry in callback)):
                    failures.append('callback clock coverage')
                if failures:
                    row.update(invalid=True, contract_failures=failures)
                    counts['invalid'] += 1
                else:
                    counts['completed'] += 1
                    counts['missing_worker_output'] += bool(row['missing_frames'])
                    counts['callback_wall_overrun'] += any(entry['wall_deadline_overruns'] for entry in callback)
                    counts['callback_cpu_overrun'] += any(entry['cpu_budget_overruns'] for entry in callback)
                    counts['scheduled_deadline_overrun'] += bool(row['scheduled_exits_after_deadline'])
            rows.write(json.dumps(row, separators=(',', ':')) + '\n')
            rows.flush()
            if ordinal % 32 == 31:
                print(f"{ordinal + 1}/{len(cells)}", flush=True)
    write_json(output / 'completion.json', counts)
    print(json.dumps(counts), flush=True)
    return bool(counts['invalid'])


if __name__ == '__main__':
    raise SystemExit(main())
