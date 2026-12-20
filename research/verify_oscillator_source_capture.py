#!/usr/bin/env python3
"""Check exact captured advanced-oscillator output -> wavetable FM connections."""
import argparse
import hashlib
import json
from pathlib import Path

def verify(prefix):
    phase_path=Path(str(prefix)+'-phase.tsv');wave_path=Path(str(prefix)+'-wavetable.tsv')
    phases=[]
    for line in phase_path.read_text().splitlines()[1:]:
        row=[int(v,16) for v in line.split()];frames=row[0]
        if len(row)!=15+2*frames:raise ValueError('Malformed phase capture')
        phases.append((frames,row[3],row[10:10+frames]))
    waves=[]
    for line in wave_path.read_text().splitlines()[1:]:
        row=[int(v,16) for v in line.split()]
        if len(row)!=135:raise ValueError('Expected 64-sample wave capture')
        waves.append(row[71:135])
    connections=[{'phase_block':i,'wave_block':j,'frames':64}
        for i,(frames,amount,signal) in enumerate(phases) if frames==64 and amount and any(signal)
        for j,output in enumerate(waves) if signal==output]
    if not connections:raise ValueError('No exact nonzero FM-source connection found')
    digest=lambda path:hashlib.sha256(path.read_bytes()).hexdigest()
    return {'format':1,'scope':'captured raw source buffers; no gain or offset fitting',
            'phase_capture_sha256':digest(phase_path),'wave_capture_sha256':digest(wave_path),
            'connections':connections,'exact_source_samples':sum(c['frames'] for c in connections)}
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('prefix',type=Path);parser.add_argument('--output',type=Path);args=parser.parse_args()
    result=verify(args.prefix);text=json.dumps(result,indent=2)+'\n'
    if args.output:args.output.write_text(text)
    print(text,end='')
if __name__=='__main__':main()
