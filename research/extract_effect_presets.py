#!/usr/bin/env python3
"""Recover private TI2 reverb profiles and classic delay records from owned firmware."""
import argparse
import hashlib
import json
import re
from pathlib import Path
from dsp_lab.firmware import sign_extend

from inspect_firmware import chunks, unpack, dsp_stream
from reconstruct_dsp import reconstruct

REVERBS = ('Ambience', 'Small Room', 'Large Room', 'Hall')
REVERB_MODES = ('Off', 'Reverb', 'Feedback 1', 'Feedback 2')
DELAYS = ('Off', 'Simple Delay', 'Ping Pong 2:1', 'Ping Pong 4:3',
          'Ping Pong 4:1', 'Ping Pong 8:7', 'Pattern 1+1', 'Pattern 2+1',
          'Pattern 3+1', 'Pattern 4+1', 'Pattern 5+1', 'Pattern 2+3',
          'Pattern 2+5', 'Pattern 3+2', 'Pattern 3+3', 'Pattern 3+4',
          'Pattern 3+5', 'Pattern 4+3', 'Pattern 4+5', 'Pattern 5+2',
          'Pattern 5+3', 'Pattern 5+4', 'Pattern 5+5')
FAMILIES = ('Classic', 'Tape Clocked', 'Tape Free', 'Tape Doppler')

# Selector names are verified in the actual control image, including padding.
# Their presence is not proof of the corresponding DSP graph or a preset bank.
VARIANTS = {
    'chorus': (103, 0x68000, 0x6805e, ('Off','Classic','Vintage','Hyper Chorus','Air Chorus','Vibrato','Rotary Speaker')),
    'character': (282, 0x6805e, 0x680e8, ('Analog Boost','Vintage 1','Vintage 2','Vintage 3','Pad Opener','Lead Enhancer','Bass Enhancer','Stereo Widener','Speaker Cabinet')),
    'filter_bank': (275, 0x6813c, 0x68220, ('Off','Ring Modulator','Frequency Shifter','Vowel Filter','Comb Filter','1 Pole XFade','2 Pole XFade','4 Pole XFade','6 Pole XFade','LP VariSlope','HP VariSlope','BP VariSlope')),
    'distortion': (228, 0x520b4, 0x52247, ('Off','Light','Soft','Medium','Hard','Digital','Wave Shaper','Rectifier','Bit Reducer Old','Rate Reducer Old','Low Pass','High Pass','Wide','Soft Bounce','Hard Bounce','Sine Fold','Triangle Fold','Sawtooth Fold','Rate Reducer','Bit Reducer','Mint Overdrive','Curry Overdrive','Saffron Overdrive','Onion Overdrive','Pepper Overdrive','Chili Overdrive')),
    'phaser': (212, 0x6aa44, 0x6aa8a, ('1 Stage','2 Stages','3 Stages','4 Stages','5 Stages','6 Stages')),
    'tape_ratio': (268, 0x68114, 0x6813c, ('1/4','2/4','3/4','4/4','4/3','4/2','4/1')),
}

def variant_catalog(image):
    catalog={}
    for family,(parameter,start,end,labels) in VARIANTS.items():
        entries=[]
        for raw,label in enumerate(labels):
            match=re.search(rb'(?<![A-Za-z])'+re.escape(label.encode())+rb' *\x00',image[start:end])
            require(match is not None,'Missing '+family+' selector label: '+label)
            entries.append(dict(raw=raw,name=label,label_offset=start+match.start()))
        catalog[family]=dict(parameter=parameter,entries=entries,
            data_scope='firmware labels verified; DSP topology and any additional preset bank not recovered')
    return catalog


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def signed(value):
    return sign_extend(value, 24)


def delay_index(raw):
    return raw if raw < 2 else raw + 3 if raw <= 22 else 1


def find_labels(image, labels, first):
    start = image.find(first.encode() + b'\0')
    require(start >= 0, 'Missing effect label anchor')
    offsets = []
    for label in labels:
        position = image.find(label.encode() + b'\0', max(0, start - 16))
        require(position >= 0 and (not offsets or position > offsets[-1]),
                'Effect label order mismatch')
        require(not offsets or position - offsets[-1] < 48, 'Effect label sequence gap')
        offsets.append(position)
        start = position + len(label) + 1
    return offsets


def recover(memory, image):
    external = memory['EXTERNAL']
    program = {**external, **memory['P']}
    anchors = {0x47d58: 0x50e93, 0x47c32: 0x50e06,
               0x50e98: 0x0af080, 0x50e99: 0x510fe,
               0x510ff: 0x0140c6, 0x51100: 0xff0000,
               0x51103: 0x46dd5, 0x51106: 0x46ddb,
               0x5110e: 0x62dd00, 0x5110f: 0x44e500,
               0x50e19: 0x46d96, 0x50e1a: 0x010fe2,
               0x50e1c: 0x46dc8, 0x51123: 0x02aa96}
    require(all(program.get(a) == w for a, w in anchors.items()),
            'Unrecognized TI2 effect selector instructions')
    labels = find_labels(image, REVERBS, REVERBS[0])
    delay_labels = find_labels(image, DELAYS, 'Simple Delay')
    family_labels = find_labels(image, FAMILIES, 'Tape Clocked')
    rooms = []
    for index, name in enumerate(REVERBS):
        pointer = external[0x46dd5 + 2*index]
        curve = external[0x46dd6 + 2*index]
        require(pointer == 0x46e01 + 43*index and curve == 0x46ddd + 9*index,
                'Unexpected reverb profile layout')
        geometry = [signed(external[pointer+j]) for j in range(43)]
        decay = [external[curve+j] for j in range(9)]
        require(decay[0] == 0 and decay[-1] == 0x7fffff and
                all(0 <= a <= b <= 0x7fffff for a, b in zip(decay, decay[1:])),
                'Invalid reverb control curve')
        rooms.append(dict(raw=index, name=name, label_offset=labels[index],
                          geometry_address=pointer, curve_address=curve,
                          geometry=geometry, decay_curve=decay))
    records = [[signed(external[0x46d96+2*i+j]) for j in range(2)] for i in range(26)]
    require(records[0] == [0, 0] and records[2:5] == [[-1, 0], [-2, 0], [-3, 0]],
            'Unexpected shared delay/reverb dispatch markers')
    delays = [dict(raw=i, name=name, label_offset=delay_labels[i],
                   internal_index=delay_index(i), record=records[delay_index(i)])
              for i, name in enumerate(DELAYS)]
    mode_labels = find_labels(image, REVERB_MODES, 'Reverb')
    return dict(reverbs=rooms, delays=delays, shared_records=records,
                effect_selectors=variant_catalog(image),
                reverb_modes=[dict(raw=i, name=name, label_offset=mode_labels[i],
                                   internal_index=0 if i==0 else i+1,
                                   marker=0 if i==0 else records[i+1][0])
                              for i, name in enumerate(REVERB_MODES)],
                delay_families=[dict(raw=i, name=name, label_offset=family_labels[i],
                                     data_scope='labels only; tape DSP not recovered')
                                for i, name in enumerate(FAMILIES)]), program


def extract(firmware):
    outer = chunks(firmware)
    require(outer[0][0] == 'TABL', 'Missing firmware directory')
    names = outer[0][2][1:].split(b'\0')
    require(names[-1] == b'' and len(names)-1 == outer[0][2][0] == len(outer)-1,
            'Invalid firmware directory')
    require(names.count(b'vti_2.bin') == 1, 'Missing unique TI2 image')
    payload = outer[names.index(b'vti_2.bin')+1][2]
    image = unpack(chunks(payload), 'F')
    _, _, _, words = dsp_stream(image)
    _, memory = reconstruct(words)
    try:
        presets, program = recover(memory, image)
    except (KeyError, IndexError) as exc:
        raise ValueError('Incomplete TI2 effect tables or firmware directory') from exc
    return presets, program, memory, dict(firmware_sha256=digest(firmware),
                                         f_image_sha256=digest(image))


def resource(presets):
    lines = ['VirionEffectPresets 1']
    for room in presets['reverbs']:
        for key, prefix in [('geometry', 'geometry'), ('decay_curve', 'curve')]:
            lines += [prefix+str(room['raw']), ' '.join(map(str, room[key]))]
    lines += ['sharedDelayRecords', ' '.join(str(x) for row in presets['shared_records'] for x in row)]
    return '\n'.join(lines)+'\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware', type=Path)
    parser.add_argument('--output', required=True, type=Path, help='Private extraction directory')
    parser.add_argument('--verification-image', action='store_true', help='Also write private original memory for offline instruction checks')
    args = parser.parse_args()
    presets, program, memory, provenance = extract(args.firmware.read_bytes())
    args.output.mkdir(parents=True, exist_ok=True)
    tables = resource(presets)
    (args.output/'ti2-effect-presets.tables').write_text(tables)
    (args.output/'presets.json').write_text(json.dumps({**provenance, **presets}, indent=2)+'\n')
    public = {**provenance, 'resource_sha256': digest(tables.encode()),
              'scope': 'Recovered profile/selector data; native reverb/delay algorithms are not implemented by this extraction',
              'reverbs': [{k: v for k, v in p.items() if k not in ('geometry', 'decay_curve')}
                          for p in presets['reverbs']],
              'delays': [{k: v for k, v in p.items() if k != 'record'} for p in presets['delays']],
              'reverb_modes': presets['reverb_modes'],
              'delay_families': presets['delay_families'],
              'effect_selectors': presets['effect_selectors']}
    (args.output/'catalog.json').write_text(json.dumps(public, indent=2)+'\n')
    if args.verification_image:
        with (args.output/'verification.words').open('w') as output:
            for area, values in [('P', memory['P']), ('X', memory['X']), ('Y', memory['Y']), ('E', memory['EXTERNAL'])]:
                for address, word in sorted(values.items()):
                    output.write(f'{area} {address:x} {word:06x}\n')
    print('Recovered 4 reverb profiles, 3 active reverb modes, 23 classic delay modes (17 patterns), 4 delay type labels into '+str(args.output))


if __name__ == '__main__':
    main()
