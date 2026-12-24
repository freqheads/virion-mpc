"""Explicit, paged native option panels for MPC hosts with empty MenuOverlay lists."""
import math
import hashlib
import copy
import re
from PIL import Image,ImageDraw
import mpc_skin_theme as theme

PAGE_SIZE=10


def reuse_ti_matrix_rows(ui, definitions, parameters, physical):
    """Replace the compact host's static modulation lists with ten live rows."""
    from mpc_navigation import get

    by_name={get(item,'key'):get(item,'value') for item in definitions}
    bodies=set()
    for index, parameter in enumerate(parameters):
        identity=parameter['id']
        if not identity.startswith('ui.tiMatrix.') or identity.rsplit('.',1)[-1] not in ('source','dest0','dest1','dest2'):
            continue
        panel=by_name.get(f'ChoicePanel{index}')
        if panel is None:
            continue
        body=next(node for node in get(panel,'componentsData')
                  if get(get(node,'componentData'),'type').startswith('ModulationChoiceOptions'))
        bodies.add(get(get(body,'componentData'),'type'))

    pick=f"Parameter {physical['ui.tiMatrix.shared.pick']}"
    for body in sorted(bodies):
        children=get(by_name[body],'componentsData')
        pages=[node for node in children
               if get(get(node,'componentData'),'name').startswith('Option page ')]
        rows=[]
        for slot in range(PAGE_SIZE):
            col,row=divmod(slot,5)
            x,y=32+624*col,136+82*row
            label=f"Parameter {physical[f'ui.tiMatrix.shared.row{slot}']}"
            valid=[f'NonZero/{label}']
            rows.append(ui.entry(f'Matrix option {slot+1} label','Label',
                ui.label_data('Value','fff4f3ef',23,'left verticallyCentred'),
                f'{x+18} {y} 556 72','No','Hide','Always',remap=[('Data',label)],
                invalidating=valid))
            rows.append(ui.entry(f'Matrix option {slot+1}','Button',
                ui.button_data('choice-row-on.png','choice-row-off.png',slot+1,PAGE_SIZE+1),
                f'{x} {y} 592 72','No','Hide','Always',remap=[('Data',pick)],
                invalidating=valid))
        children[:]=rows+pages


def button_art(size,selected):
    """A shared flat button whose center reveals the native caption below it."""
    width,height=size
    image=Image.new('RGBA',size,(20,21,23,1));draw=ImageDraw.Draw(image)
    draw.rectangle((1,1,width-2,height-2),
        fill=(255,48,74,10) if selected else (98,102,110,2),
        outline=(255,48,74,255) if selected else (98,102,110,230),width=2)
    return image


def install(ui,definitions,tabs,params,label,out,font,*,native_tabs=False):
    def get(node,key,default=None):return next((v for k,v in node if k==key),default)
    def put(node,key,value):
        for pos,(k,_) in enumerate(node):
            if k==key:node[pos]=(k,value);return
        node.append((key,value))
    defs={get(d,'key'):get(d,'value') for d in definitions}
    initial_keys=set(defs)
    def define(key,children,actions=(),background='00000000',ignore_mouse=False):
        value=ui.component_definition(list(actions),children,background,ignore_mouse=ignore_mouse)
        definitions.append(ui.obj(('key',key),('value',value)));defs[key]=value
    captions={}
    def caption(name,text,x,y,w,h,invalidating=None,centered=False,font_size=None,*,inline=False):
        size=font_size if font_size is not None else 23 if w>200 else 21
        padding=0 if centered else 18
        align=('horizontallyCentred' if centered else 'left')+' verticallyCentred'
        if inline:
            node=label(name,text,f'{x+padding} {y} {w-2*padding} {h}',size,'fff4f3ef',align=align)
            if invalidating:
                bounds=get(node,'bounds')
                put(bounds,'version',2)
                put(bounds,'additionalInvalidatingHandles',invalidating)
            return node
        signature=(text,w,h,centered,size)
        if signature not in captions:
            token=hashlib.sha256(repr(signature).encode()).hexdigest()[:16]
            key='ChoiceCaption'+token;captions[signature]=key
            child=label('caption',text,f'{padding} 0 {w-2*padding} {h}',
                        size,'fff4f3ef',align=align)
            put(get(child,'bounds'),'acceptsHWFocus','No')
            put(get(child,'bounds'),'showWhenDataModelInvalid','Show')
            # Captions are painted first. The translucent native Button above
            # them owns the full hit rectangle, including the text area.
            define(key,[child],ignore_mouse=True)
        return ui.entry(name,captions[signature],ui.obj(('version',1),('handleName','Data')),
                        f'{x} {y} {w} {h}','No','Show','Always',invalidating=invalidating)
    for style,size in [('row',(592,72)),('page',(100,48)),('close',(64,64))]:
        for on in (False,True):button_art(size,on).save(out/f'choice-{style}-{"on" if on else "off"}.png')
    byid={p['id']:i for i,p in enumerate(params)}
    native_table_ids={f'wavetable{osc}.id' for osc in range(3)} if native_tabs else set()
    direct_source_ids=({f'source{osc}.algorithm' for osc in range(3)} |
                       native_table_ids |
                       {'source1.wavetable.fmMode'}) if native_tabs else set()
    def open_handle(index):return f"Parameter {byid['ui.choice.'+params[index]['id']+'.open']}"
    def cursor_handle(index):return f"Parameter {byid['ui.choice.'+params[index]['id']+'.cursor']}"
    def confirm_handle(index):return f"Parameter {byid['ui.choice.'+params[index]['id']+'.confirm']}"
    triggers={};tab_choices=[]
    # Resolve the same handle remappings used by the MPC, including More scenes.
    def visit(children,inherited,found,stack):
        for node in children:
            cd=get(node,'componentData');key=get(cd,'type')
            if key not in defs or key in stack:continue
            remap={get(pair,'key'):get(pair,'value') for pair in get(get(node,'handle remapping'),'map',[])}
            handle=remap.get('Data',inherited)
            if handle=='Data':handle=inherited
            definition=defs[key]
            actions=get(definition,'actions',[])
            if any(get(a,'handler')=='Show Overlay' and get(a,'additionalData')=='menu overlay' for a in actions):
                if not handle or not handle.startswith('Parameter '):raise ValueError('Unresolved selection handle: '+key)
                index=int(handle.split()[-1])
                found.add(index)
                if key in triggers and triggers[key]!=index:raise ValueError('Ambiguous selection component: '+key)
                triggers[key]=index
            visit(get(definition,'componentsData',[]),handle,found,stack|{key})
    for tab in tabs:
        found=set();visit(get(get(tab,'componentDefinition'),'componentsData',[]),None,found,set())
        tab_choices.append(found)
    page_widths={100}
    for index in set().union(*tab_choices):
        choices=params[index].get('menuChoices',params[index].get('choices',['Off','On']))
        count=math.ceil(len(choices)/PAGE_SIZE)
        if count>1:page_widths.add(min(100,(1200-12*(count-1))//count))
    for width in sorted(page_widths-{100}):
        if width<1:raise ValueError('Too many choice pages to fit the native page row')
        for on in (False,True):button_art((width,48),on).save(out/f'choice-page-{width}-{"on" if on else "off"}.png')
    for key,index in triggers.items():
        actions=get(defs[key],'actions');new=[]
        for action in actions:
            if get(action,'handler')=='Show Overlay' and get(action,'additionalData')=='menu overlay':
                # All tap, double-tap and Enter paths open the same concrete panel.
                new.append(ui.action(get(action,'onAction'),'Toggle Switch',open_handle(index)))
            else:new.append(action)
        put(defs[key],'actions',new)
    # Keep the real selector's readouts and touch actions bound to the actual
    # parameter. Its focusable parent edits only the UI cursor. Clone subtrees
    # before removing hardware focus so shared definitions elsewhere are safe.
    sources=copy.deepcopy(defs)
    clones={};wrappers={};serial=0
    def unfocused(key,index,stack):
        nonlocal serial
        signature=(key,index)
        if signature in clones:return clones[signature]
        if key in stack:raise ValueError('Recursive selector component: '+key)
        value=copy.deepcopy(sources[key])
        for node in get(value,'componentsData',[]):
            put(get(node,'bounds'),'acceptsHWFocus','No')
            component=get(node,'componentData');kind=get(component,'type')
            if kind in sources:put(component,'type',unfocused(kind,index,stack|{key}))
        clone=f'WheelOriginal{serial}--{key}';serial+=1;clones[signature]=clone
        definitions.append(ui.obj(('key',clone),('value',value)));defs[clone]=value
        return clone
    def wheel_selector(node,index):
        nonlocal serial
        component=get(node,'componentData');key=get(component,'type')
        bounds=get(node,'bounds');_,_,width,height=get(bounds,'bounds').split()
        signature=(key,index,width,height,get(component,'name'))
        if signature not in wrappers:
            original=copy.deepcopy(node)
            put(get(original,'componentData'),'type',unfocused(key,index,set()))
            original_bounds=get(original,'bounds')
            put(original_bounds,'bounds',f'0 0 {width} {height}')
            put(original_bounds,'acceptsHWFocus','No')
            if any(k=='additionalInvalidatingHandles' for k,v in original_bounds):
                put(original_bounds,'additionalInvalidatingHandles',[])
            remap=get(original,'handle remapping');mapping=get(remap,'map')
            mapping[:]=[pair for pair in mapping if get(pair,'key')!='Data']
            mapping.append(ui.obj(('key','Data'),('value',f'Parameter {index}')))
            focus=ui.entry('wheel focus','Focus',ui.focus_data('ffed2443'),
                           f'0 0 {width} {height}','No','Show','WhenFocussed')
            wrapper=f'WheelSelector{serial}';serial+=1;wrappers[signature]=wrapper
            define(wrapper,[original,focus],[ui.action('Enter Pressed','Toggle Switch',confirm_handle(index))])
        result=copy.deepcopy(node);data=get(result,'componentData')
        put(data,'name','Wheel selector: '+get(component,'name'))
        put(data,'type',wrappers[signature])
        put(data,'data',ui.obj(('version',1),('handleName','Data')))
        put(result,'handle remapping',ui.obj(('version',1),('map',[
            ui.obj(('key','Data'),('value',cursor_handle(index)))])))
        put(get(result,'bounds'),'acceptsHWFocus','Yes')
        return result
    transformed=set()
    def wrap(children,stack):
        for position,node in enumerate(children):
            key=get(get(node,'componentData'),'type')
            if key in triggers:
                # Native source selectors keep their real parameter/focus and
                # direct open action. Explicit option panels still provide
                # labels, cursor browsing, Enter confirmation and tap-to-close.
                if params[triggers[key]]['id'] not in direct_source_ids:
                    children[position]=wheel_selector(node,triggers[key])
            elif key in sources and key not in transformed:
                if key in stack:raise ValueError('Recursive selector parent: '+key)
                transformed.add(key)
                wrap(get(defs[key],'componentsData',[]),stack|{key})
    for tab in tabs:wrap(get(get(tab,'componentDefinition'),'componentsData',[]),set())
    highlight='ChoiceBrowseHighlight'
    define(highlight,[],background='ff34373d',ignore_mouse=True)
    def option_rows(choices,count,value_handle,page_handle,wheel_handle,*,value_count=None,compact=False):
        rows=[]
        for option,text in enumerate(choices):
            page,slot=divmod(option,PAGE_SIZE);col,row=divmod(slot,5);x=32+624*col;y=136+82*row
            invalidating=[f'IndexedEnabling/{page}/{max(2,count)}/{page_handle}'] if count>1 else None
            data=ui.button_data('choice-row-on.png','choice-row-off.png',option,value_count or len(choices))
            name=f'Option {option} | {text}'
            browsing=list(invalidating or [])+[f'IndexedEnabling/{option}/{len(choices)}/{wheel_handle}']
            if not compact:
                rows.append(ui.entry(name+' browse highlight',highlight,ui.obj(('version',1),('handleName','Data')),
                    f'{x} {y} 592 72','No','Show','Always',remap=[('Data',wheel_handle)],invalidating=browsing))
            rows.append(ui.entry(name+' browse marker','Separator',
                ui.obj(('version',1),('colour','fff4f3ef'),('separatorType',0)),
                f'{x+4} {y+6} 3 60','No','Show','Always',invalidating=browsing))
            rows.append(caption(name+' caption',text,x,y,592,72,invalidating,inline=compact))
            rows.append(ui.entry(name,'Button',data,f'{x} {y} 592 72','No','Hide','Always',remap=[('Data',value_handle)],invalidating=invalidating))
        if count>1:
            width=min(100,(1200-12*(count-1))//count)
            for page in range(count):
                x=40+(width+12)*page
                name=f'Option page {page+1}'
                prefix='choice-page' if width==100 else f'choice-page-{width}'
                rows.append(caption(name+' caption',str(page+1),x,560,width,48,centered=True,inline=compact))
                rows.append(ui.entry(name,'Button',ui.button_data(prefix+'-on.png',prefix+'-off.png',page,count),f'{x} 560 {width} 48','No','Show','Always',remap=[('Data',page_handle)]))
        return rows

    shared_options={}
    for index in sorted(set().union(*tab_choices)):
        p=params[index];identity=p['id'];choices=p.get('menuChoices',p.get('choices',['Off','On']))
        if len(choices)<2:raise ValueError('Selection requires at least two labels')
        # The 100-option overlays are mounted with their tabs even while
        # hidden. Direct labels and one cursor marker avoid two components
        # per option without changing the real parameter or wheel binding.
        count=math.ceil(len(choices)/PAGE_SIZE);opened=open_handle(index)
        page_handle=f"Parameter {byid['ui.choice.'+identity+'.page']}"
        wheel_handle=cursor_handle(index)
        value_handle=f'Parameter {index}'
        title={'filter1Mode':'FILTER 1 MODE','filter2Mode':'FILTER 2 MODE'}.get(identity,theme.title(p))
        children=[label('title',title,'38 16 920 48',25,'fff4f3ef'),
            label('instruction','TURN WHEEL TO BROWSE · PRESS TO APPLY · TAP AN OPTION TO APPLY','40 94 1192 30',16)]
        close=[caption('Close caption','×',1176,12,64,64,centered=True,font_size=32),
            ui.entry('Close','Button',ui.button_data('choice-close-on.png','choice-close-off.png',1,1),'1176 12 64 64','No','Show','Always',remap=[('Data',opened)])]
        legacy_matrix=re.fullmatch(r'(?:mod|matrix)\d+(?:\.target\d+)?\.(?:source|destination)',identity)
        soft_label=identity.startswith('tiModulation.softName')
        if legacy_matrix or identity.startswith('ui.tiMatrix.') or soft_label:
            # Each shell retains its own title, close action and wheel focus.
            group='SoftKnob' if soft_label else 'Modulation'
            value_count=p.get('menuValueCount',len(choices))
            signature=(group,tuple(choices),value_count)
            if signature not in shared_options:
                body=f'{group}ChoiceOptions{len(shared_options)}'
                define(body,option_rows(choices,count,'ChoiceValue','ChoicePage','ChoiceCursor',value_count=value_count))
                shared_options[signature]=body
            children.append(ui.entry('Shared options',shared_options[signature],
                ui.obj(('version',1),('handleName','Data')),'0 0 1280 628','No','Show','Always',
                remap=[('Data',wheel_handle),('ChoiceValue',value_handle),
                       ('ChoicePage',page_handle),('ChoiceCursor',wheel_handle)]))
            children.extend(close)
        else:
            children.extend(close)
            children.extend(option_rows(choices,count,value_handle,page_handle,wheel_handle,
                                        value_count=p.get('menuValueCount'),compact=identity in native_table_ids))
        panel=f'ChoicePanel{index}';define(panel,children,
            [ui.action('Enter Pressed','Toggle Switch',confirm_handle(index))],background='ff141517')
        put(defs[panel],'backgroundData',ui.background_data('ff141517'))
    for tab,indices in zip(tabs,tab_choices):
        children=get(get(tab,'componentDefinition'),'componentsData')
        for index in sorted(indices):
            invalidating=[f'IndexedEnabling/1/2/{open_handle(index)}']
            identity=params[index]['id']
            if identity.startswith('ui.tiMatrix.'):
                available=byid[identity+'.available']
                invalidating.append(f'IndexedEnabling/1/2/Parameter {available}')
            children.append(ui.entry('Selection options',f'ChoicePanel{index}',ui.obj(('version',1),('handleName','Data')),'0 0 1280 628','Yes','Hide','Always',remap=[('Data',cursor_handle(index))],invalidating=invalidating))
    # Insert generated dependencies before their first original parent while
    # retaining the order (and duplicate-key behavior) of existing definitions.
    added=set(defs)-initial_keys;entries={get(item,'key'):item for item in definitions}
    ordered=[];emitted=set()
    def emit(key,stack):
        if key not in added or key in emitted:return
        if key in stack:raise ValueError('Recursive wheel component: '+key)
        for node in get(defs[key],'componentsData',[]):emit(get(get(node,'componentData'),'type'),stack|{key})
        ordered.append(entries[key]);emitted.add(key)
    for item in definitions:
        key=get(item,'key')
        if key in added:continue
        for node in get(get(item,'value'),'componentsData',[]):emit(get(get(node,'componentData'),'type'),set())
        ordered.append(item)
    for item in definitions:emit(get(item,'key'),set())
    definitions[:]=ordered
    # Every selector uses the same explicit, labeled native choice panel.
    return sorted(set().union(*tab_choices))
