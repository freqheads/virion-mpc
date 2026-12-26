#!/usr/bin/env python3
"""Create/append the stable MPC parameter schema from native patch fields.

Run after compiling dump_mpc_fields.cpp. Existing IDs and indices are kept.
The generated C++ uses direct field access, never visitPatch() on the audio thread.
"""
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'mpc-skin/scripts'))
import mpc_graphics as graphics
import mpc_effects
import mpc_source_grid
from mpc_choice_panels import PAGE_SIZE
import argparse
import json
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT/'mpc/Virion'
OSCILLATOR_TYPES=['Classic','Hypersaw','Wavetable','Wavetable PWM','Simple Grain Table','Complex Grain Table','Simple Formant Table','Complex Formant Table']
UI_PAGES=[('Main',0),('Osc Mix',7),('Osc 1',1),('Osc 2',2),('Osc 3',4),('Osc More',0),
          ('Filters',24),('Filter More',0),('Envelopes',0),('Envelope More',0),('LFOs',96),
          ('Mod Matrix',0),('Legacy Routes 01-08',0),
          *[(f'Legacy Routes {start+1:02d}-{start+4:02d}',0) for start in range(8,32,4)],
          ('Effects 1',0),('Effects 2',0),('Effects More',0),('Arpeggiator',0)]
UI_GRAPH_REQUEST_PAGES={'oscMix':1,'osc1':2,'osc2':3,'osc3':4,'filters':6,'lfos':10}


TI_MATRIX_CHOICES={
    'source': [(0,'Off'),(2,'Chan Pressure'),(3,'Mod Wheel'),(19,'Amp Envelope'),
               (20,'Filter Envelope'),(21,'LFO 1 bipolar'),(22,'LFO 2 bipolar'),
               (24,'Velocity On'),(26,'Key Follow'),(38,'Envelope 3'),(39,'Envelope 4')],
    'destination': [(0,'Off'),(1,'Patch Volume'),(3,'Panorama'),(4,'Transpose'),
                    (20,'Osc Balance'),(24,'Filter 1 Cutoff'),(25,'Filter 2 Cutoff')],
}


def ti_matrix_labels(table):
    text=(ROOT/'include/virion/virus_performance.hpp').read_text()
    codes=text.split(table+'{{',1)[1].split('}}',1)[0]
    return [label or f'Reserved TI {code}' for code,(label,_) in
            enumerate(re.findall(r'"([^"]+)"|(nullptr)',codes))]


for role,table in [('source','matrixSources'),('destination','matrixDestinations')]:
    existing={code for code,_ in TI_MATRIX_CHOICES[role]}
    TI_MATRIX_CHOICES[role].extend((code,label) for code,label in enumerate(ti_matrix_labels(table))
                                   if code not in existing)


def add_ti_matrix_parameters(parameters):
    existing={parameter['id']:parameter for parameter in parameters}

    def add(identity, name, kind, maximum, minimum=0, default=0, **values):
        spec=dict(id=identity,name=name,kind=kind,min=minimum,max=maximum,
                  default=default,scale=1,unit='',readonly=True,**values)
        if identity in existing:
            existing[identity].clear()
            existing[identity].update(spec)
        else:parameters.append(spec)

    def choice_controls(prefix, labels):
        add(prefix+'.cursor', 'Matrix Highlight', 'choice', len(labels)-1, choices=labels)
        max_page=max(1,(len(labels)-1)//10)
        add(prefix+'.page', 'Matrix Menu Page', 'int', max_page,
            menuChoices=[str(page+1) for page in range(max_page+1)])

    for slot in range(6):
        prefix=f'ui.tiMatrix.{slot}'
        for suffix, role in [('source','source'),*((f'dest{leg}','destination') for leg in range(3))]:
            identity=f'{prefix}.{suffix}'
            name=f'Slot {slot+1} '+('Source' if role=='source' else f'Destination {int(suffix[-1])+1}')
            labels=[label for _, label in TI_MATRIX_CHOICES[role]]
            add(identity,name,'choice',len(labels)-1,choices=labels)
            add(identity+'.available',name+' Available','bool',1,default=1)
            add(identity+'.label',name+' Original','int',255)
            panel='ui.choice.'+identity
            choice_controls(panel,labels)
            add(panel+'.open','Matrix Menu Open','bool',1)
            add(panel+'.confirm','Matrix Menu Confirm','bool',1)
        for leg in range(3):
            add(f'{prefix}.amount{leg}',f'Slot {slot+1} Amount {leg+1}', 'int',63,minimum=-64)
    # The SDK restores in parameter order. Apply the saved highlight after
    # opening a panel seeds its default cursor.
    for role, options in TI_MATRIX_CHOICES.items():
        choice_controls('ui.tiMatrix.shared.'+role, [label for _, label in options])

    # One command and ten derived labels serve all compact TI matrix menus.
    add('ui.tiMatrix.shared.pick', 'Matrix Option Touch', 'int', PAGE_SIZE)
    for row in range(PAGE_SIZE):
        add(f'ui.tiMatrix.shared.row{row}', f'Matrix Option {row+1}', 'int',
            2*sum(len(options) for options in TI_MATRIX_CHOICES.values()))


def add_soft_knob_label_parameters(parameters):
    labels=ti_matrix_labels('softKnobNames')
    labels[0]='Auto (assignment)'
    byid={parameter['id']:parameter for parameter in parameters}
    for slot in range(3):
        identity=f'tiModulation.softName{slot}'
        target=byid[identity]
        target.update(name=f'Soft Knob {slot+1} Label',menuChoices=labels,menuValueCount=128,ui_control=True)
        prefix='ui.choice.'+identity
        # Keep the three saved 7-bit fields at their existing indices. Only
        # transient picker controls append, even on a second regeneration.
        specs=[
            ('open','bool',1,{}),
            ('page','int',(len(labels)-1)//10,{'menuChoices':[str(page+1) for page in range((len(labels)+9)//10)]}),
            ('cursor','choice',len(labels)-1,{'choices':labels}),
            ('confirm','bool',1,{}),
        ]
        for suffix,kind,maximum,extra in specs:
            key=prefix+'.'+suffix
            spec=dict(id=key,name=f'Soft Knob {slot+1} Label {suffix}',
                      kind=kind,min=0,max=maximum,default=0,scale=1,unit='',readonly=True,**extra)
            if key in byid:byid[key].update(spec)
            else:parameters.append(spec)


def expression(key):
    patterns=[
        (r'tiModulation.soft(Destination|Name)(\d+)',r'tiModulation.soft\1s[\2]'),
        (r'tiModulation.slot(\d+)\.(destination|amount)(\d+)',r'tiModulation.slots[\1].\2s[\3]'),
        (r'tiModulation.slot(\d+)\.source',r'tiModulation.slots[\1].source'),
        (r'tiModulation.lfo(\d+)\.(\w+)',r'tiModulation.lfos[\1].\2'),
        (r'tiModulation.lfo([12])Depth(\d+)',r'tiModulation.lfo\1Depths[\2]'),
        (r'ti2FilterEnvelope(\d+)',r'ti2FilterEnvelopeControls[\1]'),
        (r'ti2Amplitude(\d+)',r'ti2AmplitudeControls[\1]'),
        (r'ti2CoarseRaw(\d+)',r'ti2CoarseRaw[\1]'),
        (r'ti2KeyfollowRaw(\d+)',r'ti2KeyfollowRaw[\1]'),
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
        (r'classic(\d+)\.blend',r'classicWaveBlends[\1]'),
        (r'classic([01])\.keyFollow',r'classicKeyFollow[\1]'),
        (r'classic([01])\.keyFollowOverride',r'classicKeyFollowOverride[\1]'),
        (r'arpStep(\d+)\.(\w+)',r'arpeggiator.steps[\1].\2'),
        (r'modEnvelope(\d+)\.(\w+)',r'modulationEnvelopes[\1].\2'),
        (r'lfo(\d+)\.(\w+)',r'lfos[\1].\2'),
        (r'mod(\d+)\.(\w+)',r'modulation[\1].\2'),
        (r'matrix(\d+)\.source',r'modulationMatrix[\1].source'),
        (r'matrix(\d+)\.target(\d+)\.(\w+)',r'modulationMatrix[\1].targets[\2].\3'),
    ]
    for pattern,replacement in patterns:
        if re.fullmatch(pattern,key):return re.sub(pattern,replacement,key)
    return key


def human(key):
    aliases={'gain':'Patch','cutoffHz':'Cutoff 1','cutoff2Hz':'Cutoff 2','resonanceQ':'Resonance 1','resonance2Q':'Resonance 2',
             'oscillator1':'Osc 1 Wave','oscillator2':'Osc 2 Wave','oscillator3':'Osc 3 Wave',
             'oscillatorMix':'Osc 1/2 Balance','pulseWidth':'Pulse Width 1','pulseWidth2':'Pulse Width 2',
             'ti2Amplitude':'TI2 Amp Mode'}
    if key in aliases:return aliases[key]
    key=re.sub(r'arpStep(\d+)\.',lambda m:f'Step {int(m[1])+1:02d} ',key)
    key=re.sub(r'modEnvelope(\d+)\.',lambda m:f'Mod Env {int(m[1])+1} ',key)
    key=re.sub(r'mod(\d+)\.',lambda m:f'Route {int(m[1])+1:02d} ',key)
    key=re.sub(r'matrix(\d+)\.(?:target(\d+)\.)?',lambda m:f'Slot {int(m[1])+1} '+(f'Target {int(m[2])+1} ' if m[2] is not None else ''),key)
    key=re.sub(r'lfo(\d+)\.',lambda m:f'LFO {int(m[1])+1} ',key)
    key=re.sub(r'(wavetable|classic)(\d+)\.',lambda m:f'{m[1].title()} {int(m[2])+1} ',key)
    key=re.sub(r'ti2FilterEnvelope(\d+)',lambda m:'TI2 Filter '+{0:'Attack',1:'Decay',2:'Sustain',4:'Release'}[int(m[1])],key)
    key=re.sub(r'ti2Amplitude(\d+)',lambda m:'TI2 Amp '+['Attack','Decay','Sustain','Slope','Release'][int(m[1])],key)
    key=key.replace('arpeggiator.','Arp ').replace('effects.','').replace('amplitude.','Amp ').replace('filterEnvelope.','Filter Env ')
    key=re.sub(r'([a-z])([A-Z])',r'\1 \2',key)
    key=re.sub(r'oscillator(\d)',r'Osc \1',key)
    return key[:1].upper()+key[1:]


def internal_dsp_metadata(key):
    # Preserve source semantics through program/chunk roundtrips without adding
    # raw implementation flags to the touch UI or changing existing control IDs.
    return bool(re.fullmatch(
        r'ti2(?:ParallelMix|UnisonMix|PanRaw|UnisonSpreadRaw|ClassicCoupled|PitchControls|TransposeRaw|FineRaw|UnisonDetuneRaw|CoarseRaw[01]|KeyfollowRaw[01]|ClassicPulseWidth|WaveBootstrap|OutputHighpass|LevelCalibration|OscillatorMix|ClassicSourceGain|WavePhase|WaveFmAmount|WaveFmMode|OscInitPhase|AmplitudeVelocity|AmplitudeVelocityDepth)'
        r'|classic[01]\.keyFollowOverride|wavetable[0-2]\.sharpness|grain[0-2]\.(?:mode|spread|shift|detune)'
        r'|wavePWM[0-2]\.(?:enabled|width|detune)|hyper[0-2]\.(?:enabled|density|spread|sync)', key))


def matrix_choice_group(identity):
    if re.fullmatch(r'(?:mod|matrix)\d+\.source',identity):return 'source'
    if re.fullmatch(r'mod\d+\.destination',identity):return 'destination'
    if re.fullmatch(r'matrix\d+\.target\d+\.destination',identity):return 'matrixDestination'
    return None


MATRIX_CHOICE_GROUPS=('source','destination','matrixDestination')


def extended_effect_descriptor(field):
    name=field['field'].removeprefix('effects.')
    source=(ROOT/'include/virion/extended_effect_fields.hpp').read_text()
    match=re.search(r'X\(([^,]+), '+re.escape(name)+r', ([^,]+), ([^,]+), ([^)]+)\)',source)
    if not match:return None
    native_type,_,low,high=match.groups();low=float(low);high=float(high)
    d=dict(id=field['field'],name=human(field['field']),field=field['field'],expression=field['field'],kind=field['kind'],default=field['default'],min=low,max=high,scale=1,unit='')
    if name.endswith('Hz'):d.update(kind='log',unit='Hz') if low>0 else d.update(unit='Hz')
    elif name.endswith('Ms'):d['unit']='ms'
    elif name.endswith('Db'):d['unit']='dB'
    elif name.endswith('Beats'):d.update(kind='log',unit='beats')
    elif name=='atomizerTranspose':d['unit']='st'
    elif native_type=='double' and low>=-1 and high<=1:
        d.update(min=low*100,max=high*100,default=field['default']*100,scale=.01,unit='%')
    if native_type=='std::uint8_t':d['menuChoices']=mpc_effects.CHOICES.get(name,[str(i) for i in range(int(low),int(high)+1)])
    return d


def descriptor(field):
    extended=extended_effect_descriptor(field) if field['field'].startswith('effects.') else None
    if extended:return extended
    key=field['field'];kind=field['kind'];default=field['default']
    d=dict(id=key,name=human(key),field=key,expression=expression(key),kind=kind,default=default,min=0,max=1,scale=1,unit='')
    if key.startswith('tiModulation.'):
        if key.endswith(('.enabled','.envelope','.mono')) or key=='tiModulation.lfo3Sync':
            return dict(d,readonly=True)
        if key.endswith('.source'):d.update(max=39)
        elif key in ('tiModulation.lfo2.destination','tiModulation.classicFmSource'):d.update(max=6)
        elif key in ('tiModulation.filterFmDepth','tiModulation.velocityFmDepth'):d.update(min=-64,max=63)
        elif key.endswith('.extraWave'):d.update(max=63)
        elif key=='tiModulation.lfo3Wave':d.update(max=67)
        elif key=='tiModulation.lfo3Rate':d.update(kind='log',min=.01,max=40,unit='Hz')
        elif key=='tiModulation.lfo3Beats':d.update(kind='log',min=.0625,max=64,unit='beats')
        elif key!='tiModulation.lfo2.amount' and (re.search(r'(\.amount\d*|Depth\d|\.contour)$',key)):
            d.update(min=-64,max=63)
        else:d.update(max=127)
        return dict(d,readonly=True)
    if internal_dsp_metadata(key):d['readonly']=True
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
        if key=='filterSaturation':d.update(max=14)
    elif key.endswith(('.attack','.decay','.release')):
        d.update(kind='float',min=0,max=30000,scale=.001,unit='ms',default=default*1000,skew=.25)
    elif key in ['cutoffHz','cutoff2Hz']:
        d.update(kind='log',min=20,max=18000,unit='Hz')
    elif key in ['resonanceQ','resonance2Q']:d.update(min=.5,max=10,unit='Q')
    elif 'Semitones' in key:d.update(min=-96,max=96,unit='st')
    elif 'DetuneCents' in key or key=='detuneCents':d.update(min=0 if key=='unisonDetuneCents' else -100,max=100,unit='ct')
    elif key in ['filter1EnvelopeOctaves','filter2EnvelopeOctaves']:d.update(min=0,max=8,unit='oct')
    elif key in ['classic0.keyFollow','classic1.keyFollow']:d.update(min=-64,max=64,default=default*32,scale=1/32,unit='',skew=2.409420839653209)
    elif key in ['filter1KeyTracking','filter2KeyTracking']:d.update(min=-200,max=200,default=default*100,scale=.01,unit='%')
    elif key in ['filter1VelocityEnvelope','filter2VelocityEnvelope','filter1VelocityResonance','filter2VelocityResonance']:d.update(min=-100,max=100,default=default*100,scale=.01,unit='%')
    elif key=='filter2OffsetSemitones':d.update(min=-64,max=63,unit='st')
    elif key in ['filterEnvelopeOctaves','velocityToCutoff']:d.update(min=-8,max=8,unit='oct')
    elif key.endswith('.amount'):d.update(min=-48,max=48)
    elif key=='fmAmount':d.update(min=0,max=48,unit='depth')
    elif key=='oscillatorSectionGain':d.update(kind='int',min=0,max=127,default=64,scale=1/64,unit='')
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
    editable=[i for i,p in enumerate(parameters) if not p.get('readonly') and not p['id'].startswith('browser.')]
    patch_parameters=[i for i,p in enumerate(parameters) if i in editable or 'expression' in p]
    byid={p['id']:i for i,p in enumerate(parameters)}
    lines=['// Generated from parameters.json; IDs/order are permanent.','#pragma once','#include <array>',f'constexpr int kParamCount={len(parameters)};',
           f'constexpr int kKeyModeIndex={byid["keyMode"]},kMonoSwitchIndex={byid["ui.voice.mono"]},kLastMonoModeIndex={byid["ui.voice.lastMonoMode"]};',
           f'inline constexpr std::array<int,{len(editable)}> kEditableParameters{{'+','.join(map(str,editable))+'};',
           f'inline constexpr std::array<int,{len(patch_parameters)}> kPatchParameters{{'+','.join(map(str,patch_parameters))+'};',
           'inline constexpr std::array<int,4> kAmpParameters{'+','.join(str(byid['amplitude.'+s]) for s in ['attack','decay','sustain','release'])+'};',
           'inline constexpr std::array<int,4> kFilterEnvParameters{'+','.join(str(byid['filterEnvelope.'+s]) for s in ['attack','decay','sustain','release'])+'};',
           'inline constexpr std::array<int,4> kRawFilterEnvParameters{'+','.join(str(byid['ti2FilterEnvelope'+str(i)]) for i in [0,1,2,4])+'};',
           f'constexpr int kTI2FilterEnvelopeIndex={byid["ti2FilterEnvelope"]};',
           'inline constexpr std::array<int,4> kRawAmpParameters{'+','.join(str(byid['ti2Amplitude'+str(i)]) for i in [0,1,2,4])+'};',
           'inline constexpr std::array<int,3> kWavetableIdParameters{'+','.join(str(byid[f'wavetable{i}.id']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetableChosenParameters{'+','.join(str(byid[f'ui.osc{i+1}.tableChosen']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetablePositionParameters{'+','.join(str(byid[f'wavetable{i}.position']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetableInterpolateParameters{'+','.join(str(byid[f'wavetable{i}.interpolate']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetableSharpnessParameters{'+','.join(str(byid[f'wavetable{i}.sharpness']) for i in range(3))+'};',
           f'constexpr int kTI2WaveFMAmountIndex={byid["ti2WaveFmAmount"]};',
           f'constexpr int kTI2WaveFMModeIndex={byid["ti2WaveFmMode"]};',
           f'constexpr int kWavetableFMModeUIIndex={byid["source1.wavetable.fmMode"]};',
           'inline constexpr std::array<int,3> kWavetableNativeOptInParameters{'+','.join(str(byid[f'source{i}.wavetable.nativeOptIn']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetableOpenParameters{'+','.join(str(byid[f'ui.choice.wavetable{i}.id.open']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kOscillatorModeParameters{'+','.join(str(byid[f'oscillator{i+1}']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kSourceTypeParameters{'+','.join(str(byid[f'source{i}.type']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kSourceShapeParameters{'+','.join(str(byid[f'source{i}.waveform']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kOscillatorTypeParameters{'+','.join(str(byid[f'source{i}.algorithm']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kOscillatorNativeRequiredParameters{'+','.join(str(byid[f'source{i}.algorithm.nativeRequired']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kHyperEnabledParameters{'+','.join(str(byid[f'hyper{i}.enabled']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kHyperDensityParameters{'+','.join(str(byid[f'hyper{i}.density']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kHyperSpreadParameters{'+','.join(str(byid[f'hyper{i}.spread']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kHyperSyncParameters{'+','.join(str(byid[f'hyper{i}.sync']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavePWMEnabledParameters{'+','.join(str(byid[f'wavePWM{i}.enabled']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavePWMWidthParameters{'+','.join(str(byid[f'wavePWM{i}.width']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavePWMDetuneParameters{'+','.join(str(byid[f'wavePWM{i}.detune']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kGrainModeParameters{'+','.join(str(byid[f'grain{i}.mode']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kGrainShiftParameters{'+','.join(str(byid[f'grain{i}.shift']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kGrainSpreadParameters{'+','.join(str(byid[f'grain{i}.spread']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kGrainDetuneParameters{'+','.join(str(byid[f'grain{i}.detune']) for i in range(3))+'};',
           f'constexpr int kTI2WavePhaseIndex={byid["ti2WavePhase"]};',
           f'constexpr int kTI2WaveBootstrapIndex={byid["ti2WaveBootstrap"]};',
           'inline constexpr std::array<int,2> kFilterAvailableParameters{'+','.join(str(byid[f'visual.filter{i}.available']) for i in range(2))+'};',
           'inline constexpr std::array<int,2> kFilterCutoffParameters{'+','.join(str(byid[f'visual.filter{i}.cutoff']) for i in range(2))+'};',
           'inline constexpr std::array<int,2> kFilterQParameters{'+','.join(str(byid[f'visual.filter{i}.q']) for i in range(2))+'};',
           'inline constexpr std::array<int,2> kFilterBaseCutoffParameters{'+','.join(str(byid[key]) for key in ('cutoffHz','cutoff2Hz'))+'};',
           'inline constexpr std::array<int,2> kFilterBaseQParameters{'+','.join(str(byid[key]) for key in ('resonanceQ','resonance2Q'))+'};',
           f'constexpr int kFilterGraphOffsetIndex={byid["filter1.graph.offset"]};',
           f'constexpr int kFilterOffsetIndex={byid["filter2OffsetSemitones"]};',
           f'constexpr int kFilterCutoffLinkIndex={byid["filterCutoffLink"]};',
           'inline constexpr std::array<int,3> kScopeWindowParameters{'+','.join(str(byid[f'visual.scope.{i}.window']) for i in range(3))+'};',
           'struct LfoWaveBinding { int basic,extra,editor; };',
           'inline constexpr std::array<LfoWaveBinding,2> kLfoWaveBindings{{'+','.join(
               '{'+','.join(str(byid[key]) for key in (f'lfo{i}.waveform',f'tiModulation.lfo{i}.extraWave',f'ui.lfo{i}.waveform'))+'}'
               for i in range(2))+'}};',
           'inline constexpr std::array<int,2> kClassicKeyFollowParameters{'+','.join(str(byid[f'classic{i}.keyFollow']) for i in range(2))+'};',
           'inline constexpr std::array<int,2> kClassicKeyFollowOverrideParameters{'+','.join(str(byid[f'classic{i}.keyFollowOverride']) for i in range(2))+'};',
           'inline constexpr std::array<int,3> kClassicBlendParameters{'+','.join(str(byid[f'classic{i}.blend']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kClassicWaveParameters{'+','.join(str(byid[f'classic{i}.id']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kClassicShapeParameters{'+','.join(str(byid[f'classic{i}.shape']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kClassicWidthParameters{'+','.join(str(byid['pulseWidth2' if i==1 else 'pulseWidth']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kClassicUIShapeParameters{'+','.join(str(byid[f'source{i}.classic.shape']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kClassicUIWidthParameters{'+','.join(str(byid[f'source{i}.classic.width']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kClassicPulseRegionParameters{'+','.join(str(byid[f'source{i}.classic.pulseRegion']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kClassicDualParameters{'+','.join(str(byid[f'source{i}.classic.waveOrWidth']) for i in range(3))+'};',
           f'constexpr int kClassicNarrowWidthIndex={byid["ti2ClassicPulseWidth"]};',
           f'constexpr int kClassicOriginalMixIndex={byid["ti2OscillatorMix"]};',
           f'constexpr int kNativeFieldCount={sum("expression" in p for p in parameters)};',
           f'constexpr int kResourceStatusIndex={byid["resource.status"]};',
           f'constexpr int kTI2AmplitudeIndex={byid["ti2Amplitude"]};',
           f'constexpr int kMasterVolumeIndex={byid["project.masterVolume"]};',
           f'constexpr int kMasterVolumeUnity={parameters[byid["project.masterVolume"]]["unity"]};',
           f'constexpr int kMasterVolumeMaximum={parameters[byid["project.masterVolume"]]["max"]};',
           f'constexpr double kMasterVolumeMinimumDb={parameters[byid["project.masterVolume"]]["minimumDb"]};',
           f'constexpr double kMasterVolumeMaximumDb={parameters[byid["project.masterVolume"]]["maximumDb"]};',
           f'constexpr int kEngineThreadIndex={byid["project.engineThread"]};',
           f'constexpr int kEngineWorkerCountIndex={byid["project.engineWorkerCount"]};',
           f'constexpr int kNeonVoiceBatchingIndex={byid["project.neonVoiceBatching"]};',
           f'constexpr int kSharedUnisonFilterIndex={byid["project.sharedUnisonFilter"]};',
           f'constexpr int kAdaptivePolyphonyIndex={byid["project.adaptivePolyphony"]};',
           f'constexpr int kPatchComplexityIndex={byid["visual.patchComplexity"]};',
           f'constexpr int kPatchCapacityIndex={byid["visual.patchCapacity"]};',
           f'constexpr int kPatchFxIndex={byid["visual.patchFx"]};',
           f'constexpr int kPatchNoteLimitIndex={byid["visual.patchNoteLimit"]};',
           f'constexpr int kSettingsHealthIndex={byid["visual.settings.health"]};',
           'constexpr int kMacroStart=1;', 'inline void declareParameters(mpc::Plugin& plugin) {']
    for p in parameters:
        args=[json.dumps(p['id']),json.dumps(p['name'])]
        if p['kind']=='choice':args+=['{'+','.join(json.dumps(x) for x in p['choices'])+'}',str(int(p['default']))]
        elif p['kind']=='bool':args+=['true' if p['default'] else 'false']
        else:
            args += [str(p[k]) for k in ('min','max','default')]+[json.dumps(p['unit'])]
            if p['kind']!='int':
                args+=[str(p.get('decimals',2 if p['max']<=48 else 0))]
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
        if p['id'] in ('ui.lfo0.waveform','ui.lfo1.waveform'):
            lfo=int(p['id'][6])
            value=f'float(virion::tiLfoWaveform(patch.lfos[{lfo}].waveform,patch.tiModulation.lfos[{lfo}].extraWave))'
        if p['id'].startswith('source') and p['id'].endswith(('.type','.waveform')):
            osc=int(p['id'][6])+1
            mode=f'int(patch.oscillator{osc})'
            value=f'({mode}==4?1.f:0.f)' if p['id'].endswith('.type') else f'({mode}==4?1.f:float({mode}==5?4:{mode}))'
        if re.fullmatch(r'source\d+\.algorithm',p['id']):
            osc=int(p['id'][6]);mode=f'int(patch.oscillator{osc+1})'
            grain=f'patch.ti2GrainMode[{osc}]'
            value=f'({mode}==4?({grain}>=4&&{grain}<=7?float({grain}):(patch.ti2WavePWM[{osc}]?3.f:2.f)):({mode}==1&&patch.ti2HyperSaw[{osc}]?1.f:0.f))'
        if p['id']=='source1.wavetable.fmMode':value='float(std::min(unsigned(patch.ti2WaveFmMode),1u))'
        lines.append(f'    values[{i}]={value};')
    lines+=['    return values;','}']
    if 'visual.frame' in byid:
        lines.append(f'constexpr int kVisualFrameIndex={byid["visual.frame"]};')
        for bank in (0,1):
            keys=graphics.bank_keys(bank)
            lines.append(f'inline constexpr std::array<int,{len(keys)}> kVisualBank{bank}{{'+','.join(str(byid[k]) for k in keys)+'};')
    native_aliases=graphics.native_mpc_parameter_aliases(parameters)
    lines.append(f'inline constexpr int kNativeMpcParameterLimit={graphics.NATIVE_MPC_PARAMETER_LIMIT};')
    lines.append(f'inline constexpr std::array<int,{len(native_aliases)}> kNativeMpcParameterAliases{{'+
                 ','.join(map(str,native_aliases.values()))+'};')
    if all(f'source{osc}.ui.layout' in byid for osc in range(3)):
        lines.append('inline constexpr std::array<int,3> kSourceLayoutParameters{'+','.join(str(byid[f'source{osc}.ui.layout']) for osc in range(3))+'};')
    endpoints=[byid[f'visual.curve.{kind}.{channel}.end'] for kind,count in [('wave',3),('filter',2),('lfo',2)] for channel in range(count)]
    lines.append('inline constexpr std::array<int,7> kNativeCurveEndParameters{'+','.join(map(str,endpoints))+'};')
    lines.append('constexpr int kNativeCurveTimeIndex='+str(byid['visual.curve.time'])+';')
    lines.append('constexpr int kNativeFilterPreviewIndex='+str(byid['visual.filter.preview'])+';')
    lines.append('constexpr int kNativeFilterFrameIndex='+str(byid['visual.filter.frame'])+';')
    for name,points in (('kNativeFilterPreviewParameters',graphics.NATIVE_FILTER_PREVIEW_POINTS),
                        ('kAllNativeFilterPreviewParameters',graphics.NATIVE_FILTER_PREVIEW_PARAMETER_POINTS)):
        lines.append(f'inline constexpr std::array<std::array<int,{2*len(points)}>,2> {name}{{{{')
        for bank in range(2):
            indices=[byid[graphics.native_filter_preview_key(bank,channel,point)]
                     for point in points for channel in range(2)]
            lines.append('    {{'+','.join(map(str,indices))+'}},')
        lines.append('}};')
    lines.append(f'constexpr int kNativeTableLayers={graphics.NATIVE_TABLE_LAYERS};')
    lines.append(f'constexpr int kNativeTablePoints={graphics.NATIVE_TABLE_POINTS};')
    lines.append(f'constexpr int kNativeTableReferenceLayers={graphics.NATIVE_TABLE_REFERENCE_LAYERS};')
    lines.append(f'constexpr int kNativeTableFocusLayouts={graphics.NATIVE_TABLE_FOCUS_LAYOUTS};')
    lines.append(f'constexpr int kNativeTableReferencePoints={graphics.NATIVE_TABLE_REFERENCE_POINTS};')
    table_count=(graphics.NATIVE_TABLE_LAYERS+1)*graphics.NATIVE_TABLE_POINTS
    lines.append(f'inline constexpr std::array<std::array<int,{table_count}>,3> kNativeTableParameters{{{{')
    for osc in range(3):
        indices=[byid[graphics.native_table_key(osc,layer,point)] for layer in range(graphics.NATIVE_TABLE_LAYERS+1)
                 for point in range(graphics.NATIVE_TABLE_POINTS)]
        lines.append('    {{'+','.join(map(str,indices))+'}},')
    lines.append('}};')
    for name,key_for in [('Available',graphics.native_table_available_key),('Single',graphics.native_table_single_key)]:
        indices=','.join(str(byid[key_for(osc)]) for osc in range(3))
        lines.append(f'inline constexpr std::array<int,3> kNativeTable{name}Parameters{{'+indices+'};')
    lines.append('inline constexpr std::array<std::array<int,2>,3> kNativeTablePathParameters{{')
    for osc in range(3):
        indices=','.join(str(byid[graphics.native_table_path_key(osc,overview)]) for overview in (False,True))
        lines.append('    {{'+indices+'}},')
    lines.append('}};')
    lines.append('constexpr int kUIPageIndex='+str(byid['ui.page'])+';')
    lines.append('inline constexpr std::array<unsigned,23> kUIPageGraphMasks{'+','.join(str(mask) for _,mask in UI_PAGES)+'};')
    lines.append('inline constexpr std::array<int,6> kUIGraphRequestParameters{'+','.join(str(byid[f'ui.graphRequest.{name}']) for name in UI_GRAPH_REQUEST_PAGES)+'};')
    lines.append('inline constexpr std::array<unsigned,6> kUIGraphRequestMasks{'+','.join(str(UI_PAGES[page][1]) for page in UI_GRAPH_REQUEST_PAGES.values())+'};')
    lines.append('inline constexpr std::array<int,16> kUIQLinkParameters{'+','.join(str(byid[f'ui.qlink.{i}']) for i in range(16))+'};')
    # TI destination ordinals. Only map controls with an existing sound path.
    soft_targets={
        14:'gain',16:'pan',17:'ti2TransposeRaw',18:'tiModulation.portamento',19:'unisonDetuneCents',20:'unisonStereoSpread',
        22:'effects.chorusMix',23:'effects.chorusRateHz',24:'effects.chorusDepthMs',
        25:'effects.chorusDelayMs',26:'effects.chorusFeedback',
        27:'effects.delayMix',28:'effects.delaySeconds',29:'effects.delayFeedback',
        30:'effects.delayModRateHz',31:'effects.delayModDepthMs',
        34:'oscillator1Semitones',39:'tiModulation.filterFmDepth',
        41:'noiseLevel',42:'resonanceQ',43:'resonance2Q',
        44:'filter1EnvelopeOctaves',45:'filter2EnvelopeOctaves',
        46:'filter1KeyTracking',47:'filter2KeyTracking',
        48:'tiModulation.lfo0.contour',54:'tiModulation.lfo1.contour',
        60:'tiModulation.lfo3Rate',61:'tiModulation.lfo2.amount',
        62:'tiModulation.bendUp',63:'tiModulation.bendDown',
        65:'tiModulation.velocityFmDepth',66:'filter1VelocityEnvelope',67:'filter2VelocityEnvelope',
        68:'filter1VelocityResonance',69:'filter2VelocityResonance',
        80:'ti2OscInitPhase',81:'tiModulation.punch',82:'ringModLevel',83:'tiModulation.noiseColor',
        84:'effects.delayColor',87:'effects.drive',
        89:'oscillator3Level',90:'oscillator3Semitones',91:'oscillator3DetuneCents',
        92:'tiModulation.lfo0.amount',93:'tiModulation.lfo1.amount',
        94:'effects.phaserMix',95:'effects.phaserRateHz',96:'effects.phaserDepth',
        97:'effects.phaserFrequencyHz',98:'effects.phaserFeedback',99:'effects.phaserSpread',
        100:'effects.reverbSize',101:'effects.reverbDamping',102:'effects.reverbColor',103:'effects.reverbFeedback',
        105:'arpeggiator.mode',106:'arpeggiator.pattern',107:'arpeggiator.clock',
        108:'arpeggiator.noteLength',109:'arpeggiator.swing',110:'arpeggiator.octaves',
        111:'arpeggiator.hold',112:'effects.eqMidGainDb',113:'effects.eqMidFrequencyHz',
        114:'effects.eqMidQ',118:'effects.reverbMix',
        121:'grain0.shift',122:'grain1.shift',123:'grain0.spread',124:'grain1.spread',
        125:'wavetable0.sharpness',126:'wavetable1.sharpness',127:'effects.filterBankMix',
    }
    for lfo, first in [(1,49),(2,55)]:
        for depth in range(5):
            soft_targets[first+depth]=f'tiModulation.lfo{lfo}Depth{depth}'
    lines.append('inline constexpr std::array<int,128> kTISoftSoundTargets{'+
                 ','.join(str(byid[soft_targets[code]]) if code in soft_targets else '-1'
                          for code in range(128))+'};')
    lines.append(f'constexpr int kTISoftClassicFMModeIndex={byid["tiModulation.classicFmSource"]};')
    overview=['gain','browser.current','ui.presets.open','oscillatorMix','oscillator12Level','oscillator3Level',
              'subLevel','subWaveform','noiseLevel','ringModLevel','unison','cutoffHz','resonanceQ',
              'cutoff2Hz','resonance2Q','filterCutoffLink','filter1.graph.offset']
    overview += [f'{prefix}.{stage}' for prefix in ('amplitude','filterEnvelope')
                 for stage in ('attack','decay','sustain','release')]
    overview += [identity for osc in range(3) for identity in (f'source{osc}.algorithm',f'wavetable{osc}.id')]
    lines.append(f'inline constexpr std::array<int,{len(overview)}> kMainOverviewParameters{{'+
                 ','.join(str(byid[key]) for key in overview)+'};')
    for key,identity in [('ExpandedFX','effects.expanded'),('DelayMode','effects.delayMode'),
                         ('DelaySync','effects.delaySync'),('ReverbMode','effects.reverbMode'),
                         ('MainFilter2QLink','ui.filter2.cutoffOrOffset')]:
        lines.append(f'inline constexpr int kTI{key}Index={byid[identity]};')
    for selector in ('chorusType','delayMode','delayType','reverbType','filterBankType','distortionType'):
        label=selector[0].upper()+selector[1:]
        choices=mpc_effects.CHOICES[selector]
        if selector!='delayMode':
            lines.append(f'inline constexpr int kTISoft{label}Index={byid["effects."+selector]};')
        lines.append(f'inline constexpr std::array<const char*,{len(choices)}> kTISoft{label}Names{{'+
                     ','.join(json.dumps(name) for name in choices)+'};')
    lines.append('inline constexpr std::array<int,5> kTISoftFilterBankFrequencyTargets{-1,'+
                 ','.join(str(byid[f'effects.{key}'])
                          for key in ('filterBankFrequencyHz','frequencyShiftHz','vowelMorph','combNote'))+'};')
    lines.append('inline constexpr std::array<std::array<int,4>,2> kTISoftPulseWidthTargets{{')
    for osc in range(2):
        classic=byid[f'source{osc}.classic.width']
        hypersaw=byid[f'hyper{osc}.spread']
        pwm=byid[f'wavePWM{osc}.width']
        lines.append(f'    {{{{{classic},{hypersaw},-1,{pwm}}}}},')
    lines.append('}};')
    lines.append(f'inline constexpr int kTISoftChorusBalanceIndex={byid["effects.chorusBalance"]};')
    lines.append('constexpr int kUINavigationOpenIndex='+str(byid['ui.nav.open'])+';')
    lines.append('constexpr int kUIBrowserOpenIndex='+str(byid['ui.presets.open'])+';')
    knob_routes=list(mpc_source_grid.knob_routes())
    lines.append('struct SharedKnobMode { int target,caption; };')
    lines.append('struct SharedKnobBinding { int knob,caption,readout,selector,shape,wave,pulseCaption; std::array<SharedKnobMode,8> modes; };')
    lines.append(f'inline constexpr std::array<SharedKnobBinding,{len(knob_routes)}> kSharedKnobs{{{{')
    for identity,selector,region,targets in knob_routes:
        caption=byid[identity+'.caption'];choices=parameters[caption]['choices']
        modes=[f'{{{byid[t[0]]},{choices.index(t[1],1)}}}' if t else '{-1,0}' for t in targets]
        modes+=['{-1,0}']*(8-len(modes))
        wave=byid[region.replace('pulseRegion','waveOrWidth')] if region else -1
        # Watch the live Shape value so an edit cannot use an old Wave Width
        # label in the interval before the audio block updates pulseRegion.
        shape=byid[region.replace('pulseRegion','shape')] if region else -1
        pulse=choices.index('PULSE WIDTH',1) if region else 0
        lines.append(f'    {{{byid[identity]},{caption},{byid[identity+".readout"]},{byid[selector]},{shape},{wave},{pulse},{{{{'+','.join(modes)+'}}},')
    lines.append('}};')
    choice_opens=[byid.get('ui.choice.'+p['id']+'.open',-1) for p in parameters]
    lines.append('inline constexpr std::array<int,kParamCount> kChoiceOpenForParameter{'+','.join(map(str,choice_opens))+'};')
    choice_panels=[]
    choice_controls=[-1]*len(parameters)
    modulation_groups=[]
    for index,parameter in enumerate(parameters):
        prefix='ui.choice.'+parameter['id']
        if prefix+'.cursor' not in byid:continue
        options=parameter.get('menuChoices',parameter.get('choices',['Off','On'] if parameter['kind']=='bool' else []))
        binding=[index,*[byid[prefix+'.'+suffix] for suffix in ('open','page','cursor','confirm')],len(options),parameter.get('menuValueCount',len(options))]
        for control in binding[1:5]:choice_controls[control]=len(choice_panels)
        choice_panels.append('{'+','.join(map(str,binding))+'}')
        group=matrix_choice_group(parameter['id'])
        ti_route=re.fullmatch(r'ui\.tiMatrix\.\d+\.(source|dest[0-2])',parameter['id'])
        modulation_groups.append((3 if ti_route[1]=='source' else 4) if ti_route else
                                 MATRIX_CHOICE_GROUPS.index(group) if group else -1)
    lines.append(f'constexpr int kChoicePanelPageSize={PAGE_SIZE};')
    for field in ('open','cursor','confirm','command','page','title','count'):
        lines.append(f'constexpr int kSharedChoice{field.title()}={byid["ui.choice.shared."+field]};')
    lines.append(f'constexpr int kMatrixNativeView={byid["ui.matrix.native"]};')
    lines.append('inline constexpr std::array<int,16> kMatrixQLinks{'+
                 ','.join(str(byid[f'ui.matrix.qlink{link}']) for link in range(16))+'};')
    lines.append('inline constexpr std::array<std::array<int,16>,2> kMatrixQLinkTargets{{')
    for native in (False,True):
        keys=[]
        for slot in reversed(range(4)):
            if native:
                keys.extend([f'matrix{slot}.source',*(f'matrix{slot}.target{leg}.amount' for leg in range(3))])
            else:
                keys.extend([f'ui.tiMatrix.{slot}.source',*(f'ui.tiMatrix.{slot}.amount{leg}' for leg in range(3))])
        lines.append('    {{'+','.join(str(byid[key]) for key in keys)+'}},')
    lines.append('}};')

    lines.append('inline constexpr std::array<int,kChoicePanelPageSize> kSharedChoiceRows{'+
                 ','.join(str(byid[f'ui.choice.shared.row{row}']) for row in range(PAGE_SIZE))+'};')
    lines.append('struct ChoicePanelBinding { int target,open,page,cursor,confirm,count,valueCount; };')
    lines.append(f'inline constexpr std::array<ChoicePanelBinding,{len(choice_panels)}> kChoicePanelBindings{{{{'+','.join(choice_panels)+'}};')
    lines.append('inline constexpr std::array<int,kParamCount> kChoicePanelForControl{'+','.join(map(str,choice_controls))+'};')
    lines.append('struct ChoiceControls { int cursor,page; };')
    shared_keys=('ui.modulation.source','ui.modulation.destination','ui.modulation.matrixDestination',
                 'ui.tiMatrix.shared.source','ui.tiMatrix.shared.destination')
    shared=','.join('{'+','.join(str(byid[f'{key}.{part}']) for part in ('cursor','page'))+'}' for key in shared_keys)
    lines.append('inline constexpr std::array<ChoiceControls,5> kMatrixChoiceControls{{'+shared+'}};')
    lines.append('constexpr int kTIFirstMatrixChoiceGroup=3;')
    lines.append(f'constexpr int kTIMatrixOptionPick={byid["ui.tiMatrix.shared.pick"]};')
    lines.append('inline constexpr std::array<int,kChoicePanelPageSize> kTIMatrixOptionRows{'+
                 ','.join(str(byid[f'ui.tiMatrix.shared.row{row}']) for row in range(PAGE_SIZE))+'};')
    lines.append('inline constexpr std::array<int,kChoicePanelBindings.size()> kMatrixChoiceGroup{'+','.join(map(str,modulation_groups))+'};')
    matrix=[i for i,p in enumerate(parameters) if p['id'].startswith('matrix')]
    lines.append(f'inline constexpr std::array<int,{len(matrix)}> kModulationMatrixParameters{{{{'+','.join(map(str,matrix))+'}};')
    lines.append('struct TIMatrixControl { int input, available, label; };')
    lines.append('struct TIMatrixSlotControls { TIMatrixControl source; std::array<TIMatrixControl,3> destinations; std::array<int,3> amounts; };')
    lines.append('inline constexpr std::array<TIMatrixSlotControls,6> kTIMatrixSlots{{')
    for slot in range(6):
        prefix=f'ui.tiMatrix.{slot}.'
        controls={field:'{'+','.join(str(byid[prefix+field+suffix]) for suffix in ('','.available','.label'))+'}'
                  for field in ('source',*(f'dest{leg}' for leg in range(3)))}
        destinations=','.join(controls[f'dest{leg}'] for leg in range(3))
        amounts=','.join(str(byid[prefix+f'amount{leg}']) for leg in range(3))
        lines.append('    {'+controls['source']+',{{'+destinations+'}},{{'+amounts+'}}},')
    lines.append('}};')
    lines.append(f'constexpr int kTISoftTransposeIndex={byid["ti2TransposeRaw"]};')
    lines.append('inline constexpr std::array<int,3> kTISoftTransposeParameters{'+
                 ','.join(str(byid[f'oscillator{osc}Semitones']) for osc in range(1,4))+'};')
    for name in ('Name','Destination'):
        indices=','.join(str(byid[f'tiModulation.soft{name}{slot}']) for slot in range(3))
        lines.append(f'inline constexpr std::array<int,3> kTISoft{name}Parameters{{'+indices+'};')
    lines.append(f'constexpr int kTIRawMatrixEnabledIndex={byid["tiModulation.enabled"]};')
    lines.append('struct TIRawMatrixSlot { int source; std::array<int,3> destinations,amounts; };')
    lines.append('inline constexpr std::array<TIRawMatrixSlot,6> kTIRawMatrixSlots{{')
    for slot in range(6):
        prefix=f'tiModulation.slot{slot}.'
        destinations=','.join(str(byid[prefix+f'destination{leg}']) for leg in range(3))
        amounts=','.join(str(byid[prefix+f'amount{leg}']) for leg in range(3))
        lines.append(f'    {{{byid[prefix+"source"]},{{{{{destinations}}}}},{{{{{amounts}}}}}}},')
    lines.append('}};')
    for name, options in TI_MATRIX_CHOICES.items():
        lines.append(f'inline constexpr std::array<unsigned,{len(options)}> kTIMatrix{name.title()}Codes{{'+
                     ','.join(str(code) for code,_ in options)+'};')
    lines.append('struct TIMatrixNativeRoute { int source, destination, amount; };')
    lines.append('inline constexpr std::array<TIMatrixNativeRoute,32> kTIMatrixNativeRoutes{{'+
                 ','.join('{'+','.join(str(byid[f'mod{route}.{field}']) for field in ('source','destination','amount'))+'}'
                          for route in range(32))+'}};')
    if 'browser.category' in byid:
        for key,cpp in [('category','Category'),('page','Page'),('previous','Previous'),('next','Next'),('current','Current'),('count','Count'),('status','Status')]:
            lines.append(f'constexpr int kBrowser{cpp}Index={byid["browser."+key]};')
        lines.append('inline constexpr std::array<int,21> kBrowserRows{'+','.join(str(byid[f'browser.row.{i}']) for i in range(21))+'};')
        lines.append('inline constexpr std::array<int,21> kBrowserLoads{'+','.join(str(byid[f'browser.load.{i}']) for i in range(21))+'};')
        lines.append(f'constexpr int kBrowserCommandIndex={byid["browser.command"]};')
    lines+=['constexpr int kArpPatternIndex='+str(byid['arpeggiator.pattern'])+';',
            'inline constexpr std::array<int,96> kArpStepParameters{'+','.join(str(byid[f'arpStep{i}.{field}']) for i in range(32) for field in ['length','velocity','enabled'])+'};',
            'inline constexpr std::array<int,32> kArpVelocityKnobParameters{'+','.join(str(byid[f'ui.arp.velocity.{i}']) for i in range(32))+'};']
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
    preset_source=ROOT/'build/mpc-presets.json'
    if preset_source.exists():
        presets=json.loads(preset_source.read_text())
        names=['Uncategorized','Lead','Bass','Pad','Decay','Pluck','Acid','Classic','Arpeggiator','Effects','Drums','Percussion','Input','Vocoder','Favourite 1','Favourite 2','Favourite 3','Organ','Piano','String','FM','Digital','Atomizer']
        categories=[dict(name='All',programs=list(range(len(presets)))),dict(name='User Files',programs=[])]
        for tag,name in enumerate(names):
            matches=[i for i,preset in enumerate(presets) if tag in ([c for c in preset['categories'] if 0<c<len(names)] or [0])]
            categories.append(dict(name=name,programs=matches))
        catalog=dict(presets=presets,categories=categories);(PROJECT/'preset-catalog.json').write_text(json.dumps(catalog,indent=2)+'\n')
        existing={p['id'] for p in parameters}
        specs=[dict(id='browser.category',name='Preset Category',kind='choice',choices=[c['name'] for c in categories],min=0,max=len(categories)-1),
               dict(id='browser.page',name='Preset Page',kind='int',min=0,max=1170,readonly=True),
               dict(id='browser.previous',name='Previous Presets',kind='bool',min=0,max=1),
               dict(id='browser.next',name='Next Presets',kind='bool',min=0,max=1)]
        specs += [dict(id=f'browser.load.{i}',name=f'Load Preset Row {i+1}',kind='bool',min=0,max=1) for i in range(21)]
        specs += [dict(id='browser.'+key,name=key.title(),kind='float',min=0,max=8192,readonly=True) for key in ['current','count','status']+[f'row.{i}' for i in range(21)]]
        for spec in specs:
            if spec['id'] not in existing:parameters.append(dict(**spec,default=0,scale=1,unit=''))
    if {p.get('field') for p in parameters if 'field' in p}!={f['field'] for f in fields}:
        raise ValueError('Native fields were removed: preserve the ABI and migrate explicitly')
    for parameter in parameters:
        if parameter.get('field','').startswith('effects.'):
            extended=extended_effect_descriptor(next(f for f in fields if f['field']==parameter['field']))
            if extended:parameter.update(extended)
        key=parameter['id']
        if key=='keyMode':parameter.update(name='Key Mode / Legato')
        if key=='tiModulation.portamento':parameter.update(name='Portamento / Glide',readonly=False,menuChoices=['Off']+[str(n) for n in range(1,128)])
        if key=='gain':parameter['name']='Patch'
        if key in ('pulseWidth','pulseWidth2'):parameter.update(min=0,max=100)
        if key in ('classic0.keyFollow','classic1.keyFollow'):parameter.update(min=-64,max=64,default=32,scale=1/32,unit='',skew=2.409420839653209)
        if key=='filter1Mode':parameter.update(choices=['LP12','LP24','HP12','HP24','Bandpass','Notch','Bypass','Analog 1 Pole','Analog 2 Pole','Analog 3 Pole','Analog 4 Pole'],max=10)
        if key=='filterRouting':parameter.update(choices=['Serial 4','Parallel 4','Serial 6','Split (approx)'],max=3)
        if key in ('filter1EnvelopePositive','filter2EnvelopePositive'):parameter['menuChoices']=['Negative','Positive']
        if key=='filterSaturation':parameter.update(name='Saturation (stored)',menuChoices=['Off','Light','Soft','Middle','Hard','Digital','Wave Shaper','Rectifier','Bit Reducer','Rate Reducer','Rate+Follow','Low Pass','Low+Follow','High Pass','High+Follow'])
        if key=='filterEnvelopeSlope':parameter.update(name='Sustain Slope (TI2 Env)',menuChoices=['Fall '+str(64-n) for n in range(64)]+['Hold']+['Rise '+str(n-64) for n in range(65,128)])
        if key=='unison':parameter['menuChoices']=[str(n) for n in range(1,9)]
        elif key=='oscillatorMix':parameter['menuChoices']=[str(n-64) for n in range(128)]
        elif key in ('oscillatorSectionGain','oscillator3Level','subLevel','noiseLevel','ringModLevel'):parameter['menuChoices']=[str(n) for n in range(128)]
        elif key=='arpeggiator.octaves':parameter['menuChoices']=[str(n) for n in range(1,5)]
        elif key=='arpeggiator.pattern':parameter['menuChoices']=['User']+[f'Factory {n:02d}' for n in range(1,64)]
        elif key=='arpeggiator.clock':parameter['menuChoices']=['Default','1/128','1/64','1/32','1/16','1/8','1/4','3/128','3/64','3/32','3/16','1/48','1/24','1/12','1/6','1/3','3/8','1/2']
        elif key.startswith('wavetable') and key.endswith('.id'):parameter['menuChoices']=[f'WT {n:02d}' for n in range(100)]
        elif key.startswith('classic') and key.endswith('.id'):parameter['menuChoices']=['1 Sine','2 Triangle']+[f'{n} Spectral' for n in range(3,65)]
    existing={p['id'] for p in parameters}
    for spec in [dict(id='ui.voice.mono',name='Mono',kind='bool',min=0,max=1,default=0,ui_control=True),
                 dict(id='ui.voice.lastMonoMode',name='Last Mono Mode',kind='int',min=1,max=4,default=1)]:
        if spec['id'] not in existing:parameters.append(dict(**spec,readonly=True,scale=1,unit=''))
    existing={p['id'] for p in parameters}
    for osc in range(3):
        for spec in [dict(id=f'source{osc}.level',name=f'Retired Osc {osc+1} Trim',kind='float',min=0,max=100,default=100,unit='%',readonly=True),
                     dict(id=f'visual.scope.{osc}.window',name=f'Osc {osc+1} Scope Window',kind='float',min=.01,max=20,default=20,unit='ms',readonly=True)]:
            if spec['id'] not in existing:parameters.append(dict(**spec,scale=1))
    if 'ui.osc.details' not in existing:parameters.append(dict(id='ui.osc.details',name='Oscillator Details',kind='bool',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    # Explicit plugin handles work across nested native components; local handles
    # are not used to share popup state between a trigger and its sibling panel.
    existing={p['id'] for p in parameters}
    for osc in range(3):
        specs=[dict(id=f'source{osc}.type',name=f'Osc {osc+1} Type',kind='choice',min=0,max=3,default=0,choices=['Classic Oscillator','Wavetable','Grain Simple','Grain Complex']),
               dict(id=f'source{osc}.waveform',name=f'Osc {osc+1} Waveform',kind='choice',min=0,max=4,default=1,choices=['Sine','Saw','Pulse','Triangle','Classic']),
               dict(id=f'source{osc}.grain.index',name=f'Osc {osc+1} Grain Index',kind='float',min=0,max=127,default=0),
               dict(id=f'source{osc}.grain.shift',name=f'Osc {osc+1} Formant Shift',kind='float',min=-64,max=63,default=0),
               dict(id=f'source{osc}.grain.spread',name=f'Osc {osc+1} Formant Spread',kind='float',min=0,max=127,default=0)]
        for spec in specs:
            if spec['id'] not in existing:parameters.append(dict(**spec,scale=1,unit='',readonly=True,ui_control=True))
    lfo_shapes=['Sine','Triangle','Saw','Square','Sample Hold','Sample & Glide']+[f'Spectral {n}' for n in range(3,65)]
    for lfo in range(2):
        identity=f'ui.lfo{lfo}.waveform'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'LFO {lfo+1} Waveform',kind='choice',min=0,max=len(lfo_shapes)-1,
                                   default=0,choices=lfo_shapes.copy(),scale=1,unit='',readonly=True,ui_control=True))
    ui_specs=[]
    for parameter in parameters:
        if parameter['id']=='ui.voice.mono':continue  # Direct toggle; Key Mode owns the picker.
        if (parameter.get('readonly') and not parameter.get('ui_control')) or (parameter['id'].startswith('browser.') and parameter['id']!='browser.category'):continue
        options=parameter.get('menuChoices',parameter.get('choices',['Off','On'] if parameter['kind']=='bool' else []))
        if not options:continue
        prefix='ui.choice.'+parameter['id']
        ui_specs.extend([(prefix+'.open','bool',1),(prefix+'.page','int',max(1,(len(options)+9)//10-1))])
    ui_specs.append(('ui.filter.settings','int',2))
    ui_specs.extend((key,'bool',1) for key in ['ui.presets.open','ui.filter.details','ui.envelope.details','ui.fx.details'])
    for key,kind,maximum in ui_specs:
        if key not in existing:parameters.append(dict(id=key,name='UI '+key[3:],kind=kind,min=0,max=maximum,default=0,scale=1,unit='',readonly=True))
    for parameter in parameters:
        if parameter['id']=='browser.count':parameter['max']=32767
    existing={p['id'] for p in parameters}
    for key in graphics.bank_keys(0)+graphics.bank_keys(1)+['visual.frame']:
        if key not in existing:
            parameters.append(dict(id=key,name=key,kind='bool' if key=='visual.frame' else 'float',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    for parameter in parameters:
        if parameter['id'].startswith('ui.choice.') and parameter['id'].endswith('.page'):
            parameter['menuChoices']=[str(n+1) for n in range(int(parameter['max'])+1)]
        if parameter['id'].startswith('source') and parameter['id'].endswith('.level'):
            parameter['name']='Retired Osc '+str(int(parameter['id'][6])+1)+' Trim';parameter['readonly']=True
    for parameter in parameters:
        if parameter['id']=='ui.filter.settings':parameter['menuChoices']=['Per-filter','Routing / Voice','Envelope / Legacy']
        if parameter['id']=='oscillator12Level':parameter['name']='Osc 1+2 Volume'
        if parameter['id']=='oscillatorMix':parameter['name']='Osc 1/2 Balance'
        if parameter['id']=='oscillatorSectionGain':parameter['name']='Osc Section Volume'
        if parameter['id']=='detuneCents':parameter['name']='Osc 2 Detune'
        if parameter['id']=='oscillator3DetuneCents':parameter['name']='Osc 3 Detune'
    existing={p['id'] for p in parameters}
    for f in range(2):
        for key,kind,lo,hi,default,unit in [('available','bool',0,1,1,''),('cutoff','log',20,86400,1000,'Hz'),('q','float',.5,10,.707,'Q')]:
            identity=f'visual.filter{f}.{key}'
            if identity not in existing:parameters.append(dict(id=identity,name=f'Filter {f+1} '+key,kind=kind,min=lo,max=hi,default=default,scale=1,unit=unit,readonly=True))
    # Append aliases after existing parameters: stored native IDs and units stay stable.
    for osc in range(3):
        for suffix,kind,lo,hi,default,unit in [('shape','float',0,100,0,'%'),('width','float',50,100,50,'%'),('pulseRegion','bool',0,1,0,''),('waveOrWidth','float',0,1,0,'')]:
            identity=f'source{osc}.classic.{suffix}'
            if identity not in {p['id'] for p in parameters}:
                parameters.append(dict(id=identity,name=f'Osc {osc+1} Classic {suffix}',kind=kind,min=lo,max=hi,default=default,scale=1,unit=unit,readonly=True,ui_control=suffix!='pulseRegion',decimals=1 if suffix=='width' else 0))
    for parameter in parameters:
        if re.fullmatch(r'source\d+\.waveform',parameter['id']):parameter['choices']=['Sine','Saw','Pulse','Triangle','Classic']
        if re.fullmatch(r'source\d+\.type',parameter['id']):parameter['choices']=['Classic Oscillator','Wavetable','Grain Simple','Grain Complex']
        if re.fullmatch(r'(?:hyper\d+\.(?:density|spread|sync)|wavePWM\d+\.(?:width|detune)|grain\d+\.(?:shift|spread|detune))',parameter['id']):
            parameter.update(readonly=True,ui_control=True)
        if re.fullmatch(r'wavetable\d+\.sharpness|ti2WaveFmAmount',parameter['id']):
            parameter.update(readonly=True,ui_control=True)
    # The original four-choice source.type range is part of saved host state.
    # Append the complete visible selector and its provenance after every old
    # ID; neither native Patch fields nor existing normalized ranges change.
    existing={p['id'] for p in parameters}
    for osc in range(3):
        identity=f'source{osc}.algorithm'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Osc {osc+1} Type',kind='choice',min=0,max=7,default=0,choices=OSCILLATOR_TYPES.copy(),scale=1,unit='',readonly=True,ui_control=True))
    for osc in range(3):
        identity=f'source{osc}.algorithm.nativeRequired'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Osc {osc+1} Native Type Selected',kind='bool',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    for osc in range(3):
        for suffix,kind,maximum in [('open','bool',1),('page','int',1)]:
            identity=f'ui.choice.source{osc}.algorithm.{suffix}'
            if identity not in existing:
                parameters.append(dict(id=identity,name='UI '+identity[3:],kind=kind,min=0,max=maximum,default=0,scale=1,unit='',readonly=True))
    if 'source1.wavetable.fmMode' not in existing:
        parameters.append(dict(id='source1.wavetable.fmMode',name='Osc 2 Wavetable FM Mode',kind='choice',min=0,max=1,default=0,choices=['Frequency','Phase'],scale=1,unit='',readonly=True,ui_control=True))
    for suffix,kind in [('open','bool'),('page','int')]:
        identity='ui.choice.source1.wavetable.fmMode.'+suffix
        if identity not in existing:
            parameters.append(dict(id=identity,name='UI '+identity[3:],kind=kind,min=0,max=1,default=0,scale=1,unit='',readonly=True))
    for osc in range(3):
        identity=f'source{osc}.wavetable.nativeOptIn'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Osc {osc+1} Wavetable Native Controls Edited',kind='bool',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    # Preserve the older offset carrier's saved host range while exposing only
    # the range actually consumed by the DSP in the filter's Offset knob.
    if 'filter1.graph.offset' not in {p['id'] for p in parameters}:
        parameters.append(dict(id='filter1.graph.offset',name='Filter 2 Linked Offset',kind='float',min=-64,max=63,default=0,scale=1,unit='st',readonly=True,ui_control=True,decimals=1))
    for osc in range(3):
        identity=f'source{osc}.ui.layout'
        if identity not in {p['id'] for p in parameters}:
            parameters.append(dict(id=identity,name=f'Osc {osc+1} Display Layout',kind='choice',min=0,max=2,default=0,
                                   choices=['One column','Two columns','Three columns'],scale=1,unit='',readonly=True))
    # Stage wheel browsing separately from the actual sound parameter. Append
    # metadata only; never move an older target, popup flag or display ID.
    existing={p['id'] for p in parameters}
    wheel_specs=[]
    for parameter in parameters:
        prefix='ui.choice.'+parameter['id']
        if prefix+'.open' not in existing:continue
        options=parameter.get('menuChoices',parameter.get('choices',['Off','On'] if parameter['kind']=='bool' else []))
        if len(options)<2:raise ValueError('A choice panel needs at least two options: '+parameter['id'])
        for suffix,kind,maximum in [('cursor','choice',len(options)-1),('confirm','bool',1)]:
            identity=prefix+'.'+suffix
            if identity in existing:continue
            spec=dict(id=identity,name='UI '+identity[3:],kind=kind,min=0,max=maximum,default=0,
                      scale=1,unit='',readonly=True)
            if suffix=='cursor':spec['choices']=options.copy()
            wheel_specs.append(spec)
    parameters.extend(wheel_specs)
    existing={p['id'] for p in parameters}
    for kind,count in [('wave',3),('filter',2),('lfo',2)]:
        for channel in range(count):
            identity=f'visual.curve.{kind}.{channel}.end'
            if identity not in existing:
                parameters.append(dict(id=identity,name=f'UI {kind} {channel+1} final point',kind='float',min=0,max=1,
                                       default=.5,scale=1,unit='',readonly=True))
    if 'visual.curve.time' not in existing:
        parameters.append(dict(id='visual.curve.time',name='UI native curve stage time',kind='float',min=0,max=1,
                               default=1,scale=1,unit='',readonly=True))
    if 'ui.page' not in existing:
        parameters.append(dict(id='ui.page',name='Virion Page',kind='choice',min=0,max=22,default=0,
                               choices=[title for title,_ in UI_PAGES],scale=1,unit='',readonly=True))
    else:
        next(p for p in parameters if p['id']=='ui.page')['choices']=[title for title,_ in UI_PAGES]
    for link in range(16):
        identity=f'ui.qlink.{link}'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Page Q-Link {link+1}',kind='float',min=0,max=1,default=0,
                                   scale=1,unit='',readonly=True))
    if 'ui.nav.open' not in existing:
        parameters.append(dict(id='ui.nav.open',name='Page Picker',kind='bool',min=0,max=1,default=0,
                               scale=1,unit='',readonly=True))
    for identity,selector,region,targets in mpc_source_grid.knob_routes():
        # Zero hides an unused slot. A blank but active caption is used for
        # Classic Shape, which keeps its waveform icons around the knob.
        choices=['']+list(dict.fromkeys(t[1] for t in targets if t))
        if region and 'PULSE WIDTH' not in choices:choices.append('PULSE WIDTH')
        label_id=identity+'.caption'
        if identity not in existing:
            parameters.append(dict(id=identity,name='Editor '+identity[3:],kind='float',min=0,max=1,default=0,
                                   scale=1,unit='',readonly=True))
        caption=dict(id=label_id,name='Caption '+identity[3:],kind='choice',min=0,max=len(choices)-1,default=0,
                     choices=choices,scale=1,unit='',readonly=True)
        if label_id in existing:
            next(p for p in parameters if p['id']==label_id).update(caption)
        else:parameters.append(caption)
        if identity+'.readout' not in existing:
            parameters.append(dict(id=identity+'.readout',name='Value '+identity[3:],kind='float',min=0,max=1,default=0,
                                   scale=1,unit='',readonly=True))
    for name,page in UI_GRAPH_REQUEST_PAGES.items():
        identity=f'ui.graphRequest.{name}'
        if identity not in existing:
            parameters.append(dict(id=identity,name=UI_PAGES[page][0]+' Plot',kind='bool',min=0,max=1,
                                   default=0,scale=1,unit='',readonly=True))
    if 'visual.filter.preview' not in existing:
        parameters.append(dict(id='visual.filter.preview',name='Filter Plot Preview',kind='bool',
                               min=0,max=1,default=0,scale=1,unit='',readonly=True))
    if 'visual.filter.frame' not in existing:
        parameters.append(dict(id='visual.filter.frame',name='Filter Plot Frame',kind='choice',
                               choices=['Detail','Preview A','Preview B'],min=0,max=2,default=0,
                               scale=1,unit='',readonly=True))
    for bank in range(2):
        for point in graphics.NATIVE_FILTER_PREVIEW_PARAMETER_POINTS:
            for channel in range(2):
                identity=graphics.native_filter_preview_key(bank,channel,point)
                if identity not in existing:
                    parameters.append(dict(id=identity,name=f'Filter {channel+1} Preview {chr(65+bank)} point {point}',
                                           kind='float',min=0,max=1,default=.5,scale=1,unit='',readonly=True))
    for osc in range(3):
        for layer in range(graphics.NATIVE_TABLE_LAYERS+1):
            for point in range(graphics.NATIVE_TABLE_POINTS):
                identity=graphics.native_table_key(osc,layer,point)
                if identity not in existing:
                    parameters.append(dict(id=identity,name=identity,kind='float',min=0,max=1,
                                           default=.5,scale=1,unit='',readonly=True))
        for identity in (graphics.native_table_available_key(osc),graphics.native_table_single_key(osc)):
            if identity not in existing:
                parameters.append(dict(id=identity,name=identity,kind='bool',min=0,max=1,
                                       default=0,scale=1,unit='',readonly=True))
    for osc in range(3):
        identity=f'ui.osc{osc+1}.tableChosen'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Osc {osc+1} Wavetable Chosen',kind='bool',
                                   min=0,max=1,default=0,scale=1,unit='',readonly=True))
    for osc in range(3):
        for overview in (False,True):
            identity=graphics.native_table_path_key(osc,overview)
            if identity not in existing:
                parameters.append(dict(id=identity,name=identity,kind='int',min=0,max=99,
                                       default=0,scale=1,unit='',readonly=True))
    if 'browser.command' not in {p['id'] for p in parameters}:
        parameters.append(dict(id='browser.command',name='Preset Browser Command',kind='int',
                               min=0,max=23,default=0,scale=1,unit='',readonly=True))
    byid={p['id']:p for p in parameters}
    matrix_choices={group:[] for group in MATRIX_CHOICE_GROUPS}
    for identity in byid:
        group=matrix_choice_group(identity)
        if group:matrix_choices[group].append('ui.choice.'+identity)
    for field,choices in matrix_choices.items():
        for part in ('cursor','page'):
            original=byid[f'{choices[0]}.{part}']
            if any(byid[f'{prefix}.{part}'].get('choices')!=original.get('choices') or
                   byid[f'{prefix}.{part}']['max']!=original['max'] for prefix in choices[1:]):
                raise ValueError(f'Modulation {field} menus must use the same {part} range and labels')
            identity=f'ui.modulation.{field}.{part}'
            spec=dict(original,id=identity,name=f'Modulation {field.title()} {part.title()}')
            if identity in byid:byid[identity].update(spec)
            else:parameters.append(spec)
    for step in range(32):
        identity=f'ui.arp.velocity.{step}'
        if identity not in byid:
            parameters.append(dict(id=identity,name=f'Step {step+1:02d} Velocity',kind='int',
                                   min=-1,max=127,default=0,scale=1,unit='',readonly=True))
    add_ti_matrix_parameters(parameters)
    existing={p['id'] for p in parameters}
    picker=[('open','bool',1),('cursor','int',127),('confirm','bool',1),
            ('command','int',13),('page','int',13),('title','int',255),('count','int',PAGE_SIZE)]
    picker.extend((f'row{row}','int',65535) for row in range(PAGE_SIZE))
    for suffix,kind,maximum in picker:
        identity=f'ui.choice.shared.{suffix}'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Choice Picker {suffix}',kind=kind,
                                   min=0,max=maximum,default=0,scale=1,unit='',readonly=True))
    for link in range(16):
        identity=f'ui.matrix.qlink{link}'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Matrix Q-Link {link+1}',kind='float',
                                   min=0,max=1,default=0,scale=1,unit='',readonly=True))
    if 'ui.matrix.native' not in existing:
        parameters.append(dict(id='ui.matrix.native',name='Native Matrix View',kind='bool',
                               min=0,max=1,default=0,scale=1,unit='',readonly=True))
    add_soft_knob_label_parameters(parameters)
    if not any(p['id']=='project.masterVolume' for p in parameters):
        unity=92
        parameters.append(dict(id='project.masterVolume',name='Master',kind='int',min=0,max=127,
                               default=unity,unity=unity,scale=1,unit='dB',minimumDb=-60,maximumDb=12,readonly=True))
    for identity,name in [('project.engineThread','Engine Thread'),
                          ('project.neonVoiceBatching','NEON Voice Batching'),
                          ('project.sharedUnisonFilter','Shared Unison Filter'),
                          ('project.adaptivePolyphony','Adaptive Polyphony')]:
        parameter = next((p for p in parameters if p['id']==identity), None)
        if parameter is None:
            parameters.append(dict(id=identity,name=name,kind='bool',min=0,max=1,
                                   default=1,scale=1,unit='',readonly=True))
        else:
            parameter['default']=1
    if not any(p['id']=='project.engineWorkerCount' for p in parameters):
        parameters.append(dict(id='project.engineWorkerCount',name='Engine Workers',kind='choice',
                               min=0,max=2,default=0,choices=['1','2','4'],scale=1,unit='',readonly=True))
    for identity,name,kind,minimum,maximum,default,unit in [
            ('visual.patchComplexity','Estimated Relative Complexity','float',1,128,1,'x'),
            ('visual.patchCapacity','Estimated Reference Note Capacity','float',0,100,100,'%'),
            ('visual.patchFx','Active Global Effects','int',0,16,0,'FX'),
            ('visual.patchNoteLimit','Polyphonic Note Limit','int',1,64,16,'notes'),
            ('visual.settings.health','Engine Health','int',0,3,0,'')]:
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=name,kind=kind,min=minimum,max=maximum,
                                   default=default,scale=1,unit=unit,readonly=True))
    next(p for p in parameters if p['id']=='visual.patchNoteLimit')['max']=64
    graph_keys=set(graphics.bank_keys(0)+graphics.bank_keys(1))
    for parameter in parameters:
        if parameter['id'] in graph_keys:parameter['default']=(32*64+32)/4095
    schema.write_text(json.dumps(parameters,indent=2)+'\n');generate_header(parameters)
    print(f'{len(fields)} native fields, {len(parameters)} total parameters; every native field bound.')


if __name__=='__main__':main()
