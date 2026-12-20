#!/usr/bin/env python3
"""Extend a private v7 resource with scoped native classic/pitch coefficients.

Inputs are authorized, matching 48-kHz X/Y runtime snapshots from the documented
classic profile. This does not extract a firmware image or establish that the
captured profile applies to every renderer, sample rate, or dynamic control.
Payload and provenance outputs should stay in private/ or another ignored folder.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct


def snapshot(path):
    data = path.read_bytes()
    if len(data) != 0x400000:
        raise ValueError('Expected a 1M-word LEu32 runtime snapshot')
    values = struct.unpack('<1048576I', data)
    # The core addresses use signed 24-bit payloads in 32-bit storage slots.
    if any(value > 0xffffff for value in values):
        raise ValueError('Snapshot contains words outside the 24-bit payload')
    return [value - 0x1000000 if value & 0x800000 else value for value in values]


def extend(base, x, y, version):
    text = base.read_text()
    if text.split()[:2] != ['VirionOscillatorTables', '7']:
        raise ValueError('Expected an unmodified version-7 base resource')
    if version not in (8, 9):
        raise ValueError('Supported extensions are versions 8 and 9')
    if y[0x18] != 128 or y[0x1a] != 7:
        raise ValueError('Unrecognized oscillator runtime constants')
    tokens = text.split()
    if tokens[2:4] != ['rate', '48000'] or y[0x43] != int(tokens[4]):
        raise ValueError('Base and runtime rate profiles differ')
    sections = [
        ('classicPitchPowers', y[0x469e0:0x46a04]),
        ('classicPitchShape', y[0x46a04:0x46a45]),
        ('classicNoteScale', y[0x46aa7:0x46aae]),
        ('classicFMcurve', y[0x46ab7:0x46abc]),
        ('classicProfile', [x[i] for i in (0x484b7, 0x48159, 0x4815b, 0x48167)]),
    ]
    if version == 9:
        sections += [
            ('classicCoarseTune', y[0x59280:0x5928c]),
            ('phaseAllocation', x[0x48490:0x484a0]),
            ('noteScaleExtended', y[0x46aa5:0x46ab1]),
            ('fineDetuneCurve', y[0x46a7f:0x46a88]),
            ('advancedPitchOffset', [x[0x1e70]]),
        ]
    text = text.replace('VirionOscillatorTables 7', f'VirionOscillatorTables {version}', 1)
    return text.rstrip() + '\n' + ''.join(
        name + ' ' + ' '.join(map(str, values)) + '\n' for name, values in sections)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('x_snapshot', type=Path)
    parser.add_argument('y_snapshot', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--version', type=int, choices=(8, 9), default=9)
    parser.add_argument('--manifest', type=Path, help='Optional private provenance JSON')
    args = parser.parse_args()
    inputs = (args.base, args.x_snapshot, args.y_snapshot)
    outputs = [args.output] + ([args.manifest] if args.manifest else [])
    resolved = [p.resolve() for p in outputs]
    if len(set(resolved)) != len(resolved) or any(p.resolve() in resolved for p in inputs):
        raise ValueError('Outputs must not overwrite inputs or one another')
    output = extend(args.base, snapshot(args.x_snapshot), snapshot(args.y_snapshot), args.version)
    args.output.write_text(output)
    if args.manifest:
        digest = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
        args.manifest.write_text(json.dumps({
            'format': 1, 'resource_version': args.version,
            'scope': 'captured 48-kHz classic/pitch profile, not all-renderer equivalence',
            'inputs_sha256': {str(p): digest(p) for p in inputs},
            'output_sha256': digest(args.output),
        }, indent=2) + '\n')
    print('Prepared private native classic/pitch coefficients; validate with the native resource loader')


if __name__ == '__main__':
    main()
