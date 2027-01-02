"""Settings-only Soft Knob names, live dials and TI destination selectors."""

from mpc_choice_panels import button_art
from mpc_picker_primitives import keyboard_button, keyboard_keys
import mpc_soft_destination_picker
import mpc_settings_view


NAME_BUTTON_FACE='soft-knob-name-button.png'


def assets(out):
    button_art((368,42),False).save(out/NAME_BUTTON_FACE)
    mpc_soft_destination_picker.assets(out)


def build(c):
    ui=c.ui
    command=f'Parameter {c.byid["ui.softKnob.nameCommand"]}'
    draft=f'Parameter {c.byid["ui.softKnob.nameDraft"]}'
    c.draw.text((42,361),'SOFT KNOBS',font=c.font(20,True),fill='#f4f3ef')
    for slot in range(3):
        left=24+416*slot;center=left+200
        c.draw.panel((left,386,left+400,624),radius=8)
        # The rename button already draws the field's outline.
        c.draw.rounded_rectangle((left+16,398,left+384,440),radius=5,fill='#141517')
        name_bounds=f'{left+16} 398 368 42'
        c.children.append(ui.entry(f'Soft Knob {slot+1} name','Label',
            ui.label_data('Value','fff4f3ef',26,'horizontallyCentred verticallyCentred'),
            name_bounds,'No','Show','Always',
            remap=[('Data',f'Parameter {c.byid[f"ui.softKnob.name{slot}"]}')]))
        c.children.append(keyboard_button(c,f'Rename Soft Knob {slot+1}',slot+1,name_bounds,
                                          command,NAME_BUTTON_FACE,focus='Yes'))
        dial=c.byid[f'ui.qlink.{8+slot}'];readout=c.byid[f'ui.qlink.{4+slot}']
        available=c.byid[f'ui.qlink.{12+slot}']
        key=f'SettingsSoftKnob{slot}'
        c.define(key,[ui.entry('Soft knob dial','Knob',ui.knob_filmstrip_data('knob-64-uni.png',127),
                               '0 0 64 64','No','Show','Always')],ui.control_actions('knob overlay'))
        c.children.append(ui.entry(f'Settings Soft Knob {slot+1}',key,
            ui.obj(('version',1),('handleName','Data')),f'{center-32} 450 64 64','Yes','Hide','Always',
            remap=[('Data',f'Parameter {dial}')],invalidating=[f'IndexedEnabling/1/2/Parameter {available}']))
        inactive=ui.entry(f'Inactive Settings Soft Knob {slot+1}','Knob',
            ui.knob_filmstrip_data('knob-64-uni.png',127),f'{center-32} 450 64 64','No','Show','Always',
            remap=[('Data','Fixed/displayRange 0 1 valueRange 0 1 fineIncrement 0.01 coarseIncrement 0.1 defaultValue 0 displayString \'0\' name \'Off\' value 0')],
            invalidating=[f'IndexedEnabling/0/2/Parameter {available}'])
        c.children.append(inactive)
        value=c.label(f'Settings Soft Knob {slot+1} value',None,f'{left+16} 518 368 28',22,
                      'fff4f3ef',kind='Value',align='horizontallyCentred verticallyCentred',
                      value_parameter=readout)
        c.children.append(value)
        destination=c.byid[f'tiModulation.softDestination{slot}']
        c.draw.rounded_rectangle((left+16,558,left+384,606),radius=5,fill='#141517',outline='#62666e')
        c.children.extend(mpc_soft_destination_picker.opener(c,slot,left,destination))
        c.mapping[f'Q-Link {slot+1}']=dial
    c.define('SoftKnobNameKeyboard',keyboard_keys(c,command,'SoftKnobNameKeyCaptions','Rename',
             'Local/2/softKnobNameSymbols',save_code=13),[])
    cancel_bounds='1026 10 194 60'
    c.define('SoftKnobRenameDialog',[
        c.label('Soft Knob rename title','RENAME SOFT KNOB','12 10 980 60',26,'fff4f3ef',
                align='left verticallyCentred'),
        ui.entry('Soft Knob name draft','Label',ui.label_data('Value','fff4f3ef',26,
                 'left verticallyCentred'),'12 75 1208 48','No','Show','Always',remap=[('Data',draft)]),
        c.label('Soft Knob rename cancel caption','CANCEL',cancel_bounds,22,'fff4f3ef',
                align='horizontallyCentred verticallyCentred'),
        keyboard_button(c,'Cancel Soft Knob rename',27,cancel_bounds,command,'preset-key-194-60.png'),
        mpc_settings_view.panel(c,'Soft Knob name keyboard','SoftKnobNameKeyboard','0 135 1232 390',1)],
        [],background='ff141517')
    return mpc_settings_view.panel(c,'Soft Knob rename dialog','SoftKnobRenameDialog','24 88 1232 540',1)


def render(c):
    for slot in range(3):
        left=24+416*slot;center=left+200
        snapshots=c.actual.get('soft_knobs',[])
        current=snapshots[slot] if slot<len(snapshots) else {}
        c.paste(c.image,NAME_BUTTON_FACE,left+16,398)
        c.draw.text((center,419),current.get('label',f'Soft Knob {slot+1}'),
                    font=c.font(26),fill='#f4f3ef',anchor='mm')
        c.paste(c.image,'knob-64-uni.png',center-32,450,
                current.get('normal',0) if current.get('available') else 0)
        c.draw.text((center,532),current.get('value',''),font=c.font(22),fill='#aeb0b7',anchor='mm')
        parameter=c.params[c.byid[f'tiModulation.softDestination{slot}']]
        code=round(parameter['default'])
        text=parameter['menuChoices'][code]
        c.draw.text((left+28,582),text,font=c.font(25),fill='#f4f3ef',anchor='lm')
