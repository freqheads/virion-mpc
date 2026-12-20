#!/usr/bin/env python3
"""Measure local CPU cost of equivalent note workloads; no MPC extrapolation."""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import statistics
import subprocess
import time

import numpy as np
from dsp_lab.hosts import load_plugin
from host import pump_messages

ROOT = Path(__file__).resolve().parents[1]


def summarize(trials, seconds):
    cpu = [trial['cpu_seconds'] / seconds * 100 for trial in trials]
    wall = [trial['wall_seconds'] / seconds * 100 for trial in trials]
    return {'median_core_percent': statistics.median(cpu), 'min_core_percent': min(cpu),
            'max_core_percent': max(cpu), 'median_realtime_load_percent': statistics.median(wall)}


def run(args):
    if not 1 <= args.seconds <= 600 or not 2 <= args.trials <= 30:
        raise ValueError('Use 1..600 seconds and 2..30 trials')
    mapping = json.loads(args.mapping.read_text())
    if mapping.get('device_model') != 'TI2' or args.case not in mapping['cases']:
        raise ValueError('Explicit TI2 case mapping required')
    settings = {**mapping.get('common', {}), **mapping['cases'][args.case]}
    plugin = load_plugin(str(args.plugin.resolve()))
    pump_messages(1)
    plugin([], duration=1, sample_rate=args.rate, buffer_size=args.block)
    pump_messages(1)
    for name, value in settings.items():
        parameter = plugin._get_parameter(name)
        if parameter is None or not np.isfinite(value) or not 0 <= value <= 1:
            raise ValueError(f'Invalid mapping: {name}')
        parameter.raw_value = value
    pump_messages(.5)
    plugin([], duration=1, sample_rate=args.rate, buffer_size=args.block, reset=False)
    pump_messages(.5)
    # Send the exact same consecutive pitches and velocities as the native tool.
    notes = [(bytes([0x90, 48+i, 100]), 0) for i in range(args.voices)]
    native = json.loads(subprocess.check_output([str(ROOT/'build/benchmark'), str(args.patch.resolve()),
                        str(args.rate), str(args.block), str(args.voices), str(args.seconds), str(args.trials)], text=True))
    trials = []
    for _ in range(args.trials):
        plugin([(bytes([0xb0,120,0]),0)], duration=.1, sample_rate=args.rate, reset=False)
        plugin(notes, duration=1, sample_rate=args.rate, buffer_size=args.block, reset=False)
        pump_messages(.1)
        cpu_start, wall_start = time.process_time(), time.perf_counter()
        audio = plugin([], duration=args.seconds, sample_rate=args.rate, buffer_size=args.block, reset=False)
        wall, cpu = time.perf_counter()-wall_start, time.process_time()-cpu_start
        if not np.isfinite(audio).all() or (args.voices and np.max(np.abs(audio)) < 1e-8):
            raise ValueError('Silent/nonfinite Ostirus output; refusing invalid CPU comparison')
        trials.append({'cpu_seconds': cpu, 'wall_seconds': wall, 'peak': float(np.max(np.abs(audio)))})
    native_summary = summarize(native['trials'], args.seconds)
    reference_summary = summarize(trials, args.seconds)
    ratio = reference_summary['median_core_percent'] / max(native_summary['median_core_percent'], 1e-12)
    result = {'host': {'platform': platform.platform(), 'processor': platform.processor(),
                      'machine': platform.machine(), 'python': platform.python_version()},
              'rate': args.rate, 'block': args.block, 'voices_requested': args.voices,
              'seconds_per_trial': args.seconds, 'trials': args.trials,
              'plugin': str(args.plugin),
              'native_binary_sha256': hashlib.sha256((ROOT/'build/benchmark').read_bytes()).hexdigest(),
              'native_patch_sha256': hashlib.sha256(args.patch.read_bytes()).hexdigest(),
              'ostirus_mapping_sha256': hashlib.sha256(args.mapping.read_bytes()).hexdigest(),
              'virion': {'trials': native['trials'], **native_summary},
              'ostirus': {'trials': trials, **reference_summary},
              'median_cpu_ratio_ostirus_over_virion': ratio,
              'virion_cpu_reduction_percent': 100*(1-1/ratio),
              'virion_all_trials_below_ostirus': native_summary['max_core_percent'] < reference_summary['min_core_percent'],
              'limitations': ['Current engine feature sets differ; this is not proof of equal sound.',
                  'Virion runs standalone C++; Ostirus uses Pedalboard plugin hosting with output array allocation.',
                  'Process CPU includes all engine threads; core_percent can exceed 100.',
                  'Warmup, startup and file I/O excluded; native trials precede reference trials.',
                  'This is average offline throughput, not peak callback latency or an MPC measurement.',
                  'Raw parameter mapping is provisional until calibrated against firmware.']}
    args.output.write_text(json.dumps(result, indent=2, allow_nan=False)+'\n')
    print(json.dumps(result, indent=2, allow_nan=False))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--patch', required=True, type=Path)
    parser.add_argument('--mapping', required=True, type=Path)
    parser.add_argument('--case', default='saw-60')
    parser.add_argument('--rate', type=int, choices=(44100,48000,96000), default=48000)
    parser.add_argument('--block', type=int, choices=(64,128,256,512,1024), default=256)
    parser.add_argument('--voices', type=int, choices=range(17), default=8)
    parser.add_argument('--seconds', type=int, default=10)
    parser.add_argument('--trials', type=int, default=5)
    parser.add_argument('--output', type=Path, required=True)
    run(parser.parse_args())


if __name__ == '__main__': main()
