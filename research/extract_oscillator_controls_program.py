#!/usr/bin/env python3
"""Prepare private advanced-oscillator setter/working-control verification code."""
import argparse
from pathlib import Path
from reconstruct_dsp import reconstruct


def extract(words):
    _, memory = reconstruct(words)
    program = {**memory['EXTERNAL'], **memory['P']}
    anchors = {0x4fc50: 0x0d01b9, 0x4fc5f: 0x0d01b9,
               0x5671f: 0x0201de, 0x56728: 0x567000,
               0x56729: 0x0566b3, 0x56735: 0x567000,
               0x56736: 0x0566b4}
    if any(program.get(a) != v for a, v in anchors.items()):
        raise ValueError('Unrecognized TI2 advanced oscillator control anchors')
    return {a: program[a] for start, end in [(0x1b9, 0x1bd), (0x4fc50, 0x4fc53),
                                            (0x4fc5f, 0x4fc62), (0x5671f, 0x56737)]
            for a in range(start, end)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command_words', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    code = extract([int(word, 16) for word in args.command_words.read_text().split()])
    args.output.write_text(''.join(f'{a:06x} {word:06x}\n' for a, word in code.items()))
    print('Prepared private TI2 oscillator-control verification image')


if __name__ == '__main__':
    main()
