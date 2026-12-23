#!/usr/bin/env python3
"""Render a documented selection of a cataloged local TI bank with Ostirus core."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

from compare import read_wav, stats
from calibrate_reference import calibrate
from bank import decode_single
from osc_filter_ablation import current_single
from reference_diagnostics import check_reference_log


def selection(patches, count):
    chosen=[]; covered=set()
    # Start with the first patch of each bank, then greedily cover engine gaps.
    for bank in dict.fromkeys(p['bank'] for p in patches):
        chosen.append(next(p for p in patches if p['bank']==bank))
        if len(chosen)==count: return chosen
    for patch in chosen: covered.update(patch['unsupported_engine_features'])
    while len(chosen)<min(count,len(patches)):
        remaining=[p for p in patches if p not in chosen]
        patch=max(remaining,key=lambda p:len(set(p['unsupported_engine_features'])-covered))
        chosen.append(patch);covered.update(patch['unsupported_engine_features'])
    return chosen


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bank',required=True,type=Path)
    parser.add_argument('--firmware',required=True,type=Path)
    parser.add_argument('--renderer',required=True,type=Path)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--count',type=int,default=12)
    parser.add_argument('--require-mmu',action='store_true',help='Reject renders without both original DSP memory mappings')
    parser.add_argument('--expected-readbacks',type=Path,
                        help='Directory of independently qualified version-12 programs named by bank slot')
    args=parser.parse_args()
    manifest=json.loads((args.bank/'bank-manifest.json').read_text())
    if not 1<=args.count<=len(manifest['patches']):parser.error('Count outside bank size')
    patches=selection(manifest['patches'],args.count)
    args.output.mkdir(parents=True,exist_ok=True)
    calibration=calibrate(args.renderer,args.firmware,args.output/'calibration',require_mmu=args.require_mmu)
    events=args.output/'edm-probe.tsv'
    events.write_text(''.join(f'{f} {k} {n} {v}\n' for f,k,n,v in [
        (24000,'note_on',48,100),(24000,'note_on',55,100),(24000,'note_on',60,100),
        (168000,'note_off',48,0),(168000,'note_off',55,0),(168000,'note_off',60,0)]))
    report={'format':1,'rate':48000,'frames':288000,'block':256,'model':'TI2',
            'events_sha256':hashlib.sha256(events.read_bytes()).hexdigest(),
            'calibration':calibration,
            'archive_sha256':manifest['archive_sha256'],
            'firmware_sha256':hashlib.sha256(args.firmware.read_bytes()).hexdigest(),
            'reference_binary_sha256':hashlib.sha256(args.renderer.read_bytes()).hexdigest(),
            'selection':'bank-first then greedy unsupported-feature coverage',
            'native_audio_status':'render_separately_with_render_native_bank_partial_mapping',
            'patches':[]}
    for patch in patches:
        target=args.output/f"{patch['id']}-ostirus.wav"
        source=args.bank/patch['reference_sysex']
        command=[str(args.renderer.resolve()),'render',str(args.firmware.resolve()),
                 str(source.resolve()),str(events.resolve()),'48000','288000','256',str(target.resolve())]
        readback={}
        if args.expected_readbacks:
            state=args.output/f"{patch['id']}-state.syx"
            command.append(str(state.resolve()))
        with (args.output/f"{patch['id']}.log").open('w') as log:
            subprocess.run(command,stdout=log,stderr=log,check=True)
        diagnostics=check_reference_log(args.output/f"{patch['id']}.log",require_mmu=args.require_mmu)
        if args.expected_readbacks:
            expected=(args.expected_readbacks/f"{patch['id']}.syx").read_bytes()
            name, raw=decode_single(expected)
            if name!=patch['name'] or raw[0]!=12 or current_single(state.read_bytes(),name)!=expected:
                raise ValueError(f"Original post-load readback differs: {patch['id']}")
            readback={'state_sha256':hashlib.sha256(state.read_bytes()).hexdigest(),
                      'expected_version12_sha256':hashlib.sha256(expected).hexdigest()}
        rate,audio=read_wav(target)
        if rate!=48000 or len(audio)!=288000:raise ValueError('Reference length/rate mismatch')
        summary=stats(audio)
        if summary['silent']:raise ValueError('Silent reference')
        report['patches'].append({**patch,'wav':target.name,'stats':summary,'reference_log':diagnostics,
                                  'wav_sha256':hashlib.sha256(target.read_bytes()).hexdigest(),**readback})
        (args.output/'reference-manifest.json').write_text(json.dumps(report,indent=2)+'\n')
        print(f"Rendered {patch['id']} {patch['name']}",flush=True)


if __name__=='__main__':main()
