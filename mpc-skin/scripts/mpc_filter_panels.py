"""Shared filter settings for the native Filter Common step and legacy More view."""
from PIL import ImageDraw
import mpc_skin_theme as theme
import mpc_extra_panels

GROUPS=[
    [('filter1EnvelopePositive','F1 ENV POLARITY'),('filter1VelocityEnvelope','F1 VEL > ENV'),('filter1VelocityResonance','F1 VEL > RES'),None,
     ('filter2EnvelopePositive','F2 ENV POLARITY'),('filter2VelocityEnvelope','F2 VEL > ENV'),('filter2VelocityResonance','F2 VEL > RES'),None],
    [('filterRouting','ROUTING'),('filterBalance','FILTER BALANCE'),('filterCutoffLink','CUTOFF LINK'),('filter1.graph.offset','FILTER 2 OFFSET'),
     ('filterKeytrackBase','KEYFOLLOW BASE'),('filterSaturation','SATURATION (STORED)'),('analogDriveRaw','ANALOG DRIVE')],
    [('filterEnvelope.attack','ENV ATTACK'),('filterEnvelope.decay','ENV DECAY'),('filterEnvelope.sustain','ENV SUSTAIN'),('filterEnvelope.release','ENV RELEASE'),
     ('filterEnvelopeSlope','SUSTAIN SLOPE'),('filterEnvelopeOctaves','LEGACY COMMON ENV'),('keyTracking','LEGACY KEYFOLLOW'),('velocityToCutoff','VELOCITY > CUTOFF'),
     ('ti2ClassicFilters','TI2 COEFFICIENTS'),('ti2Serial6','LEGACY SERIAL 6'),('pan','PAN')]
]


def assets(out,font):
    for state,title in enumerate(['PER-FILTER','ROUTING / VOICE','ENVELOPE / LEGACY']):
        for on in (False,True):
            im=theme.switch_art((380,48),on);ImageDraw.Draw(im).text((190,24),title,font=font(18,True),fill='#f4f3ef',anchor='mm');im.save(out/f'filter-settings-{state}-{"on" if on else "off"}.png')


def panel_keys():
    result=[]
    for f in range(2):
        result.extend([f'filter{f+1}Mode','cutoff2Hz' if f else 'cutoffHz','resonance2Q' if f else 'resonanceQ',
                       f'filter{f+1}EnvelopeOctaves',f'filter{f+1}EnvelopePositive',f'filter{f+1}KeyTracking',
                       f'filter{f+1}VelocityEnvelope',f'filter{f+1}VelocityResonance'])
    return result+['analogDriveRaw','filterCutoffLink','filter1.graph.offset','filter2OffsetSemitones']


def detail_keys():return list(dict.fromkeys([pair[0] for group in GROUPS for pair in group if pair]+['filter2OffsetSemitones']))


def build(c):
    if c.page['kind']!='filterdetails':return False
    ui=c.ui;handle=f"Parameter {c.byid['ui.filter.settings']}"
    c.draw.rounded_rectangle((24,150,1256,580),radius=7,fill='#212225',outline='#393b40')
    for state,title in enumerate(['PER-FILTER','ROUTING / VOICE','ENVELOPE / LEGACY']):
        c.children.append(ui.entry(title,'Button',ui.button_data(f'filter-settings-{state}-on.png',f'filter-settings-{state}-off.png',state,3),f'{32+416*state} 90 380 48','Yes','Show','Always',remap=[('Data',handle)]))
    for state,group in enumerate(GROUPS):
        children=[]
        for pos,pair in enumerate(group):
            if pair is None:continue
            identity,title=pair;index=c.byid[identity];x=32+310*(pos%4);y=180+122*(pos//4)
            children.append(c.control(index,x,y,288,110,'compact',title))
            c.slots.append(dict(index=index,x=x,y=y,w=288,h=110,style='compact',caption=title,detail_state=state))
            if identity=='filter1.graph.offset':c.slots[-1]['targets']=[c.byid['filter2OffsetSemitones']]
        note=['Independent envelope polarity and velocity depths for each filter.',
              'Split routing is approximate. Saturation selection is stored; its DSP is not implemented.',
              'Sustain slope requires experimental TI2 Filter Env mode and its resource. Legacy controls preserve existing projects.'][state]
        children.append(c.label('support note',note,'40 554 1192 24',14,'ffb8bac0'))
        name=f'FilterSettingsState{state}';c.define(name,children,[])
        c.children.append(ui.entry(name,name,ui.obj(('version',1),('handleName','Data')),'0 0 1280 628','Children','Hide','Always',invalidating=[f'IndexedEnabling/{state}/3/{handle}']))
    return True
