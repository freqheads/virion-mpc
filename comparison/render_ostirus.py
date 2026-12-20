#!/usr/bin/env python3
"""Render shared fixtures using a local Ostirus VST3 or Audio Unit and explicit parameter mappings.

Raw parameter access is pinned to Pedalboard 0.9.26: the public convenience
wrapper probes every possible value of thousands of multipart parameters.
"""

from dsp_lab.pcm import write_pcm24
import argparse
import hashlib
import json
from pathlib import Path
import wave

from dsp_lab.provenance import toolchain
import numpy as np
from dsp_lab.hosts import load_plugin
from host import pump_messages
from suite import midi_message


def render(plugin_path, directory, mapping_path, preroll=1.0):
    manifest = json.loads((directory/'manifest.json').read_text())
    mapping = json.loads(mapping_path.read_text())
    rate, frames = manifest['sample_rate'], manifest['frames']
    plugin = load_plugin(str(plugin_path.resolve()))
    pump_messages(1)
    if not plugin.is_instrument:
        raise ValueError('Load the Ostirus instrument, not its FX version')
    # Allow the emulated device and host parameter mirror to initialize.
    plugin([], duration=preroll, sample_rate=rate, buffer_size=256)
    pump_messages(1)
    if mapping.get('device_model') != 'TI2':
        raise ValueError('Mapping must explicitly identify device_model TI2')
    report = {'plugin': str(plugin_path), 'dsp_lab': toolchain(), 'host': 'pedalboard 0.9.26', 'model': 'TI2',
              'mapping_sha256': hashlib.sha256(mapping_path.read_bytes()).hexdigest(),
              'preroll_seconds': preroll, 'cases': []}
    names = {case['name'] for case in manifest['cases']}
    unknown = set(mapping.get('cases', {})) - names
    if unknown:
        raise ValueError(f'Mapping contains unknown cases: {unknown}')
    for case in manifest['cases']:
        name = case['name']
        if name not in mapping.get('cases', {}):
            report['cases'].append({'name': name, 'status': 'unmapped_skipped'})
            continue
        settings = {**mapping.get('common', {}), **mapping['cases'][name]}
        if not settings:
            raise ValueError(f'Empty mapping for {name}')
        # Clear held notes and prior effect tails. The explicit mapping must
        # disable effects or provide sufficient preroll for its own tails.
        plugin([(bytes([0xb0, 120, 0]), 0)], duration=.1, sample_rate=rate, reset=False)
        applied = {}
        for key, value in settings.items():
            if not isinstance(value, (int, float)) or not np.isfinite(value) or not 0 <= value <= 1:
                raise ValueError(f'{key}: raw normalized value must be in 0..1')
            parameter = plugin._get_parameter(key)
            if parameter is None:
                raise ValueError(f'Unknown Ostirus parameter: {key}')
            parameter.raw_value = value
            applied[key] = {'requested_raw': value, 'actual_raw': parameter.raw_value,
                            'display': parameter.string_value}
        pump_messages(.25)
        plugin([], duration=preroll, sample_rate=rate, buffer_size=256, reset=False)
        pump_messages(.25)
        messages = []
        for line in (directory/case['events']).read_text().splitlines():
            if not line or line.startswith('#'): continue
            frame, kind, note, value = line.split()
            messages.append((bytes(midi_message(kind, int(note), float(value)).bytes()), int(frame)/rate))
        audio = plugin(messages, duration=frames/rate, sample_rate=rate, num_channels=2,
                       buffer_size=256, reset=False)
        if audio.shape != (2, frames):
            raise ValueError(f'Unexpected reference shape {audio.shape}')
        if float(np.max(np.abs(audio))) < 1e-8:
            raise ValueError(f'{name}: silent reference; check firmware, model and mapping')
        output = directory/f'{name}-ostirus.wav'
        write_pcm24(output, audio, rate)
        report['cases'].append({'name': name, 'status': 'rendered_mapping_unverified',
                                'audio_sha256': hashlib.sha256(output.read_bytes()).hexdigest(),
                                'parameters': applied})
        (directory/'ostirus-render.json').write_text(json.dumps(report, indent=2)+'\n')
        print(f'Rendered {name}', flush=True)
    (directory/'ostirus-render.json').write_text(json.dumps(report, indent=2)+'\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--suite', required=True, type=Path)
    parser.add_argument('--mapping', required=True, type=Path)
    parser.add_argument('--preroll', type=float, default=1)
    args = parser.parse_args()
    if not np.isfinite(args.preroll) or not 0.5 <= args.preroll <= 30:
        parser.error('Preroll must be 0.5..30 seconds')
    render(args.plugin, args.suite, args.mapping, args.preroll)


if __name__ == '__main__': main()
