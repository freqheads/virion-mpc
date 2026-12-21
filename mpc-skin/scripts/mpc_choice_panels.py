"""Explicit, paged native option panels for MPC hosts with empty MenuOverlay lists."""
import math
import hashlib
from PIL import ImageDraw
import mpc_skin_theme as theme

PAGE_SIZE=10


def install(ui,definitions,tabs,params,label,out,font):
    def get(node,key,default=None):return next((v for k,v in node if k==key),default)
    def put(node,key,value):
        for pos,(k,_) in enumerate(node):
            if k==key:node[pos]=(k,value);return
        node.append((key,value))
    defs={get(d,'key'):get(d,'value') for d in definitions}
    def define(key,children,actions=(),background='00000000'):
        value=ui.component_definition(list(actions),children,background)
        definitions.append(ui.obj(('key',key),('value',value)));defs[key]=value
    made=set()
    def caption_art(text,size):
        token=hashlib.sha256((str(size)+text).encode()).hexdigest()[:16]
        names=[]
        for on in (True,False):
            name=f'choice-caption-{token}-'+('on' if on else 'off')+'.png'
            if name not in made:
                image=theme.switch_art(size,True) if on else theme.dropdown_art(size);d=ImageDraw.Draw(image)
                d.text((18,size[1]/2),text,font=font(23 if size[0]>200 else 21),fill='#f4f3ef',anchor='lm')
                image.save(out/name);made.add(name)
            names.append(name)
        return names
    for on in (False,True):
        (theme.switch_art((592,72),True) if on else theme.dropdown_art((592,72))).save(out/f'choice-row-{"on" if on else "off"}.png')
        (theme.switch_art((100,48),True) if on else theme.dropdown_art((100,48))).save(out/f'choice-page-{"on" if on else "off"}.png')
    background=theme.surface();d=theme.PanelDraw(background)
    d.rounded_rectangle((24,88,1256,584),radius=8,fill='#212225')
    background.save(out/'choice-panel.png')
    byid={p['id']:i for i,p in enumerate(params)}
    def open_handle(index):return f"Parameter {byid['ui.choice.'+params[index]['id']+'.open']}"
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
                if params[index]['id'] in ('filter1Mode','filter2Mode'):continue
                found.add(index)
                if key in triggers and triggers[key]!=index:raise ValueError('Ambiguous selection component: '+key)
                triggers[key]=index
            visit(get(definition,'componentsData',[]),handle,found,stack|{key})
    for tab in tabs:
        found=set();visit(get(get(tab,'componentDefinition'),'componentsData',[]),None,found,set())
        tab_choices.append(found)
    for key,index in triggers.items():
        actions=get(defs[key],'actions');new=[]
        for action in actions:
            if get(action,'handler')=='Show Overlay' and get(action,'additionalData')=='menu overlay':
                # All tap, double-tap and Enter paths open the same concrete panel.
                new.append(ui.action(get(action,'onAction'),'Toggle Switch',open_handle(index)))
            else:new.append(action)
        put(defs[key],'actions',new)
    for index in sorted(set().union(*tab_choices)):
        p=params[index];choices=p.get('menuChoices',p.get('choices',['Off','On']))
        if len(choices)<2:raise ValueError('Selection requires at least two labels')
        count=math.ceil(len(choices)/PAGE_SIZE);opened=open_handle(index)
        page_handle=f"Parameter {byid['ui.choice.'+p['id']+'.page']}"
        children=[label('title',theme.title(p),'38 16 920 48',25,'fff4f3ef'),
            label('instruction','TAP AN OPTION, THEN DONE','40 94 1192 30',16)]
        done_on,done_off=caption_art('DONE',(168,48))
        children.append(ui.entry('Done','Button',ui.button_data(done_on,done_off,1,1),'1068 16 168 48','Yes','Show','Always',remap=[('Data',opened)]))
        for option,text in enumerate(choices):
            page,slot=divmod(option,PAGE_SIZE);col,row=divmod(slot,5);x=32+624*col;y=136+82*row
            invalidating=[f'IndexedEnabling/{page}/{max(2,count)}/{page_handle}'] if count>1 else None
            on,off=caption_art(text,(592,72));data=ui.button_data(on,off,option,len(choices))
            children.append(ui.entry(f'Option {option} | {text}','Button',data,f'{x} {y} 592 72','Yes','Hide','Always',remap=[('Data',f'Parameter {index}')],invalidating=invalidating))
        if count>1:
            for page in range(count):
                x=40+118*page
                children.append(ui.entry(f'Option page {page+1}','Button',ui.button_data(*caption_art(str(page+1),(100,48)),page,count),f'{x} 560 100 48','Yes','Show','Always',remap=[('Data',page_handle)]))
        panel=f'ChoicePanel{index}';define(panel,children,background='ff141517')
        put(defs[panel],'backgroundData',ui.background_data('ff141517','choice-panel.png'))
    for tab,indices in zip(tabs,tab_choices):
        children=get(get(tab,'componentDefinition'),'componentsData')
        for index in sorted(indices):
            children.append(ui.entry('Selection options',f'ChoicePanel{index}',ui.obj(('version',1),('handleName','Data')),'0 0 1280 628','Children','Hide','Always',remap=[('Data',f'Parameter {index}')],invalidating=[f'IndexedEnabling/1/2/{open_handle(index)}']))
    # Filter type deliberately uses the host's native MenuOverlay selector.
    # Other choices retain the explicit panels verified by the existing skin.
    return sorted(set().union(*tab_choices))
