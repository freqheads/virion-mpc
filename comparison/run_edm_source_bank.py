#!/usr/bin/env python3
"""Render all512 EDM primary-source slots with required isolation and keytracking ON."""
import argparse,json,traceback
from concurrent.futures import ThreadPoolExecutor,as_completed
from pathlib import Path
from edm_source_probe import run,c

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);parser.add_argument('--jobs',type=int,default=3);parser.add_argument('--neutral-monitor',action='store_true',help='Separate supplementary bank with identical pan64/sourcegain64/volume64 controls; no audio normalization');args=parser.parse_args();base=args.base.resolve();out=base/('neutral-monitor' if args.neutral_monitor else 'baseline');out.mkdir(exist_ok=True);inventory=json.loads((base/'inventory.json').read_text());rows=[]
    policy=dict(scope='Supplementary512EDMsource configs at fixed neutral monitor controls; selectedsource model/wave/tuning/phase/localparameters retained. Primarypreset-level bank remains separate.',edits={10:64,36:64,91:64},keytracking_on=True,normalization='none; explicit identical MIDI controlsettings forboth engines',selection='ALL512source slots; no per-preset switches or score selection')
    if args.neutral_monitor:(out/'policy.json').write_text(json.dumps(policy,indent=2)+'\n')
    def one(entry):
        identity=entry['preset_id'];source=entry['source'];case=out/f'{identity}-osc{source}'
        try:
            report=run(base,identity,source,case,69,policy['edits'] if args.neutral_monitor else None)
            if args.neutral_monitor:report['scope']=policy['scope']
            return dict(status='measured',**report)
        except Exception as error:
            case.mkdir(exist_ok=True);(case/'failure.txt').write_text(traceback.format_exc());return dict(id=identity,source=source,status='failed',error=str(error))
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for future in as_completed([pool.submit(one,entry) for entry in inventory['sources']]):
            rows.append(future.result());rows.sort(key=lambda row:(row['id'],row['source']));report=dict(scope=f'All256 EDM presets, each primary source isolated separately; note69,{len(c.prior.isolation.OVERRIDES)} neutralized controls including user LFO assignments, LPF1max/res0; Native keytrackingON; no fitted corrections',isolation_protocol=c.prior.isolation.ISOLATION_PROTOCOL,attempted=len(rows),failed=sum(row['status']!='measured' for row in rows),cases=rows)
            temporary=out/'comparison.tmp';temporary.write_text(json.dumps(report,indent=2,allow_nan=False)+'\n');temporary.replace(out/'comparison.json')
            if len(rows)%32==0:print(len(rows),'/512',report['failed'],'failures',flush=True)
    if len(rows)!=512 or report['failed']:raise SystemExit('Incomplete EDM source bank; inspect failure receipts')
if __name__=='__main__':main()
