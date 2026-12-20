#!/usr/bin/env python3
"""Plan 97 paired source interventions after three real bootstrap investigators."""
import argparse,json
from pathlib import Path
import source_isolation as c

def plans():
    rows=[]
    def add(domain,source,mode,field,a,b,note=69,extra=None,question='Does the original source dependency reach native rendering?'):
        keys=c.SOURCE[source];common={33:127 if source else 0,keys['type']:mode,keys['wave']:13 if mode>=2 else 0}
        common.update(extra or {});first=common|{field:a};second=common|{field:b}
        c.values(first);c.values(second)
        rows.append(dict(domain=domain,source=source+1,mode=mode,field=field,note=note,base=first,alternate=second,question=question))
    for source in [0,1]:
        k=c.SOURCE[source]
        for raw in [0,64,127]:
            for note in [48,84]:add('classic-pitch',source,0,k['keyfollow'],96,raw,note,question='Does classic keyfollow follow the already recovered raw source-pitch law? Endpoint127 maps128. No fitted frequency correction.')
        for raw in [63,65,71,76]:add('classic-pitch',source,0,k['coarse'],64,raw,question='Does default classic coarse pitch consume the original remainder table or equal-tempered generic tuning?')
    for source in [0,1]:
        k=c.SOURCE[source]
        for a,b in [(0,1),(1,13),(13,63)]:add('classic-wave-shape',source,0,k['wave'],a,b)
        for a,b in [(0,32),(32,64),(64,96),(64,127)]:add('classic-wave-shape',source,0,k['shape'],a,b,extra={k['wave']:13})
        for raw in [0,127]:add('classic-wave-shape',source,0,k['width'],64,raw,extra={k['shape']:127})
    for source in [0,1]:
        k=c.SOURCE[source]
        for a,b in [(1,2),(1,7),(7,13),(13,31),(31,63)]:add('wavetable',source,2,k['wave'],a,b,extra={k['shape']:64})
        for a,b in [(0,64),(64,127)]:add('wavetable',source,2,k['shape'],a,b)
        add('wavetable',source,2,k['sharpness'],0,127,extra={k['shape']:37})
        add('wavetable',source,2,k['coarse'],64,63)
        add('wavetable',source,2,k['keyfollow'],96,64,note=84)
    for source in [0,1]:
        k=c.SOURCE[source]
        for raw in [0,32,96,127]:add('wave-pwm',source,3,k['width'],64,raw,extra={k['shape']:64})
        for raw in [32,127]:add('wave-pwm',source,3,k['detune'],0,raw,extra={k['shape']:64})
    for source in [0,1]:
        k=c.SOURCE[source]
        for mode in [4,5,6,7]:
            add('grain-formant',source,mode,k['shift'],64,96,extra={k['shape']:64})
            add('grain-formant',source,mode,k['spread'],64,127 if mode%2 else 0,extra={k['shape']:64})
    for source in [0,1]:
        k=c.SOURCE[source]
        for a,b in [(1,64),(64,127)]:add('hypersaw',source,1,k['shape'],a,b)
        add('hypersaw',source,1,k['width'],0,127,extra={k['shape']:96})
        for mode in [5,7]:add('grain-formant',source,mode,k['detune'],0,64,extra={k['shape']:64})
    add('source-initial-phase',1,2,163,1,127,extra={24:31,22:64})
    assert len(rows)==97
    return [dict(id=index+4,successor=index+6 if index+6<=100 else None,**row) for index,row in enumerate(rows)]

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--base',type=Path,required=True);args=parser.parse_args();out=args.base/'campaign';out.mkdir(exist_ok=True,parents=True)
    rows=plans()
    for row in rows:
        folder=out/f"worker{row['id']:03d}";folder.mkdir(exist_ok=True)
        (folder/'task.json').write_text(json.dumps(row,indent=2)+'\n')
    (out/'plan.json').write_text(json.dumps(dict(bootstrap_workers=3,paired_workers=len(rows),total_actual_workers_requested=100,tasks=rows),indent=2)+'\n')
    print('Planned97paired workers; plans are NOT spawned agents')
if __name__=='__main__':main()
