#!/usr/bin/env python3
"""Summarize the explicitly named TI2 note-stealing intervention cohorts."""
import argparse
import json
from pathlib import Path

import numpy as np
from dsp_lab.provenance import sha256, write_json


def load(root,name):return json.loads((root/(name+'.json')).read_text())


def paired_levels(control,pressure):
    indices={note:i for i,(note,_) in enumerate(pressure['notes'])}
    return {str(note):(np.asarray(pressure['windows'][-1]['levels_db'][indices[note]])-
                       np.asarray(control['windows'][-1]['levels_db'][i])).tolist()
            for i,(note,_) in enumerate(control['notes'])}


def summarize(root):
    cases=[]
    for path in sorted(root.rglob('*.json')):
        item=json.loads(path.read_text())
        if not all(key in item for key in ('audio_sha256','windows','notes','diagnostics')):continue
        assert item['program_bytes_checked']==512 and not item['readback_mismatches']
        assert item['diagnostics']['emulator_faults']==0 and item['diagnostics']['mmu_mappings']==2
        assert item['stats']['clipped_samples']==0 and not item['stats']['silent']
        profile='handover-restored' if 'restored' in item['scope'] else 'diagnostic-default' if item.get('profile_receipts') else 'sealed-stock'
        if item.get('profile_receipts'):
            assert len(item['profile_receipts'])==2
            assert all(x['ok'] and x['changed_p_words']==(1 if profile=='handover-restored' else 0) for x in item['profile_receipts'])
        cases.append({'id':str(path.relative_to(root)),'profile':profile,'sha256':sha256(path),
            'audio_sha256':item['audio_sha256'],'events_sha256':item['events_sha256'],
            'reference_sha256':item['reference_sha256'],'firmware_sha256':item['firmware_sha256'],
            'readback_sha256':item['readback_sha256'],'rate':item['rate'],'block':item['block'],
            'peak_dbfs':item['stats']['peak_dbfs'],'program_bytes_checked':512,'mmu_mappings':2,
            'emulator_faults':0,'clipped_samples':0,'audio_retained':False})
    repeat_pairs=[]
    for case in cases:
        if not case['id'].endswith('-repeat1.json'):continue
        mate=case['id'].replace('-repeat1.json','-repeat2.json')
        second=next(c for c in cases if c['id']==mate)
        assert case['audio_sha256']==second['audio_sha256']
        repeat_pairs.append([case['id'],mate])
    stock_pairs={
        'held-forward':('selection-no-extra-control-repeat1','selection-age-forward-repeat1'),
        'held-reverse':('selection-reverse-control-repeat1','selection-age-reverse-repeat1'),
        'young-quiet':('selection-no-extra-control-repeat1','selection-young-quiet-repeat1'),
        'young-released':('selection-release-control-repeat1','selection-young-release-repeat1'),
        'pedal-held':('selection-no-extra-control-repeat1','selection-young-pedal-repeat1')}
    # Young-quiet uses pre/post within its own program, rather than comparing
    # the deliberately different candidate's amplitude with a loud control.
    stock={key:paired_levels(load(root,a),load(root,b)) for key,(a,b) in stock_pairs.items() if key!='young-quiet'}
    d=load(root,'selection-young-quiet-repeat1')
    stock['young-quiet-prepost']={str(n):(np.asarray(d['windows'][-1]['levels_db'][i])-np.asarray(d['windows'][7]['levels_db'][i])).tolist() for i,(n,_) in enumerate(d['notes'][:8])}
    restored_root=root/'handover-restored'
    restored={key:paired_levels(load(restored_root,a),load(restored_root,b)) for key,(a,b) in {
        'nine-notes':('restored-control8-repeat1','handover-pressure9-repeat1'),
        'seventeen-notes':('restored-control16-repeat1','restored-pressure17-repeat1'),
        'reversed-seventeen':('restored-reverse-control16-repeat1','restored-reverse17-repeat1'),
        'released72':('restored-release72-control16-repeat1','restored-release72-pressure17-repeat1'),
        'released90':('restored-release90-control16-repeat1','restored-release90-pressure17-repeat1'),
        'pedal72':('restored-pedal72-control16-repeat1','restored-pedal72-pressure17-repeat1')}.items()}
    rankings={}
    for profile,folder,prefix in [('stock',root,'release-ranking'),('restored',restored_root,'restored-release-ranking')]:
        rankings[profile]={}
        for path in sorted(folder.glob(prefix+'-*-pressure-repeat1.json')):
            control=path.with_name(path.name.replace('-pressure-','-control-'))
            rankings[profile][path.stem]=paired_levels(json.loads(control.read_text()),json.loads(path.read_text()))
    transitions=[]
    for phase in range(4):
        standard=load(root,f'transition-summary-b256-p{phase}')
        corrected=load(root,f'transitions-fixed-summary-b64-p{phase}')
        for key in ('v100-control','v100-overload','v40-control','v40-overload'):
            a=load(root,f'transition-b256-p{phase}-{key}')
            b=load(root,f'fixed-setters-transition-b64-p{phase}-{key}')
            assert a['events_sha256']==b['events_sha256'] and a['events']==b['events']
        transitions.append({'phase':phase,'offset':standard['event_offset'],
            'first_above_threshold_frames256':standard['first_loss_offset_frames'],
            'first_above_threshold_frames64_fixed_setters':corrected['first_loss_offset_frames'],
            'event_hashes_equal':True,'baseline_fraction256':standard['baseline_fraction_at_first_loss'],
            'late_carrier_ratio256':standard['victim_carrier_ratio_42_to85ms']})
    calibrations=[json.loads(p.read_text()) for p in [root/'calibration.json',root/'handover-default/calibration.json',root/'handover-restored/calibration.json']]
    assert all(c['passed'] and len(c['checks'])==2 for c in calibrations)
    return {'source_base':'bb1ddb9218a57bf29fe030c860ae7464de17f12b','instrument_renders':len(cases),
        'calibration_renders':sum(len(c['checks']) for c in calibrations),
        'profiles':{p:sum(c['profile']==p for c in cases) for p in sorted({c['profile'] for c in cases})},
        'exact_repeat_pairs':len(repeat_pairs),'repeat_pairs':repeat_pairs,
        'gates':'All retained instrument captures:512-byte readback exact,2MMU,zero faults,finite/unclipped',
        'stock_matched_level_changes_db':stock,'restored_matched_level_changes_db':restored,
        'release_rankings_matched_level_changes_db':rankings,'corrected_transition_comparison':transitions,
        'limits':['No physical TI2 measurements','Partial carrier loss does not identify individual Unison lane count',
            'Stock and handover-restored profiles must not be pooled','Initial64-frame transition cells confound setter timing; retained and superseded for block-only inference',
            'Pilot note122 is below identification level; no32-note capacity claim','Threshold onset includes reference pipeline and is not fade duration',
            'Early orchestration evolved without per-capture Python hashes; actual event/control/input/reference/readback/audio hashes retained; later recipes frozen separately'],
        'production_changes':False,'generated_audio_retained':False,'cases':cases}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    summary=summarize(args.input)
    write_json(args.output,summary)
    print(summary['instrument_renders'],'instrument renders;',summary['calibration_renders'],'calibration renders;',summary['exact_repeat_pairs'],'exact repeat pairs')


if __name__=='__main__':main()
