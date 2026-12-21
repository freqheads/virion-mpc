"""TI2 C9 source/filter case adapter, composing shared DSP Lab infrastructure.

TI firmware boot argv, SysEx recipes, current-program readback and reference
fault acceptance stay here. Scheduling, process scratch, hashing, reports,
PCM reading and raw/functional measurements belong to DSP Lab.
"""
import argparse
import json
import shutil
import subprocess
import traceback
from pathlib import Path

from dsp_lab.campaign import completed_cases
from dsp_lab.provenance import sha256, toolchain, write_json
from dsp_lab.waveform import compare, read_wav
from dsp_lab.workspace import audio_workspace, run_case
from bank import decode_single
from reference_diagnostics import check_reference_log
import source_filter_isolation as recipe


def load(base):
    base = Path(base).resolve()
    freeze = json.loads((base / 'freeze.json').read_text())
    resources = json.loads((base / 'resources.json').read_text())
    inventory = json.loads((base / 'inventory.json').read_text())
    for path, digest in [(base/'reference', freeze['reference_sha256']),
                         (base/'native-baseline', freeze['native_sha256']),
                         (Path(freeze['firmware']), freeze['firmware_sha256']),
                         (base/'resources.json', freeze['resources_sha256']),
                         (base/'inventory.json', freeze['inventory_sha256'])]:
        if sha256(path) != digest:
            raise ValueError(f'Frozen C9 input changed: {path}')
    for item in resources.values():
        if sha256(item['path']) != item['sha256']:
            raise ValueError(f"C9 resource changed: {item['path']}")
    if sha256(Path(recipe.__file__)) != freeze['recipe_sha256']:
        raise ValueError('Frozen C9 recipe changed')
    return base, freeze, resources, inventory


def one(context, entry, cohort, output, phase_python, *, keep_audio=False):
    base, freeze, resources, _ = context
    identity, oscillator = entry['preset_id'], entry['source']
    case_id = f'{identity}-osc{oscillator}-{cohort}'
    destination = Path(output).resolve() / case_id
    destination.mkdir(parents=True, exist_ok=False)
    scope = recipe.SCOPE
    if cohort == recipe.NO_SATURATION:
        scope += (' Additional diagnostic: retain the preset static filters, '
                  'changing only separate voice-saturation selector49 to Off.')
    report = dict(id=case_id, preset_id=identity, source=oscillator, cohort=cohort,
                  raw_model=entry['mode'], status='started', scope=scope,
                  native_profile=freeze['native_profile'], original_executions=0,
                  native_executions=0, normalization='none', alignment='none',
                  offset_frames=0, dsp_lab=toolchain(),
                  freeze_sha256=sha256(base/'freeze.json'),
                  adapter_sha256=sha256(__file__),
                  metrics_script_sha256=sha256(Path(__file__).with_name('source_filter_metrics.py')))
    with audio_workspace() as scratch:
        try:
            template = base/'presets'/(identity+'.syx')
            original = base/'original-presets'/(identity+'.syx')
            if (sha256(template) != entry['matched_sha256'] or
                    sha256(original) != entry['original_editbuffer_sha256']):
                raise ValueError('C9 EDM input provenance changed')
            message = template.read_bytes()
            name, _ = decode_single(message)
            staged = scratch/'source.syx'
            staged.write_bytes(recipe.stage(message, oscillator, cohort))
            reference_events = scratch/'reference.tsv'
            reference_events.write_text(recipe.reference_events(message, oscillator, cohort))
            native_events = scratch/'native.tsv'
            native_events.write_text(recipe.native_events())
            reference, native = scratch/'original.wav', scratch/'native.wav'
            state = scratch/'state.syx'
            reference_command = [str(base/'reference'), 'render', freeze['firmware'],
                                 str(staged), str(reference_events), str(recipe.RATE),
                                 str(recipe.FRAMES), str(recipe.BLOCK), str(reference), str(state)]
            report['original_executions'] += 1
            with (scratch/'reference.log').open('w') as log:
                result = run_case(reference_command, stdout=log, stderr=subprocess.STDOUT, timeout=180)
            diagnostics = check_reference_log(scratch/'reference.log')
            # Preserve completed reference evidence before any native work. A
            # rejected native profile must not erase reference reproducibility
            # when audio_workspace removes disposable audio on failure.
            report.update(reference_command=reference_command,
                          reference_returncode=result.returncode,
                          reference_diagnostics=diagnostics)
            if reference.exists():
                report['reference_audio_sha256'] = sha256(reference)
            if result.returncode and not (result.returncode == 1 and
                                         'Silent reference' in (scratch/'reference.log').read_text()):
                raise RuntimeError('TI2 reference failed')
            matched = scratch/'matched.syx'
            matched.write_bytes(recipe.source.prior.isolation.current_single(state.read_bytes(), name))
            actual = recipe.validate(matched.read_bytes(), message, oscillator, cohort)
            report.update(name=name, actual_program_version=actual[0],
                          actual_unison_raw=list(actual[504:508]),
                          expected_control_count=len(recipe.expected(message, oscillator, cohort)),
                          actual_controls={str(k):actual[k] for k in recipe.expected(message, oscillator, cohort)},
                          input_template_sha256=sha256(template), original_edm_sha256=sha256(original))
            native_command = [str(base/'native-baseline'), str(native), str(matched), str(native_events),
                              str(recipe.RATE), str(recipe.FRAMES), str(recipe.BLOCK),
                              *[resources[key]['path'] for key in ('arp', 'wavetable', 'classic')]]
            for key, flag in [('envelope','--ti2-envelopes'), ('filter','--ti2-filters'),
                              ('ti2_waves','--ti2-waves'), ('oscillator','--ti2-oscillators')]:
                native_command += [flag, resources[key]['path']]
            native_command += freeze['native_profile']
            report['native_command'] = native_command
            report['native_executions'] += 1
            with (scratch/'native.log').open('w') as log:
                process = run_case(native_command, stdout=log, stderr=subprocess.STDOUT,
                                   timeout=180, check=True)
            rate, x = read_wav(reference)
            other, y = read_wav(native)
            if rate != other or rate != recipe.RATE or x.shape != y.shape or len(x) != recipe.FRAMES:
                raise ValueError('C9 audio geometry differs')
            functional = destination/'functional.json'
            phase_command = [str(phase_python), str(Path(__file__).with_name('source_filter_metrics.py').resolve()),
                             '--reference', str(reference), '--native', str(native), '--output', str(functional)]
            with (scratch/'functional.log').open('w') as log:
                run_case(phase_command, stdout=log, stderr=subprocess.STDOUT, timeout=180, check=True)
            report.update(status='measured', name=name, reference_command=reference_command,
                          native_command=native_command, functional_command=phase_command,
                          reference_returncode=result.returncode, native_returncode=process.returncode,
                          reference_diagnostics=diagnostics,
                          actual_program_version=actual[0], actual_unison_raw=list(actual[504:508]),
                          expected_control_count=len(recipe.expected(message, oscillator, cohort)),
                          actual_controls={str(k):actual[k] for k in recipe.expected(message, oscillator, cohort)},
                          full_metrics=compare(x,y,rate),
                          held_metrics=[compare(x[start:stop],y[start:stop],rate)
                                        for start,stop in recipe.REGIONS],
                          reference_audio_sha256=sha256(reference), native_audio_sha256=sha256(native),
                          functional_path=str(functional), functional_sha256=sha256(functional),
                          input_template_sha256=sha256(template), original_edm_sha256=sha256(original))
            if keep_audio:
                shutil.copy2(reference, destination/reference.name)
                shutil.copy2(native, destination/native.name)
        except Exception as error:
            report.update(status='failed', error=str(error), traceback=traceback.format_exc())
        # Retain small actual control/fault/input receipts on both success/failure.
        for filename in ('source.syx','matched.syx','state.syx','reference.tsv','native.tsv',
                         'reference.log','native.log','functional.log'):
            path = scratch/filename
            if path.exists():
                shutil.copy2(path, destination/filename)
        report['artifact_hashes'] = {str(path):sha256(path) for path in destination.iterdir() if path.is_file()}
        write_json(destination/'result.json', report)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--phase-python', type=Path, required=True)
    parser.add_argument('--start-index', type=int, default=0)
    parser.add_argument('--stop-index', type=int, default=256)
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--preset', action='append')
    parser.add_argument('--source', type=int, choices=(1,2))
    parser.add_argument('--cohort', choices=recipe.ALL_COHORTS)
    parser.add_argument('--keep-audio', action='store_true')
    args = parser.parse_args()
    if not 0 <= args.start_index < args.stop_index <= 256:
        parser.error('Invalid preset partition')
    context = load(args.base)
    entries = context[3]['sources']
    identities = sorted({e['preset_id'] for e in entries})[args.start_index:args.stop_index]
    selected = [e for e in entries if e['preset_id'] in identities and
                (not args.preset or e['preset_id'] in args.preset) and
                (args.source is None or e['source'] == args.source)]
    # Preserve the original two-cohort default; the shaper-off diagnostic is
    # selected explicitly and never substitutes for actual preset filters.
    cohorts = (args.cohort,) if args.cohort else recipe.COHORTS
    cases = [(entry, cohort) for entry in selected for cohort in cohorts]
    args.output.mkdir(parents=True, exist_ok=True)
    rows = []
    def run(case):
        entry, cohort = case
        return one(context, entry, cohort, args.output, args.phase_python, keep_audio=args.keep_audio)
    for report in completed_cases(run, cases, jobs=args.jobs):
        rows.append(report)
        write_json(args.output/'progress.json', dict(expected=len(cases), attempted=len(rows),
                   failed=sum(row['status'] != 'measured' for row in rows),
                   case_results=[dict(id=row['id'],status=row['status']) for row in rows]))
        print(json.dumps(dict(done=len(rows),total=len(cases),id=report['id'],status=report['status'])),flush=True)
    if len(rows) != len(cases) or any(row['status'] != 'measured' for row in rows):
        raise SystemExit('Incomplete C9 cohort; inspect preserved receipts')


if __name__ == '__main__':
    main()
