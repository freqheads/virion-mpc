#!/usr/bin/env python3
"""Package real MPC .xpl preset states in category directories for the file browser."""
import argparse
import base64
import datetime
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET
import zipfile

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT/'mpc/Virion'


def package(states,plugin_folder,out):
    manifest=json.loads((PROJECT/'plugin.json').read_text())
    catalog=json.loads((states/'catalog.json').read_text())
    target=Path(plugin_folder)
    if not target.is_absolute():raise ValueError('MPC plugin folder must be absolute')
    prefix='Plugin Presets/FreqHeads - VST - Virion'
    generated=[]
    for preset in catalog:
        name=preset['name'];category=preset['category']
        safe=re.sub(r'[^\w .-]','-',name).strip(' .') or 'Preset'
        relative=f'{prefix}/{category}/{preset["index"]+1:03d} {safe}.xpl'
        chunk=(states/preset['state']).read_bytes()
        if chunk[:4]!=b'MPCP':raise ValueError('Not an MPC SDK state chunk')
        root=ET.Element('pluginstate')
        ET.SubElement(root,'version',file='1',date=datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%d-%H-%M'))
        ET.SubElement(root,'PLUGIN',name='Virion',format='VST',category='Synth',manufacturer='FreqHeads',version=manifest['version'],
                      file=str(target/manifest['file64']),uid=str(int.from_bytes(b'FhVr','big')),isInstrument='1',numInputs='0',numOutputs='2')
        ET.SubElement(root,'preset').text=preset['program']
        ET.SubElement(root,'state64').text=base64.b64encode(chunk).decode('ascii')
        data=ET.tostring(root,encoding='utf-8',xml_declaration=True)
        # Validate the shipped XML and encoded state, not a parallel reconstruction.
        parsed=ET.fromstring(data)
        assert base64.b64decode(parsed.findtext('state64'))==chunk
        generated.append((relative,data))
    readme=f'''Virion category presets — {manifest['version']}

{len(catalog)} sounds saved as real MPC .xpl plugin presets, arranged by the
primary category stored in each original Virus preset. The plugin must be installed.
Copy the included Plugin Presets folder to the root of Samsung USB, merging
folders without deleting existing files. Browse the category directories in
the MPC file browser and load a preset. Do not put them inside the plugin's Content folder.

These files target this installed ARM64 plugin path:
{target/manifest['file64']}
They contain parameter state, not the plugin binaries or sampled resources.
A different plugin installation path requires regenerating the preset pack.

This is a folder-based preset library, not a registered MPC expansion.
The native built-in program dropdown remains flat; its names include category
prefixes, and its original program indices remain unchanged. Virion's Main
page also provides its own category filter. Loading these .xpl files and their
folder visibility still need confirmation on the MPC XL running OS 3.11.
'''
    out.parent.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED) as archive:
        for name,data in generated:archive.writestr(name,data)
        archive.writestr('READ-ME.txt',readme)
    print(f'Packaged {len(generated)} category presets: {out}')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--states',type=Path,required=True)
    p.add_argument('--plugin-folder',required=True)
    p.add_argument('--out',type=Path,required=True)
    a=p.parse_args();package(a.states,a.plugin_folder,a.out)
