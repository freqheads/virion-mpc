"""Native-size artwork for the brushed black/red Virion mockup theme."""
import math
from functools import lru_cache
from PIL import Image, ImageDraw


PANEL_OUTLINE = "#515966"


def gradient(size, top, bottom):
    w,h=size
    a=tuple(int(top[i:i+2],16) for i in (1,3,5))
    b=tuple(int(bottom[i:i+2],16) for i in (1,3,5))
    strip=Image.new('RGB',(1,h))
    strip.putdata([tuple(round(a[k]+(b[k]-a[k])*y/max(1,h-1)) for k in range(3)) for y in range(h)])
    return strip.resize((w,h))


class PanelDraw:
    """Draw real panel artwork; widgets remain native TUI components."""
    def __init__(self,image,native_text=None,native_shapes=None):
        self.image=image
        self.draw=ImageDraw.Draw(image)
        self.native_text=native_text
        self.native_shapes=native_shapes
    def __getattr__(self,name):return getattr(self.draw,name)
    def _native_colour(self,fill):
        swatch=Image.new(self.image.mode,(1,1));ImageDraw.Draw(swatch).point((0,0),fill=fill)
        red,green,blue,alpha=swatch.convert('RGBA').getpixel((0,0))
        return f'{alpha:02x}{red:02x}{green:02x}{blue:02x}'
    def text(self,xy,text,*args,**kwargs):
        if self.native_text is None:
            return self.draw.text(xy,text,*args,**kwargs)
        options=dict(kwargs)
        if len(args)>3:raise ValueError('Native panel text accepts fill, font and anchor only')
        for key,value in zip(('fill','font','anchor'),args):
            if key in options:raise TypeError('Multiple values for '+key)
            options[key]=value
        unsupported=set(options)-{'fill','font','anchor'}
        if unsupported:raise ValueError('Unsupported native panel text options: '+', '.join(sorted(unsupported)))
        if not isinstance(text,str) or '\n' in text:
            raise ValueError('Native panel captions must be fixed, single-line strings')
        if not text:return
        font=options.get('font')
        if font is None:raise ValueError('Native panel text requires an explicit font')
        fill=options.get('fill');anchor=options.get('anchor')
        # Record ink geometry using the original PIL font/anchor before the
        # smaller panel bitmap is produced. Native labels stay at full scale.
        bbox=self.draw.textbbox(xy,text,font=font,anchor=anchor)
        style=font.getname()[1] if hasattr(font,'getname') else ''
        self.native_text.append(dict(text=text,xy=list(xy),anchor=anchor,
            fill=list(fill) if isinstance(fill,tuple) else fill,
            colour=self._native_colour(fill),
            font_size=int(getattr(font,'size',10)),bold='bold' in style.lower(),
            ink_bbox=list(bbox)))
    def _capture_rectangle(self,xy,fill,outline,width,radius=0):
        if self.native_shapes is None:return
        box=[coordinate for point in xy for coordinate in point] if len(xy)==2 and isinstance(xy[0],(list,tuple)) else list(xy)
        self.native_shapes.append(dict(kind='rectangle',xy=box,
            fill=self._native_colour(fill) if fill is not None else None,
            outline=self._native_colour(outline) if outline is not None else None,
            width=width,radius=radius))
    def rectangle(self,xy,fill=None,outline=None,width=1):
        self._capture_rectangle(xy,fill,outline,width)
        return self.draw.rectangle(xy,fill=fill,outline=outline,width=width)
    def line(self,xy,fill=None,width=0,joint=None):
        if self.native_shapes is not None:
            points=[list(point) for point in xy] if xy and isinstance(xy[0],(list,tuple)) else [list(xy[index:index+2]) for index in range(0,len(xy),2)]
            if any(a[0]!=b[0] and a[1]!=b[1] for a,b in zip(points,points[1:])):
                raise ValueError('Native panel Separator lines must be horizontal or vertical')
            self.native_shapes.append(dict(kind='line',points=points,colour=self._native_colour(fill),width=max(1,width)))
        return self.draw.line(xy,fill=fill,width=width,joint=joint)
    def panel(self, xy, *, radius=7, fill='#212225', outline=PANEL_OUTLINE):
        """Use the OSC frame for a structural panel at its existing bounds."""
        return self.rounded_rectangle(xy, radius=radius, fill=fill, outline=outline)

    def rounded_rectangle(self,xy,radius=0,fill=None,outline=None,width=1,**kwargs):
        self._capture_rectangle(xy,fill,outline,width,radius)
        if fill not in ('#212225','#18191d','#16171a'):
            return self.draw.rounded_rectangle(xy,radius,fill,outline,width,**kwargs)
        x0,y0,x1,y1=map(round,xy);w=x1-x0+1;h=y1-y0+1
        recessed=fill!='#212225'
        mask=Image.new('L',(w,h));ImageDraw.Draw(mask).rounded_rectangle((0,0,w-1,h-1),radius,fill=255)
        art=gradient((w,h),'#101112' if recessed else '#353638','#1b1c1e' if recessed else '#1c1d1f')
        self.image.paste(art,(x0,y0),mask)
        self.draw.rounded_rectangle(xy,radius,outline='#08090a',width=2)
        self.draw.rounded_rectangle((x0+1,y0+1,x1-1,y1-1),max(0,radius-1),outline='#555658' if not recessed else '#48494b',width=1)
        if not recessed:self.draw.line((x0+radius+1,y0+2,x1-radius-1,y0+2),fill='#696a6b')


def surface():
    im=gradient((1280,628),'#171819','#08090a')
    d=ImageDraw.Draw(im)
    im.paste(gradient((1280,72),'#303133','#161719'),(0,0))
    d.line((16,72,1264,72),fill='#606164')
    return im


@lru_cache(maxsize=8)
def _knob_base(size):
    """Stationary lighting and machining, shared by every animation frame."""
    scale=3;n=size*scale
    im=Image.new('RGBA',(n,n));d=ImageDraw.Draw(im)
    cx=n*.5;cy=n*.48
    d.ellipse((n*.075,n*.105,n*.96,n*.985),fill=(0,0,0,165))
    d.ellipse((n*.045,n*.025,n*.955,n*.935),fill='#08090a')
    # A polished chassis surrounds a black knurled skirt. The fixed highlights
    # are lighting, so they do not rotate or shimmer when the value changes.
    ring=Image.new('RGBA',(n,n));pixels=ring.load()
    for y in range(n):
        for x in range(n):
            dx=(x-cx)/n;dy=(y-cy)/n;r=math.hypot(dx,dy)
            if .347<=r<=.444:
                angle=math.atan2(dy,dx)
                light=.5+.5*math.cos(angle+2.25)
                bevel=math.exp(-((r-.437)/.005)**2)*100
                value=round(29+45*light+bevel*(.35+.65*light))
                pixels[x,y]=(value,value+1,min(255,value+3),255)
    im.alpha_composite(ring);d=ImageDraw.Draw(im)
    d.ellipse((cx-n*.383,cy-n*.383,cx+n*.383,cy+n*.383),fill='#111315')
    for degree in range(0,360,5):
        angle=math.radians(degree)
        bright=round(43+29*(.5+.5*math.cos(angle+2.25)))
        d.line([(cx+math.cos(angle)*n*r,cy+math.sin(angle)*n*r) for r in (.356,.377)],fill=(bright,bright+1,bright+3),width=max(1,scale))
    d.ellipse((cx-n*.348,cy-n*.348,cx+n*.348,cy+n*.348),fill='#060708')
    d.ellipse((cx-n*.335,cy-n*.335,cx+n*.335,cy+n*.335),fill='#dfe2e4')
    d.arc((cx-n*.334,cy-n*.334,cx+n*.334,cy+n*.334),25,160,fill='#686c70',width=scale)
    # Spun aluminium: broad conical reflections over fine concentric tooling
    # and low-contrast, deterministic lateral brushing. No random texture is
    # regenerated per frame, including at the smallest 48-pixel control size.
    face=Image.new('RGBA',(n,n));pixels=face.load();radius=.321
    for y in range(n):
        for x in range(n):
            dx=(x-cx)/n;dy=(y-cy)/n;r=math.hypot(dx,dy)
            if r<=radius:
                angle=math.atan2(dy,dx)
                reflection=39*math.cos(2*(angle+.62))+13*math.cos(angle+2.2)
                radial=8*(1-r/radius)
                machining=5.0*math.sin(r*n*1.05)+2.0*math.sin(r*n*2.15)
                brush=1.7*math.sin(y*.95+x*.03)+.8*math.sin(y*2.1+x*.07)
                edge=-24*math.exp(-((r-(radius-.002))/.008)**2)
                value=max(0,min(255,round(153+reflection+radial+machining+brush+edge)))
                pixels[x,y]=(value,min(255,value+2),min(255,value+5),255)
    im.alpha_composite(face)
    return im


def knob(size,bipolar,frame):
    scale=3;n=size*scale
    im=_knob_base(size).copy();d=ImageDraw.Draw(im)
    frame=max(0,min(126,frame));angle=135+270*frame/126
    arc=(n*.086,n*.066,n*.914,n*.894)
    d.arc(arc,135,405,fill='#131518',width=max(2,round(n*.038)))
    # Small engraved scale marks stay readable beside the illuminated ring.
    for tick in range(13):
        a=math.radians(135+tick*22.5)
        colour='#c6c9cc' if tick in (0,6,12) else '#717579'
        d.line([(n*.5+math.cos(a)*n*r,n*.48+math.sin(a)*n*r) for r in (.453,.472)],fill=colour,width=max(1,scale//2))
    start=270 if bipolar else 135
    if abs(start-angle)>.1:
        d.arc(arc,min(start,angle),max(start,angle),fill='#ff2b46',width=max(2,round(n*.038)))
        d.arc((n*.084,n*.064,n*.916,n*.896),min(start,angle),max(start,angle),fill='#ff7b8c',width=max(1,scale//2))
    a=math.radians(angle);cx=n*.5;cy=n*.48
    points=[(cx+math.cos(a)*n*r,cy+math.sin(a)*n*r) for r in (.208,.293)]
    d.line(points,fill='#292c30',width=max(3,round(n*.045)))
    d.line(points,fill='#ff304b',width=max(2,round(n*.024)))
    d.line(points,fill='#ffb7c0',width=max(1,scale//2))
    return im.resize((size,size),Image.Resampling.LANCZOS)


@lru_cache(maxsize=8)
def _fader_base(width):
    scale=3;w=width*scale;h=40*scale
    im=Image.new('RGBA',(w,h));d=ImageDraw.Draw(im)
    d.rounded_rectangle((0,0,w-1,h-1),radius=6*scale,fill='#101214',outline='#494d51',width=scale)
    d.line((8*scale,scale,w-8*scale,scale),fill='#72767a',width=scale)
    d.rounded_rectangle((12*scale,16*scale,w-12*scale,25*scale),radius=4*scale,fill='#030405',outline='#5d6165',width=scale)
    d.line((14*scale,19*scale,w-14*scale,19*scale),fill='#202328',width=2*scale)
    for tick in range(9):
        x=round((14+(width-28)*tick/8)*scale)
        d.line((x,10*scale,x,13*scale),fill='#777c81',width=scale)
        d.line((x,28*scale,x,30*scale),fill='#41464a',width=scale)
    return im


@lru_cache(maxsize=1)
def _fader_thumb():
    scale=3;w=28*scale;h=32*scale
    im=Image.new('RGBA',(w,h));d=ImageDraw.Draw(im)
    d.rounded_rectangle((scale,2*scale,w-1,h-1),radius=5*scale,fill=(0,0,0,200))
    d.rounded_rectangle((0,0,w-2*scale,h-3*scale),radius=4*scale,fill='#d9dfe4',outline='#060708',width=scale)
    mask=Image.new('L',(w,h));ImageDraw.Draw(mask).rounded_rectangle((2*scale,2*scale,w-4*scale,h-5*scale),radius=2*scale,fill=255)
    metal=Image.new('RGBA',(w,h));px=metal.load()
    for y in range(h):
        t=y/max(1,h-1)
        for x in range(w):
            value=round(151+65*math.exp(-((t-.12)/.13)**2)-48*math.exp(-((t-.53)/.18)**2)+43*math.exp(-((t-.84)/.15)**2)+3*math.sin(y*3.1+x*.05))
            value=max(0,min(255,value));px[x,y]=(value,min(255,value+2),min(255,value+5),255)
    im.paste(metal,(0,0),mask);d=ImageDraw.Draw(im)
    d.line((4*scale,scale,w-6*scale,scale),fill='#ffffff',width=scale)
    for x in (10,14,18):
        d.line((x*scale,9*scale,x*scale,22*scale),fill='#646a70',width=scale)
        d.line(((x+1)*scale,9*scale,(x+1)*scale,22*scale),fill='#d8dde1',width=scale)
    return im


def fader(width,frame):
    """A horizontal recessed rail and a machined, brushed-metal slider cap."""
    scale=3;im=_fader_base(width).copy();d=ImageDraw.Draw(im)
    center=(14+(width-28)*max(0,min(126,frame))/126)*scale
    d.line((14*scale,20*scale,round(center),20*scale),fill='#ed2443',width=3*scale)
    im.alpha_composite(_fader_thumb(),(round(center-14*scale),4*scale))
    return im.resize((width,40),Image.Resampling.LANCZOS)


def title(p):
    key=p['id']
    names={'pulseWidth':'PULSE WIDTH','pulseWidth2':'PULSE WIDTH','detuneCents':'OSC 2 DETUNE',
           'oscillator3DetuneCents':'OSC 3 DETUNE','oscillator3Level':'LEVEL','cutoffHz':'CUTOFF',
           'cutoff2Hz':'CUTOFF','resonanceQ':'RES','resonance2Q':'RES'}
    if key in names:return names[key]
    if key.startswith('oscillator') and key.endswith('Semitones'):return 'SEMITONE'
    if key.startswith('wavetable'):return 'TABLE' if key.endswith('.id') else 'POSITION' if key.endswith('.position') else 'INTERPOLATE'
    if key.startswith('classic'):return 'CLASSIC WAVE' if key.endswith('.id') else 'SHAPE'
    if key.startswith('lfo'):return {'rateHz':'RATE','tempoSync':'SYNC','beatsPerCycle':'CYCLE','waveform':'WAVE'}[key.split('.')[-1]]
    return p['name'].upper()




def switch_art(size,on):
    w,h=size
    art=gradient(size,'#ed1e39' if on else '#434547','#990c24' if on else '#26282a').convert('RGBA')
    mask=Image.new('L',size);d=ImageDraw.Draw(mask);d.rounded_rectangle((0,0,w-1,h-1),5,fill=255)
    art.putalpha(mask);d=ImageDraw.Draw(art)
    d.rounded_rectangle((0,0,w-1,h-1),5,outline='#ff5368' if on else '#6a6b6c')
    d.line((6,1,w-7,1),fill='#ff8996' if on else '#858688')
    return art


def dropdown_art(size):
    """The OSC selector's recessed metal face, shared by every dropdown."""
    art=switch_art(size,False)
    grain=Image.new('RGBA',size);d=ImageDraw.Draw(grain)
    for y in range(3,size[1]-3,3):
        d.line((3,y,size[0]-4,y),fill=(218,222,226,5))
    return Image.alpha_composite(art,grain)


def effect_icon(draw,title,x,y):
    """Small algorithm symbols, rather than simulated audio meters."""
    if title in ('DRIVE','CHORUS'):
        for offset in ([0,9] if title=='CHORUS' else [0]):
            points=[]
            for i in range(70):
                phase=i/69*math.pi*3
                v=math.sin(phase+offset*.1) if title=='CHORUS' else math.tanh(2.5*math.sin(phase))*.8
                points.append((x+i,y+12+v*8+offset*.3))
            draw.line(points,fill='#ff344c' if offset==0 else '#8f9395',width=2)
    elif title=='DELAY':
        for i in range(8):
            h=round(20*(.78**i));draw.line((x+i*9,y+24-h,x+i*9,y+24),fill='#ff344c',width=3)
    else:
        for i in range(4):draw.arc((x+i*8,y+i*4,x+70-i*8,y+40-i*4),195,345,fill='#a5a7a9',width=2)
