#!/usr/bin/env python3
"""Qualify original primary distortion producers/graph and explicit word output."""
import argparse,subprocess,json,importlib.metadata,sys
from pathlib import Path
from dsp_lab.cpp import get_include
from dsp_lab.workspace import audio_workspace
from dsp_lab.provenance import sha256,write_json
from extract_effect_presets import extract,require
from extract_distortion_classic_word import recover,control_resource
from extract_distortion_primary_resource import resource as primary_resource
from extract_biquad_denominator import FIRMWARE_SHA256
from extract_main_graph_plan import recover as main_graph_rows,resource as main_graph_resource
def main():
 p=argparse.ArgumentParser(description=__doc__)
 for n in ('firmware','original-source','original-build','output'):p.add_argument('--'+n,type=Path,required=True)
 modes=p.add_mutually_exclusive_group()
 modes.add_argument('--primary-stream',action='store_true')
 modes.add_argument('--hard-live',action='store_true')
 p.add_argument('--ubsan',action='store_true');p.add_argument('--live-context',type=Path);p.add_argument('--epoch',type=int,default=0);p.add_argument('--core',type=int,choices=(0,1),default=0);a=p.parse_args();require(not a.output.exists(),'Use a fresh receipt');root=Path(__file__).resolve().parents[1]
 sys.path.insert(0,str(root/'comparison'));from reference_diagnostics import check_reference_log
 if a.primary_stream and a.live_context:p.error('--primary-stream uses only the certified immutable resource, without a live snapshot')
 if a.hard_live and a.live_context:p.error('--hard-live authors both current physical images independently of a snapshot')
 require(sha256(a.firmware)==FIRMWARE_SHA256,'Unexpected firmware');_,_,memory,origin=extract(a.firmware.read_bytes());payload,recipe=recover(memory,a.live_context,a.epoch,a.core)
 report=dict(**origin,scope='Primary distortion56B39 selectors1–4/common56B80: exact scalar producers, audio/gates/histories and typed explicit word-output admission. Actual graph/control scheduling and live snapshot publication remain caller prerequisites; no automatic/full-preset claim',runs=[],dsp_lab=json.loads(importlib.metadata.distribution('freqheads-dsp-lab').read_text('direct_url.json')))
 if a.primary_stream:report['scope']='Soft2/Medium3 original graph/sample stream and ordinary native Effects/Engine runtime; other primary scalar masked-resource cohort retained separately; no full-preset parity claim'
 if a.hard_live:report['scope']='Hard4 P506DE at the signed input boundary with independent current physical images and controlled neighbor edits; no ordinary host or full-preset claim'
 cache=a.original_build/'CMakeCache.txt';require(cache.is_file(),'Reference build cache provenance required');cache_text=cache.read_text();require('DSP56K_FORCE_INTERPRETER:BOOL=ON' in cache_text and 'DSP56300_DEBUGGER:BOOL=OFF' in cache_text,'Require matching FORCE_INTERPRETER/DEBUGGER=0 archives');report['reference_backend']='matching_FORCE_INTERPRETER';report['reference_cache_sha256']=sha256(cache)
 def run(name,cmd,original=False):
  r=subprocess.run([str(x) for x in cmd],capture_output=True,text=True,timeout=240);report['runs'].append(dict(name=name,exit=r.returncode,stdout=r.stdout,stderr=r.stderr,command=[str(x) for x in cmd]));print(name,r.returncode,flush=True)
  if r.returncode:raise RuntimeError(name)
  if original and (r.stdout.count('MMU based DSP memory setup successful')!=1 or r.stderr or 'Entering DEBUG mode' in r.stdout):raise RuntimeError('Unqualified MMU/diagnostics')
  if original:
   log=scratch/'diagnostics.log';log.write_text(r.stdout+r.stderr);diagnostics=check_reference_log(log);notices=[line.strip() for line in r.stdout.splitlines() if 'mmu' in line.lower() or 'fallback' in line.lower()];require(notices==['MemoryBuffer@213: MMU based DSP memory setup successful'] and diagnostics['emulator_faults']==0,'Unqualified original execution');diagnostics['mmu_mappings']=1;report['runs'][-1]['diagnostics']=diagnostics
 try:
  with audio_workspace() as scratch:
   resource=scratch/'classic.bin';resource.write_bytes(payload);seed=scratch/'seed';controls=scratch/'controls.bin';controls.write_bytes(control_resource(memory))
   graph=scratch/'main-graph.bin';graph.write_bytes(main_graph_resource(main_graph_rows(memory)))
   with seed.open('w') as f:
    for area,name in enumerate(('P','X','Y')):
     for at,w in memory[name].items():f.write(f'{area:x} {at:x} {w:x}\n')
    for at,w in memory['EXTERNAL'].items():f.write(f'0 {at:x} {w:x}\n')
   cpu=a.original_source/'source/cpu/dsp56300/source';libs=a.original_build/'dsp'
   flags=['-std=c++17','-Wall','-Wextra','-Werror','-pedantic','-I'+str(root/'include'),'-I'+str(get_include()),'-isystem','/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1']
   extra=['-O2','-fsanitize=undefined','-fno-sanitize-recover=all'] if a.ubsan else ['-O2'];source=root/'comparison/reference/distortion_classic_word_check.cpp';binary=scratch/'check'
   report['libraries_sha256']={str(q.relative_to(a.original_build)):sha256(q) for q in (libs/'dsp56kEmu/libdsp56kEmu.a',libs/'dsp56kBase/libdsp56kBase.a',libs/'asmjit/libasmjit.a')}
   run('original-build',['c++',*flags,*extra,'-DDSP56K_FORCE_INTERPRETER','-DDSP56300_DEBUGGER=0','-DASMJIT_STATIC','-isystem',cpu,'-isystem',cpu/'asmjit/src',source,libs/'dsp56kEmu/libdsp56kEmu.a',libs/'dsp56kBase/libdsp56kBase.a',libs/'asmjit/libasmjit.a','-lpthread','-o',binary])
   report['source_sha256']=sha256(source);report['binary_sha256']=sha256(binary);report['resource_sha256']=sha256(resource);report['recipe']=recipe
   report['driver_sha256']=sha256(Path(__file__));report['extractor_sha256']=sha256(root/'research/extract_distortion_classic_word.py');report['controls_sha256']=sha256(controls);report['headers_sha256']={n:sha256(root/'include/virion'/n) for n in ('ti2_distortion_classic_word.hpp','ti2_distortion_classic_controls.hpp','ti2_distortion_classic_graph.hpp','ti2_word_output_resources.hpp','ti2_word_output_runtime.hpp','ti2_word_output_plan.hpp')}
   mode=['--primary-stream'] if a.primary_stream else ['--hard-live'] if a.hard_live else []
   run('original-test',[binary,seed,resource,controls,*mode],True)
   if a.hard_live:
    source=root/'tests/ti2_distortion_classic_graph_test.cpp';native=scratch/'live-hard-graph'
    report['native_source_sha256']=sha256(source)
    run('native-build',['c++',*flags,*extra,source,root/'tests/allocation_probe.cpp','-o',native])
    run('native-synthetic',[native])
    run('native-original-resource',[native,resource,controls,graph])
    return
   if a.primary_stream:
    bundle=scratch/'primary-bus.bin';bundle_payload,bundle_recipe=primary_resource(memory);bundle.write_bytes(bundle_payload);report['bus_resource_sha256']=sha256(bundle);report['bus_recipe']=bundle_recipe
    for stem,args in [('ti2_distortion_primary_stream',[resource,controls]),('ti2_distortion_primary_runtime',[bundle])]:
     source=root/'tests'/(stem+'_test.cpp');report.setdefault('primary_sources_sha256',{})[str(source.relative_to(root))]=sha256(source);native=scratch/stem;run(stem+'-build',['c++',*flags,*extra,source,root/'tests/allocation_probe.cpp','-o',native]);run(stem+'-synthetic',[native]);run(stem+'-actual',[native,*args])
    report['primary_headers_sha256']={str(q.relative_to(root)):sha256(q) for q in (root/'include/virion').glob('ti2_distortion_primary_*.hpp')}
   native=scratch/'native';source=root/'tests/ti2_distortion_classic_word_test.cpp';report['native_source_sha256']=sha256(source)
   run('native-build',['c++',*flags,*extra,source,root/'tests/allocation_probe.cpp','-o',native])
   run('native-test',[native,resource])
   for stem in ('ti2_distortion_classic_graph','ti2_word_output','ti2_analog_boost_word','ti2_character_cabinet','ti2_character_widener'):
    native=scratch/stem;source=root/'tests'/(stem+'_test.cpp');report.setdefault('native_sources_sha256',{})[stem]=sha256(source);run(stem+'-build',['c++',*flags,*extra,source,root/'tests/allocation_probe.cpp','-o',native]);run(stem+'-test',[native,*([resource,controls,graph] if stem=='ti2_distortion_classic_graph' else [graph] if stem=='ti2_word_output' else [])])
 finally:
  report['scratch_removed']=not scratch.exists();a.output.parent.mkdir(parents=True,exist_ok=True);write_json(a.output,report)
if __name__=='__main__':main()
