#!/usr/bin/env python3
"""Reconstruct loader memory from locally generated command.words.

Only use on output of inspect_firmware.py. Memory dumps remain private working
files. The 0x20000 shared-memory boundary follows Gearmulator's Virus model.
"""
import argparse
import json
from pathlib import Path
from dsp_lab.firmware import SparseMemory, read_hex_words


def reconstruct(words):
    memory=SparseMemory(word_bits=24, spaces=('P','X','Y','EXTERNAL'))
    records=[]
    position=0
    while position<len(words):
        if position+3>len(words):raise ValueError('Truncated command header')
        offset=position
        command,address,count=words[position:position+3]
        position+=3
        if command==4:
            if not count:raise ValueError('Zero-count jump requires different loop handling')
            if position!=len(words):raise ValueError('Unexpected stream after jump')
            records.append({'stream_word':offset,'command':4,'entry_address':address,'count':count})
            return records,memory.to_dict()
        if command not in (0,1,2,3):raise ValueError('Unsupported command')
        if position+count>len(words):raise ValueError('Truncated command data')
        area='PXY'[command] if command<3 else 'Y'
        values=words[position:position+count]
        position+=count
        if command==3:
            values=[half for word in values for half in (word&0xfff000,(word<<12)&0xfff000)]
        # The shared-memory boundary and command meanings belong to Virus.
        internal = max(0, min(len(values), 0x20000-address))
        if internal:
            memory.write(area, address, values[:internal], overlap='replace')
        if internal < len(values):
            memory.write('EXTERNAL', address+internal, values[internal:], overlap='replace')
        records.append({'stream_word':offset,'command':command,'area':area,
                        'address':address,'input_words':count,'output_words':len(values)})
    raise ValueError('No entry jump')


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('command_words',type=Path)
    ap.add_argument('--output',required=True,type=Path)
    args=ap.parse_args()
    words=read_hex_words(args.command_words.read_text(), word_bits=24)
    records,memory=reconstruct(words)
    args.output.mkdir(parents=True,exist_ok=True)
    for area,contents in memory.items():
        (args.output/(area+'-memory.json')).write_text(json.dumps(contents)+'\n')
    (args.output/'memory-map.json').write_text(json.dumps(records,indent=2)+'\n')
    print(json.dumps({'records':len(records),'memory_words':{a:len(v) for a,v in memory.items()}},indent=2))


if __name__=='__main__':main()
