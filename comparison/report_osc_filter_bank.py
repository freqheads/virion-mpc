#!/usr/bin/env python3
"""Produce a public CSV/report and private local audio browser for the frozen bank."""
import argparse,csv,hashlib,html,json,statistics
from pathlib import Path

def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--base',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);args=ap.parse_args()
 base=args.base.resolve();out=args.output.resolve();out.mkdir(exist_ok=True,parents=True)
 baseline=json.loads((base/'baseline/comparison.json').read_text());candidate=json.loads((base/'serial-zero-candidate/bank/comparison.json').read_text());after={p['id']:p for p in candidate['patches']};data=[]
 for p in baseline['patches']:
  q=after[p['id']];old=p['steady_metrics'];new=q['steady_metrics'];before=old['spectral_magnitude_rmse_db'];current=new['spectral_magnitude_rmse_db'];bank,program=p['id'].split('-');bank=int(bank[4:]);program=int(program[5:])+1
  data.append(dict(id=p['id'],bank=bank,program=program,name=p['name'],models='/'.join(p.get('matched_features',p['features']).get('oscillator_models',[])),
    spectral_before_db=before,spectral_after_db=current,spectral_change_db=None if before is None or current is None else current-before,
    level_before_db=old['level_delta_db'],level_after_db=new['level_delta_db'],
    original_silent=old['reference']['silent'],native_silent_before=old['candidate']['silent'],native_silent_after=new['candidate']['silent'],
    original_clipped_full=p['metrics']['reference']['clipped_samples'],native_clipped_before_full=p['metrics']['candidate']['clipped_samples'],native_clipped_after_full=q['metrics']['candidate']['clipped_samples'],
    native_wav_unchanged=q['byte_identical_baseline']))
 assert len(data)==256 and len(after)==256
 csv_path=out/'ti2-osc-filter-only.csv'
 with csv_path.open('w',newline='') as stream:
  writer=csv.DictWriter(stream,fieldnames=list(data[0]),lineterminator='\n');writer.writeheader();writer.writerows(data)
 valid=[p for p in baseline['patches'] if p['unclipped_audible_comparison']]
 changes=[after[p['id']]['steady_metrics']['spectral_magnitude_rmse_db']-p['steady_metrics']['spectral_magnitude_rmse_db'] for p in valid]
 corrected={
  'fixed_cohort':len(valid),
  'median_spectral_rmse_db':statistics.median(after[p['id']]['steady_metrics']['spectral_magnitude_rmse_db'] for p in valid),
  'improved':sum(x < -1e-9 for x in changes),'regressed':sum(x > 1e-9 for x in changes),
  'unchanged_wav':sum(p['byte_identical_baseline'] for p in candidate['patches']),
  'recovered_native_silences':[p['id'] for p in baseline['patches'] if p['steady_metrics']['candidate']['silent'] and not after[p['id']]['steady_metrics']['candidate']['silent']],
  'remaining_native_silent':[p['id'] for p in candidate['patches'] if p['steady_metrics']['candidate']['silent']],
  'full_clipped_native':[p['id'] for p in candidate['patches'] if p['metrics']['candidate']['clipped_samples']],
  'new_native_silences':[p['id'] for p in baseline['patches'] if not p['steady_metrics']['candidate']['silent'] and after[p['id']]['steady_metrics']['candidate']['silent']],
 }
 eligible=[p for p in candidate['patches'] if not any(p['steady_metrics'][side]['silent'] or p['steady_metrics'][side]['clipped_samples'] for side in ['reference','candidate'])]
 corrected.update(both_non_silent_unclipped=len(eligible),significant_differences=sum(p['steady_metrics']['spectral_magnitude_rmse_db']>baseline['significance_thresholds']['spectral_rmse_db'] or abs(p['steady_metrics']['level_delta_db'])>baseline['significance_thresholds']['absolute_level_delta_db'] for p in eligible),
  regressions=[{'id':p['id'],'delta_spectral_rmse_db':change} for p,change in zip(valid,changes) if change>1e-9])
 summary={k:baseline[k] for k in ['source_commit','scope','sample_rate','frames','steady_frames','normalization','candidate_offset_frames','summary','reference_binary_sha256','native_binary_sha256','firmware_sha256','ablation_overrides']}
 summary.update(protocol='Explicit Character Off (raw282=0), checked after load',isolation_controls=len(baseline['ablation_overrides']),resource_sha256={k:v['sha256'] for k,v in baseline['resources'].items()},
  baseline_report_sha256=hashlib.sha256((base/'baseline/comparison.json').read_bytes()).hexdigest(),candidate_report_sha256=hashlib.sha256((base/'serial-zero-candidate/bank/comparison.json').read_bytes()).hexdigest(),
  candidate_renderer_sha256=candidate['renderer_sha256'],routing_correction=corrected,
  numerical_non_silent_definition='Peak >= 1e-8; historical JSON keys say audible, which is not a listening verdict',
  reference_dsp_faults=sum(p['reference_log']['emulator_faults'] for p in baseline['patches']))
 summary['silence_and_clipping']={side:{'silent_steady':[p['id'] for p in baseline['patches'] if p['steady_metrics'][side]['silent']],'clipped_steady':[p['id'] for p in baseline['patches'] if p['steady_metrics'][side]['clipped_samples']],'clipped_full':[p['id'] for p in baseline['patches'] if p['metrics'][side]['clipped_samples']]} for side in ['reference','candidate']}
 (out/'ti2-osc-filter-only-baseline.json').write_text(json.dumps(summary,indent=2,allow_nan=False)+'\n')
 payload=json.dumps(data,allow_nan=False).replace('<','\\u003c')
 browser='''<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Virion / OSTirus — oscillator and filter comparison</title>
<style>body{font:16px system-ui;background:#15171b;color:#e6e8ee;margin:24px}h1{font-size:25px}p{max-width:1050px;color:#bec5d2;line-height:1.5}input,select,button{font:inherit;padding:10px;background:#272c35;color:#fff;border:1px solid #576071;border-radius:5px;margin:6px}table{border-collapse:collapse;width:100%}th,td{text-align:left;padding:10px;border-bottom:1px solid #343b47}th{position:sticky;top:0;background:#242933}tbody tr{cursor:pointer}tbody tr:hover,tbody tr:focus{background:#323a48}audio{max-width:340px;width:100%}.players{display:flex;gap:24px;flex-wrap:wrap;padding:16px;background:#242933;position:sticky;top:0;z-index:2}.negative{color:#88d5ac}.positive{color:#f6b5a9}small{color:#bbc2cf}.summary{padding:12px;background:#242933;border-left:4px solid #dd3d65}</style>
<h1>Virion vs OSTirus — 256 EDM presets</h1>
<p class="summary">Only oscillators and filters, with a flat full-sustain gate. Reference controls were checked after firmware upgrade. 48 kHz, note60/velocity100; no gain normalization, phase fitting or alignment search. “After” includes only the proven serial-balance-zero routing correction.</p>
<p>Numbers use the fixed steady window1.536–2.816 seconds; full renders are4.096 seconds. Preset numbers below are1-based; file IDs are0-based. Spectral RMSE includes level differences and is not a perceptual quality score. Silent outputs are flagged. Large differences remain in all non-silent cases; this is not a parity pass.</p>
<div class="players"><div><b id="selected">Select a preset</b><p><small>Original OSTirus</small><br><audio id="ref" controls preload="none"></audio></p></div><div><p><small>Virion before routing fix</small><br><audio id="old" controls preload="none"></audio></p></div><div><p><small>Virion after routing fix</small><br><audio id="new" controls preload="none"></audio></p></div></div>
<label>Find <input id="search" placeholder="Name, file ID or oscillator model"></label><label>Sort <select id="sort"><option value="id">Bank order</option><option value="worst">Largest remaining spectral error</option><option value="gain">Largest spectral improvement</option></select></label><label>Show <select id="filter"><option value="all">All presets</option><option value="silence">Silence mismatches</option><option value="changed">Changed by correction</option><option value="regressed">Spectral regressions</option></select></label><span id="count"></span>
<table><thead><tr><th>Preset</th><th>Oscillators</th><th>Spectral before / after</th><th>Change</th><th>Level before / after</th><th>Status</th></tr></thead><tbody id="rows"></tbody></table>
<script>const data=PAYLOAD;const $=id=>document.getElementById(id);const number=x=>x===null?'—':x.toFixed(2)+' dB';function select(row){for(const id of ['ref','old','new'])$(id).pause();$('selected').textContent=`${row.bank}:${String(row.program).padStart(3,'0')} ${row.name}`;$('ref').src=row.id+'/ostirus.wav';$('old').src=row.id+'/virion.wav';$('new').src='../serial-zero-candidate/bank/'+row.id+'.wav';}
function draw(){let rows=data.filter(row=>JSON.stringify([row.id,row.name,row.models]).toLowerCase().includes($('search').value.toLowerCase()));const filter=$('filter').value;rows=rows.filter(row=>filter==='all'||filter==='silence'&&(row.original_silent!==row.native_silent_before||row.original_silent!==row.native_silent_after)||filter==='changed'&&!row.native_wav_unchanged||filter==='regressed'&&row.spectral_change_db>1e-9);const sort=$('sort').value;rows.sort(sort==='worst'?(a,b)=>(b.spectral_after_db??-Infinity)-(a.spectral_after_db??-Infinity):sort==='gain'?(a,b)=>(a.spectral_change_db??Infinity)-(b.spectral_change_db??Infinity):(a,b)=>a.id.localeCompare(b.id));$('rows').replaceChildren();$('count').textContent=rows.length+' / 256';for(const row of rows){const tr=document.createElement('tr');tr.tabIndex=0;tr.onclick=()=>select(row);tr.onkeydown=e=>{if(e.key==='Enter')select(row)};let status=[];if(row.original_silent)status.push('Original silent');if(row.native_silent_before)status.push('Virion before silent');if(row.native_silent_after)status.push('Virion after silent');if(row.original_clipped_full)status.push('Original full render clips');const values=[`${row.bank}:${String(row.program).padStart(3,'0')} ${row.name}`,row.models,number(row.spectral_before_db)+' / '+number(row.spectral_after_db),number(row.spectral_change_db),number(row.level_before_db)+' / '+number(row.level_after_db),status.join('; ')||'Non-silent'];for(let i=0;i<values.length;i++){const td=document.createElement('td');td.textContent=values[i];if(i===3&&row.spectral_change_db!==null)td.className=row.spectral_change_db<0?'negative':'positive';tr.append(td)}$('rows').append(tr)}}for(const id of ['search','sort','filter'])$(id).oninput=draw;draw();</script></html>'''.replace('PAYLOAD',payload)
 (base/'baseline/index.html').write_text(browser)
 print(csv_path);print(base/'baseline/index.html')
if __name__=='__main__':main()
