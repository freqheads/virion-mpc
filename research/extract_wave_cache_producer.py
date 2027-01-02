#!/usr/bin/env python3
"""Extract private data-only TI2 packed spectra, static source0 and cache geometry."""
import argparse,struct
from pathlib import Path
from dsp_lab.provenance import sha256,write_json
from extract_effect_presets import extract,require
FIRMWARE_SHA256='8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a'
def recover(memory, with_index=False):
 x={**memory['EXTERNAL'],**memory['X']};p={**memory['EXTERNAL'],**memory['P']}
 require(all(p.get(a)==w for a,w in {0x5fc06:0x56e000,0x5fc08:0x240100,0x5fdb1:0x4ef000,0x5fdfb:0x46f400,0x5fe2e:0x6af000}.items()),'Unknown original cache producers')
 source=[x[0x5ff2b+2*i] for i in range(100)];require(source[0]==0 and all(source[1:]),'Unexpected ROM identity domain')
 require(all(x[0x5ff2c+2*i]==0 for i in range(100)),'Unexpected decoded boot pointers')
 groups=[source,[x[a] for a in range(0x5fe51,0x5ff2b)],[x[a] for a in range(0x5f786,0x5fb87)],[x[a] for a in range(0x5fb87,0x5fb99)],[x[a] for a in range(0x5fff3,0x6f8bd)]]
 if with_index:
  y={**memory['EXTERNAL'],**memory['Y']}
  index=[y[a] for a in range(0x590a1,0x590c2)]
  require(all(32768<=a<=b<=0x7fffff for a,b in zip(index,index[1:])), 'Invalid original index sharpness curve')
  groups.append(index)
 payload=struct.pack('<8I',0x56435750,2 if with_index else 1,100,len(groups[1]),len(groups[2]),18,len(groups[4]),0x5fc06)+b''.join((w&0xffffff).to_bytes(3,'little') for group in groups for w in group)
 return payload,dict(rom_table_rows=100,packed_rom_indices=[1,99],source_zero='Authentic original5FB87 static waveform with1025 samples; not silent',pending_definition='Distinct original5FB90 scale0; not a completed decoded table',last_prefetch='May require actual canonical heap word at6F8BD; no zero inferred',packed_words=len(groups[4]),static_words=len(groups[2]),index_sharpness_words=33 if with_index else 0,data_only=True)
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--firmware',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--report',type=Path,required=True);p.add_argument('--with-index',action='store_true',help='Include the index-sharpness curve for the native bank decoder');a=p.parse_args();require(sha256(a.firmware)==FIRMWARE_SHA256,'Unexpected firmware');_,_,memory,origin=extract(a.firmware.read_bytes());payload,recipe=recover(memory,a.with_index);a.output.write_bytes(payload);write_json(a.report,dict(**origin,**recipe,resource_sha256=sha256(a.output)))
if __name__=='__main__':main()
