#!/usr/bin/env python3
"""Create/append the stable MPC parameter schema from native patch fields.

Run after compiling dump_mpc_fields.cpp. Existing IDs and indices are kept.
The generated C++ uses direct field access, never visitPatch() on the audio thread.
"""
import argparse
import json
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT/'mpc/Virion'


def expression(key):
    patterns=[
        (r'ti2Amplitude(\d+)',r'ti2AmplitudeControls[\1]'),
        (r'wavetable(\d+)\.id',r'wavetableIds[\1]'),
        (r'wavetable(\d+)\.position',r'wavetablePositions[\1]'),
        (r'wavetable(\d+)\.interpolate',r'wavetableInterpolation[\1]'),
        (r'wavetable(\d+)\.sharpness',r'wavetableSharpness[\1]'),
        (r'grain(\d+)\.mode',r'ti2GrainMode[\1]'),
        (r'grain(\d+)\.spread',r'ti2GrainSpread[\1]'),
        (r'grain(\d+)\.shift',r'ti2GrainShift[\1]'),
        (r'grain(\d+)\.detune',r'ti2GrainDetune[\1]'),
        (r'wavePWM(\d+)\.enabled',r'ti2WavePWM[\1]'),
        (r'wavePWM(\d+)\.width',r'ti2WavePWMWidth[\1]'),
        (r'wavePWM(\d+)\.detune',r'ti2WavePWMDetune[\1]'),
        (r'hyper(\d+)\.enabled',r'ti2HyperSaw[\1]'),
        (r'hyper(\d+)\.density',r'hyperDensity[\1]'),
        (r'hyper(\d+)\.spread',r'hyperSpread[\1]'),
        (r'hyper(\d+)\.sync',r'hyperSync[\1]'),
        (r'classic(\d+)\.id',r'classicWaveIds[\1]'),
        (r'classic(\d+)\.shape',r'classicShapes[\1]'),
        (r'arpStep(\d+)\.(\w+)',r'arpeggiator.steps[\1].\2'),
        (r'modEnvelope(\d+)\.(\w+)',r'modulationEnvelopes[\1].\2'),
        (r'lfo(\d+)\.(\w+)',r'lfos[\1].\2'),
        (r'mod(\d+)\.(\w+)',r'modulation[\1].\2'),
    ]
    for pattern,replacement in patterns:
        if re.fullmatch(pattern,key):return re.sub(pattern,replacement,key)
    return key


def human(key):
    aliases={'gain':'Master','cutoffHz':'Cutoff 1','cutoff2Hz':'Cutoff 2','resonanceQ':'Resonance 1','resonance2Q':'Resonance 2',
             'oscillator1':'Osc 1 Wave','oscillator2':'Osc 2 Wave','oscillator3':'Osc 3 Wave',
             'oscillatorMix':'Osc Mix','pulseWidth':'Pulse Width 1','pulseWidth2':'Pulse Width 2',
             'ti2Amplitude':'TI2 Amp Mode'}
    if key in aliases:return aliases[key]
    key=re.sub(r'arpStep(\d+)\.',lambda m:f'Step {int(m[1])+1:02d} ',key)
    key=re.sub(r'modEnvelope(\d+)\.',lambda m:f'Mod Env {int(m[1])+1} ',key)
    key=re.sub(r'mod(\d+)\.',lambda m:f'Route {int(m[1])+1:02d} ',key)
    key=re.sub(r'lfo(\d+)\.',lambda m:f'LFO {int(m[1])+1} ',key)
    key=re.sub(r'(wavetable|classic)(\d+)\.',lambda m:f'{m[1].title()} {int(m[2])+1} ',key)
    key=re.sub(r'ti2Amplitude(\d+)',lambda m:'TI2 Amp '+['Attack','Decay','Sustain','Slope','Release'][int(m[1])],key)
    key=key.replace('arpeggiator.','Arp ').replace('effects.','').replace('amplitude.','Amp ').replace('filterEnvelope.','Filter Env ')
    key=re.sub(r'([a-z])([A-Z])',r'\1 \2',key)
    key=re.sub(r'oscillator(\d)',r'Osc \1',key)
    return key[:1].upper()+key[1:]


def descriptor(field):
    key=field['field'];kind=field['kind'];default=field['default']
    d=dict(id=key,name=human(key),field=key,expression=expression(key),kind=kind,default=default,min=0,max=1,scale=1,unit='')
    if kind=='choice':
        d['choices']=field['choices'].split('|');d['max']=len(d['choices'])-1
        if key=='unison':d.update(kind='int',min=1,max=8);d.pop('choices')
    elif kind=='bool':pass
    elif kind=='int':
        d['max']=127
        if key.endswith('.id'):d['max']=99 if key.startswith('wavetable') else 63
        if re.fullmatch(r'grain\d+\.mode',key):d['max']=7
        if key=='arpeggiator.pattern':d['max']=63
        if key=='arpeggiator.octaves':d.update(min=1,max=4)
        if key=='arpeggiator.clock':d.update(max=17)
        if key=='arpeggiator.userLength':d.update(min=1,max=32)
    elif key.endswith(('.attack','.decay','.release')):
        d.update(kind='float',min=0,max=30000,scale=.001,unit='ms',default=default*1000,skew=.25)
    elif key in ['cutoffHz','cutoff2Hz']:
        d.update(kind='log',min=20,max=18000,unit='Hz')
    elif key in ['resonanceQ','resonance2Q']:d.update(min=.5,max=10,unit='Q')
    elif 'Semitones' in key:d.update(min=-96,max=96,unit='st')
    elif 'DetuneCents' in key or key=='detuneCents':d.update(min=0 if key=='unisonDetuneCents' else -100,max=100,unit='ct')
    elif key in ['filterEnvelopeOctaves','velocityToCutoff']:d.update(min=-8,max=8,unit='oct')
    elif key.endswith('.amount'):d.update(min=-48,max=48)
    elif key=='fmAmount':d.update(min=0,max=48,unit='depth')
    elif key=='effects.drive':d.update(min=1,max=20,unit='x')
    elif key in ['effects.chorusRateHz','lfo0.rateHz','lfo1.rateHz']:
        d.update(kind='log',min=.01,max=10 if key.startswith('effects') else 40,unit='Hz')
    elif key=='effects.chorusDepthMs':d.update(min=0,max=8,unit='ms')
    elif key=='effects.delaySeconds':d.update(kind='log',min=1,max=2000,default=default*1000,scale=.001,unit='ms')
    elif key=='effects.delayBeats' or key.endswith('.beatsPerCycle'):d.update(kind='log',min=.0625,max=16 if key.startswith('effects') else 64,unit='beats')
    elif key=='arpeggiator.tempo':d.update(min=63,max=190,unit='BPM')
    else:
        d.update(min=-200 if key=='keyTracking' else -100 if key in ['pan','amplitudeVelocityAmount'] else 0,
                 max=200 if key=='keyTracking' else 95 if key in ['effects.delayFeedback','effects.reverbDamping'] else 100,
                 default=default*100,scale=.01,unit='%')
        if key in ['pulseWidth','pulseWidth2']:d.update(min=5,max=95)
    return d


def generate_header(parameters):
    lines=['// Generated from parameters.json; IDs/order are permanent.','#pragma once',f'constexpr int kParamCount={len(parameters)};',
           'constexpr int kMacroStart=1;', 'inline void declareParameters(mpc::Plugin& plugin) {']
    for p in parameters:
        args=[json.dumps(p['id']),json.dumps(p['name'])]
        if p['kind']=='choice':args+=['{'+','.join(json.dumps(x) for x in p['choices'])+'}',str(int(p['default']))]
        elif p['kind']=='bool':args+=['true' if p['default'] else 'false']
        else:
            args += [str(p[k]) for k in ('min','max','default')]+[json.dumps(p['unit'])]
            if p['kind']!='int':
                args+=['2' if p['max']<=48 else '0']
                if p['kind']=='float':args+=[str(p.get('skew',1))]
        method={'float':'floatParam','log':'logParam','int':'intParam','choice':'choiceParam','bool':'boolParam'}[p['kind']]
        if p.get('readonly'):
            lines.append('    {auto p=mpc::'+method+'('+','.join(args)+');p.automatable=false;plugin.addParam(p);}')
        else:lines.append('    plugin.addParam(mpc::'+method+'('+','.join(args)+'));')
    lines += ['}','template<class Read> inline void applyNative(virion::Patch& patch,Read read) {']
    for i,p in enumerate(parameters):
        if 'expression' not in p:continue
        field='patch.'+p['expression']
        lines.append(f'    {field}=static_cast<std::decay_t<decltype({field})>>(read({i})*{p["scale"]});')
    lines+=['}','inline std::vector<float> valuesForPatch(const virion::Patch& patch) {','    std::vector<float> values(kParamCount);']
    for i,p in enumerate(parameters):
        value=f'float(double(patch.{p["expression"]})/{p["scale"]})' if 'expression' in p else str(p['default'])
        lines.append(f'    values[{i}]={value};')
    lines+=['    return values;','}']
    (PROJECT/'src/Parameters.hpp').write_text('\n'.join(lines)+'\n')


def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('fields',type=Path);args=ap.parse_args()
    fields=json.loads(args.fields.read_text());schema=PROJECT/'parameters.json'
    if schema.exists():parameters=json.loads(schema.read_text())
    else:
        parameters=[descriptor(next(f for f in fields if f['field']=='gain'))]
        for name,default in [('Brightness',50),('Resonance',50),('Movement',50),('Character',0),('Attack',50),('Release',50),('Space',0),('Width',100)]:
            parameters.append(dict(id='macro.'+name.lower(),name=name,kind='float',min=0,max=100,default=default,scale=1,unit='%'))
    present={p.get('field') for p in parameters}
    for field in fields:
        if field['field'] not in present:parameters.append(descriptor(field))
    if {p.get('field') for p in parameters if 'field' in p}!={f['field'] for f in fields}:
        raise ValueError('Native fields were removed: preserve the ABI and migrate explicitly')
    schema.write_text(json.dumps(parameters,indent=2)+'\n');generate_header(parameters)
    print(f'{len(fields)} native fields, {len(parameters)} total parameters; every native field bound.')


if __name__=='__main__':main()
