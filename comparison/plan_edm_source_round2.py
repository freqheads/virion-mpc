#!/usr/bin/env python3
"""Declare97 fresh EDM source counterfactuals before launching their investigators."""
import argparse
import hashlib
import json
from pathlib import Path

import edm_source_isolation as source

QUOTAS = {0:32, 1:13, 2:17, 3:7, 4:2, 5:10, 6:6, 7:10}


def make_tasks(base, priority):
    inventory = json.loads((base / 'inventory.json').read_text())
    prior = json.loads(priority.read_text())
    scores = {(r['id'], r['source']):r['steady_metrics']['spectral_magnitude_rmse_db']
              for r in prior['cases']}
    tasks = []
    for mode, count in QUOTAS.items():
        pool = [r for r in inventory['sources'] if r['mode'] == mode]
        pool.sort(key=lambda r:(-(scores[(r['preset_id'], r['source'])] or 0), r['preset_id'], r['source']))
        if len(pool) < count:
            raise ValueError('Insufficient actual EDM source modes')
        for ordinal, entry in enumerate(pool[:count]):
            number = len(tasks) + 4
            slot = entry['source']
            keys = source.SOURCE[slot-1]
            message = (base / 'presets' / (entry['preset_id'] + '.syx')).read_bytes()
            raw = source.controls(message, slot)
            kind = ordinal % 6
            note_a = note_b = 81
            edits = {}
            if kind == 0:
                note_a, note_b = 57, 81
                question = 'Does this actual EDM source preserve pitch/initialization/attenuation over two octaves, at fresh notes57/81?'
            elif kind == 1:
                key = keys['coarse']
                edits[key] = raw[key] + 7 if raw[key] <= 120 else raw[key] - 7
                question = 'Does a seven-semitone original coarse intervention reach the prepared/generic source consumer, including high-pitch attenuation?'
            elif kind == 2:
                key = keys['keyfollow']
                edits[key] = 64 if raw[key] != 64 else 127
                question = 'With corrected keytrackingON in both native cells, what source pitch/gain response remains wrong at note81?'
            elif kind == 3:
                key = keys['shape'] if mode <= 1 else keys['wave'] if mode in (2, 3) else keys['detune']
                edits[key] = (raw[key] + 17) % 128 if mode <= 1 else (raw[key] + 1 if raw[key] < 99 else 98) if mode in (2, 3) else (raw[key] + 1) % 128
                question = 'Does this previously untested advanced wave-ID/grain-detune dependency reach both renderers while mode/other local controls remain original? Classic/HyperSaw use shape/density.'
            elif kind == 4:
                edits[163] = 1 if raw[163] != 1 else 127
                question = 'Does an explicit fixed startup-phase intervention reach the actual source allocation? Retain mode and all local wave/grain controls, with no time alignment.'
            else:
                key = 26 if slot == 2 else keys['coarse']
                edits[key] = (0 if raw[key] else 1) if slot == 2 else (raw[key] + 1) % 128
                question = 'Does actual source2 fine versus zero expose the exact/generic handoff? Source1 uses a single coarse step. No mode substitution or guard relaxation.'
            source.controls(message, slot, edits)
            task = dict(id=number, preset_id=entry['preset_id'], name=entry['name'], source=slot, mode=mode,
                        matched_sha256=entry['matched_sha256'], original_editbuffer_sha256=entry['original_editbuffer_sha256'],
                        note_a=note_a, note_b=note_b, base_edits={}, alternate_edits=edits,
                        question=question, keytracking_enabled=True,
                        edm_source_values=entry['selected_source_values'], singleton_unison=True)
            tasks.append(task)
    if len(tasks) != 97 or len({(r['preset_id'],r['source']) for r in tasks}) != 97:
        raise ValueError('Incorrect/duplicate task coverage')
    return tasks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--priority', type=Path, required=True)
    args = parser.parse_args()
    tasks = make_tasks(args.base, args.priority)
    for task in tasks:
        folder = args.base / 'campaign' / f"worker{task['id']:03d}"
        folder.mkdir(exist_ok=True, parents=True)
        (folder / 'task.json').write_text(json.dumps(task, indent=2) + '\n')
    plan = dict(bootstrap=3, paired_workers=97, total_requested=100, plans_are_not_agents=True,
                quotas=QUOTAS, prior_priority_sha256=hashlib.sha256(args.priority.read_bytes()).hexdigest(),
                selection='Within each original source mode, descending previous fixed-monitor spectral error; all selected regardless of subsequent outcome. Diagnostic selection, not an unbiased bank score.',
                tasks=tasks)
    (args.base / 'campaign' / 'plan.json').write_text(json.dumps(plan, indent=2) + '\n')
    print('97 unique source plans; no agents claimed by this planner')


if __name__ == '__main__':
    main()
