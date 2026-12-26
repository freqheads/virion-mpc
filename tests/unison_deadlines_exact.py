"""Virion Unison preservation recipes; DSP Lab owns compile, PCM and cleanup."""
import argparse
import json
import subprocess
from pathlib import Path

from dsp_lab.cpp import compare_git_revision, get_include
from dsp_lab.provenance import sha256, write_json

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--baseline', required=True)
parser.add_argument('--content', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--cohort', choices=('bank', 'authored'), default='bank')
parser.add_argument('--optimization', choices=('O2', 'O3'), default='O2')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
flags = ['-std=c++17', '-' + args.optimization]
sdk = Path(subprocess.check_output(['xcrun', '--show-sdk-path'], text=True).strip())
flags += ['-isystem', str(sdk / 'usr/include/c++/v1')]
content = args.content.resolve()
cases = [('bank', 'unison_phase_pcm_probe.cpp', [str(content)], [])]
if args.cohort == 'authored':
    cases = [('classic', 'unison_audio_sharing_test.cpp', ['--pcm'],
              [str(root / 'tests/allocation_probe.cpp')]),
             ('classic-actual', 'unison_audio_sharing_test.cpp',
              ['--pcm', str(content / 'ti2-oscillators.tables'), str(content / 'ti2-filter.tables')],
              [str(root / 'tests/allocation_probe.cpp')])]
args.output.mkdir(parents=True, exist_ok=True)
for policy, extra in [('production', []), ('contraction-off', ['-ffp-contract=off'])]:
    for name, fixture, arguments, linked in cases:
        destination = args.output / f'{name}-exact-{policy}.json'
        try:
            result = compare_git_revision(root / 'tests' / fixture, root, args.baseline,
                                          extra_includes=[get_include()],
                                          flags=flags + extra + linked,
                                          arguments=arguments, timeout=360)
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
            write_json(destination, dict(valid=False, error=str(error),
                       source_sha256=sha256(root / 'tests' / fixture),
                       stderr=str(getattr(error, 'stderr', None))))
            raise
        write_json(destination, result)
        print(json.dumps(dict(cohort=name, policy=policy, equal=result['equal'],
                              bytes=[v['bytes'] for v in result['variants']])) ,flush=True)
        if not result['equal']:
            raise SystemExit('Unfitted PCM/state stream changed; failure evidence retained')
