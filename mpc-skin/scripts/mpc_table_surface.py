"""Perspective overview of every frame in the bundled wavetable resource."""
import math
import struct
from PIL import Image, ImageDraw

WIDTH, HEIGHT = 584, 272


def read_tables(path):
    if not path.exists():return []
    data=path.read_bytes()
    if data[:8]!=b'VirionWT' or len(data)<20:raise ValueError('Invalid wavetable preview resource')
    version,size,count=struct.unpack_from('<III',data,8)
    if version!=1 or count!=100 or not 64<=size<=4096:raise ValueError('Unsupported wavetable preview resource')
    offset=20;tables=[]
    for identity in range(count):
        index,frames=struct.unpack_from('<HH',data,offset);offset+=4
        if index!=identity or not 1<=frames<=128:raise ValueError('Invalid wavetable preview frames')
        table=[]
        for _ in range(frames):
            wave=struct.unpack_from(f'<{size}f',data,offset);offset+=size*4
            if not all(math.isfinite(v) for v in wave):raise ValueError('Non-finite wavetable preview')
            table.append(wave)
        tables.append(table)
    if offset!=len(data):raise ValueError('Trailing wavetable preview data')
    return tables


def surface(table,font):
    scale=3;im=Image.new('RGB',(WIDTH*scale,HEIGHT*scale),'#101317');d=ImageDraw.Draw(im)
    def line(points,fill,width=1):d.line([(round(x*scale),round(y*scale)) for x,y in points],fill=fill,width=max(1,round(width*scale)))
    def project(phase,depth,value=0):
        return (40+94*(1-depth)+phase*(416+96*depth),30+150*depth+18*phase-value*16)
    # A floor and receding phase guides provide an unambiguous vanishing direction.
    for phase in (0,.25,.5,.75,1):line([project(phase,0),project(phase,1)],'#25313b',.6)
    for depth in (0,.25,.5,.75,1):line([project(0,depth),project(1,depth)],'#25313b',.6)
    for frame,wave in enumerate(table):
        depth=frame/max(1,len(table)-1);peak=max(1e-6,max(abs(v) for v in wave))
        points=[]
        for point in range(513):
            phase=point/512;sample_phase=(phase*2)%1;position=sample_phase*len(wave)
            first=int(position)%len(wave);fraction=position-math.floor(position)
            sample=(wave[first]*(1-fraction)+wave[(first+1)%len(wave)]*fraction)/peak
            points.append(project(phase,depth,sample))
        # Thin, depth-shaded contours retain every actual frame, including short tables.
        intensity=round(120+88*depth);line(points,(intensity-14,intensity,intensity+10),.9)
    line([(36,207),(552,207)],'#3c2930',.7)
    line([(36,232),(552,232)],'#362029',.6)
    small=im.resize((WIDTH,HEIGHT),Image.Resampling.LANCZOS);d=ImageDraw.Draw(small)
    d.text((12,10),f'ALL {len(table)} FRAMES' if table else 'LOAD WAVETABLE LIBRARY',font=font(11),fill='#9caebc')
    d.text((12,256),'SELECTED WAVE  /  2 CYCLES',font=font(11),fill='#dc7888')
    return small


def assets(out,resource,font):
    tables=read_tables(resource)
    atlas=Image.new('RGB',(WIDTH,HEIGHT*100),'#101317')
    for identity in range(100):atlas.paste(surface(tables[identity] if tables else [],font),(0,identity*HEIGHT))
    atlas.save(out/'table-perspective.png')
