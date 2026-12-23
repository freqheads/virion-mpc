#!/usr/bin/env python3
"""Check reference tuning at 44.1/48 kHz using an authored single-sine patch."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np
from reference_diagnostics import check_reference_log
from compare import read_wav


def sine_patch():
    # Original test fixture from the public MIDI parameter interface. All
    # routes/effects/arp/unison are disabled; this contains no firmware/waves.
    parameters = bytearray(512)
    values = {0: 11, 10: 64, 20: 64, 21: 96, 25: 64, 31: 96, 36: 64,
              40: 127, 41: 127, 46: 64, 47: 64, 48: 64, 53: 2,
              57: 64, 61: 127, 62: 64, 91: 100, 93: 64, 129: 0,
              144: 57, 163: 1, 175: 64, 176: 64, 177: 64, 178: 64,
              182: 64, 183: 64, 184: 64, 185: 64, 188: 64, 189: 64,
              220: 64, 223: 64, 224: 64}
    for offset in (29, 30, 74, 75, 76, 77, 78, 86, 87, 88, 89, 90):
        values[offset] = 64
    for offset, value in values.items():
        parameters[offset] = value
    parameters[240:250] = b'Rate Probe'
    message = bytearray([0xf0, 0, 0x20, 0x33, 1, 0x10, 0x10, 0, 0x40])
    message.extend(parameters[:256])
    message.append(sum(message[5:]) & 127)
    message.extend(parameters[256:])
    message.append(sum(message[5:]) & 127)
    message.append(0xf7)
    return bytes(message)


def frequency(audio, rate):
    audio = np.asarray(audio, dtype=float)
    if audio.ndim != 1 or len(audio) < rate // 2 or not np.isfinite(audio).all():
        raise ValueError('Invalid calibration audio')
    if np.sqrt(np.mean(audio ** 2)) < 1e-7:
        raise ValueError('Silent calibration audio')
    window = np.hanning(len(audio))
    size = 1 << (len(audio) * 8 - 1).bit_length()
    spectrum = np.abs(np.fft.rfft((audio - np.mean(audio)) * window, size))
    peak = int(np.argmax(spectrum[1:])) + 1
    if peak == len(spectrum) - 1:
        raise ValueError('Calibration peak at Nyquist')
    left, center, right = np.log(np.maximum(spectrum[peak - 1:peak + 2], 1e-30))
    fractional = .5 * (left - right) / (left - 2 * center + right)
    return float((peak + fractional) * rate / size)


def calibrate(renderer, firmware, output, *, require_mmu=False):
    output.mkdir(parents=True, exist_ok=True)
    patch = output / 'sine.syx'
    patch.write_bytes(sine_patch())
    report = {'format': 1, 'reference_binary_sha256': hashlib.sha256(renderer.read_bytes()).hexdigest(),
              'firmware_sha256': hashlib.sha256(firmware.read_bytes()).hexdigest(),
              'probe_patch_sha256': hashlib.sha256(patch.read_bytes()).hexdigest(),
              'checks': [], 'passed': True}
    for rate in (44100, 48000):
        events = output / f'events-{rate}.tsv'
        events.write_text(f'{rate//2} note_on 69 100\n{rate*2} note_off 69 0\n')
        wav = output / f'sine-{rate}.wav'
        with (output / f'sine-{rate}.log').open('w') as log:
            subprocess.run([str(renderer.resolve()), 'render', str(firmware.resolve()), str(patch.resolve()),
                            str(events.resolve()), str(rate), str(rate*3), '256', str(wav.resolve())],
                           check=True, stdout=log, stderr=log)
        diagnostics = check_reference_log(output / f'sine-{rate}.log', require_mmu=require_mmu)
        actual_rate, audio = read_wav(wav)
        if actual_rate != rate or len(audio) != rate*3:
            raise ValueError('Reference calibration rate/length differs')
        measured = frequency(audio[rate:rate*2, 0], rate)
        cents = float(1200*np.log2(measured/440))
        # Allow one cent for the TI oscillator's tuning quantization. A missing
        # 44.1/48 kHz firmware notification produces roughly 147 cents error.
        passed = abs(cents) < 1
        report['checks'].append({'rate': rate, 'expected_hz': 440, 'measured_hz': measured,
                                 'error_cents': cents, 'tolerance_cents': 1, 'passed': passed,
                                 'reference_log': diagnostics})
        report['passed'] &= passed
    (output / 'calibration.json').write_text(json.dumps(report, indent=2, allow_nan=False)+'\n')
    if not report['passed']:
        raise ValueError('Reference pitch calibration failed; do not use it for sound matching')
    return report


def calibrate_volume(renderer, firmware, output):
    tuning=calibrate(renderer,firmware,output/'tuning')
    events=output/'volume-sweep.tsv'
    events.write_text('\n'.join(['24000 note_on 69 100']+
        [f'{48000+v*12000} parameter 91 {v}' for v in range(128)]+
        ['1584000 note_off 69 0'])+'\n')
    wav=output/'volume-sweep.wav'
    with (output/'volume-sweep.log').open('w') as log:
        subprocess.run([str(renderer.resolve()),'render',str(firmware.resolve()),
            str((output/'tuning/sine.syx').resolve()),str(events.resolve()),
            '48000','1608000','256',str(wav.resolve())],check=True,stdout=log,stderr=log)
    diagnostics=check_reference_log(output/'volume-sweep.log')
    rate,audio=read_wav(wav)
    if rate!=48000 or len(audio)!=1608000:raise ValueError('Volume sweep format differs')
    hz=next(c['measured_hz'] for c in tuning['checks'] if c['rate']==rate)
    time=np.arange(4800)/rate
    design=np.column_stack([np.sin(2*np.pi*hz*time),np.cos(2*np.pi*hz*time),np.ones(len(time))])
    gains=[]
    for value in range(128):
        start=48000+value*12000+7200
        coefficients=np.linalg.lstsq(design,audio[start:start+4800,0],rcond=None)[0]
        gains.append(float(np.hypot(*coefficients[:2])))
    if gains[0]>1e-7 or any(a>b for a,b in zip(gains,gains[1:])):
        raise ValueError('Nonmonotonic or nonzero-muted reference volume curve')
    report={'format':1,'calibration':tuning,'rate':rate,'parameter_offset':91,'reference_log':diagnostics,
        'method':'single-sine peak from least-squares sine/cosine/DC fit; 150 ms settle, 100 ms measurement per setting',
        'scope':'end-to-end sine output amplitude at open neutral filters, velocity sensitivity disabled; not a recovered DSP formula',
        'audio_sha256':hashlib.sha256(wav.read_bytes()).hexdigest(),'gain':gains}
    (output/'volume-curve.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--renderer', type=Path, required=True)
    parser.add_argument('--firmware', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--volume-curve', action='store_true')
    args = parser.parse_args()
    procedure=calibrate_volume if args.volume_curve else calibrate
    print(json.dumps(procedure(args.renderer, args.firmware, args.output), indent=2))


if __name__ == '__main__':
    main()
