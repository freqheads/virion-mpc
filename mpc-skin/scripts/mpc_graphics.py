"""Shared parameter layout and connected-line artwork for native MPC graphs."""
from PIL import Image, ImageDraw

LEVELS=64
FRAMES=LEVELS*LEVELS
PRIMARY_COUNT=7*96
TABLE_LAYERS=5
TABLE_REAR_SEGMENTS=32
TABLE_FRONT_SEGMENTS=64
TABLE_COUNT=3*(TABLE_LAYERS*TABLE_REAR_SEGMENTS+TABLE_FRONT_SEGMENTS)
FILTER_POINTS=288
FILTER_LEVELS=128
FILTER_FRAMES=FILTER_LEVELS*FILTER_LEVELS
FILTER_BANDS=4
FILTER_BAND_HEIGHT=48
OVERVIEW_BANDS=2
OVERVIEW_BAND_HEIGHT=158
SOURCE_BANDS=2
SOURCE_BAND_HEIGHT=208
LEGACY_COUNT=PRIMARY_COUNT+TABLE_COUNT
VALUE_COUNT=LEGACY_COUNT+2*(FILTER_POINTS-96)
FILTER_DB_MIN=-60
FILTER_DB_MAX=42


def key(bank,kind,channel,point,layer=None):
    if kind=='table':return f'visual.table.{bank}.{channel}.{layer}.{point}'
    return f'visual.{kind}.{channel}.{point}' if bank==0 else f'visual.segment.1.{kind}.{channel}.{point}'


def bank_keys(bank):
    keys=[key(bank,kind,channel,point) for kind,channels in [('wave',3),('filter',2),('lfo',2)] for channel in range(channels) for point in range(96)]
    keys += [key(bank,'table',channel,point,layer) for channel in range(3) for layer in range(TABLE_LAYERS+1) for point in range(TABLE_FRONT_SEGMENTS if layer==TABLE_LAYERS else TABLE_REAR_SEGMENTS)]
    keys += [key(bank,'filter',channel,point) for channel in range(2) for point in range(96,FILTER_POINTS)]
    assert len(keys)==VALUE_COUNT
    return keys


def make_atlas(path,step,height,colour,bands=1):
    # One-pixel overlaps connect adjacent strips even at a
    # near-vertical slope. Both endpoints are encoded in a single frame index.
    if bands<1 or height%bands:raise ValueError('Atlas height must be divisible by its band count')
    scale=4;width=step+2
    band_height=height//bands
    strips=[Image.new('RGBA',(width,band_height*FRAMES)) for _ in range(bands)]
    for start in range(LEVELS):
        for end in range(LEVELS):
            tile=Image.new('RGBA',(width*scale,height*scale));d=ImageDraw.Draw(tile)
            y0=(2+(1-start/(LEVELS-1))*(height-5))*scale
            y1=(2+(1-end/(LEVELS-1))*(height-5))*scale
            points=[(scale,y0),((step+1)*scale,y1)]
            d.line(points,fill=colour,width=round(2.5*scale))
            tile=tile.resize((width,height),Image.Resampling.LANCZOS)
            frame=start*LEVELS+end
            for band,strip in enumerate(strips):
                strip.paste(tile.crop((0,band*band_height,width,(band+1)*band_height)),(0,frame*band_height))
    for band,strip in enumerate(strips):
        strip.save(path if bands==1 else path.with_name(f'{path.stem}-{band}{path.suffix}'))


def make_assets(out):
    for name,step,height,colour in [
        ('wave-line.png',4,112,'#ff304a'),('wave-wide.png',6,160,'#ff304a'),
        ('table-selected-wide.png',8,44,'#ff304a'),('filter-line-red.png',6,236,'#ff304a'),
        ('filter-line-grey.png',6,236,'#d5d8dc'),('lfo-line.png',6,192,'#ff304a'),
        ('table-line-grey.png',8,112,'#727c85'),('table-line-red.png',4,112,'#ff304a')]:
        make_atlas(out/name,step,height,colour)
    make_atlas(out/'wave-overview.png',4,OVERVIEW_BANDS*OVERVIEW_BAND_HEIGHT,'#ff304a',bands=OVERVIEW_BANDS)
    for step in (9,11):make_atlas(out/f'wave-source-{step}.png',step,SOURCE_BANDS*SOURCE_BAND_HEIGHT,'#ff304a',bands=SOURCE_BANDS)
    for step in (11,12,15):make_atlas(out/f'table-source-selected-{step}.png',step,48,'#ff304a')
    for tone,colour in [('red','#ff304a'),('grey','#d5d8dc')]:
        # Split the high-resolution strip vertically so every PNG remains below
        # libpng's dimension limit. All four bands use the same endpoint value.
        strips=[Image.new('RGBA',(4,FILTER_BAND_HEIGHT*FILTER_FRAMES)) for _ in range(FILTER_BANDS)]
        for start in range(FILTER_LEVELS):
            for end in range(FILTER_LEVELS):
                height=FILTER_BANDS*FILTER_BAND_HEIGHT
                tile=Image.new('RGBA',(16,height*4));d=ImageDraw.Draw(tile)
                y0=(2+(1-start/(FILTER_LEVELS-1))*(height-5))*4
                y1=(2+(1-end/(FILTER_LEVELS-1))*(height-5))*4
                d.line([(4,y0),(12,y1)],fill=colour,width=13)
                tile=tile.resize((4,height),Image.Resampling.LANCZOS)
                frame=start*FILTER_LEVELS+end
                for band,strip in enumerate(strips):strip.paste(tile.crop((0,band*FILTER_BAND_HEIGHT,4,(band+1)*FILTER_BAND_HEIGHT)),(0,frame*FILTER_BAND_HEIGHT))
        for band,strip in enumerate(strips):strip.save(out/f'filter-detail-{tone}-{band}.png')
