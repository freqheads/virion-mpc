#!/usr/bin/env python3
"""Build actual MPC TUI/Q-Link skins and exact-size previews from one layout.

Requires Pillow and the external MPC Plugin SDK (MIT). No generated concept
image is used as a screenshot background: every control is a live parameter.
"""
import argparse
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
import mpc_osc_overview
import mpc_ti_matrix

from PIL import Image, ImageDraw, ImageFont

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT/'mpc/Virion'
BG='#141517';PANEL='#212225';EDGE='#393b40';WHITE='#f4f3ef';MUTED='#aeb0b7';RED='#ed2443'


def font(size,bold=False):
    candidates=[Path('/System/Library/Fonts/Supplemental')/('Arial Bold.ttf' if bold else 'Arial.ttf'),
                Path('/usr/share/fonts/truetype/dejavu')/('DejaVuSans-Bold.ttf' if bold else 'DejaVuSans.ttf')]
    for path in candidates:
        if path.exists():return ImageFont.truetype(str(path),size)
    return ImageFont.load_default(size=size)


def norm(p):
    if p['kind']=='log':return math.log(p['default']/p['min'])/math.log(p['max']/p['min'])
    return ((p['default']-p['min'])/(p['max']-p['min']))**p.get('skew',1)

# The legacy one-root skin keeps its original header controls.
HEADER_LEVELS=(('gain','Patch','PATCH',1056,'uni'),('project.masterVolume','Master','MASTER',1156,'uni'))
ENGINE_SETTINGS=(('project.engineThread','EngineThread','ENGINE THREAD','On audio restart',427,146),
                 ('project.adaptivePolyphony','AdaptivePolyphony','VOICE BUDGET','On audio restart',581,150))
VOICE_SETTINGS=('keyMode','tiModulation.portamento')
AMP_SETTINGS=('amplitudeVelocityAmount','ti2Amplitude3')
SETTINGS_HEALTH_LIGHTS=(('AUDIO ENGINE',878,(1,2)),('VOICE STEAL',1084,(2,3)))
SETTINGS_HEALTH_ART=(('ok','#64d594'),('warning','#f45365'))
SETTINGS_HEALTH_CHOICES=('Healthy','Audio missed','Audio missed and voice stolen','Voice stolen')
LEGACY_ENVELOPE_FIELDS=('ti2Amplitude','ti2FilterEnvelope',
                        *(f'ti2Amplitude{i}' for i in (0,1,2,4)),
                        *(f'ti2FilterEnvelope{i}' for i in (0,1,2,4)))


def envelope_panel_geometry(index,native_tabs):
    row,column=divmod(index,2)
    if native_tabs:
        return 24+628*column,94+254*row,238,88
    return 24+628*column,164+210*row,204,56


def value(p):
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
        return aliases.get(index,index)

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
    mix=['oscillatorMix','oscillator12Level','oscillator3Level','subLevel','subWaveform','noiseLevel','ringModLevel','unison']
    filters=['cutoffHz','resonanceQ','cutoff2Hz','resonance2Q']
    macros=[f'macro.{k}' for k in ['brightness','resonance','movement','character','attack','release','space','width']]
    used.update(table[key] for key in ('gain','project.masterVolume'))  # Settings or legacy header levels.
    if native_tabs:
        used.update(table[key] for key in macros)
        page('MAIN','PERFORMANCE',filters,'performance')
        pages[-1]['main_overview']=True
        # Retain the saved navigation ordinal, without registering an OSC Mix tab.
        page('OSC','OSC MIX',[],'reserved')
        pages[-1]['native_hidden']=True
        source_keys=[key for osc in range(3) for key in mpc_source_panels.source_keys(osc)]
        page('OSC','OSCILLATORS',list(dict.fromkeys(source_keys+mix)),'sources')
        pages[-1].update(source_ids=[0,1,2],mixer=True,combined_sources=True)
        for osc in (2,3):
            page('OSC',f'OSC {osc}',[],'reserved')
            pages[-1]['native_hidden']=True
    else:
        page('MAIN','PERFORMANCE MACROS',macros+filters,'macros')
        page('OSC','OSC MIX',mix,'sources')
        pages[-1].update(source_ids=[],mixer=True)
        for osc in range(3):
            page('OSC',f'OSC {osc+1}',mpc_source_panels.source_keys(osc)+['unison'],'sources')
            pages[-1].update(source_ids=[osc],mixer=False)
    other=[p['id'] for i,p in enumerate(parameters) if i not in used and p['id'] not in ('keyMode','tiModulation.portamento','ti2ClassicFilters','ti2Serial6','analogDriveRaw') and
           not p['id'].startswith(('ti2Amplitude','ti2FilterEnvelope','amplitude','filter','mod','matrix','lfo','arp','effects','cutoff','resonance','keyTracking','velocityToCutoff','pan'))]
    other=list(dict.fromkeys(other+['detuneCents','oscillator3DetuneCents','pulseWidth','pulseWidth2','oscillator2Semitones']))
    assert len(other)<=16,'OSC More must fit one scene'
    page('OSC','OSC COMMON',other)
    page('FILTER','DUAL FILTERS',mpc_filter_panels.panel_keys(),'filterpanels')
    page('FILTER','FILTER COMMON',mpc_filter_panels.detail_keys(),'filterdetails')
    envelope_keys=[prefix+'.'+stage for prefix in ['amplitude','filterEnvelope','modEnvelope0','modEnvelope1']
                   for stage in ['attack','decay','sustain','release']]
    envelope_keys.extend(AMP_SETTINGS if native_tabs else VOICE_SETTINGS)
    page('ENV','FOUR ENVELOPES',envelope_keys,'envelopepanels')
    used.update(table[key] for key in LEGACY_ENVELOPE_FIELDS)
    page('ENV','AMPLITUDE DETAIL',[] if native_tabs else AMP_SETTINGS,'reserved' if native_tabs else 'grid')
    if native_tabs:pages[-1]['native_hidden']=True
    used.update(table[f'lfo{i}.waveform'] for i in range(2))  # Legacy automation remains published.
    page('LFO','LOW FREQUENCY OSCILLATORS',[key for i in range(2) for key in
         (f'ui.lfo{i}.waveform',f'lfo{i}.rateHz',f'lfo{i}.tempoSync',f'lfo{i}.beatsPerCycle')],'lfopanels')
    def native_matrix():
        page('MOD','NATIVE MATRIX',[
            key for slot in range(6)
            for key in [f'matrix{slot}.source',*(f'matrix{slot}.target{n}.{field}'
                for n in range(3) for field in ('destination','amount'))]
        ],'modmatrix')
    if native_tabs:
        used.update(table[f'mod{row}.{field}'] for row in range(32)
                    for field in ('source','destination','amount'))
        keys=[]
        for slot in range(6):
            prefix=f'ui.tiMatrix.{slot}'
            keys.extend([prefix+'.source']+
                        [f'{prefix}.{field}{leg}' for leg in range(3) for field in ('dest','amount')])
            keys.extend([f'matrix{slot}.source']+
                        [f'matrix{slot}.target{leg}.{field}' for leg in range(3) for field in ('destination','amount')])
        page('MOD','MATRIX',keys,'tiMatrix')
        for slot in range(1,8):
            page('MOD',f'MODULATION {4*slot+1:02d} - {4*slot+4:02d}',[],'reserved')
            pages[-1]['native_hidden']=True
    else:
        native_matrix()
        for start,end in [(0,8),*((start,start+4) for start in range(8,32,4))]:
            page('MOD',f'LEGACY ROUTES {start+1:02d} - {end:02d}',
                 [f'mod{i}.{field}' for i in range(start,end) for field in ('source','destination','amount')],'modlist')
            pages[-1]['first_route']=start
    for stage,groups in enumerate(mpc_extra_panels.FX_STAGES):
        page('FX',f'STEP {stage+1} / 2', ['effects.expanded']+['effects.'+key for _,keys in groups for key in keys],'effectpanels')
        pages[-1]['fx_stage']=stage
    page('FX','FX FILTER BANK',['effects.'+key for key in ['filterBankEnabled','filterBankType','filterBankMix','filterBankFrequencyHz','frequencyShiftHz','combNote','vowelMorph','filterBankStereoPhase','filterBankShapeL','filterBankShapeR','filterBankResonanceQ','filterBankSlope']],'effectbank')
    arp_settings=[
        'arpeggiator.mode','arpeggiator.clock','arpeggiator.octaves','arpeggiator.hold',
        'arpeggiator.noteLength','arpeggiator.swing','arpeggiator.userLength','arpeggiator.pattern',
        'arpeggiator.tempoSync','arpeggiator.tempo']
    bank_size=16 if native_tabs else 32
    for start in range(0,32,bank_size):
        stop=start+bank_size
        steps=[f'arpStep{i}.{field}' for i in range(start,stop) for field in ('length','velocity','enabled')]
        page('ARP','ARPEGGIATOR' if start==0 else 'ARPEGGIATOR 17-32',arp_settings+steps,'arpgrid')
        if native_tabs:pages[-1]['arp_steps']=(start,stop)
    if native_tabs:
        page('SETTINGS','SETTINGS',[*VOICE_SETTINGS,'gain','project.masterVolume',
                                    *(setting[0] for setting in ENGINE_SETTINGS),
                                    'project.engineWorkerCount'],'settings')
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
    for state,colour in SETTINGS_HEALTH_ART:
        lamp=Image.new('RGBA',(64,64))
        ImageDraw.Draw(lamp).ellipse((4,4,59,59),fill=colour)
        lamp.resize((16,16),Image.Resampling.LANCZOS).save(out/f'settings-health-{state}.png')
    for selected in (False,True):
        im=Image.new('RGBA',(128,48));d=ImageDraw.Draw(im);d.rounded_rectangle((0,0,127,47),radius=6,fill='#a21931' if selected else '#292c31',outline=RED if selected else EDGE,width=2);im.save(out/f'graph-select-{"on" if selected else "off"}.png')


def build(sdk, *, native_tabs=False):
    sys.path.insert(0,str(sdk/'tools'));import gen_ui as ui
    params=json.loads((PROJECT/'parameters.json').read_text());pages=build_pages(params,native_tabs=native_tabs)
    out=PROJECT/'skins';out.mkdir(exist_ok=True)
    previews=PROJECT/'build/previews';previews.mkdir(parents=True,exist_ok=True)
    make_assets(out)
    mpc_filter_panels.assets(out,font)
    mpc_extra_panels.assets(out,font)
    mpc_source_panels.assets(out,font)
    graphics.make_assets(out)
    definitions=[];tabs=[];qlinks=[];layout=[]
    def label(name,text,bounds,size=20,colour='ffb8bac0',kind='Text',align='left',unit=''):
        data=ui.label_data(kind,colour,size,align,text if kind=='Text' else None)
        if kind=='Text':
            data=ui.Obj([(key,mpc_static_panels.STATIC_TEXT_HANDLE if key=='handleName' else val)
                         for key,val in data])
        if kind=='Text' and name in ('name','caption','osc','filter') and size>=19:
            style=next(v for k,v in data if k=='textStyle')
            native_font=next(v for k,v in style if k=='font')
            for pos,(key,val) in enumerate(native_font):
                if key=='style':native_font[pos]=(key,'Bold')
        if kind=='Value' and unit:
            data=ui.Obj([(key,f'WithSuffix[ {unit}]/Data' if key=='handleName' else val) for key,val in data])
        return ui.entry(name,'Label',data,bounds,'No','Show','Always')
    def define(name,children,actions,*,background='00000000'):
        definitions.append(ui.obj(('key',name),('value',ui.component_definition(actions,children,background))))
    for name,data in [('knob overlay',ui.knob_overlay_data()),('knob bipolar',ui.knob_overlay_data(True)),('menu overlay',ui.menu_overlay_data())]:
        definitions.append(ui.obj(('key',name),('value',ui.overlay_component('MenuOverlay' if name=='menu overlay' else 'KnobOverlay',data,'ff141517'))))
    section_names=list(dict.fromkeys(p['section'] for p in pages));subcounts={};source_row_variants={}
    def control(index,x,y,w,h,style='normal',caption=None,*,qlink=None):
        p=params[index];key=f'p{index}-{style}'
        if style=='sourceRow':
            variants=source_row_variants.setdefault(index,{})
            signature=(w,h,caption or theme.title(p))
            if signature not in variants:
                suffix=re.sub(r'[^a-z0-9]+','-',signature[2].lower()).strip('-')
                variants[signature]=key if not variants else key+f'-{w}x{h}-'+suffix
            key=variants[signature]
        exists=any(k==key for k in defined)
        if not exists:
            defined.add(key)
            title=caption or theme.title(p)
            bipolar=p['min']<0 or (style in ('sourceRow','mixer','mixerMain') and p['id']=='oscillatorMix')
            has_options=(p['kind']=='choice' or p.get('menuChoices')) and p['id']!='tiModulation.portamento'
            opens_menu=has_options and p['id'] not in (
                'unison','oscillatorMix','oscillatorSectionGain','oscillator3Level','subLevel','noiseLevel','ringModLevel')
            overlay='menu overlay' if p['kind'] in ('choice','bool') else 'knob bipolar' if bipolar else 'knob overlay'
            children=[]
            if style=='sharedKnob':
                def shared_label(name,index,y,size):
                    data=ui.label_data('Value','fff4f3ef',size,'horizontallyCentred verticallyCentred')
                    data=ui.Obj([(k,f'Parameter {index}' if k=='handleName' else v) for k,v in data])
                    return ui.entry(name,'Label',data,f'0 {y} {w} 22','No','Show','Always')
                children=[shared_label('name',caption,0,14),
                          ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-64-uni.png',127),f'{(w-64)//2} 22 64 64','No','Show','Always'),
                          shared_label('value',byid[p['id']+'.readout'],88 if w==136 else 82,14 if w==136 else 16)]
            elif style=='mixerSelect':
                children=[label('name',title,'12 0 112 48',16,'fff4f3ef'),label('value',None,'132 0 108 48',20,'fff4f3ef','Value'),label('arrow','v','248 0 24 48',18,'fff4f3ef')]
            elif style in ('sourceFMMode','filterSelect'):
                body=key+'Body'
                define(body,[label('value',None,f'12 0 {w-52} 48',16 if w<200 else 20,'fff4f3ef','Value'),label('arrow','v',f'{w-28} 0 20 48',18,'fff4f3ef')],
                    [ui.action('Mouse Down','Q-Link','Data'),ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')])
                children=[label('name',title,f'0 0 {w} 22',14,'fff4f3ef',align='horizontallyCentred verticallyCentred'),
                    ui.entry('mode selector',body,ui.obj(('version',1),('handleName','Data')),f'0 30 {w} 48','Yes','Show','Always')]
            elif style=='sourceRow':
                overview=w>=168 and h>=124
                tight=h<100
                diameter=80 if overview else 48 if tight else 64
                dial_y=20 if overview else 18 if tight else 22
                value_y=102 if overview else 66 if tight else 82
                label_height=18 if tight else 22
                title_size=16 if overview else 12 if w<=mpc_source_grid.SECTION_CONTROL_WIDTH else 14
                children=[label('name',title,f'0 0 {w} {label_height}',title_size,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if p['kind']=='bool':children.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),f'{(w-100)//2} 26 100 48','Yes','Show','Always'))
                else:children.append(ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{diameter}-{"bi" if bipolar else "uni"}.png',127),f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'))
                readout=label('value',None,f'0 0 {w} {label_height}',14 if tight else 18 if overview or p['kind']=='bool' else 16,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred',unit=p['unit'])
                # Rotary table selectors retain the same menu actions without
                # adopting the chrome of the separate type dropdown.
                define(key+'Readout',[readout],[])
                children.append(ui.entry('readout',key+'Readout',ui.obj(('version',1),('handleName','Data')),f'0 {value_y} {w} {label_height}','No','Show','Always'))
            elif style in ('source','sourceWide','sourceTune') and has_options:
                body=h-24
                children=[label('name',title,f'10 0 {w-20} 22',15,'fff4f3ef'),
                    ui.entry('menu background','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image',f'source-menu-{w}.png')),f'0 24 {w} {body}','No','Show','Always'),
                    label('value',None,f'12 26 {w-44} {body-4}',21,'fff4f3ef','Value'),label('arrow','v',f'{w-28} 26 20 {body-4}',19,'fff4f3ef')]
            elif opens_menu:
                children=[label('name',title,f'10 0 {w-20} 24',12 if style=='source' else 15 if style=='mixer' else 14 if style=='wtmini' else 16 if style=='compact' else 19),label('value',None,f'6 26 {w-24} {h-28}',12 if style=='source' else 16 if style=='wtmini' else 20 if style=='compact' else 24,'fff4f3ef','Value'),label('arrow','v',f'{w-24} 26 20 {h-28}',20,'fff4f3ef')]
                if style=='source':children.insert(0,ui.entry('menu background','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image','source-menu-background.png')),'0 24 88 74','No','Show','Always'))
            elif style=='macro':
                hint=theme.MACRO_HINTS[index-1]
                children=[label('name',title.upper(),'0 0 288 24',20,'fff4f3ef',align='horizontallyCentred verticallyCentred'),
                    ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-80-uni.png',127),'28 22 80 80','No','Show','Always'),
                    label('value',None,'124 40 154 40',23,'fff4f3ef','Value',unit=p['unit']),
                    label('hint',hint,'0 100 288 24',16,'ffb8bac0',align='horizontallyCentred verticallyCentred')]
            elif style=='filtermini':
                children=[label('name',title,'0 0 136 20',14,'fff4f3ef',align='horizontallyCentred verticallyCentred'),ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-64-{"bi" if bipolar else "uni"}.png',127),'36 22 64 64','No','Show','Always'),label('value',None,'0 88 136 22',14,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred',unit=p['unit'])]
            elif style=='sourceTune':
                children=[label('name',title,'76 2 100 24',15,'ffaeb0b7'),ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-64-{"bi" if bipolar else "uni"}.png',127),'0 6 64 64','No','Show','Always'),label('value',None,'76 28 100 40',20,'fff4f3ef','Value',unit=p['unit'])]
            elif style=='classicShape':
                diameter,dial_y,value_y,value_size=(48,18,66,14) if h<100 else (64,22,82,16)
                children=[ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{diameter}-uni.png',127),f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'),label('value',None,f'0 {value_y} {w} 18',value_size,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred',unit=p['unit'])]
            elif style in ('source','sourceWide','classicDual'):
                tight=style=='classicDual' and h<100
                diameter,dial_y,value_y,value_size=(48,18,66,14) if tight else (64,22,82,16)
                children=[label('name',title,f'0 0 {w} 22',14,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if style=='classicDual':
                    osc=re.fullmatch(r'source([0-2])\.classic\.waveOrWidth',p['id'])[1]
                    region=byid[f'source{osc}.classic.pulseRegion']
                    children=[]
                    for selected,text in [(0,'WAVE TYPE'),(1,'PULSE WIDTH')]:
                        title_size=12 if w<=mpc_source_grid.SECTION_CONTROL_WIDTH else 14
                        name=label(f'name {selected}',text,f'0 0 {w} {18 if tight else 22}',title_size,'fff4f3ef',align='horizontallyCentred verticallyCentred')
                        mpc_extra_panels.when(name,f'IndexedEnabling/{selected}/2/Parameter {region}',ui)
                        children.append(name)
                if p['kind']=='bool':children.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),f'{(w-100)//2} 26 100 48','Yes','Show','Always'))
                else:children.append(ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{diameter}-{"bi" if bipolar else "uni"}.png',127),f'{(w-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'))
                children.append(label('value',None,f'0 {value_y} {w} 18',18 if p['kind']=='bool' else value_size,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred',unit=p['unit']))
            elif style in ('mixer','mixerMain'):
                children=[label('name',title,f'0 0 {w} 24',17 if style=='mixerMain' else 16,'fff4f3ef',align='horizontallyCentred verticallyCentred'),ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),f'{(w-80)//2} 26 80 80','No','Show','Always'),label('value',None,f'0 {h-22} {w} 22',18,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred')]
            elif style=='unisonHeader':
                children=[label('name','UNISON','0 0 86 48',16,'fff4f3ef'),ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-48-uni.png',127),'96 0 48 48','No','Show','Always'),label('value',None,'158 0 64 48',21,'fff4f3ef','Value')]
            elif style in ('mainCompact','mainCompactShared'):
                if style=='mainCompactShared':
                    def bound(name,index,bounds,size):
                        data=ui.label_data('Value','fff4f3ef',size,'horizontallyCentred verticallyCentred')
                        data=ui.Obj([(k,f'Parameter {index}' if k=='handleName' else v) for k,v in data])
                        return ui.entry(name,'Label',data,bounds,'No','Show','Always')
                    name=bound('name',caption,'0 0 120 16',11)
                    readout=bound('value',byid[p['id']+'.readout'],'50 15 68 43',13)
                else:
                    name=label('name',title,'0 0 120 16',11,'fff4f3ef',align='horizontallyCentred verticallyCentred')
                    readout=label('value',None,'50 15 68 43',13,'fff4f3ef','Value',unit=p['unit'])
                children=[name,ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-48-{"bi" if bipolar else "uni"}.png',127),
                            '2 14 44 44','No','Show','Always'),readout]
            elif style=='mainfilter':
                children=[label('name',title,'8 0 272 24',17,'fff4f3ef'),ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-80-uni.png',127),'8 24 80 80','No','Show','Always'),label('value',None,'102 42 180 44',23,'fff4f3ef','Value',unit=p['unit'])]
            elif style=='wtmini':
                children=[label('name',title,'0 0 120 22',14,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if p['kind']=='bool':children.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),'10 26 100 48','Yes','Show','Always'))
                else:children.extend([ui.entry('dial','Knob',ui.knob_filmstrip_data('knob-48-uni.png',127),'0 26 48 48','No','Show','Always'),label('value',None,'52 30 68 44',15,'fff4f3ef','Value',unit=p['unit'])])
            elif style=='oscmini':
                children=[label('name',title,'0 0 176 24',17,'fff4f3ef',align='horizontallyCentred verticallyCentred')]
                if p['kind']=='bool':children.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),'38 42 100 48','Yes','Show','Always'))
                else:children.extend([ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),'0 30 80 80','No','Show','Always'),label('value',None,'84 48 92 54',19,'fff4f3ef','Value',unit=p['unit'])])
            elif style=='compact':
                if p['kind']=='bool':
                    children=[label('name',title,'10 0 268 22',16),ui.entry('toggle','Button',ui.button_data('toggle-on.png','toggle-off.png',1,1),'10 22 268 48','Yes','Show','Always')]
                else:
                    children=[ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-64-{"bi" if bipolar else "uni"}.png',127),'4 3 64 64','No','Show','Always'),label('name',title,'80 0 200 32',17),label('value',None,'80 36 200 30',20,'fff4f3ef','Value',unit=p['unit'])]
            elif style=='voice':
                children=[label('name',title,f'0 0 {w} 22',16,'fff4f3ef'),
                          label('value',None,f'8 24 {w-48} 44',20,'fff4f3ef','Value'),
                          label('arrow','v',f'{w-30} 24 24 44',18,'fff4f3ef')]
            elif style=='envmini':
                diameter=48 if w<100 else 64
                polarity='bi' if bipolar else 'uni'
                children=[label('name',caption or title.split()[-1].upper(),f'0 0 {w} 18',11 if w<100 else 15,
                                'ffb8bac0',align='horizontallyCentred verticallyCentred'),
                    ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-{diameter}-{polarity}.png',127),
                        f'{(w-diameter)//2} 20 {diameter} {diameter}','No','Show','Always'),
                    label('value',None,f'0 {20+diameter} {w} 20',14,'fff4f3ef','Value',
                          align='horizontallyCentred verticallyCentred',unit=p['unit'])]
            elif style=='envelope':
                children=[label('name',title.split()[-1].upper(),f'0 6 {w} 28',19),
                    ui.entry('fader','Knob',ui.knob_filmstrip_data('fader-190.png',127,'Horizontal'),'4 42 190 40','No','Show','Always'),
                    label('value',None,f'0 84 {w} 28',20,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred',unit=p['unit'])]
            elif p['kind']=='bool':
                children=[label('name',title,f'10 2 {w-20} 40',20),
                    ui.entry('toggle','Button',ui.button_data('toggle-on.png','toggle-off.png',1,1),'10 52 268 48','Yes','Show','Always')]
            elif p['id'].startswith('arpStep'):
                children=[label('name',title,f'10 0 {w-20} 32',20),
                    ui.entry('fader','Knob',ui.knob_filmstrip_data('fader-268.png',127,'Horizontal'),'10 38 268 40','No','Show','Always'),
                    label('value',None,f'10 80 {w-20} 30',22,'fff4f3ef','Value',align='right',unit=p['unit'])]
            else:
                children=[ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-80-{"bi" if bipolar else "uni"}.png',127),'4 22 80 80','No','Show','Always'),
                    label('name',title,f'94 8 {w-104} 48',19),
                    label('value',None,f'94 64 {w-104} 36',23,'fff4f3ef','Value',unit=p['unit'])]
            focus=ui.entry('focus','Focus',ui.focus_data('ffed2443'),f'0 0 {w} {h}','No','Show','WhenFocussed')
            actions=[ui.action('Mouse Down','Q-Link','Data'),ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')] if opens_menu else ui.control_actions(overlay)
            if style in ('sourceFMMode','filterSelect'):actions=[ui.action('Mouse Down','Q-Link','Data'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')]
            if qlink is not None:
                for action in actions:
                    if mpc_navigation.get(action,'handler')=='Q-Link':
                        mpc_navigation.put(action,'handleName',f'Parameter {qlink}')
            define(key,[focus]+children,actions)
        return ui.entry(theme.title(p),key,ui.obj(('version',1),('handleName','Data')),f'{x} {y} {w} {h}','Yes','Hide','Always',remap=[('Data',f'Parameter {index}')])
    defined=set()
    byid={p['id']:i for i,p in enumerate(params)}
    for identity,name,title,_,polarity in (() if native_tabs else HEADER_LEVELS):
        define('Header'+name,[label('name',title,'0 1 49 20',12,'fff4f3ef',align='right'),
            label('value',None,'0 20 49 28',12,'fff4f3ef','Value',align='right',unit=params[byid[identity]]['unit']),
            ui.entry('dial','Knob',ui.knob_filmstrip_data(f'knob-48-{polarity}.png',127),
                     '53 3 42 42','No','Show','Always')],ui.control_actions('knob overlay' if polarity=='uni' else 'knob bipolar'))
    def engine_control(identity,key,title,hint,x,y,width,height):
        compact=height==48
        define(key,[
            label('title',title,f'12 3 {width-58} 22',13 if compact else 17,'fff4f3ef'),
            label('setting',None,f'{width-50} 3 38 22',14 if compact else 17,'fff4f3ef','Value',align='right'),
            *([label('apply timing',hint,f'12 {height-23} {width-24} 18',12 if compact else 14)] if hint else []),
            ui.entry('focus','Focus',ui.focus_data('ffed2443'),f'0 0 {width} {height}','No','Show','WhenFocussed'),
        ],[ui.action(event,'Toggle Switch','Data') for event in ('Mouse Down','Enter Pressed')],
            background='ff212225')
        return ui.entry(params[byid[identity]]['name'],key,
            ui.obj(('version',1),('handleName','Data')),f'{x} {y} {width} {height}','Yes','Hide','Always',
            remap=[('Data',f'Parameter {byid[identity]}')])
    def graph_image(name,file,bounds,index):
        return ui.entry(name,'Image',ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image',file),('numFrames',128),('handleName',f'Parameter {index}')),bounds,'No','Show','Always')
    def line_segment(name,file,x,y,step,height,kind,channel,point,layer=None,*,sample_stride=1,preview_bank=None):
        # The former per-segment call sites now emit one direct native curve
        # cell for each three intervals. Legacy table-plane transport is retired.
        cell_span=3*sample_stride
        if kind=='table' or point%cell_span:return []
        points=range(point,point+cell_span+1,sample_stride)
        if preview_bank is None:
            count=graphics.curve_points(kind)
            levels=[byid[graphics.key(0,kind,channel,index)] if index<count
                    else byid[graphics.end_key(kind,channel)] for index in points]
        else:
            levels=[byid[graphics.native_filter_preview_key(preview_bank,channel,index)] for index in points]
        colour='ffd5d8dc' if 'grey' in file else 'ffff304a'
        return [mpc_native_curves.cell(ui,definitions,name,x-1,y,step,height,
            levels,byid[graphics.TIME_KEY],colour)]
    def graph_shield(name,bounds):
        return mpc_native_curves.shield(ui,definitions,name,bounds)
    for pi,page in enumerate(pages):
        section=page['section'];sub=subcounts.get(section,0);subcounts[section]=sub+1
        assert sub<8
        surface=theme.surface();static_text=[];static_shapes=[];d=theme.PanelDraw(surface,native_text=static_text,native_shapes=static_shapes)
        d.text((26,18),'VIRION',font=font(33,True),fill=WHITE)
        d.text((226,25),'PERFORMANCE' if page['kind']=='macros' else page['title'],font=font(20,True),fill=WHITE)
        children=[];rects=[];slots=[];mapping={f'Q-Link {n}':-1 for n in range(1,17)}
        for identity,name,_,x,_ in (() if native_tabs else HEADER_LEVELS):
            children.append(ui.entry(name,'Header'+name,ui.obj(('version',1),('handleName','Data')),
                f'{x} 12 100 48','Yes','Hide','Always',remap=[('Data',f'Parameter {byid[identity]}')]))
        if pi==0 and not native_tabs:
            for identity,key,title,hint,x,width in ENGINE_SETTINGS:
                children.append(engine_control(identity,key,title,hint,x,12,width,48))
        if page['kind']=='performance':
            mpc_main_panel.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,
                children=children,slots=slots,mapping=mapping,define=define,label=label,control=control,
                definitions=definitions,line_segment=line_segment,graph_shield=graph_shield))
        elif page['kind']=='reserved':
            pass
        elif page['kind']=='settings':
            handle=f'Parameter {byid["visual.settings.health"]}'
            for title,x,(first,last) in SETTINGS_HEALTH_LIGHTS:
                children.append(label(title+' status',title,f'{x+24} 24 146 24',15,'fff4f3ef',
                                      align='left verticallyCentred'))
                for state,_ in SETTINGS_HEALTH_ART:
                    warning=state=='warning'
                    gates=[f'RangedEnabling/{first}/{last}/4/{handle}'] if warning else None
                    children.append(ui.entry(f'Settings health light {title} {state}','Image',
                        ui.obj(('version',2),('imageType','Regular'),('colour','0'),
                               ('image',f'settings-health-{state}.png')),
                        f'{x} 28 16 16','No','Hide' if warning else 'Show','Always',invalidating=gates))
            for x,y,w,h in ((24,92,1232,164),(24,278,440,298),(488,278,768,298)):
                d.rounded_rectangle((x,y,x+w,y+h),radius=8,fill=PANEL,outline=EDGE)
            d.text((510,296),'ENGINE · ON AUDIO RESTART',font=font(17,True),fill=WHITE)
            for q,(key,x,y,w,h,style,title) in enumerate((
                    ('keyMode',48,149,624,72,'voice','KEY MODE / LEGATO'),
                    ('tiModulation.portamento',816,114,288,124,'mixerMain','PORTAMENTO / GLIDE')),13):
                index=byid[key]
                children.append(control(index,x,y,w,h,style,title))
                slots.append(dict(index=index,x=x,y=y,w=w,h=h,style=style,caption=title))
                mapping[f'Q-Link {q}']=index
            for q,(key,x,title) in enumerate((('gain',48,'PATCH GAIN'),
                                            ('project.masterVolume',244,'MASTER VOLUME')),9):
                index=byid[key]
                children.append(control(index,x,344,192,124,'mixerMain',title))
                slots.append(dict(index=index,x=x,y=344,w=192,h=124,style='mixerMain',caption=title))
                mapping[f'Q-Link {q}']=index
            for n,(identity,key,title,hint,_,_) in enumerate(ENGINE_SETTINGS):
                x=512+240*n;y=350
                children.append(engine_control(identity,key,title,'',x,y,224,64))
                slots.append(dict(index=byid[identity],x=x,y=y,w=224,h=64,style='engineSetting',
                                  caption=title))
            index=byid['project.engineWorkerCount']
            children.append(label('Worker count title','ENGINE WORKERS','992 345 224 26',17,'fff4f3ef'))
            for choice,workers in enumerate((1,2,4)):
                x=992+74*choice
                for enabled in (False,True):
                    art=Image.new('RGBA',(66,40))
                    draw=ImageDraw.Draw(art)
                    draw.rounded_rectangle((0,0,65,39),radius=5,fill=RED if enabled else BG,outline=EDGE)
                    draw.text((33,20),str(workers),font=font(17,True),fill=WHITE,anchor='mm')
                    art.save(out/f'engine-workers-{workers}-{int(enabled)}.png')
                data=ui.button_data(f'engine-workers-{workers}-1.png',f'engine-workers-{workers}-0.png',choice,3)
                children.append(ui.entry(f'Engine workers {workers}','Button',data,f'{x} 373 66 40',
                    'Yes','Show','Always',remap=[('Data',f'Parameter {index}')]))
            children.append(label('Patch complexity title','PATCH COMPLEXITY (EST.)',
                                  '512 432 520 28',16,'fff4f3ef'))
            for identity,name,area in [
                    ('visual.patchComplexity','Patch complexity level','1096 432 118 28'),
                    ('visual.patchCapacity','Patch reference capacity','512 510 702 26'),
                    ('visual.patchNoteLimit','Patch note limit','512 540 390 26'),
                    ('visual.patchFx','Patch global effects','928 540 286 26')]:
                node=label(name,None,area,16,'fff4f3ef',kind='Value',align='right verticallyCentred'
                           if identity=='visual.patchComplexity' else 'left verticallyCentred')
                ui_map=mpc_navigation.get(mpc_navigation.get(node,'handle remapping'),'map')
                ui_map.append(ui.obj(('key','Data'),('value',f'Parameter {byid[identity]}')))
                children.append(node)
            children.append(ui.entry('Patch complexity meter','Slider',
                ui.obj(('version',2),('sliderType','ColourBar'),('direction','Horizontal'),
                       ('backgroundColour','ff393b40'),('outlineColour','ff62666e'),
                       ('valueColour','ffff304a'),('isBipolar',False),
                       ('handleName',f'Invert/Parameter {byid["visual.patchCapacity"]}')),
                '512 473 702 22','No','Show','Always'))
            children.append(mpc_native_curves.shield(ui,definitions,'Read-only patch complexity','512 473 702 22'))
        elif page['kind']=='macros':
            mpc_extra_panels.browser(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,define=define,label=label,definitions=definitions))
            d.rounded_rectangle((24,156,1256,454),radius=8,fill=PANEL,outline=EDGE)
            d.text((42,166),'PERFORMANCE MACROS',font=font(17,True),fill=WHITE)
            d.line((42,190,1238,190),fill='#626365');d.line((42,320,1238,320),fill='#626365')
            for xx in (326,636,946):
                d.line((xx,196,xx,312),fill='#626365');d.line((xx,326,xx,446),fill='#626365')
            for n,index in enumerate(page['params'][:8]):
                row,col=divmod(n,4);x=24+310*col;y=194+132*row
                node=control(index,x,y,288,124,'macro');mpc_extra_panels.when(node,f"IndexedEnabling/0/2/Parameter {byid['ui.presets.open']}",ui)
                children.append(node);slots.append(dict(index=index,x=x,y=y,w=288,h=124,style='macro'))
                mapping[f'Q-Link {13+col-row*4}']=index
            d.rounded_rectangle((24,466,1256,584),radius=8,fill=PANEL,outline=EDGE)
            for n,index in enumerate(page['params'][8:]):
                x=24+310*n
                caption=['FILTER 1 CUTOFF','FILTER 1 RESONANCE','FILTER 2 CUTOFF','FILTER 2 RESONANCE'][n]
                node=control(index,x,472,288,108,'mainfilter',caption)
                mpc_extra_panels.when(node,f"IndexedEnabling/0/2/Parameter {byid['ui.presets.open']}",ui)
                children.append(node);slots.append(dict(index=index,x=x,y=472,w=288,h=108,style='mainfilter',caption=caption));mapping[f'Q-Link {5+n}']=index
            rects=['20 192 1236 128','20 324 1236 128','20 470 1236 112']
        elif page['kind'] in ('envelopes','envelopepanels'):
            if not native_tabs:
                for key,x,width,style in zip(VOICE_SETTINGS,(24,656),(580,240),('voice','sourceTune')):
                    index=byid[key]
                    children.append(control(index,x,86,width,72,style))
                    slots.append(dict(index=index,x=x,y=86,w=width,h=72,style=style))
            for row,title in enumerate(['AMP','FILTER','MOD 1','MOD 2']):
                panel_x,y,height,plot_height=envelope_panel_geometry(row,native_tabs)
                d.rounded_rectangle((panel_x,y,panel_x+604,y+height),radius=8,fill=PANEL,outline=EDGE)
                d.text((panel_x+14,y+10),title+' ENVELOPE',font=font(21,True),fill=WHITE)
                cy=y+38+plot_height
                d.rounded_rectangle((panel_x+12,y+34,panel_x+592,cy),radius=4,fill='#18191d')
                prefix=['amplitude','filterEnvelope','modEnvelope0','modEnvelope1'][row]
                children.append(mpc_main_panel.envelope_component(ui,definitions,byid,prefix,title+' envelope',
                    f'{panel_x+14} {y+36} 576 {plot_height}'))
                indices=page['params'][row*4:row*4+4]
                compact=native_tabs and row==0
                if compact:indices=[*indices,*page['params'][16:]]
                width,pitch=(88,96) if compact else (136,144)
                captions={'amplitudeVelocityAmount':'AMP VELOCITY','ti2Amplitude3':'SUSTAIN SLOPE'}
                for col,index in enumerate(indices):
                    x=panel_x+14+pitch*col
                    caption=captions.get(params[index]['id'])
                    children.append(control(index,x,cy,width,104,'envmini',caption))
                    slots.append(dict(index=index,x=x,y=cy,w=width,h=104,style='envmini',caption=caption))
                    if col<4:mapping[f'Q-Link {13+col-row*4}']=index
                rects.append(f'{panel_x+10} {cy} 576 108')
        elif mpc_filter_panels.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,define=define,label=label,control=control)):
            pass
        elif mpc_source_panels.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,rects=rects,define=define,label=label,control=control,definitions=definitions,line_segment=line_segment,graph_shield=graph_shield),native_tabs=native_tabs):
            pass
        elif mpc_ti_matrix.build(SimpleNamespace(ui=ui,byid=byid,page=page,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,rects=rects,define=define,label=label)):
            pass
        elif mpc_extra_panels.build(SimpleNamespace(ui=ui,byid=byid,page=page,sub=sub,draw=d,params=params,font=font,children=children,slots=slots,mapping=mapping,rects=rects,define=define,label=label,control=control,graph_image=graph_image,line_segment=line_segment,graph_shield=graph_shield)):
            pass
        else:
            if page['kind']=='oscillators':
                for osc in range(3):
                    x=24+420*osc;wave=byid[f'oscillator{osc+1}'];tune=byid[f'oscillator{osc+1}Semitones']
                    d.rounded_rectangle((x,88,x+392,584),radius=8,fill=PANEL,outline=EDGE)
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
                filter_layers=[(None,'','curve',graphics.filter_sample_points(native_tabs))]
                if native_tabs:
                    page['native_filter_curve']=True
                    filter_layers.extend((bank,f'Preview{letter}',f'preview {letter}',graphics.NATIVE_FILTER_PREVIEW_POINTS)
                                         for bank,letter in enumerate('AB'))
                shared_filter_controls=set()
                def filter_control(index,f,position,title,style='filtermini',link_state=None,filter_modes=None,targets=None,component_index=None,caption_parameter=None):
                    xx=24+628*f+14+144*(position%4);yy=(380,496)[position//4]
                    shared=component_index is not None
                    if shared:style='sharedKnob'
                    if not shared or component_index not in shared_filter_controls:
                        qlink=byid['ui.filter2.cutoffOrOffset'] if native_tabs and f==1 and position==0 else None
                        node=control(component_index if shared else index,xx,yy,136,110,style,
                                     caption_parameter if shared else title,qlink=qlink)
                        if link_state is not None and not shared:mpc_extra_panels.when(node,f'IndexedEnabling/{link_state}/2/Parameter {byid["filterCutoffLink"]}',ui)
                        if filter_modes is not None:mpc_extra_panels.when(node,f'RangedEnabling/7/10/11/Parameter {byid["filter1Mode"]}',ui)
                        children.append(node)
                        if shared:shared_filter_controls.add(component_index)
                    slot=dict(index=index,x=xx,y=yy,w=136,h=110,style=style,caption=title,filter=f,link_state=link_state,filter_modes=filter_modes)
                    if shared:slot.update(component_index=component_index,caption_parameter=caption_parameter)
                    if targets:slot['targets']=targets
                    slots.append(slot)
                for f in range(2):
                    x=24+628*f;d.rounded_rectangle((x,88,x+604,616),radius=8,fill=PANEL,outline=EDGE)
                    mode=byid[f'filter{f+1}Mode'];selector=f'FilterMode{f}'
                    define(selector,[label('filter',f'FILTER {f+1}   >','8 2 170 40',21,'fff4f3ef'),label('mode',None,'192 2 380 40',21,'fff4f3ef','Value')],
                           [ui.action('Mouse Down','Q-Link','Data'),ui.action('Mouse Down','Show Overlay','Data','menu overlay')])
                    children.append(ui.entry(f'Filter {f+1} mode',selector,ui.obj(('version',1),('handleName','Data')),f'{x+6} 92 592 48','Yes','Show','Always',remap=[('Data',f'Parameter {mode}')]))
                    slots.append(dict(index=mode,x=x+6,y=92,w=592,h=48,style='mode'));mapping[f'Q-Link {15+f}']=mode
                    d.rounded_rectangle((x+12,142,x+592,338),radius=4,fill='#18191d')
                    d.rounded_rectangle((x+6,92,x+598,140),radius=4,fill='#18191d')
                    for db in (-60,-36,-12,0,18,42):
                        level=(db-graphics.FILTER_DB_MIN)/(graphics.FILTER_DB_MAX-graphics.FILTER_DB_MIN)
                        yy=144+math.floor(mpc_native_curves.native_y(level,192))
                        d.line((x+14,yy,x+590,yy),fill='#62666e' if db==0 else EDGE)
                        d.text((x+18,yy-12 if db==-60 else yy+2),f'{db:+d} dB',font=font(10),fill=MUTED)
                    for freq in (20,100,1000,10000,18000):
                        xx=x+14+round(math.log(freq/20)/math.log(900)*576);d.line((xx,144,xx,335),fill=EDGE);d.text((xx,340),str(freq//1000)+'k' if freq>=1000 else str(freq),font=font(12),fill=MUTED,anchor='ma')
                    d.text((x+144,150),'STATIC SMALL-SIGNAL',font=font(11),fill=MUTED)
                    available=byid[f'visual.filter{f}.available']
                    for layer,(bank,suffix,caption,points) in enumerate(filter_layers):
                        curves=[]
                        layer_name=f'Filter {f+1}'+(f' {caption}' if suffix else '')
                        for cell in range(0,len(points)-1,3):
                            point=points[cell]
                            stride=points[cell+1]-point
                            curves.extend(line_segment(f'{layer_name} line {point}',
                                'filter-detail-red.png' if f==0 else 'filter-detail-grey.png',
                                point*2,0,2*stride,192,'filter',f,point,sample_stride=stride,preview_bank=bank))
                        curves.append(graph_shield(f'{layer_name} readonly graph','0 0 576 192'))
                        curve_key=f'FilterResponse{suffix}{f}'
                        definitions.append(ui.obj(('key',curve_key),('value',
                            ui.component_definition([],curves,'00000000',ignore_mouse=True))))
                        gates=[f'IndexedEnabling/1/2/Parameter {available}']
                        if native_tabs:gates.append(f'IndexedEnabling/{layer}/3/Parameter {byid["visual.filter.frame"]}')
                        children.append(ui.entry(f'Filter response {caption}',curve_key,
                            ui.obj(('version',1),('handleName','Data')),f'{x+14} 144 576 192',
                            'No','Show','Always',remap=[('Data',f'Parameter {available}')],invalidating=gates))
                    unavailable=label('Unavailable filter model','ANALOG MODEL UNAVAILABLE',f'{x+56} 216 500 48',21,'ffb8bac0')
                    mpc_extra_panels.when(unavailable,f'IndexedEnabling/0/2/Parameter {available}',ui);children.append(unavailable)
                    d.text((x+16,360),'CONTROL',font=font(12),fill=MUTED)
                    for col,(key,width) in enumerate([('cutoff',230),('q',170)]):
                        readout=label('Effective '+key,None,f'{x+104+290*col} 356 {width} 24',13,'ffb8bac0','Value',unit='Hz' if key=='cutoff' else 'Q')
                        remap=next(v for k,v in readout if k=='handle remapping');remap[:]=ui.obj(('version',1),('map',[ui.obj(('key','Data'),('value',f'Parameter {byid[f"visual.filter{f}.{key}"]}'))]));children.append(readout)
                    cutoff=byid['cutoff2Hz' if f else 'cutoffHz'];reso=byid['resonance2Q' if f else 'resonanceQ']
                    if f:
                        binding={} if native_tabs else dict(
                            component_index=byid['ui.filter2.cutoffOrOffset'],
                            caption_parameter=byid['ui.filter2.cutoffOrOffset.caption'])
                        filter_control(cutoff,f,0,'CUTOFF',link_state=0,**binding)
                        filter_control(byid['filter1.graph.offset'],f,0,'OFFSET',link_state=1,
                                       targets=[byid['filter2OffsetSemitones']],**binding)
                    else:filter_control(cutoff,f,0,'CUTOFF')
                    filter_control(reso,f,1,'RESONANCE')
                    filter_control(byid[f'filter{f+1}EnvelopeOctaves'],f,2,'ENV AMOUNT')
                    filter_control(byid[f'filter{f+1}EnvelopePositive'],f,3,'ENV POLARITY','filterSelect')
                    filter_control(byid[f'filter{f+1}KeyTracking'],f,4,'KEYFOLLOW')
                    filter_control(byid[f'filter{f+1}VelocityEnvelope'],f,5,'VEL > ENV')
                    filter_control(byid[f'filter{f+1}VelocityResonance'],f,6,'VEL > RES')
                    if f:filter_control(byid['filterCutoffLink'],f,7,'CUTOFF LINK','sourceRow')
                    else:filter_control(byid['analogDriveRaw'],f,7,'ANALOG DRIVE',filter_modes=[7,8,9,10])
                    for q,index in [(9+f,reso),(5+f,byid[f'filter{f+1}EnvelopeOctaves']),(1+f,byid[f'filter{f+1}KeyTracking'])]:mapping[f'Q-Link {q}']=index
                    if f==0:mapping['Q-Link 13']=cutoff
                    rects.append(f'{x-4} 84 612 532')
            if page['kind']=='filtergraph':
                d.text((28,94),'STATIC RESPONSE  ·  RED: FILTER 1   GREY: FILTER 2',font=font(17,True),fill=WHITE)
                for db in (-60,-36,-12,0,18):
                    y=144+round((1-(db+60)/78)*155);d.line((64,y,1216,y),fill=EDGE);d.text((58,y),str(db),font=font(12),fill=MUTED,anchor='rm')
                for frequency in (20,100,1000,10000,18000):
                    x=64+round(math.log(frequency/20)/math.log(900)*1152);d.line((x,144,x,300),fill=EDGE);d.text((x,308),str(frequency//1000)+'k' if frequency>=1000 else str(frequency),font=font(13),fill=MUTED,anchor='ma')
                for f in range(2):
                    for point in range(192):children.append(graph_image(f'Filter {f+1} response {point}','filter-red.png' if f==0 else 'filter-grey.png',f'{64+point*6} 144 6 156',byid[f'visual.filter.{f}.{point}']))
            for n,index in enumerate(page['params'] if page['kind'] not in ('oscillators','filterpanels') else []):
                row,col=divmod(n,4);x=24+310*col
                compact=page['kind'] in ('oscillators','filtergraph');y=(280+76*row if page['kind']=='oscillators' else 326+80*row) if compact else 94+122*row
                if index is None:
                    if page['kind'] in ('routes','steps'):
                        d.text((x+144,y+50),('ROUTE ' if page['kind']=='routes' else 'STEP ')+f'{sub*4+row+1:02d}',font=font(25,True),fill=MUTED,anchor='mm')
                    continue
                height=70 if compact else 110
                d.rounded_rectangle((x-3,y-3,x+291,y+height+3),radius=8,fill=PANEL,outline=EDGE)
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
        bg=f'page-{pi:02d}.png';panel=mpc_static_panels.save_panel(surface,static_text,out,bg,font,native_shapes=static_shapes)
        root=ui.component_definition([],mpc_static_panels.native_components(ui,panel,definitions)+children,'ff141517')
        tabs.append(ui.obj(('version',1),('tabName',section if sub==0 else f'{section} {sub+1}'),('fnKeyIndex',section_names.index(section)),('fnKeySubIndex',sub),('componentDefinition',root),('qlinkBoundsData',rects)))
        bank_direction='Column' if page.get('combined_sources') or page['kind'] in ('oscillators','filterpanels','lfopanels') else 'RowTopDown'
        qlinks.append(ui.obj(('Tab',section_names.index(section)+1),('SubTab',sub+1),('Bank Direction',bank_direction),('Q-Links',ui.Obj(list(mapping.items())))))
        layout.append(dict(**page,slots=slots,**panel,function_key=section_names.index(section),subtab=sub,qlink_rects=rects,bank_direction=bank_direction))
    selector_count=mpc_control_theme.install(ui,definitions,tabs,layout,params,out,label)
    mpc_navigation.write_header(PROJECT/'src/Navigation.hpp',layout,qlinks,params,native_tabs=native_tabs)
    mpc_choice_panels.install(ui,definitions,tabs,params,label,out,font,native_tabs=native_tabs)
    native_controls(ui,definitions,tabs)
    if native_tabs:
        tabs,qlinks,section_names=mpc_navigation.install_native(ui,definitions,tabs,qlinks,layout,params,label)
        mpc_control_theme.install_parameter_focus(ui,definitions,tabs,params)
    else:
        tabs,qlinks,section_names=mpc_navigation.install(ui,definitions,tabs,qlinks,layout,params,out,label)
    replacements=[
        ui.obj(('key',f'Parameter {i}'),('value',p.get('menuChoices',p.get('choices',['Off','On']))))
        for i,p in enumerate(params)
        if p['id'] not in ('visual.frame','visual.filter.preview','visual.filter.frame')
        and (p['kind'] in ('choice','bool') or p.get('menuChoices'))]
    if native_tabs:
        if not params[byid['visual.settings.health']].get('menuChoices'):
            replacements.append(ui.obj(('key',f'Parameter {byid["visual.settings.health"]}'),
                                       ('value',list(SETTINGS_HEALTH_CHOICES))))
        arp_detents=['OFF']+[str(value) for value in range(128)]
        replacements.extend(ui.obj(('key',f'Parameter {byid[f"ui.arp.velocity.{step}"]}'),
                                   ('value',arp_detents)) for step in range(32))
    tui=ui.obj(('pageData',ui.obj(('version',1),('componentDefinitions',ui.obj(('version',2),('importFiles',[]),('localComponentDefinitions',definitions))),
        ('replacementStrings',replacements),('info',ui.obj(('version',1),('type','CompleteDescription'))),('tabs',tabs))))
    if native_tabs:bind_native_mpc_parameters(tui,qlinks,params)
    if native_tabs:
        program={f'Q-Link {n}':byid[f'ui.qlink.{7+n}'] if n<=3 else 0 if n==9 else -1
                 for n in range(1,17)}
        aliases=graphics.native_mpc_parameter_aliases(params)
        program={key:aliases.get(index,index) for key,index in program.items()}
    else:
        program={f'Q-Link {n}':n if n<=8 else 0 if n==9 else -1 for n in range(1,17)}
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
    render_previews(out,previews,layout,params,section_names,native_tabs=native_tabs)
    print(f'Built {len(tabs)} pages, {len(section_names)} sections, {len(params)} bound parameters and {selector_count} shared dropdowns at 1280 x 628.')


def render_previews(skins,out,pages,params,sections,*,native_tabs):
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
            diameter=int(knob[1]);draw=ImageDraw.Draw(im);pad=max(2,diameter//12)
            draw.ellipse((x+pad,y+pad,x+diameter-pad,y+diameter-pad),fill='#282a2f',outline='#aeb0b7',width=2)
            draw.arc((x+2,y+2,x+diameter-2,y+diameter-2),135,405,fill='#62666e',width=3)
            angle=135+270*float(pos or 0)
            draw.arc((x+2,y+2,x+diameter-2,y+diameter-2),135,angle,fill=RED,width=3)
            radians=math.radians(angle);center=(x+diameter/2,y+diameter/2)
            draw.line([center,(center[0]+math.cos(radians)*diameter*.3,center[1]+math.sin(radians)*diameter*.3)],fill=WHITE,width=2)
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
            for source in sources:pages.append(dict(source,preview_values=key,title=source['title']+' — '+title))
    overview=next((p for p in pages if p.get('main_overview') or (p['title']=='OSC MIX' and p.get('native_source_viewport'))),None)
    if overview is not None and actual.get('table_values'):
        pages.append(dict(overview,preview_values='table_values',title='PERFORMANCE — WAVETABLES'))
    for n,page in enumerate(pages):
        if page.get('native_hidden'):continue
        sample=actual.get(page.get('preview_values','values'),[])
        params=[dict(p,default=sample[i] if i<len(sample) else p['default']) for i,p in enumerate(json.loads((PROJECT/'parameters.json').read_text()))]
        for osc in range(3):
            dual=params[byid[f'source{osc}.classic.waveOrWidth']]
            if params[byid[f'source{osc}.classic.pulseRegion']]['default']<.5:
                position=dual['default']*63;wave=int(position)+1;blend=round((position-int(position))*100)
                dual['classic_dual_text']=f'{wave} / {min(wave+1,64)} {blend}%' if 0<blend<100 else f'{wave+(blend==100)} '+('Sine' if wave+(blend==100)==1 else 'Triangle' if wave+(blend==100)==2 else 'Spectral')
            else:dual['classic_dual_text']=f"{50+dual['default']*50:.1f}%"
        im=Image.open(skins/page['background']).convert('RGBA');d=ImageDraw.Draw(im)
        for slot in page['slots']:
            if slot.get('region') is not None and round(params[byid[f"source{slot['source']}.classic.pulseRegion"]]['default'])!=slot['region']:continue
            if slot.get('detail_state') is not None and round(params[byid['ui.filter.settings']]['default'])!=slot['detail_state']:continue
            if slot.get('family') is not None and round(params[byid[f"source{slot['source']}.algorithm"]]['default'])!=slot['family']:continue
            if slot.get('mode') is not None and round(params[byid[f"oscillator{slot['source']+1}"]]['default'])!=slot['mode']:continue
            if slot.get('link_state') is not None and round(params[byid['filterCutoffLink']]['default'])!=slot['link_state']:continue
            if slot.get('filter_modes') is not None and round(params[byid[f"filter{slot['filter']+1}Mode"]]['default']) not in slot['filter_modes']:continue
            p=params[slot['index']];x=slot['x'];y=slot['y'];w=slot['w'];style=slot['style']
            if style in ('mode','fxmini','fxheader','fxenable','chip','dropdown','amount','modSelect','modDepth','browser','source.mode','source.tableSelector','source.fmSelector','source.smooth','subWaveSwitch') or style.startswith('step.'):continue
            if style in ('sourceFMMode','filterSelect'):
                d.text((x+w/2,y+11),slot.get('caption') or theme.title(p),font=font(14),fill=WHITE,anchor='mm')
            elif style=='mixerSelect':
                d.text((x+12,y+24),slot['caption'],font=font(16),fill=WHITE,anchor='lm');d.text((x+132,y+24),value(p),font=font(20),fill=WHITE,anchor='lm');d.text((x+248,y+24),'v',font=font(18),fill=WHITE,anchor='lm')
            elif style=='sourceRow':
                overview=w>=168 and slot['h']>=124
                tight=slot['h']<100
                diameter=80 if overview else 48 if tight else 64
                title_size=16 if overview else 12 if w<=mpc_source_grid.SECTION_CONTROL_WIDTH else 14
                d.text((x+w/2,y+(9 if tight else 11)),slot.get('caption') or theme.title(p),font=font(title_size),fill=WHITE,anchor='mm')
                if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+(w-100)//2,y+26)
                else:paste(im,f'knob-{diameter}-{"bi" if "component_index" not in slot and (p["min"]<0 or p["id"]=="oscillatorMix") else "uni"}.png',x+(w-diameter)//2,y+(20 if overview else 18 if tight else 22),norm(p))
                d.text((x+w/2,y+(113 if overview else 75 if tight else 93)),value(p),font=font(14 if tight else 18 if overview or p['kind']=='bool' else 16),fill=WHITE,anchor='mm')
            elif style in ('source','sourceWide','sourceTune') and (p['kind']=='choice' or p.get('menuChoices')):
                paste(im,f'source-menu-{w}.png',x,y+24)
                d.text((x+10,y+4),slot['caption'],font=font(15),fill=WHITE)
                d.text((x+12,y+24+(slot['h']-24)/2),value(p),font=font(21),fill=WHITE,anchor='lm')
                d.text((x+w-28,y+24+(slot['h']-24)/2),'v',font=font(19),fill=WHITE,anchor='lm')
            elif style=='sourceTune':
                d.text((x+76,y+4),slot['caption'],font=font(15),fill=MUTED)
                paste(im,f'knob-64-{"bi" if p["min"]<0 else "uni"}.png',x,y+6,norm(p))
                d.text((x+76,y+48),value(p),font=font(20),fill=WHITE,anchor='lm')
            elif style=='macro':
                d.text((x+144,y+12),(slot.get('caption') or theme.title(p)),font=font(20,True),fill=WHITE,anchor='mm')
                paste(im,'knob-80-uni.png',x+28,y+22,norm(p))
                d.text((x+124,y+46),value(p),font=font(23),fill=WHITE)
                d.text((x+144,y+112),theme.MACRO_HINTS[slot['index']-1],font=font(16),fill=MUTED,anchor='mm')
            elif style=='mainCompact':
                d.text((x+60,y+8),slot['caption'],font=font(11),fill=WHITE,anchor='mm')
                paste(im,f'knob-48-{"bi" if p["min"]<0 else "uni"}.png',x+1,y+12,norm(p),size=(44,44))
                d.text((x+50,y+36),value(p),font=font(13),fill=WHITE,anchor='lm')
            elif style in ('filtermini','sharedKnob'):
                d.text((x+68,y+10),slot.get('caption') or theme.title(p),font=font(14),fill=WHITE,anchor='mm');paste(im,f'knob-64-{"bi" if "component_index" not in slot and p["min"]<0 else "uni"}.png',x+36,y+22,norm(p));d.text((x+68,y+99),value(p),font=font(14),fill=WHITE,anchor='mm')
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
                d.text((x+w/2,y+(9 if tight else 11)),caption,font=font(title_size),fill=WHITE,anchor='mm')
                if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+(w-100)//2,y+26)
                else:paste(im,f'knob-{diameter}-{"bi" if p["min"]<0 else "uni"}.png',x+(w-diameter)//2,y+dial_y,norm(p))
                d.text((x+w/2,y+value_mid),value(p),font=font(18 if p['kind']=='bool' else value_size),fill=WHITE,anchor='mm')
            elif style in ('mixer','mixerMain'):
                d.text((x+w/2,y+12),slot['caption'],font=font(17 if style=='mixerMain' else 16),fill=WHITE,anchor='mm')
                paste(im,f'knob-80-{"bi" if p["min"]<0 or p['id']=='oscillatorMix' else "uni"}.png',x+(w-80)//2,y+26,norm(p))
                d.text((x+w/2,y+slot['h']-11),value(p),font=font(18),fill=WHITE,anchor='mm')
            elif style=='unisonHeader':
                d.text((x,y+14),'UNISON',font=font(16),fill=WHITE);paste(im,'knob-48-uni.png',x+96,y,norm(p));d.text((x+158,y+12),value(p),font=font(21),fill=WHITE)
            elif style=='mainfilter':
                d.text((x+8,y+2),slot['caption'],font=font(17),fill=WHITE)
                paste(im,'knob-80-uni.png',x+8,y+24,norm(p));d.text((x+102,y+50),value(p),font=font(23),fill=WHITE)
            elif (p['kind']=='choice' or p.get('menuChoices')) and p['id'] not in ('unison','oscillatorMix','oscillatorSectionGain','oscillator3Level','subLevel','noiseLevel','ringModLevel'):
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
                    paste(im,f'knob-64-{"bi" if p["min"]<0 else "uni"}.png',x+4,y+3,norm(p));d.text((x+80,y+3),(slot.get('caption') or theme.title(p)),font=font(17),fill=MUTED);d.text((x+80,y+37),value(p),font=font(20),fill=WHITE)
            elif style=='voice':
                d.text((x,y),slot.get('caption') or theme.title(p),font=font(16),fill=WHITE)
                d.text((x+8,y+28),value(p),font=font(20),fill=WHITE)
                d.text((x+w-24,y+28),'v',font=font(18),fill=WHITE)
            elif style=='engineSetting':
                d.rectangle((x,y,x+w-1,y+slot['h']-1),fill=PANEL)
                d.text((x+12,y+7),slot['caption'],font=font(17,True),fill=WHITE)
                d.text((x+w-12,y+7),value(p),font=font(17),fill=WHITE,anchor='ra')
                d.text((x+12,y+slot['h']-21),slot.get('hint',''),font=font(14),fill=MUTED)
            elif style=='envmini':
                diameter=48 if w<100 else 64
                polarity='bi' if p['min']<0 else 'uni'
                d.text((x+w/2,y+9),slot.get('caption') or theme.title(p).split()[-1].upper(),
                       font=font(11 if w<100 else 15),fill=MUTED,anchor='mm')
                paste(im,f'knob-{diameter}-{polarity}.png',x+(w-diameter)//2,y+20,norm(p))
                d.text((x+w/2,y+30+diameter),value(p),font=font(14),fill=WHITE,anchor='mm')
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
            for f in range(2):
                x=24+628*f;d.text((x+14,98),f'FILTER {f+1}  >',font=font(21),fill=WHITE);d.text((x+200,98),value(params[byid[f'filter{f+1}Mode']]),font=font(21),fill=WHITE)
                if params[byid[f'visual.filter{f}.available']]['default']:
                    for point,next_point in zip(filter_points,filter_points[1:]):
                        line_preview(im,'filter-detail-red.png' if f==0 else 'filter-detail-grey.png',
                                     x+14+point*2,144,192,'filter',f,point,sample_stride=next_point-point)
                else:d.text((x+56,230),'ANALOG MODEL UNAVAILABLE',font=font(21),fill=MUTED)
                d.text((x+104,359),value(params[byid[f'visual.filter{f}.cutoff']]),font=font(13),fill=MUTED)
                d.text((x+394,359),value(params[byid[f'visual.filter{f}.q']]),font=font(13),fill=MUTED)
        if page['kind']=='filtergraph':
            for f in range(2):
                for point in range(192):paste(im,'filter-red.png' if f==0 else 'filter-grey.png',64+point*6,144,params[byid[f'visual.filter.{f}.{point}']]['default'],156,128)
        # Native Envelope widget preview uses its four bound defaults.
        if page['kind']=='envelopepanels':
            for row in range(4):
                panel_x,panel_y,_,height=envelope_panel_geometry(row,native_tabs)
                x,y=panel_x+14,panel_y+36
                stages=[params[i] for i in page['params'][row*4:row*4+4]]
                sustain_y=y+height-7-round(norm(stages[2])*(height-13))
                floor=y+height-6
                points=[(x+8,floor),(x+60+int(norm(stages[0])*70),y+4),
                        (x+250,sustain_y),(x+440,sustain_y),(x+568,floor)]
                d.polygon(points+[(x+568,floor+2),(x+8,floor+2)],fill='#45202b');d.line(points,fill=RED,width=3,joint="curve")
                for xx,yy in points[1:-1]:d.ellipse((xx-5,yy-5,xx+5,yy+5),fill=RED,outline=WHITE)
        if page['kind']=='envelopes':
            for row,title in enumerate(['AMP','FILTER','MOD 1','MOD 2']):
                y=90+124*row;stages=[params[i] for i in page['params'][row*4:row*4+4]]
                d.text((40,y+8),title,font=font(17,True),fill=WHITE)
                sustain=norm(stages[2]);points=[(42,y+103),(84+int(norm(stages[0])*35),y+37),(190,y+102-int(sustain*65)),(302,y+102-int(sustain*65)),(374,y+103)]
                d.polygon(points+[(374,y+104),(42,y+104)],fill='#45202b');d.line(points,fill=RED,width=3,joint="curve")
                for x,yy in points[1:-1]:d.ellipse((x-4,yy-4,x+4,yy+4),fill=RED,outline=WHITE)
        if page['kind']=='filterdetails':
            for state in range(3):paste(im,f'filter-settings-{state}-{"on" if state==round(params[byid["ui.filter.settings"]]["default"]) else "off"}.png',32+416*state,90)
        mpc_source_panels.render(SimpleNamespace(page=page,draw=d,params=params,byid=byid,paste=paste,image=im,font=font,norm=norm,value=value,actual=actual,line_preview=line_preview,skins=skins))
        context=SimpleNamespace(page=page,draw=d,params=params,byid=byid,paste=paste,image=im,font=font,
                                norm=norm,value=value,actual=actual,line_preview=line_preview,skins=skins)
        if page.get('main_overview'):mpc_main_panel.render(context)
        elif page['kind']=='tiMatrix':mpc_ti_matrix.render(context)
        else:mpc_extra_panels.render(context)
        mpc_control_theme.render(SimpleNamespace(page=page,draw=d,params=params,paste=paste,image=im,font=font,value=value,actual=actual,skins=skins))
        if page['kind']=='settings':
            health=round(params[byid['visual.settings.health']]['default'])
            for title,x,(first,last) in SETTINGS_HEALTH_LIGHTS:
                state,_=SETTINGS_HEALTH_ART[first<=health<=last]
                paste(im,f'settings-health-{state}.png',x,28)
                d.text((x+24,36),title,font=font(15),fill=WHITE,anchor='lm')
            selected=round(params[byid['project.engineWorkerCount']]['default'])
            d.text((992,358),'ENGINE WORKERS',font=font(17),fill=WHITE,anchor='lm')
            for choice,workers in enumerate((1,2,4)):
                paste(im,f'engine-workers-{workers}-{int(choice==selected)}.png',992+74*choice,373)
            score=params[byid['visual.patchComplexity']]['default']
            capacity=max(0,min(100,params[byid['visual.patchCapacity']]['default']))
            complexity_fill=1-capacity/100
            note_limit=round(params[byid['visual.patchNoteLimit']]['default'])
            effects=round(params[byid['visual.patchFx']]['default'])
            d.text((512,446),'PATCH COMPLEXITY (EST.)',font=font(16),fill=WHITE,anchor='lm')
            d.text((1214,446),f'x{score:.2f}',font=font(16),fill=WHITE,anchor='rm')
            d.rectangle((512,473,1214,495),fill='#393b40',outline='#62666e')
            if complexity_fill>0:d.rectangle((513,474,513+round(700*complexity_fill),494),fill='#ff304a')
            d.text((512,523),f'{capacity:.1f}% reference capacity',font=font(16),fill=WHITE,anchor='lm')
            d.text((512,553),f'Note limit: {note_limit} / 16',font=font(16),fill=WHITE,anchor='lm')
            d.text((928,553),f'Global FX: {effects} enabled',font=font(16),fill=WHITE,anchor='lm')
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
        if page.get('is_more') or page.get('has_more') or legacy_more:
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
    cards='\n'.join(f'<button data-group="{p["section"]}" onclick="show({i})">{html.escape(p["title"])}</button>'
                    for i,(_,p) in enumerate(visible))
    files=[f'{n:02d}-{p["section"].lower()}-screen.png' for n,p in visible]
    popup=mpc_browser_preview.render(skins,out,params,actual,font)
    if popup:
        cards+=f'<button onclick="show({len(files)})">PRESET GRID</button>';files.append(popup)
    names=json.dumps(files)
    (out/'index.html').write_text(f'''<!doctype html><meta charset="utf-8"><title>Virion MPC skin previews</title>
<style>body{{background:#111214;color:#eee;font:16px system-ui;margin:20px}}button{{background:#26282d;color:#eee;border:1px solid #555;padding:12px;margin:3px;cursor:pointer}}button.active{{background:#a21931}}img{{width:100%;max-width:1280px;display:block;margin:20px auto}}nav{{max-width:1280px;margin:auto}}p{{max-width:1280px;margin:12px auto}}</style>
<p>1280 × 628 editor with illustrative MPC framing.</p><nav>{cards}</nav><img id="screen" alt="Virion skin page"><script>const files={names};function show(n){{document.getElementById('screen').src=files[n];document.querySelectorAll('button').forEach((b,i)=>b.classList.toggle('active',i===n));}}show(0);</script>''')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--sdk',type=Path,required=True)
    parser.add_argument('--native-tabs',action='store_true',help='Generate separate native MPC tabs for the recovery build')
    args=parser.parse_args()
    build(args.sdk.resolve(),native_tabs=args.native_tabs)
