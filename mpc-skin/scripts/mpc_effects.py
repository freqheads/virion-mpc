"""Effect selector metadata; numeric order is the native engine ABI.

Names follow the TI control inventory and recovered delay/reverb catalog.
Topology names do not establish TI DSP or sound equivalence.
"""
import re
from pathlib import Path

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

def specifications():
    text=(Path(__file__).resolve().parents[2]/'include/virion/extended_effect_fields.hpp').read_text()
    return {name:dict(kind=kind,default=default,low=float(low),high=float(high))
            for kind,name,default,low,high in re.findall(r'X\(([^,]+),\s*(\w+),\s*([^,]+),\s*([^,]+),\s*([^\)]+)\)',text) if name!='name'}

# Each case is a visible panel, selected by the existing native type parameter.
# A tuple occupies one position: tempo sync swaps its two controls in place.
def panel_cases(title):
    phaser=['phaserEnabled','phaserStages','phaserMix','phaserRateHz','phaserDepth','phaserFrequencyHz','phaserFeedback','phaserSpread']
    if title=='REVERB':
        keys=['reverbEnabled','reverbMode','reverbMix','reverbSize','reverbDamping','reverbSync',('reverbPredelayMs','reverbBeats'),'reverbColor','reverbFeedback']
        return 'reverbType',{n:keys for n in range(4)}
    if title=='DELAY':
        common=['delayMix','delayFeedback','delayModRateHz','delayModDepthMs','delayWaveform','delayBandwidthHz','delayColor']
        timing=['delaySync',('delaySeconds','delayBeats')]
        return 'delayType',{0:['delayEnabled','delayMode']+timing+common,1:['delayEnabled','tapeLeftClock','tapeRightClock']+common,2:['delayEnabled','tapeRatio']+timing+common,3:['delayEnabled','tapeRatio']+timing+common}
    if title=='CHORUS':
        common=['chorusRateHz','chorusDepthMs','chorusMix','chorusWaveform','chorusDelayMs','chorusFeedback','chorusSecondaryMix']
        return 'chorusType',{n:['chorusEnabled']+([] if n==0 else common+(['chorusBalance','chorusCrossoverHz'] if n==4 else []))+phaser for n in range(7)}
    if title=='DISTORTION & ANALOG COLORATION':
        color=['characterEnabled','characterType','characterAmount','characterTuneHz']
        drive=['drive','distortionMix','distortionHighCutHz','distortionTreble','distortionTone','distortionQuality']
        return 'distortionType',{n:['distortionEnabled']+(drive if n else [])+color for n in range(26)}
    if title=='ATOMIZER':
        return 'atomizerMode',{n:['atomizerEnabled']+([] if n==0 else ['atomizerMix','atomizerBeats','atomizerReverse','atomizerFreeze','atomizerTranspose','atomizerGate']) for n in range(17)}
    if title=='FILTER BANK':
        cases={0:[],1:['filterBankMix','filterBankFrequencyHz','filterBankStereoPhase'],2:['filterBankMix','frequencyShiftHz','filterBankStereoPhase'],3:['filterBankMix','vowelMorph','filterBankStereoPhase','filterBankResonanceQ'],4:['filterBankMix','combNote','filterBankResonanceQ']}
        for n in range(5,12):cases[n]=['filterBankMix','filterBankFrequencyHz','filterBankResonanceQ']+(['filterBankShapeL','filterBankShapeR'] if n<=8 else ['filterBankSlope'])
        return 'filterBankType',{n:['filterBankEnabled']+keys for n,keys in cases.items()}
    return None,{0:['eqEnabled','eqLowGainDb','eqLowFrequencyHz','eqMidGainDb','eqMidFrequencyHz','eqMidQ','eqHighGainDb','eqHighFrequencyHz']}


def field_gates(key):
    if key.endswith('Enabled'):return []
    if key in ('delaySeconds','delayBeats'):return [('delaySync',[int(key=='delayBeats')],2)]
    if key in ('reverbPredelayMs','reverbBeats'):return [('reverbSync',[int(key=='reverbBeats')],2),('reverbMode',[1,2,3],4)]
    if key=='reverbFeedback':return [('reverbMode',[2,3],4)]
    if key.startswith('reverb') and key not in ('reverbMode','reverbType'):return [('reverbMode',[1,2,3],4)]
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
