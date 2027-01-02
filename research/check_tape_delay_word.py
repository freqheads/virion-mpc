#!/usr/bin/env python3
"""Exact original Tape Delay1–3 node/graph and native composition checks."""
import argparse,subprocess,importlib.metadata,json
from pathlib import Path
from dsp_lab.cpp import get_include
from dsp_lab.workspace import audio_workspace
from dsp_lab.provenance import sha256,write_json
from extract_effect_presets import extract,require
from extract_biquad_denominator import FIRMWARE_SHA256
from extract_tape_delay_word import recover
from extract_distortion_classic_word import control_resource

def main():
 p=argparse.ArgumentParser(description=__doc__)
 for n in ('firmware','original-source','original-build','output'):p.add_argument('--'+n,type=Path,required=True)
 p.add_argument('--dsp-include',type=Path);p.add_argument('--ubsan',action='store_true');p.add_argument('--asan',action='store_true');p.add_argument('--force-interpreter',action='store_true');a=p.parse_args();require(not a.output.exists(),'Use a fresh receipt');require(sha256(a.firmware)==FIRMWARE_SHA256,'Unexpected firmware');root=Path(__file__).resolve().parents[1]
 _,_,memory,origin=extract(a.firmware.read_bytes());include=a.dsp_include or get_include();report=dict(**origin,scope='Tape1–3 original-node topology under controlled contexts, full-aperture memory and native word-output transaction; not automatic MIDI playback, live full-preset parity or hardware qualification',development_include_override=bool(a.dsp_include),dsp_lab=json.loads(importlib.metadata.distribution('freqheads-dsp-lab').read_text('direct_url.json')),runs=[])
 maintained=[root/'include/virion'/n for n in ('ti2_tape_delay_word.hpp','ti2_tape_delay_memory.hpp','ti2_tape_delay_graph.hpp','ti2_raw511_late_delay.hpp','ti2_classic_delay.hpp','ti2_classic_reverb.hpp','ti2_word_output_runtime.hpp','ti2_word_output_resources.hpp','ti2_word_output_plan.hpp')]+[root/'comparison/reference/tape_delay_word_check.cpp',Path(__file__),root/'research/extract_tape_delay_word.py',root/'tests/ti2_control_tape_delay_test.cpp']
 report['maintained_sha256']={str(f.relative_to(root)):sha256(f) for f in maintained};report['shared_headers_sha256']={n:sha256(include/'dsp_lab'/n) for n in ('runtime_division.hpp','runtime_addressing.hpp','runtime_memory.hpp','runtime_fixed_filters.hpp','runtime_fixed_interpolation.hpp')}
 def run(name,cmd,original=False):
  r=subprocess.run(list(map(str,cmd)),capture_output=True,text=True,timeout=240);item=dict(name=name,command=list(map(str,cmd)),exit=r.returncode,stdout=r.stdout,stderr=r.stderr);report['runs'].append(item);print(name,r.returncode,r.stdout,r.stderr,flush=True);write_json(a.output,report)
  require(r.returncode==0,name)
  if original:require(r.stdout.count('MMU based DSP memory setup successful')==1 and not r.stderr and not any(x in r.stdout.lower() for x in ('dsp 56300 error','illegal instruction','emulatorfault','memory access failed','mmu mapping failed','shm_open failed')),'Unqualified original MMU/diagnostics')
 try:
  with audio_workspace() as scratch:
   seed=scratch/'seed';tables=scratch/'tape.bin';controls=scratch/'controls.bin';payload,recipe=recover(memory);tables.write_bytes(payload);controls.write_bytes(control_resource(memory));report['recipe']=recipe;report['resource_sha256']={'tape':sha256(tables),'controls':sha256(controls)}
   with seed.open('w') as f:
    for area,name in enumerate(('P','X','Y')):
     for at,w in memory[name].items():f.write(f'{area:x} {at:x} {w:x}\n')
    for at,w in memory['EXTERNAL'].items():f.write(f'0 {at:x} {w:x}\n')
   cpu=a.original_source/'source/cpu/dsp56300/source';libs=a.original_build/'dsp';flags=['-std=c++17','-Wall','-Wextra','-Werror','-pedantic','-I'+str(root/'include'),'-I'+str(include),'-isystem','/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1'];extra=['-O1','-fsanitize=undefined','-fno-sanitize-recover=all'] if a.ubsan else ['-O2'];binary=scratch/'original'
   if a.force_interpreter:
    cache=a.original_build/'CMakeCache.txt';configuration=cache.read_text().splitlines();require('DSP56K_FORCE_INTERPRETER:BOOL=ON' in configuration and 'DSP56300_DEBUGGER:BOOL=OFF' in configuration,'Matching interpreter configuration required');provenance=a.original_build/'provenance.json';backend=json.loads(provenance.read_text());require(backend['source_stable'],'Reference build source changed');report['reference_build_provenance_sha256']=sha256(provenance);report['reference_cmake_sha256']=sha256(cache)
    for name,wanted in backend['source_sha256'].items():require(sha256(cpu/name)==wanted,'Reference source differs from build')
    for name,wanted in backend['libraries_sha256'].items():require(sha256(a.original_build/name)==wanted,'Reference archive differs from build')
    flags+=['-DDSP56K_FORCE_INTERPRETER']
   if a.asan:extra+=['-fsanitize=address']
   run('original-build',['c++',*flags,*extra,'-DDSP56300_DEBUGGER=0','-DASMJIT_STATIC','-isystem',cpu,'-isystem',cpu/'asmjit/src',root/'comparison/reference/tape_delay_word_check.cpp',libs/'dsp56kEmu/libdsp56kEmu.a',libs/'dsp56kBase/libdsp56kBase.a',libs/'asmjit/libasmjit.a','-lpthread','-o',binary]);run('original-test',[binary,seed,tables,controls],True);run('original-retained-neighbors',[binary,seed,tables,controls,'--retained-neighbors'],True);run('original-high-delay',[binary,seed,tables,controls,'--retained-neighbors','--high-delay'],True)
   for stem in ('ti2_control_tape_delay','ti2_word_output','ti2_classic_delay_word','ti2_classic_reverb','ti2_control_raw511_late_delay','ti2_distortion_rate','ti2_control_distortion_spice','ti2_filterbank_comb'):
    binary=scratch/stem;run(stem+'-build',['c++',*flags,*extra,root/'tests'/(stem+'_test.cpp'),root/'tests/allocation_probe.cpp','-o',binary]);run(stem+'-synthetic',[binary])
    if stem=='ti2_control_tape_delay':run(stem+'-original-resources',[binary,tables,controls])
   report['source_stable']=report['maintained_sha256']=={str(f.relative_to(root)):sha256(f) for f in maintained};require(report['source_stable'],'Source changed during qualification')
 finally:
  report['scratch_removed']=not scratch.exists();write_json(a.output,report)
if __name__=='__main__':main()
