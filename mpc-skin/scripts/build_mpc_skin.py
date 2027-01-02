#!/usr/bin/env python3
"""Build actual MPC TUI/Q-Link skins and exact-size previews from one layout.

Requires Pillow and the external MPC Plugin SDK (MIT). No generated concept
image is used as a screenshot background: every control is a live parameter.
"""
import argparse
from copy import deepcopy
from functools import lru_cache
import html
import json
import math
from pathlib import Path
import re
import sys
from types import SimpleNamespace
import mpc_extra_panels
import mpc_choice_panels
import mpc_graphics as graphics
import mpc_native_curves
import mpc_browser_preview
import mpc_filter_panels
import mpc_source_grid
import mpc_source_panels
import mpc_skin_theme as theme
import mpc_control_theme
import mpc_static_panels
import mpc_navigation
import mpc_main_panel
import mpc_soft_knob_settings
import mpc_soft_destination_picker
import mpc_preset_category_settings
import mpc_picker_primitives as picker
import mpc_settings_view
import mpc_osc_overview
import mpc_pitch_bend_settings
import mpc_ti_matrix
import mpc_eq_panel
from mpc_parameter_catalog import MOD_ENVELOPE_SLOPES

from PIL import Image, ImageDraw, ImageFont

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
BG='#141517';PANEL='#212225';EDGE='#393b40';WHITE='#f4f3ef';MUTED='#aeb0b7';RED='#ed2443'
HEADER_BRANDING='header-branding.png'
INACTIVE_KNOB_FRAMES=17
INACTIVE_KNOB_TEXT='ff989da7'


def draw_rotary(im,x,y,diameter,position,*,inactive=False,bipolar=False):
    draw=ImageDraw.Draw(im)
    pad=max(2,diameter//12)
    body,outline,track,arc,pointer=(
        ('#25282e','#626873','#424751','#676f7b','#a0a7b0') if inactive else
        ('#282a2f','#aeb0b7','#62666e',RED,WHITE))
    draw.ellipse((x+pad,y+pad,x+diameter-pad,y+diameter-pad),fill=body,outline=outline,width=2)
    draw.arc((x+2,y+2,x+diameter-2,y+diameter-2),135,405,fill=track,width=3)
    angle=135+270*position
    start,end=sorted((270 if bipolar else 135,angle))
    draw.arc((x+2,y+2,x+diameter-2,y+diameter-2),start,end,fill=arc,width=3)
    radians=math.radians(angle)
    center=(x+diameter/2,y+diameter/2)
    tip=(center[0]+math.cos(radians)*diameter*.3,center[1]+math.sin(radians)*diameter*.3)
    draw.line([center,tip],fill=pointer,width=2)


def readable_size(size):
    if size<=18:return max(20,size+4)
    if size<=24:return size+4
    return size


@lru_cache(maxsize=None)
def font_at_size(size,bold=False):
    candidates=[Path('/System/Library/Fonts/Supplemental')/('Arial Bold.ttf' if bold else 'Arial.ttf'),
                Path('/usr/share/fonts/truetype/dejavu')/('DejaVuSans-Bold.ttf' if bold else 'DejaVuSans.ttf')]
    for path in candidates:
        if path.exists():return ImageFont.truetype(str(path),size)
    return ImageFont.load_default(size=size)


def font(size,bold=False):
    return font_at_size(readable_size(size),bold)


def label_size(size,width,height,text=None,bold=False):
    requested=size
    size=min(readable_size(size),max(size,height))
    if text:
        while size>10 and font_at_size(size,bold).getlength(text)>width-4:
            size-=1
    elif width<84:
        # Short numeric fields share their row with a knob or another readout.
        size=min(size,max(requested,18,width//4))
    return size


def norm(p):
    if p['id'] in BIPOLAR_ENVELOPE_SLOPES:
        raw=p['default']
        return raw/128 if raw<=64 else .5+(raw-64)/126
    if p['kind']=='log':return math.log(p['default']/p['min'])/math.log(p['max']/p['min'])
    return ((p['default']-p['min'])/(p['max']-p['min']))**p.get('skew',1)

# The legacy one-root skin keeps its original header controls.
HEADER_LEVELS=(('gain','Patch','PATCH',1056,'uni'),('project.masterVolume','Master','MASTER',1156,'uni'))
MASTER_HEADER=(868,4,192,64)
MASTER_CAPTION=(76,3,116,28)
MASTER_VALUE=(76,33,116,28)
ENGINE_SETTINGS=(('project.engineThread','EngineThread','ENGINE THREAD','On audio restart',427,146),
                 ('project.adaptivePolyphony','AdaptivePolyphony','VOICE BUDGET','On audio restart',581,150))
VOICE_SETTINGS=('keyMode','tiModulation.portamento')
AMP_SETTINGS=('amplitudeVelocityAmount','ti2Amplitude3')
ENVELOPE_AUXILIARIES={0:AMP_SETTINGS,1:('filterEnvelopeSlope','tiModulation.filterFmDepth'),
                     2:MOD_ENVELOPE_SLOPES[:1],3:MOD_ENVELOPE_SLOPES[1:]}
BIPOLAR_ENVELOPE_SLOPES=tuple(mpc_main_panel.ENVELOPE_SLOPES.values())
ENVELOPES=(('AMP','amplitude'),('FILTER','filterEnvelope'),
           ('MOD 1','modEnvelope0'),('MOD 2','modEnvelope1'))
ENVELOPE_STAGES=('attack','decay','sustain','release')
SETTINGS_HEALTH_LIGHTS=(
    ('AUDIO ENGINE',24,(1,2),'Audio engine status','visual.settings.missedCallbacks'),
    ('VOICE STEAL',652,(2,3),'Voice allocation status','visual.settings.noteAllocation'),
)
SETTINGS_HEALTH_COLOURS=(('ok','ff64d594'),('warning','fff45365'))
SETTINGS_HEALTH_CHOICES=('Healthy','Audio missed','Audio missed and voice stolen','Voice stolen')
SETTINGS_HEALTH_PANEL=(604,88,190)
SETTINGS_ENGINE_ROW=(206,126,400)
SETTINGS_COMPLEXITY_BAR=(44,408,1192,20)
SETTINGS_COMPLEXITY_READOUTS=(
    ('visual.patchComplexity','Patch complexity level',(1092,352,144,50)),
    ('visual.patchCapacity','Patch reference capacity',(44,442,574,42)),
    ('visual.settings.voiceLimit','Settings voice limit',(656,442,580,42)),
    ('visual.patchNoteLimit','Patch note limit',(44,490,574,42)),
    ('visual.settings.activeVoices','Settings active voices',(656,490,580,42)),
    ('visual.patchFx','Patch global effects',(44,538,574,42)),
)
LEGACY_ENVELOPE_FIELDS=('ti2Amplitude','ti2FilterEnvelope',
                        *(f'ti2Amplitude{i}' for i in (0,1,2,4)),
                        *(f'ti2FilterEnvelope{i}' for i in (0,1,2,4)))
NATIVE_ENVELOPE_CONTROL_FONT=18


def envelope_panel_geometry(index,native_tabs):
    if native_tabs:
        return 24,92+260*index,1232,252,112
    row,column=divmod(index,2)
    return 24+628*column,164+210*row,604,204,56


def envelope_knob_geometry(width,height,native_tabs):
    if native_tabs:
        caption_height,value_height=20,22
        diameter=min(width-8,height-caption_height-value_height)
        return diameter,caption_height,caption_height+diameter,value_height
    diameter=48 if width<100 else 64
    return diameter,20,20+diameter,20


def envelope_stage_keys(index):
    _,prefix=ENVELOPES[index]
    return [f'{prefix}.{stage}' for stage in ENVELOPE_STAGES]


def value(p):
    if p['id'] in mpc_pitch_bend_settings.RANGES:
        semitones=round(p['default'])-64
        return f'{semitones:+d} st' if semitones else '0 st'
    if p['id']=='filterBalance':
        balance=math.floor(p['default']*127/100+.5)-64
        return f'{balance:+d}' if balance else '0'
    if p['id']=='project.masterVolume':
        setting=round(p['default'])
        unity=p['unity']
        if setting==0:return '-inf dB'
        if setting==unity:return '0 dB'
        db=(p['minimumDb']*(unity-setting)/(unity-1) if setting<unity else
            p['maximumDb']*(setting-unity)/(p['max']-unity))
        return f'{db:+.1f} dB'
    if p['id'] in ('classic0.keyFollow','classic1.keyFollow'):
        displayed=p['default']
        return 'Norm' if abs(displayed-32)<=1 else str(round(displayed))
    if p.get('classic_dual_text'):return p['classic_dual_text']
    if p.get('menuValues'):
        index=round((p['default']-p['min'])/(p['max']-p['min'])*(p['menuValueCount']-1))
        return p['choices'][index]
    if p.get('menuChoices'):return p['menuChoices'][round((p['default']-p['min'])/(p['max']-p['min'])*(len(p['menuChoices'])-1))]
    if p['kind']=='choice':return p['choices'][round(p['default'])]
    if p['kind']=='bool':return 'ON' if p['default'] else 'OFF'
    number=p['default']
    text=f'{number:.2f}'.rstrip('0').rstrip('.') if number!=int(number) else str(int(number))
    return text+(' '+p['unit'] if p['unit'] else '')


def dump_tui(ui,tui):
    # Keep the SDK's duplicate version keys and ordered objects while reducing
    # generated skin size with two-space indentation. JSON strings are escaped
    # by the SDK, so literal line-leading spaces are only structural padding.
    return re.sub(r'^ +',lambda m:' '*(len(m[0])//2),ui.dump_json(tui),flags=re.M)


def bind_native_mpc_parameters(tui,qlinks,parameters):
    aliases=graphics.native_mpc_parameter_aliases(parameters)
    reserved=set(aliases.values())
    parameter_handle=re.compile(r'\bParameter (\d+)\b')

    def host_index(index):
        if index in reserved:
            raise ValueError(f'Native skin already uses retired alias slot {index}')
        physical=aliases.get(index,index)
        if physical>=graphics.NATIVE_MPC_PARAMETER_LIMIT:
            raise ValueError(f'Native skin references a parameter without an MPC alias: {parameters[index]["id"]}')
        return physical

    def replace(match):
        return f'Parameter {host_index(int(match[1]))}'

    def rewrite(value):
        if isinstance(value,str):
            return parameter_handle.sub(replace,value)
        if isinstance(value,list):
            # SDK objects preserve ordered and duplicate keys as pairs.
            for position,item in enumerate(value):
                value[position]=(item[0],rewrite(item[1])) if isinstance(item,tuple) else rewrite(item)
        return value

    rewrite(tui)
    for mapping in qlinks:
        links=mpc_navigation.get(mapping,'Q-Links')
        links[:]=[(key,host_index(index)) for key,index in links]


def native_controls(ui,definitions,tabs):
    """Use host-drawn rotaries and bars while retaining each slot's binding."""
    def get(obj,key):return next(v for k,v in obj if k==key)
    def put(obj,key,value):
        for pos,(name,_) in enumerate(obj):
            if name==key:obj[pos]=(name,value);return
    def bar(direction,handle,bright=True):
        return ui.obj(('version',2),('sliderType','ColourBar'),('direction',direction),
            ('backgroundColour','ff18191d'),('outlineColour','ff62666e'),
            ('valueColour','ffed2443' if bright else 'ff62666e'),('isBipolar',False),('handleName',handle))
    def convert(root):
        for node in get(root,'componentsData'):
            component=get(node,'componentData');kind=get(component,'type');data=get(component,'data')
            if kind=='Knob' and get(data,'knobType')=='FilmStrip':
                image=get(data,'filmStrip');handle=get(data,'handleName')
                if image.startswith('fader-') or image=='chip-fader.png':
                    put(component,'type','Slider');put(component,'data',bar('Horizontal',handle))
                    if image=='chip-fader.png':
                        bounds=get(node,'bounds');x,y,w,h=map(float,get(bounds,'bounds').split())
                        put(bounds,'bounds',f'{x:g} {y+24:g} {w:g} {h-24:g}')
                else:
                    drag=next((v for k,v in data if k=='dragOrientation'),'Vertical')
                    put(component,'data',ui.obj(('version',5),('knobType','GenericNoLabel'),
                        ('polarity','BiPolar' if '-bi.' in image else 'UniPolar'),
                        ('dragOrientation',drag),('handleName',handle)))
            elif kind=='Image' and get(component,'name').startswith('Step ') and ' velocity display ' in get(component,'name'):
                handle=get(data,'handleName');bright=get(component,'name').endswith('1')
                put(component,'type','Slider');put(component,'data',bar('Vertical',handle,bright))
    for definition in definitions:convert(get(definition,'value'))
    for tab in tabs:convert(get(tab,'componentDefinition'))


def build_pages(parameters,*,native_tabs=False):
    table={p['id']:i for i,p in enumerate(parameters)}
    used={i for i,p in enumerate(parameters) if p.get('readonly') or p['id'].startswith('browser.')};pages=[]
    def page(section,title,keys,kind='grid'):
        indices=[table[k] if k is not None else None for k in keys]
        used.update(i for i in indices if i is not None)
        pages.append(dict(section=section,title=title,params=indices,kind=kind))
    mixer=['oscillatorMix','oscillator12Level','oscillator3Level','subLevel','subWaveform','ringModLevel']
    mix=mixer+['noiseLevel','unison']
    filters=['cutoffHz','resonanceQ','cutoff2Hz','resonance2Q']
    interpolation_switches={f'wavetable{osc}.interpolate' for osc in range(3)}
    used.add(table['effects.expanded'])  # Retain existing project and automation bindings.
    used.update(table[key] for key in ('gain','project.masterVolume'))  # Patch and header levels.
    used.update(table[key] for key in mpc_pitch_bend_settings.PARAMETERS)
    if native_tabs:
        # Retain legacy OSC3 parameter IDs for existing projects and automation.
        used.update(table[key] for key in mpc_source_panels.source_keys(2))
        page('MAIN','PERFORMANCE',filters,'performance')
        pages[-1]['main_overview']=True
        # Retain the saved navigation ordinal, without registering an OSC Mix tab.
        page('OSC','OSC MIX',[],'reserved')
        pages[-1]['native_hidden']=True
        keys=mpc_source_panels.source_keys(0)+mpc_source_panels.source_keys(1)
        page('OSC',mpc_source_panels.OSC_TITLES[0],keys,'sources')
        pages[-1].update(source_ids=[0,1],mixer=False,native_subtab=0)
        # The one-root adapter still uses the individual OSC 2 page ordinal.
        page('OSC','OSC 2',[],'reserved')
        pages[-1]['native_hidden']=True
        keys=list(dict.fromkeys(mpc_source_panels.osc3_keys()+list(mpc_source_panels.OSC3_SECTION_KEYS)))
        page('OSC',mpc_source_panels.OSC_TITLES[2],keys,'sources')
        pages[-1].update(source_ids=[2],mixer=False,native_subtab=2)
    else:
        used.update(table[key] for key,_,_ in (*mpc_source_panels.NOISE_CONTROLS,mpc_source_panels.PUNCH_CONTROL))
        page('MAIN','PERFORMANCE',filters,'legacyPerformance')
        page('OSC','OSC MIX',mix,'sources')
        pages[-1].update(source_ids=[],mixer=True)
        for osc in range(3):
            page('OSC',f'OSC {osc+1}',mpc_source_panels.source_keys(osc)+['unison'],'sources')
            pages[-1].update(source_ids=[osc],mixer=False)
    if native_tabs:
        page('OSC',mpc_source_panels.OSC_TITLES[1],
             (*mpc_source_panels.OSC_COMMON,*mixer,'oscillatorSectionGain'),'oscCommon')
        pages[-1]['native_subtab']=1
        # The original Virion FM law remains available to old projects.
        used.update(table[key] for key in ('fmMode','fmAmount'))
    else:
        if mpc_source_grid.OSC3_MODE_ID in table:
            used.add(table[mpc_source_grid.OSC3_MODE_ID])  # The shipping editor owns this selector.
        # Keep the former switch positions empty so the remaining legacy controls stay put.
        other=[p['id'] for i,p in enumerate(parameters) if (i not in used or p['id'] in interpolation_switches) and p['id'] not in ('keyMode','tiModulation.portamento','ti2ClassicFilters','ti2Serial6','analogDriveRaw') and
               not p['id'].startswith(('ti2Amplitude','ti2FilterEnvelope','amplitude','filter','mod','matrix','lfo','arp','effects','cutoff','resonance','keyTracking','velocityToCutoff','pan'))]
        other=list(dict.fromkeys(other+['detuneCents','oscillator3DetuneCents','pulseWidth','pulseWidth2','oscillator2Semitones']))
        assert len(other)<=16,'OSC More must fit one scene'
        page('OSC','OSC COMMON',[None if key in interpolation_switches else key for key in other])
    page('FILTER','DUAL FILTERS',mpc_filter_panels.panel_keys(native_tabs=native_tabs),'filterpanels')
    if native_tabs:
        used.update(table[f'filter{number}{field}'] for number in (1,2)
                    for field in ('EnvelopeOctaves','EnvelopePositive'))
        page('FILTER','FILTER COMMON',[],'reserved')
        pages[-1]['native_hidden']=True
    else:
        page('FILTER','FILTER COMMON',mpc_filter_panels.detail_keys(),'filterdetails')
    envelope_ids=(0,1) if native_tabs else (0,1,2,3)
    envelope_keys=[key for index in envelope_ids for key in envelope_stage_keys(index)]
    envelope_keys.extend((key for index in envelope_ids for key in ENVELOPE_AUXILIARIES.get(index,()))
                         if native_tabs else (*VOICE_SETTINGS,*MOD_ENVELOPE_SLOPES))
    page('ENV','AMP / FILTER ENVELOPES' if native_tabs else 'FOUR ENVELOPES',
         envelope_keys,'envelopepanels')
    pages[-1]['envelope_ids']=envelope_ids
    used.update(table[key] for key in LEGACY_ENVELOPE_FIELDS)
    page('ENV','AMPLITUDE DETAIL',[] if native_tabs else AMP_SETTINGS,'reserved' if native_tabs else 'grid')
    if native_tabs:pages[-1]['native_hidden']=True
    used.update(table[f'lfo{i}.waveform'] for i in range(2))  # Legacy automation remains published.
    page('LFO','LOW FREQUENCY OSCILLATORS',[key for i in range(2) for key in
         (f'ui.lfo{i}.waveform',f'lfo{i}.rateHz',f'lfo{i}.tempoSync',f'lfo{i}.beatsPerCycle')],'lfopanels')
    keys=[]
    for slot in range(6):
        prefix=f'ui.tiMatrix.{slot}'
        keys.extend([prefix+'.source']+
                    [f'{prefix}.{field}{leg}' for leg in range(3) for field in ('dest','amount')])
    page('MOD','MATRIX',keys,'tiMatrix')
    for ordinal in mpc_navigation.RETIRED_MATRIX_PAGES:
        page('MOD',f'RESERVED {ordinal}',[],'reserved')
        pages[-1]['native_hidden']=True
    def native_fx_page(stage):
        title,groups=mpc_extra_panels.NATIVE_FX_PAGES[stage]
        page('FX',title,mpc_extra_panels.native_fx_keys(groups),'effectpanels')
        pages[-1].update(fx_stage=stage,fx_groups=groups,native_extra=stage>=3)
    if native_tabs:
        for stage in range(3):native_fx_page(stage)
    else:
        for stage,groups in enumerate(mpc_extra_panels.FX_STAGES):
            page('FX',f'STEP {stage+1} / 2',['effects.'+key for _,keys in groups for key in keys],'effectpanels')
            pages[-1]['fx_stage']=stage
        page('FX','FX FILTER BANK',['effects.'+key for key in mpc_extra_panels.FX_FILTER_BANK[1]],'effectbank')
    arp_settings=list(mpc_extra_panels.ARP_SETTINGS)
    bank_size=16 if native_tabs else 32
    for start in range(0,32,bank_size):
        stop=start+bank_size
        steps=[f'arpStep{i}.{field}' for i in range(start,stop) for field in ('length','velocity','enabled')]
        page('ARP','ARPEGGIATOR' if start==0 else 'ARPEGGIATOR 17-32',arp_settings+steps,'arpgrid')
        if native_tabs:pages[-1]['arp_steps']=(start,stop)
    if native_tabs:
        page('SETTINGS','Patch Settings',[*VOICE_SETTINGS,*mpc_pitch_bend_settings.PARAMETERS,'gain','pan'],'settings')
        page('SETTINGS','Global Settings',[*(setting[0] for setting in ENGINE_SETTINGS),
                                            'project.engineWorkers'],'settingsadvanced')
        mod_keys=[key for index in (2,3) for key in (*envelope_stage_keys(index),*ENVELOPE_AUXILIARIES[index])]
        page('ENV','MOD 1 / MOD 2 ENVELOPES',mod_keys,'envelopepanels')
        pages[-1].update(envelope_ids=(2,3),native_extra=True)
        for stage in range(3,len(mpc_extra_panels.NATIVE_FX_PAGES)):native_fx_page(stage)
        page('EQ','EQ',mpc_eq_panel.KEYS,'eq')
        pages[-1]['native_extra']=True
    missing=set(range(len(parameters)))-used
    if missing:raise ValueError('Unplaced parameters: '+str([parameters[i]['id'] for i in missing]))
    assert len(pages)<=32
    return pages


def make_assets(out):
    for size in (48,64,80,112,132):
        for bipolar in (False,True):
            strip=Image.new('RGBA',(size,size*127))
            for frame in range(127):strip.paste(theme.knob(size,bipolar,frame),(0,frame*size))
            strip.save(out/f'knob-{size}-{"bi" if bipolar else "uni"}.png')
    for width in (268,190,128,100):
        strip=Image.new('RGBA',(width,40*127))
        for frame in range(127):
            im=theme.fader(width,frame)
            strip.paste(im,(0,frame*40))
        strip.save(out/f'fader-{width}.png')
    for on in (False,True):
        im=theme.switch_art((268,48),on);d=ImageDraw.Draw(im)
        d.text((134,24),'ON' if on else 'OFF',font=font(22,True),anchor='mm',fill=WHITE)
        im.save(out/f'toggle-{"on" if on else "off"}.png')
    for name,width,height,colour in [('wave-point.png',4,112,RED),('lfo-point.png',6,192,RED),('filter-red.png',6,236,RED),('filter-grey.png',6,236,'#d2d4db')]:
        strip=Image.new('RGBA',(width,height*128))
        for frame in range(128):
            d=ImageDraw.Draw(strip);y=frame*height+round((1-frame/127)*(height-3))+1
            d.line((0,y,width-1,y),fill=colour,width=2)
        strip.save(out/name)
    for n,colour in [('red',RED),('grey','#d2d4db')]:
        im=Image.new('RGBA',(24,24));d=ImageDraw.Draw(im);d.ellipse((2,2,21,21),fill=colour,outline=WHITE,width=2);im.save(out/f'puck-{n}.png')
    for selected in (False,True):
        im=Image.new('RGBA',(128,48));d=ImageDraw.Draw(im);d.rounded_rectangle((0,0,127,47),radius=6,fill='#a21931' if selected else '#292c31',outline=RED if selected else EDGE,width=2);im.save(out/f'graph-select-{"on" if selected else "off"}.png')


def make_header_branding(out):
    assets = ROOT / 'mpc-skin/assets'
    def fitted_logo(filename, size):
        with Image.open(assets / filename) as source:
            logo = source.convert('RGBA')
        # Size the marks by their visible ink, excluding faint alpha at the edge.
        visible = logo.getchannel('A').point(lambda alpha: 255 if alpha >= 32 else 0).getbbox()
        logo = logo.crop(visible)
        logo.thumbnail(size, Image.Resampling.LANCZOS)
        return logo

    virion = fitted_logo('virion-ui-logo.png', (192, 56))
    freqheads = fitted_logo('freqheads-ui-logo.png', (188, 48))

    # Keep both marks in one touch-transparent strip with room for the title.
    left, right = 22, 1256
    height = max(virion.height, freqheads.height)
    strip = Image.new('RGBA', (right - left, height))
    strip.alpha_composite(virion, (2, (height - virion.height) // 2))
    strip.alpha_composite(freqheads, (strip.width - freqheads.width, (height - freqheads.height) // 2))
    strip.save(out / HEADER_BRANDING, optimize=True)
    return left, (72 - height) // 2, strip.width, strip.height


def build(sdk, *, native_tabs=False):
    sys.path.insert(0,str(sdk/'tools'));import gen_ui as ui
    params=json.loads((PROJECT/'parameters.json').read_text());pages=build_pages(params,native_tabs=native_tabs)
    out=PROJECT/'skins';out.mkdir(exist_ok=True)
    previews=PROJECT/'build/previews';previews.mkdir(parents=True,exist_ok=True)
    make_assets(out)
    branding=make_header_branding(out) if native_tabs else None
    mpc_filter_panels.assets(out,font)
    mpc_extra_panels.assets(out,font)
    mpc_soft_knob_settings.assets(out)
    mpc_ti_matrix.assets(out)
    mpc_source_panels.assets(out,font)
    graphics.make_assets(out)
    if native_tabs:mpc_eq_panel.assets(out)
    definitions=[];tabs=[];qlinks=[];layout=[]
    def label(name,text,bounds,size=20,colour='ffb8bac0',kind='Text',align='left',unit='',*,value_parameter=None,bold=False):
        bold=bold or (kind=='Text' and name in ('name','caption','osc','filter') and size>=19)
        _,_,width,height=(int(float(part)) for part in bounds.split())
        size=label_size(size,width,height,text if kind=='Text' else None,bold)
        if value_parameter is not None:
            # Leave room for the host font's line metrics inside compact readout rows.
            size=min(size,height-4)
        data=ui.label_data(kind,colour,size,align,text if kind=='Text' else None)
        handle=mpc_static_panels.STATIC_TEXT_HANDLE if kind=='Text' else 'Data'
        if value_parameter is not None:
            handle=f'Parameter {value_parameter}'
        if kind=='Value' and unit:
            handle=f'WithSuffix[ {unit}]/{handle}'
        mpc_navigation.put(data,'handleName',handle)
        if bold:
            style=next(v for k,v in data if k=='textStyle')
            native_font=next(v for k,v in style if k=='font')
            for pos,(key,val) in enumerate(native_font):
                if key=='style':native_font[pos]=(key,'Bold')
        return ui.entry(name,'Label',data,bounds,'No','Show','Always')
    def define(name,children,actions,*,background='00000000',ignore_mouse=False,background_image='',
               focused_image='',fine_wheel=False):
        definition=ui.component_definition(actions,children,background,ignore_mouse=ignore_mouse,bg_image=background_image)
        if focused_image:
            mpc_navigation.put(mpc_navigation.get(mpc_navigation.get(definition,'backgroundData'),'focussed'),
                               'image',focused_image)
        if fine_wheel:picker.use_fine_wheel(definition)
        definitions.append(ui.obj(('key',name),('value',definition)))
    for name,data in [('knob overlay',ui.knob_overlay_data()),('knob bipolar',ui.knob_overlay_data(True)),('menu overlay',ui.menu_overlay_data())]:
        definitions.append(ui.obj(('key',name),('value',ui.overlay_component('MenuOverlay' if name=='menu overlay' else 'KnobOverlay',data,'ff141517'))))
    section_names=list(dict.fromkeys(p['section'] for p in pages));subcounts={};source_row_variants={}
    def control(index,x,y,w,h,style='normal',caption=None,*,qlink=None,flat_readout=False,screen_link=True,oscillator_dial=False):
        p=params[index];key=f'p{index}-{style}'
        if style in ('sourceRow','filterDetail'):
            variants=source_row_variants.setdefault(index,{})
            signature=(w,h,caption or theme.title(p),flat_readout)
            if signature not in variants:
                suffix=re.sub(r'[^a-z0-9]+','-',signature[2].lower()).strip('-')
                variants[signature]=key if not variants else key+f'-{w}x{h}-'+suffix+('-flat' if flat_readout else '')
            key=variants[signature]
        if oscillator_dial:key+=f'-osc-{w}x{h}'
        if qlink is not None:key+=f'-qlink{qlink}'
        if not screen_link:key+='-touch'
        exists=any(k==key for k in defined)
        if not exists:
            defined.add(key)
            title=caption or theme.title(p)
            bipolar=p['min']<0 or p.get('nativePitchAxis') in (0,1,3,5,7) or p.get('nativeDistortionAxis')==4 or p['id']=='filterBalance' or p['id'] in BIPOLAR_ENVELOPE_SLOPES or p['id'] in mpc_pitch_bend_settings.RANGES or (
                style in ('sourceRow','mixer','mixerMain') and p['id'] in ('oscillatorMix','tiModulation.noiseColor','tiModulation.unisonLfoPhase'))
            has_options=(p['kind']=='choice' or p.get('menuChoices')) and p['id']!='tiModulation.portamento'
            opens_menu=has_options and style!='envmini' and p['id'] not in (
                'unison','oscillatorMix','oscillatorSectionGain','oscillator3Level','subLevel','noiseLevel','ringModLevel')
            overlay='menu overlay' if p['kind'] in ('choice','bool') else 'knob bipolar' if bipolar else 'knob overlay'
            def readout(bounds,size,*,align='left verticallyCentred',unit=p['unit']):
                return label('value',None,bounds,size,'fff4f3ef','Value',align,unit,
                             value_parameter=index if native_tabs else None)

            children=[]
            if style=='sharedKnob':
                def shared_label(name,index,y,size):
                    data=ui.label_data('Value','fff4f3ef',label_size(size,w,22),'horizontallyCentred verticallyCentred')
                    data=ui.Obj([(k,f'Parameter {index}' if k=='handleName' else v) for k,v in data])
                    return ui.entry(name,'Label',data,f'0 {y} {w} 22','No','Show','Always')
                children=[shared_label('name',caption,0,14),
                          ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-64-uni.png',127),f'{(w-64)//2} 22 64 64','No','Show','Always'),
                          shared_label('value',byid[p['id']+'.readout'],88 if w==136 else 82,14 if w==136 else 16)]
            elif style=='mixerSelect':
                children=[label('name',title,'12 0 112 48',16,'fff4f3ef'),label('value',None,'132 0 108 48',20,'fff4f3ef','Value'),label('arrow','v','248 0 24 48',18,'fff4f3ef')]
            elif style=='sourceFMMode':
                value_x=mpc_source_panels.FM_MODE_VALUE_X
                children=[label('name',title,f'12 0 {value_x-24} {h}',mpc_source_panels.OSC_PICKER_LABEL_SIZE,'ffb8bac0'),
                          label('value',None,f'{value_x} 0 {w-value_x-40} {h}',mpc_source_panels.OSC_LABEL_SIZE,'fff4f3ef','Value'),
                          label('arrow','v',f'{w-28} 0 20 {h}',mpc_source_panels.OSC_PICKER_LABEL_SIZE,'fff4f3ef')]
            elif style=='filterSelect':
                body=key+'Body'
                define(body,[label('value',None,f'12 0 {w-52} 48',16 if w<200 else 20,'fff4f3ef','Value'),label('arrow','v',f'{w-28} 0 20 48',18,'fff4f3ef')],
                    [ui.action('Mouse Down','Q-Link',f'Parameter {qlink}' if qlink is not None else 'Data'),ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')])
                children=[label('name',title,f'0 0 {w} 22',14,'fff4f3ef',align='horizontallyCentred verticallyCentred'),
                    ui.entry('mode selector',body,ui.obj(('version',1),('handleName','Data')),f'0 30 {w} 48','Yes','Show','Always')]
            elif style=='eqDetail':
                eq=mpc_eq_panel
                diameter=eq.DIAL_SIZE
                align='horizontallyCentred verticallyCentred'
                children=[label('name',title,f'0 0 {w} {eq.CAPTION_HEIGHT}',eq.CAPTION_SIZE,
                                'fff4f3ef',align=align),
                          ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),
                                   f'{(w-diameter)//2} {eq.CAPTION_HEIGHT} {diameter} {diameter}','No','Show','Always'),
                          readout(f'0 {eq.VALUE_Y} {w} {eq.VALUE_HEIGHT}',eq.VALUE_SIZE,align=align)]
            elif style=='lfoControl':
                lfo=mpc_extra_panels
                align='horizontallyCentred verticallyCentred'
                children=[label('name',title,f'0 0 {w} {lfo.LFO_CAPTION_HEIGHT}',lfo.LFO_CAPTION_SIZE,
                                'fff4f3ef',align=align)]
                if p['kind']=='bool':
                    width,height=lfo.LFO_SWITCH_SIZE
                    children.append(ui.entry('toggle','Button',ui.button_data(lfo.LFO_SWITCH_FACES[True],lfo.LFO_SWITCH_FACES[False],1,1),
                                             f'{(w-width)//2} {lfo.LFO_SWITCH_Y} {width} {height}','Yes','Show','Always'))
                else:
                    diameter=lfo.LFO_DIAL_SIZE
                    children.extend([
                        ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{diameter}-uni.png',127),
                                 f'{(w-diameter)//2} {lfo.LFO_CAPTION_HEIGHT} {diameter} {diameter}','No','Show','Always'),
                        readout(f'0 {lfo.LFO_VALUE_Y} {w} {lfo.LFO_VALUE_HEIGHT}',lfo.LFO_VALUE_SIZE,align=align)])
            elif style=='sourceRow':
                overview=w>=168 and h>=124
                tight=h<100
                diameter=80 if overview else 48 if tight else 64
                dial_y=20 if overview else 18 if tight else 22
                value_y=102 if overview else 66 if tight else 82
                label_height=18 if tight else 22
                value_height=label_height
                filmstrip_size=diameter
                if native_tabs and p['kind']!='bool':
                    value_height=24
                    value_y=min(value_y,h-value_height)
                    diameter=min(diameter,value_y-dial_y-2)
                title_size=16 if overview else 12 if w<=mpc_source_grid.SECTION_CONTROL_WIDTH else 14
                value_size=14 if tight else 18 if overview or p['kind']=='bool' else 16
                if oscillator_dial:
                    dial_y,diameter,value_y,value_height=mpc_source_panels.oscillator_dial_geometry(w,h)
                    label_height=dial_y
                    filmstrip_size=80
                    title_size=mpc_source_panels.OSC_LABEL_SIZE
                    value_size=mpc_source_panels.OSC_VALUE_SIZE
                children=[label('name',title,f'0 0 {w} {label_height}',title_size,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if p['kind']=='bool':
                    on,off=((mpc_extra_panels.FX_SWITCH_ON,mpc_extra_panels.FX_SWITCH_OFF)
                            if oscillator_dial else ('chip-on.png','chip-off.png'))
                    children.append(ui.entry('toggle','Button',ui.button_data(on,off,1,1),
                                             f'{(w-100)//2} 26 100 48','Yes','Show','Always'))
                else:children.append(ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{filmstrip_size}-{"bi" if bipolar else "uni"}.png',127),f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'))
                # Menu rotaries keep their own readout scene, so they retain the
                # plain dial styling instead of acquiring a dropdown background.
                inline=flat_readout or (native_tabs and not has_options and p['kind']!='bool')
                value_label=readout(f'0 {value_y if inline else 0} {w} {value_height}',value_size,
                                    align='horizontallyCentred verticallyCentred')
                if inline:
                    if p['kind']!='bool':children.append(value_label)
                else:
                    define(key+'Readout',[value_label],[])
                    children.append(ui.entry('readout',key+'Readout',ui.obj(('version',1),('handleName','Data')),
                                             f'0 {value_y} {w} {value_height}','No','Show','Always'))
            elif style in ('source','sourceWide','sourceTune') and has_options:
                body=h-24
                children=[label('name',title,f'10 0 {w-20} 22',15,'fff4f3ef'),
                    ui.entry('menu background','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image',f'source-menu-{w}.png')),f'0 24 {w} {body}','No','Show','Always'),
                    label('value',None,f'12 26 {w-44} {body-4}',21,'fff4f3ef','Value'),label('arrow','v',f'{w-28} 26 20 {body-4}',19,'fff4f3ef')]
            elif style=='filterChoice':
                children=[label('name',title,f'8 0 {w-16} 29',20),
                          label('value',None,f'8 32 {w-36} {h-34}',19,'fff4f3ef','Value'),
                          label('arrow','v',f'{w-24} 32 20 {h-34}',20,'fff4f3ef')]
            elif opens_menu:
                children=[label('name',title,f'10 0 {w-20} 24',12 if style=='source' else 15 if style=='mixer' else 14 if style=='wtmini' else 16 if style=='compact' else 19),label('value',None,f'6 26 {w-24} {h-28}',12 if style=='source' else 16 if style=='wtmini' else 20 if style=='compact' else 24,'fff4f3ef','Value'),label('arrow','v',f'{w-24} 26 20 {h-28}',20,'fff4f3ef')]
                if style=='source':children.insert(0,ui.entry('menu background','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image','source-menu-background.png')),'0 24 88 74','No','Show','Always'))
            elif style=='filterDetail':
                top,dial_y,diameter,value_y=mpc_filter_panels.dial_geometry(w,h)
                align='horizontallyCentred verticallyCentred'
                children=[label('name',title,f'0 {top} {w} 24',20,'fff4f3ef',align=align),
                          ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),
                                   f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'),
                          readout(f'0 {value_y} {w} 26',21,align=align)]
            elif style=='filterLink':
                children=[label('name',title,f'0 0 {w-100} {h}',22,'fff4f3ef',
                                align='horizontallyCentred verticallyCentred'),
                          ui.entry('switch','Button',ui.button_data(mpc_extra_panels.FX_SWITCH_ON,
                                                                     mpc_extra_panels.FX_SWITCH_OFF,1,1),
                                   f'{w-100} 0 100 48','Yes','Show','Always')]
            elif style=='filtermini':
                children=[label('name',title,f'0 0 {w} 20',14,'fff4f3ef',align='horizontallyCentred verticallyCentred'),ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-64-{"bi" if bipolar else "uni"}.png',127),f'{(w-64)//2} 22 64 64','No','Show','Always'),readout(f'0 88 {w} 22',14,align='horizontallyCentred verticallyCentred')]
            elif style=='sourceTune':
                children=[label('name',title,'76 2 100 24',15,'ffaeb0b7'),ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-64-{"bi" if bipolar else "uni"}.png',127),'0 6 64 64','No','Show','Always'),readout('76 28 100 40',20)]
            elif style=='classicShape':
                filmstrip_size,dial_y,value_y,value_size=(48,18,66,14) if h<100 else (64,22,82,16)
                value_height=22 if native_tabs else 18
                value_y=min(value_y,h-value_height)
                diameter=min(filmstrip_size,value_y-dial_y-2) if native_tabs else filmstrip_size
                if oscillator_dial:
                    dial_y,diameter,value_y,value_height=mpc_source_panels.oscillator_dial_geometry(w,h)
                    filmstrip_size,value_size=80,mpc_source_panels.OSC_VALUE_SIZE
                children=[ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{filmstrip_size}-uni.png',127),
                                   f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'),
                          readout(f'0 {value_y} {w} {value_height}',value_size,align='horizontallyCentred verticallyCentred')]
            elif style in ('source','sourceWide','classicDual'):
                tight=style=='classicDual' and h<100
                filmstrip_size,dial_y,value_y,value_size=(48,18,66,14) if tight else (64,22,82,16)
                value_height=22 if native_tabs else 18
                value_y=min(value_y,h-value_height)
                diameter=min(filmstrip_size,value_y-dial_y-2) if native_tabs else filmstrip_size
                children=[label('name',title,f'0 0 {w} 22',14,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if oscillator_dial:
                    dial_y,diameter,value_y,value_height=mpc_source_panels.oscillator_dial_geometry(w,h)
                    filmstrip_size,value_size=80,mpc_source_panels.OSC_VALUE_SIZE
                if style=='classicDual':
                    osc=re.fullmatch(r'source([0-2])\.classic\.waveOrWidth',p['id'])[1]
                    region=byid[f'source{osc}.classic.pulseRegion']
                    children=[]
                    for selected,text in [(0,'WAVE TYPE'),(1,'PULSE WIDTH')]:
                        title_size=mpc_source_panels.OSC_LABEL_SIZE if oscillator_dial else 12 if w<=mpc_source_grid.SECTION_CONTROL_WIDTH else 14
                        label_height=dial_y if oscillator_dial else 18 if tight else 22
                        name=label(f'name {selected}',text,f'0 0 {w} {label_height}',title_size,'fff4f3ef',align='horizontallyCentred verticallyCentred')
                        mpc_extra_panels.when(name,f'IndexedEnabling/{selected}/2/Parameter {region}',ui)
                        children.append(name)
                if p['kind']=='bool':children.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),f'{(w-100)//2} 26 100 48','Yes','Show','Always'))
                else:children.append(ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{filmstrip_size}-{"bi" if bipolar else "uni"}.png',127),f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'))
                children.append(readout(f'0 {value_y} {w} {value_height}',18 if p['kind']=='bool' else value_size,
                                        align='horizontallyCentred verticallyCentred'))
            elif style in ('mixer','mixerMain'):
                value_height=24 if native_tabs else 22
                diameter=min(80,h-value_height-28) if native_tabs else 80
                align='horizontallyCentred verticallyCentred'
                children=[label('name',title,f'0 0 {w} 26',18 if style=='mixerMain' else 16,'fff4f3ef',align=align),
                          ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),
                                   f'{(w-diameter)//2} 26 {diameter} {diameter}','No','Show','Always'),
                          readout(f'0 {h-value_height} {w} {value_height}',20 if style=='mixerMain' else 18,align=align,unit='')]
            elif style=='settingsWorkers':
                children=[label('name',title,f'120 12 {w-128} 44',28,'fff4f3ef',align='left verticallyCentred'),
                    ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-80-uni.png',127),'20 23 80 80','No','Show','Always'),
                    readout(f'120 57 {w-140} 50',36,unit='')]
            elif style=='unisonHeader':
                children=[label('name','UNISON','0 0 86 48',16,'fff4f3ef'),ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-48-uni.png',127),'96 0 48 48','No','Show','Always'),readout('158 0 64 48',21,unit='')]
            elif style in ('mainCompact','mainCompactShared'):
                main=mpc_main_panel
                align='horizontallyCentred verticallyCentred'
                label_bounds=f'0 0 {w} {main.KNOB_LABEL_HEIGHT}'
                value_bounds=f'0 {main.FILTER_KNOB_VALUE_Y} {w} {main.KNOB_VALUE_HEIGHT}'
                diameter=main.FILTER_KNOB_DIAMETER
                if style=='mainCompactShared':
                    name=label('name',None,label_bounds,main.KNOB_LABEL_SIZE,'fff4f3ef','Value',align,
                               value_parameter=caption,bold=True)
                    value_label=label('value',None,value_bounds,main.KNOB_VALUE_SIZE,'fff4f3ef','Value',align,
                                      value_parameter=byid[p['id']+'.readout'])
                else:
                    name=label('name',title,label_bounds,main.KNOB_LABEL_SIZE,'fff4f3ef',align=align)
                    value_label=readout(value_bounds,main.KNOB_VALUE_SIZE,align=align)
                children=[name,ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-112-{"bi" if bipolar else "uni"}.png',127),
                            f'{(w-diameter)//2} {main.KNOB_LABEL_HEIGHT} {diameter} {diameter}','No','Show','Always'),value_label]
            elif style=='mainfilter':
                children=[label('name',title,'8 0 272 24',17,'fff4f3ef'),ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-80-uni.png',127),'8 24 80 80','No','Show','Always'),readout('102 42 180 44',23)]
            elif style=='wtmini':
                children=[label('name',title,'0 0 120 22',14,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if p['kind']=='bool':children.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),'10 26 100 48','Yes','Show','Always'))
                else:children.extend([ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-48-uni.png',127),'0 26 48 48','No','Show','Always'),readout('52 30 68 44',15)])
            elif style=='oscmini':
                children=[label('name',title,'0 0 176 24',17,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if p['kind']=='bool':children.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),'38 42 100 48','Yes','Show','Always'))
                else:children.extend([ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),'0 30 80 80','No','Show','Always'),readout('84 48 92 54',19)])
            elif style=='compact':
                if p['kind']=='bool':
                    children=[label('name',title,'10 0 268 22',16),ui.entry('toggle','Button',ui.button_data('toggle-on.png','toggle-off.png',1,1),'10 22 268 48','Yes','Show','Always')]
                else:
                    children=[ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-64-{"bi" if bipolar else "uni"}.png',127),'4 3 64 64','No','Show','Always'),label('name',title,'80 0 200 32',17),readout('80 36 200 30',20)]
            elif style=='voice':
                children=[label('name',title,f'0 0 {w} 22',16,'fff4f3ef'),
                          label('value',None,f'8 24 {w-48} 44',20,'fff4f3ef','Value'),
                          label('arrow','v',f'{w-30} 24 24 44',18,'fff4f3ef')]
            elif style=='envmini':
                diameter,dial_y,value_y,value_height=envelope_knob_geometry(w,h,native_tabs)
                caption_height=dial_y if native_tabs else 18
                caption_size=NATIVE_ENVELOPE_CONTROL_FONT if native_tabs else 11 if w<100 else 15
                filmstrip_size=64 if native_tabs else diameter
                polarity='bi' if bipolar else 'uni'
                children=[label('name',caption or title.split()[-1].upper(),f'0 0 {w} {caption_height}',caption_size,
                                'ffb8bac0',align='horizontallyCentred verticallyCentred'),
                    ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{filmstrip_size}-{polarity}.png',127),
                        f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'),
                    readout(f'0 {value_y} {w} {value_height}',NATIVE_ENVELOPE_CONTROL_FONT if native_tabs else 14,
                            align='horizontallyCentred verticallyCentred')]
            elif style=='envelope':
                children=[label('name',title.split()[-1].upper(),f'0 6 {w} 28',19),
                    ui.entry('fader','Knob',ui.knob_filmstrip_data('fader-190.png',127,'Horizontal'),'4 42 190 40','No','Show','Always'),
                    readout(f'0 84 {w} 28',20,align='horizontallyCentred verticallyCentred')]
            elif p['kind']=='bool':
                children=[label('name',title,f'10 2 {w-20} 40',20),
                    ui.entry('toggle','Button',ui.button_data('toggle-on.png','toggle-off.png',1,1),'10 52 268 48','Yes','Show','Always')]
            elif p['id'].startswith('arpStep'):
                children=[label('name',title,f'10 0 {w-20} 32',20),
                    ui.entry('fader','Knob',ui.knob_filmstrip_data('fader-268.png',127,'Horizontal'),'10 38 268 40','No','Show','Always'),
                    readout(f'10 80 {w-20} 30',22,align='right')]
            else:
                children=[ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),'4 22 80 80','No','Show','Always'),
                    label('name',title,f'94 8 {w-104} 48',19),
                    readout(f'94 64 {w-104} 36',23)]
            focus=ui.entry('focus','Focus',ui.focus_data('ffed2443'),f'0 0 {w} {h}','No','Show','WhenFocussed')
            actions=[ui.action('Mouse Down','Q-Link','Data'),ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')] if opens_menu else ui.control_actions(overlay)
            if style=='filterSelect':actions=[ui.action('Mouse Down','Q-Link','Data'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')]
            if style=='filterLink':
                actions=[ui.action('Enter Pressed','Toggle Switch','Data')]
            if p['id']=='oscillatorSync' and style=='sourceRow':
                actions=[ui.action('Mouse Down','Q-Link','Data'),ui.action('Enter Pressed','Toggle Switch','Data')]
            if qlink is not None:
                for action in actions:
                    if mpc_navigation.get(action,'handler')=='Q-Link':
                        mpc_navigation.put(action,'handleName',f'Parameter {qlink}')
            if not screen_link:
                actions=[action for action in actions if mpc_navigation.get(action,'handler')!='Q-Link']
            define(key,[focus]+children,actions)
        return ui.entry(theme.title(p),key,ui.obj(('version',1),('handleName','Data')),f'{x} {y} {w} {h}','Yes','Hide','Always',remap=[('Data',f'Parameter {index}')])
    inactive_controls={}
    inactive_images=set()
    def inactive_knob(node,index,caption,*,fixed_position=None,static_readout=None):
        # Use a FilmStrip Image rather than a Knob. It can display the stored
        # parameter or a default position without enabling gestures or focus.
        get,put=mpc_navigation.get,mpc_navigation.put
        active=get(node,'componentData')
        definition=next(get(row,'value') for row in definitions if get(row,'key')==get(active,'type'))
        children=[]
        for child in get(definition,'componentsData'):
            component=get(child,'componentData')
            kind=get(component,'type')
            if kind=='Focus':continue
            if kind=='Label':
                label_copy=deepcopy(child)
                if static_readout is not None and get(component,'name')=='value':
                    data=get(get(label_copy,'componentData'),'data')
                    put(data,'type','Text')
                    put(data,'handleName',mpc_static_panels.STATIC_TEXT_HANDLE)
                    put(data,'text',static_readout)
                children.append(label_copy)
                continue
            if kind!='Knob':raise ValueError('Unexpected child in a disabled knob: '+kind)
            bounds=get(get(child,'bounds'),'bounds')
            _,_,size,height=map(int,bounds.split())
            if size!=height:raise ValueError('Disabled knob requires square bounds')
            asset=f'inactive-knob-{size}.png'
            if asset not in inactive_images:
                strip=Image.new('RGBA',(size,size*INACTIVE_KNOB_FRAMES))
                for frame in range(INACTIVE_KNOB_FRAMES):
                    draw_rotary(strip,0,frame*size,size,frame/(INACTIVE_KNOB_FRAMES-1),inactive=True)
                strip.save(out/asset,optimize=True)
                inactive_images.add(asset)
            data=ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image',asset),
                        ('numFrames',INACTIVE_KNOB_FRAMES),('handleName',
                            'Data' if fixed_position is None else mpc_native_curves.fixed(fixed_position)))
            children.append(ui.entry('Saved knob position','Image',data,bounds,'No','Show','Always'))
        bounds=get(get(node,'bounds'),'bounds')
        if not any(get(get(child,'componentData'),'name').startswith('name') for child in children):
            _,_,width,_=map(int,bounds.split())
            children.append(label('name',caption,f'0 0 {width} {mpc_source_panels.OSC_LABEL_HEIGHT}',
                                  mpc_source_panels.OSC_LABEL_SIZE,align='horizontallyCentred verticallyCentred'))
        for child in children:
            component=get(child,'componentData')
            if get(component,'type')=='Label':
                put(get(get(component,'data'),'textStyle'),'colour',INACTIVE_KNOB_TEXT)
        # Keep canonical bindings available to previews after the SDK remap.
        inactive_controls[index]=deepcopy(children)
        key='InactiveKnob-'+get(active,'type')
        define(key,children,[],ignore_mouse=True)
        return ui.entry('Inactive '+caption,key,ui.obj(('version',1),('handleName','Data')),
                        bounds,'No','Hide','Always',remap=[('Data',f'Parameter {index}')])

    defined=set()
    byid={p['id']:i for i,p in enumerate(params)}
    for identity,name,title,_,polarity in (() if native_tabs else HEADER_LEVELS):
        define('Header'+name,[label('name',title,'0 1 49 20',12,'fff4f3ef',align='right'),
            label('value',None,'0 20 49 28',12,'fff4f3ef','Value',align='right',unit=params[byid[identity]]['unit']),
            ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-48-{polarity}.png',127),
                     '53 3 42 42','No','Show','Always')],ui.control_actions('knob overlay' if polarity=='uni' else 'knob bipolar'))
    if native_tabs:
        dial_size=MASTER_HEADER[3]
        dial=ui.obj(('version',5),('knobType','GenericNoLabel'),('polarity','UniPolar'),
                    ('dragOrientation','Vertical'),('handleName','Data'))
        define('NativeHeaderMaster',[
            ui.entry('dial','Knob',dial,f'0 0 {dial_size} {dial_size}','No','Show','Always'),
            label('name','Master',' '.join(map(str,MASTER_CAPTION)),22,'fff4f3ef',
                  align='left verticallyCentred'),
            label('value',None,' '.join(map(str,MASTER_VALUE)),20,'fff4f3ef','Value',
                  align='left verticallyCentred',unit=params[byid['project.masterVolume']]['unit']),
        ],[ui.action(event,'Show Overlay','Data','knob overlay') for event in ('Double Click','Enter Pressed')])
    def engine_control(identity,key,title,hint,x,y,width,height):
        compact=height==48
        title_bounds=f'12 3 {width-58} 22' if compact else f'20 12 {width-40} 44'
        value_bounds=f'{width-50} 3 38 22' if compact else f'20 57 {width-40} 50'
        define(key,[
            label('title',title,title_bounds,13 if compact else 28,'fff4f3ef',align='left verticallyCentred'),
            label('setting',None,value_bounds,14 if compact else 36,'fff4f3ef','Value',
                  align='right verticallyCentred' if compact else 'left verticallyCentred'),
            *([label('apply timing',hint,f'12 {height-23} {width-24} 18',12 if compact else 14)] if hint else []),
            ui.entry('focus','Focus',ui.focus_data('ffed2443'),f'0 0 {width} {height}','No','Show','WhenFocussed'),
        ],[ui.action(event,'Toggle Switch','Data') for event in ('Mouse Down','Enter Pressed')],
            background='ff212225' if compact else '00000000')
        return ui.entry(params[byid[identity]]['name'],key,
            ui.obj(('version',1),('handleName','Data')),f'{x} {y} {width} {height}','Yes','Hide','Always',
            remap=[('Data',f'Parameter {byid[identity]}')])
    def graph_image(name,file,bounds,index):
        return ui.entry(name,'Image',ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image',file),('numFrames',128),('handleName',f'Parameter {index}')),bounds,'No','Show','Always')
    def line_segment(name,file,x,y,step,height,kind,channel,point,layer=None,*,sample_stride=1,preview_bank=None,line_width=4):
        # The former per-segment call sites now emit one direct native curve
        # cell for each three intervals. Legacy table-plane transport is retired.
        cell_span=3*sample_stride
        if kind=='table':return []
        if kind=='wave':
            if point not in mpc_native_curves.WAVEFORM_CELL_STARTS:return []
        elif point%cell_span:return []
        points=range(point,point+cell_span+1,sample_stride)
        if preview_bank is None:
            count=graphics.curve_points(kind)
            levels=[byid[graphics.key(0,kind,channel,index)] if index<count
                    else byid[graphics.end_key(kind,channel)] for index in points]
        else:
            levels=[byid[graphics.native_filter_preview_key(preview_bank,channel,index)] for index in points]
        colour='ffd5d8dc' if 'grey' in file else 'ffff304a'
        return [mpc_native_curves.cell(ui,definitions,name,x-1,y,step,height,
            levels,byid[graphics.TIME_KEY],colour,line_width=line_width)]
    def graph_shield(name,bounds):
        return mpc_native_curves.shield(ui,definitions,name,bounds)
    for pi,page in enumerate(pages):
        section=page['section'];sub=subcounts.get(section,0);subcounts[section]=sub+1
        assert sub<8
        surface=theme.surface();static_text=[];static_shapes=[];d=theme.PanelDraw(surface,native_text=static_text,native_shapes=static_shapes)
        branded=native_tabs and not page.get('native_hidden')
        if not branded:
            d.text((26,18),'VIRION',font=font(33,True),fill=WHITE)
        if page.get('fx_groups'):
            d.text((242,25),f'FX {page["fx_stage"]+1} / {len(mpc_extra_panels.NATIVE_FX_PAGES)}',font=font(20,True),fill=WHITE)
        elif page['kind'] in ('settings','settingsadvanced','tiMatrix'):
            d.text((242 if branded else 226,20),page['title'],font=font(30,True),fill=WHITE)
        else:
            d.text((242 if branded else 226,25),page['title'],font=font(20,True),fill=WHITE)
        children=[];rects=[];slots=[];mapping={f'Q-Link {n}':-1 for n in range(1,17)}
        for identity,name,_,x,_ in (() if native_tabs else HEADER_LEVELS):
            children.append(ui.entry(name,'Header'+name,ui.obj(('version',1),('handleName','Data')),
                f'{x} 12 100 48','Yes','Hide','Always',remap=[('Data',f'Parameter {byid[identity]}')]))
        if branded:
            children.append(ui.entry('Master','NativeHeaderMaster',ui.obj(('version',1),('handleName','Data')),
                ' '.join(map(str,MASTER_HEADER)),'Yes','Hide','Always',
                remap=[('Data',f'Parameter {byid["project.masterVolume"]}')]))
        if pi==0 and not native_tabs:
            for identity,key,title,hint,x,width in ENGINE_SETTINGS:
                children.append(engine_control(identity,key,title,hint,x,12,width,48))
        if page['kind']=='performance':
            mpc_main_panel.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,
                children=children,slots=slots,mapping=mapping,define=define,label=label,control=control,
                definitions=definitions,line_segment=line_segment,graph_shield=graph_shield),native_tabs=native_tabs)
        elif page['kind']=='reserved':
            pass
        elif page['kind'] in ('settings','settingsadvanced'):
            if page['kind']=='settingsadvanced':
                handle=f'Parameter {byid["visual.settings.health"]}'
                width,top,bottom=SETTINGS_HEALTH_PANEL
                for title,x,(first,last),name,identity in SETTINGS_HEALTH_LIGHTS:
                    d.panel((x,top,x+width,bottom),radius=8)
                    children.append(label(title+' status',title,f'{x+54} 96 {width-74} 40',28,'fff4f3ef',
                                          align='left verticallyCentred'))
                    for state,colour in SETTINGS_HEALTH_COLOURS:
                        shape=dict(kind='rectangle',fill=colour,outline=None,xy=(x+20,105,x+41,126))
                        lamp,=mpc_static_panels.native_shape_components(ui,[shape],definitions)
                        mpc_navigation.put(mpc_navigation.get(lamp,'componentData'),'name',
                                           f'Settings health light {title} {state}')
                        if state=='warning':
                            mpc_extra_panels.when(lamp,f'RangedEnabling/{first}/{last}/4/{handle}',ui)
                        children.append(lamp)
                    status=label(name,None,f'{x+20} 139 {width-40} 42',32,'fff4f3ef',kind='Value',
                                 align='left verticallyCentred')
                    status_remap=mpc_navigation.get(mpc_navigation.get(status,'handle remapping'),'map')
                    status_remap.append(ui.obj(('key','Data'),('value',f'Parameter {byid[identity]}')))
                    children.append(status)
            if page['kind']=='settings':
                body_start=len(children)
                d.panel((24,92,512,310),radius=8)
                voice=byid['keyMode']
                children.append(control(voice,40,104,456,72,'voice','KEY MODE / LEGATO'))
                slots.append(dict(index=voice,x=40,y=104,w=456,h=72,style='voice',caption='KEY MODE / LEGATO'))
                mapping['Q-Link 13']=voice
                for key,x,width,title,q in (('gain',40,134,'PATCH GAIN',9),
                        ('pan',178,196,'Pan',10),
                        ('tiModulation.portamento',378,118,'GLIDE',14)):
                    index=byid[key]
                    children.append(control(index,x,180,width,124,'mixerMain',title))
                    slots.append(dict(index=index,x=x,y=180,w=width,h=124,style='mixerMain',caption=title))
                    mapping[f'Q-Link {q}']=index
                d.panel((536,92,1256,310),radius=8)
                mpc_pitch_bend_settings.build(SimpleNamespace(ui=ui,byid=byid,control=control,
                    define=define,label=label,children=children,slots=slots,mapping=mapping))
                settings=SimpleNamespace(ui=ui,byid=byid,params=params,draw=d,font=font,
                    children=children,mapping=mapping,define=define,label=label)
                rename_dialog=mpc_soft_knob_settings.build(settings)
                mpc_preset_category_settings.build(settings)
                for node in children[body_start:]:
                    mpc_extra_panels.when(node,mpc_settings_view.gate(settings,0),ui)
                children.append(rename_dialog)
                mpc_soft_destination_picker.build(settings)
            else:
                y,height,width=SETTINGS_ENGINE_ROW
                for x in (24,440,856):
                    d.panel((x,y,x+width,y+height),radius=8)
                for n,(identity,key,title,hint,_,_) in enumerate(ENGINE_SETTINGS):
                    x=440+416*n
                    children.append(engine_control(identity,key,title,'',x,y,width,height))
                    slots.append(dict(index=byid[identity],x=x,y=y,w=width,h=height,style='engineSetting',caption=title))
                index=byid['project.engineWorkers']
                children.append(control(index,24,y,width,height,'settingsWorkers','ENGINE WORKERS'))
                slots.append(dict(index=index,x=24,y=y,w=width,h=height,style='settingsWorkers',caption='ENGINE WORKERS'))
                mapping['Q-Link 12']=index
                d.panel((24,348,1256,608),radius=8)
                children.append(label('Patch complexity title','PATCH COMPLEXITY (EST.)',
                                      '44 356 940 42',30,'fff4f3ef',align='left verticallyCentred'))
                for identity,name,area in SETTINGS_COMPLEXITY_READOUTS:
                    score=identity=='visual.patchComplexity'
                    node=label(name,None,' '.join(map(str,area)),36 if score else 32,'fff4f3ef',kind='Value',
                               align='right verticallyCentred' if score else 'left verticallyCentred')
                    ui_map=mpc_navigation.get(mpc_navigation.get(node,'handle remapping'),'map')
                    ui_map.append(ui.obj(('key','Data'),('value',f'Parameter {byid[identity]}')))
                    children.append(node)
                bar=' '.join(map(str,SETTINGS_COMPLEXITY_BAR))
                children.append(ui.entry('Patch complexity meter','Slider',
                    ui.obj(('version',2),('sliderType','ColourBar'),('direction','Horizontal'),
                           ('backgroundColour','ff393b40'),('outlineColour','ff62666e'),
                           ('valueColour','ffff304a'),('isBipolar',False),
                           ('handleName',f'Invert/Parameter {byid["visual.patchCapacity"]}')),
                    bar,'No','Show','Always'))
                children.append(mpc_native_curves.shield(ui,definitions,'Read-only patch complexity',bar))
        elif page['kind']=='legacyPerformance':
            mpc_extra_panels.browser(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,define=define,label=label,definitions=definitions))
            d.panel((24,156,1256,274),radius=8)
            for n,index in enumerate(page['params']):
                x=24+310*n
                caption=['FILTER 1 CUTOFF','FILTER 1 RES','FILTER 2 CUTOFF','FILTER 2 RES'][n]
                node=control(index,x,162,288,108,'mainfilter',caption)
                for overlay in ('ui.presets.open','ui.presets.categoriesOpen'):
                    mpc_extra_panels.when(node,f'IndexedEnabling/0/2/Parameter {byid[overlay]}',ui)
                children.append(node);slots.append(dict(index=index,x=x,y=162,w=288,h=108,style='mainfilter',caption=caption));mapping[f'Q-Link {5+n}']=index
            rects=['20 160 1236 112']
        elif page['kind']=='envelopepanels':
            auxiliary_banks=[]
            if not native_tabs:
                for key,x,width,style in zip(VOICE_SETTINGS,(24,656),(580,240),('voice','sourceTune')):
                    index=byid[key]
                    children.append(control(index,x,86,width,72,style))
                    slots.append(dict(index=index,x=x,y=86,w=width,h=72,style=style))
            for row,envelope in enumerate(page['envelope_ids']):
                title,prefix=ENVELOPES[envelope]
                panel_x,y,panel_width,height,plot_height=envelope_panel_geometry(row,native_tabs)
                plot_width=panel_width-28
                d.panel((panel_x,y,panel_x+panel_width,y+height),radius=8)
                if native_tabs:
                    d.text((panel_x+14,y+18),title+' ENVELOPE',font=font_at_size(22,True),fill=WHITE,anchor='lm')
                else:
                    d.text((panel_x+14,y+10),title+' ENVELOPE',font=font(21,True),fill=WHITE)
                cy=y+38+plot_height
                control_height=y+height-cy-4 if native_tabs else 104
                d.rounded_rectangle((panel_x+12,y+34,panel_x+panel_width-12,cy),radius=4,fill='#18191d')
                children.append(mpc_main_panel.envelope_component(ui,definitions,byid,prefix,title+' envelope',
                    f'{panel_x+14} {y+36} {plot_width} {plot_height}'))
                keys=envelope_stage_keys(envelope)
                if native_tabs:
                    slope=mpc_main_panel.ENVELOPE_SLOPES[prefix]
                    keys.insert(ENVELOPE_STAGES.index('sustain')+1,slope)
                    keys.extend(key for key in ENVELOPE_AUXILIARIES[envelope] if key!=slope)
                indices=[byid[key] for key in keys]
                pitch=plot_width//len(indices) if native_tabs else 144
                width=pitch if native_tabs else 136
                captions={**dict.fromkeys(mpc_main_panel.ENVELOPE_SLOPES.values(),'SLOPE'),
                          'amplitudeVelocityAmount':'AMP VELOCITY','tiModulation.filterFmDepth':'ENV > FM'}
                for col,index in enumerate(indices):
                    x=panel_x+14+pitch*col
                    caption=captions.get(params[index]['id'])
                    children.append(control(index,x,cy,width,control_height,'envmini',caption))
                    slots.append(dict(index=index,x=x,y=cy,w=width,h=control_height,style='envmini',caption=caption))
                    if col<4:mapping[f'Q-Link {13+col-row*4}']=index
                    else:mapping[f'Q-Link {col+1-row*4}']=index
                bank_x=panel_x+(14 if native_tabs else 10)
                bank_width=4*pitch if native_tabs else plot_width
                rects.append(f'{bank_x} {cy} {bank_width} {control_height+4}')
                if len(indices)>4:
                    auxiliary_banks.append(f'{bank_x+bank_width} {cy} {(len(indices)-4)*pitch} {control_height+4}')
            rects.extend(auxiliary_banks)
        elif mpc_filter_panels.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,define=define,label=label,control=control)):
            pass
        elif page['kind']=='eq':
            mpc_eq_panel.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,
                children=children,slots=slots,mapping=mapping,define=define,label=label,control=control,
                inactive_knob=inactive_knob,norm=norm,definitions=definitions,rects=rects))
        elif mpc_source_panels.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,rects=rects,define=define,label=label,control=control,inactive_knob=inactive_knob,definitions=definitions,line_segment=line_segment,graph_shield=graph_shield),native_tabs=native_tabs):
            pass
        elif mpc_ti_matrix.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,font=font,children=children,slots=slots,mapping=mapping,define=define,native_tabs=native_tabs)):
            pass
        elif mpc_extra_panels.build(SimpleNamespace(ui=ui,byid=byid,page=page,sub=sub,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,rects=rects,define=define,label=label,control=control,graph_image=graph_image,line_segment=line_segment,graph_shield=graph_shield)):
            pass
        else:
            if page['kind']=='oscillators':
                for osc in range(3):
                    x=24+420*osc;wave=byid[f'oscillator{osc+1}'];tune=byid[f'oscillator{osc+1}Semitones']
                    d.panel((x,88,x+392,584),radius=8)
                    d.rounded_rectangle((x+4,140,x+388,256),radius=5,fill='#18191d')
                    d.rounded_rectangle((x+4,92,x+388,138),radius=4,fill='#18191d')
                    d.line((x+8,198,x+384,198),fill='#383a3b')
                    title=f'WaveSelect{osc}'
                    if title not in defined:
                        defined.add(title)
                        define(title,[label('osc',f'OSC {osc+1}   >','8 2 96 40',19,'fff4f3ef'),label('mode',None,'112 2 266 40',20,'fff4f3ef','Value')],[ui.action('Mouse Down','Show Overlay','Data','menu overlay')])
                    children.append(ui.entry(f'Oscillator {osc+1} mode',title,ui.obj(('version',1),('handleName','Data')),f'{x} 92 392 48','Yes','Show','Always',remap=[('Data',f'Parameter {wave}')]))
                    slots.append(dict(index=wave,x=x,y=92,w=392,h=48,style='mode'))
                    mapping[f'Q-Link {16-4*osc}']=wave
                    if page.get('table3d'):
                        d.rounded_rectangle((x+4,140,x+388,368),radius=5,fill='#18191d')
                        for layer in range(5):
                            xx=x+32+(4-layer)*14;yy=146+layer*24
                            for point in range(32):children.extend(line_segment(f'Table {osc+1} plane {layer} line {point}','table-line-grey.png',xx+point*8,yy,8,112,'table',osc,point,layer))
                        for point in range(64):children.extend(line_segment(f'Table {osc+1} active line {point}','table-line-red.png',x+32+point*4,242,4,112,'table',osc,point,5))
                        d.line((x+344,258,x+288,354),fill='#41474c');d.line((x+88,258,x+32,354),fill='#41474c')
                        d.text((x+12,350),'SCAN',font=font(12),fill=MUTED)
                        children.append(ui.entry(f'Wavetable {osc+1} scan editor','XYPad',ui.obj(('version',1),('xPositionHandle',f'Parameter {byid[f"wavetable{osc}.position"]}'),('yPositionHandle',f'Parameter {byid[f"wavetable{osc}.id"]}'),('image','puck-red.png')),f'{x+4} 142 384 224','No','Show','Always'))
                    else:
                        for point in range(96):children.extend(line_segment(f'Osc {osc+1} line {point}','wave-line.png',x+4+point*4,142,4,112,'wave',osc,point))
                        for mode in range(6):
                            xp=byid[f'wavetable{osc}.position'] if mode==4 else byid[f'classic{osc}.shape'] if mode==5 else byid['pulseWidth2' if osc==1 else 'pulseWidth'] if mode==2 else wave
                            yp=byid[f'wavetable{osc}.id'] if mode==4 else byid[f'classic{osc}.id'] if mode==5 else tune
                            children.append(ui.entry(f'Osc {osc+1} visual editor mode {mode}','XYPad',ui.obj(('version',1),('xPositionHandle',f'Parameter {xp}'),('yPositionHandle',f'Parameter {yp}'),('image','puck-red.png')),f'{x+4} 142 384 112','No','Hide','Always',invalidating=[f'IndexedEnabling/{mode}/6/Parameter {wave}']))
                for n,index in enumerate(page['params']):
                    if page.get('table3d'):
                        osc,row=divmod(n,5);x=32+420*osc+128*(row%3);y=386+96*(row//3);w=120;h=90;style='wtmini'
                    else:
                        osc,row=divmod(n,4);x=32+420*osc+192*(row%2);y=280+146*(row//2);w=176;h=132;style='oscmini'
                    children.append(control(index,x,y,w,h,style));slots.append(dict(index=index,x=x,y=y,w=w,h=h,style=style))
                    if row<4:mapping[f'Q-Link {13+osc-4*row}']=index
                rects=[] if page.get('table3d') else [f'{28+420*osc} 276 376 286' for osc in range(3)]+['24 92 1232 48']
            if page['kind']=='filterpanels':
                panel_width=mpc_filter_panels.NATIVE_PANEL_WIDTH if native_tabs else 604
                control_width,control_pitch=(112,120) if native_tabs else (136,144)
                plot_line_width=mpc_filter_panels.DETAIL_LINE_WIDTH
                filter_layers=[(None,'','curve',graphics.filter_sample_points(native_tabs))]
                if native_tabs:
                    page['native_filter_curve']=True
                    filter_layers.extend((bank,f'Preview{letter}',f'preview {letter}',graphics.NATIVE_FILTER_PREVIEW_POINTS)
                                         for bank,letter in enumerate('AB'))
                shared_filter_controls=set()
                def filter_control(index,f,position,title,style='filtermini',link_state=None,filter_modes=None,targets=None,
                                   component_index=None,caption_parameter=None,bounds=None,linked_driver=False):
                    if bounds is None:
                        xx=mpc_filter_panels.filter_panel_x(f,native_tabs=native_tabs)+14+control_pitch*(position%4)
                        bounds=xx,(380,496)[position//4],control_width,110
                    xx,yy,width,height=bounds
                    shared=component_index is not None
                    if shared:style='sharedKnob'
                    if not shared or component_index not in shared_filter_controls:
                        cutoff2_indices=(byid['cutoff2Hz'],byid['filter1.graph.offset'])
                        qlink=byid['ui.filter2.cutoffOrOffset'] if native_tabs and f==1 and index in cutoff2_indices else None
                        node=control(component_index if shared else index,*bounds,style,
                                     caption_parameter if shared else title,qlink=qlink)
                        if link_state is not None and not shared:mpc_extra_panels.when(node,f'IndexedEnabling/{link_state}/2/Parameter {byid["filterCutoffLink"]}',ui)
                        if filter_modes is not None:
                            mpc_extra_panels.when(node,mpc_filter_panels.mode_gate(f,filter_modes,byid),ui)
                        if linked_driver:
                            mpc_extra_panels.when(node,mpc_filter_panels.mode_gate(1,mpc_filter_panels.ACTIVE_MODES,byid),ui)
                        children.append(node)
                        if shared:shared_filter_controls.add(component_index)
                    slot=dict(index=index,x=xx,y=yy,w=width,h=height,style=style,caption=title,filter=f,link_state=link_state,filter_modes=filter_modes)
                    if linked_driver:slot['linked_driver']=True
                    if shared:slot.update(component_index=component_index,caption_parameter=caption_parameter)
                    if targets:slot['targets']=targets
                    slots.append(slot)
                for f in range(2):
                    x=mpc_filter_panels.filter_panel_x(f,native_tabs=native_tabs)
                    d.panel((x,88,x+panel_width,616),radius=8)
                    plot_x,plot_y,plot_width,plot_height=mpc_filter_panels.detail_plot_bounds(f,native_tabs=native_tabs)
                    visible_height=mpc_filter_panels.response_viewport_height(plot_height,plot_line_width)
                    mode=byid[f'filter{f+1}Mode'];selector=f'FilterMode{f}'
                    mode_link=byid[f'ui.choice.filter{f+1}Mode.cursor'] if native_tabs else mode
                    title_width,mode_x,mode_width=(138,146,156) if native_tabs else (170,192,166)
                    header_width=panel_width-12
                    define(selector,[label('filter',f'FILTER {f+1}   >',f'8 2 {title_width} 40',21,'fff4f3ef'),label('mode',None,f'{mode_x} 2 {mode_width} 40',21,'fff4f3ef','Value')],
                           [ui.action('Mouse Down','Q-Link',f'Parameter {mode_link}'),ui.action('Mouse Down','Show Overlay','Data','menu overlay')])
                    children.append(ui.entry(f'Filter {f+1} mode',selector,ui.obj(('version',1),('handleName','Data')),f'{x+6} 92 {header_width} 48','Yes','Show','Always',remap=[('Data',f'Parameter {mode}')]))
                    slope_x,slope_width=(x+316,140) if native_tabs else (x+370,188)
                    children.append(label(f'Filter {f+1} effective slope',None,f'{slope_x} 94 {slope_width} 40',17,'ffb8bac0',
                        kind='Value',align='right verticallyCentred',value_parameter=byid[f'visual.filter{f}.response']))
                    slots.append(dict(index=mode,x=x+6,y=92,w=header_width,h=48,style='mode'));mapping[f'Q-Link {15+f}']=mode_link
                    d.rounded_rectangle((plot_x-2,plot_y-2,plot_x+plot_width,plot_y+plot_height+2),radius=4,fill='#18191d')
                    d.rounded_rectangle((x+6,92,x+panel_width-6,140),radius=4,fill='#18191d')
                    available=byid[f'visual.filter{f}.available']
                    for layer,(bank,suffix,caption,points) in enumerate(filter_layers):
                        curves=[]
                        layer_name=f'Filter {f+1}'+(f' {caption}' if suffix else '')
                        for cell in range(0,len(points)-1,3):
                            point=points[cell]
                            stride=points[cell+1]-point
                            offset=mpc_filter_panels.detail_plot_offset(point,native_tabs=native_tabs)
                            next_offset=mpc_filter_panels.detail_plot_offset(point+stride,native_tabs=native_tabs)
                            curves.extend(line_segment(f'{layer_name} line {point}',
                                'filter-detail-red.png' if f==0 else 'filter-detail-grey.png',
                                offset,0,next_offset-offset,plot_height,'filter',f,point,sample_stride=stride,
                                preview_bank=bank,line_width=plot_line_width))
                        curves.append(graph_shield(f'{layer_name} readonly graph',f'0 0 {plot_width} {plot_height}'))
                        curve_key=f'FilterResponse{suffix}{f}'
                        definitions.append(ui.obj(('key',curve_key),('value',
                            ui.component_definition([],curves,'00000000',ignore_mouse=True))))
                        gates=[f'IndexedEnabling/1/2/Parameter {available}']
                        if native_tabs:gates.append(f'IndexedEnabling/{layer}/3/Parameter {byid["visual.filter.frame"]}')
                        children.append(ui.entry(f'Filter response {caption}',curve_key,
                            ui.obj(('version',1),('handleName','Data')),f'{plot_x} {plot_y} {plot_width} {visible_height}',
                            'No','Show','Always',remap=[('Data',f'Parameter {available}')],invalidating=gates))
                    unavailable_y=plot_y+(plot_height-48)//2
                    unavailable=label('Unavailable filter model','ANALOG MODEL UNAVAILABLE',f'{x+56} {unavailable_y} {panel_width-104} 48',21,'ffb8bac0')
                    mpc_extra_panels.when(unavailable,f'IndexedEnabling/0/2/Parameter {available}',ui);children.append(unavailable)
                    readout_bounds=mpc_filter_panels.detail_readout_bounds(f,native_tabs=native_tabs)
                    visibility=mpc_filter_panels.native_mode_groups(f) if native_tabs else (None,)
                    for key,bounds in zip(('cutoff','q'),readout_bounds,strict=True):
                        for modes in visibility:
                            readout=label('Effective '+key,None,' '.join(map(str,bounds)),17 if native_tabs else 13,
                                          'ffb8bac0','Value',unit='Hz' if key=='cutoff' else 'Q')
                            remap=next(v for k,v in readout if k=='handle remapping');remap[:]=ui.obj(('version',1),('map',[ui.obj(('key','Data'),('value',f'Parameter {byid[f"visual.filter{f}.{key}"]}'))]))
                            if modes:mpc_extra_panels.when(readout,mpc_filter_panels.mode_gate(f,modes,byid),ui)
                            children.append(readout)
                    cutoff=byid['cutoff2Hz' if f else 'cutoffHz'];reso=byid['resonance2Q' if f else 'resonanceQ']
                    amount=byid[mpc_filter_panels.FILTER_ENVELOPE_AMOUNT_CONTROLS[f] if native_tabs else
                                f'filter{f+1}EnvelopeOctaves']
                    if native_tabs:
                        for item in mpc_filter_panels.native_controls(f):
                            identity=item.pop('identity')
                            if byid[identity]==amount:
                                item['targets']=tuple(f'filter{f+1}{suffix}' for suffix in ('EnvelopeOctaves','EnvelopePositive'))
                            targets=[byid[key] for key in item.pop('targets',())]
                            item.setdefault('style','filterDetail')
                            filter_control(byid[identity],f,0,targets=targets,**item)
                    else:
                        if f:
                            binding=dict(component_index=byid['ui.filter2.cutoffOrOffset'],
                                         caption_parameter=byid['ui.filter2.cutoffOrOffset.caption'])
                            filter_control(cutoff,f,0,'CUTOFF',link_state=0,**binding)
                            filter_control(byid['filter1.graph.offset'],f,0,'OFFSET',link_state=1,
                                           targets=[byid['filter2OffsetSemitones']],**binding)
                        else:filter_control(cutoff,f,0,'CUTOFF')
                        filter_control(reso,f,1,'RES')
                        filter_control(amount,f,2,'ENV AMOUNT')
                        filter_control(byid[f'filter{f+1}EnvelopePositive'],f,3,'ENV POLARITY','filterSelect')
                        filter_control(byid[f'filter{f+1}KeyTracking'],f,4,'KEYFOLLOW')
                        filter_control(byid[f'filter{f+1}VelocityEnvelope'],f,5,'VEL > ENV')
                        filter_control(byid[f'filter{f+1}VelocityResonance'],f,6,'VEL > RES')
                        if f:filter_control(byid['filterCutoffLink'],f,7,'CUTOFF LINK','sourceRow')
                        else:filter_control(byid['oscillatorSectionGain'],f,7,'OSC VOLUME',filter_modes=mpc_filter_panels.ANALOG_MODES)
                    for q,index in [(9+f,reso),(5+f,amount),(1+f,byid[f'filter{f+1}KeyTracking'])]:mapping[f'Q-Link {q}']=index
                    if native_tabs:
                        for slot,suffix in ((3,'VelocityEnvelope'),(7,'VelocityResonance')):
                            mapping[f'Q-Link {slot+f}']=byid[f'filter{f+1}{suffix}']
                    if f==0:mapping['Q-Link 13']=cutoff
                    # On the native page two banks span the common and side
                    # panels. The selected control gets its own focus outline.
                    if not native_tabs:rects.append(f'{x-4} 84 612 532')
                if native_tabs:
                    mpc_filter_panels.build_common(d,font,byid,control,children,slots,mapping)
            if page['kind']=='filtergraph':
                d.text((28,94),'STATIC RESPONSE  ·  RED: FILTER 1   GREY: FILTER 2',font=font(17,True),fill=WHITE)
                for f in range(2):
                    for point in range(192):children.append(graph_image(f'Filter {f+1} response {point}','filter-red.png' if f==0 else 'filter-grey.png',f'{64+point*6} 144 6 156',byid[f'visual.filter.{f}.{point}']))
            for n,index in enumerate(page['params'] if page['kind'] not in ('oscillators','filterpanels') else []):
                row,col=divmod(n,4);x=24+310*col
                compact=page['kind'] in ('oscillators','filtergraph');y=(280+76*row if page['kind']=='oscillators' else 326+80*row) if compact else 94+122*row
                if index is None:
                    continue
                height=70 if compact else 110
                d.panel((x-3,y-3,x+291,y+height+3),radius=8)
                children.append(control(index,x,y,288,height,'compact' if compact else 'normal'));slots.append(dict(index=index,x=x,y=y,w=288,h=height,style='compact' if compact else 'normal'))
                mapping[f'Q-Link {13+col-row*4}']=index
            for row in range(math.ceil(len(page['params'])/4) if page['kind'] not in ('oscillators','filterpanels') else 0):
                columns=[n%4 for n,index in enumerate(page['params']) if n//4==row and index is not None]
                if columns:
                    ry=(277+76*row if page['kind']=='oscillators' else 321+80*row) if compact else 86+122*row
                    rh=(76 if page['kind']=='oscillators' else 80) if compact else 126
                    rects.append(f'{16+310*min(columns)} {ry} {304+310*(max(columns)-min(columns))} {rh}')
        # Header controls and page controls fit inside the 1280 x 628 host area.
        for slot in slots:
            assert slot['x']>=0 and slot['y']>=0 and slot['x']+slot['w']<=1280 and slot['y']+slot['h']<=628
        bg=f'page-{pi:02d}.png';panel=mpc_static_panels.save_panel(surface,static_text,out,bg,font_at_size,native_shapes=static_shapes)
        artwork=mpc_static_panels.native_components(ui,panel,definitions)
        if branded:
            data=ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image',HEADER_BRANDING))
            artwork.append(ui.entry('Native panel brand marks','Image',data,
                ' '.join(map(str,branding)),'No','Show','Always'))
        root=ui.component_definition([],artwork+children,'ff141517')
        tabs.append(ui.obj(('version',1),('tabName',section if sub==0 else f'{section} {sub+1}'),('fnKeyIndex',section_names.index(section)),('fnKeySubIndex',sub),('componentDefinition',root),('qlinkBoundsData',rects)))
        bank_direction='Column' if page.get('combined_sources') or page['kind'] in ('oscillators','filterpanels','lfopanels') else 'RowTopDown'
        if native_tabs and (page['kind']=='performance' or page.get('source_ids')==[0,1]):bank_direction='Row'
        qlinks.append(ui.obj(('Tab',section_names.index(section)+1),('SubTab',sub+1),('Bank Direction',bank_direction),('Q-Links',ui.Obj(list(mapping.items())))))
        layout.append(dict(**page,slots=slots,**panel,function_key=section_names.index(section),subtab=sub,qlink_rects=rects,bank_direction=bank_direction))
    selector_count=mpc_control_theme.install(ui,definitions,tabs,layout,params,out,label)
    page_qlink_targets=mpc_navigation.write_header(PROJECT/'src/Navigation.hpp',layout,qlinks,params,native_tabs=native_tabs)
    mpc_choice_panels.install(ui,definitions,tabs,params,label,out,font,native_tabs=native_tabs)
    native_controls(ui,definitions,tabs)
    if native_tabs:
        tabs,qlinks,section_names=mpc_navigation.install_native(ui,definitions,tabs,qlinks,layout,params)
        mpc_control_theme.install_parameter_focus(ui,definitions,tabs,params)
    else:
        tabs,qlinks,section_names=mpc_navigation.install(ui,definitions,tabs,page_qlink_targets,layout,params,out,label)
    replacements=[
        ui.obj(('key',f'Parameter {i}'),('value',p['choices'] if 'menuValues' in p else
               p.get('menuChoices',p.get('choices',['Off','On']))))
        for i,p in enumerate(params)
        if not (p.get('retired') or p.get('hostHidden'))
        and (not native_tabs or p.get('nativeMpcAliasRequired',True))
        and p['id'] not in ('visual.frame','visual.filter.preview','visual.filter.frame','visual.settings.voiceSteal')
        and (p['kind'] in ('choice','bool') or p.get('menuChoices'))]
    if native_tabs:
        if not params[byid['visual.settings.health']].get('menuChoices'):
            replacements.append(ui.obj(('key',f'Parameter {byid["visual.settings.health"]}'),
                                       ('value',list(SETTINGS_HEALTH_CHOICES))))
        arp_detents=['OFF']+[str(value) for value in range(128)]
        replacements.extend(ui.obj(('key',f'Parameter {byid[f"ui.arp.velocity.{step}"]}'),
                                   ('value',arp_detents)) for step in range(32))
        # The MPC takes its hardware step size from the skin. An increment
        # moves down the list in browse order.
        for identity in ('browser.cursor','ui.choice.shared.cursor','ui.softDestinationPicker.cursor'):
            cursor=byid[identity]
            detents=int(params[cursor]['max'])+1
            replacements.append(ui.obj(('key',f'Parameter {cursor}'),
                                       ('value',[str(rank) for rank in range(1,detents+1)])))
    tui=ui.obj(('pageData',ui.obj(('version',1),('componentDefinitions',ui.obj(('version',2),('importFiles',[]),('localComponentDefinitions',definitions))),
        ('replacementStrings',replacements),('info',ui.obj(('version',1),('type','CompleteDescription'))),('tabs',tabs))))
    if native_tabs:bind_native_mpc_parameters(tui,qlinks,params)
    if native_tabs:
        program={f'Q-Link {n}':byid[f'ui.qlink.{7+n}'] if n<=3 else 0 if n==9 else -1
                 for n in range(1,17)}
        aliases=graphics.native_mpc_parameter_aliases(params)
        program={key:aliases.get(index,index) for key,index in program.items()}
    else:
        program={f'Q-Link {n}':0 if n==9 else -1 for n in range(1,17)}
    q=ui.obj(('version',4),('info',ui.obj(('version',1),('type','CompleteDescription'))),('Screen Mode Q-Links',ui.obj(('version',4),('map',qlinks))),('Program Mode Q-Links',ui.Obj(list(program.items()))))
    (out/'TUI.json').write_text(dump_tui(ui,tui)+'\n');(out/'Q-Links.json').write_text(ui.dump_json(q)+'\n')
    report=mpc_native_curves.inventory(json.loads(dump_tui(ui,tui))['pageData'])
    referenced=ui.referenced_images(tui,set())
    report['referenced_png_files']=len(referenced)
    report['decoded_png_bytes']=0
    for name in referenced:
        with Image.open(out/name) as asset:report['decoded_png_bytes']+=asset.width*asset.height*4
    (ROOT/'build/native-curve-inventory.json').write_text(json.dumps(report,indent=2)+'\n')
    (PROJECT/'skin-layout.json').write_text(json.dumps(layout,indent=2)+'\n')
    render_previews(out,previews,layout,params,section_names,native_tabs=native_tabs,branding=branding,
                    inactive_controls=inactive_controls)
    print(f'Built {len(tabs)} pages, {len(section_names)} sections, {len(params)} bound parameters and {selector_count} shared dropdowns at 1280 x 628.')


def render_previews(skins,out,pages,params,sections,*,native_tabs,branding,inactive_controls):
    rendered=PROJECT/'build/preview-values.json'
    actual=json.loads(rendered.read_text()) if rendered.exists() else {}
    values=actual.get('values',[])
    params=[dict(p,default=values[i] if i<len(values) else p['default']) for i,p in enumerate(params)]
    byid={p['id']:i for i,p in enumerate(params)}
    assets={}
    def paste(im,name,x,y,pos=None,fh=None,frames=127,size=None):
        # Native control sketches keep the preview geometry useful without
        # loading obsolete themed filmstrips. The MPC supplies their real theme.
        knob=re.fullmatch(r'knob-(\d+)-(bi|uni)\.png',name)
        if knob:
            draw_rotary(im,x,y,int(knob[1]),float(pos or 0),bipolar=knob[2]=='bi')
            return
        if name.startswith('fader-') or name=='chip-fader.png':
            width=100 if name=='chip-fader.png' else int(re.search(r'\d+',name)[0]);height=48 if name=='chip-fader.png' else 40
            if name=='chip-fader.png':y+=24;height=24
            draw=ImageDraw.Draw(im);draw.rectangle((x,y,x+width-1,y+height-1),fill='#18191d',outline='#62666e')
            draw.rectangle((x+1,y+1,x+max(1,round((width-2)*float(pos or 0))),y+height-2),fill=RED)
            return
        if name.startswith('step-velocity-'):
            height=fh or 112
            draw=ImageDraw.Draw(im);draw.rectangle((x,y,x+71,y+height-1),fill='#18191d',outline='#62666e')
            fill_height=round((height-2)*float(pos or 0))
            if fill_height:draw.rectangle((x+1,y+height-1-fill_height,x+70,y+height-2),fill=RED if '-on.' in name else '#62666e')
            return
        if name not in assets:
            with Image.open(skins/name) as source:assets[name]=source.convert('RGBA')
        asset=assets[name]
        if pos is not None:
            fh=fh or asset.width;frame=min(frames-1,max(0,round(pos*(frames-1))));asset=asset.crop((0,frame*fh,asset.width,(frame+1)*fh))
        if size is not None and asset.size!=size:asset=asset.resize(size,Image.Resampling.LANCZOS)
        im.paste(asset,(x,y),asset)
    def render_inactive_knob(im,draw,slot,parameter,pulse_region=None):
        for child in inactive_controls[slot['index']]:
            component=dict(mpc_navigation.get(child,'componentData'))
            data=dict(component['data'])
            x,y,w,h=map(int,mpc_navigation.get(mpc_navigation.get(child,'bounds'),'bounds').split())
            x+=slot['x'];y+=slot['y']
            if component['type']=='Image':
                position=slot.get('inactive_position',norm(parameter))
                paste(im,data['image'],x,y,position,frames=data['numFrames'])
                continue
            if component['name'] in ('name 0','name 1') and int(component['name'][-1])!=pulse_region:
                continue
            text=value(parameter) if data['type']=='Value' else data['text']
            text_style=dict(data['textStyle'])
            styling=dict(text_style['font'])
            size=int(styling['height'])
            draw.text((x+w/2,y+h/2),text,font=font_at_size(size,styling.get('style')=='Bold'),
                      fill='#'+text_style['colour'][-6:],anchor='mm')

    def line_preview(im,file,x,y,height,kind,channel,point,layer=None,*,sample_stride=1):
        if kind=='table':return
        # Layout previews use the recovered native handle-centre rounding.
        # The MPC's native clipping/antialiasing remains a device acceptance item.
        p=params[byid[graphics.key(0,kind,channel,point)]]
        next_point=point+sample_stride
        next_key=graphics.key(0,kind,channel,next_point) if next_point<graphics.curve_points(kind) else graphics.end_key(kind,channel)
        q=params[byid[next_key]]
        y0=y+mpc_native_curves.native_y(norm(p),height)
        y1=y+mpc_native_curves.native_y(norm(q),height)
        match=re.search(r'-(\d+)\.png$',file)
        step=int(match[1]) if match else 2 if file.startswith('filter-detail-') else 4 if file in ('wave-overview.png','wave-line.png','table-line-red.png') else 8 if file in ('table-selected-wide.png','table-line-grey.png') else 6
        colour='#d5d8dc' if 'grey' in file else '#727c85' if kind=='table' and layer!=5 else '#ff304a'
        ImageDraw.Draw(im).line([(x-.5,y0),(x+step*sample_stride-.5,y1)],fill=colour,width=4)
    pages=list(pages)
    sources=[p for p in pages if p['kind']=='sources' and p['source_ids']]
    for key,title in [('table_values','WAVETABLE'),('grain_values','GRAIN / FORMANT')]:
        if actual.get(key):
            for source in sources:
                if 2 not in source['source_ids'] or not source.get('native_source_viewport'):
                    pages.append(dict(source,preview_values=key,title=source['title']+' — '+title))
    overview=next((p for p in pages if p.get('main_overview') or (p['title']=='OSC MIX' and p.get('native_source_viewport'))),None)
    if overview is not None and actual.get('table_values'):
        pages.append(dict(overview,preview_values='table_values',title='PERFORMANCE — WAVETABLES'))
    for n,page in enumerate(pages):
        if page.get('native_hidden'):continue
        sample=actual.get(page.get('preview_values','values'),[])
        params=[dict(p,default=sample[i] if i<len(sample) else p['default']) for i,p in enumerate(json.loads((PROJECT/'parameters.json').read_text()))]
        if native_tabs:
            for number,knob in enumerate(mpc_filter_panels.FILTER_ENVELOPE_AMOUNT_CONTROLS,1):
                amount=params[byid[f'filter{number}EnvelopeOctaves']]['default']
                positive=params[byid[f'filter{number}EnvelopePositive']]['default']
                params[byid[knob]]['default']=amount if positive else -amount
        for osc in range(3):
            dual=params[byid[f'source{osc}.classic.waveOrWidth']]
            if params[byid[f'source{osc}.classic.pulseRegion']]['default']<.5:
                position=dual['default']*63;wave=int(position)+1;blend=round((position-int(position))*100)
                dual['classic_dual_text']=f'{wave} / {min(wave+1,64)} {blend}%' if 0<blend<100 else f'{wave+(blend==100)} '+('Sine' if wave+(blend==100)==1 else 'Triangle' if wave+(blend==100)==2 else 'Spectral')
            else:dual['classic_dual_text']=f"{50+dual['default']*50:.1f}%"
        im=Image.open(skins/page['background']).convert('RGBA');d=ImageDraw.Draw(im)
        if branding:
            paste(im,HEADER_BRANDING,*branding[:2])
            x,y,_,dial_size=MASTER_HEADER
            master=params[byid['project.masterVolume']]
            draw_rotary(im,x,y,dial_size,norm(master))
            for bounds,text,size,bold in ((MASTER_CAPTION,'Master',22,True),
                                          (MASTER_VALUE,value(master),20,False)):
                left,top,_,height=bounds
                d.text((x+left,y+top+height/2),text,font=font(size,bold),fill=WHITE,anchor='lm')
        for slot in page['slots']:
            if slot.get('region') is not None and round(params[byid[f"source{slot['source']}.classic.pulseRegion"]]['default'])!=slot['region']:continue
            if slot.get('detail_state') is not None and round(params[byid['ui.filter.settings']]['default'])!=slot['detail_state']:continue
            if slot.get('family') is not None:
                osc=slot['source']
                key=mpc_source_grid.mode_id(osc) if native_tabs else f'source{osc}.algorithm'
                if round(params[byid[key]]['default'])!=slot['family']:
                    if native_tabs and osc==2 and slot['index'] in inactive_controls:
                        region=round(params[byid['source2.classic.pulseRegion']]['default'])
                        render_inactive_knob(im,d,slot,params[slot['index']],region)
                    continue
            if slot.get('osc2_modes') is not None:
                low,high=slot['osc2_modes']
                if not low<=round(params[byid['source1.algorithm']]['default'])<=high:continue
            if slot.get('mode') is not None and round(params[byid[f"oscillator{slot['source']+1}"]]['default'])!=slot['mode']:continue
            if slot.get('link_state') is not None and round(params[byid['filterCutoffLink']]['default'])!=slot['link_state']:continue
            if slot.get('filter_modes') is not None and round(params[byid[f"filter{slot['filter']+1}Mode"]]['default']) not in slot['filter_modes']:continue
            if slot.get('linked_driver') and round(params[byid['filter2Mode']]['default'])==mpc_filter_panels.BYPASS:continue
            p=params[slot['index']];x=slot['x'];y=slot['y'];w=slot['w'];style=slot['style']
            if 'eq_band_enabled' in slot and not params[slot['eq_band_enabled']]['default']:
                continue
            if style in ('mode','fxmini','fxheader','fxenable','fxswitch','chip','arpSetting','modSelect','modDepth','browser','source.mode','source.tableSelector','subWaveSwitch','filterChoice') or style.startswith('step.'):continue
            if style=='sourceFMMode':
                h=slot['h']
                d.rectangle((x+mpc_source_panels.FM_MODE_VALUE_X-12,y,x+w-1,y+h-1),fill='#18191d')
                d.text((x+12,y+h/2),slot['caption'],font=font(mpc_source_panels.OSC_PICKER_LABEL_SIZE,True),fill=MUTED,anchor='lm')
                d.text((x+mpc_source_panels.FM_MODE_VALUE_X,y+h/2),value(p),font=font(mpc_source_panels.OSC_LABEL_SIZE),fill=WHITE,anchor='lm')
                d.text((x+w-28,y+h/2),'v',font=font(mpc_source_panels.OSC_PICKER_LABEL_SIZE),fill=WHITE,anchor='lm')
            elif style=='filterSelect':
                d.text((x+w/2,y+11),slot.get('caption') or theme.title(p),font=font(14),fill=WHITE,anchor='mm')
            elif style=='mixerSelect':
                d.text((x+12,y+24),slot['caption'],font=font(16),fill=WHITE,anchor='lm');d.text((x+132,y+24),value(p),font=font(20),fill=WHITE,anchor='lm');d.text((x+248,y+24),'v',font=font(18),fill=WHITE,anchor='lm')
            elif slot.get('oscillator_dial'):
                dial_y,diameter,value_y,value_height=mpc_source_panels.oscillator_dial_geometry(w,slot['h'])
                caption=slot.get('caption') or theme.title(p)
                if style=='classicDual':
                    region=f"source{slot['source']}.classic.pulseRegion"
                    caption='PULSE WIDTH' if params[byid[region]]['default']>=.5 else 'WAVE TYPE'
                if style!='classicShape':
                    bold=style!='classicDual'
                    size=label_size(mpc_source_panels.OSC_LABEL_SIZE,w,dial_y,caption,bold)
                    d.text((x+w/2,y+dial_y/2),caption,
                           font=font_at_size(size,bold),fill=WHITE,anchor='mm')
                if p['kind']=='bool':
                    face=mpc_extra_panels.FX_SWITCH_ON if p['default'] else mpc_extra_panels.FX_SWITCH_OFF
                    paste(im,face,x+(w-100)//2,y+26)
                else:
                    bipolar=p['min']<0 or p.get('nativePitchAxis') in (0,1,3,5,7) or p.get('nativeDistortionAxis')==4 or p['id'] in ('oscillatorMix','tiModulation.noiseColor','tiModulation.unisonLfoPhase')
                    paste(im,f'knob-{diameter}-{"bi" if bipolar else "uni"}.png',
                          x+(w-diameter)//2,y+dial_y,norm(p))
                    size=min(readable_size(mpc_source_panels.OSC_VALUE_SIZE),value_height-4)
                    d.text((x+w/2,y+value_y+value_height/2),value(p),font=font_at_size(size),fill=WHITE,anchor='mm')
            elif style=='eqDetail':
                eq=mpc_eq_panel
                diameter=eq.DIAL_SIZE
                caption=slot['caption']
                size=label_size(eq.CAPTION_SIZE,w,eq.CAPTION_HEIGHT,caption,bold=True)
                d.text((x+w/2,y+eq.CAPTION_HEIGHT/2),caption,
                       font=font_at_size(size,True),fill=WHITE,anchor='mm')
                paste(im,f'knob-{diameter}-{"bi" if p["min"]<0 else "uni"}.png',
                      x+(w-diameter)//2,y+eq.CAPTION_HEIGHT,norm(p))
                d.text((x+w/2,y+eq.VALUE_Y+eq.VALUE_HEIGHT/2),value(p),
                       font=font(eq.VALUE_SIZE),fill=WHITE,anchor='mm')
            elif style=='lfoControl':
                lfo=mpc_extra_panels
                caption=slot['caption']
                size=label_size(lfo.LFO_CAPTION_SIZE,w,lfo.LFO_CAPTION_HEIGHT,caption,bold=True)
                d.text((x+w/2,y+lfo.LFO_CAPTION_HEIGHT/2),caption,
                       font=font_at_size(size,True),fill=WHITE,anchor='mm')
                if p['kind']=='bool':
                    width,_=lfo.LFO_SWITCH_SIZE
                    paste(im,lfo.LFO_SWITCH_FACES[bool(p['default'])],x+(w-width)//2,y+lfo.LFO_SWITCH_Y)
                else:
                    diameter=lfo.LFO_DIAL_SIZE
                    paste(im,f'knob-{diameter}-uni.png',x+(w-diameter)//2,y+lfo.LFO_CAPTION_HEIGHT,norm(p))
                    d.text((x+w/2,y+lfo.LFO_VALUE_Y+lfo.LFO_VALUE_HEIGHT/2),value(p),
                           font=font(lfo.LFO_VALUE_SIZE),fill=WHITE,anchor='mm')
            elif style=='sourceRow':
                overview=w>=168 and slot['h']>=124
                tight=slot['h']<100
                diameter=80 if overview else 48 if tight else 64
                title_size=16 if overview else 12 if w<=mpc_source_grid.SECTION_CONTROL_WIDTH else 14
                caption=slot.get('caption') or theme.title(p)
                d.text((x+w/2,y+(9 if tight else 11)),caption,
                       font=font_at_size(label_size(title_size,w,18 if tight else 22,caption)),fill=WHITE,anchor='mm')
                if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+(w-100)//2,y+26)
                else:paste(im,f'knob-{diameter}-{"bi" if "component_index" not in slot and (p["min"]<0 or p["id"] in ("oscillatorMix","tiModulation.noiseColor","tiModulation.unisonLfoPhase")) else "uni"}.png',x+(w-diameter)//2,y+(20 if overview else 18 if tight else 22),norm(p))
                if p['kind']!='bool' or page['kind'] not in ('oscCommon','lfopanels'):
                    d.text((x+w/2,y+(113 if overview else 75 if tight else 93)),value(p),font=font(14 if tight else 18 if overview or p['kind']=='bool' else 16),fill=WHITE,anchor='mm')
            elif (style in ('source','sourceWide','sourceTune') and p['id']!='tiModulation.portamento'
                  and (p['kind']=='choice' or p.get('menuChoices'))):
                paste(im,f'source-menu-{w}.png',x,y+24)
                d.text((x+10,y+4),slot['caption'],font=font(15),fill=WHITE)
                d.text((x+12,y+24+(slot['h']-24)/2),value(p),font=font(21),fill=WHITE,anchor='lm')
                d.text((x+w-28,y+24+(slot['h']-24)/2),'v',font=font(19),fill=WHITE,anchor='lm')
            elif style=='sourceTune':
                d.text((x+76,y+4),slot.get('caption') or theme.title(p),font=font(15),fill=MUTED)
                paste(im,f'knob-64-{"bi" if p["min"]<0 else "uni"}.png',x,y+6,norm(p))
                d.text((x+76,y+48),value(p),font=font(20),fill=WHITE,anchor='lm')
            elif style=='mainCompact':
                main=mpc_main_panel
                diameter=main.FILTER_KNOB_DIAMETER
                caption=slot['caption']
                bipolar=p['min']<0 and 'component_index' not in slot
                size=label_size(main.KNOB_LABEL_SIZE,w,main.KNOB_LABEL_HEIGHT,caption,True)
                d.text((x+w/2,y+main.KNOB_LABEL_HEIGHT/2),caption,font=font_at_size(size,True),
                       fill=WHITE,anchor='mm')
                paste(im,f'knob-{diameter}-{"bi" if bipolar else "uni"}.png',
                      x+(w-diameter)//2,y+main.KNOB_LABEL_HEIGHT,norm(p))
                d.text((x+w/2,y+main.FILTER_KNOB_VALUE_Y+main.KNOB_VALUE_HEIGHT/2),value(p),
                       font=font(main.KNOB_VALUE_SIZE),fill=WHITE,anchor='mm')
            elif style=='filterDetail':
                top,dial_y,diameter,value_y=mpc_filter_panels.dial_geometry(w,slot['h'])
                caption=slot['caption']
                d.text((x+w/2,y+top+12),caption,font=font_at_size(label_size(20,w,24,caption)),fill=WHITE,anchor='mm')
                polarity='bi' if p['min']<0 or p['id']=='filterBalance' else 'uni'
                paste(im,f'knob-{diameter}-{polarity}.png',x+(w-diameter)//2,y+dial_y,norm(p))
                d.text((x+w/2,y+value_y+13),value(p),font=font(21),fill=WHITE,anchor='mm')
            elif style=='filterLink':
                d.text((x+(w-100)/2,y+slot['h']/2),slot['caption'],font=font(22),fill=WHITE,anchor='mm')
                face=mpc_extra_panels.FX_SWITCH_ON if p['default'] else mpc_extra_panels.FX_SWITCH_OFF
                paste(im,face,x+w-100,y)
            elif style in ('filtermini','sharedKnob'):
                caption=slot.get('caption') or theme.title(p)
                d.text((x+w/2,y+10),caption,font=font_at_size(label_size(14,w,20,caption)),fill=WHITE,anchor='mm')
                paste(im,f'knob-64-{"bi" if "component_index" not in slot and p["min"]<0 else "uni"}.png',x+(w-64)//2,y+22,norm(p))
                d.text((x+w/2,y+99),value(p),font=font(14),fill=WHITE,anchor='mm')
            elif style=='classicShape':
                diameter,dial_y,value_mid,value_size=(48,18,75,14) if slot['h']<100 else (64,22,91,16)
                paste(im,f'knob-{diameter}-uni.png',x+(w-diameter)//2,y+dial_y,norm(p))
                d.text((x+w/2,y+value_mid),value(p),font=font(value_size),fill=WHITE,anchor='mm')
            elif style in ('source','sourceWide','classicDual'):
                caption=slot['caption']
                if style=='classicDual':caption='PULSE WIDTH' if params[byid[f"source{slot['source']}.classic.pulseRegion"]]['default']>=.5 else 'WAVE TYPE'
                title_size=12 if style=='classicDual' and w<=mpc_source_grid.SECTION_CONTROL_WIDTH else 14
                tight=style=='classicDual' and slot['h']<100
                diameter,dial_y,value_mid,value_size=(48,18,75,14) if tight else (64,22,91,16)
                d.text((x+w/2,y+(9 if tight else 11)),caption,
                       font=font_at_size(label_size(title_size,w,18 if tight else 22,caption)),fill=WHITE,anchor='mm')
                if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+(w-100)//2,y+26)
                else:paste(im,f'knob-{diameter}-{"bi" if p["min"]<0 else "uni"}.png',x+(w-diameter)//2,y+dial_y,norm(p))
                d.text((x+w/2,y+value_mid),value(p),font=font(18 if p['kind']=='bool' else value_size),fill=WHITE,anchor='mm')
            elif style in ('mixer','mixerMain'):
                caption=slot['caption'];caption_size=18 if style=='mixerMain' else 16
                d.text((x+w/2,y+13),caption,font=font_at_size(label_size(caption_size,w,26,caption)),fill=WHITE,anchor='mm')
                bipolar=p['min']<0 or p.get('nativePitchAxis') in (0,1,3,5,7) or p.get('nativeDistortionAxis')==4 or p['id']=='oscillatorMix' or p['id'] in mpc_pitch_bend_settings.RANGES
                paste(im,f'knob-80-{"bi" if bipolar else "uni"}.png',x+(w-80)//2,y+26,norm(p))
                d.text((x+w/2,y+slot['h']-11),value(p),font=font(20 if style=='mixerMain' else 18),fill=WHITE,anchor='mm')
            elif style=='settingsWorkers':
                paste(im,'knob-80-uni.png',x+20,y+23,norm(p))
                d.text((x+120,y+34),slot['caption'],font=font(28,True),fill=WHITE,anchor='lm')
                d.text((x+120,y+82),value(p),font=font(36),fill=WHITE,anchor='lm')
            elif style=='benderScale':
                d.rectangle((x,y,x+w-1,y+slot['h']-1),fill='#18191d')
                d.text((x+w/2,y+14),slot['caption'],font=font(18),fill=WHITE,anchor='mm')
                d.text((x+w/2,y+48),value(p),font=font(21),fill=WHITE,anchor='mm')
            elif style=='unisonHeader':
                d.text((x,y+14),'UNISON',font=font(16),fill=WHITE);paste(im,'knob-48-uni.png',x+96,y,norm(p));d.text((x+158,y+12),value(p),font=font(21),fill=WHITE)
            elif style=='mainfilter':
                d.text((x+8,y+2),slot['caption'],font=font(17),fill=WHITE)
                paste(im,'knob-80-uni.png',x+8,y+24,norm(p));d.text((x+102,y+50),value(p),font=font(23),fill=WHITE)
            elif style!='envmini' and (p['kind']=='choice' or p.get('menuChoices')) and p['id'] not in (
                    'unison','oscillatorMix','oscillatorSectionGain','oscillator3Level','subLevel','noiseLevel','ringModLevel'):
                if style=='source':paste(im,'source-menu-background.png',x,y+24)
                d.text((x+10,y+2),(slot.get('caption') or theme.title(p)),font=font(12 if style=='source' else 15 if style=='mixer' else 14 if style=='wtmini' else 16 if style=='compact' else 19),fill=MUTED);d.text((x+10,y+30),value(p),font=font(12 if style=='source' else 16 if style=='wtmini' else 20 if style=='compact' else 24),fill=WHITE);d.text((x+w-28,y+30),'v',font=font(20),fill=WHITE)
            elif style=='wtmini':
                d.text((x+60,y+10),(slot.get('caption') or theme.title(p)),font=font(14),fill=WHITE,anchor='mm')
                if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+10,y+26)
                else:paste(im,'knob-48-uni.png',x,y+26,norm(p));d.text((x+52,y+40),value(p),font=font(15),fill=WHITE)
            elif style=='oscmini':
                d.text((x+88,y+12),(slot.get('caption') or theme.title(p)),font=font(17),fill=WHITE,anchor='mm')
                if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+38,y+42)
                else:
                    paste(im,f'knob-80-{"bi" if p["min"]<0 else "uni"}.png',x,y+30,norm(p))
                    d.text((x+84,y+64),value(p),font=font(19),fill=WHITE)
            elif style=='compact':
                if p['kind']=='bool':
                    d.text((x+10,y+2),(slot.get('caption') or theme.title(p)),font=font(16),fill=MUTED);paste(im,'toggle-on.png' if p['default'] else 'toggle-off.png',x+10,y+22)
                else:
                    caption=slot.get('caption') or theme.title(p)
                    paste(im,f'knob-64-{"bi" if p["min"]<0 else "uni"}.png',x+4,y+3,norm(p))
                    d.text((x+80,y+3),caption,font=font_at_size(label_size(17,200,32,caption)),fill=MUTED)
                    d.text((x+80,y+37),value(p),font=font(20),fill=WHITE)
            elif style=='voice':
                d.text((x,y),slot.get('caption') or theme.title(p),font=font(16),fill=WHITE)
                d.text((x+8,y+28),value(p),font=font(20),fill=WHITE)
                d.text((x+w-24,y+28),'v',font=font(18),fill=WHITE)
            elif style=='engineSetting':
                d.text((x+20,y+34),slot['caption'],font=font(28),fill=WHITE,anchor='lm')
                d.text((x+20,y+82),value(p),font=font(36),fill=WHITE,anchor='lm')
            elif style=='envmini':
                diameter,dial_y,value_y,value_height=envelope_knob_geometry(w,slot['h'],native_tabs)
                polarity='bi' if p['min']<0 or p['id'] in BIPOLAR_ENVELOPE_SLOPES else 'uni'
                caption=slot.get('caption') or theme.title(p).split()[-1].upper()
                caption_size=label_size(NATIVE_ENVELOPE_CONTROL_FONT,w,dial_y,caption) if native_tabs else readable_size(11 if w<100 else 15)
                value_size=min(NATIVE_ENVELOPE_CONTROL_FONT,value_height-4) if native_tabs else readable_size(14)
                d.text((x+w/2,y+(dial_y/2 if native_tabs else 9)),caption,
                       font=font_at_size(caption_size),fill=MUTED,anchor='mm')
                paste(im,f'knob-{diameter}-{polarity}.png',x+(w-diameter)//2,y+dial_y,norm(p))
                d.text((x+w/2,y+value_y+value_height/2),value(p),font=font_at_size(value_size),fill=WHITE,anchor='mm')
            elif style=='envelope':
                d.text((x,y+8),theme.title(p).split()[-1].upper(),font=font(19),fill=MUTED)
                paste(im,'fader-190.png',x+4,y+42,norm(p),40)
                d.text((x+w/2,y+98),value(p),font=font(20),fill=WHITE,anchor='mm')
            elif p['kind']=='bool':
                d.text((x+10,y+10),(slot.get('caption') or theme.title(p)),font=font(20),fill=MUTED)
                paste(im,'toggle-on.png' if p['default'] else 'toggle-off.png',x+10,y+52)
            elif p['id'].startswith('arpStep'):
                d.text((x+10,y+4),(slot.get('caption') or theme.title(p)),font=font(20),fill=MUTED)
                paste(im,'fader-268.png',x+10,y+38,norm(p),40)
                d.text((x+w-10,y+82),value(p),font=font(22),fill=WHITE,anchor='ra')
            else:
                paste(im,f'knob-80-{"bi" if p["min"]<0 else "uni"}.png',x+4,y+22,norm(p))
                words=theme.title(p).split();lines=['']
                for word in words:
                    test=(lines[-1]+' '+word).strip()
                    if d.textlength(test,font=font(19))>w-108 and lines[-1]:lines.append(word)
                    else:lines[-1]=test
                d.multiline_text((x+94,y+8),'\n'.join(lines[:2]),font=font(19),fill=MUTED,spacing=1)
                d.text((x+94,y+66),value(p),font=font(23),fill=WHITE)
        if page['kind']=='oscillators':
            for osc in range(3):
                x=24+420*osc;d.text((x+8,98),f'OSC {osc+1}   >',font=font(19),fill=WHITE)
                mode=params[byid[f'oscillator{osc+1}']];d.text((x+112,98),value(mode),font=font(20),fill=WHITE)
                if page.get('table3d'):
                    for layer in range(5):
                        for point in range(32):line_preview(im,'table-line-grey.png',x+32+(4-layer)*14+point*8,146+layer*24,112,'table',osc,point,layer)
                    for point in range(64):line_preview(im,'table-line-red.png',x+32+point*4,242,112,'table',osc,point,5)
                else:
                    for point in range(96):line_preview(im,'wave-line.png',x+4+point*4,142,112,'wave',osc,point)
        if page['kind']=='filterpanels':
            filter_points=graphics.filter_sample_points(page.get('native_filter_curve',False))
            panel_width=mpc_filter_panels.NATIVE_PANEL_WIDTH if native_tabs else 604
            for f in range(2):
                x=mpc_filter_panels.filter_panel_x(f,native_tabs=native_tabs)
                plot_x,plot_y,plot_width,plot_height=mpc_filter_panels.detail_plot_bounds(f,native_tabs=native_tabs)
                if params[byid[f'visual.filter{f}.available']]['default']:
                    end=graphics.FILTER_POINTS
                    samples=((mpc_filter_panels.detail_plot_offset(point,native_tabs=native_tabs),
                              norm(params[byid[graphics.key(0,'filter',f,point) if point<end
                                                       else graphics.end_key('filter',f)]])) for point in filter_points)
                    mpc_filter_panels.render_response(im,plot_x,plot_y,plot_width,plot_height,samples,
                        mpc_filter_panels.RESPONSE_COLOURS[f],mpc_filter_panels.DETAIL_LINE_WIDTH)
                else:d.text((x+panel_width/2,plot_y+plot_height/2),'ANALOG MODEL UNAVAILABLE',font=font(21),fill=MUTED,anchor='mm')
                if native_tabs and round(params[byid[f'filter{f+1}Mode']]['default'])==mpc_filter_panels.BYPASS:continue
                readouts=mpc_filter_panels.detail_readout_bounds(f,native_tabs=native_tabs)
                for key,(left,top,_,height) in zip(('cutoff','q'),readouts,strict=True):
                    d.text((left,top+height/2),value(params[byid[f'visual.filter{f}.{key}']]),
                           font=font(17 if native_tabs else 13),fill=MUTED,anchor='lm')
        if page['kind']=='filtergraph':
            for f in range(2):
                for point in range(192):paste(im,'filter-red.png' if f==0 else 'filter-grey.png',64+point*6,144,params[byid[f'visual.filter.{f}.{point}']]['default'],156,128)
        # Sketch the native envelope using its stage defaults.
        if page['kind']=='envelopepanels':
            for row,envelope in enumerate(page['envelope_ids']):
                panel_x,panel_y,panel_width,_,height=envelope_panel_geometry(row,native_tabs)
                plot_width=panel_width-28
                x,y=panel_x+14,panel_y+36
                stages=[params[byid[key]] for key in envelope_stage_keys(envelope)]
                prefix=ENVELOPES[envelope][1]
                slope_key=mpc_main_panel.ENVELOPE_SLOPES.get(prefix)
                slope=round(params[byid[slope_key]]['default']) if slope_key else 64
                points=mpc_main_panel.envelope_preview_points((x,y,plot_width,height),
                    tuple(norm(stage) for stage in stages),slope)
                held=points[2:4]
                peak=points[1]
                floor=points[-1][1]
                d.polygon(points+[(points[-1][0],floor+2),(points[0][0],floor+2)],fill='#45202b')
                d.line(points,fill=RED,width=3,joint="curve")
                if prefix in mpc_main_panel.ENVELOPE_SLOPES:
                    d.line(held,fill=mpc_main_panel.SUSTAIN_PREVIEW_COLOUR,width=3)
                for xx,yy in (peak,held[0],held[-1]):d.ellipse((xx-5,yy-5,xx+5,yy+5),fill=RED,outline=WHITE)
        if page['kind']=='envelopes':
            for row,title in enumerate(['AMP','FILTER','MOD 1','MOD 2']):
                y=90+124*row;stages=[params[i] for i in page['params'][row*4:row*4+4]]
                d.text((40,y+8),title,font=font(17,True),fill=WHITE)
                sustain=norm(stages[2]);points=[(42,y+103),(84+int(norm(stages[0])*35),y+37),(190,y+102-int(sustain*65)),(302,y+102-int(sustain*65)),(374,y+103)]
                d.polygon(points+[(374,y+104),(42,y+104)],fill='#45202b');d.line(points,fill=RED,width=3,joint="curve")
                for x,yy in points[1:-1]:d.ellipse((x-4,yy-4,x+4,yy+4),fill=RED,outline=WHITE)
        if page['kind']=='filterdetails' and not native_tabs:
            for state in range(3):paste(im,f'filter-settings-{state}-{"on" if state==round(params[byid["ui.filter.settings"]]["default"]) else "off"}.png',32+416*state,90)
        mpc_source_panels.render(SimpleNamespace(page=page,draw=d,params=params,byid=byid,paste=paste,image=im,
            font=font,font_exact=font_at_size,label_size=label_size,norm=norm,value=value,actual=actual,
            line_preview=line_preview,skins=skins))
        context=SimpleNamespace(page=page,draw=d,params=params,byid=byid,paste=paste,image=im,font=font,font_exact=font_at_size,
                                norm=norm,value=value,actual=actual,line_preview=line_preview,skins=skins)
        if page.get('main_overview'):mpc_main_panel.render(context)
        elif page['kind']=='tiMatrix':mpc_ti_matrix.render(context)
        elif page['kind']=='eq':mpc_eq_panel.render(context)
        else:mpc_extra_panels.render(context)
        mpc_control_theme.render(SimpleNamespace(page=page,draw=d,params=params,paste=paste,image=im,font=font_at_size,value=value,actual=actual,skins=skins))
        if page['kind']=='filterpanels':
            for f in range(2):
                x=mpc_filter_panels.filter_panel_x(f,native_tabs=native_tabs)
                slope=params[byid[f'visual.filter{f}.response']]
                d.text((x+(456 if native_tabs else 558),114),value(slope),font=font(17),fill=MUTED,anchor='rm')
        if page['kind']=='settings':
            mpc_soft_knob_settings.render(context)
            mpc_preset_category_settings.render(context)
        elif page['kind']=='settingsadvanced':
            health=round(params[byid['visual.settings.health']]['default'])
            missed=round(params[byid['visual.settings.missedCallbacks']]['default'])
            reason=round(params[byid['visual.settings.audioIssue']]['default'])
            allocation=round(params[byid['visual.settings.noteAllocation']]['default'])
            status=(f"{('Ready','Underrun','Late','Both')[reason]} / {missed} missed",
                    ('Ready','Release tail reused','Note stolen')[allocation])
            for (title,x,(first,last),_,_),text in zip(SETTINGS_HEALTH_LIGHTS,status):
                _,colour=SETTINGS_HEALTH_COLOURS[first<=health<=last]
                d.rectangle((x+20,105,x+41,126),fill='#'+colour[2:])
                d.text((x+54,116),title,font=font(28),fill=WHITE,anchor='lm')
                d.text((x+20,160),text,font=font(32),fill=WHITE,anchor='lm')
            score=params[byid['visual.patchComplexity']]['default']
            capacity=max(0,min(100,params[byid['visual.patchCapacity']]['default']))
            note_limit=round(params[byid['visual.patchNoteLimit']]['default'])
            effects=round(params[byid['visual.patchFx']]['default'])
            voices=16*round(params[byid['project.engineWorkers']]['default'])
            active=round(params[byid['visual.settings.activeVoices']]['default'])
            # The adapter packs active notes and lanes with 513 values per note.
            active_notes,active_voices=divmod(active,513)
            stats=(f'x{score:.2f}',f'{capacity:.1f}% reference capacity',f'Voice limit {voices}',
                   f'Usable notes {note_limit} / {voices}',f'Active {active_notes} notes / {active_voices} voices',
                   f'Global FX: {effects} enabled')
            d.text((44,377),'PATCH COMPLEXITY (EST.)',font=font(30),fill=WHITE,anchor='lm')
            for (identity,_,(x,y,w,h)),text in zip(SETTINGS_COMPLEXITY_READOUTS,stats):
                right=identity=='visual.patchComplexity'
                d.text((x+w if right else x,y+h/2),text,font=font(36 if right else 32),fill=WHITE,
                       anchor='rm' if right else 'lm')
            x,y,w,h=SETTINGS_COMPLEXITY_BAR
            d.rectangle((x,y,x+w-1,y+h-1),fill='#393b40',outline='#62666e')
            filled=round((w-2)*(1-capacity/100))
            if filled:d.rectangle((x+1,y+1,x+filled,y+h-2),fill='#ff304a')
        if 'navigation_button_x' in page:
            nav_x=page['navigation_button_x']
            d.rectangle((nav_x,12,nav_x+149,59),outline='#62666e',width=2)
            d.text((nav_x+75,36),'PAGES',font=font(20),fill=WHITE,anchor='mm')
        for identity,_,title,x,polarity in (() if native_tabs else HEADER_LEVELS):
            p=params[byid[identity]]
            d.text((x+49,15),title,font=font(12),fill=WHITE,anchor='ra')
            d.text((x+49,34),value(p),font=font(12),fill=WHITE,anchor='ra')
            paste(im,f'knob-42-{polarity}.png',x+53,15,norm(p))
        if n==0 and not native_tabs:
            for identity,_,title,hint,x,width in ENGINE_SETTINGS:
                d.rectangle((x,12,x+width-1,59),fill=PANEL)
                d.text((x+12,20),title,font=font(13,True),fill=WHITE)
                d.text((x+width-12,20),value(params[byid[identity]]),font=font(14),fill=WHITE,anchor='ra')
                d.text((x+12,40),hint,font=font(12),fill=MUTED)
        content=im.convert('RGB')
        legacy_more=not native_tabs and (page.get('source_ids')==[1] or
            page['title'] in ('DUAL FILTERS','FOUR ENVELOPES','OSC MIX','STEP 2 / 2'))
        if page.get('is_more') or legacy_more:
            ImageDraw.Draw(content).text((819,36),'<  BACK' if page.get('is_more') else 'MORE  >',
                font=font(21),fill=WHITE,anchor='mm')
        content.save(out/f'{n:02d}-{page["section"].lower()}-content.png')
        screen=Image.new('RGB',(1280,800),'#111214');screen.paste(content,(0,110));hd=ImageDraw.Draw(screen)
        hd.text((26,22),'PLUGIN PROGRAM  /  VIRION',font=font(22,True),fill=WHITE)
        hd.rounded_rectangle((390,16,900,58),radius=5,fill='#26282d',outline=EDGE)
        hd.text((645,37),'‹     '+actual.get('program','EDM')+'     ›',font=font(22),fill=WHITE,anchor='mm')
        hd.text((1250,30),'120.00 BPM',font=font(20),fill=MUTED,anchor='ra')
        hd.text((26,78),'HOST FRAME SHOWN FOR SCALE — VERIFY ON MPC XL',font=font(14),fill=MUTED)
        for i,section in enumerate(sections):
            left=round(i*1280/len(sections));right=round((i+1)*1280/len(sections))-2
            hd.rectangle((left,742,right,798),fill='#a21931' if len(sections)==1 or section==page['section'] else '#26282d')
            hd.text(((left+right)/2,770),section,font=font(20,True),fill=WHITE,anchor='mm')
        screen.save(out/f'{n:02d}-{page["section"].lower()}-screen.png')
    visible=[(n,p) for n,p in enumerate(pages) if not p.get('native_hidden')]
    if native_tabs:
        visible.sort(key=lambda item:(item[1]['function_key'],item[1]['subtab']))
    cards='\n'.join(f'<button data-group="{p["section"]}" onclick="show({i})">{html.escape(p["title"])}</button>'
                    for i,(_,p) in enumerate(visible))
    files=[f'{n:02d}-{p["section"].lower()}-screen.png' for n,p in visible]
    browser_views=mpc_browser_preview.render(skins,out,params,actual,font)
    if browser_views:
        for title,view in zip(('PRESET BROWSER','PRESET CATEGORIES'),browser_views):
            cards+=f'<button onclick="show({len(files)})">{title}</button>'
            files.append(view)
    names=json.dumps(files)
    (out/'index.html').write_text(f'''<!doctype html><meta charset="utf-8"><title>Virion MPC skin previews</title>
<style>body{{background:#111214;color:#eee;font:16px system-ui;margin:20px}}button{{background:#26282d;color:#eee;border:1px solid #555;padding:12px;margin:3px;cursor:pointer}}button.active{{background:#a21931}}img{{width:100%;max-width:1280px;display:block;margin:20px auto}}nav{{max-width:1280px;margin:auto}}p{{max-width:1280px;margin:12px auto}}</style>
<p>1280 × 628 editor with illustrative MPC framing.</p><nav>{cards}</nav><img id="screen" alt="Virion skin page"><script>const files={names};function show(n){{document.getElementById('screen').src=files[n];document.querySelectorAll('button').forEach((b,i)=>b.classList.toggle('active',i===n));}}show(0);</script>''')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--sdk',type=Path,required=True)
    parser.add_argument('--native-tabs',action='store_true',help='Generate separate native MPC tabs for the recovery build')
    args=parser.parse_args()
    build(args.sdk.resolve(),native_tabs=args.native_tabs)
