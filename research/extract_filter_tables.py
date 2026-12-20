#!/usr/bin/env python3
"""Prepare private classic-filter resources from the user's TI2 loader stream."""
import argparse
from pathlib import Path
from reconstruct_dsp import reconstruct


def extract(words, version=2):
    _, memory = reconstruct(words)
    program = {**memory['EXTERNAL'], **memory['P']}
    for address, expected in {0xa05: 0x44f400, 0xa06: 0x800,
                              0xa0d: 0x46b58, 0xa1d: 0x46c78,
                              0xad9: 0xf098c0, 0x50238: 0x21e579,
                              0x50001: 0x0b74ce, 0x50041: 0x05a7fb, 0x14b: 0x05ba8a}.items():
        if program.get(address) != expected:
            raise ValueError('Unrecognized TI2 filter instruction anchors')
    def signed(word): return word-0x1000000 if word & 0x800000 else word
    sections = [('feedback', 0x46b58, 288), ('frequency', 0x46c78, 32),
                ('gain0', 0x46af4, 9), ('gain1', 0x46afd, 9),
                ('gain2', 0x46b06, 9), ('gain3', 0x46b0f, 9),
                ('analogResonance', 0x5a7e2, 17), ('analogWarp', 0x5a7fa, 18),
                ('exponential', 0x5ba8a, 65)]
    result = {name: [signed(memory['EXTERNAL'][start+i]) for i in range(count)]
              for name, start, count in sections}
    if version == 3:
        result['balanceCurve'] = [signed(memory['EXTERNAL'][0x48486+i]) for i in range(9)]
        result['parallelProfile'] = [signed(memory[area][address])
                                     for address in range(0xb3d, 0xb40) for area in ('X', 'Y')]
    return result, program


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command_words', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--verification-image', type=Path)
    parser.add_argument('--version', type=int, choices=[2, 3], default=2)
    args = parser.parse_args()
    tables, program = extract([int(w, 16) for w in args.command_words.read_text().split()], args.version)
    lines = [f'VirionFilterTables {args.version}']
    for name, values in tables.items(): lines += [name, ' '.join(map(str, values))]
    args.output.write_text('\n'.join(lines)+'\n')
    if args.verification_image:
        addresses = [*range(0xa05, 0xa91), *range(0x50238, 0x50249),
                     *range(0x143, 0x15a), *range(0x1a8, 0x1b4), *range(0x50001, 0x5007f), *range(0x5018c, 0x5019b)]
        if args.version == 3:addresses += [*range(0x1a8, 0x1cc), *range(0x9c3, 0x9cf)]
        args.verification_image.write_text(''.join(f'{a:x} {program[a]:06x}\n' for a in addresses))
    print('Prepared private filter resources; no firmware executes in native audio')


if __name__ == '__main__': main()
