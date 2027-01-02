"""Native LFO/FX cards, arp steps and modulation dropdown list widgets."""

ARP_SETTINGS=(
    'arpeggiator.mode','arpeggiator.clock','arpeggiator.octaves','arpeggiator.hold',
    'arpeggiator.noteLength','arpeggiator.swing','arpeggiator.userLength','arpeggiator.pattern')
from PIL import Image,ImageDraw
import mpc_skin_theme as theme
import mpc_effects
import mpc_picker_primitives as picker
from mpc_choice_panels import button_art
from mpc_picker_primitives import (
    KEYBOARD_ASSET_SIZES, KEYBOARD_FOOTER_BOUNDS,
    keyboard_keys, when,
)
from mpc_parameter_catalog import BROWSER_CURRENT_CATEGORIES
from itertools import product
from math import cos, pi, sin

WHITE='#f4f3ef';MUTED='#aeb0b7';RED='#ed2443';PANEL='#212225';EDGE='#393b40'
ARP_HEADER_WIDTHS=(154,140,126,120,152,134,152,186)
ARP_HEADER_GAP=8
ARP_HEADER_Y=88
ARP_HEADER_HEIGHT=128
ARP_HEADER_CAPTION_HEIGHT=36
ARP_HEADER_CAPTION_SIZE=24
ARP_HEADER_VALUE_Y=42
ARP_HEADER_VALUE_HEIGHT=32
ARP_HEADER_VALUE_SIZE=25
ARP_HEADER_FADER_Y=78
ARP_STEP_TOP=268
ARP_STEP_TOUCH_IMAGE='arp-step-touch.png'
LFO_CONTROL_Y=356
LFO_CAPTION_HEIGHT=34
LFO_CAPTION_SIZE=22
LFO_DIAL_SIZE=132
LFO_VALUE_Y=LFO_CAPTION_HEIGHT+LFO_DIAL_SIZE+4
LFO_VALUE_HEIGHT=32
LFO_VALUE_SIZE=25
LFO_CONTROL_HEIGHT=LFO_VALUE_Y+LFO_VALUE_HEIGHT
LFO_SWITCH_SIZE=(148,60)
LFO_SWITCH_Y=LFO_CAPTION_HEIGHT+(LFO_DIAL_SIZE-LFO_SWITCH_SIZE[1])//2
LFO_SWITCH_FACES={False:'lfo-sync-off.png',True:'lfo-sync-on.png'}
PRESET_STEPPERS=(('Previous preset',1,328,-1),('Next preset',2,1200,1))
PRESET_HEADER_Y=86
PRESET_HEADER_HEIGHT=60
PRESET_HEADER_TITLE_HEIGHT=24
PRESET_FAVORITE_X=392
PRESET_FAVORITE_TINT='#ffcf67'
PRESET_SEARCH_FACE='preset-search-box.png'
PRESET_SEARCH_TEXT_X=54
PRESET_LIST_ROWS=7
PRESET_LIST_TOP=64
PRESET_ROW_HEIGHT=46
PRESET_SCROLL_X=1184
PRESET_ROW_WIDTH=PRESET_SCROLL_X
PRESET_ROW_ORIGIN_RIGHT=804
PRESET_ROW_STAR_X=16
PRESET_ROW_STAR_SIZE=22
PRESET_ROW_FAVORITE_FACE='preset-row-favorite.png'
PRESET_ROW_TITLE_X=48
PRESET_ROW_TITLE_WIDTH=658
PRESET_ORIGIN_WIDTH=92
PRESET_SCROLL_WIDTH=48
PRESET_SCROLL_HEIGHT=PRESET_LIST_ROWS*PRESET_ROW_HEIGHT
PRESET_SCROLL_HINT='SCROLLBAR OR WHEEL  ·  DOUBLE-TAP TO LOAD'
PRESET_SELECTION_BACKGROUND='#34373d'
PRESET_SELECT_BOUNDS=(1056,390,176,44)
PRESET_SELECT_CAPTION='Select'
PRESET_CATEGORY_HEADER='Filter presets'
PRESET_CATEGORY_HINT='SCROLLBAR OR WHEEL  ·  TAP OR PRESS TO TOGGLE'
PRESET_CATEGORY_DONE_BOUNDS=(1040,390,176,44)
PRESET_CATEGORY_DONE_CAPTION='Done'
PRESET_CATEGORY_SELECTION_FACE='preset-category-selection.png'
PRESET_CATEGORY_DIVIDER_HEIGHT=3
PRESET_CATEGORY_DIVIDER_COLOUR='ff777a82'



def preset_step_arrow(draw,x,y,direction):
    draw.line([(x-direction*4,y-10),(x+direction*6,y),(x-direction*4,y+10)],
              fill=WHITE,width=4,joint='curve')

def preset_favorite_face(selected):
    return 'preset-favorite-filled.png' if selected else 'preset-favorite-outline.png'


def arp_step_geometry(page):
    start,stop=page.get('arp_steps',(0,32))
    banked='arp_steps' in page
    for step in range(start,stop):
        yield step,28+76*(step%16),ARP_STEP_TOP if banked else 208+194*(step//16),256 if banked else 112


def arp_header_caption(parameter):
    return parameter['name'].split(' ',1)[1].title()

# Legacy single-root FX pages.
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
                   'CHORUS':['chorusEnabled'],
                   'DISTORTION & ANALOG COLORATION':['distortionEnabled'],
                   'ATOMIZER':['atomizerEnabled'],'EQ':[]}[_title])

FX_FILTER_BANK=('FILTER BANK', ['filterBankEnabled','filterBankType',*mpc_effects.FILTER_BANK_CONTROLS])

NATIVE_FX_PAGES = (
    ('REVERB / DELAY', ('REVERB', 'DELAY')),
    ('CHORUS / PHASER', ('CHORUS', 'PHASER')),
    ('DISTORTION / COLORIZER', ('DISTORTION', 'ANALOG COLORIZER')),
    ('ATOMIZER / FILTER BANK', ('ATOMIZER', 'FILTER BANK')),
)
FX_SWITCH_OFF = 'fx-switch-off.png'
FX_SWITCH_ON = 'fx-switch-on.png'


def native_fx_keys(groups):
    keys = []
    for title in groups:
        selector, cases = mpc_effects.panel_cases(title, separate=True)
        if selector:
            keys.append(selector)
        for items in cases.values():
            for item in items:
                keys.extend(item if isinstance(item, tuple) else (item,))
    return ['effects.' + key for key in dict.fromkeys(keys)]


def effect_control_uses_menu(parameter):
    # Stages uses integer detents and the standard knob's value readout.
    return parameter['id']!='effects.phaserStages' and (
        parameter['kind']=='choice' or bool(parameter.get('menuChoices')))


def fx_caption(key):
    if key.endswith('Enabled'):
        return {'filterBank':'FILTER BANK','character':'COLORATION','eq':'EQ'}.get(key[:-7],key[:-7].upper())+' ON'
    if key=='filterBankResonanceQ':return 'RES'
    aliases={'reverbType':'ROOM PRESET','chorusType':'ALGORITHM','delayType':'ALGORITHM','delayMode':'MODE / PATTERN','characterType':'COLORATION','distortionType':'ALGORITHM','drive':'DRIVE','distortionMix':'MIX','delaySeconds':'TIME','chorusRateHz':'RATE','chorusDepthMs':'DEPTH','chorusMix':'MIX','reverbSize':'SIZE','reverbDamping':'DAMPING','reverbMix':'MIX'}
    if key in aliases:return aliases[key]
    import re
    key=re.sub(r'^(reverb|chorus|delay|distortion|atomizer|eq)', '', key)
    key=re.sub(r'(Hz|Ms|Db)$','',key)
    return re.sub(r'([a-z])([A-Z])',r'\1 \2',key).upper()


FX_CAPTION_HEIGHT = 30
FX_CAPTION_SIZE = 21
FX_VALUE_HEIGHT = 30
FX_VALUE_SIZE = 23
FX_WIDE_MENUS = {'reverbMode','delayMode','chorusWaveform','delayWaveform'}

def fx_grid(keys, x, panel_width):
    if not keys:
        return
    rows = 2 if len(keys)==4 else (len(keys)+3)//4
    cols, extra = divmod(len(keys), rows)
    gap = 8
    height = min(194, (444-gap*(rows-1))//rows)
    top = 156+(444-rows*height-gap*(rows-1))//2
    start = 0
    for row in range(rows):
        count = cols+(row<extra)
        row_keys = keys[start:start+count]
        allowance = [32 if count==4 and key in FX_WIDE_MENUS else 0 for key in row_keys]
        ordinary = min(242,(panel_width-24-gap*(count-1)-sum(allowance))//count)
        widths = [ordinary+extra_width for extra_width in allowance]
        left = x+(panel_width-sum(widths)-gap*(count-1))//2
        for key, width in zip(row_keys,widths):
            yield key, (left, top+row*(height+gap), width, height)
            left += width+gap
        start += count


def fx_knob_geometry(width, height):
    diameter = min(132, width-16, height-FX_CAPTION_HEIGHT-FX_VALUE_HEIGHT-4)
    top = (height-FX_CAPTION_HEIGHT-diameter-FX_VALUE_HEIGHT-4)//2
    return top, diameter, top+FX_CAPTION_HEIGHT+diameter+4


def fx_layout_gates(axes, active):
    if not active:
        return ()
    if not axes:
        return ((),)
    (axis, count), *remaining = axes
    groups = {}
    for value in range(count):
        tail = fx_layout_gates(remaining, {state[1:] for state in active if state[0]==value})
        if tail:
            groups.setdefault(tail, []).append(value)
    return tuple(
        gate+suffix
        for tail, values in groups.items()
        for gate in ([()] if len(values)==count else
                     [((axis, tuple(allowed), count),) for allowed in mpc_effects.mode_ranges(values)])
        for suffix in tail)


def native_fx_positions(selector, cases, x, width):
    axes = {selector: len(cases)} if selector else {}
    controls = {}
    for mode, items in cases.items():
        options = {}
        # Some legacy modules still have a heading switch. Native Phaser and
        # Character use their original coordinates and have no such control.
        body = items[1:] if isinstance(items[0],str) and items[0].endswith('Enabled') else items
        for item in body:
            for key in item if isinstance(item, tuple) else (item,):
                gates = mpc_effects.field_gates(key, separate=True, mode=mode)
                options[key] = gates
                for axis, _, count in gates:
                    axes[axis] = count
        controls[mode] = options
    axes = tuple(axes.items())
    placements = {}
    for values in product(*(range(count) for _, count in axes)):
        state = {axis:value for (axis, _), value in zip(axes, values)}
        options = controls[state[selector] if selector else 0]
        keys = [key for key, gates in options.items() if all(state[axis] in allowed for axis, allowed, _ in gates)]
        for key, bounds in fx_grid(keys, x, width):
            placements.setdefault((key, bounds), set()).add(values)
    for (key, bounds), active in placements.items():
        for gates in fx_layout_gates(axes, active):
            yield key, bounds, gates


def menu_value_size(c, parameter, width, maximum=24):
    options = parameter.get('menuChoices', parameter.get('choices', []))
    for size in range(maximum, 13, -1):
        if max((c.font(size).getlength(text) for text in options), default=0)<=width-6:
            return size
    return 13


def build_native_fx(c, custom, add, mapq):
    ui = c.ui
    d = c.draw
    definitions = set()
    align = 'horizontallyCentred verticallyCentred'
    for group, title in enumerate(c.page['fx_groups']):
        x, width = 24+628*group, 604
        d.panel((x,88,x+width,608),radius=8)
        d.line((x+12,148,x+width-12,148),fill='#5b5d5f')
        heading_font = c.font(23,True)
        d.text((x+14,116),title,font=heading_font,fill=WHITE,anchor='lm')
        selector, cases = mpc_effects.panel_cases(title, separate=True)
        heading_end = x+14+int(heading_font.getlength(title))+14
        if isinstance(cases[0][0],str) and cases[0][0].endswith('Enabled'):
            index = c.byid['effects.'+cases[0][0]]
            button = ui.entry('toggle','Button',ui.button_data(FX_SWITCH_ON,FX_SWITCH_OFF,1,1),
                              '0 0 100 48','No','Show','Always')
            custom(index,title+' On',[button],f'{heading_end} 92 100 48',[
                ui.action('Mouse Down','Q-Link','Data'),ui.action('Enter Pressed','Toggle Switch','Data')])
            add(index,heading_end,92,100,48,'fxswitch')
            mapq(9+group,index)
            heading_end += 110
        if selector:
            index = c.byid['effects.'+selector]
            left = max(x+width-282, heading_end)
            menu_width = x+width-12-left
            size = menu_value_size(c,c.params[index],menu_width-38)
            kids = [c.label('value',None,f'6 0 {menu_width-38} 48',size,'fff4f3ef','Value',align=align),
                    c.label('arrow','v',f'{menu_width-28} 0 24 48',22,'fff4f3ef',align=align)]
            bounds = f'{left} 92 {menu_width} 48'
            custom(index,title+' type',kids,bounds,[ui.action('Mouse Down','Show Overlay','Data','menu overlay'),
                                                     ui.action('Enter Pressed','Show Overlay','Data','menu overlay')])
            add(index,left,92,menu_width,48,'fxheader')
            c.slots[-1]['value_size'] = size
            mapq(13+group,index)
            c.rects.append(bounds)
        for key, (left, top, cell, height), gates in native_fx_positions(selector,cases,x,width):
            index = c.byid['effects.'+key]
            p = c.params[index]
            caption = fx_caption(key)
            for prefix in ('FILTER BANK ','PHASER ','CHARACTER '):
                caption = caption.removeprefix(prefix)
            # Short captions leave space for readable type in the tightest grids.
            caption = {'FREQUENCY SHIFT':'SHIFT','MODE / PATTERN':'PATTERN',
                       'TAPE LEFT CLOCK':'LEFT CLOCK','TAPE RIGHT CLOCK':'RIGHT CLOCK'}.get(caption,caption)
            definition = f'EffectControl-{index}-{cell}x{height}'
            if definition not in definitions:
                kids = []
                choice = effect_control_uses_menu(p)
                label_y, diameter, value_y = fx_knob_geometry(cell,height)
                dial_y = label_y+FX_CAPTION_HEIGHT
                if p['kind']=='bool':
                    kids.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),
                                         f'{(cell-100)//2} {dial_y+(diameter-48)//2} 100 48','Yes','Show','Always'))
                elif choice:
                    menu_y = dial_y+(diameter-54)//2
                    menu_width = cell-36
                    kids.extend([
                        c.label('value',None,f'4 {menu_y} {menu_width} 54',
                                menu_value_size(c,p,menu_width),'fff4f3ef','Value',align=align),
                        c.label('arrow','v',f'{cell-26} {menu_y} 22 54',21,'fff4f3ef',align=align)])
                else:
                    polarity = 'bi' if p['min']<0 else 'uni'
                    kids.extend([
                        ui.entry('knob','Knob',ui.knob_filmstrip_data(f'knob-80-{polarity}.png',127),
                                 f'{(cell-diameter)//2} {dial_y} {diameter} {diameter}','No','Show','Always'),
                        c.label('value',None,f'0 {value_y} {cell} {FX_VALUE_HEIGHT}',FX_VALUE_SIZE,
                                'fff4f3ef','Value',align=align,unit=p['unit'],value_parameter=index)])
                kids.insert(0,c.label('name',caption,f'0 {label_y} {cell} {FX_CAPTION_HEIGHT}',FX_CAPTION_SIZE,'fff4f3ef',align=align))
                actions = [ui.action('Mouse Down','Show Overlay','Data','menu overlay')] if choice else ui.control_actions('knob bipolar' if p['min']<0 else 'knob overlay')
                c.define(definition,kids,actions)
                definitions.add(definition)
            node = ui.entry(f'Effect control {len(c.slots)}',definition,ui.obj(('version',1),('handleName','Data')),
                            f'{left} {top} {cell} {height}','Yes','Hide','Always',remap=[('Data',f'Parameter {index}')])
            for gate, values, count in gates:
                when(node,mpc_effects.visibility_handle(gate,values,count,c.byid),ui)
            c.children.append(node)
            add(index,left,top,cell,height,'fxmini')
            c.slots[-1].update(caption=caption,fx_conditions=list(gates))
            if key=='phaserStages':
                mapq(13+group,index)


def build_arp_header(c, custom, add, mapq, *, define_here):
    align = 'horizontallyCentred verticallyCentred'
    total_width = sum(ARP_HEADER_WIDTHS)+ARP_HEADER_GAP*(len(ARP_HEADER_WIDTHS)-1)
    x = (1280-total_width)//2
    y = ARP_HEADER_Y
    ui = c.ui
    for position, (key, width) in enumerate(zip(ARP_SETTINGS, ARP_HEADER_WIDTHS, strict=True)):
        index = c.byid[key]
        parameter = c.params[index]
        caption = arp_header_caption(parameter)
        kids = [c.label('name',caption,f'0 0 {width} {ARP_HEADER_CAPTION_HEIGHT}',ARP_HEADER_CAPTION_SIZE,
                        'fff4f3ef',align=align)]
        if parameter['kind']=='choice' or parameter.get('menuChoices'):
            size = menu_value_size(c,parameter,width-34,maximum=ARP_HEADER_VALUE_SIZE)
            kids.extend([
                c.label('value',None,f'4 37 {width-34} 76',size,'fff4f3ef','Value',align=align),
                c.label('arrow','v',f'{width-25} 37 22 76',22,'fff4f3ef',align=align)])
            actions = [ui.action('Mouse Down','Show Overlay','Data','menu overlay')]
        else:
            kids.append(c.label('value',None,f'0 {ARP_HEADER_VALUE_Y} {width} {ARP_HEADER_VALUE_HEIGHT}',
                                ARP_HEADER_VALUE_SIZE,'fff4f3ef','Value',align=align,unit=parameter['unit']))
            if parameter['kind']=='bool':
                kids.append(ui.entry('toggle','Button',ui.button_data(FX_SWITCH_ON,FX_SWITCH_OFF,1,1),
                    f'{(width-100)//2} {ARP_HEADER_FADER_Y-4} 100 48','Yes','Show','Always'))
            else:
                kids.append(ui.entry('fader','Knob',ui.knob_filmstrip_data('fader-128.png',127,'Horizontal'),
                    f'{(width-128)//2} {ARP_HEADER_FADER_Y} 128 40','No','Show','Always'))
            actions = ui.control_actions('knob overlay')
        c.draw.panel((x,y,x+width-1,y+ARP_HEADER_HEIGHT-1),radius=6)
        custom(index,'Arp setting',kids,f'{x} {y} {width} {ARP_HEADER_HEIGHT}',actions,define_here=define_here)
        add(index,x,y,width,ARP_HEADER_HEIGHT,'arpSetting')
        mapq(13+position%4-4*(position//4),index)
        x += width+ARP_HEADER_GAP



def browser(c):
    ui=c.ui
    b=c.byid
    open_handle=f"Parameter {b['ui.presets.open']}"
    search_open=f"Parameter {b['ui.presets.searchOpen']}"
    search_command=f"Parameter {b['browser.searchCommand']}"
    categories_open=f"Parameter {b['ui.presets.categoriesOpen']}"
    cursor=b['browser.cursor']
    cursor_handle=f'Parameter {cursor}'
    confirm=f"Parameter {b['browser.confirm']}"
    category_cursor=b['ui.presets.categoryCursor']
    category_cursor_handle=f'Parameter {category_cursor}'
    category_confirm=f"Parameter {b['ui.presets.categoryConfirm']}"
    selection=f"Parameter {b['visual.browserSelectionRow']}"
    count_handle=f"Parameter {b['browser.count']}"
    count_steps=int(c.params[b['browser.count']]['max'])+1
    favorite=f"Parameter {b['visual.browserFavorite']}"
    favorites_filter=f"Parameter {b['browser.favoritesFilter']}"
    favorites_off=f'IndexedEnabling/0/2/{favorites_filter}'
    favorites_on=f'IndexedEnabling/1/2/{favorites_filter}'
    categories_closed='IndexedEnabling/0/2/'+categories_open
    list_gate='IndexedEnabling/0/2/'+search_open
    keyboard_gate='IndexedEnabling/1/2/'+search_open

    def entry(index,key,kids,bounds,actions,*,background='00000000',background_image='',focused_image=''):
        c.define(key,kids,actions,background=background,background_image=background_image,
                 focused_image=focused_image,
                 fine_wheel=index in (cursor,category_cursor))
        return picker.component(ui,key,key,bounds,target=f'Parameter {index}',focus='Yes')

    def origin_labels(handle,bounds,size):
        labels=[]
        for source,caption in enumerate(('Factory','User')):
            label=c.label(f'Preset origin {caption}',caption,bounds,size,'ffaeb0b7',
                          align='right verticallyCentred')
            when(label,f'IndexedEnabling/{source}/2/{handle}',ui)
            labels.append(label)
        return labels

    scroll_bounds=f'{PRESET_SCROLL_X} {PRESET_LIST_TOP} {PRESET_SCROLL_WIDTH} {PRESET_SCROLL_HEIGHT}'

    category=b['browser.categories']
    category_summary=f'Parameter {b["browser.categorySummary"]}'
    ordinary_categories=f'NonZero/{category_summary}'
    category_value=picker.value_label(ui,'value',category_summary,'14 24 230 36',28)
    favorites_value=c.label('Favorites filter','Favorites','14 24 110 36',24,'ffffcf67',
                            align='left verticallyCentred')
    favorites_suffix=c.label('Other categories active','+ categories','124 24 120 36',20,'fff4f3ef',
                             align='left verticallyCentred')
    when(category_value,favorites_off,ui)
    when(favorites_value,favorites_on,ui)
    when(favorites_suffix,favorites_on,ui)
    when(favorites_suffix,ordinary_categories,ui)
    c.children.append(entry(category_cursor,'BrowserCategory',[
        c.label('title','CATEGORIES','14 0 252 24',20,align='left verticallyCentred'),
        category_value,favorites_value,favorites_suffix,
        c.label('arrow','v','246 24 24 36',20,'fff4f3ef',align='horizontallyCentred verticallyCentred')],
        f'24 {PRESET_HEADER_Y} 280 {PRESET_HEADER_HEIGHT}',[ui.action('Mouse Down','Toggle Switch',categories_open),
                         ui.action('Enter Pressed','Toggle Switch',category_confirm)],background='ff212225'))
    for selected,name in ((False,'Favorite current preset'),(True,'Unfavorite current preset')):
        face=preset_favorite_face(selected)
        c.children.append(picker.command_button(ui,name,3,f'{PRESET_FAVORITE_X} 88 56 56',search_command,face,
                                                gates=[f'IndexedEnabling/{int(selected)}/2/{favorite}']))
    count=picker.value_label(ui,'Preset count',count_handle,'416 0 260 24',22,
                             colour='ffb8bac0',align='right verticallyCentred')
    when(count,'IndexedEnabling/0/2/'+open_handle,ui)
    current_category=f'Parameter {b[BROWSER_CURRENT_CATEGORIES]}'
    c.children.append(entry(cursor,'BrowserCurrent',[
        c.label('title','PRESET','14 0 396 24',20,align='left verticallyCentred'),
        picker.value_label(ui,'value',f"Parameter {b['browser.current']}",'14 24 246 36',29),
        *origin_labels(current_category,f'266 24 {PRESET_ORIGIN_WIDTH} 36',22),
        picker.value_label(ui,'Preset categories',current_category,'364 24 322 36',23,
                           colour='ffaeb0b7',align='right verticallyCentred'),
        count,
        c.label('arrow','v','698 24 24 36',20,'fff4f3ef',align='horizontallyCentred verticallyCentred')],
        f'456 {PRESET_HEADER_Y} 736 {PRESET_HEADER_HEIGHT}',[ui.action('Mouse Down','Toggle Switch',open_handle),
                         ui.action('Enter Pressed','Toggle Switch',confirm)]))
    for name,command,x,_ in PRESET_STEPPERS:
        face=f'preset-step-{command}.png'
        bounds=f'{x} 88 56 56'
        if c.page.get('main_overview'):
            step=b['browser.previous' if command==1 else 'browser.next']
            handle=f'Parameter {step}'
            # Keep the outline in the background image so a Focus widget
            # cannot cover the arrows, and keep focus on the step command.
            c.children.append(entry(step,name,[],bounds,picker.toggle_actions(ui,handle),
                background_image=face,focused_image=f'preset-step-{command}-focus.png'))
        else:
            c.children.append(picker.command_button(ui,name,command,bounds,search_command,face))
    for x,w in [(24,280),(456,736)]:
        c.draw.panel((x,PRESET_HEADER_Y,x+w,PRESET_HEADER_Y+PRESET_HEADER_HEIGHT),
                                 radius=7)
    c.slots.append(dict(index=category,x=24,y=PRESET_HEADER_Y,w=280,h=PRESET_HEADER_HEIGHT,style='browser'))

    search=entry(b['browser.searchText'],'PresetSearchBox',[
        c.label('Search text',None,f'{PRESET_SEARCH_TEXT_X} 0 1064 48',26,'fff4f3ef','Value'),
        c.label('Keyboard hint','ABC','1148 0 64 48',16,'ffb8bac0',align='right verticallyCentred')],
        '0 4 1232 48',picker.toggle_actions(ui,search_open),background_image=PRESET_SEARCH_FACE)
    nodes=[search]
    c.define('PresetRowHighlight',[],[],background='ff'+PRESET_SELECTION_BACKGROUND[1:],ignore_mouse=True)
    for row in range(PRESET_LIST_ROWS):
        index=b[f'browser.row.{row}']
        select=b[f'browser.select.{row}']
        load=b[f'browser.load.{row}']
        y=PRESET_LIST_TOP+PRESET_ROW_HEIGHT*row
        key=f'BrowserRow{row}'
        row_handle=f'Parameter {index}'
        row_category=f"Parameter {b[f'visual.browserRowCategory.{row}']}"
        row_bounds=f'0 0 {PRESET_ROW_WIDTH} {PRESET_ROW_HEIGHT}'
        origin_bounds=f'{PRESET_ROW_ORIGIN_RIGHT-PRESET_ORIGIN_WIDTH} 0 {PRESET_ORIGIN_WIDTH} 44'
        kids=[picker.component(ui,'preset selection highlight','PresetRowHighlight',row_bounds,
                               gates=[f'IndexedEnabling/{row+1}/{PRESET_LIST_ROWS+1}/{selection}']),
              ui.entry('preset favorite star','Image',
                       ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),
                              ('image',PRESET_ROW_FAVORITE_FACE),('numFrames',4),('handleName','Data')),
                       f'{PRESET_ROW_STAR_X} 11 {PRESET_ROW_STAR_SIZE} {PRESET_ROW_STAR_SIZE}',
                       'No','Show','Always',remap=[('Data',row_category)]),
              picker.value_label(ui,'preset name',row_handle,
                                 f'{PRESET_ROW_TITLE_X} 0 {PRESET_ROW_TITLE_WIDTH} 44',23,align='left'),
              *origin_labels(row_category,origin_bounds,20),
              picker.value_label(ui,'preset category',row_category,'812 0 356 44',20,
                                 colour='ffaeb0b7',align='right verticallyCentred'),
              picker.divider(ui,'preset divider',f'16 44 {PRESET_ROW_WIDTH-32} 1')]
        c.define(key,kids,[ui.action('Mouse Down','Toggle Switch',f'Parameter {select}'),
                           ui.action('Double Click','Toggle Switch',f'Parameter {load}'),
                           ui.action('Enter Pressed','Toggle Switch',confirm)],fine_wheel=True)
        nodes.append(picker.list_row(ui,key,key,f'0 {y} {PRESET_ROW_WIDTH} {PRESET_ROW_HEIGHT}',
                                     cursor_handle,gates=[f'NonZero/{row_handle}',list_gate]))
        c.slots.append(dict(index=select,x=24,y=150+y,w=PRESET_ROW_WIDTH,h=PRESET_ROW_HEIGHT,style='browser'))
    scroll_gates=[list_gate,
                  f'RangedEnabling/{PRESET_LIST_ROWS+1}/{count_steps-1}/{count_steps}/{count_handle}']
    nodes.append(picker.scrollbar(ui,'Preset scrollbar',f"Parameter {b['browser.scroll']}",
                                  scroll_bounds,gates=scroll_gates))
    c.slots.append(dict(index=b['browser.scroll'],x=24+PRESET_SCROLL_X,y=150+PRESET_LIST_TOP,
                        w=PRESET_SCROLL_WIDTH,h=PRESET_SCROLL_HEIGHT,style='browser'))
    hint=c.label('Preset scroll instructions',PRESET_SCROLL_HINT,
                 '16 396 500 34',15,'ffb8bac0',align='left verticallyCentred')
    result_gates=[list_gate,f'NonZero/{count_handle}']
    for gate in result_gates:when(hint,gate,ui)
    nodes.append(hint)
    x,y,w,h=PRESET_SELECT_BOUNDS
    select_button=entry(cursor,'PresetSelect',[
        c.label('caption',PRESET_SELECT_CAPTION,f'0 0 {w} {h}',22,'fff4f3ef',align='horizontallyCentred verticallyCentred')],
        f'{x} {y} {w} {h}',picker.toggle_actions(ui,confirm),background='ff303239')
    for gate in result_gates:when(select_button,gate,ui)
    nodes.append(select_button)
    empty=c.label('No search matches','No matching presets','0 110 1232 120',23,'ffb8bac0',
                  align='horizontallyCentred verticallyCentred')
    for gate in (list_gate,f'IndexedEnabling/0/{count_steps}/{count_handle}'):
        when(empty,gate,ui)
    nodes.append(empty)
    nodes.append(picker.value_label(ui,'Browser preset count',count_handle,'516 396 200 34',18,
                                    colour='ffb8bac0',align='horizontallyCentred verticallyCentred'))

    done=entry(b['ui.presets.searchOpen'],'PresetSearchDone',[
        c.label('caption','DONE','0 0 246 60',24,'fff4f3ef',align='horizontallyCentred verticallyCentred')],
        KEYBOARD_FOOTER_BOUNDS['Done'],picker.toggle_actions(ui,'Data'),background='ff303239')
    c.define('PresetSearchKeyboard',keyboard_keys(c,search_command,'PresetKeyCaptions','Search',
             'Local/2/presetSearchSymbols')+[done],[])
    nodes.append(picker.component(ui,'Preset search keyboard','PresetSearchKeyboard','0 0 1232 390',
                                    focus='Children',gates=[keyboard_gate]))

    category_focus=f"Parameter {b['visual.browserCategoryCursorRow']}"
    category_select=f"Parameter {b['ui.presets.categorySelect']}"
    category_nodes=[c.label('Category picker title',PRESET_CATEGORY_HEADER,'16 4 840 48',27,'fff4f3ef')]
    c.define('PresetCategoryCursor',[],[],background='ff9a9ca3',ignore_mouse=True)
    for row in range(PRESET_LIST_ROWS):
        key=f'PresetCategoryRow{row}'
        row_handle=f"Parameter {b[f'visual.browserCategoryRow.{row}']}"
        checked=f"Parameter {b[f'visual.browserCategoryChecked.{row}']}"
        row_y=PRESET_LIST_TOP+PRESET_ROW_HEIGHT*row
        row_bounds=f'0 0 {PRESET_ROW_WIDTH} {PRESET_ROW_HEIGHT}'
        selection=ui.obj(('version',2),('imageType','FilmStrip'),('colour','0'),
                         ('image',PRESET_CATEGORY_SELECTION_FACE),('numFrames',2),('handleName',checked))
        c.define(key,[
            ui.entry('Category selection','Image',selection,row_bounds,'No','Show','Always'),
            picker.component(ui,'Category cursor marker','PresetCategoryCursor','5 9 3 26',invalid='Hide',
                             gates=[f'IndexedEnabling/{row+1}/{PRESET_LIST_ROWS+1}/{category_focus}']),
            picker.value_label(ui,'Category name',row_handle,'16 0 940 44',23),
            picker.divider(ui,'Category divider',f'16 44 {PRESET_ROW_WIDTH-32} 1'),
            picker.divider(ui,'Special category divider',
                           f'16 {PRESET_ROW_HEIGHT-PRESET_CATEGORY_DIVIDER_HEIGHT} {PRESET_ROW_WIDTH-32} {PRESET_CATEGORY_DIVIDER_HEIGHT}',
                           colour=PRESET_CATEGORY_DIVIDER_COLOUR,gates=[f'IndexedEnabling/1/2/{row_handle}']),
            picker.command_button(ui,'Toggle category row',row+1,row_bounds,category_select,
                                  picker.ROW_TOUCH_FACE,group_size=PRESET_LIST_ROWS+1),
        ],picker.toggle_actions(ui,category_confirm,('Enter Pressed',)),fine_wheel=True)
        category_nodes.append(picker.list_row(ui,key,key,f'0 {row_y} {PRESET_ROW_WIDTH} {PRESET_ROW_HEIGHT}',
                                              category_cursor_handle,gates=[f'NonZero/{row_handle}']))
    category_nodes.append(picker.scrollbar(ui,'Category scrollbar',f"Parameter {b['ui.presets.categoryScroll']}",
                                           scroll_bounds))
    category_nodes.append(c.label('Category scroll instructions',PRESET_CATEGORY_HINT,
                                  '16 396 830 34',15,'ffb8bac0'))
    x,y,w,h=PRESET_CATEGORY_DONE_BOUNDS
    c.define('PresetCategoriesDone',[
        c.label('caption',PRESET_CATEGORY_DONE_CAPTION,f'0 0 {w} {h}',22,'fff4f3ef',
                align='horizontallyCentred verticallyCentred')],
        picker.toggle_actions(ui,categories_open,('Mouse Down',)),background='ff303239')
    category_nodes.append(picker.component(ui,'Done choosing categories','PresetCategoriesDone',
                                           f'{x} {y} {w} {h}',target=categories_open))
    c.define('PresetCategoriesPicker',category_nodes,[],background='ff141517')
    c.define('PresetListPanel',nodes,[],background='ff141517')
    height=470 if c.page.get('main_overview') else 438
    overlay_bounds=f'24 150 1232 {height}'
    c.children.append(picker.component(ui,'Preset dropdown','PresetListPanel',overlay_bounds,
                                       target=open_handle,focus='Children',invalid='Hide',
                                       gates=['IndexedEnabling/1/2/'+open_handle,categories_closed]))
    c.children.append(picker.component(ui,'Preset categories picker','PresetCategoriesPicker',overlay_bounds,
                                       target=categories_open,focus='Children',invalid='Hide',
                                       gates=['IndexedEnabling/1/2/'+categories_open]))


def assets(out,font):
    # The XY pad needs an image for its handle geometry. The velocity bar
    # and length/velocity readouts already show the values.
    Image.new('RGBA',(24,24)).save(out/ARP_STEP_TOUCH_IMAGE,optimize=True)
    selected_rows=Image.new('RGBA',(PRESET_ROW_WIDTH,2*PRESET_ROW_HEIGHT))
    rows_draw=ImageDraw.Draw(selected_rows)
    rows_draw.rectangle((0,PRESET_ROW_HEIGHT,PRESET_ROW_WIDTH-1,2*PRESET_ROW_HEIGHT-3),fill='#48361f')
    rows_draw.text((PRESET_ROW_WIDTH-16,PRESET_ROW_HEIGHT+22),'Selected',font=font(18,True),
                   fill=PRESET_FAVORITE_TINT,anchor='rm')
    selected_rows.save(out/PRESET_CATEGORY_SELECTION_FACE,optimize=True)
    # Draw the icon into the native touch background so it paints with the field.
    search_box=Image.new('RGBA',(1232,48))
    ImageDraw.Draw(search_box).rounded_rectangle((0,0,1231,47),radius=6,fill=PANEL,outline='#747882')
    search_icon=Image.new('RGBA',(104,104))
    draw=ImageDraw.Draw(search_icon)
    draw.line((61,61,88,88),fill=WHITE,width=11)
    draw.ellipse((83,83,93,93),fill=WHITE)
    draw.ellipse((8,8,71,71),outline=WHITE,width=10)
    search_box.alpha_composite(search_icon.resize((26,26),Image.Resampling.LANCZOS),(16,11))
    search_box.save(out/PRESET_SEARCH_FACE,optimize=True)
    thumb=Image.new('RGBA',(30,56))
    thumb_draw=ImageDraw.Draw(thumb)
    thumb_draw.rounded_rectangle((1,1,28,54),radius=8,fill='#aeb0b7',outline='#d6d8dd',width=2)
    for y in (21,27,33):
        thumb_draw.rounded_rectangle((8,y,21,y+2),radius=1,fill='#44464c')
    thumb.save(out/'preset-scroll-thumb.png')
    # Its nearly transparent fill leaves the native row text and highlight visible.
    Image.new('RGBA',(PRESET_ROW_WIDTH,PRESET_ROW_HEIGHT),(0,0,0,1)).save(out/picker.ROW_TOUCH_FACE)
    for size in KEYBOARD_ASSET_SIZES:
        button_art(size,False).save(out/f'preset-key-{size[0]}-{size[1]}.png')
    for _,command,_,direction in PRESET_STEPPERS:
        face=theme.dropdown_art((56,56))
        preset_step_arrow(ImageDraw.Draw(face),28,28,direction)
        face.save(out/f'preset-step-{command}.png')
        ImageDraw.Draw(face).rounded_rectangle((3,3,52,52),radius=5,outline=WHITE,width=2)
        face.save(out/f'preset-step-{command}-focus.png')
    points=[]
    for point in range(10):
        angle=point*pi/5-pi/2
        radius=49 if point%2==0 else 23
        points.append((round(84+radius*cos(angle)),round(84+radius*sin(angle))))
    for selected in (False,True):
        face=theme.dropdown_art((56,56))
        star=Image.new('RGBA',(168,168))
        draw=ImageDraw.Draw(star)
        if selected:
            draw.polygon(points,fill=PRESET_FAVORITE_TINT)
            size=PRESET_ROW_STAR_SIZE
            icon=star.crop((30,30,138,138)).resize((size,size),Image.Resampling.LANCZOS)
            row_stars=Image.new('RGBA',(size,4*size))
            for frame in (1,3):row_stars.alpha_composite(icon,(0,frame*size))
            row_stars.save(out/PRESET_ROW_FAVORITE_FACE,optimize=True)
        else:draw.line([*points,points[0]],fill=WHITE,width=7,joint='curve')
        face.alpha_composite(star.resize(face.size,Image.Resampling.LANCZOS))
        face.save(out/preset_favorite_face(selected))
    strip=Image.new('RGBA',(100,48*127))
    for frame in range(127):
        # Keep the readout above this small slider unobscured. Its metal rail
        # and cap use the same renderer as every larger horizontal fader.
        tile=Image.new('RGBA',(100,48))
        tile.alpha_composite(theme.fader(100,frame).resize((100,24),Image.Resampling.LANCZOS),(0,24))
        strip.paste(tile,(0,frame*48))
    strip.save(out/'chip-fader.png')
    for on in (False,True):
        switch=Image.new('RGBA',(100,48));draw=ImageDraw.Draw(switch)
        draw.rounded_rectangle((18,11,81,36),radius=13,fill=RED if on else '#222428',
                               outline='#ff5368' if on else '#656872')
        thumb_x=59 if on else 21
        draw.ellipse((thumb_x,14,thumb_x+19,33),fill=WHITE if on else MUTED)
        switch.save(out/(FX_SWITCH_ON if on else FX_SWITCH_OFF))
        im=theme.switch_art((100,48),on);d=ImageDraw.Draw(im)
        d.text((50,24),'ON' if on else 'OFF',font=font(16,True),fill=WHITE,anchor='mm');im.save(out/f'chip-{"on" if on else "off"}.png')
        w,h=LFO_SWITCH_SIZE
        im=theme.switch_art(LFO_SWITCH_SIZE,on)
        ImageDraw.Draw(im).text((w//2,h//2),'ON' if on else 'OFF',font=font(24,True),fill=WHITE,anchor='mm')
        im.save(out/LFO_SWITCH_FACES[on])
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
            x=24+628*channel;d.panel((x,88,x+604,584),radius=8)
            shape=byid[f'ui.lfo{channel}.waveform'];rate=byid[f'lfo{channel}.rateHz'];sync=byid[f'lfo{channel}.tempoSync'];cycle=byid[f'lfo{channel}.beatsPerCycle']
            custom(shape,'LFO shape',[
                c.label('name',f'LFO {channel+1}','12 0 140 48',30,'fff4f3ef',align='left verticallyCentred'),
                c.label('value',None,'170 0 364 48',30,'fff4f3ef','Value',align='left verticallyCentred'),
                c.label('arrow','v','550 0 30 48',26,'fff4f3ef',align='horizontallyCentred verticallyCentred')],
                f'{x+6} 92 592 48',[ui.action('Mouse Down','Show Overlay','Data','menu overlay')])
            add(shape,x+6,92,592,48,'mode');mapq(13+channel,shape)
            d.rounded_rectangle((x+12,140,x+592,336),radius=4,fill='#18191d')
            d.rounded_rectangle((x+6,92,x+598,140),radius=4,fill='#18191d')
            d.line((x+14,238,x+590,238),fill='#383a3b')
            for point in range(96):c.children.extend(c.line_segment(f'LFO {channel+1} line {point}','lfo-line.png',x+14+point*6,142,6,192,'lfo',channel,point))
            c.children.append(c.graph_shield(f'LFO {channel+1} readonly graph',f'{x+13} 142 577 192'))
            for col,(index,caption,q) in enumerate(((rate,'RATE',9),(sync,'TEMPO SYNC',5),
                                                   (cycle,'BEATS / CYCLE',1))):
                xx=x+12+196*col
                c.children.append(c.control(index,xx,LFO_CONTROL_Y,188,LFO_CONTROL_HEIGHT,'lfoControl',caption))
                add(index,xx,LFO_CONTROL_Y,188,LFO_CONTROL_HEIGHT,'lfoControl')
                c.slots[-1]['caption']=caption
                mapq(q+channel,index)
            c.rects.append(f'{x-4} 84 612 {LFO_CONTROL_Y+LFO_CONTROL_HEIGHT+8-84}')
        return True
    if page.get('fx_groups'):
        build_native_fx(c,custom,add,mapq)
        return True
    if kind in ('effectpanels','effectbank'):
        groups=FX_STAGES[page['fx_stage']] if kind=='effectpanels' else [FX_FILTER_BANK]
        panel_width=400 if kind=='effectpanels' else 1232
        serial=0;effect_definitions=set()
        for group,(title,_) in enumerate(groups):
            x=24+(panel_width+16)*group
            d.panel((x,88,x+panel_width,584),radius=8)
            selector,cases=mpc_effects.panel_cases(title)
            if title=='DISTORTION & ANALOG COLORATION':
                d.text((x+12,98),'DISTORTION &',font=c.font(12,True),fill=WHITE)
                d.text((x+12,115),'ANALOG COLORATION',font=c.font(12,True),fill=WHITE)
            else:d.text((x+12,104),title,font=c.font(19,True),fill=WHITE)
            d.line((x+12,142,x+panel_width-12,142),fill='#5b5d5f')
            if selector:
                index=byid['effects.'+selector]
                xx=x+160;width=panel_width-172
                d.rounded_rectangle((xx,94,xx+width,136),radius=5,fill='#18191d',outline=EDGE)
                options=c.params[index].get('menuChoices',c.params[index].get('choices',[]))
                size=min(17,max(12,int((width-30)/max(map(len,options))/.6)))
                kids=[c.label('value',None,f'8 0 {width-34} 48',size,'fff4f3ef','Value',align='horizontallyCentred verticallyCentred'),
                      c.label('arrow','v',f'{width-25} 0 20 48',16,'fff4f3ef')]
                bounds=f'{xx} 91 {width} 48'
                custom(index,'Effect type',kids,bounds,[ui.action('Mouse Down','Show Overlay','Data','menu overlay'),
                                                       ui.action('Enter Pressed','Show Overlay','Data','menu overlay')])
                add(index,xx,91,width,48,'fxheader');c.slots[-1]['value_size']=size
                mapq(13+group,index)
                c.rects.append(bounds)
            else:d.text((x+panel_width-18,112),'3-BAND',font=c.font(16),fill=MUTED,anchor='rm')
            columns=3 if title in ('CHORUS','FILTER BANK') else 2
            cell=(panel_width-16)//columns
            positions={}
            for state,items in cases.items():
                for position,item in enumerate(items):
                    for key in item if isinstance(item,tuple) else [item]:
                        positions.setdefault((position,key),[]).append(state)
            for (i,key),states in positions.items():
                index=byid['effects.'+key];p=c.params[index]
                row,col=divmod(i,columns)
                xx=x+8+col*cell
                yy=150+row*72
                caption=fx_caption(key);options=p.get('menuChoices',p.get('choices',[]))
                size=min(16,max(10,int((cell-16)/max(1,max(map(len,options),default=1))/.6)))
                # The three-column chorus field must fit Random Glide beside its arrow.
                if key=='chorusWaveform':
                    size=min(size,12)
                align='horizontallyCentred verticallyCentred'
                kids=[c.label('name',caption,f'0 0 {cell} 15',11,'ffb8bac0',align=align)]
                choice=effect_control_uses_menu(p)
                if p['kind']=='bool':
                    kids.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),
                                         f'{(cell-100)//2} 20 100 48','Yes','Show','Always'))
                elif choice:
                    kids.extend([c.label('value',None,f'4 20 {cell-25} 48',size,'fff4f3ef','Value',align=align),
                                 c.label('arrow','v',f'{cell-20} 20 16 48',12,'fff4f3ef')])
                else:
                    strip=f'knob-48-{"bi" if p["min"]<0 else "uni"}.png'
                    kids.extend([ui.entry('knob','Knob',ui.knob_filmstrip_data(strip,127),
                                          f'{(cell-48)//2} 13 48 48','No','Show','Always'),
                                 c.label('value',None,f'0 58 {cell} 14',11,'fff4f3ef','Value',align=align,unit=p['unit'])])
                conditions=([(selector,states,len(cases))] if selector else [])+mpc_effects.field_gates(key)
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
        if banked:
            build_arp_header(c,custom,add,mapq,define_here=start==0)
        for n,index in enumerate(() if banked else page['params'][:len(ARP_SETTINGS)]):
            p=c.params[index];x=28+122*n;y=90;caption=theme.title(p).replace('ARP ','').upper()
            kids=[c.label('name',caption,'4 0 104 20',12)]
            if p['kind']=='choice' or p.get('menuChoices'):
                size=15 if p['id']=='arpeggiator.mode' else 17
                kids.extend([c.label('value',None,'4 24 90 40',size,'fff4f3ef','Value'),c.label('arrow','v','94 24 18 40',16,'fff4f3ef')])
            elif p['kind']=='bool':kids.append(ui.entry('toggle','Button',ui.button_data('chip-on.png','chip-off.png',1,1),'6 22 100 48','Yes','Show','Always'))
            else:kids.extend([c.label('value',None,'4 20 104 24',15,'fff4f3ef','Value',unit=p['unit']),ui.entry('fader','Knob',ui.knob_filmstrip_data('chip-fader.png',127,'Horizontal'),'6 22 100 48','No','Show','Always')])
            overlay='menu overlay' if p['kind']=='choice' else 'knob overlay'
            actions=[ui.action('Mouse Down','Show Overlay','Data','menu overlay')] if p['kind']=='choice' or p.get('menuChoices') else ui.control_actions(overlay)
            custom(index,'Arp setting',kids,f'{x} {y} 112 72',actions,define_here=start==0)
            add(index,x,y,112,72,'chip');mapq(13+n%4-4*(n//4),index)
            d.panel((x-2,y-2,x+114,y+74),radius=5)
        if banked:
            d.panel((24,226,1256,624),fill=None)
            hint=f'STEPS {start+1}-{stop}   /   TAP A STEP: ON/OFF   /   DRAG RIGHT: LENGTH   /   DRAG UP: VELOCITY'
            d.text((30,242),hint,font=c.font(15),fill=MUTED,anchor='lm')
            d.text((1250,242),'TEMPO: HOST',font=c.font(17,True),fill=MUTED,anchor='rm')
        else:
            for group_start in range(0,len(ARP_SETTINGS),4):
                count=min(4,len(ARP_SETTINGS)-group_start)
                c.rects.append(f'{24+122*group_start} 86 {122*(count-1)+120} 80')
            hint='32 USER STEPS   /   TAP NUMBER: ON/OFF   /   DRAG RIGHT: LONGER   /   DRAG UP: LOUDER'
            d.text((1020,126),'TEMPO: HOST',font=c.font(16),fill=MUTED,anchor='lm')
            d.text((28,180),hint,font=c.font(14),fill=MUTED)
        editor='ArpStepEditor'
        if start==0:
            height=256 if banked else 112
            axes=ui.obj(('version',1),('xPositionHandle','StepLength'),
                        ('yPositionHandle','StepVelocity' if banked else 'Data'),('image',ARP_STEP_TOUCH_IMAGE))
            readout=ui.label_data('Value','ffb8bac0',15 if banked else 18,'horizontallyCentred verticallyCentred')
            readout=ui.Obj([(key,'WithPrefix[L ]/StepLength' if key=='handleName' else value) for key,value in readout])
            actions=[ui.action('Mouse Down','Q-Link','Data')] if banked else []
            children=[ui.entry('Step length velocity','XYPad',axes,f'0 0 72 {height}','No','Show','Always'),
                      ui.entry('Step length readout','Label',readout,f'0 {height} {36 if banked else 72} 18','No','Show','Always')]
            if banked:
                value=ui.label_data('Value','fff4f3ef',17,'horizontallyCentred verticallyCentred')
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
                c.rects.append(f'{x} {ARP_STEP_TOP-2} 304 {48+height+22}')
                first=1+4*row
                d.text((x+152,610),f'VELOCITY  /  Q-LINKS {first}-{first+3}',
                       font=c.font(16),fill=MUTED,anchor='mm')
        return True
    return False


def render(c):
    page=c.page;d=c.draw;params=c.params;byid=c.byid;paste=c.paste;im=c.image
    if page['kind']=='legacyPerformance':
        d.text((38,90),'CATEGORY',font=c.font(12),fill=MUTED);d.text((38,112),c.value(params[byid['browser.category']]),font=c.font(22),fill=WHITE);d.text((274,112),'v',font=c.font(19),fill=WHITE)
    if page['kind']=='lfopanels':
        for channel in range(2):
            x=24+628*channel
            for point in range(96):c.line_preview(im,'lfo-line.png',x+14+point*6,142,192,'lfo',channel,point)
    for slot in page['slots']:
        p=params[slot['index']];x=slot['x'];y=slot['y'];w=slot['w'];style=slot['style']
        native_fx=page.get('fx_groups')
        if style=='fxheader':
            if native_fx:continue  # The dropdown renderer draws the exact native labels.
            middle=y+slot['h']/2
            d.text((x+(w-26)/2,middle),c.value(p),font=c.font(slot['value_size']),fill=WHITE,anchor='mm')
            d.text((x+w-15,middle),'v',font=c.font(16),fill=WHITE,anchor='mm')
        elif style=='fxswitch':
            paste(im,FX_SWITCH_ON if p['default'] else FX_SWITCH_OFF,x,y)
        elif style=='fxmini':
            if not mpc_effects.visible(slot,params,byid):continue
            choice=effect_control_uses_menu(p)
            if native_fx and choice:continue  # Shared dropdown renderer also draws its caption.
            if native_fx:
                top,diameter,value_y=fx_knob_geometry(w,slot['h'])
                if p['kind']=='bool':
                    paste(im,'chip-on.png' if p['default'] else 'chip-off.png',
                          x+(w-100)//2,y+top+FX_CAPTION_HEIGHT+(diameter-48)//2)
                else:
                    paste(im,f'knob-{diameter}-{"bi" if p["min"]<0 else "uni"}.png',
                          x+(w-diameter)//2,y+top+FX_CAPTION_HEIGHT,c.norm(p))
                    value_font=c.font_exact(min(c.font(FX_VALUE_SIZE).size,FX_VALUE_HEIGHT-4))
                    d.text((x+w/2,y+value_y+FX_VALUE_HEIGHT/2),c.value(p),font=value_font,fill=WHITE,anchor='mm')
                size=c.font(FX_CAPTION_SIZE,True).size
                caption=slot['caption']
                while size>10 and c.font_exact(size,True).getlength(caption)>w-4:
                    size-=1
                d.text((x+w/2,y+top+FX_CAPTION_HEIGHT/2),caption,
                       font=c.font_exact(size,True),fill=WHITE,anchor='mm')
                continue
            caption_font=c.font(11)
            d.text((x+w/2,y+7),slot['caption'],font=caption_font,fill=MUTED,anchor='mm')
            if p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+(w-100)//2,y+20)
            elif choice:
                d.text((x+(w-20)/2,y+44),c.value(p),font=c.font(slot['value_size']),fill=WHITE,anchor='mm');d.text((x+w-12,y+44),'v',font=c.font(12),fill=WHITE,anchor='mm')
            else:
                diameter=48
                strip=f'knob-{diameter}-{"bi" if p["min"]<0 else "uni"}.png'
                paste(im,strip,x+(w-diameter)//2,y+13,c.norm(p))
                d.text((x+w/2,y+66),c.value(p),font=caption_font,fill=WHITE,anchor='mm')
        elif style=='arpSetting':
            if p['kind']=='choice' or p.get('menuChoices'):continue  # Native dropdown renderer.
            caption=arp_header_caption(p)
            size=c.font(ARP_HEADER_CAPTION_SIZE,True).size
            while size>10 and c.font_exact(size,True).getlength(caption)>w-4:
                size-=1
            d.text((x+w/2,y+ARP_HEADER_CAPTION_HEIGHT/2),caption,
                   font=c.font_exact(size,True),fill=WHITE,anchor='mm')
            d.text((x+w/2,y+ARP_HEADER_VALUE_Y+ARP_HEADER_VALUE_HEIGHT/2),c.value(p),
                   font=c.font(ARP_HEADER_VALUE_SIZE),fill=WHITE,anchor='mm')
            if p['kind']=='bool':
                paste(im,FX_SWITCH_ON if p['default'] else FX_SWITCH_OFF,x+(w-100)//2,y+ARP_HEADER_FADER_Y-4)
            else:
                paste(im,'fader-128.png',x+(w-128)//2,y+ARP_HEADER_FADER_Y,c.norm(p))
        elif style=='chip':
            d.text((x+4,y),theme.title(p).replace('ARP ','').upper(),font=c.font(12),fill=MUTED)
            if p['kind']=='choice' or p.get('menuChoices'):d.text((x+4,y+28),c.value(p),font=c.font(17),fill=WHITE);d.text((x+96,y+28),'v',font=c.font(16),fill=WHITE)
            elif p['kind']=='bool':paste(im,'chip-on.png' if p['default'] else 'chip-off.png',x+6,y+22)
            else:d.text((x+4,y+20),c.value(p),font=c.font(15),fill=WHITE);paste(im,'chip-fader.png',x+6,y+22,c.norm(p),48)
    if page['kind']=='arpgrid':
        for step,x,y,height in arp_step_geometry(page):
            on=params[byid[f'arpStep{step}.enabled']]['default']>=.5
            length=params[byid[f'arpStep{step}.length']];velocity=params[byid[f'arpStep{step}.velocity']]
            state='on' if on else 'off'
            paste(im,f'step-{step+1:02d}-{state}.png',x,y)
            paste(im,f'step-velocity-{state}.png',x,y+48,c.norm(velocity),height,128)
            banked='arp_steps' in page
            d.text((x+(18 if banked else 36),y+height+57),'L '+c.value(length),
                   font=c.font_exact(11) if banked else c.font(11),fill=MUTED,anchor='mm')
            if banked:d.text((x+54,y+height+57),c.value(velocity) if on else 'OFF',
                             font=c.font(11),fill=WHITE,anchor='mm')
