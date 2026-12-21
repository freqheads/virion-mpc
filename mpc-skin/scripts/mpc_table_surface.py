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


def surface(table,font,source_height=None,source_width=None):
    height=source_height or HEIGHT
    width=source_width if source_height and source_width else WIDTH
    horizontal_scale=width/WIDTH
    # Preserve the 224 px composition and give additional source height to the overview.
    source_extra=height-224 if source_height else 0
    scale=3;im=Image.new('RGB',(width*scale,height*scale),'#101317');d=ImageDraw.Draw(im)
    def line(points,fill,width=1):d.line([(round(x*horizontal_scale*scale),round(y*scale)) for x,y in points],fill=fill,width=max(1,round(width*scale)))
    def project(phase,depth,value=0):
        if source_height:
            # The source card reserves its own 48 px reference-wave band and
            # 24 px native drag hint. Every frame stays in the overview band.
            return (40+94*(1-depth)+phase*(416+96*depth),26+(70+source_extra)*depth+10*phase-value*12)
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
    if source_height:
        line([(12,120+source_extra),(572,120+source_extra)],'#33404b',.6)
        reference={776:(36,11),872:(52,12),1064:(52,15)}.get(width)
        if reference:
            left,step=reference
            line([(left/horizontal_scale,166+source_extra),((left+64*step)/horizontal_scale,166+source_extra)],'#3c2930',.7)
        else:line([(36,166+source_extra),(552,166+source_extra)],'#3c2930',.7)
        line([(12,194+source_extra),(572,194+source_extra)],'#362029',.6)
    else:
        line([(36,207),(552,207)],'#3c2930',.7)
        line([(36,232),(552,232)],'#362029',.6)
    small=im.resize((width,height),Image.Resampling.LANCZOS);d=ImageDraw.Draw(small)
    d.text((round(12*horizontal_scale),8 if source_height else 10),f'ALL {len(table)} FRAMES' if table else 'LOAD WAVETABLE LIBRARY',font=font(11),fill='#9caebc')
    d.text((round(12*horizontal_scale),124+source_extra if source_height else 256),'REFERENCE WAVE  /  2 CYCLES' if source_height else 'SELECTED WAVE  /  2 CYCLES',font=font(11),fill='#dc7888')
    return small


def assets(out,resource,font,source_height=None,source_width=None,source_widths=None):
    tables=read_tables(resource)
    atlas=Image.new('RGB',(WIDTH,HEIGHT*100),'#101317')
    for identity in range(100):atlas.paste(surface(tables[identity] if tables else [],font),(0,identity*HEIGHT))
    atlas.save(out/'table-perspective.png')
    if source_height:
        for width in source_widths if source_widths is not None else (source_width or WIDTH,):
            source=Image.new('RGB',(width,source_height*100),'#101317')
            for identity in range(100):
                source.paste(surface(tables[identity] if tables else [],font,source_height,width),
                             (0,identity*source_height))
            source.save(out/(f'table-source-{width}.png' if source_widths is not None else 'table-source.png'))
