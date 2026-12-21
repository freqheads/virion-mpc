"""Native-size artwork for the brushed black/red Virion mockup theme."""
import math
from PIL import Image, ImageDraw


def gradient(size, top, bottom):
    w,h=size
    a=tuple(int(top[i:i+2],16) for i in (1,3,5))
    b=tuple(int(bottom[i:i+2],16) for i in (1,3,5))
    strip=Image.new('RGB',(1,h))
    strip.putdata([tuple(round(a[k]+(b[k]-a[k])*y/max(1,h-1)) for k in range(3)) for y in range(h)])
    return strip.resize((w,h))


class PanelDraw:
    """Draw real panel artwork; widgets remain native TUI components."""
    def __init__(self,image):
        self.image=image
        self.draw=ImageDraw.Draw(image)
    def __getattr__(self,name):return getattr(self.draw,name)
    def rounded_rectangle(self,xy,radius=0,fill=None,outline=None,width=1,**kwargs):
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
    PanelDraw(im).rounded_rectangle((16,594,1264,625),radius=4,fill='#212225')
    return im


def knob(size,bipolar,frame):
    scale=3;n=size*scale
    im=Image.new('RGBA',(n,n));d=ImageDraw.Draw(im)
    # Recess, drop shadow and outer machined bezel.
    d.ellipse((n*.07,n*.09,n*.95,n*.97),fill='#080809')
    d.ellipse((n*.055,n*.04,n*.945,n*.93),fill='#171819')
    d.ellipse((n*.075,n*.055,n*.925,n*.905),fill='#626466')
    d.ellipse((n*.10,n*.08,n*.90,n*.88),fill='#292b2d')
    arc=(n*.092,n*.072,n*.908,n*.888)
    d.arc(arc,135,405,fill='#55575a',width=max(2,round(n*.072)))
    angle=135+270*frame/126;start=270 if bipolar else 135
    if abs(start-angle)>.1:d.arc(arc,min(start,angle),max(start,angle),fill='#ff263f',width=max(2,round(n*.074)))
    # The dial face is lit from the top left, like the reference mockup.
    face=gradient((n,n),'#414345','#17181a').convert('RGBA')
    mask=Image.new('L',(n,n));ImageDraw.Draw(mask).ellipse((n*.18,n*.16,n*.82,n*.80),fill=255)
    im.paste(face,(0,0),mask)
    d.arc((n*.18,n*.16,n*.82,n*.80),190,310,fill='#686a6b',width=max(1,scale))
    a=math.radians(angle);cx=n*.5;cy=n*.48
    inner=n*.23;outer=n*.35;half=n*.018
    points=[(cx+math.cos(a)*r+math.cos(a+math.pi/2)*off,cy+math.sin(a)*r+math.sin(a+math.pi/2)*off) for r,off in [(inner,-half),(outer,-half),(outer,half),(inner,half)]]
    d.polygon(points,fill='#ff344c')
    return im.resize((size,size),Image.Resampling.LANCZOS)


def title(p):
    key=p['id']
    names={'pulseWidth':'PULSE WIDTH','pulseWidth2':'PULSE WIDTH','detuneCents':'OSC 2 FINE',
           'oscillator3DetuneCents':'OSC 3 FINE','oscillator3Level':'LEVEL','cutoffHz':'CUTOFF',
           'cutoff2Hz':'CUTOFF','resonanceQ':'RESONANCE','resonance2Q':'RESONANCE'}
    if key in names:return names[key]
    if key.startswith('oscillator') and key.endswith('Semitones'):return 'COARSE'
    if key.startswith('wavetable'):return 'TABLE' if key.endswith('.id') else 'POSITION' if key.endswith('.position') else 'INTERPOLATE'
    if key.startswith('classic'):return 'CLASSIC WAVE' if key.endswith('.id') else 'SHAPE'
    if key.startswith('lfo'):return {'rateHz':'RATE','tempoSync':'SYNC','beatsPerCycle':'CYCLE','waveform':'WAVE'}[key.split('.')[-1]]
    return p['name'].upper()


MACRO_HINTS=['Filter cutoff','Filter resonance','LFO speed','Drive + distortion','Amp attack','Amp release','Delay + reverb','Stereo width']


def switch_art(size,on):
    w,h=size
    art=gradient(size,'#ed1e39' if on else '#434547','#990c24' if on else '#26282a').convert('RGBA')
    mask=Image.new('L',size);d=ImageDraw.Draw(mask);d.rounded_rectangle((0,0,w-1,h-1),5,fill=255)
    art.putalpha(mask);d=ImageDraw.Draw(art)
    d.rounded_rectangle((0,0,w-1,h-1),5,outline='#ff5368' if on else '#6a6b6c')
    d.line((6,1,w-7,1),fill='#ff8996' if on else '#858688')
    return art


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
