"""Build only the Virion-specific SDK deadline adapter; never time it here."""
import argparse,json,os,platform,shutil,subprocess
from pathlib import Path
from dsp_lab.workspace import run_case
from dsp_lab.provenance import bundle_hashes,sha256,toolchain,write_json
from dsp_lab.cpp import get_include

repo=Path(__file__).resolve().parents[3]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source-root',type=Path,required=True)
parser.add_argument('--sdk',type=Path,required=True)
parser.add_argument('--f0-include',type=Path,required=True)
parser.add_argument('--output',type=Path,required=True)
parser.add_argument('--probe-source',type=Path,default=repo/'tests/unison_deadline_probe.cpp')
args=parser.parse_args();root=args.source_root.resolve();sdk=args.sdk.resolve();output=args.output.resolve()
probe=args.probe_source.resolve(strict=True)
assert (root/'tests/mpc_engine_thread_test.cpp').is_file()
assert (args.f0_include/'dsp_lab/rt_spsc_queue.hpp').is_file()
assert (get_include()/'dsp_lab/callback_cadence.hpp').is_file()
assert not (args.f0_include/'dsp_lab/callback_cadence.hpp').exists()
compiler=shutil.which('c++');assert compiler
command=[compiler,'-std=c++17','-O2','-Wall','-Wextra','-Werror','-pedantic',
 '-I'+str(args.f0_include.resolve()),'-I'+str(get_include()),'-I'+str(sdk/'framework'),
 '-DVIRION_DEADLINE_FIXTURE="'+str(root/'tests/mpc_engine_thread_test.cpp')+'"',
 str(probe),str(root/'tests/allocation_probe.cpp'),'-o',str(output)]
if platform.system()=='Darwin':
 sdkroot=Path(subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip())
 command[1:1]=['-isystem',str(sdkroot/'usr/include/c++/v1')]
output.parent.mkdir(parents=True,exist_ok=True)
def source_closure():
    return {'runtime_headers':bundle_hashes(root/'include/virion'),
            'wrapper_sources':bundle_hashes(root/'mpc/Virion/src'),
            'fixture':sha256(root/'tests/mpc_engine_thread_test.cpp'),
            'allocation_probe':sha256(root/'tests/allocation_probe.cpp'),
            'adapter':sha256(probe)}
manifest={'scope':'build-only; no callback performance comparison or device actions',
 'build_recipe_sha256':sha256(Path(__file__)),
 'dsp_lab_tools':toolchain(),'source_root':str(root),'source_commit':subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD'],text=True).strip(),
 'source_status':subprocess.check_output(['git','-C',str(root),'status','--short'],text=True),
 'source_closure_before':source_closure(),
 'runtime_f0_include':str(args.f0_include.resolve()),'tools_include':str(get_include()),'compile_argv':command,
 'compiler':subprocess.check_output([compiler,'--version'],text=True).splitlines()[0],
 'sdk_commit':subprocess.check_output(['git','-C',str(sdk),'rev-parse','HEAD'],text=True).strip(),
 'sources':{str(p):sha256(p) for p in [probe,root/'tests/mpc_engine_thread_test.cpp',root/'mpc/Virion/src/Virion.cpp',root/'include/virion/engine.hpp']},
 'headers':{'f0/runtime_smoothing.hpp':sha256(args.f0_include/'dsp_lab/runtime_smoothing.hpp'),
 'f0/rt_spsc_queue.hpp':sha256(args.f0_include/'dsp_lab/rt_spsc_queue.hpp'),
 'f0/capture_pcm.hpp':sha256(args.f0_include/'dsp_lab/capture_pcm.hpp'),
 'tools/callback_cadence.hpp':sha256(get_include()/'dsp_lab/callback_cadence.hpp'),
 'tools/runtime_profile.hpp':sha256(get_include()/'dsp_lab/runtime_profile.hpp')}}
write_json(output.with_suffix('.build.json'),manifest)
with output.with_suffix('.build.log').open('w') as log:
 result=run_case(command,stdout=log,stderr=subprocess.STDOUT,check=False,timeout=180)
manifest['build_exit_code']=result.returncode
manifest['source_closure_after']=source_closure()
manifest['source_quiescent_at_boundaries']=manifest['source_closure_before']==manifest['source_closure_after']
if result.returncode==0:manifest['binary_sha256']=sha256(output)
write_json(output.with_suffix('.build.json'),manifest)
print(json.dumps({'build_exit_code':result.returncode,'output':str(output),'binary_sha256':manifest.get('binary_sha256')}))
raise SystemExit(result.returncode if result.returncode else (0 if manifest['source_quiescent_at_boundaries'] else 2))
