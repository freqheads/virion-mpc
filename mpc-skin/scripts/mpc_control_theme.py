"""Apply native dropdown backgrounds to selectors on every plugin page.

The shared body component paints a solid colour without intercepting touches.
Preview placements come from the same native components, including details
scenes and conditional FX/source controls.
"""
import re

PANEL_COLOUR='ff212225'
BODY_COLOUR='ff18191d'
BODY_COMPONENT='NativeDropdownBody'
WHEEL_FOCUS_EDGE='NativeWheelFocusEdge'


def get(node,key,default=None):
    return next((value for name,value in node if name==key),default)


def put(node,key,value):
    for pos,(name,_) in enumerate(node):
        if name==key:
            node[pos]=(name,value)
            return
    node.append((key,value))


def rect(node):
    return tuple(int(float(n)) for n in get(get(node,'bounds'),'bounds').split())


def is_selector(key,definition):
    # A Soft Knob caption uses the full label width and its own panel styling.
    if key.startswith('TISoftKnobLabel'):return False
    children=get(definition,'componentsData',[])
    if any(get(get(n,'componentData'),'type')=='Button' for n in children):return False
    if not any(get(get(n,'componentData'),'type')=='Label' and
               get(get(get(n,'componentData'),'data'),'type')=='Value' for n in children):return False
    return key=='BrowserCurrent' or any(get(a,'handler')=='Show Overlay' and
           get(a,'additionalData')=='menu overlay' for a in get(definition,'actions',[]))


def install(ui,definitions,tabs,layout,params,out,label):
    defs={get(n,'key'):get(n,'value') for n in definitions}
    sizes={}
    def measure(children,stack):
        for node in children:
            key=get(get(node,'componentData'),'type')
            if key not in defs or key in stack:continue
            definition=defs[key]
            if is_selector(key,definition):sizes.setdefault(key,set()).add(rect(node)[2:])
            measure(get(definition,'componentsData',[]),stack|{key})
    for tab in tabs:measure(get(get(tab,'componentDefinition'),'componentsData',[]),set())
    if sizes and BODY_COMPONENT not in defs:
        body_definition=ui.component_definition([],[],BODY_COLOUR,ignore_mouse=True)
        definitions.insert(0,ui.obj(('key',BODY_COMPONENT),('value',body_definition)))
        defs[BODY_COMPONENT]=body_definition
    styled={}
    for key,dimensions in sizes.items():
        if len(dimensions)!=1:raise ValueError('Selector has inconsistent sizes: '+key)
        w,h=next(iter(dimensions));definition=defs[key];children=get(definition,'componentsData')
        children[:]=[n for n in children if get(get(n,'componentData'),'name') not in ('menu background','dropdown body')]
        values=[n for n in children if get(get(n,'componentData'),'type')=='Label' and
                get(get(get(n,'componentData'),'data'),'type')=='Value']
        value=values[0];vx,vy,vw,vh=rect(value)
        titles=[n for n in children if get(get(n,'componentData'),'type')=='Label' and
                get(get(get(n,'componentData'),'data'),'type')=='Text' and
                get(get(n,'componentData'),'name')!='arrow']
        above=[rect(n)[1]+rect(n)[3] for n in titles if rect(n)[1]+rect(n)[3]<=vy+2]
        top=max(max(above),vy-2) if above else 0
        # Inline headings sit on the panel, with a shaded value area to their right.
        source_heading=key.startswith(('SourceMode','SourceTableSelector'))
        inline_heading=source_heading or key.startswith('FilterMode') or '-sourceFMMode' in key
        left=max(rect(title)[0]+rect(title)[2] for title in titles) if inline_heading else 0
        body=(left,top,w-left,h-top)
        for title in titles:
            data=get(get(title,'componentData'),'data');text=get(data,'text','')
            if text.rstrip().endswith('>'):put(data,'text',text.rstrip().rstrip('>').rstrip())
        arrows=[n for n in children if get(get(n,'componentData'),'name')=='arrow']
        if not arrows:
            children.append(label('arrow','v',f'{w-28} {top} 20 {h-top}',16,'fff4f3ef',align='horizontallyCentred verticallyCentred'))
        # Reserve room for the shared chevron without reducing the touch area.
        right=min(w-36,min((rect(n)[0]-4 for n in arrows),default=w-36))
        if vx+vw>right:put(get(value,'bounds'),'bounds',f'{vx} {vy} {max(1,right-vx)} {vh}')
        background=BODY_COLOUR if body==(0,0,w,h) else PANEL_COLOUR
        if source_heading:
            background=get(get(get(definition,'backgroundData'),'unfocussed'),'colour')
        if background!=BODY_COLOUR:
            children.insert(0,ui.entry('dropdown body',BODY_COMPONENT,
                ui.obj(('version',1),('handleName','Data')),' '.join(map(str,body)),
                'No','Show','Always'))
        put(definition,'backgroundData',ui.background_data(background))
        labels=[]
        for node in children:
            cd=get(node,'componentData')
            if get(cd,'type')!='Label':continue
            data=get(cd,'data');style=get(data,'textStyle');native_font=get(style,'font')
            labels.append(dict(name=get(cd,'name'),kind=get(data,'type'),text=get(data,'text',''),
                bounds=list(rect(node)),size=get(native_font,'height'),bold=get(native_font,'style')=='Bold',
                colour=get(style,'colour'),align=get(style,'justification'),handle=get(data,'handleName')))
        styled[key]=dict(body=list(body),image='',background_colour=background,
                         body_colour=BODY_COLOUR,labels=labels)
    def collect(children,x,y,inherited,conditions,stack,records):
        for node in children:
            cd=get(node,'componentData');key=get(cd,'type')
            if key not in defs or key in stack:continue
            bx,by,w,h=rect(node)
            remapping={get(p,'key'):get(p,'value') for p in get(get(node,'handle remapping'),'map',[])}
            handle=remapping.get('Data',inherited)
            if handle=='Data':handle=inherited
            gates=conditions+get(get(node,'bounds'),'additionalInvalidatingHandles',[])
            if key in styled:
                display_handle=handle
                if key=='BrowserCurrent':
                    # The preset header gives focus to the cursor and displays the loaded program.
                    value=next(n for n in get(defs[key],'componentsData')
                               if get(get(n,'componentData'),'name')=='value')
                    display_handle=next((get(pair,'value') for pair in get(get(value,'handle remapping'),'map',[])
                                         if get(pair,'key')=='Data'),handle)
                if not display_handle or not display_handle.startswith('Parameter '):
                    raise ValueError('Unresolved dropdown: '+key)
                index=int(display_handle.split()[-1])
                records.append(dict(component=key,parameter=index,x=x+bx,y=y+by,w=w,h=h,
                                    conditions=list(gates),**styled[key]))
            collect(get(defs[key],'componentsData',[]),x+bx,y+by,handle,gates,stack|{key},records)
    for tab,page in zip(tabs,layout):
        records=[]
        collect(get(get(tab,'componentDefinition'),'componentsData',[]),0,0,None,[],set(),records)
        page['dropdowns']=records
    return len(styled)



def install_parameter_focus(ui, definitions, tabs, parameters):
    """Give the native wheel's focus owner a visible, non-interactive outline."""
    by_name={get(item,'key'):get(item,'value') for item in definitions}
    visited=set()
    owners=set()

    def visit(children, inherited=None):
        for node in children:
            component=get(node,'componentData')
            key=get(component,'type')
            if key not in by_name:
                continue
            remap={get(pair,'key'):get(pair,'value')
                   for pair in get(get(node,'handle remapping'),'map',[])}
            handle=remap.get('Data',inherited)
            if handle=='Data':
                handle=inherited
            definition=by_name[key]
            nested=get(definition,'componentsData')
            bounds=get(node,'bounds')
            parameter=re.fullmatch(r'Parameter (\d+)',handle or '')
            focusable=get(bounds,'acceptsHWFocus')=='Yes'
            if parameter and focusable and not key.startswith('ChoicePanel'):
                identity=parameters[int(parameter[1])]['id']
                actions=get(definition,'actions',[])
                # Readonly schema entries also carry writable native aliases.
                # Admit alias controls by their actual edit and picker actions.
                editable=not parameters[int(parameter[1])].get('readonly')
                for action in actions:
                    target=re.fullmatch(r'Parameter (\d+)',get(action,'handleName',''))
                    if (get(action,'handler') in ('Q-Link','Show Overlay') or
                        (target and parameters[int(target[1])]['id'].startswith('ui.choice.'))):
                        editable=True
                if editable and not identity.startswith('browser.'):
                    owners.add(key)
            visit_key=(key,handle)
            if visit_key not in visited:
                visited.add(visit_key)
                visit(nested,handle)

    for tab in tabs:
        visit(get(get(tab,'componentDefinition'),'componentsData'))

    for key in owners:
        children=get(by_name[key],'componentsData')
        outline=next((node for node in children
                      if get(get(node,'componentData'),'type')=='Focus'),None)
        if key.startswith('WheelSelector') and outline is not None:
            # The focus indicator sits over the original control. Use
            # actionless, mouse-transparent edges so that control still
            # receives taps while the wheel cursor owns hardware focus.
            if WHEEL_FOCUS_EDGE not in by_name:
                edge=ui.component_definition([],[],'fff4f3ef',ignore_mouse=True)
                definitions.append(ui.obj(('key',WHEEL_FOCUS_EDGE),('value',edge)))
                by_name[WHEEL_FOCUS_EDGE]=edge
            x,y,width,height=rect(outline)
            thickness=2
            edges=((x,y,width,thickness),(x,y+height-thickness,width,thickness),
                   (x,y+thickness,thickness,height-2*thickness),
                   (x+width-thickness,y+thickness,thickness,height-2*thickness))
            index=children.index(outline)
            children[index:index+1]=[ui.entry('wheel focus edge',WHEEL_FOCUS_EDGE,
                ui.obj(('version',1),('handleName','Data')),' '.join(map(str,edge)),
                'No','Show','WhenFocussed') for edge in edges]
            continue
        if outline is None:
            outline=ui.entry('focus','Focus',ui.focus_data('fff4f3ef'),
                             '0 0 1 1','No','Show','WhenFocussed')
            put(get(outline,'bounds'),'boundsType','Proportional')
            # A selector's background must sit below its focus outline.
            position=1 if children and get(get(children[0],'componentData'),'type')==BODY_COMPONENT else 0
            children.insert(position,outline)
        focus_data=get(get(outline,'componentData'),'data')
        put(focus_data,'backgroundColour','00000000')
        put(focus_data,'outlineColour','fff4f3ef')
        put(focus_data,'outlineThickness',2.0)
        for child in children:
            component=get(child,'componentData')
            if get(component,'type')=='Button' and get(get(component,'data'),'handleName')=='Data':
                put(get(child,'bounds'),'acceptsHWFocus','No')


def visible(record,params):
    for gate in record['conditions']:
        match=re.fullmatch(r'IndexedEnabling/(\d+)/(\d+)/Parameter (\d+)',gate)
        if match and round(params[int(match[3])]['default'])!=int(match[1]):return False
        ranged=re.fullmatch(r'RangedEnabling/(\d+)/(\d+)/(\d+)/Parameter (\d+)',gate)
        if ranged and not int(ranged[1])<=round(params[int(ranged[4])]['default'])<=int(ranged[2]):return False
    return True


def render(c):
    records=c.page.get('dropdowns',[])
    if not records:return
    for record in records:
        if not visible(record,c.params):continue
        x,y,w,h=(record[k] for k in ('x','y','w','h'))
        c.draw.rectangle((x,y,x+w-1,y+h-1),fill='#'+record['background_colour'][-6:])
        bx,by,bw,bh=record['body']
        c.draw.rectangle((x+bx,y+by,x+bx+bw-1,y+by+bh-1),
                         fill='#'+record['body_colour'][-6:])
        p=c.params[record['parameter']]
        for label in record['labels']:
            if record['component']=='BrowserCurrent' and label['name'].startswith('Preset origin '):
                origin='User' if c.actual.get('program_user',False) else 'Factory'
                if label['text']!=origin:continue
            bx,by,bw,bh=label['bounds']
            text=label['text']
            if label['kind']=='Value':
                if record['component']=='BrowserCurrent':
                    text={'value':c.actual.get('program','EDM'),
                          'Preset categories':c.actual.get('program_category',''),
                          'Preset count':c.actual.get('browser_count','')}.get(label['name'],'')
                else:
                    text=c.value(p)
            align=label['align'] or ''
            anchor='rm' if 'right' in align else 'mm' if 'horizontallyCentred' in align else 'lm'
            tx=x+bx+(bw if anchor=='rm' else bw/2 if anchor=='mm' else 0)
            f=c.font(round(label['size']),label['bold'])
            # The MPC fits long labels inside the same bounds. Match that
            # behavior in static previews without obscuring adjacent controls.
            while text and c.draw.textlength(text,font=f)>bw:
                text=text[:-2]+'…'
                if text=='…':break
            colour='#'+label['colour'][-6:]
            c.draw.text((tx,y+by+bh/2),text,font=f,fill=colour,anchor=anchor)
