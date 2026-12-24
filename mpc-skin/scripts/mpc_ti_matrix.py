"""Six slots in the native matrix layout, with views of both saved route formats."""

from mpc_extra_panels import EDGE, MUTED, PANEL, WHITE


def build(c):
    if c.page['kind'] != 'tiMatrix':
        return False

    ui = c.ui
    view = f'Parameter {c.byid["ui.matrix.native"]}'

    def gate(index, enabled):
        return f'IndexedEnabling/{int(enabled)}/2/Parameter {index}'

    def matrix_link(row, field):
        return c.byid[f'ui.matrix.qlink{(3-row)*4+field}'] if row<4 else None

    def selector(identity, rect, native, link=None):
        index = c.byid[identity]
        _, _, width, height = rect
        key = f'MatrixSelector{index}'
        actions = [ui.action('Mouse Down', 'Show Overlay', 'Data', 'menu overlay'),
                   ui.action('Enter Pressed', 'Show Overlay', 'Data', 'menu overlay')]
        if link is not None:
            actions.insert(0,ui.action('Mouse Down','Q-Link',f'Parameter {link}'))
        c.define(key, [c.label('Selected option', None, f'8 0 {width-16} {height}',
                              17, 'fff4f3ef', 'Value')], actions)
        visible = f'IndexedEnabling/{int(native)}/2/{view}'
        conditions = [visible]
        available = None if native else c.byid[identity+'.available']
        if available is not None:
            conditions.append(gate(available, True))
        place(identity, key, rect, index, conditions)
        if available is not None:
            x, y, w, h = rect
            place(identity+' stored value', 'Label', (x+8,y,w-16,h),
                  c.byid[identity+'.label'], [visible, gate(available, False)], focus='No',
                  data=ui.label_data('Value', 'ffaeb0b7', 17, 'left verticallyCentred'))
        record(index, rect, 'modSelect', native)

    def rect_text(rect):
        return ' '.join(map(str, rect))

    def place(name, kind, rect, index, conditions, *, focus='Yes', data=None, link=None):
        remap=[('Data',f'Parameter {index}')]
        if link is not None:
            remap.append(('DepthQLink',f'Parameter {link}'))
        c.children.append(ui.entry(name, kind, data or ui.obj(('version',1),('handleName','Data')),
                                   rect_text(rect), focus, 'Hide', 'Always',
                                   remap=remap, invalidating=conditions))

    def record(index, rect, style, native):
        x,y,w,h = rect
        c.slots.append(dict(index=index,x=x,y=y,w=w,h=h,style=style,matrix_native=native))

    c.define('MatrixDepth', [
        ui.entry('Depth slider','Slider',
                 ui.obj(('version',2),('sliderType','ColourBar'),('direction','Horizontal'),
                        ('backgroundColour','ff18191d'),('outlineColour','ff62666e'),
                        ('valueColour','ffed2443'),('isBipolar',True),('handleName','Data')),
                 '3 29 94 14','No','Show','Always'),
        c.label('Depth value',None,'3 4 94 23',17,'fff4f3ef','Value',
                align='horizontallyCentred verticallyCentred')
    ], [ui.action('Mouse Down','Q-Link','DepthQLink'),*ui.control_actions('knob bipolar')[1:]])

    for bank,text in enumerate(('TI', 'NATIVE')):
        x=780+112*bank
        c.children.append(c.label(text,text,f'{x} 24 104 39',16,'fff4f3ef',
                                  align='horizontallyCentred verticallyCentred'))
        c.children.append(ui.entry(text,'Button',
            ui.button_data('choice-page-on.png','choice-page-off.png',bank,2),
            f'{x} 24 104 39','No','Show','Always',remap=[('Data',view)]))
    for link in range(16):
        c.mapping[f'Q-Link {link+1}']=c.byid[f'ui.matrix.qlink{link}']
    c.draw.text((76,93),'SOURCE',font=c.font(17,True),fill=MUTED)
    for leg in range(3):
        x=266+330*leg
        c.draw.text((x,93),f'DESTINATION {leg+1}',font=c.font(17,True),fill=MUTED)
        c.draw.text((x+217,93),'AMOUNT',font=c.font(17,True),fill=MUTED)
    for row in range(6):
        y=125+76*row
        c.draw.rectangle((24,y-5,1256,y+57),fill=PANEL)
        c.draw.text((35,y+16),str(row+1),font=c.font(23,True),fill=WHITE)
        source_rect=(68,y,180,52)
        for native in (False,True):
            prefix=f'matrix{row}' if native else f'ui.tiMatrix.{row}'
            selector(prefix+'.source', source_rect, native, matrix_link(row,0))
        for leg in range(3):
            x=266+330*leg
            destination_rect=(x,y,208,52)
            amount_rect=(x+218,y,100,52)
            for native in (False,True):
                prefix=f'matrix{row}.target{leg}.' if native else f'ui.tiMatrix.{row}.'
                destination=prefix+('destination' if native else f'dest{leg}')
                amount=prefix+('amount' if native else f'amount{leg}')
                selector(destination,destination_rect,native)
                index=c.byid[amount]
                visible=f'IndexedEnabling/{int(native)}/2/{view}'
                conditions=[visible]
                if not native:
                    conditions.append(gate(c.byid[destination+'.available'],True))
                link=matrix_link(row,leg+1)
                place(amount,'MatrixDepth',amount_rect,index,conditions,link=index if link is None else link)
                if not native:
                    place(amount+' stored value','Label',amount_rect,index,
                          [visible,gate(c.byid[destination+'.available'],False)],focus='No',
                          data=ui.label_data('Value','ffaeb0b7',17,'horizontallyCentred verticallyCentred'))
                record(index,amount_rect,'modDepth',native)
    return True


def render(c):
    native=c.params[c.byid['ui.matrix.native']]['default']>=.5
    for bank,text in enumerate(('TI','NATIVE')):
        x=780+112*bank
        c.draw.rounded_rectangle((x,24,x+104,63),radius=5,fill=PANEL,
                                 outline='#ed2443' if bank==native else EDGE)
        c.draw.text((x+52,43),text,font=c.font(16),fill=WHITE,anchor='mm')
    for slot in c.page['slots']:
        if slot['matrix_native']!=native:
            continue
        x,y,w,h=(slot[field] for field in ('x','y','w','h'))
        value=c.value(c.params[slot['index']])
        if slot['style']=='modSelect':
            c.draw.text((x+8,y+h/2),value,font=c.font(17),fill=WHITE,anchor='lm')
        else:
            parameter=c.params[slot['index']]
            c.draw.text((x+w/2,y+13),value,font=c.font(17),fill=WHITE,anchor='mm')
            left,right=x+3,x+w-3
            middle=(left+right)//2
            position=left+round((right-left)*max(0,min(1,c.norm(parameter))))
            c.draw.rectangle((left,y+29,right,y+43),outline=EDGE)
            if position!=middle:
                c.draw.rectangle((min(position,middle),y+31,max(position,middle),y+41),fill='#ed2443')
