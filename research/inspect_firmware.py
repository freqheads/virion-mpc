#!/usr/bin/env python3
"""Inspect a user-supplied Virus update container; do not execute its code.

Record layout independently implemented from Gearmulator's published loader.
This utility contains no firmware, waveforms, or recovered synthesis code.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
from zipfile import ZipFile
from dsp_lab.firmware import ChunkSpec, iter_chunks, iter_record_payloads, WordFormat, decode_words


def require(ok, message):
    if not ok:
        raise ValueError(message)


def chunks(data):
    # Virus uses a tightly packed FORM dialect: these header rules stay local.
    require(data[:4] == b'FORM', 'Expected FORM container')
    require(int.from_bytes(data[4:8], 'big') == len(data)-8, 'FORM length mismatch')
    spec = ChunkSpec(tag_bytes=4, length_bytes=4, byteorder='big', alignment=1)
    return [(chunk.tag.decode('ascii'), chunk.payload_offset, chunk.payload)
            for chunk in iter_chunks(data, spec=spec, start=8)]


def unpack(parts, prefix):
    out = bytearray()
    for tag, _, data in parts:
        if not tag.startswith(prefix):
            continue
        # Virus's counter variants and payload layout are device-format policy.
        trailer = 2 if len(data) % 35 == 2 else 0
        records = iter_record_payloads(data, record_size=35, payload_offset=3,
                                       payload_size=32, trailer_bytes=trailer)
        for index, position, payload in records:
            if trailer:
                require(int.from_bytes(data[position+1:position+3], 'big') == index*32,
                        f'{tag}: record offset mismatch at {index}')
            else:
                require(data[position+1] == index % 256, f'{tag}: counter mismatch')
            out.extend(payload)
    return bytes(out)


def dsp_stream(data):
    require(len(data) == 0x100000, 'Expected one-megabyte F image')
    parsed = []
    words = []
    for j in range(15):
        offset = 0x70000+j*0x8000
        ident, hi, lo = data[offset:offset+3]
        require(ident == 14-j, f'DSP chunk order mismatch {j}')
        require(hi >= 1, 'Invalid DSP word count')
        count = ((hi-1)<<8) | lo
        require(3+count*3 <= 0x8000, 'DSP words exceed slot')
        packed = data[offset+3:offset+3+count*3]
        values = decode_words(packed, WordFormat(3, 24, 'big'))
        parsed.append({'id': ident, 'offset': offset, 'words': count})
        words.extend(values)
    size, address = words[:2]
    require(size > 0 and size+2 <= parsed[0]['words'], 'Invalid bootstrap length')
    return parsed, address, words[2:size+2], words[size+2:]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('input', type=Path)
    ap.add_argument('--output', type=Path, required=True)
    ap.add_argument('--private-images', action='store_true',
                    help='Write private reconstructed images for local analysis; never package these')
    args = ap.parse_args()
    if args.input.suffix.lower() == '.zip':
        with ZipFile(args.input) as z:
            candidates = [n for n in z.namelist() if n.lower().endswith('.bin')]
            require(len(candidates) == 1, 'Expected exactly one BIN archive member')
            data = z.read(candidates[0])
    else:
        data = args.input.read_bytes()
    outer = chunks(data)
    require(outer[0][0] == 'TABL', 'Missing table')
    directory = outer[0][2]
    names = directory[1:].split(b'\0')
    require(names[-1] == b'', 'Unterminated table')
    names.pop()
    require(len(names) == directory[0] == len(outer)-1, 'File count mismatch')
    args.output.mkdir(parents=True, exist_ok=True)
    summary = {'input_bytes': len(data), 'models': {},
               'source': 'https://github.com/dsp56300/gearmulator/tree/main/source/axel/virusLib',
               'scope': 'Container and loader interpretation; algorithm identities unproven'}
    for i, raw_name in enumerate(names,1):
        name = raw_name.decode('ascii')
        if name not in ('vti.bin', 'vti_2.bin', 'vti_snow.bin'):
            continue
        tag, offset, payload = outer[i]
        parts = chunks(payload)
        decoded = {p: unpack(parts,p) for p in 'FSP'}
        slots, address, boot, command = dsp_stream(decoded['F'])
        model = {'container_offset': offset, 'container_bytes': len(payload),
                 'chunk_prefix_counts': dict(Counter(p[0][0] for p in parts)),
                 'unpacked_bytes': {p:len(b) for p,b in decoded.items()},
                 'dsp_slots': slots, 'bootstrap_address': address,
                 'bootstrap_words': len(boot), 'command_words': len(command)}
        for p in 'SP':
            presets = decoded[p]
            model[p+'_512byte_record_count'] = len(presets)//512
            model[p+'_preview_names'] = [presets[j+240:j+250].decode('ascii','replace')
                                        for j in range(0,min(len(presets),512*8),512)]
        summary['models'][name] = model
        if args.private_images:
            private = args.output/'private'/name.removesuffix('.bin')
            private.mkdir(parents=True,exist_ok=True)
            for p,b in decoded.items():
                if b: (private/(p+'.bin')).write_bytes(b)
            (private/'bootstrap.words').write_text(''.join(f'{w:06x}\n' for w in boot))
            (private/'command.words').write_text(''.join(f'{w:06x}\n' for w in command))
    (args.output/'loader-summary.json').write_text(json.dumps(summary,indent=2)+'\n')
    print(json.dumps(summary,indent=2))


if __name__ == '__main__':
    main()
