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
import mpc_filter_panels
import mpc_source_grid
import mpc_source_panels
import mpc_settings_view
from mpc_choice_panels import PAGE_SIZE
from mpc_parameter_catalog import (BROWSER_CATEGORY_PICKER, BROWSER_CURRENT_CATEGORIES,
    ENVELOPE_ATTACK_PATHS, ENVELOPE_PLOT_PATHS, ENVELOPE_PLOT_VIEWS, ENVELOPE_SLOPES,
    FILTER_ENVELOPE_AMOUNT_CONTROLS, MOD_ENVELOPE_SLOPES, envelope_plot_key)
import argparse
import json
import math
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT/'mpc/Virion'
OSCILLATOR_TYPES=['Classic','Hypersaw','Wavetable','Wavetable PWM','Simple Grain Table','Complex Grain Table','Simple Formant Table','Complex Formant Table']
UI_PAGES=[('Main',0),('Osc Mix',7),('Osc 1',1),('Osc 2',2),('Osc 3',4),('Osc More',0),
          ('Filters',24),('Filter More',0),('Envelopes',0),('Envelope More',0),('LFOs',96),
          ('Matrix',0),*[('Reserved',0)]*7,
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
    return [label or None for label,_ in re.findall(r'"([^"]+)"|(nullptr)',codes)]


for role,table in [('source','matrixSources'),('destination','matrixDestinations')]:
    existing={code for code,_ in TI_MATRIX_CHOICES[role]}
    TI_MATRIX_CHOICES[role].extend((code,label) for code,label in enumerate(ti_matrix_labels(table))
                                   if label is not None and code not in existing)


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


def add_soft_knob_settings_parameters(parameters):
    """Append name storage/editor handles; retain imported TI destination IDs."""
    byid={p['id']:p for p in parameters}
    destinations=ti_matrix_labels('softKnobDestinations')
    def add(spec):
        identity=spec['id']
        if identity in byid:byid[identity].update(spec)
        else:parameters.append(spec);byid[identity]=spec
    for slot in range(3):
        identity=f'tiModulation.softDestination{slot}'
        byid[identity].update(name=f'Soft Knob {slot+1} Destination',menuChoices=destinations,
                              menuValueCount=128,ui_control=True)
        prefix='ui.choice.'+identity
        for suffix,kind,maximum,extra in [
                ('open','bool',1,{}),('page','int',12,{'menuChoices':[str(n+1) for n in range(13)]}),
                ('cursor','choice',127,{'choices':destinations}),('confirm','bool',1,{})]:
            add(dict(id=prefix+'.'+suffix,name=f'Soft Knob {slot+1} Destination {suffix}',
                     kind=kind,min=0,max=maximum,default=0,scale=1,unit='',readonly=True,**extra))
        add(dict(id=f'ui.softKnob.name{slot}',name=f'Soft Knob {slot+1} Name',kind='float',
                 min=0,max=1,default=0,scale=1,unit='',readonly=True))
        for word in range(11):
            add(dict(id=f'ui.softKnob.customName.{slot}.{word}',name=f'Soft Knob {slot+1} Name Word {word}',
                     kind='float',min=0,max=1,default=0,scale=1,unit='',readonly=True))


def expression(key):
    if key=='ti2OriginalPresent':return 'ti2OriginalParameters.present'
    patterns=[
        (r'ti2OriginalRaw(\d+)',r'ti2OriginalParameters.values[\1]'),
        (r'tiModulation.shapeVelocity([01])',r'tiModulation.shapeVelocity[\1]'),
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
        (r'modEnvelope([01])\.slope',r'modulationEnvelopeSlopes[\1]'),
        (r'modEnvelope(\d+)\.(\w+)',r'modulationEnvelopes[\1].\2'),
        (r'lfo(\d+)\.(\w+)',r'lfos[\1].\2'),
        (r'matrix(\d+)\.source',r'modulationMatrix[\1].source'),
        (r'matrix(\d+)\.target(\d+)\.(\w+)',r'modulationMatrix[\1].targets[\2].\3'),
    ]
    for pattern,replacement in patterns:
        if re.fullmatch(pattern,key):return re.sub(pattern,replacement,key)
    return key


def human(key):
    if key in ENVELOPE_CONTROL_NAMES:return ENVELOPE_CONTROL_NAMES[key]
    if key in SOURCE_FILTER_NAMES:return SOURCE_FILTER_NAMES[key]
    if key=='gain':return 'Patch'
    key=re.sub(r'arpStep(\d+)\.',lambda m:f'Step {int(m[1])+1:02d} ',key)
    key=re.sub(r'matrix(\d+)\.(?:target(\d+)\.)?',lambda m:f'Slot {int(m[1])+1} '+(f'Target {int(m[2])+1} ' if m[2] is not None else ''),key)
    key=re.sub(r'lfo(\d+)\.',lambda m:f'LFO {int(m[1])+1} ',key)
    key=key.replace('arpeggiator.','Arp ').replace('effects.','')
    key=re.sub(r'([a-z])([A-Z])',r'\1 \2',key)
    return key[:1].upper()+key[1:]


def internal_dsp_metadata(key):
    # Preserve source semantics through program/chunk roundtrips without adding
    # raw implementation flags to the touch UI or changing existing control IDs.
    return bool(re.fullmatch(
        r'ti2(?:PatchVolumeControls|PatchVolumeRaw|ControlSmoothMode|Filter1CarrierHz|ParallelMix|UnisonMix|PanRaw|UnisonSpreadRaw|ClassicCoupled|PitchControls|TransposeRaw|FineRaw|UnisonDetuneRaw|CoarseRaw[01]|KeyfollowRaw[01]|ClassicPulseWidth|WaveBootstrap|OutputHighpass|LevelCalibration|OscillatorMix|ClassicSourceGain|WavePhase|WaveFmAmount|WaveFmMode|OscInitPhase|AmplitudeVelocity|AmplitudeVelocityDepth)'
        r'|classic[01]\.keyFollowOverride|wavetable[0-2]\.sharpness|grain[0-2]\.(?:mode|spread|shift|detune)'
        r'|oscillator3Routing|wavePWM[0-2]\.(?:enabled|width|detune)|hyper[0-2]\.(?:enabled|density|spread|sync)', key))


def matrix_choice_group(identity):
    if re.fullmatch(r'matrix\d+\.source',identity):return 'source'
    if re.fullmatch(r'matrix\d+\.target\d+\.destination',identity):return 'matrixDestination'
    return None


MATRIX_CHOICE_GROUPS=('source','matrixDestination')
NATIVE_MATRIX_FIELD=re.compile(r'matrix[0-5]\.(?:source|target[0-2]\.(?:destination|amount))')
ENVELOPE_STAGES=('Attack','Decay','Sustain','Slope','Release')
ENVELOPE_PREFIXES={
    'amplitude':'Env Amp',
    'filterEnvelope':'Env Filter',
    'modEnvelope0':'Env Mod 1',
    'modEnvelope1':'Env Mode 2',
}
ENVELOPE_CONTROL_NAMES={
    f'{key}.{stage.lower()}':f'{name} {stage}'
    for key,name in ENVELOPE_PREFIXES.items()
    for stage in ('Attack','Decay','Sustain','Release')
}
ENVELOPE_CONTROL_NAMES.update({
    'ti2Amplitude3':f'{ENVELOPE_PREFIXES["amplitude"]} Slope',
    'amplitudeVelocityAmount':f'{ENVELOPE_PREFIXES["amplitude"]} Velocity Amount',
    'filterEnvelopeSlope':f'{ENVELOPE_PREFIXES["filterEnvelope"]} Slope',
    **{key:f'{ENVELOPE_PREFIXES[key.split(".")[0]]} Slope' for key in MOD_ENVELOPE_SLOPES},
})
ENVELOPE_STORED_PREFIXES={
    'ti2Amplitude':ENVELOPE_PREFIXES['amplitude'],
    'ti2FilterEnvelope':ENVELOPE_PREFIXES['filterEnvelope'],
}
ENVELOPE_STORED_FIELDS={
    **{key:f'{name} Stored Bytes' for key,name in ENVELOPE_STORED_PREFIXES.items()},
    **{f'{key}{stage}':f'{name} {ENVELOPE_STAGES[stage]} Byte'
       for key,name in ENVELOPE_STORED_PREFIXES.items()
       for stage in (0,1,2,4)},
}

SOURCE_FILTER_NAMES={
    'cutoffHz':'Filter 1 Cutoff',
    'resonanceQ':'Filter 1 Res',
    'analogDriveRaw':'Filter 1 Analog Drive',
    'cutoff2Hz':'Filter 2 Cutoff',
    'resonance2Q':'Filter 2 Res',
    'filter2OffsetSemitones':'Filter 2 Offset',
    'ui.filter2.cutoffOrOffset':'Filter 2 Cutoff / Offset',
    'filterRouting':'Filter Routing',
    'filterBalance':'Filter Balance',
    'filterCutoffLink':'Filter Cutoff Link',
    'filterEnvelopeOctaves':'Filter Envelope Amount',
    'keyTracking':'Filter Key Tracking',
    'velocityToCutoff':'Filter Velocity to Cutoff',
    'filterKeytrackBase':'Filter Key Tracking Base',
    'filterSaturation':'Saturation Curve',
    'ti2ClassicFilters':'Filter TI2 Coefficients',
    'ti2ParallelMix':'Filter TI2 Parallel Mix',
    'ti2Serial6':'Filter Serial 6 (legacy)',
    'ui.filter.settings':'Filter Settings',
    'pulseWidth':'Osc 1 Pulse Width',
    'pulseWidth2':'Osc 2 Pulse Width',
    'detuneCents':'Osc 2 Detune',
    'oscillator3DetuneCents':'Osc 3 Detune',
    'oscillator3Routing':'Osc 3 Routing',
    'oscillatorMix':'Osc Mixer 1/2 Balance',
    'oscillator12Level':'Osc Mixer 1+2 Volume',
    'oscillator3Level':'Osc Mixer 3 Volume',
    'oscillatorSectionGain':'Osc Mixer Section Volume',
    'subLevel':'Osc Mixer Sub Level',
    'subWaveform':'Osc Mixer Sub Waveform',
    'ringModLevel':'Osc Mixer Ring Mod Level',
    'oscillatorSync':'Osc 1+2 Sync',
    'ti2OscInitPhase':'Osc Phase Init',
    'tiModulation.filterOsc2PitchDepth':'Osc Filter Env to Pitch',
    'tiModulation.pulseWidthVelocity':'Osc Pulse Width Velocity',
    'tiModulation.portamento':'Osc Portamento / Glide',
    'fmMode':'Osc FM Mode',
    'fmAmount':'Osc FM Amount',
    'tiModulation.classicFmSource':'Osc FM Classic Mode',
    'tiModulation.classicFmAmount':'Osc FM Classic Amount',
    'tiModulation.filterFmDepth':'Filter Envelope > FM',
    'tiModulation.velocityFmDepth':'Osc FM Velocity',
    'ti2WaveFmAmount':'Osc FM Wavetable Amount',
    'ti2WaveFmMode':'Osc FM Wavetable Mode Byte',
    'source1.wavetable.fmMode':'Osc FM Wavetable Mode',
    'hyper1.sync':'Osc FM X-Sync',
    'unison':'Osc Unison Mode',
    'unisonDetuneCents':'Osc Unison Detune',
    'unisonStereoSpread':'Osc Unison Pan Spread',
    'unisonPhaseSpread':'Osc Unison Phase Spread',
    'noiseLevel':'Osc Noise Level',
    'tiModulation.noiseColor':'Osc Noise Color',
    'tiModulation.punch':'Osc Punch Intensity',
}
SOURCE_FILTER_NAMES.update({
    f'filter{channel}{suffix}':f'Filter {channel} {name}'
    for channel in (1,2)
    for suffix,name in (
        ('Mode','Mode'),('EnvelopeOctaves','Envelope Amount'),
        ('EnvelopePositive','Envelope Polarity'),('KeyTracking','Key Tracking'),
        ('VelocityEnvelope','Velocity to Envelope'),('VelocityResonance','Velocity to Res'),
    )
})
SOURCE_FILTER_NAMES.update({
    key:f'Osc {osc+1} {name}'
    for osc in range(3)
    for key,name in (
        (f'oscillator{osc+1}','Wave'),(f'oscillator{osc+1}Semitones','Semitones'),
        (f'classic{osc}.id','Classic Wave Select'),(f'classic{osc}.shape','Classic Shape'),
        (f'classic{osc}.blend','Classic Blend'),(f'classic{osc}.keyFollow','Classic Key Follow'),
        (f'classic{osc}.keyFollowOverride','Classic Key Follow Override'),
        (f'wavetable{osc}.id','Wavetable Select'),(f'wavetable{osc}.position','Wavetable Position'),
        (f'wavetable{osc}.sharpness','Wavetable Interpolation'),
        (f'wavetable{osc}.interpolate','Wavetable Interp Switch'),
        (f'grain{osc}.mode','Grain Mode'),(f'grain{osc}.shift','Formant Shift'),
        (f'grain{osc}.spread','Grain Spread'),(f'grain{osc}.detune','Grain Detune'),
        (f'wavePWM{osc}.enabled','Wave PWM Enabled'),(f'wavePWM{osc}.width','Wave PWM Width'),
        (f'wavePWM{osc}.detune','Wave PWM Detune'),(f'hyper{osc}.enabled','Hypersaw Enabled'),
        (f'hyper{osc}.density','Hypersaw Density'),(f'hyper{osc}.spread','Hypersaw Spread'),
        (f'hyper{osc}.sync','Hypersaw Sync'),
    )
    if key!='hyper1.sync'  # This shared FM control is called X-Sync in the OSC editor.
})

LFO_CONTROL_NAMES={
    f'{scope}lfo{channel}.{field}':f'LFO {channel+1} {name}'
    for channel in range(2)
    for scope,fields in (
        ('', (('waveform','Waveform'),('rateHz','Rate Hz'),('tempoSync','Tempo Sync'),
              ('beatsPerCycle','Beats per Cycle'))),
        ('ui.', (('waveform','Waveform'),)),
        ('tiModulation.', (('envelope','Envelope Mode'),('mono','Mono'),('contour','Contour'),
                           ('keyFollow','Key Follow'),('trigger','Trigger'),('fade','Fade'),
                           ('destination','Destination'),('amount','Amount'),('extraWave','Extra Wave'))),
    )
    for field,name in fields
}
LFO_CONTROL_NAMES.update({
    f'tiModulation.lfo{channel}Depth{index}':f'LFO {channel} {target} Depth'
    for channel,targets in enumerate((
        ('Osc 1 Pitch','Osc 2 Pitch','Pulse Width','Filter Res','Filter Env Gain'),
        ('Osc Shape','FM Amount','Filter 1 Cutoff','Filter 2 Cutoff','Pan'),
    ),start=1)
    for index,target in enumerate(targets)
})

FX_FIELD_ALIASES={
    'drive':'distortionDrive',
    'frequencyShiftHz':'filterBankFrequencyShiftHz',
    'combNote':'filterBankCombNote',
    'vowelMorph':'filterBankVowelMorph',
    'tapeRatio':'delayTapeRatio',
    'tapeLeftClock':'delayTapeLeftClock',
    'tapeRightClock':'delayTapeRightClock',
}


def fx_parameter_name(key):
    if key=='ui.fx.details':return 'FX Details'
    if not key.startswith('effects.'):return None
    field=key.removeprefix('effects.')
    field=FX_FIELD_ALIASES.get(field,field)
    # The separate unit metadata already supplies Hz, ms, and dB.
    field=re.sub(r'(Hz|Ms|Db)$','',field)
    name=re.sub(r'([a-z])([A-Z])',r'\1 \2',field).title()
    return 'FX '+name.replace('Eq ','EQ ',1).replace('Resonance','Res')


def arp_parameter_name(key,name):
    if key.startswith(('ui.choice.arpeggiator.','ui.choice.arpStep')):
        target,_,action=key.removeprefix('ui.choice.').rpartition('.')
        return f"Arp {human(target).removeprefix('Arp ').title()} {action.title()}"
    if key.startswith(('arpeggiator.','arpStep','ui.arp.')):
        return 'Arp '+name.removeprefix('Arp ')
    return None


NATIVE_ENVELOPE_COORDINATES={
    prefix+'.'+name:(amplitude,stage)
    for prefix,amplitude in (('amplitude',True),('filterEnvelope',False))
    for name,stage in (('attack',0),('decay',1),('sustain',2),('release',4))
}

# Existing host IDs now expose the independently authored TI bytes. The raw
# alias/original identities stay fixed; no extra compact control slots are used.
NATIVE_PITCH_COORDINATES={
    'oscillator1Semitones':(0,'ti2CoarseRaw0',20),
    'oscillator2Semitones':(1,'ti2CoarseRaw1',25),
    'detuneCents':(2,'ti2FineRaw',26),
    'ti2TransposeRaw':(3,'ti2TransposeRaw',93),
    'unisonDetuneCents':(4,'ti2UnisonDetuneRaw',505),
    'pan':(5,'ti2PanRaw',10),
    'unisonStereoSpread':(6,'ti2UnisonSpreadRaw',506),
    'oscillator3Semitones':(7,'oscillator3Semitones',171),
}


NATIVE_PHASER_COORDINATES={
    'effects.phaser'+name:axis for axis,name in enumerate(
        ('FrequencyHz','Depth','Spread','RateHz','Mix','Feedback','Stages'))
}
NATIVE_DISTORTION_NAMES=('Drive','Mix','Treble','HighCut','Tone','Quality')
NATIVE_DISTORTION_ORDINALS=(229,328,326,327,330,329)
NATIVE_DISTORTION_COORDINATES={
    key:axis for axis,key in enumerate(('effects.drive','effects.distortionMix',
        'effects.distortionTreble','effects.distortionHighCutHz','effects.distortionTone','effects.distortionQuality'))
}
NATIVE_CHARACTER_COORDINATES={'effects.characterAmount':0,'effects.characterTuneHz':1}
NATIVE_EQUALIZER_NAMES=('LowGain','LowFrequency','MidGain','MidFrequency','MidQ','HighGain','HighFrequency')
NATIVE_EQUALIZER_COORDINATES={
    'effects.eq'+name+('Db' if 'Gain' in name else 'Hz' if 'Frequency' in name else ''):axis
    for axis,name in enumerate(NATIVE_EQUALIZER_NAMES)
}


def envelope_host_metadata(parameter,defaults):
    identity=parameter['id']
    if identity in NATIVE_DISTORTION_COORDINATES:
        axis=NATIVE_DISTORTION_COORDINATES[identity];value=defaults[identity]
        raw=((value-1)*127/19 if axis==0 else value*127 if axis in (1,2)
             else 12.7*math.log2(value/20) if axis==3 else 64+64*value if axis==4
             else defaults['effects.ti2DistortionQualityRaw'])
        parameter.update(kind='int',min=0,max=127,default=max(0,min(127,int(raw+.5))),
                         scale=1,unit='',nativeDistortionAxis=axis,ti2CoordinateOrdinal=NATIVE_DISTORTION_ORDINALS[axis])
        parameter.pop('skew',None)
        if axis==5:
            for name in ('menuChoices','menuValues','menuValueCount'):parameter.pop(name,None)
    if identity in NATIVE_PITCH_COORDINATES:
        axis,_,ordinal=NATIVE_PITCH_COORDINATES[identity]
        value=defaults[identity]
        raw=(value+64 if axis in (0,1,7) else value*1.27 if axis in (2,4)
             else 64+64*value if axis==5 else value*127 if axis==6 else value)
        parameter.update(kind='int',min=0,max=127,default=max(0,min(127,int(raw+.5))),
                         scale=1,unit='',nativePitchAxis=axis,ti2CoordinateOrdinal=ordinal)
        parameter.pop('skew',None)
    if identity in NATIVE_CHARACTER_COORDINATES:
        axis=NATIVE_CHARACTER_COORDINATES[identity];v=defaults[identity]
        raw=127*math.log(v/20)/math.log(50) if axis else 127*v
        parameter.update(kind='int',min=0,max=127,default=max(0,min(127,int(raw+.5))),
                         scale=1,unit='',nativeCharacterAxis=axis)
        parameter.pop('skew',None)
    if identity in NATIVE_EQUALIZER_COORDINATES:
        axis=NATIVE_EQUALIZER_COORDINATES[identity]
        parameter.update(kind='int',min=0,max=127,default=defaults['effects.ti2Eq'+NATIVE_EQUALIZER_NAMES[axis]+'Raw'],
                         scale=1,unit='',nativeEqualizerAxis=axis)
        parameter.pop('skew',None)
    if identity in NATIVE_PHASER_COORDINATES:
        axis=NATIVE_PHASER_COORDINATES[identity];v=defaults[identity]
        raw=(12.7*math.log2(v/20) if axis==0 else v*127 if axis in (1,2,4)
             else math.log(v/.01)/math.log(2000)*127 if axis==3
             else v/.95*64+64 if axis==5 else v-1)
        parameter.update(kind='int',min=0,max=5 if axis==6 else 127,
                         default=max(0,min(5 if axis==6 else 127,int(raw+.5))),
                         scale=1,unit='',nativePhaserAxis=axis)
        parameter.pop('skew',None)
    if identity=='amplitudeVelocityAmount':
        parameter.update(kind='int',min=0,max=127,default=max(0,min(127,int(64+64*defaults[identity]+.5))),
                         scale=1,unit='',nativeAmplitudeVelocity=True)
        parameter.pop('skew',None)
    if identity in NATIVE_ENVELOPE_COORDINATES:
        amplitude,stage=NATIVE_ENVELOPE_COORDINATES[identity]
        carrier=defaults[identity]
        raw=carrier*127 if stage==2 else math.log2(1+max(0,carrier)*1000)*127/14
        parameter.update(kind='int',min=0,max=127,default=max(0,min(127,int(raw+.5))),
                         scale=1,unit='',nativeEnvelopeAmplitude=amplitude,nativeEnvelopeStage=stage)
        parameter.pop('skew',None)
    if identity in ENVELOPE_STORED_FIELDS:
        # Preserve exact preset bytes, but expose one set of ADSR controls.
        parameter.update(name=ENVELOPE_STORED_FIELDS[identity],
                         readonly=True,hostHidden=True,reserveHostSlot=True)
    elif identity.startswith(('ui.choice.ti2Amplitude.','ui.choice.ti2FilterEnvelope.')):
        parameter.update(readonly=True,hostHidden=True)
    elif identity in ('ti2AmplitudeVelocity','ti2AmplitudeVelocityDepth'):
        suffix='Table' if identity=='ti2AmplitudeVelocity' else 'Depth Byte'
        parameter.update(name=f'{ENVELOPE_PREFIXES["amplitude"]} Velocity {suffix}',readonly=True,hostHidden=True)
    elif identity in ENVELOPE_CONTROL_NAMES:
        parameter['name']=ENVELOPE_CONTROL_NAMES[identity]


def retire_flat_modulation(parameters):
    """Leave inert slots at the published indices of removed controls."""
    for index,parameter in enumerate(parameters):
        identity=parameter['id']
        route=re.fullmatch(r'mod\d+\.(source|destination|amount)',identity)
        picker=re.fullmatch(r'ui\.choice\.mod\d+\.(source|destination)\.(open|page|cursor|confirm)',identity)
        if not (route or picker or identity in ('ui.modulation.destination.cursor','ui.modulation.destination.page')):
            continue
        spec=dict(id=f'retired.parameter.{index}',name='',kind='bool',min=0,max=1,
                  default=0,scale=1,unit='',readonly=True,retired=True)
        if route:
            spec['reserveHostSlot']=True
            if route[1]!='amount':spec['retiredChoiceTarget']=True
        parameters[index]=spec


def extended_effect_descriptor(field):
    name=field['field'].removeprefix('effects.')
    source=(ROOT/'include/virion/extended_effect_fields.hpp').read_text()
    match=re.search(r'X\(([^,]+), '+re.escape(name)+r', ([^,]+), ([^,]+), ([^)]+)\)',source)
    if not match:return None
    native_type,_,low,high=match.groups();low=float(low);high=float(high)
    d=dict(id=field['field'],name=human(field['field']),field=field['field'],expression=field['field'],kind=field['kind'],default=field['default'],min=low,max=high,scale=1,unit='')
    if name=='filterBankResonanceQ':d['name']='Filter Bank Res Q'
    if name=='expanded':
        d['default']=1
    if name.endswith('Hz'):d.update(kind='log',unit='Hz') if low>0 else d.update(unit='Hz')
    elif name.endswith('Ms'):d['unit']='ms'
    elif name.endswith('Db'):d['unit']='dB'
    elif name.endswith('Beats'):d.update(kind='log',unit='beats')
    elif name=='atomizerTranspose':d['unit']='st'
    elif native_type=='double' and low>=-1 and high<=1:
        d.update(min=low*100,max=high*100,default=field['default']*100,scale=.01,unit='%')
    if native_type=='std::uint8_t':
        choices=mpc_effects.CHOICES.get(name,[str(i) for i in range(int(low),int(high)+1)])
        d['menuChoices']=choices
        if name in mpc_effects.SWITCHED_MODES:
            if name=='distortionType':
                # This editor now owns the original selector, including Off0.
                # Keep the historical bypass field readable as legacy state.
                d.update(menuValues=list(range(len(choices))),menuValueCount=len(choices),choices=choices.copy())
            else:
                d.update(default=max(1,d['default']),menuChoices=choices[1:],
                         menuValues=list(range(1,len(choices))),menuValueCount=len(choices),
                         choices=[choices[1],*choices[1:]])
    if name in ('filterBankEnabled','atomizerEnabled'):
        d['default']=0  # Their native default selector is Off.
    return d


def descriptor(field):
    extended=extended_effect_descriptor(field) if field['field'].startswith('effects.') else None
    if extended:return extended
    key=field['field'];kind=field['kind'];default=field['default']
    d=dict(id=key,name=human(key),field=key,expression=expression(key),kind=kind,default=default,min=0,max=1,scale=1,unit='')
    if key.startswith('ti2Original'):
        d.update(readonly=True,hostHidden=True,nativeStorageOnly=True,max=1 if kind=='bool' else 127)
        return d
    if key.startswith('effects.ti2Distortion'):
        d.update(readonly=True,max=1 if kind=='bool' else 127)
        return d
    if key.startswith('effects.ti2Phaser'):
        d.update(readonly=True,max=1 if kind=='bool' else 5 if key.endswith('StageRaw') else 127)
        return d
    if key.startswith(('effects.ti2Eq','effects.ti2Character')):
        d.update(readonly=True,hostHidden=True,nativeStorageOnly=True,max=1 if kind=='bool' else 127)
        return d
    if key.startswith('tiModulation.'):
        if key.endswith(('.enabled','.envelope','.mono')) or key in ('tiModulation.lfo3Sync','tiModulation.portableFixedLfo'):
            return dict(d,readonly=True)
        if key.endswith('.source'):d.update(max=39)
        elif key in ('tiModulation.lfo2.destination','tiModulation.classicFmSource'):d.update(max=6)
        elif key in ('tiModulation.filterFmDepth','tiModulation.velocityFmDepth',
                     'tiModulation.filterOsc2PitchDepth','tiModulation.pulseWidthVelocity'):
            d.update(min=-64,max=63)
        elif key.endswith('.extraWave'):d.update(max=63)
        elif key=='tiModulation.lfo3Wave':d.update(max=67)
        elif key=='tiModulation.lfo3Rate':d.update(kind='log',min=.01,max=40,unit='Hz')
        elif key=='tiModulation.lfo3Beats':d.update(kind='log',min=.0625,max=64,unit='beats')
        elif key!='tiModulation.lfo2.amount' and (re.search(r'(\.amount\d*|Depth\d|\.contour)$',key)):
            d.update(min=-64,max=63)
        else:d.update(max=127)
        return dict(d,readonly=True)
    if key=='matrixMode' or internal_dsp_metadata(key):d['readonly']=True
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
        if key=='ti2ControlSmoothMode':d.update(max=20)
    elif key.endswith(('.attack','.decay','.release')):
        d.update(kind='float',min=0,max=30000,scale=.001,unit='ms',default=default*1000,skew=.25)
    elif key=='ti2Filter1CarrierHz':
        d.update(min=0,max=20480,unit='Hz')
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


def native_q_link_routes():
    yield from mpc_source_panels.native_q_link_routes()
    yield from mpc_filter_panels.native_q_link_routes()


def add_browser_category_picker(parameters):
    indices={parameter['id']:index for index,parameter in enumerate(parameters)}
    for slot in range(24):
        legacy=f'visual.browserCategorySelected.{slot}'
        if slot>=len(BROWSER_CATEGORY_PICKER):
            identity,name,kind,maximum=legacy,f'Preset Category {slot+1:02d} Selected','float',1
        else:
            identity,name,kind,maximum=BROWSER_CATEGORY_PICKER[slot]
        if identity in indices:
            continue
        spec=dict(id=identity,name=name,kind=kind,min=0,max=maximum,
                  default=0,scale=1,unit='',readonly=True)
        if identity=='ui.presets.categoryCursor':
            spec['menuChoices']=[str(rank) for rank in range(1,maximum+2)]
        if legacy in indices:
            parameters[indices[legacy]]=spec
        else:
            parameters.append(spec)


def generate_header(parameters):
    for parameter in parameters:
        if parameter['id'].startswith('visual.') and (not parameter.get('readonly') or
                parameter.get('ui_control') or 'expression' in parameter):
            raise ValueError(f'Plot/display output must remain read-only and nonautomatable: {parameter["id"]}')
    editable=[i for i,p in enumerate(parameters) if not p.get('readonly') and not p['id'].startswith('browser.')]
    # Old macro records are inert compatibility state.
    patch_parameters=[i for i,p in enumerate(parameters)
                      if i in editable or 'expression' in p]
    byid={p['id']:i for i,p in enumerate(parameters)}
    oscillator3_mode_inputs=['oscillator3Routing','oscillator3Level','tiModulation.enabled',
                            *(f'tiModulation.softDestination{slot}' for slot in range(3)),
                            *(f'tiModulation.lfo{lfo}.destination' for lfo in range(2))]
    for slot in range(6):
        oscillator3_mode_inputs += [f'tiModulation.slot{slot}.source',
                                    *(f'tiModulation.slot{slot}.destination{leg}' for leg in range(3))]
    lines=['// Generated from parameters.json; IDs/order are permanent.','#pragma once','#include <array>','#include "virion/ti2_envelope_parameters.hpp"','#include "virion/ti2_phaser_parameters.hpp"','#include "virion/ti2_equalizer_parameters.hpp"','#include "virion/ti2_character_parameters.hpp"','#include "virion/ti2_pitch_parameters.hpp"','#include "virion/ti2_distortion_parameters.hpp"','#include "virion/ti2_matrix_parameters.hpp"',f'constexpr int kParamCount={len(parameters)};',
           f'constexpr int kOscillator3ModeIndex={byid["oscillator3Mode"]},kOscillator3RoutingIndex={byid["oscillator3Routing"]};',
           f'inline constexpr std::array<int,{len(oscillator3_mode_inputs)}> kOscillator3ModeInputs{{'+
               ','.join(str(byid[key]) for key in oscillator3_mode_inputs)+'};',
           'inline constexpr std::array<int,2> kOscillatorDepthParameters{'+
               ','.join(str(byid[key]) for key in ('tiModulation.filterOsc2PitchDepth',
                   'tiModulation.pulseWidthVelocity'))+'};',
           'inline constexpr std::array<int,7> kOscillatorCommonEditorParameters{'+
               ','.join(str(byid[key]) for key in ('ti2OscInitPhase','tiModulation.filterOsc2PitchDepth',
                   'tiModulation.pulseWidthVelocity','tiModulation.classicFmAmount','tiModulation.classicFmSource',
                   'tiModulation.filterFmDepth','tiModulation.velocityFmDepth'))+'};',
           f'constexpr int kKeyModeIndex={byid["keyMode"]},kMonoSwitchIndex={byid["ui.voice.mono"]},kLastMonoModeIndex={byid["ui.voice.lastMonoMode"]};',
           'inline constexpr std::array<int,3> kPitchBendParameters{'+
               ','.join(str(byid[f'tiModulation.{field}']) for field in ('bendUp','bendDown','benderScale'))+'};',
           f'constexpr int kFilterOsc2PitchDepthIndex={byid["tiModulation.filterOsc2PitchDepth"]};',
           f'inline constexpr std::array<int,{len(editable)}> kEditableParameters{{'+','.join(map(str,editable))+'};',
           f'inline constexpr std::array<int,{len(patch_parameters)}> kPatchParameters{{'+','.join(map(str,patch_parameters))+'};',
           'inline constexpr std::array<int,4> kAmpParameters{'+','.join(str(byid['amplitude.'+s]) for s in ['attack','decay','sustain','release'])+'};',
           'inline constexpr std::array<int,4> kFilterEnvParameters{'+','.join(str(byid['filterEnvelope.'+s]) for s in ['attack','decay','sustain','release'])+'};',
           'inline constexpr std::array<int,4> kEnvelopeSlopeParameters{'+
               ','.join(str(byid[key]) for key in ENVELOPE_SLOPES.values())+'};',
           'struct EnvelopeFadeBinding {int sustain,slope,level;};',
           'inline constexpr std::array<EnvelopeFadeBinding,4> kEnvelopeFadeBindings{{'+
               ','.join(f'{{{byid[prefix+".sustain"]},{byid[slope]},{byid[f"visual.envelope.{prefix}.fade"]}}}'
                        for prefix,slope in ENVELOPE_SLOPES.items())+'}};',
           'struct EnvelopePlotBinding {int attack,decay,sustain,slope,first,width,height,handleSize,lineWidth;};',
           f'constexpr int kEnvelopeAttackPathCount={len(ENVELOPE_ATTACK_PATHS)};',
           f'constexpr int kEnvelopePathsPerView={len(ENVELOPE_PLOT_PATHS)};',
           f'inline constexpr std::array<EnvelopePlotBinding,{len(ENVELOPE_PLOT_VIEWS)}> kEnvelopePlotBindings{{{{'+
               ','.join(f'{{{byid[prefix+".attack"]},{byid[prefix+".decay"]},{byid[prefix+".sustain"]},'
                        f'{byid[ENVELOPE_SLOPES[prefix]]},{byid[envelope_plot_key(prefix,view,ENVELOPE_PLOT_PATHS[0])]},'
                        f'{width},{height},{handle},{line}}}'
                        for prefix,view,width,height,handle,line in ENVELOPE_PLOT_VIEWS)+'}};',
           'struct FilterEnvelopeAmountBinding {int knob,depth,positive;};',
           'inline constexpr std::array<FilterEnvelopeAmountBinding,2> kFilterEnvelopeAmountBindings{{'+
               ','.join('{'+','.join(str(byid[key]) for key in (knob,f'filter{number}EnvelopeOctaves',
                   f'filter{number}EnvelopePositive'))+'}'
                   for number,knob in enumerate(FILTER_ENVELOPE_AMOUNT_CONTROLS,1))+'}};',
           'inline constexpr std::array<int,4> kRawFilterEnvParameters{'+','.join(str(byid['ti2FilterEnvelope'+str(i)]) for i in [0,1,2,4])+'};',
           f'constexpr int kTI2FilterEnvelopeIndex={byid["ti2FilterEnvelope"]};',
           'inline constexpr std::array<int,4> kRawAmpParameters{'+','.join(str(byid['ti2Amplitude'+str(i)]) for i in [0,1,2,4])+'};',
           'inline constexpr std::array<int,10> kTIOriginalEnvelopeParameters{'+','.join(str(byid[f'ti2OriginalRaw{i}']) for i in range(54,64))+'};',
           'struct ModEnvelopeSlopeBinding { int slope, original; };',
           'inline constexpr std::array<ModEnvelopeSlopeBinding,2> kModEnvelopeSlopeBindings{{'+
               ','.join(f'{{{byid[key]},{byid[f"ti2OriginalRaw{ordinal}"]}}}'
                        for key,ordinal in zip(MOD_ENVELOPE_SLOPES,(339,344)))+'}};',
           f'constexpr int kAmplitudeVelocityParameter={byid["amplitudeVelocityAmount"]},kRawAmplitudeVelocityParameter={byid["ti2AmplitudeVelocityDepth"]},kTI2AmplitudeVelocityIndex={byid["ti2AmplitudeVelocity"]},kTIOriginalAmplitudeVelocityParameter={byid["ti2OriginalRaw188"]};',
           'inline constexpr std::array<int,3> kWavetableIdParameters{'+','.join(str(byid[f'wavetable{i}.id']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetableChosenParameters{'+','.join(str(byid[f'ui.osc{i+1}.tableChosen']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetablePositionParameters{'+','.join(str(byid[f'wavetable{i}.position']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetableInterpolateParameters{'+','.join(str(byid[f'wavetable{i}.interpolate']) for i in range(3))+'};',
           'inline constexpr std::array<int,3> kWavetableSharpnessParameters{'+','.join(str(byid[f'wavetable{i}.sharpness']) for i in range(3))+'};',
           f'constexpr int kTI2WaveFMAmountIndex={byid["ti2WaveFmAmount"]};',
           'inline constexpr std::array<int,3> kTIFMAmountParameters{'+
               ','.join(str(byid[key]) for key in ('tiModulation.classicFmAmount','hyper1.sync','ti2WaveFmAmount'))+'};',
           f'constexpr int kTIClassicFMModeIndex={byid["tiModulation.classicFmSource"]};',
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
           'inline constexpr std::array<int,2> kFilterResponseParameters{'+','.join(str(byid[f'visual.filter{i}.response']) for i in range(2))+'};',
           'inline constexpr std::array<int,2> kFilterBaseCutoffParameters{'+','.join(str(byid[key]) for key in ('cutoffHz','cutoff2Hz'))+'};',
           'inline constexpr std::array<int,2> kFilterBaseQParameters{'+','.join(str(byid[key]) for key in ('resonanceQ','resonance2Q'))+'};',
           f'constexpr int kFilterGraphOffsetIndex={byid["filter1.graph.offset"]};',
           f'constexpr int kFilterOffsetIndex={byid["filter2OffsetSemitones"]};',
           f'constexpr int kFilterCutoffLinkIndex={byid["filterCutoffLink"]};',
           f'constexpr int kFilterRoutingIndex={byid["filterRouting"]},kLegacyFilterSerial6Index={byid["ti2Serial6"]};',
           f'constexpr int kFilterSlopeOverridesIndex={byid["filterSlopeOverrides"]};',
           'inline constexpr std::array<int,2> kFilterModeParameters{'+','.join(str(byid[f'filter{n}Mode']) for n in (1,2))+'};',
           'inline constexpr std::array<int,2> kFilterModeCursors{'+','.join(str(byid[f'ui.choice.filter{n}Mode.cursor']) for n in (1,2))+'};',
           f'constexpr int kTIFilter1CarrierIndex={byid["ti2Filter1CarrierHz"]};',
           'inline constexpr std::array<int,7> kPhaserParameters{'+','.join(str(byid[key]) for key in NATIVE_PHASER_COORDINATES)+'};',
           'inline constexpr std::array<int,7> kEqualizerParameters{'+','.join(str(byid[key]) for key in NATIVE_EQUALIZER_COORDINATES)+'};',
           'inline constexpr std::array<int,7> kRawEqualizerParameters{'+','.join(str(byid['effects.ti2Eq'+name+'Raw']) for name in NATIVE_EQUALIZER_NAMES)+'};',
           'inline constexpr std::array<int,7> kTIOriginalEqualizerParameters{'+','.join(str(byid[f'ti2OriginalRaw{i}']) for i in (223,173,220,221,222,224,174))+'};',
           f'constexpr int kTI2EqualizerRawValidIndex={byid["effects.ti2EqualizerRawValid"]};',
           'inline constexpr std::array<int,7> kRawPhaserParameters{'+','.join(str(byid['effects.ti2Phaser'+name+'Raw']) for name in ('Frequency','Depth','Spread','Rate','Mix','Feedback','Stage'))+'};',
           'inline constexpr std::array<int,7> kTIOriginalPhaserParameters{'+','.join(str(byid[f'ti2OriginalRaw{i}']) for i in (216,215,218,214,213,217,212))+'};',
           f'constexpr int kTI2PhaserRawValidIndex={byid["effects.ti2PhaserRawValid"]};',
           f'constexpr int kPhaserFrequencyIndex={byid["effects.phaserFrequencyHz"]},kPhaserFrequencyEditedIndex={byid["effects.ti2PhaserFrequencyEdited"]};',
           'inline constexpr std::array<int,2> kCharacterParameters{'+','.join(str(byid[key]) for key in NATIVE_CHARACTER_COORDINATES)+'};',
           'inline constexpr std::array<int,2> kRawCharacterParameters{'+','.join(str(byid['effects.ti2Character'+name+'Raw']) for name in ('Amount','Tune'))+'};',
           'inline constexpr std::array<int,2> kTIOriginalCharacterParameters{'+','.join(str(byid[f'ti2OriginalRaw{i}']) for i in (225,226))+'};',
           f'constexpr int kCharacterTypeIndex={byid["effects.characterType"]};',
           f'constexpr int kTIOriginalCharacterTypeIndex={byid["ti2OriginalRaw282"]};',
           f'constexpr int kTIOriginalCharacterPresentIndex={byid["ti2OriginalPresent"]};',
           'inline constexpr std::array<std::array<int,2>,4> kTapeOriginalChoices{{'+','.join(
               '{{'+str(byid[f'effects.{key}'])+','+str(byid[f'ti2OriginalRaw{ordinal}'])+'}}'
               for key,ordinal in (('delayType',266),('tapeRatio',268),('tapeLeftClock',269),('tapeRightClock',270)))+'}};',
           f'constexpr int kTI2CharacterRawValidIndex={byid["effects.ti2CharacterRawValid"]};',
           'struct TIPitchBinding {int editor,raw,original;unsigned axis;};',
           'inline constexpr std::array<TIPitchBinding,8> kTIPitchBindings{{'+','.join(
               '{'+','.join(map(str,(byid[key],byid[raw],byid[f'ti2OriginalRaw{ordinal}'],axis)))+'}'
               for key,(axis,raw,ordinal) in NATIVE_PITCH_COORDINATES.items())+'}};',
           f'constexpr int kTI2PitchControlsIndex={byid["ti2PitchControls"]},kTI2UnisonMixIndex={byid["ti2UnisonMix"]};',
           'inline constexpr std::array<int,6> kDistortionParameters{'+','.join(str(byid[key]) for key in NATIVE_DISTORTION_COORDINATES)+'};',
           'inline constexpr std::array<int,6> kRawDistortionParameters{'+','.join(str(byid['effects.ti2Distortion'+name+'Raw']) for name in NATIVE_DISTORTION_NAMES)+'};',
           'inline constexpr std::array<int,6> kTIOriginalDistortionParameters{'+','.join(str(byid[f'ti2OriginalRaw{ordinal}']) for ordinal in NATIVE_DISTORTION_ORDINALS)+'};',
           f'constexpr int kTI2DistortionRawValidIndex={byid["effects.ti2DistortionRawValid"]},kTI2DistortionQualityValidIndex={byid["effects.ti2DistortionQualityValid"]};',
           f'constexpr int kDistortionTypeIndex={byid["effects.distortionType"]},kTIOriginalDistortionTypeIndex={byid["ti2OriginalRaw228"]};',
           f'constexpr int kLegacyDistortionEnabledIndex={byid["effects.distortionEnabled"]};',
           'inline constexpr std::array<int,555> kPatchCompatibilityParameters{'+','.join(str(byid[key]) for key in (
               'effects.ti2DistortionRawValid',*(f'effects.ti2Distortion{name}Raw' for name in NATIVE_DISTORTION_NAMES[:5]),
               *MOD_ENVELOPE_SLOPES,
               'effects.ti2CharacterRawValid','effects.ti2CharacterAmountRaw','effects.ti2CharacterTuneRaw',
               'effects.ti2EqualizerRawValid',*(f'effects.ti2Eq{name}Raw' for name in NATIVE_EQUALIZER_NAMES),
               'tiModulation.shapeVelocity0','tiModulation.shapeVelocity1','tiModulation.panoramaVelocity',
               'ti2Filter1CarrierHz','tiModulation.unisonLfoPhase','effects.ti2PhaserRawValid',
               'effects.ti2PhaserFrequencyRaw','effects.ti2PhaserDepthRaw','effects.ti2PhaserSpreadRaw',
               'effects.ti2PhaserRateRaw','effects.ti2PhaserMixRaw','effects.ti2PhaserFeedbackRaw',
               'effects.ti2PhaserStageRaw','effects.ti2PhaserFrequencyEdited',
               'effects.ti2DistortionQualityValid','effects.ti2DistortionQualityRaw','ti2ControlSmoothMode',
               'ti2PatchVolumeControls','ti2PatchVolumeRaw','ti2OriginalPresent','filterSlopeOverrides',
               *(f'effects.eq{band}Enabled' for band in ('Low','Mid','High')),
               *(f'ti2OriginalRaw{ordinal}' for ordinal in range(512))))+'};',
           f'constexpr int kPatchGainIndex={byid["gain"]};',
           f'constexpr int kTIPatchVolumeControlsIndex={byid["ti2PatchVolumeControls"]},kTIPatchVolumeRawIndex={byid["ti2PatchVolumeRaw"]};',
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
           f'constexpr int kOscillatorSyncIndex={byid["oscillatorSync"]};',
           f'constexpr int kOscillatorSectionVolumeIndex={byid["oscillatorSectionGain"]},kFilterAnalogDriveIndex={byid["analogDriveRaw"]};',
           f'constexpr int kNativeFieldCount={sum("expression" in p for p in parameters)};',
           f'constexpr int kResourceStatusIndex={byid["resource.status"]};',
           f'constexpr int kTI2AmplitudeIndex={byid["ti2Amplitude"]};',
           f'constexpr int kMasterVolumeIndex={byid["project.masterVolume"]};',
           f'constexpr int kMasterVolumeUnity={parameters[byid["project.masterVolume"]]["unity"]};',
           f'constexpr int kMasterVolumeMaximum={parameters[byid["project.masterVolume"]]["max"]};',
           f'constexpr double kMasterVolumeMinimumDb={parameters[byid["project.masterVolume"]]["minimumDb"]};',
           f'constexpr double kMasterVolumeMaximumDb={parameters[byid["project.masterVolume"]]["maximumDb"]};',
           f'constexpr int kEngineThreadIndex={byid["project.engineThread"]};',
           f'constexpr int kLegacyEngineWorkerCountIndex={byid["project.engineWorkerCount"]};',
           f'constexpr int kEngineWorkerCountIndex={byid["project.engineWorkers"]};',
           f'constexpr int kNeonVoiceBatchingIndex={byid["project.neonVoiceBatching"]};',
           f'constexpr int kSharedUnisonFilterIndex={byid["project.sharedUnisonFilter"]};',
           f'constexpr int kAdaptivePolyphonyIndex={byid["project.adaptivePolyphony"]};',
           f'constexpr int kPatchComplexityIndex={byid["visual.patchComplexity"]};',
           f'constexpr int kPatchCapacityIndex={byid["visual.patchCapacity"]};',
           f'constexpr int kPatchFxIndex={byid["visual.patchFx"]};',
           f'constexpr int kPatchNoteLimitIndex={byid["visual.patchNoteLimit"]};',
           f'constexpr int kVoiceLimitIndex={byid["visual.settings.voiceLimit"]};',
           f'constexpr int kSettingsHealthIndex={byid["visual.settings.health"]};',
           f'constexpr int kSettingsVoiceStealIndex={byid["visual.settings.voiceSteal"]};',
           f'constexpr int kSettingsActiveVoicesIndex={byid["visual.settings.activeVoices"]};',
           f'constexpr int kSettingsNoteAllocationIndex={byid["visual.settings.noteAllocation"]};',
           f'constexpr int kSettingsAudioIssueIndex={byid["visual.settings.audioIssue"]};',
           f'constexpr int kSettingsMissedCallbacksIndex={byid["visual.settings.missedCallbacks"]};']
    retired=[str(index) for index,p in enumerate(parameters) if p.get('retired')]
    hidden=[str(index) for index,p in enumerate(parameters) if p.get('hostHidden')]
    lines+=['inline constexpr auto kRetiredLegacyModulationParameters=[] {',
            '    std::array<bool,kParamCount> result{};',
            f'    for(const int index:std::array<int,{len(retired)}>{{'+','.join(retired)+'})result[index]=true;',
            '    return result;',
            '}();',
            'constexpr bool isRetiredLegacyModulationParameter(int index) noexcept {',
            '    return index>=0 && index<kParamCount && kRetiredLegacyModulationParameters[index];',
            '}',
            'inline constexpr auto kHostHiddenParameters=[] {',
            '    std::array<bool,kParamCount> result{};',
            f'    for(const int index:std::array<int,{len(hidden)}>{{'+','.join(hidden)+'})result[index]=true;',
            '    return result;',
            '}();',
            'constexpr bool isHostHiddenParameter(int index) noexcept {',
            '    return index>=0 && index<kParamCount && kHostHiddenParameters[index];',
            '}',
            'constexpr const char* mpcParameterNameOverride(int index) noexcept {',
            '    switch(index) {']
    for index,parameter in enumerate(parameters):
        if label:=parameter.get('hostName'):
            lines.append(f'        case {index}: return {json.dumps(label)};')
    lines+=['        default: return nullptr;',
            '    }',
            '}',
            'inline void declareParameters(mpc::Plugin& plugin) {']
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
        if 'nativeEnvelopeStage' in p or p.get('nativeAmplitudeVelocity') or 'nativePhaserAxis' in p or 'nativeEqualizerAxis' in p or 'nativeCharacterAxis' in p or 'nativePitchAxis' in p or 'nativeDistortionAxis' in p:continue
        field='patch.'+p['expression']
        lines.append(f'    {field}=static_cast<std::decay_t<decltype({field})>>(read({i})*{p["scale"]});')
    for i,p in enumerate(parameters):
        if 'nativeEnvelopeStage' in p:
            amplitude=str(p['nativeEnvelopeAmplitude']).lower()
            lines.append(f'    virion::ti2::setEnvelopeParameter(patch,{amplitude},{p["nativeEnvelopeStage"]},unsigned(read({i})));')
    for i,p in enumerate(parameters):
        if 'nativeDistortionAxis' in p:
            lines.append(f'    virion::ti2::distortion_parameters::setParameter(patch,virion::ti2::distortion_parameters::Axis({p["nativeDistortionAxis"]}),unsigned(read({i})));')
        if 'nativePitchAxis' in p:
            lines.append(f'    virion::ti2::pitch_parameters::setParameter(patch,virion::ti2::pitch_parameters::Axis({p["nativePitchAxis"]}),unsigned(read({i})));')
        if 'nativePhaserAxis' in p:
            lines.append(f'    virion::ti2_phaser::setParameter(patch,{p["nativePhaserAxis"]},unsigned(read({i})));')
        if 'nativeEqualizerAxis' in p:
            lines.append(f'    virion::ti2::equalizer::setParameter(patch,{p["nativeEqualizerAxis"]},unsigned(read({i})));')
        if 'nativeCharacterAxis' in p:
            lines.append(f'    virion::ti2::character::setParameter(patch,{p["nativeCharacterAxis"]},unsigned(read({i})));')
    lines.append('    virion::ti2::setEnvelopeParameter(patch,true,3,patch.ti2AmplitudeControls[3]);')
    lines.append('    virion::ti2::setEnvelopeParameter(patch,false,3,patch.filterEnvelopeSlope);')
    lines.append('    for(unsigned i=0;i<kModEnvelopeSlopeBindings.size();++i)')
    lines.append('        virion::ti2::setModulationEnvelopeSlope(patch,i,patch.modulationEnvelopeSlopes[i]);')
    lines.append(f'    virion::ti2::setAmplitudeVelocityParameter(patch,unsigned(read({byid["amplitudeVelocityAmount"]})));')
    lines.append('    virion::ti2::matrix_parameters::synchronizeOriginal(patch);')
    lines+=['}','inline virion::MatrixMode mpcMatrixModeForPatch(const virion::Patch& patch) {',
            '    if(!patch.tiModulation.enabled)',
            '        for(const auto& slot:patch.tiModulation.slots)if(slot.source>0 && slot.source<40)',
            '            for(const unsigned destination:slot.destinations)',
            '                if(destination && virion::hasTIMatrixDestination(destination))return virion::MatrixMode::ti;',
            '    return virion::MatrixMode::automatic;',
            '}','inline int oscillator3ModeForPatch(const virion::Patch& patch) {',
            '    if(patch.oscillator3Routing==virion::Oscillator3Routing::legacy) {',
            '        auto editorPatch=patch;editorPatch.matrixMode=mpcMatrixModeForPatch(patch);',
            '        return virion::oscillator3LevelInUse(editorPatch)?2:0;',
            '    }',
            '    return int(patch.oscillator3Routing)-1;','}',
            'template<class Read> inline int oscillator3ModeForControls(Read read) {',
            '    virion::Patch patch;']
    for identity in oscillator3_mode_inputs:
        i=byid[identity];p=parameters[i];field='patch.'+p['expression']
        lines.append(f'    {field}=static_cast<std::decay_t<decltype({field})>>(read({i})*{p["scale"]});')
    lines+=['    return oscillator3ModeForPatch(patch);','}',
            'inline std::vector<float> valuesForPatch(const virion::Patch& patch) {','    std::vector<float> values(kParamCount);']
    for i,p in enumerate(parameters):
        value=f'float(double(patch.{p["expression"]})/{p["scale"]})' if 'expression' in p else str(p['default'])
        if 'nativeEnvelopeStage' in p:
            amplitude=str(p['nativeEnvelopeAmplitude']).lower()
            value=f'float(virion::ti2::envelopeParameter(patch,{amplitude},{p["nativeEnvelopeStage"]}))'
        if 'nativePitchAxis' in p:
            value=f'float(virion::ti2::pitch_parameters::parameter(patch,virion::ti2::pitch_parameters::Axis({p["nativePitchAxis"]})))'
        if 'nativeDistortionAxis' in p:
            value=f'float(virion::ti2::distortion_parameters::parameter(patch,virion::ti2::distortion_parameters::Axis({p["nativeDistortionAxis"]})))'
        if 'nativePhaserAxis' in p:
            value=f'float(virion::ti2_phaser::parameter(patch.effects,{p["nativePhaserAxis"]}))'
        if 'nativeEqualizerAxis' in p:
            value=f'float(virion::ti2::equalizer::parameter(patch,{p["nativeEqualizerAxis"]}))'
        if 'nativeCharacterAxis' in p:
            value=f'float(virion::ti2::character::parameter(patch.effects,{p["nativeCharacterAxis"]}))'
        if p.get('nativeAmplitudeVelocity'):
            value='float(virion::ti2::amplitudeVelocityParameter(patch))'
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
        if p['id']=='oscillator3Mode':
            value='float(oscillator3ModeForPatch(patch))'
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
    high_indices=range(graphics.NATIVE_MPC_PARAMETER_LIMIT,len(parameters))
    lines.append(f'inline constexpr std::array<int,{len(high_indices)}> kNativeMpcParameterAliases{{'+
                 ','.join(str(native_aliases.get(index,-1)) for index in high_indices)+'};')
    if all(f'source{osc}.ui.layout' in byid for osc in range(3)):
        lines.append('inline constexpr std::array<int,3> kSourceLayoutParameters{'+','.join(str(byid[f'source{osc}.ui.layout']) for osc in range(3))+'};')
    endpoints=[byid[f'visual.curve.{kind}.{channel}.end'] for kind,count in [('wave',3),('filter',2),('lfo',2)] for channel in range(count)]
    lines.append('inline constexpr std::array<int,7> kNativeCurveEndParameters{'+','.join(map(str,endpoints))+'};')
    lines.append('constexpr int kNativeCurveTimeIndex='+str(byid['visual.curve.time'])+';')
    eq_points=[byid[f'visual.eq.{point}'] for point in range(graphics.EQ_RESPONSE_POINTS)]
    lines.append(f'inline constexpr int kFirstEQResponseParameter={eq_points[0]};')
    lines.append(f'inline constexpr int kEQResponseParameterCount={len(eq_points)};')
    if eq_points!=list(range(eq_points[0],eq_points[0]+len(eq_points))):
        raise ValueError('EQ response parameters must be consecutive')
    eq_paths=[byid[graphics.eq_path_key(segment)] for segment in range(graphics.EQ_PATH_COUNT)]
    lines.append(f'inline constexpr int kFirstEQPathParameter={eq_paths[0]};')
    lines.append(f'inline constexpr int kEQPathParameterCount={len(eq_paths)};')
    if eq_paths!=list(range(eq_paths[0],eq_paths[0]+len(eq_paths))):
        raise ValueError('EQ Path parameters must be consecutive')
    bands=('Low','Mid','High')
    lines.append('inline constexpr std::array<int,4> kRetainedEQBypassParameters{'+
                 ','.join(str(byid[identity]) for identity in mpc_effects.LEGACY_EQ_BYPASS_KEYS)+'};')
    lines.append(f'inline constexpr std::array<int,{len(mpc_effects.LEGACY_INSERT_BYPASS_KEYS)}> kRetainedInsertBypassParameters{{'+
                 ','.join(str(byid[identity]) for identity in mpc_effects.LEGACY_INSERT_BYPASS_KEYS)+'};')
    lines.append('inline constexpr std::array<int,3> kEQBandEnableParameters{'+
                 ','.join(str(byid[f'effects.eq{band}Enabled']) for band in bands)+'};')
    eq_controls=[byid[f'effects.eq{band}{axis}'] for band in bands
                 for axis in (('GainDb','FrequencyHz','Q') if band=='Mid' else ('GainDb','FrequencyHz'))]
    if eq_controls!=list(range(eq_controls[0],eq_controls[0]+len(eq_controls))):
        raise ValueError('EQ band controls must be consecutive in Low, Mid, High order')
    lines.append(f'inline constexpr int kFirstEQBandControl={eq_controls[0]};')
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
        14:'gain',16:'pan',17:'ti2TransposeRaw',18:'tiModulation.portamento',19:'unisonDetuneCents',20:'unisonStereoSpread',21:'tiModulation.unisonLfoPhase',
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
        84:'effects.delayColor',85:'effects.characterAmount',86:'effects.characterTuneHz',87:'effects.drive',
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
              'cutoff2Hz','resonance2Q','filterCutoffLink','filter1.graph.offset','filter1Mode','filter2Mode']
    overview += [f'{prefix}.{stage}' for prefix in ('amplitude','filterEnvelope')
                 for stage in ('attack','decay','sustain','release')]
    overview += ['ti2Amplitude3','filterEnvelopeSlope']
    overview += [identity for osc in range(3) for identity in (f'source{osc}.algorithm',f'wavetable{osc}.id')]
    overview.append('oscillator3Mode')
    lines.append(f'inline constexpr std::array<int,{len(overview)}> kMainOverviewParameters{{'+
                 ','.join(str(byid[key]) for key in overview)+'};')
    for key,identity in [('ExpandedFX','effects.expanded'),('DelayMode','effects.delayMode'),
                         ('DelaySync','effects.delaySync'),('ReverbMode','effects.reverbMode'),
                         ('MainFilter2QLink','ui.filter2.cutoffOrOffset')]:
        lines.append(f'inline constexpr int kTI{key}Index={byid[identity]};')
    switched_modes=','.join('{'+f'{byid["effects."+mode]},{byid["effects."+enabled]}'+'}'
                            for mode,enabled in mpc_effects.SWITCHED_MODES.items())
    lines.append('struct SwitchedEffectMode { int mode, enabled; };')
    lines.append(f'inline constexpr std::array<SwitchedEffectMode,{len(mpc_effects.SWITCHED_MODES)}> '
                 'kSwitchedEffectModes{{'+switched_modes+'}};')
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
    q_link_routes=list(native_q_link_routes())
    lines.append('struct SharedKnobMode { int target,caption; const char* name=nullptr; };')
    lines.append('struct SharedKnobBinding { int knob,caption,readout,selector,shape,wave,pulseCaption; std::array<SharedKnobMode,8> modes; int requireZero=-1,inactiveMode=-1; };')
    lines.append(f'inline constexpr std::array<SharedKnobBinding,{len(knob_routes)+len(q_link_routes)}> kSharedKnobs{{{{')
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
    for identity,selector,region,targets,require_zero,inactive_mode in q_link_routes:
        modes=[f'{{{byid[target[0]]},0,{json.dumps(target[1])}}}' if target else '{-1,0}' for target in targets]
        modes+=['{-1,0}']*(8-len(modes))
        wave=byid[region.replace('pulseRegion','waveOrWidth')] if region else -1
        shape=byid[region.replace('pulseRegion','shape')] if region else -1
        lines.append(f'    {{{byid[identity]},-1,-1,{byid[selector]},{shape},{wave},0,{{{{'+','.join(modes)+
                     f'}}}},{byid[require_zero] if require_zero else -1},{inactive_mode}}},')
    lines.append('}};')
    choice_opens=[-1 if p.get('hostHidden') else byid.get('ui.choice.'+p['id']+'.open',-1) for p in parameters]
    lines.append('inline constexpr std::array<int,kParamCount> kChoiceOpenForParameter{'+','.join(map(str,choice_opens))+'};')
    choice_panels=[]
    choice_value_arrays={}
    stable_titles=[]
    # Saved popup titles use their original one-based numbering. Live picker
    # rows can still use a dense index because they are rebuilt on open.
    panels_for_title=[-1]
    choice_controls=[-1]*len(parameters)
    modulation_groups=[]
    for index,parameter in enumerate(parameters):
        prefix='ui.choice.'+parameter['id']
        if parameter.get('retiredChoiceTarget') or (parameter.get('hostHidden') and prefix+'.cursor' in byid):
            panels_for_title.append(-1)
            continue
        if prefix+'.cursor' not in byid:continue
        options=parameter.get('menuChoices',parameter.get('choices',['Off','On'] if parameter['kind']=='bool' else []))
        binding=[index,*[byid[prefix+'.'+suffix] for suffix in ('open','page','cursor','confirm')],len(options),parameter.get('menuValueCount',len(options))]
        stable_titles.append(len(panels_for_title))
        panels_for_title.append(len(choice_panels))
        for control in binding[1:5]:choice_controls[control]=len(choice_panels)
        values=''
        if menu_values:=parameter.get('menuValues'):
            key=tuple(menu_values)
            array=choice_value_arrays.setdefault(key,f'kChoiceMenuValues{len(choice_value_arrays)}')
            values=f',{array}.data()'
            if parameter['id'].removeprefix('effects.') in mpc_effects.SWITCHED_MODES:
                values+=',0'
        choice_panels.append('{'+','.join(map(str,binding))+values+'}')
        ti_route=re.fullmatch(r'ui\.tiMatrix\.\d+\.(source|dest[0-2])',parameter['id'])
        modulation_groups.append((0 if ti_route[1]=='source' else 1) if ti_route else -1)
    if len(panels_for_title)>256:
        raise ValueError('Saved picker titles exceed the shared title parameter range')
    lines.append(f'constexpr int kChoicePanelPageSize={PAGE_SIZE};')
    for field in ('open','cursor','confirm','command','page','title','count'):
        lines.append(f'constexpr int kSharedChoice{field.title()}={byid["ui.choice.shared."+field]};')
    lines.append(f'constexpr int kMatrixNativeView={byid["ui.matrix.native"]};')
    lines.append(f'constexpr int kMatrixModeIndex={byid["matrixMode"]};')
    lines.append(f'constexpr int kPortableFixedLfoIndex={byid["tiModulation.portableFixedLfo"]};')
    lines.append('inline constexpr std::array<int,16> kMatrixQLinks{'+
                 ','.join(str(byid[f'ui.matrix.qlink{link}']) for link in range(16))+'};')
    keys=[f'ui.tiMatrix.{slot}.{field}' for slot in reversed(range(4))
          for field in ('source','amount0','amount1','amount2')]
    lines.append('inline constexpr std::array<int,16> kMatrixQLinkTargets{'+
                 ','.join(str(byid[key]) for key in keys)+'};')

    lines.append('inline constexpr std::array<int,kChoicePanelPageSize> kSharedChoiceRows{'+
                 ','.join(str(byid[f'ui.choice.shared.row{row}']) for row in range(PAGE_SIZE))+'};')
    for values,name in choice_value_arrays.items():
        lines.append(f'inline constexpr std::array<int,{len(values)}> {name}{{'+','.join(map(str,values))+'};')
    lines.append('struct ChoicePanelBinding { int target,open,page,cursor,confirm,count,valueCount; '
                 'const int* menuValues=nullptr; int missingCursor=-1; };')
    lines.append(f'inline constexpr std::array<ChoicePanelBinding,{len(choice_panels)}> kChoicePanelBindings{{{{'+','.join(choice_panels)+'}};')
    lines.append('inline constexpr std::array<int,kChoicePanelBindings.size()> kChoicePanelStableTitles{'+','.join(map(str,stable_titles))+'};')
    lines.append(f'inline constexpr std::array<int,{len(panels_for_title)}> kChoicePanelsForStableTitle{{'+','.join(map(str,panels_for_title))+'};')
    lines.append('inline constexpr std::array<int,kParamCount> kChoicePanelForControl{'+','.join(map(str,choice_controls))+'};')
    lines.append('struct ChoiceControls { int cursor,page; };')
    shared_keys=('ui.tiMatrix.shared.source','ui.tiMatrix.shared.destination')
    shared=','.join('{'+','.join(str(byid[f'{key}.{part}']) for part in ('cursor','page'))+'}' for key in shared_keys)
    lines.append(f'inline constexpr std::array<ChoiceControls,{len(shared_keys)}> kMatrixChoiceControls{{{{'+shared+'}};')
    lines.append('constexpr int kTIMatrixSourceChoiceGroup=0, kTIMatrixDestinationChoiceGroup=1;')
    for field in ("Command","Pending"):
        lines.append(f'constexpr int kTIMatrixClear{field}={byid["ui.tiMatrix.clear"+field]};')
    lines.append(f'constexpr int kTIMatrixOptionPick={byid["ui.tiMatrix.shared.pick"]};')
    lines.append('inline constexpr std::array<int,kChoicePanelPageSize> kTIMatrixOptionRows{'+
                 ','.join(str(byid[f'ui.tiMatrix.shared.row{row}']) for row in range(PAGE_SIZE))+'};')
    lines.append('inline constexpr std::array<int,kChoicePanelBindings.size()> kMatrixChoiceGroup{'+','.join(map(str,modulation_groups))+'};')
    matrix=[i for i,p in enumerate(parameters) if NATIVE_MATRIX_FIELD.fullmatch(p['id'])]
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
    lines.append('inline constexpr std::array<int,3> kSoftKnobNameEditors{'+
                 ','.join(str(byid[f'ui.softKnob.name{slot}']) for slot in range(3))+'};')
    for field in ('Command', 'Draft'):
        lines.append(f'constexpr int kSoftKnobName{field}Index={byid["ui.softKnob.name"+field]};')
    lines.append(f'constexpr int kSettingsViewIndex={byid[mpc_settings_view.IDENTITY]};')
    prefix='ui.presetCategories.'
    for field in ('command','mode','draft','status'):
        lines.append(f'constexpr int kPresetCategoryEditor{field.title()}={byid[prefix+field]};')
    for field,constant in [('cursor','Cursor'),('scroll','Scroll'),('selectionRow','SelectionRow'),
                           ('confirm','Confirm'),('count','Count')]:
        lines.append(f'constexpr int kPresetCategoryEditor{constant}={byid[prefix+field]};')
    for field,count in (('slot',2),('row',7)):
        indices=','.join(str(byid[f'{prefix}{field}{i}']) for i in range(count))
        lines.append(f'inline constexpr std::array<int,{count}> kPresetCategoryEditor{field.title()}s{{{indices}}};')
    prefix='ui.softDestinationPicker.'
    for field,constant in [('command','Command'),('mode','Mode'),('searchText','SearchText'),('scroll','Scroll'),
                           ('cursor','Cursor'),('confirm','Confirm'),('count','Count')]:
        lines.append(f'constexpr int kSoftDestinationPicker{constant}={byid[prefix+field]};')
    rows=','.join(str(byid[f'{prefix}row{row}']) for row in range(7))
    lines.append(f'inline constexpr std::array<int,7> kSoftDestinationPickerRows{{{rows}}};')
    lines.append('inline constexpr std::array<std::array<int,11>,3> kSoftKnobNameWords{{')
    for slot in range(3):
        lines.append('    {{'+','.join(str(byid[f'ui.softKnob.customName.{slot}.{word}']) for word in range(11))+'}},')
    lines.append('}};')
    lines.append(f'constexpr int kTIRawMatrixEnabledIndex={byid["tiModulation.enabled"]};')
    lines.append('struct TIRawMatrixSlot { int source; std::array<int,3> destinations,amounts; };')
    lines.append('inline constexpr std::array<TIRawMatrixSlot,6> kTIRawMatrixSlots{{')
    for slot in range(6):
        prefix=f'tiModulation.slot{slot}.'
        destinations=','.join(str(byid[prefix+f'destination{leg}']) for leg in range(3))
        amounts=','.join(str(byid[prefix+f'amount{leg}']) for leg in range(3))
        lines.append(f'    {{{byid[prefix+"source"]},{{{{{destinations}}}}},{{{{{amounts}}}}}}},')
    lines.append('}};')
    lines.append('inline constexpr std::array<TIRawMatrixSlot,6> kTIOriginalMatrixSlots{{')
    for source,targets in ((192,(193,346,348)),(195,(196,198,350)),(200,(201,203,205)),
                           (231,(232,352,354)),(234,(235,356,358)),(237,(238,360,362))):
        destinations=','.join(str(byid[f'ti2OriginalRaw{ordinal}']) for ordinal in targets)
        amounts=','.join(str(byid[f'ti2OriginalRaw{ordinal+1}']) for ordinal in targets)
        lines.append(f'    {{{byid[f"ti2OriginalRaw{source}"]},{{{{{destinations}}}}},{{{{{amounts}}}}}}},')
    lines.append('}};')
    for name, options in TI_MATRIX_CHOICES.items():
        lines.append(f'inline constexpr std::array<unsigned,{len(options)}> kTIMatrix{name.title()}Codes{{'+
                     ','.join(str(code) for code,_ in options)+'};')
    if 'browser.category' in byid:
        for key,cpp in [('category','Category'),('page','Page'),('previous','Previous'),('next','Next'),('current','Current'),('count','Count'),('status','Status'),('scroll','Scroll'),('searchCommand','SearchCommand'),('searchText','SearchText'),('categories','Categories'),('categoryCommand','CategoryCommand'),('categorySummary','CategorySummary')]:
            lines.append(f'constexpr int kBrowser{cpp}Index={byid["browser."+key]};')
        lines.append('inline constexpr std::array<int,21> kBrowserRows{'+','.join(str(byid[f'browser.row.{i}']) for i in range(21))+'};')
        lines.append('inline constexpr std::array<int,7> kBrowserRowCategories{'+','.join(str(byid[f'visual.browserRowCategory.{i}']) for i in range(7))+'};')
        lines.append(f'constexpr int kBrowserCurrentCategoriesIndex={byid[BROWSER_CURRENT_CATEGORIES]};')
        lines.append(f'constexpr int kBrowserFavoritesFilterIndex={byid["browser.favoritesFilter"]};')
        lines.append(f'constexpr int kBrowserFavoriteIndex={byid["visual.browserFavorite"]};')
        for field in ('Cursor','Scroll','Confirm','Select'):
            lines.append(f'constexpr int kBrowserCategory{field}Index={byid["ui.presets.category"+field]};')
        lines.append(f'constexpr int kBrowserCategoryCursorRowIndex={byid["visual.browserCategoryCursorRow"]};')
        for suffix,field in [('Row','Rows'),('Checked','CheckedRows')]:
            rows=','.join(str(byid[f'visual.browserCategory{suffix}.{row}']) for row in range(7))
            lines.append(f'inline constexpr std::array<int,7> kBrowserCategory{field}{{{rows}}};')
        retained=range(len(BROWSER_CATEGORY_PICKER),24)
        slots=','.join(str(byid[f'visual.browserCategorySelected.{slot}']) for slot in retained)
        lines.append(f'inline constexpr std::array<int,{len(retained)}> kLegacyBrowserCategorySelected{{{slots}}};')
        for identity,constant in [('browser.cursor','Cursor'),('browser.confirm','Confirm'),
                                  ('browser.drag','Drag'),('visual.browserSelectionRow','SelectionRow')]:
            lines.append(f'constexpr int kBrowser{constant}Index={byid[identity]};')
        lines.append('inline constexpr std::array<int,7> kBrowserSelectRows{'+
                     ','.join(str(byid[f'browser.select.{row}']) for row in range(7))+'};')
        lines.append('inline constexpr std::array<int,21> kBrowserLoads{'+','.join(str(byid[f'browser.load.{i}']) for i in range(21))+'};')
        lines.append(f'constexpr int kBrowserCommandIndex={byid["browser.command"]};')
        lines.append(f'constexpr int kBrowserSearchOpenIndex={byid["ui.presets.searchOpen"]};')
        lines.append(f'constexpr int kBrowserCategoriesOpenIndex={byid["ui.presets.categoriesOpen"]};')
    lines+=['constexpr int kArpPatternIndex='+str(byid['arpeggiator.pattern'])+';',
            'inline constexpr std::array<int,96> kArpStepParameters{'+','.join(str(byid[f'arpStep{i}.{field}']) for i in range(32) for field in ['length','velocity','enabled'])+'};',
            'inline constexpr std::array<int,32> kArpVelocityKnobParameters{'+','.join(str(byid[f'ui.arp.velocity.{i}']) for i in range(32))+'};']
    (PROJECT/'src/Parameters.hpp').write_text('\n'.join(lines)+'\n')


def add_filter_envelope_amount_controls(parameters):
    ids={parameter['id'] for parameter in parameters}
    for number,identity in enumerate(FILTER_ENVELOPE_AMOUNT_CONTROLS,1):
        if identity not in ids:
            parameters.append(dict(id=identity,name=f'Filter {number} Env Amount (Bipolar)',kind='float',
                                   min=-8,max=8,default=0,scale=1,unit='oct',readonly=True,ui_control=True))


def configure_native_mpc_aliases(parameters, previous_aliases):
    """Release unused native handles without shifting any surviving alias."""
    unused_preview={graphics.native_filter_preview_key(bank,channel,point)
                    for bank in range(2) for channel in range(2)
                    for point in graphics.NATIVE_FILTER_PREVIEW_PARAMETER_POINTS
                    if point not in graphics.NATIVE_FILTER_PREVIEW_POINTS}
    for parameter in parameters:
        identity=parameter['id']
        # Native oscillator tabs bind to actual sound controls. These older
        # normalized dials/captions/readouts remain available to the legacy UI.
        if (re.fullmatch(r'ui\.osc[123]\.knob\.\d+(\.(caption|readout))?',identity)
                or identity in unused_preview):
            parameter['nativeMpcAliasRequired']=False
        if identity.startswith('ui.softKnob.customName.'):
            parameter.update(hostHidden=True,nativeStorageOnly=True)
        parameter.pop('nativeMpcAlias',None)
        if identity in previous_aliases:
            parameter['nativeMpcAlias']=previous_aliases[identity]
    aliases=graphics.native_mpc_parameter_aliases(parameters)
    for index,parameter in enumerate(parameters):
        parameter.pop('nativeMpcAlias',None)
        if index in aliases:parameter['nativeMpcAlias']=aliases[index]


def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('fields',type=Path);args=ap.parse_args()
    fields=json.loads(args.fields.read_text());schema=PROJECT/'parameters.json'
    native_source_labels=next(f['choices'].split('|') for f in fields if f['field']=='matrix0.source')
    native_destination=next(f for f in fields if f['field']=='matrix0.target0.destination')
    native_destination_labels=native_destination['choices'].split('|')
    native_destination_values=native_destination['menuValues']
    if schema.exists():parameters=json.loads(schema.read_text())
    else:
        parameters=[descriptor(next(f for f in fields if f['field']=='gain'))]
        for name,default in [('Brightness',50),('Resonance',50),('Movement',50),('Character',0),('Attack',50),('Release',50),('Space',0),('Width',100)]:
            parameters.append(dict(id='macro.'+name.lower(),name=name,kind='float',min=0,max=100,default=default,scale=1,unit='%'))
    previous_aliases={parameters[index]['id']:slot for index,slot in
                      graphics.native_mpc_parameter_aliases(parameters).items()}
    retire_flat_modulation(parameters)
    add_filter_envelope_amount_controls(parameters)
    present={p.get('field') for p in parameters}
    for field in fields:
        if field['field'] not in present:parameters.append(descriptor(field))
    preset_source=ROOT/'build/mpc-presets.json'
    if preset_source.exists():
        presets=json.loads(preset_source.read_text())
        names=['Uncategorized','Lead','Bass','Pad','Decay','Pluck','Acid','Classic','Arpeggiator','Effects','Drums','Percussion','Input','Vocoder','Favourite 1','Favourite 2','Favourite 3','Organ','Piano','String','FM','Digital','Atomizer']
        categories=[dict(name='All',programs=list(range(len(presets)))),dict(name='User',programs=[])]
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
        if parameter['id']=='filterSlopeOverrides':
            parameter.update(readonly=True,hostHidden=True,nativeStorageOnly=True,max=3)
        if parameter['id'].startswith(('ti2Original','effects.ti2Distortion')) or parameter['id'] in (
                               'ti2ControlSmoothMode','ti2PatchVolumeControls','ti2PatchVolumeRaw'):
            # Imported DSP state needs storage, but no MPC control or native skin alias.
            parameter.update(hostHidden=True,nativeStorageOnly=True)
        # Preserve these IDs, native fields and saved values, but do not offer
        # a second clock or automate a switch away from the host clock.
        if parameter['id'] in ('arpeggiator.tempoSync','arpeggiator.tempo'):
            parameter['readonly']=True
            parameter['name']=('Arp Sync (legacy)' if parameter['id'].endswith('tempoSync')
                               else 'Arp BPM (legacy)')
        if parameter.get('field','').startswith('effects.'):
            extended=extended_effect_descriptor(next(f for f in fields if f['field']==parameter['field']))
            if extended:parameter.update(extended)
        key=parameter['id']
        if (key in mpc_filter_panels.LEGACY_FIELDS or
            (key.startswith('ui.choice.') and key.removeprefix('ui.choice.').rsplit('.',1)[0] in mpc_filter_panels.LEGACY_FIELDS)):
            parameter.update(readonly=True,hostHidden=True,reserveHostSlot=True)
        if key.startswith('macro.'):
            parameter.update(readonly=True,hostHidden=True,reserveHostSlot=True)
        if re.fullmatch(r'wavetable[0-2]\.interpolate',key):
            # Portable wavetable playback still reads this saved fallback flag.
            parameter.update(readonly=True,hostHidden=True,reserveHostSlot=True)
        if re.fullmatch(r'ui\.choice\.wavetable[0-2]\.interpolate\.(open|page|cursor|confirm)',key):
            parameter['hostHidden']=True
        if key.startswith('browser.'):
            parameter['readonly']=True
            if key=='browser.category':parameter['ui_control']=True
        if key.startswith('arpStep'):
            # The step editor writes these patch fields through the skin.
            parameter.update(readonly=True,ui_control=True)
        if NATIVE_MATRIX_FIELD.fullmatch(key):
            parameter.update(readonly=True,reserveHostSlot=True)
            group=matrix_choice_group(key)
            if group:parameter['ui_control']=True
            if group=='source':parameter['choices']=native_source_labels
            elif group=='matrixDestination':
                parameter.update(choices=native_destination_labels,
                                 menuChoices=[native_destination_labels[v] for v in native_destination_values],
                                 menuValues=native_destination_values,menuValueCount=len(native_destination_labels))
        if key=='keyMode':parameter.update(name='Key Mode / Legato')
        if key=='tiModulation.portamento':parameter.update(readonly=False,menuChoices=['Off']+[str(n) for n in range(1,128)])
        if key=='tiModulation.unisonLfoPhase':
            parameter.update(name='Osc Unison LFO Phase',readonly=False,menuChoices=[str(n-64) for n in range(128)])
        if key in ('tiModulation.noiseColor','tiModulation.punch','tiModulation.filterFmDepth'):parameter['readonly']=False
        if key=='tiModulation.classicFmSource':
            parameter.update(ui_control=True,
                             menuChoices=['Pos Triangle','Triangle','Wave','Noise','In L','In L+R','In R'])
        if key in ('tiModulation.bendUp','tiModulation.bendDown'):
            parameter.update(name='Bend Up' if key.endswith('Up') else 'Bend Down',readonly=False)
        if key=='tiModulation.benderScale':
            parameter.update(name='Bender Scale',kind='choice',max=1,choices=['Linear','Exponential'],readonly=True)
        if key=='gain':parameter['name']='Patch'
        if key in ('pulseWidth','pulseWidth2'):parameter.update(min=0,max=100)
        if key in ('classic0.keyFollow','classic1.keyFollow'):parameter.update(min=-64,max=64,default=32,scale=1/32,unit='',skew=2.409420839653209)
        if key in ('filter1Mode','filter2Mode'):
            labels=['LP12','LP24','HP12','HP24','Bandpass','Notch','Bypass']
            if key=='filter1Mode':
                labels.extend(f'Analog {n} Pole' for n in range(1,5))
            parameter.update(choices=labels,max=len(labels)-1)
            for override in ('menuChoices','menuValues','menuValueCount'):
                parameter.pop(override,None)
        if key=='filterRouting':
            labels=['Serial 4','Parallel 4','Serial 6','Split Mode']
            order=[0,2,1,3]
            parameter.update(choices=labels,max=3,menuChoices=[labels[v] for v in order],
                             menuValues=order,menuValueCount=len(labels))
        if key=='filterBalance':
            parameter['unit']=''
        if key in ('filter1EnvelopePositive','filter2EnvelopePositive'):parameter['menuChoices']=['Negative','Positive']
        if key=='filterSaturation':parameter['menuChoices']=['Off','Light','Soft','Middle','Hard','Digital','Wave Shaper','Rectifier','Bit Reducer','Rate Reducer','Rate+Follow','Low Pass','Low+Follow','High Pass','High+Follow']
        if key in ENVELOPE_SLOPES.values():
            parameter['menuChoices']=[f'Fall {64-n}' for n in range(64)]+['Hold']+[f'Rise {n-64}' for n in range(65,128)]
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
    if 'oscillator3Mode' not in existing:
        parameters.append(dict(id='oscillator3Mode',name='Osc 3 Mode',kind='choice',
                               min=0,max=2,default=0,scale=1,unit='',choices=['Off','Slave','Classic'],
                               readonly=True,ui_control=True))
    else:
        next(p for p in parameters if p['id']=='oscillator3Mode')['default']=0
    ui_specs=[]
    for parameter in parameters:
        if parameter['id'] in ('ui.voice.mono','tiModulation.benderScale',
                               'effects.eqLowEnabled','effects.eqMidEnabled','effects.eqHighEnabled',
                               *ENVELOPE_SLOPES.values()):
            continue  # Direct controls do not need a choice panel.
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
        if parameter['id']=='ui.filter.settings':
            parameter.update(default=1,menuChoices=list(mpc_filter_panels.SETTINGS_LABELS))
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
        parameters.append(dict(id='source1.wavetable.fmMode',name=SOURCE_FILTER_NAMES['source1.wavetable.fmMode'],kind='choice',min=0,max=1,default=0,choices=['Frequency','Phase'],scale=1,unit='',readonly=True,ui_control=True))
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
            if identity in existing:
                if suffix=='cursor' and (matrix_choice_group(parameter['id']) or
                                        parameter['id'] in ('filter1Mode','filter2Mode','filterRouting') or
                                        parameter['id'].removeprefix('effects.') in mpc_effects.SWITCHED_MODES):
                    cursor=next(p for p in parameters if p['id']==identity)
                    cursor.update(choices=options.copy(),max=len(options)-1)
                    if parameter['id'] in ('filter1Mode','filter2Mode'):
                        cursor['name']=parameter['name']
                continue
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
    # The shared popup's existing transient handle also selects the matrix
    # list or its keyboard. No new automation, aliases or project records.
    picker=[('open','int',3),('cursor','int',127),('confirm','bool',1),
            ('command','int',13),('page','int',13),('title','int',255),('count','int',PAGE_SIZE)]
    picker.extend((f'row{row}','int',65535) for row in range(PAGE_SIZE))
    picker_detents={'open':['Closed','Options','Matrix list','Matrix search'],
                    'count':[str(count) for count in range(PAGE_SIZE+1)]}
    shared_parameters={p['id']:p for p in parameters if p['id'].startswith('ui.choice.shared.')}
    for suffix,kind,maximum in picker:
        identity=f'ui.choice.shared.{suffix}'
        parameter=shared_parameters.get(identity)
        if parameter is None:
            parameter=dict(id=identity,name=f'Choice Picker {suffix}',kind=kind,
                           min=0,max=maximum,default=0,scale=1,unit='',readonly=True)
            parameters.append(parameter)
        elif suffix=='open':
            parameter.update(kind=kind,max=maximum)
        if suffix in picker_detents:
            parameter['menuChoices']=picker_detents[suffix]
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
            ('visual.settings.health','Engine Health','int',0,3,0,''),
            ('visual.settings.voiceLimit','Voice Limit','int',0,16,1,''),
            ('visual.settings.voiceSteal','Voice Steal','bool',0,1,0,''),
            ('visual.settings.activeVoices','Active Voices','int',0,64*513+512,0,''),
            ('visual.settings.noteAllocation','Note Allocation','int',0,2,0,''),
            ('visual.settings.audioIssue','Audio Engine Status','int',0,3,0,'')]:
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=name,kind=kind,min=minimum,max=maximum,
                                   default=default,scale=1,unit=unit,readonly=True))
    next(p for p in parameters if p['id']=='visual.patchNoteLimit')['max']=64
    next(p for p in parameters if p['id']=='visual.settings.voiceLimit')['max']=16
    # Keep the old choice, including its encoding, for project chunk migration.
    if not any(p['id']=='project.engineWorkers' for p in parameters):
        parameters.append(dict(id='project.engineWorkers',name='Engine Workers',kind='int',
                               min=1,max=4,default=2,scale=1,unit='',readonly=True))
    if not any(p['id']=='visual.settings.missedCallbacks' for p in parameters):
        parameters.append(dict(id='visual.settings.missedCallbacks',name='Missed Callbacks',kind='int',
                               min=0,max=16777215,default=0,scale=1,unit='',readonly=True))
    add_soft_knob_settings_parameters(parameters)
    existing={parameter['id'] for parameter in parameters}
    for identity,*_ in native_q_link_routes():
        if identity not in existing:
            parameters.append(dict(id=identity,name='Editor '+identity[3:],kind='float',min=0,max=1,
                                   default=0,scale=1,unit='',readonly=True))
    graph_keys=set(graphics.bank_keys(0)+graphics.bank_keys(1))
    for parameter in parameters:
        identity=parameter['id']
        if identity in graph_keys:parameter['default']=(32*64+32)/4095
        envelope_host_metadata(parameter,{field['field']:field['default'] for field in fields})
        if identity in SOURCE_FILTER_NAMES:parameter['name']=SOURCE_FILTER_NAMES[identity]
        # The parameter list can use group prefixes while the editor retains its own labels.
        host_name=(LFO_CONTROL_NAMES.get(identity) or fx_parameter_name(identity)
                   or arp_parameter_name(identity,parameter['name']))
        if identity=='pan':
            host_name='Patch Pan'
        if host_name and host_name!=parameter['name']:parameter['hostName']=host_name
    # A fixed browser surface, independent of catalogue size. Reuse the existing
    # row readbacks/load actions; never add a parameter per preset or keyboard key.
    for identity,name,kind,maximum in [('browser.scroll','Preset Scroll','float',1),
            ('browser.searchCommand','Preset Search Key','int',127),
            ('browser.searchText','Preset Search Text','int',1048575),
            ('ui.presets.searchOpen','Preset Search Keyboard','bool',1),
            ('browser.categories','Preset Categories','int',16777215),
            ('browser.categoryCommand','Preset Category Toggle','int',26),
            ('browser.categorySummary','Selected Categories','int',16777215),
            ('ui.presets.categoriesOpen','Preset Category Picker','bool',1)]:
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=name,kind=kind,min=0,max=maximum,
                                   default=0,scale=1,unit='',readonly=True))
    existing={p['id'] for p in parameters}
    for row in range(7):
        identity=f'visual.browserRowCategory.{row}'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'Preset Row {row+1} Categories',kind='float',
                                   min=0,max=8192,default=0,scale=1,unit='',readonly=True))
    # Category 26 is Favorites. Command values are momentary and never applied from saved state.
    next(p for p in parameters if p['id']=='browser.categoryCommand')['max']=26
    for identity,name in [('browser.favoritesFilter','Favorites Filter'),
                          ('visual.browserFavorite','Active Preset Favorite')]:
        if identity not in existing:
            parameters.append(dict(id=identity,name=name,kind='bool',min=0,max=1,
                                   default=0,scale=1,unit='',readonly=True))
    add_browser_category_picker(parameters)
    for identity,name,kind,maximum in [
            ('browser.cursor','Preset Cursor','int',8191),
            ('browser.confirm','Confirm Preset','bool',1),
            ('browser.drag','Drag Preset List','float',1),
            ('visual.browserSelectionRow','Highlighted Preset Row','int',7),
            *((f'browser.select.{row}',f'Select Preset Row {row+1}','bool',1) for row in range(7))]:
        if identity not in existing:
            parameters.append(dict(id=identity,name=name,kind=kind,min=0,max=maximum,
                                   default=0,scale=1,unit='',readonly=True))
    next(p for p in parameters if p['id']=='browser.drag')['default']=0.5
    # The shared rename keyboard takes one command and one live draft regardless
    # of key count or the number of name fields. Keep both after existing IDs.
    for identity,name,maximum in [
            ('ui.softKnob.nameCommand','Soft Knob Name Key',127),
            ('ui.softKnob.nameDraft','Soft Knob Name Draft',1048575)]:
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=name,kind='int',min=0,max=maximum,
                                   default=0,scale=1,unit='',readonly=True))
    # Virtualize the category library. No individual category or preset
    # consumes an MPC slot.
    prefix='ui.presetCategories.'
    for field,name,maximum in [
            ('command','Preset Category Editor Key',127),('mode','Preset Category Editor Mode',6),
            ('draft','New Preset Category Name',1048575),('status','Preset Category Editor Status',1048575),
            *((f'slot{i}',f'Preset Category {i+1}',1048575) for i in range(2)),
            *((f'row{i}',f'Preset Category Option {i+1}',1048575) for i in range(7))]:
        if not any(p['id']==prefix+field for p in parameters):
            parameters.append(dict(id=prefix+field,name=name,kind='int',min=0,max=maximum,
                                   default=0,scale=1,unit='',readonly=True))
    # One page of destination rows and one keyboard, shared by all three
    # Soft Knobs. Their original 7-bit assignments still own the sound.
    prefix='ui.softDestinationPicker.'
    for field,name,kind,maximum,default in [
            ('command','Soft Knob Destination Picker Key','int',127,0),
            ('searchText','Soft Knob Destination Search','int',1048575,0),
            ('scroll','Soft Knob Destination Scroll','float',1,1),
            *((f'row{i}',f'Soft Knob Destination Result {i+1}','int',256,0) for i in range(7)),
            ('mode','Soft Knob Destination Picker Mode','int',2,0)]:
        if not any(p['id']==prefix+field for p in parameters):
            parameters.append(dict(id=prefix+field,name=name,kind=kind,min=0,max=maximum,
                                   default=default,scale=1,unit='',readonly=True))
    for parameter in parameters:
        identity=parameter['id']
        if (identity in ('matrixMode','ui.matrix.native') or NATIVE_MATRIX_FIELD.fullmatch(identity)
            or identity.startswith(('ui.modulation.source.','ui.modulation.matrixDestination.'))
            or (identity.startswith('ui.choice.') and
                NATIVE_MATRIX_FIELD.fullmatch(identity.removeprefix('ui.choice.').rsplit('.',1)[0]))):
            # Preserve existing IDs and state encoding for older chunks.
            parameter.update(readonly=True,hostHidden=True,reserveHostSlot=True)
    for parameter in parameters:
        if parameter['id'] in graphics.EQ_REPLACED_TABLE_HANDLES:
            parameter.update(hostHidden=True)
        if parameter['id'] in mpc_effects.LEGACY_INSERT_BYPASS_KEYS:
            parameter.update(readonly=True,hostHidden=True,reserveHostSlot=True)
    existing={p['id'] for p in parameters}
    for point in range(graphics.EQ_RESPONSE_POINTS):
        identity=f'visual.eq.{point}'
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'EQ Response {point+1}',kind='float',min=0,max=1,
                                   default=.5,scale=1,unit='',readonly=True))
    if mpc_settings_view.IDENTITY not in existing:
        choices=list(mpc_settings_view.VIEWS)
        parameters.append(dict(id=mpc_settings_view.IDENTITY,name='Settings View',kind='choice',
                               min=0,max=len(choices)-1,default=0,scale=1,unit='',readonly=True,
                               choices=choices))
    for channel,default in enumerate((0,6)):
        identity=f'visual.filter{channel}.response'
        if identity not in existing:
            choices=list(mpc_filter_panels.RESPONSE_SLOPES)
            parameters.append(dict(id=identity,name=f'Filter {channel+1} Effective Slope',kind='choice',
                                   min=0,max=len(choices)-1,default=default,scale=1,unit='',
                                   readonly=True,choices=choices))
    for field,name,kind,maximum in [('cursor','Category Edit Cursor','int',46),
            ('scroll','Category Edit Scroll','float',1),('selectionRow','Category Edit Highlight','int',7),
            ('confirm','Confirm Preset Category','bool',1),('count','Category Edit Count','int',47)]:
        identity='ui.presetCategories.'+field
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=name,kind=kind,min=0,max=maximum,
                                   default=0,scale=1,unit='',readonly=True))
    for field,name,kind,maximum in [('cursor','Soft Knob Destination Cursor','int',127),
            ('confirm','Confirm Soft Knob Destination','bool',1),('count','Soft Knob Destination Count','int',128)]:
        identity='ui.softDestinationPicker.'+field
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=name,kind=kind,min=0,max=maximum,
                                   default=0,scale=1,unit='',readonly=True))
    if not any(p['id']==BROWSER_CURRENT_CATEGORIES for p in parameters):
        parameters.append(dict(id=BROWSER_CURRENT_CATEGORIES,name='Current Preset Categories',
                               kind='float',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    for suffix,name,maximum in (
            ('Command','Matrix Clear Command',8),('Pending','Matrix Clear Pending Row',6)):
        identity='ui.tiMatrix.clear'+suffix
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=name,kind='int',min=0,max=maximum,
                                   default=0,scale=1,unit='',readonly=True))
    for prefix in ENVELOPE_SLOPES:
        identity=f'visual.envelope.{prefix}.fade'
        if not any(p['id']==identity for p in parameters):
            parameters.append(dict(id=identity,name=f'{ENVELOPE_PREFIXES[prefix]} Fade Point',
                                   kind='float',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    for segment in range(graphics.EQ_PATH_COUNT):
        identity=graphics.eq_path_key(segment)
        if identity not in existing:
            parameters.append(dict(id=identity,name=f'EQ Curve Segment {segment+1:02d}',
                                   kind='float',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    existing_ids={p['id'] for p in parameters}
    for prefix,view,*_ in ENVELOPE_PLOT_VIEWS:
        for path in ENVELOPE_PLOT_PATHS:
            identity=envelope_plot_key(prefix,view,path)
            if identity not in existing_ids:
                parameters.append(dict(id=identity,name=f'{ENVELOPE_PREFIXES[prefix]} {view.title()} Plot',
                                       kind='float',min=0,max=1,default=0,scale=1,unit='',readonly=True))
    configure_native_mpc_aliases(parameters,previous_aliases)
    schema.write_text(json.dumps(parameters,indent=2)+'\n');generate_header(parameters)
    print(f'{len(fields)} native fields, {len(parameters)} total parameters; every native field bound.')


if __name__=='__main__':main()
