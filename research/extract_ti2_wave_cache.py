#!/usr/bin/env python3
"""Convert local TI2 decoded wave caches into private native-only sample data.

Input snapshots come from the isolated oscillator reference tracer. The output
contains decoded cycle samples/band metadata, never executable firmware words.
Keep snapshots, fragments and assembled resources private.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from dsp_lab.firmware import WordFormat, WordReader, sign_extend


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def signed(value):
    return sign_extend(value, 24)


def extract(prefix, identity):
    if not 0 <= identity < 100:
        raise ValueError('Wave identity must be 0 through 99')
    x_path = Path(str(prefix)+'-x.bin')
    data = x_path.read_bytes()
    if len(data) != 0x400000:
        raise ValueError('Expected a 1M-word LEu32 snapshot')
    words = WordReader(data, WordFormat(4,24,'little'))
    definition = Path(str(prefix)+'-wave-definition.words')
    base = int(definition.read_text().split()[0],16)
    if (words[0x566b5] >> 16) != identity:
        raise ValueError('Snapshot wave identity differs')
    frames, flag, stride = words[base+2]+1,words[base+3],words[base+4]
    if not 1 <= frames <= 256 or flag not in (0,1):
        raise ValueError('Unsupported wave frame count or resampling descriptor')
    bands = []
    for i in range(16):
        pointer, scale, flags, ceiling = words[base+5+4*i:base+9+4*i]
        if flags not in (0,1) or not 1 <= scale <= 4096 or not 0 <= pointer-scale < pointer+scale < len(words):
            raise ValueError('Invalid wave pitch band')
        bands.append({'source_center':pointer,'scale':scale,'ceiling':ceiling,'source_flags':flags})
        if ceiling == 0x7fffff:
            break
    else:
        raise ValueError('Missing final pitch band')
    start = min(b['source_center']-b['scale'] for b in bands)
    end = max(b['source_center']+b['scale'] for b in bands)+(frames-1)*stride+1
    if end > len(words) or any(words[i] > 0xffffff for i in range(start,end)):
        raise ValueError('Wave data exceeds valid snapshot words')
    if words[base+1] and end != base+words[base+1]:
        raise ValueError('Decoded wave cache extent disagrees with frame layout')
    return {'format':1,'id':identity,'frames':frames,'stride':stride,'resample':flag,'source_base':start,
            'bands':[{**b,'center':b['source_center']-start} for b in bands],
            'samples':[signed(w) for w in words[start:end]],
            'snapshot_sha256':digest(x_path),'definition_sha256':digest(definition)}


def assemble(directory, index_source, output, allow_partial=False):
    waves = [json.loads(path.read_text()) for path in sorted(directory.glob('wave-*.json'))]
    identities = [w['id'] for w in waves]
    if len(set(identities)) != len(identities) or not waves:
        raise ValueError('Missing or duplicate wave identities')
    if not allow_partial and set(identities) != set(range(100)):
        raise ValueError('Complete resource requires all 100 original TI2 wave identities')
    data = Path(str(index_source)+'-y.bin').read_bytes()
    sharpness = [signed(struct.unpack_from('<I',data,a*4)[0]) for a in range(0x590a1,0x590c2)]
    if len(sharpness)!=33 or any(not 32768<=a<=b<=0x7fffff for a,b in zip(sharpness,sharpness[1:])):
        raise ValueError('Invalid original index sharpness curve')
    lines = [f'VirionTI2Waves 2 {len(waves)}','indexSharpness',' '.join(map(str,sharpness))]
    for wave in sorted(waves,key=lambda w:w['id']):
        lines.append(f"wave {wave['id']} {wave['frames']} {wave['stride']} {wave['resample']} {len(wave['bands'])} {len(wave['samples'])}")
        lines.extend(f"{b['ceiling']} {b['scale']} {b['center']} {b['source_flags']}" for b in wave['bands'])
        lines.append(' '.join(map(str,wave['samples'])))
    output.write_text('\n'.join(lines)+'\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='action',required=True)
    one = sub.add_parser('extract');one.add_argument('prefix',type=Path);one.add_argument('identity',type=int);one.add_argument('output',type=Path)
    all_waves = sub.add_parser('assemble');all_waves.add_argument('directory',type=Path);all_waves.add_argument('index_source',type=Path);all_waves.add_argument('output',type=Path);all_waves.add_argument('--allow-partial',action='store_true')
    args = parser.parse_args()
    if args.action=='extract':args.output.write_text(json.dumps(extract(args.prefix,args.identity),separators=(',',':'))+'\n')
    else:assemble(args.directory,args.index_source,args.output,args.allow_partial)
    print('Prepared private decoded TI2 wave data; no firmware runs in native sampling')


if __name__=='__main__':main()
