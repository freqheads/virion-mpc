#!/usr/bin/env python3
"""Measure a round5 TI2 capture's startup using its primary held carriers.

This applies Virion's declared fixture policy. DSP Lab owns WAV decoding,
metrics and provenance. It performs no capture, fitting or onset detection.
"""
import argparse
import json
from pathlib import Path

from dsp_lab.provenance import sha256,toolchain,write_json
from dsp_lab.waveform import read_wav
import edm_source_isolation as source
from reference_diagnostics import check_reference_log
from ti2_phase_consistency import analyze_startup


def run(capture,primary,output,*,primary_analysis=None):
    capture=Path(capture);primary=Path(primary);output=Path(output)
    if output.exists():
        raise ValueError('Use a fresh startup report path')
    target=json.loads((capture/'result.json').read_text())
    parent=json.loads((primary/'result.json').read_text())
    if ((target['id'],target['source'])!=(parent['id'],parent['source']) or
            parent['phase_timing_recipe']['pattern']!='released'):
        raise ValueError('The primary must be the same source released-history capture')
    for folder,result in ((capture,target),(primary,parent)):
        if (result['reference_returncode']!=0 or result['native_returncode']!=0 or
                result['verified_isolation_controls']!=116 or
                result['verified_source_controls']!=54 or
                result['reference_log']['emulator_faults']!=0):
            raise ValueError('Expected a valid round5 v2 capture with actual control/fault receipts')
        for filename,key in (('original.wav','reference_audio_sha256'),
                             ('native.wav','native_audio_sha256'),
                             ('source.syx','staged_sha256'),('matched.syx','matched_sha256'),
                             ('reference.tsv','reference_events_sha256'),
                             ('native.tsv','native_events_sha256')):
            if sha256(folder/filename)!=result[key]:
                raise ValueError('Capture artifact changed: '+filename)
        if check_reference_log(folder/'reference.log')!=result['reference_log']:
            raise ValueError('Reference diagnostics changed')
        current=source.prior.isolation.current_single((folder/'state.syx').read_bytes(),result['name'])
        if current!=(folder/'matched.syx').read_bytes():
            raise ValueError('Matched controls differ from the executed current-program readback')
        source.validate(current,(folder/'source.syx').read_bytes(),result['source'],
                        {int(key):value for key,value in result['edits'].items()})
        if sum(' parameter ' in line for line in (folder/'reference.tsv').read_text().splitlines())!=169:
            raise ValueError('Unexpected source setter count')
    primary_analysis=Path(primary_analysis)if primary_analysis is not None else primary/'phase-analysis.json'
    phase=json.loads(primary_analysis.read_text())
    if (primary_analysis.resolve().parent!=primary.resolve() or
            phase['regions']!=parent['phase_timing_recipe']['regions'] or
            phase['carrier_anchor_note_ordinal']!=1 or
            any(c['carrier_hz']!=c['carrier_selection']['frequency_hz']for c in phase['channels'])):
        raise ValueError('Expected the primary released-history second-note held analysis')
    carriers=[channel['carrier_hz']for channel in phase['channels']]
    rate,reference=read_wav(capture/'original.wav')
    native_rate,native=read_wav(capture/'native.wav')
    if native_rate!=rate:
        raise ValueError('Mismatched reference/native sample rates')
    measurement=analyze_startup(reference,native,rate,target['phase_timing_recipe'],
                                carrier_hz_by_channel=carriers)
    inputs={}
    for label,folder,names in (
            ('capture',capture,('result.json','state.syx','matched.syx','source.syx',
                                'reference.tsv','native.tsv','reference.log','original.wav','native.wav')),
            ('primary',primary,('result.json',))):
        inputs[label]={name:sha256(folder/name)for name in names}
    inputs['primary']['held_analysis']=sha256(primary_analysis)
    report=dict(preset_id=target['id'],source=target['source'],
        recipe=target['phase_timing_recipe'],inputs_sha256=inputs,
        analysis_module_sha256=sha256(Path(__file__).with_name('ti2_phase_consistency.py')),
        script_sha256=sha256(__file__),dsp_lab=toolchain(),measurement=measurement)
    write_json(output,report)
    return report


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--capture',type=Path,required=True)
    parser.add_argument('--primary',type=Path,required=True,
                        help='Same-source released capture containing phase-analysis.json')
    parser.add_argument('--primary-analysis',type=Path,
                        help='Explicit primary held-analysis file if named differently')
    parser.add_argument('--output',type=Path,required=True,help='Fresh JSON report path')
    args=parser.parse_args()
    run(args.capture,args.primary,args.output,primary_analysis=args.primary_analysis)
    print(args.output)


if __name__=='__main__':
    main()
