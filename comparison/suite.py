#!/usr/bin/env python3
"""Build shared sample-timed native/MIDI stimuli; generated files stay local."""

from dsp_lab.midi import encode_event
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import mido

ROOT = Path(__file__).resolve().parents[1]


def midi_message(kind, note, value):
    """Virion fixtures use +/-2 semitones in both engines."""
    return encode_event(kind, note, value, bend_range_semitones=2)


def cases():
    for wave in ('sine', 'saw', 'pulse'):
        for note in (36, 60, 84):
            yield f'{wave}-{note}', {'oscillator1': {'sine': 0, 'saw': 1, 'pulse': 2}[wave]}, [
                (.5, 'note_on', note, 100), (2.5, 'note_off', note, 0)]
    yield 'filter-sweep', {'filter1Mode': 0, 'cutoffHz': 400, 'filterEnvelopeOctaves': 5,
                           'filterEnvelope.attack': 1, 'filterEnvelope.decay': 1,
                           'filterEnvelope.sustain': 0, 'resonanceQ': 2}, [
        (.5, 'note_on', 48, 100), (3.5, 'note_off', 48, 0)]
    yield 'velocity', {}, [(t, kind, 60, velocity) for t, kind, velocity in (
        (.5, 'note_on', 32), (1, 'note_off', 0), (1.5, 'note_on', 64),
        (2, 'note_off', 0), (2.5, 'note_on', 127), (3, 'note_off', 0))]
    yield 'controllers', {}, [(.5, 'note_on', 60, 100), (1, 'bend', 0, 2),
        (1.5, 'bend', 0, 0), (2, 'sustain', 0, 1), (2.5, 'note_off', 60, 0),
        (3, 'sustain', 0, 0)]


def build(output, rate, renderer):
    output.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(ROOT / 'build/preset-tool'), 'save', 'init',
                    str(output / 'init.virion')], check=True, stdout=subprocess.DEVNULL)
    lines = (output / 'init.virion').read_text().splitlines()
    defaults = dict(line.split() for line in lines[1:])
    defaults.update(oscillatorMix='0', detuneCents='0', filter1Mode='6', filter2Mode='6',
                    gain='0.12', **{'amplitude.attack': '.01', 'amplitude.decay': '.1',
                                   'amplitude.sustain': '1', 'amplitude.release': '.25'})
    manifest = {'format': 1, 'sample_rate': rate, 'frames': rate * 5, 'tempo': 120,
                'bend_range_semitones': 2, 'reference_status': 'not_rendered', 'cases': []}
    for name, changes, schedule in cases():
        fields = {**defaults, **{k: str(v) for k, v in changes.items()}}
        patch = output / f'{name}.virion'
        patch.write_text(lines[0] + '\n' + ''.join(f'{k} {v}\n' for k, v in fields.items()))
        events = [(round(t * rate), kind, note, value) for t, kind, note, value in schedule]
        (output / f'{name}.tsv').write_text(''.join(f'{f}\t{k}\t{n}\t{v}\n' for f,k,n,v in events))
        # At 120 BPM and PPQ=24000, ticks are exactly sample frames at 48 kHz.
        midi = mido.MidiFile(type=0, ticks_per_beat=24000)
        track = mido.MidiTrack(); midi.tracks.append(track)
        track.append(mido.MetaMessage('set_tempo', tempo=500000))
        previous = 0
        for frame, kind, note, value in events:
            tick = round(frame / rate * 48000)
            track.append(midi_message(kind, note, value).copy(time=tick - previous))
            previous = tick
        track.append(mido.MetaMessage('end_of_track', time=240000 - previous))
        midi.save(output / f'{name}.mid')
        if renderer:
            subprocess.run([str(renderer), str(output/f'{name}-virion.wav'), str(patch),
                            str(output/f'{name}.tsv'), str(rate), str(rate*5)], check=True)
        manifest['cases'].append({'name': name, 'native_patch': patch.name,
            'patch_sha256': hashlib.sha256(patch.read_bytes()).hexdigest(),
            'events': f'{name}.tsv', 'midi': f'{name}.mid',
            'reference_mapping': 'pending explicit Ostirus parameter mapping'})
    (output/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--rate', type=int, choices=(44100, 48000, 96000), default=48000)
    parser.add_argument('--renderer', type=Path, default=ROOT/'build/render-sequence')
    args = parser.parse_args()
    build(args.output.resolve(), args.rate, args.renderer.resolve())


if __name__ == '__main__':
    main()
