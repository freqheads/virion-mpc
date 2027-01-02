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
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

from package_mpc_factory_xpl import FACTORY_PROGRAMS, PROFILE_FILE, PROFILE_MARKER

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT/'mpc/Virion'
ALL_PLOT_PROFILE='virion-all-plot-paths.profile'
ALL_PLOT_MARKER=b'VIRION_ALL_PLOT_PATHS_2\n'
ADAPTIVE_PLOT_PROFILE='virion-adaptive-plot-paths.profile'
ADAPTIVE_PLOT_MARKER=b'VIRION_ADAPTIVE_PLOT_PATHS_4\n'


def runtime_skin_images(tui, walk):
    image_keys=('/filmStrip','/image','/onImage','/offImage','/foregroundImage','/backgroundImage',
                '/thumbImage','/revealedImage','/inactiveImage','/peakImage','/rmsImage')
    return {value for path,value in walk(tui) if isinstance(value,str) and value and path.endswith(image_keys)}


def verify_packaged_skin(archive, folder_name, walk):
    prefix=f'{folder_name}/Plugin Skins/'
    with ZipFile(archive) as package:
        tui=json.loads(package.read(prefix+'TUI.json'))
        names=set(package.namelist())
        missing=sorted(name for name in runtime_skin_images(tui,walk) if prefix+name not in names)
    if missing:
        raise ValueError(f'{archive.name} is missing native skin images: '+', '.join(missing))


def compact_host_transient_reset(output):
    """Recognize the SDK simulator's comparison of one intentionally transient field."""
    lines=output.splitlines()
    failures=[line for line in lines if line.startswith('FAIL  ')]
    if (len(failures)!=2 or failures[1]!='FAIL  state round-trip: 1 parameter(s) did not come back from the saved chunk'
            or 'PASS  state round-trip: re-saved chunk is byte-identical' not in lines):
        return None
    if re.fullmatch(r'FAIL  param \d+ "Soft Knob [123]": saved \d\.\d{5} but after effSetChunk it is 0\.00000 \("0"\)',failures[0]):
        return 'a Soft Knob’s transient controller position'
    if re.fullmatch(r'FAIL  param \d+ "Soft Knob Destination Search": saved \d\.\d{5} but after effSetChunk it is \d\.\d{5} \("Search (?:sources|destinations)\.\.\."\)',failures[0]):
        return 'the discarded search draft'
    return None


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk',type=Path,required=True)
    parser.add_argument('--target',choices=['native','all'],default='all')
    parser.add_argument('--package',action='store_true')
    parser.add_argument('--dense-wavetable-paths',action='store_true',
                        help='use the 100-slice wavetable Path profile')
    parser.add_argument('--scope-paths',action='store_true',help='opt-in OSC-only Path renderer experiment; requires --dense-wavetable-paths')
    parser.add_argument('--compact-editor-paths',action='store_true',
                        help='opt-in compact OSC and FILTER Path renderer; requires --dense-wavetable-paths')
    parser.add_argument('--adaptive-plot-paths',action='store_true',
                        help='opt-in native oscillator and adaptive filter Paths with cached LFO outlines')
    parser.add_argument('--all-plot-paths',action=argparse.BooleanOptionalAction,default=False,
                        help='opt-in closed native plot Paths with 50 wavetable references')
    parser.add_argument('--full-host-parameters',action='store_true',help='retain the legacy VST parameter list in the standalone MPC package')
    parser.add_argument('--legacy-host-order',action='store_true',
                        help='retain the previous numeric ordering in the compact MPC package')
    parser.add_argument('--ti2-oscillators',type=Path,help='private extracted 48 kHz oscillator tables')
    wave_input=parser.add_mutually_exclusive_group()
    wave_input.add_argument('--ti2-waves',type=Path,help='private decoded TI2 wave library')
    wave_input.add_argument('--ti2-wave-spectra',type=Path,
                            help='private packed TI2 spectra outside MPC Content; decode using supplied or retained oscillator tables')
    parser.add_argument('--ti2-envelopes',type=Path,help='private extracted envelope tables')
    parser.add_argument('--ti2-effects',type=Path,help='private extracted effect presets and qualified room runtime/clock data')
    parser.add_argument('--ti2-filters',type=Path,help='private extracted filter tables')
    parser.add_argument('--allow-legacy-filter-tables',action='store_true',
                        help='diagnostic package only: allow older filter tables with incomplete TI2 saturation coverage')
    parser.add_argument('--ti2-arp',type=Path,help='private extracted arpeggiator patterns')
    parser.add_argument('--ti2-analog-boost',type=Path,help='private extracted 48 kHz Analog Boost tables')
    parser.add_argument('--ti2-analog-boost-word',type=Path,help='private original continuous Analog Boost resource')
    parser.add_argument('--ti2-distortion-spice',type=Path,help='private native 48 kHz spice distortion resource')
    parser.add_argument('--ti2-distortion-rate',type=Path,help='private native 48 kHz modern reducer resource')
    parser.add_argument('--ti2-distortion-legacy-rate',type=Path,help='private native 48 kHz old reducer/filter resource')
    parser.add_argument('--ti2-distortion-legacy-common',type=Path,help='private native 48 kHz Digital/Rectifier resource')
    parser.add_argument('--ti2-distortion-primary',type=Path,help='private native 48 kHz Light/Soft/Medium resource; Light needs v2')
    parser.add_argument('--ti2-distortion-common',type=Path,help='private native 48 kHz common distortion resource')
    parser.add_argument('--ti2-character',type=Path,help='private complete native TI2 Character resource')
    parser.add_argument('--ti2-phaser',type=Path,help='private extracted v2/48 kHz Phaser resource')
    parser.add_argument('--ti2-equalizer',type=Path,help='private extracted v1/48 kHz original EQ resource')
    args=parser.parse_args();sdk=args.sdk.resolve()
    if args.package and args.target!='all':parser.error('--package requires --target all')
    if args.dense_wavetable_paths and args.target!='all':parser.error('--dense-wavetable-paths requires --target all')
    if args.scope_paths and not args.dense_wavetable_paths:parser.error('--scope-paths requires --dense-wavetable-paths')
    if args.compact_editor_paths and not args.dense_wavetable_paths:
        parser.error('--compact-editor-paths requires --dense-wavetable-paths')
    if args.compact_editor_paths and args.scope_paths:
        parser.error('use one editor Path experiment at a time')
    if args.compact_editor_paths and (args.full_host_parameters or args.legacy_host_order):
        parser.error('--compact-editor-paths requires the standard grouped host mapping')
    grouped_paths_supported=(args.target=='all' and not (args.scope_paths or args.compact_editor_paths
                             or args.full_host_parameters or args.legacy_host_order))
    if args.adaptive_plot_paths and (not grouped_paths_supported or args.all_plot_paths):
        parser.error('--adaptive-plot-paths requires grouped all-target builds with no other editor Path experiment')
    closed_paths_supported=grouped_paths_supported and not args.adaptive_plot_paths
    if args.all_plot_paths and not closed_paths_supported:
        parser.error('--all-plot-paths requires all targets and standard grouped host parameters with no other editor Path experiment')
    if not (sdk/'framework/mpc_plugin.h').exists():parser.error('SDK framework not found')
    content=PROJECT/'Content'
    oscillator_tables=content/'ti2-oscillators.tables'
    packed_spectra=None
    packed_oscillators=None
    if args.ti2_wave_spectra:
        source=args.ti2_wave_spectra
        if not source.is_file():
            parser.error(f'resource not found: {source}')
        packed_spectra=source.resolve()
        resolved_content=content.resolve()
        # The SDK copies Content and follows symlinks. Check the spelling
        # and the destination, including a Content link pointing outward.
        if (packed_spectra.is_relative_to(resolved_content) or
                any(parent.resolve().is_relative_to(resolved_content) for parent in source.absolute().parents)):
            parser.error('--ti2-wave-spectra must be outside MPC Content')
        packed_oscillators=(args.ti2_oscillators or oscillator_tables).resolve()
        if not packed_oscillators.is_file():
            parser.error(f'--ti2-wave-spectra needs --ti2-oscillators or {oscillator_tables}: '
                         f'resource not found: {packed_oscillators}')
    elif bool(args.ti2_oscillators)!=bool(args.ti2_waves):
        parser.error('--ti2-oscillators and --ti2-waves must be supplied together')
    sys.path.insert(0,str(ROOT/'mpc-skin/scripts'))
    from mpc_dense_table_paths import DEFAULT_DEPTH_COUNT, HIGH_DEPTH_COUNT
    (ROOT/'build').mkdir(exist_ok=True)
    (PROJECT/'build').mkdir(exist_ok=True)
    order_profile=PROJECT/'Content/virion-parameter-order.profile'
    order_profile.unlink(missing_ok=True)
    # This optional local resource stays ignored with the other personal tables.
    filter_resource=ROOT/'private/filter-integration/ti2-filter-v2.tables'
    # A fallback must never replace a newer explicitly supplied or retained
    # resource. The old unconditional copy silently downgraded full selectors.
    if not args.ti2_filters and not (PROJECT/'Content/ti2-filter.tables').exists() and filter_resource.exists():
        shutil.copy2(filter_resource,PROJECT/'Content/ti2-filter.tables')
    effect_resource=ROOT/'private/ti2-effect-presets/extracted/ti2-effect-presets.tables'
    if not args.ti2_effects and not (PROJECT/'Content/ti2-effect-presets.tables').exists() and effect_resource.exists():
        shutil.copy2(effect_resource,PROJECT/'Content/ti2-effect-presets.tables')
    resources=[(args.ti2_oscillators,'ti2-oscillators.tables'),(args.ti2_waves,'ti2-waves.t2w'),
               (args.ti2_envelopes,'ti2-envelope.tables'),(args.ti2_effects,'ti2-effect-presets.tables'),
               (args.ti2_filters,'ti2-filter.tables'),(args.ti2_arp,'ti2-arpeggiator.patterns'),
               (args.ti2_distortion_spice,'ti2-distortion-spice.bin'),(args.ti2_distortion_rate,'ti2-distortion-rate.bin'),(args.ti2_distortion_legacy_rate,'ti2-distortion-legacy-rate.bin'),(args.ti2_distortion_legacy_common,'ti2-distortion-legacy-common.bin'),(args.ti2_distortion_primary,'ti2-distortion-primary.bin'),(args.ti2_distortion_common,'ti2-distortion-common.bin'),(args.ti2_character,'ti2-character.bin'),(args.ti2_analog_boost_word,'ti2-analog-boost-word.bin'),(args.ti2_analog_boost,'ti2-analog-boost.bin'),(args.ti2_phaser,'ti2-phaser.bin'),
               (args.ti2_equalizer,'ti2-equalizer.bin')]
    for source,_ in resources:
        if source and not source.is_file():parser.error(f'resource not found: {source}')
    for source,name in resources:
        if source and not (args.ti2_wave_spectra and name=='ti2-oscillators.tables'):
            destination=PROJECT/'Content'/name
            if source.resolve()!=destination.resolve():shutil.copy2(source,destination)
    if args.package and not args.allow_legacy_filter_tables:
        resource=PROJECT/'Content/ti2-filter.tables'
        try:
            with resource.open() as stream:header=stream.readline().split()
        except OSError:header=[]
        if header!=['VirionFilterTables','8']:
            parser.error('Full TI2 saturation support requires VirionFilterTables 8; supply --ti2-filters with the qualified private resource. '
                         '--allow-legacy-filter-tables is only for explicitly limited diagnostic packages.')
    log=ROOT/'build/mpc-validation.txt'
    compiler=shutil.which('c++') or shutil.which('g++')
    if not compiler:parser.error('a C++17 compiler is required')
    from dsp_lab.cpp import get_include, include_flags
    engine_thread_headers = ('rt_spsc_queue.hpp', 'runtime_thread_placement.hpp')
    if any(not (Path(get_include())/'dsp_lab'/name).is_file() for name in engine_thread_headers):
        parser.error('Install requirements-dsp-lab.txt to build MPC Engine Thread support')
    flags=include_flags()+['-I'+str(ROOT/'include'),'-std=c++17','-O2','-Wall','-Wextra','-Werror','-pedantic']
    if platform.system()=='Darwin':
        sdkroot=Path(subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip())
        include=sdkroot/'usr/include/c++/v1'
        if include.exists():flags+=['-isystem',str(include)]
    env=os.environ.copy()
    env['ZIG_GLOBAL_CACHE_DIR']=str(ROOT/'build/zig-global')
    env['ZIG_LOCAL_CACHE_DIR']=str(ROOT/'build/zig-local')
    env['MPC_PLUGIN_FOLDER']=str(PROJECT)
    env['MPC_PLUGIN_SDK']=str(sdk)
    def run(command,environment=None,*,allow_transient_ui_reset=False):
        result=subprocess.run([str(x) for x in command],cwd=ROOT,env=environment or env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        print(result.stdout,end='',flush=True)
        with log.open('a') as output:output.write(result.stdout)
        if result.returncode:
            # The compact adapter exercises MIDI reset and saved routes, and
            # verifies that Matrix recall restores the selection and clears
            # the draft. The simulator also compares those live UI values.
            transient=(compact_host_transient_reset(result.stdout)
                       if allow_transient_ui_reset and result.returncode==1 else None)
            if not transient:raise subprocess.CalledProcessError(result.returncode,command)
            message=f'Validated the saved chunk. The SDK also compared {transient}.\n'
            print(message,end='',flush=True)
            with log.open('a') as output:output.write(message)
        return result.stdout
    log.write_text('Virion MPC build and validation\n')
    if packed_spectra:
        from dsp_lab.workspace import audio_workspace
        with audio_workspace() as workspace:
            decoder=workspace/'decode-ti2-wave-bank'
            decoded=workspace/'ti2-waves.t2w'
            run([compiler,*flags,ROOT/'research/decode_ti2_wave_bank.cpp','-o',decoder])
            run([decoder,packed_spectra,decoded,'--oscillator-tables',packed_oscillators])
            if packed_oscillators!=oscillator_tables.resolve():
                shutil.copy2(packed_oscillators,oscillator_tables)
            shutil.copy2(decoded,content/decoded.name)
    run([sys.executable,ROOT/'tests/build_mpc_resource_test.py'])
    run([compiler,*flags,ROOT/'scripts/dump_mpc_fields.cpp','-o',ROOT/'build/dump-mpc-fields'])
    fields=subprocess.check_output([str(ROOT/'build/dump-mpc-fields')],text=True)
    (ROOT/'build/mpc-fields.json').write_text(fields)
    catalog=subprocess.check_output([str(ROOT/'build/dump-mpc-fields'),'--presets',str(ROOT/'presets/ti-edm')],text=True)
    (ROOT/'build/mpc-presets.json').write_text(catalog)
    run([sys.executable,ROOT/'scripts/configure_mpc.py',ROOT/'build/mpc-fields.json'])
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'mpc-skin/scripts/render_mpc_preview.cpp','-o',ROOT/'build/render-mpc-preview'])
    stored_wave_plots=PROJECT/'Content/virion-wave-plots.bin'
    staged_wave_plots=ROOT/'build/virion-wave-plots.bin'
    staged_wave_plots.unlink(missing_ok=True)
    run([ROOT/'build/render-mpc-preview','--stored-wave-plots',staged_wave_plots])
    staged_wave_plots.replace(stored_wave_plots)
    preview=subprocess.check_output([str(ROOT/'build/render-mpc-preview')],env=env,text=True)
    (PROJECT/'build/preview-values.json').write_text(preview)
    run([sys.executable,ROOT/'mpc-skin/scripts/build_mpc_skin.py','--sdk',sdk,'--native-tabs'])
    run([sys.executable,'-c',
         'import sys; from pathlib import Path; from dsp_lab.cpp import run_mpc_build; '
         'raise SystemExit(run_mpc_build(Path(sys.argv[1]), sys.argv[3:], extra_flags=[sys.argv[2]]))',
         sdk,'-I'+str(ROOT/'include'),PROJECT,'--target',args.target])
    # The native-control profile ships only images referenced by its TUI.
    # Gallery backdrops and obsolete filmstrips remain build inputs, not device
    # resources. Reuse the SDK's JSON walker for its native skin format.
    runtime_skins=PROJECT/'build/FreqHeads - VST - Virion/Plugin Skins'
    compact_runtime=args.target=='all' and not args.full_host_parameters
    table_paths=False
    all_plot_paths=False
    if args.target=='all' and runtime_skins.is_dir():
        content=runtime_skins.parent/'Content'
        runtime_order_profile=content/'virion-parameter-order.profile'
        runtime_order_profile.unlink(missing_ok=True)
        profile=content/'virion-wavetable-paths.profile'
        profile.unlink(missing_ok=True)
        native_table_resources=all((content/name).is_file()
                                   for name in ('ti2-oscillators.tables','ti2-waves.t2w'))
        table_paths=(content/'ti-wavetables.vwt').is_file() or native_table_resources
        if args.dense_wavetable_paths and not table_paths:
            raise ValueError('Wavetable Path generation needs packaged wavetable resources')
        if (args.all_plot_paths or args.adaptive_plot_paths) and not native_table_resources:
            raise ValueError('Closed Path rendering needs the packaged native oscillator and wave resources')
        all_plot_paths=args.all_plot_paths
        if table_paths:
            slices=str(HIGH_DEPTH_COUNT if (args.dense_wavetable_paths or all_plot_paths or
                                           args.adaptive_plot_paths) else DEFAULT_DEPTH_COUNT)
            samples=ROOT/'build/dense-wavetable-samples.json'
            table_env=dict(env,MPC_PLUGIN_FOLDER=str(runtime_skins.parent))
            with samples.open('w') as file:
                subprocess.run([str(ROOT/'build/render-mpc-preview'),'--dense-table-samples',slices],
                               env=table_env,stdout=file,check=True)
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_dense_skin.py','--sdk',sdk,
                 '--tui',runtime_skins/'TUI.json','--parameters',PROJECT/'parameters.json',
                 '--samples',samples,'--slices',slices])
            profile.write_text('VIRION_WAVETABLE_PATHS_1\n')
        scope_profile=content/'virion-scope-paths.profile'
        scope_profile.unlink(missing_ok=True)
        if args.scope_paths:
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_scope_path_skin.py','--sdk',sdk,
                 '--tui',runtime_skins/'TUI.json','--parameters',PROJECT/'parameters.json'])
            scope_profile.write_text('VIRION_SCOPE_PATHS_1\n')
        editor_profile=content/'virion-editor-paths.profile'
        editor_profile.unlink(missing_ok=True)
        if args.compact_editor_paths:
            baseline_tui=ROOT/'build/compact-editor-baseline.json'
            shutil.copy2(runtime_skins/'TUI.json',baseline_tui)
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_editor_path_skin.py','--sdk',sdk,
                 '--tui',runtime_skins/'TUI.json','--parameters',PROJECT/'parameters.json'])
            editor_profile.write_text('VIRION_EDITOR_PATHS_1\n')
        all_plot_profile=content/ALL_PLOT_PROFILE
        all_plot_profile.unlink(missing_ok=True)
        if all_plot_paths:
            baseline_tui=ROOT/'build/all-plot-baseline.json'
            shutil.copy2(runtime_skins/'TUI.json',baseline_tui)
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_all_plot_path_skin.py','--sdk',sdk,
                 '--tui',runtime_skins/'TUI.json','--parameters',PROJECT/'parameters.json'])
            all_plot_profile.write_bytes(ALL_PLOT_MARKER)
        adaptive_profile=content/ADAPTIVE_PLOT_PROFILE
        adaptive_profile.unlink(missing_ok=True)
        if args.adaptive_plot_paths:
            baseline_tui=ROOT/'build/adaptive-plot-baseline.json'
            scalar_oscillator_tui=ROOT/'build/adaptive-scalar-oscillators.json'
            shutil.copy2(runtime_skins/'TUI.json',baseline_tui)
            lfo_samples=ROOT/'build/lfo-plot-samples.json'
            with lfo_samples.open('w') as file:
                subprocess.run([str(ROOT/'build/render-mpc-preview'),'--lfo-plot-samples'],
                               env=table_env,stdout=file,check=True)
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_adaptive_plot_skin.py','--sdk',sdk,
                 '--tui',runtime_skins/'TUI.json','--parameters',PROJECT/'parameters.json',
                 '--lfo-samples',lfo_samples,'--scalar-oscillator-baseline-out',scalar_oscillator_tui])
            adaptive_profile.write_bytes(ADAPTIVE_PLOT_MARKER)
        if compact_runtime:
            order_args=[] if args.legacy_host_order else ['--group-by-prefix']
            if args.compact_editor_paths or all_plot_paths or args.adaptive_plot_paths:
                order_args.extend(('--preserve-grouped-slots-from',baseline_tui))
            if args.adaptive_plot_paths:
                scalar_profile=ROOT/'build/adaptive-plot-baseline.profile'
                order_args.extend(('--retire-unused-plots','--baseline-profile-out',scalar_profile,
                                   '--preserve-adaptive-oscillator-slots-from',scalar_oscillator_tui))
            run([sys.executable,ROOT/'mpc-skin/scripts/mpc_host_parameters.py','--sdk',sdk,
                 '--plugin',runtime_skins.parent,'--parameters',PROJECT/'parameters.json',*order_args])
        spec=importlib.util.spec_from_file_location('virion_sdk_validation',sdk/'tools/validate.py')
        sdk_validation=importlib.util.module_from_spec(spec);spec.loader.exec_module(sdk_validation)
        tui=json.loads((runtime_skins/'TUI.json').read_text())
        if tui['pageData']['componentDefinitions']['importFiles']:
            raise ValueError('The Virion native image budget requires its self-contained generated TUI')
        images=runtime_skin_images(tui,sdk_validation.walk)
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
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_user_patches_test.cpp',
         '-o',ROOT/'build/mpc-user-patches-test'])
    # DSP Lab owns the disposable multi-drive fixture and its cleanup.
    run([sys.executable,'-m','dsp_lab','run','--',ROOT/'build/mpc-user-patches-test','{audio_dir}'])
    run([compiler,*flags,ROOT/'tests/preset_favorites_store_test.cpp','-o',ROOT/'build/preset-favorites-store-test'])
    run([sys.executable,'-m','dsp_lab','run','--',ROOT/'build/preset-favorites-store-test','{audio_dir}'])
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_adapter_test.cpp',ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/mpc-adapter-test'])
    fixture=ROOT/'build/mpc-test-fixture';(fixture/'Content/Presets').mkdir(parents=True,exist_ok=True)
    for bank in (PROJECT/'Content/Presets').glob('*.mid'):shutil.copy2(bank,fixture/'Content/Presets'/bank.name)
    init=PROJECT/'Content/Presets/Init.syx'
    fixture_init=fixture/'Content/Presets/Init.syx'
    if init.is_file():shutil.copy2(init,fixture_init)
    else:fixture_init.unlink(missing_ok=True)
    for resource, flag in (('ti2-envelope.tables','--ti2-envelopes'),('ti2-phaser.bin','--ti2-phaser'),
                           ('ti2-analog-boost-word.bin','--ti2-analog-boost-word'),
                           ('ti2-distortion-common.bin','--ti2-distortion-common'),
                           ('ti2-distortion-rate.bin','--ti2-distortion-rate'),
                           ('ti2-distortion-legacy-rate.bin','--ti2-distortion-legacy-rate'),
                           ('ti2-distortion-legacy-common.bin','--ti2-distortion-legacy-common'),
                           ('ti2-distortion-primary.bin','--ti2-distortion-primary'),
                           ('ti2-distortion-spice.bin','--ti2-distortion-spice'),
                           ('ti2-character.bin','--ti2-character'),
                           ('ti2-equalizer.bin','--ti2-equalizer')):
        source=PROJECT/'Content'/resource
        if not source.is_file():
            raise RuntimeError(f'Native adapter validation requires {flag} /path/to/{resource}')
        shutil.copy2(source,fixture/'Content'/resource)
    testenv=env.copy();testenv['MPC_PLUGIN_FOLDER']=str(fixture)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_common_distortion_test.cpp',ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/mpc-common-distortion-test'])
    run([ROOT/'build/mpc-common-distortion-test'],environment=testenv)
    run([ROOT/'build/mpc-common-distortion-test','--modern-reducers'],environment=testenv)
    run([ROOT/'build/mpc-common-distortion-test','--spice'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--oscillator-output-admission-unready'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--native-pitch-coordinate-test'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--native-distortion-coordinate-test'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--cold-oscillator-plots-test'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--native-eq-response-test'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--preset-feature-state-test'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--patch-category-readouts-test'],environment=testenv)
    run([ROOT/'build/mpc-adapter-test','--soft-destination-picker-test'],environment=testenv)
    run([compiler,*flags,ROOT/'tests/soft_destination_picker_test.cpp','-o',ROOT/'build/soft-destination-picker-test'])
    run([ROOT/'build/soft-destination-picker-test'])
    run([ROOT/'build/mpc-adapter-test','--patch-volume-state-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),
         ROOT/'tests/ti2_performance_matrix_adapter_test.cpp',ROOT/'tests/allocation_probe.cpp',
         '-o',ROOT/'build/ti2-performance-matrix-adapter-test'])
    run([ROOT/'build/ti2-performance-matrix-adapter-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),
         ROOT/'tests/ti2_controller_lifecycle_adapter_test.cpp',ROOT/'tests/allocation_probe.cpp',
         '-o',ROOT/'build/ti2-controller-lifecycle-adapter-test'])
    run([ROOT/'build/ti2-controller-lifecycle-adapter-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),'-I'+str(ROOT/'include'),
         ROOT/'tests/preset_library_order_test.cpp',
         '-o',ROOT/'build/preset-library-order-test'])
    run([ROOT/'build/preset-library-order-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/preset_browser_test.cpp',
         ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/preset-browser-test'])
    run([ROOT/'build/preset-browser-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/key_mode_adapter_test.cpp','-o',ROOT/'build/key-mode-adapter-test'])
    run([ROOT/'build/key-mode-adapter-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/poly_glide_bank_test.cpp',
         ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/poly-glide-bank-test'])
    run([ROOT/'build/poly-glide-bank-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/ti2_classic_delay_workers_test.cpp',
         ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/ti2-classic-delay-workers-test'])
    run([ROOT/'build/ti2-classic-delay-workers-test'],environment=testenv)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_engine_thread_test.cpp',
         ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/mpc-engine-thread-test'])
    run([ROOT/'build/mpc-engine-thread-test'],environment=testenv)
    run([ROOT/'build/mpc-engine-thread-test','--worker-placement'],environment=testenv)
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
    with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='mpc-legacy-rate-fixture-') as path:
        rate_content=Path(path)/'Content'
        shutil.copytree(fixture/'Content/Presets',rate_content/'Presets')
        rate_env=dict(testenv,MPC_PLUGIN_FOLDER=path)
        run([ROOT/'build/mpc-native-resources-test','--missing'],environment=rate_env)
        shutil.copy2(fixture/'Content/ti2-equalizer.bin',rate_content/'ti2-equalizer.bin')
        run([ROOT/'build/mpc-native-resources-test','--eq-only'],environment=rate_env)
    if args.scope_paths:
        run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_scope_paths_test.cpp',
             '-o',ROOT/'build/mpc-scope-paths-test'])
    if all((PROJECT/'Content'/name).is_file() for name in ['ti2-oscillators.tables','ti2-waves.t2w']):
        native_fixture=ROOT/'build/mpc-native-test-fixture'
        if native_fixture.exists():shutil.rmtree(native_fixture)
        shutil.copytree(PROJECT/'Content',native_fixture/'Content')
        native_env=env.copy();native_env['MPC_PLUGIN_FOLDER']=str(native_fixture)
        run([ROOT/'build/mpc-adapter-test','--oscillator-output-admission-ready'],environment=native_env)
        run([ROOT/'build/mpc-native-resources-test'],environment=native_env)
        run([ROOT/'build/mpc-engine-thread-test','--actual-resources'],environment=native_env)
        run([ROOT/'build/mpc-adapter-test','--factory-preset-resources-test'],environment=native_env)
        if (PROJECT/'Content/ti2-filter.tables').is_file():
            run([ROOT/'build/mpc-adapter-test','--stored-plots-test'],environment=native_env)
        for test in ('--held-wavetable-position-test','--native-wavetable-surface-test'):
            run([ROOT/'build/mpc-adapter-test',test],environment=native_env)
        if table_paths and not (args.compact_editor_paths or all_plot_paths or args.adaptive_plot_paths):
            dense_env=env.copy();dense_env['MPC_PLUGIN_FOLDER']=str(runtime_skins.parent)
            run([ROOT/'build/mpc-adapter-test','--native-wavetable-path-test'],environment=dense_env)
        if args.scope_paths:
            with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='mpc-scope-fixture-') as path:
                shutil.copytree(native_fixture/'Content',Path(path)/'Content')
                run([ROOT/'build/mpc-scope-paths-test',runtime_skins.parent,path])
        if args.compact_editor_paths:
            executable=ROOT/'build/mpc-editor-path-profile-test'
            run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_editor_path_profile_test.cpp','-o',executable])
            with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='mpc-editor-path-fixture-') as path:
                shutil.copytree(native_fixture/'Content',Path(path)/'Content')
                run([executable,runtime_skins.parent,path])
    elif args.scope_paths or args.compact_editor_paths or all_plot_paths or args.adaptive_plot_paths:
        raise ValueError('Native plot Path validation requires the actual oscillator and wave resources')

    run([compiler,*flags,ROOT/'tests/mpc_filter_visual_test.cpp','-o',ROOT/'build/mpc-filter-visual-test'])
    run([ROOT/'build/mpc-filter-visual-test'])
    run([compiler,*flags,ROOT/'tests/scope_paths_test.cpp','-o',ROOT/'build/scope-paths-test'])
    run([ROOT/'build/scope-paths-test'])
    run([compiler,*flags,ROOT/'tests/ti_filter_controls_test.cpp','-o',ROOT/'build/ti-filter-controls-test'])
    run([ROOT/'build/ti-filter-controls-test'])
    run([sys.executable,ROOT/'mpc-skin/tests/mpc_skin_test.py','--sdk',sdk,'--native-tabs'])
    run([sys.executable,ROOT/'mpc-skin/tests/mpc_static_panels_test.py'])
    run([sys.executable,ROOT/'mpc-skin/tests/mpc_parameter_catalog_test.py'])
    run([sys.executable,ROOT/'mpc-skin/tests/mpc_alias_allocation_test.py'])
    if args.scope_paths:
        run([sys.executable,ROOT/'mpc-skin/tests/scope_path_skin_test.py','--sdk',sdk])
    if all_plot_paths:
        run([sys.executable,ROOT/'mpc-skin/tests/mpc_all_plot_path_skin_test.py','--sdk',sdk])
    if args.adaptive_plot_paths:
        run([sys.executable,ROOT/'mpc-skin/tests/mpc_adaptive_plot_skin_test.py','--sdk',sdk])
    if args.compact_editor_paths:
        run([compiler,*flags,ROOT/'tests/mpc_editor_plot_geometry_test.cpp','-o',ROOT/'build/mpc-editor-plot-geometry-test'])
        run([ROOT/'build/mpc-editor-plot-geometry-test'])
        executable=ROOT/'build/mpc-editor-filter-projection-test'
        run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_editor_filter_projection_test.cpp','-o',executable])
        filter_tables=runtime_skins.parent/'Content/ti2-filter.tables'
        filter_test_args=[filter_tables] if filter_tables.is_file() and not args.allow_legacy_filter_tables else []
        run([executable,*filter_test_args])
        run([sys.executable,ROOT/'mpc-skin/tests/mpc_editor_path_skin_test.py','--sdk',sdk])
    native=PROJECT/'build/native'/('virion.dylib' if platform.system()=='Darwin' else 'virion.dll' if platform.system()=='Windows' else 'virion.so')
    host=sdk/'.sdk-tools'/('host_sim.exe' if platform.system()=='Windows' else 'host_sim')
    # The SDK's correctness pass renders unpaced. The engine-thread test above
    # exercises the actual worker, latency and queue recovery separately.
    offline_host_env=dict(env,VIRION_SYNC_HOST_TEST='1')
    if not compact_runtime:
        run([host,native,'test','--seconds','3','--wav',ROOT/'build/virion-mpc-host.wav'],environment=offline_host_env)
    run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_parameter_order_test.cpp',
         ROOT/'tests/allocation_probe.cpp','-o',ROOT/'build/mpc-parameter-order-test'])
    run([ROOT/'build/mpc-parameter-order-test','--legacy'],environment=testenv)
    presentation_folder=runtime_skins.parent if args.target=='all' else PROJECT
    presentation_mode='--grouped' if compact_runtime and not args.legacy_host_order else '--legacy'
    run([ROOT/'build/mpc-parameter-order-test',presentation_mode],
        environment=dict(env,MPC_PLUGIN_FOLDER=str(presentation_folder)))
    if args.target=='all':
        folder=PROJECT/'build/FreqHeads - VST - Virion'
        if (folder/'Content'/stored_wave_plots.name).read_bytes()!=stored_wave_plots.read_bytes():
            raise ValueError('The MPC bundle does not contain the generated waveform samples')
        if (folder/'Content'/PROFILE_FILE).exists() or (folder/'Presets').exists():
            raise ValueError('The default MPC bundle must use the built-in factory catalogue')
        if compact_runtime:
            compact_env=dict(env,MPC_PLUGIN_FOLDER=str(folder))
            if args.adaptive_plot_paths:
                executable=ROOT/'build/mpc-adaptive-plot-profile-test'
                run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_adaptive_plot_profile_test.cpp','-o',executable])
                with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='mpc-adaptive-plot-control-') as path:
                    control=Path(path)
                    shutil.copytree(folder/'Content',control/'Content',
                                    ignore=shutil.ignore_patterns(ADAPTIVE_PLOT_PROFILE,'virion-mpc-parameters.profile'))
                    shutil.copy2(scalar_profile,control/'Content/virion-mpc-parameters.profile')
                    control_env=dict(compact_env,MPC_PLUGIN_FOLDER=path)
                    run([ROOT/'build/mpc-adapter-test','--compact-host-parameter-test'],environment=control_env)
                    run([executable,adaptive_profile,folder/'Content/virion-mpc-parameters.profile',control])
                run([ROOT/'build/mpc-adapter-test','--compact-host-surface-test'],environment=compact_env)
                run([ROOT/'build/mpc-adapter-test','--cold-oscillator-plots-test'],environment=compact_env)
            elif all_plot_paths:
                executable=ROOT/'build/mpc-all-plot-path-profile-test'
                run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'tests/mpc_all_plot_path_profile_test.cpp','-o',executable])
                with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='mpc-all-plot-control-') as path:
                    control=Path(path)
                    shutil.copytree(folder/'Content',control/'Content',
                                    ignore=shutil.ignore_patterns(ALL_PLOT_PROFILE))
                    control_env=dict(compact_env,MPC_PLUGIN_FOLDER=path)
                    run([ROOT/'build/mpc-adapter-test','--compact-host-parameter-test'],environment=control_env)
                    run([ROOT/'build/mpc-adapter-test','--cold-oscillator-plots-test'],environment=control_env)
                    run([executable,folder,control])
            else:
                run([ROOT/'build/mpc-adapter-test','--compact-host-parameter-test'],environment=compact_env)
                run([ROOT/'build/mpc-adapter-test','--cold-oscillator-plots-test'],environment=compact_env)
            run([ROOT/'build/mpc-adapter-test','--picker-undo-test'],environment=compact_env)
            compact_params=ROOT/'build/mpc-compact-params.json'
            with compact_params.open('w') as file:
                subprocess.run([host,native,'dump'],env=compact_env,stdout=file,check=True)
            catalogue=json.loads(compact_params.read_text())
            if catalogue['numPrograms']!=FACTORY_PROGRAMS+1 or catalogue['programs'][:1]!=['Init']:
                raise ValueError(f'The default MPC bundle must expose Init followed by {FACTORY_PROGRAMS} EDM presets')
            run([sys.executable,sdk/'tools/validate.py',folder,'--params',compact_params])
            offline_compact_env=dict(compact_env,VIRION_SYNC_HOST_TEST='1')
            run([host,native,'test','--seconds','3','--wav',ROOT/'build/virion-mpc-compact-host.wav'],
                environment=offline_compact_env,allow_transient_ui_reset=True)
        else:
            run([sys.executable,sdk/'tools/validate.py',PROJECT])
        # Preserve the framework's required notice with the compiled plugin.
        shutil.copy2(PROJECT/'README.md',folder/'README.md')
    if args.package:
        version=json.loads((PROJECT/'plugin.json').read_text())['version']
        dist=PROJECT/'dist'
        dist.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=dist,prefix='.package-') as staging:
            run([sys.executable,sdk/'tools/package.py',PROJECT,'--out',staging])
            archive=Path(staging)/f'virion-{version}-mpc.zip'
            verify_packaged_skin(archive,folder.name,sdk_validation.walk)
            with ZipFile(archive) as package:
                marker=f'{folder.name}/Content/{ALL_PLOT_PROFILE}'
                if all_plot_paths:
                    if (package.read(marker)!=ALL_PLOT_MARKER or
                            package.read(f'{folder.name}/Plugin Skins/TUI.json')!=(runtime_skins/'TUI.json').read_bytes()):
                        raise ValueError('The MPC archive does not contain the validated closed Path skin and profile')
                elif marker in package.namelist():
                    raise ValueError('The MPC archive unexpectedly enables the closed Path profile')
                adaptive_marker=f'{folder.name}/Content/{ADAPTIVE_PLOT_PROFILE}'
                if args.adaptive_plot_paths:
                    if (package.read(adaptive_marker)!=ADAPTIVE_PLOT_MARKER or
                            package.read(f'{folder.name}/Plugin Skins/TUI.json')!=(runtime_skins/'TUI.json').read_bytes()):
                        raise ValueError('The MPC archive does not contain the validated adaptive skin and profile')
                elif adaptive_marker in package.namelist():
                    raise ValueError('The MPC archive unexpectedly enables the adaptive profile')
                if package.read(f'{folder.name}/Content/{stored_wave_plots.name}')!=stored_wave_plots.read_bytes():
                    raise ValueError('The MPC archive does not contain the generated waveform samples')
                if init.is_file() and package.read(f'{folder.name}/Content/Presets/Init.syx')!=init.read_bytes():
                    raise ValueError('The packaged Init preset differs from Content/Presets/Init.syx')
            release=archive.replace(dist/archive.name)
        print(f'Validated native skin assets in {release}')
        exporter=ROOT/'build/export-mpc-presets';states=ROOT/'build/mpc-preset-states'
        run([compiler,*flags,'-I'+str(sdk/'framework'),ROOT/'scripts/export_mpc_presets.cpp','-o',exporter])
        run([exporter,states])
        run([sys.executable,ROOT/'scripts/package_mpc_presets.py','--states',states,
             '--plugin-folder','/media/Samsung USB/VST2 Plugins/FreqHeads - VST - Virion',
             '--out',PROJECT/'dist'/f'virion-{version}-category-presets.zip'])
    print(f'Validation log: {log}')


if __name__=='__main__':main()
