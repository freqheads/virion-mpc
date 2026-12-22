"""Virion panel surfaces with small bitmaps and full-resolution native text."""
import copy
import math
from pathlib import Path

from PIL import Image,ImageDraw

PANEL_SIZE=(1280,628)
BITMAP_SIZE=(640,314)
# The native Label checks its bound handle before displaying literal Text.
# A valid UI-only constant keeps captions independent of parent remappings.
STATIC_TEXT_HANDLE=("Fixed/displayRange 0 1 valueRange 0 1 fineIncrement 0.01 "
                    "coarseIncrement 0.1 defaultValue 0 displayString '0' "
                    "name 'Caption' value 0")


def _base_shapes():
    return [dict(kind='rectangle',xy=[0,0,1279,627],fill='ff141517',outline=None,width=0),
            dict(kind='rectangle',xy=[0,0,1279,71],fill='ff222428',outline=None,width=0),
            dict(kind='line',points=[[16,72],[1264,72]],colour='ff606164',width=1)]


def render_native_panel(records):
    """Draw the same flat fills and Separator geometry used by the native UI."""
    image=Image.new('RGB',PANEL_SIZE);draw=ImageDraw.Draw(image,'RGBA')
    def rgba(colour):return tuple(int(colour[index:index+2],16) for index in (2,4,6,0))
    def line(colour,start,end,width=1):
        x0,y0=start;x1,y1=end
        if x0!=x1 and y0!=y1:raise ValueError('Native panel Separator lines must be horizontal or vertical')
        for stroke in range(max(1,int(width))):
            offset=stroke-(max(1,int(width))-1)//2
            box=(min(x0,x1),y0+offset,max(x0,x1),y0+offset) if y0==y1 else (x0+offset,min(y0,y1),x0+offset,max(y0,y1))
            draw.rectangle(box,fill=rgba(colour))
    for record in _base_shapes()+list(records):
        if record['kind']=='rectangle':
            if record['fill']:draw.rectangle(record['xy'],fill=rgba(record['fill']))
            if record['outline']:
                x0,y0,x1,y1=record['xy']
                for inset in range(max(0,int(record['width']))):
                    left,right=x0+inset,x1-inset;top,bottom=y0+inset,y1-inset
                    if left>right or top>bottom:break
                    for start,end in [((left,top),(right,top)),((left,bottom),(right,bottom)),((left,top),(left,bottom)),((right,top),(right,bottom))]:
                        line(record['outline'],start,end)
        elif record['kind']=='line':
            for start,end in zip(record['points'],record['points'][1:]):line(record['colour'],start,end,record['width'])
        else:raise ValueError('Unsupported native panel shape: '+record['kind'])
    return image


def render_text(image,records,font):
    """Replay fixed captions with their original PIL anchors for previews."""
    draw=ImageDraw.Draw(image)
    for record in records:
        fill=record['fill']
        if isinstance(fill,list):fill=tuple(fill)
        draw.text(tuple(record['xy']),record['text'],fill=fill,
                  font=font(record['font_size'],record['bold']),anchor=record['anchor'])


def save_panel(image,records,out,background,font,native_shapes=None):
    """Save the gallery preview; captured shapes need no native bitmap."""
    if image.size!=PANEL_SIZE:raise ValueError('Virion panels must be 1280 x 628')
    background=Path(background)
    if background.name!=str(background) or background.suffix.lower()!='.png':
        raise ValueError('Panel background must be a PNG filename')
    out=Path(out);native_background=''
    if native_shapes is None:
        native_background=background.stem+'-static.png'
        image.resize(BITMAP_SIZE,Image.Resampling.LANCZOS).save(out/native_background)
    preview=image.copy() if native_shapes is None else render_native_panel(native_shapes)
    render_text(preview,records,font);preview.save(out/background)
    metadata=dict(background=background.name,native_background=native_background,
                  static_text=copy.deepcopy(records))
    if native_shapes is not None:metadata['static_shapes']=copy.deepcopy(native_shapes)
    return metadata


def label_geometry(record):
    """Keep the recorded ink anchor while allowing room for native font metrics."""
    left,top,right,bottom=record['ink_bbox']
    width=max(1,math.ceil((right-left)*1.2+4))
    height=max(1,math.ceil(max(record['font_size']*1.5,bottom-top+4)))
    horizontal=(record['anchor'] or 'la')[0]
    if horizontal=='m':x=(left+right-width)/2;justify='horizontallyCentred'
    elif horizontal=='r':x=right-width;justify='right'
    else:x=left;justify='left'
    y=(top+bottom-height)/2
    return (x,y,width,height),justify+' verticallyCentred'


def native_shape_components(ui,records,definitions,prefix='Native panel shape'):
    """Convert Virion's flat panel fills/borders/grids without any PNGs."""
    def get(obj,key):return next(value for name,value in obj if name==key)
    known={get(definition,'key') for definition in definitions}
    result=[]
    def fill(colour,box):
        if not colour or colour.startswith('00'):return
        key='VirionPanelFill'+colour
        if key not in known:
            definitions.append(ui.obj(('key',key),('value',ui.component_definition([],[],colour,ignore_mouse=True))))
            known.add(key)
        x0,y0,x1,y1=box
        result.append(ui.entry(f'{prefix} {len(result)}',key,ui.obj(('version',1),('handleName','Data')),
            f'{x0:g} {y0:g} {x1-x0+1:g} {y1-y0+1:g}','No','Show','Always',remap=[('Data','Parameter 0')]))
    def line(colour,start,end,width=1):
        x0,y0=start;x1,y1=end
        if x0!=x1 and y0!=y1:raise ValueError('Native panel Separator lines must be horizontal or vertical')
        horizontal=y0==y1
        for stroke in range(max(1,int(width))):
            offset=stroke-(max(1,int(width))-1)//2
            rect=(min(x0,x1),y0+offset,abs(x1-x0)+1,1) if horizontal else (x0+offset,min(y0,y1),1,abs(y1-y0)+1)
            result.append(ui.entry(f'{prefix} {len(result)}','Separator',
                ui.obj(('version',1),('colour',colour),('separatorType',1 if horizontal else 0)),
                ' '.join(f'{value:g}' for value in rect),'No','Show','Always'))
    for record in records:
        if record['kind']=='rectangle':
            fill(record['fill'],record['xy'])
            if record['outline']:
                x0,y0,x1,y1=record['xy']
                for inset in range(max(0,int(record['width']))):
                    left,right=x0+inset,x1-inset;top,bottom=y0+inset,y1-inset
                    if left>right or top>bottom:break
                    for start,end in [((left,top),(right,top)),((left,bottom),(right,bottom)),((left,top),(left,bottom)),((right,top),(right,bottom))]:
                        line(record['outline'],start,end)
        elif record['kind']=='line':
            for start,end in zip(record['points'],record['points'][1:]):line(record['colour'],start,end,record['width'])
        else:raise ValueError('Unsupported native panel shape: '+record['kind'])
    return result


def native_components(ui,panel_metadata,definitions=None):
    """Return native panel shapes and fixed Labels below live controls."""
    if 'static_shapes' in panel_metadata:
        if definitions is None:raise ValueError('Native panel shapes require the shared definitions list')
        result=native_shape_components(ui,_base_shapes()+panel_metadata['static_shapes'],definitions)
        component=next(value for key,value in result[0] if key=='componentData')
        for index,(key,_) in enumerate(component):
            if key=='name':component[index]=(key,'Native panel background');break
    else:
        result=[ui.entry('Native panel background','Image',
            ui.obj(('version',2),('imageType','Regular'),('colour','0'),
                   ('image',panel_metadata['native_background'])),
            '0 0 1280 628','No','Show','Always')]
    def get(obj,key):return next(value for name,value in obj if name==key)
    def put(obj,key,value):
        for index,(name,_) in enumerate(obj):
            if name==key:obj[index]=(name,value);return
        obj.append((key,value))
    for index,record in enumerate(panel_metadata['static_text']):
        rect,justification=label_geometry(record)
        data=ui.label_data('Text',record['colour'],record['font_size'],justification,text=record['text'])
        put(data,'handleName',STATIC_TEXT_HANDLE)
        put(get(get(data,'textStyle'),'font'),'style','Bold' if record['bold'] else 'Regular')
        result.append(ui.entry(f'Static panel text {index}: '+record['text'],'Label',data,
            ' '.join(f'{value:g}' for value in rect),'No','Show','Always'))
    return result
