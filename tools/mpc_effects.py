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
    text=(Path(__file__).resolve().parents[1]/'include/virion/extended_effect_fields.hpp').read_text()
    return {name:dict(kind=kind,default=default,low=float(low),high=float(high))
            for kind,name,default,low,high in re.findall(r'X\(([^,]+),\s*(\w+),\s*([^,]+),\s*([^,]+),\s*([^\)]+)\)',text) if name!='name'}
