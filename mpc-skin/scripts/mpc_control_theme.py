"""Apply shared dropdown chrome to native selectors on every plugin page.

Artwork belongs to the component background, so it cannot intercept a touch.
Preview placements come from those same native components, including details
scenes and conditional FX/source controls.
"""
import hashlib
import json
import re

from PIL import Image, ImageDraw

import mpc_skin_theme as theme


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
    styled={}
    for key,dimensions in sizes.items():
        if len(dimensions)!=1:raise ValueError('Selector has inconsistent sizes: '+key)
        w,h=next(iter(dimensions));definition=defs[key];children=get(definition,'componentsData')
        # Older OSC controls carried a separate image child. BackgroundData
        # paints the same face without inserting an extra touch target.
        children[:]=[n for n in children if get(get(n,'componentData'),'name')!='menu background']
        values=[n for n in children if get(get(n,'componentData'),'type')=='Label' and
                get(get(get(n,'componentData'),'data'),'type')=='Value']
        value=values[0];vx,vy,vw,vh=rect(value)
        titles=[n for n in children if get(get(n,'componentData'),'type')=='Label' and
                get(get(get(n,'componentData'),'data'),'type')=='Text' and
                get(get(n,'componentData'),'name')!='arrow']
        above=[rect(n)[1]+rect(n)[3] for n in titles if rect(n)[1]+rect(n)[3]<=vy+2]
        top=max(max(above),vy-2) if above else 0
        body=(0,top,w,h-top)
        for title in titles:
            data=get(get(title,'componentData'),'data');text=get(data,'text','')
            if text.rstrip().endswith('>'):put(data,'text',text.rstrip().rstrip('>').rstrip())
        arrows=[n for n in children if get(get(n,'componentData'),'name')=='arrow']
        if not arrows:
            children.append(label('arrow','v',f'{w-28} {top} 20 {h-top}',16,'fff4f3ef',align='horizontallyCentred verticallyCentred'))
        # Reserve room for the shared chevron without reducing the touch area.
        right=min(w-36,min((rect(n)[0]-4 for n in arrows),default=w-36))
        if vx+vw>right:put(get(value,'bounds'),'bounds',f'{vx} {vy} {max(1,right-vx)} {vh}')
        token=hashlib.sha256(json.dumps([w,h,body]).encode()).hexdigest()[:16]
        image='dropdown-'+token+'.png'
        canvas=Image.new('RGBA',(w,h));canvas.alpha_composite(theme.dropdown_art((body[2],body[3])),body[:2]);canvas.save(out/image)
        put(definition,'backgroundData',ui.background_data('00000000',image))
        labels=[]
        for node in children:
            cd=get(node,'componentData')
            if get(cd,'type')!='Label':continue
            data=get(cd,'data');style=get(data,'textStyle');native_font=get(style,'font')
            labels.append(dict(name=get(cd,'name'),kind=get(data,'type'),text=get(data,'text',''),
                bounds=list(rect(node)),size=get(native_font,'height'),bold=get(native_font,'style')=='Bold',
                colour=get(style,'colour'),align=get(style,'justification'),handle=get(data,'handleName')))
        styled[key]=dict(body=list(body),image=image,labels=labels)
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
                if not handle or not handle.startswith('Parameter '):raise ValueError('Unresolved dropdown: '+key)
                index=int(handle.split()[-1])
                records.append(dict(component=key,parameter=index,x=x+bx,y=y+by,w=w,h=h,
                                    conditions=list(gates),**styled[key]))
            collect(get(defs[key],'componentsData',[]),x+bx,y+by,handle,gates,stack|{key},records)
    for tab,page in zip(tabs,layout):
        records=[]
        collect(get(get(tab,'componentDefinition'),'componentsData',[]),0,0,None,[],set(),records)
        page['dropdowns']=records
    return len(styled)


def visible(record,params):
    for gate in record['conditions']:
        match=re.fullmatch(r'IndexedEnabling/(\d+)/(\d+)/Parameter (\d+)',gate)
        if match and round(params[int(match[3])]['default'])!=int(match[1]):return False
    return True


def render(c):
    records=c.page.get('dropdowns',[])
    if not records:return
    # Restore each selector's original panel before painting, so old preview
    # text and arrows cannot bleed around the shared native background.
    with Image.open(c.skins/c.page['background']) as source:
        background=source.convert('RGBA')
    for record in records:
        if not visible(record,c.params):continue
        x,y,w,h=(record[k] for k in ('x','y','w','h'))
        c.image.paste(background.crop((x,y,x+w,y+h)),(x,y))
        c.paste(c.image,record['image'],x,y)
        p=c.params[record['parameter']]
        for label in record['labels']:
            bx,by,bw,bh=label['bounds']
            text=label['text']
            if label['kind']=='Value':
                text=c.actual.get('program','EDM') if p['id']=='browser.current' else c.value(p)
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
