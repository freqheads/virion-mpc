#!/usr/bin/env python3
"""Audit TI2-specific fade observations and export a sanitized scalar summary.

Inputs are private records from the separately qualified TI2 observer adapter.
DSP Lab owns capture workspaces, process execution and provenance. No firmware,
instruction stream, register trace, audio or fitted signal is exported here.
"""
import argparse
from collections import Counter
import json
from pathlib import Path

from dsp_lab.provenance import sha256, toolchain, write_json


def signed24(value):
    value &= 0xffffff
    return value - (1 << 24) if value & (1 << 23) else value


def signed56(value):
    value &= (1 << 56) - 1
    return value - (1 << 56) if value & (1 << 55) else value


def load(path):
    return json.loads(path.read_text())


def qualified_renders(base):
    result = {}
    for path in sorted(base.rglob('*.json')):
        value = load(path)
        if not isinstance(value, dict) or not {'id', 'audio_sha256', 'program_bytes_checked'} <= value.keys():
            continue
        assert value['program_bytes_checked'] == 512, path
        assert not value['readback_mismatches'], path
        assert value['diagnostics']['mmu_mappings'] == 2, path
        assert value['diagnostics']['emulator_faults'] == 0, path
        assert value['stats']['clipped_samples'] == 0, path
        assert value['setter_spacing_frames'] == 256, path
        result[str(path.relative_to(base))] = value
    return result


def observed_rows(base, folder, stem):
    path = base / folder / (stem + '.jsonl')
    if path.exists():
        return [json.loads(line) for line in path.read_text().splitlines()]
    # After the audited bulk traces are cleaned, retain only the TI2 retirement
    # witnesses required by this calculation, plus original trace hashes/counts.
    return load(path.with_suffix('.witness.json'))['retirement_rows']


def original_trace_hash(path):
    return sha256(path) if path.exists() else load(path.with_suffix('.witness.json'))['source_sha256']


def check_ramps(targets, ramps, label):
    """Check the recovered TI2 integer recurrence against independent endpoints.

    The initial gain comes from the preceding target-preparation observation,
    never from fitting the ramp endpoint. Q24 accumulator low bits and the
    later integer-only additions have different precision and are retained.
    """
    fd = lambda row: row['vy'][44] == 0xfd0000
    prepared = {(r['dsp'], r['voice']): r for r in targets if fd(r)}
    endpoints = [r for r in ramps if fd(r)]
    details = []
    for row in endpoints:
        prior = prepared[(row['dsp'], row['voice'])]
        channel = {0x46d03: 0, 0x46d05: 1}[row['r'][3]]
        initial = prior['ti'][9 + channel]
        shift, frames = row['ti'][11:13]
        count = row['n'][5] + 1
        assert prior['ti'][17] == row['ti'][17] == 0, label
        assert frames == 64 and shift == 6 and count == 64, label
        full_step = (initial << 24) >> shift
        integer_step = full_step >> 24
        final_accumulator = -(initial << 24) + full_step + (count - 1) * (integer_step << 24)
        last_gain = -initial + (count - 1) * integer_step
        assert signed56(row['b']) == final_accumulator, label
        assert signed24(row['xreg'] >> 24) == integer_step, label
        assert signed24(row['yreg'] >> 24) == last_gain, label
        first_input = signed24(prior['ti'][21])
        assert first_input != 0, label
        details.append({'initial_gain_word': initial, 'integer_step_word': integer_step,
                        'last_audible_gain_word': -last_gain,
                        'unused_final_accumulator': final_accumulator,
                        'first_mixer_input_word': first_input,
                        'last_mixer_input_word': signed24(row['xreg'])})
    assert endpoints, label
    return {'case': label, 'fade_samples': 64, 'channel_endpoints_checked': len(details),
            'integer_recurrence_exact': True, 'start_input_nonzero': True,
            'details': details}


def summarize(base):
    renders = qualified_renders(base)
    assert len(renders) == 57, len(renders)
    calibrations = [load(p) for p in sorted(base.rglob('calibration.json'))]
    assert len(calibrations) == 4 and all(c['passed'] for c in calibrations)
    for c in calibrations:
        assert len(c['checks']) == 2
    defaults = [r for r in renders.values() if 'default' in r['id']]
    observations = [r for r in renders.values() if 'default' not in r['id']]
    assert len(defaults) == 20 and len(observations) == 37
    def control_key(row):
        return tuple(row[k] for k in ('reference_sha256', 'patch_sha256', 'events_sha256',
                                      'rate', 'block', 'frames'))
    for row in observations:
        peers = [r for r in defaults if control_key(r) == control_key(row)]
        assert peers and all(r['audio_sha256'] == row['audio_sha256'] for r in peers), row['id']
    cases = []
    for folder, label in [('consumers-v3', 'initial-stock'), ('final-receipt-repeat', 'stock-repeat')]:
        cases.append(check_ramps(observed_rows(base, folder, 'bd2-pressure'),
                                 observed_rows(base, folder, '10f6-pressure'), label))
    controls = load(base / 'fade-controls/summary.json')['cases']
    for c in controls:
        if c['site'] != '10f6' or not c['fd_details']:
            continue
        name = c['case']['id']
        cases.append(check_ramps(observed_rows(base, 'fade-controls', name + '-bd2'),
                                 observed_rows(base, 'fade-controls', name + '-10f6'), name))
    cases.append(check_ramps(observed_rows(base, 'restored-fade', 'bd2-pressure17'),
                             observed_rows(base, 'restored-fade', '10f6-pressure17'),
                             'handover-restored-counterfactual'))
    assert sum(c['channel_endpoints_checked'] for c in cases) == 38
    explicit = [r for r in renders.values() if r.get('amp_trace_receipts')]
    assert len(explicit) == 4
    for r in explicit:
        receipts = r['amp_trace_receipts']
        assert sorted(x['dsp'] for x in receipts) == [0, 1]
        assert all(x['dropped'] == 0 and x['original_nop_restored'] for x in receipts)
    # These are fresh matched repeat observations, including deterministic traces.
    for site in ('bd2', '10f6'):
        for condition in ('pressure', 'hold'):
            old = base / 'consumers-v3' / (site + '-' + condition + '.jsonl')
            new = base / 'final-receipt-repeat' / (site + '-' + condition + '.jsonl')
            assert original_trace_hash(old) == original_trace_hash(new)
    no_pressure_fade = [c for c in controls if c['site'] == '10f6' and not c['fd_details']]
    assert {c['case']['id'] for c in no_pressure_fade} == {'ordinary-off-release100', 'rate44100-release100'}
    extra_rate = load(base / 'pressure44100/summary.json')['cases']
    assert [c['count'] for c in extra_rate] == [10, 11]
    assert all(not c['fd_details'] and c['observer_pcm_exact'] for c in extra_rate)
    ledger = {name: {'report_sha256': sha256(base / name),
                     'audio_sha256': row['audio_sha256'],
                     'reference_sha256': row['reference_sha256']}
              for name, row in renders.items()}
    write_json(base / 'fade-render-ledger.json', ledger)
    return {
        'source_base': '52a4f1f672c5fae22ba01bb0f078f86fbcbf75ab',
        'dsp_lab': toolchain(), 'analysis_script_sha256': sha256(Path(__file__)),
        'instrument_renders': len(renders), 'calibration_renders': 8,
        'observed_exact_audio_controls': 37,
        'rates': dict(Counter(str(r['rate']) for r in renders.values())),
        'all_program_bytes_exact': 512, 'all_mmu_mappings': 2,
        'all_emulator_faults': 0, 'all_clipped_samples': 0,
        'explicit_final_observer_receipts': 8,
        'explicit_receipts_all_nops_restored_and_zero_drops': True,
        'fresh_trace_repeat_pairs_exact': 4,
        'private_ledger_sha256': sha256(base / 'fade-render-ledger.json'),
        'fade_endpoint_checks': cases,
        'findings': {
            'confirmed': '64-sample quantized linear output fade toward zero in the tested 48 kHz retiring slots',
            'release_controls': [0, 100, 127], 'callback_controls': [64, 256],
            'phase_controls_quarters': [0, 1, 2, 3],
            'zero_crossing': 'The fade starts on nonzero mixer input of either polarity; no exact-input-zero gate in this demonstrated ramp path',
            'crossfade': 'Distinct old/new slot lifetimes overlap; no complementary/equal-power pairing law established',
            'normal_release': 'Ordinary note-off retains a different state, full admission multiplier and slower AMP trajectory',
            'restored_handover': 'Same 64-sample fade with a different selected note/DSP in the separately guarded emulated counterfactual',
            'rate44100': 'No retiring-state observation at tested 9/10/11-note pressure; inconclusive for fade duration/capacity at 44.1 kHz'
        },
        'limits': ['Authored diagnostic Classic sine, not the 256 EDM bank',
                   'No physical TI2 or universal allocator/ranking claim',
                   'Diagnostic PC/counters/SR are not exact per-instruction timing',
                   'Last audible coefficient is nonzero; next stored target is zero',
                   'One aborted calibration launch is excluded and preserved as an unsuccessful attempt',
                   'No production DSP/voice-policy change, device install or CPU-performance claim']
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    result = summarize(args.base.resolve())
    write_json(args.output.resolve(), result)
    print(f"PASS: {result['instrument_renders']} renders, 38 exact fade endpoints, eight explicit observer receipts")


if __name__ == '__main__':
    main()
