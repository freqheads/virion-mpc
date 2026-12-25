#!/usr/bin/env python3
"""Compare unmodified stereo PCM with the frozen engine before pan memoization."""
import argparse
import subprocess
from pathlib import Path
from dsp_lab.cpp import compare_git_revision, get_include
from dsp_lab.provenance import write_json

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = 'e0e1f40265acdbc54b68ea750759ecac7f18894d'

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--compiler', default='c++')
    args = parser.parse_args()
    flags = ['-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic']
    import platform
    if platform.system() == 'Darwin':
        sdk = subprocess.check_output(['xcrun', '--show-sdk-path'], text=True).strip()
        flags += ['-isystem', str(Path(sdk) / 'usr/include/c++/v1')]
    try:
        report = compare_git_revision(ROOT / 'tests/unison_pan_probe.cpp', ROOT, REFERENCE,
            extra_includes=[get_include()], compiler=args.compiler, flags=flags, timeout=240)
    except subprocess.CalledProcessError as error:
        stderr = error.stderr
        if isinstance(stderr, bytes):
            stderr = stderr.decode('utf-8', errors='replace')
        write_json(args.output.resolve(), {'equal': False, 'error': str(error), 'stderr': stderr})
        print(stderr)
        return 1
    write_json(args.output.resolve(), report)
    print('PASS' if report['equal'] else 'FAIL', report['variants'][0]['bytes'], 'bytes')
    return 0 if report['equal'] else 1

if __name__ == '__main__':
    raise SystemExit(main())
