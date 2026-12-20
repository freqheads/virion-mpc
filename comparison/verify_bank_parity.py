#!/usr/bin/env python3
"""Audit complete-bank PCM equality for one hashed MIDI fixture, without fitting.

A pass covers only the recorded fixture. It never proves every note, controller,
voice schedule or hardware behavior is equivalent. Silent or clipped cases are
inconclusive even when their decoded PCM agrees.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re

import numpy as np

from compare import read_wav, stats


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def pcm_difference(reference, candidate):
    if reference.shape != candidate.shape:
        raise ValueError('PCM shapes differ')
    unequal = reference != candidate
    count = int(np.count_nonzero(unequal))
    first = int(np.argmax(unequal)) if count else None
    return {'identical': count == 0, 'different_samples': count,
            'samples': int(reference.size),
            'first_difference_frame': first // 2 if count else None,
            'first_difference_channel': first % 2 if count else None,
            'maximum_absolute_error': float(np.max(np.abs(reference - candidate)))}


def audit(reference_path, candidate_path, bank_path):
    reference = json.loads(reference_path.read_text())
    candidate = json.loads(candidate_path.read_text())
    bank = json.loads((bank_path / 'bank-manifest.json').read_text())
    calibration = reference.get('calibration', {})
    if not calibration.get('passed') or any(calibration.get(key) != reference.get(key)
                                          for key in ('reference_binary_sha256', 'firmware_sha256')):
        raise ValueError('Reference calibration is absent or mismatched')
    if candidate['reference_manifest_sha256'] != digest(reference_path):
        raise ValueError('Candidate references a different manifest')
    if candidate.get('normalization') != 'none' or candidate.get('candidate_offset_frames') != 0:
        raise ValueError('Exact fixture audit requires no normalization or time fitting')
    if candidate['archive_sha256'] != reference['archive_sha256'] or reference['archive_sha256'] != bank['archive_sha256']:
        raise ValueError('Bank archive hashes differ')
    events = reference_path.parent / 'edm-probe.tsv'
    if digest(events) != reference['events_sha256'] or candidate['events_sha256'] != reference['events_sha256']:
        raise ValueError('MIDI fixture hashes differ')
    indexed = []
    for manifest in (bank, reference, candidate):
        patches = manifest['patches']
        entries = {p['id']: p for p in patches}
        if not entries or len(entries) != len(patches):
            raise ValueError('Empty or duplicate patch identities')
        if any(not re.fullmatch(r'bank\d+-patch\d+', identity) for identity in entries):
            raise ValueError('Invalid patch identity')
        indexed.append(entries)
    catalog, originals, renders = indexed
    if catalog.keys() != originals.keys() or originals.keys() != renders.keys():
        raise ValueError('Audit requires the entire bank in both manifests')
    report = {'format': 1, 'scope': 'decoded_PCM_for_recorded_MIDI_fixture_only',
              'complete_sound_equivalence': False,
              'reference_manifest_sha256': digest(reference_path),
              'candidate_manifest_sha256': digest(candidate_path),
              'bank_manifest_sha256': digest(bank_path / 'bank-manifest.json'),
              'events_sha256': reference['events_sha256'],
              'reference_binary_sha256': reference['reference_binary_sha256'],
              'firmware_sha256': reference['firmware_sha256'],
              'native_binary_sha256': candidate['native_binary_sha256'],
              'resource_sha256': candidate.get('resource_sha256', {}),
              'normalization': 'none', 'candidate_offset_frames': 0,
              'patches': []}
    for identity, original in originals.items():
        rendered = renders[identity]
        entry = {'id': identity, 'name': original['name']}
        source = bank_path / catalog[identity]['reference_sysex']
        if digest(source) != original['edit_buffer_sha256'] or digest(source) != rendered['source_sysex_sha256']:
            raise ValueError('Source patch hash differs: ' + identity)
        if rendered['status'] != 'measured':
            entry['status'] = 'render_failed'
        else:
            ref_path = reference_path.parent / original['wav']
            output_path = candidate_path.parent / rendered['wav']
            if digest(ref_path) != original['wav_sha256'] or digest(output_path) != rendered['wav_sha256']:
                raise ValueError('Audio hash differs: ' + identity)
            rate, ref_audio = read_wav(ref_path)
            output_rate, output_audio = read_wav(output_path)
            if rate != output_rate or rate != reference['rate'] or len(ref_audio) != reference['frames']:
                raise ValueError('Audio rate/length differs: ' + identity)
            entry['pcm'] = pcm_difference(ref_audio, output_audio)
            entry['reference'] = stats(ref_audio)
            entry['candidate'] = stats(output_audio)
            inconclusive = any(entry[label]['silent'] or entry[label]['clipped_samples']
                               for label in ('reference', 'candidate'))
            entry['status'] = ('inconclusive_silence_or_clipping' if inconclusive else
                               'fixture_pcm_identical' if entry['pcm']['identical'] else 'different')
        report['patches'].append(entry)
    report['summary'] = {status: sum(p['status'] == status for p in report['patches'])
                         for status in ('fixture_pcm_identical', 'different',
                                        'inconclusive_silence_or_clipping', 'render_failed')}
    report['summary']['patches'] = len(report['patches'])
    report['fixture_pcm_equality_passed'] = report['summary']['fixture_pcm_identical'] == len(report['patches'])
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', required=True, type=Path)
    parser.add_argument('--candidate', required=True, type=Path)
    parser.add_argument('--bank', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    try:
        report = audit(args.reference, args.candidate, args.bank)
        args.output.write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
        print(json.dumps(report['summary'], indent=2))
        if not report['fixture_pcm_equality_passed']:
            parser.exit(1, 'Complete fixture PCM equality failed; see audit report.\n')
    except (ValueError, OSError, KeyError) as error:
        parser.exit(2, f'Invalid parity evidence: {error}\n')


if __name__ == '__main__':
    main()
