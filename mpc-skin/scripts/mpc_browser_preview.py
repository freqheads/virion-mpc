"""Render the open native preset grid from actual plugin browser values."""
from PIL import Image,ImageDraw


def render(skins,out,params,actual,font):
    if not actual.get('program_names'):return None
    byid={p['id']:i for i,p in enumerate(params)}
    image=Image.open(out/'00-main-content.png').convert('RGBA');draw=ImageDraw.Draw(image)
    draw.rectangle((24,150,1255,587),fill='#141517')
    cell=Image.open(skins/'browser-cell.png').convert('RGBA')
    for row in range(21):
        line,col=divmod(row,3);x=24+416*col;y=150+52*line
        program=round(actual['values'][byid[f'browser.row.{row}']])-1
        if 0<=program<len(actual['program_names']):
            image.alpha_composite(cell,(x,y))
            draw.text((x+12,y+13),actual['program_names'][program],font=font(20),fill='#f4f3ef')
    draw.text((124,560),'PREVIOUS',font=font(20),fill='#f4f3ef',anchor='mm')
    draw.text((1156,560),'NEXT',font=font(20),fill='#f4f3ef',anchor='mm')
    draw.text((640,560),actual.get('browser_count',''),font=font(17),fill='#aeb0b7',anchor='mm')
    image.convert('RGB').save(out/'00-main-presets-content.png')
    screen=Image.open(out/'00-main-screen.png').convert('RGB');screen.paste(image.convert('RGB'),(0,110));screen.save(out/'00-main-presets-screen.png')
    return '00-main-presets-screen.png'
