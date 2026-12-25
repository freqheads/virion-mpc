#!/usr/bin/env python3
"""Build, verify and optionally package the real Virion standalone MPC plugin.

Usage: .venv/bin/python scripts/build_mpc.py --sdk /path/to/mpc-plugin-builder-sdk --package
Requires a C++17 compiler, Pillow and the SDK's Zig toolchain.
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

from package_mpc_factory_xpl import FACTORY_PROGRAMS, PROFILE_FILE, PROFILE_MARKER

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT/'mpc/Virion'


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk',type=Path,required=True)
    parser.add_argument('--target',choices=['native','all'],default='all')
    parser.add_argument('--package',action='store_true')
    parser.add_argument('--dense-wavetable-paths',action='store_true',help='generate local 100-slice Path references from the installed wavetable resources')
    parser.add_argument('--full-host-parameters',action='store_true',help='retain the legacy VST parameter list in the standalone MPC package')
    parser.add_argument('--ti2-oscillators',type=Path,help='private extracted 48 kHz oscillator tables')
    parser.add_argument('--ti2-waves',type=Path,help='private extracted original wave library')
    parser.add_argument('--ti2-envelopes',type=Path,help='private extracted envelope tables')
    parser.add_argument('--ti2-filters',type=Path,help='private extracted filter tables')
    parser.add_argument('--ti2-arp',type=Path,help='private extracted arpeggiator patterns')
    args=parser.parse_args();sdk=args.sdk.resolve()
    if args.package and args.target!='all':parser.error('--package requires --target all')
    if args.dense_wavetable_paths and args.target!='all':parser.error('--dense-wavetable-paths requires --target all')
    if not (sdk/'framework/mpc_plugin.h').exists():parser.error('SDK framework not found')
    (ROOT/'build').mkdir(exist_ok=True)
    (PROJECT/'build').mkdir(exist_ok=True)
    # This optional local resource stays ignored with the other personal tables.
    filter_resource=ROOT/'private/filter-integration/ti2-filter-v2.tables'
    if filter_resource.exists():shutil.copy2(filter_resource,PROJECT/'Content/ti2-filter.tables')
    effect_resource=ROOT/'private/ti2-effect-presets/extracted/ti2-effect-presets.tables'
    if effect_resource.exists():shutil.copy2(effect_resource,PROJECT/'Content/ti2-effect-presets.tables')
    if bool(args.ti2_oscillators)!=bool(args.ti2_waves):parser.error('--ti2-oscillators and --ti2-waves must be supplied together')
    resources=[(args.ti2_oscillators,'ti2-oscillators.tables'),(args.ti2_waves,'ti2-waves.t2w'),
               (args.ti2_envelopes,'ti2-envelope.tables'),(args.ti2_filters,'ti2-filter.tables'),(args.ti2_arp,'ti2-arpeggiator.patterns')]
    for source,_ in resources:
        if source and not source.is_file():parser.error(f'resource not found: {source}')
    for source,name in resources:
        if source:
            destination=PROJECT/'Content'/name
            if source.resolve()!=destination.resolve():shutil.copy2(source,destination)
    log=ROOT/'build/mpc-validation.txt'
    compiler=shutil.which('c++') or shutil.which('g++')
    if not compiler:parser.error('a C++17 compiler is required')
    from dsp_lab.cpp import get_include, include_flags
    if not (Path(get_include())/'dsp_lab'/'rt_spsc_queue.hpp').is_file():
        parser.error('Install requirements-dsp-lab.txt to build MPC Engine Thread support')
    flags=include_flags()+['-std=c++17','-O2','-Wall','-Wextra','-Werror','-pedantic']
    if platform.system()=='Darwin':
        sdkroot=Path(subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip())
        include=sdkroot/'usr/include/c++/v1'
        if include.exists():flags+=['-isystem',str(include)]
    env=os.environ.copy()
    env['ZIG_GLOBAL_CACHE_DIR']=str(ROOT/'build/zig-global')
    env['ZIG_LOCAL_CACHE_DIR']=str(ROOT/'build/zig-local')
    env['MPC_PLUGIN_FOLDER']=str(PROJECT)
    env['MPC_PLUGIN_SDK']=str(sdk)
    def run(command,environment=None):
        result=subprocess.run([str(x) for x in command],cwd=ROOT,env=environment or env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        print(result.stdout,end='',flush=True)
        with log.open('a') as output:output.write(result.stdout)
        if result.returncode:raise subprocess.CalledProcessError(result.returncode,command)
        return result.stdout
    log.write_text('Virion MPC build and validation\n')
    run([compiler,*flags,ROOT/'scripts/dump_mpc_fields.cpp','-o',ROOT/'build/dump-mpc-fields'])
    fields=subprocess.check_output([str(ROOT/'build/dump-mpc-fields')],text=True)
    (ROOT/'build/mpc-fields.json').write_text(fields)
    catalog=subprocess.check_output([str(ROOT/'build/dump-mpc-fields'),'--presets',str(ROOT/'presets/ti-edm')],text=True)
    (ROOT/'build/mpc-presets.json').write_text(catalog)
    run([sys.executable,ROOT/'scripts/configure_mpc.py',ROOT/'build/mpc-fields.json'])
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'mpc-skin/scripts/render_mpc_preview.cpp','-o',ROOT/'build/render-mpc-preview'])
    preview=subprocess.check_output([str(ROOT/'build/render-mpc-preview')],env=env,text=True)
    (PROJECT/'build/preview-values.json').write_text(preview)
    run([sys.executable,ROOT/'mpc-skin/scripts/build_mpc_skin.py','--sdk',sdk,'--native-tabs'])
    run([sys.executable,'-m','dsp_lab.cpp',sdk,PROJECT,'--target',args.target])
    # The native-control profile ships only images referenced by its TUI.
    # Gallery backdrops and obsolete filmstrips remain build inputs, not device
    # resources. Reuse the SDK's JSON walker for its native skin format.
    runtime_skins=PROJECT/'build/FreqHeads - VST - Virion/Plugin Skins'
    compact_runtime=args.target=='all' and not args.full_host_parameters
    if args.target=='all' and runtime_skins.is_dir():
        profile=runtime_skins.parent/'Content/virion-wavetable-paths.profile'
        profile.unlink(missing_ok=True)
        if args.dense_wavetable_paths:
            samples=ROOT/'build/dense-wavetable-samples.json'
            with samples.open('w') as file:
                subprocess.run([str(ROOT/'build/render-mpc-preview'),'--dense-table-samples'],env=env,stdout=file,check=True)
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_dense_skin.py','--sdk',sdk,
                 '--tui',runtime_skins/'TUI.json','--parameters',PROJECT/'parameters.json','--samples',samples])
            profile.write_text('VIRION_WAVETABLE_PATHS_1\n')
        if compact_runtime:
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_host_parameters.py','--sdk',sdk,
                 '--plugin',runtime_skins.parent,'--parameters',PROJECT/'parameters.json'])
        spec=importlib.util.spec_from_file_location('virion_sdk_validation',sdk/'tools/validate.py')
        sdk_validation=importlib.util.module_from_spec(spec);spec.loader.exec_module(sdk_validation)
        tui=json.loads((runtime_skins/'TUI.json').read_text())
        if tui['pageData']['componentDefinitions']['importFiles']:
            raise ValueError('The Virion native image budget requires its self-contained generated TUI')
        image_keys=('/filmStrip','/image','/onImage','/offImage','/foregroundImage','/backgroundImage','/thumbImage','/revealedImage','/inactiveImage','/peakImage','/rmsImage')
        images={value for path,value in sdk_validation.walk(tui) if isinstance(value,str) and value and path.endswith(image_keys)}
        for image in runtime_skins.rglob('*.png'):
            if image.relative_to(runtime_skins).as_posix() not in images:image.unlink()
        from PIL import Image
        payload=[]
        for name in sorted(images):
            image=runtime_skins/name
            if not image.is_file():raise ValueError('Missing native skin resource: '+name)
            with Image.open(image) as bitmap:payload.append(dict(image=name,width=bitmap.width,height=bitmap.height,decoded_bytes=bitmap.width*bitmap.height*4))
        decoded=sum(item['decoded_bytes'] for item in payload)
        (ROOT/'build/native-skin-images.json').write_text(json.dumps(dict(decoded_png_bytes=decoded,limit_bytes=10_000_000,images=payload),indent=2)+'\n')
        if decoded>=10_000_000:raise ValueError(f'Native skin PNG budget exceeded: {decoded} >= 10000000 bytes')
        print(f'Native MPC skin: {len(payload)} shared images, {decoded} decoded PNG bytes (limit 10000000).',flush=True)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_adapter_test.cpp',ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/mpc-adapter-test'])
    fixture=ROOT/'build/mpc-test-fixture';(fixture/'Content/Presets').mkdir(parents=True,exist_ok=True)
    for bank in (PROJECT/'Content/Presets').glob('*.mid'):shutil.copy2(bank,fixture/'Content/Presets'/bank.name)
    testenv=env.copy();testenv['MPC_PLUGIN_FOLDER']=str(fixture)
    run([ROOT/'build/mpc-adapter-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/key_mode_adapter_test.cpp','-o',ROOT/'build/key-mode-adapter-test'])
    run([ROOT/'build/key-mode-adapter-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_engine_thread_test.cpp',
         ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/mpc-engine-thread-test'])
    run([ROOT/'build/mpc-engine-thread-test'],environment=testenv)
    run([ROOT/'build/mpc-engine-thread-test','--unpaced-host'],
        environment=dict(testenv,VIRION_SYNC_HOST_TEST='1'))
    with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='mpc-xpl-fixture-') as path:
        xpl_fixture=Path(path)
        shutil.copytree(fixture/'Content/Presets',xpl_fixture/'Content/Presets')
        (xpl_fixture/'Content'/PROFILE_FILE).write_bytes(PROFILE_MARKER)
        xpl_env=env.copy();xpl_env['MPC_PLUGIN_FOLDER']=path
        run([ROOT/'build/mpc-adapter-test','--factory-xpl-test'],environment=xpl_env)
    run([compiler,*flags,ROOT/'tests/native_output_rate_test.cpp',ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/native-output-rate-test'])
    run([ROOT/'build/native-output-rate-test'])
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_native_resources_test.cpp',ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/mpc-native-resources-test'])
    run([ROOT/'build/mpc-native-resources-test','--missing'],environment=testenv)
    if all((PROJECT/'Content'/name).is_file() for name in ['ti2-oscillators.tables','ti2-waves.t2w']):
        native_fixture=ROOT/'build/mpc-native-test-fixture'
        if native_fixture.exists():shutil.rmtree(native_fixture)
        shutil.copytree(PROJECT/'Content',native_fixture/'Content')
        native_env=env.copy();native_env['MPC_PLUGIN_FOLDER']=str(native_fixture)
        run([ROOT/'build/mpc-native-resources-test'],environment=native_env)
        run([ROOT/'build/mpc-engine-thread-test','--actual-resources'],environment=native_env)
        run([ROOT/'build/mpc-adapter-test','--factory-preset-resources-test'],environment=native_env)
        for test in ('--held-wavetable-position-test','--native-wavetable-surface-test'):
            run([ROOT/'build/mpc-adapter-test',test],environment=native_env)
        if args.dense_wavetable_paths:
            dense_env=env.copy();dense_env['MPC_PLUGIN_FOLDER']=str(runtime_skins.parent)
            run([ROOT/'build/mpc-adapter-test','--native-wavetable-path-test'],environment=dense_env)

    run([compiler,*flags,ROOT/'tests/mpc_filter_visual_test.cpp','-o',ROOT/'build/mpc-filter-visual-test'])
    run([ROOT/'build/mpc-filter-visual-test'])
    run([compiler,*flags,ROOT/'tests/ti_filter_controls_test.cpp','-o',ROOT/'build/ti-filter-controls-test'])
    run([ROOT/'build/ti-filter-controls-test'])
    run([sys.executable,ROOT/'mpc-skin/tests/mpc_skin_test.py','--sdk',sdk,'--native-tabs'])
    run([sys.executable,ROOT/'mpc-skin/tests/mpc_static_panels_test.py'])
    native=PROJECT/'build/native'/('virion.dylib' if platform.system()=='Darwin' else 'virion.dll' if platform.system()=='Windows' else 'virion.so')
    host=sdk/'.sdk-tools'/('host_sim.exe' if platform.system()=='Windows' else 'host_sim')
    # The SDK's correctness pass renders unpaced. The engine-thread test above
    # exercises the actual worker, latency and queue recovery separately.
    offline_host_env=dict(env,VIRION_SYNC_HOST_TEST='1')
    run([host,native,'test','--seconds','3','--wav',ROOT/'build/virion-mpc-host.wav'],environment=offline_host_env)
    if args.target=='all':
        folder=PROJECT/'build/FreqHeads - VST - Virion'
        if (folder/'Content'/PROFILE_FILE).exists() or (folder/'Presets').exists():
            raise ValueError('The default MPC bundle must use the built-in factory catalogue')
        if compact_runtime:
            compact_env=dict(env,MPC_PLUGIN_FOLDER=str(folder))
            run([ROOT/'build/mpc-adapter-test','--compact-host-parameter-test'],environment=compact_env)
            compact_params=ROOT/'build/mpc-compact-params.json'
            with compact_params.open('w') as file:
                subprocess.run([host,native,'dump'],env=compact_env,stdout=file,check=True)
            if json.loads(compact_params.read_text())['numPrograms']!=FACTORY_PROGRAMS:
                raise ValueError(f'The default MPC bundle must expose its {FACTORY_PROGRAMS} built-in factory presets')
            run([sys.executable,sdk/'tools/validate.py',folder,'--params',compact_params])
            offline_compact_env=dict(compact_env,VIRION_SYNC_HOST_TEST='1')
            run([host,native,'test','--seconds','3','--wav',ROOT/'build/virion-mpc-compact-host.wav'],environment=offline_compact_env)
        else:
            run([sys.executable,sdk/'tools/validate.py',PROJECT])
        # Preserve the framework's required notice with the compiled plugin.
        shutil.copy2(PROJECT/'README.md',folder/'README.md')
    if args.package:
        run([sys.executable,sdk/'tools/package.py',PROJECT])
        exporter=ROOT/'build/export-mpc-presets';states=ROOT/'build/mpc-preset-states'
        run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'scripts/export_mpc_presets.cpp','-o',exporter])
        run([exporter,states])
        version=json.loads((PROJECT/'plugin.json').read_text())['version']
        run([sys.executable,ROOT/'scripts/package_mpc_presets.py','--states',states,
             '--plugin-folder','/media/Samsung USB/VST2 Plugins/FreqHeads - VST - Virion',
             '--out',PROJECT/'dist'/f'virion-{version}-category-presets.zip'])
    print(f'Validation log: {log}')


if __name__=='__main__':main()
