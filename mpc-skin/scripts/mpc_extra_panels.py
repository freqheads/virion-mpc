"""Native LFO/FX cards, arp steps and modulation dropdown list widgets."""
from PIL import Image,ImageDraw
import mpc_skin_theme as theme
import mpc_effects
from itertools import product

WHITE='#f4f3ef';MUTED='#aeb0b7';RED='#ed2443';PANEL='#212225';EDGE='#393b40'

def arp_step_geometry(page):
    start,stop=page.get('arp_steps',(0,32))
    banked='arp_steps' in page
    for step in range(start,stop):
        yield step,28+76*(step%16),208 if banked else 208+194*(step//16),256 if banked else 112

# The two FX substates share this grouping in native controls and previews.
FX_STAGES = [
    [('REVERB', ['reverbSize','reverbDamping','reverbMix','reverbMode','reverbType','reverbPredelayMs','reverbSync','reverbBeats','reverbColor','reverbFeedback']),
     ('DELAY', ['delaySeconds','delayFeedback','delayMix','delaySync','delayBeats','delayType','delayMode','tapeRatio','tapeLeftClock','tapeRightClock','delayModRateHz','delayModDepthMs','delayWaveform','delayBandwidthHz','delayColor']),
     ('CHORUS', ['chorusRateHz','chorusDepthMs','chorusMix','chorusType','chorusWaveform','chorusDelayMs','chorusFeedback','chorusSecondaryMix','chorusBalance','chorusCrossoverHz','phaserStages','phaserMix','phaserRateHz','phaserDepth','phaserFrequencyHz','phaserFeedback','phaserSpread'])],
    [('DISTORTION & ANALOG COLORATION', ['drive','distortionMix','distortionType','distortionHighCutHz','distortionTreble','distortionTone','distortionQuality','characterType','characterAmount','characterTuneHz']),
     ('ATOMIZER', ['atomizerMode','atomizerMix','atomizerBeats','atomizerReverse','atomizerFreeze','atomizerTranspose','atomizerGate']),
     ('EQ', ['eqLowGainDb','eqLowFrequencyHz','eqMidGainDb','eqMidFrequencyHz','eqMidQ','eqHighGainDb','eqHighFrequencyHz'])]
]
for _stage in FX_STAGES:
    for _title,_keys in _stage:
        _keys[:0]=({'REVERB':['reverbEnabled'],'DELAY':['delayEnabled'],
                   'CHORUS':['chorusEnabled','phaserEnabled'],
                   'DISTORTION & ANALOG COLORATION':['distortionEnabled','characterEnabled'],
                   'ATOMIZER':['atomizerEnabled'],'EQ':['eqEnabled']}[_title])

def fx_caption(key):
    if key.endswith('Enabled'):
        return {'filterBank':'FILTER BANK','character':'COLORATION','eq':'EQ'}.get(key[:-7],key[:-7].upper())+' ON'
    aliases={'expanded':'EXPANDED FX','reverbType':'ROOM PRESET','chorusType':'ALGORITHM','delayType':'ALGORITHM','delayMode':'MODE / PATTERN','characterType':'COLORATION','distortionType':'ALGORITHM','drive':'DRIVE','distortionMix':'MIX','delaySeconds':'TIME','chorusRateHz':'RATE','chorusDepthMs':'DEPTH','chorusMix':'MIX','reverbSize':'SIZE','reverbDamping':'DAMPING','reverbMix':'MIX'}
    if key in aliases:return aliases[key]
    import re
    key=re.sub(r'^(reverb|chorus|delay|distortion|atomizer|eq)', '', key)
    key=re.sub(r'(Hz|Ms|Db)$','',key)
    return re.sub(r'([a-z])([A-Z])',r'\1 \2',key).upper()


def when(node,handle,ui):
    bounds=next(v for k,v in node if k=='bounds')
    for i,(key,value) in enumerate(bounds):
        if key=='version':bounds[i]=(key,2)
    # Conditional gates apply independently of the component's own binding.
    # Static images and labels must keep Show when they expose no Data handle.
    for i,(key,value) in enumerate(bounds):
        if key=='additionalInvalidatingHandles':bounds[i]=(key,value+[handle]);break
    else:bounds.append(('additionalInvalidatingHandles',[handle]))


def browser(c):
    ui=c.ui;b=c.byid;open_handle=f"Parameter {b['ui.presets.open']}"
    def entry(index,key,kids,bounds,actions,bg='00000000'):
        c.define(key,kids,actions)
        return ui.entry(key,key,ui.obj(('version',1),('handleName','Data')),bounds,'Yes','Show','Always',remap=[('Data',f'Parameter {index}')])
    category=b['browser.category'];current=b['browser.current']
    c.children.append(entry(category,'BrowserCategory',[c.label('title','CATEGORY','14 0 252 20',12),c.label('value',None,'14 20 230 34',22,'fff4f3ef','Value'),c.label('arrow','v','246 20 24 32',19,'fff4f3ef')],'24 88 280 56',[ui.action('Mouse Down','Show Overlay','Data','menu overlay')]))
    c.children.append(entry(current,'BrowserCurrent',[c.label('title','PRESET','14 0 890 20',12),c.label('value',None,'14 20 850 34',23,'fff4f3ef','Value'),c.label('arrow','v','890 20 24 32',19,'fff4f3ef')],'328 88 928 56',[ui.action('Mouse Down','Toggle Switch',open_handle)]))
    for x,w in [(24,280),(328,928)]:c.draw.rounded_rectangle((x,88,x+w,144),radius=7,fill=PANEL,outline=EDGE)
    c.slots.append(dict(index=category,x=24,y=88,w=280,h=56,style='browser'))
    nodes=[]
    for row in range(21):
        index=b[f'browser.row.{row}'];load=b[f'browser.load.{row}'];line,col=divmod(row,3);x=416*col;y=line*52
        key=f'BrowserRow{row}';kids=[ui.entry('cell background','Image',ui.obj(('version',2),('imageType','Regular'),('colour','0'),('image','browser-cell.png')),'0 0 400 48','No','Show','Always'),c.label('preset name',None,'12 0 376 48',20,'fff4f3ef','Value')]
        c.define(key,kids,[ui.action('Mouse Down','Toggle Switch',f'Parameter {load}'),ui.action('Mouse Down','Toggle Switch',open_handle),ui.action('Enter Pressed','Toggle Switch',f'Parameter {load}'),ui.action('Enter Pressed','Toggle Switch',open_handle)])
        node=ui.entry(key,key,ui.obj(('version',1),('handleName','Data')),f'{x} {y} 400 48','Yes','Hide','Always',remap=[('Data',f'Parameter {index}')],invalidating=[f'NonZero/Parameter {index}'])
        nodes.append(node);c.slots.append(dict(index=load,x=24+x,y=150+y,w=400,h=48,style='browser'))
    for name,x in [('previous',0),('next',1032)]:
        index=b['browser.'+name];key='Browser-'+name
        c.define(key,[c.label('caption',name.upper(),'0 0 200 48',20,'fff4f3ef',align='horizontallyCentred verticallyCentred')],[ui.action('Mouse Down','Toggle Switch',f'Parameter {index}')])
        nodes.append(ui.entry(key,key,ui.obj(('version',1),('handleName','Data')),f'{x} 386 200 48','Yes','Show','Always',remap=[('Data',f'Parameter {index}')]))
        c.slots.append(dict(index=index,x=x+24,y=536,w=200,h=48,style='browser'))
    status=ui.label_data('Value','ffb8bac0',17,'horizontallyCentred verticallyCentred')
    nodes.append(ui.entry('Browser page count','Label',status,'210 386 810 48','No','Show','Always',remap=[('Data',f'Parameter {b["browser.count"]}')]))
    c.define('PresetListPanel',nodes,[])
    # Opaque background covers the controls behind the open preset list.
    panel_def=next(x for x in c.definitions if next(v for k,v in x if k=='key')=='PresetListPanel')
    definition=next(v for k,v in panel_def if k=='value')
    for i,(key,value) in enumerate(definition):
        if key=='backgroundData':definition[i]=(key,ui.background_data('ff141517'))
    height=470 if c.page.get('main_overview') else 438
    panel=ui.entry('Preset dropdown','PresetListPanel',ui.obj(('version',1),('handleName','Data')),f'24 150 1232 {height}','No','Show','Always',remap=[('Data','Parameter 0')],invalidating=['IndexedEnabling/1/2/'+open_handle])
    c.children.append(panel)


def assets(out,font):
    theme.dropdown_art((400,48)).save(out/'browser-cell.png')
    strip=Image.new('RGBA',(100,48*127))
    for frame in range(127):
        # Keep the readout above this small slider unobscured. Its metal rail
        # and cap use the same renderer as every larger horizontal fader.
        tile=Image.new('RGBA',(100,48))
        tile.alpha_composite(theme.fader(100,frame).resize((100,24),Image.Resampling.LANCZOS),(0,24))
        strip.paste(tile,(0,frame*48))
    strip.save(out/'chip-fader.png')
    for on in (False,True):
        im=theme.switch_art((100,48),on);d=ImageDraw.Draw(im)
        d.text((50,24),'ON' if on else 'OFF',font=font(16,True),fill=WHITE,anchor='mm');im.save(out/f'chip-{"on" if on else "off"}.png')
        for step in range(32):
            im=theme.switch_art((72,48),on);d=ImageDraw.Draw(im)
            d.text((36,24),f'{step+1:02d}',font=font(20,True),fill=WHITE if on else MUTED,anchor='mm');im.save(out/f'step-{step+1:02d}-{"on" if on else "off"}.png')
        strip=Image.new('RGBA',(72,112*128))
        for frame in range(128):
            d=ImageDraw.Draw(strip);y=frame*112
            d.rounded_rectangle((0,y,71,y+111),radius=4,fill='#18191d',outline=EDGE)
            height=round(frame/127*100)
            for gy in (27,55,83):d.line((4,y+gy,67,y+gy),fill='#2d2f31')
            if height:
                bar=theme.gradient((52,height),'#ff344c' if on else '#74777a','#b30024' if on else '#3a3d40').convert('RGBA')
                strip.paste(bar,(10,y+106-height))
        strip.save(out/f'step-velocity-{"on" if on else "off"}.png')


def build(c):
    ui=c.ui;byid=c.byid;page=c.page;kind=page['kind'];d=c.draw
    def add(index,x,y,w,h,style):
        c.slots.append(dict(index=index,x=x,y=y,w=w,h=h,style=style))
    def mapq(q,index):c.mapping[f'Q-Link {q}']=index
    def custom(index,name,kids,bounds,actions,*,define_here=True):
        key=f'Extra-{name}-{index}'
        if define_here:c.define(key,kids,actions)
        c.children.append(ui.entry(name,key,ui.obj(('version',1),('handleName','Data')),bounds,'Yes','Hide','Always',remap=[('Data',f'Parameter {index}')]))
    if kind=='lfopanels':
        for channel in range(2):
            x=24+628*channel;d.rounded_rectangle((x,88,x+604,584),radius=8,fill=PANEL,outline=EDGE)
            shape=byid[f'ui.lfo{channel}.waveform'];rate=byid[f'lfo{channel}.rateHz'];sync=byid[f'lfo{channel}.tempoSync'];cycle=byid[f'lfo{channel}.beatsPerCycle']
            custom(shape,'LFO shape',[c.label('name',f'LFO {channel+1}   >','8 0 170 44',21,'fff4f3ef'),c.label('value',None,'192 0 380 44',21,'fff4f3ef','Value')],f'{x+6} 92 592 48',[ui.action('Mouse Down','Show Overlay','Data','menu overlay')])
            add(shape,x+6,92,592,48,'mode');mapq(13+channel,shape)
            d.rounded_rectangle((x+12,140,x+592,336),radius=4,fill='#18191d')
            d.rounded_rectangle((x+6,92,x+598,140),radius=4,fill='#18191d')
            d.line((x+14,238,x+590,238),fill='#383a3b')
            for point in range(96):c.children.extend(c.line_segment(f'LFO {channel+1} line {point}','lfo-line.png',x+14+point*6,142,6,192,'lfo',channel,point))
            for state in (0,1):c.children.append(ui.entry(f'LFO {channel+1} shape speed editor {state}','XYPad',ui.obj(('version',1),('xPositionHandle',f'Parameter {shape}'),('yPositionHandle',f'Parameter {cycle if state else rate}'),('image','puck-red.png')),f'{x+14} 142 576 192','No','Hide','Always',invalidating=[f'IndexedEnabling/{state}/2/Parameter {sync}']))
            c.children.append(c.graph_shield(f'LFO {channel+1} readonly graph',f'{x+13} 142 577 192'))
            for index,xx,yy,q in [(rate,x+6,346,9+channel),(sync,x+308,346,5+channel),(cycle,x+6,466,1+channel)]:
                c.children.append(c.control(index,xx,yy,288,110));add(index,xx,yy,288,110,'normal');mapq(q,index)
            d.text((x+572,316),'1 SECOND',font=c.font(12),fill=MUTED,anchor='ra')
            c.rects.append(f'{x-4} 84 612 496')
        return True
    if kind in ('effectpanels','effectbank'):
        groups=FX_STAGES[page['fx_stage']] if kind=='effectpanels' else [('FILTER BANK',[])]
        if kind=='effectpanels':
            enable=byid['effects.expanded']
            custom(enable,'Expanded FX',[c.label('caption','EXPANDED FX','0 0 148 15',11,'ffb8bac0',align='horizontallyCentred verticallyCentred'),ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),'24 16 100 48','Yes','Show','Always')],'906 4 148 64',ui.control_actions('knob overlay'))
            add(enable,906,4,148,64,'fxenable');mapq(16,enable);c.rects.append('906 4 148 64')
        serial=0;effect_definitions=set()
        for group,(title,_) in enumerate(groups):
            x=24+416*group;panel_width=400 if kind=='effectpanels' else 1232
            d.rounded_rectangle((x,88,x+panel_width,584),radius=8,fill=PANEL,outline=EDGE)
            selector,cases=mpc_effects.panel_cases(title)
            if title=='DISTORTION & ANALOG COLORATION':
                d.text((x+12,98),'DISTORTION &',font=c.font(12,True),fill=WHITE)
                d.text((x+12,115),'ANALOG COLORATION',font=c.font(12,True),fill=WHITE)
            else:d.text((x+12,104),title,font=c.font(19,True),fill=WHITE)
            d.line((x+12,142,x+panel_width-12,142),fill='#5b5d5f')
            if selector:
                index=byid['effects.'+selector];xx=x+160;width=panel_width-172
                d.rounded_rectangle((xx,94,xx+width,136),radius=5,fill='#18191d',outline=EDGE)
                options=c.params[index].get('menuChoices',c.params[index].get('choices',[]))
                size=min(17,max(12,int((width-30)/max(map(len,options))/.6)))
                kids=[c.label('value',None,f'8 0 {width-34} 48',size,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred'),c.label('arrow','v',f'{width-25} 0 20 48',16,'fff4f3ef')]
                custom(index,'Effect type',kids,f'{xx} 91 {width} 48',[ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')])
                add(index,xx,91,width,48,'fxheader');c.slots[-1]['value_size']=size;mapq(13+group,index);c.rects.append(f'{xx} 91 {width} 48')
            else:d.text((x+panel_width-18,112),'3-BAND',font=c.font(16),fill=MUTED,anchor='rm')
            columns=3 if title in ('CHORUS','FILTER BANK') else 2
            cell=(panel_width-16)//columns
            positions={}
            for state,items in cases.items():
                for i,item in enumerate(items):
                    for key in item if isinstance(item,tuple) else [item]:
                        positions.setdefault((i,key),[]).append(state)
            for (i,key),states in positions.items():
                index=byid['effects.'+key];p=c.params[index];xx=x+8+(i%columns)*cell;yy=150+(i//columns)*72
                caption=fx_caption(key);options=p.get('menuChoices',p.get('choices',[]))
                size=min(16,max(10,int((cell-16)/max(1,max(map(len,options),default=1))/.6)))
                kids=[c.label('name',caption,f'0 0 {cell} 15',11,'ffb8bac0',align='horizontallyCentred verticallyCentred')]
                choice=p['kind']=='choice' or p.get('menuChoices')
                if p['kind']=='bool':kids.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),f'{(cell-100)//2} 20 100 48','Yes','Show','Always'))
                elif choice:
                    kids.extend([c.label('value',None,f'4 20 {cell-25} 48',size,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred'),c.label('arrow','v',f'{cell-20} 20 16 48',12,'fff4f3ef')])
                else:kids.extend([ui.entry('knob','Knob',ui.knob_filmstrip_data('knob-48-bi.png' if p['min']<0 else 'knob-48-uni.png',127),f'{(cell-48)//2} 13 48 48','No','Show','Always'),c.label('value',None,f'0 58 {cell} 14',11,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred',unit=p['unit'])])
                conditions=([(selector,states,len(cases))] if selector else [])+mpc_effects.field_gates(key)
                # Reuse one widget for contiguous mode ranges. Separate
                # widgets are needed only for disjoint alternatives.
                choices=[[(gate,allowed,count) for allowed in mpc_effects.mode_ranges(values)]
                         for gate,values,count in conditions if len(set(values))<count]
                for gates in product(*choices):
                    actions=[ui.action('Mouse Down','Show Overlay','Data','menu overlay')] if choice else ui.control_actions('knob bipolar' if p['min']<0 else 'knob overlay')
                    definition=f'EffectControl-{index}-{cell}'
                    if definition not in effect_definitions:
                        c.define(definition,kids,actions);effect_definitions.add(definition)
                    c.children.append(ui.entry(f'Effect control {serial}',definition,ui.obj(('version',1),('handleName','Data')),f'{xx} {yy} {cell} 72','Yes','Hide','Always',remap=[('Data',f'Parameter {index}')]))
                    serial+=1
                    for gate,values,count in gates:when(c.children[-1],mpc_effects.visibility_handle(gate,values,count,byid),ui)
                    add(index,xx,yy,cell,72,'fxmini');c.slots[-1].update(caption=caption,value_size=size,fx_conditions=list(gates))
                if not selector and i<3:
                    mapq(1+i,index);c.rects.append(f'{xx} {yy} {cell} 72')
        return True
    if kind=='arpgrid':
        start,stop=page.get('arp_steps',(0,32))
        banked='arp_steps' in page
        for n,index in enumerate(page['params'][:10]):
            p=c.params[index];x=28+122*n;y=90;caption=theme.title(p).replace('ARP ','').upper()
            kids=[c.label('name',caption,'4 0 104 20',12)]
            if p['kind']=='choice' or p.get('menuChoices'):kids.extend([c.label('value',None,'4 24 90 40',17,'fff4f3ef','Value'),c.label('arrow','v','94 24 18 40',16,'fff4f3ef')])
            elif p['kind']=='bool':kids.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),'6 22 100 48','Yes','Show','Always'))
            else:kids.extend([c.label('value',None,'4 20 104 24',15,'fff4f3ef','Value',unit=p['unit']),ui.entry('fader','Knob',ui.knob_filmstrip_data('chip-fader.png',127,'Horizontal'),'6 22 100 48','No','Show','Always')])
            overlay='menu overlay' if p['kind']=='choice' else 'knob overlay'
            actions=[ui.action('Mouse Down','Show Overlay','Data','menu overlay')] if p['kind']=='choice' or p.get('menuChoices') else ui.control_actions(overlay)
            custom(index,'Arp setting',kids,f'{x} {y} 112 72',actions,define_here=start==0)
            add(index,x,y,112,72,'chip');mapq(13+n%4-4*(n//4),index)
            d.rounded_rectangle((x-2,y-2,x+114,y+74),radius=5,fill=PANEL,outline=EDGE)
        if banked:
            hint=f'STEPS {start+1}-{stop}   /   TAP A STEP: ON/OFF   /   DRAG RIGHT: LENGTH   /   DRAG UP: VELOCITY'
        else:
            for group_start in (0,4,8):
                count=min(4,10-group_start)
                c.rects.append(f'{24+122*group_start} 86 {122*(count-1)+120} 80')
            hint='32 USER STEPS   /   TAP NUMBER: ON/OFF   /   DRAG RIGHT: LONGER   /   DRAG UP: LOUDER'
        d.text((28,180),hint,font=c.font(14),fill=MUTED)
        editor='ArpStepEditor'
        if start==0:
            height=256 if banked else 112
            axes=ui.obj(('version',1),('xPositionHandle','StepLength'),
                        ('yPositionHandle','StepVelocity' if banked else 'Data'),('image','puck-red.png'))
            readout=ui.label_data('Value','ffb8bac0',11,'horizontallyCentred verticallyCentred')
            readout=ui.Obj([(key,'WithPrefix[L ]/StepLength' if key=='handleName' else value) for key,value in readout])
            actions=[ui.action('Mouse Down','Q-Link','Data')] if banked else []
            children=[ui.entry('Step length velocity','XYPad',axes,f'0 0 72 {height}','No','Show','Always'),
                      ui.entry('Step length readout','Label',readout,f'0 {height} {36 if banked else 72} 18','No','Show','Always')]
            if banked:
                value=ui.label_data('Value','fff4f3ef',11,'horizontallyCentred verticallyCentred')
                children.append(ui.entry('Step velocity readout','Label',value,f'36 {height} 36 18','No','Show','Always'))
            c.define(editor,children,actions)
        for step,x,y,height in arp_step_geometry(page):
            enabled=byid[f'arpStep{step}.enabled'];length=byid[f'arpStep{step}.length'];velocity=byid[f'arpStep{step}.velocity']
            c.children.append(ui.entry(f'Step {step+1} enabled','Button',ui.button_data(f'step-{step+1:02d}-on.png',f'step-{step+1:02d}-off.png',1,1),f'{x} {y} 72 48','Yes','Show','Always',remap=[('Data',f'Parameter {enabled}')]))
            add(enabled,x,y,72,48,'step.enabled')
            # Native ColourBar visibility uses a concrete handle on the tab.
            for state in (0,1):
                image=f'step-velocity-{"on" if state else "off"}.png'
                display=ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),('image',image),
                               ('numFrames',128),('handleName',f'Parameter {velocity}'))
                c.children.append(ui.entry(f'Step {step+1} velocity display {state}','Image',display,
                    f'{x} {y+48} 72 {height}','No','Hide','Always',invalidating=[f'IndexedEnabling/{state}/2/Parameter {enabled}']))
            focus_target=byid[f'ui.arp.velocity.{step}'] if banked else velocity
            remap=[('Data',f'Parameter {focus_target}'),('StepLength',f'Parameter {length}')]
            if banked:remap.append(('StepVelocity',f'Parameter {velocity}'))
            c.children.append(ui.entry(f'Step {step+1} editor',editor,ui.obj(('version',1),('handleName','Data')),
                f'{x} {y+48} 72 {height+18}','Yes' if banked else 'No','Show','Always',remap=remap))
            add(length,x,y+48,72,height,'step.length');add(velocity,x,y+48,72,height,'step.velocity')
        if banked:
            for row in range(4):
                x=26+304*row
                c.rects.append(f'{x} 206 304 {48+height+22}')
                first=1+4*row
                d.text((x+152,552),f'VELOCITY  /  Q-LINKS {first}-{first+3}',
                       font=c.font(14),fill=MUTED,anchor='mm')
        return True
    if kind in ('modmatrix','modlist'):
        def selector(index,x,y,w,h,compact):
            style='modSelect' if compact else 'dropdown'
            size=18 if compact else 24
            d.rounded_rectangle((x,y,x+w,y+h),radius=6,fill=PANEL,outline=EDGE)
            kids=[c.label('value',None,f'10 2 {w-33} {h-4}',size,'fff4f3ef','Value'),
                  c.label('arrow','v',f'{w-22} 2 20 {h-4}',16,'fff4f3ef')]
            actions=[ui.action('Mouse Down','Q-Link','Data'),ui.action('Mouse Down','Show Overlay','Data','menu overlay'),ui.action('Enter Pressed','Show Overlay','Data','menu overlay')]
            custom(index,'Mod list control',kids,f'{x} {y} {w} {h}',actions)
            add(index,x,y,w,h,style)
        def depth(index,x,y,w,h,compact):
            d.rounded_rectangle((x,y,x+w,y+h),radius=6,fill=PANEL,outline=EDGE)
            component='ModulationDepth' if compact else 'ModulationAmount'
            c.children.append(ui.entry('Mod list control',component,ui.obj(('version',1),('handleName','Data')),
                f'{x} {y} {w} {h}','Yes','Hide','Always',remap=[('Data',f'Parameter {index}')]))
            add(index,x,y,w,h,'modDepth' if compact else 'amount')
        if kind=='modmatrix':
            c.define('ModulationDepth',[
                ui.entry('amount','Knob',ui.knob_filmstrip_data('knob-48-bi.png',127),'2 2 48 48','No','Show','Always'),
                c.label('value',None,'49 2 56 48',16,'fff4f3ef','Value',align='right')],
                ui.control_actions('knob bipolar'))
            d.text((76,97),'SOURCE',font=c.font(17,True),fill=MUTED)
            for target in range(3):
                x=268+330*target
                d.text((x,97),f'DESTINATION {target+1}',font=c.font(17,True),fill=MUTED)
                d.text((x+218,97),'AMOUNT',font=c.font(17,True),fill=MUTED)
            for row in range(6):
                y=125+77*row
                d.text((34,y+18),str(row+1),font=c.font(23,True),fill=WHITE)
                source,*targets=page['params'][7*row:7*(row+1)]
                selector(source,68,y,180,52,True)
                if row<4:mapq(13-4*row,source)
                for target in range(3):
                    dest,amount=targets[2*target:2*target+2];x=266+330*target
                    selector(dest,x,y,208,52,True)
                    depth(amount,x+218,y,108,52,True)
                    if row<4:mapq(14+target-4*row,amount)
            return True
        if page['first_route']==0:
            c.define('ModulationAmount',[
                ui.entry('amount','Knob',ui.knob_filmstrip_data('fader-268.png',127,'Horizontal'),'10 18 268 40','No','Show','Always'),
                c.label('value',None,'282 16 80 40',21,'fff4f3ef','Value',align='right')],
                ui.control_actions('knob bipolar'))
            for col in range(2):
                x=24+626*col
                for offset,label in [(44,'SOURCE'),(237,'DESTINATION'),(472,'AMOUNT')]:
                    d.text((x+offset,95),label,font=c.font(17,True),fill=MUTED)
                for row in range(4):
                    route=4*col+row;y=131+99*row
                    source,dest,amount=page['params'][3*route:3*(route+1)]
                    d.text((x,y+15),f'{route+1:02d}',font=c.font(22,True),fill=MUTED)
                    selector(source,x+42,y,181,52,True)
                    selector(dest,x+235,y,216,52,True)
                    depth(amount,x+470,y,108,52,True)
                    mapq(13+2*col-4*row,amount);mapq(14+2*col-4*row,source)
            return True
        d.text((100,94),'SOURCE',font=c.font(17,True),fill=MUTED);d.text((438,94),'DESTINATION',font=c.font(17,True),fill=MUTED);d.text((860,94),'AMOUNT',font=c.font(17,True),fill=MUTED)
        for row in range(4):
            y=130+108*row
            d.text((28,y+28),f'{page["first_route"]+row+1:02d}',font=c.font(24,True),fill=MUTED)
            source,dest,amount=page['params'][3*row:3*(row+1)]
            selector(source,100,y,318,72,False);selector(dest,438,y,398,72,False)
            depth(amount,856,y,370,72,False)
            for col,index in enumerate((source,dest,amount)):mapq(13+col-4*row,index)
            c.rects.append(f'92 {y-8} 1142 88')
        return True
    return False


def render(c):
    page=c.page;d=c.draw;params=c.params;byid=c.byid;paste=c.paste;im=c.image
    if page['kind']=='macros':
        d.text((38,90),'CATEGORY',font=c.font(12),fill=MUTED);d.text((38,112),c.value(params[byid['browser.category']]),font=c.font(22),fill=WHITE);d.text((274,112),'v',font=c.font(19),fill=WHITE)
        d.text((342,90),'PRESET',font=c.font(12),fill=MUTED);d.text((342,112),c.actual.get('program','EDM'),font=c.font(23),fill=WHITE);d.text((1220,112),'v',font=c.font(19),fill=WHITE)
    if page['kind']=='lfopanels':
        for channel in range(2):
            x=24+628*channel;d.text((x+14,98),f'LFO {channel+1}  >',font=c.font(21),fill=WHITE);d.text((x+200,98),c.value(params[byid[f'ui.lfo{channel}.waveform']]),font=c.font(21),fill=WHITE)
            for point in range(96):c.line_preview(im,'lfo-line.png',x+14+point*6,142,192,'lfo',channel,point)
    for slot in page['slots']:
        p=params[slot['index']];x=slot['x'];y=slot['y'];w=slot['w'];style=slot['style']
        if style=='fxheader':
            d.text((x+(w-26)/2,y+24),c.value(p),font=c.font(slot['value_size']),fill=WHITE,anchor='mm')
            d.text((x+w-15,y+24),'v',font=c.font(16),fill=WHITE,anchor='mm')
        elif style=='fxenable':
            d.text((x+74,y+7),'EXPANDED FX',font=c.font(11),fill=MUTED,anchor='mm')
            paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+24,y+16)
        elif style=='fxmini':
            if not mpc_effects.visible(slot,params,byid):continue
            d.text((x+w/2,y+7),slot['caption'],font=c.font(11),fill=MUTED,anchor='mm')
            if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+(w-100)//2,y+20)
            elif p['kind']=='choice' or p.get('menuChoices'):
                d.text((x+(w-20)/2,y+44),c.value(p),font=c.font(slot['value_size']),fill=WHITE,anchor='mm');d.text((x+w-12,y+44),'v',font=c.font(12),fill=WHITE,anchor='mm')
            else:
                paste(im,'knob-48-bi.png' if p['min']<0 else 'knob-48-uni.png',x+(w-48)//2,y+13,c.norm(p))
                d.text((x+w/2,y+66),c.value(p),font=c.font(11),fill=WHITE,anchor='mm')
        elif style=='chip':
            d.text((x+4,y),theme.title(p).replace('ARP ','').upper(),font=c.font(12),fill=MUTED)
            if p['kind']=='choice' or p.get('menuChoices'):d.text((x+4,y+28),c.value(p),font=c.font(17),fill=WHITE);d.text((x+96,y+28),'v',font=c.font(16),fill=WHITE)
            elif p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+6,y+22)
            else:d.text((x+4,y+20),c.value(p),font=c.font(15),fill=WHITE);paste(im,'chip-fader.png',x+6,y+22,c.norm(p),48)
        elif style=='dropdown':d.text((x+14,y+24),c.value(p),font=c.font(24),fill=WHITE);d.text((x+w-30,y+22),'v',font=c.font(20),fill=WHITE)
        elif style=='amount':paste(im,'fader-268.png',x+10,y+18,c.norm(p),40);d.text((x+w-8,y+24),c.value(p),font=c.font(21),fill=WHITE,anchor='ra')
        elif style=='modSelect':
            d.text((x+10,y+25),c.value(p),font=c.font(18),fill=WHITE,anchor='lm')
            d.text((x+w-19,y+25),'v',font=c.font(16),fill=WHITE,anchor='lm')
        elif style=='modDepth':
            paste(im,'knob-48-bi.png',x+2,y+2,c.norm(p))
            d.text((x+w-3,y+25),c.value(p),font=c.font(16),fill=WHITE,anchor='rm')
    if page['kind']=='arpgrid':
        for step,x,y,height in arp_step_geometry(page):
            on=params[byid[f'arpStep{step}.enabled']]['default']>=.5
            length=params[byid[f'arpStep{step}.length']];velocity=params[byid[f'arpStep{step}.velocity']]
            state='on' if on else 'off'
            paste(im,f'step-{step+1:02d}-{state}.png',x,y)
            paste(im,f'step-velocity-{state}.png',x,y+48,c.norm(velocity),height,128)
            paste(im,'puck-red.png',x+round(c.norm(length)*48),y+48+round((1-c.norm(velocity))*(height-24)))
            banked='arp_steps' in page
            d.text((x+(18 if banked else 36),y+height+57),'L '+c.value(length),font=c.font(11),fill=MUTED,anchor='mm')
            if banked:d.text((x+54,y+height+57),c.value(velocity) if on else 'OFF',
                             font=c.font(11),fill=WHITE,anchor='mm')
