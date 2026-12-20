#!/usr/bin/env python3
"""Extract a private setter verification image, never used in native rendering."""
import argparse
from pathlib import Path
from reconstruct_dsp import reconstruct


def extract(words):
    _, memory = reconstruct(words)
    program = {**memory['EXTERNAL'], **memory['P']}
    anchors = {0x4f40c: 0, 0x4f411: 0x0d02e7, 0x4f4a8: 0x0107e2,
               0x4f4bc: 0x040161, 0x2e8: 0x56f400, 0x2e9: 0x04696d}
    if any(program.get(a) != v for a, v in anchors.items()):
        raise ValueError('Unrecognized TI2 filter-envelope setter anchors')
    return {a: program[a] for start, end in [(0x1a8, 0x1df), (0x2e7, 0x2fc),
                                            (0x4f400, 0x4f4bf)]
            for a in range(start, end)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command_words', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    program = extract([int(word, 16) for word in args.command_words.read_text().split()])
    args.output.write_text(''.join(f'{a:06x} {word:06x}\n' for a, word in program.items()))
    print('Prepared private TI2 filter-envelope setter verification image')


if __name__ == '__main__':
    main()
