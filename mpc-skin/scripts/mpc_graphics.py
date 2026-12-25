"""Stable graph parameter IDs and scalar bindings for native MPC curves."""
from PIL import Image, ImageDraw

LEVELS=64
FRAMES=LEVELS*LEVELS
PRIMARY_COUNT=7*96
TABLE_LAYERS=5
TABLE_REAR_SEGMENTS=32
TABLE_FRONT_SEGMENTS=64
TABLE_COUNT=3*(TABLE_LAYERS*TABLE_REAR_SEGMENTS+TABLE_FRONT_SEGMENTS)
FILTER_POINTS=288
NATIVE_FILTER_DENSE_START=264
NATIVE_FILTER_POINTS=(*range(0,NATIVE_FILTER_DENSE_START,2),*range(NATIVE_FILTER_DENSE_START,FILTER_POINTS+1))
NATIVE_FILTER_PREVIEW_PARAMETER_POINTS=tuple(range(0,FILTER_POINTS+1,6))
NATIVE_FILTER_PREVIEW_FINE_START=216
NATIVE_FILTER_PREVIEW_POINTS=(*range(0,NATIVE_FILTER_PREVIEW_FINE_START,12),
                              *range(NATIVE_FILTER_PREVIEW_FINE_START,FILTER_POINTS+1,6))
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
NATIVE_MPC_PARAMETER_LIMIT=4096
NATIVE_TABLE_LAYERS=9
NATIVE_TABLE_POINTS=25
NATIVE_TABLE_REFERENCE_LAYERS=17
NATIVE_TABLE_FOCUS_LAYOUTS=9
NATIVE_TABLE_REFERENCE_POINTS=7


def key(bank,kind,channel,point,layer=None):
    if kind=='table':return f'visual.table.{bank}.{channel}.{layer}.{point}'
    return f'visual.{kind}.{channel}.{point}' if bank==0 else f'visual.segment.1.{kind}.{channel}.{point}'


def overview_key(bank,channel,point):
    # Native scalar levels are independent of pixel geometry. The overview and
    # individual editor therefore share the existing bank-zero source values.
    return key(0,'wave',channel,point)


def end_key(kind,channel):
    if kind not in ('wave','filter','lfo'):
        raise ValueError('No scalar curve endpoint for '+kind)
    return f'visual.curve.{kind}.{channel}.end'


def native_filter_preview_key(bank,channel,point):
    return f'visual.filter.preview.{bank}.{channel}.{point}'


def native_table_key(osc,layer,point):
    # Revive the bank-zero table handles that became idle with the old atlas.
    index=layer*NATIVE_TABLE_POINTS+point
    rear=TABLE_LAYERS*TABLE_REAR_SEGMENTS
    if index<rear:
        legacy_layer,legacy_point=divmod(index,TABLE_REAR_SEGMENTS)
        return key(0,'table',osc,legacy_point,legacy_layer)
    if index<rear+TABLE_FRONT_SEGMENTS:
        return key(0,'table',osc,index-rear,TABLE_LAYERS)
    return f'visual.table.surface.{osc}.{layer}.{point}'


def native_table_available_key(osc):
    return f'visual.table.surface.{osc}.available'

def native_table_reference_key(osc,layer,point):
    # Pack the display-only references into the old reference bank.
    index=layer*NATIVE_TABLE_REFERENCE_POINTS+point
    storage_layer,storage_point=divmod(index,NATIVE_TABLE_POINTS)
    return native_table_key(osc,storage_layer,storage_point)

def native_table_focus_depth_key(osc):
    return native_table_reference_key(osc,NATIVE_TABLE_REFERENCE_LAYERS,0)


def native_table_single_key(osc):
    return f'visual.table.surface.{osc}.single'

def native_table_path_key(osc,overview):
    return f'visual.table.surface.{osc}.path.{"overview" if overview else "detail"}'


TIME_KEY='visual.curve.time'


def curve_points(kind):
    return FILTER_POINTS if kind=='filter' else 96


def filter_sample_points(native_tabs):
    return NATIVE_FILTER_POINTS if native_tabs else range(FILTER_POINTS+1)


def bank_keys(bank):
    keys=[key(bank,kind,channel,point) for kind,channels in [('wave',3),('filter',2),('lfo',2)] for channel in range(channels) for point in range(96)]
    keys += [key(bank,'table',channel,point,layer) for channel in range(3) for layer in range(TABLE_LAYERS+1) for point in range(TABLE_FRONT_SEGMENTS if layer==TABLE_LAYERS else TABLE_REAR_SEGMENTS)]
    keys += [key(bank,'filter',channel,point) for channel in range(2) for point in range(96,FILTER_POINTS)]
    assert len(keys)==VALUE_COUNT
    return keys


def native_mpc_parameter_aliases(parameters):
    """Map high native handles to retired graph slots the MPC can address."""
    retired=set(bank_keys(1))
    slots=[index for index,parameter in enumerate(parameters[:NATIVE_MPC_PARAMETER_LIMIT])
           if parameter['id'] in retired]
    high=range(NATIVE_MPC_PARAMETER_LIMIT,len(parameters))
    if len(high)>len(slots):
        raise ValueError('The native MPC parameter aliases exceed the retired graph slots')
    # Canonical IDs only append. Taking slots in schema order keeps existing
    # aliases stable while preserving every original parameter in chunks.
    return dict(zip(high,slots))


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
    # Native Envelope geometry consumes scalar y values. Curves need no PNGs.
    del out
