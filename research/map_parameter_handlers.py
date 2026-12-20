#!/usr/bin/env python3
"""Map private TI2 runtime parameter descriptors to private handler candidates.

Uses the observed OS5.1.7 table layout. Value agreement checks the layout against
an independently parsed input single; upgrades/aliases can legitimately differ.
The returned pointers are leads, not proof of a musical algorithm or reachability.
"""
import argparse
import json
from pathlib import Path
from dsp_lab.firmware import WordFormat, WordReader
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
from bank import decode_single


def describe(snapshot,source,base=0x47b51):
    if len(snapshot)%4 or len(snapshot)//4<base+1024:raise ValueError('Snapshot is too small or not LEu32 words')
    _,parameters=decode_single(source)
    words=WordReader(snapshot, WordFormat(4,24,'little'))
    def word(address):return words.word_at(address)
    entries=[]
    for offset,value in enumerate(parameters):
        address=base+2*offset;stored=word(address);handler=word(address+1)
        if stored>0xffffff or handler>0xffffff:raise ValueError('Snapshot contains non-24-bit word')
        entries.append({'parameter_offset':offset,'value_word_address':address,
            'runtime_value_word':stored,'input_raw':value,'input_value_matches':stored==value<<16,
            'handler_word_address':address+1,'stored_handler':handler,
            'entry_candidate':handler,'scope':'verify indirect dispatch; a leading NOP is not a universal pointer bias'})
    matches=sum(entry['input_value_matches'] for entry in entries)
    if matches<480:raise ValueError('Descriptor layout does not agree with source single')
    return {'format':1,'table_base':base,'matching_input_values':matches,'total':512,'entries':entries}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('snapshot',type=Path);parser.add_argument('source_patch',type=Path)
    parser.add_argument('--output',required=True,type=Path)
    args=parser.parse_args();report=describe(args.snapshot.read_bytes(),args.source_patch.read_bytes())
    args.output.write_text(json.dumps(report,indent=2)+'\n')
    print(f"Mapped {report['total']} descriptor candidates; {report['matching_input_values']} values match the source")


if __name__=='__main__':main()
