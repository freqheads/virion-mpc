#!/usr/bin/env python3
"""Exact original Classic Delay0 component qualification; private firmware required."""
import argparse,subprocess,json,importlib.metadata,sys
from pathlib import Path
from dsp_lab.cpp import get_include
from dsp_lab.workspace import audio_workspace
from dsp_lab.provenance import sha256,write_json
from extract_effect_presets import extract,require
from extract_biquad_denominator import FIRMWARE_SHA256
from extract_lfo_word_resources import recover as lfo_resource
from extract_classic_delay import recover

def main():
 p=argparse.ArgumentParser(description=__doc__)
 for n in ('firmware','original-source','original-build','output'):p.add_argument('--'+n,type=Path,required=True)
 p.add_argument('--dsp-include',type=Path);p.add_argument('--ubsan',action='store_true')
 p.add_argument('--force-interpreter',action='store_true',help='Require matching qualified FORCE_INTERPRETER source and libraries')
 p.add_argument('--live-static-controls',action='store_true',help='Original live Send/feedback/Color receivers and retained native fixed-delay stream')
 p.add_argument('--moving-static-controls',action='store_true',help='Original moving time/ramp with explicit caller clock words, retained native sample stream')
 p.add_argument('--fractional-effect-tempo',action='store_true',help='Original settled Q16 tempo, Tape targets and native fixed Classic/Room target projection')
 a=p.parse_args()
 if sum((a.live_static_controls,a.moving_static_controls,a.fractional_effect_tempo))>1:p.error('Select one comparison cohort')
 if (a.live_static_controls or a.moving_static_controls or a.fractional_effect_tempo) and not a.force_interpreter:p.error('The selected cohort requires --force-interpreter')
 require(not a.output.exists(),'Use a fresh receipt');root=Path(__file__).resolve().parents[1]
 require(sha256(a.firmware)==FIRMWARE_SHA256,'Unexpected firmware');_,_,memory,origin=extract(a.firmware.read_bytes())
 report=dict(**origin,scope='Classic Delay0 positive allocated64-word branch, actual part/control/LFO/single-wrap memory semantics; not Tape1..3 or distinct Reverb subregion, normal MIDI or hardware parity',runs=[],dsp_lab=json.loads(importlib.metadata.distribution('freqheads-dsp-lab').read_text('direct_url.json')))
 report['live_static_controls']=a.live_static_controls
 report['moving_static_controls']=a.moving_static_controls
 report['fractional_effect_tempo']=a.fractional_effect_tempo
 if a.live_static_controls:report['scope']='Original live Classic Send/feedback/Color receivers and retained native fixed sample stream, independent original/native ring and histories; explicit64-word caller, no retuned-reader, bootstrap or full-preset claim'
 if a.moving_static_controls:report['scope']='Original Classic time smoothing/ramp plus live Send/feedback/Color receivers against native sample projection. Explicit rate, ramp clock, initialization/event flags, time and stereo-ratio carrier words; independent original/native retained ring and histories. Not ordinary host activation, full bootstrap or full-preset parity.'
 if a.fractional_effect_tempo:report['scope']='Original P53F50 settled Q16 tempo and Tape targets at44.1/48kHz, original P50E06/P50E47 to native fixed Classic cold targets and Room targets at48kHz. Appended original warm target/null policy with native ring/history invariance; explicit caller/rate/resource inputs, no original boot, moving-reader or complete audio/host claim. Native Room no-argument gate does not qualify actual-resource lifecycle.'
 def run(name,cmd,original=False):
  r=subprocess.run([str(x) for x in cmd],capture_output=True,text=True,timeout=240);report['runs'].append(dict(name=name,exit=r.returncode,stdout=r.stdout,stderr=r.stderr,command=[str(x) for x in cmd]));print(name,r.returncode,r.stdout,r.stderr,flush=True)
  if r.returncode:raise RuntimeError(name)
  if original and (r.stdout.count('MMU based DSP memory setup successful')!=1 or r.stderr or any(marker in r.stdout.lower() for marker in ('dsp 56300 error','illegal instruction','emulatorfault','memory access failed','mmu mapping failed'))):raise RuntimeError('Unqualified MMU/diagnostics')
  if original:
   sys.path.insert(0,str(root/'comparison'))
   from reference_diagnostics import check_reference_log
   log=scratch/'original.log';log.write_text(r.stdout+r.stderr);report['reference_diagnostics']=check_reference_log(log)
 try:
  with audio_workspace() as scratch:
   seed=scratch/'seed';lfo=scratch/'lfo.txt';lfo.write_text(lfo_resource(memory));controls=scratch/'controls.bin';payload,recipe=recover(memory);controls.write_bytes(payload);report['recipe']=recipe;report['resources_sha256']={'controls':sha256(controls),'lfo':sha256(lfo)}
   with seed.open('w') as f:
    for area,name in enumerate(('P','X','Y')):
     for at,w in memory[name].items():f.write(f'{area:x} {at:x} {w:x}\n')
    for at,w in memory['EXTERNAL'].items():f.write(f'0 {at:x} {w:x}\n')
   cpu=a.original_source/'source/cpu/dsp56300/source';libs=a.original_build/'dsp'
   libraries=[libs/n for n in ('dsp56kEmu/libdsp56kEmu.a','dsp56kBase/libdsp56kBase.a','asmjit/libasmjit.a')]
   library_hashes={str(q.relative_to(a.original_build)):sha256(q) for q in libraries}
   if a.force_interpreter:
    backend_path=a.original_build/'provenance.json';backend=json.loads(backend_path.read_text())
    require(backend['source_stable'] and backend['mode_probe']['stdout']=='PASS g_useJIT=false FORCE_INTERPRETER\n' and backend['libraries_sha256']==library_hashes,'Use matching qualified interpreter libraries')
    require(all((cpu/n).is_file() and sha256(cpu/n)==h for n,h in backend['source_sha256'].items()),'Reference source/header mismatch')
    report['backend_provenance_sha256']=sha256(backend_path)
   report['reference_backend']='matching_FORCE_INTERPRETER' if a.force_interpreter else 'historical_manual_interpreter'
   flags=['-std=c++17','-Wall','-Wextra','-Werror','-pedantic','-I'+str(root/'include'),'-I'+str(a.dsp_include or get_include()),'-isystem','/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/include/c++/v1']
   if a.force_interpreter:flags+=['-DDSP56K_FORCE_INTERPRETER']
   extra=['-O1','-fsanitize=undefined','-fno-sanitize-recover=all'] if a.ubsan else ['-O2'];source=root/('comparison/reference/effect_tempo_check.cpp' if a.fractional_effect_tempo else 'comparison/reference/classic_delay_live_controls_check.cpp' if a.live_static_controls or a.moving_static_controls else 'comparison/reference/classic_delay_check.cpp');binary=scratch/'check'
   maintained=[*sorted((root/'include/virion').glob('*.hpp')),source,root/'research/check_classic_delay.py',root/'research/extract_classic_delay.py',root/'comparison/reference_diagnostics.py',root/'tests/allocation_probe.cpp',root/'tests/allocation_probe.hpp']
   maintained+=[root/'tests'/n for n in ('ti2_classic_delay_static_test.cpp','ti2_classic_delay_static_runtime_test.cpp','ti2_classic_delay_static_fixture.hpp')] if a.live_static_controls or a.moving_static_controls or a.fractional_effect_tempo else [root/'tests/ti2_classic_delay_test.cpp']
   if a.moving_static_controls:maintained+=[root/'tests'/n for n in ('ti2_classic_delay_retune_stream_test.cpp','ti2_classic_delay_retune_runtime_test.cpp','ti2_distortion_legacy_rate_fixture.hpp')]+[root/'Makefile']
   if a.fractional_effect_tempo:maintained+=[root/'tests'/n for n in ('ti2_effect_tempo_test.cpp','ti2_control_tape_delay_test.cpp','ti2_room_reverb_test.cpp')]
   report['maintained_sha256']={str(q.relative_to(root)):sha256(q) for q in maintained}
   run('original-build',['c++',*flags,*extra,'-DDSP56300_DEBUGGER=0','-DASMJIT_STATIC','-isystem',cpu,'-isystem',cpu/'asmjit/src',source,libs/'dsp56kEmu/libdsp56kEmu.a',libs/'dsp56kBase/libdsp56kBase.a',libs/'asmjit/libasmjit.a','-lpthread','-o',binary])
   report['source_sha256']=sha256(source);report['binary_sha256']=sha256(binary)
   include=a.dsp_include or get_include();report['cpp_include']=str(include);report['shared_headers_sha256']={n:sha256(include/'dsp_lab'/n) for n in ('runtime_addressing.hpp','runtime_memory.hpp','runtime_integer.hpp','runtime_fixed_interpolation.hpp')}
   report['libraries_sha256']={str(q.relative_to(a.original_build)):sha256(q) for q in (libs/'dsp56kEmu/libdsp56kEmu.a',libs/'dsp56kBase/libdsp56kBase.a',libs/'asmjit/libasmjit.a')}
   run('original-test',[binary,seed,lfo,controls,*(['moving'] if a.moving_static_controls else [])],original=True)
   native_stems=('ti2_classic_delay_retune_stream','ti2_classic_delay_retune_runtime','ti2_classic_delay_static','ti2_classic_delay_static_runtime') if a.moving_static_controls else ('ti2_effect_tempo','ti2_classic_delay_static_runtime','ti2_control_tape_delay','ti2_room_reverb') if a.fractional_effect_tempo else ('ti2_classic_delay_static','ti2_classic_delay_static_runtime') if a.live_static_controls else ('ti2_classic_delay_word','ti2_word_output','ti2_lfo_remaining_wave','ti2_lfo_word_source')
   for stem in native_stems:
    native=scratch/stem;run(stem+'-build',['c++',*flags,*extra,root/'tests'/(stem+'_test.cpp'),root/'tests/allocation_probe.cpp','-o',native]);run(stem+'-test',[native,*([controls] if stem=='ti2_classic_delay_word' else [])])
   require(report['maintained_sha256']=={str(q.relative_to(root)):sha256(q) for q in maintained},'Maintained source changed during qualification')
   require(library_hashes=={str(q.relative_to(a.original_build)):sha256(q) for q in libraries},'Reference libraries changed during qualification')
   report['source_stable']=True
 finally:
  report['scratch_removed']=not scratch.exists();a.output.parent.mkdir(parents=True,exist_ok=True);write_json(a.output,report)
if __name__=='__main__':main()
