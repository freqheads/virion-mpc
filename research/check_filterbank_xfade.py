#!/usr/bin/env python3
"""Run original-instruction XFade control/instantiated-audio component checks.

This is a helper/cascade cohort, NOT a complete OsTIrus live-audio capture.
Private memory/plan/binary scratch is removed by DSP Lab on success or failure.
"""
import argparse
from pathlib import Path
import subprocess
from dsp_lab.provenance import sha256, write_json
from dsp_lab.workspace import audio_workspace
from extract_effect_presets import extract
from extract_biquad_denominator import resource as denominator_resource
from extract_filterbank_xfade import recover, plan, control_tables, FIRMWARE_SHA256

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware',type=Path)
    parser.add_argument('--original-source',required=True,type=Path)
    parser.add_argument('--original-build',required=True,type=Path)
    parser.add_argument('--dsp-include',required=True,type=Path)
    parser.add_argument('--denominator-include',type=Path)
    parser.add_argument('--denominator-resource',type=Path,
                        help='Existing private denominator tables; extract into scratch if omitted')
    parser.add_argument('--canonical',action='store_true',
                        help='Also compare original and relocated node registers, RAM and allocation behavior')
    parser.add_argument('--sanitize',action='store_true',help='Build the canonical check with ASan and UBSan')
    parser.add_argument('--contexts',type=int,
                        help='Override the per-rate count with 128–32768 contexts')
    parser.add_argument('--output',required=True,type=Path)
    args=parser.parse_args();root=Path(__file__).resolve().parents[1]
    if args.sanitize and not args.canonical:parser.error('--sanitize requires --canonical')
    if args.contexts is not None and not 128<=args.contexts<=32768:
        parser.error('--contexts must be between 128 and 32768')
    if sha256(args.firmware)!=FIRMWARE_SHA256:raise ValueError('Unrecognized original firmware hash')
    _,_,memory,provenance=extract(args.firmware.read_bytes());recipe=recover(memory)
    source=root/'comparison/reference/filterbank_xfade_check.cpp'
    report=dict(provenance,scope='Original helper-generated coefficients and instantiated word cascades; no full live audio or lifecycle qualification',
                canonical=args.canonical,sanitize=args.sanitize,driver_sha256=sha256(Path(__file__)),
                source_sha256=sha256(source),headers={name:sha256(root/'include/virion'/name) for name in ('ti2_filterbank_xfade.hpp','ti2_filterbank_xfade_controls.hpp','ti2_filterbank_xfade_resources.hpp','ti2_filterbank_xfade_processor.hpp')},
                denominator_headers={name:sha256((args.denominator_include or root/'include')/'virion'/name) for name in ('ti2_biquad_denominator.hpp','ti2_biquad_denominator_resources.hpp')},runs=[])
    if args.canonical:
        for name in ('ti2_canonical_filterbank_nodes.hpp','ti2_canonical_threaded_fx_graph.hpp',
                     'ti2_canonical_fx_code.hpp','ti2_canonical_tape_scalars.hpp',
                     'ti2_canonical_fixed_filter_nodes.hpp'):
            report['headers'][name]=sha256(root/'include/virion'/name)
    scratch=None
    try:
        with audio_workspace() as scratch:
            binary=scratch/'check';seed=scratch/'memory.words';tables=scratch/'control-tables.bin'
            tables.write_bytes(control_tables(memory));report['control_resource_sha256']=sha256(tables)
            denominator=args.denominator_resource
            if denominator is None:
                denominator=scratch/'denominator-tables.bin';denominator.write_bytes(denominator_resource(memory))
            report['denominator_resource_sha256']=sha256(denominator)
            cpu=args.original_source/'source/cpu/dsp56300/source'
            build=args.original_build
            flags=['-O2']
            if args.canonical:
                flags+=['-DVIRION_CHECK_CANONICAL_XFADE','-DDSP56K_FORCE_INTERPRETER']
            if args.sanitize:
                flags=['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all']+flags[1:]
            command=['/usr/bin/c++','-std=c++17',*flags,'-Wall','-Wextra','-Werror',
                     '-DDSP56300_DEBUGGER=0','-DASMJIT_STATIC','-I'+str(root/'include'),
                     '-I'+str(args.denominator_include or root/'include'),
                     '-I'+str(args.dsp_include),'-isystem',str(cpu),
                     '-isystem',str(cpu/'asmjit/src'),'-isystem','/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1',
                     str(source),str(build/'dsp/dsp56kEmu/libdsp56kEmu.a'),str(build/'dsp/dsp56kBase/libdsp56kBase.a'),
                     str(build/'dsp/asmjit/libasmjit.a'),'-lpthread','-o',str(binary)]
            report['compile']=command
            result=subprocess.run(command,capture_output=True,text=True)
            report['compile_status']=result.returncode
            report['compile_diagnostics']=result.stderr[-6000:]
            if result.returncode:raise RuntimeError('original checker build failed')
            report['binary_sha256']=sha256(binary)
            for rate,offset in ((44100,0),(48000,4)):
                rate_word=memory['EXTERNAL'][0x4f059+offset]
                with seed.open('w') as output:
                    for area,name in enumerate(('P','X','Y')):
                        for address,value in memory[name].items():output.write(f'{area:x} {address:x} {value:x}\n')
                    for address,value in memory['EXTERNAL'].items():output.write(f'0 {address:x} {value:x}\n')
                    output.write(f'2 43 {rate_word:x}\n')
                for profile in recipe['profiles']:
                    script=scratch/'nodes.plan';script.write_text(plan(profile))
                    count=args.contexts if args.contexts is not None else 20480 if rate==44100 else 128
                    result=subprocess.run([str(binary),str(seed),str(script),str(profile['selector']),str(count),str(tables),str(denominator.resolve())],capture_output=True,text=True,timeout=120)
                    mappings=result.stdout.count('MMU based DSP memory setup successful')
                    report['runs'].append(dict(rate_table_context=rate,selector=profile['selector'],seed_sha256=sha256(seed),plan_sha256=sha256(script),status=result.returncode,mmu_mappings=mappings,stdout=result.stdout,stderr=result.stderr))
                    if result.returncode or mappings!=1 or result.stderr or 'failed' in result.stdout.lower():raise RuntimeError('original XFade differential/MMU admission failed')
            report['status']='pass'
    except Exception as error:
        report['status']='fail';report['error']=str(error)
        raise
    finally:
        report['scratch_removed']=scratch is None or not scratch.exists()
        args.output.parent.mkdir(parents=True,exist_ok=True);write_json(args.output,report)
    print('PASS: eight original table-rate/helper/cascade contexts; private scratch removed')

if __name__=='__main__':main()
