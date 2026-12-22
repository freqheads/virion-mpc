#!/usr/bin/env python3
"""Compare Virion's CPU changes with an explicit local reference revision.

DSP Lab owns source export, compilation, raw-byte comparison and cleanup.
The optional resource JSON uses the same named, hashed assets as Virion's
comparison campaigns; the inventory is id<TAB>canonical-preset-path, 256 rows.
No fitting, retained audio or performance measurements are performed here.
"""
import argparse
import json
from pathlib import Path
import platform
import subprocess

from dsp_lab.cpp import compare_git_revision, get_include
from dsp_lab.provenance import sha256, write_json

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', required=True)
    parser.add_argument('--resources', type=Path)
    parser.add_argument('--inventory', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--compiler', default='c++')
    args = parser.parse_args()
    if bool(args.resources) != bool(args.inventory):
        parser.error('--resources and --inventory are required together')
    flags = ['-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic']
    if platform.system() == 'Darwin':
        sdk = Path(subprocess.check_output(['xcrun', '--show-sdk-path'], text=True).strip())
        flags += ['-isystem', str(sdk / 'usr/include/c++/v1')]
    contexts = [('authored', [])]
    report = dict(objective='Exact unfitted same-platform CPU preservation', comparisons=[])
    if args.resources:
        resources = json.loads(args.resources.read_text())
        arguments = []
        for key in ('arp', 'wavetable', 'classic', 'envelope', 'filter', 'ti2_waves', 'oscillator'):
            row = resources[key]
            if sha256(row['path']) != row['sha256']:
                raise ValueError('Changed resource: ' + key)
            arguments.append(row['path'])
        arguments.append(str(args.inventory.resolve()))
        contexts.append(('actual256', arguments))
        report.update(resources_sha256=sha256(args.resources), inventory_sha256=sha256(args.inventory))
    for fp in ('compiler-default', 'off'):
        for context, arguments in contexts:
            comparison = compare_git_revision(
                ROOT / 'tests/efficiency_preservation_probe.cpp', ROOT, args.reference,
                source_paths=('include', 'scripts/patch_files.hpp'),
                include_subdirs=('include', 'scripts'), extra_includes=(get_include(),),
                compiler=args.compiler,
                flags=flags + ([] if fp == 'compiler-default' else ['-ffp-contract=off']),
                arguments=arguments, timeout=360)
            report['comparisons'].append(dict(fp=fp, context=context, comparison=comparison))
            write_json(args.output, report)
            print(fp, context, 'PASS' if comparison['equal'] else 'FAIL',
                  comparison['variants'][0]['bytes'], flush=True)
            if not comparison['equal']:
                return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
