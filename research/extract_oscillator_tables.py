#!/usr/bin/env python3
"""Prepare private TI2 oscillator lookup data from a local runtime Y snapshot."""
import argparse
from pathlib import Path
import struct

def extract(snapshot):
    data=snapshot.read_bytes()
    if len(data)!=0x400000:raise ValueError('Expected a 1M-word LEu32 runtime snapshot')
    words=struct.unpack('<1048576I',data)
    if words[0x18]!=128 or words[0x1a]!=7 or words[0x1c]!=0x583d4:raise ValueError('Unrecognized oscillator constants')
    sections=[('exponential',0x5ba8a,65),('distribution',0x59377,28),('density',0x59373,5),('spread',0x5bc42,33),('impulse',0x583d4-127,1792),('subMix',0x5bbfe,33),('pairedGain',0x5bb36,33)]
    def signed(v):
        if v>0xffffff:raise ValueError('Invalid DSP word')
        return v-0x1000000 if v&0x800000 else v
    return {name:[signed(v) for v in words[start:start+count]] for name,start,count in sections}

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('snapshot',type=Path);parser.add_argument('output',type=Path);parser.add_argument("--x-snapshot",type=Path,help="Add grain/formant controls and window from matching runtime snapshots");args=parser.parse_args()
    sections=extract(args.snapshot)
    rate_word=struct.unpack_from('<I',args.snapshot.read_bytes(),0x43*4)[0]
    if rate_word&0x800000:rate_word-=0x1000000
    words=struct.unpack('<1048576I',args.snapshot.read_bytes())
    if words[0x40001]!=0x53bc or words[0x40002]!=0xc20 or words[0x40003]!=0x400:raise ValueError('Unrecognized classic wave bank')
    samples=[v-0x1000000 if v&0x800000 else v for v in words[0x40082:0x453be]]
    if any(v&4095 for v in samples):raise ValueError('Unrecognized classic sample quantization')
    classic='classic '+str(len(samples))+'\n'+''.join(f'{words[0x40002+2*i]-0x820} {words[0x40003+2*i]}\n' for i in range(64))+' '.join(map(str,samples))+'\n'
    version=7 if args.x_snapshot else 4
    extra=''
    if args.x_snapshot:
        raw=args.x_snapshot.read_bytes()
        if len(raw)!=0x400000:raise ValueError('Expected matching 1M-word X snapshot')
        x=struct.unpack('<1048576I',raw)
        signed=lambda v:v-0x1000000 if v&0x800000 else v
        if x[0x1f04]!=0x7fffff or x[0x568ea]!=0xfc0000 or x[0x568eb]!=0x80000:raise ValueError('Unrecognized grain control profile')
        extra='grainProfile\n'+' '.join(str(signed(x[a])) for a in [0x1e70,0x568ea,0x568eb,0x1e77])+'\ngrainWindow\n'+' '.join(str(v) for v in words[0x58e68:0x58ee9])+'\n'
        extra+='mixProfile\n'+' '.join(str(signed(value)) for address in range(0xb2a,0xb2d) for value in (x[address],words[address]))+'\n'
        extra+='outputHighpass\n'+' '.join(str(words[a]) for a in [0x5988e,0x5990f])+'\n'
    args.output.write_text(f'VirionOscillatorTables {version}\nrate 48000 {rate_word}\n'+''.join(name+'\n'+' '.join(map(str,values))+'\n' for name,values in sections.items())+classic+'pitchWarp\n'+' '.join(str(v) for v in words[0x59280:0x5928d])+'\n'+extra)
    print('Prepared private native oscillator lookup data')
if __name__=='__main__':main()
