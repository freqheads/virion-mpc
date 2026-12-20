#!/usr/bin/env python3
"""Prepare a private firmware image for isolated HyperSaw control verification."""
import argparse
from pathlib import Path
from reconstruct_dsp import reconstruct

def extract(words):
    _,memory=reconstruct(words);program={**memory['EXTERNAL'],**memory['P']}
    if any(program.get(a)!=v for a,v in {0x59405:0x61db00,0x5940a:0x243000,0x59425:0x60db00,0x5942b:0x57f475}.items()):
        raise ValueError('Unrecognized TI2 HyperSaw control anchors')
    return {a:program[a] for a in range(0x59405,0x5943e)}
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('command_words',type=Path);parser.add_argument('output',type=Path);args=parser.parse_args()
    code=extract([int(v,16) for v in args.command_words.read_text().split()])
    args.output.write_text(''.join(f'{a:x} {v:06x}\n' for a,v in code.items()))
if __name__=='__main__':main()
