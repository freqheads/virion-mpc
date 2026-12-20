#!/usr/bin/env python3
"""Prepare private TI2 envelope-control data from the user's loader stream.

No table contents or firmware are bundled. This extractor targets the verified
OS 5.1.7.00 layout and refuses unmatched instruction anchors.
"""
import argparse
from pathlib import Path
from reconstruct_dsp import reconstruct


def extract(words):
    _,memory=reconstruct(words)
    program={**memory['EXTERNAL'],**memory['P']}
    anchors={0x4f401:0x18b400,0x4f402:0x04694c,0x2e8:0x56f400,
             0x2e9:0x04696d,0x245:0x18b400,0x246:0x046d05}
    if any(program.get(address)!=word for address,word in anchors.items()):
        raise ValueError('Unrecognized TI2 envelope instruction anchors')
    shared=memory['EXTERNAL'];result={}
    for name,address in [('attack',0x4694c),('decay',0x4696d),('sustain',0x46d05)]:
        data=[shared[address+i] for i in range(37 if name=='decay' else 33)]
        if any(not 0<=word<=0x7fffff for word in data):raise ValueError('Invalid envelope table word')
        if any(a>b if name=='sustain' else a<b for a,b in zip(data,data[1:])):
            raise ValueError('Unexpected envelope table ordering')
        result[name]=data
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command_words',type=Path);parser.add_argument('output',type=Path)
    args=parser.parse_args();tables=extract([int(word,16) for word in args.command_words.read_text().split()])
    lines=['VirionEnvelopeTables 3 37']
    for name,data in tables.items():lines += [name,' '.join(map(str,data))]
    _,memory=reconstruct([int(word,16) for word in args.command_words.read_text().split()])
    guard=memory['EXTERNAL'][0x46d04];guard=guard-0x1000000 if guard&0x800000 else guard
    lines += ['velocityGuard '+str(guard)]
    args.output.write_text('\n'.join(lines)+'\n')
    print('Prepared private envelope and amplitude-velocity lookup data')


if __name__=='__main__':main()
