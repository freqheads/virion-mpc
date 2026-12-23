#!/usr/bin/env python3
"""Write portable, reference-only .xpl files for Virion's MPC factory browser."""

import argparse
import base64
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import shutil
import struct
import tempfile
import xml.etree.ElementTree as ET


PROJECT = Path(__file__).resolve().parents[1] / 'mpc' / 'Virion'
PROGRAMS_PER_BANK = 128
FACTORY_PROGRAMS = 2 * PROGRAMS_PER_BANK
PROFILE_FILE = 'virion-factory-xpl.profile'
PROFILE_MARKER = b'VIRION_FACTORY_XPL_1\n'


def filename_label(text):
    # The MPC treats hyphens as separators between catalogue fields.
    clean = re.sub(r'[\x00-\x1f\x7f<>:"/\\|?*\-]', ' ', text)
    return ' '.join(clean.split()).strip(' .') or 'Preset'


def factory_entries(catalog):
    categories = [entry['name'] for entry in catalog['categories'][2:]]
    entries = {}
    for entry in catalog['presets']:
        match = re.fullmatch(r'([12]):([0-9]{3}) (.+)', entry['name'])
        if not match:
            raise ValueError(f'Invalid factory bank identity: {entry["name"]!r}')
        bank, program, name = match.groups()
        program = int(program)
        if not 1 <= program <= PROGRAMS_PER_BANK:
            raise ValueError(f'Invalid factory bank program: {entry["name"]!r}')
        slot = (int(bank) - 1) * PROGRAMS_PER_BANK + program - 1
        if slot in entries:
            raise ValueError(f'Duplicate factory bank program: {entry["name"]!r}')
        category = next((code for code in entry['categories'] if 0 < code < len(categories)), 0)
        entries[slot] = (categories[category], name.strip())
    if entries.keys() != set(range(FACTORY_PROGRAMS)):
        raise ValueError('The catalogue must contain both complete Virion EDM banks')
    return entries


def encoded_state(slot, uid, vst_version):
    # SDK MPCP v2, with no scalar parameters and one versioned factory reference.
    reference = struct.pack('<4sII', b'VRFP', 1, slot)
    chunk = struct.pack('<4sIII', b'MPCP', 2, 0, len(reference)) + reference

    # The MPC's state64 field contains a JUCE VST2 chunk bank. The bank header
    # is big-endian, while the plugin-owned chunk remains little-endian.
    bank = struct.pack('>4sIIII128xI', b'FBCh', 1, uid, vst_version, 1, len(chunk)) + chunk
    return base64.b64encode(struct.pack('>4sI', b'CcnK', len(bank)) + bank).decode('ascii')


def write_factory_presets(catalog_path, manifest_path, out):
    catalog = json.loads(catalog_path.read_text(encoding='utf-8'))
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    entries = factory_entries(catalog)
    plugin_name = manifest['name']
    uid_text = manifest['uid'].encode('ascii')
    if len(uid_text) != 4:
        raise ValueError('The VST2 plugin UID must be four ASCII characters')
    uid = int.from_bytes(uid_text, 'big')
    major, minor, patch = (int(part) for part in manifest['version'].split('.'))
    vst_version = 1000 * major + 100 * minor + patch
    date = datetime.now(timezone.utc).strftime('%Y-%m-%d-%H-%M')
    plugin_attributes = dict(name=plugin_name, format='VST',
                             category=manifest.get('category', 'Synth'),
                             manufacturer=manifest['manufacturer'], version=manifest['version'],
                             file=f'VST:{plugin_name}', uid=f'{uid:08x}', isInstrument='1',
                             fileTime='0', infoUpdateTime='0',
                             numInputs=str(manifest['numInputs']),
                             numOutputs=str(manifest['numOutputs']), isShell='0')

    out.mkdir(parents=True, exist_ok=True)
    for slot, (category, name) in sorted(entries.items()):
        root = ET.Element('pluginstate')
        ET.SubElement(root, 'version', file='1', date=date)
        ET.SubElement(root, 'PLUGIN', plugin_attributes)
        ET.SubElement(root, 'preset').text = name
        ET.SubElement(root, 'state64').text = encoded_state(slot, uid, vst_version)
        filename = f'{slot:04d}-EDM-{filename_label(category)}-{filename_label(name)}.xpl'
        ET.ElementTree(root).write(out / filename, encoding='utf-8', xml_declaration=True)
    return len(entries)


def stage_factory_plugin(catalog, source, destination):
    source = source.resolve()
    if destination.exists() or destination.is_symlink():
        raise ValueError(f'The staged plugin folder must be new: {destination}')
    destination = destination.resolve()
    if source == destination or source in destination.parents:
        raise ValueError('The staged plugin folder must be outside the source folder')
    manifest_path = source / 'plugin.json'
    if not manifest_path.is_file() or not (source / 'Content').is_dir():
        raise ValueError(f'Choose a built plugin folder containing plugin.json and Content: {source}')
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    if not all((source / manifest[key]).is_file() for key in ('file32', 'file64')):
        raise ValueError(f'The built plugin folder is missing an ARM binary: {source}')
    if (source / 'Presets').exists() or (source / 'Content' / PROFILE_FILE).exists():
        raise ValueError('Choose a built plugin folder without the file-based preset profile')

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.virion-factory-xpl-', dir=destination.parent) as temporary:
        staged = Path(temporary) / destination.name
        shutil.copytree(source, staged)
        count = write_factory_presets(catalog, staged / 'plugin.json', staged / 'Presets')
        (staged / 'Content' / PROFILE_FILE).write_bytes(PROFILE_MARKER)
        staged.rename(destination)
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--catalog', type=Path, default=PROJECT / 'preset-catalog.json')
    parser.add_argument('--manifest', type=Path, help='Plugin manifest for standalone XML generation')
    output = parser.add_mutually_exclusive_group(required=True)
    output.add_argument('--out', type=Path, help='Write standalone XML files to this directory')
    output.add_argument('--stage-plugin', type=Path, help='Create a separate plugin folder with factory presets')
    parser.add_argument('--copy-plugin', type=Path, help='Built plugin folder to copy when staging')
    args = parser.parse_args()
    if args.stage_plugin and not args.copy_plugin:
        parser.error('--stage-plugin requires --copy-plugin')
    if args.copy_plugin and not args.stage_plugin:
        parser.error('--copy-plugin requires --stage-plugin')
    if args.stage_plugin and args.manifest:
        parser.error('--stage-plugin reads the manifest from the copied plugin')
    try:
        if args.stage_plugin:
            count = stage_factory_plugin(args.catalog, args.copy_plugin, args.stage_plugin)
            print(f'Staged a Virion plugin with {count} portable factory presets at {args.stage_plugin}')
        else:
            manifest = args.manifest or PROJECT / 'plugin.json'
            count = write_factory_presets(args.catalog, manifest, args.out)
            print(f'Wrote {count} portable MPC factory presets to {args.out}')
    except (OSError, ValueError, KeyError, struct.error) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
