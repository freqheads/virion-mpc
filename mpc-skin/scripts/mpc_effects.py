"""Effect selector metadata; numeric order is the native engine ABI.

Names follow the TI control inventory and recovered delay/reverb catalog.
Topology names do not establish TI DSP or sound equivalence.
"""
import re
from pathlib import Path

# TI2 EQ has seven receiver coordinates; these switches are retained only for
# reading older Virion state. They must neither gate nor edit native EQ.
LEGACY_EQ_BYPASS_KEYS = ('effects.eqEnabled', 'effects.eqLowEnabled',
                         'effects.eqMidEnabled', 'effects.eqHighEnabled')
# These native insert processors also ignore their old software switches.
# Keep only their serialized bits and published host reservations.
LEGACY_INSERT_BYPASS_KEYS = (*LEGACY_EQ_BYPASS_KEYS,
                             'effects.phaserEnabled', 'effects.characterEnabled',
                             'effects.distortionEnabled')

CHOICES={
'chorusType':['Off','Classic','Vintage','Hyper Chorus','Air Chorus','Vibrato','Rotary Speaker'],
'chorusWaveform':['Sine','Triangle','Saw','Square','Sample Hold','Random Glide'],
'delayWaveform':['Sine','Triangle','Saw','Square','Sample Hold','Random Glide'],
'characterType':['Analog Boost','Vintage 1','Vintage 2','Vintage 3','Pad Opener','Lead Enhancer','Bass Enhancer','Stereo Widener','Speaker Cabinet'],
'distortionType':['Off','Light','Soft','Medium','Hard','Digital','Wave Shaper','Rectifier','Bit Reducer Old','Rate Reducer Old','Low Pass','High Pass','Wide','Soft Bounce','Hard Bounce','Sine Fold','Triangle Fold','Sawtooth Fold','Rate Reducer','Bit Reducer','Mint Overdrive','Curry Overdrive','Saffron Overdrive','Onion Overdrive','Pepper Overdrive','Chili Overdrive'],
'filterBankType':['Off','Ring Modulator','Frequency Shifter','Vowel Filter','Comb Filter','1 Pole XFade','2 Pole XFade','4 Pole XFade','6 Pole XFade','LP VariSlope','HP VariSlope','BP VariSlope'],
'delayType':['Classic','Tape Clocked','Tape Free','Tape Doppler'],
'delayMode':['Off','Simple Delay','Ping Pong 2:1','Ping Pong 4:3','Ping Pong 4:1','Ping Pong 8:7']+['Pattern '+x for x in ['1+1','2+1','3+1','4+1','5+1','2+3','2+5','3+2','3+3','3+4','3+5','4+3','4+5','5+2','5+3','5+4','5+5']],
'tapeRatio':['1/4','2/4','3/4','4/4','4/3','4/2','4/1'],
'tapeLeftClock':['1/32','1/16']+[f'{n}/16' for n in range(2,9)],
'tapeRightClock':['1/32','1/16']+[f'{n}/16' for n in range(2,9)],
'reverbMode':['Off','Reverb','Feedback 1','Feedback 2'],
'reverbType':['Ambience','Small Room','Large Room','Hall'],
'phaserStages':[str(n) for n in range(1,7)],
'distortionQuality':[str(n)+'x' for n in range(1,5)],
'atomizerMode':['Off','On']+[str(n) for n in range(2,17)],
}

# These native selector values use zero as a legacy bypass. The editor shows
# the remaining choices at their original ordinals and uses the heading switch.
SWITCHED_MODES={
    'chorusType':'chorusEnabled',
    'distortionType':'distortionEnabled',
    'filterBankType':'filterBankEnabled',
    'delayMode':'delayEnabled',
    'reverbMode':'reverbEnabled',
    'atomizerMode':'atomizerEnabled',
}

FILTER_BANK_CONTROLS=(
    'filterBankMix','filterBankFrequencyHz','filterBankResonanceQ',
    'filterBankShapeL','filterBankShapeR','filterBankSlope',
    'frequencyShiftHz','filterBankStereoPhase','vowelMorph',
    'combNote',
)

# Mix is present in each mode. The shifter uses Shape L/R in the carrier
# path, and the recovered BP VariSlope path uses Shape L for bandwidth.
FILTER_BANK_MODE_CONTROLS={
    1:('filterBankFrequencyHz','filterBankStereoPhase'),
    2:('frequencyShiftHz','filterBankStereoPhase','filterBankShapeL','filterBankShapeR'),
    3:('vowelMorph','filterBankResonanceQ','filterBankStereoPhase'),
    4:('combNote','filterBankResonanceQ'),
    5:('filterBankFrequencyHz','filterBankResonanceQ','filterBankShapeL','filterBankShapeR'),
    6:('filterBankFrequencyHz','filterBankResonanceQ','filterBankShapeL','filterBankShapeR'),
    7:('filterBankFrequencyHz','filterBankResonanceQ','filterBankShapeL','filterBankShapeR'),
    8:('filterBankFrequencyHz','filterBankResonanceQ','filterBankShapeL','filterBankShapeR'),
    9:('filterBankFrequencyHz','filterBankResonanceQ','filterBankSlope'),
    10:('filterBankFrequencyHz','filterBankResonanceQ','filterBankSlope'),
    11:('filterBankFrequencyHz','filterBankResonanceQ','filterBankSlope','filterBankShapeL'),
}


def distortion_mode_controls(mode):
    controls=['drive','distortionMix']
    # Shaper and modern reducer modes may use the portable transfer. Its
    # High Cut, Treble, Tone and Quality are editable on that path.
    if mode in (6,18,19):
        return controls+['distortionHighCutHz','distortionTreble','distortionTone','distortionQuality']
    # The common word graph has independent Treble and High Cut stages.
    if 12<=mode<=17:
        return controls+['distortionHighCutHz','distortionTreble']
    if mode<=7 or mode>=20:
        controls.append('distortionHighCutHz')
    if mode in (20,22,23,24):
        controls.append('distortionTone')
    return controls


def specifications():
    text=(Path(__file__).resolve().parents[2]/'include/virion/extended_effect_fields.hpp').read_text()
    return {name:dict(kind=kind,default=default,low=float(low),high=float(high))
            for kind,name,default,low,high in re.findall(r'X\(([^,]+),\s*(\w+),\s*([^,]+),\s*([^,]+),\s*([^\)]+)\)',text) if name!='name'}

# Each case is a visible panel, selected by the existing native type parameter.
# A tuple occupies one position: tempo sync swaps its two controls in place.
def panel_cases(title, *, separate=False):
    phaser=['phaserStages','phaserMix','phaserRateHz','phaserDepth','phaserFrequencyHz','phaserFeedback','phaserSpread']
    if title=='REVERB':
        keys=['reverbEnabled','reverbMode','reverbMix','reverbSize','reverbDamping','reverbSync',('reverbPredelayMs','reverbBeats'),'reverbColor','reverbFeedback']
        return 'reverbType',{n:keys for n in range(4)}
    if title=='DELAY':
        common=['delayMix','delayFeedback','delayModRateHz','delayModDepthMs','delayWaveform','delayBandwidthHz','delayColor']
        timing=['delaySync',('delaySeconds','delayBeats')]
        return 'delayType',{0:['delayEnabled','delayMode']+timing+common,1:['delayEnabled','tapeLeftClock','tapeRightClock']+common,2:['delayEnabled','tapeRatio']+timing+common,3:['delayEnabled','tapeRatio']+timing+common}
    if title=='CHORUS':
        common=['chorusRateHz','chorusDepthMs','chorusMix','chorusWaveform','chorusDelayMs','chorusFeedback','chorusSecondaryMix']
        return 'chorusType',{n:['chorusEnabled']+(common if n or separate else [])+
                            (['chorusBalance','chorusCrossoverHz'] if n==4 else [])+
                            ([] if separate else phaser) for n in range(7)}
    if title=='PHASER':
        return None,{0:phaser}
    color=['characterType','characterAmount','characterTuneHz']
    if title=='ANALOG COLORIZER':
        return 'characterType',{n:['characterAmount','characterTuneHz'] for n in range(9)}
    if title in ('DISTORTION','DISTORTION & ANALOG COLORATION'):
        if separate:
            return 'distortionType',{n:distortion_mode_controls(max(1,n))
                                     for n in range(len(CHOICES['distortionType']))}
        keys=['drive','distortionMix','distortionHighCutHz',
              'distortionTreble','distortionTone','distortionQuality']
        return 'distortionType',{n:keys+color for n in range(len(CHOICES['distortionType']))}
    if title=='ATOMIZER':
        keys=['atomizerEnabled','atomizerMix','atomizerBeats','atomizerReverse',
              'atomizerFreeze','atomizerTranspose','atomizerGate']
        return 'atomizerMode',{n:keys for n in range(len(CHOICES['atomizerMode']))}
    if title=='FILTER BANK':
        if separate:
            return 'filterBankType',{n:['filterBankEnabled','filterBankMix',
                                       *FILTER_BANK_MODE_CONTROLS[max(1,n)]]
                                     for n in range(len(CHOICES['filterBankType']))}
        keys=['filterBankEnabled',*FILTER_BANK_CONTROLS]
        return 'filterBankType',{n:keys for n in range(len(CHOICES['filterBankType']))}
    if title=='EQ':
        return None,{0:['eqLowGainDb','eqLowFrequencyHz','eqMidGainDb','eqMidFrequencyHz','eqMidQ','eqHighGainDb','eqHighFrequencyHz']}
    raise ValueError('Unknown effect panel: '+title)


def field_gates(key, *, separate=False, mode=None):
    if key.endswith('Enabled'):return []
    if key in ('delaySeconds','delayBeats'):return [('delaySync',[int(key=='delayBeats')],2)]
    if separate and mode==0 and key in ('delayModRateHz','delayModDepthMs','delayWaveform'):
        # Classic rhythm patterns replace the modulated reads with fixed taps.
        return [('delayMode',list(range(6)),len(CHOICES['delayMode']))]
    if key=='reverbFeedback':return [('reverbMode',[2,3],4)]
    if key.startswith('reverb') and key not in ('reverbMode','reverbType'):
        gates=[('reverbSync',[int(key=='reverbBeats')],2)] if key in ('reverbPredelayMs','reverbBeats') else []
        if not separate:gates.append(('reverbMode',[1,2,3],4))
        return gates
    if key in ('characterAmount','characterTuneHz'):return [('characterType',[0,7,8],9)]
    return []


def mode_ranges(values):
    """Split allowed values into disjoint contiguous ranges."""
    ranges=[]
    for value in sorted(set(values)):
        if ranges and value==ranges[-1][-1]+1:
            ranges[-1].append(value)
        else:
            ranges.append([value])
    return ranges


def visibility_handle(key,values,count,byid):
    parameter=f'Parameter {byid["effects."+key]}'
    if len(values)==1:
        return f'IndexedEnabling/{values[0]}/{count}/{parameter}'
    return f'RangedEnabling/{values[0]}/{values[-1]}/{count}/{parameter}'


def visible(slot,params,byid):
    return all(round(params[byid['effects.'+key]]['default']) in values for key,values,_ in slot.get('fx_conditions',[]))
